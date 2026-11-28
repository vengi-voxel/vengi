/**
 * @file
 */

#include "ui/font/FontResolver.h"
#include "core/Algorithm.h"
#include "core/ArrayLength.h"
#include "core/SharedPtr.h"
#include "core/StringUtil.h"
#include "io/File.h"
#include "io/FileStream.h"
#include "io/Stream.h"

namespace ui {
namespace font {

static void appendMatchingFonts(const core::DynamicArray<core::String> &systemFonts, const char *const *patterns,
								int count, core::DynamicArray<core::String> &results) {
	for (int i = 0; i < count; ++i) {
		const char *pattern = patterns[i];
		for (const core::String &fontPath : systemFonts) {
			if (fontPath.empty()) {
				continue;
			}
			const core::String filename = core::string::extractFilenameWithExtension(fontPath);
			if (!core::string::icontains(filename, pattern)) {
				continue;
			}
			if (core::find(results.begin(), results.end(), fontPath) == results.end()) {
				results.push_back(fontPath);
			}
		}
	}
}

static bool isLanguagePrefix(const core::String &lang, const char *code) {
	if (lang == code) {
		return true;
	}
	const core::String underscorePrefix = core::String::format("%s_", code);
	const core::String dashPrefix = core::String::format("%s-", code);
	return core::string::startsWith(lang, underscorePrefix.c_str()) ||
		   core::string::startsWith(lang, dashPrefix.c_str());
}

enum class TargetRegion { None, JP, SC, TC, HK, KR };

static TargetRegion targetRegionFromLanguage(const core::String &language) {
	const core::String lang = language.toLower();
	if (isLanguagePrefix(lang, "ja")) {
		return TargetRegion::JP;
	}
	if (isLanguagePrefix(lang, "zh")) {
		if (core::string::contains(lang, "hk") || core::string::contains(lang, "mo")) {
			return TargetRegion::HK;
		}
		if (core::string::contains(lang, "tw") || core::string::contains(lang, "hant")) {
			return TargetRegion::TC;
		}
		return TargetRegion::SC;
	}
	if (isLanguagePrefix(lang, "ko")) {
		return TargetRegion::KR;
	}
	return TargetRegion::None;
}

core::DynamicArray<core::String> selectFallbackSystemFonts(const core::DynamicArray<core::String> &systemFonts,
														   const core::String &language) {
	static const char *jaPatterns[] = {
		"NotoSansCJKjp",
		"NotoSansJP-Regular",
		"meiryo.ttc",
		"BIZ-UDGothicR.ttc",
		"YuGothM.ttc",
		"YuGothR.ttc",
		"msgothic.ttc",
		"Hiragino Sans",
		"Hiragino Kaku Gothic",
		"NotoSansJP",
	};
	static const char *jaFallback[] = {
		"NotoSansCJKsc",
		"NotoSansCJKtc",
		"NotoSansCJKhk",
		"NotoSansCJKkr",
		"msyh.ttc",
		"msjh.ttc",
		"malgun.ttf",
		"PingFang",
		"AppleSDGothicNeo",
	};

	static const char *hkPatterns[] = {
		"NotoSansCJKhk",
		"NotoSansHK-Regular",
		"NotoSansCJKtc",
		"NotoSansTC-Regular",
		"msjh.ttc",
		"mingliu.ttc",
		"PingFang",
		"NotoSansHK",
		"NotoSansTC",
	};
	static const char *hkFallback[] = {
		"NotoSansCJKsc",
		"NotoSansCJKjp",
		"NotoSansCJKkr",
		"msyh.ttc",
		"meiryo.ttc",
		"YuGothM.ttc",
		"YuGothR.ttc",
		"malgun.ttf",
		"Hiragino Sans",
		"AppleSDGothicNeo",
	};

	static const char *tcPatterns[] = {
		"NotoSansCJKtc",
		"NotoSansTC-Regular",
		"msjh.ttc",
		"mingliu.ttc",
		"PingFang",
		"NotoSansTC",
		"NotoSansCJKhk",
	};
	static const char *tcFallback[] = {
		"NotoSansCJKsc",
		"NotoSansCJKjp",
		"NotoSansCJKkr",
		"msyh.ttc",
		"meiryo.ttc",
		"YuGothM.ttc",
		"YuGothR.ttc",
		"malgun.ttf",
		"Hiragino Sans",
		"AppleSDGothicNeo",
	};

	static const char *scPatterns[] = {
		"NotoSansCJKsc",
		"NotoSansSC-Regular",
		"msyh.ttc",
		"simhei.ttf",
		"simsun.ttc",
		"PingFang",
		"NotoSansSC",
	};
	static const char *scFallback[] = {
		"NotoSansCJKtc",
		"NotoSansCJKhk",
		"NotoSansCJKjp",
		"NotoSansCJKkr",
		"msjh.ttc",
		"meiryo.ttc",
		"YuGothM.ttc",
		"YuGothR.ttc",
		"malgun.ttf",
		"Hiragino Sans",
		"AppleSDGothicNeo",
	};

	static const char *koPatterns[] = {
		"NotoSansCJKkr",
		"NotoSansKR-Regular",
		"malgun.ttf",
		"gulim.ttc",
		"AppleSDGothicNeo",
		"NotoSansKR",
	};
	static const char *koFallback[] = {
		"NotoSansCJKjp",
		"NotoSansCJKsc",
		"NotoSansCJKtc",
		"meiryo.ttc",
		"YuGothM.ttc",
		"YuGothR.ttc",
		"msyh.ttc",
		"msjh.ttc",
		"Hiragino Sans",
		"PingFang",
	};

	static const char *genericNotoPatterns[] = {
		"NotoSansCJK-",
		"NotoSerifCJK-",
	};

	static const char *defaultPatterns[] = {
		"NotoSansCJK-",
		"NotoSerifCJK-",
		"NotoSansCJKjp",
		"NotoSansJP-Regular",
		"meiryo.ttc",
		"BIZ-UDGothicR.ttc",
		"YuGothM.ttc",
		"YuGothR.ttc",
		"msgothic.ttc",
		"NotoSansJP",
		"msyh.ttc",
		"msjh.ttc",
		"malgun.ttf",
		"Hiragino Sans",
		"Hiragino Kaku Gothic",
		"PingFang",
		"AppleSDGothicNeo",
		"NotoSansCJK",
	};

	core::DynamicArray<core::String> results;
	const TargetRegion region = targetRegionFromLanguage(language);

	switch (region) {
	case TargetRegion::JP:
		appendMatchingFonts(systemFonts, jaPatterns, lengthof(jaPatterns), results);
		appendMatchingFonts(systemFonts, genericNotoPatterns, lengthof(genericNotoPatterns), results);
		appendMatchingFonts(systemFonts, jaFallback, lengthof(jaFallback), results);
		break;
	case TargetRegion::HK:
		appendMatchingFonts(systemFonts, hkPatterns, lengthof(hkPatterns), results);
		appendMatchingFonts(systemFonts, genericNotoPatterns, lengthof(genericNotoPatterns), results);
		appendMatchingFonts(systemFonts, hkFallback, lengthof(hkFallback), results);
		break;
	case TargetRegion::TC:
		appendMatchingFonts(systemFonts, tcPatterns, lengthof(tcPatterns), results);
		appendMatchingFonts(systemFonts, genericNotoPatterns, lengthof(genericNotoPatterns), results);
		appendMatchingFonts(systemFonts, tcFallback, lengthof(tcFallback), results);
		break;
	case TargetRegion::SC:
		appendMatchingFonts(systemFonts, scPatterns, lengthof(scPatterns), results);
		appendMatchingFonts(systemFonts, genericNotoPatterns, lengthof(genericNotoPatterns), results);
		appendMatchingFonts(systemFonts, scFallback, lengthof(scFallback), results);
		break;
	case TargetRegion::KR:
		appendMatchingFonts(systemFonts, koPatterns, lengthof(koPatterns), results);
		appendMatchingFonts(systemFonts, genericNotoPatterns, lengthof(genericNotoPatterns), results);
		appendMatchingFonts(systemFonts, koFallback, lengthof(koFallback), results);
		break;
	case TargetRegion::None:
	default:
		appendMatchingFonts(systemFonts, defaultPatterns, lengthof(defaultPatterns), results);
		break;
	}

	return results;
}

static constexpr uint32_t fontTag(char a, char b, char c, char d) {
	return ((uint32_t)(uint8_t)a << 24) | ((uint32_t)(uint8_t)b << 16) | ((uint32_t)(uint8_t)c << 8) |
		   (uint32_t)(uint8_t)d;
}

struct ParsedFace {
	bool valid = false;
	bool stbSupported = false;
	uint32_t nameOffset = 0;
	uint32_t nameLength = 0;
};

struct NameRecordEntry {
	uint16_t platformID = 0;
	uint16_t encodingID = 0;
	uint16_t nameID = 0;
	uint16_t length = 0;
	uint16_t offset = 0;
};

static bool isSupportedSfntVersion(uint32_t version) {
	return version == 0x00010000u || version == fontTag('t', 'r', 'u', 'e') ||
		   version == fontTag('t', 'y', 'p', '1') || version == fontTag('O', 'T', 'T', 'O') || version == 0x31000000u;
}

static bool parseFaceTables(io::SeekableReadStream &stream, uint32_t faceOffset, int64_t streamSize, ParsedFace &face) {
	if ((uint64_t)faceOffset + 12u > (uint64_t)streamSize) {
		return false;
	}
	if (stream.seek((int64_t)faceOffset) < 0) {
		return false;
	}

	uint32_t sfntVersion = 0;
	uint16_t numTables = 0;
	if (stream.readUInt32BE(sfntVersion) != 0 || stream.readUInt16BE(numTables) != 0) {
		return false;
	}
	if (!isSupportedSfntVersion(sfntVersion) || numTables == 0 || numTables > 512) {
		return false;
	}
	if (stream.skip(6) < 0) {
		return false;
	}
	if ((uint64_t)faceOffset + 12u + (uint64_t)numTables * 16u > (uint64_t)streamSize) {
		return false;
	}

	bool hasCmap = false;
	bool hasHead = false;
	bool hasHhea = false;
	bool hasHmtx = false;
	bool hasGlyf = false;
	bool hasLoca = false;
	bool hasCff = false;
	bool hasCff2 = false;

	const uint32_t tagCmap = fontTag('c', 'm', 'a', 'p');
	const uint32_t tagHead = fontTag('h', 'e', 'a', 'd');
	const uint32_t tagHhea = fontTag('h', 'h', 'e', 'a');
	const uint32_t tagHmtx = fontTag('h', 'm', 't', 'x');
	const uint32_t tagGlyf = fontTag('g', 'l', 'y', 'f');
	const uint32_t tagLoca = fontTag('l', 'o', 'c', 'a');
	const uint32_t tagCff = fontTag('C', 'F', 'F', ' ');
	const uint32_t tagCff2 = fontTag('C', 'F', 'F', '2');
	const uint32_t tagName = fontTag('n', 'a', 'm', 'e');

	for (uint16_t i = 0; i < numTables; ++i) {
		uint32_t tag = 0;
		uint32_t checksum = 0;
		uint32_t offset = 0;
		uint32_t length = 0;
		if (stream.readUInt32BE(tag) != 0 || stream.readUInt32BE(checksum) != 0 ||
			stream.readUInt32BE(offset) != 0 || stream.readUInt32BE(length) != 0) {
			return false;
		}
		if ((uint64_t)offset + (uint64_t)length > (uint64_t)streamSize) {
			return false;
		}

		if (tag == tagCmap) {
			hasCmap = true;
		} else if (tag == tagHead) {
			hasHead = true;
		} else if (tag == tagHhea) {
			hasHhea = true;
		} else if (tag == tagHmtx) {
			hasHmtx = true;
		} else if (tag == tagGlyf) {
			hasGlyf = true;
		} else if (tag == tagLoca) {
			hasLoca = true;
		} else if (tag == tagCff) {
			hasCff = true;
		} else if (tag == tagCff2) {
			hasCff2 = true;
		} else if (tag == tagName) {
			face.nameOffset = offset;
			face.nameLength = length;
		}
	}

	const bool hasRequired = hasCmap && hasHead && hasHhea && hasHmtx;
	face.stbSupported = hasRequired && ((hasGlyf && hasLoca) || hasCff);
	face.valid = face.stbSupported || (hasRequired && hasCff2);
	return face.valid;
}

static void readFaceNames(io::SeekableReadStream &stream, const ParsedFace &face, int64_t streamSize,
						  core::DynamicArray<core::String> &names) {
	if (face.nameOffset == 0 || face.nameLength < 6) {
		return;
	}
	const uint64_t tableEnd = (uint64_t)face.nameOffset + (uint64_t)face.nameLength;
	if (tableEnd > (uint64_t)streamSize) {
		return;
	}
	if (stream.seek((int64_t)face.nameOffset) < 0) {
		return;
	}

	uint16_t format = 0;
	uint16_t count = 0;
	uint16_t stringOffset = 0;
	if (stream.readUInt16BE(format) != 0 || stream.readUInt16BE(count) != 0 ||
		stream.readUInt16BE(stringOffset) != 0) {
		return;
	}
	if (format > 1 || count == 0 || count > 2048) {
		return;
	}
	if (6u + (uint64_t)count * 12u > (uint64_t)face.nameLength) {
		return;
	}
	if ((uint64_t)stringOffset > (uint64_t)face.nameLength) {
		return;
	}

	core::DynamicArray<NameRecordEntry> records;
	records.reserve(count);
	for (uint16_t i = 0; i < count; ++i) {
		NameRecordEntry entry;
		uint16_t languageID = 0;
		if (stream.readUInt16BE(entry.platformID) != 0 || stream.readUInt16BE(entry.encodingID) != 0 ||
			stream.readUInt16BE(languageID) != 0 || stream.readUInt16BE(entry.nameID) != 0 ||
			stream.readUInt16BE(entry.length) != 0 || stream.readUInt16BE(entry.offset) != 0) {
			return;
		}
		if (entry.nameID != 1 && entry.nameID != 4 && entry.nameID != 6 && entry.nameID != 16) {
			continue;
		}
		if (entry.platformID != 0 && entry.platformID != 1 && entry.platformID != 3) {
			continue;
		}
		records.push_back(entry);
	}

	const uint64_t storageBase = (uint64_t)face.nameOffset + (uint64_t)stringOffset;
	for (const NameRecordEntry &entry : records) {
		if (entry.length == 0) {
			continue;
		}
		const uint64_t strStart = storageBase + (uint64_t)entry.offset;
		if (strStart + (uint64_t)entry.length > tableEnd) {
			continue;
		}
		if (stream.seek((int64_t)strStart) < 0) {
			continue;
		}

		core::String extracted;
		if (entry.platformID == 1) {
			const uint16_t readLen = entry.length > 256 ? 256 : entry.length;
			extracted.reserve(readLen);
			for (uint16_t j = 0; j < readLen; ++j) {
				uint8_t ch = 0;
				if (stream.readUInt8(ch) != 0) {
					break;
				}
				if (ch >= 0x20 && ch <= 0x7E) {
					extracted += (char)ch;
				}
			}
		} else {
			const uint16_t codeUnits = entry.length / 2;
			const uint16_t readUnits = codeUnits > 256 ? 256 : codeUnits;
			extracted.reserve(readUnits);
			for (uint16_t j = 0; j < readUnits; ++j) {
				uint16_t ch = 0;
				if (stream.readUInt16BE(ch) != 0) {
					break;
				}
				if (ch >= 0x20 && ch <= 0x7E) {
					extracted += (char)ch;
				}
			}
		}

		if (!extracted.empty()) {
			names.push_back(extracted.toLower());
		}
	}
}

static bool containsRegionToken(const core::String &nameLower, const char *token) {
	const size_t tokenLen = SDL_strlen(token);
	if (tokenLen == 0) {
		return false;
	}
	size_t pos = 0;
	while ((pos = nameLower.find(token, pos)) != core::String::npos) {
		const bool leftOk = (pos == 0) || !core::string::isAlphaNum(nameLower[pos - 1]);
		const size_t rightIdx = pos + tokenLen;
		const bool rightOk = (rightIdx >= nameLower.size()) || !core::string::isAlphaNum(nameLower[rightIdx]);
		if (leftOk && rightOk) {
			return true;
		}
		pos += 1;
	}
	return false;
}

static bool matchesRegionName(const core::String &nameLower, TargetRegion region) {
	switch (region) {
	case TargetRegion::JP:
		return core::string::contains(nameLower, "cjkjp") || core::string::contains(nameLower, "cjk jp") ||
			   containsRegionToken(nameLower, "jp") || core::string::contains(nameLower, "japanese");
	case TargetRegion::SC:
		return core::string::contains(nameLower, "cjksc") || core::string::contains(nameLower, "cjk sc") ||
			   containsRegionToken(nameLower, "sc") || core::string::contains(nameLower, "simplified");
	case TargetRegion::TC:
		return core::string::contains(nameLower, "cjktc") || core::string::contains(nameLower, "cjk tc") ||
			   containsRegionToken(nameLower, "tc") || core::string::contains(nameLower, "traditional");
	case TargetRegion::HK:
		return core::string::contains(nameLower, "cjkhk") || core::string::contains(nameLower, "cjk hk") ||
			   containsRegionToken(nameLower, "hk");
	case TargetRegion::KR:
		return core::string::contains(nameLower, "cjkkr") || core::string::contains(nameLower, "cjk kr") ||
			   containsRegionToken(nameLower, "kr") || core::string::contains(nameLower, "korean");
	case TargetRegion::None:
	default:
		return false;
	}
}

static int scoreFaceForRegion(const core::DynamicArray<core::String> &names, TargetRegion region, bool &matchedRegion) {
	matchedRegion = false;
	if (region == TargetRegion::None) {
		return 0;
	}

	int regionScore = 0;
	bool isMono = false;
	bool isRegular = false;
	bool isItalic = false;
	bool isNonRegularWeight = false;

	for (const core::String &name : names) {
		if (matchesRegionName(name, region)) {
			if (regionScore < 100) {
				regionScore = 100;
			}
		} else if (region == TargetRegion::HK && matchesRegionName(name, TargetRegion::TC)) {
			if (regionScore < 80) {
				regionScore = 80;
			}
		}

		if (containsRegionToken(name, "mono")) {
			isMono = true;
		}
		if (containsRegionToken(name, "regular")) {
			isRegular = true;
		}
		if (containsRegionToken(name, "italic") || containsRegionToken(name, "oblique")) {
			isItalic = true;
		}
		if (containsRegionToken(name, "bold") || containsRegionToken(name, "black") ||
			containsRegionToken(name, "heavy") || containsRegionToken(name, "thin") ||
			containsRegionToken(name, "ultralight") || containsRegionToken(name, "light") ||
			containsRegionToken(name, "semibold") || containsRegionToken(name, "medium")) {
			isNonRegularWeight = true;
		}
	}

	if (regionScore == 0) {
		return 0;
	}

	matchedRegion = true;
	int score = regionScore;
	if (isMono) {
		score -= 20;
	}
	if (isRegular) {
		score += 10;
	}
	if (isItalic) {
		score -= 15;
	}
	if (isNonRegularWeight) {
		score -= 5;
	}
	return score;
}

FontFileInfo inspectFont(io::SeekableReadStream &stream, const core::String &language) {
	FontFileInfo info;
	const int64_t streamSize = stream.size();
	if (streamSize < 12) {
		return info;
	}
	if (stream.seek(0) < 0) {
		return info;
	}

	uint32_t headerTag = 0;
	if (stream.readUInt32BE(headerTag) != 0) {
		return info;
	}

	core::DynamicArray<uint32_t> faceOffsets;
	if (headerTag == fontTag('t', 't', 'c', 'f')) {
		uint32_t ttcVersion = 0;
		uint32_t numFonts = 0;
		if (stream.readUInt32BE(ttcVersion) != 0 || stream.readUInt32BE(numFonts) != 0) {
			return info;
		}
		if (ttcVersion != 0x00010000u && ttcVersion != 0x00020000u) {
			return info;
		}
		if (numFonts == 0 || numFonts > 1024) {
			return info;
		}
		if (12u + (uint64_t)numFonts * 4u > (uint64_t)streamSize) {
			return info;
		}
		faceOffsets.reserve(numFonts);
		for (uint32_t i = 0; i < numFonts; ++i) {
			uint32_t offset = 0;
			if (stream.readUInt32BE(offset) != 0) {
				return info;
			}
			if ((uint64_t)offset >= (uint64_t)streamSize) {
				return info;
			}
			faceOffsets.push_back(offset);
		}
	} else if (isSupportedSfntVersion(headerTag)) {
		faceOffsets.push_back(0);
	} else {
		return info;
	}

	core::DynamicArray<ParsedFace> faces;
	faces.resize(faceOffsets.size());
	int firstValidIndex = -1;
	for (size_t i = 0; i < faceOffsets.size(); ++i) {
		if (parseFaceTables(stream, faceOffsets[i], streamSize, faces[i]) && firstValidIndex < 0) {
			firstValidIndex = (int)i;
		}
	}
	if (firstValidIndex < 0) {
		return info;
	}

	info.faceCount = (int)faces.size();
	int selectedIndex = firstValidIndex;

	const TargetRegion region = targetRegionFromLanguage(language);
	if (faces.size() > 1 && region != TargetRegion::None) {
		int bestScore = 0;
		bool anyRegionMatch = false;
		for (size_t i = 0; i < faces.size(); ++i) {
			if (!faces[i].valid) {
				continue;
			}
			core::DynamicArray<core::String> names;
			readFaceNames(stream, faces[i], streamSize, names);
			bool matchedRegion = false;
			const int score = scoreFaceForRegion(names, region, matchedRegion);
			if (!matchedRegion) {
				continue;
			}
			if (!anyRegionMatch || score > bestScore) {
				anyRegionMatch = true;
				bestScore = score;
				selectedIndex = (int)i;
			}
		}
	}

	info.fontIndex = selectedIndex;
	info.valid = faces[selectedIndex].valid;
	info.stbSupported = faces[selectedIndex].stbSupported;
	return info;
}

FontFileInfo inspectFontFile(const core::String &fontPath, const core::String &language) {
	if (fontPath.empty()) {
		return FontFileInfo{};
	}
	const io::FilePtr &file = core::make_shared<io::File>(fontPath, io::FileMode::SysRead);
	if (!file || !file->exists()) {
		return FontFileInfo{};
	}
	io::FileStream stream(file);
	if (!stream.valid()) {
		return FontFileInfo{};
	}
	return inspectFont(stream, language);
}

} // namespace font
} // namespace ui
