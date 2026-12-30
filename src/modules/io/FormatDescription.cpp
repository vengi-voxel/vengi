/**
 * @file
 */

#include "FormatDescription.h"
#include "core/Algorithm.h"
#include "core/Alphanumeric.h"
#include "core/FourCC.h"
#include "core/Log.h"
#include "core/String.h"
#include "core/StringUtil.h"
#include "core/StandardLib.h"
#include "io/BufferedReadWriteStream.h"

namespace io {

namespace format {

void writeJson(io::WriteStream &stream, const io::FormatDescription *desc, const core::StringMap<uint32_t> &flags) {
	const io::FormatDescription *first = desc;
	for (; desc->valid(); ++desc) {
		if (desc != first) {
			stream.writeString(",", false);
		}
		stream.writeString("{", false);
		stream.writeStringFormat(false, "\"name\":\"%s\",", desc->name.c_str());
		stream.writeString("\"extensions\":[", false);
		for (size_t i = 0; i < desc->exts.size(); ++i) {
			if (i > 0) {
				stream.writeString(",", false);
			}
			stream.writeStringFormat(false, "\"%s\"", desc->exts[i].c_str());
		}
		stream.writeString("]", false);
		for (const auto &entry : flags) {
			if (desc->flags & entry->second) {
				stream.writeStringFormat(false, ",\"%s\":true", entry->first.c_str());
			}
		}
		stream.writeString("}", false);
	}
}

void printJson(const io::FormatDescription *desc, const core::StringMap<uint32_t> &flags) {
	BufferedReadWriteStream stream;
	writeJson(stream, desc, flags);
	if (!stream.writeUInt8('\0')) {
		return;
	}
	Log::printf("%s\n", stream.getBuffer());
}

FormatDescription png() {
	return {"Portable Network Graphics", "image/png", {"png"}, {"\x89PNG"}, FORMAT_FLAG_SAVE};
}

FormatDescription gif() {
	return {"Graphics Interchange Format", "image/gif", {"gif"}, {}, 0u};
}

FormatDescription avi() {
	return {"Audio Video Interleave", "video/avi", {"avi"}, {"RIFF"}, 0u};
}

FormatDescription mpeg() {
	return {"MPEG-2 Video", "video/mpeg", {"mpeg", "mpeg2", "mpg"}, {"\x00\x00\x01\xBA"}, 0u};
}

const FormatDescription *audio() {
	// RIFF alone also matches AVI and other containers.
	static thread_local const FormatDescription desc[] = {
		{"Waveform Audio", "audio/wav", {"wav"}, {}, 0u},
		{"Ogg Vorbis", "audio/ogg", {"ogg", "oga"}, {"OggS"}, 0u},
		FormatDescription::END
	};
	return desc;
}

const FormatDescription *videos() {
	// clang-format: off
	static thread_local FormatDescription desc[] = {
		avi(),
		mpeg(),
		gif(), // more or less - used in the capture tool
		FormatDescription::END
	};
	// clang-format: on
	return desc;
}

const FormatDescription *images() {
	// clang-format: off
	static thread_local FormatDescription desc[] = {
		png(),
		{"JPEG", "image/jpeg", {"jpeg", "jpg"}, {}, FORMAT_FLAG_SAVE},
		{"Targa image file", "image/tga", {"tga"}, {}, 0u},
		{"DDS", "image/dds", {"dds"}, {}, 0u},
		{"PKM", "image/grafx2", {"pkm"}, {}, 0u},
		{"PVR", "image/pvrTexture", {"pvr"}, {}, 0u},
		{"Bitmap", "image/bmp", {"bmp"}, {}, 0u},
		{"Photoshop", "image/vnd.adobe.photoshop", {"psd"}, {}, 0u},
		gif(),
		{"Radiance rgbE", "image/vnd.radiance", {"hdr"}, {}, 0u},
		{"Softimage PIC", "image/softimage", {"pic"}, {}, 0u},
		{"Portable Anymap", "image/x-portable-anymap", {"pnm"}, {}, 0u},
		FormatDescription::END
	};
	// clang-format: on
	return desc;
}

const FormatDescription *fonts() {
	// clang-format: off
	static thread_local FormatDescription desc[] = {
		{"TrueType Font", "font/ttf", {"ttf"}, {}, 0u},
		{"OpenType Font", "font/otf", {"otf"}, {}, 0u},
		FormatDescription::END
	};
	// clang-format: on
	return desc;
}

const FormatDescription *lua() {
	// clang-format: off
	static thread_local FormatDescription desc[] = {
		{"LUA script", "application/x-lua", {"lua"}, {}, 0u},
		FormatDescription::END
	};
	// clang-format: on
	return desc;
}

} // namespace format

const FormatDescription FormatDescription::END = {"", "", {}, {}, 0u};

namespace {

// RFC 6838 restricted-name: letters, digits and hyphens. Separators in the
// format name become a single hyphen. Apostrophes and other punctuation are
// dropped so names like "Ken's Voxel Octree" stay a valid subtype.
core::String formatNameSubtype(const core::String &formatName) {
	const core::String lname = formatName.toLower();
	core::String subtype;
	subtype.reserve(lname.size());
	bool pendingHyphen = false;
	for (size_t i = 0; i < lname.size(); ++i) {
		const unsigned char c = (unsigned char)lname[i];
		if (core::string::isAlphaNum(c)) {
			if (pendingHyphen && !subtype.empty()) {
				subtype += '-';
			}
			pendingHyphen = false;
			subtype += (char)c;
		} else if (c == ' ' || c == ':' || c == '.' || c == '/' || c == '-' || c == '_') {
			pendingHyphen = true;
		}
	}
	return subtype;
}

} // namespace

bool isSharedSystemMime(const core::String &mime) {
	return mime == "image/png" || mime == "image/jpeg" || mime == "image/gif" || mime == "image/webp" ||
		   mime == "text/plain" || mime == "text/csv" || mime == "application/xml" || mime == "application/json" ||
		   mime == "application/zip" || mime == "application/octet-stream";
}

core::String FormatDescription::mimeType() const {
	if (!mimetype.empty()) {
		const size_t sep = mimetype.find(";");
		if (sep != core::String::npos && sep > 0) {
			return mimetype.substr(0, sep);
		}
		if (sep != 0) {
			return mimetype;
		}
	}
	const core::String subtype = formatNameSubtype(name);
	if (subtype.empty()) {
		return "application/octet-stream";
	}
	return core::String::format("application/x-%s", subtype.c_str());
}

core::DynamicArray<core::String> FormatDescription::mimeTypes() const {
	core::DynamicArray<core::String> result;
	if (!mimetype.empty()) {
		core::DynamicArray<core::String> parts;
		core::string::splitString(mimetype, parts, ";");
		for (const core::String &part : parts) {
			const core::String trimmed = part.trim();
			if (!trimmed.empty()) {
				result.push_back(trimmed);
			}
		}
	}
	if (result.empty()) {
		result.push_back(mimeType());
	}
	return result;
}

core::String FormatDescription::uti(const core::String &prefix) const {
	core::String subtype;
	const core::String mime = mimeType();
	if (core::string::startsWith(mime, "application/x-")) {
		subtype = mime.substr(14);
	} else if (!isSharedSystemMime(mime) && core::string::startsWith(mime, "image/")) {
		subtype = mime.substr(6);
	} else if (!isSharedSystemMime(mime) && core::string::startsWith(mime, "application/")) {
		subtype = mime.substr(12);
	}
	if (subtype.empty()) {
		subtype = formatNameSubtype(name);
	}
	if (subtype.empty()) {
		subtype = "unknown";
	}
	return core::String::format("%s.%s", prefix.c_str(), subtype.c_str());
}

core::String FormatDescription::mainExtension(bool includeDot) const {
	if (exts.empty()) {
		return core::String::Empty;
	}
	if (!includeDot) {
		return exts[0];
	}
	return "." + exts[0];
}

bool FormatDescription::matchesExtension(const core::String &fileExt) const {
	core::String lowerExt = fileExt.toLower();
	if (lowerExt.first() == '.') {
		lowerExt = lowerExt.substr(1);
	}
	for (const core::String &ext : exts) {
		if (lowerExt == ext) {
			return true;
		}
	}
	return false;
}

bool FormatDescription::operator<(const FormatDescription &rhs) const {
	return core_strcasecmp(name.c_str(), rhs.name.c_str()) < 0;
}

bool FormatDescription::operator>(const FormatDescription &rhs) const {
	return core_strcasecmp(name.c_str(), rhs.name.c_str()) > 0;
}

core::String FormatDescription::wildCard() const {
	core::String pattern;
	for (size_t i = 0; i < exts.size(); ++i) {
		if (i > 0) {
			pattern.append(",");
		}
		pattern += "*.";
		pattern += exts[i];
	}
	return pattern;
}

void FileDescription::set(const core::String &s, const io::FormatDescription *f) {
	if (f != nullptr) {
		desc = *f;
	} else {
		desc = {};
	}
	name = s;
}

void FileDescription::clear() {
	name = "";
	desc = {};
}

static core::String matchingExtension(const core::String &lowerFilename, const FormatDescription &desc) {
	core::String match;
	for (const core::String &ext : desc.exts) {
		if (ext.size() > match.size() && core::string::endsWith(lowerFilename, "." + ext)) {
			match = ext;
		}
	}
	return match;
}

core::String getFormatExtension(const core::String &filename, const io::FormatDescription *descriptions) {
	const core::String lowerFilename = core::string::extractFilenameWithExtension(filename).toLower();
	core::String match;
	for (const io::FormatDescription *desc = descriptions; desc->valid(); ++desc) {
		const core::String ext = matchingExtension(lowerFilename, *desc);
		if (ext.size() > match.size()) {
			match = ext;
		}
	}
	return match;
}

bool isA(const core::String &file, const io::FormatDescription *desc) {
	return !getFormatExtension(file, desc).empty();
}

bool isA(const core::String &file, const FormatDescription &desc) {
	return desc.valid() && !matchingExtension(file.toLower(), desc).empty();
}

bool isImage(const core::String &file) {
	return isA(file, io::format::images());
}

void createGroupPatterns(const FormatDescription *inputDesc, core::DynamicArray<io::FormatDescription> &groups) {
	core::DynamicArray<io::FormatDescription> descs;
	for (; inputDesc->valid(); ++inputDesc) {
		descs.emplace_back(*inputDesc);
	}
	core::sort(descs.begin(), descs.end(), core::Less<io::FormatDescription>());
	core::DynamicArray<io::FormatDescription> temp;
	core::String lastName;
	for (const io::FormatDescription &desc : descs) {
		core::String firstWord = desc.name;
		auto iter = firstWord.find_first_of(" ");
		if (iter != core::String::npos) {
			firstWord = firstWord.substr(0, iter);
		}
		if (lastName != firstWord) {
			if (temp.size() >= 2) {
				io::FormatDescriptionExtensions exts{};
				uint32_t flags = FORMAT_FLAG_GROUP;
				for (const io::FormatDescription &tmpDesc : temp) {
					for (const core::String &ext : tmpDesc.exts) {
						exts.push_back(ext);
					}
					flags |= tmpDesc.flags;
				}
				const io::FormatDescription val{lastName, "", exts, {}, flags};
				groups.push_back(val);
			}
			lastName = firstWord;
			temp.clear();
		}
		temp.push_back(desc);
	}
	if (temp.size() >= 2) {
		io::FormatDescriptionExtensions exts{};
		uint32_t flags = FORMAT_FLAG_GROUP;
		for (const io::FormatDescription &tmpDesc : temp) {
			for (const core::String &ext : tmpDesc.exts) {
				exts.push_back(ext);
			}
			flags |= tmpDesc.flags;
		}
		const io::FormatDescription val{lastName, "", exts, {}, flags};
		groups.push_back(val);
	}
}

core::String convertToFilePattern(const FormatDescription &desc) {
	core::String pattern;
	bool showName = false;
	if (!desc.name.empty()) {
		pattern += desc.name;
		if (!desc.exts.empty()) {
			pattern.append(" (");
			showName = true;
		}
	}
	pattern += desc.wildCard();
	if (showName) {
		pattern.append(")");
	}
	return pattern;
}

core::String convertToAllFilePattern(const FormatDescription *desc) {
	core::String pattern;
	int j = 0;
	while (desc->valid()) {
		if (j > 0) {
			pattern.append(",");
		}
		pattern += desc->wildCard();
		++desc;
		++j;
	}
	return j > 1 ? pattern : "";
}

uint32_t loadMagic(io::SeekableReadStream &stream) {
	uint32_t magicWord = 0u;
	stream.peekUInt32(magicWord);
	return magicWord;
}

bool isA(const io::FormatDescription &desc, uint32_t magic) {
	for (const io::Magic &m : desc.magics) {
		const size_t l = m.size();
		const uint8_t f1 = l > 0 ? m.data.u8[0] : '\0';
		const uint8_t f2 = l > 1 ? m.data.u8[1] : '\0';
		const uint8_t f3 = l > 2 ? m.data.u8[2] : '\0';
		const uint8_t f4 = l > 3 ? m.data.u8[3] : '\0';
		if (FourCC(f1, f2, f3, f4) == magic) {
			return true;
		}
	}
	return false;
}

bool isA(const io::FormatDescription &check, const io::FormatDescription &desc, const core::String &ext,
		 uint32_t magic) {
	if (magic != 0u && !check.magics.empty() && io::isA(check, magic)) {
		Log::debug("Magic matches for file: %s (%u) => %s", ext.c_str(), magic, check.name.c_str());
		return true;
	}
	if (ext == check.mainExtension()) {
		if (!check.name.empty() && desc.name != check.name) {
			Log::debug("Name doesn't match for file: %s (%s) => %s", ext.c_str(), desc.name.c_str(),
					   check.name.c_str());
			return false;
		}
		Log::debug("Extension matches for file: %s => %s", ext.c_str(), check.name.c_str());
		return true;
	}
	return false;
}

const io::FormatDescription *getDescription(const core::String &filename, uint32_t magic,
											const io::FormatDescription *descriptions) {
	const core::String ext = getFormatExtension(filename, descriptions);
	const io::FormatDescription *fallback = nullptr;
	for (const io::FormatDescription *desc = descriptions; desc->valid(); ++desc) {
		if (ext.empty() || !desc->matchesExtension(ext)) {
			continue;
		}
		if (magic > 0 && desc->magics.empty()) {
			if (fallback == nullptr) {
				fallback = desc;
			}
			continue;
		}
		if (magic > 0 && !isA(*desc, magic)) {
			Log::debug("File doesn't have the expected magic number for %s", desc->name.c_str());
			continue;
		}
		Log::debug("Found format %s for file %s", desc->name.c_str(), filename.c_str());
		return desc;
	}
	if (fallback != nullptr) {
		return fallback;
	}
	if (magic > 0) {
		// search again - but this time only the magic bytes...
		for (const io::FormatDescription *desc = descriptions; desc->valid(); ++desc) {
			if (desc->magics.empty()) {
				continue;
			}
			if (!isA(*desc, magic)) {
				continue;
			}
			return desc;
		}
	}
	if (ext.empty()) {
		Log::debug("Could not identify the format");
	} else {
		Log::debug("Could not find a supported format description for '%s' ('%s')", ext.c_str(), filename.c_str());
	}
	return nullptr;
}

const io::FormatDescription *getDescription(const io::FileDescription &fileDesc, uint32_t magic,
											const io::FormatDescription *descriptions) {
	// Group / "All supported" entries are file-dialog filters, not concrete loaders.
	// Also re-resolve when the selected filter does not match the picked filename.
	if (fileDesc.desc.valid() && (fileDesc.desc.flags & (FORMAT_FLAG_GROUP | FORMAT_FLAG_ALL)) == 0u &&
		io::isA(fileDesc.name, fileDesc.desc)) {
		return &fileDesc.desc;
	}
	const core::String filename = fileDesc.name;
	return io::getDescription(filename, magic, descriptions);
}

const io::FormatDescription *resolveFormatDescription(const io::FormatDescription *descs, const core::String &query, const core::String &ext) {
	if (query.empty() || descs == nullptr) {
		return nullptr;
	}
	const core::String needle = query.toLower();
	const io::FormatDescription *exact = nullptr;
	const io::FormatDescription *bestSubstr = nullptr;
	size_t bestSubstrDist = (size_t)-1;
	size_t substrMatches = 0;
	const io::FormatDescription *bestFuzzy = nullptr;
	size_t bestDist = (size_t)-1;
	bool fuzzyAmbiguous = false;

	for (const io::FormatDescription *desc = descs; desc->valid(); ++desc) {
		if (!desc->matchesExtension(ext)) {
			continue;
		}
		const core::String nameLower = desc->name.toLower();
		const size_t dist = core::string::levenshteinDistance(needle, nameLower);
		if (nameLower == needle) {
			exact = desc;
		}
		if (core::string::contains(nameLower, needle)) {
			++substrMatches;
			if (bestSubstr == nullptr || dist < bestSubstrDist ||
				(dist == bestSubstrDist && desc->name.size() < bestSubstr->name.size())) {
				bestSubstr = desc;
				bestSubstrDist = dist;
			}
		}
		if (dist < bestDist) {
			bestDist = dist;
			bestFuzzy = desc;
			fuzzyAmbiguous = false;
		} else if (dist == bestDist) {
			fuzzyAmbiguous = true;
		}
	}

	if (exact != nullptr) {
		return exact;
	}
	if (substrMatches >= 1u) {
		return bestSubstr;
	}
	const size_t threshold = core_max((size_t)1u, needle.size() / 2u);
	if (!fuzzyAmbiguous && bestFuzzy != nullptr && bestDist <= threshold) {
		return bestFuzzy;
	}
	return nullptr;
}

} // namespace io
