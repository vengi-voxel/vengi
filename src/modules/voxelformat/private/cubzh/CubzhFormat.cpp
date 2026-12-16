/**
 * @file
 */

#include "CubzhFormat.h"
#include "CubzhShared.h"
#include "core/Log.h"
#include "core/ScopedPtr.h"
#include "core/StringUtil.h"
#include "image/Image.h"
#include "io/Archive.h"
#include "io/StreamUtil.h"
#include "io/ZipReadStream.h"
#include "math/Mat4Ops.h"
#include "math/QuatOps.h"
#include "math/Quatf.h"
#include "math/Vec2i.h"
#include "math/Vec3f.h"
#include "math/Vec3i.h"
#include "palette/Palette.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphKeyFrame.h"
#include "scenegraph/SceneGraphNode.h"
#include "scenegraph/SceneGraphTransform.h"
#include "voxel/RawVolume.h"
#include "voxelformat/FormatThumbnail.h"

namespace voxelformat {

#define wrap(read)                                                                                                     \
	if ((read) != 0) {                                                                                                 \
		Log::error("Could not load 3zh file: Not enough data in stream " CORE_STRINGIFY(read) " (line %i)",            \
				   (int)__LINE__);                                                                                     \
		return false;                                                                                                  \
	}

#define wrapBool(read)                                                                                                 \
	if ((read) != true) {                                                                                              \
		Log::error("Could not load 3zh file: Not enough data in stream " CORE_STRINGIFY(read) " (line %i)",            \
				   (int)__LINE__);                                                                                     \
		return false;                                                                                                  \
	}

bool CubzhFormat::Chunk::supportsCompression() const {
	return priv::supportsCompression(chunkId);
}

CubzhFormat::CubzhReadStream::CubzhReadStream(const Chunk &chunk, io::SeekableReadStream &forward) {
	if (chunk.compressed != 0) {
		Log::debug("load compressed chunk with id %d and size %d", chunk.chunkId, chunk.chunkSize);
		_stream = new io::ZipReadStream(forward, chunk.chunkSize);
		_forwarded = true;
		_size = chunk.uncompressedSize;
	} else {
		Log::debug("load uncompressed chunk with id %d and size %d", chunk.chunkId, chunk.chunkSize);
		_stream = &forward;
		_forwarded = false;
		_size = chunk.chunkSize;
	}
	_pos = 0;
}

CubzhFormat::CubzhReadStream::~CubzhReadStream() {
	if (_forwarded) {
		delete _stream;
	}
}

int CubzhFormat::CubzhReadStream::read(void *dataPtr, size_t dataSize) {
	if (dataSize > (size_t)remaining()) {
		return -1;
	}
	const int bytes = _stream->read(dataPtr, dataSize);
	if (bytes > 0) {
		_pos += bytes;
	}
	return bytes;
}

bool CubzhFormat::CubzhReadStream::eos() const {
	return pos() >= size();
}

int64_t CubzhFormat::CubzhReadStream::size() const {
	return _size;
}

int64_t CubzhFormat::CubzhReadStream::pos() const {
	return _pos;
}

int64_t CubzhFormat::CubzhReadStream::remaining() const {
	return size() - pos();
}

bool CubzhFormat::loadHeader(io::SeekableReadStream &stream, Header &header) const {
	uint8_t magic[6];
	if (stream.read(magic, sizeof(magic)) != (int)sizeof(magic)) {
		Log::error("Could not load 3zh magic: Not enough data in stream");
		return false;
	}

	if (!memcmp(magic, "CUBZH!", sizeof(magic))) {
		header.legacy = false;
		Log::debug("Found cubzh file");
	} else if (!memcmp(magic, "PARTIC", sizeof(magic))) {
		header.legacy = true;
		char suffix[5];
		if (stream.read(suffix, 5) != 5 || memcmp(suffix, "UBES!", 5) != 0) {
			return false;
		}
		Log::debug("Found particubes file");
	} else {
		Log::error("Could not load 3zh file: Invalid magic");
		return false;
	}

	wrap(stream.readUInt32(header.version))
	if (header.version != 5u && header.version != 6u) {
		Log::warn("Unsupported version %d", header.version);
		return false;
	} else {
		Log::debug("Found version %d", header.version);
	}
	wrap(stream.readUInt8(header.compressionType))
	if (header.compressionType > 1) {
		return false;
	}
	wrap(stream.readUInt32(header.totalSize))

	if (header.version == 5) {
		uint32_t uncompressedSize;
		wrap(stream.readUInt32(uncompressedSize))
	}

	Log::debug("CompressionType: %d", header.compressionType);
	Log::debug("Total size: %d", header.totalSize);

	return true;
}

static bool defaultPalette(uint8_t id, palette::Palette &palette) {
	static const uint32_t colors2021[] = {
		0x3d0055, 0x8800fc, 0xad31ff, 0xb67ae9, 0xc9a2ff, 0xcabae0, 0xedd7ff, 0x6b0044, 0xb20071, 0xff0078, 0xff0cec,
		0xff69f3, 0xff9ddb, 0xf8cbe7, 0x460500, 0x62201b, 0xb80d00, 0xff1200, 0xff5f53, 0xff759c, 0xffafc6, 0x612700,
		0x7f4132, 0xbc4b00, 0xfd6e0e, 0xfb911f, 0xfdae4e, 0xffc081, 0x785a00, 0xba9e00, 0xffbf00, 0xffe03a, 0xffdd78,
		0xfffba6, 0xfffdd3, 0x1e3d00, 0x3b7500, 0x60d600, 0x84ff20, 0xb3ff61, 0xd1ffa0, 0xe9ffbd, 0x0d3000, 0x025300,
		0x14a011, 0x06ee00, 0x6aff85, 0x98da97, 0xbef5c8, 0x224339, 0x3c895a, 0x0b9f73, 0x04e5a2, 0x84ffe2, 0x92e5cf,
		0xbaffef, 0x052c38, 0x00517b, 0x118bae, 0x00c6ff, 0x4cd7ff, 0x82c4d7, 0xa4faff, 0x001747, 0x002f8e, 0x0051ad,
		0x0078ff, 0x2a8fff, 0x9ebdff, 0xd3dfff, 0x000000, 0x2b2b2b, 0x545454, 0x808080, 0xa8a8a8, 0xd4d4d4, 0xffffff,
		0x563317, 0x815836, 0xea9f62, 0xe6c6aa, 0xffdcbf, 0xfff0c5, 0xfff7ed};
	static const uint32_t pico8[] = {
		0x000000, 0x1e2c51, 0x7d2753, 0x118452, 0xa9523a, 0x5f564f, 0xc2c3c7, 0xfff1e9, 0xfb1150, 0xfda228, 0xfeea41,
		0x24e243, 0x34affc, 0x82779b, 0xfd79a9, 0xfdccab, 0x2a2a2a, 0x304b76, 0x9f0e65, 0x02643e, 0x822d1b, 0x725742,
		0x5e4a4b, 0x990027, 0xea0019, 0xff7200, 0xffd240, 0x1cc23d, 0x3588fe, 0x756883, 0xfe5c8d, 0xff7f7e, 0x545454,
		0x520064, 0x721780, 0x01512e, 0x562e17, 0x4d4135, 0x47373a, 0x511c30, 0xb80027, 0xc34b29, 0xd6a143, 0x259a3e,
		0x347ab5, 0x614d66, 0xff0076, 0xfe4e6b, 0x7e7e7e, 0x1e1729, 0x2f2641, 0x454964, 0x5c6c85, 0x9aa9bc, 0xcad2e9,
		0xede8ff, 0x7d0028, 0x84492c, 0xa17a43, 0x037c30, 0x3a5d95, 0xbb25a2, 0xffa5a5, 0xfebfc7, 0xa8a8a8, 0xd2d2d2,
		0xffffff, 0x94453e, 0xba5f42, 0xd6826a, 0xfeae89, 0xfedfc3, 0xffaa57, 0x26b280, 0x1de188, 0xabf773, 0x8214d4,
		0xed00a8, 0xd187ff, 0xff8cdf, 0x8e695f, 0xa97c7f, 0xba938c, 0xceaa9c, 0xe1c8b4, 0xf5e5d8, 0x6d5958, 0x7d6c65,
		0x918378, 0xa69b88, 0xbcb49d, 0xd9cdc1, 0xffe888, 0x71f7b2, 0xccffd2, 0x9ad0ff, 0xffffff, 0x1e2c51, 0x7d2753,
		0x118452, 0xa9523a, 0x5f564f, 0xc2c3c7, 0xfff1e9, 0xfb1150, 0xfda228, 0xfeea41, 0x24e243, 0x34affc, 0x82779b,
		0xfd79a9, 0xfdccab};

	if (id != 1 && id != 2) {
		return false;
	}
	const int count = id == 1 ? lengthof(pico8) : 3 * lengthof(colors2021);
	const uint8_t alpha[] = {255, 191, 128};
	palette.setSize(count);
	for (int i = 0; i < count; ++i) {
		const uint32_t rgb = id == 1 ? pico8[i] : colors2021[i / 3];
		palette.setColor(i, color::RGBA((uint8_t)(rgb >> 16), (uint8_t)(rgb >> 8), (uint8_t)rgb,
										id == 1 ? (uint8_t)255 : alpha[i % 3]));
	}
	return true;
}

static bool readPalette(io::ReadStream &stream, palette::Palette &palette, bool v5, bool legacy) {
	uint16_t count;
	if (legacy) {
		if (v5) {
			uint8_t encoding;
			wrap(stream.readUInt8(encoding))
			if (encoding != 1) {
				return false;
			}
		}
		uint8_t rows, columns;
		wrap(stream.readUInt8(rows))
		wrap(stream.readUInt8(columns))
		wrap(stream.readUInt16(count))
		if (count > 256 || (v5 && count != rows * columns)) {
			return false;
		}
		if (!v5) {
			wrap(stream.skipDelta(2))
		}
	} else {
		uint8_t n;
		wrap(stream.readUInt8(n))
		count = n;
	}
	palette.setSize(count);
	for (uint16_t i = 0; i < count; ++i) {
		uint8_t r, g, b, a;
		wrap(stream.readUInt8(r))
		wrap(stream.readUInt8(g))
		wrap(stream.readUInt8(b))
		wrap(stream.readUInt8(a))
		palette.setColor(i, color::RGBA(r, g, b, a));
	}
	if (v5) {
		wrap(stream.skipDelta(2))
	} else {
		for (uint16_t i = 0; i < count; ++i) {
			uint8_t emit;
			wrap(stream.readUInt8(emit))
			palette.setEmit(i, emit ? 1.0f : 0.0f);
		}
	}
	return true;
}

bool CubzhFormat::loadChunkHeader(const Header &header, io::ReadStream &stream, Chunk &chunk) const {
	wrapBool(loadSubChunkHeader(header, stream, chunk))
	Log::debug("Mainchunk id %u with size %u", chunk.chunkId, chunk.chunkSize);
	if (header.version == 6u && chunk.supportsCompression()) {
		wrap(stream.readUInt8(chunk.compressed))
		wrap(stream.readUInt32(chunk.uncompressedSize))
		Log::debug("Compressed: %u", chunk.compressed);
		Log::debug("Uncompressed size: %u", chunk.uncompressedSize);
	}
	return true;
}

bool CubzhFormat::loadSubChunkHeader(const Header &header, io::ReadStream &stream, Chunk &chunk) const {
	wrap(stream.readUInt8(chunk.chunkId))
	if (header.version == 6 && chunk.chunkId == priv::CHUNK_ID_SHAPE_NAME_V6) {
		uint8_t chunkSize;
		wrap(stream.readUInt8(chunkSize))
		chunk.chunkSize = chunkSize;
	} else {
		wrap(stream.readUInt32(chunk.chunkSize))
	}
	Log::debug("Chunk id %u with size %u", chunk.chunkId, chunk.chunkSize);
	return true;
}

// Blip composes yaw, pitch and roll. Reflection across X reverses yaw and roll.
static math::Quatf fromCubzh(const math::Vec3f &angles) {
	return math::Quatf(math::eulerAngleYXZ(-angles.y, angles.x, -angles.z));
}

static math::Vec3f toCubzh(const math::Quatf &rotation) {
	const math::Mat3f m = math::mat3_cast(rotation);
	const float cosPitch = math::sqrt(m[2][0] * m[2][0] + m[2][2] * m[2][2]);
	const float pitch = math::atan(-m[2][1], cosPitch);
	if (cosPitch < 0.000001f) {
		return math::Vec3f(pitch, math::atan(m[0][2], m[0][0]), 0.0f);
	}
	return math::Vec3f(pitch, -math::atan(m[2][0], m[2][2]), -math::atan(m[0][1], m[1][1]));
}

// Reflect the continuous box faces in model space. The node transform handles the pivot.
static math::AABB<float> mirrorCollider(const math::Vec3f &mins, const math::Vec3f &maxs, float width) {
	return {width - maxs.x, mins.y, mins.z, width - mins.x, maxs.y, maxs.z};
}

bool CubzhFormat::loadShape(const core::String &filename, const Header &header, CubzhReadStream &stream,
							scenegraph::SceneGraph *sceneGraph, palette::Palette &palette,
							core::DynamicArray<int> &shapes) const {
	const bool v5 = header.version == 5;
	uint16_t width = 0, height = 0, depth = 0, shapeId = 0, parentId = 0;
	math::Vec3f pivot{0}, pos{0}, angles{0}, scale{1};
	bool hasPivot = false, hasSize = false, hasBlocks = false, hasName = false;
	uint8_t hidden = 0;
	math::Vec3f colliderMins, colliderMaxs;
	bool hasCollider = false;
	core::String name = core::string::extractFilename(filename);
	palette::Palette nodePalette = palette;
	core::Buffer<uint8_t> blocks;
	core::DynamicArray<scenegraph::SceneGraphNode> points;
	int64_t missingRotationBytes = 0;
	while (!stream.eos()) {
		// Blip includes four unused bytes in the size of named shapes.
		if (hasName && stream.remaining() == 4) {
			wrap(stream.skipDelta(4))
			break;
		}
		const int64_t remaining = stream.remaining();
		Chunk sub;
		wrapBool(loadSubChunkHeader(header, stream, sub))
		// Some old files reserve a rotation for every point but leave the unused tail uninitialized.
		if (!v5 && hasBlocks && remaining == missingRotationBytes &&
			(sub.chunkId == 0 || sub.chunkId > priv::CHUNK_ID_MAX_V6)) {
			wrap(stream.skipDelta(stream.remaining()))
			break;
		}
		if (sub.chunkSize > stream.remaining()) {
			return false;
		}
		const int64_t end = stream.pos() + sub.chunkSize;
		if (v5) {
			switch (sub.chunkId) {
			case priv::CHUNK_ID_SHAPE_SIZE_V5:
				sub.chunkId = priv::CHUNK_ID_SHAPE_SIZE_V6;
				break;
			case priv::CHUNK_ID_SHAPE_BLOCKS_V5:
				sub.chunkId = priv::CHUNK_ID_SHAPE_BLOCKS_V6;
				break;
			case priv::CHUNK_ID_SHAPE_POINT_V5:
				sub.chunkId = priv::CHUNK_ID_SHAPE_POINT_V6;
				break;
			default:
				wrap(stream.skipDelta(sub.chunkSize))
				continue;
			}
		}
		switch (sub.chunkId) {
		case priv::CHUNK_ID_SHAPE_ID_V6:
			wrap(stream.readUInt16(shapeId))
			break;
		case priv::CHUNK_ID_SHAPE_PARENT_ID_V6:
			wrap(stream.readUInt16(parentId))
			break;
		case priv::CHUNK_ID_SHAPE_TRANSFORM_V6:
			wrapBool(io::readVec3(stream, pos))
			wrapBool(io::readVec3(stream, angles))
			wrapBool(io::readVec3(stream, scale))
			break;
		case priv::CHUNK_ID_SHAPE_PIVOT_V6:
			wrapBool(io::readVec3(stream, pivot))
			hasPivot = true;
			break;
		case priv::CHUNK_ID_SHAPE_PALETTE_V6:
			wrapBool(readPalette(stream, nodePalette, false, false))
			if (shapes.empty()) {
				palette = nodePalette;
			}
			break;
		case priv::CHUNK_ID_OBJECT_COLLISION_BOX_V6:
			if (sub.chunkSize != 24) {
				return false;
			}
			wrapBool(io::readVec3(stream, colliderMins))
			wrapBool(io::readVec3(stream, colliderMaxs))
			hasCollider = true;
			break;
		case priv::CHUNK_ID_OBJECT_IS_HIDDEN_V6:
			wrap(stream.readUInt8(hidden))
			break;
		case priv::CHUNK_ID_SHAPE_NAME_V6: {
			core::String shapeName;
			wrapBool(stream.readString(sub.chunkSize, shapeName))
			if (!shapeName.empty()) {
				name = shapeName;
			}
			hasName = true;
			break;
		}
		case priv::CHUNK_ID_SHAPE_SIZE_V6:
			wrap(stream.readUInt16(width))
			wrap(stream.readUInt16(height))
			wrap(stream.readUInt16(depth))
			hasSize = true;
			break;
		case priv::CHUNK_ID_SHAPE_BLOCKS_V6: {
			// Blocks may precede the dimensions and palette. Grow only as data arrives.
			if (hasBlocks) {
				return false;
			}
			hasBlocks = true;
			if (!sceneGraph) {
				wrap(stream.skipDelta(sub.chunkSize))
				break;
			}
			while (stream.pos() < end) {
				const int n = (int)core_min(end - stream.pos(), 65536);
				const size_t offset = blocks.size();
				if (offset + n > blocks.capacity()) {
					blocks.reserve(core_min((size_t)sub.chunkSize, core_max(offset * 2, offset + n)));
				}
				blocks.resize(offset + n);
				if (stream.read(blocks.data() + offset, n) != n) {
					return false;
				}
			}
			break;
		}
		case priv::CHUNK_ID_SHAPE_POINT_V6:
		case priv::CHUNK_ID_SHAPE_POINT_ROTATION_V6: {
			const int64_t pointBytes = remaining - stream.remaining() + sub.chunkSize;
			missingRotationBytes += sub.chunkId == priv::CHUNK_ID_SHAPE_POINT_V6 ? pointBytes : -pointBytes;
			core::String key;
			math::Vec3f value;
			wrapBool(stream.readPascalStringUInt8(key))
			wrapBool(io::readVec3(stream, value))
			if (!math::all(math::isfinite(value))) {
				Log::warn("Ignoring invalid point in %s", filename.c_str());
				break;
			}
			scenegraph::SceneGraphNode *point = nullptr;
			for (auto &candidate : points) {
				if (candidate.name() == key) {
					point = &candidate;
					break;
				}
			}
			if (!point) {
				points.emplace_back(scenegraph::SceneGraphNodeType::Point);
				point = &points.back();
				point->setName(key);
			}
			if (sub.chunkId == priv::CHUNK_ID_SHAPE_POINT_V6) {
				point->transform(0).setLocalTranslation(value);
			} else {
				point->transform(0).setLocalOrientation(fromCubzh(value));
			}
			break;
		}
		default:
			wrap(stream.skipDelta(sub.chunkSize))
			break;
		}
		if (stream.pos() != end) {
			return false;
		}
	}
	if (!sceneGraph) {
		return true;
	}
	if (!math::all(math::isfinite(pos))) {
		Log::warn("Resetting invalid translation in %s", filename.c_str());
		pos = math::Vec3f(0);
	}
	if (!math::all(math::isfinite(angles)) || !math::all(math::isfinite(scale)) || !math::all(math::isfinite(pivot))) {
		Log::warn("Invalid shape transform in %s", filename.c_str());
		return false;
	}
	const bool group = width == 0 && height == 0 && depth == 0;
	const uint64_t count = (uint64_t)width * height * depth;
	if (!hasSize || (!group && (!hasBlocks || count == 0)) || count != blocks.size() || parentId > shapes.size()) {
		return false;
	}
	scenegraph::SceneGraphNode node(group ? scenegraph::SceneGraphNodeType::Group
										  : scenegraph::SceneGraphNodeType::Model);
	node.setName(name);
	node.setVisible(!hidden);
	if (shapeId) {
		node.setProperty("shapeId", core::String::format("%u", shapeId));
	}
	const math::Vec3f size(width, height, depth);
	if (!hasPivot) {
		pivot = size * 0.5f;
	}
	if (hasCollider) {
		if (group) {
			// A group has no volume to carry the normalized pivot.
			colliderMins -= pivot;
			colliderMaxs -= pivot;
		}
		const auto bounds = mirrorCollider(colliderMins, colliderMaxs, size.x);
		const core::String value = scenegraph::SceneGraphNode::encodeColliderBounds(bounds);
		if (!value.empty()) {
			node.setProperty(scenegraph::PropPhysicsColliderBounds, value);
			node.setPhysicsBodyType(scenegraph::PhysicsBodyType::Static);
		} else {
			Log::warn("Ignoring invalid collision box in %s", filename.c_str());
		}
	}
	if (!group) {
		node.createVolume(voxel::Region(0, 0, 0, width - 1, height - 1, depth - 1));
		node.setPalette(nodePalette);
		node.setPivot(math::Vec3f(width - pivot.x, pivot.y, pivot.z) / size);
		for (int x = 0; x < width; ++x) {
			for (int y = 0; y < height; ++y) {
				for (int z = 0; z < depth; ++z) {
					const size_t index =
						v5 ? ((size_t)z * height + y) * width + x : ((size_t)x * height + y) * depth + z;
					const uint8_t color = blocks[index];
					if (color != emptyPaletteIndex()) {
						node.volume()->setVoxel(width - 1 - x, y, z, voxel::createVoxel(nodePalette, color));
					}
				}
			}
		}
	}
	pos.x = -pos.x;
	auto &transform = node.transform(0);
	transform.setLocalTranslation(pos);
	transform.setLocalOrientation(fromCubzh(angles));
	transform.setLocalScale(scale);
	const int id = sceneGraph->emplace(core::move(node), parentId ? shapes[parentId - 1] : 0);
	if (id == InvalidNodeId) {
		return false;
	}
	shapes.push_back(id);
	for (auto &point : points) {
		auto &t = point.transform(0);
		math::Vec3f offset = t.localTranslation() - pivot;
		offset.x = -offset.x;
		t.setLocalTranslation(offset);
		if (sceneGraph->emplace(core::move(point), id) == InvalidNodeId) {
			return false;
		}
	}
	return true;
}

bool CubzhFormat::loadChunks(const core::String &filename, const Header &header, io::SeekableReadStream &stream,
							 scenegraph::SceneGraph *sceneGraph, palette::Palette &palette) const {
	const bool v5 = header.version == 5;
	uint8_t paletteId = v5 ? 2 : 1;
	bool filePalette = false;
	core::DynamicArray<int> shapes;
	if (header.totalSize > stream.remaining()) {
		return false;
	}
	const int64_t end = stream.pos() + header.totalSize;
	while (stream.pos() < end) {
		Chunk chunk;
		wrapBool(loadChunkHeader(header, stream, chunk))
		if (chunk.chunkSize > end - stream.pos()) {
			return false;
		}
		ChunkChecker check(stream, chunk);
		CubzhReadStream data(chunk, stream);
		if (chunk.chunkId == priv::CHUNK_ID_PALETTE_LEGACY_V6 || (!v5 && chunk.chunkId == priv::CHUNK_ID_PALETTE_V6)) {
			wrapBool(readPalette(data, palette, v5, chunk.chunkId == priv::CHUNK_ID_PALETTE_LEGACY_V6))
			if (!sceneGraph) {
				return true;
			}
			filePalette = true;
		} else if (!v5 && chunk.chunkId == priv::CHUNK_ID_PALETTE_ID_V6) {
			wrap(data.readUInt8(paletteId))
		} else if (chunk.chunkId == (v5 ? priv::CHUNK_ID_SHAPE_V5 : priv::CHUNK_ID_SHAPE_V6)) {
			if (shapes.empty() && !filePalette) {
				wrapBool(defaultPalette(paletteId, palette))
			}
			wrapBool(loadShape(filename, header, data, sceneGraph, palette, shapes))
			if (!sceneGraph) {
				return true;
			}
		} else {
			wrap(stream.skipDelta(chunk.chunkSize))
		}
	}
	return true;
}

bool CubzhFormat::loadGroupsPalette(const core::String &filename, const io::ArchivePtr &archive,
									scenegraph::SceneGraph &sceneGraph, palette::Palette &palette,
									const LoadContext &ctx) {
	ctx.setProgressText("Cubzh");
	ctx.setProgress(0.0f);
	core::ScopedPtr<io::SeekableReadStream> stream(archive->readStream(filename));
	if (!stream) {
		Log::error("Could not open file %s", filename.c_str());
		return 0;
	}
	Header header;
	wrapBool(loadHeader(*stream, header))
	Log::debug("Found version %d", header.version);
	wrapBool(loadChunks(filename, header, *stream, &sceneGraph, palette))
	ctx.setProgress(1.0f);
	return true;
}

size_t CubzhFormat::loadPalette(const core::String &filename, const io::ArchivePtr &archive, palette::Palette &palette, const LoadContext &ctx) {
	core::ScopedPtr<io::SeekableReadStream> stream(archive->readStream(filename));
	if (!stream) {
		Log::error("Could not open file %s", filename.c_str());
		return 0;
	}
	Header header;
	wrapBool(loadHeader(*stream, header))
	wrapBool(loadChunks(filename, header, *stream, nullptr, palette))
	return palette.size();
}

image::ImagePtr CubzhFormat::loadScreenshot(const core::String &filename, const io::ArchivePtr &archive, const LoadContext &ctx) {
	core::ScopedPtr<io::SeekableReadStream> stream(archive->readStream(filename));
	if (!stream) {
		Log::error("Could not open file %s", filename.c_str());
		return image::ImagePtr();
	}
	Header header;
	if (!loadHeader(*stream, header)) {
		Log::error("Failed to read header");
		return image::ImagePtr();
	}
	while (!stream->eos()) {
		Chunk chunk;
		if (!loadChunkHeader(header, *stream, chunk)) {
			return image::ImagePtr();
		}
		if (chunk.chunkId == priv::CHUNK_ID_PREVIEW) {
			image::ImagePtr img = image::createEmptyImage(core::string::extractFilename(filename) + ".png");
			img->load(image::ImageType::PNG, *stream, chunk.chunkSize);
			return img;
		}
		if (stream->skipDelta(chunk.chunkSize) != 0) {
			Log::error("Failed to skip chunk %d with size %d", chunk.chunkId, chunk.chunkSize);
			break;
		}
	}
	return image::ImagePtr();
}

#undef wrap
#undef wrapBool

#define wrapBool(read)                                                                                                 \
	if (!(read)) {                                                                                                     \
		Log::error("Could not save 3zh file: Not enough data in stream " CORE_STRINGIFY(read));                        \
		return false;                                                                                                  \
	}

static bool writePalette(io::WriteStream &stream, const palette::Palette &palette) {
	// Index 255 is reserved for air and has already been remapped by PaletteFormat.
	const int count = core_min(palette.colorCount(), 255);
	wrapBool(stream.writeUInt8(count))
	for (int i = 0; i < count; ++i) {
		const color::RGBA rgba = palette.color(i);
		wrapBool(stream.writeUInt8(rgba.r))
		wrapBool(stream.writeUInt8(rgba.g))
		wrapBool(stream.writeUInt8(rgba.b))
		wrapBool(stream.writeUInt8(rgba.a))
	}
	for (int i = 0; i < count; ++i) {
		wrapBool(stream.writeBool(palette.hasEmit(i)))
	}
	return true;
}

bool CubzhFormat::savePointNodes(const scenegraph::SceneGraph &sceneGraph, const scenegraph::SceneGraphNode &node,
								 io::SeekableWriteStream &ws, const math::Vec3f &pivot) const {
	for (const core::UUID &uuid : node.children()) {
		const scenegraph::SceneGraphNode *child = sceneGraph.findNodeByUUID(uuid);
		if (!child || child->type() != scenegraph::SceneGraphNodeType::Point) {
			continue;
		}
		if (child->name().size() > UINT8_MAX) {
			return false;
		}
		const auto &transform = child->transform(0);
		math::Vec3f pos = transform.localTranslation();
		pos.x = -pos.x;
		pos += pivot;
		for (int id : {priv::CHUNK_ID_SHAPE_POINT_V6, priv::CHUNK_ID_SHAPE_POINT_ROTATION_V6}) {
			WriteSubChunkStream sub(id, ws);
			const math::Vec3f value = id == priv::CHUNK_ID_SHAPE_POINT_V6 ? pos : toCubzh(transform.localOrientation());
			wrapBool(sub.writePascalStringUInt8(child->name()))
			wrapBool(sub.writeFloat(value.x))
			wrapBool(sub.writeFloat(value.y))
			wrapBool(sub.writeFloat(value.z))
		}
	}
	return true;
}

bool CubzhFormat::saveModelNode(const scenegraph::SceneGraph &sceneGraph, const scenegraph::SceneGraphNode &node,
								io::SeekableWriteStream &stream, uint16_t shapeId, uint16_t parentId) const {
	const voxel::RawVolume *volume = node.isAnyModelNode() ? sceneGraph.resolveVolume(node) : nullptr;
	if (!volume && !node.isGroupNode()) {
		return false;
	}
	const math::Vec3i dimensions = volume ? volume->region().getDimensionsInVoxels() : math::Vec3i(0);
	if (dimensions.x > UINT16_MAX || dimensions.y > UINT16_MAX || dimensions.z > UINT16_MAX) {
		return false;
	}
	WriteChunkStream ws(priv::CHUNK_ID_SHAPE_V6, stream);
	{
		WriteSubChunkStream sub(priv::CHUNK_ID_SHAPE_ID_V6, ws);
		wrapBool(sub.writeUInt16(shapeId))
	}
	if (parentId != 0) {
		WriteSubChunkStream sub(priv::CHUNK_ID_SHAPE_PARENT_ID_V6, ws);
		wrapBool(sub.writeUInt16(parentId))
	}
	{
		WriteSubChunkStream sub(priv::CHUNK_ID_SHAPE_TRANSFORM_V6, ws);
		scenegraph::KeyFrameIndex keyFrameIdx = 0;
		const scenegraph::SceneGraphTransform &transform = node.transform(keyFrameIdx);
		const math::Vec3f pos = transform.localTranslation();
		const math::Vec3f eulerAngles = toCubzh(transform.localOrientation());
		const math::Vec3f scale = transform.localScale();
		// negate X to convert back from vengi's coordinate system to cubzh's
		wrapBool(sub.writeFloat(-pos.x))
		wrapBool(sub.writeFloat(pos.y))
		wrapBool(sub.writeFloat(pos.z))

		wrapBool(sub.writeFloat(eulerAngles.x))
		wrapBool(sub.writeFloat(eulerAngles.y))
		wrapBool(sub.writeFloat(eulerAngles.z))
		wrapBool(sub.writeFloat(scale.x))
		wrapBool(sub.writeFloat(scale.y))
		wrapBool(sub.writeFloat(scale.z))
	}
	math::Vec3f pivot = node.pivot() * math::Vec3f(dimensions);
	pivot.x = dimensions.x - pivot.x;
	{
		WriteSubChunkStream sub(priv::CHUNK_ID_SHAPE_PIVOT_V6, ws);
		wrapBool(sub.writeFloat(pivot.x))
		wrapBool(sub.writeFloat(pivot.y))
		wrapBool(sub.writeFloat(pivot.z))
	}
	// Blip creates a static body whenever this optional chunk is present.
	math::AABB<float> bounds;
	if (node.physicsBodyType() == scenegraph::PhysicsBodyType::Static && node.physicsColliderBounds(bounds)) {
		const math::Vec3f origin = volume ? volume->region().getLowerCornerf() : math::Vec3f(0.0f);
		const auto box = mirrorCollider(bounds.mins() - origin, bounds.maxs() - origin, (float)dimensions.x);
		WriteSubChunkStream sub(priv::CHUNK_ID_OBJECT_COLLISION_BOX_V6, ws);
		for (const math::Vec3f &corner : {box.mins(), box.maxs()}) {
			wrapBool(sub.writeFloat(corner.x))
			wrapBool(sub.writeFloat(corner.y))
			wrapBool(sub.writeFloat(corner.z))
		}
	}
	if (volume) {
		WriteSubChunkStream sub(priv::CHUNK_ID_SHAPE_PALETTE_V6, ws);
		wrapBool(writePalette(sub, node.palette()))
	}
	{
		WriteSubChunkStream sub(priv::CHUNK_ID_OBJECT_IS_HIDDEN_V6, ws);
		wrapBool(sub.writeBool(!node.visible()))
	}
	{
		WriteSubChunkStream sub(priv::CHUNK_ID_SHAPE_SIZE_V6, ws);
		wrapBool(sub.writeUInt16(dimensions.x))
		wrapBool(sub.writeUInt16(dimensions.y))
		wrapBool(sub.writeUInt16(dimensions.z))
	}
	{
		WriteSubChunkStream sub(priv::CHUNK_ID_SHAPE_BLOCKS_V6, ws);
		if (volume) {
			const voxel::Region &region = volume->region();
			const uint8_t emptyColorIndex = (uint8_t)emptyPaletteIndex();
			for (int x = region.getUpperX(); x >= region.getLowerX(); x--) {
				for (int y = region.getLowerY(); y <= region.getUpperY(); y++) {
					for (int z = region.getLowerZ(); z <= region.getUpperZ(); z++) {
						const voxel::Voxel &voxel = volume->voxel(x, y, z);
						if (voxel::isAir(voxel.getMaterial())) {
							wrapBool(sub.writeUInt8(emptyColorIndex))
						} else {
							wrapBool(sub.writeUInt8(voxel.getColor()))
						}
					}
				}
			}
		}
	}
	if (node.name().size() > UINT8_MAX) {
		return false;
	}
	if (!node.name().empty()) {
		wrapBool(ws.writeUInt8(priv::CHUNK_ID_SHAPE_NAME_V6))
		wrapBool(ws.writePascalStringUInt8(node.name()))
	}
	return savePointNodes(sceneGraph, node, ws, pivot);
}

bool CubzhFormat::saveChildren(const scenegraph::SceneGraph &sceneGraph, const scenegraph::SceneGraphNode &parent,
							io::SeekableWriteStream &stream, uint16_t parentId, uint16_t &lastId) const {
	// Blip resolves parent IDs as one-based indices in the serialized shape list.
	for (const core::UUID &uuid : parent.children()) {
		const auto *node = sceneGraph.findNodeByUUID(uuid);
		if (!node) {
			return false;
		}
		uint16_t id = parentId;
		if (node->isAnyModelNode() || node->isGroupNode()) {
			if (lastId == UINT16_MAX) {
				return false;
			}
			id = ++lastId;
			wrapBool(saveModelNode(sceneGraph, *node, stream, id, parentId))
		}
		wrapBool(saveChildren(sceneGraph, *node, stream, id, lastId))
	}
	return true;
}

bool CubzhFormat::saveGroups(const scenegraph::SceneGraph &sceneGraph, const core::String &filename,
							const io::ArchivePtr &archive, const SaveContext &ctx) {
	core::ScopedPtr<io::SeekableWriteStream> stream(archive->writeStream(filename));
	if (!stream) {
		Log::error("Could not open file %s", filename.c_str());
		return false;
	}
	stream->write("CUBZH!", 6);
	wrapBool(stream->writeUInt32(6)) // version
	wrapBool(stream->writeUInt8(1))	 // zip compression
	const int64_t totalSizePos = stream->pos();
	wrapBool(stream->writeUInt32(0)) // total size is written at the end
	const int64_t afterHeaderPos = stream->pos();

	ThumbnailContext thumbnailCtx;
	thumbnailCtx.outputSize = math::Vec2i(128);
	const image::ImagePtr &image = createThumbnail(sceneGraph, ctx.thumbnailCreator, thumbnailCtx);
	if (image && image->isLoaded()) {
		WriteChunkStream ws(priv::CHUNK_ID_PREVIEW, *stream);
		image->writePNG(ws);
	}

	{
		WriteChunkStream ws(priv::CHUNK_ID_PALETTE_V6, *stream);
		wrapBool(writePalette(ws, sceneGraph.firstPalette()))
	}
	uint16_t lastId = 0;
	wrapBool(saveChildren(sceneGraph, sceneGraph.root(), *stream, 0, lastId))

	const uint32_t totalSize = stream->size() - afterHeaderPos;
	if (stream->seek(totalSizePos) == -1) {
		Log::error("Failed to seek to the total size position in the header");
		return false;
	}
	wrapBool(stream->writeUInt32(totalSize))
	stream->seek(0, SEEK_END);

	return true;
}

#undef wrapBool

} // namespace voxelformat
