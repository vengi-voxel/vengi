/**
 * @file
 */

#include "sceneruntime/SceneRuntime.h"
#include "scenegraph/SceneGraph.h"
#include "app/tests/AbstractTest.h"
#include "color/Color.h"
#include "color/ColorUtil.h"
#include "core/ScopedPtr.h"
#include "core/tests/TestColorHelper.h"
#include "math/AABB.h"
#include "math/OBB.h"
#include "math/tests/TestMathHelper.h"
#include "palette/FormatConfig.h"
#include "palette/Palette.h"
#include "palette/tests/TestHelper.h"
#include "scenegraph/CollisionNode.h"
#include "scenegraph/SceneGraphNode.h"
#include "scenegraph/SceneGraphTransform.h"
#include "scenegraph/SceneUtil.h"
#include "scenegraph/tests/TestHelper.h"
#include "voxel/RawVolume.h"
#include "voxel/Region.h"
#include "voxel/Voxel.h"
#include "voxel/tests/VoxelPrinter.h"
#include "math/Quatf.h"
#include "math/Mat4f.h"
#include "math/Vec4f.h"
#include "math/Vec3i.h"
#include "math/Vec3f.h"
#include "math/QuatOps.h"
#include "math/Scalar.h"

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

TEST(SceneGraphSimulationTest, testSceneGravityAndTrajectory) {
	SceneGraph graph;
	SceneGraphNode ball(SceneGraphNodeType::Model);
	ball.createVolume(voxel::Region(0, 0));
	ball.setPhysicsBodyType(PhysicsBodyType::Kinematic);
	const int id = graph.emplace(core::move(ball));
	graph.updateTransforms();
	ScenePhysics &physics = graph.physics();
	physics.setEnabled(true);
	physics.syncBodies(0);
	ASSERT_NE(nullptr, physics.body(id));

	graph.node(0).setProperty("physics_gravity", "25");
	core::DynamicArray<math::Vec3f> path;
	size_t work = 10000;
	ASSERT_TRUE(physics.traceImpulse(id, 0, math::Vec3f(0.0f), 4, path, work));
	ASSERT_EQ(2u, path.size());
	for (int i = 0; i < 4; ++i) {
		ASSERT_TRUE(physics.step(0, 1.0 / 60));
	}
	EXPECT_NEAR(-25.0f * 4 / 60, physics.body(id)->velocity.y, 0.0001f);
	EXPECT_NEAR(path.back().y, physics.body(id)->modelOrigin().y, 0.0001f);

	for (const char *value : {"", "-1", "101", "invalid"}) {
		graph.node(0).setProperty("physics_gravity", value);
		const float vy = physics.body(id)->velocity.y;
		ASSERT_TRUE(physics.step(0, 1.0 / 60));
		EXPECT_NEAR(vy - 9.8f / 60, physics.body(id)->velocity.y, 0.0001f);
	}
}

TEST(SceneGraphSimulationTest, testPhysicsPropertyUpdates) {
	SceneGraphNode node(SceneGraphNodeType::Model);
	node.setPhysicsBodyType(PhysicsBodyType::Kinematic);
	node.setProperty(PropPhysicsMass, "2.5");
	node.setProperty(PropPhysicsFriction, "0.5");
	node.setProperty(PropPhysicsStepUp, "false");
	node.setProperty(PropPhysicsCollisionMask, "5");
	node.setProperty(PropPhysicsColliderShape, "sphere");
	node.setProperty("collision", "false");
	SceneGraphNode copy(SceneGraphNodeType::Model);
	copy.setProperties(node.properties());
	SceneGraphNode moved(core::move(copy));
	EXPECT_EQ(PhysicsBodyType::Kinematic, moved.physicsBodyType());
	EXPECT_FLOAT_EQ(2.5f, moved.physicsMass());
	EXPECT_FLOAT_EQ(0.5f, moved.physicsFriction());
	EXPECT_FALSE(moved.physicsStepUp());
	EXPECT_EQ(5, moved.physicsCollisionMask());
	EXPECT_EQ(PhysicsColliderShape::Sphere, moved.physicsColliderShape());
	EXPECT_FALSE(moved.collisionEnabled());

	moved.setProperty(PropPhysicsMass, "-1");
	moved.setProperty(PropPhysicsCollisionMask, "1.5");
	moved.setProperty(PropPhysicsColliderShape, "invalid");
	moved.removeProperty("collision");
	EXPECT_FLOAT_EQ(KinematicBody::DefaultMass, moved.physicsMass());
	EXPECT_EQ(UINT16_MAX, moved.physicsCollisionMask());
	EXPECT_EQ(PhysicsColliderShape::Box, moved.physicsColliderShape());
	EXPECT_TRUE(moved.collisionEnabled());
	moved.setProperties({});
	EXPECT_EQ(PhysicsBodyType::None, moved.physicsBodyType());
	EXPECT_TRUE(moved.physicsStepUp());
	EXPECT_FLOAT_EQ(1.0f - KinematicBody::DefaultFrictionDecay, moved.physicsFriction());
	moved = core::move(node);
	EXPECT_FLOAT_EQ(2.5f, moved.physicsMass());
	EXPECT_FALSE(moved.collisionEnabled());
}

