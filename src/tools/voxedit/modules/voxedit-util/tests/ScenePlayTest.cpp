/**
 * @file
 */

#include "app/tests/AbstractTest.h"
#include "io/FilesystemArchive.h"
#include "scenegraph/ScenePlay.h"
#include "voxel/RawVolume.h"
#include "voxelformat/FormatConfig.h"
#include "voxelformat/VolumeFormat.h"
#include "voxelutil/VolumeVisitor.h"

namespace voxedit {

using ScenePlayTest = app::AbstractTest;

TEST_F(ScenePlayTest, testCutterWithBatchedFixedSteps) {
	voxelformat::FormatConfig::init();
	const auto archive = io::openFilesystemArchive(_testApp->filesystem());
	io::FileDescription file;
	file.set("scene-play.vengi");
	scenegraph::SceneGraph source;
	ASSERT_TRUE(voxelformat::loadFormat(file, archive, source, {}));
	EXPECT_FALSE(source.scriptEnabled());
	const auto *cutter = source.findNodeByName("Cutter");
	const auto *wall = source.findNodeByName("Wall");
	ASSERT_NE(nullptr, cutter);
	ASSERT_NE(nullptr, wall);

	scenegraph::ScenePlay single, batched;
	ASSERT_TRUE(single.start(source, 0));
	ASSERT_TRUE(batched.start(source, 0));
	const auto *wallSingle = single.scene()->node(wall->id()).volume();
	const auto *wallBatched = batched.scene()->node(wall->id()).volume();
	const auto position = [cutter](const scenegraph::ScenePlay &play) {
		return play.scene()->node(cutter->id()).transform().localTranslation();
	};
	const auto run = [&](int steps, const scenegraph::SceneInput &input) {
		for (int i = 0; i < steps; ++i) {
			single.update(scenegraph::ScenePlay::Step, input, 100);
		}
		for (int i = 0; i < steps; i += 4) {
			batched.update(4 * scenegraph::ScenePlay::Step, input, 100);
		}
		ASSERT_TRUE(single.scene()->scriptError().empty()) << single.scene()->scriptError().c_str();
		ASSERT_TRUE(batched.scene()->scriptError().empty()) << batched.scene()->scriptError().c_str();
		EXPECT_EQ(position(single), position(batched));
	};

	const math::Vec3i cutSample(12, 4, 10);
	const math::Vec3i intactSample(20, 4, 10);
	const math::Vec3f authored = cutter->transform().localTranslation();
	run(8, {"unknown"});
	EXPECT_EQ(authored, position(single));
	run(48, {"move_right"});
	const math::Vec3f cutPosition = position(single);
	EXPECT_GT(cutPosition.x, 11.5f);
	EXPECT_FALSE(voxel::isAir(wallSingle->voxel(cutSample).getMaterial()));
	run(4, {"cut"});
	EXPECT_EQ(cutPosition, position(single));
	EXPECT_TRUE(voxel::isAir(wallSingle->voxel(cutSample).getMaterial()));
	run(24, {"move_left"});
	const math::Vec3f leftPosition = position(single);
	EXPECT_LT(leftPosition.x, cutPosition.x);
	run(12, {});
	EXPECT_EQ(leftPosition, position(single));
	EXPECT_FALSE(voxel::isAir(wallSingle->voxel(intactSample).getMaterial()));
	voxelutil::visitVolume(*wallSingle, [&](int x, int y, int z, const voxel::Voxel &v) {
		EXPECT_EQ(v, wallBatched->voxel(x, y, z));
	}, voxelutil::VisitAll());
	EXPECT_FALSE(voxel::isAir(wall->volume()->voxel(cutSample).getMaterial()));
	EXPECT_EQ(authored, cutter->transform().localTranslation());
}

TEST_F(ScenePlayTest, testSwitchSceneOnlyRespondsToItsAction) {
	voxelformat::FormatConfig::init();
	const auto archive = io::openFilesystemArchive(_testApp->filesystem());
	io::FileDescription file;
	file.set("scene-play-switch.vengi");
	scenegraph::SceneGraph source;
	ASSERT_TRUE(voxelformat::loadFormat(file, archive, source, {}));
	const auto actions = scenegraph::parseScenePlayActions(source.root().property(scenegraph::ScenePlayActionsProperty));
	ASSERT_EQ(1u, actions.size());
	EXPECT_EQ("interact", actions[0].name);
	EXPECT_EQ("space", actions[0].defaultKey);
	const auto *door = source.findNodeByName("Door");
	ASSERT_NE(nullptr, door);
	const math::Vec3f closed = door->transform().localTranslation();
	scenegraph::ScenePlay play;
	ASSERT_TRUE(play.start(source, 0));
	const auto position = [&]() { return play.scene()->node(door->id()).transform().localTranslation(); };
	const double step = scenegraph::ScenePlay::Step;
	play.update(step, {"cut"}, 100);
	EXPECT_EQ(closed, position());
	play.update(4 * step, {"interact"}, 100);
	ASSERT_TRUE(play.scene()->scriptError().empty()) << play.scene()->scriptError().c_str();
	EXPECT_GT(position().y, closed.y);
	play.update(step, {}, 100);
	play.update(step, {"interact"}, 100);
	EXPECT_EQ(closed, position());
	EXPECT_EQ(closed, door->transform().localTranslation());
}

} // namespace voxedit
