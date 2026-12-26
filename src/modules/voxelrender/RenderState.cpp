/**
 * @file
 */

#include "RenderState.h"
#include "voxel/VoxelVertex.h"

namespace voxelrender {

uint32_t RenderState::indices(voxel::MeshType type) const {
	return _indexBufferIndex[type] < 0 ? 0u : _vertexBuffer[type].elements(_indexBufferIndex[type], 1, sizeof(voxel::IndexType));
}

uint32_t RenderState::lodIndices(int lod) const {
	if (lod <= 0 || lod >= MaxLodLevels) {
		return indices(voxel::MeshType_Opaque);
	}
	return _lodIndexCount[lod - 1];
}

video::Buffer &RenderState::opaqueBuffer(int lod) {
	if (lod <= 0 || lod >= MaxLodLevels) {
		return _vertexBuffer[voxel::MeshType_Opaque];
	}
	return _lodVertexBuffer[lod - 1];
}

bool RenderState::hasData() const {
	return indices(voxel::MeshType_Opaque) > 0 || indices(voxel::MeshType_Transparency) > 0;
}

} // namespace voxelrender
