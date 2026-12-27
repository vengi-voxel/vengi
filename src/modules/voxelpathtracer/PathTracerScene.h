/**
 * @file
 * @brief CPU-side scene packing for the GPU pathtracer (sparse bricks, materials, emitters).
 */

#pragma once

#include "GpuSceneData.h"
#include "core/collection/Buffer.h"
#include <stdint.h>
#include "math/Vec3i.h"

namespace voxel {
class Region;
}

namespace palette {
class Palette;
}

namespace scenegraph {
class SceneGraph;
}

namespace voxelpathtracer {

static constexpr int MaxEmitLights = 4096;
/** @brief Indirection entries below this are empty-skip levels; brick ids are stored as id + BrickIdBias. */
using voxelrender::BrickIdBias;

int pathTracerBrickSize();
int pathTracerVoxelsPerBrick();

/**
 * @brief Sparse GPU volume: coarse indirection grid + packed brick atlas.
 * Caller owns indirection, bricks, and brickCoords and must core_free them.
 */
struct SparseGpuVolume {
	uint32_t *indirection = nullptr;
	math::Vec3i coarseSize{0};
	uint32_t *bricks = nullptr;
	math::Vec3i *brickCoords = nullptr;
	int brickCount = 0;
	/** @brief Brick atlas grid size in bricks (X = row, Y = col, Z = layers). */
	int bricksPerRow = 1;
	int bricksPerCol = 1;
	math::Vec3i atlasSize{0};
	bool bricksTruncated = false;

	/** @brief GPU atlas slot for a spatial brick. Equal payloads may share a slot. */
	int atlasIndex(int brick) const;
	/** @brief Bits per atlas axis, or -1 when wrapping requires division. */
	int atlasShift() const;
	/** @brief Remap the grid after material packing. Keep all spatial bricks for emitters and ray queries. */
	void shareBricks(int maxTextureAxis);

	/** @brief Inclusive bounds of the occupied voxels in volume coordinates. */
	voxel::Region brickBounds(int index) const;
};

void freeSparseGpuVolume(SparseGpuVolume &volume);

/**
 * @brief Dense material table for used palette colors (1..N).
 * Caller owns albedoRgba and materials and must core_free them.
 */
struct GpuMaterialAtlas {
	uint8_t *albedoRgba = nullptr;
	GpuMaterial *materials = nullptr;
	int materialCount = 0;
};

void freeGpuMaterialAtlas(GpuMaterialAtlas &atlas);

void collectScenePalettes(const scenegraph::SceneGraph &sceneGraph, core::Buffer<const palette::Palette *> &palettes);

/**
 * @brief Rasterize visible models into a sparse brick pool.
 * @param[in] maxTextureAxis @c Limit::Max3DTextureSize style limit for the brick atlas.
 * @param[in,out] transmissive Temporary palette*color flags for alpha/glass classification.
 * Bricks still store temporary (slot,color) indices until buildDenseMaterialAtlas().
 */
bool buildSparseGpuVolume(const scenegraph::SceneGraph &sceneGraph, core::Buffer<const palette::Palette *> &palettes,
						  const math::Vec3i &worldMin, const math::Vec3i &volumeSize, int maxTextureAxis,
						  SparseGpuVolume &out, uint8_t *transmissive);

/**
 * @brief Remap brick voxels to dense materialId+flags and build flat albedo/material tables.
 * @param[in,out] volume Bricks are rewritten from temporary palette indices to packed payloads.
 */
bool buildDenseMaterialAtlas(SparseGpuVolume &volume, const core::Buffer<const palette::Palette *> &palettes,
							 const uint8_t *transmissive, GpuMaterialAtlas &out);

void gatherSceneEmitLights(const SparseGpuVolume &volume, int materialCount, const GpuMaterial *materials,
						   const uint8_t *albedoRgba, GpuEmitLight *emitLights, int &emitCount,
						   float &emitterLuminance);

/**
 * @brief CPU-side pathtracer scene ready for GL upload on the main thread.
 * Owns sparse volume and material atlas allocations; movable, not copyable.
 */
struct PreparedGpuScene {
	SparseGpuVolume sparse;
	GpuMaterialAtlas materials;
	math::Vec3i worldMin{0};
	math::Vec3i volumeSize{0};
	bool empty = true;
	bool volumeTruncated = false;
	bool success = false;

	PreparedGpuScene() = default;
	~PreparedGpuScene();
	PreparedGpuScene(const PreparedGpuScene &) = delete;
	PreparedGpuScene &operator=(const PreparedGpuScene &) = delete;
	PreparedGpuScene(PreparedGpuScene &&other) noexcept;
	PreparedGpuScene &operator=(PreparedGpuScene &&other) noexcept;

	void free();
};

/**
 * @brief Build sparse bricks and material atlas without touching the GPU.
 * Safe to call from a worker thread when @p sceneGraph is exclusively owned.
 * @param[in] maxTextureAxis Value from @c pathTracerMaxTextureAxis() (capture on the GL thread).
 */
PreparedGpuScene prepareGpuScene(const scenegraph::SceneGraph &sceneGraph, int maxTextureAxis);

} // namespace voxelpathtracer
