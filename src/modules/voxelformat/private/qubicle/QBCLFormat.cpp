/**
 * @file
 */

#include "scenegraph/SceneGraphAnimation.h"
#include "voxelformat/FormatThumbnail.h"
#include "QBCLFormat.h"
#include "core/Assert.h"
#include "color/Color.h"
#include "core/FourCC.h"
#include "core/ConfigVar.h"
#include "core/Log.h"
#include "core/ScopedPtr.h"
#include "core/StringUtil.h"
#include "core/Var.h"
#include "core/collection/Buffer.h"
#include "image/Image.h"
#include "io/Archive.h"
#include "io/StreamUtil.h"
#include "io/Base64.h"
#include "io/MemoryReadStream.h"
#include "io/BufferedReadWriteStream.h"
#include "io/Stream.h"
#include "io/ZipReadStream.h"
#include "io/ZipWriteStream.h"
#include "palette/Palette.h"
#include "palette/PaletteLookup.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNodeProperties.h"
#include "voxel/MaterialColor.h"
#include "voxel/RawVolume.h"
#include "voxel/Voxel.h"
#include "voxelutil/VolumeMerger.h"
#include "math/Vec3u.h"
#include "math/Vec3i.h"
#include "math/Vec3f.h"
#include "math/Vec2i.h"
#include "math/Conversions.h"
#include "math/Mat4f.h"
#include "math/Scalar.h"
#include "math/Vec4f.h"

