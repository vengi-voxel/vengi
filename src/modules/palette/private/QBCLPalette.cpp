/**
 * @file
 */

#include "QBCLPalette.h"
#include "core/Log.h"
#include "core/Unicode.h"

namespace palette {
namespace {

// Two Pascal strings followed by three alignment bytes and a little-endian slot count.
constexpr const char *Signature = "Qubicle";
constexpr const char *WriteVersion = "2.00";
constexpr int AlignmentBytes = 3;
constexpr int32_t NoFavorite = -1;
constexpr int32_t MaxNameBytes = 1024 * 1024;
constexpr int32_t SwatchRecordBytes = 13;

// Qubicle decodes each name byte with the Windows ANSI code page. Use its Western mapping.
constexpr uint16_t Windows1252[] = {
	0x20ac, 0x0081, 0x201a, 0x0192, 0x201e, 0x2026, 0x2020, 0x2021,
	0x02c6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008d, 0x017d, 0x008f,
	0x0090, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014,
	0x02dc, 0x2122, 0x0161, 0x203a, 0x0153, 0x009d, 0x017e, 0x0178,
};

core::String decodeName(const core::String &bytes) {
	core::String result;
	result.reserve(bytes.size());
	for (const uint8_t byte : bytes) {
		const uint16_t codePoint = byte >= 0x80 && byte <= 0x9f ? Windows1252[byte - 0x80] : byte;
		char utf8[3];
		const int len = core::unicode::toUtf8(codePoint, utf8, sizeof(utf8));
		result.append(utf8, len);
	}
	return result;
}

bool encodeName(const core::String &name, core::String &bytes) {
	const char *cursor = name.c_str();
	while (*cursor != '\0') {
		const int codePoint = core::unicode::next(&cursor);
		if (codePoint < 0 || bytes.size() == MaxNameBytes) {
			return false;
		}
		if (codePoint < 0x80 || (codePoint >= 0xa0 && codePoint <= 0xff)) {
			bytes += (char)codePoint;
			continue;
		}
		size_t i = 0;
		while (i < lengthof(Windows1252) && Windows1252[i] != codePoint) {
			++i;
		}
		if (i == lengthof(Windows1252)) {
			return false;
		}
		bytes += (char)(i + 0x80);
	}
	return true;
}

} // namespace

bool QBCLPalette::load(const core::String &filename, io::SeekableReadStream &stream, ColorPalette &palette) {
	core::String signature;
	core::String version;
	uint32_t slots;
	if (!stream.readPascalStringUInt8(signature) || signature != Signature ||
		!stream.readPascalStringUInt8(version) || version.empty() || stream.skip(AlignmentBytes) == -1 ||
		stream.readUInt32(slots) == -1 || slots == 0 || slots > PaletteMaxColors) {
		return false;
	}
	ColorPalette loaded;
	loaded.setName(filename);
	loaded.setFilename(palette.filename());
	for (uint32_t slot = 0; slot < slots; ++slot) {
		color::RGBA color;
		uint8_t enabled;
		int32_t nameBytes;
		// the favorite ID refers to Qubicle's favorites and has no palette equivalent in vengi
		if (stream.remaining() < SwatchRecordBytes || stream.readUInt8(color.a) == -1 ||
			stream.readUInt8(color.r) == -1 || stream.readUInt8(color.g) == -1 || stream.readUInt8(color.b) == -1 ||
			stream.readUInt8(enabled) == -1 || enabled > 1 || stream.skip(sizeof(int32_t)) == -1 ||
			stream.readInt32(nameBytes) == -1 || nameBytes < 0 || nameBytes > MaxNameBytes ||
			nameBytes > stream.remaining()) {
			return false;
		}
		if (enabled == 0) {
			if (stream.skip(nameBytes) == -1) {
				return false;
			}
			continue;
		}
		core::String name;
		if (!stream.readString(nameBytes, name)) {
			return false;
		}
		loaded.add(color, decodeName(name));
	}
	if (loaded.size() == 0 || stream.remaining() != 0) {
		return false;
	}
	palette = core::move(loaded);
	return true;
}

bool QBCLPalette::save(const ColorPalette &palette, const core::String &, io::SeekableWriteStream &stream) {
	if (palette.size() == 0 || palette.size() > PaletteMaxColors) {
		return false;
	}
	core::String names[PaletteMaxColors];
	for (size_t i = 0; i < palette.size(); ++i) {
		if (!encodeName(palette.colorName(i), names[i])) {
			Log::error("Qubicle swatch name %i cannot be written in Windows-1252", (int)i);
			return false;
		}
	}
	const uint8_t padding[AlignmentBytes]{};
	if (!stream.writePascalStringUInt8(Signature) || !stream.writePascalStringUInt8(WriteVersion) ||
		stream.write(padding, sizeof(padding)) != sizeof(padding) || !stream.writeUInt32(PaletteMaxColors)) {
		return false;
	}
	for (int slot = 0; slot < PaletteMaxColors; ++slot) {
		const bool enabled = slot < palette.colorCount();
		const color::RGBA color = enabled ? palette.color(slot) : color::RGBA(0, 0, 0, 255);
		const uint8_t argb[] = {color.a, color.r, color.g, color.b};
		const core::String &name = names[slot];
		const int bytes = (int)name.size();
		if (stream.write(argb, sizeof(argb)) != sizeof(argb) || !stream.writeUInt8(enabled ? 1 : 0) ||
			!stream.writeInt32(NoFavorite) || !stream.writeInt32(bytes) ||
			(bytes > 0 && stream.write(name.c_str(), bytes) != bytes)) {
			return false;
		}
	}
	return true;
}

} // namespace palette