TEST(SceneGraphSimulationTest, testCustomColliderBounds) {
	SceneGraph graph;
	SceneGraphNode mover(SceneGraphNodeType::Model);
	mover.createVolume(voxel::Region(0, 0));
	mover.setPhysicsBodyType(PhysicsBodyType::Kinematic);
	mover.setProperty(PropPhysicsColliderShape, "capsule");
	mover.setProperty(PropPhysicsColliderBounds, "-0.25 0 -0.25 0.25 2 0.25");
	const int id = graph.emplace(core::move(mover));
	graph.updateTransforms();
	KinematicBody preview;
	ASSERT_TRUE(graph.physics().bodyForFrame(graph.node(id), 0, preview));
	EXPECT_EQ(nullptr, graph.physics().body(id));
	graph.physics().setEnabled(true);
	graph.physics().syncBodies(0);
	const KinematicBody *body = graph.physics().body(id);
	ASSERT_NE(nullptr, body);
	EXPECT_EQ(preview.center(), body->center());
	EXPECT_EQ(preview.capsuleAxis(), body->capsuleAxis());
	EXPECT_EQ(preview.roundedRadius(), body->roundedRadius());
	EXPECT_FLOAT_EQ(0.25f, body->roundedRadius());
	EXPECT_FLOAT_EQ(0.75f, body->capsuleAxis().y);
	EXPECT_FLOAT_EQ(1.0f, body->originToCenter.y);
	graph.node(id).setProperty(PropPhysicsColliderBounds, "-1 -1 -1 1 1 1");
	graph.physics().syncBodies(0);
	EXPECT_FLOAT_EQ(1.0f, body->roundedRadius());
	EXPECT_EQ(math::Vec3f(0.0f), body->modelOrigin());
	graph.node(id).setProperty(PropPhysicsColliderBounds, "0 0 0 -1 2 3");
	graph.physics().syncBodies(0);
	EXPECT_FLOAT_EQ(0.5f, body->roundedRadius());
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

TEST(SceneGraphSimulationTest, testCollisionMasksRequireBothBodiesToOptIn) {
	SceneGraph graph;
	const voxel::Voxel solid = voxel::createVoxel(voxel::VoxelType::Generic, 1);
	SceneGraphNode mover(SceneGraphNodeType::Model);
	mover.createVolume(voxel::Region(0, 0));
	mover.volume()->setVoxel(0, 0, 0, solid);
	mover.setPivot(math::Vec3f(0.5f));
	const math::Vec3f start(0.5f);
	mover.setTranslation(start);
	mover.setPhysicsBodyType(PhysicsBodyType::Kinematic);
	mover.setProperty(PropPhysicsCollisionLayers, "4");
	mover.setProperty(PropPhysicsCollisionMask, "2");
	const int moverId = graph.emplace(core::move(mover));
	ASSERT_NE(InvalidNodeId, moverId);

	SceneGraphNode target(SceneGraphNodeType::Model);
	target.createVolume(voxel::Region(0, 0));
	target.volume()->setVoxel(0, 0, 0, solid);
	target.setTranslation(math::Vec3f(2.0f, 0.0f, 0.0f));
	target.setPhysicsBodyType(PhysicsBodyType::Static);
	target.setProperty(PropPhysicsCollisionLayers, "2");
	target.setProperty(PropPhysicsCollisionMask, "1");
	const int targetId = graph.emplace(core::move(target));
	ASSERT_NE(InvalidNodeId, targetId);
	graph.updateTransforms();
	graph.physics().setEnabled(true);
	graph.physics().syncBodies(0);

	constexpr double Step = 1.0 / 60.0;
	const math::Vec3f impulse(120.0f, 0.0f, 0.0f);
	core::DynamicArray<math::Vec3f> path;
	size_t work = 65536;
	ASSERT_TRUE(graph.physics().traceImpulse(moverId, 0, impulse, 1, path, work));
	EXPECT_GT(path.back().x, 2.0f);
	ASSERT_TRUE(graph.physics().applyImpulse(moverId, impulse));
	ASSERT_TRUE(graph.physics().step(0, Step));
	EXPECT_GT(graph.physics().body(moverId)->modelOrigin().x, 2.0f);

	for (const PhysicsBodyType type : {PhysicsBodyType::Static, PhysicsBodyType::Kinematic}) {
		graph.node(targetId).setPhysicsBodyType(type);
		graph.node(targetId).setProperty(PropPhysicsCollisionMask, "4");
		graph.physics().syncBodies(0);
		ASSERT_TRUE(graph.physics().resetBody(moverId, start));
		path.clear();
		work = 65536;
		ASSERT_TRUE(graph.physics().traceImpulse(moverId, 0, impulse, 1, path, work));
		ASSERT_GT(path.size(), 1u);
		EXPECT_LT(path.back().x, 2.0f);
		ASSERT_TRUE(graph.physics().applyImpulse(moverId, impulse));
		ASSERT_TRUE(graph.physics().step(0, Step));
		EXPECT_LT(graph.physics().body(moverId)->modelOrigin().x, 2.0f);
	}
}

TEST(SceneGraphSimulationTest, testImpulsePreviewTracksMovingObstacle) {
	SceneGraph graph;
	const voxel::Voxel solid = voxel::createVoxel(voxel::VoxelType::Generic, 1);
	SceneGraphNode ball(SceneGraphNodeType::Model);
	ball.createVolume(voxel::Region(0, 0));
	ball.volume()->setVoxel(0, 0, 0, solid);
	ball.setPivot(math::Vec3f(0.5f));
	ball.setTranslation(math::Vec3f(0.5f));
	ball.setPhysicsBodyType(PhysicsBodyType::Kinematic);
	ball.setProperty(PropPhysicsColliderShape, "sphere");
	const int id = graph.emplace(core::move(ball));
	SceneGraphNode wall(SceneGraphNodeType::Model);
	wall.createVolume(voxel::Region(0, 0));
	wall.volume()->setVoxel(0, 0, 0, solid);
	wall.setTranslation(math::Vec3f(2.0f, 0.0f, 0.0f));
	wall.setPhysicsBodyType(PhysicsBodyType::Static);
	const int wallId = graph.emplace(core::move(wall));
	graph.updateTransforms();
	ScenePhysics &physics = graph.physics();
	physics.setEnabled(true);
	physics.syncBodies(0);
	ASSERT_TRUE(physics.step(0, 1.0 / 60.0));

	const auto preview = [&](float impulse) {
		core::DynamicArray<math::Vec3f> path;
		size_t work = 65536;
		EXPECT_TRUE(physics.traceImpulse(id, 0, math::Vec3f(impulse, 0.0f, 0.0f), 1, path, work));
		EXPECT_EQ(2u, path.size());
		return path.empty() ? 0.0f : path.back().x;
	};
	EXPECT_LT(preview(120.0f), 2.0f);
	graph.node(wallId).setTranslation(math::Vec3f(4.0f, 0.0f, 0.0f));
	graph.updateTransforms();
	EXPECT_GT(preview(120.0f), 2.0f);
	EXPECT_LT(preview(60.0f), 2.0f);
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

class SceneGraphTest : public app::AbstractTest {
public:
	void SetUp() override {
		app::AbstractTest::SetUp();
		palette::FormatConfig::init();
	}
};

TEST_F(SceneGraphTest, testStaticBoxAndTriggerOutsideVoxels) {
	for (int variant = 0; variant < 3; ++variant) {
		const auto type = variant == 1 ? PhysicsBodyType::Trigger : PhysicsBodyType::Static;
		SceneGraph graph;
		SceneGraphNode mover(SceneGraphNodeType::Model);
		mover.createVolume(voxel::Region(0, 0));
		mover.volume()->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
		mover.setPhysicsBodyType(PhysicsBodyType::Kinematic);
		mover.transform().setLocalTranslation(math::Vec3f(0.5f, 0.1f, 0.5f));
		const int id = graph.emplace(core::move(mover));
		SceneGraphNode obstacle(variant == 2 ? SceneGraphNodeType::Group : SceneGraphNodeType::Model);
		if (!obstacle.isGroupNode()) {
			obstacle.createVolume(voxel::Region(0, 0));
		}
		obstacle.setPhysicsBodyType(type);
		obstacle.setProperty(PropPhysicsColliderBounds, "2 -2 0 3 3 2");
		graph.emplace(core::move(obstacle));
		graph.updateTransforms();
		graph.physics().setEnabled(true);
		graph.physics().syncBodies(0);
		ASSERT_TRUE(graph.physics().applyImpulse(id, math::Vec3f(120.0f, 0.0f, 0.0f)));
		ASSERT_TRUE(graph.physics().step(0, 1.0 / 60.0));
		if (type == PhysicsBodyType::Static) {
			EXPECT_NEAR(1.5f, graph.physics().body(id)->position.x, 0.001f);
			CollisionNodes nodes;
			graph.getCollisionNodes(nodes, 0, math::AABB<float>(2.0f, 0.0f, 0.0f, 3.0f, 1.0f, 1.0f));
			bool found = false;
			for (const CollisionNode &node : nodes) {
				found |= node.volume && math::length(node.calcModelSpace(math::Vec3f(2.5f, 0.5f, 1.0f)) - math::Vec3f(0.5f)) < 0.0001f;
			}
			EXPECT_TRUE(found);
		} else {
			EXPECT_GT(graph.physics().body(id)->position.x, 2.0f);
			ASSERT_FALSE(graph.physics().triggerEvents().empty());
			EXPECT_TRUE(graph.physics().triggerEvents().front().entered);
		}
	}
}

TEST_F(SceneGraphTest, testSize) {
	SceneGraph sceneGraph;
	EXPECT_EQ(1u, sceneGraph.size(SceneGraphNodeType::Root))
		<< "Each scene graph should contain a root node by default";
	EXPECT_TRUE(sceneGraph.empty()) << "There are no model nodes yet - thus empty should return true";
	{
		SceneGraphNode node(SceneGraphNodeType::Group);
		node.setName("node1");
		sceneGraph.emplace(core::move(node));
	}
	{
		SceneGraphNode node(SceneGraphNodeType::Group);
		node.setName("node2");
		sceneGraph.emplace(core::move(node));
	}
	EXPECT_EQ(2u, sceneGraph.size(SceneGraphNodeType::Group)) << "The scene graph should have two groups";
	EXPECT_EQ(0u, sceneGraph.size()) << "The scene graph should have no models";

	EXPECT_EQ(2u, sceneGraph.root().children().size()) << "The root node should have two (group) children attached";
}

TEST_F(SceneGraphTest, testHasNode) {
	SceneGraph sceneGraph;
	EXPECT_TRUE(sceneGraph.hasNode(0));
	EXPECT_FALSE(sceneGraph.hasNode(1));
	SceneGraphNode node(SceneGraphNodeType::Group);
	node.setName("node");
	EXPECT_EQ(1, sceneGraph.emplace(core::move(node)));
	EXPECT_TRUE(sceneGraph.hasNode(0));
	EXPECT_TRUE(sceneGraph.hasNode(1));
	EXPECT_FALSE(sceneGraph.hasNode(2));
}

TEST_F(SceneGraphTest, testIsReferenced) {
	voxel::RawVolume volume(voxel::Region(0, 0));
	SceneGraph sceneGraph;
	int modelId = InvalidNodeId;
	{
		SceneGraphNode model(SceneGraphNodeType::Model);
		model.setUnownedVolume(&volume);
		modelId = sceneGraph.emplace(core::move(model));
		ASSERT_NE(InvalidNodeId, modelId);
	}
	EXPECT_FALSE(sceneGraph.isReferenced(modelId));
	int refId = InvalidNodeId;
	{
		SceneGraphNode reference(SceneGraphNodeType::ModelReference);
		ASSERT_TRUE(reference.setReference(sceneGraph.node(modelId)));
		refId = sceneGraph.emplace(core::move(reference));
		ASSERT_NE(InvalidNodeId, refId);
	}
	EXPECT_TRUE(sceneGraph.isReferenced(modelId));
	EXPECT_FALSE(sceneGraph.isReferenced(refId));
	EXPECT_FALSE(sceneGraph.removeNode(modelId, false));
	EXPECT_TRUE(sceneGraph.hasNode(modelId));
	EXPECT_TRUE(sceneGraph.removeNode(refId, false));
	EXPECT_FALSE(sceneGraph.isReferenced(modelId));
	EXPECT_TRUE(sceneGraph.removeNode(modelId, false));
}

TEST_F(SceneGraphTest, testReferenceSurvivesModelRecreationWithSameUUID) {
	voxel::RawVolume volume(voxel::Region(0, 0));
	SceneGraph sceneGraph;
	int modelId = InvalidNodeId;
	{
		SceneGraphNode model(SceneGraphNodeType::Model);
		model.setUnownedVolume(&volume);
		modelId = sceneGraph.emplace(core::move(model));
		ASSERT_NE(InvalidNodeId, modelId);
	}
	const core::UUID modelUUID = sceneGraph.node(modelId).uuid();
	SceneGraphNode reference(SceneGraphNodeType::ModelReference);
	ASSERT_TRUE(reference.setReference(sceneGraph.node(modelId)));
	EXPECT_EQ(modelUUID, reference.referenceUUID());

	EXPECT_TRUE(sceneGraph.removeNode(modelId, false));
	int newModelId = InvalidNodeId;
	{
		SceneGraphNode model(SceneGraphNodeType::Model, modelUUID);
		model.setUnownedVolume(&volume);
		newModelId = sceneGraph.emplace(core::move(model));
		ASSERT_NE(InvalidNodeId, newModelId);
	}
	EXPECT_NE(modelId, newModelId);
	EXPECT_EQ(modelUUID, reference.referenceUUID());
	EXPECT_EQ(&sceneGraph.node(newModelId), sceneGraph.findNodeByUUID(reference.referenceUUID()));
	const int refId = sceneGraph.emplace(core::move(reference));
	ASSERT_NE(InvalidNodeId, refId);
	EXPECT_TRUE(sceneGraph.validate());
}

TEST_F(SceneGraphTest, testActiveNodeUUID) {
	voxel::RawVolume volume(voxel::Region(0, 0));
	SceneGraph sceneGraph;
	int modelId = InvalidNodeId;
	{
		SceneGraphNode model(SceneGraphNodeType::Model);
		model.setUnownedVolume(&volume);
		modelId = sceneGraph.emplace(core::move(model));
		ASSERT_NE(InvalidNodeId, modelId);
	}
	ASSERT_TRUE(sceneGraph.setActiveNode(modelId));
	const core::UUID modelUUID = sceneGraph.node(modelId).uuid();
	EXPECT_EQ(modelUUID, sceneGraph.activeNodeUUID());

	int otherId = InvalidNodeId;
	{
		SceneGraphNode model(SceneGraphNodeType::Model);
		model.setUnownedVolume(&volume);
		otherId = sceneGraph.emplace(core::move(model));
		ASSERT_NE(InvalidNodeId, otherId);
	}
	const core::UUID otherUUID = sceneGraph.node(otherId).uuid();
	ASSERT_TRUE(sceneGraph.setActiveNode(otherUUID));
	EXPECT_EQ(otherId, sceneGraph.activeNode());
	EXPECT_EQ(otherUUID, sceneGraph.activeNodeUUID());
	EXPECT_FALSE(sceneGraph.setActiveNode(core::UUID()));
	EXPECT_EQ(otherId, sceneGraph.activeNode());
}

TEST_F(SceneGraphTest, testNodeByUUID) {
	voxel::RawVolume volume(voxel::Region(0, 0));
	SceneGraph sceneGraph;
	int modelId = InvalidNodeId;
	{
		SceneGraphNode model(SceneGraphNodeType::Model);
		model.setName("by-uuid");
		model.setUnownedVolume(&volume);
		modelId = sceneGraph.emplace(core::move(model));
		ASSERT_NE(InvalidNodeId, modelId);
	}
	const core::UUID modelUUID = sceneGraph.node(modelId).uuid();
	EXPECT_EQ(modelId, sceneGraph.node(modelUUID).id());
	EXPECT_EQ("by-uuid", sceneGraph.node(modelUUID).name());
	EXPECT_EQ(0, sceneGraph.node(core::UUID()).id());
}

TEST_F(SceneGraphTest, testForeachGroupVisitorSignatures) {
	voxel::RawVolume volume(voxel::Region(0, 0));
	SceneGraph sceneGraph;
	int modelId = InvalidNodeId;
	int lockedId = InvalidNodeId;
	{
		SceneGraphNode model(SceneGraphNodeType::Model);
		model.setUnownedVolume(&volume);
		modelId = sceneGraph.emplace(core::move(model));
		ASSERT_NE(InvalidNodeId, modelId);
	}
	{
		SceneGraphNode model(SceneGraphNodeType::Model);
		model.setUnownedVolume(&volume);
		model.setLocked(true);
		lockedId = sceneGraph.emplace(core::move(model));
		ASSERT_NE(InvalidNodeId, lockedId);
	}
	ASSERT_TRUE(sceneGraph.setActiveNode(modelId));

	int intVisits = 0;
	sceneGraph.foreachGroup([&](int nodeId) {
		EXPECT_EQ(modelId, nodeId);
		++intVisits;
	});
	EXPECT_EQ(1, intVisits);

	int uuidVisits = 0;
	const core::UUID modelUUID = sceneGraph.node(modelId).uuid();
	sceneGraph.foreachGroup([&](const core::UUID &nodeUUID) {
		EXPECT_EQ(modelUUID, nodeUUID);
		++uuidVisits;
	});
	EXPECT_EQ(1, uuidVisits);

	int refVisits = 0;
	sceneGraph.foreachGroup([&](SceneGraphNode &node) {
		EXPECT_EQ(modelId, node.id());
		++refVisits;
	});
	EXPECT_EQ(1, refVisits);

	ASSERT_TRUE(sceneGraph.setActiveNode(lockedId));
	int lockedVisits = 0;
	sceneGraph.foreachGroup([&](SceneGraphNode &node) {
		EXPECT_TRUE(node.locked());
		++lockedVisits;
	});
	EXPECT_EQ(1, lockedVisits);
}

TEST_F(SceneGraphTest, testForeachGroupRemoveLockedNode) {
	voxel::RawVolume volume(voxel::Region(0, 0));
	SceneGraph sceneGraph;
	core::Buffer<int> lockedIds;
	for (int i = 0; i < 4; ++i) {
		SceneGraphNode model(SceneGraphNodeType::Model);
		model.setUnownedVolume(&volume);
		model.setLocked(true);
		const int nodeId = sceneGraph.emplace(core::move(model));
		ASSERT_NE(InvalidNodeId, nodeId);
		lockedIds.push_back(nodeId);
	}
	ASSERT_TRUE(sceneGraph.setActiveNode(lockedIds[0]));

	const int removeId = lockedIds[1];
	int visits = 0;
	int removed = 0;
	sceneGraph.foreachGroup([&](SceneGraphNode &node) {
		++visits;
		EXPECT_TRUE(node.locked());
		if (node.id() == removeId) {
			ASSERT_TRUE(sceneGraph.removeNode(node.id(), false));
			++removed;
		}
	});
	EXPECT_EQ(4, visits);
	EXPECT_EQ(1, removed);
	EXPECT_FALSE(sceneGraph.hasNode(removeId));
	for (const int nodeId : lockedIds) {
		if (nodeId == removeId) {
			continue;
		}
		EXPECT_TRUE(sceneGraph.hasNode(nodeId));
	}
}

TEST_F(SceneGraphTest, testSetRootUUIDUpdatesIndex) {
	voxel::RawVolume volume(voxel::Region(0, 0));
	SceneGraph sceneGraph;
	const core::UUID oldRootUUID = sceneGraph.root().uuid();
	int modelId = InvalidNodeId;
	{
		SceneGraphNode model(SceneGraphNodeType::Model);
		model.setUnownedVolume(&volume);
		modelId = sceneGraph.emplace(core::move(model));
		ASSERT_NE(InvalidNodeId, modelId);
	}
	EXPECT_EQ(oldRootUUID, sceneGraph.node(modelId).parentUUID());
	ASSERT_NE(nullptr, sceneGraph.parentNode(sceneGraph.node(modelId)));

	const core::UUID newRootUUID = core::UUID::generate();
	sceneGraph.setRootUUID(newRootUUID);
	EXPECT_EQ(newRootUUID, sceneGraph.root().uuid());
	EXPECT_EQ(&sceneGraph.root(), sceneGraph.findNodeByUUID(newRootUUID));
	EXPECT_EQ(nullptr, sceneGraph.findNodeByUUID(oldRootUUID));

	// Children still point at the previous root UUID until remapped; parent walk must work for
	// nodes parented after the root UUID change (VENGI load order).
	int model2Id = InvalidNodeId;
	{
		SceneGraphNode model(SceneGraphNodeType::Model);
		model.setUnownedVolume(&volume);
		model2Id = sceneGraph.emplace(core::move(model));
		ASSERT_NE(InvalidNodeId, model2Id);
	}
	EXPECT_EQ(newRootUUID, sceneGraph.node(model2Id).parentUUID());
	ASSERT_NE(nullptr, sceneGraph.parentNode(sceneGraph.node(model2Id)));
	sceneGraph.updateTransforms();
}

TEST_F(SceneGraphTest, testRemoveAndChangeParentByUUID) {
	voxel::RawVolume volume(voxel::Region(0, 0));
	SceneGraph sceneGraph;
	int groupId = InvalidNodeId;
	{
		SceneGraphNode group(SceneGraphNodeType::Group);
		group.setName("group");
		groupId = sceneGraph.emplace(core::move(group));
		ASSERT_NE(InvalidNodeId, groupId);
	}
	const core::UUID groupUUID = sceneGraph.node(groupId).uuid();
	int modelId = InvalidNodeId;
	{
		SceneGraphNode model(SceneGraphNodeType::Model);
		model.setUnownedVolume(&volume);
		modelId = sceneGraph.emplace(core::move(model), groupUUID);
		ASSERT_NE(InvalidNodeId, modelId);
	}
	EXPECT_EQ(sceneGraph.node(groupId).uuid(), sceneGraph.node(modelId).parentUUID());
	EXPECT_TRUE(sceneGraph.hasNode(groupUUID));

	int siblingId = InvalidNodeId;
	{
		SceneGraphNode model(SceneGraphNodeType::Model);
		model.setUnownedVolume(&volume);
		siblingId = sceneGraph.emplace(core::move(model));
		ASSERT_NE(InvalidNodeId, siblingId);
	}
	const core::UUID modelUUID = sceneGraph.node(modelId).uuid();
	const core::UUID siblingUUID = sceneGraph.node(siblingId).uuid();
	ASSERT_TRUE(sceneGraph.canChangeParent(sceneGraph.node(modelId), siblingUUID));
	ASSERT_TRUE(sceneGraph.changeParent(modelUUID, siblingUUID));
	EXPECT_EQ(sceneGraph.node(siblingId).uuid(), sceneGraph.node(modelId).parentUUID());

	ASSERT_TRUE(sceneGraph.removeNode(modelUUID, false));
	EXPECT_FALSE(sceneGraph.hasNode(modelUUID));
	EXPECT_TRUE(sceneGraph.hasNode(siblingUUID));
}

TEST_F(SceneGraphTest, testNodeRoot) {
	SceneGraph sceneGraph;
	const SceneGraphNode &root = sceneGraph.node(0);
	EXPECT_EQ(0, root.id());
	EXPECT_EQ(SceneGraphNodeType::Root, root.type());
}

TEST_F(SceneGraphTest, testNode) {
	SceneGraph sceneGraph;
	{
		SceneGraphNode node(SceneGraphNodeType::Group);
		node.setName("node");
		sceneGraph.emplace(core::move(node));
	}
	const SceneGraphNode &groupNode = sceneGraph.node(1);
	EXPECT_EQ(SceneGraphNodeType::Group, groupNode.type());
	EXPECT_EQ(1, groupNode.id());
	EXPECT_EQ("node", groupNode.name());
}

TEST_F(SceneGraphTest, testPaletteMergeSingleNode) {
	SceneGraph sceneGraph;
	palette::Palette pal;
	pal.nippon();
	voxel::RawVolume v(voxel::Region(0, 1));
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.setUnownedVolume(&v);
		node.setName("model1");
		node.setPalette(pal);
		EXPECT_GT(sceneGraph.emplace(core::move(node), 0), 0);
	}
	const palette::Palette &palette = sceneGraph.mergePalettes(true);
	ASSERT_EQ(palette.colorCount(), pal.colorCount()) << palette << pal;
	for (int i = 0; i < pal.colorCount(); ++i) {
		const color::RGBA c1 = palette.color(i);
		const color::RGBA c2 = pal.color(i);
		ASSERT_EQ(c1, c2) << "Color at index " << i << " differs: " << color::print(c1, true)
						  << " != " << color::print(c2, true);
	}
	ASSERT_EQ(palette.hash(), pal.hash()) << palette << pal;
}

TEST_F(SceneGraphTest, testPaletteMergeSkipFirst) {
	SceneGraph sceneGraph;
	palette::Palette pal;
	pal.nippon();
	voxel::RawVolume v(voxel::Region(0, 1));
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.setUnownedVolume(&v);
		node.setName("model1");
		node.setPalette(pal);
		EXPECT_GT(sceneGraph.emplace(core::move(node), 0), 0);
	}
	const palette::Palette &palette = sceneGraph.mergePalettes(true, 0);
	ASSERT_EQ(palette.colorCount(), pal.colorCount()) << palette << pal;
}

