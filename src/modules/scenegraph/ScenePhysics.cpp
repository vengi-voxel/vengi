/**
 * @file
 */

#include "ScenePhysics.h"
#include "SceneGraph.h"
#include "SceneUtil.h"
#include "core/Algorithm.h"
#include "core/Function.h"
#include "core/StandardLib.h"
#include "core/StringUtil.h"
#include "core/collection/Buffer.h"
#include "math/Constants.h"
#include "math/Mat3f.h"
#include "math/Mat4Ops.h"
#include "math/QuatOps.h"
#include "math/Scalar.h"
#include "voxel/RawVolume.h"
#include "voxel/Voxel.h"
#include "voxelutil/VolumeCropper.h"
#include "voxelutil/VolumeVisitor.h"

namespace scenegraph {

namespace {

float sceneGravity(const SceneGraph &graph) {
	double gravity;
	if (core::string::parseDouble(graph.root().property("physics_gravity"), gravity) &&
		gravity >= 0.0 && gravity <= 100.0) {
		return (float)gravity;
	}
	return 9.8f;
}

constexpr float MaxBodySpeed = KinematicBody::MaxSpeed;
constexpr float CellSize = 4.0f;
constexpr float SleepDelay = 0.5f;
constexpr float SleepLinearSpeed = 0.04f;
constexpr float SleepAngularSpeed = 0.1f;
constexpr float MaxStartCoordinate = 1048576.0f;
constexpr size_t MaxPhysicsWork = 65536;

struct CollisionFilter {
	uint16_t group;
	uint16_t layers;
	uint16_t mask;

	explicit CollisionFilter(const SceneGraphNode &node)
		: group(node.physicsCollisionGroup()), layers(node.physicsCollisionLayers()), mask(node.physicsCollisionMask()) {
	}

