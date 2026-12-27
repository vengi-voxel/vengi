/**
 * @file
 */

#include "sceneui/SceneQuality.h"
#include <gtest/gtest.h>

namespace sceneui {

TEST(SceneQualityTest, testAutomaticQuality) {
	SceneQuality quality;
	const auto run = [&](int frames, int fps, int cap = 0, bool visible = true) {
		for (int i = 0; i < frames; ++i) {
			quality.update("auto", 1.0 / fps, cap, visible);
		}
		return quality.level();
	};
	EXPECT_EQ(SceneQuality::High, run(100, 10, 0, false));
	EXPECT_EQ(SceneQuality::High, run(100, 30, 30));
	EXPECT_EQ(SceneQuality::High, run(1, 1));
	EXPECT_EQ(SceneQuality::High, run(1, 60, 0, false));
	EXPECT_EQ(SceneQuality::High, run(20, 20));
	EXPECT_EQ(SceneQuality::Medium, run(20, 20));
	EXPECT_EQ(SceneQuality::Low, run(40, 20));
	EXPECT_EQ(SceneQuality::Low, run(300, 60));
	EXPECT_EQ(SceneQuality::Medium, run(360, 60));
	EXPECT_EQ(SceneQuality::High, run(1300, 60));
}

TEST(SceneQualityTest, testFixedQuality) {
	SceneQuality quality;
	ASSERT_TRUE(quality.update("medium", 0.0, 0, true));
	for (int i = 0; i < 1000; ++i) {
		EXPECT_FALSE(quality.update("medium", 0.2, 0, true));
	}
	EXPECT_EQ(SceneQuality::Medium, quality.level());
	EXPECT_TRUE(quality.update("low", 0.0, 0, true));
	EXPECT_EQ(SceneQuality::Low, quality.level());
	EXPECT_TRUE(quality.update("high", 0.0, 0, true));
	EXPECT_EQ(SceneQuality::High, quality.level());
	EXPECT_TRUE(quality.update("auto", 0.0, 0, true));
}

TEST(SceneQualityTest, testRaycastResolution) {
	SceneQuality quality;
	const auto run = [&](int frames, double seconds, double cap = 0.0, bool visible = true) {
		for (int i = 0; i < frames; ++i) {
			EXPECT_FALSE(quality.update("low", seconds, cap, visible, 1000000));
		}
		return quality.resolution();
	};
	ASSERT_TRUE(quality.update("low", 0.0, 0, true, 1000000));
	ASSERT_EQ(SceneQuality::RaycastLow, quality.level());
	const float start = quality.resolution();
	EXPECT_GT(start, 0.0f);
	EXPECT_LT(start, 0.75f);
	EXPECT_FLOAT_EQ(start, run(80, 0.1, 0, false));
	EXPECT_FLOAT_EQ(start, run(80, 0.05, 20));
	run(1, 1.0);
	EXPECT_FLOAT_EQ(start, run(7, 0.03));
	const float reduced = run(8, 0.06);
	EXPECT_LT(reduced, start);
	EXPECT_FLOAT_EQ(reduced, run(24, 0.02));
	EXPECT_GT(run(16, 0.02), reduced);
	EXPECT_FLOAT_EQ(0.75f, run(1400, 0.01));
	const float minimum = run(80, 0.1);
	EXPECT_GT(minimum, 0.0f);
	EXPECT_FLOAT_EQ(minimum, run(80, 0.1));
	EXPECT_FALSE(quality.update("low", 0.01, 0, true, 320 * 200));
	EXPECT_FLOAT_EQ(0.75f, quality.resolution());
	EXPECT_TRUE(quality.update("low", 0.01, 0, true));
	EXPECT_EQ(SceneQuality::Low, quality.level());
	EXPECT_FLOAT_EQ(0.75f, quality.resolution());
}

TEST(SceneQualityTest, testRaycastAutoAndMenuToggle) {
	SceneQuality quality;
	ASSERT_TRUE(quality.update("auto", 0.01, 0, true));
	ASSERT_TRUE(quality.update("auto", 0.01, 0, true, 400 * 300));
	ASSERT_EQ(SceneQuality::RaycastLow, quality.level());
	for (int i = 0; i < 640; ++i) {
		quality.update("auto", 1.0 / 60, 0, true, 400 * 300);
	}
	EXPECT_EQ(SceneQuality::Medium, quality.level());
	for (int i = 0; i < 42; ++i) {
		quality.update("auto", 0.05, 0, true, 400 * 300);
	}
	EXPECT_EQ(SceneQuality::RaycastLow, quality.level());
	ASSERT_TRUE(quality.update("auto", 0.05, 0, true));
	EXPECT_EQ(SceneQuality::High, quality.level());
	EXPECT_FLOAT_EQ(1.0f, quality.resolution());
	ASSERT_TRUE(quality.update("medium", 0.05, 0, true, 1000000));
	EXPECT_EQ(SceneQuality::Medium, quality.level());
	EXPECT_FLOAT_EQ(1.0f, quality.resolution());
	ASSERT_TRUE(quality.update("high", 0.05, 0, true, 1000000));
	EXPECT_EQ(SceneQuality::High, quality.level());
	EXPECT_FLOAT_EQ(1.0f, quality.resolution());
}

} // namespace sceneui
