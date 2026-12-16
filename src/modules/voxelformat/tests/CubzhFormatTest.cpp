/**
 * @file
 */

#include "voxelformat/private/cubzh/CubzhFormat.h"
#include "AbstractFormatTest.h"
#include "io/MemoryArchive.h"
#include "math/Mat4Ops.h"
#include "palette/Palette.h"
#include "scenegraph/SceneGraph.h"
#include "voxel/RawVolume.h"
#include "voxelformat/VolumeFormat.h"
#include "voxelformat/private/cubzh/PCubesFormat.h"

namespace voxelformat {

class CubzhFormatTest : public AbstractFormatTest {};

TEST_F(CubzhFormatTest, testLoadPCUBES) {
	testLoad("particubes.pcubes");
}

TEST_F(CubzhFormatTest, testSaveSmallVoxelPCubes) {
	PCubesFormat f;
	testSaveLoadVoxel("pcubes-smallvolumesavetest.pcubes", &f, 0, 1);
}

// not included - copy the file manually to execute the test
TEST_F(CubzhFormatTest, testLoad3ZH) {
	testLoad("cubzh.3zh");
}

TEST_F(CubzhFormatTest, testLoadPalette) {
	PCubesFormat f;
	palette::Palette pal;
	EXPECT_EQ(96, helper_loadPalette("particubes.pcubes", helper_filesystemarchive(), f, pal));
}

TEST_F(CubzhFormatTest, testSaveSmallVoxel3ZH) {
	CubzhFormat f;
	testSaveLoadVoxel("cubzh-smallvolumesavetest.3zh", &f, 0, 1);
}

TEST_F(CubzhFormatTest, testNoAnimationSidecar) {
	scenegraph::SceneGraph graph;
	scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
	node.createVolume(voxel::Region(0, 0));
	node.volume()->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	ASSERT_NE(InvalidNodeId, graph.emplace(core::move(node)));
	graph.firstModelNode()->addKeyFrame(10);
	ASSERT_TRUE(graph.hasAnimations());
	auto archive = io::openMemoryArchive();
	CubzhFormat format;
	ASSERT_TRUE(format.save(graph, "static.3zh", archive, testSaveCtx));
	EXPECT_FALSE(archive->exists("static.3zh.json"));
	const char json[] = R"({"animations":{"extra":{}}})";
	ASSERT_TRUE(archive->add("static.3zh.json", (const uint8_t *)json, sizeof(json) - 1));
	scenegraph::SceneGraph result;
	ASSERT_TRUE(format.load("static.3zh", archive, result, testLoadCtx));
	EXPECT_EQ(1u, result.animations().size());
}

TEST_F(CubzhFormatTest, testV5BlocksBeforeSize) {
	// X varies fastest in v5. Default color indices follow the RGBA entries.
	// clang-format off
	const uint8_t bytes[] = {
		'C','U','B','Z','H','!',5,0,0,0,0,64,0,0,0,64,0,0,0,
		2,15,0,0,0,1,1,2,2,0, 1,2,3,255,4,5,6,255,0,1,
		5,39,0,0,0,
		7,4,0,0,0, 0,1,255,0,
		6,6,0,0,0,2,0,1,0,2,0,
		8,14,0,0,0,1,'p',0,0,0,0,0,0,0,0,0,0,0,0,
	};
	// clang-format on
	auto archive = io::openMemoryArchive();
	ASSERT_TRUE(archive->add("v5.3zh", bytes, sizeof(bytes)));
	CubzhFormat format;
	palette::Palette palette;
	ASSERT_EQ(2u, format.loadPalette("v5.3zh", archive, palette, testLoadCtx));
	EXPECT_EQ(color::RGBA(4, 5, 6, 255), palette.color(1));
	scenegraph::SceneGraph graph;
	ASSERT_TRUE(format.load("v5.3zh", archive, graph, testLoadCtx));
	const auto *model = graph.firstModelNode();
	ASSERT_NE(nullptr, model);
	EXPECT_EQ(1, model->volume()->voxel(0, 0, 0).getColor());
	EXPECT_TRUE(voxel::isAir(model->volume()->voxel(1, 0, 1).getMaterial()));
	const auto *point = graph.findNodeByName("p");
	ASSERT_NE(nullptr, point);
	EXPECT_EQ(model->id(), graph.parentId(*point));
}

TEST_F(CubzhFormatTest, testStaticCollisionBox) {
	// Box before size, with a fractional minimum and an upper face outside the model.
	// clang-format off
	const uint8_t bytes[] = {
		'C','U','B','Z','H','!',6,0,0,0,0,57,0,0,0,
		3,47,0,0,0,0,47,0,0,0,
		23,24,0,0,0,
		0,0,0,63, 0,0,128,191, 0,0,0,0,
		0,0,64,64, 0,0,128,63, 0,0,128,63,
		4,6,0,0,0,2,0,1,0,1,0,
		5,2,0,0,0,1,1
	};
	// clang-format on
	auto archive = io::openMemoryArchive();
	ASSERT_TRUE(archive->add("original.3zh", bytes, sizeof(bytes)));
	CubzhFormat format;
	scenegraph::SceneGraph graph;
	ASSERT_TRUE(format.load("original.3zh", archive, graph, testLoadCtx));
	ASSERT_TRUE(format.save(graph, "saved.3zh", archive, testSaveCtx));
	scenegraph::SceneGraph saved;
	ASSERT_TRUE(format.load("saved.3zh", archive, saved, testLoadCtx));
	for (const auto *model : {graph.firstModelNode(), saved.firstModelNode()}) {
		ASSERT_NE(nullptr, model);
		EXPECT_EQ(scenegraph::PhysicsBodyType::Static, model->physicsBodyType());
		math::AABB<float> bounds;
		ASSERT_TRUE(model->physicsColliderBounds(bounds));
		EXPECT_EQ(math::Vec3f(-1, -1, 0), bounds.mins());
		EXPECT_EQ(math::Vec3f(1.5f, 1, 1), bounds.maxs());
	}
	graph.firstModelNode()->setPhysicsBodyType(scenegraph::PhysicsBodyType::Trigger);
	ASSERT_TRUE(format.save(graph, "trigger.3zh", archive, testSaveCtx));
	scenegraph::SceneGraph trigger;
	ASSERT_TRUE(format.load("trigger.3zh", archive, trigger, testLoadCtx));
	ASSERT_NE(nullptr, trigger.firstModelNode());
	EXPECT_EQ(scenegraph::PhysicsBodyType::None, trigger.firstModelNode()->physicsBodyType());
}

TEST_F(CubzhFormatTest, testDefaultPalettes) {
	// clang-format off
	uint8_t bytes[] = {
		'C','U','B','Z','H','!',6,0,0,0,0,38,0,0,0,
		15,1,0,0,0,0,1,0,0,0,2,
		3,17,0,0,0,0,17,0,0,0,
		5,1,0,0,0,1,4,6,0,0,0,1,0,1,0,1,0,
		42 // Outside the declared payload.
	};
	// clang-format on
	CubzhFormat format;
	for (int id = 1; id <= 2; ++id) {
		bytes[25] = id;
		auto archive = io::openMemoryArchive();
		ASSERT_TRUE(archive->add("legacy.3zh", bytes, sizeof(bytes)));
		scenegraph::SceneGraph graph;
		ASSERT_TRUE(format.load("legacy.3zh", archive, graph, testLoadCtx));
		ASSERT_EQ(1u, graph.size());
		EXPECT_EQ(id == 1 ? color::RGBA(30, 44, 81, 255) : color::RGBA(61, 0, 85, 191), graph.firstPalette().color(1));
	}
}

TEST_F(CubzhFormatTest, testShapePaletteAndPointRotation) {
	// Blip angles (0.4, 0.7, 0.2) with the rotation preceding the point position.
	// clang-format off
	const uint8_t bytes[] = {
		'C','U','B','Z','H','!',6,0,0,0,0,76,0,0,0,
		3,66,0,0,0,0,66,0,0,0,
		4,6,0,0,0,1,0,1,0,1,0,
		5,1,0,0,0,0,
		22,6,0,0,0,1,10,20,30,255,1,
		8,14,0,0,0,1,'p',0xcd,0xcc,0xcc,0x3e,0x33,0x33,0x33,0x3f,0xcd,0xcc,0x4c,0x3e,
		6,14,0,0,0,1,'p',0,0,0,0,0,0,0,0,0,0,0,0,
	};
	// clang-format on
	auto archive = io::openMemoryArchive();
	ASSERT_TRUE(archive->add("shape.3zh", bytes, sizeof(bytes)));
	CubzhFormat format;
	palette::Palette palette;
	ASSERT_EQ(1u, format.loadPalette("shape.3zh", archive, palette, testLoadCtx));
	EXPECT_EQ(color::RGBA(10, 20, 30, 255), palette.color(0));
	EXPECT_TRUE(palette.hasEmit(0));
	scenegraph::SceneGraph graph;
	ASSERT_TRUE(format.load("shape.3zh", archive, graph, testLoadCtx));
	ASSERT_EQ(1u, graph.size(scenegraph::SceneGraphNodeType::Point));
	const auto *point = graph.findNodeByName("p");
	ASSERT_NE(nullptr, point);
	const auto &transform = point->transform(0);
	EXPECT_EQ(math::Vec3f(0.5f, -0.5f, -0.5f), transform.localTranslation());
	const auto forward = transform.localOrientation() * math::Vec3f(0, 0, 1);
	EXPECT_NEAR(-0.593364f, forward.x, 0.00001f);
	EXPECT_NEAR(-0.389418f, forward.y, 0.00001f);
	EXPECT_NEAR(0.704466f, forward.z, 0.00001f);
}

TEST_F(CubzhFormatTest, testUnusedRotationSpace) {
	// clang-format off
	uint8_t bytes[] = {
		'C','U','B','Z','H','!',6,0,0,0,0,65,0,0,0,
		3,55,0,0,0,0,55,0,0,0,
		4,6,0,0,0,1,0,1,0,1,0,
		5,1,0,0,0,0,
		6,14,0,0,0,1,'p',0,0,0,0,0,0,0,0,0,0,0,0,
		112,255,255,255,255,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
	};
	// clang-format on
	auto archive = io::openMemoryArchive();
	ASSERT_TRUE(archive->add("padding.3zh", bytes, sizeof(bytes)));
	CubzhFormat format;
	scenegraph::SceneGraph graph;
	ASSERT_TRUE(format.load("padding.3zh", archive, graph, testLoadCtx));
	EXPECT_EQ(1u, graph.size(scenegraph::SceneGraphNodeType::Point));
	// A real rotation chunk must still fit within the shape.
	bytes[sizeof(bytes) - 19] = 8;
	ASSERT_TRUE(archive->add("broken.3zh", bytes, sizeof(bytes)));
	scenegraph::SceneGraph broken;
	EXPECT_FALSE(format.load("broken.3zh", archive, broken, testLoadCtx));
}

TEST_F(CubzhFormatTest, testGroupPointsAndFullPalette) {
	scenegraph::SceneGraph graph;
	scenegraph::SceneGraphNode group(scenegraph::SceneGraphNodeType::Group);
	group.setName("group");
	int parent = graph.emplace(core::move(group));
	palette::Palette palette;
	palette.setSize(256);
	palette.setColor(254, color::RGBA(10, 20, 30, 255));
	palette.setColor(255, color::RGBA(11, 22, 33, 255));
	palette.setEmit(254, 1.0f);
	for (int i = 0; i < 2; ++i) {
		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		node.setName(i ? "second" : "first");
		node.setPalette(palette);
		node.createVolume(voxel::Region(0, 0));
		node.volume()->setVoxel(0, 0, 0, voxel::createVoxel(palette, 254));
		node.transform(0).setLocalOrientation(math::Quatf(math::eulerAngleYXZ(-0.7f, 0.4f, -0.2f)));
		parent = graph.emplace(core::move(node), parent);
		scenegraph::SceneGraphNode point(scenegraph::SceneGraphNodeType::Point);
		point.setName("anchor");
		point.transform(0).setLocalTranslation(math::Vec3f(i + 1, 2, 3));
		point.transform(0).setLocalOrientation(math::Quatf(math::eulerAngleYXZ(-0.7f, 0.4f, -0.2f)));
		ASSERT_NE(InvalidNodeId, graph.emplace(core::move(point), parent));
	}
	graph.updateTransforms();
	auto archive = io::openMemoryArchive();
	CubzhFormat format;
	ASSERT_TRUE(format.save(graph, "group.3zh", archive, testSaveCtx));
	scenegraph::SceneGraph result;
	ASSERT_TRUE(format.load("group.3zh", archive, result, testLoadCtx));
	ASSERT_EQ(1u, result.size(scenegraph::SceneGraphNodeType::Group));
	ASSERT_EQ(2u, result.size(scenegraph::SceneGraphNodeType::Point));
	const auto *prev = result.findNodeByName("group");
	ASSERT_NE(nullptr, prev);
	for (int i = 0; i < 2; ++i) {
		const auto *model = result.findNodeByName(i ? "second" : "first");
		ASSERT_NE(nullptr, model);
		EXPECT_EQ(prev->id(), result.parentId(*model));
		EXPECT_EQ(255, model->palette().colorCount());
		EXPECT_EQ(palette.color(254), model->palette().color(254));
		EXPECT_TRUE(model->palette().hasEmit(254));
		EXPECT_FALSE(model->palette().hasEmit(0));
		ASSERT_FALSE(model->children().empty());
		const auto *point = result.findNodeByUUID(model->children().front());
		ASSERT_NE(nullptr, point);
		EXPECT_EQ("anchor", point->name());
		EXPECT_EQ(math::Vec3f(i + 1, 2, 3), point->transform(0).localTranslation());
		const auto forward = point->transform(0).localOrientation() * math::Vec3f(0, 0, 1);
		const auto direction = model->transform(0).localOrientation() * math::Vec3f(0, 0, 1);
		EXPECT_NEAR(-0.593364f, direction.x, 0.00001f);
		EXPECT_NEAR(-0.593364f, forward.x, 0.00001f);
		EXPECT_NEAR(-0.389418f, forward.y, 0.00001f);
		EXPECT_NEAR(0.704466f, forward.z, 0.00001f);
		prev = model;
	}
}
} // namespace voxelformat
