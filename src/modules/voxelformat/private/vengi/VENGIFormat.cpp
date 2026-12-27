/**
 * @file
 */

#include "VENGIFormat.h"
#include "voxel/VolumeTileDispatch.h"
#include "app/ForParallel.h"
#include "core/Algorithm.h"
#include "core/ArrayLength.h"
#include "core/FourCC.h"
#include "core/ConfigVar.h"
#include "core/Log.h"
#include "core/ScopedPtr.h"
#include "core/StandardLib.h"
#include "core/Var.h"
#include "core/collection/Array.h"
#include "core/collection/Buffer.h"
#include "io/ZipReadStream.h"
#include "io/ZipWriteStream.h"
#include "palette/Material.h"
#include "palette/NormalPalette.h"
#include "palette/PaletteView.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNode.h"
#include "scenegraph/SceneGraphNodeData.h"
#include "palette/Palette.h"
#include "voxel/RawVolume.h"
#include "voxel/Voxel.h"
#include "math/Mat4f.h"
#include "math/Vec3i.h"
#include "math/Vec3f.h"
#include <string.h>


#define wrapBool(action)                                                                                               \
	if ((action) != true) {                                                                                            \
		Log::error("Error: Failed to execute " CORE_STRINGIFY(action) " (line %i)", (int)__LINE__);                    \
		return false;                                                                                                  \
	}

#define wrap(action)                                                                                                   \
	if ((action) == -1) {                                                                                              \
		Log::error("Error: Failed to execute " CORE_STRINGIFY(action) " (line %i)", (int)__LINE__);                    \
		return false;                                                                                                  \
	}

