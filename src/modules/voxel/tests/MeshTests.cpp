/**
 * @file
 */

#include "core/ConfigVar.h"
#include "voxel/tests/AbstractVoxelTest.h"
#include "voxel/ChunkMesh.h"
#include "voxel/Mesh.h"
#include "voxel/RawVolume.h"
#include "voxel/Region.h"
#include "voxel/SurfaceExtractor.h"
#include "voxel/Voxel.h"
#include "voxel/VoxelVertex.h"
#include "math/Vec3i.h"
#include "math/Vec3f.h"

namespace voxel {

class MeshTest : public AbstractVoxelTest {
protected:
	static void addColoredQuad(Mesh &mesh, const math::Vec3f &p0, const math::Vec3f &p1, const math::Vec3f &p2,
							   const math::Vec3f &p3, uint8_t colorIndex) {
		auto addVertex = [&](const math::Vec3f &pos) {
			VoxelVertex vertex;
			vertex.position = pos;
			vertex.colorIndex = colorIndex;
			vertex.ambientOcclusion = 3;
			vertex.normalIndex = 0;
			return mesh.addVertex(vertex);
		};
		const IndexType i0 = addVertex(p0);
		const IndexType i1 = addVertex(p1);
		const IndexType i2 = addVertex(p2);
		const IndexType i3 = addVertex(p3);
		mesh.addTriangle(i0, i1, i2);
		mesh.addTriangle(i0, i2, i3);
	}

