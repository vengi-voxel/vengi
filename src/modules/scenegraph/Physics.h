/**
 * @file
 */

#pragma once

#include "CollisionNode.h"
#include "math/AABB.h"
#include "math/Axis.h"
#include "math/Vec3f.h"

namespace scenegraph {

struct ContactListener {
	virtual ~ContactListener() = default;
	virtual void onContact(const math::Vec3f& point) = 0;
};

/**
 * @brief Represents a physical body that can move and collide with the environment.
 */
struct KinematicBody {
	static constexpr float DefaultFrictionDecay = 0.01f;
	static constexpr float DefaultMass = 1.0f;
	static constexpr float MinMass = 0.01f;
	static constexpr float MaxMass = 1000.0f;
	math::Vec3f position{0.0f};
	math::Vec3f velocity{0.0f};
	// this should not be higher than 0.4998 - otherwise the collision detection can fail because the voxel cell would be off by one
	math::Vec3f extents{0.2f, 0.8f, 0.2f};
	math::Vec3f contactPoint{0.0f};
	bool collidedX = false;
	bool collidedY = false;
	bool collidedZ = false;
	float frictionDecay = DefaultFrictionDecay;
	float mass = DefaultMass;
	float restitution = 0.0f;
	ContactListener *contactListener = nullptr;

	/** Apply a world-space impulse. Mass must be positive. */
	void applyImpulse(const math::Vec3f &impulse) {
		velocity += impulse / mass;
	}

	math::AABB<float> bounds() const {
		return {position - math::Vec3f(extents.x, 0.0f, extents.z), position + extents};
	}

	bool isColliding() const {
		return collidedX || collidedY || collidedZ;
	}

	bool isGrounded() const {
		return collidedY && math::abs(velocity.y) < math::epsilonf;
	}
};

/**
 * @brief Handles physics simulation for kinematic bodies.
 *
 * This class provides methods to update the state of a @c KinematicBody, including its position and velocity,
 * based on gravity and collisions with the environment.
 *
 * https://www.youtube.com/watch?v=3lBYVSplAuo
 */
class Physics {
	const core::DynamicArray<math::AABB<float>> *_bodyColliders;
	size_t _workLimit;
	mutable size_t _work = 0;
	mutable bool _exhausted = false;
	bool consumeWork() const;

protected:
	/**
	 * @brief Performs a binary search to find the precise collision point along an axis.
	 *
	 * This method is used to refine the position of a @c KinematicBody after a collision is detected.
	 * It iteratively narrows down the search space to find the boundary between a collided and non-collided state.
	 *
	 * @param[in] nodes The collision nodes to check against.
	 * @param[in,out] body The kinematic body being moved. Its position will be updated to the found collision point.
	 * @param[in] axisIdx The index of the axis (0 for X, 1 for Y, 2 for Z) to perform the search on.
	 * @param[in] low The lower bound of the search range along the axis.
	 * @param[in] high The upper bound of the search range along the axis.
	 * @param[in] iterations The number of iterations to perform for the binary search. More iterations lead to higher
	 * precision.
	 */
	void binarySearch(const CollisionNodes &nodes, KinematicBody &body, int axisIdx, float low, float high,
					  int iterations = 10) const;
	/**
	 * @brief Checks for collision on a single axis and resolves it.
	 * @param[in] nodes The collision nodes to check against.
	 * @param[in,out] body The kinematic body to check for collision.
	 * @param[in] nextPos The next potential position of the body.
	 * @param[in] axis The axis to check for collision.
	 * @return @c true if a collision occurred on the given axis, @c false otherwise.
	 */
	bool checkCollisionOnAxis(const CollisionNodes &nodes, KinematicBody &body, const math::Vec3f &nextPos,
							  math::Axis axis) const;
	/**
	 * @brief Checks for collision at a given position.
	 * @param[in] nodes The collision nodes to check against.
	 * @param[in] pos The position to check for collision.
	 * @param[in] body The kinematic body to check for collision.
	 * @return @c true if a collision occurred at the given position, @c false otherwise.
	 */
	bool checkCollision(const CollisionNodes &nodes, const math::Vec3f &pos, const KinematicBody &body) const;

	/**
	 * @brief Attempts to step up when horizontal movement is blocked by a low obstacle.
	 *
	 * This implements automatic stair climbing. If the body is blocked horizontally but the obstacle
	 * is low enough relative to the body's height, the body will be lifted to step over it.
	 * The maximum step height is calculated as body.extents.y (half the body height).
	 * For example: body height of 2 allows stepping up 1 voxel, height of 4 allows 2 voxels.
	 *
	 * @param[in] nodes The collision nodes to check against.
	 * @param[in,out] body The kinematic body attempting to step. Its position may be modified.
	 * @param[in] desiredHorizontalPos The desired horizontal position (X/Z) before collision.
	 * @return @c true if a step was successfully performed, @c false otherwise.
	 */
	bool tryStepUp(const CollisionNodes &nodes, KinematicBody &body, const math::Vec3f &desiredHorizontalPos) const;

public:
	/** A finite limit bounds collision-node visits and voxel samples across updates. */
	explicit Physics(size_t workLimit = (size_t)-1, const core::DynamicArray<math::AABB<float>> *bodyColliders = nullptr)
		: _bodyColliders(bodyColliders), _workLimit(workLimit) {
	}
	size_t work() const {
		return _work;
	}
	bool exhausted() const {
		return _exhausted;
	}
	/**
	 * @brief Applies friction to the kinematic body's velocity.
	 *
	 * This is typically called when the body is on the ground to simulate friction, slowing it down over time.
	 *
	 * @param[in,out] body The kinematic body to apply friction to. Its velocity will be modified.
	 * @param[in] deltaSeconds The time elapsed since the last frame.
	 */
	void applyFriction(KinematicBody &body, double deltaSeconds) const;

	/**
	 * @brief Updates the state of a kinematic body.
	 * @param[in] deltaSeconds The time elapsed since the last update in seconds.
	 * @param[in] nodes The collision nodes to check against.
	 * @param[in,out] body The kinematic body to update.
	 * @param[in] gravity The gravity to apply to the body.
	 */
	void update(double deltaSeconds, const CollisionNodes &nodes, KinematicBody &body, float gravity) const;
};

} // namespace scenegraph