namespace voxelformat {

namespace qbcl {
const int RLE_FLAG = 2;

const uint32_t PROGRAM_VERSION = 0x00020103;
const uint32_t EDITION_ID = 2;
const uint32_t NODE_VERSION = 1;
const int NODE_SPATIAL_DATA_SIZE = 36; // dimensions, grid position, and export pivot
const int THUMBNAIL_SIZE = 100;
const char *const DESIGN_VISIBLE_PROPERTY = "qbcl_design_visible";
const char *const NATIVE_COMPOUND_PROPERTY = "qbcl_native_compound";
const char *const OWN_MATRIX_SUFFIX = " (Vengi voxels)";

const int NODE_TYPE_MATRIX = 0;
const int NODE_TYPE_MODEL = 1;
const int NODE_TYPE_COMPOUND = 2;

} // namespace qbcl

#define wrap(read)                                                                                                     \
	if ((read) != 0) {                                                                                                 \
		Log::error("Could not load qbcl file: Not enough data in stream " CORE_STRINGIFY(read));                       \
		return false;                                                                                                  \
	}

#define wrapImg(read)                                                                                                  \
	if ((read) != 0) {                                                                                                 \
		Log::error("Could not load qbcl screenshot file: Not enough data in stream " CORE_STRINGIFY(read));            \
		return image::ImagePtr();                                                                                      \
	}

#define wrapBool(read)                                                                                                 \
	if ((read) == false) {                                                                                             \
		Log::error("Could not load qbcl file: Not enough data in stream " CORE_STRINGIFY(read));                       \
		return false;                                                                                                  \
	}

#define wrapSave(write)                                                                                                \
	if ((write) == false) {                                                                                            \
		Log::error("Could not save qbcl file: " CORE_STRINGIFY(write) " failed");                                      \
		return false;                                                                                                  \
	}

#define wrapSaveNegative(write)                                                                                        \
	if ((write) == -1) {                                                                                               \
		Log::error("Could not save qbcl file: " CORE_STRINGIFY(write) " failed");                                      \
		return false;                                                                                                  \
	}

static bool saveColor(io::WriteStream &stream, color::RGBA color) {
	// VisibilityMask::AlphaChannelVisibleByValue
	wrapSave(stream.writeUInt8(color.r))
	wrapSave(stream.writeUInt8(color.g))
	wrapSave(stream.writeUInt8(color.b))
	wrapSave(stream.writeUInt8(color.a > 0 ? 255 : 0))
	return true;
}

static bool writeRLE(io::WriteStream &stream, color::RGBA color, uint8_t count) {
	if (count == 0) {
		return true;
	}

	if (count == 1) {
		wrapSave(saveColor(stream, color))
	} else if (count == 2) {
		wrapSave(saveColor(stream, color))
		wrapSave(saveColor(stream, color))
	} else if (count > 2) {
		wrapSave(stream.writeUInt8(count))
		wrapSave(stream.writeUInt8(0)) // unused by Qubicle's run decoder
		wrapSave(stream.writeUInt8(0))
		wrapSave(stream.writeUInt8(qbcl::RLE_FLAG))
		wrapSave(saveColor(stream, color))
	}
	return true;
}

static bool saveNodeHeader(io::WriteStream &stream, const core::String &name, const scenegraph::SceneGraphNode &node,
						   bool visible) {
	wrapSave(stream.writeUInt32(qbcl::NODE_VERSION))
	wrapSave(stream.writePascalStringUInt32LE(name))
	wrapSave(stream.writeBool(visible))
	wrapSave(stream.writeBool(node.property(qbcl::DESIGN_VISIBLE_PROPERTY) != "false"))
	wrapSave(stream.writeBool(node.locked()))
	return true;
}

struct MatrixPlacement {
	math::Vec3i position;
	math::Vec3f exportPivot;
	bool visible;
};

static MatrixPlacement matrixPlacement(const scenegraph::SceneGraph &sceneGraph,
									   const scenegraph::SceneGraphNode &node) {
	const voxel::Region region = sceneGraph.resolveRegion(node);
	// The exported matrix grid starts at the source volume's lower corner.
	const math::Vec3f exportPivot = node.pivot() * math::Vec3f(region.getDimensionsInVoxels()) -
								   math::Vec3f(region.getLowerCorner());
	math::Vec3f localTranslation = node.transform(0).localTranslation();
	bool visible = node.visible();
	const scenegraph::SceneGraphNode *parent = sceneGraph.parentNode(node);
	while (parent != nullptr && parent->isGroupNode()) {
		localTranslation =
			math::Vec3f(parent->transform(0).calculateLocalMatrix() * math::Vec4f(localTranslation, 1.0f));
		visible &= parent->visible();
		parent = sceneGraph.parentNode(*parent);
	}
	math::Vec3f gridPosition = localTranslation - exportPivot;
	if (parent != nullptr && parent->isAnyModelNode()) {
		// QBCL positions a compound's children relative to its grid origin.
		const voxel::Region parentRegion = sceneGraph.resolveRegion(*parent);
		gridPosition += parent->pivot() * math::Vec3f(parentRegion.getDimensionsInVoxels()) -
						math::Vec3f(parentRegion.getLowerCorner());
	}
	return {math::Vec3i(math::round(gridPosition)), exportPivot, visible};
}

static bool saveMatrix(io::SeekableWriteStream &outStream, const voxel::RawVolume &volume,
					   const palette::Palette &palette, const math::Vec3i &position, const math::Vec3f &exportPivot) {
	const voxel::Region &region = volume.region();
	const math::Vec3i &mins = region.getLowerCorner();
	const math::Vec3i &maxs = region.getUpperCorner();
	const math::Vec3i size = region.getDimensionsInVoxels();
	if (math::any(math::greaterThan(size, math::Vec3i(MaxRegionSize)))) {
		Log::error("QBCL matrix exceeds the maximum grid dimensions");
		return false;
	}

	wrapSave(outStream.writeUInt32(size.x))
	wrapSave(outStream.writeUInt32(size.y))
	wrapSave(outStream.writeUInt32(size.z))

	wrapSave(outStream.writeInt32(position.x))
	wrapSave(outStream.writeInt32(position.y))
	wrapSave(outStream.writeInt32(position.z))

	wrapSave(outStream.writeFloat(exportPivot.x))
	wrapSave(outStream.writeFloat(exportPivot.y))
	wrapSave(outStream.writeFloat(exportPivot.z))

	constexpr voxel::Voxel Empty;

	uint32_t voxelDataSizePos = outStream.pos();
	wrapSave(outStream.writeUInt32(0));

	io::BufferedReadWriteStream rleDataStream;

	for (int x = mins.x; x <= maxs.x; ++x) {
		for (int z = mins.z; z <= maxs.z; ++z) {
			color::RGBA currentColor;
			uint16_t rleEntries = 0;
			uint8_t count = 0;

			// remember the position in the stream because we have
			// to write the real value after the z loop
			const int64_t dataSizePos = rleDataStream.pos();
			wrapSave(rleDataStream.writeUInt16(rleEntries))
			for (int y = mins.y; y <= maxs.y; ++y) {
				const voxel::Voxel voxel = volume.voxel(x, y, z);
				color::RGBA newColor;
				if (voxel.isSameType(Empty)) {
					newColor = 0;
					Log::trace("Save empty voxel: x %i, y %i, z %i", x, y, z);
				} else {
					newColor = palette.color(voxel.getColor());
					Log::trace("Save voxel: x %i, y %i, z %i (color: index(%i) => rgba(%i:%i:%i:%i))", x, y, z,
							   (int)voxel.getColor(), (int)newColor.r, (int)newColor.g, (int)newColor.b,
							   (int)newColor.a);
				}
				if (newColor != currentColor || count == 255) {
					wrapSave(writeRLE(rleDataStream, currentColor, count))
					rleEntries += core_min(count, 2);
					count = 0;
					currentColor = newColor;
				}
				++count;
			}
			wrapSave(writeRLE(rleDataStream, currentColor, count))
			rleEntries += core_min(count, 2);

			wrapSaveNegative(rleDataStream.seek(dataSizePos))
			wrapSave(rleDataStream.writeUInt16(rleEntries))
			wrapSaveNegative(rleDataStream.seek(0, SEEK_END))
		}
	}

	io::ZipWriteStream zipStream(outStream);
	if (zipStream.write(rleDataStream.getBuffer(), rleDataStream.size()) == -1) {
		Log::error("Could not write compressed data");
		return false;
	}
	wrapSave(zipStream.flush())
	const int64_t compressedDataSize = zipStream.size();
	wrapSaveNegative(outStream.seek(voxelDataSizePos))
	wrapSave(outStream.writeUInt32(compressedDataSize))
	wrapSaveNegative(outStream.seek(0, SEEK_END))

	return true;
}

bool QBCLFormat::saveModel(io::SeekableWriteStream &stream, const scenegraph::SceneGraphNode &node) const {
	wrapSave(saveNodeHeader(stream, node.name(), node, node.visible()))
	const core::String modelSpatialData = node.property("qbcl_model_data");
	if (!modelSpatialData.empty()) {
		io::BufferedReadWriteStream decoded;
		if (!io::Base64::decode(decoded, modelSpatialData) || decoded.size() != qbcl::NODE_SPATIAL_DATA_SIZE ||
			stream.write(decoded.getBuffer(), qbcl::NODE_SPATIAL_DATA_SIZE) != qbcl::NODE_SPATIAL_DATA_SIZE) {
			return false;
		}
	} else {
		// Qubicle's root model defaults to a unit grid at the origin with a zero export pivot.
		for (int axis = 0; axis < 3; ++axis) {
			wrapSave(stream.writeUInt32(1))
		}
		for (int axis = 0; axis < 3; ++axis) {
			wrapSave(stream.writeInt32(0))
		}
		for (int axis = 0; axis < 3; ++axis) {
			wrapSave(stream.writeFloat(0.0f))
		}
	}
	return true;
}

static void collectQBCLChildren(const scenegraph::SceneGraph &sceneGraph, const scenegraph::SceneGraphNode &node,
								core::Buffer<const scenegraph::SceneGraphNode *> &children) {
	for (const core::UUID &childUUID : node.children()) {
		const scenegraph::SceneGraphNode *child = sceneGraph.findNodeByUUID(childUUID);
		if (child == nullptr) {
			continue;
		}
		if (child->isAnyModelNode()) {
			children.push_back(child);
		} else if (child->isGroupNode()) {
			// Qubicle only accepts matrix and compound records below the root.
			collectQBCLChildren(sceneGraph, *child, children);
		}
	}
}

struct CompoundPart {
	const scenegraph::SceneGraphNode *node;
	math::Vec3i position;
	bool visible;
};

static void collectCompoundParts(const scenegraph::SceneGraph &sceneGraph, const scenegraph::SceneGraphNode &node,
								 const math::Vec3i &position, bool visible, core::Buffer<CompoundPart> &parts) {
	parts.push_back(CompoundPart{&node, position, visible});
	core::Buffer<const scenegraph::SceneGraphNode *> children;
	collectQBCLChildren(sceneGraph, node, children);
	for (const scenegraph::SceneGraphNode *child : children) {
		const MatrixPlacement placement = matrixPlacement(sceneGraph, *child);
		collectCompoundParts(sceneGraph, *child, position + placement.position, visible && placement.visible, parts);
	}
}

bool QBCLFormat::saveNode(io::SeekableWriteStream &stream, const scenegraph::SceneGraph &sceneGraph,
							  const scenegraph::SceneGraphNode &node, const math::Vec3i &parentGridOffset) const {
	core::Buffer<const scenegraph::SceneGraphNode *> children;
	collectQBCLChildren(sceneGraph, node, children);
	math::Vec3i childGridOffset(0);
	if (node.isRootNode()) {
		wrapSave(stream.writeUInt32(qbcl::NODE_TYPE_MODEL))
		wrapSave(saveModel(stream, node))
		wrapSave(stream.writeUInt32((uint32_t)children.size()))
	} else {
		const MatrixPlacement placement = matrixPlacement(sceneGraph, node);
		const voxel::RawVolume &volume = *sceneGraph.resolveVolume(node);
		const palette::Palette &palette = sceneGraph.resolvePalette(node);
		const math::Vec3i position = placement.position - parentGridOffset;
		if (children.empty()) {
			wrapSave(stream.writeUInt32(qbcl::NODE_TYPE_MATRIX))
			wrapSave(saveNodeHeader(stream, node.name(), node, placement.visible))
			return saveMatrix(stream, volume, palette, position, placement.exportPivot);
		}
		wrapSave(stream.writeUInt32(qbcl::NODE_TYPE_COMPOUND))
		wrapSave(saveNodeHeader(stream, node.name(), node, placement.visible))
		core::Buffer<CompoundPart> parts;
		collectCompoundParts(sceneGraph, node, math::Vec3i(0), true, parts);
		voxel::Region bounds = voxel::Region::InvalidRegion;
		palette::RGBABuffer colors;
		for (const CompoundPart &part : parts) {
			const voxel::Region region = sceneGraph.resolveRegion(*part.node);
			bounds.accumulate(voxel::Region(part.position, part.position + region.getDimensionsInVoxels() - 1));
			const palette::Palette &partPalette = sceneGraph.resolvePalette(*part.node);
			for (int i = 0; i < partPalette.colorCount(); ++i) {
				colors.insert(partPalette.color(i));
			}
		}
		const bool saveOwnMatrix = node.property(qbcl::NATIVE_COMPOUND_PROPERTY) != "true";
		childGridOffset = bounds.getLowerCorner();
		if (!saveOwnMatrix && bounds.getDimensionsInVoxels() == volume.region().getDimensionsInVoxels()) {
			wrapSave(saveMatrix(stream, volume, palette, position, placement.exportPivot))
		} else {
			if (math::any(math::greaterThan(bounds.getDimensionsInVoxels(), math::Vec3i(MaxRegionSize)))) {
				Log::error("QBCL compound exceeds the maximum grid dimensions");
				return false;
			}
			palette::Palette mergedPalette;
			createPalette(colors, mergedPalette);
			voxel::RawVolume merged(bounds);
			if (!merged.valid()) {
				return false;
			}
			for (const CompoundPart &part : parts) {
				if (!part.visible) {
					continue;
				}
				const voxel::RawVolume *partVolume = sceneGraph.resolveVolume(*part.node);
				const voxel::Region &partRegion = partVolume->region();
				const voxel::Region destination(part.position, part.position + partRegion.getDimensionsInVoxels() - 1);
				voxelutil::mergeVolumes(&merged, mergedPalette, partVolume, sceneGraph.resolvePalette(*part.node),
										destination, partRegion);
			}
			wrapSave(saveMatrix(stream, merged, mergedPalette, position + childGridOffset,
								placement.exportPivot - math::Vec3f(childGridOffset)))
		}
		wrapSave(stream.writeUInt32((uint32_t)children.size() + (saveOwnMatrix ? 1u : 0u)))
		if (saveOwnMatrix) {
			// Qubicle rebuilds a compound's cached voxels from its children.
			wrapSave(stream.writeUInt32(qbcl::NODE_TYPE_MATRIX))
			wrapSave(saveNodeHeader(stream, node.name() + qbcl::OWN_MATRIX_SUFFIX, node, true))
			wrapSave(saveMatrix(stream, volume, palette, -childGridOffset, placement.exportPivot))
		}
	}
	for (const scenegraph::SceneGraphNode *child : children) {
		wrapSave(saveNode(stream, sceneGraph, *child, childGridOffset))
	}
	return true;
}

bool QBCLFormat::saveGroups(const scenegraph::SceneGraph &sceneGraph, const core::String &filename,
							const io::ArchivePtr &archive, const SaveContext &savectx) {
	core::ScopedPtr<io::SeekableWriteStream> stream(archive->writeStream(filename));
	if (!stream) {
		Log::error("Could not open file %s", filename.c_str());
		return false;
	}
	wrapSave(stream->writeUInt32(FourCC('Q', 'B', 'C', 'L')))
	wrapSave(stream->writeUInt32(qbcl::PROGRAM_VERSION))
	wrapSave(stream->writeUInt32(qbcl::EDITION_ID))
	bool imageAdded = false;
	ThumbnailContext ctx;
	// Qubicle reads thumbnail pixels into a fixed 100x100 bitmap.
	ctx.outputSize = math::Vec2i(qbcl::THUMBNAIL_SIZE);
	const image::ImagePtr &image = createThumbnail(sceneGraph, savectx.thumbnailCreator, ctx);
	if (image && image->isLoaded()) {
		const int size = image->width() * image->height() * image->components();
		if (size > 0 && image->width() == qbcl::THUMBNAIL_SIZE && image->height() == qbcl::THUMBNAIL_SIZE) {
			wrapSave(stream->writeUInt32(image->width()))
			wrapSave(stream->writeUInt32(image->height()))
			for (int x = 0; x < image->width(); ++x) {
				for (int y = 0; y < image->height(); ++y) {
					const color::RGBA color = image->colorAt(x, y);
					stream->writeUInt8(color.b);
					stream->writeUInt8(color.g);
					stream->writeUInt8(color.r);
					stream->writeUInt8(color.a);
				}
			}
			imageAdded = true;
		} else {
			Log::debug("QBCL thumbnail must be %ix%i", qbcl::THUMBNAIL_SIZE, qbcl::THUMBNAIL_SIZE);
		}
	}

	if (!imageAdded) {
		wrapSave(stream->writeUInt32(0)) // thumbnail w/h
		wrapSave(stream->writeUInt32(0)) // thumbnail w/h
	}

	const scenegraph::SceneGraphNode &rootNode = sceneGraph.root();
	wrapSave(stream->writePascalStringUInt32LE(rootNode.property(scenegraph::PropTitle)))
	wrapSave(stream->writePascalStringUInt32LE(rootNode.property(scenegraph::PropDescription)))
	wrapSave(stream->writePascalStringUInt32LE(rootNode.property(scenegraph::PropMetadata)))
	wrapSave(stream->writePascalStringUInt32LE(rootNode.property(scenegraph::PropAuthor)))
	wrapSave(stream->writePascalStringUInt32LE(rootNode.property(scenegraph::PropCompany)))
	wrapSave(stream->writePascalStringUInt32LE(rootNode.property(scenegraph::PropWebsite)))
	wrapSave(stream->writePascalStringUInt32LE(rootNode.property(scenegraph::PropCopyright)))
	wrapSave(stream->writeDouble(0.0)) // creation date
	wrapSave(stream->writeDouble(0.0)) // modification date
	return saveNode(*stream, sceneGraph, sceneGraph.root());
}

size_t QBCLFormat::loadPalette(const core::String &filename, const io::ArchivePtr &archive, palette::Palette &palette,
							   const LoadContext &ctx) {
	core::ScopedPtr<io::SeekableReadStream> stream(archive->readStream(filename));
	if (!stream) {
		Log::error("Could not load file %s", filename.c_str());
		return false;
	}
	Header header;
	wrapBool(readHeader(*stream, header))

	palette::RGBABuffer colors;
	wrapBool(readNodes(*stream, nullptr, InvalidNodeId, &colors, ctx))
	return createPalette(colors, palette);
}

template<class Visitor>
bool QBCLFormat::readVoxels(io::SeekableReadStream &stream, const math::Vec3u &size, uint32_t compressedSize,
							Visitor &&visit) {
	const int64_t matrixEnd = stream.pos() + compressedSize;
	io::ZipReadStream zipStream(stream, (int)compressedSize);
	for (uint32_t x = 0; x < size.x; ++x) {
		for (uint32_t z = 0; z < size.z; ++z) {
			uint32_t y = 0;
			uint16_t rleEntries;
			wrap(zipStream.readUInt16(rleEntries))
			for (int i = 0; i < rleEntries; ++i) {
				color::RGBA color;
				wrapBool(io::readColor(zipStream, color))
				uint32_t count = 1;
				if (color.a == qbcl::RLE_FLAG) {
					count = color.r;
					if (++i >= rleEntries) {
						Log::error("Missing QBCL voxel run color");
						return false;
					}
					wrapBool(io::readColor(zipStream, color))
				}
				if (count == 0 || count > size.y - y) {
					Log::error("Invalid QBCL voxel run");
					return false;
				}
				if (color.a != 0) {
					visit(flattenRGB(color.r, color.g, color.b), x, y, z, count);
				}
				y += count;
			}
			if (y != size.y) {
				Log::error("QBCL column has %u voxels, expected %u", y, size.y);
				return false;
			}
		}
	}
	if (!zipStream.eos()) {
		uint8_t trailing;
		if (zipStream.read(&trailing, 1) != 0 || !zipStream.eos()) {
			Log::error("Trailing QBCL voxel columns");
			return false;
		}
	}
	return stream.seek(matrixEnd) != -1;
}

void QBCLFormat::NodeHeader::applyTo(scenegraph::SceneGraphNode &node) const {
	node.setVisible(visible);
	node.setLocked(locked);
	if (!designVisible) {
		node.setProperty(qbcl::DESIGN_VISIBLE_PROPERTY, false);
	}
}

bool QBCLFormat::readMatrix(io::SeekableReadStream &stream, scenegraph::SceneGraph *sceneGraph, int parent,
							const core::String &name, const NodeHeader &nodeHeader, palette::RGBABuffer *colors,
							int *nodeId) {
	math::Vec3u size;
	wrap(stream.readUInt32(size.x))
	wrap(stream.readUInt32(size.y))
	wrap(stream.readUInt32(size.z))

	math::Vec3i gridPosition;
	wrap(stream.readInt32(gridPosition.x))
	wrap(stream.readInt32(gridPosition.y))
	wrap(stream.readInt32(gridPosition.z))

	math::Vec3f exportPivot;
	wrap(stream.readFloat(exportPivot.x))
	wrap(stream.readFloat(exportPivot.y))
	wrap(stream.readFloat(exportPivot.z))

	uint32_t compressedSize;
	wrap(stream.readUInt32(compressedSize))
	if (compressedSize == 0 || compressedSize > 0xFFFFFF || compressedSize > stream.remaining() ||
		math::any(math::greaterThan(size, math::Vec3u(MaxRegionSize))) ||
		math::any(math::lessThan(size, math::Vec3u(1)))) {
		Log::error("Invalid QBCL matrix size: %u:%u:%u with %u bytes", size.x, size.y, size.z, compressedSize);
		return false;
	}
	if (colors) {
		const auto collect = [colors](color::RGBA color, uint32_t, uint32_t, uint32_t, uint32_t) {
			colors->insert(color);
		};
		return readVoxels(stream, size, compressedSize, collect);
	}

	palette::Palette palette;
	if (core::getVar(cfg::VoxelCreatePalette)->boolVal()) {
		io::ScopedStreamPos streamPos(stream);
		palette::RGBABuffer matrixColors;
		const auto collect = [&matrixColors](color::RGBA color, uint32_t, uint32_t, uint32_t, uint32_t) {
			matrixColors.insert(color);
		};
		wrapBool(readVoxels(stream, size, compressedSize, collect))
		createPalette(matrixColors, palette);
	}
	if (palette.colorCount() == 0) {
		palette = voxel::getPalette();
	}

	scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
	node.createVolume(voxel::Region::fromSize(math::Vec3i(size)));
	palette::PaletteLookup lookup(palette, palette::PaletteLookup::Precision::Exact);
	const auto place = [&](color::RGBA color, uint32_t x, uint32_t y, uint32_t z, uint32_t count) {
		const voxel::Voxel voxel = voxel::createVoxel(palette, lookup.findClosestIndex(color));
		voxel::RawVolume::Sampler sampler(node.volume());
		sampler.setPosition((int)x, (int)y, (int)z);
		for (uint32_t i = 0; i < count; ++i) {
			sampler.setVoxel(voxel);
			sampler.movePositiveY();
		}
	};
	wrapBool(readVoxels(stream, size, compressedSize, place))
	nodeHeader.applyTo(node);
	node.setPalette(palette);
	node.setName(name.empty() ? "Matrix" : name);
	// Vengi stores translation at the pivot; QBCL stores the grid origin.
	node.setPivot(exportPivot / math::Vec3f(size));
	math::Vec3f localTranslation = math::Vec3f(gridPosition) + exportPivot;
	const scenegraph::SceneGraphNode &parentNode = sceneGraph->node(parent);
	if (parentNode.isModelNode()) {
		localTranslation -= parentNode.pivot() * math::Vec3f(parentNode.region().getDimensionsInVoxels());
	}
	node.transform(0).setLocalTranslation(localTranslation);
	const int id = sceneGraph->emplace(core::move(node), parent);
	if (nodeId != nullptr) {
		*nodeId = id;
	}
	return id != InvalidNodeId;
}

bool QBCLFormat::readNodes(io::SeekableReadStream &stream, scenegraph::SceneGraph *sceneGraph, int parent,
							palette::RGBABuffer *colors, const LoadContext &ctx) {
	uint32_t type;
	wrap(stream.readUInt32(type))
	uint32_t nodeVersion;
	wrap(stream.readUInt32(nodeVersion))
	core::String name;
	wrapBool(stream.readPascalStringUInt32LE(name))
	NodeHeader nodeHeader;
	nodeHeader.visible = stream.readBool();
	nodeHeader.designVisible = stream.readBool();
	nodeHeader.locked = stream.readBool();

	int nodeId = parent == InvalidNodeId ? 0 : parent;
	switch (type) {
	case qbcl::NODE_TYPE_MATRIX:
		return readMatrix(stream, sceneGraph, nodeId, name, nodeHeader, colors);
	case qbcl::NODE_TYPE_MODEL: {
		uint8_t modelSpatialBytes[qbcl::NODE_SPATIAL_DATA_SIZE];
		if (stream.read(modelSpatialBytes, sizeof(modelSpatialBytes)) != sizeof(modelSpatialBytes)) {
			return false;
		}
		if (sceneGraph) {
			io::MemoryReadStream modelStream(modelSpatialBytes, sizeof(modelSpatialBytes));
			const core::String modelSpatialData = io::Base64::encode(modelStream);
			if (parent == InvalidNodeId) {
				scenegraph::SceneGraphNode &root = sceneGraph->node(nodeId);
				root.setName(name.empty() ? "Model" : name);
				nodeHeader.applyTo(root);
				root.setProperty("qbcl_model_data", modelSpatialData);
			} else {
				scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Group);
				node.setName(name.empty() ? "Model" : name);
				nodeHeader.applyTo(node);
				node.setProperty("qbcl_model_data", modelSpatialData);
				nodeId = sceneGraph->emplace(core::move(node), parent);
			}
		}
		break;
	}
	case qbcl::NODE_TYPE_COMPOUND:
		wrapBool(readMatrix(stream, sceneGraph, nodeId, name.empty() ? "Compound" : name, nodeHeader, colors, &nodeId))
		break;
	default:
		Log::warn("Unknown QBCL node type %u: '%s'", type, name.c_str());
		return false;
	}

