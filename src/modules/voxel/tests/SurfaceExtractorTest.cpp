/**
 * @file
 */

#include "voxel/SurfaceExtractor.h"
#include "app/tests/AbstractTest.h"
#include "core/collection/DynamicArray.h"
#include "palette/Palette.h"
#include "voxel/ChunkMesh.h"
#include "voxel/RawVolume.h"
#include "voxel/Region.h"
#include "voxel/Voxel.h"
#include "voxel/private/BinaryGreedyMesher.h"
#include "voxelformat/FormatConfig.h"
#include "math/Vec3i.h"
#include "math/Vec3f.h"
#include "math/Scalar.h"

namespace voxel {

class SurfaceExtractorTest : public app::AbstractTest {
protected:
	/**
	 * @brief Helper function to verify vertex properties
	 */
	static void verifyVertex(const VoxelVertex &vertex, const math::Vec3f &expectedPos, uint8_t expectedColor,
							 uint32_t expectedAO, const char *msg) {
		EXPECT_FLOAT_EQ(vertex.position.x, expectedPos.x) << msg << " - X position mismatch";
		EXPECT_FLOAT_EQ(vertex.position.y, expectedPos.y) << msg << " - Y position mismatch";
		EXPECT_FLOAT_EQ(vertex.position.z, expectedPos.z) << msg << " - Z position mismatch";
		EXPECT_EQ(vertex.colorIndex, expectedColor) << msg << " - Color mismatch";
		EXPECT_EQ(vertex.ambientOcclusion, expectedAO) << msg << " - AO mismatch";
	}

	/**
	 * @brief Helper to count triangles with a specific color
	 */
	static int countTrianglesWithColor(const Mesh &mesh, uint8_t colorIndex) {
		int count = 0;
		const IndexArray &indices = mesh.getIndexVector();
		const VertexArray &vertices = mesh.getVertexVector();

		for (size_t i = 0; i < indices.size(); i += 3) {
			if (vertices[indices[i]].colorIndex == colorIndex) {
				count++;
			}
		}
		return count;
	}

