/**
 * @file
 */

#include "scenegraph/IKSolver.h"
#include "app/tests/AbstractTest.h"
#include "math/Quatf.h"
#include "math/Scalar.h"
#include "math/Vec3f.h"
#include "scenegraph/IKConstraint.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNode.h"
#include "voxel/RawVolume.h"
#include "voxel/Region.h"
#include "voxel/Voxel.h"

namespace scenegraph {

class IKSolverTest : public app::AbstractTest {};

TEST_F(IKSolverTest, testClampOrientationIdentity) {
	IKConstraint constraint;
	const math::Quatf identity(1.0f, 0.0f, 0.0f, 0.0f);
	const math::Quatf result = IKSolver::clampOrientation(identity, constraint);
	EXPECT_NEAR(result.w, identity.w, 0.001f);
	EXPECT_NEAR(result.x, identity.x, 0.001f);
	EXPECT_NEAR(result.y, identity.y, 0.001f);
	EXPECT_NEAR(result.z, identity.z, 0.001f);
}

TEST_F(IKSolverTest, testClampOrientationRollLimits) {
	IKConstraint constraint;
	constraint.rollMin = -math::halfPi;
	constraint.rollMax = math::halfPi;

	// Create a rotation around Y axis (roll) that exceeds the limit
	const math::Quatf rotation = math::angleAxis(math::pi, math::Vec3f(0.0f, 1.0f, 0.0f));
	const math::Quatf result = IKSolver::clampOrientation(rotation, constraint);

	// The result should be clamped to the max roll
	// Extract the twist angle around Y
	const float resultAngle = 2.0f * math::atan(math::length(math::Vec3f(result.x, result.y, result.z)), result.w);
	EXPECT_LE(resultAngle, math::halfPi + 0.1f);
}

TEST_F(IKSolverTest, testSolveNoConstraint) {
	SceneGraph sceneGraph;
	SceneGraphNode node(SceneGraphNodeType::Model);
	node.setName("test");
	voxel::Region region(0, 0, 0, 1, 1, 1);
	node.createVolume(region);
	const int nodeId = sceneGraph.emplace(core::move(node));
	EXPECT_GE(nodeId, 0);
	SceneGraphNode &addedNode = sceneGraph.node(nodeId);
	EXPECT_EQ(IKSolveStatus::InvalidChain, IKSolver::solve(sceneGraph, addedNode, 0).status);
}

TEST_F(IKSolverTest, testSolveInvalidEffector) {
	SceneGraph sceneGraph;
	SceneGraphNode node(SceneGraphNodeType::Model);
	node.setName("test");
	voxel::Region region(0, 0, 0, 1, 1, 1);
	node.createVolume(region);
	IKConstraint constraint;
	constraint.effectorUUID = core::UUID(999); // Non-existent
	node.setIkConstraint(constraint);
	const int nodeId = sceneGraph.emplace(core::move(node));
	EXPECT_GE(nodeId, 0);
	SceneGraphNode &addedNode = sceneGraph.node(nodeId);
	EXPECT_EQ(IKSolveStatus::InvalidTarget, IKSolver::solve(sceneGraph, addedNode, 0).status);
}

TEST_F(IKSolverTest, testSolveSimpleChain) {
	SceneGraph sceneGraph;

	// Create an anchor node (root of the IK chain)
	SceneGraphNode anchor(SceneGraphNodeType::Group);
	anchor.setName("anchor");
	IKConstraint anchorConstraint;
	anchorConstraint.anchor = true;
	anchor.setIkConstraint(anchorConstraint);
	const int anchorId = sceneGraph.emplace(core::move(anchor));
	EXPECT_GE(anchorId, 0);

	// Create a joint node (child of anchor)
	SceneGraphNode joint(SceneGraphNodeType::Group);
	joint.setName("joint");
	const int jointId = sceneGraph.emplace(core::move(joint), anchorId);
	EXPECT_GE(jointId, 0);

	// Create an end-effector node (child of joint)
	SceneGraphNode endEffector(SceneGraphNodeType::Model);
	endEffector.setName("end_effector");
	voxel::Region region(0, 0, 0, 1, 1, 1);
	endEffector.createVolume(region);
	const int endEffectorId = sceneGraph.emplace(core::move(endEffector), jointId);
	EXPECT_GE(endEffectorId, 0);

	// Create a target node
	SceneGraphNode target(SceneGraphNodeType::Point);
	target.setName("target");
	target.transform(0).setWorldTranslation(math::Vec3f(10.0f, 5.0f, 0.0f));
	const int targetId = sceneGraph.emplace(core::move(target));
	EXPECT_GE(targetId, 0);

	// Set up the IK constraint on the end-effector
	SceneGraphNode &endEffectorNode = sceneGraph.node(endEffectorId);
	IKConstraint constraint;
	constraint.effectorUUID = sceneGraph.node(targetId).uuid();
	endEffectorNode.setIkConstraint(constraint);

	// Set up translations to create a chain
	sceneGraph.node(anchorId).transform(0).setLocalTranslation(math::Vec3f(0.0f, 0.0f, 0.0f));
	sceneGraph.node(anchorId).transform(0).update(sceneGraph, sceneGraph.node(anchorId), 0, true);
	sceneGraph.node(jointId).transform(0).setLocalTranslation(math::Vec3f(5.0f, 0.0f, 0.0f));
	sceneGraph.node(jointId).transform(0).update(sceneGraph, sceneGraph.node(jointId), 0, true);
	sceneGraph.node(endEffectorId).transform(0).setLocalTranslation(math::Vec3f(5.0f, 0.0f, 0.0f));
	sceneGraph.node(endEffectorId).transform(0).update(sceneGraph, sceneGraph.node(endEffectorId), 0, true);
	sceneGraph.node(targetId).transform(0).update(sceneGraph, sceneGraph.node(targetId), 0, true);

	// Solve the IK chain
	const IKSolveResult result = IKSolver::solve(sceneGraph, endEffectorNode, 0);
	EXPECT_EQ(IKSolveStatus::Unreachable, result.status);
	EXPECT_LT(result.finalDistance, result.initialDistance);
	EXPECT_TRUE(result.changed);
	EXPECT_GT(result.iterations, 0);
}

TEST_F(IKSolverTest, signedTwist) {
	IKConstraint c;
	const math::Vec3f axis(0, 1, 0);
	const math::Quatf q = math::angleAxis(-0.5f, axis);
	EXPECT_NEAR(1.0f, math::dot(q, IKSolver::clampOrientation(q, c)), 0.0001f);
	c.rollMin = -0.25f;
	c.rollMax = 0.25f;
	EXPECT_NEAR(1.0f, math::abs(math::dot(math::angleAxis(-0.25f, axis), IKSolver::clampOrientation(-q, c))), 0.0001f);
}

struct TestChain {
	SceneGraph graph;
	int joint;
	int tip;
	int target;

