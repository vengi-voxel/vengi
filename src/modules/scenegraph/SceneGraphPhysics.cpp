/**
 * @file
 */

#include "SceneGraph.h"
#include "SceneUtil.h"
#include "math/Mat3f.h"
#include "math/Mat4Ops.h"
#include "math/QuatOps.h"
#include "math/Scalar.h"
#include "voxel/RawVolume.h"
#include "voxel/Voxel.h"
#include "voxelutil/VolumeCropper.h"

namespace scenegraph {

namespace {

constexpr float Gravity = 9.8f;
constexpr float MaxBodySpeed = KinematicBody::MaxSpeed;
constexpr float CellSize = 4.0f;
constexpr float SleepDelay = 0.5f;
constexpr float SleepLinearSpeed = 0.04f;
constexpr float SleepAngularSpeed = 0.1f;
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

int cellCoordinate(float coordinate) {
	constexpr float CellLimit = (float)(1 << 28);
	return (int)math::clamp(math::floor(coordinate / CellSize), -CellLimit, CellLimit);
}

uint64_t cellKey(int x, int z) {
	return ((uint64_t)(uint32_t)x << 32) | (uint32_t)z;
}

void updateSleeping(KinematicBody &body, float seconds) {
	if (body.supportId < 0 || !body.isGrounded() || math::length2(body.velocity) >= SleepLinearSpeed * SleepLinearSpeed ||
		math::length2(body.angularVelocity) >= SleepAngularSpeed * SleepAngularSpeed) {
		body.restTime = 0.0f;
		return;
	}
	body.restTime += seconds;
	if (body.restTime >= SleepDelay) {
		body.sleeping = true;
		body.velocity = math::Vec3f(0.0f);
		body.angularVelocity = math::Vec3f(0.0f);
	}
}

bool stepBody(KinematicBody &body, const CollisionNodes &colliders, const core::DynamicArray<KinematicBody *> &bodyColliders,
			  double seconds, size_t &remainingWork) {
	if (colliders.empty() && bodyColliders.empty()) {
		body.velocity.y = core_max(-MaxBodySpeed, body.velocity.y - Gravity * (float)seconds);
		body.position += body.velocity * (float)seconds;
		body.collidedX = body.collidedY = body.collidedZ = false;
		body.supportId = InvalidNodeId;
		Physics(remainingWork, &bodyColliders).rotate(seconds, colliders, body);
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
			const math::Mat3f &m = collider.absoluteLinear;
			const math::Vec3f row(m[0][axis], m[1][axis], m[2][axis]);
			distance = core_max(distance, (double)math::dot(row, travel));
		}
	}
	const double requiredSteps = core_max(1.0, math::ceil(distance / 0.25));
	if (!(requiredSteps <= (double)remainingWork)) {
		return false;
	}
	const int steps = (int)requiredSteps;
	remainingWork -= (size_t)steps;
	const double dt = seconds / steps;
	core::DynamicArray<KinematicBody *> contacts;
	size_t filterWork = 0;
	const Physics physics(remainingWork, &contacts);
	for (int step = 0; step < steps && !physics.exhausted(); ++step) {
		const math::Vec3f reach = body.extents + math::abs(body.velocity) * (float)dt + math::epsilonf;
		const math::Vec3f mins = body.position - reach;
		const math::Vec3f maxs = body.position + reach;
		contacts.clear();
		if (bodyColliders.size() > remainingWork - filterWork - physics.work()) {
			return false;
		}
		filterWork += bodyColliders.size();
		for (KinematicBody *other : bodyColliders) {
			if (overlapsHorizontally(other->bounds(), mins, maxs)) {
				contacts.push_back(other);
			}
		}
		const bool falling = body.velocity.y - Gravity * (float)dt < 0.0f;
		physics.update(dt, colliders, body, Gravity);
		body.collidedY = falling && body.collidedY;
		body.velocity.y = core_max(-MaxBodySpeed, body.velocity.y);
		if (physics.exhausted() || physics.work() > remainingWork - filterWork) {
			return false;
		}
	}
	remainingWork -= filterWork + physics.work();
	if (math::length2(body.angularVelocity) >= math::epsilonSqf) {
		// The rotated box can reach beyond the last translational sweep.
		const Physics angularPhysics(remainingWork, &bodyColliders);
		angularPhysics.rotate(seconds, colliders, body);
		remainingWork -= angularPhysics.work();
		return !angularPhysics.exhausted();
	}
	return true;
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

bool SceneGraph::resetPhysicsBody(int nodeId, const math::Vec3f &worldOrigin) {
	const decltype(_simulationBodies)::iterator bodyIter = _simulationBodies.find(nodeId);
	const math::Vec3f limit(MaxStartCoordinate);
	if (bodyIter == _simulationBodies.end() || !hasNode(nodeId) ||
		node(nodeId).physicsBodyType() != PhysicsBodyType::Kinematic ||
		!math::all(math::lessThanEqual(math::abs(worldOrigin), limit))) {
		return false;
	}
	KinematicBody &body = bodyIter->value;
	const math::Vec3f position =
		worldOrigin + body.rotation * body.originToCenter - math::Vec3f(0.0f, body.extents.y * 0.5f, 0.0f);
	if (!math::all(math::lessThanEqual(math::abs(position), limit))) {
		return false;
	}
	const bool moved = body.position != position;
	body.position = position;
	body.velocity = math::Vec3f(0.0f);
	body.angularVelocity = math::Vec3f(0.0f);
	body.contactPoint = math::Vec3f(0.0f);
	body.collidedX = body.collidedY = body.collidedZ = false;
	body.supportId = InvalidNodeId;
	body.supportVoxel = math::Vec3i(0);
	body.supportRevision = 0;
	body.wake();
	if (moved) {
		++_simulationTransformRevision;
		invalidateFrameTransformCache(nodeId);
	}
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
	core::DynamicMap<const voxel::RawVolume *, voxel::Region, 251> modelBounds;
	for (const auto *entry : nodes()) {
		const SceneGraphNode &node = entry->value;
		if (node.physicsBodyType() != PhysicsBodyType::Kinematic || !node.isAnyModelNode() ||
			_simulationBodies.find(node.id()) != _simulationBodies.end()) {
			continue;
		}
		const voxel::RawVolume *volume = resolveVolume(node);
		if (!volume || !volume->valid()) {
			continue;
		}
		const voxel::Region &region = volume->region();
		voxel::Region solidRegion = region;
		if (region.voxels() > 1 && !modelBounds.get(volume, solidRegion)) {
			math::Vec3i mins, maxs;
			if (voxelutil::computeSolidBounds(volume, mins, maxs)) {
				solidRegion = voxel::Region(mins, maxs);
			}
			modelBounds.put(volume, solidRegion);
		}
		KinematicBody body;
		const FrameTransform &transform = transformForFrame(node, frame);
		const math::Vec3f origin = transform.worldTranslation();
		math::Vec3f scale, translation, skew;
		math::Vec4f perspective;
		math::Quatf orientation;
		if (math::decompose(transform.worldMatrix(), scale, orientation, translation, skew, perspective) &&
			math::all(math::isfinite(math::Vec4f(orientation.x, orientation.y, orientation.z, orientation.w))) &&
			math::dot(orientation, orientation) > math::epsilonSqf) {
			body.initialRotation = math::normalize(orientation);
		}
		// Fit the box in the body's frame, including a reference's pivot and world scale.
		math::Mat4f modelToWorld = transform.calculateWorldMatrix(node.pivot(), region.getDimensionsInVoxels());
		modelToWorld[3] -= math::Vec4f(origin, 0.0f);
		const math::Mat4f worldToBody = math::mat4_cast(math::conjugate(body.initialRotation));
		const math::AABB<float> local = worldBounds(solidRegion, worldToBody * modelToWorld);
		const math::Vec3f half = local.getWidth() * 0.5f;
		if (!math::all(math::isfinite(half)) || !math::all(math::lessThanEqual(half, math::Vec3f(MaxStartCoordinate)))) {
			continue;
		}
		body.halfExtents = math::max(half, math::Vec3f(math::epsilonf));
		body.originToCenter = local.getCenter();
		body.setRotation(body.initialRotation);
		body.position = origin + body.rotation * body.originToCenter - math::Vec3f(0.0f, body.extents.y * 0.5f, 0.0f);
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
	core::DynamicMap<int, size_t> staticIndex;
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
			const uint64_t revision = cached == _staticPhysicsTransforms.end() ? 1 : cached->value.revision + 1;
			_staticPhysicsTransforms.put(model.id(), StaticPhysicsTransform{modelToWorld, worldToModel, revision});
			cached = _staticPhysicsTransforms.find(model.id());
		}
		const SceneGraphNode *owner = parentNode(model);
		while (owner && _simulationBodies.find(owner->id()) == _simulationBodies.end()) {
			owner = parentNode(*owner);
		}
		CollisionNode collider(volume, cached->value.worldToModel);
		collider.physicsNodeId = model.id();
		collider.physicsRevision = cached->value.revision;
		staticIndex.put(model.id(), staticColliders.size());
		staticColliders.push_back({collider, worldBounds(volume->region(), modelToWorld),
								   owner ? owner->id() : InvalidNodeId});
	}

