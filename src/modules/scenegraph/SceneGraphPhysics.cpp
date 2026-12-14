/**
 * @file
 */

#include "SceneGraph.h"
#include "math/Mat4Ops.h"
#include "math/Scalar.h"
#include "voxel/RawVolume.h"

namespace scenegraph {

namespace {

constexpr float Gravity = 9.8f;
constexpr float MaxBodySpeed = 128.0f;
constexpr float MaxStartCoordinate = 1048576.0f;
constexpr size_t MaxPhysicsWork = 65536;

bool stepBody(KinematicBody &body, const CollisionNodes &colliders, double seconds, size_t &remainingWork) {
	if (colliders.empty()) {
		body.velocity.y = core_max(-MaxBodySpeed, body.velocity.y - Gravity * (float)seconds);
		body.position += body.velocity * (float)seconds;
		body.collidedY = false;
		return true;
	}

	const math::Vec3f gravityTravel(0.0f, Gravity * (float)seconds, 0.0f);
	const math::Vec3f travel = (math::abs(body.velocity) + gravityTravel) * (float)seconds;
	double distance = math::length(travel);
	for (const CollisionNode &collider : colliders) {
		if (remainingWork == 0) {
			return false;
		}
		--remainingWork;
		// Substep relative to the collider's voxel size, including scaled geometry.
		for (int axis = 0; axis < 3; ++axis) {
			const auto &m = collider.worldToModel;
			const math::Vec3f row(m[0][axis], m[1][axis], m[2][axis]);
			distance = core_max(distance, (double)math::dot(math::abs(row), travel));
		}
	}
	const double requiredSteps = core_max(1.0, math::ceil(distance / 0.25));
	if (!(requiredSteps <= (double)remainingWork)) {
		return false;
	}
	const int steps = (int)requiredSteps;
	remainingWork -= (size_t)steps;
	const double dt = seconds / steps;
	const Physics physics(remainingWork);
	for (int step = 0; step < steps && !physics.exhausted(); ++step) {
		const bool falling = body.velocity.y - Gravity * (float)dt < 0.0f;
		physics.update(dt, colliders, body, Gravity);
		body.collidedY = falling && body.collidedY;
		body.velocity.y = core_max(-MaxBodySpeed, body.velocity.y);
	}
	remainingWork -= physics.work();
	return !physics.exhausted();
}

} // namespace

const voxel::RawVolume *SceneGraph::collisionVolume(const SceneGraphNode &node, FrameIndex frame,
												   math::Mat4f &worldToModel) const {
	if (!node.isAnyModelNode() || !visibleForFrame(node, frame) || node.opacity() <= 0.0f ||
		node.property("collision") == "false") {
		return nullptr;
	}
	const voxel::RawVolume *volume = resolveVolume(node);
	if (!volume || !volume->valid()) {
		return nullptr;
	}
	const math::Mat4f modelToWorld = worldMatrix(node, frame);
	const float determinant = math::determinant(modelToWorld);
	if (!math::isfinite(determinant) || determinant == 0.0f) {
		return nullptr;
	}
	worldToModel = math::inverse(modelToWorld);
	for (int column = 0; column < 4; ++column) {
		if (!math::all(math::isfinite(worldToModel[column]))) {
			return nullptr;
		}
	}
	return volume;
}

const KinematicBody *SceneGraph::physicsBody(int nodeId) const {
	const auto body = _simulationBodies.find(nodeId);
	return body != _simulationBodies.end() && hasNode(nodeId) && node(nodeId).physicsEnabled() ? &body->value : nullptr;
}

bool SceneGraph::applyImpulse(int nodeId, const math::Vec3f &impulse) {
	auto body = _simulationBodies.find(nodeId);
	const math::Vec3f speedLimit(MaxBodySpeed);
	if (body == _simulationBodies.end() || !hasNode(nodeId) || !node(nodeId).physicsEnabled() ||
		!math::all(math::lessThanEqual(math::abs(impulse), speedLimit))) {
		return false;
	}
	body->value.mass = node(nodeId).physicsMass();
	body->value.applyImpulse(impulse);
	body->value.velocity = math::clamp(body->value.velocity, -speedLimit, speedLimit);
	return true;
}

void SceneGraph::resetSimulation() {
	if (!_simulationBodies.empty()) {
		_simulationBodies.clear();
		++_simulationTransformRevision;
		invalidateFrameTransformCache(InvalidNodeId);
	}
	_simulationFailed = false;
	_simulationTime = _simulationRemainder = 0.0;
}

void SceneGraph::syncPhysicsBodies(FrameIndex frame) {
	core::DynamicArray<int> removed;
	for (const auto *entry : _simulationBodies) {
		if (!hasNode(entry->key) || !node(entry->key).physicsEnabled() || !node(entry->key).isAnyModelNode()) {
			removed.push_back(entry->key);
		}
	}
	if (!removed.empty()) {
		for (int id : removed) {
			_simulationBodies.remove(id);
		}
		++_simulationTransformRevision;
		invalidateFrameTransformCache(InvalidNodeId);
	}
	for (const auto *entry : nodes()) {
		const SceneGraphNode &node = entry->value;
		if (!node.physicsEnabled() || !node.isAnyModelNode() || _simulationBodies.find(node.id()) != _simulationBodies.end()) {
			continue;
		}
		KinematicBody body;
		body.position = transformForFrame(node, frame).worldTranslation();
		if (math::all(math::lessThanEqual(math::abs(body.position), math::Vec3f(MaxStartCoordinate)))) {
			_simulationBodies.emplace(node.id(), core::move(body));
		}
	}
}

bool SceneGraph::simulatePhysics(FrameIndex frame, double dt) {
	if (_simulationBodies.empty()) {
		return true;
	}
	CollisionNodes colliders;
	for (const auto *entry : nodes()) {
		const SceneGraphNode &node = entry->value;
		if (!node.isAnyModelNode()) {
			continue;
		}
		const SceneGraphNode *owner = &node;
		while (owner && _simulationBodies.find(owner->id()) == _simulationBodies.end()) {
			owner = parentNode(*owner);
		}
		if (owner) {
			continue;
		}
		math::Mat4f worldToModel;
		if (const voxel::RawVolume *volume = collisionVolume(node, frame, worldToModel)) {
			colliders.emplace_back(volume, worldToModel);
		}
	}

	// Publish positions only after every body completes the step.
	size_t remainingWork = MaxPhysicsWork;
	core::DynamicArray<KinematicBody> next;
	for (const auto *entry : _simulationBodies) {
		if (remainingWork == 0) {
			return false;
		}
		--remainingWork;
		next.push_back(entry->value);
		KinematicBody &body = next.back();
		const SceneGraphNode &model = node(entry->key);
		body.mass = model.physicsMass();
		body.frictionDecay = 1.0f - model.physicsFriction();
		body.restitution = model.physicsBounciness();
		if (!stepBody(body, colliders, dt, remainingWork)) {
			return false;
		}
	}
	size_t index = 0;
	bool moved = false;
	for (auto *entry : _simulationBodies) {
		const KinematicBody &body = next[index++];
		moved |= entry->value.position != body.position;
		entry->value = body;
	}
	if (moved) {
		++_simulationTransformRevision;
		invalidateFrameTransformCache(InvalidNodeId);
	}
	return true;
}

} // namespace scenegraph