TEST_F(SceneGraphTest, testPaletteMergeSkipLast) {
	SceneGraph sceneGraph;
	palette::Palette pal;
	pal.nippon();
	voxel::RawVolume v(voxel::Region(0, 1));
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.setUnownedVolume(&v);
		node.setName("model1");
		node.setPalette(pal);
		EXPECT_GT(sceneGraph.emplace(core::move(node), 0), 0);
	}
	const palette::Palette &palette = sceneGraph.mergePalettes(true, 255);
	ASSERT_EQ(palette.colorCount(), pal.colorCount()) << palette << pal;
}

TEST_F(SceneGraphTest, testPaletteMergeSamePalettes) {
	SceneGraph sceneGraph;
	palette::Palette pal;
	pal.nippon();
	voxel::RawVolume v(voxel::Region(0, 1));
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.setUnownedVolume(&v);
		node.setName("model1");
		node.setPalette(pal);
		EXPECT_GT(sceneGraph.emplace(core::move(node), 0), 0);
	}
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.setUnownedVolume(&v);
		node.setName("model2");
		node.setPalette(pal);
		EXPECT_GT(sceneGraph.emplace(core::move(node), 0), 0);
	}
	const palette::Palette &palette = sceneGraph.mergePalettes(true);
	ASSERT_EQ(palette.colorCount(), pal.colorCount()) << palette << pal;
	for (int i = 0; i < pal.colorCount(); ++i) {
		const color::RGBA c1 = palette.color(i);
		const color::RGBA c2 = pal.color(i);
		ASSERT_EQ(c1, c2) << "Color at index " << i << " differs: " << color::print(c1, true)
						  << " != " << color::print(c2, true);
	}
	ASSERT_EQ(palette.hash(), pal.hash()) << palette << pal;
}

TEST_F(SceneGraphTest, testPaletteMergeTooManyColors) {
	SceneGraph sceneGraph;
	{
		palette::Palette pal;
		pal.nippon();
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.createVolume(voxel::Region(0, 1));
		node.volume()->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
		node.setName("model");
		node.setPalette(pal);
		EXPECT_GT(sceneGraph.emplace(core::move(node), 0), 0);
	}
	{
		palette::Palette pal;
		pal.magicaVoxel();
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.createVolume(voxel::Region(0, 1));
		node.volume()->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 2));
		node.setName("model2");
		node.setPalette(pal);
		EXPECT_GT(sceneGraph.emplace(core::move(node), 0), 0);
	}
	const palette::Palette &palette = sceneGraph.mergePalettes(true);
	ASSERT_EQ(palette.colorCount(), 2) << palette;
}

TEST_F(SceneGraphTest, testMergeTwoSimpleVoxelNodes) {
	SceneGraph sceneGraph;
	palette::Palette nipponPal;
	nipponPal.nippon();
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.createVolume(voxel::Region(0, 0));
		node.volume()->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
		node.setName("model");
		node.setPalette(nipponPal);
		EXPECT_GT(sceneGraph.emplace(core::move(node), 0), 0);
	}
	palette::Palette mvPal;
	mvPal.magicaVoxel();
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.createVolume(voxel::Region(1, 1));
		node.volume()->setVoxel(1, 1, 1, voxel::createVoxel(voxel::VoxelType::Generic, 2));
		node.setName("model2");
		node.setPalette(mvPal);
		EXPECT_GT(sceneGraph.emplace(core::move(node), 0), 0);
	}
	const SceneGraph::MergeResult &mergeResult = sceneGraph.merge();
	core::ScopedPtr<voxel::RawVolume> mergedVolume(mergeResult.volume());
	const palette::Palette &mergedPalette = mergeResult.palette();
	ASSERT_NE(nullptr, mergedVolume);
	EXPECT_EQ(2, mergedVolume->region().getWidthInVoxels());

	const voxel::Voxel &v1 = mergedVolume->voxel(0, 0, 0);
	EXPECT_TRUE(voxel::isBlocked(v1.getMaterial()));
	const color::RGBA &c1 = mergedPalette.color(v1.getColor());
	EXPECT_COLOR_NEAR(nipponPal.color(1), c1, 0.0f) << mergedPalette << color::print(nipponPal.color(1));

	const voxel::Voxel &v2 = mergedVolume->voxel(1, 1, 1);
	EXPECT_TRUE(voxel::isBlocked(v2.getMaterial()));
	const color::RGBA &c2 = mergedPalette.color(v2.getColor());
	EXPECT_COLOR_NEAR(mvPal.color(2), c2, 0.0f) << mergedPalette << color::print(mvPal.color(2));
}

TEST_F(SceneGraphTest, testMergeTwoSimpleVoxelNodesWithTransforms) {
	SceneGraph sceneGraph;
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.createVolume(voxel::Region(0, 0));
		node.volume()->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
		node.setName("model");
		EXPECT_GT(sceneGraph.emplace(core::move(node), 0), 0);
	}
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.createVolume(voxel::Region(0, 0));
		node.volume()->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 2));
		node.setName("model2");
		SceneGraphTransform transform;
		transform.setWorldTranslation(math::Vec3f(-1, 1, 1));
		node.setTransform(0, transform);
		EXPECT_GT(sceneGraph.emplace(core::move(node), 0), 0);
	}
	sceneGraph.updateTransforms();
	const SceneGraph::MergeResult &mergeResult = sceneGraph.merge(true);
	core::ScopedPtr<voxel::RawVolume> mergedVolume(mergeResult.volume());
	ASSERT_NE(nullptr, mergedVolume);
	ASSERT_EQ(mergedVolume->region(), voxel::Region(-1, 0, 0, 0, 1, 1));
	EXPECT_EQ(2, mergedVolume->region().getWidthInVoxels());

	const voxel::Voxel &v1 = mergedVolume->voxel(0, 0, 0);
	EXPECT_TRUE(voxel::isBlocked(v1.getMaterial()));
	EXPECT_EQ(1, v1.getColor());

	const voxel::Voxel &v2 = mergedVolume->voxel(-1, 1, 1);
	EXPECT_TRUE(voxel::isBlocked(v2.getMaterial()));
	EXPECT_EQ(2, v2.getColor());
}

TEST_F(SceneGraphTest, testChildren) {
	SceneGraph sceneGraph;
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.createVolume(voxel::Region(0, 1));
		node.setName("model");
		EXPECT_EQ(1, sceneGraph.emplace(core::move(node), 0))
			<< "Unexpected node id returned - root node is 0 - next should be 1";
	}
	{
		SceneGraphNode node(SceneGraphNodeType::Group);
		node.setName("group");
		EXPECT_EQ(2, sceneGraph.emplace(core::move(node), 1));
	}
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.createVolume(voxel::Region(0, 1));
		node.setName("model2");
		EXPECT_EQ(3, sceneGraph.emplace(core::move(node), 2));
	}
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.createVolume(voxel::Region(0, 1));
		node.setName("model");
		EXPECT_EQ(4, sceneGraph.emplace(core::move(node), 1));
	}
	EXPECT_EQ(sceneGraph.node(1).uuid(), sceneGraph.root().children()[0]);
	ASSERT_TRUE(sceneGraph.hasNode(1));
	const SceneGraphNode &modelNode = sceneGraph.node(1);
	EXPECT_EQ(SceneGraphNodeType::Model, modelNode.type());
	EXPECT_EQ(1, modelNode.id());
	EXPECT_EQ("model", modelNode.name());
	ASSERT_EQ(2u, modelNode.children().size());
	EXPECT_EQ(sceneGraph.node(2).uuid(), modelNode.children()[0]) << "First child should be the node with the id 2";
	ASSERT_TRUE(sceneGraph.hasNode(2));
	EXPECT_EQ(modelNode.uuid(), sceneGraph.node(2).parentUUID());
	EXPECT_EQ(sceneGraph.node(4).uuid(), modelNode.children()[1]) << "Second child should be the node with the id 4";
	ASSERT_TRUE(sceneGraph.hasNode(4));
	EXPECT_EQ(modelNode.uuid(), sceneGraph.node(4).parentUUID());
	EXPECT_EQ(3u, sceneGraph.size(SceneGraphNodeType::Model));
	ASSERT_EQ(1u, sceneGraph.root().children().size());
}

