/**
 * @file
 */

#include "AbstractFormatTest.h"
#include "voxelformat/tests/TestHelper.h"
#include "voxelformat/private/qubicle/QBCLFormat.h"
#include "voxelformat/FormatThumbnail.h"
#include "image/Image.h"
#include "scenegraph/SceneGraphNode.h"
#include "scenegraph/SceneGraph.h"
#include "io/MemoryArchive.h"
#include "io/BufferedReadWriteStream.h"
#include "io/ZipWriteStream.h"
#include "voxel/RawVolume.h"
#include "voxel/Voxel.h"
#include "math/Vec3f.h"

namespace voxelformat {

class QBCLFormatTest: public AbstractFormatTest {
};

TEST_F(QBCLFormatTest, testPalettePerModel) {
	QBCLFormat format;
	testModelPaletteRoundTrip("model-palettes.qbcl", format, true);
}

TEST_F(QBCLFormatTest, testLoad) {
	scenegraph::SceneGraph graph;
	ASSERT_NO_FATAL_FAILURE(testLoad(graph, "qubicle.qbcl", 30));
	const scenegraph::SceneGraphNode *child = graph.findNodeByName("Lena_25");
	ASSERT_NE(nullptr, child);
	const scenegraph::SceneGraphNode *parent = graph.parentNode(*child);
	ASSERT_NE(nullptr, parent);
	EXPECT_TRUE(parent->isModelNode());
	EXPECT_EQ("Compound", parent->name());
	// Compound grid origin + child grid offset + child pivot.
	EXPECT_VEC_NEAR(math::Vec3f(95.0f, 3.0f, -60.5f), child->transform(0).worldTranslation(), 0.0001f);
}

TEST_F(QBCLFormatTest, testSaveSmallVoxel) {
	QBCLFormat f;
	const voxel::ValidateFlags flags = voxel::ValidateFlags::All & ~(voxel::ValidateFlags::Palette | voxel::ValidateFlags::SceneGraphModelsParent);
	testSaveLoadVoxel("qubicle-smallvolumesavetest.qbcl", &f, 0, 1, flags);
}

TEST_F(QBCLFormatTest, testLoadRGB) {
	testRGB("rgb.qbcl");
}

TEST_F(QBCLFormatTest, testLoadRGBSmall) {
	testRGBSmall("rgb_small.qbcl");
}

TEST_F(QBCLFormatTest, testLoadRGBSmallSaveLoad) {
	testRGBSmallSaveLoad("rgb_small.qbcl");
}

TEST_F(QBCLFormatTest, testLoadScreenshot) {
	testLoadScreenshot("chr_knight.qbcl", 100, 100, color::RGBA(147, 53, 53), 59, 1);
}

TEST_F(QBCLFormatTest, testSaveThumbnailSize) {
	testSaveCtx.thumbnailCreator = [](const scenegraph::SceneGraph &, const ThumbnailContext &ctx) {
		EXPECT_EQ(math::Vec2i(100), ctx.outputSize);
		static const uint8_t rgba[100 * 100 * 4] = {};
		image::ImagePtr thumbnail = image::createEmptyImage("qbcl thumbnail");
		EXPECT_TRUE(thumbnail->loadRGBA(rgba, 100, 100));
		return thumbnail;
	};
	const io::ArchivePtr archive = helper_filesystemarchive();
	QBCLFormat format;
	scenegraph::SceneGraph graph;
	ASSERT_TRUE(format.load("rgb_small.qbcl", archive, graph, testLoadCtx));
	const io::MemoryArchivePtr output = io::openMemoryArchive();
	ASSERT_TRUE(format.save(graph, "thumbnail.qbcl", output, testSaveCtx));
	const image::ImagePtr thumbnail = format.loadScreenshot("thumbnail.qbcl", output, testLoadCtx);
	ASSERT_TRUE(thumbnail);
	EXPECT_EQ(100, thumbnail->width());
	EXPECT_EQ(100, thumbnail->height());
}

TEST_F(QBCLFormatTest, testLoadCrabby) {
	scenegraph::SceneGraph qbclsceneGraph;
	testLoad(qbclsceneGraph, "crabby.qbcl", 2);
	scenegraph::SceneGraph voxsceneGraph;
	testLoad(voxsceneGraph, "crabby.vox", 2);
	// QBCL preserves the author's pivot; the VOX export bakes it into placement.
	const voxel::ValidateFlags flags =
		(voxel::ValidateFlags::All & ~(voxel::ValidateFlags::Palette | voxel::ValidateFlags::SceneGraphModelsParent |
									 voxel::ValidateFlags::Transform)) |
		voxel::ValidateFlags::OccupiedExact;
	voxel::sceneGraphComparator(qbclsceneGraph, voxsceneGraph, flags);
}

TEST_F(QBCLFormatTest, testPivotAndOpaqueModelDataRoundTrip) {
	scenegraph::SceneGraph graph;
	scenegraph::SceneGraphNode &root = graph.node(graph.root().id());
	root.setName("root metadata");
	root.setProperty("qbcl_model_data", "AAECAwQFBgcICQoLDA0ODxAREhMUFRYXGBkaGxwdHh8gISIj");
	root.setProperty("qbcl_design_visible", false);
	scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
	node.setName("pivoted");
	node.setProperty("qbcl_design_visible", false);
	node.setPivot(math::Vec3f(0.25f, 0.5f, 0.75f));
	voxel::RawVolume *volume = new voxel::RawVolume(voxel::Region(0, 1));
	volume->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 0));
	node.setVolume(volume);
	palette::Palette palette;
	palette.setColor(0, color::RGBA(255, 0, 0, 255));
	palette.setSize(1);
	node.setPalette(palette);
	scenegraph::SceneGraphTransform transform;
	transform.setLocalTranslation(math::Vec3f(3.5f, 5.0f, 6.5f));
	node.setTransform(0, transform);
	ASSERT_NE(InvalidNodeId, graph.emplace(core::move(node)));
	graph.updateTransforms();
	io::MemoryArchivePtr archive = io::openMemoryArchive();
	QBCLFormat format;
	ASSERT_TRUE(format.save(graph, "pivot.qbcl", archive, testSaveCtx));
	scenegraph::SceneGraph loaded;
	ASSERT_TRUE(format.load("pivot.qbcl", archive, loaded, testLoadCtx));
	loaded.updateTransforms();
	ASSERT_NE(nullptr, loaded.firstModelNode());
	EXPECT_EQ(root.property("qbcl_model_data"), loaded.root().property("qbcl_model_data"));
	EXPECT_EQ("false", loaded.root().property("qbcl_design_visible"));
	EXPECT_EQ("false", loaded.firstModelNode()->property("qbcl_design_visible"));
	EXPECT_TRUE(loaded.firstModelNode()->visible());
	EXPECT_EQ(root.name(), loaded.root().name());
	EXPECT_VEC_NEAR(graph.firstModelNode()->pivot(), loaded.firstModelNode()->pivot(), 0.0001f);
	EXPECT_VEC_NEAR(graph.firstModelNode()->transform(0).localTranslation(), loaded.firstModelNode()->transform(0).localTranslation(), 0.0001f);
}

