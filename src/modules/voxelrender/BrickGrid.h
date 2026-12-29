/**
 * @file
 */
#pragma once

#include "core/Common.h"
#include "math/Vec3i.h"
#include <stddef.h>
#include <stdint.h>

namespace voxelrender {

constexpr uint32_t BrickIdBias = 4u;

// Fill X, then Y, then Z. Keep a single slot for an empty atlas.
inline math::Vec3i brickAtlasDimensions(int count, int limit) {
	count = core_max(count, 1);
	const int columns = core_min(count, limit);
	const int rows = core_min((count + columns - 1) / columns, limit);
	const int plane = columns * rows;
	return math::Vec3i(columns, rows, (count + plane - 1) / plane);
}

// Zero denotes empty space. Preserve occupied entries (255 or brick id + 4)
// and encode the largest aligned empty block as log2(width) in each empty cell.
template<class T>
void buildEmptySpaceHierarchy(T *coarse, const math::Vec3i &size) {
	for (int level = 1; level <= 3; ++level) {
		const int width = 1 << level;
		for (int z = 0; z < size.z; z += width) {
			for (int y = 0; y < size.y; y += width) {
				for (int x = 0; x < size.x; x += width) {
					const math::Vec3i end = math::min(math::Vec3i(x, y, z) + width, size);
					bool occupied = false;
					for (int cz = z; cz < end.z && !occupied; ++cz) {
						for (int cy = y; cy < end.y && !occupied; ++cy) {
							for (int cx = x; cx < end.x; ++cx) {
								if (coarse[((size_t)cz * size.y + cy) * size.x + cx] >= BrickIdBias) {
									occupied = true;
									break;
								}
							}
						}
					}
					if (occupied) {
						continue;
					}
					for (int cz = z; cz < end.z; ++cz) {
						for (int cy = y; cy < end.y; ++cy) {
							for (int cx = x; cx < end.x; ++cx) {
								coarse[((size_t)cz * size.y + cy) * size.x + cx] = (T)level;
							}
						}
					}
				}
			}
		}
	}
}

// BVH leaves store 2x2x2 voxels per brick. Encode empty spans in voxel units
// so every ray can use the width directly. Occupied bricks have an address in the high 24 bits.
inline void buildBVHBrickGrid(uint32_t *grid, const math::Vec3i &size) {
	buildEmptySpaceHierarchy(grid, size);
	const size_t cells = (size_t)size.x * size.y * size.z;
	for (size_t i = 0; i < cells; ++i) {
		if (grid[i] < BrickIdBias) {
			grid[i] = 2u << grid[i];
		}
	}
}

} // namespace voxelrender