	if (nodeId == InvalidNodeId) {
		return false;
	}
	uint32_t childCount;
	wrap(stream.readUInt32(childCount))
	for (uint32_t i = 0; i < childCount; ++i) {
		ctx.report("node", (int)i, (int)childCount);
		wrapBool(readNodes(stream, sceneGraph, nodeId, colors, ctx))
	}
	if (sceneGraph != nullptr && type == qbcl::NODE_TYPE_COMPOUND) {
		scenegraph::SceneGraphNode &compound = sceneGraph->node(nodeId);
		const scenegraph::SceneGraphNode *first = compound.children().empty() ? nullptr :
			sceneGraph->findNodeByUUID(compound.children().front());
		if (first != nullptr && first->isModelNode() && first->children().empty() &&
			first->name() == compound.name() + qbcl::OWN_MATRIX_SUFFIX &&
			math::all(math::epsilonEqual(first->transform(0).localTranslation(), math::Vec3f(0.0f), 0.0001f))) {
			// The first matrix supplies the compound's editable voxels in Vengi.
			compound.setVolume(new voxel::RawVolume(*first->volume()));
			compound.setPalette(first->palette());
			compound.setPivot(first->pivot());
			wrapBool(sceneGraph->removeNode(first->id(), false))
		} else {
			compound.setProperty(qbcl::NATIVE_COMPOUND_PROPERTY, true);
		}
	}
	ctx.report("node", (int)childCount, (int)childCount);
	return true;
}

