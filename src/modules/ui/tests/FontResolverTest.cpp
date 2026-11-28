/**
 * @file
 */

#include "ui/font/FontResolver.h"
#include "app/tests/AbstractTest.h"
#include "io/BufferedReadWriteStream.h"
#include "io/MemoryReadStream.h"
#include "ui/dearimgui/imgui.h"
#include "ui/dearimgui/imgui_internal.h"
#include <gtest/gtest.h>

namespace ui {
namespace font {

class FontResolverTest : public app::AbstractTest {};

namespace {

struct TestFaceSpec {
	const char *familyName = nullptr;
	const char *fullName = nullptr;
	bool useCff = false;
	bool useCff2 = false;
	bool omitLoca = false;
};

static uint32_t makeTag(char a, char b, char c, char d) {
	return ((uint32_t)(uint8_t)a << 24) | ((uint32_t)(uint8_t)b << 16) | ((uint32_t)(uint8_t)c << 8) |
		   (uint32_t)(uint8_t)d;
}

static void writeNameTable(io::BufferedReadWriteStream &out, const TestFaceSpec &spec, uint32_t &outOffset,
						   uint32_t &outLength) {
	struct NameItem {
		uint16_t nameID;
		const char *text;
	};
	core::DynamicArray<NameItem> items;
	if (spec.familyName != nullptr) {
		items.push_back({1u, spec.familyName});
	}
	if (spec.fullName != nullptr) {
		items.push_back({4u, spec.fullName});
	}

	outOffset = (uint32_t)out.pos();
	const uint16_t count = (uint16_t)items.size();
	const uint16_t stringOffset = (uint16_t)(6u + count * 12u);

	out.writeUInt16BE(0);
	out.writeUInt16BE(count);
	out.writeUInt16BE(stringOffset);

	uint16_t curStrOffset = 0;
	for (const NameItem &item : items) {
		const uint16_t byteLen = (uint16_t)(SDL_strlen(item.text) * 2u);
		out.writeUInt16BE(3u);	   // Windows platformID
		out.writeUInt16BE(1u);	   // Unicode BMP encodingID
		out.writeUInt16BE(0x0409); // en-US
		out.writeUInt16BE(item.nameID);
		out.writeUInt16BE(byteLen);
		out.writeUInt16BE(curStrOffset);
		curStrOffset += byteLen;
	}

	for (const NameItem &item : items) {
		const size_t len = SDL_strlen(item.text);
		for (size_t i = 0; i < len; ++i) {
			out.writeUInt16BE((uint16_t)(uint8_t)item.text[i]);
		}
	}

	outLength = (uint32_t)out.pos() - outOffset;
}

static void buildSyntheticFontStream(const core::DynamicArray<TestFaceSpec> &specs, bool forceTtc,
									 io::BufferedReadWriteStream &out) {
	const bool isTtc = forceTtc || specs.size() > 1;
	const uint32_t numFaces = (uint32_t)specs.size();

	if (isTtc) {
		out.writeUInt32BE(makeTag('t', 't', 'c', 'f'));
		out.writeUInt32BE(0x00010000u);
		out.writeUInt32BE(numFaces);
		for (uint32_t i = 0; i < numFaces; ++i) {
			out.writeUInt32BE(0); // placeholder
		}
	}

	struct TableEntry {
		uint32_t tag;
		uint32_t offset;
		uint32_t length;
	};

	core::DynamicArray<uint32_t> faceOffsets;
	core::DynamicArray<uint32_t> dirStartOffsets;
	core::DynamicArray<core::DynamicArray<TableEntry>> faceTables;
	faceOffsets.resize(numFaces);
	dirStartOffsets.resize(numFaces);
	faceTables.resize(numFaces);

	for (uint32_t i = 0; i < numFaces; ++i) {
		const TestFaceSpec &spec = specs[i];
		faceOffsets[i] = (uint32_t)out.pos();

		core::DynamicArray<TableEntry> &tables = faceTables[i];
		tables.push_back({makeTag('c', 'm', 'a', 'p'), 0, 4});
		tables.push_back({makeTag('h', 'e', 'a', 'd'), 0, 4});
		tables.push_back({makeTag('h', 'h', 'e', 'a'), 0, 4});
		tables.push_back({makeTag('h', 'm', 't', 'x'), 0, 4});
		if (spec.useCff2) {
			tables.push_back({makeTag('C', 'F', 'F', '2'), 0, 4});
		} else if (spec.useCff) {
			tables.push_back({makeTag('C', 'F', 'F', ' '), 0, 4});
		} else {
			tables.push_back({makeTag('g', 'l', 'y', 'f'), 0, 4});
			if (!spec.omitLoca) {
				tables.push_back({makeTag('l', 'o', 'c', 'a'), 0, 4});
			}
		}
		if (spec.familyName != nullptr || spec.fullName != nullptr) {
			tables.push_back({makeTag('n', 'a', 'm', 'e'), 0, 0});
		}

		const uint32_t sfntVer = (spec.useCff || spec.useCff2) ? makeTag('O', 'T', 'T', 'O') : 0x00010000u;
		out.writeUInt32BE(sfntVer);
		out.writeUInt16BE((uint16_t)tables.size());
		out.writeUInt16BE(0);
		out.writeUInt16BE(0);
		out.writeUInt16BE(0);

		dirStartOffsets[i] = (uint32_t)out.pos();
		for (size_t t = 0; t < tables.size(); ++t) {
			out.writeUInt32BE(tables[t].tag);
			out.writeUInt32BE(0);
			out.writeUInt32BE(0);
			out.writeUInt32BE(0);
		}
	}

	for (uint32_t i = 0; i < numFaces; ++i) {
		core::DynamicArray<TableEntry> &tables = faceTables[i];
		for (size_t t = 0; t < tables.size(); ++t) {
			if (tables[t].tag == makeTag('n', 'a', 'm', 'e')) {
				writeNameTable(out, specs[i], tables[t].offset, tables[t].length);
			} else {
				tables[t].offset = (uint32_t)out.pos();
				tables[t].length = 4;
				out.writeUInt32BE(0);
			}
		}
	}

	const int64_t endPos = out.pos();
	if (isTtc) {
		out.seek(12);
		for (uint32_t i = 0; i < numFaces; ++i) {
			out.writeUInt32BE(faceOffsets[i]);
		}
	}
	for (uint32_t i = 0; i < numFaces; ++i) {
		out.seek((int64_t)dirStartOffsets[i]);
		for (const TableEntry &entry : faceTables[i]) {
			out.writeUInt32BE(entry.tag);
			out.writeUInt32BE(0);
			out.writeUInt32BE(entry.offset);
			out.writeUInt32BE(entry.length);
		}
	}
	out.seek(endPos);
}

} // namespace

TEST_F(FontResolverTest, testSelectFallbackPreferNotoSansCJK) {
	const core::DynamicArray<core::String> input = {
		"C:/Windows/Fonts/meiryo.ttc",
		"/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
		"C:/Windows/Fonts/YuGothR.ttc",
	};
	const core::DynamicArray<core::String> result = selectFallbackSystemFonts(input);
	ASSERT_EQ(3u, result.size());
	EXPECT_EQ("/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc", result[0]);
	EXPECT_EQ("C:/Windows/Fonts/meiryo.ttc", result[1]);
	EXPECT_EQ("C:/Windows/Fonts/YuGothR.ttc", result[2]);
}

TEST_F(FontResolverTest, testSelectFallbackWindowsOrder) {
	const core::DynamicArray<core::String> input = {
		"C:/Windows/Fonts/arial.ttf",
		"C:/Windows/Fonts/meiryob.ttc",
		"C:/Windows/Fonts/NotoSansJP-VF.ttf",
		"C:/Windows/Fonts/msgothic.ttc",
		"C:/Windows/Fonts/YuGothR.ttc",
		"C:/Windows/Fonts/YuGothM.ttc",
		"C:/Windows/Fonts/BIZ-UDGothicR.ttc",
		"C:/Windows/Fonts/meiryo.ttc",
	};
	const core::DynamicArray<core::String> result = selectFallbackSystemFonts(input);
	ASSERT_EQ(6u, result.size());
	EXPECT_EQ("C:/Windows/Fonts/meiryo.ttc", result[0]);
	EXPECT_EQ("C:/Windows/Fonts/BIZ-UDGothicR.ttc", result[1]);
	EXPECT_EQ("C:/Windows/Fonts/YuGothM.ttc", result[2]);
	EXPECT_EQ("C:/Windows/Fonts/YuGothR.ttc", result[3]);
	EXPECT_EQ("C:/Windows/Fonts/msgothic.ttc", result[4]);
	EXPECT_EQ("C:/Windows/Fonts/NotoSansJP-VF.ttf", result[5]);
}

TEST_F(FontResolverTest, testSelectFallbackMatchesFilenameOnly) {
	const core::DynamicArray<core::String> input = {
		"C:/meiryo.ttc/NotoSansCJK/arial.ttf",
		"/home/NotoSansCJK/meiryo.ttc/times.ttf",
		"C:/Windows/Fonts/MEIRYO.TTC",
	};
	const core::DynamicArray<core::String> result = selectFallbackSystemFonts(input);
	ASSERT_EQ(1u, result.size());
	EXPECT_EQ("C:/Windows/Fonts/MEIRYO.TTC", result[0]);
}

TEST_F(FontResolverTest, testSelectFallbackDeduplicatesAndEmpty) {
	const core::DynamicArray<core::String> emptyInput;
	EXPECT_TRUE(selectFallbackSystemFonts(emptyInput).empty());

	const core::DynamicArray<core::String> dupInput = {
		"C:/Windows/Fonts/NotoSansJP-Regular.ttf",
		"C:/Windows/Fonts/NotoSansJP-Regular.ttf",
	};
	const core::DynamicArray<core::String> result = selectFallbackSystemFonts(dupInput);
	ASSERT_EQ(1u, result.size());
	EXPECT_EQ("C:/Windows/Fonts/NotoSansJP-Regular.ttf", result[0]);
}

TEST_F(FontResolverTest, testSelectFallbackByLanguage) {
	const core::DynamicArray<core::String> osFonts = {
		"C:/Windows/Fonts/arial.ttf",
		"C:/Windows/Fonts/meiryo.ttc",
		"C:/Windows/Fonts/msyh.ttc",
		"C:/Windows/Fonts/msjh.ttc",
		"C:/Windows/Fonts/malgun.ttf",
		"/System/Library/Fonts/Hiragino Sans.ttc",
		"/System/Library/Fonts/PingFang.ttc",
		"/System/Library/Fonts/AppleSDGothicNeo.ttc",
	};

	const core::DynamicArray<core::String> jaFonts = selectFallbackSystemFonts(osFonts, "ja_JP");
	ASSERT_FALSE(jaFonts.empty());
	EXPECT_EQ("C:/Windows/Fonts/meiryo.ttc", jaFonts[0]);

	const core::DynamicArray<core::String> scFonts = selectFallbackSystemFonts(osFonts, "zh_CN");
	ASSERT_FALSE(scFonts.empty());
	EXPECT_EQ("C:/Windows/Fonts/msyh.ttc", scFonts[0]);

	const core::DynamicArray<core::String> tcFonts = selectFallbackSystemFonts(osFonts, "zh_TW");
	ASSERT_FALSE(tcFonts.empty());
	EXPECT_EQ("C:/Windows/Fonts/msjh.ttc", tcFonts[0]);

	const core::DynamicArray<core::String> koFonts = selectFallbackSystemFonts(osFonts, "ko_KR");
	ASSERT_FALSE(koFonts.empty());
	EXPECT_EQ("C:/Windows/Fonts/malgun.ttf", koFonts[0]);

	const core::DynamicArray<core::String> cjkFonts = {
		"/usr/share/fonts/opentype/noto/NotoSansCJKkr-Regular.otf",
		"/usr/share/fonts/opentype/noto/NotoSansCJKsc-Regular.otf",
		"/usr/share/fonts/opentype/noto/NotoSansCJKtc-Regular.otf",
		"/usr/share/fonts/opentype/noto/NotoSansCJKjp-Regular.otf",
	};
	EXPECT_EQ("/usr/share/fonts/opentype/noto/NotoSansCJKjp-Regular.otf",
			  selectFallbackSystemFonts(cjkFonts, "ja")[0]);
	EXPECT_EQ("/usr/share/fonts/opentype/noto/NotoSansCJKsc-Regular.otf",
			  selectFallbackSystemFonts(cjkFonts, "zh_CN")[0]);
	EXPECT_EQ("/usr/share/fonts/opentype/noto/NotoSansCJKtc-Regular.otf",
			  selectFallbackSystemFonts(cjkFonts, "zh_HK")[0]);
	EXPECT_EQ("/usr/share/fonts/opentype/noto/NotoSansCJKkr-Regular.otf",
			  selectFallbackSystemFonts(cjkFonts, "ko_KR")[0]);
}

TEST_F(FontResolverTest, testSelectFallbackLocaleRanksAboveGenericNoto) {
	const core::DynamicArray<core::String> jaInput = {
		"/usr/share/fonts/opentype/noto/NotoSansCJKsc-Regular.otf",
		"/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
		"C:/Windows/Fonts/meiryo.ttc",
	};
	const core::DynamicArray<core::String> jaResult = selectFallbackSystemFonts(jaInput, "ja_JP");
	ASSERT_EQ(3u, jaResult.size());
	EXPECT_EQ("C:/Windows/Fonts/meiryo.ttc", jaResult[0]);
	EXPECT_EQ("/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc", jaResult[1]);
	EXPECT_EQ("/usr/share/fonts/opentype/noto/NotoSansCJKsc-Regular.otf", jaResult[2]);

	const core::DynamicArray<core::String> scInput = {
		"/usr/share/fonts/opentype/noto/NotoSansCJKjp-Regular.otf",
		"/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
		"C:/Windows/Fonts/msyh.ttc",
	};
	const core::DynamicArray<core::String> scResult = selectFallbackSystemFonts(scInput, "zh_CN");
	ASSERT_EQ(3u, scResult.size());
	EXPECT_EQ("C:/Windows/Fonts/msyh.ttc", scResult[0]);
	EXPECT_EQ("/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc", scResult[1]);
	EXPECT_EQ("/usr/share/fonts/opentype/noto/NotoSansCJKjp-Regular.otf", scResult[2]);

	const core::DynamicArray<core::String> tcInput = {
		"/usr/share/fonts/opentype/noto/NotoSansCJKsc-Regular.otf",
		"/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
		"C:/Windows/Fonts/msjh.ttc",
	};
	const core::DynamicArray<core::String> tcResult = selectFallbackSystemFonts(tcInput, "zh_TW");
	ASSERT_EQ(3u, tcResult.size());
	EXPECT_EQ("C:/Windows/Fonts/msjh.ttc", tcResult[0]);
	EXPECT_EQ("/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc", tcResult[1]);
	EXPECT_EQ("/usr/share/fonts/opentype/noto/NotoSansCJKsc-Regular.otf", tcResult[2]);

	const core::DynamicArray<core::String> koInput = {
		"/usr/share/fonts/opentype/noto/NotoSansCJKjp-Regular.otf",
		"/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
		"C:/Windows/Fonts/malgun.ttf",
	};
	const core::DynamicArray<core::String> koResult = selectFallbackSystemFonts(koInput, "ko_KR");
	ASSERT_EQ(3u, koResult.size());
	EXPECT_EQ("C:/Windows/Fonts/malgun.ttf", koResult[0]);
	EXPECT_EQ("/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc", koResult[1]);
	EXPECT_EQ("/usr/share/fonts/opentype/noto/NotoSansCJKjp-Regular.otf", koResult[2]);
}

TEST_F(FontResolverTest, testInspectFontCollectionRegionalFace) {
	core::DynamicArray<TestFaceSpec> notoFaces = {
		{"Noto Sans CJK JP", "Noto Sans CJK JP Regular", true, false, false},
		{"Noto Sans CJK KR", "Noto Sans CJK KR Regular", true, false, false},
		{"Noto Sans CJK SC", "Noto Sans CJK SC Regular", true, false, false},
		{"Noto Sans CJK TC", "Noto Sans CJK TC Regular", true, false, false},
		{"Noto Sans CJK HK", "Noto Sans CJK HK Regular", true, false, false},
		{"Noto Sans Mono CJK JP", "Noto Sans Mono CJK JP Regular", true, false, false},
		{"Noto Sans Mono CJK KR", "Noto Sans Mono CJK KR Regular", true, false, false},
		{"Noto Sans Mono CJK SC", "Noto Sans Mono CJK SC Regular", true, false, false},
		{"Noto Sans Mono CJK TC", "Noto Sans Mono CJK TC Regular", true, false, false},
		{"Noto Sans Mono CJK HK", "Noto Sans Mono CJK HK Regular", true, false, false},
	};
	io::BufferedReadWriteStream notoStream;
	buildSyntheticFontStream(notoFaces, true, notoStream);
	io::MemoryReadStream notoMem(notoStream.getBuffer(), (size_t)notoStream.size());

	EXPECT_EQ(0, inspectFont(notoMem, "ja_JP").fontIndex);
	EXPECT_EQ(1, inspectFont(notoMem, "ko_KR").fontIndex);
	EXPECT_EQ(2, inspectFont(notoMem, "zh_CN").fontIndex);
	EXPECT_EQ(3, inspectFont(notoMem, "zh_TW").fontIndex);
	EXPECT_EQ(4, inspectFont(notoMem, "zh_HK").fontIndex);
	EXPECT_EQ(0, inspectFont(notoMem, "").fontIndex);

	const FontFileInfo info = inspectFont(notoMem, "zh_CN");
	EXPECT_TRUE(info.valid);
	EXPECT_TRUE(info.stbSupported);
	EXPECT_EQ(10, info.faceCount);

	core::DynamicArray<TestFaceSpec> pingFangFaces = {
		{"PingFang HK", "PingFang HK Regular", false, false, false},
		{"PingFang TC", "PingFang TC Regular", false, false, false},
		{"PingFang SC", "PingFang SC Regular", false, false, false},
		{"PingFang SC", "PingFang SC Bold", false, false, false},
	};
	io::BufferedReadWriteStream pfStream;
	buildSyntheticFontStream(pingFangFaces, true, pfStream);
	io::MemoryReadStream pfMem(pfStream.getBuffer(), (size_t)pfStream.size());

	EXPECT_EQ(2, inspectFont(pfMem, "zh_CN").fontIndex);
	EXPECT_EQ(1, inspectFont(pfMem, "zh_TW").fontIndex);
	EXPECT_EQ(0, inspectFont(pfMem, "zh_HK").fontIndex);
}

TEST_F(FontResolverTest, testInspectFontFormatCompatibility) {
	// Single CFF2 variable font (unsupported by stb_truetype)
	io::BufferedReadWriteStream cff2Stream;
	buildSyntheticFontStream({{"Noto Sans CJK VF", "Noto Sans CJK VF", false, true, false}}, false, cff2Stream);
	io::MemoryReadStream cff2Mem(cff2Stream.getBuffer(), (size_t)cff2Stream.size());
	const FontFileInfo cff2Info = inspectFont(cff2Mem, "ja_JP");
	EXPECT_TRUE(cff2Info.valid);
	EXPECT_FALSE(cff2Info.stbSupported);
	EXPECT_EQ(1, cff2Info.faceCount);

	// CFF2 TTC (like NotoSansCJK-VF.otf.ttc)
	core::DynamicArray<TestFaceSpec> cff2TtcFaces = {
		{"Noto Sans CJK JP", "Noto Sans CJK JP Regular", false, true, false},
		{"Noto Sans CJK SC", "Noto Sans CJK SC Regular", false, true, false},
		{"Noto Sans CJK TC", "Noto Sans CJK TC Regular", false, true, false},
	};
	io::BufferedReadWriteStream cff2TtcStream;
	buildSyntheticFontStream(cff2TtcFaces, true, cff2TtcStream);
	io::MemoryReadStream cff2TtcMem(cff2TtcStream.getBuffer(), (size_t)cff2TtcStream.size());
	const FontFileInfo cff2Sc = inspectFont(cff2TtcMem, "zh_CN");
	EXPECT_TRUE(cff2Sc.valid);
	EXPECT_FALSE(cff2Sc.stbSupported);
	EXPECT_EQ(1, cff2Sc.fontIndex);
	EXPECT_EQ(2, inspectFont(cff2TtcMem, "zh_TW").fontIndex);

	// CFF v1 OTF (supported by stb_truetype)
	io::BufferedReadWriteStream cff1Stream;
	buildSyntheticFontStream({{"Noto Sans CJK JP", "Noto Sans CJK JP Regular", true, false, false}}, false, cff1Stream);
	io::MemoryReadStream cff1Mem(cff1Stream.getBuffer(), (size_t)cff1Stream.size());
	const FontFileInfo cff1Info = inspectFont(cff1Mem, "ja_JP");
	EXPECT_TRUE(cff1Info.valid);
	EXPECT_TRUE(cff1Info.stbSupported);

	// TrueType TTF (glyf + loca, supported by stb_truetype)
	io::BufferedReadWriteStream ttfStream;
	buildSyntheticFontStream({{"Meiryo", "Meiryo", false, false, false}}, false, ttfStream);
	io::MemoryReadStream ttfMem(ttfStream.getBuffer(), (size_t)ttfStream.size());
	const FontFileInfo ttfInfo = inspectFont(ttfMem, "ja_JP");
	EXPECT_TRUE(ttfInfo.valid);
	EXPECT_TRUE(ttfInfo.stbSupported);

	// Corrupt / empty streams
	const uint8_t garbage[] = {0x00, 0x01, 0x02, 0x03};
	io::MemoryReadStream emptyMem(garbage, 0);
	const FontFileInfo emptyInfo = inspectFont(emptyMem);
	EXPECT_FALSE(emptyInfo.valid);
	EXPECT_FALSE(emptyInfo.stbSupported);

	io::MemoryReadStream badMem(garbage, sizeof(garbage));
	const FontFileInfo badInfo = inspectFont(badMem);
	EXPECT_FALSE(badInfo.valid);
	EXPECT_FALSE(badInfo.stbSupported);
}

#ifdef _WIN32
TEST_F(FontResolverTest, testLoadSystemJapaneseFontOnWindows) {
	const core::DynamicArray<core::String> &systemFonts = findSystemFonts();
	ASSERT_FALSE(systemFonts.empty());
	for (const core::String &fontPath : systemFonts) {
		EXPECT_EQ(core::String::npos, fontPath.find("\\")) << fontPath.c_str();
	}
	const core::DynamicArray<core::String> &fallbackFonts = selectFallbackSystemFonts(systemFonts, "ja_JP");
	ASSERT_FALSE(fallbackFonts.empty());

	ImGuiContext *ctx = ImGui::CreateContext();
	ASSERT_NE(ctx, nullptr);
	ImGuiIO &io = ImGui::GetIO();
	ImFont *baseFont = io.Fonts->AddFontDefaultVector();
	ASSERT_NE(baseFont, nullptr);

	bool loaded = false;
	for (const core::String &fontPath : fallbackFonts) {
		const FontFileInfo fontInfo = inspectFontFile(fontPath, "ja_JP");
		if (!fontInfo.valid || !fontInfo.stbSupported) {
			continue;
		}
		ImFontConfig fontCfg;
		fontCfg.MergeMode = true;
		fontCfg.FontNo = fontInfo.fontIndex;
		fontCfg.Flags |= ImFontFlags_NoLoadError;
		if (io.Fonts->AddFontFromFileTTF(fontPath.c_str(), 0.0f, &fontCfg) != nullptr) {
			loaded = true;
			break;
		}
	}
	EXPECT_TRUE(loaded);
	io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
	ImFontAtlasBuildMain(io.Fonts);
	ASSERT_NE(io.Fonts->TexData, nullptr);
	EXPECT_GT(io.Fonts->TexData->Width, 0);
	EXPECT_GT(io.Fonts->TexData->Height, 0);
	EXPECT_TRUE(baseFont->IsGlyphInFont(0x3042)); // Hiragana A
	EXPECT_TRUE(baseFont->IsGlyphInFont(0x6F22)); // Kanji Kan
	ImFontBaked *baked = baseFont->GetFontBaked(14.0f);
	ASSERT_NE(baked, nullptr);
	EXPECT_NE(baked->FindGlyphNoFallback(0x3042), nullptr);
	EXPECT_NE(baked->FindGlyphNoFallback(0x6F22), nullptr);
	ImGui::DestroyContext(ctx);
}
#endif

} // namespace font
} // namespace ui