	bool canCollide(const CollisionFilter &other) const {
		return (group == 0 || group != other.group) && (mask & other.layers) != 0 && (other.mask & layers) != 0;
	}
};

struct StaticCollider {
	CollisionNode collision;
	math::AABB<float> bounds;
	int ownerId;
	CollisionFilter filter;
};

const voxel::RawVolume *staticVolume(const SceneGraph &graph, const SceneGraphNode &node, FrameIndex frame,
									 math::Mat4f &modelToWorld) {
	const bool trigger = node.physicsBodyType() == PhysicsBodyType::Trigger;
	if (!node.collisionEnabled() ||
		(!trigger && (!graph.visibleForFrame(node, frame) || node.opacity() <= 0.0f))) {
		return nullptr;
	}
	if (node.isGroupNode()) {
		modelToWorld = graph.transformForFrame(node, frame).worldMatrix();
		return colliderVolume(node, nullptr, modelToWorld);
	}
	const voxel::RawVolume *volume = node.isAnyModelNode() ? graph.resolveVolume(node) : nullptr;
	if (!volume || !volume->valid()) {
		return nullptr;
	}
	modelToWorld = graph.worldMatrix(node, frame);
	return colliderVolume(node, volume, modelToWorld);
}

bool fitBody(const SceneGraphNode &node, const FrameTransform &transform, const voxel::Region &region,
			 const math::AABB<float> &solidBounds, KinematicBody &body) {
	body.shape = node.physicsColliderShape();
	const math::Vec3f origin = transform.worldTranslation();
	math::Vec3f scale, translation, skew;
	math::Vec4f perspective;
	math::Quatf orientation;
	if (math::decompose(transform.worldMatrix(), scale, orientation, translation, skew, perspective) &&
		math::all(math::isfinite(math::Vec4f(orientation.x, orientation.y, orientation.z, orientation.w))) &&
		math::dot(orientation, orientation) > math::epsilonSqf) {
		body.initialRotation = math::normalize(orientation);
	}
	// Apply the pivot before scaling. Subtracting a large world origin can leave a rotating center offset.
	math::AABB<float> bounds = solidBounds;
	bounds.shift(-node.pivot() * math::Vec3f(region.getDimensionsInVoxels()));
	math::Mat4f modelToWorld = transform.worldMatrix();
	modelToWorld[3] = math::Vec4f(0, 0, 0, 1);
	const math::Mat4f worldToBody = math::mat4_cast(math::conjugate(body.initialRotation));
	const math::AABB<float> local = worldBounds(bounds, worldToBody * modelToWorld);
	const math::Vec3f half = local.getWidth() * 0.5f;
	if (!math::all(math::isfinite(half)) || !math::all(math::lessThanEqual(half, math::Vec3f(MaxStartCoordinate)))) {
		return false;
	}
	body.halfExtents = math::max(half, math::Vec3f(math::epsilonf));
	body.originToCenter = local.getCenter();
	body.setRotation(body.initialRotation);
	body.position = origin + body.rotation * body.originToCenter - math::Vec3f(0.0f, body.extents.y * 0.5f, 0.0f);
	return math::all(math::lessThanEqual(math::abs(body.position), math::Vec3f(MaxStartCoordinate)));
}

void updateBodySettings(KinematicBody &body, const SceneGraphNode &node) {
	const PhysicsColliderShape shape = node.physicsColliderShape();
	if (body.shape != shape) {
		const math::Vec3f center = body.center();
		body.shape = shape;
		body.setRotation(body.rotation);
		body.position = center - math::Vec3f(0.0f, body.extents.y * 0.5f, 0.0f);
		body.wake();
	}
	body.mass = node.physicsMass();
	body.frictionDecay = 1.0f - node.physicsFriction();
	body.restitution = node.physicsBounciness();
	body.stepUp = node.physicsStepUp();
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

class TriggerStep {
private:
	size_t _work = MaxPhysicsWork;
	PhysicsTriggerPairs _active;
	PhysicsTriggerPairs _seen;
	core::DynamicArray<PhysicsTriggerEvent> _events;
	CollisionNodes _query;

	void end(uint64_t pair) {
		if (_active.remove(pair)) {
			_events.push_back({(int)(pair >> 32), (int)(uint32_t)pair, false});
		}
	}

public:
	explicit TriggerStep(const PhysicsTriggerPairs &active) : _active(active) {}

	bool observe(const core::DynamicArray<StaticCollider> &triggers, int id, const CollisionFilter &filter,
				 const math::Vec3f &from, const KinematicBody &body) {
		const math::Vec3f travel = body.position - from;
		math::AABB<float> sweep = body.bounds();
		sweep.accumulate(math::AABB<float>(sweep.mins() - travel, sweep.maxs() - travel));
		for (const StaticCollider &trigger : triggers) {
			if (_work == 0) {
				return false;
			}
			--_work;
			if (trigger.ownerId == id || !filter.canCollide(trigger.filter)) {
				continue;
			}
			const int triggerId = trigger.collision.physicsNodeId;
			const uint64_t pair = ((uint64_t)(uint32_t)triggerId << 32) | (uint32_t)id;
			if (!math::intersects(trigger.bounds, sweep)) {
				end(pair);
				continue;
			}
			const math::Vec3f localTravel = math::abs(math::Mat3f(trigger.collision.worldToModel) * travel);
			const float distance = core_max(localTravel.x, core_max(localTravel.y, localTravel.z));
			// shortcut: sample solved motion in voxel units until grazing contacts need exact sweeps.
			const double samples = core_max(1.0, math::ceil(distance / 0.25));
			if (!(samples <= (double)_work)) {
				return false;
			}
			_query.clear();
			_query.push_back(trigger.collision);
			KinematicBody sample = body;
			for (int i = 1; i <= (int)samples; ++i) {
				if (_work == 0) {
					return false;
				}
				--_work;
				sample.position = from + travel * ((float)i / (float)samples);
				const Physics physics(_work);
				const bool touching = physics.overlaps(_query, sample);
				if (physics.exhausted()) {
					return false;
				}
				_work -= physics.work();
				if (touching) {
					_seen.insert(pair);
					if (_active.insert(pair)) {
						_events.push_back({triggerId, id, true});
					}
				} else {
					end(pair);
				}
			}
		}
		return true;
	}

	void finish(PhysicsTriggerPairs &previous, core::DynamicArray<PhysicsTriggerEvent> &events) {
		for (const auto *pair : previous) {
			if (!_seen.has(pair->key)) {
				end(pair->key);
			}
		}
		previous = core::move(_active);
		events = core::move(_events);
	}
};

using MotionProbe = core::Function<bool(const math::Vec3f &, const KinematicBody &)>;

bool stepBody(KinematicBody &body, const CollisionNodes &colliders, const core::DynamicArray<KinematicBody *> &bodyColliders,
			  double seconds, float gravity, size_t &remainingWork, bool *impact = nullptr, const MotionProbe &observe = {}) {
	if (colliders.empty() && bodyColliders.empty()) {
		const math::Vec3f from = body.position;
		body.velocity.y = core_max(-MaxBodySpeed, body.velocity.y - gravity * (float)seconds);
		body.position += body.velocity * (float)seconds;
		body.collidedX = body.collidedY = body.collidedZ = false;
		body.supportId = InvalidNodeId;
		Physics(remainingWork, &bodyColliders).rotate(seconds, colliders, body);
		return !observe || observe(from, body);
	}

	const math::Vec3f gravityTravel(0.0f, gravity * (float)seconds, 0.0f);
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
		const math::Vec3f from = body.position;
		const bool wasGrounded = impact && body.isGrounded();
		const bool falling = body.velocity.y - gravity * (float)dt < 0.0f;
		physics.update(dt, colliders, body, gravity);
		const bool hit = impact && (body.collidedX || body.collidedZ || body.exchangedImpulse ||
									(body.collidedY && (!wasGrounded || !falling)));
		body.collidedY = falling && body.collidedY;
		body.velocity.y = core_max(-MaxBodySpeed, body.velocity.y);
		if (physics.exhausted() || physics.work() > remainingWork - filterWork) {
			return false;
		}
		if (observe && !observe(from, body)) {
			return false;
		}
		if (hit) {
			*impact = true;
			remainingWork -= filterWork + physics.work();
			return true;
		}
	}
	remainingWork -= filterWork + physics.work();
	if (math::length2(body.angularVelocity) >= math::epsilonSqf) {
		// The rotated box can reach beyond the last translational sweep.
		const Physics angularPhysics(remainingWork, &bodyColliders);
		angularPhysics.rotate(seconds, colliders, body);
		remainingWork -= angularPhysics.work();
		return !angularPhysics.exhausted() && (!observe || observe(body.position, body));
	}
	return true;
}

struct VoxelRun {
	math::Vec3i start;
	int length;
};

struct DetachedSection {
	voxel::Region region;
	size_t end;
};

// The mask contains only 0 (air or visited) and 1 (unvisited solid).
void markOccupied(const voxel::RawVolume &volume, core::Buffer<uint8_t> &occupied) {
	const voxel::Voxel *data = volume.readOnlyVoxels();
	if (!data) {
		const voxel::Region &region = volume.region();
		voxelutil::visitVolume(volume, [&](int x, int y, int z, const voxel::Voxel &) {
			occupied[region.index(x, y, z)] = 1;
		});
		return;
	}

	// All-zero blocks are air. Blocks containing flags still need a material test.
	static constexpr voxel::Voxel empty[256]{};
	for (size_t i = 0; i < occupied.size(); i += lengthof(empty)) {
		const size_t count = core_min(occupied.size() - i, lengthof(empty));
		if (core_memcmp(data + i, empty, count * sizeof(voxel::Voxel)) == 0) {
			continue;
		}
		for (size_t j = 0; j < count; ++j) {
			occupied[i + j] = voxel::isBlocked(data[i + j].getMaterial());
		}
	}
}

bool findDetachedSections(const voxel::RawVolume &volume, size_t maxPieces, int64_t maxVoxels, int &supportedHeight,
						  core::Buffer<VoxelRun> &runs, core::DynamicArray<DetachedSection> &parts) {
	const voxel::Region &region = volume.region();
	const math::Vec3i dims = region.getDimensionsInVoxels();
	const math::Vec3i lower = region.getLowerCorner();
	core::Buffer<uint8_t> occupied;
	if (const uint8_t *mask = volume.occupancy()) {
		// A completely solid volume has a path to the bottom from every voxel.
		if (!core::memchr_not(mask, 1, (size_t)region.voxels())) {
			supportedHeight = dims.y;
			return true;
		}
		occupied.append(mask, (size_t)region.voxels());
	} else {
		occupied.resize((size_t)region.voxels());
		markOccupied(volume, occupied);
	}

	// Claim an entire X run on discovery so it enters the flood fill only once.
	const auto addRun = [&](uint8_t *row, int x, int y, int z) {
		int first = x;
		while (first > 0 && row[first - 1]) {
			--first;
		}
		// Adjacent full rows form a single connected span within this Z slice.
		int limit = dims.x;
		if (first == 0 && volume.isContiguous() && region.stride() <= math::MaxInteger) {
			limit *= dims.y - y;
		}
		const uint8_t *air = (const uint8_t *)memchr(row + x, 0, limit - x);
		int stop = air ? (int)(air - row) : limit;
		if (stop > dims.x) {
			stop -= stop % dims.x;
		}
		core_memset(row + first, 0, stop - first);
		if (runs.size() == runs.capacity()) {
			runs.reserve(core_max((size_t)32, runs.capacity() * 2));
		}
		runs.push_back({{first, y, z}, stop - first});
		return stop;
	};
	// Only overlapping runs on the four adjacent rows share a face.
	const auto visitRow = [&](int y, int z, int x, int stop) {
		if (y < 0 || y >= dims.y || z < 0 || z >= dims.z) {
			return;
		}
		uint8_t *row = occupied.data() + z * region.stride() + (size_t)y * dims.x;
		while (x < stop) {
			const uint8_t *next = row[x] ? row + x : (const uint8_t *)memchr(row + x, 1, stop - x);
			if (!next) {
				break;
			}
			x = addRun(row, (int)(next - row), y, z);
		}
	};
	// Seed in ZYX order to keep the order of the returned node IDs stable.
	size_t cursor = 0;
	while (cursor < occupied.size()) {
		uint8_t *seed = (uint8_t *)memchr(occupied.data() + cursor, 1, occupied.size() - cursor);
		if (!seed) {
			break;
		}
		cursor = (size_t)(seed - occupied.data());
		const math::Vec3i start = region.fromIndex(cursor) - lower;
		const size_t begin = runs.size();
		cursor += addRun(seed - start.x, start.x, start.y, start.z) - start.x;
		math::Vec3i mins = start;
		math::Vec3i maxs = start;
		for (size_t i = begin; i < runs.size(); ++i) {
			const math::Vec3i p = runs[i].start;
			const int stop = core_min(dims.x, p.x + runs[i].length);
			const int lastY = runs[i].length <= dims.x ? p.y : p.y + runs[i].length / dims.x - 1;
			mins = math::min(mins, p);
			maxs = math::max(maxs, math::Vec3i(stop - 1, lastY, p.z));
			visitRow(p.y - 1, p.z, p.x, stop);
			visitRow(lastY + 1, p.z, p.x, stop);
			for (int y = p.y; y <= lastY; ++y) {
				visitRow(y, p.z - 1, p.x, stop);
				visitRow(y, p.z + 1, p.x, stop);
			}
		}
		if (mins.y == 0) {
			supportedHeight = core_max(supportedHeight, maxs.y + 1);
			runs.resize(begin);
			continue;
		}
		const voxel::Region crop(lower + mins, lower + maxs);
		if (parts.size() >= maxPieces || crop.voxels() > maxVoxels) {
			return false;
		}
		maxVoxels -= crop.voxels();
		parts.push_back({crop, runs.size()});
	}
	return true;
}

} // namespace

void ScenePhysics::setEnabled(bool enabled) {
	if (_simulationEnabled != enabled) {
		_simulationEnabled = enabled;
		reset();
	}
}

const KinematicBody *ScenePhysics::body(int nodeId) const {
	const auto body = _simulationBodies.find(nodeId);
	if (body == _simulationBodies.end() || !_graph.hasNode(nodeId) ||
		_graph.node(nodeId).physicsBodyType() != PhysicsBodyType::Kinematic) {
		return nullptr;
	}
	return &body->value;
}

bool ScenePhysics::applyImpulse(int nodeId, const math::Vec3f &impulse) {
	auto body = _simulationBodies.find(nodeId);
	const math::Vec3f speedLimit(MaxBodySpeed);
	if (body == _simulationBodies.end() || !_graph.hasNode(nodeId) ||
		_graph.node(nodeId).physicsBodyType() != PhysicsBodyType::Kinematic ||
		!math::all(math::lessThanEqual(math::abs(impulse), speedLimit))) {
		return false;
	}
	body->value.mass = _graph.node(nodeId).physicsMass();
	body->value.applyImpulse(impulse);
	body->value.velocity = math::clamp(body->value.velocity, -speedLimit, speedLimit);
	return true;
}

bool ScenePhysics::resetBody(int nodeId, const math::Vec3f &worldOrigin, const math::Quatf *orientation,
							 const math::Vec3f &velocity, const math::Vec3f &angularVelocity) {
	const decltype(_simulationBodies)::iterator bodyIter = _simulationBodies.find(nodeId);
	const math::Vec3f limit(MaxStartCoordinate);
	const float angularSpeed = math::length(angularVelocity);
	if (bodyIter == _simulationBodies.end() || !_graph.hasNode(nodeId) ||
		_graph.node(nodeId).physicsBodyType() != PhysicsBodyType::Kinematic ||
		!math::all(math::lessThanEqual(math::abs(worldOrigin), limit)) ||
		!math::all(math::lessThanEqual(math::abs(velocity), math::Vec3f(MaxBodySpeed))) ||
		!(angularSpeed <= KinematicBody::MaxAngularSpeed + math::epsilonf * KinematicBody::MaxAngularSpeed)) {
		return false;
	}
	KinematicBody &body = bodyIter->value;
	KinematicBody reset = body;
	if (orientation) {
		if (!(math::abs(math::dot(*orientation, *orientation) - 1.0f) <= 0.0001f)) {
			return false;
		}
		reset.setRotation(*orientation);
	}
	reset.position = worldOrigin + reset.rotation * reset.originToCenter - math::Vec3f(0.0f, reset.extents.y * 0.5f, 0.0f);
	if (!math::all(math::lessThanEqual(math::abs(reset.position), limit))) {
		return false;
	}
	const bool moved = body.position != reset.position || body.rotation != reset.rotation;
	reset.velocity = velocity;
	reset.angularVelocity = angularVelocity;
	reset.contactPoint = math::Vec3f(0.0f);
	reset.collidedX = reset.collidedY = reset.collidedZ = false;
	reset.exchangedImpulse = false;
	reset.supportId = InvalidNodeId;
	reset.supportVoxel = math::Vec3i(0);
	reset.supportRevision = 0;
	reset.wake();
	body = reset;
	if (moved) {
		++_simulationTransformRevision;
		_graph.invalidateFrameTransformCache(nodeId);
	}
	return true;
}

void ScenePhysics::reset() {
	_staticPhysicsTransforms.clear();
	_triggerPairs.clear();
	_triggerEvents.clear();
	if (!_simulationBodies.empty()) {
		_simulationBodies.clear();
		++_simulationTransformRevision;
		_graph.invalidateFrameTransformCache(InvalidNodeId);
	}
	++_simulationRevision;
}

bool ScenePhysics::detachUnsupported(int nodeId, core::DynamicArray<int> &pieces, size_t maxPieces, int64_t maxVoxels) {
	pieces.clear();
	if (!_graph.hasNode(nodeId)) {
		return false;
	}
	SceneGraphNode &source = _graph.node(nodeId);
	math::AABB<float> bounds;
	if (!source.isModelNode() || source.locked() || source.physicsBodyType() != PhysicsBodyType::Static ||
		!source.collisionEnabled() || source.physicsColliderBounds(bounds) || _graph.isReferenced(nodeId)) {
		return false;
	}
	voxel::RawVolume *volume = source.volume();
	if (!volume || !volume->valid()) {
		return false;
	}
	const voxel::Region &region = volume->region();
	if (region.voxels() > maxVoxels || math::any(math::equal(region.getUpperCorner(), math::Vec3i(math::MaxInteger)))) {
		return false;
	}
	maxVoxels -= region.voxels();

	core::Buffer<VoxelRun> runs;
	core::DynamicArray<DetachedSection> parts;
	int supportedHeight = 0;
	if (!findDetachedSections(*volume, maxPieces, maxVoxels, supportedHeight, runs, parts)) {
		return false;
	}

	const math::Vec3i dims = region.getDimensionsInVoxels();
	const math::Vec3i lower = region.getLowerCorner();
	const voxel::Voxel *data = volume->readOnlyVoxels();
	const auto rollback = [&]() {
		for (int added : pieces) {
			_graph.removeNode(added, false);
		}
		pieces.clear();
		return false;
	};
	size_t offset = 0;
	for (const DetachedSection &part : parts) {
		const math::Vec3i origin = part.region.getLowerCorner();
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.createVolume(voxel::Region::fromSize(part.region.getDimensionsInVoxels()));
		voxel::RawVolume *target = node.volume();
		if (!target || !target->valid()) {
			return rollback();
		}
		voxel::Voxel *dest = target->linearVoxels();
		for (; offset < part.end; ++offset) {
			const VoxelRun &run = runs[offset];
			const math::Vec3i pos = lower + run.start;
			if (data && dest) {
				core_memcpy((void *)(dest + target->region().index(pos - origin)), data + region.index(pos),
							run.length * sizeof(voxel::Voxel));
			} else {
				math::Vec3i p = pos;
				for (int x = 0; x < run.length; ++x) {
					if (!target->setVoxel(p - origin, volume->voxel(p))) {
						return rollback();
					}
					if (++p.x > region.getUpperX()) {
						p.x = lower.x;
						++p.y;
					}
				}
			}
		}
		node.setPalette(source.palette());
		if (source.hasNormalPalette()) {
			node.setNormalPalette(source.normalPalette());
		}
		node.setOpacity(source.opacity());
		node.setPhysicsBodyType(PhysicsBodyType::Kinematic);
		node.setProperty(PropPhysicsStepUp, "false");
		// Children inherit the parent's transform, but not its model pivot.
		node.setAnimation(_graph.activeAnimation());
		node.setTranslation(math::Vec3f(origin) - source.pivot() * math::Vec3f(dims));
		const int id = _graph.emplace(core::move(node), nodeId);
		if (id == InvalidNodeId) {
			return rollback();
		}
		pieces.push_back(id);
	}
	_graph.updateNodeTransforms(pieces.data(), pieces.size(), false, false);
	for (const VoxelRun &run : runs) {
		const math::Vec3i pos = lower + run.start;
		if (data) {
			volume->clearVoxels(region.index(pos), run.length);
		} else {
			volume->setVoxelsRow(pos.x, pos.y, pos.z, run.length, voxel::Voxel());
		}
	}
	volume->setOccupiedHeight(supportedHeight);
	return true;
}

void ScenePhysics::syncBodies(FrameIndex frame) {
	core::DynamicArray<int> removed;
	for (const auto *entry : _simulationBodies) {
		const auto node = _graph.nodes().find(entry->key);
		if (node == _graph.nodes().end() || node->value.physicsBodyType() != PhysicsBodyType::Kinematic ||
			!node->value.isAnyModelNode()) {
			removed.push_back(entry->key);
		}
	}
	if (!removed.empty()) {
		for (int id : removed) {
			_simulationBodies.remove(id);
		}
		++_simulationTransformRevision;
		_graph.invalidateFrameTransformCache(InvalidNodeId);
	}
	core::DynamicMap<const voxel::RawVolume *, voxel::Region, 251> modelBounds;
	for (const auto *entry : _graph.nodes()) {
		const SceneGraphNode &node = entry->value;
		if (node.physicsBodyType() != PhysicsBodyType::Kinematic || !node.isAnyModelNode()) {
			continue;
		}
		math::AABB<float> customBounds(math::Vec3f(0.0f), math::Vec3f(0.0f));
		const bool custom = node.physicsColliderBounds(customBounds);
		auto active = _simulationBodies.find(node.id());
		if (active != _simulationBodies.end() && active->value.customBounds == customBounds) {
			continue;
		}
		const voxel::RawVolume *volume = _graph.resolveVolume(node);
		if (!volume || !volume->valid()) {
			continue;
		}
		const voxel::Region &region = volume->region();
		voxel::Region solidRegion = region;
		if (!custom && region.voxels() > 1 && !modelBounds.get(volume, solidRegion)) {
			math::Vec3i mins, maxs;
			if (voxelutil::computeSolidBounds(volume, mins, maxs)) {
				solidRegion = voxel::Region(mins, maxs);
			}
			modelBounds.put(volume, solidRegion);
		}
		KinematicBody body;
		body.customBounds = customBounds;
		const math::AABB<float> bounds = custom ? customBounds : toAABB(solidRegion);
		if (!fitBody(node, _graph.transformForFrame(node, frame), region, bounds, body)) {
			continue;
		}
		if (active == _simulationBodies.end()) {
			_simulationBodies.emplace(node.id(), core::move(body));
		} else {
			// Resize around the simulated model origin without restarting motion.
			body.initialRotation = active->value.initialRotation;
			body.velocity = active->value.velocity;
			body.angularVelocity = active->value.angularVelocity;
			active->value = body;
		}
	}
}

bool ScenePhysics::bodyForFrame(const SceneGraphNode &node, FrameIndex frame, KinematicBody &result,
								size_t *remainingWork) const {
	if (const KinematicBody *active = body(node.id())) {
		result = *active;
	} else {
		const voxel::RawVolume *volume = _graph.solidQueryVolume(node, frame);
		if (!volume || (remainingWork && (size_t)volume->region().voxels() > *remainingWork)) {
			return false;
		}
		const voxel::Region &region = volume->region();
		result = KinematicBody{};
		math::AABB<float> bounds;
		if (!node.physicsColliderBounds(bounds)) {
			math::Vec3i mins, maxs;
			if (remainingWork) {
				*remainingWork -= (size_t)region.voxels();
			}
			bounds = toAABB(voxelutil::computeSolidBounds(volume, mins, maxs) ? voxel::Region(mins, maxs) : region);
		}
		if (!fitBody(node, _graph.transformForFrame(node, frame), region, bounds, result)) {
			return false;
		}
		// Replicas have a sampled pose in place of a simulated support contact.
		result.collidedY = true;
	}
	updateBodySettings(result, node);
	return true;
}

bool ScenePhysics::traceImpulse(int nodeId, FrameIndex frame, const math::Vec3f &impulse, int steps,
								core::DynamicArray<math::Vec3f> &points, size_t &remainingWork) const {
	if (!_graph.hasNode(nodeId) || !math::all(math::lessThanEqual(math::abs(impulse), math::Vec3f(MaxBodySpeed)))) {
		return false;
	}
	const SceneGraphNode &node = _graph.node(nodeId);
	KinematicBody predicted;
	if (!bodyForFrame(node, frame, predicted, &remainingWork)) {
		return false;
	}
	predicted.exchangedImpulse = false;
	predicted.applyImpulse(impulse);
	const math::Vec3f speedLimit(MaxBodySpeed);
	predicted.velocity = math::clamp(predicted.velocity, -speedLimit, speedLimit);
	points.push_back(predicted.modelOrigin());

	const CollisionFilter filter(node);
	core::DynamicArray<StaticCollider> statics;
	for (const auto *entry : _graph.nodes()) {
		if (remainingWork == 0) {
			return false;
		}
		--remainingWork;
		const SceneGraphNode &model = entry->value;
		if (model.id() == nodeId || model.physicsBodyType() != PhysicsBodyType::Static) {
			continue;
		}
		const CollisionFilter otherFilter(model);
		if (!filter.canCollide(otherFilter)) {
			continue;
		}
		const SceneGraphNode *owner = _graph.parentNode(model);
		while (owner && owner->id() != nodeId && !body(owner->id())) {
			owner = _graph.parentNode(*owner);
		}
		math::Mat4f modelToWorld;
		const voxel::RawVolume *volume = staticVolume(_graph, model, frame, modelToWorld);
		if (!volume || (owner && owner->id() == nodeId)) {
			continue;
		}
		const auto cached = _staticPhysicsTransforms.find(model.id());
		const bool unchanged = cached != _staticPhysicsTransforms.end() && cached->value.modelToWorld == modelToWorld;
		math::Mat4f worldToModel;
		if (unchanged) {
			worldToModel = cached->value.worldToModel;
		} else if (!inverseCollisionTransform(modelToWorld, worldToModel)) {
			continue;
		}
		CollisionNode collider(volume, worldToModel);
		collider.physicsNodeId = model.id();
		collider.physicsRevision = unchanged ? cached->value.revision : 0;
		statics.push_back({collider, worldBounds(toAABB(volume->region()), modelToWorld), InvalidNodeId, otherFilter});
	}
	core::DynamicArray<KinematicBody> bodies;
	for (const auto *entry : _simulationBodies) {
		if (remainingWork == 0) {
			return false;
		}
		--remainingWork;
		const SceneGraphNode &other = _graph.node(entry->key);
		if (entry->key != nodeId && filter.canCollide(CollisionFilter(other)) &&
			_graph.solidQueryVolume(other, frame)) {
			bodies.push_back(entry->value);
		}
	}

	constexpr double Step = 1.0 / 60.0;
	constexpr int SampleInterval = 4;
	const float gravity = sceneGravity(_graph);
	const float radius = math::length(predicted.halfExtents);
	const float smallestHalf = core_min(predicted.halfExtents.x, core_min(predicted.halfExtents.y, predicted.halfExtents.z));
	const math::Vec3f reach(MaxBodySpeed * (float)Step + 2.0f * radius - smallestHalf + 4.0f * math::epsilonf);
	CollisionNodes nearbyStatic;
	core::DynamicArray<KinematicBody *> nearbyBodies;
	for (int i = 1; i <= steps; ++i) {
		const size_t visits = 1 + statics.size() + bodies.size();
		if (remainingWork < visits) {
			break;
		}
		remainingWork -= visits;
		const math::Vec3f mins = predicted.position - reach;
		const math::Vec3f maxs = predicted.position + reach;
		nearbyStatic.clear();
		nearbyBodies.clear();
		for (const StaticCollider &collider : statics) {
			if (overlapsHorizontally(collider.bounds, mins, maxs)) {
				nearbyStatic.push_back(collider.collision);
			}
		}
		for (KinematicBody &other : bodies) {
			if (overlapsHorizontally(other.bounds(), mins, maxs)) {
				nearbyBodies.push_back(&other);
			}
		}
		bool impact = false;
		if (!stepBody(predicted, nearbyStatic, nearbyBodies, Step, gravity, remainingWork, &impact)) {
			break;
		}
		if (impact || i % SampleInterval == 0 || i == steps) {
			points.push_back(predicted.modelOrigin());
		}
		if (impact) {
			break;
		}
	}
	return true;
}

bool ScenePhysics::step(FrameIndex frame, double dt) {
	TriggerStep triggerStep(_triggerPairs);
	if (_simulationBodies.empty()) {
		triggerStep.finish(_triggerPairs, _triggerEvents);
		return true;
	}
	const float gravity = sceneGravity(_graph);
	core::DynamicArray<StaticCollider> staticColliders;
	core::DynamicArray<StaticCollider> triggers;
	core::DynamicMap<int, size_t> staticIndex;
	for (const auto *entry : _graph.nodes()) {
		const SceneGraphNode &model = entry->value;
		const PhysicsBodyType type = model.physicsBodyType();
		if (type != PhysicsBodyType::Static && type != PhysicsBodyType::Trigger) {
			continue;
		}
		math::Mat4f modelToWorld;
		const voxel::RawVolume *volume = staticVolume(_graph, model, frame, modelToWorld);
		if (!volume) {
			continue;
		}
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
		const SceneGraphNode *owner = _graph.parentNode(model);
		while (owner && _simulationBodies.find(owner->id()) == _simulationBodies.end()) {
			owner = _graph.parentNode(*owner);
		}
		CollisionNode collider(volume, cached->value.worldToModel);
		collider.physicsNodeId = model.id();
		collider.physicsRevision = cached->value.revision;
		const StaticCollider entryCollider{collider, worldBounds(toAABB(volume->region()), modelToWorld),
										   owner ? owner->id() : InvalidNodeId, CollisionFilter(model)};
		if (type == PhysicsBodyType::Trigger) {
			triggers.push_back(entryCollider);
		} else {
			// Check the first collider directly so a single static model needs no index allocation.
			if (!staticColliders.empty()) {
				staticIndex.put(model.id(), staticColliders.size());
			}
			staticColliders.push_back(entryCollider);
		}
	}

	struct PendingBody {
		const SceneGraphNode *node;
		KinematicBody *original;
		KinematicBody body;
		float radius;
		CollisionFilter filter;
		PendingBody *nextInCell = nullptr;
		bool solid = false;
	};
	struct Cell {
		PendingBody *first;
		PendingBody *last;
	};
	core::DynamicArray<PendingBody, 1> next;
	next.reserve(_simulationBodies.size());
	bool awake = false;
	for (auto *entry : _simulationBodies) {
		const SceneGraphNode &model = _graph.node(entry->key);
		const float radius = math::length(entry->value.halfExtents);
		const CollisionFilter filter(model);
		next.push_back({&model, &entry->value, entry->value, radius, filter});
		KinematicBody &body = next.back().body;
		body.exchangedImpulse = false;
		updateBodySettings(body, model);
		if (body.sleeping) {
			const StaticCollider *support = nullptr;
			if (!staticColliders.empty() && staticColliders.front().collision.physicsNodeId == body.supportId) {
				support = &staticColliders.front();
			} else if (const auto it = staticIndex.find(body.supportId); it != staticIndex.end()) {
				support = &staticColliders[it->value];
			}
			if (!support) {
				body.wake();
			} else {
				const CollisionNode &collider = support->collision;
				if (!filter.canCollide(support->filter) || collider.physicsRevision != body.supportRevision ||
					!collider.containsPoint(body.supportVoxel) ||
					!voxel::isBlocked(collider.volume->voxel(body.supportVoxel).getMaterial())) {
					body.wake();
				}
			}
		}

		awake |= !body.sleeping;
	}

	// Sleeping bodies are still candidates for moving bodies and triggers.
	core::DynamicMap<uint64_t, Cell, 1021> cells;
	float largestRadius = 0.0f;
	const bool buildGrid = awake && next.size() > 1;
	if (buildGrid || !triggers.empty()) {
		for (PendingBody &pending : next) {
			pending.solid = _graph.solidQueryVolume(*pending.node, frame) != nullptr;
			if (!buildGrid || !pending.solid) {
				continue;
			}
			const KinematicBody &body = pending.body;
			largestRadius = core_max(largestRadius, pending.radius);
			const uint64_t key = cellKey(cellCoordinate(body.position.x), cellCoordinate(body.position.z));
			// Link in solver order without allocating a separate array for every cell.
			const auto cell = cells.find(key);
			if (cell == cells.end()) {
				cells.emplace(key, Cell{&pending, &pending});
			} else {
				cell->value.last->nextInCell = &pending;
				cell->value.last = &pending;
			}
		}
	}

	// Solve against the latest pending positions without publishing a partial step.
	size_t remainingWork = MaxPhysicsWork;
	CollisionNodes nearbyStatic;
	if (staticColliders.size() <= 4) {
		nearbyStatic.setIncrease(4);
	}
	core::DynamicArray<KinematicBody *> nearbyBodies;
	for (PendingBody &pending : next) {
		KinematicBody &body = pending.body;
		MotionProbe observe;
		if (!triggers.empty() && pending.solid) {
			observe = MotionProbe([&](const math::Vec3f &from, const KinematicBody &current) {
				return triggerStep.observe(triggers, pending.node->id(), pending.filter, from, current);
			});
			if (!observe(body.position, body)) {
				return false;
			}
		}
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
			if (collider.ownerId != pending.node->id() && pending.filter.canCollide(collider.filter) &&
				overlapsHorizontally(collider.bounds, mins, maxs)) {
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
			for (PendingBody *other = cell.first; other; other = other->nextInCell) {
				if (remainingWork == 0) {
					return false;
				}
				--remainingWork;
				if (&pending != other && pending.filter.canCollide(other->filter) &&
					overlapsHorizontally(other->body.bounds(), mins, maxs)) {
					nearbyBodies.push_back(&other->body);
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
		if (!stepBody(body, nearbyStatic, nearbyBodies, dt, gravity, remainingWork, nullptr, observe)) {
			return false;
		}
		updateSleeping(body, (float)dt);
	}
	triggerStep.finish(_triggerPairs, _triggerEvents);
	bool moved = false;
	for (const PendingBody &pending : next) {
		KinematicBody &original = *pending.original;
		moved |= original.position != pending.body.position || original.rotation != pending.body.rotation;
		original = pending.body;
	}
	if (moved) {
		++_simulationTransformRevision;
		_graph.invalidateFrameTransformCache(InvalidNodeId);
	}
	return true;
}

} // namespace scenegraph
