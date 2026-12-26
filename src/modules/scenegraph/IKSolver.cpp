/**
 * @file
 */

#include "IKSolver.h"
#include "core/collection/DynamicArray.h"
#include "math/Mat4Ops.h"
#include "math/QuatOps.h"
#include "math/Scalar.h"
#include "math/Vec2f.h"
#include "math/Vec3f.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNode.h"
#include "scenegraph/SceneGraphUtil.h"

namespace scenegraph {

/**
 * @brief Convert a swing limit's polar center (yaw, pitch) to a 3D unit direction vector.
 * Applies rotateX(yaw) then rotateZ(pitch) to the Y-up vector.
 */
math::Vec3f IKSolver::coneDirection(const math::Vec2f &center) {
	const float cx = math::cos(center.x), sx = math::sin(center.x);
	const float cz = math::cos(center.y), sz = math::sin(center.y);
	return math::Vec3f(-sz * cx, cz * cx, sx);
}

static math::Vec3f arcAxis(const math::Vec3f &a, const math::Vec3f &b) {
	const math::Vec3f axis = math::cross(a, b);
	if (math::length2(axis) < 1e-12f) {
		return math::normalize(math::cross(a, math::abs(a.x) < 0.9f ? math::Vec3f(1, 0, 0) : math::Vec3f(0, 1, 0)));
	}
	return math::normalize(axis);
}

math::Quatf IKSolver::swingFromDirection(const math::Vec3f &dir) {
	const math::Vec3f y(0, 1, 0);
	return math::angleAxis(math::acos(math::clamp(dir.y, -1.0f, 1.0f)), arcAxis(y, dir));
}

// Sweep a circular cap along each shortest great-circle arc. Its radius varies
// linearly with arc length. Compare distances to boundaries, including both ends.
static math::Vec3f clampSwing(const math::Vec3f &input, const IKConstraint &constraint) {
	float best = math::twoPi;
	math::Vec3f result = input;
	const auto consider = [&](const math::Vec3f &center, float radius) {
		const float gap = math::acos(math::clamp(math::dot(center, input), -1.0f, 1.0f)) - radius;
		if (gap < best) {
			best = gap;
			result = gap <= 0 ? input : math::angleAxis(radius, arcAxis(center, input)) * center;
		}
	};
	math::Vec3f prev(0);
	float prevRadius = 0;
	for (size_t i = 0; i < constraint.swingLimits.size() && best > 0; ++i) {
		const IKConstraint::RadiusConstraint &limit = constraint.swingLimits[i];
		const math::Vec3f center = IKSolver::coneDirection(limit.center);
		consider(center, limit.radius);
		if (i > 0) {
			const float arc = math::acos(math::clamp(math::dot(prev, center), -1.0f, 1.0f));
			const float dr = limit.radius - prevRadius;
			if (arc > math::abs(dr) + 1e-6f) {
				const math::Vec3f axis = arcAxis(prev, center);
				const float x = math::dot(input, prev);
				const float y = math::dot(input, math::cross(axis, prev));
				const float r2 = math::clamp(x * x + y * y, 0.0f, 1.0f);
				const float slope = dr / arc;
				// Interior minimum of acos(r*cos(t-phase)) - slope*t.
				if (r2 > slope * slope) {
					const float offset = slope * math::sqrt((1 - r2) / (r2 * (1 - slope * slope)));
					float t = math::atan(y, x) + math::asin(math::clamp(offset, -1.0f, 1.0f));
					if (t < 0) {
						t += math::twoPi;
					}
					if (t < arc) {
						consider(math::angleAxis(t, axis) * prev, prevRadius + slope * t);
					}
				}
			}
		}
		prev = center;
		prevRadius = limit.radius;
	}
	return result;
}

math::Quatf IKSolver::clampOrientation(const math::Quatf &orientation, const IKConstraint &constraint) {
	if (!constraint.hinge && constraint.swingLimits.empty() && constraint.rollMax - constraint.rollMin >= math::twoPi) {
		return math::normalize(orientation);
	}
	const math::Quatf axis = constraint.axisRotation();
	const math::Quatf basis = constraint.rest * axis;
	const math::Quatf localOrientation = math::conjugate(basis) * orientation * axis;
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
		const float wrapped = math::abs(delta) < math::pi ? delta : math::atan(math::sin(delta), math::cos(delta));
		const float angle = middle + wrapped;
		twist = math::angleAxis(math::clamp(angle, constraint.rollMin, constraint.rollMax), yAxis);
	}

	if (constraint.hinge) {
		swing = math::Quatf::identity();
	} else if (!constraint.swingLimits.empty()) {
		const math::Vec3f dir = math::normalize(swing * yAxis);
		const math::Vec3f clamped = clampSwing(dir, constraint);
		if (math::distance(dir, clamped) > 1e-6f) {
			swing = swingFromDirection(clamped);
		}
	}
	return math::normalize(basis * swing * twist * math::conjugate(axis));
}

