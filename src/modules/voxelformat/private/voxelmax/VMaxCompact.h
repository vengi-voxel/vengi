/**
 * @file
 * Compact VXC object framing and snapshot decoding (VoxelMax SPEC sections 3-8, 10).
 */

#pragma once

#include "core/collection/Buffer.h"
#include "core/collection/DynamicArray.h"
#include "util/BinaryPList.h"
#include <stdint.h>

namespace voxelformat {
namespace vmaxcompact {

enum Kind : uint8_t { Contents = 2, History = 3 };
enum Codec : uint8_t { Raw = 0, Lz4 = 1, Lzfse = 2 };
enum Type : uint8_t { None = 0, Meta = 1, Sidx = 2, Sdat = 3, Smsk = 4, Mask = 5 };

struct Record {
	uint8_t kind = 0;
	uint8_t type = 0;
	uint8_t codec = 0;
	uint8_t more = 0;
	uint32_t decodedSize = 0;
	const uint8_t *stored = nullptr;
	size_t size = 0;
};

struct Snapshot {
	int32_t session = 0;
	uint16_t chunk = 0;
	uint8_t type = 0;
	uint16_t first = 0;
	// Interleaved layer/colour pairs. Empty buffer with present=true means mode 3.
	// present=false means mode 0 (absent).
	bool present = false;
	core::Buffer<uint8_t> voxels;
};

uint32_t crc32c(const uint8_t *data, size_t size, uint32_t seed = 0);

bool isCompact(const uint8_t *data, size_t size);
bool isLegacyVxc(const uint8_t *data, size_t size);

/** Decompress a compact record payload into out. */
bool inflate(const Record &record, core::Buffer<uint8_t> &out);

/**
 * Parse compact (tag-framed) or legacy fixed-header VXC into records.
 * Payloads stay compressed; use inflate() per record.
 */
bool readRecords(const uint8_t *data, size_t size, uint8_t expectedKind, core::DynamicArray<Record> &out);

/**
 * Decode object contents: returns metadata plist bytes (always) and optional
 * modern snapshots from SIDX/SDAT. Legacy META-only files leave snapshots empty.
 */
bool readContents(const uint8_t *data, size_t size, core::Buffer<uint8_t> &metadata,
				  core::DynamicArray<Snapshot> &snapshots);

} // namespace vmaxcompact
} // namespace voxelformat
