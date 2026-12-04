/**
 * @file
 */

#include "VMaxCompact.h"
#include "core/Common.h"
#include "core/Log.h"
#include "core/StandardLib.h"
#include "core/collection/Map.h"
#include <lzfse.h>
#include <lz4.h>

namespace voxelformat {
namespace vmaxcompact {

namespace {

constexpr size_t Limit = 1073741824u;
constexpr uint8_t Magic[4] = {'V', 'X', 'C', 0x1a};

static uint32_t readLE16(const uint8_t *p) {
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8);
}

static uint32_t readLE32(const uint8_t *p) {
	return readLE16(p) | (readLE16(p + 2) << 16);
}

static int64_t readLE64(const uint8_t *p) {
	return (int64_t)readLE32(p) | ((int64_t)readLE32(p + 4) << 32);
}

static bool readVarint(const uint8_t *data, size_t size, size_t &at, uint32_t &value) {
	uint64_t n = 0;
	for (unsigned shift = 0; shift <= 28 && at < size; shift += 7) {
		const unsigned byte = data[at++];
		n |= (uint64_t)(byte & 127u) << shift;
		if (n > Limit) {
			return false;
		}
		if ((byte & 128u) == 0u) {
			value = (uint32_t)n;
			return true;
		}
	}
	return false;
}

static bool checkRecordSet(uint8_t kind, const core::DynamicArray<Record> &records) {
	if (kind != Contents && kind != History) {
		return false;
	}
	if (records.empty()) {
		return false;
	}
	int meta = 0;
	int sidx = 0;
	int smsk = 0;
	int mask = 0;
	int none = 0;
	bool hasDataOrMask = false;
	for (const Record &r : records) {
		if (r.type == Meta) {
			++meta;
		} else if (r.type == Sidx) {
			++sidx;
		} else if (r.type == Smsk) {
			++smsk;
		} else if (r.type == Mask) {
			++mask;
		} else if (r.type == None) {
			++none;
		} else if (r.type == Sdat) {
			hasDataOrMask = true;
		}
		if (r.type == Smsk || r.type == Mask) {
			hasDataOrMask = true;
		}
	}
	if (meta != (kind == Contents ? 1 : 0) || sidx > 1 || smsk + mask > 1) {
		return false;
	}
	if (hasDataOrMask && sidx != 1) {
		return false;
	}
	if (none != 0) {
		return kind == History && records.size() == 1 && records[0].type == None && records[0].codec == Raw &&
			   records[0].size == 0;
	}
	return true;
}

static bool inflateRaw(const Record &record, core::Buffer<uint8_t> &out) {
	out = core::Buffer<uint8_t>(record.size);
	if (record.size > 0) {
		core_memcpy(out.data(), record.stored, record.size);
	}
	return true;
}

static bool inflateLz4(const Record &record, core::Buffer<uint8_t> &out) {
	if (record.decodedSize > Limit) {
		return false;
	}
	out = core::Buffer<uint8_t>(record.decodedSize);
	const int got = LZ4_decompress_safe((const char *)record.stored, (char *)out.data(), (int)record.size,
										(int)record.decodedSize);
	return got == (int)record.decodedSize;
}

static bool inflateLzfse(const Record &record, core::Buffer<uint8_t> &out) {
	core::Buffer<uint8_t> scratch(lzfse_decode_scratch_size());
	if (record.decodedSize != 0xffffffffu && record.decodedSize <= Limit) {
		out = core::Buffer<uint8_t>(record.decodedSize);
		const size_t got =
			lzfse_decode_buffer(out.data(), out.size(), record.stored, record.size, scratch.data());
		return got == record.decodedSize;
	}
	// Final compressed META: inflate until stream ends; cap at 1 GiB.
	size_t capacity = core_max((size_t)4096u, record.size * 4u);
	if (capacity > Limit) {
		capacity = Limit;
	}
	out = core::Buffer<uint8_t>(capacity);
	for (;;) {
		const size_t got =
			lzfse_decode_buffer(out.data(), out.size(), record.stored, record.size, scratch.data());
		if (got > 0 && got <= out.size()) {
			out.resize(got);
			return true;
		}
		if (out.size() >= Limit) {
			return false;
		}
		capacity = core_min(Limit, out.size() * 2u);
		out = core::Buffer<uint8_t>(capacity);
	}
}

static bool unpackPlane(const uint8_t *data, size_t size, size_t &at, uint16_t count, core::Buffer<uint8_t> &plane) {
	if (at >= size) {
		return false;
	}
	const uint8_t entries = data[at++];
	plane = core::Buffer<uint8_t>(count);
	if (entries == 0) {
		if (size - at < count) {
			return false;
		}
		core_memcpy(plane.data(), data + at, count);
		at += count;
		return true;
	}
	if (entries > 16 || size - at < entries) {
		return false;
	}
	const uint8_t *table = data + at;
	at += entries;
	const int bits = entries == 1 ? 0 : entries == 2 ? 1 : entries <= 4 ? 2 : 4;
	if (bits == 0) {
		core_memset(plane.data(), table[0], count);
		return true;
	}
	const size_t encoded = ((size_t)count * (size_t)bits + 7u) / 8u;
	if (size - at < encoded) {
		return false;
	}
	const uint8_t *packed = data + at;
	at += encoded;
	const uint8_t mask = (uint8_t)((1u << bits) - 1u);
	for (uint16_t i = 0; i < count; ++i) {
		const size_t bitPos = (size_t)i * (size_t)bits;
		const size_t byteIndex = bitPos / 8u;
		const unsigned shift = (unsigned)(bitPos % 8u);
		uint16_t value = (uint16_t)((packed[byteIndex] >> shift) & mask);
		if (shift + (unsigned)bits > 8u && byteIndex + 1u < encoded) {
			value = (uint16_t)(((packed[byteIndex] >> shift) | (packed[byteIndex + 1u] << (8u - shift))) & mask);
		}
		if (value >= entries) {
			return false;
		}
		plane[i] = table[value];
	}
	return true;
}

static bool expandVoxels(const uint8_t *packed, size_t packedSize, uint8_t mode, uint16_t count, uint16_t occupied,
						 core::Buffer<uint8_t> &out) {
	out.clear();
	if (mode == 4) {
		if (packedSize != (size_t)count * 2u) {
			return false;
		}
		out = core::Buffer<uint8_t>(packedSize);
		core_memcpy(out.data(), packed, packedSize);
		return true;
	}
	if (mode == 5) {
		out.reserve((size_t)count * 2u);
		size_t i = 0;
		while (i < packedSize) {
			uint32_t token = 0;
			unsigned shift = 0;
			for (;;) {
				if (i >= packedSize || shift > 14) {
					return false;
				}
				const uint8_t b = packed[i++];
				token |= (uint32_t)(b & 127u) << shift;
				if (b < 128) {
					break;
				}
				shift += 7;
			}
			const uint32_t run = 1u + (token >> 1);
			if ((size_t)run > (size_t)count - out.size() / 2u) {
				return false;
			}
			if (token & 1u) {
				if (packedSize - i < 2) {
					return false;
				}
				for (uint32_t r = 0; r < run; ++r) {
					out.push_back(packed[i]);
					out.push_back(packed[i + 1]);
				}
				i += 2;
			} else {
				for (uint32_t r = 0; r < run; ++r) {
					out.push_back(0);
					out.push_back(0);
				}
			}
		}
		return out.size() == (size_t)count * 2u;
	}

	const bool sparse = occupied != count;
	const size_t bitmap = sparse ? ((size_t)count + 7u) / 8u : 0u;
	if (packedSize < bitmap + 2u || packedSize > bitmap + 2u * (size_t)occupied + 2u) {
		return false;
	}
	size_t at = bitmap;
	core::Buffer<uint8_t> layers;
	core::Buffer<uint8_t> colours;
	if (!unpackPlane(packed, packedSize, at, occupied, layers) ||
		!unpackPlane(packed, packedSize, at, occupied, colours) || at != packedSize) {
		return false;
	}
	out = core::Buffer<uint8_t>((size_t)count * 2u);
	core_memset(out.data(), 0, out.size());
	if (!sparse) {
		for (uint16_t i = 0; i < count; ++i) {
			out[(size_t)i * 2u] = layers[i];
			out[(size_t)i * 2u + 1u] = colours[i];
		}
		return true;
	}
	size_t occupiedIndex = 0;
	size_t setBits = 0;
	for (uint16_t i = 0; i < count; ++i) {
		if ((packed[i / 8] >> (i % 8)) & 1) {
			if (occupiedIndex >= occupied) {
				return false;
			}
			out[(size_t)i * 2u] = layers[occupiedIndex];
			out[(size_t)i * 2u + 1u] = colours[occupiedIndex];
			++occupiedIndex;
			++setBits;
		}
	}
	if (setBits != occupied) {
		return false;
	}
	for (size_t b = count; b < bitmap * 8u; ++b) {
		if ((packed[b / 8] >> (b % 8)) & 1) {
			return false;
		}
	}
	return true;
}

static bool decodeSnapshots(const core::DynamicArray<Record> &records, core::DynamicArray<Snapshot> &snapshots) {
	const Record *sidx = nullptr;
	core::DynamicArray<core::Buffer<uint8_t>> runs;
	for (const Record &r : records) {
		if (r.type == Sidx) {
			sidx = &r;
		} else if (r.type == Sdat) {
			core::Buffer<uint8_t> decoded;
			if (!inflate(r, decoded) || decoded.empty() || decoded.size() > 1048576u) {
				Log::error("Failed to inflate VoxelMax SDAT record");
				return false;
			}
			runs.emplace_back(core::move(decoded));
		}
	}
	if (sidx == nullptr) {
		return true;
	}
	core::Buffer<uint8_t> index;
	if (!inflate(*sidx, index) || index.size() < 4) {
		Log::error("Failed to inflate VoxelMax SIDX record");
		return false;
	}
	const uint32_t count = readLE32(index.data());
	if (count > (index.size() - 4) / 26) {
		Log::error("Invalid VoxelMax snapshot descriptor count");
		return false;
	}
	core::DynamicArray<size_t> starts;
	size_t total = 0;
	for (const core::Buffer<uint8_t> &run : runs) {
		starts.push_back(total);
		total += run.size();
	}
	size_t following = 0;
	struct BlobMeta {
		uint16_t n = 0;
		uint16_t occupied = 0;
		uint32_t length = 0;
		uint32_t crc = 0;
		uint8_t mode = 0;
		core::Buffer<uint8_t> voxels;
	};
	core::Map<uint32_t, BlobMeta> blobs;
	snapshots.reserve(count);
	size_t descAt = 4;
	for (uint32_t ordinal = 0; ordinal < count; ++ordinal) {
		if (descAt + 26 > index.size()) {
			return false;
		}
		const uint8_t *d = index.data() + descAt;
		descAt += 26;
		Snapshot snap;
		snap.session = (int32_t)readLE32(d);
		snap.chunk = (uint16_t)readLE16(d + 4);
		snap.type = d[6];
		const uint8_t mode = d[7];
		snap.first = (uint16_t)readLE16(d + 8);
		const uint16_t n = (uint16_t)readLE16(d + 10);
		const uint16_t occupied = (uint16_t)readLE16(d + 12);
		const uint32_t offset = readLE32(d + 14);
		const uint32_t length = readLE32(d + 18);
		const uint32_t crc = readLE32(d + 22);
		const bool empty = mode == 0 || mode == 3;
		if (snap.chunk >= 4096 || mode > 5 || occupied > n || (uint32_t)snap.first + n > 32768u) {
			Log::error("Invalid VoxelMax compact snapshot descriptor");
			return false;
		}
		if (empty) {
			if (n != 0 || (mode != 3 && snap.first != 0) || offset != 0 || length != 0 || crc != 0) {
				Log::error("Invalid empty VoxelMax compact snapshot");
				return false;
			}
			snap.present = mode == 3;
			snapshots.emplace_back(core::move(snap));
			continue;
		}
		if (n == 0 || ((mode != 2) != (occupied == n)) || length == 0 || (mode == 4 && length != (uint32_t)n * 2u)) {
			Log::error("Invalid VoxelMax compact occupancy");
			return false;
		}
		if (blobs.hasKey(offset)) {
			const BlobMeta &blob = blobs.find(offset)->value;
			if (blob.n != n || blob.occupied != occupied || blob.length != length || blob.crc != crc || blob.mode != mode) {
				Log::error("Inconsistent VoxelMax snapshot reference");
				return false;
			}
			snap.present = true;
			snap.voxels = blob.voxels;
			snapshots.emplace_back(core::move(snap));
			continue;
		}
		if (offset != following) {
			Log::error("Overlapping or missing VoxelMax snapshot payload");
			return false;
		}
		int runIndex = -1;
		for (int i = (int)starts.size() - 1; i >= 0; --i) {
			if (starts[i] <= offset) {
				runIndex = i;
				break;
			}
		}
		if (runIndex < 0 || offset + length > starts[runIndex] + runs[runIndex].size()) {
			Log::error("VoxelMax snapshot slice outside SDAT");
			return false;
		}
		following += length;
		const size_t local = offset - starts[runIndex];
		BlobMeta blob;
		blob.n = n;
		blob.occupied = occupied;
		blob.length = length;
		blob.crc = crc;
		blob.mode = mode;
		if (!expandVoxels(runs[runIndex].data() + local, length, mode, n, occupied, blob.voxels)) {
			Log::error("Failed to expand VoxelMax packed voxels");
			return false;
		}
		if (crc32c(blob.voxels.data(), blob.voxels.size()) != crc) {
			Log::error("VoxelMax voxel CRC-32C mismatch");
			return false;
		}
		snap.present = true;
		snap.voxels = blob.voxels;
		blobs.put(offset, core::move(blob));
		snapshots.emplace_back(core::move(snap));
	}
	if (following != total) {
		Log::error("Unreferenced VoxelMax snapshot payload");
		return false;
	}
	return true;
}

static bool nextTagRecord(const uint8_t *file, size_t size, size_t &offset, Record &out) {
	if (file == nullptr || size < 9 || core_memcmp(file, Magic, 4) != 0) {
		return false;
	}
	size_t pos = offset == 0 ? 4 : offset;
	if (pos < 4 || pos >= size) {
		return false;
	}
	const size_t start = pos;
	const unsigned tag = file[pos++];
	Record r;
	r.kind = (uint8_t)(tag >> 6);
	r.type = (uint8_t)(tag & 7);
	r.codec = (uint8_t)((tag >> 3) & 3);
	r.more = (uint8_t)((tag >> 5) & 1);
	if (r.kind < Contents || r.kind != (uint8_t)(file[4] >> 6) || r.type > Mask || r.codec > Lzfse) {
		return false;
	}
	uint32_t stored = 0;
	if (r.more && !readVarint(file, size, pos, stored)) {
		return false;
	}
	r.decodedSize = 0xffffffffu;
	if (r.codec && (r.more || r.type != Meta)) {
		if (!readVarint(file, size, pos, r.decodedSize)) {
			return false;
		}
	} else if (r.codec == Lz4) {
		return false;
	}
	if (size - pos < 4) {
		return false;
	}
	r.size = r.more ? stored : size - pos - 4;
	if (r.size > Limit || r.size > size - pos - 4) {
		return false;
	}
	if (!r.codec) {
		r.decodedSize = (uint32_t)r.size;
	}
	if (r.type == None && (start != 4 || r.kind != History || r.more || r.codec || r.size)) {
		return false;
	}
	if (r.type == Meta && r.kind != Contents) {
		return false;
	}
	r.stored = file + pos;
	const uint32_t crc = crc32c(file + start, pos - start, crc32c(r.stored, r.size, 0));
	pos += r.size;
	const uint32_t storedCrc = readLE32(file + pos);
	pos += 4;
	if (crc != storedCrc) {
		return false;
	}
	if (r.more && size - pos < 5) {
		return false;
	}
	offset = pos;
	out = r;
	return true;
}

static bool readLegacyRecords(const uint8_t *data, size_t size, uint8_t expectedKind,
							  core::DynamicArray<Record> &out) {
	if (size < 32 || core_memcmp(data, Magic, 4) != 0) {
		return false;
	}
	const uint16_t major = (uint16_t)readLE16(data + 4);
	if (major > 2) {
		return false;
	}
	const bool objc = core_memcmp(data + 8, "OBJC", 4) == 0;
	const bool osnp = core_memcmp(data + 8, "OSNP", 4) == 0;
	if (!objc && !osnp) {
		return false;
	}
	const uint8_t kind = objc ? Contents : History;
	if (kind != expectedKind) {
		return false;
	}
	if (crc32c(data, 28) != readLE32(data + 28)) {
		return false;
	}
	const uint32_t recordCount = readLE32(data + 24);
	size_t pos = 32;
	out.clear();
	out.reserve(recordCount);
	for (uint32_t i = 0; i < recordCount; ++i) {
		if (pos + 32 > size) {
			return false;
		}
		const uint8_t *header = data + pos;
		pos += 32;
		Record r;
		r.kind = kind;
		r.more = i + 1 < recordCount;
		const uint32_t flags = readLE32(header + 4);
		r.codec = (uint8_t)((flags >> 8) & 0xff);
		const uint64_t stored = (uint64_t)readLE64(header + 8);
		const uint64_t decoded = (uint64_t)readLE64(header + 16);
		const uint32_t payloadCrc = readLE32(header + 24);
		if (stored > Limit || decoded > Limit || pos + stored > size) {
			return false;
		}
		r.stored = data + pos;
		r.size = (size_t)stored;
		r.decodedSize = (flags & 2) ? (uint32_t)decoded : (uint32_t)stored;
		if (!(flags & 2) && stored != decoded) {
			return false;
		}
		if (crc32c(r.stored, r.size) != payloadCrc) {
			return false;
		}
		if (core_memcmp(header, "NONE", 4) == 0) {
			r.type = None;
		} else if (core_memcmp(header, "META", 4) == 0) {
			r.type = Meta;
		} else if (core_memcmp(header, "SIDX", 4) == 0) {
			r.type = Sidx;
		} else if (core_memcmp(header, "SDAT", 4) == 0) {
			r.type = Sdat;
		} else if (core_memcmp(header, "SMSK", 4) == 0) {
			r.type = Smsk;
		} else if (core_memcmp(header, "MASK", 4) == 0) {
			r.type = Mask;
		} else if (flags & 1) {
			return false;
		} else {
			pos += (size_t)stored;
			pos = (pos + 7u) & ~7u;
			continue;
		}
		if (r.codec > Lzfse) {
			return false;
		}
		out.push_back(r);
		pos += (size_t)stored;
		pos = (pos + 7u) & ~7u;
	}
	return checkRecordSet(kind, out);
}

} // namespace

uint32_t crc32c(const uint8_t *data, size_t size, uint32_t seed) {
	static uint32_t table[256];
	static bool ready = false;
	if (!ready) {
		for (uint32_t n = 0; n < 256; ++n) {
			uint32_t c = n;
			for (int k = 0; k < 8; ++k) {
				c = (c >> 1) ^ (0x82F63B78u & (uint32_t)(-(int32_t)(c & 1u)));
			}
			table[n] = c;
		}
		ready = true;
	}
	uint32_t crc = ~seed;
	for (size_t i = 0; i < size; ++i) {
		crc = table[(crc ^ data[i]) & 255u] ^ (crc >> 8);
	}
	return ~crc;
}

bool isCompact(const uint8_t *data, size_t size) {
	return size >= 5 && core_memcmp(data, Magic, 4) == 0 && (data[4] >> 6) >= Contents;
}

bool isLegacyVxc(const uint8_t *data, size_t size) {
	return size >= 12 && core_memcmp(data, Magic, 4) == 0 && (data[4] >> 6) < Contents &&
		   (core_memcmp(data + 8, "OBJC", 4) == 0 || core_memcmp(data + 8, "OSNP", 4) == 0);
}

bool inflate(const Record &record, core::Buffer<uint8_t> &out) {
	if (record.codec == Raw) {
		return inflateRaw(record, out);
	}
	if (record.codec == Lz4) {
		return inflateLz4(record, out);
	}
	if (record.codec == Lzfse) {
		return inflateLzfse(record, out);
	}
	return false;
}

bool readRecords(const uint8_t *data, size_t size, uint8_t expectedKind, core::DynamicArray<Record> &out) {
	out.clear();
	if (data == nullptr || size < 9 || core_memcmp(data, Magic, 4) != 0) {
		return false;
	}
	if ((data[4] >> 6) < Contents) {
		return readLegacyRecords(data, size, expectedKind, out);
	}
	size_t offset = 0;
	for (;;) {
		Record record;
		if (!nextTagRecord(data, size, offset, record)) {
			return false;
		}
		if (record.kind != expectedKind) {
			return false;
		}
		out.push_back(record);
		if (!record.more) {
			return checkRecordSet(expectedKind, out);
		}
	}
}

bool readContents(const uint8_t *data, size_t size, core::Buffer<uint8_t> &metadata,
				  core::DynamicArray<Snapshot> &snapshots) {
	metadata.clear();
	snapshots.clear();
	core::DynamicArray<Record> records;
	if (!readRecords(data, size, Contents, records)) {
		Log::error("Failed to parse VoxelMax compact contents");
		return false;
	}
	const Record *meta = nullptr;
	for (const Record &r : records) {
		if (r.type == Meta) {
			meta = &r;
			break;
		}
	}
	if (meta == nullptr || !inflate(*meta, metadata) || metadata.size() < 8 ||
		core_memcmp(metadata.data(), "bplist00", 8) != 0) {
		Log::error("VoxelMax compact contents missing META plist");
		return false;
	}
	return decodeSnapshots(records, snapshots);
}

} // namespace vmaxcompact
} // namespace voxelformat