TEST_F(QBCLFormatTest, testShiftedCompoundPivots) {
	scenegraph::SceneGraph graph;
	const auto addModel = [&](const char *name, const math::Vec3i &mins, const math::Vec3f &pivot,
							  const math::Vec3f &translation, int parent) {
		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		node.setName(name);
		node.setPivot(pivot);
		node.createVolume(voxel::Region(mins, mins + math::Vec3i(1)));
		node.volume()->setVoxel(mins, voxel::createVoxel(voxel::VoxelType::Generic, 0));
		node.transform(0).setLocalTranslation(translation);
		return graph.emplace(core::move(node), parent);
	};
	const int compoundId = addModel("compound", {2, -3, 5}, {0.25f, 0.5f, 0.75f}, {4.5f, 5.0f, 6.5f}, 0);
	ASSERT_NE(InvalidNodeId, compoundId);
	scenegraph::SceneGraphNode group(scenegraph::SceneGraphNodeType::Group);
	group.transform(0).setLocalTranslation(math::Vec3f(2.0f, -1.0f, 3.0f));
	const int groupId = graph.emplace(core::move(group), compoundId);
	ASSERT_NE(InvalidNodeId, groupId);
	ASSERT_NE(InvalidNodeId, addModel("child", {-2, 1, -1}, math::Vec3f(0.5f), {-1.5f, 2.0f, -0.5f}, groupId));
	graph.updateTransforms();

	const io::MemoryArchivePtr archive = io::openMemoryArchive();
	QBCLFormat format;
	ASSERT_TRUE(format.save(graph, "compound-pivots.qbcl", archive, testSaveCtx));
	scenegraph::SceneGraph loaded;
	ASSERT_TRUE(format.load("compound-pivots.qbcl", archive, loaded, testLoadCtx));
	const scenegraph::SceneGraphNode *compound = loaded.findNodeByName("compound");
	const scenegraph::SceneGraphNode *child = loaded.findNodeByName("child");
	ASSERT_NE(nullptr, compound);
	ASSERT_NE(nullptr, child);
	EXPECT_EQ(compound, loaded.parentNode(*child));
	EXPECT_VEC_NEAR(math::Vec3f(4.5f, 5.0f, 6.5f), compound->transform(0).worldTranslation(), 0.0001f);
	EXPECT_VEC_NEAR(math::Vec3f(5.0f, 6.0f, 9.0f), child->transform(0).worldTranslation(), 0.0001f);
	voxel::occupiedWorldComparator(graph, loaded, false);
}

