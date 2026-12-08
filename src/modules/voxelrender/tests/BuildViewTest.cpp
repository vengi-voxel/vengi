/**
 * @file
 */

#include "app/tests/AbstractTest.h"
#include "voxelrender/BuildView.h"
#include "math/Scalar.h"

namespace voxelrender {

class BuildViewTest : public app::AbstractTest {};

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
