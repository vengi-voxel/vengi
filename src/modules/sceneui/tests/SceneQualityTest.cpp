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

} // namespace sceneui
