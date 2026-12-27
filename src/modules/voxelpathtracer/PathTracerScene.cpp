/**
 * @file
 */

#include "PathTracerScene.h"
#include "VoxelpathtracerShaderConstants.h"
#include "core/Bits.h"
#include "core/Hash.h"
#include "core/Common.h"
#include "core/Log.h"
#include "core/ProgressScope.h"
#include "core/StandardLib.h"
#include "palette/Palette.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNode.h"
#include "voxel/RawVolume.h"
#include "voxel/Region.h"
#include "voxel/Voxel.h"
#include "voxelutil/VolumeVisitor.h"
#include "math/Mat4f.h"
#include "math/Vec4f.h"
#include "math/Vec3i.h"
#include "math/Vec3f.h"

namespace voxelpathtracer {

namespace {

constexpr int VoxelsPerBrick = BrickSize * BrickSize * BrickSize;
// Knuth multiplicative hash: 2^32 / phi. Mixes the emit-voxel counter so overflow
// replacements are spread instead of clustering at the start of the light list.
constexpr uint32_t KnuthHashMul = 2654435761u;

int findOrAddPalette(core::Buffer<const palette::Palette *> &palettes, const palette::Palette &palette) {
	const uint64_t hash = palette.hash();
	for (size_t i = 0; i < palettes.size(); ++i) {
		if (palettes[i]->hash() == hash) {
			return (int)i;
		}
	}
	palettes.push_back(&palette);
	return (int)palettes.size() - 1;
}

uint32_t packVoxelIndex(int slot, uint8_t colorIndex) {
	return (uint32_t)(slot * palette::PaletteMaxColors + (int)colorIndex + 1);
}

int brickLocalOffset(int lx, int ly, int lz) {
	return (lz * BrickSize + ly) * BrickSize + lx;
}

} // namespace

int pathTracerBrickSize() {
	return BrickSize;
}

int pathTracerVoxelsPerBrick() {
	return VoxelsPerBrick;
}

int SparseGpuVolume::atlasShift() const {
	// X fills before Y, and both axes reach the same limit before Z advances.
	const int bits = 32 - core::countLeadingZeros(bricksPerRow - 1);
	if ((bricksPerCol > 1 && bricksPerRow != (1 << bits)) || (atlasSize.z > BrickSize && bricksPerCol != (1 << bits))) {
		return -1;
	}
	return bits;
}

int SparseGpuVolume::atlasIndex(int brick) const {
	const math::Vec3i &c = brickCoords[brick];
	return (int)(indirection[volumeOffset(c.x, c.y, c.z, coarseSize)] - BrickIdBias);
}

void SparseGpuVolume::shareBricks(int maxTextureAxis) {
	// The ray query shader reads the slot difference from a 32-bit float.
	if (brickCount < 2 || brickCount > (1 << 24)) {
		return;
	}
	core::Buffer<int> table((size_t)brickCount * 2, 0);
	constexpr int bytes = VoxelsPerBrick * sizeof(uint32_t);
	int slots = 0;
	for (int i = 0; i < brickCount; ++i) {
		const uint32_t *src = bricks + (size_t)i * VoxelsPerBrick;
		size_t key = core::hash(src, bytes) % table.size();
		while (table[key] && core_memcmp(src, bricks + (size_t)(table[key] - 1) * VoxelsPerBrick, bytes) != 0) {
			key = (key + 1) % table.size();
		}
		const math::Vec3i &c = brickCoords[i];
		uint32_t &entry = indirection[volumeOffset(c.x, c.y, c.z, coarseSize)];
		if (table[key]) {
			entry = BrickIdBias + atlasIndex(table[key] - 1);
		} else {
			table[key] = i + 1;
			entry = BrickIdBias + slots++;
		}
	}
	const math::Vec3i layout = voxelrender::brickAtlasDimensions(slots, maxTextureAxis / BrickSize);
	bricksPerRow = layout.x;
	bricksPerCol = layout.y;
	atlasSize = layout * BrickSize;
}

voxel::Region SparseGpuVolume::brickBounds(int index) const {
	static_assert(BrickSize <= 32, "Brick axis occupancy must fit in a word");
	core_assert(index >= 0 && index < brickCount);
	const uint32_t *src = bricks + (size_t)index * VoxelsPerBrick;
	// Project occupancy onto the three axes so dense bricks need no per-voxel min/max.
	uint32_t xs = 0, ys = 0, zs = 0;
	for (int z = 0; z < BrickSize; ++z) {
		for (int y = 0; y < BrickSize; ++y) {
			uint32_t row = 0;
			for (int x = 0; x < BrickSize; ++x) {
				row |= (uint32_t)(*src++ != 0u) << x;
			}
			if (row) {
				xs |= row;
				ys |= 1u << y;
				zs |= 1u << z;
			}
		}
	}
	const math::Vec3i origin = brickCoords[index] * BrickSize;
	if (!xs) {
		return voxel::Region(origin, origin + (BrickSize - 1));
	}
	const math::Vec3i lower(core::countTrailingZeros(xs), core::countTrailingZeros(ys), core::countTrailingZeros(zs));
	const math::Vec3i upper(31 - core::countLeadingZeros(xs), 31 - core::countLeadingZeros(ys),
							31 - core::countLeadingZeros(zs));
	return voxel::Region(origin + lower, origin + upper);
}

void freeSparseGpuVolume(SparseGpuVolume &volume) {
	core_free(volume.indirection);
	core_free(volume.bricks);
	core_free(volume.brickCoords);
	volume = SparseGpuVolume{};
}

void freeGpuMaterialAtlas(GpuMaterialAtlas &atlas) {
	core_free(atlas.albedoRgba);
	core_free(atlas.materials);
	atlas = GpuMaterialAtlas{};
}

void collectScenePalettes(const scenegraph::SceneGraph &sceneGraph, core::Buffer<const palette::Palette *> &palettes) {
	palettes.reserve(sceneGraph.size());
	for (const auto &e : sceneGraph.nodes()) {
		const scenegraph::SceneGraphNode &node = e->value;
		if (!node.isAnyModelNode() || !node.visible()) {
			continue;
		}
		const voxel::RawVolume *v = sceneGraph.resolveVolume(node);
		if (v == nullptr || !v->region().isValid()) {
			continue;
		}
		findOrAddPalette(palettes, sceneGraph.resolvePalette(node));
	}
}

bool buildSparseGpuVolume(const scenegraph::SceneGraph &sceneGraph, core::Buffer<const palette::Palette *> &palettes,
						  const math::Vec3i &worldMin, const math::Vec3i &volumeSize, int maxTextureAxis,
						  SparseGpuVolume &out, uint8_t *transmissive) {
	freeSparseGpuVolume(out);
	out.coarseSize = math::Vec3i(volumeSize.x / BrickSize, volumeSize.y / BrickSize, volumeSize.z / BrickSize);
	const size_t coarseCount = (size_t)out.coarseSize.x * (size_t)out.coarseSize.y * (size_t)out.coarseSize.z;
	uint8_t *occupancy = (uint8_t *)core_malloc(coarseCount);
	if (occupancy == nullptr) {
		Log::error("Failed to allocate pathtracer brick occupancy");
		return false;
	}
	core_memset(occupancy, 0, coarseCount);

	const voxel::Region packedRegion = voxel::Region::fromSize(volumeSize);
	// Pass 1: mark occupied bricks (parallel-safe: all writers store 255).
	for (const auto &e : sceneGraph.nodes()) {
		const scenegraph::SceneGraphNode &node = e->value;
		if (!node.isAnyModelNode() || !node.visible()) {
			continue;
		}
		const voxel::RawVolume *v = sceneGraph.resolveVolume(node);
		if (v == nullptr) {
			continue;
		}
		const math::Mat4f &world = sceneGraph.worldMatrix(node);
		voxelutil::visitVolumeParallel(
			*v,
			[&](int x, int y, int z, const voxel::Voxel &) {
				const math::Vec3f worldPos =
					math::Vec3f(world * math::Vec4f((float)x + 0.5f, (float)y + 0.5f, (float)z + 0.5f, 1.0f));
				const math::Vec3i dest = math::Vec3i(math::floor(worldPos)) - worldMin;
				if (!packedRegion.containsPoint(dest)) {
					return;
				}
				const int cx = dest.x / BrickSize;
				const int cy = dest.y / BrickSize;
				const int cz = dest.z / BrickSize;
				occupancy[volumeOffset(cx, cy, cz, out.coarseSize)] = 255u;
			},
			voxelutil::VisitSolid());
	}

	int occupiedBricks = 0;
	for (size_t i = 0; i < coarseCount; ++i) {
		if (occupancy[i] == 255u) {
			++occupiedBricks;
		}
	}

	// Pack bricks in a 3D atlas (X then Y then Z) so the full @c Limit::Max3DTextureSize cube is usable.
	const int maxBricksPerAxis = core_max(1, maxTextureAxis / BrickSize);
	const uint64_t maxBricks = (uint64_t)maxBricksPerAxis * (uint64_t)maxBricksPerAxis * (uint64_t)maxBricksPerAxis;
	if ((uint64_t)occupiedBricks > maxBricks) {
		out.bricksTruncated = true;
		occupiedBricks = (int)maxBricks;
		Log::warn("Pathtracer brick pool truncated to %i bricks (atlas %ix%ix%i bricks)", occupiedBricks, maxBricksPerAxis,
				  maxBricksPerAxis, maxBricksPerAxis);
	}

	uint32_t *brickIndexOfCell = (uint32_t *)core_malloc(coarseCount * sizeof(uint32_t));
	if (brickIndexOfCell == nullptr) {
		core_free(occupancy);
		Log::error("Failed to allocate pathtracer brick index map");
		return false;
	}
	for (size_t i = 0; i < coarseCount; ++i) {
		brickIndexOfCell[i] = ~0u;
	}

	out.brickCount = 0;
	out.brickCoords = (math::Vec3i *)core_malloc((size_t)core_max(1, occupiedBricks) * sizeof(math::Vec3i));
	out.bricks =
		(uint32_t *)core_malloc((size_t)core_max(1, occupiedBricks) * (size_t)VoxelsPerBrick * sizeof(uint32_t));
	if (out.brickCoords == nullptr || out.bricks == nullptr) {
		core_free(occupancy);
		core_free(brickIndexOfCell);
		freeSparseGpuVolume(out);
		Log::error("Failed to allocate pathtracer brick pool");
		return false;
	}
	core_memset(out.bricks, 0, (size_t)core_max(1, occupiedBricks) * (size_t)VoxelsPerBrick * sizeof(uint32_t));

	for (int cz = 0; cz < out.coarseSize.z; ++cz) {
		for (int cy = 0; cy < out.coarseSize.y; ++cy) {
			for (int cx = 0; cx < out.coarseSize.x; ++cx) {
				const size_t cell = (size_t)volumeOffset(cx, cy, cz, out.coarseSize);
				if (occupancy[cell] != 255u) {
					continue;
				}
				if (out.brickCount >= occupiedBricks) {
					occupancy[cell] = 0u;
					continue;
				}
				brickIndexOfCell[cell] = (uint32_t)out.brickCount;
				out.brickCoords[out.brickCount] = math::Vec3i(cx, cy, cz);
				++out.brickCount;
			}
		}
	}

	// Pass 2: write temporary palette (slot,color) indices; remapped to material payloads later.
	for (const auto &e : sceneGraph.nodes()) {
		const scenegraph::SceneGraphNode &node = e->value;
		if (!node.isAnyModelNode() || !node.visible()) {
			continue;
		}
		const voxel::RawVolume *v = sceneGraph.resolveVolume(node);
		if (v == nullptr) {
			continue;
		}
		const palette::Palette &nodePalette = sceneGraph.resolvePalette(node);
		const int slot = findOrAddPalette(palettes, nodePalette);
		const math::Mat4f &world = sceneGraph.worldMatrix(node);
		voxelutil::visitVolumeParallel(
			*v,
			[&](int x, int y, int z, const voxel::Voxel &voxel) {
				const math::Vec3f worldPos =
					math::Vec3f(world * math::Vec4f((float)x + 0.5f, (float)y + 0.5f, (float)z + 0.5f, 1.0f));
				const math::Vec3i dest = math::Vec3i(math::floor(worldPos)) - worldMin;
				if (!packedRegion.containsPoint(dest)) {
					return;
				}
				const int cx = dest.x / BrickSize;
				const int cy = dest.y / BrickSize;
				const int cz = dest.z / BrickSize;
				const uint32_t brickIndex = brickIndexOfCell[volumeOffset(cx, cy, cz, out.coarseSize)];
				if (brickIndex == ~0u) {
					return;
				}
				const uint32_t index = packVoxelIndex(slot, voxel.getColor());
				const int lx = dest.x - cx * BrickSize;
				const int ly = dest.y - cy * BrickSize;
				const int lz = dest.z - cz * BrickSize;
				out.bricks[(size_t)brickIndex * (size_t)VoxelsPerBrick + (size_t)brickLocalOffset(lx, ly, lz)] = index;
				if (index > 0 &&
					(voxel::isTransparent(voxel.getMaterial()) || nodePalette.hasAlpha(voxel.getColor()))) {
					transmissive[index - 1] = 1;
				}
			},
			voxelutil::VisitSolid());
	}

	buildEmptySpaceHierarchy(occupancy, out.coarseSize);

	out.indirection = (uint32_t *)core_malloc(coarseCount * sizeof(uint32_t));
	if (out.indirection == nullptr) {
		core_free(occupancy);
		core_free(brickIndexOfCell);
		freeSparseGpuVolume(out);
		Log::error("Failed to allocate pathtracer indirection grid");
		return false;
	}
	for (size_t i = 0; i < coarseCount; ++i) {
		if (occupancy[i] == 255u) {
			out.indirection[i] = brickIndexOfCell[i] + BrickIdBias;
		} else {
			out.indirection[i] = (uint32_t)occupancy[i];
		}
	}
	core_free(occupancy);
	core_free(brickIndexOfCell);

	const math::Vec3i layout = voxelrender::brickAtlasDimensions(out.brickCount, maxBricksPerAxis);
	out.bricksPerRow = layout.x;
	out.bricksPerCol = layout.y;
	out.atlasSize = layout * BrickSize;
	return true;
}

bool buildDenseMaterialAtlas(SparseGpuVolume &volume, const core::Buffer<const palette::Palette *> &palettes,
							 const uint8_t *transmissive, GpuMaterialAtlas &out) {
	freeGpuMaterialAtlas(out);
	const int paletteCount = (int)palettes.size();
	const size_t paletteEntries = (size_t)paletteCount * (size_t)palette::PaletteMaxColors;
	if (paletteEntries == 0u || volume.bricks == nullptr) {
		return true;
	}

	uint8_t *used = (uint8_t *)core_malloc(paletteEntries);
	if (used == nullptr) {
		Log::error("Failed to allocate pathtracer material usage map");
		return false;
	}
	core_memset(used, 0, paletteEntries);

	const size_t brickVoxels = (size_t)core_max(1, volume.brickCount) * (size_t)VoxelsPerBrick;
	for (size_t i = 0; i < brickVoxels; ++i) {
		const uint32_t index = volume.bricks[i];
		if (index == 0u || index > paletteEntries) {
			continue;
		}
		used[index - 1u] = 1u;
	}

	uint32_t *remap = (uint32_t *)core_malloc((paletteEntries + 1u) * sizeof(uint32_t));
	if (remap == nullptr) {
		core_free(used);
		Log::error("Failed to allocate pathtracer material remap");
		return false;
	}
	remap[0] = 0u;
	uint32_t nextId = 1u;
	const uint32_t idMask = (uint32_t)shader::VoxelpathtracerShaderConstants::getVoxelMaterialIdMask();
	for (size_t i = 0; i < paletteEntries; ++i) {
		if (used[i] == 0u) {
			remap[i + 1u] = 0u;
			continue;
		}
		if (nextId > idMask) {
			core_free(used);
			core_free(remap);
			Log::error("Pathtracer material count exceeds %u (14-bit payload field)", idMask);
			return false;
		}
		remap[i + 1u] = nextId++;
	}
	core_free(used);

	out.materialCount = (int)(nextId - 1u);
	if (out.materialCount <= 0) {
		core_free(remap);
		return true;
	}

	out.albedoRgba = (uint8_t *)core_malloc((size_t)out.materialCount * 4u);
	out.materials = (GpuMaterial *)core_malloc((size_t)out.materialCount * sizeof(GpuMaterial));
	if (out.albedoRgba == nullptr || out.materials == nullptr) {
		core_free(remap);
		freeGpuMaterialAtlas(out);
		Log::error("Failed to allocate pathtracer dense material atlas");
		return false;
	}
	core_memset(out.albedoRgba, 0, (size_t)out.materialCount * 4u);
	core_memset(out.materials, 0, (size_t)out.materialCount * sizeof(GpuMaterial));

	for (size_t oldIndex = 1; oldIndex <= paletteEntries; ++oldIndex) {
		const uint32_t denseId = remap[oldIndex];
		if (denseId == 0u) {
			continue;
		}
		const int slot = (int)((oldIndex - 1u) / (uint32_t)palette::PaletteMaxColors);
		const int color = (int)((oldIndex - 1u) % (uint32_t)palette::PaletteMaxColors);
		const palette::Palette &p = *palettes[slot];
		const color::RGBA c = p.color((uint8_t)color);
		uint8_t *rgba = out.albedoRgba + (size_t)(denseId - 1u) * 4u;
		rgba[0] = c.r;
		rgba[1] = c.g;
		rgba[2] = c.b;
		rgba[3] = c.a;
		out.materials[denseId - 1u] =
			packGpuMaterial(p.material((uint8_t)color), c.a, transmissive[oldIndex - 1u] != 0);
	}

	for (size_t i = 0; i < brickVoxels; ++i) {
		const uint32_t oldIndex = volume.bricks[i];
		if (oldIndex == 0u || oldIndex > paletteEntries) {
			volume.bricks[i] = 0u;
			continue;
		}
		const uint32_t denseId = remap[oldIndex];
		if (denseId == 0u) {
			volume.bricks[i] = 0u;
			continue;
		}
		const GpuMaterial &mat = out.materials[denseId - 1u];
		volume.bricks[i] = packVoxelPayload(denseId, mat.transmits > 0.0f, mat.emission > 0.0f);
	}
	core_free(remap);
	return true;
}

void gatherSceneEmitLights(const SparseGpuVolume &volume, int materialCount, const GpuMaterial *materials,
						   const uint8_t *albedoRgba, GpuEmitLight *emitLights, int &emitCount,
						   float &emitterLuminance) {
	emitCount = 0;
	emitterLuminance = 0.0f;
	if (emitLights == nullptr || volume.bricks == nullptr || volume.brickCoords == nullptr || materials == nullptr ||
		albedoRgba == nullptr) {
		return;
	}
	core_memset(emitLights, 0, (size_t)MaxEmitLights * sizeof(GpuEmitLight));
	int seen = 0;
	for (int brickIndex = 0; brickIndex < volume.brickCount; ++brickIndex) {
		const math::Vec3i brick = volume.brickCoords[brickIndex];
		const uint32_t *brickVoxels = volume.bricks + (size_t)brickIndex * (size_t)VoxelsPerBrick;
		for (int lz = 0; lz < BrickSize; ++lz) {
			for (int ly = 0; ly < BrickSize; ++ly) {
				for (int lx = 0; lx < BrickSize; ++lx) {
					const uint32_t payload = brickVoxels[brickLocalOffset(lx, ly, lz)];
					if (!voxelPayloadEmits(payload)) {
						continue;
					}
					const uint32_t mid = voxelMaterialId(payload);
					if (mid == 0u || (int)mid > materialCount) {
						continue;
					}
					const size_t materialIndex = (size_t)(mid - 1u);
					if (materials[materialIndex].emission <= 0.0f) {
						continue;
					}
					++seen;
					int dest = emitCount;
					if (emitCount < MaxEmitLights) {
						++emitCount;
					} else {
						dest = (int)((uint32_t)(seen * KnuthHashMul) % (uint32_t)seen);
						if (dest >= MaxEmitLights) {
							continue;
						}
					}
					const uint8_t *rgba = albedoRgba + materialIndex * 4u;
					const math::Vec3f srgb = math::Vec3f(rgba[0], rgba[1], rgba[2]) / 255.0f;
					const math::Vec3i cell(brick.x * BrickSize + lx, brick.y * BrickSize + ly, brick.z * BrickSize + lz);
					emitLights[dest] = packGpuEmitLight(cell, srgb, materials[materialIndex]);
				}
			}
		}
	}
	emitterLuminance = buildEmitterAliasTable(emitLights, emitCount);
}

PreparedGpuScene::~PreparedGpuScene() {
	free();
}

PreparedGpuScene::PreparedGpuScene(PreparedGpuScene &&other) noexcept {
	*this = core::move(other);
}

PreparedGpuScene &PreparedGpuScene::operator=(PreparedGpuScene &&other) noexcept {
	if (this != &other) {
		free();
		sparse = other.sparse;
		other.sparse = SparseGpuVolume{};
		materials = other.materials;
		other.materials = GpuMaterialAtlas{};
		worldMin = other.worldMin;
		volumeSize = other.volumeSize;
		empty = other.empty;
		volumeTruncated = other.volumeTruncated;
		success = other.success;
		other.empty = true;
		other.volumeTruncated = false;
		other.success = false;
	}
	return *this;
}

void PreparedGpuScene::free() {
	freeSparseGpuVolume(sparse);
	freeGpuMaterialAtlas(materials);
	worldMin = math::Vec3i(0);
	volumeSize = math::Vec3i(0);
	empty = true;
	volumeTruncated = false;
	success = false;
}

PreparedGpuScene prepareGpuScene(const scenegraph::SceneGraph &sceneGraph, int maxTextureAxis) {
	PreparedGpuScene out;
	core::IProgress &progress = core::currentProgress();
	progress.setText("Building scene");
	progress.setProgress(0.0f);

	core::Buffer<const palette::Palette *> palettes;
	collectScenePalettes(sceneGraph, palettes);

	const voxel::Region worldRegion = sceneGraph.sceneRegion(0, true);
	if (palettes.empty() || !worldRegion.isValid()) {
		out.empty = true;
		out.success = true;
		progress.setProgress(1.0f);
		return out;
	}

	out.empty = false;
	out.worldMin = worldRegion.getLowerCorner();
	bool truncated = false;
	out.volumeSize = clampVolumeSize(worldRegion.getDimensionsInVoxels(), maxTextureAxis, truncated);
	out.volumeTruncated = truncated;
	if (truncated) {
		Log::warn("Pathtracer volume truncated to %ix%ix%i (indirection grid / texture limits)", out.volumeSize.x,
				  out.volumeSize.y, out.volumeSize.z);
	}

	const size_t transmissiveCount = (size_t)palettes.size() * palette::PaletteMaxColors;
	uint8_t *transmissive = (uint8_t *)core_malloc(transmissiveCount);
	if (transmissive == nullptr) {
		Log::error("Failed to allocate pathtracer transmissive flags");
		return out;
	}
	core_memset(transmissive, 0, transmissiveCount);

	progress.setProgress(0.05f);
	if (!buildSparseGpuVolume(sceneGraph, palettes, out.worldMin, out.volumeSize, maxTextureAxis, out.sparse,
							  transmissive)) {
		core_free(transmissive);
		return out;
	}
	if (out.sparse.bricksTruncated) {
		out.volumeTruncated = true;
	}

	progress.setText("Building materials");
	progress.setProgress(0.85f);
	if (!buildDenseMaterialAtlas(out.sparse, palettes, transmissive, out.materials)) {
		core_free(transmissive);
		out.free();
		return out;
	}
	core_free(transmissive);
	out.sparse.shareBricks(maxTextureAxis);
	out.success = true;
	progress.setProgress(1.0f);
	return out;
}

} // namespace voxelpathtracer
