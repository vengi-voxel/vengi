/**
 * @file
 */

#include "Litematic.h"
#include "../MinecraftPaletteMap.h"
#include "Util.h"
#include "core/ConfigVar.h"
#include "core/Log.h"
#include "core/Var.h"
#include "voxel/RawVolume.h"
#include "voxel/VolumeTileDispatch.h"
#include "math/Vec3i.h"

namespace voxelformat {
namespace litematic {

static bool readLitematicBlockStates(const math::Vec3i &size, int nbtPaletteSize,
									 const priv::NamedBinaryTag &blockStates, scenegraph::SceneGraphNode &node,
									 const schematic::SchematicPalette &mcpal,
									 const schematic::SchematicWaterPalette &waterPal,
									 const schematic::SchematicInvisiblePalette &invisiblePal) {
	const core::Buffer<int64_t> *data = blockStates.longArray();
	if (data == nullptr) {
		Log::error("Invalid BlockStates - expected long array");
		return false;
	}

	int bits = 0;
	while (nbtPaletteSize > (1 << bits)) {
		++bits;
	}
	bits = core_max(bits, 2);

	voxel::RawVolume *v = node.volume();
	const palette::Palette &palette = node.palette();
	const uint64_t mask = ((uint64_t)1 << bits) - 1;
	const bool separateWater = core::getVar(cfg::VoxformatMCSeparateWater)->boolVal();
	core::AtomicBool success{true};
	voxel::forEachTileWriteParallel(*v, v->region(), [&](voxel::ParallelTileWriter &tile) {
		const voxel::Region &tr = tile.region();
		for (int z = tr.getLowerZ(); z <= tr.getUpperZ(); ++z) {
			for (int y = tr.getLowerY(); y <= tr.getUpperY(); ++y) {
				const uint64_t stride = ((uint64_t)y * size.z + z) * size.x;
				for (int x = tr.getLowerX(); x <= tr.getUpperX(); ++x) {
					const uint64_t startBit = (stride + x) * bits;
					const uint64_t startIdx = startBit / 64;
					const uint64_t rshiftVal = startBit & 63;
					const uint64_t endIdx = rshiftVal + bits;
					uint64_t id = 0;
					if (endIdx <= 64 && startIdx < data->size()) {
						id = (uint64_t)((*data)[startIdx]) >> rshiftVal & mask;
					} else {
						if (startIdx >= data->size() || startIdx + 1 >= data->size()) {
							Log::error("Invalid BlockStates, out of bounds, start_state: %i, max size: %i, endnum: %i",
									   (int)startIdx, (int)data->size(), (int)endIdx);
							success = false;
							return;
						}
						uint64_t move_num_2 = 64 - rshiftVal;
						id = (((uint64_t)(*data)[startIdx]) >> rshiftVal | ((uint64_t)(*data)[startIdx + 1])
																			   << move_num_2) &
							 mask;
					}
					if (id == 0) {
						continue;
					}
					const int colorIdx = mcpal[id];
					if (colorIdx == 0) {
						// other air blocks like cave_air or void_air
						continue;
					}
					const bool water = schematic::schematicPaletteEntryIsWater(waterPal, (int)id);
					const bool invisible = schematic::schematicPaletteEntryIsInvisible(invisiblePal, (int)id);
					tile.setVoxelOverwrite(x, y, z,
										   schematic::createSchematicVoxel(palette, (uint8_t)colorIdx, water, invisible,
																		   separateWater));
				}
			}
		}
	});

	return success;
}

bool loadGroupsPalette(const priv::NamedBinaryTag &schematic, scenegraph::SceneGraph &sceneGraph,
					   palette::Palette &palette) {
	const priv::NamedBinaryTag &versionNbt = schematic.get("Version");
	if (versionNbt.valid() && versionNbt.type() == priv::TagType::INT) {
		const int version = versionNbt.int32();
		Log::debug("version: %i", version);
		const priv::NamedBinaryTag &regions = schematic.get("Regions");
		if (!regions.compound()) {
			Log::error("Could not find valid 'Regions' compound tag");
			return false;
		}
		const priv::NBTCompound regionsCompound = *regions.compound();
		for (const auto &regionEntry : regionsCompound) {
			const priv::NamedBinaryTag &regionCompound = regionEntry->second;
			const core::String &name = regionEntry->first;
			const math::Vec3i &pos = schematic::parsePosList(regionCompound, "Position");
			const math::Vec3i &signedSize = schematic::parsePosList(regionCompound, "Size");
			const math::Vec3i &size = math::abs(signedSize);
			const voxel::Region region({0, 0, 0}, size - 1);
			if (!region.isValid()) {
				Log::error("Invalid region mins: %i %i %i maxs: %i %i %i", pos.x, pos.y, pos.z, size.x, size.y, size.z);
				return false;
			}
			const priv::NamedBinaryTag &blockStatesPalette = regionCompound.get("BlockStatePalette");
			if (!blockStatesPalette.valid() || blockStatesPalette.type() != priv::TagType::LIST) {
				Log::error("Could not find 'BlockStatePalette'");
				return false;
			}

			const priv::NBTList &blockStatePaletteNbt = *blockStatesPalette.list();
			schematic::SchematicPalette mcpal;
			schematic::SchematicWaterPalette waterPal;
			schematic::SchematicInvisiblePalette invisiblePal;
			mcpal.resize(blockStatePaletteNbt.size());
			waterPal.resize(blockStatePaletteNbt.size());
			invisiblePal.resize(blockStatePaletteNbt.size());
			int paletteSize = 0;
			for (const auto &palNbt : blockStatePaletteNbt) {
				const priv::NamedBinaryTag &materialName = palNbt.get("Name");
				schematic::setSchematicPaletteEntry(mcpal, waterPal, invisiblePal, paletteSize++,
												   materialName.string()->c_str());
			}
			const int n = (int)blockStatePaletteNbt.size();

			const priv::NamedBinaryTag &blockStates = regionCompound.get("BlockStates");
			if (!blockStates.valid() || blockStates.type() != priv::TagType::LONG_ARRAY) {
				Log::error("Could not find 'BlockStates'");
				return false;
			}
			scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
			node.setPalette(palette);
			node.setName(name);
			node.createVolume(region);
			if (!readLitematicBlockStates(size, n, blockStates, node, mcpal, waterPal, invisiblePal)) {
				Log::error("Failed to read 'BlockStates'");
				return false;
			}
			// a negative size extends the region from its position into the negative direction
			node.volume()->translate(pos + (math::min)(signedSize + 1, 0));
			if (sceneGraph.emplace(core::move(node)) == InvalidNodeId) {
				Log::error("Failed to add node to the scenegraph");
				return false;
			}
		}
		return true;
	}
	Log::error("Could not find valid 'Version' tag");
	return false;
}

} // namespace litematic
} // namespace voxelformat
