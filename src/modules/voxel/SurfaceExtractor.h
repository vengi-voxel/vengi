/**
 * @file
 */

#pragma once

#include "core/collection/Buffer.h"
#include "math/Vec3i.h"

namespace palette {
class Palette;
}

namespace voxel {
class RawVolume;
class Region;
struct ChunkMesh;

enum class SurfaceExtractionType { Cubic, MarchingCubes, Binary, GreedyTexture, DualContouring, Max };

inline bool hasGeneratedNormals(SurfaceExtractionType type) {
	return type == SurfaceExtractionType::MarchingCubes || type == SurfaceExtractionType::DualContouring;
}

struct SurfaceExtractionContext {
	SurfaceExtractionContext(const RawVolume *_volume, const palette::Palette &_palette, const Region &_region,
							 ChunkMesh &_mesh, const math::Vec3i &_translate, SurfaceExtractionType _type,
							 bool _mergeQuads, bool _reuseVertices, bool _ambientOcclusion, bool _optimize,
							 bool _textureDedupe = true)
		: volume(_volume), palette(_palette), region(_region), mesh(_mesh), translate(_translate), type(_type),
		  mergeQuads(_mergeQuads), reuseVertices(_reuseVertices), ambientOcclusion(_ambientOcclusion),
		  optimize(_optimize), textureDedupe(_textureDedupe) {
	}
	const RawVolume *volume;
	const palette::Palette &palette; // used only for MarchingCubes and GreedyTexture
	const Region &region;
	ChunkMesh &mesh;
	const math::Vec3i translate;
	const SurfaceExtractionType type;
	const bool mergeQuads;		 // used only for Cubic
	const bool reuseVertices;	 // used only for Cubic
	const bool ambientOcclusion; // used only for Cubic and Binary
	const bool optimize;
	const bool textureDedupe;	 // used only for GreedyTexture
	// Cubic and Binary retain normal boundaries for rendering by default.
	bool preserveVoxelNormals = true;
	// Keep the output buffers when extracting multiple models into the same mesh.
	bool reuseMeshBuffers = false;

	// used only for GreedyTexture
	int textureWidth = 0;
	int textureHeight = 0;
	core::Buffer<uint8_t> textureData;
};

SurfaceExtractionContext buildBinaryContext(const RawVolume *volume, const Region &region, ChunkMesh &mesh,
											const math::Vec3i &translate = math::Vec3i(0), bool ambientOcclusion = true,
											bool optimize = false);
SurfaceExtractionContext buildCubicContext(const RawVolume *volume, const Region &region, ChunkMesh &mesh,
										   const math::Vec3i &translate = math::Vec3i(0), bool mergeQuads = true,
										   bool reuseVertices = true, bool ambientOcclusion = true,
										   bool optimize = false);
SurfaceExtractionContext buildMarchingCubesContext(const RawVolume *volume, const Region &region, ChunkMesh &mesh,
												   const palette::Palette &palette, bool optimize = false);
SurfaceExtractionContext buildGreedyTextureContext(const RawVolume *volume, const Region &region, ChunkMesh &mesh,
												   const palette::Palette &palette, bool optimize = false);
// The region owns edges by their upper endpoint. Extend the upper corner by one for a whole volume.
SurfaceExtractionContext buildDualContouringContext(const RawVolume *volume, const Region &region, ChunkMesh &mesh,
													const math::Vec3i &translate = math::Vec3i(0), bool optimize = false);

void extractSurface(SurfaceExtractionContext &ctx);

voxel::SurfaceExtractionContext createContext(voxel::SurfaceExtractionType type, const voxel::RawVolume *volume,
											  const voxel::Region &region, const palette::Palette &palette,
											  voxel::ChunkMesh &mesh, const math::Vec3i &translate,
											  bool mergeQuads = true, bool reuseVertices = true,
											  bool ambientOcclusion = true, bool optimize = false);

} // namespace voxel