TEST_F(SceneGraphTest, testRemove) {
	SceneGraph sceneGraph;
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.createVolume(voxel::Region(0, 1));
		node.setName("node");
		sceneGraph.emplace(core::move(node));
	}
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.createVolume(voxel::Region(0, 1));
		node.setName("children");
		sceneGraph.emplace(core::move(node), 1);
	}
	EXPECT_EQ(2u, sceneGraph.size(SceneGraphNodeType::Model));
	EXPECT_TRUE(sceneGraph.removeNode(1, true));
	EXPECT_EQ(0u, sceneGraph.size(SceneGraphNodeType::Model));
	EXPECT_TRUE(sceneGraph.empty(SceneGraphNodeType::Model));
}

TEST_F(SceneGraphTest, testMerge) {
	SceneGraph sceneGraph;
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.setName("node1");
		voxel::RawVolume *v = new voxel::RawVolume(voxel::Region(0, 1));
		v->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
		v->setVoxel(1, 1, 1, voxel::createVoxel(voxel::VoxelType::Generic, 1));
		node.setVolume(v);
		sceneGraph.emplace(core::move(node));
	}
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.setName("node2");
		voxel::RawVolume *v = new voxel::RawVolume(voxel::Region(1, 2));
		v->setVoxel(1, 1, 1, voxel::createVoxel(voxel::VoxelType::Generic, 2));
		v->setVoxel(2, 2, 2, voxel::createVoxel(voxel::VoxelType::Generic, 2));
		node.setVolume(v);
		sceneGraph.emplace(core::move(node));
	}
	EXPECT_EQ(2u, sceneGraph.size(SceneGraphNodeType::AllModels));
	SceneGraph::MergeResult merged = sceneGraph.merge();
	core::ScopedPtr<voxel::RawVolume> v(merged.volume());
	ASSERT_NE(nullptr, v);
	EXPECT_EQ(3, v->region().getWidthInVoxels()) << v->region().toString();
	EXPECT_TRUE(voxel::isBlocked(v->voxel(1, 1, 1).getMaterial()));
}

TEST_F(SceneGraphTest, testMergeManySamePaletteChunks) {
	SceneGraph sceneGraph;
	palette::Palette pal;
	pal.minecraft();
	const voxel::Voxel solid = voxel::createVoxel(voxel::VoxelType::Generic, 1);
	// Simulate a small MCA-style region: several non-overlapping chunk volumes sharing one palette.
	for (int cz = 0; cz < 4; ++cz) {
		for (int cx = 0; cx < 4; ++cx) {
			SceneGraphNode node(SceneGraphNodeType::Model);
			const voxel::Region region(cx * 16, 0, cz * 16, cx * 16 + 15, 7, cz * 16 + 15);
			voxel::RawVolume *v = new voxel::RawVolume(region);
			v->setVoxel(region.getLowerCorner(), solid);
			v->setVoxel(region.getUpperCorner(), solid);
			node.setVolume(v);
			node.setPalette(pal);
			ASSERT_GT(sceneGraph.emplace(core::move(node)), 0);
		}
	}
	ASSERT_TRUE(sceneGraph.checkSamePalette());
	SceneGraph::MergeResult merged = sceneGraph.merge();
	core::ScopedPtr<voxel::RawVolume> v(merged.volume());
	ASSERT_NE(nullptr, v);
	EXPECT_EQ(voxel::Region(0, 0, 0, 63, 7, 63), v->region());
	EXPECT_TRUE(voxel::isBlocked(v->voxel(0, 0, 0).getMaterial()));
	EXPECT_TRUE(voxel::isBlocked(v->voxel(63, 7, 63).getMaterial()));
	EXPECT_EQ(1, v->voxel(0, 0, 0).getColor());
	EXPECT_EQ(1, v->voxel(63, 7, 63).getColor());
}

TEST_F(SceneGraphTest, testSceneOBB) {
	SceneGraph sceneGraph;
	voxel::RawVolume v(voxel::Region(2, 3));
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.setUnownedVolume(&v);
		node.localTranslate(-v.region().calcCenterf());
		node.setPivot(math::Vec3f(0.0f));
		ASSERT_EQ(1, sceneGraph.emplace(core::move(node)));
		sceneGraph.updateTransforms();
	}
	const math::OBBF &obb = sceneGraph.sceneOBB(sceneGraph.node(1), 0);
	const math::Vec3f &center = obb.origin();
	EXPECT_FLOAT_EQ(0.0f, center.x);
	EXPECT_FLOAT_EQ(0.0f, center.y);
	EXPECT_FLOAT_EQ(0.0f, center.z);

	const math::Vec3f &extents = obb.extents();
	EXPECT_FLOAT_EQ(1.0f, extents.x);
	EXPECT_FLOAT_EQ(1.0f, extents.y);
	EXPECT_FLOAT_EQ(1.0f, extents.z);
}

TEST_F(SceneGraphTest, DISABLED_testSceneOBBScale) {
	SceneGraph sceneGraph;
	voxel::RawVolume v(voxel::Region(2, 3));
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.setUnownedVolume(&v);
		node.localTranslate(math::Vec3f(-3.0f));
		node.transform(0).setLocalScale({2.0f, 2.0f, 2.0f});
		node.setPivot(math::Vec3f(0.0f));
		ASSERT_EQ(1, sceneGraph.emplace(core::move(node)));
		sceneGraph.updateTransforms();
	}
	const math::OBBF &obb = sceneGraph.sceneOBB(sceneGraph.node(1), 0);
	const math::Vec3f &center = obb.origin();
	EXPECT_FLOAT_EQ(0.0f, center.x);
	EXPECT_FLOAT_EQ(0.0f, center.y);
	EXPECT_FLOAT_EQ(0.0f, center.z);

	const math::Vec3f &extents = obb.extents();
	EXPECT_FLOAT_EQ(2.0f, extents.x);
	EXPECT_FLOAT_EQ(2.0f, extents.y);
	EXPECT_FLOAT_EQ(2.0f, extents.z);
}

TEST_F(SceneGraphTest, testNodeSceneRegion_1) {
	SceneGraph sceneGraph;
	voxel::RawVolume v(voxel::Region(-3, 3));
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.setUnownedVolume(&v);
		node.localTranslate(math::Vec3f(10.0f, 11.0f, 12.0f));
		node.setPivot(math::Vec3f(0.5f));
		ASSERT_EQ(1, sceneGraph.emplace(core::move(node)));
		sceneGraph.updateTransforms();
	}
	const voxel::Region &region = sceneGraph.sceneRegion(sceneGraph.node(1));
	const math::Vec3i &mins = region.getLowerCorner();
	const math::Vec3i &maxs = region.getUpperCorner();
	EXPECT_EQ(3, mins.x);
	EXPECT_EQ(4, mins.y);
	EXPECT_EQ(5, mins.z);
	EXPECT_EQ(10, maxs.x);
	EXPECT_EQ(11, maxs.y);
	EXPECT_EQ(12, maxs.z);
}

TEST_F(SceneGraphTest, testNodeSceneRegion_2) {
	SceneGraph sceneGraph;
	voxel::RawVolume v(voxel::Region(0, 3));
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.setUnownedVolume(&v);
		node.localTranslate(math::Vec3f(10.0f, 11.0f, 12.0f));
		node.setPivot(math::Vec3f(0.0f));
		ASSERT_EQ(1, sceneGraph.emplace(core::move(node)));
		sceneGraph.updateTransforms();
	}
	const voxel::Region &region = sceneGraph.sceneRegion(sceneGraph.node(1));
	const math::Vec3i &mins = region.getLowerCorner();
	const math::Vec3i &maxs = region.getUpperCorner();
	EXPECT_EQ(10, mins.x);
	EXPECT_EQ(11, mins.y);
	EXPECT_EQ(12, mins.z);
	EXPECT_EQ(13, maxs.x);
	EXPECT_EQ(14, maxs.y);
	EXPECT_EQ(15, maxs.z);
}

TEST_F(SceneGraphTest, testMergeWithTranslation) {
	SceneGraph sceneGraph;
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.setName("node1");
		voxel::RawVolume *v = new voxel::RawVolume(voxel::Region(0, 10));
		v->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
		v->setVoxel(1, 1, 1, voxel::createVoxel(voxel::VoxelType::Generic, 1));
		node.setVolume(v);
		SceneGraphTransform transform;
		transform.setWorldTranslation(math::Vec3f(-10));
		node.setTransform(0, transform);
		sceneGraph.emplace(core::move(node));
		// [-10, 0]
	}
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.setName("node2");
		voxel::RawVolume *v = new voxel::RawVolume(voxel::Region(1, 5));
		v->setVoxel(2, 2, 2, voxel::createVoxel(voxel::VoxelType::Generic, 2));
		node.setVolume(v);
		SceneGraphTransform transform;
		transform.setWorldTranslation(math::Vec3f(10));
		node.setTransform(0, transform);
		sceneGraph.emplace(core::move(node));
		// [11, 15]
	}
	sceneGraph.updateTransforms();
	SceneGraph::MergeResult merged = sceneGraph.merge();
	core::ScopedPtr<voxel::RawVolume> v(merged.volume());
	ASSERT_NE(nullptr, v);
	EXPECT_EQ(23, v->region().getWidthInVoxels())
		<< "the region of both nodes combined and cropped (sparse volume) should be 23 voxels wide";
	EXPECT_TRUE(voxel::isBlocked(v->voxel(-9, -9, -9).getMaterial()));
	EXPECT_TRUE(voxel::isBlocked(v->voxel(12, 12, 12).getMaterial()));
}

TEST_F(SceneGraphTest, testMergeWithTranslationAndPivot) {
	SceneGraph sceneGraph;
	const int expectedWidthNode1 = 11;
	const int expectedWidthNode2 = 5;
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.setName("node1");
		voxel::RawVolume *v = new voxel::RawVolume(voxel::Region(0, 10));
		EXPECT_EQ(expectedWidthNode1, v->region().getWidthInVoxels());
		v->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
		v->setVoxel(1, 1, 1, voxel::createVoxel(voxel::VoxelType::Generic, 1));
		node.setVolume(v);
		SceneGraphTransform transform;
		transform.setWorldTranslation(math::Vec3f(-10));
		node.setTransform(0, transform);
		node.setPivot(math::Vec3f(1.0f) / math::Vec3f(v->region().getDimensionsInVoxels()));
		EXPECT_EQ(1, sceneGraph.emplace(core::move(node)));
	}
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.setName("node2");
		voxel::RawVolume *v = new voxel::RawVolume(voxel::Region(1, 5));
		EXPECT_EQ(expectedWidthNode2, v->region().getWidthInVoxels());
		v->setVoxel(2, 2, 2, voxel::createVoxel(voxel::VoxelType::Generic, 2));
		v->setVoxel(5, 5, 5, voxel::createVoxel(voxel::VoxelType::Generic, 2));
		node.setVolume(v);
		SceneGraphTransform transform;
		transform.setWorldTranslation(math::Vec3f(10));
		node.setTransform(0, transform);
		node.setPivot(math::Vec3f(0.0f));
		EXPECT_EQ(2, sceneGraph.emplace(core::move(node)));
	}
	sceneGraph.updateTransforms();

	const voxel::Region &node1Region = sceneGraph.sceneRegion(sceneGraph.node(1));
	// without pivot it would be (-10, 0)
	EXPECT_EQ(voxel::Region(-11, -1), node1Region);

	const voxel::Region &node2Region = sceneGraph.sceneRegion(sceneGraph.node(2));
	EXPECT_EQ(voxel::Region(11, 15), node2Region);

	voxel::Region completeRegion = node1Region;
	completeRegion.accumulate(node2Region);

	SceneGraph::MergeResult merged = sceneGraph.merge();
	core::ScopedPtr<voxel::RawVolume> v(merged.volume());
	ASSERT_NE(nullptr, v);
	EXPECT_EQ(completeRegion, v->region());
	EXPECT_EQ(27, v->region().getWidthInVoxels());
	EXPECT_TRUE(voxel::isBlocked(v->voxel(-10, -10, -10).getMaterial()));
	EXPECT_TRUE(voxel::isBlocked(v->voxel(12, 12, 12).getMaterial()));
}