static void applyDelta(const SceneGraph &graph, const SceneGraphNode &node, math::Mat4f *pose,
					   const math::Mat4f &delta) {
	pose[node.id()] = delta * pose[node.id()];
	for (const core::UUID &id : node.children()) {
		if (const SceneGraphNode *child = graph.findNodeByUUID(id)) {
			applyDelta(graph, *child, pose, delta);
		}
	}
}

float IKSolver::influence(const SceneGraphNode &node, FrameIndex frame) {
	const SceneGraphKeyFrames &keys = node.keyFrames();
	if (keys.empty()) {
		return 1.0f;
	}
	const size_t i = node.keyFrameForFrame(frame);
	const SceneGraphKeyFrame &a = keys[i];
	if (i + 1 == keys.size() || frame <= a.frameIdx) {
		return a.ikInfluence;
	}
	const SceneGraphKeyFrame &b = keys[i + 1];
	const double time = interpolate(a.interpolation, frame, a.frameIdx, b.frameIdx);
	const float t = (float)((time - a.frameIdx) / (b.frameIdx - a.frameIdx));
	return math::mix(a.ikInfluence, b.ikInfluence, math::clamp(t, 0.0f, 1.0f));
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

	struct Joint {
		const SceneGraphNode *node;
		int parent;
		bool hasBranches;
		math::Mat4f branchDelta;
	};
	core::DynamicArray<Joint, 4> chain;
	for (const SceneGraphNode *n = &node; n && !n->isRootNode(); ) {
		const SceneGraphNode *parent = sceneGraph.parentNode(*n);
		if (!parent) {
			return {};
		}
		const bool branches = n->children().size() > (chain.empty() ? 0u : 1u);
		chain.push_back({n, parent->id(), branches, math::Mat4f::identity()});
		if (n != &node && n->isIKAnchor()) {
			break;
		}
		n = parent;
	}

	if (chain.size() < 2) {
		return {};
	}

	// A target attached to the rotating subtree would move with the chain.
	for (const SceneGraphNode *n = effectorPtr; n; n = sceneGraph.parentNode(*n)) {
		if (n->id() == chain.back().node->id()) {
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
		reach += math::distance(position(chain[i - 1].node->id()), position(chain[i].node->id()));
	}
	const bool unreachable = math::distance(position(chain.back().node->id()), targetPos) > reach + DistanceThreshold;
	IKSolveResult result;
	result.initialDistance = result.finalDistance = math::distance(position(node.id()), targetPos);
	const float weight = influence(node, frameIdx);
	if (weight <= 0) {
		result.status = IKSolveStatus::Muted;
		return result;
	}
	core::DynamicArray<math::Quatf> original;
	const auto localRotation = [&](const Joint &joint) {
		const int id = joint.node->id();
		const int parent = joint.parent;
		math::Quatf q;
		math::Vec3f scale, pos, skew;
		math::Vec4f perspective;
		if (!math::decompose(math::inverse(pose[parent]) * pose[id], scale, q, pos, skew, perspective)) {
			return math::Quatf::identity();
		}
		return q;
	};
	if (weight < 1) {
		for (size_t i = 1; i < chain.size(); ++i) {
			original.push_back(localRotation(chain[i]));
		}
	}
	// Only chain positions participate in CCD. Compose the side branches' corrections until convergence.
	const auto rotateChain = [&](size_t index, const math::Mat4f &delta) {
		for (size_t j = 0; j <= index; ++j) {
			Joint &joint = chain[j];
			const int id = joint.node->id();
			pose[id] = delta * pose[id];
			if (joint.hasBranches) {
				joint.branchDelta = delta * joint.branchDelta;
			}
		}
	};
	const auto aim = [&](size_t index, int endId, const math::Vec3f &destination) {
		const SceneGraphNode &jointNode = *chain[index].node;
		const int jointId = jointNode.id();
		const math::Vec3f jointPos = position(jointId);
		const math::Vec3f currentEndPos = position(endId);

		math::Vec3f toEnd = currentEndPos - jointPos;
		math::Vec3f toTarget = destination - jointPos;
		if (math::length2(toEnd) < 1e-10f || math::length2(toTarget) < 1e-10f) {
			return;
		}
		toEnd = math::normalize(toEnd);
		toTarget = math::normalize(toTarget);
		const float angle = math::acos(math::clamp(math::dot(toEnd, toTarget), -1.0f, 1.0f));
		if (angle <= 0) {
			return;
		}
		const math::Quatf worldRotation = math::angleAxis(angle, arcAxis(toEnd, toTarget));
		const math::Mat4f &parent = pose[chain[index].parent];
		const math::Mat4f invParent = math::inverse(parent);
		const math::Mat4f local = invParent * pose[jointId];
		math::Vec3f scale, translation, skew;
		math::Vec4f perspective;
		math::Quatf orientation, parentRotation;
		if (!math::decompose(parent, scale, parentRotation, translation, skew, perspective) ||
			!math::decompose(local, scale, orientation, translation, skew, perspective)) {
			return;
		}
		math::Quatf newLocalOrientation =
			math::normalize(math::conjugate(parentRotation) * worldRotation * parentRotation * orientation);

		// Apply constraints if this joint has an IK constraint
		const IKConstraint *jointConstraint = jointNode.ikConstraint();
		if (jointConstraint != nullptr) {
			newLocalOrientation = clampOrientation(newLocalOrientation, *jointConstraint);
		}

		if (newLocalOrientation == orientation) {
			return;
		}
		const math::Quatf delta = newLocalOrientation * math::conjugate(orientation);
		const math::Mat4f rotation =
			math::translate(translation) * math::mat4_cast(delta) * math::translate(-translation);
		rotateChain(index, parent * rotation * invParent);
		result.changed = true;
	};
	// Place the elbow on the intersection circle of the two link spheres.
	// CCD refines the result after joint limits have been applied.
	const SceneGraphNode *pole = sceneGraph.findNodeByUUID(constraint->poleUUID);
	if (pole && chain.size() == 3) {
		const math::Vec3f start = position(chain.back().node->id());
		const math::Vec3f offset = targetPos - start;
		const float d = math::length(offset);
		const float a = math::distance(position(chain[1].node->id()), start);
		const float b = math::distance(position(chain[1].node->id()), position(node.id()));
		if (d > 1e-5f && a > 1e-5f && b > 1e-5f) {
			const math::Vec3f axis = offset / d;
			const math::Vec3f guide = position(pole->id()) - start;
			const math::Vec3f perpendicular = guide - axis * math::dot(guide, axis);
			if (math::length2(perpendicular) > 1e-8f) {
				const math::Vec3f bend = math::angleAxis(constraint->poleAngle, axis) * math::normalize(perpendicular);
				const float x = math::clamp((a * a + d * d - b * b) / (2 * d), -a, a);
				aim(2, chain[1].node->id(), start + x * axis + math::sqrt(math::max(0.0f, a * a - x * x)) * bend);
				aim(1, node.id(), targetPos);
				result.finalDistance = math::distance(position(node.id()), targetPos);
			}
		}
	}
	for (; result.iterations < MaxIterations && result.finalDistance >= DistanceThreshold; ++result.iterations) {
		const float before = result.finalDistance;
		// Iterate from the node's parent up through the chain (skip index 0 which is the end-effector itself)
		for (size_t i = 1; i < chain.size(); ++i) {
			aim(i, node.id(), targetPos);
		}
		result.finalDistance = math::distance(position(node.id()), targetPos);
		if (math::abs(before - result.finalDistance) < 1e-6f) {
			++result.iterations;
			break;
		}
	}
	// Blend local rotations once after convergence, preserving segment lengths.
	if (weight < 1 && result.changed) {
		for (size_t i = 1; i < chain.size(); ++i) {
			const math::Mat4f &parent = pose[chain[i].parent];
			const math::Mat4f inv = math::inverse(parent);
			const math::Vec3f pivot((inv * pose[chain[i].node->id()])[3]);
			const math::Quatf solved = localRotation(chain[i]);
			const math::Quatf delta = math::slerp(original[i - 1], solved, weight) * math::conjugate(solved);
			rotateChain(i, parent * math::translate(pivot) * math::mat4_cast(delta) * math::translate(-pivot) * inv);
		}
		result.finalDistance = math::distance(position(node.id()), targetPos);
		result.status = IKSolveStatus::Blended;
	} else if (result.finalDistance < DistanceThreshold) {
		result.status = IKSolveStatus::Reached;
	} else if (unreachable) {
		result.status = IKSolveStatus::Unreachable;
	} else {
		result.status = result.iterations == MaxIterations ? IKSolveStatus::IterationLimit : IKSolveStatus::Stalled;
	}
	if (result.changed) {
		for (size_t i = 0; i < chain.size(); ++i) {
			const Joint &joint = chain[i];
			if (!joint.hasBranches) {
				continue;
			}
			for (const core::UUID &id : joint.node->children()) {
				if (i > 0 && id == chain[i - 1].node->uuid()) {
					continue;
				}
				if (const SceneGraphNode *child = sceneGraph.findNodeByUUID(id)) {
					applyDelta(sceneGraph, *child, pose, joint.branchDelta);
				}
			}
		}
	}
	return result;
}

} // namespace scenegraph
