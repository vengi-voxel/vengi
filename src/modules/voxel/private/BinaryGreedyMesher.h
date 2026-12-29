/**
 * @file
 *
 * https://github.com/cgerikj/binary-greedy-meshing
 */

#pragma once

#include "core/Common.h"
#include "core/collection/Array.h"
#include "core/collection/DynamicArray.h"
#include "math/Vec3i.h"
#include "voxel/Voxel.h"

namespace voxel {

class RawVolume;
class Region;
struct ChunkMesh;

static constexpr int BinaryMesherSide = 64;
using BinaryMesherBuffer = core::Array<Voxel, BinaryMesherSide * BinaryMesherSide * BinaryMesherSide>;

/**
 * @brief Extracts mesh geometry from a voxel volume using binary greedy meshing
 *
 * This function performs high-performance mesh extraction using binary operations
 * combined with greedy meshing. It generates optimized geometry with minimal
 * triangle counts while supporting ambient occlusion.
 *
 * @section extract_requirements Input Requirements
 *
 * The input data includes duplicate edge data from neighboring chunks which is used
 * for visibility culling and AO. For optimal performance, your world data should
 * already be structured this way so that you can feed the data straight into this
 * algorithm.
 *
 * Input data is in the RawVolume's native XYZ order (X innermost) and
 * the chunk is 64^3 which results in a 62^3 mesh.
 * The 2-voxel reduction accounts for the 1-voxel border padding on each side.
 *
 * @section extract_output Output
 *
 * Generates two separate meshes stored in the ChunkMesh:
 * - mesh[0]: Opaque geometry (solid voxels)
 * - mesh[1]: Transparent geometry
 *
 * @param volData Source voxel volume to extract from
 * @param offset World space offset applied to all vertex positions
 * @param result Output chunk mesh containing opaque and transparent geometry
 * @param translate World space offset applied to all vertex positions
 * @param scratch Padded voxel data reused across chunks of this extraction
 * @param ambientOcclusion If true, calculates per-vertex AO based on neighboring voxels.
 *                         Disabling AO allows more aggressive quad merging but reduces
 *                         visual quality.
 *
 * @note The chunk size is limited to 62 voxels because we use 64-bit masks with
 *       1-voxel border padding on each side (62 + 2 = 64 bits).
 *
 * @see extractBinaryGreedyMeshType() for the core meshing algorithm
 */
CORE_NO_SANITIZE_ADDRESS void extractBinaryGreedyMesh(const voxel::RawVolume *volData, const math::Vec3i &offset,
													  ChunkMesh *result, const math::Vec3i &translate,
													  BinaryMesherBuffer &scratch, bool ambientOcclusion = true,
													  bool preserveVoxelNormals = true);

bool exceedsBinaryMesherRegion(const voxel::Region &region);
core::DynamicArray<voxel::Region> getBinaryMesherRegions(const voxel::Region &region);

} // namespace voxel