namespace voxelformat {

static constexpr uint32_t VengiVersion = 14;

static scenegraph::SceneGraphNodeType toNodeType(const core::String &type) {
	for (int i = 0; i < (int)scenegraph::SceneGraphNodeType::Max; ++i) {
		if (type == scenegraph::SceneGraphNodeTypeStr[i]) {
			return (scenegraph::SceneGraphNodeType)i;
		}
	}
	return scenegraph::SceneGraphNodeType::Max;
}

static scenegraph::InterpolationType toInterpolationType(const core::String &type) {
	for (int i = 0; i < lengthof(scenegraph::InterpolationTypeStr); ++i) {
		if (type == scenegraph::InterpolationTypeStr[i]) {
			return (scenegraph::InterpolationType)i;
		}
	}
	return scenegraph::InterpolationType::Max;
}

bool VENGIFormat::saveNodeProperties(const scenegraph::SceneGraph &sceneGraph, const scenegraph::SceneGraphNode &node,
									 io::WriteStream &stream) {
	const scenegraph::SceneGraphNodeProperties &properties = node.properties();
	if (properties.empty()) {
		return true;
	}
	wrapBool(stream.writeUInt32(FourCC('P', 'R', 'O', 'P')))
	wrapBool(stream.writeUInt32((uint32_t)properties.size()))
	using Entry = scenegraph::SceneGraphNodeProperties::KeyValue;
	core::Buffer<const Entry *> entries;
	entries.reserve(properties.size());
	for (const Entry *entry : properties) {
		entries.push_back(entry);
	}
	core::sort(entries.begin(), entries.end(), [](const Entry *a, const Entry *b) { return a->key < b->key; });
	for (const Entry *e : entries) {
		wrapBool(stream.writePascalStringUInt16LE(e->key))
		wrapBool(stream.writePascalStringUInt16LE(e->value))
	}
	return true;
}

bool VENGIFormat::saveNodeBlob(const scenegraph::SceneGraphNode &node, io::WriteStream &stream) {
	if (!node.hasBlobData()) {
		return true;
	}
	const scenegraph::SceneGraphNodeBlobData &blob = node.blobData();
	if (!node.isDataNode() || blob->size() > scenegraph::SceneGraphNodeData::MaxBlobBytes) {
		Log::error("Invalid attachment on node %i", node.id());
		return false;
	}
	wrapBool(stream.writeUInt32(FourCC('B', 'L', 'O', 'B')))
	wrapBool(stream.writeUInt32(FourCC('D', 'A', 'T', 'A')))
	wrapBool(stream.writeUInt32((uint32_t)blob->size()))
	wrapBool(stream.write(blob->data(), blob->size()) == (int)blob->size())
	return true;
}

bool VENGIFormat::saveAnimation(const scenegraph::SceneGraphNode &node, const core::String &animation,
								io::WriteStream &stream) {
	wrapBool(stream.writeUInt32(FourCC('A', 'N', 'I', 'M')))
	wrapBool(stream.writePascalStringUInt16LE(animation))
	for (const scenegraph::SceneGraphKeyFrame &keyframe : node.keyFrames(animation)) {
		wrapBool(saveNodeKeyFrame(keyframe, stream))
		if (keyframe.visibility != scenegraph::KeyFrameVisibility::Inherit) {
			wrapBool(stream.writeUInt32(FourCC('V', 'I', 'S', 'I')))
			wrapBool(stream.writeInt32(keyframe.frameIdx))
			wrapBool(stream.writeUInt32((uint32_t)keyframe.visibility))
		}
		if (keyframe.triggerEvent) {
			wrapBool(stream.writeUInt32(FourCC('E', 'V', 'N', 'T')))
			wrapBool(stream.writeInt32(keyframe.frameIdx))
		}
	}
	wrapBool(stream.writeUInt32(FourCC('E', 'N', 'D', 'A')))
	return true;
}

struct ColumnBytes {
	uint8_t *bytes = nullptr;
	int64_t *lens = nullptr;
	~ColumnBytes() {
		core_free(bytes);
		core_free(lens);
	}
};

bool VENGIFormat::saveNodeData(const scenegraph::SceneGraph &sceneGraph, const scenegraph::SceneGraphNode &node,
							   io::WriteStream &stream) {
	if (node.type() != scenegraph::SceneGraphNodeType::Model) {
		return true;
	}
	const voxel::RawVolume *v = node.volume();
	if (v == nullptr || !v->valid()) {
		Log::error("Model node has no volume");
		return false;
	}
	wrapBool(stream.writeUInt32(FourCC('D', 'A', 'T', 'A')))
	const voxel::Region &region = v->region();
	wrapBool(stream.writeInt32(region.getLowerX()))
	wrapBool(stream.writeInt32(region.getLowerY()))
	wrapBool(stream.writeInt32(region.getLowerZ()))
	wrapBool(stream.writeInt32(region.getUpperX()))
	wrapBool(stream.writeInt32(region.getUpperY()))
	wrapBool(stream.writeInt32(region.getUpperZ()))
	const int replaceIndex = core::getVar(cfg::VoxformatEmptyPaletteIndex)->intVal();
	int replacement = -1;
	if (replaceIndex != -1) {
		replacement = node.palette().findReplacement(replaceIndex);
		Log::debug("Looking for a similar color in the palette: %d", replacement);
	}
	const int32_t w = region.getWidthInVoxels();
	const int32_t h = region.getHeightInVoxels();
	const int32_t d = region.getDepthInVoxels();
	if (w <= 0 || h <= 0 || d <= 0 || (int64_t)h > (INT64_MAX / 4) / d) {
		Log::error("Volume is too large to save");
		return false;
	}
	// air is 1 byte, a solid voxel is bool + color + normal + bone
	const int64_t colCap = (int64_t)h * d * 4;
	if ((uint64_t)colCap > SIZE_MAX / (uint64_t)w) {
		Log::error("Volume is too large to save");
		return false;
	}
	ColumnBytes columns;
	columns.bytes = (uint8_t *)core_malloc((size_t)colCap * (size_t)w);
	columns.lens = (int64_t *)core_malloc(sizeof(int64_t) * (size_t)w);
	if (columns.bytes == nullptr || columns.lens == nullptr) {
		Log::error("Failed to allocate voxel save buffers");
		return false;
	}
	const voxel::Voxel *voxels = v->linearVoxels();
	const int64_t zStride = region.stride();
	const math::Vec3i &lower = region.getLowerCorner();
	app::for_parallel(0, w, [&](int start, int end) {
		if (voxels != nullptr) {
			for (int x = start; x < end; ++x) {
				uint8_t *p = columns.bytes + (int64_t)x * colCap;
				const uint8_t *begin = p;
				for (int y = 0; y < h; ++y) {
					const int64_t row = (int64_t)x + (int64_t)y * w;
					for (int z = 0; z < d; ++z) {
						const voxel::Voxel &voxel = voxels[row + (int64_t)z * zStride];
						if (isAir(voxel.getMaterial())) {
							*p++ = 1;
							continue;
						}
						*p++ = 0;
						*p++ = voxel.getColor() == replaceIndex ? (uint8_t)replacement : voxel.getColor();
						*p++ = voxel.getNormal();
						*p++ = voxel.getBoneIdx();
					}
				}
				columns.lens[x] = (int64_t)(p - begin);
			}
			return;
		}
		voxel::RawVolume::Sampler sampler(*v);
		for (int x = start; x < end; ++x) {
			uint8_t *p = columns.bytes + (int64_t)x * colCap;
			const uint8_t *begin = p;
			for (int y = 0; y < h; ++y) {
				sampler.setPosition(lower.x + x, lower.y + y, lower.z);
				for (int z = 0; z < d; ++z) {
					const voxel::Voxel &voxel = sampler.voxel();
					if (isAir(voxel.getMaterial())) {
						*p++ = 1;
						sampler.movePositiveZ();
						continue;
					}
					*p++ = 0;
					*p++ = voxel.getColor() == replaceIndex ? (uint8_t)replacement : voxel.getColor();
					*p++ = voxel.getNormal();
					*p++ = voxel.getBoneIdx();
					sampler.movePositiveZ();
				}
			}
			columns.lens[x] = (int64_t)(p - begin);
		}
	});
	for (int x = 0; x < w; ++x) {
		const int64_t n = columns.lens[x];
		if (n <= 0) {
			continue;
		}
		if (n > INT32_MAX || stream.write(columns.bytes + (int64_t)x * colCap, (size_t)n) != (int)n) {
			Log::error("Failed to write voxel column");
			return false;
		}
	}
	return true;
}

bool VENGIFormat::saveIKConstraint(const scenegraph::SceneGraph &sceneGraph, const scenegraph::SceneGraphNode &node,
								   io::WriteStream &stream) {
	if (!node.hasIKConstraint()) {
		return true;
	}
	const scenegraph::IKConstraint *ik = node.ikConstraint();
	wrapBool(stream.writeUInt32(FourCC('I', 'K', 'C', 'O')))
	int effectorFileId = InvalidNodeId;
	if (ik->hasEffector()) {
		const scenegraph::SceneGraphNode *effector = sceneGraph.findNodeByUUID(ik->effectorUUID);
		if (effector != nullptr) {
			effectorFileId = effector->id();
		}
	}
	wrapBool(stream.writeInt32(effectorFileId))
	wrapBool(stream.writeFloat(ik->rollMin))
	wrapBool(stream.writeFloat(ik->rollMax))
	wrapBool(stream.writeBool(ik->visible))
	wrapBool(stream.writeBool(ik->anchor))
	const scenegraph::SceneGraphNode *pole = sceneGraph.findNodeByUUID(ik->poleUUID);
	wrapBool(stream.writeInt32(pole ? pole->id() : InvalidNodeId))
	wrapBool(stream.writeFloat(ik->poleAngle))
	wrapBool(stream.writeUInt8((uint8_t)ik->axis))
	wrapBool(stream.writeBool(ik->hinge))
	wrapBool(stream.writeFloat(ik->rest.w))
	wrapBool(stream.writeFloat(ik->rest.x))
	wrapBool(stream.writeFloat(ik->rest.y))
	wrapBool(stream.writeFloat(ik->rest.z))
	wrapBool(stream.writeUInt32((uint32_t)ik->swingLimits.size()))
	for (const auto &swing : ik->swingLimits) {
		wrapBool(stream.writeFloat(swing.center.x))
		wrapBool(stream.writeFloat(swing.center.y))
		wrapBool(stream.writeFloat(swing.radius))
	}
	return true;
}

bool VENGIFormat::loadIKConstraint(scenegraph::SceneGraph &sceneGraph, scenegraph::SceneGraphNode &node,
								   uint32_t version, io::ReadStream &stream,
								   PendingIKEffectors &pendingIKEffectors) {
	scenegraph::IKConstraint ik;
	int fileEffectorId = InvalidNodeId;
	wrap(stream.readInt32(fileEffectorId))
	wrap(stream.readFloat(ik.rollMin))
	wrap(stream.readFloat(ik.rollMax))
	ik.visible = stream.readBool();
	ik.anchor = stream.readBool();
	if (version >= 13) {
		int pole;
		uint8_t axis;
		wrap(stream.readInt32(pole))
		wrap(stream.readFloat(ik.poleAngle))
		wrap(stream.readUInt8(axis))
		ik.axis = axis;
		ik.hinge = stream.readBool();
		wrap(stream.readFloat(ik.rest.w))
		wrap(stream.readFloat(ik.rest.x))
		wrap(stream.readFloat(ik.rest.y))
		wrap(stream.readFloat(ik.rest.z))
		if (!ik.validBasis()) {
			return false;
		}
		if (pole != InvalidNodeId) {
			pendingIKEffectors.push_back({node.id(), pole, true});
		}
	}
	uint32_t swingCount;
	wrap(stream.readUInt32(swingCount))
	ik.swingLimits.resize(swingCount);
	for (uint32_t i = 0; i < swingCount; ++i) {
		wrap(stream.readFloat(ik.swingLimits[i].center.x))
		wrap(stream.readFloat(ik.swingLimits[i].center.y))
		wrap(stream.readFloat(ik.swingLimits[i].radius))
	}
	node.setIkConstraint(ik);
	if (fileEffectorId != InvalidNodeId) {
		pendingIKEffectors.push_back({node.id(), fileEffectorId});
	}
	Log::debug("Loaded IK constraint with %u swing limits", swingCount);
	return true;
}

bool VENGIFormat::saveNodeKeyFrame(const scenegraph::SceneGraphKeyFrame &keyframe, io::WriteStream &stream) {
	wrapBool(stream.writeUInt32(FourCC('K', 'E', 'Y', 'F')))
	wrapBool(stream.writeUInt32(keyframe.frameIdx))
	wrapBool(stream.writeFloat(keyframe.ikInfluence))
	wrapBool(stream.writeBool(keyframe.longRotation))
	wrapBool(stream.writePascalStringUInt16LE(scenegraph::InterpolationTypeStr[(int)keyframe.interpolation]))
	const scenegraph::SceneGraphTransform &transform = keyframe.transform();
	const float *localMatrix = math::value_ptr(transform.localMatrix());
	for (int i = 0; i < 16; ++i) {
		wrapBool(stream.writeFloat(localMatrix[i]))
	}
	return true;
}

bool VENGIFormat::saveNodePaletteNormals(const scenegraph::SceneGraph &sceneGraph,
										const scenegraph::SceneGraphNode &node, io::WriteStream &stream) {
	if (!node.hasNormalPalette()) {
		return true;
	}
	wrapBool(stream.writeUInt32(FourCC('P', 'A', 'L', 'N')))
	const palette::NormalPalette &palette = node.normalPalette();
	wrapBool(stream.writeUInt32(palette.size()))
	for (size_t i = 0; i < palette.size(); ++i) {
		wrapBool(stream.writeUInt32(palette.normal(i).rgba))
	}
	return true;
}

bool VENGIFormat::saveNodePaletteColors(const scenegraph::SceneGraph &sceneGraph,
										const scenegraph::SceneGraphNode &node, io::WriteStream &stream) {
	wrapBool(stream.writeUInt32(FourCC('P', 'A', 'L', 'C')))
	const palette::Palette &palette = node.palette();
	wrapBool(stream.writePascalStringUInt16LE(palette.name()))
	wrapBool(stream.writeUInt32(palette.colorCount()))
	for (int i = 0; i < palette.colorCount(); ++i) {
		wrapBool(stream.writeUInt32(palette.color(i).rgba))
	}
	for (int i = 0; i < palette.colorCount(); ++i) {
		wrapBool(stream.writeUInt32(0)) // emit colors are not written anymore
	}
	const palette::PaletteIndicesArray &indices = palette.view().uiIndices();
	for (int i = 0; i < palette.colorCount(); ++i) {
		wrapBool(stream.writeUInt8(indices[i]))
	}
	for (int i = 0; i < palette.colorCount(); ++i) {
		wrapBool(stream.writePascalStringUInt16LE(palette.colorName(i)))
	}

	wrapBool(stream.writeUInt32(palette.colorCount()))
	for (int i = 0; i < palette.colorCount(); ++i) {
		const palette::Material &material = palette.material(i);
		wrapBool(stream.writeUInt32((uint32_t)material.type))
		wrapBool(stream.writeUInt8(palette::MaterialProperty::MaterialMax - 1))
		for (uint32_t n = 0u; n < palette::MaterialProperty::MaterialMax - 1; ++n) {
			const char *materialName = palette::MaterialPropertyNames[n];
			wrapBool(stream.writePascalStringUInt16LE(materialName))
			const palette::MaterialProperty property = (palette::MaterialProperty)(n + 1);
			const float value = material.value(property);
			wrapBool(stream.writeFloat(value));
		}
	}
	return true;
}

bool VENGIFormat::saveNodePaletteIdentifier(const scenegraph::SceneGraph &sceneGraph,
											const scenegraph::SceneGraphNode &node, io::WriteStream &stream) {
	wrapBool(stream.writeUInt32(FourCC('P', 'A', 'L', 'I')))
	wrapBool(stream.writePascalStringUInt16LE(node.palette().name()))
	return true;
}

bool VENGIFormat::saveNode(const scenegraph::SceneGraph &sceneGraph, io::WriteStream &stream,
						   const scenegraph::SceneGraphNode &node) {
	wrapBool(stream.writeUInt32(FourCC('N', 'O', 'D', 'E')))
	wrapBool(stream.writePascalStringUInt16LE(node.name()))
	wrapBool(stream.writePascalStringUInt16LE(scenegraph::SceneGraphNodeTypeStr[(int)node.type()]))
	wrapBool(stream.writeUUID(node.uuid()))
	wrapBool(stream.writeInt32(node.id()))
	const scenegraph::SceneGraphNode *referencedNode =
		node.hasReference() ? sceneGraph.findNodeByUUID(node.referenceUUID()) : nullptr;
	wrapBool(stream.writeInt32(referencedNode != nullptr ? referencedNode->id() : InvalidNodeId))
	wrapBool(stream.writeBool(node.visible()))
	wrapBool(stream.writeBool(node.locked()))
	wrapBool(stream.writeFloat(node.opacity()))
	wrapBool(stream.writeUInt32(node.color().rgba))
	wrapBool(stream.writeFloat(node.pivot().x))
	wrapBool(stream.writeFloat(node.pivot().y))
	wrapBool(stream.writeFloat(node.pivot().z))
	wrapBool(saveNodeProperties(sceneGraph, node, stream))
	wrapBool(saveNodeBlob(node, stream))
	if (node.palette().isBuiltIn()) {
		wrapBool(saveNodePaletteIdentifier(sceneGraph, node, stream))
	} else {
		wrapBool(saveNodePaletteColors(sceneGraph, node, stream))
	}
	wrapBool(saveNodePaletteNormals(sceneGraph, node, stream))
	wrapBool(saveNodeData(sceneGraph, node, stream))
	wrapBool(saveIKConstraint(sceneGraph, node, stream))
	for (const core::String &animation : sceneGraph.animations()) {
		wrapBool(saveAnimation(node, animation, stream))
	}
	for (const core::UUID &childUUID : node.children()) {
		const scenegraph::SceneGraphNode *child = sceneGraph.findNodeByUUID(childUUID);
		if (child == nullptr) {
			continue;
		}
		wrapBool(saveNode(sceneGraph, stream, *child))
	}
	wrapBool(stream.writeUInt32(FourCC('E', 'N', 'D', 'N')))
	return true;
}

bool VENGIFormat::loadNodeProperties(scenegraph::SceneGraph &sceneGraph, scenegraph::SceneGraphNode &node,
									 uint32_t version, io::ReadStream &stream) {
	uint32_t propertyCount;
	wrap(stream.readUInt32(propertyCount))
	Log::debug("Load %u properties", propertyCount);
	for (uint32_t i = 0; i < propertyCount; ++i) {
		core::String key, value;
		wrapBool(stream.readPascalStringUInt16LE(key))
		wrapBool(stream.readPascalStringUInt16LE(value))
		node.setProperty(key, value);
	}
	return true;
}

bool VENGIFormat::loadNodeBlob(scenegraph::SceneGraphNode &node, uint32_t version, io::ReadStream &stream) {
	if (version < 10) {
		Log::error("Unexpected BLOB chunk in vengi version %u", version);
		return false;
	}
	uint32_t subType = 0;
	wrap(stream.readUInt32(subType))
	uint32_t size = 0;
	wrap(stream.readUInt32(size))
	if (subType == FourCC('D', 'A', 'T', 'A')) {
		if (!node.isDataNode() || node.hasBlobData() || size == 0 || size > scenegraph::SceneGraphNodeData::MaxBlobBytes) {
			Log::error("Invalid BLOB subtype 0x%08x or size %u on node %i", subType, size, node.id());
			return false;
		}
		scenegraph::BlobData bytes(size);
		size_t offset = 0;
		while (offset < size) {
			const int read = stream.read(bytes.data() + offset, size - offset);
			if (read <= 0) {
				Log::error("Unexpected EOF reading blob on node %i", node.id());
				return false;
			}
			offset += (size_t)read;
		}
		scenegraph::toDataNode(node).setBlobData(core::make_shared<scenegraph::BlobData>(core::move(bytes)));
		return true;
	}
	constexpr uint32_t MaxUnknownBlobBytes = 64u * 1024u * 1024u;
	if (size > MaxUnknownBlobBytes) {
		Log::error("Unknown node BLOB subType 0x%08x size %u exceeds limit", subType, size);
		return false;
	}
	Log::warn("Skipping unknown node BLOB subType 0x%08x (%u bytes) on node %i", subType, size, node.id());
	uint8_t scratch[4096];
	size_t remaining = size;
	while (remaining > 0) {
		const size_t chunk = remaining < sizeof(scratch) ? remaining : sizeof(scratch);
		const int read = stream.read(scratch, chunk);
		if (read <= 0) {
			Log::error("Unexpected EOF skipping unknown node BLOB subType 0x%08x on node %i", subType, node.id());
			return false;
		}
		remaining -= (size_t)read;
	}
	return true;
}

struct StreamVoxelReader {
	io::ReadStream &stream;
	int32_t skipAir(int32_t) const {
		return 0;
	}
	bool u8(uint8_t &out) {
		return stream.read(&out, 1) == 1;
	}
};

struct PointerVoxelReader {
	const uint8_t *p;
	const uint8_t *end;
	int32_t skipAir(int32_t remaining) {
		// Each air voxel is one nonzero byte. Stop at the next solid marker or row boundary.
		const size_t n = core_min((size_t)remaining, (size_t)(end - p));
		const uint8_t *solid = (const uint8_t *)memchr(p, 0, n);
		const int32_t skipped = solid ? (int32_t)(solid - p) : (int32_t)n;
		p += skipped;
		return skipped;
	}
	bool u8(uint8_t &out) {
		if (p >= end) {
			return false;
		}
		out = *p++;
		return true;
	}
};

template<typename Reader>
static bool loadVoxels(Reader &reader, voxel::RawVolume &volume, const palette::Palette &palette, uint32_t version) {
	const voxel::Region &region = volume.region();
	voxel::Voxel *data = volume.linearVoxels();
	const math::Vec3i &lower = region.getLowerCorner();
	const int32_t w = region.getWidthInVoxels();
	const int32_t h = region.getHeightInVoxels();
	const int32_t d = region.getDepthInVoxels();
	const int64_t zStride = region.stride();
	// Buffer one brick-wide X slab. Keep the streaming path for very large cross sections.
	constexpr int side = voxel::SparseChunk::BrickSide;
	const int tilesZ = (d - 1) / side + 1;
	const int64_t slab = (int64_t)((h - 1) / side + 1) * tilesZ;
	const bool tiled = volume.isSparseAirDefault() && slab <= 4096;
	core::Buffer<int> slots;
	core::DynamicArray<voxel::ParallelTileWriter> tiles;
	core::DynamicArray<voxel::RawVolume::PreparedTileBrick> prepared;
	if (tiled) {
		slots.resize((size_t)slab);
		tiles.reserve((size_t)slab);
		prepared.reserve((size_t)slab);
	}
	voxel::Voxel column[voxel::SparseChunk::Side];
	for (int32_t x = 0; x < w; ++x) {
		for (int32_t y = 0; y < h; ++y) {
			const int64_t row = (int64_t)x + (int64_t)y * w;
			int32_t count = 0;
			const auto flush = [&](int32_t end) {
				const bool ok = count == 0 ||
								volume.setVoxelsColumn(lower.x + x, lower.y + y, lower.z + (end - count), count, column);
				count = 0;
				return ok;
			};
			for (int32_t z = 0; z < d; ++z) {
				uint8_t air = 0;
				if (!reader.u8(air)) {
					return false;
				}
				if ((air != 0 || count == lengthof(column)) && !flush(z)) {
					return false;
				}
				if (air != 0) {
					z += reader.skipAir(d - z - 1);
					continue;
				}
				uint8_t color = 0;
				uint8_t normal = NO_NORMAL;
				uint8_t bone = 0;
				uint8_t normalIndex = NO_NORMAL;
				if (version >= 4u) {
					if (!reader.u8(color) || !reader.u8(normal)) {
						return false;
					}
					if (version >= 8u && !reader.u8(bone)) {
						return false;
					}
					// with version 6 NO_NORMAL was changed from 255 to 0
					if (version <= 6) {
						normalIndex = normal == 0xFF ? NO_NORMAL : normal + NORMAL_PALETTE_OFFSET;
					} else {
						normalIndex = normal;
					}
				} else if (!reader.u8(color)) {
					return false;
				}
				const voxel::Voxel vox = voxel::createVoxel(palette, color, normalIndex, 0u, bone);
				if (data != nullptr) {
					data[row + (int64_t)z * zStride].overwrite(vox);
				} else if (tiled) {
					int &slot = slots[(y / side) * tilesZ + z / side];
					if (slot == 0) {
						const math::Vec3i local(x / side * side, y / side * side, z / side * side);
						tiles.emplace_back(region, &volume, lower, local, volume.sparseDefaultVoxel());
						slot = (int)tiles.size();
					}
					tiles[slot - 1].setVoxelOverwrite(lower.x + x, lower.y + y, lower.z + z, vox);
				} else {
					column[count++].overwrite(vox);
				}
			}
			if (!flush(d)) {
				return false;
			}
		}
		if (tiled && ((x + 1) % side == 0 || x + 1 == w) && !tiles.empty()) {
			for (const voxel::ParallelTileWriter &tile : tiles) {
				if (tile.modified()) {
					prepared.push_back(tile.finalizeSparse());
				}
			}
			volume.adoptPreparedSparseBricks(prepared);
			tiles.clear();
			core_memset(slots.data(), 0, slots.size() * sizeof(int));
		}
	}
	return true;
}

bool VENGIFormat::loadNodeData(scenegraph::SceneGraph &sceneGraph, scenegraph::SceneGraphNode &node, uint32_t version,
							   io::ZipReadStream &stream) {
	math::Vec3i mins, maxs;
	wrap(stream.readInt32(mins.x))
	wrap(stream.readInt32(mins.y))
	wrap(stream.readInt32(mins.z))
	wrap(stream.readInt32(maxs.x))
	wrap(stream.readInt32(maxs.y))
	wrap(stream.readInt32(maxs.z))
	Log::debug("Load region of %i:%i:%i %i:%i:%i", mins.x, mins.y, mins.z, maxs.x, maxs.y, maxs.z);
	const voxel::Region region(mins, maxs);
	voxel::RawVolume *v = new voxel::RawVolume(region);
	if (!v->valid()) {
		delete v;
		Log::error("Failed to allocate volume");
		return false;
	}
	node.setVolume(v);
	const palette::Palette &palette = node.palette();

	int64_t available = 0;
	const uint8_t *cursor = stream.peek(available);
	if (cursor != nullptr) {
		PointerVoxelReader reader{cursor, cursor + available};
		if (!loadVoxels(reader, *v, palette, version)) {
			Log::error("Failed to read voxel data");
			return false;
		}
		stream.consume((int64_t)(reader.p - cursor));
		return true;
	}
	StreamVoxelReader reader{stream};
	if (!loadVoxels(reader, *v, palette, version)) {
		Log::error("Failed to read voxel data");
		return false;
	}
	return true;
}

bool VENGIFormat::loadNodePaletteNormals(scenegraph::SceneGraph &sceneGraph, scenegraph::SceneGraphNode &node,
										uint32_t version, io::ReadStream &stream) {
	palette::NormalPalette normalPalette;
	uint32_t normalCount;
	wrap(stream.readUInt32(normalCount))
	Log::debug("Load node normal palette with %u normals", normalCount);
	core::Array<color::RGBA, palette::NormalPaletteMaxNormals> normals;
	for (size_t i = 0; i < normalCount; ++i) {
		wrap(stream.readUInt32(normals[i].rgba))
	}
	normalPalette.loadNormalMap(normals.data(), normalCount);
	node.setNormalPalette(normalPalette);
	return true;
}

bool VENGIFormat::loadNodePaletteColors(scenegraph::SceneGraph &sceneGraph, scenegraph::SceneGraphNode &node,
										uint32_t version, io::ReadStream &stream) {
	palette::Palette palette;
	if (version >= 5) {
		core::String name;
		wrapBool(stream.readPascalStringUInt16LE(name))
		palette.setName(name);
	}
	uint32_t colorCount;
	wrap(stream.readUInt32(colorCount))
	Log::debug("Load node palette with %u color", colorCount);
	palette.setSize((int)colorCount);
	color::RGBA colors[palette::PaletteMaxColors];
	for (int i = 0; i < palette.colorCount(); ++i) {
		wrap(stream.readUInt32(colors[i].rgba))
	}
	color::RGBA emitColors[palette::PaletteMaxColors];
	for (int i = 0; i < palette.colorCount(); ++i) {
		wrap(stream.readUInt32(emitColors[i].rgba))
	}
	palette::PaletteIndicesArray &indices = palette.view().uiIndices();
	for (int i = 0; i < palette.colorCount(); ++i) {
		wrap(stream.readUInt8(indices[i]))
	}
	if (version >= 5) {
		for (int i = 0; i < palette.colorCount(); ++i) {
			core::String colorName;
			wrapBool(stream.readPascalStringUInt16LE(colorName))
			palette.setColorName(i, colorName);
		}
	}

	for (int i = 0; i < palette.colorCount(); ++i) {
		palette.setColor(i, colors[i]);
	}
	uint32_t materialCount;
	wrap(stream.readUInt32(materialCount))

	// old non-material save
	if (materialCount == 0u) {
		for (int i = 0; i < palette.colorCount(); ++i) {
			palette.setEmit(i, emitColors[i].a > 0 ? 1.0f : 0.0f);
		}
	}

	for (uint32_t i = 0; i < materialCount; ++i) {
		uint32_t type;
		wrap(stream.readUInt32(type))
		palette.setMaterialType(i, (palette::MaterialType)type);
		uint8_t propertyCount;
		wrap(stream.readUInt8(propertyCount))
		for (uint8_t n = 0; n < propertyCount; ++n) {
			core::String name;
			wrapBool(stream.readPascalStringUInt16LE(name))
			float value;
			wrap(stream.readFloat(value))
			if (name == "glossiness") {
				name = MaterialPropertyName(palette::MaterialProperty::MaterialPhase);
			}
			palette.setMaterialProperty(i, name, value);
		}
	}
	node.setPalette(palette);
	return true;
}

bool VENGIFormat::loadNodePaletteIdentifier(scenegraph::SceneGraph &sceneGraph, scenegraph::SceneGraphNode &node,
											uint32_t version, io::ReadStream &stream) {
	core::String name;
	wrapBool(stream.readPascalStringUInt16LE(name))
	palette::Palette palette;
	Log::debug("Load node palette %s", name.c_str());
	palette.load(name.c_str());
	if (palette.colorCount() == 0) {
		Log::error("Failed to load built-in palette %s", name.c_str());
		return false;
	}
	node.setPalette(palette);
	return true;
}

bool VENGIFormat::loadAnimation(scenegraph::SceneGraph &sceneGraph, scenegraph::SceneGraphNode &node, uint32_t version,
								io::ReadStream &stream) {
	core::String animation;
	wrapBool(stream.readPascalStringUInt16LE(animation))
	Log::debug("Load node animation %s", animation.c_str());
	sceneGraph.addAnimation(animation);
	node.setAnimation(animation);
	while (!stream.eos()) {
		uint32_t chunkMagic;
		wrap(stream.readUInt32(chunkMagic))
		if (chunkMagic == FourCC('K', 'E', 'Y', 'F')) {
			if (!loadNodeKeyFrame(sceneGraph, node, version, stream)) {
				return false;
			}
		} else if (chunkMagic == FourCC('V', 'I', 'S', 'I')) {
			scenegraph::FrameIndex frame;
			uint32_t visibility;
			wrap(stream.readInt32(frame))
			wrap(stream.readUInt32(visibility))
			scenegraph::KeyFrameIndex key;
			if (visibility > (uint32_t)scenegraph::KeyFrameVisibility::Visible || !node.hasKeyFrameForFrame(frame, &key)) {
				return false;
			}
			node.keyFrame(key).visibility = (scenegraph::KeyFrameVisibility)visibility;
		} else if (chunkMagic == FourCC('E', 'V', 'N', 'T')) {
			scenegraph::FrameIndex frame;
			wrap(stream.readInt32(frame))
			scenegraph::KeyFrameIndex key;
			if (!node.hasKeyFrameForFrame(frame, &key)) {
				return false;
			}
			node.keyFrame(key).triggerEvent = true;
		} else if (chunkMagic == FourCC('E', 'N', 'D', 'A')) {
			return true;
		}
	}
	Log::error("ENDA magic is missing");
	return false;
}

bool VENGIFormat::loadNodeKeyFrame(scenegraph::SceneGraph &sceneGraph, scenegraph::SceneGraphNode &node,
								   uint32_t version, io::ReadStream &stream) {
	scenegraph::FrameIndex frameIdx = 0;
	wrap(stream.readInt32(frameIdx))
	scenegraph::KeyFrameIndex keyFrameIdx = node.addKeyFrame(frameIdx);
	if (keyFrameIdx == InvalidKeyFrame) {
		keyFrameIdx = node.keyFrameForFrame(frameIdx);
	}
	scenegraph::SceneGraphKeyFrame &keyframe = node.keyFrame(keyFrameIdx);
	if (version >= 14) {
		wrap(stream.readFloat(keyframe.ikInfluence))
		if (!(keyframe.ikInfluence >= 0 && keyframe.ikInfluence <= 1)) {
			return false;
		}
	}
	keyframe.longRotation = stream.readBool();
	core::String interpolationType;
	wrapBool(stream.readPascalStringUInt16LE(interpolationType))
	keyframe.interpolation = toInterpolationType(interpolationType);
	Log::debug("Load animation keyframe %u: %s", frameIdx, interpolationType.c_str());
	scenegraph::SceneGraphTransform &transform = keyframe.transform();
	math::Mat4f localMatrix;
	float *localMatrixPtr = math::value_ptr(localMatrix);
	for (int i = 0; i < 16; ++i) {
		wrap(stream.readFloat(localMatrixPtr[i]))
	}
	transform.setLocalMatrix(localMatrix);
	if (version <= 2) {
		math::Vec3f pivot;
		wrap(stream.readFloat(pivot.x))
		wrap(stream.readFloat(pivot.y))
		wrap(stream.readFloat(pivot.z))
		node.setPivot(pivot);
	}

	return true;
}

bool VENGIFormat::loadNode(scenegraph::SceneGraph &sceneGraph, int parent, uint32_t version, io::ZipReadStream &stream,
						   NodeMapping &nodeMapping, PendingReferences &pendingReferences,
						   PendingIKEffectors &pendingIKEffectors) {
	core::String name;
	wrapBool(stream.readPascalStringUInt16LE(name))
	core::String type;
	wrapBool(stream.readPascalStringUInt16LE(type))
	scenegraph::SceneGraphNodeType nodeType = toNodeType(type);
	if (nodeType == scenegraph::SceneGraphNodeType::Light && version < 11) {
		Log::error("Unexpected light node in vengi version %u", version);
		return false;
	}
	if (nodeType == scenegraph::SceneGraphNodeType::Max ||
		(nodeType == scenegraph::SceneGraphNodeType::Data && version < 10)) {
		Log::error("Could not load node type %s", type.c_str());
		return false;
	}
	core::UUID uuid;
	if (version >= 6) {
		wrap(stream.readUUID(uuid))
	}
	Log::debug("Load node with name '%s' of type %s", name.c_str(), type.c_str());
	const bool isRootNode = nodeType == scenegraph::SceneGraphNodeType::Root;
	int nodeId = isRootNode ? sceneGraph.root().id() : InvalidNodeId;
	if (nodeId == InvalidNodeId) {
		scenegraph::SceneGraphNode node(nodeType, uuid);
		node.setName(name);
		if (nodeType == scenegraph::SceneGraphNodeType::Model) {
			// dummy volume - will be replaced later
			node.createVolume(voxel::Region(0, 0));
		}
		nodeId = sceneGraph.emplace(core::move(node), parent);
		if (nodeId == InvalidNodeId) {
			Log::error("Failed to add new node");
			return false;
		}
	}
	if (isRootNode) {
		sceneGraph.setRootUUID(uuid);
	}
	scenegraph::SceneGraphNode &node = sceneGraph.node(nodeId);

	if (version >= 2) {
		int fileNodeId;
		wrap(stream.readInt32(fileNodeId))
		int referenceNodeId;
		wrap(stream.readInt32(referenceNodeId))
		nodeMapping.put(fileNodeId, nodeId);
		if (referenceNodeId != InvalidNodeId) {
			pendingReferences.push_back({nodeId, referenceNodeId});
		}
	}
	node.setVisible(stream.readBool());
	node.setLocked(stream.readBool());
	if (version >= 9) {
		float opacity = 1.0f;
		wrap(stream.readFloat(opacity))
		node.setOpacity(opacity);
	}
	color::RGBA color;
	wrap(stream.readUInt32(color.rgba))
	node.setColor(color);
	math::Vec3f pivot(0.0f);
	if (version >= 3) {
		wrap(stream.readFloat(pivot.x))
		wrap(stream.readFloat(pivot.y))
		wrap(stream.readFloat(pivot.z))
	}

	while (!stream.eos()) {
		uint32_t chunkMagic;
		wrap(stream.readUInt32(chunkMagic))
		if (chunkMagic == FourCC('P', 'R', 'O', 'P')) {
			if (!loadNodeProperties(sceneGraph, node, version, stream)) {
				return false;
			}
		} else if (chunkMagic == FourCC('B', 'L', 'O', 'B')) {
			if (!loadNodeBlob(node, version, stream)) {
				return false;
			}
		} else if (chunkMagic == FourCC('D', 'A', 'T', 'A')) {
			if (node.isDataNode() || !loadNodeData(sceneGraph, node, version, stream)) {
				return false;
			}
		} else if (chunkMagic == FourCC('P', 'A', 'L', 'C')) {
			if (!loadNodePaletteColors(sceneGraph, node, version, stream)) {
				return false;
			}
		} else if (chunkMagic == FourCC('P', 'A', 'L', 'N')) {
			if (!loadNodePaletteNormals(sceneGraph, node, version, stream)) {
				return false;
			}
		} else if (chunkMagic == FourCC('P', 'A', 'L', 'I')) {
			if (!loadNodePaletteIdentifier(sceneGraph, node, version, stream)) {
				return false;
			}
		} else if (chunkMagic == FourCC('A', 'N', 'I', 'M')) {
			if (!loadAnimation(sceneGraph, node, version, stream)) {
				return false;
			}
		} else if (chunkMagic == FourCC('I', 'K', 'C', 'O')) {
			if (!loadIKConstraint(sceneGraph, node, version, stream, pendingIKEffectors)) {
				return false;
			}
		} else if (chunkMagic == FourCC('N', 'O', 'D', 'E')) {
			if (!loadNode(sceneGraph, node.id(), version, stream, nodeMapping, pendingReferences, pendingIKEffectors)) {
				return false;
			}
		} else if (chunkMagic == FourCC('E', 'N', 'D', 'N')) {
			node.setPivot(pivot);
			return true;
		}
	}
	Log::error("ENDN magic is missing");
	return false;
}

bool VENGIFormat::saveGroups(const scenegraph::SceneGraph &sceneGraph, const core::String &filename,
							 const io::ArchivePtr &archive, const SaveContext &ctx) {
	core::ScopedPtr<io::SeekableWriteStream> stream(archive->writeStream(filename));
	if (!stream) {
		Log::error("Could not open file %s", filename.c_str());
		return false;
	}
	Log::debug("Save scenegraph as vengi");
	wrapBool(stream->writeUInt32(FourCC('V', 'E', 'N', 'G')))
	{
		io::ZipWriteStream zipStream(*stream, 4);
		wrapBool(zipStream.writeUInt32(VengiVersion))
		if (!saveNode(sceneGraph, zipStream, sceneGraph.root()) || !zipStream.flush()) {
			return false;
		}
	}
	return stream->flush();
}

bool VENGIFormat::loadGroups(const core::String &filename, const io::ArchivePtr &archive,
							 scenegraph::SceneGraph &sceneGraph, const LoadContext &ctx) {
	ctx.setProgress(0.0f);
	core::ScopedPtr<io::SeekableReadStream> stream(archive->readStream(filename));
	if (!stream) {
		Log::error("Could not load file %s", filename.c_str());
		return false;
	}
	uint32_t magic;
	wrap(stream->readUInt32(magic))
	if (magic != FourCC('V', 'E', 'N', 'G')) {
		Log::error("Invalid vengi magic");
		return false;
	}
	io::ZipReadStream zipStream(*stream, stream->size());
	uint32_t version;
	wrap(zipStream.readUInt32(version))
	if (version > VengiVersion) {
		Log::error("Unsupported version %u", version);
		return false;
	}
	uint32_t chunkMagic;
	wrap(zipStream.readUInt32(chunkMagic))
	NodeMapping nodeMapping;
	PendingReferences pendingReferences;
	PendingIKEffectors pendingIKEffectors;
	if (chunkMagic == FourCC('N', 'O', 'D', 'E')) {
		if (!loadNode(sceneGraph, sceneGraph.root().id(), version, zipStream, nodeMapping, pendingReferences,
					  pendingIKEffectors)) {
			return false;
		}
		for (const PendingReference &pendingReference : pendingReferences) {
			int mappedReferenceId;
			if (!nodeMapping.get(pendingReference.fileReferenceId, mappedReferenceId)) {
				Log::error("Failed to perform node id mapping for references");
				return false;
			}
			scenegraph::SceneGraphNode &node = sceneGraph.node(pendingReference.nodeId);
			Log::debug("Update node reference for node %i to: %i", node.id(), mappedReferenceId);
			if (!sceneGraph.hasNode(mappedReferenceId) || !node.setReference(sceneGraph.node(mappedReferenceId))) {
				Log::error("Failed to set ModelReference %i to mapped node %i - target must be a Model", node.id(),
						   mappedReferenceId);
				return false;
			}
		}
		for (const PendingIKEffector &pendingIK : pendingIKEffectors) {
			int mappedEffectorId;
			if (!nodeMapping.get(pendingIK.fileEffectorId, mappedEffectorId)) {
				Log::warn("Failed to perform node id mapping for IK effector node %i", pendingIK.fileEffectorId);
				continue;
			}
			if (!sceneGraph.hasNode(mappedEffectorId) || !sceneGraph.hasNode(pendingIK.nodeId)) {
				Log::warn("Failed to resolve IK effector mapping for node %i", pendingIK.nodeId);
				continue;
			}
			scenegraph::SceneGraphNode &node = sceneGraph.node(pendingIK.nodeId);
			if (!node.hasIKConstraint()) {
				continue;
			}
			scenegraph::IKConstraint *ik = node.ikConstraint();
			if (pendingIK.pole) {
				ik->poleUUID = sceneGraph.node(mappedEffectorId).uuid();
				continue;
			}
			ik->effectorUUID = sceneGraph.node(mappedEffectorId).uuid();
			Log::debug("Update IK effector node for node %i to UUID %s", node.id(), ik->effectorUUID.str().c_str());
		}
		sceneGraph.updateTransforms();
		ctx.setProgress(1.0f);
		return true;
	}
	Log::error("Unknown chunk magic");
	return false;
}

#undef wrap
#undef wrapBool

} // namespace voxelformat
