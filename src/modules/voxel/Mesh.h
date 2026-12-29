/**
 * @file
 */

#pragma once

#include "VoxelVertex.h"
#include "core/collection/Buffer.h"
#include "math/Vec3i.h"
#include "math/Vec3f.h"
#include "math/Vec2f.h"

namespace voxel {

using VertexArray = core::Buffer<voxel::VoxelVertex, 1024>;
using IndexArray = core::Buffer<voxel::IndexType, 1024>;
using NormalArray = core::Buffer<math::Vec3f, 1024>;
using UVArray = core::Buffer<math::Vec2f, 1024>;

struct MeshTopologyStats {
	int triangles = 0;
	int degenerateTriangles = 0;
	int coincidentTriangles = 0;
	int openEdges = 0;
	int nonManifoldEdges = 0;

	bool isWatertight() const {
		return triangles > 0 && degenerateTriangles == 0 && openEdges == 0;
	}

	bool isManifold() const {
		return triangles > 0 && degenerateTriangles == 0 && coincidentTriangles == 0 && nonManifoldEdges == 0;
	}

	bool isWatertightAndManifold() const {
		return isWatertight() && isManifold();
	}
};

/**
 * @brief A simple and general-purpose mesh class to represent the data returned by the surface extraction functions.
 */
class Mesh {
public:
	struct Growth {
		int vertices;
		int indices;
	};
	explicit Mesh(Growth growth) : _mayGetResized(true), _initialVertices(growth.vertices), _initialIndices(growth.indices) {}
	Mesh(int vertices, int indices, bool mayGetResized = false);
	Mesh() : Mesh(128, 128, true) {}
	Mesh(Mesh&& other) noexcept;
	Mesh(const Mesh& other);
	~Mesh();

	Mesh& operator=(const Mesh& other);
	Mesh& operator=(Mesh&& other) noexcept;

	size_t getNoOfVertices() const;
	const VoxelVertex& getVertex(IndexType index) const;
	const VoxelVertex* getRawVertexData() const;

	size_t getNoOfIndices() const;
	IndexType getIndex(IndexType index) const;
	const IndexType* getRawIndexData() const;

	const IndexArray& getIndexVector() const;
	const VertexArray& getVertexVector() const;
	const NormalArray& getNormalVector() const;
	const UVArray& getUVVector() const;
	IndexArray& getIndexVector();
	VertexArray& getVertexVector();
	NormalArray& getNormalVector();
	UVArray& getUVVector();

	// e.g. for transparency
	// returns true if sorting was needed
	bool sort(const math::Vec3f &cameraPos);

	const math::Vec3i& getOffset() const;
	void setOffset(const math::Vec3i& offset);

	IndexType addVertex(const VoxelVertex& vertex);
	IndexType addVertex(const VoxelVertex& vertex, const math::Vec2f &uv);
	void addTriangle(IndexType index0, IndexType index1, IndexType index2);
	/** Append four vertices in winding order, splitting along 0-2 if flipped, otherwise 1-3. */
	void addQuad(const VoxelVertex (&vertices)[4], bool flipped);
	void setNormal(IndexType index, const math::Vec3f &normal);

	void optimize();

	/** Discard geometry and retain the buffers for another extraction. */
	void reset();
	void clear();
	bool isEmpty() const;
	void removeUnusedVertices();
	void compressIndices();
	void calculateBounds();
	void calculateNormals();
	/**
	 * @brief Analyze the mesh topology for watertightness and 2-manifoldness.
	 * @param quantScale When > 0.0, vertices at the same quantized 3D position are welded before
	 * checking edge incidence. When <= 0.0, raw vertex indices are used directly.
	 */
	MeshTopologyStats analyzeTopology(double quantScale = 10000.0) const;
	bool isWatertightAndManifold(double quantScale = 10000.0) const;
	math::Vec3f mins() const { return _mins; }
	math::Vec3f maxs() const { return _maxs; }

	const uint8_t* compressedIndices() const;
	size_t compressedIndexSize() const;

	bool operator<(const Mesh& rhs) const;
private:
	alignas(16) IndexArray _vecIndices;
	alignas(16) VertexArray _vecVertices;
	alignas(16) NormalArray _normals; // marching cubes only
	alignas(16) UVArray _uvs;
	math::Vec3f _mins {0};
	math::Vec3f _maxs {0};
	uint8_t *_compressedIndices = nullptr;
	size_t _compressedIndexSize = 0u;
	math::Vec3i _offset{0};
	math::Vec3f _lastCameraPos{0.0f};
	bool _mayGetResized; // just for development purposes
	int _initialVertices;
	int _initialIndices;
};

inline const uint8_t* Mesh::compressedIndices() const {
	return _compressedIndices;
}

inline size_t Mesh::compressedIndexSize() const {
	return _compressedIndexSize;
}

}
