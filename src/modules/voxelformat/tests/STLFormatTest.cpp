/**
 * @file
 */

#include "AbstractFormatTest.h"
#include "core/ConfigVar.h"
#include "core/ScopedPtr.h"
#include "io/StreamUtil.h"
#include "palette/Palette.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNode.h"
#include "util/VarUtil.h"
#include "voxel/Mesh.h"
#include "voxel/RawVolume.h"
#include "voxel/Voxel.h"
#include "voxelformat/private/mesh/STLFormat.h"

namespace voxelformat {

class STLFormatTest : public AbstractFormatTest {};

namespace {

static void verifySTLWatertightAndManifold(const io::ArchivePtr &archive, const char *filename) {
	core::ScopedPtr<io::SeekableReadStream> stream(archive->readStream(filename));
	ASSERT_TRUE(stream);
	ASSERT_EQ(80, stream->seek(80));
	uint32_t triCount = 0;
	ASSERT_EQ(0, stream->readUInt32(triCount));
	ASSERT_GT(triCount, 0u);

	const int cap = core_max(128, (int)(triCount * 3u));
	voxel::Mesh mesh(cap, cap, true);
	for (uint32_t t = 0; t < triCount; ++t) {
		math::Vec3f normal;
		ASSERT_TRUE(io::readVec3(*stream, normal));
		voxel::IndexType triIdx[3] = {};
		for (int vi = 0; vi < 3; ++vi) {
			voxel::VoxelVertex vert;
			ASSERT_TRUE(io::readVec3(*stream, vert.position));
			triIdx[vi] = mesh.addVertex(vert);
		}
		ASSERT_NE(-1, stream->skip(2));
		mesh.addTriangle(triIdx[0], triIdx[1], triIdx[2]);
	}

	const voxel::MeshTopologyStats stats = mesh.analyzeTopology();
	EXPECT_EQ((int)triCount, stats.triangles);
	EXPECT_EQ(0, stats.degenerateTriangles);
	EXPECT_EQ(0, stats.coincidentTriangles);
	EXPECT_EQ(0, stats.openEdges);
	EXPECT_EQ(0, stats.nonManifoldEdges);
	EXPECT_TRUE(stats.isWatertightAndManifold());
}

} // namespace

TEST_F(STLFormatTest, testVoxelizeAscii) {
	testLoad("ascii.stl");
}

TEST_F(STLFormatTest, testVoxelizeCube) {
	testLoad("cube.stl");
}

TEST_F(STLFormatTest, testWatertightExport) {
	util::ScopedVarChange fixTJunctions(cfg::VoxformatFixTJunctions, "true");
	palette::Palette pal;
	pal.magicaVoxel();

	voxel::RawVolume original(voxel::Region(0, 0, 0, 3, 2, 2));
	for (int z = 0; z < 2; ++z) {
		for (int y = 0; y < 3; ++y) {
			for (int x = 0; x < 4; ++x) {
				ASSERT_TRUE(original.setVoxel(x, y, z, voxel::createVoxel(pal, 1)));
			}
		}
	}
	for (int y = 0; y < 2; ++y) {
		for (int x = 1; x < 3; ++x) {
			ASSERT_TRUE(original.setVoxel(x, y, 2, voxel::createVoxel(pal, 2)));
		}
	}
	ASSERT_TRUE(original.setVoxel(0, 1, 1, voxel::createVoxel(pal, 3)));

	scenegraph::SceneGraph sceneGraph;
	{
		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		node.setName("stepped");
		node.setPalette(pal);
		node.setUnownedVolume(&original);
		ASSERT_NE(InvalidNodeId, sceneGraph.emplace(core::move(node)));
	}
	sceneGraph.updateTransforms();

	STLFormat format;
	const io::ArchivePtr archive = helper_archive();
	ASSERT_TRUE(format.save(sceneGraph, "watertight.stl", archive, testSaveCtx));
	verifySTLWatertightAndManifold(archive, "watertight.stl");
}

TEST_F(STLFormatTest, testGenus1PinchWatertight) {
	util::ScopedVarChange fixTJunctions(cfg::VoxformatFixTJunctions, "true");
	palette::Palette pal;
	pal.setSize(2);
	pal.setColor(0, color::RGBA(0, 0, 0, 0));
	pal.setColor(1, color::RGBA(240, 180, 60, 255));

	voxel::RawVolume vol(voxel::Region(0, 0, 0, 2, 1, 1));
	for (int z = 0; z <= 1; ++z) {
		for (int y = 0; y <= 1; ++y) {
			for (int x = 0; x <= 2; ++x) {
				ASSERT_TRUE(vol.setVoxel(x, y, z, voxel::createVoxel(pal, 1)));
			}
		}
	}
	ASSERT_TRUE(vol.setVoxel(1, 0, 0, voxel::Voxel()));
	ASSERT_TRUE(vol.setVoxel(1, 1, 1, voxel::Voxel()));

	scenegraph::SceneGraph sceneGraph;
	{
		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		node.setName("genus1");
		node.setPalette(pal);
		node.setUnownedVolume(&vol);
		ASSERT_NE(InvalidNodeId, sceneGraph.emplace(core::move(node)));
	}
	sceneGraph.updateTransforms();

	STLFormat format;
	const io::ArchivePtr archive = helper_archive();
	ASSERT_TRUE(format.save(sceneGraph, "genus1_watertight.stl", archive, testSaveCtx));
	verifySTLWatertightAndManifold(archive, "genus1_watertight.stl");
}

} // namespace voxelformat
