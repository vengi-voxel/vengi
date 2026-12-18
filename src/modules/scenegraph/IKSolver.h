/**
 * @file
 */

#pragma once

#include "IKConstraint.h"
#include "scenegraph/SceneGraphAnimation.h"
#include "math/Quatf.h"
#include "math/Mat4f.h"

namespace scenegraph {

class SceneGraph;
class SceneGraphNode;

enum class IKSolveStatus { InvalidChain, InvalidTarget, Muted, Blended, Reached, Unreachable, Stalled, IterationLimit };

struct IKSolveResult {
	IKSolveStatus status = IKSolveStatus::InvalidChain;
	int iterations = 0;
	float initialDistance = 0;
	float finalDistance = 0;
	bool changed = false;
};

/**
 * @brief CCD (Cyclic Coordinate Descent) based Inverse Kinematics solver
 *
 * Solves an IK chain from a node up to an anchor node so that the chain's
 * end-effector reaches a target position. The solver respects the IKConstraint
 * settings (roll limits, swing limits, anchor flag) on each joint in the chain.
 */
class IKSolver {
public:
	/**
	 * @brief Maximum number of CCD iterations
	 */
	static constexpr int MaxIterations = 20;
	/**
	 * @brief Distance threshold to consider the target reached
	 */
	static constexpr float DistanceThreshold = 0.01f;

	/**
	 * @brief Solve the IK chain for the given node
	 *
	 * Walks up the hierarchy from @p node to the anchor node and applies CCD iterations
	 * to bring the effector position closer to the target. Each joint's local orientation
	 * is clamped to its IKConstraint limits.
	 *
	 * @param sceneGraph The scene graph containing all nodes
	 * @param node The node whose IK chain should be solved (must have an IKConstraint with a valid effector)
	 * @param frameIdx The frame index to operate on
	 * @param pose Sampled world matrices indexed by node id, or null for a diagnostic solve.
	 * @return Convergence, error and whether any joint changed
	 */
	static IKSolveResult solve(const SceneGraph &sceneGraph, const SceneGraphNode &node, FrameIndex frameIdx,
							   math::Mat4f *pose = nullptr);

	static float influence(const SceneGraphNode &node, FrameIndex frame);
	static math::Vec3f coneDirection(const math::Vec2f &center);
	static math::Quatf swingFromDirection(const math::Vec3f &dir);

	/**
	 * @brief Clamp a local orientation to the constraint limits defined in the IKConstraint
	 *
	 * Applies roll (twist) limits and swing cone limits.
	 *
	 * @param localOrientation The orientation to constrain
	 * @param constraint The IK constraint defining the limits
	 * @return The clamped orientation
	 */
	static math::Quatf clampOrientation(const math::Quatf &localOrientation, const IKConstraint &constraint);
};

} // namespace scenegraph