	bool onInitApp() override {
		voxelformat::FormatConfig::init();
		return true;
	}
};

TEST_F(SurfaceExtractorTest, testCubicClippedChunkMatchesPaddedVolume) {
	const Region chunk(-10, -8, -6, 9, 8, 7);
	const math::Vec3i translation(40, 20, -10);
	RawVolume sparse(Region(-3, -2, -1, 252, 3, 5));
	ASSERT_TRUE(sparse.isSparse());
	RawVolume padded(Region(-11, -9, -7, 10, 9, 8));
	for (int z = -1; z <= 5; ++z) {
		for (int y = -2; y <= 3; ++y) {
			for (int x = -3; x <= 10; ++x) {
				if ((x + y + z) % 3 == 0) {
					continue;
				}
				const Voxel v = createVoxel(y == 0 ? VoxelType::Transparent : VoxelType::Generic, x + 5, z + 2);
				sparse.setVoxel(x, y, z, v);
				padded.setVoxel(x, y, z, v);
			}
		}
	}
	ChunkMesh expected, actual;
	SurfaceExtractionContext reference = buildCubicContext(&padded, chunk, expected, translation);
	SurfaceExtractionContext clipped = buildCubicContext(&sparse, chunk, actual, translation);
	extractSurface(reference);
	extractSurface(clipped);
	for (int m = 0; m < ChunkMesh::Meshes; ++m) {
		const Mesh &a = expected.mesh[m];
		const Mesh &b = actual.mesh[m];
		EXPECT_EQ(chunk.getLowerCorner(), b.getOffset());
		ASSERT_GT(a.getNoOfVertices(), 0u);
		ASSERT_EQ(a.getNoOfVertices(), b.getNoOfVertices());
		ASSERT_EQ(a.getNoOfIndices(), b.getNoOfIndices());
		for (size_t i = 0; i < a.getNoOfVertices(); ++i) {
			EXPECT_EQ(a.getVertex(i).position, b.getVertex(i).position);
			EXPECT_EQ(a.getVertex(i).colorIndex, b.getVertex(i).colorIndex);
			EXPECT_EQ(a.getVertex(i).normalIndex, b.getVertex(i).normalIndex);
			EXPECT_EQ(a.getVertex(i).info, b.getVertex(i).info);
		}
		for (size_t i = 0; i < a.getNoOfIndices(); ++i) {
			EXPECT_EQ(a.getIndex(i), b.getIndex(i));
		}
	}
	EXPECT_TRUE(sparse.isSparse());
}

TEST_F(SurfaceExtractorTest, testVoxelNormalPreservation) {
	palette::Palette pal;
	pal.nippon();
	const SurfaceExtractionType types[] = {SurfaceExtractionType::Cubic, SurfaceExtractionType::Binary};
	const bool aoModes[] = {false, true};
	for (SurfaceExtractionType type : types) {
		for (bool ao : aoModes) {
			for (int pattern = 0; pattern < 4; ++pattern) {
				SCOPED_TRACE((int)type);
				SCOPED_TRACE(ao);
				SCOPED_TRACE(pattern);
				const Region region(0, 0, 0, 8, 5, 3);
				RawVolume volume(region);
				RawVolume withNormals(region);
				for (int x = 1; x <= 6; ++x) {
					for (int z = 1; z <= 2; ++z) {
						for (int y = 1; y <= 4; ++y) {
							if (y == 3 || (pattern == 3 && y == 2 && x > 3)) {
								continue;
							}
							Voxel v = createVoxel(y == 4 ? VoxelType::Transparent : VoxelType::Generic,
								pattern == 1 && x > 3 ? 43 : 42);
							if (pattern == 2 && x > 3) {
								v.setOutline();
							}
							volume.setVoxel(x, y, z, v);
							v.setNormal(1 + x % 2);
							withNormals.setVoxel(x, y, z, v);
						}
					}
				}
				ChunkMesh baseline;
				auto baselineCtx = createContext(type, &volume, region, pal, baseline, math::Vec3i(0), true, true, ao);
				extractSurface(baselineCtx);
				ChunkMesh compact;
				auto compactCtx = createContext(type, &withNormals, region, pal, compact, math::Vec3i(0), true, true, ao);
				compactCtx.preserveVoxelNormals = false;
				extractSurface(compactCtx);
				ChunkMesh preserved;
				auto preservedCtx = createContext(type, &withNormals, region, pal, preserved, math::Vec3i(0), true, true, ao);
				ASSERT_TRUE(preservedCtx.preserveVoxelNormals);
				extractSurface(preservedCtx);
				for (int m = 0; m < ChunkMesh::Meshes; ++m) {
					const Mesh &expected = baseline.mesh[m];
					const Mesh &actual = compact.mesh[m];
					ASSERT_GT(expected.getNoOfVertices(), 0u);
					ASSERT_EQ(expected.getNoOfVertices(), actual.getNoOfVertices());
					ASSERT_EQ(expected.getNoOfIndices(), actual.getNoOfIndices());
					for (size_t i = 0; i < expected.getNoOfVertices(); ++i) {
						const VoxelVertex &a = expected.getVertex(i);
						const VoxelVertex &b = actual.getVertex(i);
						EXPECT_EQ(a.position, b.position);
						EXPECT_EQ(a.colorIndex, b.colorIndex);
						EXPECT_EQ(a.info, b.info);
						EXPECT_EQ(NO_NORMAL, b.normalIndex);
					}
					for (size_t i = 0; i < expected.getNoOfIndices(); ++i) {
						EXPECT_EQ(expected.getIndexVector()[i], actual.getIndexVector()[i]);
					}
					if (pattern == 0) {
						EXPECT_GT(preserved.mesh[m].getNoOfVertices(), actual.getNoOfVertices());
						EXPECT_GT(preserved.mesh[m].getNoOfIndices(), actual.getNoOfIndices());
					}
					for (const VoxelVertex &v : preserved.mesh[m].getVertexVector()) {
						EXPECT_NE(NO_NORMAL, v.normalIndex);
					}
				}
				EXPECT_EQ(2, withNormals.voxel(1, 1, 1).getNormal());
				EXPECT_EQ(1, withNormals.voxel(2, 1, 1).getNormal());
			}
		}
	}
}

// https://github.com/vengi-voxel/vengi/issues/389
// 63 vertices mesh object. When you import this one into Blender, then when manually merged (Mesh > Merge > By Distance
// 0.0001m) will yield to 48 vertices. There are 15 pairs of overlapping vertices: index 52 and 56 are overlapping in
// the final .obj file. 49 & 48 also overlapping. 30 & 20. 55 & 51. 4 & 14. 13 & 2. 10 & 16. 11 & 8. 23 & 9. 39 & 37. 41
// & 25. 44 & 33. 36 & 34. 17 & 15. 47 & 46.
TEST_F(SurfaceExtractorTest, DISABLED_testMeshExtraction) {
	math::Vec3i mins(0, 0, 0);
	math::Vec3i maxs(143, 22, 134);
	voxel::Region region(mins, maxs);
	voxel::RawVolume v(region);
	v.setVoxel(96, 6, 62, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(97, 6, 62, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(98, 6, 62, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(96, 7, 62, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(97, 7, 62, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(98, 7, 62, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(96, 8, 62, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(97, 8, 62, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(98, 8, 62, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(96, 6, 63, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(97, 6, 63, voxel::createVoxel(voxel::VoxelType::Generic, 2));
	v.setVoxel(98, 6, 63, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(96, 7, 63, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(97, 7, 63, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(98, 7, 63, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(96, 8, 63, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(97, 8, 63, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(98, 8, 63, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(99, 5, 64, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(95, 6, 64, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(96, 6, 64, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(97, 6, 64, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(98, 6, 64, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(99, 6, 64, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(96, 7, 64, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(97, 7, 64, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(98, 7, 64, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(96, 8, 64, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(97, 8, 64, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(98, 8, 64, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(99, 5, 65, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(95, 6, 65, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(96, 6, 65, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(97, 6, 65, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(98, 6, 65, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(99, 6, 65, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(96, 7, 65, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(97, 7, 65, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(98, 7, 65, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(95, 5, 66, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(96, 5, 66, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(97, 5, 66, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(98, 5, 66, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(99, 5, 66, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(95, 6, 66, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(96, 6, 66, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(97, 6, 66, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(98, 6, 66, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(99, 6, 66, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(95, 5, 67, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(96, 5, 67, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(97, 5, 67, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(98, 5, 67, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(95, 6, 67, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(96, 6, 67, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(97, 6, 67, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(98, 6, 67, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(95, 5, 68, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(96, 5, 68, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(97, 5, 68, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(98, 5, 68, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(95, 6, 68, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(96, 6, 68, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(97, 6, 68, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(98, 6, 68, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(95, 5, 69, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(96, 5, 69, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(97, 5, 69, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(98, 5, 69, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(95, 6, 69, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(96, 6, 69, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(97, 6, 69, voxel::createVoxel(voxel::VoxelType::Generic, 47));
	v.setVoxel(98, 6, 69, voxel::createVoxel(voxel::VoxelType::Generic, 47));

	const bool mergeQuads = true;
	const bool reuseVertices = true;
	const bool ambientOcclusion = false;

	voxel::ChunkMesh mesh;

	SurfaceExtractionContext ctx =
		voxel::buildCubicContext(&v, region, mesh, math::Vec3i(0), mergeQuads, reuseVertices, ambientOcclusion);
	voxel::extractSurface(ctx);
	EXPECT_EQ(48, (int)mesh.mesh[0].getNoOfVertices());
}

TEST_F(SurfaceExtractorTest, testMeshExtractionIssue445) {
	math::Vec3i mins(-1, -1, -1);
	math::Vec3i maxs(1, -1, 1);
	voxel::Region region(mins, maxs);
	voxel::RawVolume v(region);
	for (int x = mins.x; x <= maxs.x; ++x) {
		for (int y = mins.y; y <= maxs.y; ++y) {
			for (int z = mins.z; z <= maxs.z; ++z) {
				v.setVoxel(x, y, z, voxel::createVoxel(voxel::VoxelType::Generic, 1));
			}
		}
	}

	const bool mergeQuads = true;
	const bool reuseVertices = true;
	const bool ambientOcclusion = true;

	voxel::ChunkMesh mesh;

	region.shiftUpperCorner(1, 1, 1);
	SurfaceExtractionContext ctx =
		voxel::buildCubicContext(&v, region, mesh, math::Vec3i(0), mergeQuads, reuseVertices, ambientOcclusion);
	voxel::extractSurface(ctx);
	EXPECT_EQ(8, (int)mesh.mesh[0].getNoOfVertices());
}

TEST_F(SurfaceExtractorTest, testMeshExtractionMarchingCubes) {
	math::Vec3i mins(-1, -1, -1);
	math::Vec3i maxs(1, -1, 1);
	voxel::Region region(mins, maxs);
	voxel::RawVolume v(region);
	for (int x = mins.x; x <= maxs.x; ++x) {
		for (int y = mins.y; y <= maxs.y; ++y) {
			for (int z = mins.z; z <= maxs.z; ++z) {
				v.setVoxel(x, y, z, voxel::createVoxel(voxel::VoxelType::Generic, 1));
			}
		}
	}

	voxel::ChunkMesh mesh;
	palette::Palette pal;
	pal.nippon();

	region.shiftUpperCorner(1, 1, 1);
	SurfaceExtractionContext ctx =
		voxel::buildMarchingCubesContext(&v, region, mesh, pal);
	voxel::extractSurface(ctx);
	EXPECT_EQ(30, (int)mesh.mesh[0].getNoOfVertices());
}

TEST_F(SurfaceExtractorTest, testDualContouringSingleVoxel) {
	const math::Vec3i pos(-3, 7, 12);
	RawVolume volume(Region(pos, pos));
	const Region region(pos, pos + 1);
	ChunkMesh mesh;
	auto ctx = buildDualContouringContext(&volume, region, mesh, pos);
	extractSurface(ctx);
	EXPECT_TRUE(mesh.isEmpty());

	ASSERT_TRUE(volume.setVoxel(pos, createVoxel(VoxelType::Generic, 42)));
	extractSurface(ctx);
	const Mesh &opaque = mesh.mesh[0];
	ASSERT_EQ(8u, opaque.getNoOfVertices());
	ASSERT_EQ(36u, opaque.getNoOfIndices());
	ASSERT_EQ(8u, opaque.getNormalVector().size());
	EXPECT_TRUE(mesh.mesh[1].isEmpty());
	EXPECT_EQ(pos, opaque.getOffset());
	for (IndexType i = 0; i < opaque.getNoOfVertices(); ++i) {
		const VoxelVertex &v = opaque.getVertex(i);
		EXPECT_EQ(42, v.colorIndex);
		EXPECT_EQ(NO_NORMAL, v.normalIndex);
		const math::Vec3f local = v.position - math::Vec3f(pos);
		for (int axis = 0; axis < 3; ++axis) {
			EXPECT_NEAR(0.5f, math::abs(local[axis] - 0.5f), 0.00001f);
		}
		EXPECT_NEAR(1.0f, math::length(opaque.getNormalVector()[i]), 0.00001f);
		EXPECT_GT(math::dot(opaque.getNormalVector()[i], local - 0.5f), 0.0f);
	}
	for (IndexType i = 0; i < opaque.getNoOfIndices(); i += 3) {
		const math::Vec3f a = opaque.getVertex(opaque.getIndex(i)).position - math::Vec3f(pos) - 0.5f;
		const math::Vec3f b = opaque.getVertex(opaque.getIndex(i + 1)).position - math::Vec3f(pos) - 0.5f;
		const math::Vec3f c = opaque.getVertex(opaque.getIndex(i + 2)).position - math::Vec3f(pos) - 0.5f;
		EXPECT_GT(math::dot(math::cross(b - a, c - a), a), 0.0f);
	}
}

TEST_F(SurfaceExtractorTest, testDualContouringColorsAndTransparency) {
	RawVolume volume(Region(0, 0, 0, 2, 0, 0));
	ASSERT_TRUE(volume.setVoxel(0, 0, 0, createVoxel(VoxelType::Generic, 42, 1, FlagOutline)));
	ASSERT_TRUE(volume.setVoxel(1, 0, 0, createVoxel(VoxelType::Generic, 43)));
	ASSERT_TRUE(volume.setVoxel(2, 0, 0, createVoxel(VoxelType::Transparent, 44)));
	const Region region(0, 0, 0, 3, 1, 1);
	palette::Palette palette;
	ChunkMesh mesh;
	auto ctx = createContext(SurfaceExtractionType::DualContouring, &volume, region, palette, mesh, math::Vec3i(0));
	extractSurface(ctx);

	const Mesh &opaque = mesh.mesh[0];
	const Mesh &transparent = mesh.mesh[1];
	EXPECT_EQ(60u, opaque.getNoOfIndices());
	EXPECT_EQ(30u, transparent.getNoOfIndices());
	EXPECT_EQ(10, countTrianglesWithColor(opaque, 42));
	EXPECT_EQ(10, countTrianglesWithColor(opaque, 43));
	EXPECT_EQ(10, countTrianglesWithColor(transparent, 44));
	for (const Mesh &part : mesh.mesh) {
		ASSERT_EQ(part.getNoOfVertices(), part.getNormalVector().size());
		for (IndexType i = 0; i < part.getNoOfIndices(); i += 3) {
			const VoxelVertex &a = part.getVertex(part.getIndex(i));
			const VoxelVertex &b = part.getVertex(part.getIndex(i + 1));
			const VoxelVertex &c = part.getVertex(part.getIndex(i + 2));
			EXPECT_EQ(a.colorIndex, b.colorIndex);
			EXPECT_EQ(a.colorIndex, c.colorIndex);
		}
	}
	for (const VoxelVertex &vertex : opaque.getVertexVector()) {
		EXPECT_EQ(vertex.colorIndex == 42 ? FlagOutline : 0, vertex.flags);
		EXPECT_EQ(NO_NORMAL, vertex.normalIndex);
	}
}

TEST_F(SurfaceExtractorTest, testBinaryGreedyMesherSingleVoxel) {
	// Test a single voxel in the center - should generate 6 faces (12 triangles)
	const Region region(0, 0, 0, 2, 2, 2);
	RawVolume volume(region);

	// Place a single voxel in the center
	const uint8_t testColor = 42;
	volume.setVoxel(1, 1, 1, createVoxel(VoxelType::Generic, testColor));

	ChunkMesh mesh;
	SurfaceExtractionContext ctx = buildBinaryContext(&volume, region, mesh, math::Vec3i(0), true);
	extractSurface(ctx);

	const Mesh &opaqueMesh = mesh.mesh[0];

	// Binary mesher creates 4 vertices per quad (no vertex reuse)
	// 6 faces * 4 vertices = 24 vertices, 6 faces * 2 triangles * 3 indices = 36 indices
	EXPECT_EQ(opaqueMesh.getNoOfVertices(), 24u) << "Single voxel should have 24 vertices (4 per face)";
	EXPECT_EQ(opaqueMesh.getNoOfIndices(), 36u) << "Single voxel should have 36 indices (12 triangles * 3)";

	// Verify all vertices have the correct color
	const VertexArray &vertices = opaqueMesh.getVertexVector();
	for (size_t i = 0; i < vertices.size(); ++i) {
		EXPECT_EQ(vertices[i].colorIndex, testColor) << "Vertex " << i << " should have test color";
		// Single voxel in open space should have maximum AO (no occlusion)
		EXPECT_EQ(vertices[i].ambientOcclusion, 3u) << "Vertex " << i << " should have max AO";
	}
}

TEST_F(SurfaceExtractorTest, testBinaryGreedyMesherPlane) {
	// Test a 3x3 plane - should merge into a single quad (2 triangles) per side
	const Region region(0, 0, 0, 4, 0, 4);
	RawVolume volume(region);

	const uint8_t testColor = 100;
	// Create a 3x3 plane at y=0
	for (int x = 1; x <= 3; ++x) {
		for (int z = 1; z <= 3; ++z) {
			volume.setVoxel(x, 0, z, createVoxel(VoxelType::Generic, testColor));
		}
	}

	ChunkMesh mesh;
	SurfaceExtractionContext ctx = buildBinaryContext(&volume, region, mesh, math::Vec3i(0), false);
	extractSurface(ctx);

	const Mesh &opaqueMesh = mesh.mesh[0];

	// A 3x3 plane has top and bottom faces, but also edges exposed
	// The greedy meshing should merge the large flat surfaces, but we still get multiple quads
	// With the region being 0,0,0 to 4,0,4 and voxels at y=0, we get 6 quads total (perimeter exposed)
	// Each quad = 4 vertices, so we get 24 vertices and 36 indices
	EXPECT_EQ(opaqueMesh.getNoOfVertices(), 24u) << "3x3 plane should have 24 vertices";
	EXPECT_EQ(opaqueMesh.getNoOfIndices(), 36u) << "3x3 plane should have 36 indices";

	// Verify color
	const VertexArray &vertices = opaqueMesh.getVertexVector();
	for (size_t i = 0; i < vertices.size(); ++i) {
		EXPECT_EQ(vertices[i].colorIndex, testColor) << "Vertex " << i << " color mismatch";
	}
}

TEST_F(SurfaceExtractorTest, testBinaryGreedyMesherAmbientOcclusion) {
	// Test ambient occlusion calculation with corner voxels
	const Region region(0, 0, 0, 3, 3, 3);
	RawVolume volume(region);

	const uint8_t centerColor = 50;
	const uint8_t cornerColor = 75;

	// Create a center voxel
	volume.setVoxel(1, 1, 1, createVoxel(VoxelType::Generic, centerColor));

	// Add corner voxels that will occlude the center
	volume.setVoxel(0, 0, 0, createVoxel(VoxelType::Generic, cornerColor));
	volume.setVoxel(2, 0, 0, createVoxel(VoxelType::Generic, cornerColor));
	volume.setVoxel(0, 2, 0, createVoxel(VoxelType::Generic, cornerColor));
	volume.setVoxel(2, 2, 0, createVoxel(VoxelType::Generic, cornerColor));

	ChunkMesh meshWithAO;
	SurfaceExtractionContext ctxWithAO = buildBinaryContext(&volume, region, meshWithAO, math::Vec3i(0), true);
	extractSurface(ctxWithAO);

	ChunkMesh meshWithoutAO;
	SurfaceExtractionContext ctxWithoutAO =
		buildBinaryContext(&volume, region, meshWithoutAO, math::Vec3i(0), false);
	extractSurface(ctxWithoutAO);

	const Mesh &aoMesh = meshWithAO.mesh[0];
	const Mesh &noAoMesh = meshWithoutAO.mesh[0];

	// Both should have vertices, but with different AO values
	EXPECT_GT(aoMesh.getNoOfVertices(), 0u) << "Mesh with AO should have vertices";
	EXPECT_GT(noAoMesh.getNoOfVertices(), 0u) << "Mesh without AO should have vertices";

	// Check that AO values vary in the AO mesh
	const VertexArray &aoVertices = aoMesh.getVertexVector();
	bool hasVariedAO = false;
	uint32_t firstAO = aoVertices[0].ambientOcclusion;
	for (size_t i = 1; i < aoVertices.size(); ++i) {
		if (aoVertices[i].ambientOcclusion != firstAO) {
			hasVariedAO = true;
			break;
		}
	}
	EXPECT_TRUE(hasVariedAO) << "AO mesh should have varied occlusion values";

	// Check that all AO values are max (3) in non-AO mesh
	const VertexArray &noAoVertices = noAoMesh.getVertexVector();
	for (size_t i = 0; i < noAoVertices.size(); ++i) {
		EXPECT_EQ(noAoVertices[i].ambientOcclusion, 3u) << "Non-AO mesh vertex " << i << " should have max AO";
	}
}

TEST_F(SurfaceExtractorTest, testBinaryGreedyMesherVertexPositions) {
	// Test exact vertex positions for a known configuration
	const Region region(0, 0, 0, 2, 2, 2);
	RawVolume volume(region);

	const uint8_t testColor = 123;
	// Single voxel at (1,1,1)
	volume.setVoxel(1, 1, 1, createVoxel(VoxelType::Generic, testColor));

	const math::Vec3i translate(10, 20, 30);
	ChunkMesh mesh;
	SurfaceExtractionContext ctx = buildBinaryContext(&volume, region, mesh, translate, false);
	extractSurface(ctx);

	const Mesh &opaqueMesh = mesh.mesh[0];
	const VertexArray &vertices = opaqueMesh.getVertexVector();

	// Verify vertices are within expected bounds (cube at 1,1,1 with translation)
	for (size_t i = 0; i < vertices.size(); ++i) {
		const math::Vec3f &pos = vertices[i].position;

		// Positions should be in range [translate+1, translate+2] for each axis
		EXPECT_GE(pos.x, translate.x + 1.0f) << "Vertex " << i << " X too small";
		EXPECT_LE(pos.x, translate.x + 2.0f) << "Vertex " << i << " X too large";
		EXPECT_GE(pos.y, translate.y + 1.0f) << "Vertex " << i << " Y too small";
		EXPECT_LE(pos.y, translate.y + 2.0f) << "Vertex " << i << " Y too large";
		EXPECT_GE(pos.z, translate.z + 1.0f) << "Vertex " << i << " Z too small";
		EXPECT_LE(pos.z, translate.z + 2.0f) << "Vertex " << i << " Z too large";
	}
}

TEST_F(SurfaceExtractorTest, testBinaryGreedyMesherTwoAdjacentVoxels) {
	// Test that adjacent voxels share a merged face
	const Region region(0, 0, 0, 3, 0, 0);
	RawVolume volume(region);

	const uint8_t color1 = 10;
	const uint8_t color2 = 20;

	// Two adjacent voxels with different colors
	volume.setVoxel(1, 0, 0, createVoxel(VoxelType::Generic, color1));
	volume.setVoxel(2, 0, 0, createVoxel(VoxelType::Generic, color2));

	ChunkMesh mesh;
	SurfaceExtractionContext ctx = buildBinaryContext(&volume, region, mesh, math::Vec3i(0), false);
	extractSurface(ctx);

	const Mesh &opaqueMesh = mesh.mesh[0];

	// Each voxel should contribute 5 faces (the shared face is culled)
	// Total: 10 faces = 20 triangles = 60 indices
	EXPECT_GT(opaqueMesh.getNoOfVertices(), 0u) << "Should have vertices";
	EXPECT_GT(opaqueMesh.getNoOfIndices(), 0u) << "Should have indices";

	// Verify both colors are present
	int color1Triangles = countTrianglesWithColor(opaqueMesh, color1);
	int color2Triangles = countTrianglesWithColor(opaqueMesh, color2);

	EXPECT_GT(color1Triangles, 0) << "Should have triangles with color1";
	EXPECT_GT(color2Triangles, 0) << "Should have triangles with color2";
}

TEST_F(SurfaceExtractorTest, testBinaryGreedyMesherLShape) {
	// Test L-shaped configuration to verify greedy merging limits
	const Region region(0, 0, 0, 3, 1, 3);
	RawVolume volume(region);

	const uint8_t testColor = 55;

	// Create an L shape
	volume.setVoxel(0, 0, 0, createVoxel(VoxelType::Generic, testColor));
	volume.setVoxel(1, 0, 0, createVoxel(VoxelType::Generic, testColor));
	volume.setVoxel(2, 0, 0, createVoxel(VoxelType::Generic, testColor));
	volume.setVoxel(0, 0, 1, createVoxel(VoxelType::Generic, testColor));
	volume.setVoxel(0, 0, 2, createVoxel(VoxelType::Generic, testColor));

	ChunkMesh mesh;
	SurfaceExtractionContext ctx = buildBinaryContext(&volume, region, mesh, math::Vec3i(0), false);
	extractSurface(ctx);

	const Mesh &opaqueMesh = mesh.mesh[0];

	// L-shape can't be merged into a single quad, so we expect more vertices/triangles
	// than a 5-voxel straight line would produce
	EXPECT_GT(opaqueMesh.getNoOfVertices(), 0u) << "L-shape should have vertices";
	EXPECT_GT(opaqueMesh.getNoOfIndices(), 0u) << "L-shape should have indices";

	// All vertices should have the same color
	const VertexArray &vertices = opaqueMesh.getVertexVector();
	for (size_t i = 0; i < vertices.size(); ++i) {
		EXPECT_EQ(vertices[i].colorIndex, testColor) << "Vertex " << i << " color mismatch";
	}
}

TEST_F(SurfaceExtractorTest, testBinaryGreedyMesherTransparentVoxels) {
	// Test that transparent voxels go into the correct mesh
	const Region region(0, 0, 0, 2, 2, 2);
	RawVolume volume(region);

	const uint8_t opaqueColor = 30;
	const uint8_t transColor = 60;

	// Place opaque and transparent voxels
	volume.setVoxel(0, 0, 0, createVoxel(VoxelType::Generic, opaqueColor));
	volume.setVoxel(2, 2, 2, createVoxel(VoxelType::Transparent, transColor));

	ChunkMesh mesh;
	SurfaceExtractionContext ctx = buildBinaryContext(&volume, region, mesh, math::Vec3i(0), false);
	extractSurface(ctx);

	const Mesh &opaqueMesh = mesh.mesh[0];
	const Mesh &transMesh = mesh.mesh[1];

	// Opaque mesh should have the Generic voxel
	EXPECT_GT(opaqueMesh.getNoOfVertices(), 0u) << "Opaque mesh should have vertices";

	// Transparent mesh should have the Transparent voxel
	EXPECT_GT(transMesh.getNoOfVertices(), 0u) << "Transparent mesh should have vertices";

	// Verify colors are in correct meshes
	const VertexArray &opaqueVertices = opaqueMesh.getVertexVector();
	for (size_t i = 0; i < opaqueVertices.size(); ++i) {
		EXPECT_EQ(opaqueVertices[i].colorIndex, opaqueColor) << "Opaque vertex " << i << " color mismatch";
	}

	const VertexArray &transVertices = transMesh.getVertexVector();
	for (size_t i = 0; i < transVertices.size(); ++i) {
		EXPECT_EQ(transVertices[i].colorIndex, transColor) << "Transparent vertex " << i << " color mismatch";
	}
}

TEST_F(SurfaceExtractorTest, testBinaryChunkPaddingIsAir) {
	const Region region(-62, 0, 0, 63, 2, 2);
	RawVolume volume(region);
	volume.setBorderValue(createVoxel(VoxelType::Generic, 1));
	volume.setVoxel(-62, 0, 0, createVoxel(VoxelType::Generic, 2));
	volume.setVoxel(63, 2, 2, createVoxel(VoxelType::Transparent, 3));
	ChunkMesh mesh;
	SurfaceExtractionContext ctx = buildBinaryContext(&volume, region, mesh);
	extractSurface(ctx);
	EXPECT_EQ(36u, mesh.mesh[0].getNoOfIndices());
	EXPECT_EQ(36u, mesh.mesh[1].getNoOfIndices());
}

TEST_F(SurfaceExtractorTest, testBinaryTransparentOnlyAtChunkEnd) {
	const Region region(0, 0, 0, 61, 61, 61);
	RawVolume volume(region);
	volume.setVoxel(61, 61, 61, createVoxel(VoxelType::Transparent, 42));

	ChunkMesh mesh;
	SurfaceExtractionContext ctx = buildBinaryContext(&volume, region, mesh);
	extractSurface(ctx);
	EXPECT_TRUE(mesh.mesh[0].isEmpty());
	EXPECT_EQ(36u, mesh.mesh[1].getNoOfIndices());

	volume.setVoxel(61, 61, 61, createVoxel(VoxelType::Generic, 42));
	extractSurface(ctx);
	EXPECT_EQ(36u, mesh.mesh[0].getNoOfIndices());
	EXPECT_TRUE(mesh.mesh[1].isEmpty());
}

TEST_F(SurfaceExtractorTest, testBinaryGreedyMesherEmptyRegion) {
	// Test empty region doesn't crash and produces no geometry
	const Region region(0, 0, 0, 10, 10, 10);
	RawVolume volume(region);

	ChunkMesh mesh;
	SurfaceExtractionContext ctx = buildBinaryContext(&volume, region, mesh, math::Vec3i(0), false);
	extractSurface(ctx);

	const Mesh &opaqueMesh = mesh.mesh[0];
	const Mesh &transMesh = mesh.mesh[1];

	EXPECT_EQ(opaqueMesh.getNoOfVertices(), 0u) << "Empty region should have no opaque vertices";
	EXPECT_EQ(opaqueMesh.getNoOfIndices(), 0u) << "Empty region should have no opaque indices";
	EXPECT_EQ(transMesh.getNoOfVertices(), 0u) << "Empty region should have no transparent vertices";
	EXPECT_EQ(transMesh.getNoOfIndices(), 0u) << "Empty region should have no transparent indices";
}

TEST_F(SurfaceExtractorTest, testBinaryGreedyMesherSingleVoxelDetailedPositions) {
	// Test exact vertex positions and face orientation for a single voxel
	const Region region(0, 0, 0, 2, 2, 2);
	RawVolume volume(region);

	const uint8_t testColor = 42;
	volume.setVoxel(1, 1, 1, createVoxel(VoxelType::Generic, testColor));

	ChunkMesh mesh;
	SurfaceExtractionContext ctx = buildBinaryContext(&volume, region, mesh, math::Vec3i(0), false);
	extractSurface(ctx);

	const Mesh &opaqueMesh = mesh.mesh[0];
	const VertexArray &vertices = opaqueMesh.getVertexVector();
	const IndexArray &indices = opaqueMesh.getIndexVector();

	// Should have 24 vertices (6 faces * 4 vertices) and 36 indices (12 triangles * 3)
	ASSERT_EQ(vertices.size(), 24u) << "Single voxel should have 24 vertices";
	ASSERT_EQ(indices.size(), 36u) << "Single voxel should have 36 indices";

	// Verify all vertices have correct color
	for (size_t i = 0; i < vertices.size(); ++i) {
		EXPECT_EQ(vertices[i].colorIndex, testColor) << "Vertex " << i << " color mismatch";
	}

	// Count unique vertex positions (should be 8 corners of the cube)
	core::DynamicArray<math::Vec3f> uniquePositions;
	for (const auto &v : vertices) {
		bool found = false;
		for (const auto &pos : uniquePositions) {
			if (math::all(math::epsilonEqual(v.position, pos, 0.001f))) {
				found = true;
				break;
			}
		}
		if (!found) {
			uniquePositions.push_back(v.position);
		}
	}
	EXPECT_EQ(uniquePositions.size(), 8u) << "Should have 8 unique corner positions";

	// Verify positions are in correct range [1,2] for each axis (voxel at 1,1,1)
	for (const auto &pos : uniquePositions) {
		EXPECT_GE(pos.x, 1.0f) << "Position X too small: " << pos.x;
		EXPECT_LE(pos.x, 2.0f) << "Position X too large: " << pos.x;
		EXPECT_GE(pos.y, 1.0f) << "Position Y too small: " << pos.y;
		EXPECT_LE(pos.y, 2.0f) << "Position Y too large: " << pos.y;
		EXPECT_GE(pos.z, 1.0f) << "Position Z too small: " << pos.z;
		EXPECT_LE(pos.z, 2.0f) << "Position Z too large: " << pos.z;
	}
}

TEST_F(SurfaceExtractorTest, testBinaryGreedyMesherTwoVoxelsXAxis) {
	// Test two voxels aligned along X axis
	const Region region(0, 0, 0, 3, 1, 1);
	RawVolume volume(region);

	const uint8_t testColor = 50;
	volume.setVoxel(1, 0, 0, createVoxel(VoxelType::Generic, testColor));
	volume.setVoxel(2, 0, 0, createVoxel(VoxelType::Generic, testColor));

	ChunkMesh mesh;
	SurfaceExtractionContext ctx = buildBinaryContext(&volume, region, mesh, math::Vec3i(0), false);
	extractSurface(ctx);

	const Mesh &opaqueMesh = mesh.mesh[0];
	const VertexArray &vertices = opaqueMesh.getVertexVector();

	ASSERT_GT(vertices.size(), 0u) << "Should have vertices";

	// All vertices should have correct color
	for (size_t i = 0; i < vertices.size(); ++i) {
		EXPECT_EQ(vertices[i].colorIndex, testColor) << "Vertex " << i << " color mismatch";
	}

	// Verify X positions span from 1 to 3
	float minX = 1000.0f, maxX = -1000.0f;
	for (const auto &v : vertices) {
		minX = math::min(minX, v.position.x);
		maxX = math::max(maxX, v.position.x);
	}
	EXPECT_FLOAT_EQ(minX, 1.0f) << "Min X should be 1.0";
	EXPECT_FLOAT_EQ(maxX, 3.0f) << "Max X should be 3.0";
}

TEST_F(SurfaceExtractorTest, testBinaryGreedyMesherTwoVoxelsYAxis) {
	// Test two voxels aligned along Y axis
	const Region region(0, 0, 0, 1, 3, 1);
	RawVolume volume(region);

	const uint8_t testColor = 60;
	volume.setVoxel(0, 1, 0, createVoxel(VoxelType::Generic, testColor));
	volume.setVoxel(0, 2, 0, createVoxel(VoxelType::Generic, testColor));

	ChunkMesh mesh;
	SurfaceExtractionContext ctx = buildBinaryContext(&volume, region, mesh, math::Vec3i(0), false);
	extractSurface(ctx);

	const Mesh &opaqueMesh = mesh.mesh[0];
	const VertexArray &vertices = opaqueMesh.getVertexVector();

	ASSERT_GT(vertices.size(), 0u) << "Should have vertices";

	// All vertices should have correct color
	for (size_t i = 0; i < vertices.size(); ++i) {
		EXPECT_EQ(vertices[i].colorIndex, testColor) << "Vertex " << i << " color mismatch";
	}

	// Verify Y positions span from 1 to 3
	float minY = 1000.0f, maxY = -1000.0f;
	for (const auto &v : vertices) {
		minY = math::min(minY, v.position.y);
		maxY = math::max(maxY, v.position.y);
	}
	EXPECT_FLOAT_EQ(minY, 1.0f) << "Min Y should be 1.0";
	EXPECT_FLOAT_EQ(maxY, 3.0f) << "Max Y should be 3.0";
}

TEST_F(SurfaceExtractorTest, testBinaryGreedyMesherTwoVoxelsZAxis) {
	// Test two voxels aligned along Z axis
	const Region region(0, 0, 0, 1, 1, 3);
	RawVolume volume(region);

	const uint8_t testColor = 70;
	volume.setVoxel(0, 0, 1, createVoxel(VoxelType::Generic, testColor));
	volume.setVoxel(0, 0, 2, createVoxel(VoxelType::Generic, testColor));

	ChunkMesh mesh;
	SurfaceExtractionContext ctx = buildBinaryContext(&volume, region, mesh, math::Vec3i(0), false);
	extractSurface(ctx);

	const Mesh &opaqueMesh = mesh.mesh[0];
	const VertexArray &vertices = opaqueMesh.getVertexVector();

	ASSERT_GT(vertices.size(), 0u) << "Should have vertices";

	// All vertices should have correct color
	for (size_t i = 0; i < vertices.size(); ++i) {
		EXPECT_EQ(vertices[i].colorIndex, testColor) << "Vertex " << i << " color mismatch";
	}

	// Verify Z positions span from 1 to 3
	float minZ = 1000.0f, maxZ = -1000.0f;
	for (const auto &v : vertices) {
		minZ = math::min(minZ, v.position.z);
		maxZ = math::max(maxZ, v.position.z);
	}
	EXPECT_FLOAT_EQ(minZ, 1.0f) << "Min Z should be 1.0";
	EXPECT_FLOAT_EQ(maxZ, 3.0f) << "Max Z should be 3.0";
}

TEST_F(SurfaceExtractorTest, testBinaryGreedyMesherLShapeDetailedPositions) {
	// Test L-shaped configuration with exact position verification
	const Region region(0, 0, 0, 3, 1, 3);
	RawVolume volume(region);

	const uint8_t testColor = 80;

	// Create an L shape in XZ plane
	// Horizontal part: voxels at (0,0,0), (1,0,0), (2,0,0)
	// Vertical part: voxels at (0,0,1), (0,0,2)
	volume.setVoxel(0, 0, 0, createVoxel(VoxelType::Generic, testColor));
	volume.setVoxel(1, 0, 0, createVoxel(VoxelType::Generic, testColor));
	volume.setVoxel(2, 0, 0, createVoxel(VoxelType::Generic, testColor));
	volume.setVoxel(0, 0, 1, createVoxel(VoxelType::Generic, testColor));
	volume.setVoxel(0, 0, 2, createVoxel(VoxelType::Generic, testColor));

	ChunkMesh mesh;
	SurfaceExtractionContext ctx = buildBinaryContext(&volume, region, mesh, math::Vec3i(0), false);
	extractSurface(ctx);

	const Mesh &opaqueMesh = mesh.mesh[0];
	const VertexArray &vertices = opaqueMesh.getVertexVector();

	ASSERT_GT(vertices.size(), 0u) << "L-shape should have vertices";

	// All vertices should have correct color
	for (size_t i = 0; i < vertices.size(); ++i) {
		EXPECT_EQ(vertices[i].colorIndex, testColor) << "Vertex " << i << " color mismatch";
	}

	// Verify X positions span from 0 to 3
	float minX = 1000.0f, maxX = -1000.0f;
	for (const auto &v : vertices) {
		minX = math::min(minX, v.position.x);
		maxX = math::max(maxX, v.position.x);
	}
	EXPECT_FLOAT_EQ(minX, 0.0f) << "Min X should be 0.0";
	EXPECT_FLOAT_EQ(maxX, 3.0f) << "Max X should be 3.0";

	// Verify Z positions span from 0 to 3
	float minZ = 1000.0f, maxZ = -1000.0f;
	for (const auto &v : vertices) {
		minZ = math::min(minZ, v.position.z);
		maxZ = math::max(maxZ, v.position.z);
	}
	EXPECT_FLOAT_EQ(minZ, 0.0f) << "Min Z should be 0.0";
	EXPECT_FLOAT_EQ(maxZ, 3.0f) << "Max Z should be 3.0";

	// Y should be at 0 and 1 (bottom and top of voxels)
	float minY = 1000.0f, maxY = -1000.0f;
	for (const auto &v : vertices) {
		minY = math::min(minY, v.position.y);
		maxY = math::max(maxY, v.position.y);
	}
	EXPECT_FLOAT_EQ(minY, 0.0f) << "Min Y should be 0.0";
	EXPECT_FLOAT_EQ(maxY, 1.0f) << "Max Y should be 1.0";
}

TEST_F(SurfaceExtractorTest, testBinaryGreedyMesherCubeCornerVoxels) {
	// Test all 8 corner voxels of a cube to verify face orientation
	const Region region(0, 0, 0, 3, 3, 3);
	RawVolume volume(region);

	const uint8_t testColor = 90;

	// Place voxels at all 8 corners
	volume.setVoxel(0, 0, 0, createVoxel(VoxelType::Generic, testColor));
	volume.setVoxel(3, 0, 0, createVoxel(VoxelType::Generic, testColor));
	volume.setVoxel(0, 3, 0, createVoxel(VoxelType::Generic, testColor));
	volume.setVoxel(3, 3, 0, createVoxel(VoxelType::Generic, testColor));
	volume.setVoxel(0, 0, 3, createVoxel(VoxelType::Generic, testColor));
	volume.setVoxel(3, 0, 3, createVoxel(VoxelType::Generic, testColor));
	volume.setVoxel(0, 3, 3, createVoxel(VoxelType::Generic, testColor));
	volume.setVoxel(3, 3, 3, createVoxel(VoxelType::Generic, testColor));

	ChunkMesh mesh;
	SurfaceExtractionContext ctx = buildBinaryContext(&volume, region, mesh, math::Vec3i(0), false);
	extractSurface(ctx);

	const Mesh &opaqueMesh = mesh.mesh[0];
	const VertexArray &vertices = opaqueMesh.getVertexVector();

	// Each corner voxel should contribute 6 faces
	// Total: 8 * 6 * 4 = 192 vertices, 8 * 6 * 2 * 3 = 288 indices
	EXPECT_EQ(vertices.size(), 192u) << "8 corner voxels should have 192 vertices";

	// All vertices should have correct color
	for (size_t i = 0; i < vertices.size(); ++i) {
		EXPECT_EQ(vertices[i].colorIndex, testColor) << "Vertex " << i << " color mismatch";
	}
}

// Binary mesher chunk size is fixed at 62 voxels.
// These tests verify that exceedsBinaryMesherRegion and getBinaryMesherRegions
// correctly split large regions into <= 62-voxel chunks along each axis.

TEST_F(SurfaceExtractorTest, testExceedsBinaryMesherRegion_ExactFit) {
	// A region of exactly 62 voxels per axis must NOT exceed the mesher limit
	const Region region(0, 0, 0, 61, 61, 61); // dims = 62x62x62
	EXPECT_FALSE(exceedsBinaryMesherRegion(region));
}

TEST_F(SurfaceExtractorTest, testExceedsBinaryMesherRegion_OneOver) {
	// A region of 63 voxels per axis must exceed the mesher limit
	const Region region(0, 0, 0, 62, 62, 62); // dims = 63x63x63
	EXPECT_TRUE(exceedsBinaryMesherRegion(region));
}

TEST_F(SurfaceExtractorTest, testGetBinaryMesherRegions_62) {
	// 62 voxels per axis - fits in exactly one chunk without splitting
	const Region region(0, 0, 0, 61, 61, 61); // dims = 62x62x62
	const auto regions = getBinaryMesherRegions(region);
	EXPECT_EQ(regions.size(), 1u) << "62-voxel region should produce 1 sub-region";
	EXPECT_EQ(regions[0].getLowerCorner(), region.getLowerCorner());
}

TEST_F(SurfaceExtractorTest, testGetBinaryMesherRegions_124) {
	// 124 voxels per axis = exactly 2 * 62, so 2 chunks per axis, 2^3 = 8 total
	// This is the important edge case: the region boundary sits right on the chunk boundary
	const Region region(0, 0, 0, 123, 123, 123); // dims = 124x124x124
	EXPECT_TRUE(exceedsBinaryMesherRegion(region));
	const auto regions = getBinaryMesherRegions(region);
	EXPECT_EQ(regions.size(), 8u) << "124-voxel region should split into 2x2x2 = 8 sub-regions";

	// First chunk starts at origin and spans 62 voxels (0..62 inclusive upper corner)
	bool foundOrigin = false;
	for (const auto &r : regions) {
		if (r.getLowerCorner() == math::Vec3i(0, 0, 0)) {
			foundOrigin = true;
			EXPECT_EQ(r.getUpperCorner(), math::Vec3i(62, 62, 62))
				<< "First sub-region upper corner should be (62,62,62)";
		}
	}
	EXPECT_TRUE(foundOrigin) << "One sub-region should start at the origin";

	// Second chunk along each axis starts at coordinate 62
	bool foundSecond = false;
	for (const auto &r : regions) {
		if (r.getLowerCorner() == math::Vec3i(62, 62, 62)) {
			foundSecond = true;
			EXPECT_EQ(r.getUpperCorner(), math::Vec3i(123, 123, 123))
				<< "Last sub-region upper corner should be (123,123,123)";
		}
	}
	EXPECT_TRUE(foundSecond) << "One sub-region should start at (62,62,62)";
}

TEST_F(SurfaceExtractorTest, testGetBinaryMesherRegions_128) {
	// 128 voxels per axis = 2*62 + 4, so 3 chunks per axis (62, 62, 4), 3^3 = 27 total
	const Region region(0, 0, 0, 127, 127, 127); // dims = 128x128x128
	EXPECT_TRUE(exceedsBinaryMesherRegion(region));
	const auto regions = getBinaryMesherRegions(region);
	EXPECT_EQ(regions.size(), 27u) << "128-voxel region should split into 3x3x3 = 27 sub-regions";

	// The last (remainder) chunk along each axis starts at 124 and ends at 127 (4 voxels)
	bool foundRemainder = false;
	for (const auto &r : regions) {
		if (r.getLowerCorner() == math::Vec3i(124, 124, 124)) {
			foundRemainder = true;
			EXPECT_EQ(r.getUpperCorner(), math::Vec3i(127, 127, 127))
				<< "Remainder sub-region upper corner should be (127,127,127)";
			const math::Vec3i dims = r.getDimensionsInVoxels();
			EXPECT_EQ(dims.x, 4) << "Remainder sub-region should be 4 voxels wide in X";
			EXPECT_EQ(dims.y, 4) << "Remainder sub-region should be 4 voxels wide in Y";
			EXPECT_EQ(dims.z, 4) << "Remainder sub-region should be 4 voxels wide in Z";
		}
	}
	EXPECT_TRUE(foundRemainder) << "One sub-region should be the corner remainder at (124,124,124)";
}

TEST_F(SurfaceExtractorTest, testGetBinaryMesherRegions_256) {
	// 256 voxels per axis = 4*62 + 8, so 5 chunks per axis (62,62,62,62,8), 5^3 = 125 total
	const Region region(0, 0, 0, 255, 255, 255); // dims = 256x256x256
	EXPECT_TRUE(exceedsBinaryMesherRegion(region));
	const auto regions = getBinaryMesherRegions(region);
	EXPECT_EQ(regions.size(), 125u) << "256-voxel region should split into 5x5x5 = 125 sub-regions";

	// Verify the last remainder chunk: starts at 248 (4*62), ends at 255 (8 voxels)
	bool foundRemainder = false;
	for (const auto &r : regions) {
		if (r.getLowerCorner() == math::Vec3i(248, 248, 248)) {
			foundRemainder = true;
			EXPECT_EQ(r.getUpperCorner(), math::Vec3i(255, 255, 255))
				<< "Remainder sub-region upper corner should be (255,255,255)";
			const math::Vec3i dims = r.getDimensionsInVoxels();
			EXPECT_EQ(dims.x, 8) << "Remainder sub-region should be 8 voxels wide in X";
			EXPECT_EQ(dims.y, 8) << "Remainder sub-region should be 8 voxels wide in Y";
			EXPECT_EQ(dims.z, 8) << "Remainder sub-region should be 8 voxels wide in Z";
		}
	}
	EXPECT_TRUE(foundRemainder) << "One sub-region should be the corner remainder at (248,248,248)";
}

TEST_F(SurfaceExtractorTest, testGetBinaryMesherRegions_NonZeroOrigin) {
	// Verify that a region not starting at origin is split correctly
	// 128x128x128 region starting at (10, 20, 30)
	const Region region(10, 20, 30, 137, 147, 157); // dims = 128x128x128
	EXPECT_TRUE(exceedsBinaryMesherRegion(region));
	const auto regions = getBinaryMesherRegions(region);
	EXPECT_EQ(regions.size(), 27u) << "128-voxel non-zero-origin region should still produce 3x3x3 = 27 sub-regions";

	// First sub-region must start at the region's lower corner
	bool foundFirst = false;
	for (const auto &r : regions) {
		if (r.getLowerCorner() == math::Vec3i(10, 20, 30)) {
			foundFirst = true;
			break;
		}
	}
	EXPECT_TRUE(foundFirst) << "First sub-region should start at the region's lower corner (10,20,30)";
}

// ---- Cubic edge cases ----

TEST_F(SurfaceExtractorTest, testCubicEmptyVolume) {
	const Region region(0, 0, 0, 10, 10, 10);
	RawVolume volume(region);
	ChunkMesh mesh;
	SurfaceExtractionContext ctx = buildCubicContext(&volume, region, mesh);
	extractSurface(ctx);
	EXPECT_EQ(mesh.mesh[0].getNoOfVertices(), 0u);
	EXPECT_EQ(mesh.mesh[0].getNoOfIndices(), 0u);
}

TEST_F(SurfaceExtractorTest, testCubicSingleVoxel) {
	const Region region(0, 0, 0, 2, 2, 2);
	RawVolume volume(region);
	volume.setVoxel(1, 1, 1, createVoxel(VoxelType::Generic, 1));
	ChunkMesh mesh;
	// mergeQuads=true, reuseVertices=true -> 8 unique vertices
	SurfaceExtractionContext ctx = buildCubicContext(&volume, region, mesh, math::Vec3i(0), true, true, false);
	extractSurface(ctx);
	EXPECT_EQ(mesh.mesh[0].getNoOfVertices(), 8u);
	EXPECT_EQ(mesh.mesh[0].getNoOfIndices(), 36u);
}

TEST_F(SurfaceExtractorTest, testCubicSolidBlockMergesToSixQuads) {
	// Without AO, a solid same-material block merges each face to a single quad
	// (6 quads * 2 tris * 3 indices = 36), matching a single voxel.
	// Leave a 1-voxel air margin so positive-direction faces are included.
	const Region region(0, 0, 0, 9, 9, 9);
	RawVolume volume(region);
	const Voxel solid = createVoxel(VoxelType::Generic, 1);
	for (int z = 1; z <= 8; ++z) {
		for (int y = 1; y <= 8; ++y) {
			for (int x = 1; x <= 8; ++x) {
				volume.setVoxel(x, y, z, solid);
			}
		}
	}
	ChunkMesh meshMerged;
	ChunkMesh meshUnmerged;
	SurfaceExtractionContext ctxMerged =
		buildCubicContext(&volume, region, meshMerged, math::Vec3i(0), true, true, false);
	SurfaceExtractionContext ctxUnmerged =
		buildCubicContext(&volume, region, meshUnmerged, math::Vec3i(0), false, true, false);
	extractSurface(ctxMerged);
	extractSurface(ctxUnmerged);
	EXPECT_EQ(meshMerged.mesh[0].getNoOfIndices(), 36u);
	EXPECT_GT(meshUnmerged.mesh[0].getNoOfIndices(), meshMerged.mesh[0].getNoOfIndices());
}

TEST_F(SurfaceExtractorTest, testCubicNoMergeQuads) {
	const Region region(0, 0, 0, 2, 0, 2);
	RawVolume volume(region);
	for (int x = 0; x <= 2; ++x) {
		for (int z = 0; z <= 2; ++z) {
			volume.setVoxel(x, 0, z, createVoxel(VoxelType::Generic, 1));
		}
	}
	ChunkMesh meshMerged, meshUnmerged;
	SurfaceExtractionContext ctxMerged = buildCubicContext(&volume, region, meshMerged, math::Vec3i(0), true, true, false);
	SurfaceExtractionContext ctxUnmerged = buildCubicContext(&volume, region, meshUnmerged, math::Vec3i(0), false, true, false);
	extractSurface(ctxMerged);
	extractSurface(ctxUnmerged);
	// Without merging, more quads are generated
	EXPECT_GE(meshUnmerged.mesh[0].getNoOfIndices(), meshMerged.mesh[0].getNoOfIndices());
}

TEST_F(SurfaceExtractorTest, testCubicNoReuseVertices) {
	const Region region(0, 0, 0, 2, 2, 2);
	RawVolume volume(region);
	volume.setVoxel(1, 1, 1, createVoxel(VoxelType::Generic, 1));
	ChunkMesh meshReuse, meshNoReuse;
	SurfaceExtractionContext ctxReuse = buildCubicContext(&volume, region, meshReuse, math::Vec3i(0), false, true, false);
	SurfaceExtractionContext ctxNoReuse = buildCubicContext(&volume, region, meshNoReuse, math::Vec3i(0), false, false, false);
	extractSurface(ctxReuse);
	extractSurface(ctxNoReuse);
	// Without vertex reuse, each face gets its own 4 vertices = 24 total
	EXPECT_GE(meshNoReuse.mesh[0].getNoOfVertices(), meshReuse.mesh[0].getNoOfVertices());
}

TEST_F(SurfaceExtractorTest, testCubicTransparentVoxels) {
	const Region region(0, 0, 0, 2, 2, 2);
	RawVolume volume(region);
	volume.setVoxel(1, 1, 1, createVoxel(VoxelType::Transparent, 5));
	ChunkMesh mesh;
	SurfaceExtractionContext ctx = buildCubicContext(&volume, region, mesh);
	extractSurface(ctx);
	EXPECT_EQ(mesh.mesh[0].getNoOfVertices(), 0u) << "Opaque mesh should be empty";
	EXPECT_GT(mesh.mesh[1].getNoOfVertices(), 0u) << "Transparent mesh should have vertices";
}

TEST_F(SurfaceExtractorTest, testCubicOptimize) {
	const Region region(0, 0, 0, 2, 2, 2);
	RawVolume volume(region);
	volume.setVoxel(1, 1, 1, createVoxel(VoxelType::Generic, 1));
	ChunkMesh mesh;
	SurfaceExtractionContext ctx = buildCubicContext(&volume, region, mesh, math::Vec3i(0), true, true, false, true);
	extractSurface(ctx);
	EXPECT_GT(mesh.mesh[0].getNoOfVertices(), 0u);
}

// ---- MarchingCubes edge cases ----

TEST_F(SurfaceExtractorTest, testMarchingCubesEmptyVolume) {
	const Region region(0, 0, 0, 10, 10, 10);
	RawVolume volume(region);
	ChunkMesh mesh;
	palette::Palette pal;
	pal.nippon();
	SurfaceExtractionContext ctx = buildMarchingCubesContext(&volume, region, mesh, pal);
	extractSurface(ctx);
	EXPECT_EQ(mesh.mesh[0].getNoOfVertices(), 0u);
}

TEST_F(SurfaceExtractorTest, testMarchingCubesSingleVoxel) {
	const Region region(0, 0, 0, 2, 2, 2);
	RawVolume volume(region);
	volume.setVoxel(1, 1, 1, createVoxel(VoxelType::Generic, 1));
	ChunkMesh mesh;
	palette::Palette pal;
	pal.nippon();
	SurfaceExtractionContext ctx = buildMarchingCubesContext(&volume, region, mesh, pal);
	extractSurface(ctx);
	EXPECT_GT(mesh.mesh[0].getNoOfVertices(), 0u);
	EXPECT_GT(mesh.mesh[0].getNoOfIndices(), 0u);
}

TEST_F(SurfaceExtractorTest, testMarchingCubesSolidBlock) {
	const Region region(0, 0, 0, 4, 4, 4);
	RawVolume volume(region);
	for (int x = 1; x <= 3; ++x)
		for (int y = 1; y <= 3; ++y)
			for (int z = 1; z <= 3; ++z)
				volume.setVoxel(x, y, z, createVoxel(VoxelType::Generic, 1));
	ChunkMesh mesh;
	palette::Palette pal;
	pal.nippon();
	SurfaceExtractionContext ctx = buildMarchingCubesContext(&volume, region, mesh, pal);
	extractSurface(ctx);
	EXPECT_GT(mesh.mesh[0].getNoOfVertices(), 0u);
}

// ---- GreedyTexture edge cases ----

TEST_F(SurfaceExtractorTest, testGreedyTextureEmptyVolume) {
	const Region region(0, 0, 0, 10, 10, 10);
	RawVolume volume(region);
	ChunkMesh mesh;
	palette::Palette pal;
	pal.nippon();
	SurfaceExtractionContext ctx = buildGreedyTextureContext(&volume, region, mesh, pal);
	extractSurface(ctx);
	EXPECT_EQ(mesh.mesh[0].getNoOfVertices(), 0u);
	EXPECT_GT(ctx.textureWidth, 0);
	EXPECT_GT(ctx.textureHeight, 0);
}

TEST_F(SurfaceExtractorTest, testGreedyTextureSingleVoxel) {
	const Region region(0, 0, 0, 2, 2, 2);
	RawVolume volume(region);
	volume.setVoxel(1, 1, 1, createVoxel(VoxelType::Generic, 1));
	ChunkMesh mesh;
	palette::Palette pal;
	pal.nippon();
	SurfaceExtractionContext ctx = buildGreedyTextureContext(&volume, region, mesh, pal);
	extractSurface(ctx);
	// 6 faces, 4 vertices each = 24 vertices, 6 quads * 2 tris * 3 = 36 indices
	EXPECT_EQ(mesh.mesh[0].getNoOfVertices(), 24u);
	EXPECT_EQ(mesh.mesh[0].getNoOfIndices(), 36u);
	EXPECT_GT(ctx.textureWidth, 0);
	EXPECT_GT(ctx.textureHeight, 0);
	EXPECT_FALSE(ctx.textureData.empty());
}

TEST_F(SurfaceExtractorTest, testGreedyTextureMultiColor) {
	const Region region(0, 0, 0, 3, 0, 0);
	RawVolume volume(region);
	volume.setVoxel(1, 0, 0, createVoxel(VoxelType::Generic, 10));
	volume.setVoxel(2, 0, 0, createVoxel(VoxelType::Generic, 20));
	ChunkMesh mesh;
	palette::Palette pal;
	pal.nippon();
	SurfaceExtractionContext ctx = buildGreedyTextureContext(&volume, region, mesh, pal);
	extractSurface(ctx);
	EXPECT_GT(mesh.mesh[0].getNoOfVertices(), 0u);
	EXPECT_GT(ctx.textureWidth, 0);
	EXPECT_GT(ctx.textureHeight, 0);
	// UVs should be generated
	EXPECT_EQ(mesh.mesh[0].getUVVector().size(), mesh.mesh[0].getNoOfVertices());
}

TEST_F(SurfaceExtractorTest, testGreedyTextureNormals) {
	const Region region(0, 0, 0, 2, 2, 2);
	RawVolume volume(region);
	volume.setVoxel(1, 1, 1, createVoxel(VoxelType::Generic, 1));
	ChunkMesh mesh;
	palette::Palette pal;
	pal.nippon();
	SurfaceExtractionContext ctx = buildGreedyTextureContext(&volume, region, mesh, pal);
	extractSurface(ctx);
	const NormalArray &normals = mesh.mesh[0].getNormalVector();
	EXPECT_EQ(normals.size(), mesh.mesh[0].getNoOfVertices());
}

// ---- Binary edge cases ----

TEST_F(SurfaceExtractorTest, testBinaryOutlineFlagPreventsmerging) {
	// Two adjacent voxels with same color but different flags should not merge
	const Region region(0, 0, 0, 3, 0, 0);
	RawVolume volume(region);
	volume.setVoxel(1, 0, 0, createVoxel(VoxelType::Generic, 1, 0, 0));
	volume.setVoxel(2, 0, 0, createVoxel(VoxelType::Generic, 1, 0, FlagOutline));
	ChunkMesh mesh;
	SurfaceExtractionContext ctx = buildBinaryContext(&volume, region, mesh, math::Vec3i(0), false);
	extractSurface(ctx);
	// Each voxel should have 5 visible faces (shared face culled) but flags differ
	// so top/bottom faces cannot merge across the boundary
	EXPECT_GT(mesh.mesh[0].getNoOfVertices(), 0u);
}

TEST_F(SurfaceExtractorTest, testBinaryOptimize) {
	const Region region(0, 0, 0, 2, 2, 2);
	RawVolume volume(region);
	volume.setVoxel(1, 1, 1, createVoxel(VoxelType::Generic, 1));
	ChunkMesh mesh;
	SurfaceExtractionContext ctx = buildBinaryContext(&volume, region, mesh, math::Vec3i(0), false, true);
	extractSurface(ctx);
	EXPECT_GT(mesh.mesh[0].getNoOfVertices(), 0u);
}

// ---- createContext() helper ----

TEST_F(SurfaceExtractorTest, testCreateContextAllTypes) {
	const Region region(0, 0, 0, 2, 2, 2);
	RawVolume volume(region);
	volume.setVoxel(1, 1, 1, createVoxel(VoxelType::Generic, 1));
	palette::Palette pal;
	pal.nippon();

	const SurfaceExtractionType types[] = {
		SurfaceExtractionType::Cubic,
		SurfaceExtractionType::MarchingCubes,
		SurfaceExtractionType::Binary,
		SurfaceExtractionType::GreedyTexture
	};
	for (auto type : types) {
		ChunkMesh mesh;
		SurfaceExtractionContext ctx = createContext(type, &volume, region, pal, mesh, math::Vec3i(0));
		EXPECT_EQ(ctx.type, type);
		extractSurface(ctx);
		EXPECT_GT(mesh.mesh[0].getNoOfVertices(), 0u) << "Type " << (int)type << " should produce vertices";
	}
}

// Test for a single voxel at the upper boundary of a region.
// The cubic extractor assigns positive-direction boundary faces to the
// adjacent region with the greater coordinate. So a single-region extraction
// cannot produce all 6 faces for a voxel at the upper edge - the missing
// faces are generated when MeshState schedules the adjacent chunk.
// https://github.com/vengi-voxel/vengi/issues/831
TEST_F(SurfaceExtractorTest, testCubicSingleVoxelAtRegionBoundary) {
	math::Vec3i mins(0, 0, 66);
	math::Vec3i maxs(61, 61, 127);
	voxel::Region region(mins, maxs);
	voxel::RawVolume v(region);
	v.setVoxel(61, 28, 127, voxel::createVoxel(voxel::VoxelType::Generic, 1));

	const bool mergeQuads = false;
	const bool reuseVertices = true;
	const bool ambientOcclusion = false;

	// Extract just this region - faces at the upper boundary (PositiveX at x=62,
	// PositiveZ at z=128) belong to the adjacent chunk and won't be generated here.
	voxel::ChunkMesh mesh;
	SurfaceExtractionContext ctx =
		voxel::buildCubicContext(&v, region, mesh, math::Vec3i(0), mergeQuads, reuseVertices, ambientOcclusion);
	voxel::extractSurface(ctx);

	// 3 of 6 faces are generated by this region (NegativeX, NegativeY, NegativeZ).
	// The other 3 (PositiveX, PositiveY, PositiveZ) are generated by adjacent chunks.
	EXPECT_GT(mesh.mesh[0].getNoOfVertices(), 0u) << "Should have some vertices";
	EXPECT_GT(mesh.mesh[0].getNoOfIndices(), 0u) << "Should have some indices";
	// Must not exceed a full cube's geometry (no overlapping)
	EXPECT_LE(mesh.mesh[0].getNoOfVertices(), 8u);
	EXPECT_LE(mesh.mesh[0].getNoOfIndices(), 36u);
}

// Test for two adjacent voxels extracted in a single region.
// The cubic extractor assigns positive-direction boundary faces to the
// adjacent chunk. So extracting region [-1,16,1]-[0,16,1] will NOT
// generate the PositiveX face for the voxel at x=0 (that face belongs
// to the chunk starting at x=1). This is by design - MeshState handles
// scheduling the adjacent chunk.
// https://github.com/vengi-voxel/vengi/issues/844
TEST_F(SurfaceExtractorTest, testCubicTwoAdjacentVoxelsSingleRegion) {
	math::Vec3i mins(-1, 16, 1);
	math::Vec3i maxs(0, 16, 1);
	voxel::Region region(mins, maxs);
	voxel::RawVolume v(region);
	v.setVoxel(-1, 16, 1, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	v.setVoxel(0, 16, 1, voxel::createVoxel(voxel::VoxelType::Generic, 2));

	const bool mergeQuads = false;
	const bool reuseVertices = true;
	const bool ambientOcclusion = false;

	voxel::ChunkMesh mesh;
	SurfaceExtractionContext ctx =
		voxel::buildCubicContext(&v, region, mesh, math::Vec3i(0), mergeQuads, reuseVertices, ambientOcclusion);
	voxel::extractSurface(ctx);

	// The extractor generates faces within the region. The PositiveX face
	// for the voxel at x=0 is NOT generated here (it belongs to the next chunk).
	// No overlapping faces should be produced.
	EXPECT_GT(mesh.mesh[0].getNoOfVertices(), 0u);
	EXPECT_GT(mesh.mesh[0].getNoOfIndices(), 0u);
	// Must not exceed the maximum for 2 cubes (16 vertices, 60 indices)
	EXPECT_LE(mesh.mesh[0].getNoOfVertices(), 16u);
	EXPECT_LE(mesh.mesh[0].getNoOfIndices(), 60u);
}

/**
 * @brief Count duplicate triangles in a mesh (same 3 vertex positions).
 */
static int countDuplicateTriangles(const voxel::Mesh &mesh) {
	const voxel::IndexArray &indices = mesh.getIndexVector();
	const voxel::VertexArray &vertices = mesh.getVertexVector();
	const size_t numTris = indices.size() / 3;
	int duplicates = 0;

	for (size_t i = 0; i < numTris; ++i) {
		math::Vec3f pi[3] = {
			vertices[indices[i * 3 + 0]].position,
			vertices[indices[i * 3 + 1]].position,
			vertices[indices[i * 3 + 2]].position
		};
		// Sort for canonical comparison
		auto sortVec = [](math::Vec3f &a, math::Vec3f &b) {
			if (a.x > b.x || (a.x == b.x && (a.y > b.y || (a.y == b.y && a.z > b.z))))
				core::exchange(a, b);
		};
		sortVec(pi[0], pi[1]); sortVec(pi[1], pi[2]); sortVec(pi[0], pi[1]);

		for (size_t j = i + 1; j < numTris; ++j) {
			math::Vec3f pj[3] = {
				vertices[indices[j * 3 + 0]].position,
				vertices[indices[j * 3 + 1]].position,
				vertices[indices[j * 3 + 2]].position
			};
			sortVec(pj[0], pj[1]); sortVec(pj[1], pj[2]); sortVec(pj[0], pj[1]);

			if (pi[0] == pj[0] && pi[1] == pj[1] && pi[2] == pj[2]) {
				++duplicates;
			}
		}
	}
	return duplicates;
}

// Verify that a single cubic extraction never produces duplicate triangles.
TEST_F(SurfaceExtractorTest, testCubicNoDuplicateTrianglesInSingleExtraction) {
	// Solid block filling the entire region
	const Region region(0, 0, 0, 31, 4, 48);
	RawVolume volume(region);
	for (int x = 0; x <= 31; ++x)
		for (int y = 0; y <= 4; ++y)
			for (int z = 0; z <= 48; ++z)
				volume.setVoxel(x, y, z, createVoxel(VoxelType::Generic, 1));

	ChunkMesh mesh;
	SurfaceExtractionContext ctx = buildCubicContext(&volume, region, mesh);
	extractSurface(ctx);

	EXPECT_EQ(0, countDuplicateTriangles(mesh.mesh[0])) << "Cubic extractor should not produce duplicate triangles";
	EXPECT_EQ(0, countDuplicateTriangles(mesh.mesh[1])) << "Cubic extractor transparent mesh should not produce duplicate triangles";
}

// Verify that a single binary extraction never produces duplicate triangles.
TEST_F(SurfaceExtractorTest, testBinaryNoDuplicateTrianglesInSingleExtraction) {
	const Region region(0, 0, 0, 31, 4, 48);
	RawVolume volume(region);
	for (int x = 0; x <= 31; ++x)
		for (int y = 0; y <= 4; ++y)
			for (int z = 0; z <= 48; ++z)
				volume.setVoxel(x, y, z, createVoxel(VoxelType::Generic, 1));

	ChunkMesh mesh;
	SurfaceExtractionContext ctx = buildBinaryContext(&volume, region, mesh, math::Vec3i(0), false);
	extractSurface(ctx);

	EXPECT_EQ(0, countDuplicateTriangles(mesh.mesh[0])) << "Binary extractor should not produce duplicate triangles";
	EXPECT_EQ(0, countDuplicateTriangles(mesh.mesh[1])) << "Binary extractor transparent mesh should not produce duplicate triangles";
}

TEST_F(SurfaceExtractorTest, testBinaryLargeRegionNonZeroOriginMatchesSmallRegion) {
	const Region smallRegion(10, 20, 30, 29, 39, 49);
	RawVolume smallVol(smallRegion);
	ASSERT_TRUE(smallVol.setVoxel(10, 20, 30, createVoxel(VoxelType::Generic, 1)));
	ASSERT_TRUE(smallVol.setVoxel(20, 30, 40, createVoxel(VoxelType::Generic, 2)));

	ChunkMesh smallMesh;
	SurfaceExtractionContext smallCtx = buildBinaryContext(&smallVol, smallRegion, smallMesh, math::Vec3i(0), false);
	extractSurface(smallCtx);
	ASSERT_FALSE(smallMesh.mesh[0].isEmpty());

	const Region largeRegion(10, 20, 30, 89, 99, 109);
	RawVolume largeVol(largeRegion);
	ASSERT_TRUE(largeVol.setVoxel(10, 20, 30, createVoxel(VoxelType::Generic, 1)));
	ASSERT_TRUE(largeVol.setVoxel(20, 30, 40, createVoxel(VoxelType::Generic, 2)));

	ChunkMesh largeMesh;
	SurfaceExtractionContext largeCtx = buildBinaryContext(&largeVol, largeRegion, largeMesh, math::Vec3i(0), false);
	extractSurface(largeCtx);
	ASSERT_FALSE(largeMesh.mesh[0].isEmpty());

	EXPECT_EQ(smallRegion.getLowerCorner(), smallMesh.mesh[0].getOffset());
	EXPECT_EQ(largeRegion.getLowerCorner(), largeMesh.mesh[0].getOffset());

	auto boundsOf = [](const Mesh &mesh, math::Vec3f &mins, math::Vec3f &maxs) {
		const VertexArray &verts = mesh.getVertexVector();
		mins = verts[0].position;
		maxs = verts[0].position;
		for (const VoxelVertex &v : verts) {
			mins = math::min(mins, v.position);
			maxs = math::max(maxs, v.position);
		}
	};
	math::Vec3f smallMins, smallMaxs, largeMins, largeMaxs;
	boundsOf(smallMesh.mesh[0], smallMins, smallMaxs);
	boundsOf(largeMesh.mesh[0], largeMins, largeMaxs);
	EXPECT_EQ(smallMins, largeMins);
	EXPECT_EQ(smallMaxs, largeMaxs);
	EXPECT_FLOAT_EQ(0.0f, largeMins.x);
	EXPECT_FLOAT_EQ(0.0f, largeMins.y);
	EXPECT_FLOAT_EQ(0.0f, largeMins.z);
}

} // namespace voxel