TEST_F(QBCLFormatTest, testRejectsMalformedVoxelRuns) {
	// Each case describes a single column of height two.
	const uint8_t columns[][14] = {
		{2, 0, 2, 0, 0, 2, 255, 0, 0, 255}, // valid run
		{2, 0, 0, 0, 0, 2, 255, 0, 0, 255}, // zero run
		{2, 0, 3, 0, 0, 2, 255, 0, 0, 255}, // run exceeds height
		{1, 0, 2, 0, 0, 2}, // missing run color
		{1, 0, 255, 0, 0, 255}, // incomplete column
		{2, 0, 2, 0, 0, 2, 255, 0, 0, 255, 0, 0}, // extra column
	};
	const int lengths[] = {10, 10, 10, 6, 6, 12};
	for (int test = 0; test < 6; ++test) {
		SCOPED_TRACE(test);
		io::BufferedReadWriteStream compressed;
		{
			io::ZipWriteStream zip(compressed);
			ASSERT_NE(-1, zip.write(columns[test], lengths[test]));
		}
		io::BufferedReadWriteStream file;
		file.write("QBCL", 4);
		file.writeUInt32(131331);
		file.writeUInt32(2);
		file.writeUInt32(0);
		file.writeUInt32(0);
		for (int i = 0; i < 7; ++i) {
			file.writeUInt32(0); // empty metadata strings
		}
		file.writeUInt64(0);
		file.writeUInt64(0);
		for (int type = 1; type >= 0; --type) {
			file.writeUInt32(type);
			file.writeUInt32(1);
			file.writeUInt32(0); // empty name
			file.writeBool(true);
			file.writeBool(true);
			file.writeBool(false);
			if (type == 1) {
				for (int i = 0; i < 9; ++i) {
					file.writeUInt32(i < 3 ? 1 : 0);
				}
				file.writeUInt32(1); // child count
			}
		}
		file.writeUInt32(1);
		file.writeUInt32(2);
		file.writeUInt32(1);
		for (int i = 0; i < 6; ++i) {
			file.writeUInt32(0); // translation and pivot
		}
		file.writeUInt32(compressed.size());
		file.write(compressed.getBuffer(), compressed.size());
		io::MemoryArchivePtr archive = io::openMemoryArchive();
		ASSERT_TRUE(archive->add("runs.qbcl", file.getBuffer(), file.size()));
		QBCLFormat format;
		scenegraph::SceneGraph graph;
		EXPECT_EQ(test == 0, format.load("runs.qbcl", archive, graph, testLoadCtx));
	}
}

}