TEST_F(SceneGraphTest, testMergeWithTranslationPivotAndRotation) {
	SceneGraph sceneGraph;
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.setName("node1");
		voxel::RawVolume *v = new voxel::RawVolume(voxel::Region(0, 10));
		v->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
		v->setVoxel(1, 1, 1, voxel::createVoxel(voxel::VoxelType::Generic, 1));
		node.setVolume(v);
		const math::Vec3f euler(45.0f, 0.0f, 0.0f);
		SceneGraphTransform transform;
		transform.setWorldOrientation(math::Quatf(euler));
		transform.setWorldTranslation(math::Vec3f(-10));
		node.setTransform(0, transform);
		node.setPivot(math::Vec3f(1.0f) / math::Vec3f(v->region().getDimensionsInVoxels()));
		sceneGraph.emplace(core::move(node));
	}
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.setName("node2");
		voxel::RawVolume *v = new voxel::RawVolume(voxel::Region(1, 5));
		v->setVoxel(2, 2, 2, voxel::createVoxel(voxel::VoxelType::Generic, 2));
		node.setVolume(v);
		const math::Vec3f euler(0.0f, 45.0f, 0.0f);
		SceneGraphTransform transform;
		transform.setWorldOrientation(math::Quatf(euler));
		transform.setWorldTranslation(math::Vec3f(10));
		node.setTransform(0, transform);
		node.setPivot(math::Vec3f(0.0f));
		sceneGraph.emplace(core::move(node));
	}
	sceneGraph.updateTransforms();
	SceneGraph::MergeResult merged = sceneGraph.merge();
	core::ScopedPtr<voxel::RawVolume> v(merged.volume());
	ASSERT_NE(nullptr, v);
	EXPECT_EQ(25, v->region().getWidthInVoxels());
	EXPECT_TRUE(voxel::isBlocked(v->voxel(-10, -10, -10).getMaterial()));
	EXPECT_TRUE(voxel::isBlocked(v->voxel(13, 12, 9).getMaterial()));
}

TEST_F(SceneGraphTest, testKeyframes) {
	SceneGraphNode node(SceneGraphNodeType::Group);
	EXPECT_EQ(InvalidKeyFrame, node.addKeyFrame(0));
	for (int i = 0; i < 10; ++i) {
		EXPECT_EQ((scenegraph::KeyFrameIndex)0, node.keyFrameForFrame(i))
			<< "Failed to get the correct key frame for frame " << i;
	}
	const SceneGraphKeyFrames &kfs = *node.keyFrames();
	EXPECT_EQ(1u, kfs.size());
	EXPECT_NE(InvalidKeyFrame, node.addKeyFrame(6));
	for (int i = 6; i < 10; ++i) {
		EXPECT_EQ((scenegraph::KeyFrameIndex)1, node.keyFrameForFrame(i))
			<< "Failed to get the correct key frame for frame " << i;
	}
	EXPECT_EQ(2u, kfs.size());
	EXPECT_TRUE(node.removeKeyFrame(6));
	EXPECT_EQ(1u, kfs.size());
	EXPECT_NE(InvalidKeyFrame, node.addKeyFrame(6));
	EXPECT_TRUE(node.removeKeyFrame(8));
	EXPECT_EQ(1u, kfs.size());
}

TEST_F(SceneGraphTest, testMoveParentAsNewChild) {
	SceneGraph sceneGraph;
	int originalParentNodeId = 1;
	int originalChildNodeId = 2;
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.createVolume(voxel::Region(0, 1));
		node.setName("originalparent");
		EXPECT_EQ(originalParentNodeId, sceneGraph.emplace(core::move(node), 0))
			<< "Unexpected node id returned - root node is 0 - next should be 1";
	}
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.createVolume(voxel::Region(0, 1));
		node.setName("originalchild");
		EXPECT_EQ(originalChildNodeId, sceneGraph.emplace(core::move(node), originalParentNodeId));
	}
	ASSERT_FALSE(sceneGraph.changeParent(originalParentNodeId, originalChildNodeId));
}

TEST_F(SceneGraphTest, testMove) {
	SceneGraph sceneGraph;
	int originalParentNodeId = 1;
	int originalChildNodeId = 2;
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.createVolume(voxel::Region(0, 1));
		node.setName("model1");
		EXPECT_EQ(originalParentNodeId, sceneGraph.emplace(core::move(node), 0))
			<< "Unexpected node id returned - root node is 0 - next should be 1";
	}
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.createVolume(voxel::Region(0, 1));
		node.setName("model2");
		EXPECT_EQ(originalChildNodeId, sceneGraph.emplace(core::move(node), 0));
	}
	ASSERT_TRUE(sceneGraph.changeParent(originalParentNodeId, originalChildNodeId));
	ASSERT_EQ(1u, sceneGraph.root().children().size()) << "Expected to have one child after the move";
	ASSERT_EQ(sceneGraph.node(originalChildNodeId).uuid(), sceneGraph.root().children().front());
	const SceneGraphNode &newParentNode = sceneGraph.node(originalChildNodeId);
	ASSERT_EQ(1u, newParentNode.children().size());
	ASSERT_EQ(sceneGraph.node(originalParentNodeId).uuid(), newParentNode.children().front());
	for (auto iter = sceneGraph.beginModel(); iter != sceneGraph.end(); ++iter) {
		const SceneGraphNode &node = *iter;
		EXPECT_FALSE(node.transform(0).dirty())
			<< "node " << node.name().c_str() << " still has a dirty transform after the move";
	}
}

TEST_F(SceneGraphTest, testAddKeyFrame) {
	SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
	EXPECT_EQ(InvalidKeyFrame, node.addKeyFrame(0));
	EXPECT_EQ(1, node.addKeyFrame(10));
	EXPECT_EQ(2, node.addKeyFrame(20));
	EXPECT_EQ(InvalidKeyFrame, node.addKeyFrame(20));
}

TEST_F(SceneGraphTest, testMoveKeyFrame) {
	SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
	EXPECT_EQ(1, node.addKeyFrame(10));
	EXPECT_TRUE(node.hasKeyFrame(10));
	EXPECT_FALSE(node.moveKeyFrame(10, 10));
	EXPECT_FALSE(node.moveKeyFrame(10, 0)) << "Target frame 0 is already occupied";
	EXPECT_FALSE(node.moveKeyFrame(99, 50)) << "Source keyframe does not exist";
	EXPECT_TRUE(node.moveKeyFrame(10, 50));
	EXPECT_FALSE(node.hasKeyFrame(10));
	EXPECT_TRUE(node.hasKeyFrame(50));
	EXPECT_EQ((scenegraph::KeyFrameIndex)1, node.keyFrameForFrame(50));
	EXPECT_TRUE(node.keyFramesValidate());
}

TEST_F(SceneGraphTest, testAddKeyFrameValidateTranslate) {
	SceneGraph sceneGraph;
	voxel::RawVolume v(voxel::Region(0, 0));
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.setUnownedVolume(&v);
		sceneGraph.emplace(core::move(node));
	}
	ASSERT_FALSE(sceneGraph.animations().empty());
	ASSERT_TRUE(sceneGraph.setAnimation(sceneGraph.animations()[0]));

	{
		SceneGraphNode &node = sceneGraph.node(1);
		EXPECT_EQ(1, node.addKeyFrame(1));
		EXPECT_EQ(2, node.addKeyFrame(10));
		EXPECT_EQ(3, node.addKeyFrame(20));
		EXPECT_EQ(3, node.addKeyFrame(15)) << "Expected to insert a new key frame at index 3 (sorting by frameIdx)";
		EXPECT_EQ(5, node.addKeyFrame(30));
	}
}

TEST_F(SceneGraphTest, testKeyFrameTransformLerp) {
	SceneGraph sceneGraph;
	voxel::RawVolume v(voxel::Region(0, 0));
	int firstNodeId;
	int secondNodeId;
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.setUnownedVolume(&v);
		node.setName("Parent");
		firstNodeId = sceneGraph.emplace(core::move(node));
	}
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.setUnownedVolume(&v);
		node.setName("Child");
		secondNodeId = sceneGraph.emplace(core::move(node), firstNodeId);
	}
	ASSERT_FALSE(sceneGraph.animations().empty());
	ASSERT_TRUE(sceneGraph.setAnimation(sceneGraph.animations()[0]));
	{
		SceneGraphNode &parentNode1 = sceneGraph.node(firstNodeId);
		SceneGraphTransform transform;
		transform.setWorldTranslation(math::Vec3f(100.0f, 0.0, 0.0f));
		transform.setWorldOrientation(math::Quatf(math::Vec3f(math::radians(90.0f), 0.0f, 0.0f)));
		EXPECT_EQ(1, parentNode1.addKeyFrame(20)) << "Expected to get key frame index 1";
		parentNode1.keyFrame(1).setTransform(transform);
		sceneGraph.updateTransforms();
	}
	{
		const SceneGraphNode &parentNode1 = sceneGraph.node(firstNodeId);
		const FrameTransform &transform = sceneGraph.transformForFrame(parentNode1, 20);
		math::Vec3f scale;
		math::Quatf orientation;
		math::Vec3f translation;
		transform.decompose(scale, orientation, translation);
		EXPECT_FLOAT_EQ(translation.x, 100.0f);
		EXPECT_FLOAT_EQ(translation.x, 100.0f);
		EXPECT_FLOAT_EQ(math::eulerAngles(orientation).x, math::radians(90.0f));
	}
	{
		const SceneGraphNode &childNode2 = sceneGraph.node(secondNodeId);
		const FrameTransform &transform = sceneGraph.transformForFrame(childNode2, 20);
		math::Vec3f scale;
		math::Quatf orientation;
		math::Vec3f translation;
		transform.decompose(scale, orientation, translation);
		EXPECT_FLOAT_EQ(translation.x, 100.0f) << "The child node should also get the world translation of the parent";
		EXPECT_FLOAT_EQ(math::eulerAngles(orientation).x, math::radians(90.0f));
	}
	{
		const SceneGraphNode &childNode2 = sceneGraph.node(secondNodeId);
		const FrameTransform &transform = sceneGraph.transformForFrame(childNode2, 10);
		math::Vec3f scale;
		math::Quatf orientation;
		math::Vec3f translation;
		transform.decompose(scale, orientation, translation);
		EXPECT_FLOAT_EQ(translation.x, 50.0f) << "The child node should also get the world translation of the parent";
		EXPECT_FLOAT_EQ(math::eulerAngles(orientation).x, math::radians(45.0f));
	}
}

TEST_F(SceneGraphTest, testKeyFrameTransformParentRotation) {
	SceneGraph sceneGraph;
	voxel::RawVolume v(voxel::Region(0, 0));
	int firstNodeId;
	int secondNodeId;
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.setUnownedVolume(&v);
		node.setName("Parent");
		SceneGraphTransform transform;
		transform.setWorldOrientation(math::Quatf(math::Vec3f(math::radians(180.0f), 0.0f, 0.0f)));
		node.setTransform(0, transform);
		firstNodeId = sceneGraph.emplace(core::move(node));
	}
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.setUnownedVolume(&v);
		node.setName("Child");
		secondNodeId = sceneGraph.emplace(core::move(node), firstNodeId);
	}
	sceneGraph.updateTransforms();
	{
		const SceneGraphNode &childNode2 = sceneGraph.node(secondNodeId);
		const FrameTransform &transform = sceneGraph.transformForFrame(childNode2, 0);
		math::Vec3f scale;
		math::Quatf orientation;
		math::Vec3f translation;
		transform.decompose(scale, orientation, translation);
		EXPECT_FLOAT_EQ(math::abs(math::eulerAngles(orientation).x), math::radians(180.0f));
	}
	{
		const SceneGraphNode &childNode2 = sceneGraph.node(secondNodeId);
		const FrameTransform &transform = sceneGraph.transformForFrame(childNode2, 1);
		math::Vec3f scale;
		math::Quatf orientation;
		math::Vec3f translation;
		transform.decompose(scale, orientation, translation);
		EXPECT_FLOAT_EQ(math::abs(math::eulerAngles(orientation).x), math::radians(180.0f));
	}
}

TEST_F(SceneGraphTest, testKeyFrameTransformParentRotation2) {
	SceneGraph sceneGraph;
	voxel::RawVolume v(voxel::Region(0, 0));
	int firstNodeId;
	int secondNodeId;
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.setUnownedVolume(&v);
		node.setName("Parent");
		SceneGraphTransform transform0;
		transform0.setWorldOrientation(math::Quatf(math::Vec3f(math::radians(-180.0f), 0.0f, 0.0f)));
		node.setTransform(0, transform0);
		node.keyFrame(1).frameIdx = 40;
		node.keyFrame(1).transform().setWorldOrientation(math::Quatf(math::Vec3f(0.0f, 0.0f, 0.0f)));
		firstNodeId = sceneGraph.emplace(core::move(node));
	}
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.setUnownedVolume(&v);
		node.setName("Child");
		secondNodeId = sceneGraph.emplace(core::move(node), firstNodeId);
	}
	sceneGraph.updateTransforms();
	{
		const SceneGraphNode &childNode2 = sceneGraph.node(secondNodeId);
		const FrameTransform &transform = sceneGraph.transformForFrame(childNode2, 0);
		math::Vec3f scale;
		math::Quatf orientation;
		math::Vec3f translation;
		transform.decompose(scale, orientation, translation);
		EXPECT_FLOAT_EQ(math::abs(math::eulerAngles(orientation).x), math::radians(180.0f));
	}
	{
		const SceneGraphNode &childNode2 = sceneGraph.node(secondNodeId);
		const FrameTransform &transform = sceneGraph.transformForFrame(childNode2, 20);
		math::Vec3f scale;
		math::Quatf orientation;
		math::Vec3f translation;
		transform.decompose(scale, orientation, translation);
		EXPECT_FLOAT_EQ(math::abs(math::eulerAngles(orientation).x), math::radians(90.0f));
	}
}