	struct PendingBody {
		int id;
		KinematicBody body;
		float radius;
	};
	using Cell = core::DynamicArray<size_t, 4>;
	core::DynamicArray<PendingBody> next;
	core::DynamicMap<uint64_t, Cell, 1021> cells;
	float largestRadius = 0.0f;
	for (const auto *entry : _simulationBodies) {
		const SceneGraphNode &model = node(entry->key);
		const size_t index = next.size();
		const float radius = math::length(entry->value.halfExtents);
		next.push_back({entry->key, entry->value, radius});
		KinematicBody &body = next.back().body;
		if (body.sleeping) {
			const auto support = staticIndex.find(body.supportId);
			if (support == staticIndex.end()) {
				body.wake();
			} else {
				const CollisionNode &collider = staticColliders[support->value].collision;
				if (collider.physicsRevision != body.supportRevision ||
					!collider.containsPoint(body.supportVoxel) ||
					!voxel::isBlocked(collider.volume->voxel(body.supportVoxel).getMaterial())) {
					body.wake();
				}
			}
		}
		body.mass = model.physicsMass();
		body.frictionDecay = 1.0f - model.physicsFriction();
		body.restitution = model.physicsBounciness();
		if (solidQueryVolume(model, frame)) {
			largestRadius = core_max(largestRadius, radius);
			const uint64_t key = cellKey(cellCoordinate(body.position.x), cellCoordinate(body.position.z));
			auto cell = cells.find(key);
			if (cell == cells.end()) {
				cells.emplace(key, Cell());
				cell = cells.find(key);
			}
			cell->value.push_back(index);
		}
	}