	static bool triangleUsesColor(const Mesh &mesh, uint8_t colorIndex) {
		const IndexArray &indices = mesh.getIndexVector();
		const VertexArray &vertices = mesh.getVertexVector();
		for (size_t i = 0; i < indices.size(); i += 3) {
			if (vertices[indices[i]].colorIndex == colorIndex || vertices[indices[i + 1]].colorIndex == colorIndex ||
				vertices[indices[i + 2]].colorIndex == colorIndex) {
				return true;
			}
		}
		return false;
	}
};

TEST_F(MeshTest, DISABLED_testSort) {
	Mesh mesh;
	voxel::VoxelVertex v;
	v.info = 3;
	v.colorIndex = 0;
	v.position = {31.000000, 0.000000, 0.000000};
	mesh.addVertex(v);
	v.position = {31.000000, 0.000000, 1.000000};
	mesh.addVertex(v);
	v.position = {31.000000, 1.000000, 1.000000};
	mesh.addVertex(v);
	v.position = {31.000000, 1.000000, 0.000000};
	mesh.addVertex(v);
	v.position = {32.000000, 0.000000, 0.000000};
	mesh.addVertex(v);
	v.position = {32.000000, 0.000000, 1.000000};
	mesh.addVertex(v);
	v.position = {32.000000, 1.000000, 0.000000};
	mesh.addVertex(v);
	v.position = {32.000000, 1.000000, 1.000000};
	mesh.addVertex(v);
	mesh.addTriangle(4, 6, 7);
	mesh.addTriangle(4, 7, 5);
	mesh.addTriangle(3, 2, 7);
	mesh.addTriangle(3, 7, 6);
	mesh.addTriangle(1, 5, 7);
	mesh.addTriangle(1, 7, 2);
	mesh.addTriangle(0, 1, 2);
	mesh.addTriangle(0, 2, 3);
	mesh.addTriangle(0, 4, 5);
	mesh.addTriangle(0, 5, 1);
	mesh.addTriangle(0, 3, 6);
	mesh.addTriangle(0, 6, 4);

	EXPECT_TRUE(mesh.sort(math::Vec3f(100.0f, 100.0f, 100.0f)));
}

// https://github.com/vengi-voxel/vengi/issues/833
TEST_F(MeshTest, testOptimizePreservesColors) {
	core::VarPtr simplifyRatio = core::getVar(cfg::VoxformatMeshSimplifyRatio);
	const float previousRatio = simplifyRatio->floatVal();
	simplifyRatio->setVal(0.8f);

	Mesh mesh;
	addColoredQuad(mesh, {0, 0, 0}, {1, 0, 0}, {1, 0, 1}, {0, 0, 1}, 10);
	addColoredQuad(mesh, {1, 0, 0}, {2, 0, 0}, {2, 0, 1}, {1, 0, 1}, 20);

	const size_t indexCountBefore = mesh.getNoOfIndices();
	ASSERT_GE(indexCountBefore, 9u);

	mesh.optimize();

	EXPECT_GT(mesh.getNoOfIndices(), 0u);
	EXPECT_TRUE(triangleUsesColor(mesh, 10)) << "Color 10 should remain after optimization";
	EXPECT_TRUE(triangleUsesColor(mesh, 20)) << "Color 20 should remain after optimization";
	simplifyRatio->setVal(previousRatio);
}

TEST_F(MeshTest, testOptimizeReducesIndices) {
	core::VarPtr simplifyRatio = core::getVar(cfg::VoxformatMeshSimplifyRatio);
	const float previousRatio = simplifyRatio->floatVal();
	simplifyRatio->setVal(0.5f);

	// Build a grid with shared vertices so the simplifier can identify interior edges
	constexpr int gridSize = 8;
	Mesh mesh;
	const uint8_t color = 42;
	// Create shared vertex grid
	for (int z = 0; z <= gridSize; ++z) {
		for (int x = 0; x <= gridSize; ++x) {
			VoxelVertex vertex;
			vertex.position = math::Vec3f((float)x, 0.0f, (float)z);
			vertex.colorIndex = color;
			vertex.ambientOcclusion = 3;
			vertex.normalIndex = 0;
			mesh.addVertex(vertex);
		}
	}
	// Create triangles referencing shared vertices
	for (int z = 0; z < gridSize; ++z) {
		for (int x = 0; x < gridSize; ++x) {
			const IndexType i0 = (IndexType)(z * (gridSize + 1) + x);
			const IndexType i1 = i0 + 1;
			const IndexType i2 = (IndexType)((z + 1) * (gridSize + 1) + x + 1);
			const IndexType i3 = (IndexType)((z + 1) * (gridSize + 1) + x);
			mesh.addTriangle(i0, i1, i2);
			mesh.addTriangle(i0, i2, i3);
		}
	}

	const size_t indexCountBefore = mesh.getNoOfIndices();
	ASSERT_GE(indexCountBefore, 9u);
	mesh.optimize();
	EXPECT_LT(mesh.getNoOfIndices(), indexCountBefore);
	simplifyRatio->setVal(previousRatio);
}

TEST_F(MeshTest, testOptimizeWithoutSimplificationKeepsIndexCount) {
	core::VarPtr simplifyRatio = core::getVar(cfg::VoxformatMeshSimplifyRatio);
	const float previousRatio = simplifyRatio->floatVal();
	simplifyRatio->setVal(0.0f);

	const Region region(0, 0, 0, 2, 2, 2);
	RawVolume volume(region);
	volume.setVoxel(1, 1, 1, createVoxel(VoxelType::Generic, 1));

	ChunkMesh chunkMesh;
	SurfaceExtractionContext ctx =
		buildCubicContext(&volume, region, chunkMesh, math::Vec3i(0), true, true, false, true);
	extractSurface(ctx);

	const Mesh &mesh = chunkMesh.mesh[0];
	EXPECT_EQ(mesh.getNoOfIndices(), 36u);
	EXPECT_EQ(mesh.getNoOfVertices(), 8u);
	simplifyRatio->setVal(previousRatio);
}

TEST_F(MeshTest, testAddQuadDiagonalsAndGrowth) {
	Mesh mesh(Mesh::Growth{0, 0});
	VoxelVertex vertices[4]{};
	for (int i = 0; i < 4; ++i) {
		vertices[i].colorIndex = (uint8_t)i;
	}
	const IndexType expected[] = {0, 1, 3, 3, 1, 2, 4, 5, 6, 6, 7, 4};
	for (IndexType i = 0; i < 300; ++i) {
		mesh.addQuad(vertices, false);
		mesh.addQuad(vertices, true);
		for (IndexType j = 0; j < 12; ++j) {
			EXPECT_EQ(8 * i + expected[j], mesh.getIndex(12 * i + j));
		}
		for (IndexType j = 0; j < 8; ++j) {
			EXPECT_EQ(j % 4, mesh.getVertex(8 * i + j).colorIndex);
		}
	}
	EXPECT_EQ(2400u, mesh.getNoOfVertices());
	EXPECT_EQ(3600u, mesh.getNoOfIndices());
}

TEST_F(MeshTest, testExtractReusesBuffers) {
	const Region region(0, 1);
	RawVolume volume(region);
	volume.setVoxel(0, 0, 0, createVoxel(VoxelType::Generic, 1));
	ChunkMesh chunk(Mesh::Growth{128, 128});
	SurfaceExtractionContext ctx = buildBinaryContext(&volume, region, chunk);
	ctx.reuseMeshBuffers = true;
	extractSurface(ctx);
	Mesh &mesh = chunk.mesh[0];
	ASSERT_FALSE(mesh.isEmpty());
	mesh.compressIndices();
	const size_t vertices = mesh.getVertexVector().capacity();
	const size_t indices = mesh.getIndexVector().capacity();

	volume.clear();
	extractSurface(ctx);
	EXPECT_TRUE(mesh.isEmpty());
	EXPECT_EQ(vertices, mesh.getVertexVector().capacity());
	EXPECT_EQ(indices, mesh.getIndexVector().capacity());
	EXPECT_EQ(nullptr, mesh.compressedIndices());
	EXPECT_EQ(0u, mesh.compressedIndexSize());

	SurfaceExtractionContext fresh = buildBinaryContext(&volume, region, chunk);
	extractSurface(fresh);
	EXPECT_EQ(0u, mesh.getVertexVector().capacity());
	EXPECT_EQ(0u, mesh.getIndexVector().capacity());
}

TEST_F(MeshTest, testClearReleasesCapacity) {
	ChunkMesh chunk(Mesh::Growth{1024, 2048});
	EXPECT_EQ(chunk.mesh[0].getVertexVector().capacity(), 0u);
	addColoredQuad(chunk.mesh[0], {0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}, 1);
	EXPECT_GE(chunk.mesh[0].getVertexVector().capacity(), 1024u);
	EXPECT_GE(chunk.mesh[0].getIndexVector().capacity(), 2048u);
	EXPECT_EQ(chunk.mesh[1].getIndexVector().capacity(), 0u);

	Mesh mesh(1024, 2048, true);
	EXPECT_GE(mesh.getIndexVector().capacity(), 2048u);
	EXPECT_GE(mesh.getVertexVector().capacity(), 1024u);
	addColoredQuad(mesh, {0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}, 1);
	EXPECT_FALSE(mesh.isEmpty());
	mesh.clear();
	EXPECT_TRUE(mesh.isEmpty());
	EXPECT_EQ(0u, mesh.getIndexVector().capacity());
	EXPECT_EQ(0u, mesh.getVertexVector().capacity());
	for (int i = 0; i < 1100; ++i) {
		addColoredQuad(mesh, {0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}, 1);
	}
	EXPECT_EQ(4400u, mesh.getNoOfVertices());
	EXPECT_EQ(6600u, mesh.getNoOfIndices());
	EXPECT_EQ(4399u, mesh.getIndex(6599));
}

TEST_F(MeshTest, testAnalyzeTopology) {
	// Empty mesh
	{
		Mesh emptyMesh;
		const MeshTopologyStats stats = emptyMesh.analyzeTopology();
		EXPECT_EQ(0, stats.triangles);
		EXPECT_FALSE(stats.isWatertight());
		EXPECT_FALSE(stats.isManifold());
		EXPECT_FALSE(emptyMesh.isWatertightAndManifold());
	}

	auto makeVert = [](const math::Vec3f &pos) {
		VoxelVertex v;
		v.position = pos;
		v.colorIndex = 1;
		v.ambientOcclusion = 3;
		v.normalIndex = 0;
		return v;
	};

	// Closed unit cube extracted from a single voxel (indexed, shared vertices)
	Mesh closedCube;
	{
		const Region region(0, 0, 0, 2, 2, 2);
		RawVolume volume(region);
		volume.setVoxel(1, 1, 1, createVoxel(VoxelType::Generic, 1));
		ChunkMesh chunkMesh;
		SurfaceExtractionContext ctx =
			buildCubicContext(&volume, region, chunkMesh, math::Vec3i(0), true, true, false, true);
		extractSurface(ctx);
		closedCube = chunkMesh.mesh[0];
	}
	{
		const MeshTopologyStats stats = closedCube.analyzeTopology(10000.0);
		EXPECT_EQ(12, stats.triangles);
		EXPECT_EQ(0, stats.degenerateTriangles);
		EXPECT_EQ(0, stats.coincidentTriangles);
		EXPECT_EQ(0, stats.openEdges);
		EXPECT_EQ(0, stats.nonManifoldEdges);
		EXPECT_TRUE(stats.isWatertightAndManifold());
		EXPECT_TRUE(closedCube.isWatertightAndManifold(0.0));
	}

	// Unindexed cube (duplicated per-triangle vertices): position-welded is watertight, raw-indexed is open
	{
		Mesh soupCube;
		const IndexArray &indices = closedCube.getIndexVector();
		const VertexArray &verts = closedCube.getVertexVector();
		for (size_t i = 0; i < indices.size(); i += 3) {
			const IndexType a = soupCube.addVertex(verts[indices[i + 0]]);
			const IndexType b = soupCube.addVertex(verts[indices[i + 1]]);
			const IndexType c = soupCube.addVertex(verts[indices[i + 2]]);
			soupCube.addTriangle(a, b, c);
		}
		EXPECT_TRUE(soupCube.isWatertightAndManifold(10000.0));
		const MeshTopologyStats rawStats = soupCube.analyzeTopology(0.0);
		EXPECT_GT(rawStats.openEdges, 0);
		EXPECT_FALSE(rawStats.isWatertight());
		EXPECT_FALSE(soupCube.isWatertightAndManifold(0.0));
	}

	// Open cube (missing one triangle)
	{
		Mesh openCube = closedCube;
		IndexArray &indices = openCube.getIndexVector();
		indices.shrink(indices.size() - 3u);
		const MeshTopologyStats stats = openCube.analyzeTopology();
		EXPECT_EQ(11, stats.triangles);
		EXPECT_GT(stats.openEdges, 0);
		EXPECT_FALSE(stats.isWatertight());
		EXPECT_FALSE(openCube.isWatertightAndManifold());
	}

	// Coincident triangle
	{
		Mesh coincidentMesh = closedCube;
		const IndexArray &indices = closedCube.getIndexVector();
		coincidentMesh.addTriangle(indices[0], indices[1], indices[2]);
		const MeshTopologyStats stats = coincidentMesh.analyzeTopology(0.0);
		EXPECT_EQ(13, stats.triangles);
		EXPECT_EQ(1, stats.coincidentTriangles);
		EXPECT_FALSE(stats.isManifold());
		EXPECT_FALSE(coincidentMesh.isWatertightAndManifold(0.0));
	}

	// Degenerate triangle (repeated vertex)
	{
		Mesh degMesh = closedCube;
		const IndexType i0 = degMesh.getIndex(0);
		const IndexType i1 = degMesh.getIndex(1);
		degMesh.addTriangle(i0, i0, i1);
		const MeshTopologyStats stats = degMesh.analyzeTopology();
		EXPECT_EQ(13, stats.triangles);
		EXPECT_EQ(1, stats.degenerateTriangles);
		EXPECT_FALSE(stats.isWatertight());
		EXPECT_FALSE(stats.isManifold());
	}

	// Non-manifold edge shared by two closed tetrahedra (4 incident triangles on edge 0-1, 0 open edges)
	{
		Mesh nonManifold;
		const IndexType v0 = nonManifold.addVertex(makeVert({0.0f, 0.0f, 0.0f}));
		const IndexType v1 = nonManifold.addVertex(makeVert({1.0f, 0.0f, 0.0f}));
		const IndexType v2 = nonManifold.addVertex(makeVert({0.0f, 1.0f, 0.0f}));
		const IndexType v3 = nonManifold.addVertex(makeVert({0.0f, 0.0f, 1.0f}));
		const IndexType v4 = nonManifold.addVertex(makeVert({0.0f, -1.0f, 0.0f}));
		const IndexType v5 = nonManifold.addVertex(makeVert({0.0f, 0.0f, -1.0f}));

		nonManifold.addTriangle(v0, v2, v1);
		nonManifold.addTriangle(v0, v1, v3);
		nonManifold.addTriangle(v0, v3, v2);
		nonManifold.addTriangle(v1, v2, v3);

		nonManifold.addTriangle(v0, v5, v1);
		nonManifold.addTriangle(v0, v1, v4);
		nonManifold.addTriangle(v0, v4, v5);
		nonManifold.addTriangle(v1, v5, v4);

		const MeshTopologyStats stats = nonManifold.analyzeTopology(0.0);
		EXPECT_EQ(8, stats.triangles);
		EXPECT_EQ(0, stats.degenerateTriangles);
		EXPECT_EQ(0, stats.coincidentTriangles);
		EXPECT_EQ(0, stats.openEdges);
		EXPECT_EQ(1, stats.nonManifoldEdges);
		EXPECT_TRUE(stats.isWatertight());
		EXPECT_FALSE(stats.isManifold());
		EXPECT_FALSE(nonManifold.isWatertightAndManifold(0.0));
	}
}

} // namespace voxel
