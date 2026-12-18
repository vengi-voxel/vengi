/**
 * @file
 */

#include "IKSolver.h"
#include "core/collection/DynamicArray.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNode.h"
#include "math/QuatOps.h"
#include "math/Mat4Ops.h"
#include "math/Vec3f.h"
#include "math/Vec2f.h"
#include "math/Scalar.h"


namespace scenegraph {

/**
 * @brief Convert a swing limit's polar center (yaw, pitch) to a 3D unit direction vector.
 * Applies rotateX(yaw) then rotateZ(pitch) to the Y-up vector.
 */
static math::Vec3f coneDirection(const math::Vec2f &center) {
	const float cx = math::cos(center.x), sx = math::sin(center.x);
	const float cz = math::cos(center.y), sz = math::sin(center.y);
	return math::Vec3f(-sz * cx, cz * cx, sx);
}

/**
 * @brief Rotate unit vector @p v toward @p target by @p angle radians.
 */
static math::Vec3f rotateToward(const math::Vec3f &v, const math::Vec3f &target, float angle) {
	const math::Vec3f axis = math::cross(v, target);
	if (math::length2(axis) < 0.0001f) {
		return v;
	}
	return math::normalize(math::angleAxis(angle, math::normalize(axis)) * v);
}

/**
 * @brief Build a swing quaternion that rotates Y-axis to the given direction.
 */
static math::Quatf swingFromDirection(const math::Vec3f &dir) {
	const math::Vec3f yAxis(0.0f, 1.0f, 0.0f);
	const math::Vec3f axis = math::cross(yAxis, dir);
	if (math::length2(axis) < 0.0001f) {
		return math::Quatf::identity();
	}
	const float angle = math::acos(math::clamp(math::dot(yAxis, dir), -1.0f, 1.0f));
	return math::angleAxis(angle, math::normalize(axis));
}

/**
 * @brief Check if @p input lies in the tangent path region between two consecutive cones
 * on the unit sphere.
 *
 * Between consecutive cones A and B, there is a smooth allowed region defined by tangent
 * circles. The tangent circle radius = (PI - radiusA - radiusB) / 2, which is half the
 * angular gap between the two cone boundaries along the great arc connecting them.
 *
 * @param[out] result The clamped direction if the point is in the path region
 * @return true if the point is in the path region (result is set)
 */
static bool checkConePairPath(const math::Vec3f &coneA, float radiusA, const math::Vec3f &coneB, float radiusB,
							  const math::Vec3f &input, math::Vec3f &result) {
	const float tRadius = (math::pi - (radiusA + radiusB)) / 2.0f;
	if (tRadius <= 0.0f) {
		return false;
	}

	const math::Vec3f arcNormal = math::cross(coneA, coneB);
	if (math::length2(arcNormal) < 0.0001f) {
		return false;
	}
	const math::Vec3f normArc = math::normalize(arcNormal);

	// Compute two tangent circle centers (one on each side of the great arc)
	const math::Vec3f tan1 = math::normalize(math::angleAxis(radiusA + tRadius, normArc) * coneA);
	const math::Vec3f tan2 = math::normalize(math::angleAxis(-(radiusA + tRadius), normArc) * coneA);

	// Determine which side of the great arc the input is on
	const float side = math::dot(input, math::cross(coneA, coneB));
	const math::Vec3f &tanCenter = (side < 0.0f) ? tan1 : tan2;

	// Check if input is in the triangle region bounded by coneA, tanCenter, coneB
	// using cross-product half-plane tests
	const math::Vec3f edge1 = (side < 0.0f) ? math::cross(coneA, tanCenter) : math::cross(tanCenter, coneA);
	const math::Vec3f edge2 = (side < 0.0f) ? math::cross(tanCenter, coneB) : math::cross(coneB, tanCenter);

	if (math::dot(input, edge1) <= 0.0f || math::dot(input, edge2) <= 0.0f) {
		return false;
	}

	// In the path region. Check if inside the tangent circle (= out of bounds, needs clamping)
	if (math::dot(input, tanCenter) > math::cos(tRadius)) {
		result = math::normalize(rotateToward(tanCenter, input, tRadius));
	} else {
		result = input;
	}
	return true;
}

math::Quatf IKSolver::clampOrientation(const math::Quatf &localOrientation, const IKConstraint &constraint) {
	const math::Vec3f yAxis(0.0f, 1.0f, 0.0f);

	// The projected vector component carries the sign of the twist. At a
	// half turn perpendicular to Y, the twist is undefined, so keep the swing.
	const float norm = localOrientation.w * localOrientation.w + localOrientation.y * localOrientation.y;
	math::Quatf twist = norm < 1e-12f ? math::Quatf::identity()
			: math::normalize(math::Quatf(localOrientation.w, 0, localOrientation.y, 0));
	math::Quatf swing = localOrientation * math::conjugate(twist);
	if (constraint.rollMax - constraint.rollMin < math::twoPi) {
		const float middle = (constraint.rollMax + constraint.rollMin) * 0.5f;
		const float delta = 2.0f * math::atan(twist.y, twist.w) - middle;
		const float angle = middle + math::atan(math::sin(delta), math::cos(delta));
		twist = math::angleAxis(math::clamp(angle, constraint.rollMin, constraint.rollMax), yAxis);
	}

	// Clamp swing: per-cone containment + inter-cone path interpolation
	const int numCones = (int)constraint.swingLimits.size();
	if (numCones > 0) {
		const math::Vec3f swingDir = math::normalize(swing * yAxis);

		// Step 1: Check if inside any individual cone
		bool inBounds = false;
		for (int i = 0; i < numCones; ++i) {
			if (math::dot(swingDir, coneDirection(constraint.swingLimits[i].center)) >=
				math::cos(constraint.swingLimits[i].radius)) {
				inBounds = true;
				break;
			}
		}

		// Step 2: Check inter-cone path regions between consecutive cones
		if (!inBounds && numCones > 1) {
			for (int i = 0; i < numCones - 1; ++i) {
				const auto &limA = constraint.swingLimits[i];
				const auto &limB = constraint.swingLimits[i + 1];
				math::Vec3f pathResult;
				if (checkConePairPath(coneDirection(limA.center), limA.radius, coneDirection(limB.center), limB.radius,
									  swingDir, pathResult)) {
					inBounds = true;
					// pathResult == swingDir means already in bounds, otherwise clamped
					if (math::distance(pathResult, swingDir) > 0.0001f) {
						swing = swingFromDirection(pathResult);
					}
					break;
				}
			}
		}

		// Step 3: If still out of bounds, clamp to the closest cone boundary
		if (!inBounds) {
			float bestDot = -2.0f;
			int bestCone = 0;
			for (int i = 0; i < numCones; ++i) {
				const float d = math::dot(swingDir, coneDirection(constraint.swingLimits[i].center));
				if (d > bestDot) {
					bestDot = d;
					bestCone = i;
				}
			}
			const auto &limit = constraint.swingLimits[bestCone];
			swing = swingFromDirection(rotateToward(coneDirection(limit.center), swingDir, limit.radius));
		}
	}

	return swing * twist;
}

static void applyDelta(const SceneGraph &graph, const SceneGraphNode &node, math::Mat4f *pose, const math::Mat4f &delta) {
	pose[node.id()] = delta * pose[node.id()];
	for (const core::UUID &id : node.children()) {
		if (const SceneGraphNode *child = graph.findNodeByUUID(id)) {
			applyDelta(graph, *child, pose, delta);
		}
	}
}

IKSolveResult IKSolver::solve(const SceneGraph &sceneGraph, const SceneGraphNode &node, FrameIndex frameIdx,
							  math::Mat4f *pose) {
	const IKConstraint *constraint = node.ikConstraint();
	if (!constraint) {
		return {};
	}
	const SceneGraphNode *effectorPtr = sceneGraph.findNodeByUUID(constraint->effectorUUID);
	if (!effectorPtr || effectorPtr == &node) {
		return {IKSolveStatus::InvalidTarget};
	}

	// Build the chain from the node up to the anchor
	core::DynamicArray<int> chain;
	chain.push_back(node.id());

	const SceneGraphNode *current = sceneGraph.parentNode(node);
	while (current != nullptr && !current->isRootNode()) {
		chain.push_back(current->id());
		if (current->isIKAnchor()) {
			break;
		}
		current = sceneGraph.parentNode(*current);
	}

	if (chain.size() < 2) {
		return {};
	}

	// A target attached to the rotating subtree would move with the chain.
	for (const SceneGraphNode *n = effectorPtr; n; n = sceneGraph.parentNode(*n)) {
		if (n->id() == chain.back()) {
			return {IKSolveStatus::InvalidTarget};
		}
	}
	core::Buffer<math::Mat4f> scratch;
	if (!pose) {
		scratch.resize(sceneGraph._nextNodeId);
		pose = scratch.data();
		sceneGraph.buildFrameTransforms_r(sceneGraph.root(), math::Mat4f::identity(), frameIdx, pose);
	}
	const auto position = [&](int id) { return math::Vec3f(pose[id][3]); };
	const math::Vec3f targetPos = position(effectorPtr->id());
	float reach = 0;
	for (size_t i = 1; i < chain.size(); ++i) {
		reach += math::distance(position(chain[i - 1]), position(chain[i]));
	}
	const bool unreachable = math::distance(position(chain.back()), targetPos) > reach + DistanceThreshold;
	IKSolveResult result;
	result.initialDistance = result.finalDistance = math::distance(position(node.id()), targetPos);
	for (; result.iterations < MaxIterations && result.finalDistance >= DistanceThreshold; ++result.iterations) {
		const float before = result.finalDistance;
		// Iterate from the node's parent up through the chain (skip index 0 which is the end-effector itself)
		for (size_t i = 1; i < chain.size(); ++i) {
			const int jointId = chain[i];
			const SceneGraphNode &jointNode = sceneGraph.node(jointId);
			const math::Vec3f jointPos = position(jointId);
			const math::Vec3f currentEndPos = position(node.id());

			// Vectors from joint to end-effector and target
			math::Vec3f toEnd = currentEndPos - jointPos;
			math::Vec3f toTarget = targetPos - jointPos;

			const float toEndLen = math::length(toEnd);
			const float toTargetLen = math::length(toTarget);

			if (toEndLen < 0.0001f || toTargetLen < 0.0001f) {
				continue;
			}

			toEnd /= toEndLen;
			toTarget /= toTargetLen;

			// Calculate the rotation needed
			const float dotProduct = math::clamp(math::dot(toEnd, toTarget), -1.0f, 1.0f);
			if (dotProduct >= 1.0f) {
				continue; // Already aligned
			}

			const float angle = math::acos(dotProduct);
			math::Vec3f rotAxis = math::cross(toEnd, toTarget);

			if (math::length2(rotAxis) < 1e-12f) {
				if (dotProduct > 0.0f) {
					continue;
				}
				rotAxis = math::cross(toEnd, math::abs(toEnd.x) < 0.9f ? math::Vec3f(1, 0, 0) : math::Vec3f(0, 1, 0));
			}
			rotAxis = math::normalize(rotAxis);

			// Create the rotation in world space
			const math::Quatf worldRotation = math::angleAxis(angle, rotAxis);

			const math::Mat4f &parent = pose[sceneGraph.parentId(jointNode)];
			const math::Mat4f invParent = math::inverse(parent);
			const math::Mat4f local = invParent * pose[jointId];
			math::Vec3f scale, translation, skew;
			math::Vec4f perspective;
			math::Quatf orientation, parentRotation;
			if (!math::decompose(parent, scale, parentRotation, translation, skew, perspective) ||
				!math::decompose(local, scale, orientation, translation, skew, perspective)) {
				continue;
			}
			math::Quatf newLocalOrientation = math::normalize(math::conjugate(parentRotation) * worldRotation *
															 parentRotation * orientation);

			// Apply constraints if this joint has an IK constraint
			const IKConstraint *jointConstraint = jointNode.ikConstraint();
			if (jointConstraint != nullptr) {
				newLocalOrientation = clampOrientation(newLocalOrientation, *jointConstraint);
			}

			if (newLocalOrientation == orientation) {
				continue;
			}
			const math::Quatf delta = newLocalOrientation * math::conjugate(orientation);
			const math::Mat4f rotation = math::translate(translation) * math::mat4_cast(delta) * math::translate(-translation);
			applyDelta(sceneGraph, jointNode, pose, parent * rotation * invParent);
			result.changed = true;
		}
		result.finalDistance = math::distance(position(node.id()), targetPos);
		if (math::abs(before - result.finalDistance) < 1e-6f) {
			++result.iterations;
			break;
		}
	}
	if (result.finalDistance < DistanceThreshold) {
		result.status = IKSolveStatus::Reached;
	} else if (unreachable) {
		result.status = IKSolveStatus::Unreachable;
	} else {
		result.status = result.iterations == MaxIterations ? IKSolveStatus::IterationLimit : IKSolveStatus::Stalled;
	}
	return result;
}

} // namespace scenegraph