TEST_F(SceneGraphTest, testSceneRegion) {
	SceneGraph sceneGraph;
	voxel::RawVolume v(voxel::Region(-3, 3));
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.setUnownedVolume(&v);
		node.localTranslate(math::Vec3f(10.0f, 11.0f, 12.0f));
		node.setPivot(math::Vec3f(0.0f));
		sceneGraph.emplace(core::move(node));
	}
#if 0
	voxel::RawVolume v2(voxel::Region(-13, 13));
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.setUnownedVolume(&v2);
		node.translate(math::Vec3f(1.0f, 1.0f, 2.0f));
		node.setPivot(math::Vec3f(0.0f));
		sceneGraph.emplace(core::move(node));
	}
#endif
	sceneGraph.updateTransforms();
	const voxel::Region sceneRegion = sceneGraph.sceneRegion();
	const math::Vec3i &mins = sceneRegion.getLowerCorner();
	const math::Vec3i &maxs = sceneRegion.getUpperCorner();

	EXPECT_EQ(7, mins.x);
	EXPECT_EQ(8, mins.y);
	EXPECT_EQ(9, mins.z);
	EXPECT_EQ(13, maxs.x);
	EXPECT_EQ(14, maxs.y);
	EXPECT_EQ(15, maxs.z);
}

TEST_F(SceneGraphTest, testSetAnimation) {
	SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
	EXPECT_TRUE(node.addAnimation("Test"));
	EXPECT_TRUE(node.addAnimation("Test2"));
	EXPECT_FALSE(node.addAnimation("Test"));
	EXPECT_TRUE(node.removeAnimation("Test2"));
	EXPECT_FALSE(node.removeAnimation("Test2"));
	EXPECT_TRUE(node.setAnimation("Test"));
	EXPECT_TRUE(node.setAnimation("Test2"));
	EXPECT_TRUE(node.removeAnimation("Test2"));
}

TEST_F(SceneGraphTest, testSceneGraphKeyFramesMap) {
	SceneGraphKeyFramesMap keyFramesMap;
	SceneGraphKeyFrames frames;
	frames.emplace_back(SceneGraphKeyFrame{});
	keyFramesMap.emplace("Test", core::move(frames));
}

TEST_F(SceneGraphTest, testChildRotationFlipping) {
	SceneGraph sceneGraph;
	int parentId = InvalidNodeId;
	{
		SceneGraphNode node(SceneGraphNodeType::Group);
		node.setName("parent");
		SceneGraphTransform transform;
		// Rotate parent 90 degrees around Y
		transform.setLocalOrientation(math::angleAxis(math::radians(90.0f), math::Vec3f(0.0f, 1.0f, 0.0f)));
		node.setTransform(0, transform);
		parentId = sceneGraph.emplace(core::move(node));
	}
	int childId = InvalidNodeId;
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.setName("child");
		node.createVolume(voxel::Region(0, 0));
		SceneGraphTransform transform;
		// Rotate child 90 degrees around X
		transform.setLocalOrientation(math::angleAxis(math::radians(90.0f), math::Vec3f(1.0f, 0.0f, 0.0f)));
		node.setTransform(0, transform);
		childId = sceneGraph.emplace(core::move(node), parentId);
	}

	sceneGraph.updateTransforms();
	const math::Mat4f worldMatrix = sceneGraph.worldMatrix(sceneGraph.node(childId), 0);
	// Expected: Parent Rotation * Child Rotation
	// R_p = RotY(90)
	// R_c = RotX(90)
	// World = R_p * R_c

	math::Quatf qp = math::angleAxis(math::radians(90.0f), math::Vec3f(0.0f, 1.0f, 0.0f));
	math::Quatf qc = math::angleAxis(math::radians(90.0f), math::Vec3f(1.0f, 0.0f, 0.0f));
	math::Mat4f expected = math::mat4_cast(qp) * math::mat4_cast(qc);

	// Check if they match
	// We can check basis vectors
	math::Vec3f expectedRight = math::Vec3f(expected[0]);
	math::Vec3f expectedUp = math::Vec3f(expected[1]);
	math::Vec3f expectedForward = math::Vec3f(expected[2]);

	math::Vec3f actualRight = math::Vec3f(worldMatrix[0]);
	math::Vec3f actualUp = math::Vec3f(worldMatrix[1]);
	math::Vec3f actualForward = math::Vec3f(worldMatrix[2]);

	EXPECT_NEAR(expectedRight.x, actualRight.x, 0.001f);
	EXPECT_NEAR(expectedRight.y, actualRight.y, 0.001f);
	EXPECT_NEAR(expectedRight.z, actualRight.z, 0.001f);
	EXPECT_NEAR(expectedUp.x, actualUp.x, 0.001f);
	EXPECT_NEAR(expectedUp.y, actualUp.y, 0.001f);
	EXPECT_NEAR(expectedUp.z, actualUp.z, 0.001f);
	EXPECT_NEAR(expectedForward.x, actualForward.x, 0.001f);
	EXPECT_NEAR(expectedForward.y, actualForward.y, 0.001f);
	EXPECT_NEAR(expectedForward.z, actualForward.z, 0.001f);
}

TEST_F(SceneGraphTest, testTransformCacheInvalidation) {
	SceneGraph sceneGraph;
	SceneGraphNode parent(SceneGraphNodeType::Group);
	parent.setName("parent");
	int parentId = sceneGraph.emplace(core::move(parent));

	SceneGraphNode child(SceneGraphNodeType::Group);
	child.setName("child");
	int childId = sceneGraph.emplace(core::move(child), parentId);

	// Initial transform
	SceneGraphTransform parentTransform;
	parentTransform.setTransforms(math::Vec3f(10.0f, 0.0f, 0.0f), math::Quatf::wxyz(1.0f, 0.0f, 0.0f, 0.0f),
								  math::Vec3f(1.0f), math::Vec3f(10.0f, 0.0f, 0.0f),
								  math::Quatf::wxyz(1.0f, 0.0f, 0.0f, 0.0f), math::Vec3f(1.0f));
	sceneGraph.node(parentId).setTransform(0, parentTransform);
	sceneGraph.invalidateFrameTransformCache(parentId);

	// Query child transform to populate cache
	const FrameTransform &childTransform1 = sceneGraph.transformForFrame(sceneGraph.node(childId), 0);
	EXPECT_EQ(math::Vec3f(10.0f, 0.0f, 0.0f), childTransform1.worldTranslation());

	// Change parent transform
	SceneGraphTransform newParentTransform;
	newParentTransform.setTransforms(math::Vec3f(20.0f, 0.0f, 0.0f), math::Quatf::wxyz(1.0f, 0.0f, 0.0f, 0.0f),
									 math::Vec3f(1.0f), math::Vec3f(20.0f, 0.0f, 0.0f),
									 math::Quatf::wxyz(1.0f, 0.0f, 0.0f, 0.0f), math::Vec3f(1.0f));
	sceneGraph.node(parentId).setTransform(0, newParentTransform);
	sceneGraph.invalidateFrameTransformCache(parentId);

	// Query child transform again - should be updated
	const FrameTransform &childTransform2 = sceneGraph.transformForFrame(sceneGraph.node(childId), 0);
	EXPECT_EQ(math::Vec3f(20.0f, 0.0f, 0.0f), childTransform2.worldTranslation())
		<< "Child transform should be updated after parent transform change";
}

TEST_F(SceneGraphTest, testBuildFrameTransformsMatchesLazy) {
	SceneGraph sceneGraph;
	SceneGraphNode parent(SceneGraphNodeType::Model);
	parent.createVolume(voxel::Region(0, 1));
	SceneGraphTransform parentTransform;
	parentTransform.setWorldTranslation(math::Vec3f(10.0f, 0.0f, 0.0f));
	parent.setTransform(0, parentTransform);
	const int parentId = sceneGraph.emplace(core::move(parent));

	SceneGraphNode child(SceneGraphNodeType::Model);
	child.createVolume(voxel::Region(0, 1));
	SceneGraphTransform childTransform;
	childTransform.setWorldTranslation(math::Vec3f(0.0f, 5.0f, 0.0f));
	child.setTransform(0, childTransform);
	const int childId = sceneGraph.emplace(core::move(child), parentId);
	sceneGraph.updateTransforms();

	const FrameTransform lazyParent = sceneGraph.transformForFrame(sceneGraph.node(parentId), 0);
	const FrameTransform lazyChild = sceneGraph.transformForFrame(sceneGraph.node(childId), 0);

	sceneGraph.invalidateFrameTransformCache(InvalidNodeId);
	sceneGraph.buildFrameTransforms(0);
	const FrameTransform builtParent = sceneGraph.transformForFrame(sceneGraph.node(parentId), 0);
	const FrameTransform builtChild = sceneGraph.transformForFrame(sceneGraph.node(childId), 0);

	EXPECT_EQ(lazyParent.worldTranslation(), builtParent.worldTranslation());
	EXPECT_EQ(lazyChild.worldTranslation(), builtChild.worldTranslation());
}

TEST_F(SceneGraphTest, testBuildFrameTransformsStaticUsesKeyFrameWorld) {
	SceneGraph sceneGraph;
	SceneGraphNode model(SceneGraphNodeType::Model);
	model.createVolume(voxel::Region(0, 1));
	SceneGraphTransform transform;
	transform.setWorldTranslation(math::Vec3f(3.0f, 4.0f, 5.0f));
	model.setTransform(0, transform);
	const int nodeId = sceneGraph.emplace(core::move(model));
	sceneGraph.updateTransforms();
	ASSERT_FALSE(sceneGraph.hasAnimations());

	sceneGraph.buildFrameTransforms(0);
	const FrameTransform built = sceneGraph.transformForFrame(sceneGraph.node(nodeId), 0);
	EXPECT_EQ(math::Vec3f(3.0f, 4.0f, 5.0f), built.worldTranslation());
	EXPECT_EQ(sceneGraph.node(nodeId).transform(0).worldTranslation(), built.worldTranslation());
}

TEST_F(SceneGraphTest, testColorHistogramEmpty) {
	SceneGraphNode node(SceneGraphNodeType::Model);
	node.createVolume(voxel::Region(0, 3));
	const core::DynamicArray<ColorHistogramEntry> &histogram = node.colorHistogram();
	for (int i = 0; i < (int)histogram.size(); i++) {
		EXPECT_EQ(0, histogram[i].count);
	}
}

TEST_F(SceneGraphTest, testColorHistogramSingleColor) {
	SceneGraphNode node(SceneGraphNodeType::Model);
	node.createVolume(voxel::Region(0, 2));
	const voxel::Voxel voxel = voxel::createVoxel(voxel::VoxelType::Generic, 5);
	ASSERT_TRUE(node.volume()->setVoxel(0, 0, 0, voxel));
	ASSERT_TRUE(node.volume()->setVoxel(1, 0, 0, voxel));
	ASSERT_TRUE(node.volume()->setVoxel(2, 0, 0, voxel));

	const core::DynamicArray<ColorHistogramEntry> &histogram = node.colorHistogram();
	const ColorHistogramEntry &entry = histogram[voxel.getColor()];
	EXPECT_EQ(3, entry.count);
	EXPECT_FLOAT_EQ(100.0f, entry.percentage);
}

TEST_F(SceneGraphTest, testColorHistogramMultipleColors) {
	SceneGraphNode node(SceneGraphNodeType::Model);
	node.createVolume(voxel::Region(0, 2));

	const voxel::Voxel v1 = voxel::createVoxel(voxel::VoxelType::Generic, 1);
	node.volume()->setVoxel(0, 0, 0, v1);
	node.volume()->setVoxel(1, 0, 0, v1);
	node.volume()->setVoxel(2, 0, 0, v1);

	const voxel::Voxel v2 = voxel::createVoxel(voxel::VoxelType::Generic, 2);
	node.volume()->setVoxel(0, 1, 0, v2);
	node.volume()->setVoxel(1, 1, 0, v2);

	const core::DynamicArray<ColorHistogramEntry> &histogram = node.colorHistogram();
	EXPECT_EQ(3, histogram[v1.getColor()].count);
	EXPECT_EQ(2, histogram[v2.getColor()].count);
	EXPECT_FLOAT_EQ(60.0f, histogram[v1.getColor()].percentage);
	EXPECT_FLOAT_EQ(40.0f, histogram[v2.getColor()].percentage);
}

