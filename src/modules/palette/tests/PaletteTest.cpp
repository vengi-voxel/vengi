/**
 * @file
 */

#include "color/ColorUtil.h"
#include "palette/Palette.h"
#include "palette/PaletteColorUtil.h"
#include "app/tests/AbstractTest.h"
#include "core/ArrayLength.h"
#include "core/ConfigVar.h"
#include "core/Enum.h"
#include "image/Image.h"
#include "palette/FormatConfig.h"
#include "palette/PaletteLookup.h"
#include "palette/PaletteUtil.h"
#include "util/VarUtil.h"
#include <gtest/gtest.h>

namespace palette {

enum class ValidateFlags : uint8_t {
	All = 0,
	SkipMaterials = 1 << 0,
	SkipName = 1 << 1,
	SkipColorNames = 1 << 2,
	SkipAlpha = 1 << 3
};

CORE_ENUM_BIT_OPERATIONS(ValidateFlags)

class PaletteTest : public app::AbstractTest {
protected:
	bool onInitApp() override {
		if (!app::AbstractTest::onInitApp()) {
			return false;
		}
		return FormatConfig::init();
	}

	static void paletteComparator(const palette::Palette &pal1, const palette::Palette &pal2,
								  ValidateFlags flags = ValidateFlags::All, float maxDelta = 0.001f) {
		ASSERT_EQ(pal1.colorCount(), pal2.colorCount());
		if ((flags & ValidateFlags::SkipName) != ValidateFlags::SkipName) {
			ASSERT_EQ(pal1.name(), pal2.name());
		}
		for (int i = 0; i < pal1.colorCount(); ++i) {
			const color::RGBA &c1 = pal1.color(i);
			const color::RGBA &c2 = pal2.color(i);
			if (c1 != c2) {
				const float delta = color::getDistance(c1, c2, color::Distance::HSB);
				ASSERT_LT(delta, maxDelta) << "Palette color differs at " << i << ", color1[" << color::print(c1)
										   << "], color2[" << color::print(c2) << "], delta[" << delta << "]"
										   << "\nPalette 1:\n"
										   << palette::toString(pal1) << "\nPalette 2:\n"
										   << palette::toString(pal2);
			}
			if ((flags & ValidateFlags::SkipColorNames) != ValidateFlags::SkipColorNames) {
				ASSERT_EQ(pal1.colorName(i), pal2.colorName(i)) << "Color name differs at " << i;
			}
			if ((flags & ValidateFlags::SkipMaterials) != ValidateFlags::SkipMaterials) {
				ASSERT_EQ(pal1.material(i), pal2.material(i)) << "Material differs at " << i;
			}
		}
	}

	void testSaveLoad(const Palette &pal, const char *filename, ValidateFlags flags = ValidateFlags::All, float maxDelta = 0.001f) {
		SCOPED_TRACE(filename);
		ASSERT_TRUE(pal.save(filename));
		Palette pal2;
		EXPECT_TRUE(pal2.load(filename));
		paletteComparator(pal, pal2, flags, maxDelta);
	}

