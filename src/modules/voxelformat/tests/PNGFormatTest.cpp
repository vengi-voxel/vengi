/**
 * @file
 */

#include "voxelformat/private/image/PNGFormat.h"
#include "AbstractFormatTest.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNode.h"
#include "util/VarUtil.h"
#include "math/Vec3i.h"
#include "palette/Palette.h"
#include "voxel/RawVolume.h"
#include "voxel/Voxel.h"
#include "voxelutil/VolumeVisitor.h"

namespace voxelformat {

class PNGFormatTest : public AbstractFormatTest {};

TEST_F(PNGFormatTest, testLoadPlane) {
	scenegraph::SceneGraph sceneGraph;
	testLoad(sceneGraph, "fuel_can.png", 1);
	scenegraph::SceneGraphNode *node = sceneGraph.firstModelNode();
	ASSERT_TRUE(node != nullptr);
	const voxel::Region &region = node->region();
	EXPECT_EQ(region.getDimensionsInVoxels(), math::Vec3i(128, 128, 1));
}

TEST_F(PNGFormatTest, testLoadVolume) {
	util::ScopedVarChange scoped(cfg::VoxformatImageImportType, PNGFormat::ImageType::Volume);
	scenegraph::SceneGraph sceneGraph;
	testLoad(sceneGraph, "test-heightmap.png", 1);
	scenegraph::SceneGraphNode *node = sceneGraph.firstModelNode();
	ASSERT_TRUE(node != nullptr);
	const voxel::Region &region = node->region();
	EXPECT_EQ(region.getDimensionsInVoxels(), math::Vec3i(8, 8, 3));
}

TEST_F(PNGFormatTest, testSaveLoadSlices) {
	palette::Palette pal;
	ASSERT_TRUE(pal.nippon());
	const voxel::Voxel bottom = voxel::createVoxel(pal, 37);
	const voxel::Voxel top = voxel::createVoxel(pal, 149);

	voxel::RawVolume *volume = new voxel::RawVolume(voxel::Region(0, 0, 0, 1, 2, 1));
	volume->setVoxel(0, 0, 0, bottom);
	volume->setVoxel(1, 0, 0, bottom);
	volume->setVoxel(0, 2, 0, top);
	volume->setVoxel(1, 0, 1, bottom);

	scenegraph::SceneGraph sceneGraph;
	scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
	node.setVolume(volume);
	node.setPalette(pal);
	const core::String uuid = node.uuid().str();
	ASSERT_NE(InvalidNodeId, sceneGraph.emplace(core::move(node)));
	ASSERT_TRUE(helper_saveSceneGraph(sceneGraph, "png-slices.png"));

	scenegraph::SceneGraph loaded;
	testLoad(loaded, core::String::format("png-slices-%s-0.png", uuid.c_str()), 1);
	const scenegraph::SceneGraphNode *loadedNode = loaded.firstModelNode();
	ASSERT_TRUE(loadedNode != nullptr);
	const voxel::RawVolume *v = loadedNode->volume();
	ASSERT_EQ(v->region(), volume->region());
	EXPECT_EQ(4, voxelutil::countVoxels(*v));
	EXPECT_EQ(pal.color(37), loadedNode->palette().color(v->voxel(0, 0, 0).getColor()));
	EXPECT_EQ(pal.color(37), loadedNode->palette().color(v->voxel(1, 0, 0).getColor()));
	EXPECT_EQ(pal.color(149), loadedNode->palette().color(v->voxel(0, 2, 0).getColor()));
	EXPECT_EQ(pal.color(37), loadedNode->palette().color(v->voxel(1, 0, 1).getColor()));
	EXPECT_TRUE(voxel::isAir(v->voxel(1, 2, 0).getMaterial()));
}

TEST_F(PNGFormatTest, testSaveLoadSlicesNegativeLayers) {
	palette::Palette pal;
	ASSERT_TRUE(pal.nippon());
	const voxel::Voxel voxel = voxel::createVoxel(pal, 37);

	voxel::RawVolume *volume = new voxel::RawVolume(voxel::Region(0, 0, -2, 2, 0, 1));
	volume->setVoxel(0, 0, -2, voxel);
	volume->setVoxel(1, 0, -1, voxel);
	volume->setVoxel(2, 0, 0, voxel);
	volume->setVoxel(0, 0, 1, voxel);
	volume->setVoxel(2, 0, 1, voxel);

	scenegraph::SceneGraph sceneGraph;
	scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
	node.setVolume(volume);
	node.setPalette(pal);
	const core::String uuid = node.uuid().str();
	ASSERT_NE(InvalidNodeId, sceneGraph.emplace(core::move(node)));
	ASSERT_TRUE(helper_saveSceneGraph(sceneGraph, "png-slices-negative.png"));

	// it must not matter which of the slices is opened
	for (int layer = -2; layer <= 1; ++layer) {
		scenegraph::SceneGraph loaded;
		testLoad(loaded, core::String::format("png-slices-negative-%s-%i.png", uuid.c_str(), layer), 1);
		const scenegraph::SceneGraphNode *loadedNode = loaded.firstModelNode();
		ASSERT_TRUE(loadedNode != nullptr);
		const voxel::RawVolume *v = loadedNode->volume();
		ASSERT_EQ(v->region(), volume->region());
		EXPECT_EQ(5, voxelutil::countVoxels(*v));
		EXPECT_TRUE(voxel::isBlocked(v->voxel(0, 0, -2).getMaterial()));
		EXPECT_TRUE(voxel::isBlocked(v->voxel(1, 0, -1).getMaterial()));
		EXPECT_TRUE(voxel::isBlocked(v->voxel(2, 0, 0).getMaterial()));
		EXPECT_TRUE(voxel::isBlocked(v->voxel(0, 0, 1).getMaterial()));
		EXPECT_TRUE(voxel::isBlocked(v->voxel(2, 0, 1).getMaterial()));
	}
}

TEST_F(PNGFormatTest, testLoadHeightmap) {
	util::ScopedVarChange scoped(cfg::VoxformatImageImportType, PNGFormat::ImageType::Heightmap);
	scenegraph::SceneGraph sceneGraph;
	testLoad(sceneGraph, "test-heightmap.png", 1);
	scenegraph::SceneGraphNode *node = sceneGraph.firstModelNode();
	ASSERT_TRUE(node != nullptr);
	const voxel::Region &region = node->region();
	EXPECT_EQ(region.getDimensionsInVoxels(), math::Vec3i(8, 255, 8));
}

} // namespace voxelformat
