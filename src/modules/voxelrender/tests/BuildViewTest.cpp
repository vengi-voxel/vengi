/**
 * @file
 */

#include "app/tests/AbstractTest.h"
#include "core/SharedProgress.h"
#include "math/Scalar.h"
#include "voxelrender/BuildView.h"
#include "voxelrender/BuildViewRenderer.h"

namespace voxelrender {

class BuildViewTest : public app::AbstractTest {};

TEST_F(BuildViewTest, testPrepareLargePreview) {
	scenegraph::SceneGraph scene;
	scenegraph::SceneGraphNode model(scenegraph::SceneGraphNodeType::Model);
	auto *volume = new voxel::RawVolume(voxel::Region(0, 0, 0, 63, 63, 64));
	volume->fill(voxel::createVoxel(voxel::VoxelType::Generic, 1));
	model.setVolume(volume);
	ASSERT_NE(scene.emplace(core::move(model)), InvalidNodeId);

	const auto sources = BuildViewRenderer::snapshot(scene, 0);
	ASSERT_TRUE(sources);
	volume->clear();
	core::SharedProgress progress;
	const auto preview = BuildViewRenderer::prepare(*sources.get(), progress);
	ASSERT_TRUE(preview);
	ASSERT_EQ(preview->instances.size(), (size_t)buildview::MaxVoxels);
	EXPECT_TRUE(preview->truncated);
	EXPECT_EQ(preview->instances.front().center, math::Vec4f(0.5f, 0.5f, 0.5f, 1.0f));
	EXPECT_EQ(preview->instances[1].center, math::Vec4f(0.5f, 0.5f, 1.5f, 1.0f));
	EXPECT_EQ(preview->instances[64].center, math::Vec4f(1.5f, 0.5f, 0.5f, 1.0f));
	EXPECT_EQ(preview->instances.back().center, math::Vec4f(63.5f, 63.5f, 63.5f, 1.0f));
	EXPECT_FLOAT_EQ(progress.progress(), 1.0f);

	struct CancelDuringExtraction : core::SharedProgress {
		void setProgress(float value) override {
			core::SharedProgress::setProgress(value);
			cancel();
		}
	} cancelled;
	EXPECT_FALSE(BuildViewRenderer::prepare(*sources.get(), cancelled));
	EXPECT_GT(cancelled.progress(), 0.0f);
	EXPECT_LT(cancelled.progress(), 0.85f);
}

TEST_F(BuildViewTest, testHashDeterministic) {
	EXPECT_GE(buildview::hash01(0), 0.0f);
	EXPECT_LT(buildview::hash01(0), 1.0f);
	EXPECT_FLOAT_EQ(buildview::hash01(7), buildview::hash01(7));
	EXPECT_NE(buildview::hash01(1), buildview::hash01(2));
	EXPECT_NE(buildview::hash01(3, 1u), buildview::hash01(3, 2u));
}

TEST_F(BuildViewTest, testVisibleCount) {
	EXPECT_EQ(0, buildview::visibleCount(0.0f, 100));
	EXPECT_EQ(0, buildview::visibleCount(buildview::LeadIn - 0.001f, 100));
	EXPECT_EQ(0, buildview::visibleCount(0.5f, 0));
	EXPECT_GE(buildview::visibleCount(0.5f, 100), 1);
	EXPECT_EQ(100, buildview::visibleCount(1.0f, 100));
	EXPECT_LE(buildview::visibleCount(buildview::LeadIn + buildview::AssembleSpan * 0.5f, 100), 100);
}

TEST_F(BuildViewTest, testPoseSettled) {
	for (int m = 0; m < (int)buildview::BuildMode::Max; ++m) {
		const buildview::PoseState settled =
			buildview::poseState(1.0f, 0, 10, 0.7f, (buildview::BuildMode)m);
		EXPECT_FLOAT_EQ(0.0f, settled.offsetX) << "mode " << m;
		EXPECT_FLOAT_EQ(0.0f, settled.offsetY) << "mode " << m;
		EXPECT_FLOAT_EQ(0.0f, settled.offsetZ) << "mode " << m;
		EXPECT_FLOAT_EQ(0.0f, settled.twist) << "mode " << m;
		EXPECT_FLOAT_EQ(1.0f, settled.squash) << "mode " << m;
	}
}

TEST_F(BuildViewTest, testFallDuringDrop) {
	const buildview::PoseState mid =
		buildview::poseState(buildview::LeadIn + 0.01f, 0, 1, 0.7f, buildview::BuildMode::Fall);
	EXPECT_GT(mid.offsetY, 0.0f);
}

TEST_F(BuildViewTest, testRiseDuringDrop) {
	const buildview::PoseState mid =
		buildview::poseState(buildview::LeadIn + 0.01f, 0, 1, 0.7f, buildview::BuildMode::Rise);
	EXPECT_LT(mid.offsetY, 0.0f);
}

TEST_F(BuildViewTest, testCircleHasHorizontalOffset) {
	const buildview::PoseState mid =
		buildview::poseState(buildview::LeadIn + 0.01f, 0, 8, 0.7f, buildview::BuildMode::Circle);
	EXPECT_GT(math::abs(mid.offsetX) + math::abs(mid.offsetZ), 0.1f);
}

TEST_F(BuildViewTest, testSpiralHasHeightAndRadius) {
	const buildview::PoseState mid =
		buildview::poseState(buildview::LeadIn + 0.01f, 0, 8, 0.7f, buildview::BuildMode::Spiral);
	EXPECT_GT(mid.offsetY, 0.1f);
	EXPECT_GT(math::abs(mid.offsetX) + math::abs(mid.offsetZ), 0.1f);
}

TEST_F(BuildViewTest, testChaosScattered) {
	const buildview::PoseState mid =
		buildview::poseState(buildview::LeadIn + 0.01f, 3, 16, 0.7f, buildview::BuildMode::Chaos);
	EXPECT_GT(math::abs(mid.offsetX) + math::abs(mid.offsetY) + math::abs(mid.offsetZ), 0.1f);
}

TEST_F(BuildViewTest, testGrowStartsSmall) {
	const buildview::PoseState mid =
		buildview::poseState(buildview::LeadIn + 0.01f, 0, 1, 0.7f, buildview::BuildMode::Grow);
	EXPECT_LT(mid.squash, 0.5f);
}

TEST_F(BuildViewTest, testVortexSpinsIn) {
	const buildview::PoseState mid =
		buildview::poseState(buildview::LeadIn + 0.01f, 0, 8, 0.7f, buildview::BuildMode::Vortex);
	EXPECT_GT(mid.offsetY, 0.1f);
	EXPECT_GT(math::abs(mid.offsetX) + math::abs(mid.offsetZ), 0.1f);
	EXPECT_NE(mid.twist, 0.0f);
}

TEST_F(BuildViewTest, testParseBuildMode) {
	EXPECT_EQ(buildview::BuildMode::Fall, buildview::parseBuildMode("fall"));
	EXPECT_EQ(buildview::BuildMode::Circle, buildview::parseBuildMode("CIRCLE"));
	EXPECT_EQ(buildview::BuildMode::Spiral, buildview::parseBuildMode("Spiral"));
	EXPECT_EQ(buildview::BuildMode::Chaos, buildview::parseBuildMode("chaos"));
	EXPECT_EQ(buildview::BuildMode::Rise, buildview::parseBuildMode("rise"));
	EXPECT_EQ(buildview::BuildMode::Grow, buildview::parseBuildMode("grow"));
	EXPECT_EQ(buildview::BuildMode::Vortex, buildview::parseBuildMode("vortex"));
	EXPECT_EQ(buildview::DefaultMode, buildview::parseBuildMode("nope"));
}

} // namespace voxelrender
