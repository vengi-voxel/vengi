/**
 * @file
 */

#include "sceneruntime/SceneRuntime.h"
#include "math/AABB.h"
#include "math/Mat4f.h"
#include "math/QuatOps.h"
#include "math/Scalar.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNode.h"
#include "voxel/RawVolume.h"
#include "voxel/Voxel.h"
#include <gtest/gtest.h>

namespace scenegraph {

TEST(SceneGraphSimulationTest, testFlaggedBodiesSimulateWithoutLua) {
	scenegraph::SceneRuntime runtime;
	SceneGraph graph;
	SceneGraphNode model(SceneGraphNodeType::Model);
	model.createVolume(voxel::Region(0, 0));
	model.transform().setLocalTranslation(math::Vec3f(0.0f, 3.0f, 0.0f));
	model.setPhysicsBodyType(PhysicsBodyType::Kinematic);
	const int id = graph.emplace(core::move(model));
	ASSERT_NE(InvalidNodeId, id);
	SceneGraphNode stationary(SceneGraphNodeType::Model);
	stationary.createVolume(voxel::Region(0, 0));
	stationary.transform().setLocalTranslation(math::Vec3f(10.0f, 3.0f, 0.0f));
	const int other = graph.emplace(core::move(stationary));
	ASSERT_NE(InvalidNodeId, other);
	graph.updateTransforms();
	const auto height = [&]() { return graph.transformForFrame(graph.node(id), 0).worldTranslation().y; };

	EXPECT_FALSE(runtime.tick(graph, 1.0));
	EXPECT_FLOAT_EQ(3.0f, height());
	graph.physics().setEnabled(true);
	ASSERT_TRUE(runtime.tick(graph, 1.0 / 120));
	EXPECT_FLOAT_EQ(3.0f, height());
	ASSERT_TRUE(runtime.tick(graph, 1.0 / 120));
	EXPECT_LT(height(), 3.0f);
	EXPECT_EQ(nullptr, graph.physics().body(other));
	ASSERT_TRUE(graph.physics().applyImpulse(id, math::Vec3f(0.0f, 12.0f, 0.0f)));
	ASSERT_TRUE(runtime.tick(graph, 1.0 / 60));
	EXPECT_GT(height(), 3.0f);

	const SceneGraphNodeProperties properties = graph.node(id).properties();
	graph.node(id).setProperties({});
	ASSERT_TRUE(runtime.tick(graph, 1.0 / 60));
	EXPECT_EQ(nullptr, graph.physics().body(id));
	EXPECT_FLOAT_EQ(3.0f, height());
	graph.node(id).setProperties(properties);
	ASSERT_TRUE(runtime.tick(graph, 1.0 / 60));
	EXPECT_LT(height(), 3.0f);
	graph.physics().setEnabled(false);
	EXPECT_FLOAT_EQ(3.0f, height());
	EXPECT_EQ(PhysicsBodyType::Kinematic, graph.node(id).physicsBodyType());
}

TEST(SceneGraphSimulationTest, testPhysicsBodyTypesControlCollisions) {
	scenegraph::SceneRuntime runtime;
	SceneGraph graph;
	const voxel::Voxel solid = voxel::createVoxel(voxel::VoxelType::Generic, 1);
	SceneGraphNode mover(SceneGraphNodeType::Model);
	mover.createVolume(voxel::Region(0, 0));
	mover.volume()->setVoxel(0, 0, 0, solid);
	mover.transform().setLocalTranslation(math::Vec3f(0.5f, 0.1f, 0.5f));
	mover.setPhysicsBodyType(PhysicsBodyType::Kinematic);
	const int moverId = graph.emplace(core::move(mover));
	ASSERT_NE(InvalidNodeId, moverId);

	SceneGraphNode obstacle(SceneGraphNodeType::Model);
	obstacle.createVolume(voxel::Region(0, 0));
	obstacle.volume()->setVoxel(0, 0, 0, solid);
	obstacle.transform().setLocalTranslation(math::Vec3f(2.0f, 0.0f, 0.5f));
	const int obstacleId = graph.emplace(core::move(obstacle));
	ASSERT_NE(InvalidNodeId, obstacleId);
	SceneGraphNode &collider = graph.node(obstacleId);
	graph.updateTransforms();

	constexpr double Step = 1.0 / 60.0;
	const math::Vec3f impulse(120.0f, 0.0f, 0.0f);
	graph.physics().setEnabled(true);
	ASSERT_TRUE(runtime.tick(graph, Step));
	ASSERT_TRUE(graph.physics().applyImpulse(moverId, impulse));
	ASSERT_TRUE(runtime.tick(graph, Step));
	EXPECT_GT(graph.physics().body(moverId)->position.x, 2.0f);
	EXPECT_EQ(nullptr, graph.physics().body(obstacleId));

	graph.physics().setEnabled(false);
	collider.setPhysicsBodyType(PhysicsBodyType::Static);
	graph.physics().setEnabled(true);
	ASSERT_TRUE(runtime.tick(graph, Step));
	EXPECT_FALSE(graph.physics().applyImpulse(obstacleId, impulse));
	ASSERT_TRUE(graph.physics().applyImpulse(moverId, impulse));
	ASSERT_TRUE(runtime.tick(graph, Step));
	EXPECT_NEAR(1.5f, graph.physics().body(moverId)->position.x, 0.001f);
	EXPECT_FLOAT_EQ(2.0f, graph.transformForFrame(collider, 0).worldTranslation().x);

	collider.transform().setLocalTranslation(math::Vec3f(4.0f, 0.0f, 0.5f));
	graph.updateTransforms();
	ASSERT_TRUE(graph.physics().applyImpulse(moverId, impulse));
	ASSERT_TRUE(runtime.tick(graph, Step));
	EXPECT_GT(graph.physics().body(moverId)->position.x, 3.0f);

	graph.physics().setEnabled(false);
	collider.transform().setLocalTranslation(math::Vec3f(2.0f, 0.1f, 0.5f));
	collider.setPhysicsBodyType(PhysicsBodyType::Kinematic);
	graph.updateTransforms();
	graph.physics().setEnabled(true);
	ASSERT_TRUE(runtime.tick(graph, Step));
	ASSERT_TRUE(graph.physics().applyImpulse(moverId, impulse));
	ASSERT_TRUE(graph.physics().applyImpulse(obstacleId, -impulse));
	ASSERT_TRUE(runtime.tick(graph, Step));
	const KinematicBody *first = graph.physics().body(moverId);
	const KinematicBody *second = graph.physics().body(obstacleId);
	ASSERT_NE(nullptr, first);
	ASSERT_NE(nullptr, second);
	EXPECT_LT(first->position.x, second->position.x);
	EXPECT_FALSE(math::intersects(first->bounds(), second->bounds()));
	EXPECT_NEAR(0.0f, first->velocity.x, 0.01f);
	EXPECT_NEAR(0.0f, second->velocity.x, 0.01f);

	graph.physics().setEnabled(false);
	graph.node(moverId).setProperty(PropPhysicsCollisionGroup, "11");
	collider.setProperty(PropPhysicsCollisionGroup, "11");
	graph.physics().setEnabled(true);
	ASSERT_TRUE(runtime.tick(graph, Step));
	ASSERT_TRUE(graph.physics().applyImpulse(moverId, impulse));
	ASSERT_TRUE(runtime.tick(graph, Step));
	EXPECT_GT(graph.physics().body(moverId)->position.x, 2.0f);
	EXPECT_FLOAT_EQ(0.0f, graph.physics().body(obstacleId)->velocity.x);

	graph.physics().setEnabled(false);
	collider.setPhysicsBodyType(PhysicsBodyType::Static);
	collider.setProperty(PropPhysicsCollisionGroup, "0");
	graph.physics().setEnabled(true);
	ASSERT_TRUE(runtime.tick(graph, Step));
	ASSERT_TRUE(graph.physics().applyImpulse(moverId, impulse));
	ASSERT_TRUE(runtime.tick(graph, Step));
	EXPECT_LT(graph.physics().body(moverId)->position.x, 2.0f);

	graph.physics().setEnabled(false);
	collider.setPhysicsBodyType(PhysicsBodyType::Kinematic);
	collider.transform().setLocalTranslation(math::Vec3f(2.0f, 0.1f, 0.65f));
	collider.setProperty(PropPhysicsBounciness, 1.0f);
	graph.node(moverId).setProperty(PropPhysicsBounciness, 1.0f);
	graph.updateTransforms();
	graph.physics().setEnabled(true);
	ASSERT_TRUE(runtime.tick(graph, Step));
	ASSERT_TRUE(graph.physics().applyImpulse(moverId, math::Vec3f(48.0f, 0.0f, 0.0f)));
	for (int step = 0; step < 8; ++step) {
		ASSERT_TRUE(runtime.tick(graph, Step));
	}
	second = graph.physics().body(obstacleId);
	ASSERT_NE(nullptr, second);
	EXPECT_NE(math::Quatf::identity(), second->rotation);
	EXPECT_NE(0.0f, graph.transformForFrame(collider, 0).worldMatrix()[0].z);
	graph.physics().setEnabled(false);
	EXPECT_FLOAT_EQ(0.0f, graph.transformForFrame(collider, 0).worldMatrix()[0].z);
}

TEST(SceneGraphSimulationTest, testRotatedSphereCanRollAfterResetToRestingPosition) {
	SceneRuntime runtime;
	SceneGraph graph;
	SceneGraphNode floor(SceneGraphNodeType::Model);
	floor.createVolume(voxel::Region(298, 0, 0, 302, 0, 4));
	floor.volume()->fill(voxel::createVoxel(voxel::VoxelType::Generic, 1));
	floor.setPhysicsBodyType(PhysicsBodyType::Static);
	graph.emplace(core::move(floor));
	SceneGraphNode ball(SceneGraphNodeType::Model);
	ball.createVolume(voxel::Region(0, 0));
	ball.setPivot(math::Vec3f(0.5f));
	ball.transform().setLocalScale(math::Vec3f(1.02f));
	ball.transform().setLocalTranslation({300.5f, 1.53f, 1.5f});
	ball.setPhysicsBodyType(PhysicsBodyType::Kinematic);
	ball.setProperty(PropPhysicsColliderShape, "sphere");
	ball.setProperty(PropPhysicsStepUp, "false");
	const int id = graph.emplace(core::move(ball));
	graph.updateTransforms();
	graph.physics().setEnabled(true);
	constexpr double Step = 1.0 / 60.0;
	for (int i = 0; i < 60; ++i) {
		ASSERT_TRUE(runtime.tick(graph, Step));
	}
	const KinematicBody *body = graph.physics().body(id);
	ASSERT_NE(nullptr, body);
	ASSERT_TRUE(body->isGrounded());
	const math::Vec3f checkpoint = body->modelOrigin();
	const math::Quatf rolled = math::angleAxis(1.57f, math::Vec3f(0, 0, 1));
	ASSERT_TRUE(graph.physics().resetBody(id, checkpoint, &rolled));
	ASSERT_TRUE(graph.physics().applyImpulse(id, math::Vec3f(0, 0, 12)));
	ASSERT_TRUE(runtime.tick(graph, Step));
	EXPECT_GT(body->modelOrigin().z, checkpoint.z + 0.1f);
}

TEST(SceneGraphSimulationTest, testSleepingBodyWakesOnImpulseAndSupportEdit) {
	scenegraph::SceneRuntime runtime;
	SceneGraph graph;
	SceneGraphNode floor(SceneGraphNodeType::Model);
	floor.createVolume(voxel::Region(0, 0));
	floor.volume()->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	floor.setPhysicsBodyType(PhysicsBodyType::Static);
	const int floorId = graph.emplace(core::move(floor));
	ASSERT_NE(InvalidNodeId, floorId);

	SceneGraphNode model(SceneGraphNodeType::Model);
	model.createVolume(voxel::Region(0, 0));
	model.setPivot(math::Vec3f(0.5f, 0.0f, 0.5f));
	model.transform().setLocalTranslation(math::Vec3f(0.5f, 1.02f, 0.5f));
	model.setPhysicsBodyType(PhysicsBodyType::Kinematic);
	const int id = graph.emplace(core::move(model));
	ASSERT_NE(InvalidNodeId, id);
	graph.updateTransforms();
	graph.physics().setEnabled(true);

	constexpr double Step = 1.0 / 60.0;
	ASSERT_TRUE(runtime.tick(graph, Step));
	const KinematicBody *body = graph.physics().body(id);
	ASSERT_NE(nullptr, body);
	EXPECT_FALSE(body->sleeping);
	for (int step = 0; step < 60; ++step) {
		ASSERT_TRUE(runtime.tick(graph, Step));
	}
	ASSERT_TRUE(body->sleeping);
	const math::Vec3f resting = body->position;
	ASSERT_TRUE(runtime.tick(graph, Step));
	EXPECT_EQ(resting, body->position);

	ASSERT_TRUE(graph.physics().applyImpulse(id, math::Vec3f(0.0f, 1.0f, 0.0f)));
	EXPECT_FALSE(body->sleeping);
	ASSERT_TRUE(runtime.tick(graph, Step));
	EXPECT_GT(body->position.y, resting.y);
	for (int step = 0; step < 60; ++step) {
		ASSERT_TRUE(runtime.tick(graph, Step));
	}
	ASSERT_TRUE(body->sleeping);
	graph.node(id).setProperty(PropPhysicsCollisionGroup, "3");
	graph.node(floorId).setProperty(PropPhysicsCollisionGroup, "3");
	ASSERT_TRUE(runtime.tick(graph, Step));
	EXPECT_FALSE(body->sleeping);
	EXPECT_LT(body->position.y, resting.y);

	graph.node(floorId).setProperty(PropPhysicsCollisionGroup, "0");
	ASSERT_TRUE(graph.physics().resetBody(id, math::Vec3f(0.5f, 1.02f, 0.5f)));
	for (int step = 0; step < 60; ++step) {
		ASSERT_TRUE(runtime.tick(graph, Step));
	}
	ASSERT_TRUE(body->sleeping);
	graph.node(floorId).setProperty(PropPhysicsCollisionMask, "0");
	ASSERT_TRUE(runtime.tick(graph, Step));
	EXPECT_FALSE(body->sleeping);
	EXPECT_LT(body->position.y, resting.y);

	graph.node(floorId).removeProperty(PropPhysicsCollisionMask);
	ASSERT_TRUE(graph.physics().resetBody(id, math::Vec3f(0.5f, 1.02f, 0.5f)));
	for (int step = 0; step < 60; ++step) {
		ASSERT_TRUE(runtime.tick(graph, Step));
	}
	ASSERT_TRUE(body->sleeping);
	graph.node(floorId).volume()->setVoxel(0, 0, 0, voxel::Voxel());
	ASSERT_TRUE(runtime.tick(graph, Step));
	EXPECT_FALSE(body->sleeping);
	EXPECT_LT(body->position.y, resting.y);
}

TEST(SceneGraphSimulationTest, testAuthoredReferenceRotationSettlesOnStaticFloor) {
	scenegraph::SceneRuntime runtime;
	SceneGraph graph;
	SceneGraphNode floor(SceneGraphNodeType::Model);
	floor.createVolume(voxel::Region(-2, 0, -2, 2, 0, 2));
	const voxel::Voxel solid = voxel::createVoxel(voxel::VoxelType::Generic, 1);
	for (int z = -2; z <= 2; ++z) {
		for (int x = -2; x <= 2; ++x) {
			floor.volume()->setVoxel(x, 0, z, solid);
		}
	}
	floor.setPhysicsBodyType(PhysicsBodyType::Static);
	ASSERT_NE(InvalidNodeId, graph.emplace(core::move(floor)));

	SceneGraphNode source(SceneGraphNodeType::Model);
	source.createVolume(voxel::Region(0, 0));
	source.volume()->setVoxel(0, 0, 0, solid);
	source.setVisible(false);
	const int sourceId = graph.emplace(core::move(source));
	ASSERT_NE(InvalidNodeId, sourceId);

	SceneGraphNode group(SceneGraphNodeType::Group);
	group.transform().setLocalOrientation(math::angleAxis(0.3f, math::Vec3f(0.0f, 1.0f, 0.0f)));
	const int groupId = graph.emplace(core::move(group));
	ASSERT_NE(InvalidNodeId, groupId);

	const math::Quatf tilt = math::angleAxis(0.2f, math::Vec3f(0.0f, 0.0f, 1.0f));
	SceneGraphNode reference(SceneGraphNodeType::ModelReference);
	ASSERT_TRUE(reference.setReference(graph.node(sourceId)));
	reference.setPivot(math::Vec3f(0.5f));
	reference.transform().setLocalOrientation(tilt);
	reference.transform().setLocalTranslation(math::Vec3f(0.5f, 3.0f, 0.5f));
	reference.setPhysicsBodyType(PhysicsBodyType::Kinematic);
	const int id = graph.emplace(core::move(reference), groupId);
	ASSERT_NE(InvalidNodeId, id);
	graph.updateTransforms();

	const SceneGraphNode &node = graph.node(id);
	const math::Mat4f authored = graph.transformForFrame(node, 0).worldMatrix();
	graph.physics().setEnabled(true);
	constexpr double Step = 1.0 / 60.0;
	ASSERT_TRUE(runtime.tick(graph, Step));
	const KinematicBody *body = graph.physics().body(id);
	ASSERT_NE(nullptr, body);
	EXPECT_GT(body->extents.x, KinematicBody::DefaultExtents.x);
	const math::Mat4f falling = graph.transformForFrame(node, 0).worldMatrix();
	EXPECT_EQ(authored[0], falling[0]);
	EXPECT_EQ(authored[1], falling[1]);
	EXPECT_NEAR(authored[3].x, falling[3].x, 0.0001f);
	EXPECT_NEAR(authored[3].z, falling[3].z, 0.0001f);
	EXPECT_LT(falling[3].y, authored[3].y);

	float lowestCornerY = authored[3].y;
	for (int step = 0; step < 360; ++step) {
		ASSERT_TRUE(runtime.tick(graph, Step));
		const math::Mat4f voxelToWorld = graph.worldMatrix(node, 0);
		const float cornerY = voxelToWorld[3].y + core_min(0.0f, voxelToWorld[0].y) +
							  core_min(0.0f, voxelToWorld[1].y) + core_min(0.0f, voxelToWorld[2].y);
		lowestCornerY = core_min(lowestCornerY, cornerY);
	}
	EXPECT_GE(lowestCornerY, 1.0f - 0.0001f);
	EXPECT_TRUE(body->sleeping);
	const math::Mat4f settled = graph.transformForFrame(node, 0).worldMatrix();
	const float faceAlignment = core_max(math::abs(settled[0].y),
										 core_max(math::abs(settled[1].y), math::abs(settled[2].y)));
	EXPECT_NEAR(1.0f, faceAlignment, 0.01f);
	graph.physics().setEnabled(false);
	EXPECT_EQ(authored, graph.transformForFrame(node, 0).worldMatrix());
}

TEST(SceneGraphSimulationTest, testSparseBodiesFitPhysicsWorkBudget) {
	scenegraph::SceneRuntime runtime;
	SceneGraph graph;
	int lastId = InvalidNodeId;
	for (int z = 0; z < 40; ++z) {
		for (int x = 0; x < 25; ++x) {
			SceneGraphNode model(SceneGraphNodeType::Model);
			model.createVolume(voxel::Region(0, 0));
			model.transform().setLocalTranslation(math::Vec3f(3.0f * x, 3.0f, 3.0f * z));
			model.setPhysicsBodyType(PhysicsBodyType::Kinematic);
			lastId = graph.emplace(core::move(model));
			ASSERT_NE(InvalidNodeId, lastId);
		}
	}
	graph.updateTransforms();
	graph.physics().setEnabled(true);
	ASSERT_TRUE(runtime.tick(graph, 1.0 / 60.0));
	const KinematicBody *body = graph.physics().body(lastId);
	ASSERT_NE(nullptr, body);
	EXPECT_LT(body->position.y, 3.0f);
}

TEST(SceneGraphSimulationTest, testGroundFrictionUsesTheNodeProperty) {
	scenegraph::SceneRuntime runtime;
	SceneGraph graph;
	SceneGraphNode floor(SceneGraphNodeType::Model);
	floor.createVolume(voxel::Region(0, 0, 0, 15, 0, 0));
	const voxel::Voxel solid = voxel::createVoxel(voxel::VoxelType::Generic, 1);
	for (int x = 0; x < 16; ++x) {
		floor.volume()->setVoxel(x, 0, 0, solid);
	}
	floor.setPhysicsBodyType(PhysicsBodyType::Static);
	ASSERT_NE(InvalidNodeId, graph.emplace(core::move(floor)));
	SceneGraphNode model(SceneGraphNodeType::Model);
	model.createVolume(voxel::Region(0, 0));
	model.setPivot(math::Vec3f(0.5f, 0.0f, 0.5f));
	model.transform().setLocalTranslation(math::Vec3f(0.5f, 1.001f, 0.5f));
	model.setPhysicsBodyType(PhysicsBodyType::Kinematic);
	model.setProperty(PropPhysicsFriction, "0");
	const int id = graph.emplace(core::move(model));
	ASSERT_NE(InvalidNodeId, id);
	graph.updateTransforms();
	graph.physics().setEnabled(true);
	ASSERT_TRUE(runtime.tick(graph, 1.0 / 60.0));
	ASSERT_NE(nullptr, graph.physics().body(id));
	ASSERT_TRUE(graph.physics().body(id)->isGrounded());
	ASSERT_TRUE(graph.physics().applyImpulse(id, math::Vec3f(6.0f, 0.0f, 0.0f)));
	ASSERT_TRUE(runtime.tick(graph, 1.0 / 60.0));
	EXPECT_FLOAT_EQ(6.0f, graph.physics().body(id)->velocity.x);
	graph.node(id).setProperty(PropPhysicsFriction, "1");
	ASSERT_TRUE(runtime.tick(graph, 1.0 / 60.0));
	EXPECT_FLOAT_EQ(0.0f, graph.physics().body(id)->velocity.x);
}

} // namespace scenegraph