bool QBCLFormat::readHeader(io::SeekableReadStream &stream, Header &header) {
	wrap(stream.readUInt32(header.magic))
	if (header.magic != FourCC('Q', 'B', 'C', 'L')) {
		Log::error("Invalid magic found - no qbcl file");
		return false;
	}
	wrap(stream.readUInt32(header.programVersion))
	wrap(stream.readUInt32(header.editionId))
	if (header.editionId != qbcl::EDITION_ID) {
		Log::error("Unsupported QBCL edition: %u", header.editionId);
		return false;
	}
	wrap(stream.readUInt32(header.thumbWidth))
	wrap(stream.readUInt32(header.thumbHeight))
	if (stream.skip(((int64_t)header.thumbWidth * (int64_t)header.thumbHeight * 4)) == -1) {
		Log::error("Could not load qbcl file: Not enough data in stream " CORE_STRINGIFY(read));
		return false;
	}

	wrapBool(stream.readPascalStringUInt32LE(header.title))
	wrapBool(stream.readPascalStringUInt32LE(header.desc))
	wrapBool(stream.readPascalStringUInt32LE(header.keywords))
	wrapBool(stream.readPascalStringUInt32LE(header.author))
	wrapBool(stream.readPascalStringUInt32LE(header.company))
	wrapBool(stream.readPascalStringUInt32LE(header.website))
	wrapBool(stream.readPascalStringUInt32LE(header.copyright))
	wrap(stream.readDouble(header.creationDate))
	wrap(stream.readDouble(header.modificationDate))
	return true;
}