TEST_F(SceneGraphTest, testWorldMatrixWithTranslation) {
	SceneGraph sceneGraph;
	SceneGraphNode node(SceneGraphNodeType::Model);
	node.setName("model");
	node.createVolume(voxel::Region(0, 0, 0, 3, 3, 3));
	node.volume()->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	SceneGraphTransform transform;
	transform.setWorldTranslation(math::Vec3f(10.0f, 5.0f, 20.0f));
	node.setTransform(0, transform);
	const int nodeId = sceneGraph.emplace(core::move(node));
	ASSERT_NE(InvalidNodeId, nodeId);
	sceneGraph.updateTransforms();

	const math::Mat4f &mat = sceneGraph.worldMatrix(sceneGraph.node(nodeId), 0);
	EXPECT_NE(mat, math::Mat4f(1.0f)) << "With translation, worldMatrix should differ from identity";
	const math::Vec3f origin = math::Vec3f(mat * math::Vec4f(0.0f, 0.0f, 0.0f, 1.0f));
	EXPECT_FLOAT_EQ(10.0f, origin.x);
	EXPECT_FLOAT_EQ(5.0f, origin.y);
	EXPECT_FLOAT_EQ(20.0f, origin.z);
}

TEST_F(SceneGraphTest, testGetCollisionNodesNoTransform) {
	SceneGraph sceneGraph;
	SceneGraphNode modelNode(SceneGraphNodeType::Model);
	modelNode.setName("ground");
	voxel::RawVolume v(voxel::Region(0, 0, 0, 7, 7, 7));
	v.setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	modelNode.setUnownedVolume(&v);
	sceneGraph.emplace(core::move(modelNode));
	sceneGraph.updateTransforms();

	CollisionNodes nodes;
	sceneGraph.getCollisionNodes(nodes, 0, scenegraph::toAABB(v.region()));
	int validNodes = 0;
	for (const CollisionNode &cn : nodes) {
		if (cn.volume) {
			++validNodes;
		}
	}
	EXPECT_EQ(1, validNodes) << "Node without transform should be found in its own region";
}

TEST_F(SceneGraphTest, testGetCollisionNodesWithTranslation) {
	SceneGraph sceneGraph;
	{
		SceneGraphNode modelNode(SceneGraphNodeType::Model);
		modelNode.setName("translated");
		modelNode.createVolume(voxel::Region(0, 0, 0, 3, 3, 3));
		modelNode.volume()->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
		SceneGraphTransform transform;
		transform.setWorldTranslation(math::Vec3f(50.0f, 0.0f, 50.0f));
		modelNode.setTransform(0, transform);
		sceneGraph.emplace(core::move(modelNode));
	}
	sceneGraph.updateTransforms();

	// Query at the translated world position - should find the node
	const math::AABB<float> queryAABB(math::Vec3f(48.0f, -2.0f, 48.0f), math::Vec3f(55.0f, 5.0f, 55.0f));
	CollisionNodes nodesAtTranslated;
	sceneGraph.getCollisionNodes(nodesAtTranslated, 0, queryAABB);
	int validNodesAtTranslated = 0;
	for (const CollisionNode &cn : nodesAtTranslated) {
		if (cn.volume) {
			++validNodesAtTranslated;
		}
	}
	EXPECT_EQ(1, validNodesAtTranslated) << "Node should be found at its translated world position";

	// Verify the worldToModel matrix correctly maps world positions to model space
	for (const CollisionNode &cn : nodesAtTranslated) {
		if (cn.volume) {
			const math::Vec3f worldPos(51.0f, 1.0f, 51.0f);
			const math::Vec3f modelPos = cn.calcModelSpace(worldPos);
			EXPECT_NEAR(1.0f, modelPos.x, 0.5f) << "World position should map to model space correctly";
			EXPECT_NEAR(1.0f, modelPos.y, 0.5f);
			EXPECT_NEAR(1.0f, modelPos.z, 0.5f);
		}
	}

	// Query at the origin (where the model-space region is) - should NOT find the node
	const math::AABB<float> originAABB(math::Vec3f(-1.0f), math::Vec3f(5.0f));
	CollisionNodes nodesAtOrigin;
	sceneGraph.getCollisionNodes(nodesAtOrigin, 0, originAABB);
	int validNodesAtOrigin = 0;
	for (const CollisionNode &cn : nodesAtOrigin) {
		if (cn.volume) {
			++validNodesAtOrigin;
		}
	}
	EXPECT_EQ(0, validNodesAtOrigin) << "Node should NOT be found at origin when it's translated to (50,0,50)";
}

TEST_F(SceneGraphTest, testGetCollisionNodesWithParentGroupTransform) {
	SceneGraph sceneGraph;
	int groupId;
	{
		SceneGraphNode groupNode(SceneGraphNodeType::Group);
		groupNode.setName("group");
		SceneGraphTransform transform;
		transform.setWorldTranslation(math::Vec3f(50.0f, 0.0f, 50.0f));
		groupNode.setTransform(0, transform);
		groupId = sceneGraph.emplace(core::move(groupNode));
		ASSERT_NE(InvalidNodeId, groupId);
	}
	{
		SceneGraphNode modelNode(SceneGraphNodeType::Model);
		modelNode.setName("ground");
		modelNode.createVolume(voxel::Region(0, 0, 0, 15, 1, 15));
		const voxel::Voxel solidVoxel = voxel::createVoxel(voxel::VoxelType::Generic, 1);
		for (int x = 0; x <= 15; ++x) {
			for (int z = 0; z <= 15; ++z) {
				modelNode.volume()->setVoxel(x, 0, z, solidVoxel);
				modelNode.volume()->setVoxel(x, 1, z, solidVoxel);
			}
		}
		const int modelId = sceneGraph.emplace(core::move(modelNode), groupId);
		ASSERT_NE(InvalidNodeId, modelId);
	}
	sceneGraph.updateTransforms();

	// Query at the group's translated world position - should find the model
	const math::AABB<float> queryAABB(math::Vec3f(48.0f, -2.0f, 48.0f), math::Vec3f(67.0f, 5.0f, 67.0f));
	CollisionNodes nodesAtTranslated;
	sceneGraph.getCollisionNodes(nodesAtTranslated, 0, queryAABB);
	int validNodes = 0;
	for (const CollisionNode &cn : nodesAtTranslated) {
		if (cn.volume) {
			++validNodes;
			// Body at world (58, 1, 58) should map to model space (8, 1, 8)
			const math::Vec3f worldPos(58.0f, 1.0f, 58.0f);
			const math::Vec3f modelPos = cn.calcModelSpace(worldPos);
			EXPECT_NEAR(8.0f, modelPos.x, 0.5f) << "World pos should map to model space correctly with parent group transform";
			EXPECT_NEAR(1.0f, modelPos.y, 0.5f);
			EXPECT_NEAR(8.0f, modelPos.z, 0.5f);
		}
	}
	EXPECT_EQ(1, validNodes) << "Model node should be found at the group's translated world position";

	// Query at the origin (raw model-space region) - should NOT find the node
	const math::AABB<float> originAABB(math::Vec3f(-1.0f), math::Vec3f(20.0f, 5.0f, 20.0f));
	CollisionNodes nodesAtOrigin;
	sceneGraph.getCollisionNodes(nodesAtOrigin, 0, originAABB);
	int validAtOrigin = 0;
	for (const CollisionNode &cn : nodesAtOrigin) {
		if (cn.volume) {
			++validAtOrigin;
		}
	}
	EXPECT_EQ(0, validAtOrigin) << "Model node should NOT be found at origin when parent group is translated";
}

TEST_F(SceneGraphTest, testGetCollisionNodesGroupAndChildBothTransformed) {
	SceneGraph sceneGraph;
	int groupId;
	{
		SceneGraphNode groupNode(SceneGraphNodeType::Group);
		groupNode.setName("group");
		SceneGraphTransform transform;
		transform.setWorldTranslation(math::Vec3f(20.0f, 0.0f, 20.0f));
		groupNode.setTransform(0, transform);
		groupId = sceneGraph.emplace(core::move(groupNode));
		ASSERT_NE(InvalidNodeId, groupId);
	}
	{
		SceneGraphNode modelNode(SceneGraphNodeType::Model);
		modelNode.setName("platform");
		modelNode.createVolume(voxel::Region(0, 0, 0, 7, 1, 7));
		const voxel::Voxel solidVoxel = voxel::createVoxel(voxel::VoxelType::Generic, 1);
		for (int x = 0; x <= 7; ++x) {
			for (int z = 0; z <= 7; ++z) {
				modelNode.volume()->setVoxel(x, 0, z, solidVoxel);
				modelNode.volume()->setVoxel(x, 1, z, solidVoxel);
			}
		}
		SceneGraphTransform transform;
		transform.setLocalTranslation(math::Vec3f(10.0f, 0.0f, 10.0f));
		modelNode.setTransform(0, transform);
		const int modelId = sceneGraph.emplace(core::move(modelNode), groupId);
		ASSERT_NE(InvalidNodeId, modelId);
	}
	sceneGraph.updateTransforms();

	// Model should be at world position group(20) + local(10) = (30, 0, 30)
	const math::AABB<float> queryAABB(math::Vec3f(28.0f, -2.0f, 28.0f), math::Vec3f(40.0f, 5.0f, 40.0f));
	CollisionNodes nodes;
	sceneGraph.getCollisionNodes(nodes, 0, queryAABB);
	int validNodes = 0;
	for (const CollisionNode &cn : nodes) {
		if (cn.volume) {
			++validNodes;
			// Body at world (34, 1, 34) should map to model space (4, 1, 4)
			const math::Vec3f worldPos(34.0f, 1.0f, 34.0f);
			const math::Vec3f modelPos = cn.calcModelSpace(worldPos);
			EXPECT_NEAR(4.0f, modelPos.x, 0.5f);
			EXPECT_NEAR(1.0f, modelPos.y, 0.5f);
			EXPECT_NEAR(4.0f, modelPos.z, 0.5f);
		}
	}
	EXPECT_EQ(1, validNodes) << "Model node should be found at combined group+child world position";
}

TEST_F(SceneGraphTest, testGetCollisionNodesWithRotation) {
	SceneGraph sceneGraph;
	{
		SceneGraphNode modelNode(SceneGraphNodeType::Model);
		modelNode.setName("rotated_platform");
		// A long thin platform along X: 20 wide, 2 tall, 4 deep
		modelNode.createVolume(voxel::Region(0, 0, 0, 19, 1, 3));
		const voxel::Voxel solidVoxel = voxel::createVoxel(voxel::VoxelType::Generic, 1);
		for (int x = 0; x <= 19; ++x) {
			for (int z = 0; z <= 3; ++z) {
				modelNode.volume()->setVoxel(x, 0, z, solidVoxel);
				modelNode.volume()->setVoxel(x, 1, z, solidVoxel);
			}
		}
		SceneGraphTransform transform;
		// Rotate 90 degrees around Y - this swaps X and Z extents
		const math::Quatf rot = math::angleAxis(math::halfPi, math::Vec3f(0.0f, 1.0f, 0.0f));
		transform.setLocalOrientation(rot);
		transform.setLocalTranslation(math::Vec3f(10.0f, 0.0f, 10.0f));
		modelNode.setTransform(0, transform);
		const int modelId = sceneGraph.emplace(core::move(modelNode));
		ASSERT_NE(InvalidNodeId, modelId);
	}
	sceneGraph.updateTransforms();

	// After 90° Y rotation, the platform's X extent (0..19) becomes Z extent
	// and Z extent (0..3) becomes X extent. The rotated AABB should be roughly:
	// X: ~(10-3, 10+0) = ~(7, 10), Z: ~(10-19, 10+0) = ~(-9, 10)
	// Query in the rotated area that the old Region::transform would miss
	const math::AABB<float> queryAABB(math::Vec3f(5.0f, -2.0f, -5.0f), math::Vec3f(15.0f, 5.0f, 15.0f));
	CollisionNodes nodes;
	sceneGraph.getCollisionNodes(nodes, 0, queryAABB);
	int validNodes = 0;
	for (const CollisionNode &cn : nodes) {
		if (cn.volume) {
			++validNodes;
		}
	}
	EXPECT_EQ(1, validNodes) << "Rotated node should be found with correct AABB (transformArvo)";
}

