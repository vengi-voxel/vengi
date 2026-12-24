/**
 * @file
 */

#pragma once

#include "../NamedBinaryTag.h"
#include "core/collection/Buffer.h"
#include "math/Vec3i.h"

namespace palette {
class Palette;
}

namespace voxel {
class Voxel;
}

namespace voxelformat {
namespace schematic {

using SchematicPalette = core::Buffer<int>;
using SchematicWaterPalette = core::Buffer<uint8_t>;
using SchematicInvisiblePalette = core::Buffer<uint8_t>;

math::Vec3i parsePosList(const priv::NamedBinaryTag &compound, const core::String &key);
void setSchematicPaletteEntry(SchematicPalette &colors, SchematicWaterPalette &water, SchematicInvisiblePalette &invisible,
							  int idx, const core::String &blockName);
bool schematicPaletteEntryIsWater(const SchematicWaterPalette &water, int paletteIdx);
bool schematicPaletteEntryIsInvisible(const SchematicInvisiblePalette &invisible, int paletteIdx);
/**
 * @param separateWater The value of @c cfg::VoxformatMCSeparateWater - looking up the cvar takes a lock, so don't do this
 * for every voxel
 */
voxel::Voxel createSchematicVoxel(const palette::Palette &palette, uint8_t colorIdx, bool water, bool invisible,
								  bool separateWater);
bool schematicLegacyBlockIsWater(int blockId);

} // namespace schematic
} // namespace voxelformat