bool QBCLFormat::loadGroups(const core::String &filename, const io::ArchivePtr &archive,
							scenegraph::SceneGraph &sceneGraph, const LoadContext &ctx) {
	core::ScopedPtr<io::SeekableReadStream> stream(archive->readStream(filename));
	if (!stream) {
		Log::error("Could not load file %s", filename.c_str());
		return false;
	}
	Header header;
	wrapBool(readHeader(*stream, header))

	wrapBool(readNodes(*stream, &sceneGraph, InvalidNodeId, nullptr, ctx))

	scenegraph::SceneGraphNode &rootNode = sceneGraph.node(sceneGraph.root().id());
	rootNode.setProperty(scenegraph::PropTitle, header.title);
	rootNode.setProperty(scenegraph::PropDescription, header.desc);
	rootNode.setProperty(scenegraph::PropMetadata, header.keywords);
	rootNode.setProperty(scenegraph::PropAuthor, header.author);
	rootNode.setProperty(scenegraph::PropCompany, header.company);
	rootNode.setProperty(scenegraph::PropWebsite, header.website);
	rootNode.setProperty(scenegraph::PropCopyright, header.copyright);
	sceneGraph.updateTransforms();
	return true;
}

image::ImagePtr QBCLFormat::loadScreenshot(const core::String &filename, const io::ArchivePtr &archive,
										   const LoadContext &ctx) {
	core::ScopedPtr<io::SeekableReadStream> stream(archive->readStream(filename));
	if (!stream) {
		Log::error("Could not load file %s", filename.c_str());
		return image::ImagePtr();
	}
	uint32_t magic;
	wrapImg(stream->readUInt32(magic))
	if (magic != FourCC('Q', 'B', 'C', 'L')) {
		Log::error("Invalid magic found - no qbcl file");
		return image::ImagePtr();
	}
	uint32_t programVersion;
	wrapImg(stream->readUInt32(programVersion))
	uint32_t editionId;
	wrapImg(stream->readUInt32(editionId))
	uint32_t thumbWidth;
	wrapImg(stream->readUInt32(thumbWidth))
	uint32_t thumbHeight;
	wrapImg(stream->readUInt32(thumbHeight))
	if (thumbWidth <= 0 || thumbHeight <= 0) {
		Log::debug("No embedded screenshot found in %s", filename.c_str());
		return image::ImagePtr();
	}
	image::ImagePtr img = image::createEmptyImage(core::string::extractFilename(filename));
	if (!img->loadBGRA(*stream, thumbWidth, thumbHeight)) {
		Log::error("Failed to read the qbcl thumbnail buffer of width %u and height %u", thumbWidth, thumbHeight);
		return image::ImagePtr();
	}
	return img;
}

} // namespace voxelformat

#undef wrapImg
#undef wrap
#undef wrapBool
#undef wrapSaveNegative
#undef wrapSave
