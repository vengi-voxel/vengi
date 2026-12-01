/**
 * @file
 */

#include "AbstractFormatTest.h"
#include "core/ConfigVar.h"
#include "core/ScopedPtr.h"
#include "core/collection/Map.h"
#include "io/StreamUtil.h"
#include "math/Scalar.h"
#include "palette/Palette.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNode.h"
#include "util/VarUtil.h"
#include "voxel/RawVolume.h"
#include "voxel/Voxel.h"
#include "voxelformat/private/mesh/STLFormat.h"

namespace voxelformat {

class STLFormatTest : public AbstractFormatTest {};

namespace {

struct STLVertKey {
	int64_t x;
	int64_t y;
	int64_t z;
	bool operator==(const STLVertKey &o) const {
		return x == o.x && y == o.y && z == o.z;
	}
};

struct STLVertHash {
	size_t operator()(const STLVertKey &k) const {
		uint64_t h = (uint64_t)k.x * 73856093ull;
		h ^= (uint64_t)k.y * 19349663ull;
		h ^= (uint64_t)k.z * 83492791ull;
		return (size_t)h;
	}
};

struct STLEdgeHash {
	size_t operator()(uint64_t k) const {
		return (size_t)((k ^ (k >> 32)) * 2654435761ull);
	}
};

static void verifySTLWatertightAndManifold(const io::ArchivePtr &archive, const char *filename) {
	core::ScopedPtr<io::SeekableReadStream> stream(archive->readStream(filename));
	ASSERT_TRUE(stream);
	ASSERT_EQ(80, stream->seek(80));
	uint32_t triCount = 0;
	ASSERT_EQ(0, stream->readUInt32(triCount));
	ASSERT_GT(triCount, 0u);

	core::Map<STLVertKey, int, 1031, STLVertHash> vertMap(4096);
	core::Map<uint64_t, int, 1031, STLEdgeHash> directedEdges(4096);
	core::Map<uint64_t, int, 1031, STLEdgeHash> undirEdges(4096);
	int nextVertId = 0;
	constexpr double QuantScale = 10000.0;
	for (uint32_t t = 0; t < triCount; ++t) {
		math::Vec3f normal;
		ASSERT_TRUE(io::readVec3(*stream, normal));
		int triVerts[3] = {};
		for (int vi = 0; vi < 3; ++vi) {
			math::Vec3f pos;
			ASSERT_TRUE(io::readVec3(*stream, pos));
			const STLVertKey key{
				(int64_t)math::round((double)pos.x * QuantScale),
				(int64_t)math::round((double)pos.y * QuantScale),
				(int64_t)math::round((double)pos.z * QuantScale)
			};
			auto it = vertMap.find(key);
			if (it != vertMap.end()) {
				triVerts[vi] = it->value;
			} else {
				triVerts[vi] = nextVertId++;
				vertMap.put(key, triVerts[vi]);
			}
		}
		ASSERT_NE(-1, stream->skip(2));
		ASSERT_NE(triVerts[0], triVerts[1]);
		ASSERT_NE(triVerts[1], triVerts[2]);
		ASSERT_NE(triVerts[2], triVerts[0]);
		const int pair[3][2] = {{triVerts[0], triVerts[1]}, {triVerts[1], triVerts[2]}, {triVerts[2], triVerts[0]}};
		for (int e = 0; e < 3; ++e) {
			const uint64_t dk = ((uint64_t)(uint32_t)pair[e][0] << 32) | (uint64_t)(uint32_t)pair[e][1];
			auto it = directedEdges.find(dk);
			directedEdges.put(dk, it != directedEdges.end() ? it->value + 1 : 1);

			const int lo = pair[e][0] < pair[e][1] ? pair[e][0] : pair[e][1];
			const int hi = pair[e][0] < pair[e][1] ? pair[e][1] : pair[e][0];
			const uint64_t uk = ((uint64_t)(uint32_t)lo << 32) | (uint64_t)(uint32_t)hi;
			auto uit = undirEdges.find(uk);
			undirEdges.put(uk, uit != undirEdges.end() ? uit->value + 1 : 1);
		}
	}

	int openEdges = 0;
	for (auto it = directedEdges.begin(); it != directedEdges.end(); ++it) {
		const uint64_t u = it->key >> 32;
		const uint64_t v = it->key & 0xffffffffull;
		const uint64_t rev = (v << 32) | u;
		auto revIt = directedEdges.find(rev);
		const int revCount = revIt != directedEdges.end() ? revIt->value : 0;
		if (it->value != revCount) {
			++openEdges;
		}
	}
	EXPECT_EQ(0, openEdges);

	int nonManifoldUndir = 0;
	for (auto it = undirEdges.begin(); it != undirEdges.end(); ++it) {
		if (it->value != 2) {
			++nonManifoldUndir;
		}
	}
	EXPECT_EQ(0, nonManifoldUndir);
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