TEST_F(SceneGraphTest, testGetCollisionNodesWithGroupRotation) {
	SceneGraph sceneGraph;
	int groupId;
	{
		SceneGraphNode groupNode(SceneGraphNodeType::Group);
		groupNode.setName("rotated_group");
		SceneGraphTransform transform;
		// Rotate 90 degrees around Y at the group level
		const math::Quatf rot = math::angleAxis(math::halfPi, math::Vec3f(0.0f, 1.0f, 0.0f));
		transform.setLocalOrientation(rot);
		transform.setWorldTranslation(math::Vec3f(0.0f));
		groupNode.setTransform(0, transform);
		groupId = sceneGraph.emplace(core::move(groupNode));
		ASSERT_NE(InvalidNodeId, groupId);
	}
	{
		SceneGraphNode modelNode(SceneGraphNodeType::Model);
		modelNode.setName("child_platform");
		// Child at local position (10, 0, 0) with a 10x2x4 volume
		modelNode.createVolume(voxel::Region(0, 0, 0, 9, 1, 3));
		const voxel::Voxel solidVoxel = voxel::createVoxel(voxel::VoxelType::Generic, 1);
		for (int x = 0; x <= 9; ++x) {
			for (int z = 0; z <= 3; ++z) {
				modelNode.volume()->setVoxel(x, 0, z, solidVoxel);
				modelNode.volume()->setVoxel(x, 1, z, solidVoxel);
			}
		}
		SceneGraphTransform transform;
		transform.setLocalTranslation(math::Vec3f(10.0f, 0.0f, 0.0f));
		modelNode.setTransform(0, transform);
		const int modelId = sceneGraph.emplace(core::move(modelNode), groupId);
		ASSERT_NE(InvalidNodeId, modelId);
	}
	sceneGraph.updateTransforms();

	// The child is at local (10,0,0). Group rotates 90° around Y.
	// So world position is roughly (0, 0, -10) after rotation.
	// The volume extends (0..9, 0..1, 0..3) in model space, which after
	// the group rotation maps Z extent into X and X extent into -Z.
	// Query at the rotated world position
	const math::AABB<float> queryAABB(math::Vec3f(-5.0f, -2.0f, -25.0f), math::Vec3f(10.0f, 5.0f, 0.0f));
	CollisionNodes nodes;
	sceneGraph.getCollisionNodes(nodes, 0, queryAABB);
	int validNodes = 0;
	for (const CollisionNode &cn : nodes) {
		if (cn.volume) {
			++validNodes;
		}
	}
	EXPECT_EQ(1, validNodes) << "Node under rotated group should be found at its rotated world position";
}

TEST_F(SceneGraphTest, testIteratorIdOrder) {
	SceneGraph sceneGraph;
	for (int i = 0; i < 4; ++i) {
		SceneGraphNode node(SceneGraphNodeType::Group);
		ASSERT_NE(InvalidNodeId, sceneGraph.emplace(core::move(node)));
	}
	int expectedId = 0;
	int count = 0;
	for (auto iter = sceneGraph.beginAll(); iter != sceneGraph.end(); ++iter) {
		EXPECT_EQ(expectedId, (*iter).id());
		++expectedId;
		++count;
	}
	EXPECT_EQ(5, count);
	EXPECT_TRUE(sceneGraph.end() == SceneGraph::iterator(5, 5, SceneGraphNodeType::Max, &sceneGraph));
}

TEST_F(SceneGraphTest, testIteratorModelFilter) {
	SceneGraph sceneGraph;
	{
		SceneGraphNode node(SceneGraphNodeType::Group);
		ASSERT_NE(InvalidNodeId, sceneGraph.emplace(core::move(node)));
	}
	int model1 = InvalidNodeId;
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.createVolume(voxel::Region(0, 1));
		model1 = sceneGraph.emplace(core::move(node));
		ASSERT_NE(InvalidNodeId, model1);
	}
	{
		SceneGraphNode node(SceneGraphNodeType::Group);
		ASSERT_NE(InvalidNodeId, sceneGraph.emplace(core::move(node)));
	}
	int model2 = InvalidNodeId;
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.createVolume(voxel::Region(0, 1));
		model2 = sceneGraph.emplace(core::move(node));
		ASSERT_NE(InvalidNodeId, model2);
	}

	int count = 0;
	int lastId = -1;
	for (auto iter = sceneGraph.beginModel(); iter != sceneGraph.end(); ++iter) {
		EXPECT_EQ(SceneGraphNodeType::Model, (*iter).type());
		EXPECT_GT((*iter).id(), lastId);
		lastId = (*iter).id();
		++count;
	}
	EXPECT_EQ(2, count);
	EXPECT_EQ(model2, lastId);
	ASSERT_NE(nullptr, sceneGraph.firstModelNode());
	EXPECT_EQ(model1, sceneGraph.firstModelNode()->id());
}

TEST_F(SceneGraphTest, testIteratorAllModelsIncludesReferences) {
	voxel::RawVolume volume(voxel::Region(0, 0));
	SceneGraph sceneGraph;
	int modelId = InvalidNodeId;
	{
		SceneGraphNode model(SceneGraphNodeType::Model);
		model.setUnownedVolume(&volume);
		modelId = sceneGraph.emplace(core::move(model));
		ASSERT_NE(InvalidNodeId, modelId);
	}
	int refId = InvalidNodeId;
	{
		SceneGraphNode reference(SceneGraphNodeType::ModelReference);
		ASSERT_TRUE(reference.setReference(sceneGraph.node(modelId)));
		refId = sceneGraph.emplace(core::move(reference));
		ASSERT_NE(InvalidNodeId, refId);
	}

	int modelCount = 0;
	for (auto iter = sceneGraph.beginModel(); iter != sceneGraph.end(); ++iter) {
		EXPECT_EQ(SceneGraphNodeType::Model, (*iter).type());
		++modelCount;
	}
	EXPECT_EQ(1, modelCount);

	int allModelCount = 0;
	bool sawModel = false;
	bool sawRef = false;
	int lastId = -1;
	for (auto iter = sceneGraph.beginAllModels(); iter != sceneGraph.end(); ++iter) {
		EXPECT_GT((*iter).id(), lastId);
		lastId = (*iter).id();
		if ((*iter).id() == modelId) {
			sawModel = true;
		}
		if ((*iter).id() == refId) {
			sawRef = true;
		}
		++allModelCount;
	}
	EXPECT_EQ(2, allModelCount);
	EXPECT_TRUE(sawModel);
	EXPECT_TRUE(sawRef);
}

TEST_F(SceneGraphTest, testIteratorSkipsRemovedIds) {
	SceneGraph sceneGraph;
	int id1 = InvalidNodeId;
	int id2 = InvalidNodeId;
	int id3 = InvalidNodeId;
	{
		SceneGraphNode node(SceneGraphNodeType::Group);
		id1 = sceneGraph.emplace(core::move(node));
	}
	{
		SceneGraphNode node(SceneGraphNodeType::Group);
		id2 = sceneGraph.emplace(core::move(node));
	}
	{
		SceneGraphNode node(SceneGraphNodeType::Group);
		id3 = sceneGraph.emplace(core::move(node));
	}
	ASSERT_EQ(1, id1);
	ASSERT_EQ(2, id2);
	ASSERT_EQ(3, id3);
	ASSERT_TRUE(sceneGraph.removeNode(id2, false));
	EXPECT_FALSE(sceneGraph.hasNode(id2));

	int prevId = -1;
	int count = 0;
	for (auto iter = sceneGraph.beginAll(); iter != sceneGraph.end(); ++iter) {
		EXPECT_NE(id2, (*iter).id());
		EXPECT_GT((*iter).id(), prevId);
		prevId = (*iter).id();
		++count;
	}
	EXPECT_EQ(3, count);
}

TEST_F(SceneGraphTest, testIteratorBeginModelEmpty) {
	SceneGraph sceneGraph;
	{
		SceneGraphNode node(SceneGraphNodeType::Group);
		ASSERT_NE(InvalidNodeId, sceneGraph.emplace(core::move(node)));
	}
	EXPECT_EQ(sceneGraph.beginModel(), sceneGraph.end());
	EXPECT_EQ(nullptr, sceneGraph.firstModelNode());
}

TEST_F(SceneGraphTest, testNextModelNodeFallbackById) {
	SceneGraph sceneGraph;
	int modelA = InvalidNodeId;
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.createVolume(voxel::Region(0, 1));
		modelA = sceneGraph.emplace(core::move(node));
		ASSERT_NE(InvalidNodeId, modelA);
	}
	int groupId = InvalidNodeId;
	{
		SceneGraphNode node(SceneGraphNodeType::Group);
		groupId = sceneGraph.emplace(core::move(node));
		ASSERT_NE(InvalidNodeId, groupId);
	}
	int modelB = InvalidNodeId;
	{
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.createVolume(voxel::Region(0, 1));
		modelB = sceneGraph.emplace(core::move(node), groupId);
		ASSERT_NE(InvalidNodeId, modelB);
	}
	EXPECT_EQ(modelB, sceneGraph.nextModelNode(modelA));
	EXPECT_EQ(InvalidNodeId, sceneGraph.nextModelNode(modelB));
}

TEST_F(SceneGraphTest, testRemoveUnusedColors) {
	SceneGraphNode node(SceneGraphNodeType::Model);
	node.createVolume(voxel::Region(0, 0, 0, 2, 2, 2));
	palette::Palette pal;
	pal.setColor(0, color::RGBA(255, 0, 0));
	pal.setColor(1, color::RGBA(0, 255, 0));
	pal.setColor(2, color::RGBA(0, 0, 255));
	pal.setColor(3, color::RGBA(255, 255, 0));
	node.setPalette(pal);
	node.volume()->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 0));
	node.volume()->setVoxel(1, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 2));
	ASSERT_TRUE(node.removeUnusedColors(true));
	EXPECT_EQ(2, node.palette().colorCount());
	EXPECT_EQ(0u, node.volume()->voxel(0, 0, 0).getColor());
	EXPECT_EQ(1u, node.volume()->voxel(1, 0, 0).getColor());
	EXPECT_EQ(color::RGBA(255, 0, 0), node.palette().color(0));
	EXPECT_EQ(color::RGBA(0, 0, 255), node.palette().color(1));
}

TEST_F(SceneGraphTest, testPointWorldMatrix) {
	SceneGraph sceneGraph;
	SceneGraphNode node(SceneGraphNodeType::Point);
	SceneGraphTransform transform;
	transform.setLocalTranslation(math::Vec3f(4.0f, 5.0f, 6.0f));
	node.setTransform(0, transform);
	const int id = sceneGraph.emplace(core::move(node));
	ASSERT_NE(InvalidNodeId, id);
	sceneGraph.updateTransforms();
	const math::Mat4f world = sceneGraph.worldMatrix(sceneGraph.node(id), 0);
	EXPECT_NEAR(world[3][0], 4.0f, 0.001f);
	EXPECT_NEAR(world[3][1], 5.0f, 0.001f);
	EXPECT_NEAR(world[3][2], 6.0f, 0.001f);
	const voxel::Region region = sceneGraph.sceneRegion(sceneGraph.node(id), 0);
	EXPECT_EQ(math::Vec3i(4, 5, 6), region.getLowerCorner());
	EXPECT_EQ(region.getLowerCorner(), region.getUpperCorner());
}

TEST_F(SceneGraphTest, testUpdateNodeTransformsSubsetAndOrder) {
	SceneGraph sceneGraph;
	SceneGraphNode parent(SceneGraphNodeType::Group);
	parent.setName("parent");
	const int parentId = sceneGraph.emplace(core::move(parent));
	ASSERT_NE(InvalidNodeId, parentId);

	SceneGraphNode child(SceneGraphNodeType::Point);
	child.setName("child");
	const int childId = sceneGraph.emplace(core::move(child), parentId);
	ASSERT_NE(InvalidNodeId, childId);

	SceneGraphNode sibling(SceneGraphNodeType::Point);
	sibling.setName("sibling");
	const int siblingId = sceneGraph.emplace(core::move(sibling));
	ASSERT_NE(InvalidNodeId, siblingId);

	sceneGraph.updateTransforms();
	EXPECT_FALSE(sceneGraph.hasIKConstraints());

	// Modify child and parent, then pass child before parent to verify order independence.
	sceneGraph.node(childId).transform().setLocalTranslation(math::Vec3f(1.0f, 2.0f, 3.0f));
	sceneGraph.node(parentId).transform().setLocalTranslation(math::Vec3f(10.0f, 20.0f, 30.0f));
	sceneGraph.node(siblingId).transform().setLocalTranslation(math::Vec3f(-5.0f, 0.0f, 7.0f));

	const int dirtyIds[] = {childId, parentId, siblingId};
	sceneGraph.updateNodeTransforms(dirtyIds, 3, true, false);

	const math::Vec3f parentWorld = sceneGraph.node(parentId).transform().worldTranslation();
	const math::Vec3f childWorld = sceneGraph.node(childId).transform().worldTranslation();
	const math::Vec3f siblingWorld = sceneGraph.node(siblingId).transform().worldTranslation();
	EXPECT_NEAR(10.0f, parentWorld.x, 0.001f);
	EXPECT_NEAR(20.0f, parentWorld.y, 0.001f);
	EXPECT_NEAR(30.0f, parentWorld.z, 0.001f);
	EXPECT_NEAR(11.0f, childWorld.x, 0.001f);
	EXPECT_NEAR(22.0f, childWorld.y, 0.001f);
	EXPECT_NEAR(33.0f, childWorld.z, 0.001f);
	EXPECT_NEAR(-5.0f, siblingWorld.x, 0.001f);
	EXPECT_NEAR(0.0f, siblingWorld.y, 0.001f);
	EXPECT_NEAR(7.0f, siblingWorld.z, 0.001f);
}

} // namespace scenegraph
