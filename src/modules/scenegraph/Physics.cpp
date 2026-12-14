/**
 * @file
 */

#include "Physics.h"
#include "core/TraceScoped.h"
#include "math/Axis.h"
#include "scenegraph/FrameTransform.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNode.h"
#include "voxel/RawVolume.h"
#include "voxel/Voxel.h"
#include "math/Mat3f.h"
#include "math/Mat4Ops.h"
#include "math/QuatOps.h"
#include "math/Vec3i.h"
#include "math/Vec3f.h"
#include "math/Vec2f.h"
#include "math/Scalar.h"
#include <limits.h>

namespace scenegraph {

namespace {

constexpr float MinBounceSpeed = 1.0f;
constexpr float MaxAngularSpeed = 30.0f;
constexpr math::Vec3f BodyHalfExtents(KinematicBody::DefaultExtents.x, KinematicBody::DefaultExtents.y * 0.5f,
									 KinematicBody::DefaultExtents.z);

bool hasHorizontalVoxelFaces(const math::Mat4f &worldToModel) {
	return worldToModel[0].y == 0.0f && worldToModel[2].y == 0.0f &&
		   worldToModel[1].x == 0.0f && worldToModel[1].z == 0.0f;
}

math::Vec3f groundContactArm(const math::Quatf &rotation) {
	const math::Mat3f axes = math::mat3_cast(rotation);
	// Blend across nearly flat faces so the support point does not jump from edge to edge.
	constexpr float FaceBlend = 0.05f;
	const math::Vec3f weights = math::clamp(math::Vec3f(axes[0].y, axes[1].y, axes[2].y) / FaceBlend,
										   math::Vec3f(-1.0f), math::Vec3f(1.0f));
	return axes * (-BodyHalfExtents * weights);
}


void applyTorque(KinematicBody &body, const math::Vec3f &arm, const math::Vec3f &impulse) {
	body.angularVelocity += body.inverseInertia(math::cross(arm, impulse));
	const float speed = math::length(body.angularVelocity);
	if (speed > MaxAngularSpeed) {
		body.angularVelocity *= MaxAngularSpeed / speed;
	}
}

void exchangeImpulse(KinematicBody &body, KinematicBody &other, const math::Vec3f &normal) {
	const math::AABB<float> a = body.bounds();
	const math::AABB<float> b = other.bounds();
	const math::Vec3f point = (math::max(a.mins(), b.mins()) + math::min(a.maxs(), b.maxs())) * 0.5f;
	const math::Vec3f arm = point - body.center();
	const math::Vec3f otherArm = point - other.center();
	const math::Vec3f contactVelocity = body.velocity + math::cross(body.angularVelocity, arm);
	const math::Vec3f otherVelocity = other.velocity + math::cross(other.angularVelocity, otherArm);
	const float closingSpeed = math::dot(otherVelocity - contactVelocity, normal);
	if (closingSpeed <= math::epsilonf) {
		return;
	}
	const float restitution = closingSpeed >= MinBounceSpeed ? core_min(body.restitution, other.restitution) : 0.0f;
	const math::Vec3f twist = math::cross(arm, normal);
	const math::Vec3f otherTwist = math::cross(otherArm, normal);
	const float inverseMass = 1.0f / body.mass + 1.0f / other.mass +
		math::dot(twist, body.inverseInertia(twist)) + math::dot(otherTwist, other.inverseInertia(otherTwist));
	const math::Vec3f impulse = normal * ((1.0f + restitution) * closingSpeed / inverseMass);
	body.applyImpulse(impulse);
	other.applyImpulse(-impulse);
	const math::Vec3f speedLimit(KinematicBody::MaxSpeed);
	body.velocity = math::clamp(body.velocity, -speedLimit, speedLimit);
	other.velocity = math::clamp(other.velocity, -speedLimit, speedLimit);
	applyTorque(body, arm, impulse);
	applyTorque(other, otherArm, -impulse);
}

bool reusesSupport(const KinematicBody &body, const CollisionNode &collider, const math::Vec3i &voxel) {
	if (body.supportId < 0 || body.supportId != collider.physicsNodeId || body.supportRevision != collider.physicsRevision ||
		body.supportVoxel.y != voxel.y) {
		return false;
	}
	const math::Mat4f &matrix = collider.worldToModel;
	if (!hasHorizontalVoxelFaces(matrix)) {
		return false;
	}
	const float scale = matrix[1].y;
	const float face = (float)voxel.y + (scale > 0.0f ? 1.0f : 0.0f);
	const float footY = scale * body.position.y + matrix[3].y;
	constexpr float MaxGap = 0.0001f;
	return math::abs(footY - face) <= math::abs(scale) * MaxGap;
}

} // namespace

void KinematicBody::setRotation(const math::Quatf &orientation) {
	rotation = orientation;
	const math::Mat3f axes = math::mat3_cast(rotation);
	const math::Vec3f rotated = math::abs(axes[0]) * BodyHalfExtents.x + math::abs(axes[1]) * BodyHalfExtents.y +
							   math::abs(axes[2]) * BodyHalfExtents.z;
	extents = math::Vec3f(rotated.x, rotated.y * 2.0f, rotated.z);
}

math::Vec3f KinematicBody::inverseInertia(const math::Vec3f &torque) const {
	constexpr math::Vec3f dimensions(DefaultExtents.x * 2.0f, DefaultExtents.y, DefaultExtents.z * 2.0f);
	constexpr math::Vec3f squared = dimensions * dimensions;
	constexpr math::Vec3f inertia(squared.y + squared.z, squared.x + squared.z, squared.x + squared.y);
	const math::Vec3f localTorque = math::conjugate(rotation) * torque;
	return rotation * (localTorque * (12.0f / mass) / inertia);
}

bool Physics::consumeWork() const {
	if (_work == _workLimit) {
		_exhausted = true;
		return false;
	}
	++_work;
	return true;
}

void Physics::binarySearch(const CollisionNodes &nodes, KinematicBody &body, int axisIdx, float low, float high,
						   Hit &hit) const {
	core_trace_scoped(BinarySearch);
	for (int i = 0; i < 10; ++i) {
		if (math::abs(high - low) < math::epsilonf) {
			// We have converged to a solution.
			break;
		}
		const float mid = 0.5f * (low + high);
		math::Vec3f pos = body.position;
		pos[axisIdx] = mid;

		Hit probe;
		if (checkCollision(nodes, pos, body, &probe)) {
			// Collision at the midpoint, so the actual collision is between low and mid.
			high = mid;
			hit = probe;
		} else {
			// No collision at the midpoint, so the actual collision is between mid and high.
			low = mid;
		}
	}
	// Move the body to the last known non-colliding position.
	body.position[axisIdx] = low;
	body.contactPoint[axisIdx] = high;
}

bool Physics::checkCollisionOnAxis(const CollisionNodes &nodes, KinematicBody &body, const math::Vec3f &nextPos,
								   math::Axis axis, bool wasGrounded) const {
	core_trace_scoped(CheckCollisionOnAxis);
	const int axisIdx = math::getIndexForAxis(axis);
	const float targetPos = nextPos[axisIdx];
	const float curPos = body.position[axisIdx];
	const float length = targetPos - curPos;
	const float distance = math::abs(length);
	// If there is no movement on this axis, there is no collision to check.
	if (distance < math::epsilonf) {
		if (axis == math::Axis::Y) {
			body.supportId = -1;
		}
		return false;
	}

	// Test if we can move to the target position without a collision.
	math::Vec3f pos = body.position;
	pos[axisIdx] = targetPos;

	Hit hit;
	if (!checkCollision(nodes, pos, body, &hit)) {
		if (axis == math::Axis::Y) {
			body.supportId = -1;
		}
		// No collision, so we can move the body to the target position.
		body.position[axisIdx] = targetPos;
		// we still need this for the contact point - but this is meaningless if there was no collision on any of the other axes
		body.contactPoint[axisIdx] = targetPos;
		return false;
	}

	const float speed = body.velocity[axisIdx];
	// The overlap probe already verified that the same horizontal support plane still blocks the body.
	if (wasGrounded && speed < 0.0f && speed > -MinBounceSpeed && hit.voxelCollider &&
		reusesSupport(body, *hit.voxelCollider, hit.voxel)) {
		body.contactPoint[axisIdx] = targetPos;
	} else {
		binarySearch(nodes, body, axisIdx, curPos, targetPos, hit);
	}
	if (axis == math::Axis::Y) {
		body.supportId = -1;
	}
	if (hit.body) {
		math::Vec3f normal(0.0f);
		normal[axisIdx] = length > 0.0f ? -1.0f : 1.0f;
		exchangeImpulse(body, *hit.body, normal);
		return true;
	}

	// Suppress rebounds at resting contact speeds.
	body.velocity[axisIdx] = math::abs(speed) >= MinBounceSpeed ? -speed * body.restitution : 0.0f;
	if (_bodyColliders && hit.voxelCollider) {
		const CollisionNode &collider = *hit.voxelCollider;
		if (axis == math::Axis::Y && speed < 0.0f) {
			body.supportId = collider.physicsNodeId;
			body.supportVoxel = hit.voxel;
			body.supportRevision = collider.physicsRevision;
		}
		math::Vec3f impulse(0.0f);
		impulse[axisIdx] = (body.velocity[axisIdx] - speed) * body.mass;
		if (axis == math::Axis::Y && speed < 0.0f && body.rotation != math::Quatf::identity() &&
			hasHorizontalVoxelFaces(collider.worldToModel)) {
			// A tilted box is supported at its lower edge, even after its linear velocity stops.
			applyTorque(body, groundContactArm(body.rotation), impulse);
		} else if (math::abs(speed) >= MinBounceSpeed || axis != math::Axis::Y) {
			const math::Vec3f center = body.center();
			const math::Vec3f mins(hit.voxel);
			const math::Vec3f localHit = math::clamp(collider.calcModelSpace(center), mins, mins + 1.0f);
			const math::Vec3f point(math::inverse(collider.worldToModel) * math::Vec4f(localHit, 1.0f));
			if (math::all(math::isfinite(point))) {
				applyTorque(body, point - center, impulse);
			}
		}
	}
	return true;
}

bool Physics::checkCollision(const CollisionNodes &nodes, const math::Vec3f &nextBodyPos,
							 const KinematicBody &body, Hit *hit) const {
	core_trace_scoped(CheckCollision);
	const float epsilon = math::epsilonf;
	const math::Vec3f &extents = body.extents;
	const math::Vec3f lower = nextBodyPos - math::Vec3f(extents.x + epsilon, epsilon, extents.z + epsilon);
	const math::Vec3f upper = nextBodyPos + extents;
	if (_bodyColliders) {
		const math::AABB<float> bounds(lower, upper);
		for (KinematicBody *other : *_bodyColliders) {
			if (!consumeWork()) {
				return true;
			}
			if (math::intersects(bounds, other->bounds())) {
				if (hit) {
					hit->body = other;
				}
				return true;
			}
		}
	}
	const math::Vec3f half = (upper - lower) * 0.5f;
	for (const CollisionNode &node : nodes) {
		if (!consumeWork()) {
			return true;
		}
		if (!node.volume) {
			continue;
		}
		const voxel::Region &region = node.volume->region();
		// Transform the entire body AABB, including scale and rotation of the voxel model.
		const math::Vec3f center = node.calcModelSpace((lower + upper) * 0.5f);
		const math::Vec3f modelHalf = node.absoluteLinear * half;
		const math::Vec3f lowerCell = math::floor(center - modelHalf);
		const math::Vec3f upperCell = math::floor(center + modelHalf);
		// Animated transforms can send a query outside the integer voxel grid.
		if (!math::all(math::greaterThan(lowerCell, math::Vec3f((float)INT_MIN))) ||
			!math::all(math::lessThan(upperCell, math::Vec3f((float)INT_MAX)))) {
			continue;
		}
		const math::Vec3i mins = math::max(math::Vec3i(lowerCell), region.getLowerCorner());
		const math::Vec3i maxs = math::min(math::Vec3i(upperCell), region.getUpperCorner());
		if (math::any(math::greaterThan(mins, maxs))) {
			continue;
		}

		// Create a sampler for the volume of the collision node.
		voxel::RawVolume::Sampler sampler(node.volume);
		sampler.setPosition(mins);
		// Iterate over all voxels in the AABB and check for collision.
		for (int z = mins.z; z <= maxs.z; z++) {
			voxel::RawVolume::Sampler sampler2 = sampler;
			for (int y = mins.y; y <= maxs.y; y++) {
				voxel::RawVolume::Sampler sampler3 = sampler2;
				for (int x = mins.x; x <= maxs.x; x++) {
					if (!consumeWork()) {
						return true;
					}
					if (voxel::isBlocked(sampler3.voxel().getMaterial())) {
						if (hit) {
							hit->voxelCollider = &node;
							hit->voxel = math::Vec3i(x, y, z);
						}
						return true;
					}
					sampler3.movePositiveX();
				}
				sampler2.movePositiveY();
			}
			sampler.movePositiveZ();
		}
	}
	return false;
}

void Physics::applyFriction(KinematicBody &body, double deltaSeconds) const {
	// If the body is on the ground, apply friction.
	const float decay = math::pow(body.frictionDecay, (float)deltaSeconds);
	body.velocity.x *= decay;
	body.velocity.z *= decay;

	if (math::abs(body.velocity.x) < 0.01f) {
		body.velocity.x = 0.0f;
	}
	if (math::abs(body.velocity.z) < 0.01f) {
		body.velocity.z = 0.0f;
	}
}

bool Physics::tryStepUp(const CollisionNodes &nodes, KinematicBody &body, const math::Vec3f &desiredHorizontalPos) const {
	core_trace_scoped(TryStepUp);
	// Check if there's horizontal movement being attempted
	const math::Vec2f horizontalDelta(desiredHorizontalPos.x - body.position.x, desiredHorizontalPos.z - body.position.z);
	const float horizontalDistance = math::length(horizontalDelta);
	if (horizontalDistance < math::epsilonf) {
		return false;
	}

	const float maxStepHeight = body.extents.y;
	constexpr float stepIncrement = 0.1f;
	const int maxSteps = static_cast<int>(math::ceil(maxStepHeight / stepIncrement));

	for (int i = 1; i <= maxSteps; ++i) {
		const float testStepHeight = i * stepIncrement;

		math::Vec3f testPos = body.position;
		testPos.y += testStepHeight;
		testPos.x = desiredHorizontalPos.x;
		testPos.z = desiredHorizontalPos.z;

		if (!checkCollision(nodes, testPos, body)) {
			bool foundGround = false;
			for (float groundCheckDelta = 0.1f; groundCheckDelta <= testStepHeight + 0.5f; groundCheckDelta += 0.1f) {
				math::Vec3f groundCheckPos = testPos;
				groundCheckPos.y -= groundCheckDelta;

				if (checkCollision(nodes, groundCheckPos, body)) {
					foundGround = true;
					break;
				}
			}

			if (foundGround) {
				body.position = testPos;
				body.collidedX = false;
				body.collidedZ = false;
				return true;
			}
		}
	}

	return false;
}

void Physics::update(double deltaSeconds, const CollisionNodes &nodes, KinematicBody &body, float gravity) const {
	core_trace_scoped(PhysicsUpdate);
	// If there are no collision nodes, there is nothing to do.
	if (nodes.empty() && !_bodyColliders) {
		return;
	}
	const bool wasGrounded = body.isGrounded();
	// Apply gravity to the body.
	body.velocity.y -= gravity * (float)deltaSeconds;
	body.contactPoint = {0.0f, 0.0f, 0.0f};
	// Calculate the next potential position and velocity of the body using explicit euler integration.
	// Xn+1 = Xn + Vn * dt
	// Vn+1 = Vn + An * dt
	const math::Vec3f nextPos = body.position + (body.velocity * (float)deltaSeconds);

	// First, handle vertical collision (Y axis)
	const bool falling = body.velocity.y < 0.0f;
	const bool collidedY = checkCollisionOnAxis(nodes, body, nextPos, math::Axis::Y, wasGrounded);
	const bool landed = falling && collidedY && math::abs(body.velocity.y) < math::epsilonf;

	bool steppedUp = false;
	const bool hasHorizontalVelocity = math::abs(body.velocity.x) > math::epsilonf || math::abs(body.velocity.z) > math::epsilonf;

	if (wasGrounded && landed && hasHorizontalVelocity) {
		math::Vec3f testPos = body.position;
		testPos.x = nextPos.x;
		testPos.z = nextPos.z;

		if (checkCollision(nodes, testPos, body)) {
			steppedUp = tryStepUp(nodes, body, nextPos);
		}
	}

	bool collidedX = false;
	bool collidedZ = false;

	if (!steppedUp) {
		collidedX = checkCollisionOnAxis(nodes, body, nextPos, math::Axis::X);
		collidedZ = checkCollisionOnAxis(nodes, body, nextPos, math::Axis::Z);
	}

	const bool collisionChange = (body.collidedX != collidedX) || (body.collidedY != collidedY) || (body.collidedZ != collidedZ);
	const bool collided = (collidedX || collidedY || collidedZ);

	if (collisionChange && collided && !steppedUp) {
		if (body.contactListener) {
			body.contactListener->onContact(body.contactPoint);
		}
	}

	if (wasGrounded && landed && (!collidedX || !collidedZ)) {
		const math::Vec3f before = body.velocity;
		applyFriction(body, deltaSeconds);
		if (_bodyColliders) {
			applyTorque(body, body.position - body.center(), (body.velocity - before) * body.mass);
		}
	}
	body.collidedX = collidedX;
	body.collidedY = collidedY;
	body.collidedZ = collidedZ;
}

void Physics::rotate(double deltaSeconds, const CollisionNodes &nodes, KinematicBody &body) const {
	if (body.isGrounded()) {
		body.angularVelocity *= math::pow(0.01f, (float)deltaSeconds);
	}
	const float speed = math::length(body.angularVelocity);
	if (speed < math::epsilonf) {
		return;
	}

	const math::Quatf orientation = math::normalize(
		math::angleAxis(speed * (float)deltaSeconds, body.angularVelocity / speed) * body.rotation);
	const math::Vec3f previous = body.extents;
	const math::Quatf previousRotation = body.rotation;
	body.setRotation(orientation);
	Hit hit;
	if (checkCollision(nodes, body.position, body, &hit)) {
		// If rotation widens the box against a wall, try shifting away by the amount it grew.
		math::Vec3f obstacle = body.center();
		if (hit.body) {
			obstacle = hit.body->center();
		} else if (hit.voxelCollider) {
			const math::Vec3f voxelCenter = math::Vec3f(hit.voxel) + 0.5f;
			obstacle = math::Vec3f(math::inverse(hit.voxelCollider->worldToModel) * math::Vec4f(voxelCenter, 1.0f));
		}
		if (!exhausted() && math::all(math::isfinite(obstacle))) {
			constexpr int axesByPriority[] = {0, 2, 1};
			for (int axis : axesByPriority) {
				const float growth = body.extents[axis] - previous[axis];
				if (growth <= 0.0f || (axis == 1 && (body.isGrounded() || obstacle.y <= body.center().y))) {
					continue;
				}
				const float direction = obstacle[axis] >= body.center()[axis] ? -1.0f : 1.0f;
				math::Vec3f shifted = body.position;
				shifted[axis] += direction * (growth + 2.0f * math::epsilonf);
				if (!checkCollision(nodes, shifted, body)) {
					body.position = shifted;
					body.wake();
					return;
				}
			}
		}
		body.extents = previous;
		body.rotation = previousRotation;
		body.angularVelocity *= math::pow(0.02f, (float)deltaSeconds);
	}
}

} // namespace scenegraph
