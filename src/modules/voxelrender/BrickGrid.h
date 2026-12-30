/**
 * @file
 */
#pragma once

#include "core/Common.h"
#include "core/collection/Buffer.h"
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
		const int child = width / 2;
		for (int z = 0; z < size.z; z += width) {
			for (int y = 0; y < size.y; y += width) {
				for (int x = 0; x < size.x; x += width) {
					const math::Vec3i end = math::min(math::Vec3i(x, y, z) + width, size);
					// An empty child has the previous level in every cell, including its first.
					bool occupied = false;
					for (int cz = z; cz < end.z && !occupied; cz += child) {
						for (int cy = y; cy < end.y && !occupied; cy += child) {
							for (int cx = x; cx < end.x; cx += child) {
								if (coarse[((size_t)cz * size.y + cy) * size.x + cx] != (T)(level - 1)) {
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

	// Keep one block at each boundary at the fine step for grazing rays.
	constexpr int BlockSize = 8;
	const math::Vec3i end = size - BlockSize;
	if (end.x <= BlockSize || end.y <= BlockSize || end.z <= BlockSize) {
		return;
	}

	// Build three more levels over the empty blocks. The atlas still needs one word per brick.
	const math::Vec3i blocks = (size + BlockSize - 1) / BlockSize;
	core::Buffer<uint8_t> coarse((size_t)blocks.x * blocks.y * blocks.z);
	for (int z = 0; z < blocks.z; ++z) {
		for (int y = 0; y < blocks.y; ++y) {
			for (int x = 0; x < blocks.x; ++x) {
				const size_t i = ((size_t)z * blocks.y + y) * blocks.x + x;
				const size_t first = BlockSize * (((size_t)z * size.y + y) * size.x + x);
				coarse[i] = grid[first] == 2u * BlockSize ? 0u : 255u;
			}
		}
	}
	buildEmptySpaceHierarchy(coarse.data(), blocks);
	for (int z = BlockSize; z < end.z; ++z) {
		for (int y = BlockSize; y < end.y; ++y) {
			const uint8_t *row = coarse.data() + ((size_t)(z / BlockSize) * blocks.y + y / BlockSize) * blocks.x;
			uint32_t *dst = grid + ((size_t)z * size.y + y) * size.x;
			for (int x = BlockSize; x < end.x; x += BlockSize) {
				const uint8_t level = row[x / BlockSize];
				if (level == 0 || level == 255) {
					continue;
				}
				for (int i = x; i < core_min(x + BlockSize, end.x); ++i) {
					dst[i] = (2u * BlockSize) << level;
				}
			}
		}
	}
}

// Combine the camera hierarchy with directional shadow spans in the same words.
void buildBVHShadowGrid(uint32_t *grid, const math::Vec3i &size);

} // namespace voxelrender
