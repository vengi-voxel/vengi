/**
 * @file
 */

#pragma once

#include "core/NonCopyable.h"
#include "math/Vec4f.h"
#include "video/Buffer.h"
#include "voxel/MeshState.h"

namespace voxelrender {

struct RenderState : public core::NonCopyable {
	static constexpr int MaxLodLevels = 4; // 0 = full, 1 = 1/2x, 2 = 1/4x, 3 = 1/8x

	struct ChunkRange {
		math::Vec3f mins;
		math::Vec3f maxs;
		uint32_t first;
		uint32_t count;
		math::Vec4f plane{0.0f};
	};
	core::Buffer<ChunkRange> _opaqueChunks;

	RenderState() = default;
	RenderState(RenderState &&other) noexcept
		: _opaqueChunks(core::move(other._opaqueChunks)), _pendingOpaqueIndices(other._pendingOpaqueIndices),
		  _culled(other._culled), _empty(other._empty), _dirtyNormals(other._dirtyNormals),
		  _normalPreviewBufferIndex(other._normalPreviewBufferIndex), _lodBuiltMask(other._lodBuiltMask) {
		for (int i = 0; i < voxel::MeshType_Max; ++i) {
			_vertexBufferIndex[i] = other._vertexBufferIndex[i];
			_normalBufferIndex[i] = other._normalBufferIndex[i];
			_indexBufferIndex[i] = other._indexBufferIndex[i];
			_vertexBuffer[i] = core::move(other._vertexBuffer[i]);
			other._vertexBufferIndex[i] = -1;
			other._normalBufferIndex[i] = -1;
			other._indexBufferIndex[i] = -1;
		}
		for (int i = 0; i < MaxLodLevels - 1; ++i) {
			_lodVertexBufferIndex[i] = other._lodVertexBufferIndex[i];
			_lodIndexBufferIndex[i] = other._lodIndexBufferIndex[i];
			_lodIndexCount[i] = other._lodIndexCount[i];
			_lodVertexBuffer[i] = core::move(other._lodVertexBuffer[i]);
			other._lodVertexBufferIndex[i] = -1;
			other._lodIndexBufferIndex[i] = -1;
			other._lodIndexCount[i] = 0u;
		}
		other._normalPreviewBufferIndex = -1;
		other._lodBuiltMask = 0u;
	}
	RenderState &operator=(RenderState &&other) noexcept {
		if (this != &other) {
			_opaqueChunks = core::move(other._opaqueChunks);
			_pendingOpaqueIndices = other._pendingOpaqueIndices;
			_culled = other._culled;
			_empty = other._empty;
			_dirtyNormals = other._dirtyNormals;
			_normalPreviewBufferIndex = other._normalPreviewBufferIndex;
			_lodBuiltMask = other._lodBuiltMask;
			for (int i = 0; i < voxel::MeshType_Max; ++i) {
				_vertexBufferIndex[i] = other._vertexBufferIndex[i];
				_normalBufferIndex[i] = other._normalBufferIndex[i];
				_indexBufferIndex[i] = other._indexBufferIndex[i];
				_vertexBuffer[i] = core::move(other._vertexBuffer[i]);
				other._vertexBufferIndex[i] = -1;
				other._normalBufferIndex[i] = -1;
				other._indexBufferIndex[i] = -1;
			}
			for (int i = 0; i < MaxLodLevels - 1; ++i) {
				_lodVertexBufferIndex[i] = other._lodVertexBufferIndex[i];
				_lodIndexBufferIndex[i] = other._lodIndexBufferIndex[i];
				_lodIndexCount[i] = other._lodIndexCount[i];
				_lodVertexBuffer[i] = core::move(other._lodVertexBuffer[i]);
				other._lodVertexBufferIndex[i] = -1;
				other._lodIndexBufferIndex[i] = -1;
				other._lodIndexCount[i] = 0u;
			}
			other._normalPreviewBufferIndex = -1;
			other._lodBuiltMask = 0u;
		}
		return *this;
	}

	uint32_t _pendingOpaqueIndices = 0;
	bool _culled = false;
	bool _empty = false; // this is only updated for non hidden nodes
	bool _dirtyNormals = false;
	int32_t _vertexBufferIndex[voxel::MeshType_Max]{-1, -1};
	int32_t _normalBufferIndex[voxel::MeshType_Max]{-1, -1};
	int32_t _normalPreviewBufferIndex = -1;
	int32_t _indexBufferIndex[voxel::MeshType_Max]{-1, -1};
	video::Buffer _vertexBuffer[voxel::MeshType_Max];
	int32_t _lodVertexBufferIndex[MaxLodLevels - 1]{-1, -1, -1};
	int32_t _lodIndexBufferIndex[MaxLodLevels - 1]{-1, -1, -1};
	uint32_t _lodIndexCount[MaxLodLevels - 1]{0u, 0u, 0u};
	video::Buffer _lodVertexBuffer[MaxLodLevels - 1];
	uint8_t _lodBuiltMask = 0u;

	uint32_t indices(voxel::MeshType type) const;
	uint32_t opaqueIndices() const {
		return _pendingOpaqueIndices ? _pendingOpaqueIndices : indices(voxel::MeshType_Opaque);
	}
	uint32_t lodIndices(int lod) const;
	video::Buffer &opaqueBuffer(int lod);

	bool hasData() const;
};

} // namespace voxelrender
