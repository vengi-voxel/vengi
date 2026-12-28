/**
 * @file
 */

#include "scenegraph/Physics.h"
#include "app/tests/AbstractTest.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNode.h"
#include "scenegraph/SceneGraphTransform.h"
#include "scenegraph/SceneUtil.h"
#include "voxel/RawVolume.h"
#include "voxel/Voxel.h"
#include "math/Mat4Ops.h"
#include "math/QuatOps.h"
#include "math/Scalar.h"
#include "math/Vec3f.h"

namespace scenegraph {

class PhysicsTest : public app::AbstractTest {};

TEST_F(PhysicsTest, testRoofFallsAfterLastSupportIsCut) {
	SceneGraph graph;
	SceneGraphNode node(SceneGraphNodeType::Model);
	node.createVolume(voxel::Region(0, 0, 0, 4, 4, 0));
	node.setPhysicsBodyType(PhysicsBodyType::Static);
	voxel::RawVolume &volume = *node.volume();
	const voxel::Voxel stone(voxel::VoxelType::Generic, 1);
	const voxel::Voxel roof(voxel::VoxelType::Generic, 2, 7, voxel::FlagOutline);
	for (int x = 0; x < 5; ++x) {
		volume.setVoxel(x, 0, 0, stone);
		volume.setVoxel(x, 4, 0, roof);
	}
	for (int y = 1; y < 4; ++y) {
		volume.setVoxel(0, y, 0, stone);
		volume.setVoxel(4, y, 0, stone);
	}
	const int id = graph.emplace(core::move(node));
	graph.updateTransforms();
	ScenePhysics &physics = graph.physics();
	physics.setEnabled(true);
	core::DynamicArray<int> pieces;
	for (int y = 1; y < 4; ++y) {
		volume.setVoxel(0, y, 0, voxel::Voxel());
	}
	ASSERT_TRUE(physics.detachUnsupported(id, pieces));
	EXPECT_TRUE(pieces.empty());
	for (int y = 1; y < 4; ++y) {
		volume.setVoxel(4, y, 0, voxel::Voxel());
	}
	ASSERT_TRUE(physics.detachUnsupported(id, pieces));
	ASSERT_EQ(1u, pieces.size());
	const int roofId = pieces.front();
	const SceneGraphNode &piece = graph.node(roofId);
	EXPECT_EQ(voxel::Region(0, 0, 0, 4, 0, 0), piece.region());
	for (int x = 0; x < 5; ++x) {
		EXPECT_TRUE(volume.voxel(x, 0, 0).isSame(stone));
		EXPECT_EQ(voxel::Voxel(), volume.voxel(x, 4, 0));
		const voxel::Voxel v = piece.volume()->voxel(x, 0, 0);
		EXPECT_TRUE(v.isSame(roof));
		EXPECT_EQ(roof.getFlags(), v.getFlags());
	}
	ASSERT_TRUE(physics.detachUnsupported(id, pieces));
	EXPECT_TRUE(pieces.empty());
	physics.syncBodies(0);
	const KinematicBody *body = physics.body(roofId);
	ASSERT_NE(nullptr, body);
	EXPECT_FLOAT_EQ(4.0f, body->position.y);
	ASSERT_TRUE(physics.step(0, 1.0 / 60.0));
	EXPECT_LT(body->position.y, 4.0f);
	for (int i = 0; i < 180; ++i) {
		ASSERT_TRUE(physics.step(0, 1.0 / 60.0));
	}
	EXPECT_NEAR(1.0f, body->position.y, 0.001f);
	EXPECT_TRUE(body->sleeping);
}

TEST_F(PhysicsTest, testLargeDetachedRoofLandsWithinPhysicsBudget) {
	const voxel::Voxel solid(voxel::VoxelType::Generic, 1);
	for (int thickness : {1, 32}) {
		SceneGraph graph;
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.createVolume(voxel::Region(0, 63));
		node.setPhysicsBodyType(PhysicsBodyType::Static);
		for (int z = 0; z < 64; ++z) {
			node.volume()->setVoxelsRow(0, 0, z, 64, solid);
			for (int y = 64 - thickness; y < 64; ++y) {
				node.volume()->setVoxelsRow(0, y, z, 64, solid);
			}
		}
		const int id = graph.emplace(core::move(node));
		graph.updateTransforms();
		ScenePhysics &physics = graph.physics();
		physics.setEnabled(true);
		core::DynamicArray<int> pieces;
		ASSERT_TRUE(physics.detachUnsupported(id, pieces));
		ASSERT_EQ(1u, pieces.size());
		const int roofId = pieces.front();
		EXPECT_EQ(voxel::Region(0, 0, 0, 63, thickness - 1, 63), graph.node(roofId).region());
		EXPECT_TRUE(graph.node(roofId).volume()->voxel(63, thickness - 1, 63).isSame(solid));
		physics.syncBodies(0);
		for (int step = 0; step < 300; ++step) {
			ASSERT_TRUE(physics.step(0, 1.0 / 60.0)) << "thickness " << thickness << ", step " << step;
		}
		const KinematicBody *body = physics.body(roofId);
		ASSERT_NE(nullptr, body);
		EXPECT_NEAR(1.0f, body->position.y, 0.001f);
		EXPECT_TRUE(body->sleeping);
	}
}

TEST_F(PhysicsTest, testDetachFullRowsWithPartialNeighbors) {
	SceneGraph graph;
	SceneGraphNode node(SceneGraphNodeType::Model);
	node.setPhysicsBodyType(PhysicsBodyType::Static);
	node.createVolume(voxel::Region(-2, -2, 0, 2, 2, 2));
	voxel::RawVolume &volume = *node.volume();
	const voxel::Voxel stone(voxel::VoxelType::Generic, 1);
	const voxel::Voxel glass(voxel::VoxelType::Transparent, 2, 7, voxel::FlagOutline);
	volume.setVoxelsRow(-2, -2, 0, 5, stone);
	volume.setVoxelsRow(-2, 0, 0, 5, glass);
	volume.setVoxelsRow(-2, 1, 0, 5, stone);
	volume.setVoxelsRow(-2, 2, 0, 2, glass);
	volume.setVoxel(2, 1, 1, glass);
	volume.setVoxel(-2, 0, 2, stone);
	const int id = graph.emplace(core::move(node));
	graph.updateTransforms();
	core::DynamicArray<int> pieces;
	ASSERT_FALSE(graph.physics().detachUnsupported(id, pieces, 1));
	EXPECT_EQ(glass, volume.voxel(-2, 2, 0));
	ASSERT_TRUE(graph.physics().detachUnsupported(id, pieces));
	ASSERT_EQ(2u, pieces.size());
	const voxel::RawVolume &part = *graph.node(pieces[0]).volume();
	EXPECT_EQ(voxel::Region(0, 0, 0, 4, 2, 1), part.region());
	EXPECT_EQ(glass, part.voxel(4, 0, 0));
	EXPECT_EQ(stone, part.voxel(0, 1, 0));
	EXPECT_EQ(glass, part.voxel(1, 2, 0));
	EXPECT_EQ(voxel::Voxel(), part.voxel(2, 2, 0));
	EXPECT_EQ(glass, part.voxel(4, 1, 1));
	EXPECT_EQ(1, volume.occupiedHeight());
	SceneGraph preview = graph.snapshot();
	const voxel::RawVolume &copy = *preview.node(id).volume();
	ASSERT_NE(nullptr, copy.occupancy());
	EXPECT_NE(volume.occupancy(), copy.occupancy());
	EXPECT_EQ(1, copy.occupiedHeight());
	volume.setVoxel(0, 2, 0, glass);
	EXPECT_EQ(0, copy.occupancy()[copy.region().index(0, 2, 0)]);
	EXPECT_EQ(1, copy.occupiedHeight());
	EXPECT_EQ(5, volume.occupiedHeight());
	ASSERT_TRUE(graph.physics().detachUnsupported(id, pieces));
	ASSERT_EQ(1u, pieces.size());
	EXPECT_EQ(glass, graph.node(pieces.front()).volume()->voxel(0, 0, 0));
}

TEST_F(PhysicsTest, testRoofLandsOnSupportAddedAfterDetach) {
	SceneGraph graph;
	SceneGraphNode node(SceneGraphNodeType::Model);
	node.createVolume(voxel::Region(0, 0, 0, 2, 6, 0));
	node.setPhysicsBodyType(PhysicsBodyType::Static);
	voxel::RawVolume &volume = *node.volume();
	const voxel::Voxel stone(voxel::VoxelType::Generic, 1);
	volume.setVoxelsRow(0, 6, 0, 3, stone);
	const int id = graph.emplace(core::move(node));
	graph.updateTransforms();
	ScenePhysics &physics = graph.physics();
	physics.setEnabled(true);
	core::DynamicArray<int> pieces;
	ASSERT_TRUE(physics.detachUnsupported(id, pieces));
	ASSERT_EQ(1u, pieces.size());
	physics.syncBodies(0);
	ASSERT_TRUE(physics.step(0, 1.0 / 60.0));
	volume.setVoxelsRow(0, 2, 0, 3, stone);
	for (int i = 0; i < 180; ++i) {
		ASSERT_TRUE(physics.step(0, 1.0 / 60.0));
	}
	const KinematicBody *body = physics.body(pieces.front());
	ASSERT_NE(nullptr, body);
	EXPECT_NEAR(3.0f, body->position.y, 0.001f);
	EXPECT_TRUE(body->sleeping);
}

TEST_F(PhysicsTest, testDetachSeparatePiecesPreservesPoseAndRespectsLimits) {
	SceneGraph graph;
	SceneGraphNode node(SceneGraphNodeType::Model);
	const int width = voxel::RawVolume::chunkedStorageThreshold();
	node.createVolume(voxel::Region(-4, -2, -1, width - 5, 3, 1));
	node.setPhysicsBodyType(PhysicsBodyType::Static);
	node.setPivot(math::Vec3f(0.5f));
	node.setTranslation({9, 8, 7});
	node.setScale({2, 1, 2});
	node.setRotation(math::angleAxis(0.5f, math::Vec3f(0, 1, 0)));
	voxel::RawVolume &volume = *node.volume();
	const voxel::Voxel solid(voxel::VoxelType::Generic, 1);
	volume.setVoxel(-4, -2, 0, solid);
	volume.setVoxel(-3, -1, 0, solid);
	volume.setVoxel(-2, 0, 1, solid);
	const int id = graph.emplace(core::move(node));
	graph.updateTransforms();
	graph.buildFrameTransforms(0);
	const math::Mat4f before = graph.worldMatrix(graph.node(id), 0);
	core::DynamicArray<int> pieces;
	EXPECT_FALSE(graph.physics().detachUnsupported(id, pieces, 1));
	EXPECT_FALSE(graph.physics().detachUnsupported(id, pieces, 2, volume.region().voxels() + 1));
	EXPECT_TRUE(pieces.empty());
	EXPECT_TRUE(graph.node(id).children().empty());
	EXPECT_TRUE(volume.voxel(-3, -1, 0).isSame(solid));
	EXPECT_TRUE(volume.voxel(-2, 0, 1).isSame(solid));
	ASSERT_TRUE(graph.physics().detachUnsupported(id, pieces));
	ASSERT_EQ(2u, pieces.size());
	EXPECT_TRUE(volume.voxel(-4, -2, 0).isSame(solid));
	const math::Vec4f expected = before * math::Vec4f(-3, -1, 0, 1);
	const math::Vec4f actual = graph.worldMatrix(graph.node(pieces.front()), 0) * math::Vec4f(0, 0, 0, 1);
	EXPECT_NEAR(0.0f, math::length(actual - expected), 0.001f);
}

TEST_F(PhysicsTest, testDetachOverlappingBoundsAndFlaggedAir) {
	const voxel::Voxel frame(voxel::VoxelType::Transparent, 2, 7, voxel::FlagOutline, 3);
	const voxel::Voxel center(voxel::VoxelType::Generic, 4, 1);
	const voxel::Voxel markedAir(voxel::VoxelType::Air, 0, NO_NORMAL, voxel::FlagOutline);
	for (int width : {9, voxel::RawVolume::chunkedStorageThreshold()}) {
		SceneGraph graph;
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.createVolume(voxel::Region(-4, -2, -3, width - 5, 1, 2));
		node.setPhysicsBodyType(PhysicsBodyType::Static);
		voxel::RawVolume &volume = *node.volume();
		// A narrow seed opens into a full row, then splits around a separate island.
		volume.setVoxel(0, 0, -3, frame);
		volume.setVoxelsRow(-4, 0, -2, width, frame);
		volume.setVoxelsRow(-4, 0, 2, width, frame);
		for (int z = -1; z <= 1; ++z) {
			volume.setVoxel(-4, 0, z, frame);
			volume.setVoxel(width - 5, 0, z, frame);
		}
		volume.setVoxel(0, 0, -1, markedAir);
		volume.setVoxel(0, 0, 0, center);
		const int id = graph.emplace(core::move(node));
		graph.updateTransforms();
		core::DynamicArray<int> pieces;
		ASSERT_FALSE(graph.physics().detachUnsupported(id, pieces, 1));
		EXPECT_EQ(frame, volume.voxel(-4, 0, -2));
		ASSERT_TRUE(graph.physics().detachUnsupported(id, pieces));
		ASSERT_EQ(2u, pieces.size());
		const voxel::RawVolume &detached = *graph.node(pieces[0]).volume();
		EXPECT_EQ(voxel::Region(0, 0, 0, width - 1, 0, 5), detached.region());
		EXPECT_EQ(frame, detached.voxel(0, 0, 1));
		EXPECT_EQ(frame, detached.voxel(width - 1, 0, 3));
		EXPECT_EQ(voxel::Voxel(), detached.voxel(4, 0, 3));
		EXPECT_EQ(center, graph.node(pieces[1]).volume()->voxel(0, 0, 0));
		EXPECT_EQ(markedAir, volume.voxel(0, 0, -1));
		EXPECT_EQ(voxel::Voxel(), volume.voxel(0, 0, -3));
		EXPECT_EQ(width >= voxel::RawVolume::chunkedStorageThreshold(), volume.isSparse());
	}
}

TEST_F(PhysicsTest, testDetachRejectsSharedOrProtectedModels) {
	SceneGraph graph;
	SceneGraphNode node(SceneGraphNodeType::Model);
	node.createVolume(voxel::Region(0, 1));
	node.setPhysicsBodyType(PhysicsBodyType::Static);
	node.volume()->setVoxel(0, 1, 0, voxel::Voxel(voxel::VoxelType::Generic, 1));
	const int id = graph.emplace(core::move(node));
	SceneGraphNode &source = graph.node(id);
	core::DynamicArray<int> pieces;
	source.setLocked(true);
	EXPECT_FALSE(graph.physics().detachUnsupported(id, pieces));
	source.setLocked(false);
	source.setProperty(PropPhysicsColliderBounds, SceneGraphNode::encodeColliderBounds(toAABB(source.region())));
	EXPECT_FALSE(graph.physics().detachUnsupported(id, pieces));
	source.removeProperty(PropPhysicsColliderBounds);
	SceneGraphNode reference(SceneGraphNodeType::ModelReference);
	ASSERT_TRUE(reference.setReference(source));
	const int refId = graph.emplace(core::move(reference));
	EXPECT_FALSE(graph.physics().detachUnsupported(refId, pieces));
	EXPECT_FALSE(graph.physics().detachUnsupported(id, pieces));
	EXPECT_TRUE(source.children().empty());
	EXPECT_EQ(1u, source.volume()->voxel(0, 1, 0).getColor());
}

TEST_F(PhysicsTest, testVoxelOverlapWithNegativeVolumeOrigin) {
	for (int width : {4, voxel::RawVolume::chunkedStorageThreshold()}) {
		voxel::RawVolume volume(voxel::Region(-3, -2, -1, width - 4, 1, 2));
		CollisionNodes nodes;
		nodes.emplace_back(&volume, math::Mat4f::identity());
		KinematicBody body;
		body.position = math::Vec3f(-1.5f, -1.0f, 0.5f);
		EXPECT_FALSE(Physics().overlaps(nodes, body));
		volume.setVoxel(-2, -1, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
		EXPECT_TRUE(Physics().overlaps(nodes, body));
		EXPECT_EQ(width >= voxel::RawVolume::chunkedStorageThreshold(), volume.isSparse());
	}
}

TEST_F(PhysicsTest, testEmptyRowCollisionBudgetAndEdits) {
	voxel::RawVolume volume(voxel::Region(-40, 0, 0, 39, 0, 0));
	CollisionNodes nodes;
	nodes.emplace_back(&volume, math::Mat4f::identity());
	KinematicBody body;
	body.position = math::Vec3f(0.0f, 0.0f, 0.5f);
	body.halfExtents = math::Vec3f(33.0f, 0.5f, 0.5f);
	body.setRotation(math::Quatf::identity());
	const voxel::Voxel solid(voxel::VoxelType::Generic, 1);
	volume.setVoxel(33, 0, 0, solid);
	const Physics limited(2);
	limited.overlaps(nodes, body);
	EXPECT_TRUE(limited.exhausted());
	for (int x : {-2, -1, 32}) {
		const Physics probe(16);
		EXPECT_FALSE(probe.overlaps(nodes, body));
		volume.setVoxel(x, 0, 0, solid);
		EXPECT_TRUE(probe.overlaps(nodes, body));
		volume.setVoxel(x, 0, 0, voxel::Voxel());
		EXPECT_FALSE(probe.overlaps(nodes, body));
		EXPECT_FALSE(probe.exhausted());
	}
}

TEST_F(PhysicsTest, testGroundRebound) {
	voxel::RawVolume floor(voxel::Region(0, 0, 0, 0, 0, 0));
	floor.setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	CollisionNodes nodes;
	nodes.emplace_back(&floor, math::Mat4f::identity());

	Physics physics;
	KinematicBody body;
	body.position = math::Vec3f(0.5f, 1.3f, 0.5f);
	body.velocity = math::Vec3f(0.0f, -8.0f, 0.0f);
	body.restitution = 0.5f;
	physics.update(0.05, nodes, body, 0.0f);
	ASSERT_TRUE(body.collidedY);
	EXPECT_FLOAT_EQ(4.0f, body.velocity.y);
	EXPECT_FALSE(body.isGrounded());

	body.velocity.y = math::epsilonf * 0.5f;
	EXPECT_TRUE(body.isGrounded());

	body.position.y = 1.005f;
	body.velocity.y = -0.5f;
	physics.update(0.05, nodes, body, 0.0f);
	EXPECT_TRUE(body.isGrounded());
	EXPECT_FLOAT_EQ(0.0f, body.velocity.y);
}

TEST_F(PhysicsTest, testRestingBodyReusesHorizontalSupportContact) {
	voxel::RawVolume floor(voxel::Region(0, 0));
	floor.setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	CollisionNodes nodes;
	nodes.emplace_back(&floor, math::Mat4f::identity());
	nodes[0].physicsNodeId = 1;

	core::DynamicArray<KinematicBody *> candidates;
	KinematicBody body;
	body.position = math::Vec3f(0.5f, 1.005f, 0.5f);
	body.velocity.y = -0.5f;
	const Physics landing(256, &candidates);
	landing.update(1.0 / 60.0, nodes, body, 9.8f);
	ASSERT_TRUE(body.isGrounded());
	const float height = body.position.y;

	const Physics resting(256, &candidates);
	resting.update(1.0 / 60.0, nodes, body, 9.8f);
	EXPECT_TRUE(body.isGrounded());
	EXPECT_FLOAT_EQ(height, body.position.y);
	EXPECT_EQ(2u, resting.work());

	floor.setVoxel(0, 0, 0, voxel::Voxel());
	resting.update(1.0 / 60.0, nodes, body, 9.8f);
	EXPECT_LT(body.position.y, height);
	EXPECT_FALSE(body.isGrounded());
}

TEST_F(PhysicsTest, testSphereCanMoveAlongFloorContact) {
	voxel::RawVolume floor(voxel::Region(0, 0, 0, 3, 0, 3));
	const voxel::Voxel solid = voxel::createVoxel(voxel::VoxelType::Generic, 1);
	for (int z = 0; z < 4; ++z) {
		for (int x = 0; x < 4; ++x) {
			floor.setVoxel(x, 0, z, solid);
		}
	}
	CollisionNodes nodes;
	nodes.emplace_back(&floor, math::Mat4f::identity());
	KinematicBody ball;
	ball.shape = PhysicsColliderShape::Sphere;
	ball.halfExtents = math::Vec3f(0.5f);
	ball.setRotation(math::Quatf::identity());
	ball.position = math::Vec3f(1.5f, 1.0f, 1.5f);
	ball.velocity = math::Vec3f(2.0f, 0.0f, 1.0f);
	ball.stepUp = false;
	Physics().update(1.0 / 60.0, nodes, ball, 9.8f);
	EXPECT_TRUE(ball.isGrounded());
	EXPECT_FALSE(ball.collidedX);
	EXPECT_FALSE(ball.collidedZ);
	EXPECT_GT(ball.position.x, 1.5f);
	EXPECT_GT(ball.position.z, 1.5f);
}

TEST_F(PhysicsTest, testTiltedBodyRocksAfterLandingOnStaticFloor) {
	voxel::RawVolume floor(voxel::Region(-1, 0, -1, 1, 0, 1));
	const voxel::Voxel solid = voxel::createVoxel(voxel::VoxelType::Generic, 1);
	for (int z = -1; z <= 1; ++z) {
		for (int x = -1; x <= 1; ++x) {
			floor.setVoxel(x, 0, z, solid);
		}
	}
	CollisionNodes noColliders;
	CollisionNodes nodes;
	nodes.emplace_back(&floor, math::Mat4f::identity());
	nodes[0].physicsNodeId = 1;
	core::DynamicArray<KinematicBody *> candidates;
	const Physics physics(8192, &candidates);

	constexpr double Step = 1.0 / 60.0;
	KinematicBody body;
	const math::Vec3f center = body.center();
	body.angularVelocity.z = 12.0f;
	physics.rotate(Step, noColliders, body);
	EXPECT_NEAR(center.y, body.center().y, math::epsilonf);
	const math::Quatf initial = body.rotation;
	body.position = math::Vec3f(0.5f, 1.01f, 0.5f);
	body.angularVelocity.z = 0.0f;
	body.velocity.y = -2.0f;

	physics.update(Step, nodes, body, 9.8f);
	ASSERT_TRUE(body.isGrounded());
	EXPECT_FLOAT_EQ(0.0f, body.velocity.y);
	physics.rotate(Step, nodes, body);
	EXPECT_LT(body.rotation.z, initial.z);
	EXPECT_LT(body.angularVelocity.z, 0.0f);

	float lowestTilt = body.rotation.z;
	for (int i = 0; i < 180; ++i) {
		physics.update(Step, nodes, body, 9.8f);
		physics.rotate(Step, nodes, body);
		lowestTilt = core_min(lowestTilt, body.rotation.z);
	}
	EXPECT_LT(lowestTilt, 0.0f);
	EXPECT_NEAR(0.0f, body.rotation.z, 0.01f);
	EXPECT_LT(math::abs(body.angularVelocity.z), 0.1f);
	EXPECT_TRUE(body.isGrounded());
	EXPECT_FALSE(physics.exhausted());
}

TEST_F(PhysicsTest, testSpinningBodyKeepsTurningAgainstStaticWall) {
	voxel::RawVolume wall(voxel::Region(1, 0, 0, 1, 0, 0));
	wall.setVoxel(1, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	CollisionNodes nodes;
	nodes.emplace_back(&wall, math::Mat4f::identity());
	nodes[0].physicsNodeId = 1;
	core::DynamicArray<KinematicBody *> candidates;
	const Physics physics(1024, &candidates);

	constexpr double Step = 1.0 / 60.0;
	KinematicBody body;
	body.position = math::Vec3f(0.79f, 0.1f, 0.5f);
	body.velocity.x = 2.0f;
	body.angularVelocity.z = 6.0f;
	physics.update(Step, nodes, body, 0.0f);
	ASSERT_TRUE(body.collidedX);
	ASSERT_FLOAT_EQ(0.0f, body.velocity.x);
	physics.rotate(Step, nodes, body);
	const float tilt = body.rotation.z;
	EXPECT_GT(tilt, 0.0f);
	EXPECT_LE(body.bounds().getUpperX(), 1.0f);

	physics.update(Step, nodes, body, 0.0f);
	physics.rotate(Step, nodes, body);
	EXPECT_GT(body.rotation.z, tilt);
	EXPECT_LE(body.bounds().getUpperX(), 1.0f);
}

TEST_F(PhysicsTest, testKinematicContactTransfersMomentumAndSpin) {
	KinematicBody body;
	body.position = math::Vec3f(0.5f, 0.0f, 0.5f);
	body.velocity = math::Vec3f(12.0f, 0.0f, 0.0f);
	body.restitution = 1.0f;

	KinematicBody other;
	other.position = math::Vec3f(1.0f, 0.0f, 0.5f);
	other.mass = 3.0f;
	other.restitution = 1.0f;
	other.sleeping = true;

	CollisionNodes nodes;
	core::DynamicArray<KinematicBody *> candidates;
	candidates.push_back(&other);
	const Physics physics(2048, &candidates);
	physics.update(1.0 / 60.0, nodes, body, 0.0f);
	EXPECT_NEAR(-6.0f, body.velocity.x, 0.001f);
	EXPECT_NEAR(6.0f, other.velocity.x, 0.001f);
	EXPECT_FALSE(other.sleeping);
	EXPECT_TRUE(body.exchangedImpulse);
	EXPECT_TRUE(other.exchangedImpulse);
	EXPECT_FLOAT_EQ(0.0f, math::length2(body.angularVelocity));

	body.position = math::Vec3f(0.5f, 0.0f, 0.35f);
	body.velocity = math::Vec3f(12.0f, 0.0f, 0.0f);
	other.velocity = math::Vec3f(0.0f);
	physics.update(1.0 / 60.0, nodes, body, 0.0f);
	EXPECT_NEAR(12.0f, body.velocity.x + other.mass * other.velocity.x, 0.001f);
	EXPECT_NE(0.0f, body.angularVelocity.y);
	EXPECT_NE(0.0f, other.angularVelocity.y);
	candidates.clear();
	physics.rotate(1.0 / 60.0, nodes, body);
	EXPECT_NE(math::Quatf::identity(), body.rotation);
	EXPECT_GT(body.extents.x, KinematicBody::DefaultExtents.x);
}

TEST_F(PhysicsTest, testGroundedBodyDoesNotStepOntoAnotherBody) {
	voxel::RawVolume floor(voxel::Region(0, 0, 0, 1, 0, 0));
	const voxel::Voxel solid = voxel::createVoxel(voxel::VoxelType::Generic, 1);
	floor.setVoxel(0, 0, 0, solid);
	floor.setVoxel(1, 0, 0, solid);
	CollisionNodes nodes;
	nodes.emplace_back(&floor, math::Mat4f::identity());

	KinematicBody body;
	body.position = {0.5f, 1.001f, 0.5f};
	body.velocity = {12.0f, 0.0f, 0.0f};
	body.collidedY = true;
	KinematicBody other;
	other.position = {1.0f, 1.001f, 0.5f};
	core::DynamicArray<KinematicBody *> candidates;
	candidates.push_back(&other);
	const Physics physics(2048, &candidates);
	physics.update(1.0 / 60.0, nodes, body, 9.8f);

	EXPECT_TRUE(body.isGrounded());
	EXPECT_LT(body.position.y, 1.01f);
	EXPECT_GT(other.velocity.x, 0.0f);
}

TEST_F(PhysicsTest, testRotatedBoxVoxelContacts) {
	voxel::RawVolume volume(voxel::Region(0, 0));
	volume.setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	CollisionNodes nodes;
	const math::Mat4f centered = math::translate(math::Mat4f::identity(), math::Vec3f(0.5f));
	nodes.emplace_back(&volume, centered * math::eulerAngleY(math::radians(45.0f)));
	KinematicBody body;
	body.halfExtents = math::Vec3f(0.5f);
	body.setRotation(math::Quatf::identity());
	body.position = {0.0f, -0.5f, 1.3f};
	EXPECT_FALSE(Physics().overlaps(nodes, body));
	body.position.z = 1.2f;
	EXPECT_TRUE(Physics().overlaps(nodes, body));

	nodes[0] = CollisionNode(&volume, centered);
	body.setRotation(math::angleAxis(math::radians(45.0f), math::Vec3f(0, 1, 0)));
	body.position = {1.0f, -0.5f, 1.0f};
	EXPECT_FALSE(Physics().overlaps(nodes, body));
	body.position.x = 0.6f;
	EXPECT_TRUE(Physics().overlaps(nodes, body));
}

TEST_F(PhysicsTest, testBoxFallsPastRotatedLedge) {
	voxel::RawVolume volume(voxel::Region(0, 0, 0, 0, 0, 1));
	volume.setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	volume.setVoxel(0, 0, 1, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	CollisionNodes nodes;
	const math::Mat4f centered = math::translate(math::Mat4f::identity(), math::Vec3f(0.5f));
	nodes.emplace_back(&volume, centered * math::eulerAngleY(math::radians(36.6f)));
	nodes[0].physicsNodeId = 1;
	core::DynamicArray<KinematicBody *> candidates;
	const Physics physics(65536, &candidates);
	KinematicBody body;
	body.halfExtents = math::Vec3f(0.5f);
	body.setRotation(math::Quatf::identity());
	body.position = {0.34f, 0.6f, 1.47f};
	body.velocity.y = -10.0f;
	body.frictionDecay = 0.75f;
	body.stepUp = false;
	constexpr double Step = 1.0 / 60.0;
	physics.update(Step, nodes, body, 9.8f);
	ASSERT_TRUE(body.collidedY);
	EXPECT_LT(body.velocity.y, 0.0f);
	EXPECT_LT(body.angularVelocity.z, 0.0f);
	EXPECT_EQ(-1, body.supportId);
	for (int i = 0; i < 180; ++i) {
		physics.rotate(Step, nodes, body);
		physics.update(Step, nodes, body, 9.8f);
	}
	EXPECT_LT(body.center().y, -1.0f);
	EXPECT_FALSE(body.isGrounded());
	EXPECT_FALSE(physics.exhausted());
}

TEST_F(PhysicsTest, testBoxLandingAcrossVoxelSeam) {
	voxel::RawVolume floor(voxel::Region(0, 0, 0, 1, 0, 0));
	const voxel::Voxel solid = voxel::createVoxel(voxel::VoxelType::Generic, 1);
	floor.setVoxel(0, 0, 0, solid);
	CollisionNodes nodes;
	nodes.emplace_back(&floor, math::Mat4f::identity());
	nodes[0].physicsNodeId = 1;
	core::DynamicArray<KinematicBody *> candidates;
	const Physics physics(256, &candidates);
	KinematicBody body;
	body.halfExtents = math::Vec3f(0.5f);
	body.setRotation(math::Quatf::identity());
	body.position = {1.5f, 0.9f, 0.5f};
	EXPECT_FALSE(physics.overlaps(nodes, body));

	// The first occupied cell touches the box, but the next one supports its center.
	floor.setVoxel(1, 0, 0, solid);
	body.position = {1.2f, 1.01f, 0.5f};
	body.velocity = {2.0f, -4.0f, 0.0f};
	body.frictionDecay = 0.75f;
	physics.update(1.0 / 60.0, nodes, body, 0.0f);
	ASSERT_TRUE(body.isGrounded());
	EXPECT_EQ(math::Vec3i(1, 0, 0), body.supportVoxel);
	EXPECT_FLOAT_EQ(1.0f, body.velocity.x);
	EXPECT_EQ(math::Vec3f(0.0f), body.angularVelocity);
}

TEST_F(PhysicsTest, testRoundedCollidersRejectBoxCornerContacts) {
	struct CollisionProbe : Physics {
		using Physics::Physics;
		using Physics::checkCollision;
	};
	voxel::RawVolume voxel(voxel::Region(0, 0));
	voxel.setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	CollisionNodes nodes;
	nodes.emplace_back(&voxel, math::Mat4f::identity());
	const CollisionProbe probe;

	KinematicBody body;
	body.halfExtents = math::Vec3f(0.5f);
	body.setRotation(math::Quatf::identity());
	EXPECT_TRUE(probe.checkCollision(nodes, {1.4f, 0.0f, 1.4f}, body));
	body.shape = PhysicsColliderShape::Sphere;
	body.setRotation(math::Quatf::identity());
	EXPECT_FALSE(probe.checkCollision(nodes, {1.4f, 0.0f, 1.4f}, body));
	EXPECT_TRUE(probe.checkCollision(nodes, {1.3f, 0.0f, 1.3f}, body));

	body.shape = PhysicsColliderShape::Capsule;
	body.halfExtents = {0.25f, 1.0f, 0.25f};
	body.setRotation(math::Quatf::identity());
	EXPECT_FALSE(probe.checkCollision(nodes, {1.2f, 0.5f, 1.2f}, body));
	EXPECT_TRUE(probe.checkCollision(nodes, {1.1f, 0.5f, 1.1f}, body));
	EXPECT_FALSE(probe.checkCollision(nodes, {1.5f, 0.5f, 0.5f}, body));
	body.setRotation(math::angleAxis(math::radians(90.0f), math::Vec3f(0.0f, 0.0f, 1.0f)));
	EXPECT_TRUE(probe.checkCollision(nodes, {1.5f, 0.5f, 0.5f}, body));

	KinematicBody other;
	other.shape = PhysicsColliderShape::Sphere;
	other.halfExtents = math::Vec3f(0.5f);
	other.setRotation(math::Quatf::identity());
	other.position = {0.0f, 0.0f, 0.0f};
	const core::DynamicArray<KinematicBody *> candidates{&other};
	const CollisionProbe bodyProbe(1024, &candidates);
	CollisionNodes noVoxels;
	body.shape = PhysicsColliderShape::Sphere;
	body.halfExtents = math::Vec3f(0.5f);
	body.setRotation(math::Quatf::identity());
	EXPECT_FALSE(bodyProbe.checkCollision(noVoxels, {0.8f, 0.0f, 0.8f}, body));
	EXPECT_TRUE(bodyProbe.checkCollision(noVoxels, {0.6f, 0.0f, 0.6f}, body));
}

TEST_F(PhysicsTest, testGravityAndGroundCollision) {
	// Create a scene with a ground plane
	SceneGraph sceneGraph;
	SceneGraphNode modelNode(SceneGraphNodeType::Model);
	modelNode.setName("ground");

	// Create a volume with a ground plane at y=0
	voxel::RawVolume v(voxel::Region(0, 0, 0, 15, 15, 15));
	const voxel::Voxel solidVoxel = voxel::createVoxel(voxel::VoxelType::Generic, 1);

	// Build a ground plane (2 layers thick for better collision detection)
	for (int x = 0; x <= 15; ++x) {
		for (int z = 0; z <= 15; ++z) {
			v.setVoxel(x, 0, z, solidVoxel);
			v.setVoxel(x, 1, z, solidVoxel);
		}
	}

	modelNode.setUnownedVolume(&v);
	sceneGraph.emplace(core::move(modelNode));

	// Get collision nodes
	CollisionNodes nodes;
	sceneGraph.getCollisionNodes(nodes, 0, scenegraph::toAABB(v.region()));
	ASSERT_EQ(1u, nodes.size()) << "Expected one collision node";

	// Create a body above the ground
	KinematicBody body;
	body.position = math::Vec3f(8.0f, 10.0f, 8.0f);
	body.velocity = math::Vec3f(0.0f, 0.0f, 0.0f);
	body.extents = math::Vec3f(0.4f, 0.8f, 0.4f);

	Physics physics;
	const float gravity = 9.81f;
	const double deltaTime = 0.016; // ~60 FPS

	// Simulate falling for multiple frames
	const math::Vec3f startPosition = body.position;

	// First frame - body should start falling
	physics.update(deltaTime, nodes, body, gravity);
	EXPECT_LT(body.position.y, startPosition.y) << "Body should have moved down due to gravity";
	EXPECT_FALSE(body.isGrounded()) << "Body should not be on ground yet";

	// Simulate for several seconds to ensure body hits ground
	for (int i = 0; i < 120; ++i) {
		physics.update(deltaTime, nodes, body, gravity);
		if (body.isGrounded()) {
			break;
		}
	}

	// Body should be on the ground
	EXPECT_TRUE(body.isGrounded()) << "Body should have hit the ground";
	EXPECT_TRUE(body.collidedY) << "Body should have Y collision";
	EXPECT_GT(body.position.y, 1.5f) << "Body should be above the ground plane (y > 1.5)";
	EXPECT_LT(body.position.y, 4.0f) << "Body should be near the ground (y < 4.0)";
}

TEST_F(PhysicsTest, testWallCollision) {
	// Create a scene with walls
	SceneGraph sceneGraph;
	SceneGraphNode modelNode(SceneGraphNodeType::Model);
	modelNode.setName("walls");

	voxel::RawVolume v(voxel::Region(0, 0, 0, 31, 31, 31));
	const voxel::Voxel solidVoxel = voxel::createVoxel(voxel::VoxelType::Generic, 1);

	// Build a ground plane
	for (int x = 0; x <= 31; ++x) {
		for (int z = 0; z <= 31; ++z) {
			v.setVoxel(x, 0, z, solidVoxel);
		}
	}

	// Build a wall at x=20
	for (int y = 0; y <= 10; ++y) {
		for (int z = 0; z <= 31; ++z) {
			v.setVoxel(20, y, z, solidVoxel);
		}
	}

	modelNode.setUnownedVolume(&v);
	sceneGraph.emplace(core::move(modelNode));

	CollisionNodes nodes;
	sceneGraph.getCollisionNodes(nodes, 0, scenegraph::toAABB(v.region()));
	ASSERT_EQ(1u, nodes.size());

	// Create a body moving toward the wall
	KinematicBody body;
	body.position = math::Vec3f(15.0f, 5.0f, 15.0f);
	body.velocity = math::Vec3f(5.0f, 0.0f, 0.0f); // Moving in +X direction
	body.extents = math::Vec3f(0.4f, 0.8f, 0.4f);

	Physics physics;
	const float gravity = 9.81f;
	const double deltaTime = 0.016;

	// Simulate for several frames
	for (int i = 0; i < 60; ++i) {
		physics.update(deltaTime, nodes, body, gravity);
		if (body.collidedX) {
			break;
		}
	}

	// Body should have hit the wall
	EXPECT_TRUE(body.collidedX) << "Body should have hit the wall";
	EXPECT_LT(body.position.x, 20.0f) << "Body should be stopped before the wall";
}

TEST_F(PhysicsTest, testNoCollisionInEmptySpace) {
	// Create an empty volume
	SceneGraph sceneGraph;
	SceneGraphNode modelNode(SceneGraphNodeType::Model);
	modelNode.setName("empty");

	voxel::RawVolume v(voxel::Region(0, 0, 0, 15, 15, 15));
	// No voxels set - completely empty

	modelNode.setUnownedVolume(&v);
	sceneGraph.emplace(core::move(modelNode));

	CollisionNodes nodes;
	sceneGraph.getCollisionNodes(nodes, 0, scenegraph::toAABB(v.region()));

	// Create a body
	KinematicBody body;
	body.position = math::Vec3f(8.0f, 8.0f, 8.0f);
	body.velocity = math::Vec3f(0.0f, 0.0f, 0.0f);
	body.extents = math::Vec3f(0.4f, 0.8f, 0.4f);

	Physics physics;
	const float gravity = 9.81f;
	const double deltaTime = 0.016;

	const math::Vec3f startPosition = body.position;

	// Update once
	physics.update(deltaTime, nodes, body, gravity);

	// Body should fall without collision
	EXPECT_LT(body.position.y, startPosition.y) << "Body should fall due to gravity";
	EXPECT_FALSE(body.isColliding()) << "Body should not collide in empty space";
}

TEST_F(PhysicsTest, testFriction) {
	// Create a scene with a ground plane
	SceneGraph sceneGraph;
	SceneGraphNode modelNode(SceneGraphNodeType::Model);
	modelNode.setName("ground");

	voxel::RawVolume v(voxel::Region(0, 0, 0, 31, 31, 31));
	const voxel::Voxel solidVoxel = voxel::createVoxel(voxel::VoxelType::Generic, 1);

	// Build a ground plane
	for (int x = 0; x <= 31; ++x) {
		for (int z = 0; z <= 31; ++z) {
			v.setVoxel(x, 0, z, solidVoxel);
			v.setVoxel(x, 1, z, solidVoxel);
		}
	}

	modelNode.setUnownedVolume(&v);
	sceneGraph.emplace(core::move(modelNode));

	CollisionNodes nodes;
	sceneGraph.getCollisionNodes(nodes, 0, scenegraph::toAABB(v.region()));

	// Create a body on the ground with horizontal velocity
	KinematicBody body;
	body.position = math::Vec3f(15.0f, 10.0f, 15.0f);
	body.velocity = math::Vec3f(5.0f, 0.0f, 0.0f); // Moving in +X direction
	body.extents = math::Vec3f(0.4f, 0.8f, 0.4f);
	body.frictionDecay = 0.1f; // High friction for testing

	Physics physics;
	const float gravity = 9.81f;
	const double deltaTime = 0.016;

	// Let body fall to ground first
	for (int i = 0; i < 120; ++i) {
		physics.update(deltaTime, nodes, body, gravity);
		if (body.isGrounded()) {
			break;
		}
	}

	ASSERT_TRUE(body.isGrounded()) << "Body should be on ground";

	// Now apply horizontal velocity
	body.velocity.x = 5.0f;
	const float startVelocityX = body.velocity.x;

	// Simulate for several frames
	for (int i = 0; i < 30; ++i) {
		physics.update(deltaTime, nodes, body, gravity);
	}

	// Velocity should have decreased due to friction
	EXPECT_LT(math::abs(body.velocity.x), startVelocityX) << "Friction should have reduced velocity";
}

TEST_F(PhysicsTest, testStairWalking_SingleStep) {
	// Create a scene with stairs (1 voxel high step)
	SceneGraph sceneGraph;
	SceneGraphNode modelNode(SceneGraphNodeType::Model);
	modelNode.setName("stairs");

	voxel::RawVolume v(voxel::Region(0, 0, 0, 31, 31, 31));
	const voxel::Voxel solidVoxel = voxel::createVoxel(voxel::VoxelType::Generic, 1);

	// Build first platform at y=0-1
	for (int x = 0; x <= 15; ++x) {
		for (int z = 0; z <= 31; ++z) {
			v.setVoxel(x, 0, z, solidVoxel);
			v.setVoxel(x, 1, z, solidVoxel);
		}
	}

	// Build second platform (1 voxel higher) at x=16-31, y=0-2
	for (int x = 16; x <= 31; ++x) {
		for (int z = 0; z <= 31; ++z) {
			v.setVoxel(x, 0, z, solidVoxel);
			v.setVoxel(x, 1, z, solidVoxel);
			v.setVoxel(x, 2, z, solidVoxel);
		}
	}

	modelNode.setUnownedVolume(&v);
	sceneGraph.emplace(core::move(modelNode));

	CollisionNodes nodes;
	sceneGraph.getCollisionNodes(nodes, 0, scenegraph::toAABB(v.region()));
	ASSERT_EQ(1u, nodes.size());

	// Create a body with height 2 (extents.y = 1.0) which should allow 1 voxel steps
	KinematicBody body;
	body.position = math::Vec3f(10.0f, 10.0f, 15.0f);
	body.velocity = math::Vec3f(2.0f, 0.0f, 0.0f); // Moving toward the step
	body.extents = math::Vec3f(0.4f, 1.0f, 0.4f);	 // Height = 2.0, can step 1 voxel
	body.frictionDecay = 0.9f;					 // Reduce friction so body maintains movement

	Physics physics;
	const float gravity = 9.81f;
	const double deltaTime = 0.016;

	// Let body fall to ground first
	for (int i = 0; i < 120; ++i) {
		physics.update(deltaTime, nodes, body, gravity);
		if (body.isGrounded()) {
			break;
		}
	}
	ASSERT_TRUE(body.isGrounded()) << "Body should be on ground";

	// Apply horizontal velocity toward the step and maintain it (simulating continuous input)
	const float startX = body.position.x;
	const float targetVelocity = 2.0f;
	KinematicBody rollingBody = body;
	rollingBody.stepUp = false;

	// Simulate movement - body should climb the step
	for (int i = 0; i < 150; ++i) {
		// Keep applying movement (simulating player holding movement key)
		body.velocity.x = targetVelocity;
		physics.update(deltaTime, nodes, body, gravity);
		// If we've moved past the step
		if (body.position.x > 16.0f) {
			break;
		}
	}

	// Body should have climbed the step and moved forward
	EXPECT_GT(body.position.x, startX) << "Body should have moved forward";
	EXPECT_GT(body.position.x, 16.0f) << "Body should have crossed the step";
	EXPECT_GT(body.position.y, 2.0f) << "Body should be on the higher platform";
	EXPECT_LT(body.position.y, 5.0f) << "Body should not be too high";

	for (int i = 0; i < 250; ++i) {
		rollingBody.velocity.x = targetVelocity;
		physics.update(deltaTime, nodes, rollingBody, gravity);
	}
	EXPECT_TRUE(rollingBody.collidedX);
	EXPECT_LT(rollingBody.position.x, 16.0f);
	EXPECT_NEAR(2.0f, rollingBody.position.y, 0.02f);
}

TEST_F(PhysicsTest, testStairWalking_TwoVoxelStep) {
	// Create a scene with a 2 voxel high step
	SceneGraph sceneGraph;
	SceneGraphNode modelNode(SceneGraphNodeType::Model);
	modelNode.setName("stairs");

	voxel::RawVolume v(voxel::Region(0, 0, 0, 31, 31, 31));
	const voxel::Voxel solidVoxel = voxel::createVoxel(voxel::VoxelType::Generic, 1);

	// Build first platform at y=0-1
	for (int x = 0; x <= 15; ++x) {
		for (int z = 0; z <= 31; ++z) {
			v.setVoxel(x, 0, z, solidVoxel);
			v.setVoxel(x, 1, z, solidVoxel);
		}
	}

	// Build second platform (2 voxels higher) at x=16-31, y=0-3
	for (int x = 16; x <= 31; ++x) {
		for (int z = 0; z <= 31; ++z) {
			v.setVoxel(x, 0, z, solidVoxel);
			v.setVoxel(x, 1, z, solidVoxel);
			v.setVoxel(x, 2, z, solidVoxel);
			v.setVoxel(x, 3, z, solidVoxel);
		}
	}

	modelNode.setUnownedVolume(&v);
	sceneGraph.emplace(core::move(modelNode));

	CollisionNodes nodes;
	sceneGraph.getCollisionNodes(nodes, 0, scenegraph::toAABB(v.region()));

	// Create a body with height 4 (extents.y = 2.0) which should allow 2 voxel steps
	KinematicBody body;
	body.position = math::Vec3f(10.0f, 10.0f, 15.0f);
	body.velocity = math::Vec3f(2.0f, 0.0f, 0.0f);
	body.extents = math::Vec3f(0.4f, 2.0f, 0.4f); // Height = 4.0, can step 2 voxels
	body.frictionDecay = 0.9f;					// Reduce friction

	Physics physics;
	const float gravity = 9.81f;
	const double deltaTime = 0.016;

	// Let body fall to ground
	for (int i = 0; i < 120; ++i) {
		physics.update(deltaTime, nodes, body, gravity);
		if (body.isGrounded()) {
			break;
		}
	}
	ASSERT_TRUE(body.isGrounded());

	// Apply horizontal velocity and maintain it
	const float startX = body.position.x;
	const float targetVelocity = 2.0f;

	// Simulate movement
	for (int i = 0; i < 150; ++i) {
		body.velocity.x = targetVelocity;
		physics.update(deltaTime, nodes, body, gravity);
		if (body.position.x > 16.0f) {
			break;
		}
	}

	// Body should have climbed the 2-voxel step
	EXPECT_GT(body.position.x, startX) << "Body should have moved forward";
	EXPECT_GT(body.position.x, 16.0f) << "Body should have crossed the step";
	EXPECT_GT(body.position.y, 3.0f) << "Body should be on the higher platform";
}

TEST_F(PhysicsTest, testStairWalking_TooHighStep) {
	// Create a scene with a step that's too high to climb
	SceneGraph sceneGraph;
	SceneGraphNode modelNode(SceneGraphNodeType::Model);
	modelNode.setName("stairs");

	voxel::RawVolume v(voxel::Region(0, 0, 0, 31, 31, 31));
	const voxel::Voxel solidVoxel = voxel::createVoxel(voxel::VoxelType::Generic, 1);

	// Build first platform at y=0-1
	for (int x = 0; x <= 15; ++x) {
		for (int z = 0; z <= 31; ++z) {
			v.setVoxel(x, 0, z, solidVoxel);
			v.setVoxel(x, 1, z, solidVoxel);
		}
	}

	// Build a wall/platform 3 voxels higher at x=16-31, y=0-4
	for (int x = 16; x <= 31; ++x) {
		for (int z = 0; z <= 31; ++z) {
			v.setVoxel(x, 0, z, solidVoxel);
			v.setVoxel(x, 1, z, solidVoxel);
			v.setVoxel(x, 2, z, solidVoxel);
			v.setVoxel(x, 3, z, solidVoxel);
			v.setVoxel(x, 4, z, solidVoxel);
		}
	}

	modelNode.setUnownedVolume(&v);
	sceneGraph.emplace(core::move(modelNode));

	CollisionNodes nodes;
	sceneGraph.getCollisionNodes(nodes, 0, scenegraph::toAABB(v.region()));

	// Create a body with height 2 (extents.y = 1.0) - can only step 1 voxel
	// But the step is 3 voxels high, so it should NOT be able to climb
	KinematicBody body;
	body.position = math::Vec3f(10.0f, 10.0f, 15.0f);
	body.velocity = math::Vec3f(2.0f, 0.0f, 0.0f);
	body.extents = math::Vec3f(0.4f, 1.0f, 0.4f); // Height = 2.0, can only step 1 voxel
	body.frictionDecay = 0.9f;					// Reduce friction

	Physics physics;
	const float gravity = 9.81f;
	const double deltaTime = 0.016;

	// Let body fall to ground
	for (int i = 0; i < 120; ++i) {
		physics.update(deltaTime, nodes, body, gravity);
		if (body.isGrounded()) {
			break;
		}
	}
	ASSERT_TRUE(body.isGrounded());

	// Apply horizontal velocity and maintain it
	const float targetVelocity = 2.0f;

	// Simulate movement
	for (int i = 0; i < 150; ++i) {
		body.velocity.x = targetVelocity;
		physics.update(deltaTime, nodes, body, gravity);
		if (body.collidedX) {
			break;
		}
	}

	// Body should be blocked - cannot climb a step that's too high
	EXPECT_TRUE(body.collidedX) << "Body should be blocked by the too-high step";
	EXPECT_LT(body.position.x, 16.0f) << "Body should not have crossed the step";
	EXPECT_LT(body.position.y, 4.0f) << "Body should still be on the lower platform";
}

TEST_F(PhysicsTest, testStairWalking_VelocityPreservation) {
	// Test that velocity is preserved during stair climbing (natural movement)
	SceneGraph sceneGraph;
	SceneGraphNode modelNode(SceneGraphNodeType::Model);
	modelNode.setName("stairs");

	voxel::RawVolume v(voxel::Region(0, 0, 0, 31, 31, 31));
	const voxel::Voxel solidVoxel = voxel::createVoxel(voxel::VoxelType::Generic, 1);

	// Build first platform
	for (int x = 0; x <= 15; ++x) {
		for (int z = 0; z <= 31; ++z) {
			v.setVoxel(x, 0, z, solidVoxel);
			v.setVoxel(x, 1, z, solidVoxel);
		}
	}

	// Build second platform (1 voxel higher)
	for (int x = 16; x <= 31; ++x) {
		for (int z = 0; z <= 31; ++z) {
			v.setVoxel(x, 0, z, solidVoxel);
			v.setVoxel(x, 1, z, solidVoxel);
			v.setVoxel(x, 2, z, solidVoxel);
		}
	}

	modelNode.setUnownedVolume(&v);
	sceneGraph.emplace(core::move(modelNode));

	CollisionNodes nodes;
	sceneGraph.getCollisionNodes(nodes, 0, scenegraph::toAABB(v.region()));

	KinematicBody body;
	body.position = math::Vec3f(10.0f, 10.0f, 15.0f);
	body.velocity = math::Vec3f(2.0f, 0.0f, 0.0f);
	body.extents = math::Vec3f(0.4f, 1.0f, 0.4f);
	body.frictionDecay = 0.9f; // Reduce friction

	Physics physics;
	const float gravity = 9.81f;
	const double deltaTime = 0.016;

	// Get on ground
	for (int i = 0; i < 120; ++i) {
		physics.update(deltaTime, nodes, body, gravity);
		if (body.isGrounded()) {
			break;
		}
	}

	// Set a specific velocity
	const float targetVelocity = 3.0f;

	// Simulate for a few frames as it approaches and climbs the step
	float velocityBeforeStep = 0.0f;
	float velocityAfterStep = 0.0f;
	bool passedStep = false;

	for (int i = 0; i < 150; ++i) {
		// Maintain velocity
		body.velocity.x = targetVelocity;

		if (body.position.x < 15.5f && body.position.x > 14.0f) {
			velocityBeforeStep = body.velocity.x;
		}

		physics.update(deltaTime, nodes, body, gravity);

		if (!passedStep && body.position.x > 16.5f) {
			velocityAfterStep = body.velocity.x;
			passedStep = true;
			break;
		}
	}
	ASSERT_TRUE(passedStep) << "Body should have passed the step";

	// Velocity should be maintained (not reduced to zero)
	// Allow some variance due to friction and numerical precision
	EXPECT_GT(velocityAfterStep, targetVelocity * 0.5f)
		<< "Velocity should be reasonably preserved after stepping (got " << velocityAfterStep << " from "
		<< velocityBeforeStep << ")";
}

TEST_F(PhysicsTest, testStairWalking_MultipleSteps) {
	// Test climbing multiple stairs in succession
	SceneGraph sceneGraph;
	SceneGraphNode modelNode(SceneGraphNodeType::Model);
	modelNode.setName("stairs");

	voxel::RawVolume v(voxel::Region(0, 0, 0, 63, 31, 31));
	const voxel::Voxel solidVoxel = voxel::createVoxel(voxel::VoxelType::Generic, 1);

	// Build a staircase with 4 steps
	for (int step = 0; step < 4; ++step) {
		const int xStart = step * 8;
		const int xEnd = xStart + 8;
		const int yHeight = step + 2; // Each step is 1 voxel higher

		for (int x = xStart; x < xEnd; ++x) {
			for (int z = 0; z <= 31; ++z) {
				for (int y = 0; y < yHeight; ++y) {
					v.setVoxel(x, y, z, solidVoxel);
				}
			}
		}
	}

	modelNode.setUnownedVolume(&v);
	sceneGraph.emplace(core::move(modelNode));

	CollisionNodes nodes;
	sceneGraph.getCollisionNodes(nodes, 0, scenegraph::toAABB(v.region()));

	KinematicBody body;
	body.position = math::Vec3f(4.0f, 10.0f, 15.0f);
	body.velocity = math::Vec3f(3.0f, 0.0f, 0.0f);
	body.extents = math::Vec3f(0.4f, 1.0f, 0.4f); // Can step 1 voxel at a time
	body.frictionDecay = 0.9f;					// Reduce friction

	Physics physics;
	const float gravity = 9.81f;
	const double deltaTime = 0.016;

	// Get on ground
	for (int i = 0; i < 120; ++i) {
		physics.update(deltaTime, nodes, body, gravity);
		if (body.isGrounded()) {
			break;
		}
	}

	const float startX = body.position.x;
	const float targetVelocity = 3.0f;

	// Simulate climbing all steps
	for (int i = 0; i < 400; ++i) {
		// Maintain velocity
		body.velocity.x = targetVelocity;
		physics.update(deltaTime, nodes, body, gravity);
		if (body.position.x > 30.0f) {
			break;
		}
	}

	// Body should have climbed all stairs
	EXPECT_GT(body.position.x, startX + 19.0f) << "Body should have moved significantly forward";
	EXPECT_GT(body.position.y, 3.5f) << "Body should be on a higher platform after multiple steps";
}

TEST_F(PhysicsTest, testStairWalking_NoStepInAir) {
	// Test that stepping up doesn't work in the air
	SceneGraph sceneGraph;
	SceneGraphNode modelNode(SceneGraphNodeType::Model);
	modelNode.setName("platforms");

	voxel::RawVolume v(voxel::Region(0, 0, 0, 31, 31, 31));
	const voxel::Voxel solidVoxel = voxel::createVoxel(voxel::VoxelType::Generic, 1);

	// Build first platform
	for (int x = 0; x <= 10; ++x) {
		for (int z = 0; z <= 31; ++z) {
			v.setVoxel(x, 0, z, solidVoxel);
			v.setVoxel(x, 1, z, solidVoxel);
		}
	}

	// Build second platform with a gap (no ground between)
	for (int x = 20; x <= 31; ++x) {
		for (int z = 0; z <= 31; ++z) {
			v.setVoxel(x, 0, z, solidVoxel);
			v.setVoxel(x, 1, z, solidVoxel);
			v.setVoxel(x, 2, z, solidVoxel);
		}
	}

	modelNode.setUnownedVolume(&v);
	sceneGraph.emplace(core::move(modelNode));

	CollisionNodes nodes;
	sceneGraph.getCollisionNodes(nodes, 0, scenegraph::toAABB(v.region()));

	KinematicBody body;
	body.position = math::Vec3f(9.0f, 10.0f, 15.0f);
	body.velocity = math::Vec3f(5.0f, 0.0f, 0.0f);
	body.extents = math::Vec3f(0.4f, 1.0f, 0.4f);

	Physics physics;
	const float gravity = 9.81f;
	const double deltaTime = 0.016;

	// Get on ground
	for (int i = 0; i < 120; ++i) {
		physics.update(deltaTime, nodes, body, gravity);
		if (body.isGrounded()) {
			break;
		}
	}

	body.velocity.x = 5.0f;

	// Simulate - body should fall into the gap
	for (int i = 0; i < 100; ++i) {
		physics.update(deltaTime, nodes, body, gravity);
		if (body.position.x > 12.0f) {
			break;
		}
	}

	// Body should have fallen (Y position decreased)
	// It should NOT have stepped up to the second platform
	EXPECT_LT(body.position.y, 3.0f) << "Body should have fallen into the gap";
	EXPECT_GT(body.position.x, 10.0f) << "Body should have moved forward off the edge";
}

TEST_F(PhysicsTest, testCollisionWithParentGroupTransform) {
	// Create a scene with a group that has a translation, and a model child
	SceneGraph sceneGraph;
	int groupId;
	{
		SceneGraphNode groupNode(SceneGraphNodeType::Group);
		groupNode.setName("group");
		SceneGraphTransform transform;
		transform.setWorldTranslation(math::Vec3f(50.0f, 0.0f, 50.0f));
		groupNode.setTransform(0, transform);
		groupId = sceneGraph.emplace(core::move(groupNode));
	}
	{
		SceneGraphNode modelNode(SceneGraphNodeType::Model);
		modelNode.setName("ground");

		voxel::RawVolume *v = new voxel::RawVolume(voxel::Region(0, 0, 0, 15, 15, 15));
		const voxel::Voxel solidVoxel = voxel::createVoxel(voxel::VoxelType::Generic, 1);

		// Build a ground plane at y=0,1
		for (int x = 0; x <= 15; ++x) {
			for (int z = 0; z <= 15; ++z) {
				v->setVoxel(x, 0, z, solidVoxel);
				v->setVoxel(x, 1, z, solidVoxel);
			}
		}

		modelNode.setVolume(v);
		sceneGraph.emplace(core::move(modelNode), groupId);
	}
	sceneGraph.updateTransforms();

	// The model should be at world position (50, 0, 50) due to the group transform
	// Query with a large AABB around the world position
	CollisionNodes nodes;
	const math::AABB<float> aabb(math::Vec3f(40.0f, -10.0f, 40.0f), math::Vec3f(70.0f, 30.0f, 70.0f));
	sceneGraph.getCollisionNodes(nodes, 0, aabb);

	int validNodes = 0;
	for (const CollisionNode &cn : nodes) {
		if (cn.volume) {
			++validNodes;
		}
	}
	ASSERT_EQ(1, validNodes) << "Model node should be found via group transform";

	// Create a body above the ground at the world-space position of the model
	KinematicBody body;
	body.position = math::Vec3f(58.0f, 10.0f, 58.0f);
	body.velocity = math::Vec3f(0.0f, 0.0f, 0.0f);
	body.extents = math::Vec3f(0.4f, 0.8f, 0.4f);

	Physics physics;
	const float gravity = 9.81f;
	const double deltaTime = 0.016;

	// Simulate falling
	for (int i = 0; i < 120; ++i) {
		physics.update(deltaTime, nodes, body, gravity);
		if (body.isGrounded()) {
			break;
		}
	}

	// Body should have landed on the ground
	EXPECT_TRUE(body.isGrounded()) << "Body should collide with ground plane under group transform";
	EXPECT_TRUE(body.collidedY) << "Body should have Y collision";
	EXPECT_GT(body.position.y, 1.5f) << "Body should be above the ground plane";
	EXPECT_LT(body.position.y, 4.0f) << "Body should be near the ground";
}

TEST_F(PhysicsTest, testCollisionAtEdgeOfThinGroundPlane) {
	// Test collision at the edge of a thin ground plane where containsPoint would fail
	// for both body AABB corners but the body still overlaps the region
	SceneGraph sceneGraph;
	int groupId;
	{
		SceneGraphNode groupNode(SceneGraphNodeType::Group);
		groupNode.setName("group");
		SceneGraphTransform transform;
		transform.setWorldTranslation(math::Vec3f(10.0f, 0.0f, 10.0f));
		groupNode.setTransform(0, transform);
		groupId = sceneGraph.emplace(core::move(groupNode));
	}
	{
		SceneGraphNode modelNode(SceneGraphNodeType::Model);
		modelNode.setName("thin_ground");

		// Thin ground plane: 16 wide, 2 high, 16 deep
		voxel::RawVolume *v = new voxel::RawVolume(voxel::Region(0, 0, 0, 15, 1, 15));
		const voxel::Voxel solidVoxel = voxel::createVoxel(voxel::VoxelType::Generic, 1);
		for (int x = 0; x <= 15; ++x) {
			for (int z = 0; z <= 15; ++z) {
				v->setVoxel(x, 0, z, solidVoxel);
				v->setVoxel(x, 1, z, solidVoxel);
			}
		}

		modelNode.setVolume(v);
		sceneGraph.emplace(core::move(modelNode), groupId);
	}
	sceneGraph.updateTransforms();

	CollisionNodes nodes;
	const math::AABB<float> aabb(math::Vec3f(0.0f, -20.0f, 0.0f), math::Vec3f(30.0f, 20.0f, 30.0f));
	sceneGraph.getCollisionNodes(nodes, 0, aabb);

	int validNodes = 0;
	for (const CollisionNode &cn : nodes) {
		if (cn.volume) {
			++validNodes;
		}
	}
	ASSERT_EQ(1, validNodes);

	// Body near x=0 edge in model space (x=10.2 in world → model x=0.2) and falling from above.
	// When the body reaches the ground surface, in model space:
	//   mins.x = floor(0.2 - 0.4 - eps) = -1 (outside region.minX = 0)
	//   maxs.y = floor(~2.0 + 0.8) = 2 (outside region.maxY = 1)
	// This means containsPoint(mins) fails (x < 0) and containsPoint(maxs) fails (y > 1),
	// but the body AABB still overlaps the region - so the old check would miss the collision.
	KinematicBody body;
	body.position = math::Vec3f(10.2f, 10.0f, 18.0f);
	body.velocity = math::Vec3f(0.0f, 0.0f, 0.0f);
	body.extents = math::Vec3f(0.4f, 0.8f, 0.4f);

	Physics physics;
	const float gravity = 9.81f;
	const double deltaTime = 0.016;

	for (int i = 0; i < 120; ++i) {
		physics.update(deltaTime, nodes, body, gravity);
		if (body.isGrounded()) {
			break;
		}
	}

	EXPECT_TRUE(body.isGrounded()) << "Body should collide with ground even at the edge of a thin floor with transforms";
	EXPECT_TRUE(body.collidedY) << "Body should have Y collision at edge";
}

TEST_F(PhysicsTest, testScaledCollisionSamplesTransformedBodyAABB) {
	// Shrinking the model makes world-space body extents cover more model voxels.
	// Sampling only around the transformed center with raw world extents misses the
	// solid cells under the body edges; the transformed AABB must be used instead.
	SceneGraph sceneGraph;
	SceneGraphNode modelNode(SceneGraphNodeType::Model);
	modelNode.setName("gapped_ground");

	voxel::RawVolume *v = new voxel::RawVolume(voxel::Region(0, 0, 0, 4, 1, 4));
	const voxel::Voxel solidVoxel = voxel::createVoxel(voxel::VoxelType::Generic, 1);
	for (int z = 0; z <= 4; ++z) {
		v->setVoxel(0, 0, z, solidVoxel);
		v->setVoxel(0, 1, z, solidVoxel);
		v->setVoxel(4, 0, z, solidVoxel);
		v->setVoxel(4, 1, z, solidVoxel);
	}

	modelNode.setVolume(v);
	modelNode.setPivot(math::Vec3f(0.0f));
	SceneGraphTransform transform;
	transform.setLocalScale(math::Vec3f(0.25f));
	modelNode.setTransform(0, transform);
	sceneGraph.emplace(core::move(modelNode));
	sceneGraph.updateTransforms();

	CollisionNodes nodes;
	const math::AABB<float> aabb(math::Vec3f(-2.0f, -2.0f, -2.0f), math::Vec3f(4.0f, 4.0f, 4.0f));
	sceneGraph.getCollisionNodes(nodes, 0, aabb);
	ASSERT_EQ(1u, nodes.size());

	KinematicBody body;
	// Model x=2 maps to world x=0.5 with scale 0.25; body spans the gap to the solids at 0 and 4.
	body.position = math::Vec3f(0.5f, 2.0f, 0.5f);
	body.velocity = math::Vec3f(0.0f, 0.0f, 0.0f);
	body.extents = math::Vec3f(0.4f, 0.8f, 0.4f);

	Physics physics;
	const float gravity = 9.81f;
	const double deltaTime = 0.016;
	for (int i = 0; i < 120; ++i) {
		physics.update(deltaTime, nodes, body, gravity);
		if (body.isGrounded()) {
			break;
		}
	}

	EXPECT_TRUE(body.isGrounded()) << "Scaled collision must include body AABB edges in model space";
	EXPECT_TRUE(body.collidedY);
}

} // namespace scenegraph