	TestChain() {
		joint = graph.emplace(SceneGraphNode(SceneGraphNodeType::Group));
		tip = graph.emplace(SceneGraphNode(SceneGraphNodeType::Point), joint);
		target = graph.emplace(SceneGraphNode(SceneGraphNodeType::Point));
		graph.node(tip).transform(0).setLocalTranslation({5, 0, 0});
		graph.node(target).transform(0).setLocalTranslation({-5, 0, 0});
		IKConstraint c;
		c.effectorUUID = graph.node(target).uuid();
		graph.node(tip).setIkConstraint(c);
		graph.updateTransforms();
	}
};

TEST_F(IKSolverTest, oppositeTarget) {
	TestChain chain;
	SceneGraph &graph = chain.graph;
	EXPECT_LT(
		math::distance(graph.transformForFrame(graph.node(chain.tip), 0).worldTranslation(), math::Vec3f(-5, 0, 0)),
		0.001f);
	SceneGraphNode direct(SceneGraphNodeType::Point);
	direct.transform(0).setLocalTranslation({0, 5, 0});
	direct.setIkConstraint(*graph.node(chain.tip).ikConstraint());
	graph.emplace(core::move(direct));
	graph.updateTransforms();
	EXPECT_EQ(math::Quatf::identity(), graph.root().transform(0).localOrientation());
}

TEST_F(IKSolverTest, diagnostics) {
	TestChain c;
	SceneGraphNode &tip = c.graph.node(c.tip);
	const IKSolveResult reached = IKSolver::solve(c.graph, tip, 0);
	EXPECT_EQ(IKSolveStatus::Reached, reached.status);
	EXPECT_GT(reached.iterations, 0);
	EXPECT_TRUE(reached.changed);
	c.graph.node(c.target).transform(0).setLocalTranslation({0, 0, 0});
	c.graph.updateTransforms();
	const IKSolveResult stalled = IKSolver::solve(c.graph, tip, 0);
	EXPECT_EQ(IKSolveStatus::Stalled, stalled.status);
	EXPECT_FLOAT_EQ(5, stalled.finalDistance);
	EXPECT_FALSE(stalled.changed);
}

TEST_F(IKSolverTest, sampledPosePreservesAuthoredKeys) {
	TestChain c;
	const int branch = c.graph.emplace(SceneGraphNode(SceneGraphNodeType::Point), c.joint);
	c.graph.node(branch).transform(0).setLocalTranslation({10, 0, 0});
	SceneGraphNode &target = c.graph.node(c.target);
	target.transform(target.addKeyFrame(10)).setLocalTranslation({0, 5, 0});
	c.graph.updateTransforms();
	const SceneGraphNode &tip = c.graph.node(c.tip);
	for (int frame : {10, 5, 0, 10}) {
		const math::Vec3f expected =
			math::normalize(c.graph.transformForFrame(target, frame).worldTranslation()) * 5.0f;
		EXPECT_LT(math::distance(c.graph.transformForFrame(tip, frame).worldTranslation(), expected), 0.01f);
		c.graph.buildFrameTransforms(frame);
		EXPECT_LT(math::distance(c.graph.transformForFrame(c.graph.node(branch), frame).worldTranslation(),
								 expected * 2.0f), 0.02f);
		EXPECT_LT(math::distance(c.graph.transformForFrame(tip, frame).worldTranslation(), expected), 0.01f);
	}
	EXPECT_EQ(c.graph.node(c.joint).transform(0).localOrientation(), math::Quatf::identity());
	EXPECT_EQ(tip.keyFrames().size(), 1u);
}

TEST_F(IKSolverTest, continuousSwing) {
	IKConstraint c;
	c.swingLimits.push_back({{0, -0.5f}, 0.2f});
	c.swingLimits.push_back({{0, 0.5f}, 0.2f});
	const math::Vec3f y(0, 1, 0);
	const math::Vec3f x(1, 0, 0);
	EXPECT_NEAR(1, IKSolver::clampOrientation(math::Quatf::identity(), c).w, 0.0001f);
	const math::Vec3f edge = IKSolver::clampOrientation(math::angleAxis(1, x), c) * y;
	EXPECT_NEAR(math::sin(0.2f), edge.z, 0.001f);
	c.swingLimits[1].radius = 0.6f;
	EXPECT_GT((IKSolver::clampOrientation(math::angleAxis(1, x), c) * y).z, edge.z);
}

TEST_F(IKSolverTest, hingeAndPole) {
	IKConstraint constraint;
	constraint.axis = 2;
	constraint.hinge = true;
	constraint.rest = math::angleAxis(0.6f, math::Vec3f(1, 0, 0));
	const math::Quatf q = constraint.rest * math::angleAxis(0.5f, math::Vec3f(0, 0, 1));
	EXPECT_NEAR(1, math::abs(math::dot(q, IKSolver::clampOrientation(q, constraint))), 0.0001f);
	TestChain c;
	SceneGraph &g = c.graph;
	const int end = g.emplace(SceneGraphNode(SceneGraphNodeType::Point), c.tip);
	const int pole = g.emplace(SceneGraphNode(SceneGraphNodeType::Point));
	g.node(end).transform(0).setLocalTranslation({5, 0, 0});
	g.node(pole).transform(0).setLocalTranslation({0, 5, 0});
	IKConstraint tip = *g.node(c.tip).ikConstraint();
	g.node(c.tip).removeIkConstraint();
	tip.poleUUID = g.uuid(pole);
	g.node(end).setIkConstraint(tip);
	g.updateTransforms();
	EXPECT_GT(g.transformForFrame(g.node(c.tip), 0).worldTranslation().y, 4);
	EXPECT_LT(math::distance(g.transformForFrame(g.node(end), 0).worldTranslation(), math::Vec3f(-5, 0, 0)), 0.01f);
}

TEST_F(IKSolverTest, interpolatedInfluence) {
	TestChain c;
	SceneGraphNode &tip = c.graph.node(c.tip);
	tip.keyFrame(0).ikInfluence = 0;
	tip.transform(tip.addKeyFrame(10)).setLocalTranslation({5, 0, 0});
	c.graph.updateTransforms();
	EXPECT_NEAR(c.graph.transformForFrame(tip, 0).worldTranslation().x, 5, 0.01f);
	EXPECT_NEAR(c.graph.transformForFrame(tip, 5).worldTranslation().x, 0, 0.01f);
	EXPECT_NEAR(c.graph.transformForFrame(tip, 10).worldTranslation().x, -5, 0.01f);
}
} // namespace scenegraph
