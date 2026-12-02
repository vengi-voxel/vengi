/**
 * @file
 */

#include "app/system/System.h"
#include "core/ArrayLength.h"
#include <gtest/gtest.h>
#include <string.h>

namespace app {

TEST(SystemTest, testParseDA1SixelResponse) {
	const char *const supported[] = {
		"\033[?64;1;2;4;6;9;15;16;17;18;21;22;28;29c",
		"\033[?62;4;22;28c",
		"\033[?65;4;6;18;22c",
		"\033[?61;4;6;7;14;21;22;23;24;28;32;42c",
		"\033[?62;4c",
		"abc\033[?62;4c"
	};
	for (int i = 0; i < lengthof(supported); ++i) {
		EXPECT_TRUE(parseDA1SixelResponse(supported[i], strlen(supported[i]))) << supported[i];
	}

	const char *const unsupported[] = {
		"\033[?62;1;2;6;7c",
		"\033[?64;1;2;14;40;44c",
		"\033[?1;2c",
		"\033[?4;1;2c",
		"\033[?62;4",
		"\033[?62;4x",
		"\033[62;4c",
		""
	};
	for (int i = 0; i < lengthof(unsupported); ++i) {
		EXPECT_FALSE(parseDA1SixelResponse(unsupported[i], strlen(unsupported[i]))) << unsupported[i];
	}
	EXPECT_FALSE(parseDA1SixelResponse(nullptr, 0));
	EXPECT_FALSE(parseDA1SixelResponse(nullptr, 10));
}

TEST(SystemTest, testIsDA1ResponseComplete) {
	EXPECT_TRUE(isDA1ResponseComplete("\033[?62;4c", 8));
	EXPECT_TRUE(isDA1ResponseComplete("noise\033[?62;4;22ctrailing", 24));
	EXPECT_FALSE(isDA1ResponseComplete("\033[?62;4", 7));
	EXPECT_FALSE(isDA1ResponseComplete("\033[?62;4x", 8));
	EXPECT_FALSE(isDA1ResponseComplete("", 0));
	EXPECT_FALSE(isDA1ResponseComplete(nullptr, 0));
}

TEST(SystemTest, testSystemTerminalSupportsSixel) {
	// Smoke test: verify detection returns cleanly without hanging in non-TTY / test environments
	const bool first = systemTerminalSupportsSixel();
	const bool second = systemTerminalSupportsSixel();
	EXPECT_EQ(first, second);
}

} // namespace app
