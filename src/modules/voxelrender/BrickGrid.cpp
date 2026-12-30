/**
 * @file
 */

#include "BrickGrid.h"
#include "core/Bits.h"

namespace voxelrender {

namespace {

// A parent with any occupied children cannot be skipped as a whole.
// The marker is above all camera step widths and below all encoded boxes.
constexpr uint32_t Mixed = 256u;
constexpr uint32_t MaxLevel = 3u;

// One bit per brick in an 8x8 slice. Combine slices as the box grows in Z.
// Shifting the rectangle then tests the next X or Y face in one operation.
struct BrickBlock {
	uint64_t occupied[8]{};

	uint32_t bounds(int x, int y, int z, int width, const math::Vec3i &end) const {
		int left = x, bottom = y, back = z;
		int right = core_min(x + width, end.x) - 1;
		int top = core_min(y + width, end.y) - 1;
		int front = core_min(z + width, end.z) - 1;
		const uint64_t row = ((UINT64_C(1) << (right - left + 1)) - 1) << left;
		uint64_t rect = 0, mask = 0;
		for (int j = bottom; j <= top; ++j) {
			rect |= row << (8 * j);
		}
		for (int k = back; k <= front; ++k) {
			mask |= occupied[k];
		}
		uint64_t previous;
		int depth;
		do {
			previous = rect;
			depth = front - back;
			if (left > 0 && !(mask & (rect >> 1))) {
				rect |= rect >> 1;
				--left;
			}
			if (right + 1 < end.x && !(mask & (rect << 1))) {
				rect |= rect << 1;
				++right;
			}
			// Grow in model X, Y, Z order. The grid stores horizontal XZ slices.
			if (back > 0 && !(occupied[back - 1] & rect)) {
				mask |= occupied[--back];
			}
			if (front + 1 < end.z && !(occupied[front + 1] & rect)) {
				mask |= occupied[++front];
			}
			if (bottom > 0 && !(mask & (rect >> 8))) {
				rect |= rect >> 8;
				--bottom;
			}
			if (top + 1 < end.y && !(mask & (rect << 8))) {
				rect |= rect << 8;
				++top;
			}
		} while (rect != previous || front - back != depth);
		return (left << 8) | (right << 11) | (bottom << 14) | (top << 17) | (back << 20) | (front << 23);
	}

	bool loadOccupancy(const uint32_t *base, const math::Vec3i &size, const math::Vec3i &end) {
		const int pitch = size.x * size.y;
		uint64_t any = 0;
		for (int k = 0; k < end.z; ++k) {
			uint64_t slice = 0;
			for (int j = 0; j < end.y; ++j) {
				const uint32_t *row = base + k * pitch + j * size.x;
				for (int i = 0; i < end.x; ++i) {
					slice |= (uint64_t)(row[i] >= Mixed) << (j * 8 + i);
				}
			}
			occupied[k] = slice;
			any |= slice;
		}
		return any != 0;
	}

	// Empty words in _bvh.glsl hold six inclusive box limits (bits 8..25),
	// log2(camera step) (26..28) and the shadow level (30..31).
	void writeSpans(uint32_t *base, const math::Vec3i &size, const math::Vec3i &end, uint32_t level) const {
		const int pitch = size.x * size.y;
		for (int k = 0; k < end.z; ++k) {
			for (int j = 0; j < end.y; ++j) {
				uint32_t *row = base + k * pitch + j * size.x;
				for (int i = 0; i < end.x; ++i) {
					if (row[i] >= Mixed) {
						continue;
					}
					// Grow each aligned empty cube once. All its bricks share the same box.
					const int width = level == 1 ? (int)row[i] / 2 : 1;
					const int dx = i & (width - 1), dy = j & (width - 1), dz = k & (width - 1);
					if (dx || dy || dz) {
						row[i] = base[(k - dz) * pitch + (j - dy) * size.x + i - dx];
						continue;
					}
					const uint32_t view = level == 1 ? (uint32_t)core::countTrailingZeros(row[i]) : 0u;
					row[i] = (level << 30) | (view << 26) | bounds(i, j, k, width, end);
				}
			}
		}
	}
};

// Build boxes inside mixed blocks. Entirely empty blocks can grow into
// larger boxes at the next level, where each cell spans 8x8x8 children.
void buildSpans(uint32_t *grid, const math::Vec3i &size, uint32_t level) {
	const math::Vec3i parents = (size + 7) / 8;
	core::Buffer<uint32_t> upper((size_t)parents.x * parents.y * parents.z);
	const int pitch = size.x * size.y;
	for (int z = 0; z < size.z; z += 8) {
		for (int y = 0; y < size.y; y += 8) {
			for (int x = 0; x < size.x; x += 8) {
				const math::Vec3i end = math::min(size - math::Vec3i(x, y, z), math::Vec3i(8));
				uint32_t *base = grid + z * pitch + y * size.x + x;
				const int parent = ((z / 8) * parents.y + y / 8) * parents.x + x / 8;
				// The view hierarchy already identified fully empty 8-brick blocks.
				if (level == 1 && base[0] >= 16u && base[0] < Mixed) {
					continue;
				}
				BrickBlock block;
				if (!block.loadOccupancy(base, size, end) && level < MaxLevel) {
					continue;
				}
				upper[parent] = Mixed;
				block.writeSpans(base, size, end, level);
			}
		}
	}
	if (level == MaxLevel) {
		return;
	}
	buildSpans(upper.data(), parents, level + 1);
	// Copy the parent box back to each empty child, preserving its camera step.
	for (int z = 0; z < size.z; ++z) {
		for (int y = 0; y < size.y; ++y) {
			const uint32_t *row = upper.data() + ((z / 8) * parents.y + y / 8) * parents.x;
			uint32_t *dst = grid + z * pitch + y * size.x;
			for (int x = 0; x < size.x; x += 8) {
				const uint32_t span = row[x / 8];
				if (span == Mixed) {
					continue;
				}
				for (int i = x; i < core_min(x + 8, size.x); ++i) {
					const uint32_t view = level == 1 ? (uint32_t)core::countTrailingZeros(dst[i]) : 0u;
					dst[i] = span | (view << 26);
				}
			}
		}
	}
}

} // namespace

void buildBVHShadowGrid(uint32_t *grid, const math::Vec3i &size) {
	buildBVHBrickGrid(grid, size);
	buildSpans(grid, size, 1);
}

} // namespace voxelrender
