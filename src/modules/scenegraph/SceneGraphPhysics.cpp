/**
 * @file
 */

#include "SceneGraph.h"
#include "SceneUtil.h"
#include "math/Mat3f.h"
#include "math/Mat4Ops.h"
#include "math/Scalar.h"
#include "voxel/RawVolume.h"

namespace scenegraph {

namespace {

constexpr float Gravity = 9.8f;
constexpr float MaxBodySpeed = 128.0f;
constexpr float MaxStartCoordinate = 1048576.0f;
constexpr size_t MaxPhysicsWork = 65536;

bool inverseCollisionTransform(const math::Mat4f &modelToWorld, math::Mat4f &worldToModel) {
	const float determinant = math::determinant(modelToWorld);
	if (!math::isfinite(determinant) || determinant == 0.0f) {
		return false;
	}
	worldToModel = math::inverse(modelToWorld);
	for (int column = 0; column < 4; ++column) {
		if (!math::all(math::isfinite(worldToModel[column]))) {
			return false;
		}
	}
	return true;
}

struct StaticCollider {
	CollisionNode collision;
	math::AABB<float> bounds;
	int ownerId;
};

math::AABB<float> worldBounds(const voxel::Region &region, const math::Mat4f &matrix) {
	const math::AABB<float> local = toAABB(region);
	const math::Vec3f center(matrix * math::Vec4f(local.getCenter(), 1.0f));
	const math::Vec3f half = local.getWidth() * 0.5f;
	const math::Mat3f linear(matrix);
	const math::Vec3f worldHalf = math::abs(linear[0]) * half.x + math::abs(linear[1]) * half.y + math::abs(linear[2]) * half.z;
	return {center - worldHalf, center + worldHalf};
}

bool overlapsHorizontally(const math::AABB<float> &bounds, const math::Vec3f &mins, const math::Vec3f &maxs) {
	return bounds.getUpperX() >= mins.x && bounds.getLowerX() <= maxs.x &&
		   bounds.getUpperZ() >= mins.z && bounds.getLowerZ() <= maxs.z;
}

bool stepBody(KinematicBody &body, const CollisionNodes &colliders, const core::DynamicArray<math::AABB<float>> &bodyColliders,
			  double seconds, size_t &remainingWork) {
	if (colliders.empty() && bodyColliders.empty()) {
		body.velocity.y = core_max(-MaxBodySpeed, body.velocity.y - Gravity * (float)seconds);
		body.position += body.velocity * (float)seconds;
		body.collidedX = body.collidedY = body.collidedZ = false;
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
	const Physics physics(remainingWork, &bodyColliders);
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

const voxel::RawVolume *SceneGraph::solidQueryVolume(const SceneGraphNode &node, FrameIndex frame) const {
	if (!node.isAnyModelNode() || !visibleForFrame(node, frame) || node.opacity() <= 0.0f ||
		node.property("collision") == "false") {
		return nullptr;
	}
	const voxel::RawVolume *volume = resolveVolume(node);
	return volume && volume->valid() ? volume : nullptr;
}

const voxel::RawVolume *SceneGraph::collisionVolume(const SceneGraphNode &node, FrameIndex frame,
												   math::Mat4f &worldToModel) const {
	const voxel::RawVolume *volume = solidQueryVolume(node, frame);
	return volume && inverseCollisionTransform(worldMatrix(node, frame), worldToModel) ? volume : nullptr;
}

const KinematicBody *SceneGraph::physicsBody(int nodeId) const {
	const auto body = _simulationBodies.find(nodeId);
	if (body == _simulationBodies.end() || !hasNode(nodeId) || node(nodeId).physicsBodyType() != PhysicsBodyType::Kinematic) {
		return nullptr;
	}
	return &body->value;
}

bool SceneGraph::applyImpulse(int nodeId, const math::Vec3f &impulse) {
	auto body = _simulationBodies.find(nodeId);
	const math::Vec3f speedLimit(MaxBodySpeed);
	if (body == _simulationBodies.end() || !hasNode(nodeId) || node(nodeId).physicsBodyType() != PhysicsBodyType::Kinematic ||
		!math::all(math::lessThanEqual(math::abs(impulse), speedLimit))) {
		return false;
	}
	body->value.mass = node(nodeId).physicsMass();
	body->value.applyImpulse(impulse);
	body->value.velocity = math::clamp(body->value.velocity, -speedLimit, speedLimit);
	return true;
}

void SceneGraph::resetSimulation() {
	_staticPhysicsTransforms.clear();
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
		if (!hasNode(entry->key) || node(entry->key).physicsBodyType() != PhysicsBodyType::Kinematic ||
			!node(entry->key).isAnyModelNode()) {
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
		if (node.physicsBodyType() != PhysicsBodyType::Kinematic || !node.isAnyModelNode() ||
			_simulationBodies.find(node.id()) != _simulationBodies.end()) {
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
	core::DynamicArray<StaticCollider> staticColliders;
	for (const auto *entry : nodes()) {
		const SceneGraphNode &model = entry->value;
		if (model.physicsBodyType() != PhysicsBodyType::Static) {
			continue;
		}
		const voxel::RawVolume *volume = solidQueryVolume(model, frame);
		if (!volume) {
			continue;
		}
		const math::Mat4f modelToWorld = worldMatrix(model, frame);
		auto cached = _staticPhysicsTransforms.find(model.id());
		if (cached == _staticPhysicsTransforms.end() || cached->value.modelToWorld != modelToWorld) {
			math::Mat4f worldToModel;
			if (!inverseCollisionTransform(modelToWorld, worldToModel)) {
				continue;
			}
			_staticPhysicsTransforms.put(model.id(), StaticPhysicsTransform{modelToWorld, worldToModel});
			cached = _staticPhysicsTransforms.find(model.id());
		}
		const SceneGraphNode *owner = parentNode(model);
		while (owner && _simulationBodies.find(owner->id()) == _simulationBodies.end()) {
			owner = parentNode(*owner);
		}
		staticColliders.push_back({CollisionNode(volume, cached->value.worldToModel),
								  worldBounds(volume->region(), modelToWorld), owner ? owner->id() : InvalidNodeId});
	}

	struct PendingBody {
		int id;
		KinematicBody body;
		bool collidable;
	};
	core::DynamicArray<PendingBody> next;
	for (const auto *entry : _simulationBodies) {
		const SceneGraphNode &model = node(entry->key);
		next.push_back({entry->key, entry->value, solidQueryVolume(model, frame) != nullptr});
	}

	// Solve against the latest pending positions without publishing a partial step.
	size_t remainingWork = MaxPhysicsWork;
	CollisionNodes nearbyStatic;
	core::DynamicArray<math::AABB<float>> nearbyBodies;
	for (PendingBody &pending : next) {
		KinematicBody &body = pending.body;
		const SceneGraphNode &model = node(pending.id);
		body.mass = model.physicsMass();
		body.frictionDecay = 1.0f - model.physicsFriction();
		body.restitution = model.physicsBounciness();
		const math::Vec3f reach = body.extents + math::abs(body.velocity) * (float)dt + math::epsilonf;
		const math::Vec3f mins = body.position - reach;
		const math::Vec3f maxs = body.position + reach;
		// Cull horizontally because step-up can move the body above its initial vertical sweep.
		nearbyStatic.clear();
		nearbyBodies.clear();
		const size_t visits = 1 + staticColliders.size() + next.size();
		if (remainingWork < visits) {
			return false;
		}
		remainingWork -= visits;
		for (const StaticCollider &collider : staticColliders) {
			if (collider.ownerId != pending.id && overlapsHorizontally(collider.bounds, mins, maxs)) {
				nearbyStatic.push_back(collider.collision);
			}
		}
		for (const PendingBody &other : next) {
			if (&other != &pending && other.collidable) {
				const math::AABB<float> bounds = other.body.bounds();
				if (overlapsHorizontally(bounds, mins, maxs)) {
					nearbyBodies.push_back(bounds);
				}
			}
		}
		if (!stepBody(body, nearbyStatic, nearbyBodies, dt, remainingWork)) {
			return false;
		}
	}
	size_t index = 0;
	bool moved = false;
	for (auto *entry : _simulationBodies) {
		const KinematicBody &body = next[index++].body;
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
