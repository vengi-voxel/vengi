/**
 * @file
 */

#include "color/RGBA.h"
#include "image/Image.h"
#include "io/Filesystem.h"
#include "palette/Palette.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNode.h"
#include "video/tests/AbstractGLTest.h"
#include "voxel/RawVolume.h"
#include "voxel/Region.h"
#include "voxel/Voxel.h"
#include "voxelrender/ImageGenerator.h"

namespace voxelrender {

class BuildVideoTest : public video::AbstractGLTest {};

TEST_F(BuildVideoTest, testVolumeBuildVideoGif) {
	if (IsSkipped()) {
		return;
	}
	scenegraph::SceneGraph sceneGraph;
	voxel::RawVolume *volume = new voxel::RawVolume(voxel::Region(0, 0, 0, 3, 3, 3));
	for (int y = 0; y < 4; ++y) {
		for (int x = 0; x < 4; ++x) {
			volume->setVoxel(x, y, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
		}
	}
	scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
	node.setVolume(volume);
	palette::Palette palette;
	palette.nippon();
	node.setPalette(palette);
	ASSERT_GT(sceneGraph.emplace(core::move(node)), 0);

	BuildVideoSettings settings;
	settings.size = math::Vec2i(64, 64);
	settings.seconds = 1.0f;
	settings.bounce = 0.5f;
	const char *filename = "buildvideo-test.gif";
	ASSERT_TRUE(volumeBuildVideo(sceneGraph, filename, settings));
	EXPECT_TRUE(io::filesystem()->exists(filename));
}

} // namespace voxelrender