	// Solve against the latest pending positions without publishing a partial step.
	size_t remainingWork = MaxPhysicsWork;
	CollisionNodes nearbyStatic;
	core::DynamicArray<KinematicBody *> nearbyBodies;
	for (PendingBody &pending : next) {
		KinematicBody &body = pending.body;
		if (body.sleeping) {
			continue;
		}
		// A contact can transfer speed during this step, so use the worst-case horizontal reach.
		const float smallestHalf = core_min(body.halfExtents.x, core_min(body.halfExtents.y, body.halfExtents.z));
		const math::Vec3f reach(MaxBodySpeed * (float)dt + 2.0f * pending.radius - smallestHalf + 4.0f * math::epsilonf);
		const math::Vec3f mins = body.position - reach;
		const math::Vec3f maxs = body.position + reach;
		// Cull horizontally because step-up can move the body above its initial vertical sweep.
		nearbyStatic.clear();
		nearbyBodies.clear();
		const size_t visits = 1 + staticColliders.size();
		if (remainingWork < visits) {
			return false;
		}
		remainingWork -= visits;
		for (const StaticCollider &collider : staticColliders) {
			if (collider.ownerId != pending.id && overlapsHorizontally(collider.bounds, mins, maxs)) {
				nearbyStatic.push_back(collider.collision);
			}
		}
		// Earlier bodies can move out of their initial cell before this body is solved.
		const float padding = MaxBodySpeed * (float)dt + 2.0f * largestRadius + 2.0f * math::epsilonf;
		const int minX = cellCoordinate(mins.x - padding);
		const int maxX = cellCoordinate(maxs.x + padding);
		const int minZ = cellCoordinate(mins.z - padding);
		const int maxZ = cellCoordinate(maxs.z + padding);
		const auto appendCandidates = [&](const Cell &cell) {
			if (remainingWork < cell.size()) {
				return false;
			}
			remainingWork -= cell.size();
			for (size_t idx : cell) {
				KinematicBody &other = next[idx].body;
				if (&body != &other && overlapsHorizontally(other.bounds(), mins, maxs)) {
					nearbyBodies.push_back(&other);
				}
			}
			return true;
		};
		const uint64_t cellCount = (uint64_t)(maxX - minX + 1) * (uint64_t)(maxZ - minZ + 1);
		if (cellCount > cells.size()) {
			for (const auto *cell : cells) {
				if (!appendCandidates(cell->value)) {
					return false;
				}
			}
		} else {
			for (int z = minZ; z <= maxZ; ++z) {
				for (int x = minX; x <= maxX; ++x) {
					const auto cell = cells.find(cellKey(x, z));
					if (cell != cells.end() && !appendCandidates(cell->value)) {
						return false;
					}
				}
			}
		}
		if (!stepBody(body, nearbyStatic, nearbyBodies, dt, remainingWork)) {
			return false;
		}
		updateSleeping(body, (float)dt);
	}
	size_t index = 0;
	bool moved = false;
	for (auto *entry : _simulationBodies) {
		const KinematicBody &body = next[index++].body;
		moved |= entry->value.position != body.position || entry->value.rotation != body.rotation;
		entry->value = body;
	}
	if (moved) {
		++_simulationTransformRevision;
		invalidateFrameTransformCache(InvalidNodeId);
	}
	return true;
}

} // namespace scenegraph