	void testSaveLoad(const char *filename, ValidateFlags flags = ValidateFlags::All, float maxDelta = 0.001f) {
		Palette pal;
		pal.nippon();
		pal.setName("PaletteTestName");
		pal.setColorName(0, "ColorTestName");
		if ((flags & ValidateFlags::SkipAlpha) != ValidateFlags::SkipAlpha) {
			pal.setColor(0, color::RGBA{0, 0, 0, 127});
		}
		testSaveLoad(pal, filename, flags, maxDelta);
	}
};

TEST_F(PaletteTest, testAdobeColorBookPalette) {
	testSaveLoad("test.acb");
}

TEST_F(PaletteTest, testASEPalette) {
	testSaveLoad("test.ase");
}

TEST_F(PaletteTest, testAVMTPalette) {
	const ValidateFlags flags = ValidateFlags::SkipMaterials;
	testSaveLoad("test.avmt", flags);
}

TEST_F(PaletteTest, testPNGPalette) {
	const ValidateFlags flags = ValidateFlags::SkipName | ValidateFlags::SkipColorNames | ValidateFlags::SkipMaterials;
	testSaveLoad("test.png", flags);
}

TEST_F(PaletteTest, testCSVPalette) {
	const ValidateFlags flags = ValidateFlags::SkipName | ValidateFlags::SkipColorNames | ValidateFlags::SkipMaterials;
	testSaveLoad("test.csv", flags);
}

TEST_F(PaletteTest, testQSMPalette) {
	const ValidateFlags flags = ValidateFlags::SkipName | ValidateFlags::SkipColorNames | ValidateFlags::SkipMaterials;
	testSaveLoad("test.qsm", flags);
}

TEST_F(PaletteTest, testRGBPalette) {
	const ValidateFlags flags = ValidateFlags::SkipName | ValidateFlags::SkipColorNames | ValidateFlags::SkipMaterials;
	testSaveLoad("test.pal", flags);
}

TEST_F(PaletteTest, testGimpRGBPalette) {
	util::ScopedVarChange scoped(cfg::PalformatGimpRGBA, "false");
	const ValidateFlags flags = ValidateFlags::SkipColorNames | ValidateFlags::SkipMaterials;
	testSaveLoad("test.gpl", flags);
}

TEST_F(PaletteTest, testGimpRGBAPalette) {
	util::ScopedVarChange scoped(cfg::PalformatGimpRGBA, "true");
	const ValidateFlags flags = ValidateFlags::SkipColorNames | ValidateFlags::SkipMaterials;
	testSaveLoad("test_rgba.gpl", flags);
}

TEST_F(PaletteTest, testPaintNetPalette) {
	Palette pal;
	EXPECT_TRUE(pal.load("paint.net.txt"));
	EXPECT_EQ(pal.colorCount(), 3);
	testSaveLoad(pal, "paint.nettest.txt");
}

TEST_F(PaletteTest, testPhotoshopPalette) {
	Palette pal;
	EXPECT_TRUE(pal.load("test.aco"));
	EXPECT_EQ(pal.colorCount(), 5);
	// pal.setColorName(0, "foo");
	const ValidateFlags flags = ValidateFlags::All;
	testSaveLoad(pal, "photoshoptest.aco", flags);
}

TEST_F(PaletteTest, testVPLPalette) {
	Palette pal;
	ASSERT_TRUE(pal.load("test.vpl"));
	EXPECT_EQ(pal.colorCount(), palette::PaletteMaxColors);
}

TEST_F(PaletteTest, testPaletteLookup) {
	palette::Palette pal;
	pal.nippon();
	palette::PaletteLookup palLookup(pal);
	const color::RGBA white(255, 255, 255, 255);
	EXPECT_EQ(0u, palLookup.findClosestIndex(white));
	const color::RGBA red(255, 0, 0, 255);
	EXPECT_EQ(37u, palLookup.findClosestIndex(red));
	const color::RGBA green(0, 255, 0, 255);
	EXPECT_EQ(149u, palLookup.findClosestIndex(green));
	const color::RGBA blue(0, 0, 255, 255);
	EXPECT_EQ(197u, palLookup.findClosestIndex(blue));
	const color::RGBA black(0, 0, 0, 255);
	EXPECT_EQ(255u, palLookup.findClosestIndex(black));
}

TEST_F(PaletteTest, testExactPaletteLookupPreservesNearbyColors) {
	palette::Palette palette;
	const color::RGBA first(40, 128, 160);
	const color::RGBA second(41, 128, 160);
	palette.setColor(0, first);
	palette.setColor(1, second);
	palette.setColor(2, first);
	palette::PaletteLookup lookup(palette, palette::PaletteLookup::Precision::Exact);
	EXPECT_EQ(0u, lookup.findClosestIndex(first));
	EXPECT_EQ(1u, lookup.findClosestIndex(second));
	const color::RGBA unmatched(42, 128, 160);
	EXPECT_EQ(palette.getClosestMatch(unmatched), lookup.findClosestIndex(unmatched));
}

TEST_F(PaletteTest, testReduce) {
	Palette pal;
	pal.nippon();
	pal.reduce(16);
	EXPECT_LE(pal.colorCount(), 16);
}

TEST_F(PaletteTest, testFindReplacement) {
	Palette pal;
	pal.nippon();
	const int r1 = pal.findReplacement(0, color::Distance::Approximation);
	const int r2 = pal.findReplacement(0, color::Distance::HSB);
	EXPECT_NE(r1, 0);
	EXPECT_NE(r2, 0);
	const float delta = color::getDistance(pal.color(r1), pal.color(r2), color::Distance::HSB);
	EXPECT_LT(delta, 0.025f) << "The replacement for the first color " << color::print(pal.color(0))
							 << " should be similar for both distance methods " << color::print(pal.color(r1)) << " vs "
							 << color::print(pal.color(r2));
}

TEST_F(PaletteTest, testSaveBuiltInPalette) {
	Palette pal;
	pal.load(pal.getDefaultPaletteName());
	EXPECT_EQ("built-in:nippon", pal.name());
}

// disabled because it requires network access
TEST_F(PaletteTest, DISABLED_testLospec) {
	Palette pal;
	ASSERT_TRUE(pal.load("lospec:raspberry"));
	ASSERT_EQ(4, pal.colorCount());
}

TEST_F(PaletteTest, testCopyPalette) {
	Palette copy;
	Palette pal;
	pal.nippon();
	for (int i = 0; i < pal.colorCount(); ++i) {
		ASSERT_TRUE(copy.tryAdd(pal.color(i), false));
	}
	ASSERT_EQ(pal.colorCount(), copy.colorCount());
}

TEST_F(PaletteTest, testAddColor1) {
	int emptySlot = 0;
	Palette pal;
	EXPECT_TRUE(pal.tryAdd(color::RGBA(0), true, nullptr, false, emptySlot));
	ASSERT_EQ(1, pal.colorCount());
	EXPECT_TRUE(pal.tryAdd(color::RGBA(0, 0, 0, 255), true, nullptr, false, emptySlot));
	ASSERT_EQ(2, pal.colorCount());
}

TEST_F(PaletteTest, testAddColor2) {
	int emptySlot = 0;
	Palette pal;
	EXPECT_TRUE(pal.tryAdd(color::RGBA(0, 0, 0, 255), true, nullptr, false, emptySlot));
	ASSERT_EQ(2, pal.colorCount()) << "Empty slot was not taken into account";
	uint8_t index = -1;
	EXPECT_FALSE(pal.tryAdd(color::RGBA(0), true, &index, false, emptySlot));
	ASSERT_EQ(0, index);
}

TEST_F(PaletteTest, testGetClosestMatch) {
	Palette pal;
	pal.magicaVoxel();
	EXPECT_EQ(255, pal.colorCount());
	for (int i = 0; i < pal.colorCount(); ++i) {
		const int match = pal.getClosestMatch(pal.color(i));
		EXPECT_EQ(i, match);
	}
}

TEST_F(PaletteTest, testGetClosestMatchHSB) {
	Palette pal;
	pal.nippon();
	ASSERT_GT(pal.colorCount(), 1);
	for (int i = 0; i < pal.colorCount(); ++i) {
		const color::RGBA c = pal.color(i);
		if (c.a == 0) {
			continue;
		}
		const int match = pal.getClosestMatch(c, -1, color::Distance::HSB);
		EXPECT_EQ(i, match) << "HSB exact match failed for palette index " << i;
	}
	const color::RGBA nearRed(250, 10, 10);
	const int approx = pal.getClosestMatch(nearRed, -1, color::Distance::Approximation);
	const int hsb = pal.getClosestMatch(nearRed, -1, color::Distance::HSB);
	EXPECT_NE(PaletteColorNotFound, approx);
	EXPECT_NE(PaletteColorNotFound, hsb);
}

TEST_F(PaletteTest, testAddColorsNoDup) {
	Palette pal;
	const uint32_t colors[] = {
		0xff000000, 0xff7d7d7d, 0xff4cb376, 0xff436086, 0xff7a7a7a, 0xff4e7f9c, 0xff256647, 0xff535353, 0xffdcaf77,
		0xffdcaf70, 0xff135bcf, 0xff125ad4, 0xffa0d3db, 0xff7a7c7e, 0xff7c8b8f, 0xff7e8287, 0xff737373, 0xff315166,
		0xff31b245, 0xff54c3c2, 0xfff4f0da, 0xff867066, 0xff894326, 0xff838383, 0xff9fd3dc, 0xff324364, 0xff3634b4,
		0xff23c7f6, 0xff7c7c7c, 0xff77bf8e, 0xffdcdcdc, 0xff296595, 0xff194f7b, 0xff538ba5, 0xff5e96bd, 0xffdddddd};
	for (int i = 0; i < lengthof(colors); ++i) {
		EXPECT_TRUE(pal.tryAdd(colors[i], false)) << "color entry " << i << " was not added (" << colors[i] << ")";
	}
	EXPECT_EQ(lengthof(colors), pal.colorCount());
}

TEST_F(PaletteTest, testAddColorsQuantize) {
	Palette pal;
	const uint32_t colors[] = {
		0xff000000, 0xff7d7d7d, 0xff4cb376, 0xff436086, 0xff7a7a7a, 0xff4e7f9c, 0xff256647, 0xff535353, 0xffdcaf70,
		0xffdcaf70, 0xff135bcf, 0xff125ad4, 0xffa0d3db, 0xff7a7c7e, 0xff7c8b8f, 0xff7e8287, 0xff737373, 0xff315166,
		0xff31b245, 0xff54c3c2, 0xfff4f0da, 0xff867066, 0xff894326, 0xff838383, 0xff9fd3dc, 0xff324364, 0xff3634b4,
		0xff23c7f6, 0xff7c7c7c, 0xff77bf8e, 0xffdcdcdc, 0xff296595, 0xff194f7b, 0xff538ba5, 0xff5e96bd, 0xffdddddd,
		0xffe5e5e5, 0xff00ffff, 0xff0d00da, 0xff415778, 0xff0d0fe1, 0xff4eecf9, 0xffdbdbdb, 0xffa1a1a1, 0xffa6a6a6,
		0xff0630bc, 0xff0026af, 0xff39586b, 0xff658765, 0xff1d1214, 0xff00ffff, 0xff005fde, 0xff31271a, 0xff4e87a6,
		0xff2a74a4, 0xff0000ff, 0xff8f8c81, 0xffd5db61, 0xff2e5088, 0xff17593c, 0xff335682, 0xff676767, 0xff00b9ff,
		0xff5b9ab8, 0xff387394, 0xff345f79, 0xff5190b6, 0xff6a6a6a, 0xff5b9ab8, 0xff40596a, 0xff7a7a7a, 0xffc2c2c2,
		0xff65a0c9, 0xff6b6b84, 0xff2d2ddd, 0xff000066, 0xff0061ff, 0xff848484, 0xfff1f1df, 0xffffad7d, 0xfffbfbef,
		0xff1d830f, 0xffb0a49e, 0xff65c094, 0xff3b5985, 0xff42748d, 0xff1b8ce3, 0xff34366f, 0xff334054, 0xff45768f,
		0xffbf0a57, 0xff2198f1, 0xffffffec, 0xffb2b2b2, 0xffb2b2b2, 0xffffffff, 0xff2d5d7e, 0xff7c7c7c, 0xff7a7a7a,
		0xff7cafcf, 0xff78aaca, 0xff6a6c6d, 0xfff4efd3, 0xff28bdc4, 0xff69dd92, 0xff53ae73, 0xff0c5120, 0xff5287a5,
		0xff2a4094, 0xff7a7a7a, 0xff75718a, 0xff767676, 0xff1a162c, 0xff1a162c, 0xff1a162c, 0xff2d28a6, 0xffb1c454,
		0xff51677c, 0xff494949, 0xff343434, 0xffd18934, 0xffa5dfdd, 0xff0f090c, 0xff316397, 0xff42a0e3, 0xff4d84a1,
		0xff49859e, 0xff1f71dd, 0xffa8e2e7, 0xff74806d, 0xff3c3a2a, 0xff7c7c7c, 0xff5a5a5a, 0xff75d951, 0xff345e81,
		0xff84c0ce, 0xff455f88, 0xff868b8e, 0xffd7dd74, 0xff595959, 0xff334176, 0xff008c0a, 0xff17a404, 0xff5992b3,
		0xffb0b0b0, 0xff434347, 0xff1d6b9e, 0xff70fdfe, 0xffe5e5e5, 0xff4c4a4b, 0xffbdc6bf, 0xffddedfb, 0xff091bab,
		0xff4f547d, 0xff717171, 0xffdfe6ea, 0xffe3e8eb, 0xff41819b, 0xff747474, 0xffa1b2d1, 0xfff6f6f6, 0xff878787,
		0xff395ab0, 0xff325cac, 0xff152c47, 0xff65c878, 0xff3534df, 0xffc7c7c7, 0xffa5af72, 0xffbec7ac, 0xff9fd3dc,
		0xffcacaca, 0xff425c96, 0xff121212, 0xfff4bfa2, 0xff1474cf, 0xfff0f0f0, 0xfff0f0f0, 0xfff0f0f0, 0xff1d56ac,
		0xff1d57ae, 0xff1d57ae, 0xff1d57ae, 0xff243c50, 0xff8dcddd, 0xff4d7aaf, 0xff0e2034, 0xff366bcf, 0xff355d7e,
		0xff7bb8c7, 0xff5f86bb, 0xff1e2e3f, 0xff3a6bc5, 0xff30536e, 0xffe0f3f7, 0xff5077a9, 0xff2955aa, 0xff21374e,
		0xffcdc5dc, 0xff603b60, 0xff856785, 0xffa679a6, 0xffaa7eaa, 0xffa879a8, 0xffa879a8, 0xffa879a8, 0xffaae6e1,
		0xffaae6e1, 0xff457d98, 0xfff0f0f0, 0xfff0f0f0, 0xfff0f0f0, 0xfff0f0f0, 0xfff0f0f0, 0xfff0f0f0, 0xfff0f0f0,
		0xfff0f0f0, 0xfff0f0f0, 0xfff0f0f0, 0xfff0f0f0, 0xfff0f0f0, 0xfff0f0f0, 0xfff0f0f0, 0xfff0f0f0, 0xfff0f0f0,
		0xfff0f0f0, 0xfff0f0f0, 0xfff0f0f0, 0xfff0f0f0, 0xfff0f0f0, 0xfff0f0f0, 0xfff0f0f0, 0xfff0f0f0, 0xfff0f0f0,
		0xfff0f0f0, 0xfff0f0f0, 0xfff0f0f0, 0xfff0f0f0, 0xfff0f0f0, 0xfff0f0f0, 0xfff0f0f0, 0xfff0f0f0, 0xfff0f0f0,
		0xfff0f0f0, 0xfff0f0f0, 0xfff0f0f0, 0xfff0f0f0, 0xfff0f0f0, 0xfff0f0f0, 0xfff0f0f0, 0xfff0f0f0, 0xfff0f0f0,
		0xfff0f0f0, 0xfff0f0f0, 0xfff0f0f0, 0xff242132, 0xffffffff, 0xffccffff, 0xff99ffff, 0xff66ffff, 0xff33ffff,
		0xff99ccff, 0xff66ccff, 0xff33ccff, 0xff00ccff, 0xffff99ff, 0xffcc99ff, 0xff9999ff, 0xff6699ff, 0xff3399ff,
		0xff0099ff, 0xffff66ff, 0xffcc66ff, 0xff9966ff, 0xff6666ff, 0xff3366ff, 0xff0066ff, 0xffff33ff, 0xffcc33ff,
		0xff9933ff, 0xff6633ff, 0xff3333ff, 0xff0033ff, 0xffff00ff, 0xffcc00ff, 0xff9900ff, 0xff6600ff, 0xff3300ff,
		0xff0000ff, 0xffffffcc, 0xffccffcc, 0xff99ffcc, 0xff66ffcc, 0xff33ffcc, 0xff00ffcc, 0xffffcccc, 0xffcccccc,
		0xff99cccc, 0xff66cccc, 0xff33cccc, 0xff00cccc, 0xffff99cc, 0xffcc99cc, 0xff9999cc, 0xff6699cc, 0xff3399cc,
		0xff0099cc, 0xffff66cc, 0xffcc66cc, 0xff9966cc, 0xff6666cc, 0xff3366cc, 0xff0066cc, 0xffff33cc, 0xffcc33cc,
		0xff9933cc, 0xff6633cc, 0xff3333cc, 0xff0033cc, 0xffff00cc, 0xffcc00cc, 0xff9900cc, 0xff6600cc, 0xff3300cc,
		0xff0000cc, 0xffffff99, 0xffccff99, 0xff99ff99, 0xff66ff99, 0xff33ff99, 0xff00ff99, 0xffffcc99, 0xffcccc99,
		0xff99cc99, 0xff66cc99, 0xff33cc99, 0xff00cc99, 0xffff9999, 0xffcc9999, 0xff999999, 0xff669999, 0xff339999,
		0xff009999, 0xffff6699, 0xffcc6699, 0xff996699, 0xff666699, 0xff336699, 0xff006699, 0xffff3399, 0xffcc3399,
		0xff993399, 0xff663399, 0xff333399, 0xff003399, 0xffff0099, 0xffcc0099, 0xff990099, 0xff660099, 0xff330099,
		0xff000099, 0xffffff66, 0xffccff66, 0xff99ff66, 0xff66ff66, 0xff33ff66, 0xff00ff66, 0xffffcc66, 0xffcccc66,
		0xff99cc66, 0xff66cc66, 0xff33cc66, 0xff00cc66, 0xffff9966, 0xffcc9966, 0xff999966, 0xff669966, 0xff339966,
		0xff009966, 0xffff6666, 0xffcc6666, 0xff996666, 0xff666666, 0xff336666, 0xff006666, 0xffff3366, 0xffcc3366,
		0xff993366, 0xff663366, 0xff333366, 0xff003366, 0xffff0066, 0xffcc0066, 0xff990066, 0xff660066, 0xff330066,
		0xff000066, 0xffffff33, 0xffccff33, 0xff99ff33, 0xff66ff33, 0xff33ff33, 0xff00ff33, 0xffffcc33, 0xffcccc33,
		0xff99cc33, 0xff66cc33, 0xff33cc33, 0xff00cc33, 0xffff9933, 0xffcc9933, 0xff999933, 0xff669933, 0xff339933,
		0xff009933, 0xffff6633, 0xffcc6633, 0xff996633, 0xff666633, 0xff336633, 0xff006633, 0xffff3333, 0xffcc3333,
		0xff993333, 0xff663333, 0xff333333, 0xff003333, 0xffff0033, 0xffcc0033, 0xff990033, 0xff660033, 0xff330033,
		0xff000033, 0xffffff00, 0xffccff00, 0xff99ff00, 0xff66ff00, 0xff33ff00, 0xff00ff00, 0xffffcc00, 0xffcccc00,
		0xff99cc00, 0xff66cc00, 0xff33cc00, 0xff00cc00, 0xffff9900, 0xffcc9900, 0xff999900, 0xff669900, 0xff339900,
		0xff009900, 0xffff6600, 0xffcc6600, 0xff996600, 0xff666600, 0xff336600, 0xff006600, 0xffff3300, 0xffcc3300,
		0xff993300, 0xff663300, 0xff333300, 0xff003300, 0xffff0000, 0xffcc0000, 0xff990000, 0xff660000, 0xff330000,
		0xff0000ee, 0xff0000dd, 0xff0000bb, 0xff0000aa, 0xff000088, 0xff000077, 0xff000055, 0xff000044, 0xff000022,
		0xff000011, 0xff00ee00, 0xff00dd00, 0xff00bb00, 0xff00aa00, 0xff008800, 0xff007700, 0xff005500, 0xff004400,
		0xff002200, 0xff001100, 0xffee0000, 0xffdd0000, 0xffbb0000, 0xffaa0000, 0xff880000, 0xff770000, 0xff550000,
		0xff440000, 0xff220000, 0xff110000, 0xffeeeeee, 0xffdddddd, 0xffbbbbbb, 0xffaaaaaa, 0xff888888, 0xff777777,
		0xff555555, 0xff444444, 0xff222222, 0xff111111, 0xff00ffff, 0xffffccff, 0xffccccff};
	for (int i = 0; i < lengthof(colors); ++i) {
		pal.tryAdd(colors[i], false);
	}
	EXPECT_EQ(palette::PaletteMaxColors, pal.colorCount());
}

TEST_F(PaletteTest, testExtractPaletteName) {
	EXPECT_EQ("foobar-something", Palette::extractPaletteName("palette-foobar-something.png"));
}

TEST_F(PaletteTest, testCreateAndLoadPalette) {
	const image::ImagePtr &img = image::loadImage("test-palette-in.png");
	ASSERT_TRUE(img->isLoaded()) << "Failed to load image: " << img->name();
	palette::Palette palette;
	EXPECT_TRUE(palette::Palette::createPalette(img, palette)) << "Failed to create palette image";
}

TEST_F(PaletteTest, testMaterialPropertyByName) {
	palette::Palette palette;
	EXPECT_FLOAT_EQ(palette.materialProperty(0, "emit"), 0.0f);
	palette.setMaterialProperty(0, "emit", 1.0f);
	EXPECT_FLOAT_EQ(palette.materialProperty(0, "emit"), 1.0f);
	palette.setMaterialValue(0, MaterialProperty::MaterialEmit, 0.5f);
	EXPECT_FLOAT_EQ(palette.materialProperty(0, "emit"), 0.5f);
}

TEST_F(PaletteTest, testPixeloramaPalette) {
	Palette pal;
	// https://raw.githubusercontent.com/Orama-Interactive/Pixelorama/refs/heads/master/pixelorama_data/Palettes/Pixelorama.json
	EXPECT_TRUE(pal.load("pixelorama.json"));
	EXPECT_EQ(56, pal.colorCount());
}

TEST_F(PaletteTest, testHasAnyEmit) {
	palette::Palette pal;
	pal.nippon();
	EXPECT_FALSE(pal.hasAnyEmit());
	pal.setEmit(0, 0.5f);
	EXPECT_TRUE(pal.hasAnyEmit());
	EXPECT_TRUE(pal.hasEmit(0));
	pal.setEmit(0, 0.0f);
	EXPECT_FALSE(pal.hasAnyEmit());
}

TEST_F(PaletteTest, testHasAnyEmitAcrossSizeChanges) {
	Palette pal;
	pal.setEmit(255);
	EXPECT_FALSE(pal.hasAnyEmit());
	pal.fill();
	EXPECT_TRUE(pal.hasAnyEmit());
	pal.setEmit(3);
	pal.setSize(4);
	EXPECT_TRUE(pal.hasAnyEmit());
	pal.setMaterial(3, Material{});
	EXPECT_FALSE(pal.hasAnyEmit());
	pal.changeSize(252);
	EXPECT_TRUE(pal.hasAnyEmit());
	ASSERT_TRUE(pal.removeColor(255));
	pal.fill();
	EXPECT_FALSE(pal.hasAnyEmit());
}

TEST_F(PaletteTest, testHasAnyEmitAfterMaterialEdits) {
	Palette pal;
	pal.setSize(2);
	pal.setMaterialType(1, MaterialType::Emit);
	EXPECT_TRUE(pal.hasAnyEmit());
	pal.copy(1, 0);
	pal.setMaterialType(1, MaterialType::Diffuse);
	EXPECT_TRUE(pal.hasAnyEmit());
	ASSERT_TRUE(pal.setMaterialProperty(0, "emit", 0.0f));
	EXPECT_FALSE(pal.hasAnyEmit());
	pal.setEmit(0);
	pal.exchange(0, 1);
	pal.setSize(1);
	EXPECT_FALSE(pal.hasAnyEmit());
	pal.setSize(2);
	EXPECT_TRUE(pal.hasAnyEmit());
	ASSERT_TRUE(pal.nippon());
	EXPECT_FALSE(pal.hasAnyEmit());
}

TEST_F(PaletteTest, testHasAnyEmitAfterCopyAndMove) {
	Palette pal;
	pal.setSize(2);
	pal.setEmit(1);
	Palette copy(pal);
	EXPECT_TRUE(copy.hasAnyEmit());
	Palette moved(core::move(copy));
	EXPECT_TRUE(moved.hasAnyEmit());
	Palette assigned;
	assigned = pal;
	EXPECT_TRUE(assigned.hasAnyEmit());
	assigned.setEmit(1, 0.0f);
	EXPECT_FALSE(assigned.hasAnyEmit());
	assigned = core::move(moved);
	EXPECT_TRUE(assigned.hasAnyEmit());
}

TEST_F(PaletteTest, testHasEmit) {
	Palette pal;
	pal.setColor(0, color::RGBA{255, 0, 0, 255});
	EXPECT_EQ(pal.size(), 1u);
	EXPECT_FALSE(pal.hasEmit(0));
	pal.setMaterialValue(0, MaterialEmit, 0.5f);
	EXPECT_TRUE(pal.hasEmit(0));
}

TEST_F(PaletteTest, testMaterialProperties) {
	Palette pal;
	pal.nippon();
	const int idx = 0;
	pal.setMaterialType(idx, MaterialType::Metal);
	EXPECT_EQ(MaterialType::Metal, pal.material(idx).type);

	pal.setEmit(idx, 0.5f);
	EXPECT_FLOAT_EQ(0.5f, pal.material(idx).emit);
	EXPECT_TRUE(pal.hasEmit(idx));

	pal.setMetal(idx, 0.8f);
	EXPECT_FLOAT_EQ(0.8f, pal.material(idx).metal);

	pal.setRoughness(idx, 0.2f);
	EXPECT_FLOAT_EQ(0.2f, pal.material(idx).roughness);

	pal.setSpecular(idx, 0.9f);
	EXPECT_FLOAT_EQ(0.9f, pal.material(idx).specular);

	pal.setIndexOfRefraction(idx, 0.3f);
	EXPECT_FLOAT_EQ(0.3f, pal.material(idx).indexOfRefraction);

	EXPECT_TRUE(pal.hasMaterials());
}

TEST_F(PaletteTest, testMaterialTypeDefaults) {
	Palette pal;
	pal.setColor(0, color::RGBA{255, 0, 0, 255});
	pal.setMaterialType(0, MaterialType::Glass);
	EXPECT_EQ(MaterialType::Glass, pal.material(0).type);
	EXPECT_FLOAT_EQ(1.5f, pal.material(0).indexOfRefraction);
	EXPECT_FLOAT_EQ(0.0f, pal.material(0).roughness);

	pal.setIndexOfRefraction(0, 1.8f);
	pal.setMaterialType(0, MaterialType::Glass);
	EXPECT_FLOAT_EQ(1.8f, pal.material(0).indexOfRefraction);

	pal.setMaterialType(0, MaterialType::Metal);
	EXPECT_FLOAT_EQ(1.0f, pal.material(0).metal);
	EXPECT_FLOAT_EQ(0.2f, pal.material(0).roughness);
	EXPECT_FLOAT_EQ(1.0f, pal.material(0).specular);

	MaterialType parsed = MaterialType::Diffuse;
	EXPECT_TRUE(materialTypeFromName("glass", parsed));
	EXPECT_EQ(MaterialType::Glass, parsed);
}

TEST_F(PaletteTest, testColorNames) {
	Palette pal;
	pal.nippon();
	const int idx = 0;
	const core::String name = "MyColor";
	pal.setColorName(idx, name);
	EXPECT_EQ(name, pal.colorName(idx));
}

TEST_F(PaletteTest, testExchange) {
	Palette pal;
	pal.nippon();
	const int idx1 = 0;
	const int idx2 = 1;
	const color::RGBA c1 = pal.color(idx1);
	const color::RGBA c2 = pal.color(idx2);
	pal.setColorName(idx1, "Color1");
	pal.setColorName(idx2, "Color2");

	pal.exchange(idx1, idx2);

	EXPECT_EQ(c2, pal.color(idx1));
	EXPECT_EQ(c1, pal.color(idx2));
	EXPECT_EQ("Color2", pal.colorName(idx1));
	EXPECT_EQ("Color1", pal.colorName(idx2));
}

TEST_F(PaletteTest, testCopy) {
	Palette pal;
	pal.nippon();
	const int src = 0;
	const int dst = 1;
	const color::RGBA c1 = pal.color(src);
	pal.setColorName(src, "Color1");

	pal.copy(src, dst);

	EXPECT_EQ(c1, pal.color(dst));
	EXPECT_EQ("Color1", pal.colorName(dst));
}

TEST_F(PaletteTest, testSize) {
	Palette pal;
	pal.setSize(10);
	EXPECT_EQ(10, pal.colorCount());
	pal.changeSize(5);
	EXPECT_EQ(15, pal.colorCount());
	pal.changeSize(-5);
	EXPECT_EQ(10, pal.colorCount());
}

TEST_F(PaletteTest, testBuiltIn) {
	Palette pal;
	pal.nippon();
	EXPECT_TRUE(pal.isBuiltIn());
	EXPECT_TRUE(pal.nippon());

	pal.setName("Custom");
	EXPECT_FALSE(pal.isBuiltIn());
}

TEST_F(PaletteTest, testHash) {
	Palette pal;
	pal.nippon();
	const uint64_t h1 = pal.hash();
	pal.setColor(0, color::RGBA(0, 0, 0, 0));
	const uint64_t h2 = pal.hash();
	EXPECT_NE(h1, h2);
}

TEST_F(PaletteTest, testColor4AndUpload) {
	Palette pal;
	pal.setColor(0, color::RGBA(255, 128, 0, 255));
	EXPECT_EQ(color::fromRGBA(pal.color(0)), color4(pal, 0));

	Material material;
	material.mask = 1u << MaterialEmit;
	material.emit = 2.0f;
	pal.setMaterial(0, material);

	math::Vec4f colors[PaletteMaxColors];
	math::Vec4f emit[PaletteMaxColors];
	toVec4f(pal, colors, emit);
	EXPECT_FLOAT_EQ(1.0f, colors[0].r);
	EXPECT_NEAR(128.0f / 255.0f, colors[0].g, 0.0001f);
	EXPECT_FLOAT_EQ(0.0f, colors[0].b);
	EXPECT_FLOAT_EQ(1.0f, colors[0].a);
	EXPECT_FLOAT_EQ(2.0f, emit[0].r);
	EXPECT_EQ(math::Vec4f(0.0f), colors[1]);
	EXPECT_EQ(math::Vec4f(0.0f), emit[1]);
}

TEST_F(PaletteTest, testMoveConstructor) {
	Palette src;
	src.nippon();
	src.setName("TestPalette");
	const int colorCount = src.colorCount();
	const color::RGBA firstColor = src.color(0);
	ASSERT_GT(colorCount, 0);

	Palette dst(core::move(src));
	EXPECT_EQ(colorCount, dst.colorCount());
	EXPECT_EQ(firstColor, dst.color(0));
	EXPECT_STREQ("TestPalette", dst.name().c_str());
}

} // namespace palette
