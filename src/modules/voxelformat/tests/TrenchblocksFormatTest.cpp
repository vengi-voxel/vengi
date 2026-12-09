/**
 * @file
 */

#include "voxelformat/private/magicavoxel/TrenchblocksFormat.h"
#include "AbstractFormatTest.h"
#include "io/MemoryArchive.h"
#include "scenegraph/SceneGraph.h"
#include "voxelformat/private/aceofspades/AoSVXLFormat.h"
#include "voxelutil/VolumeVisitor.h"

namespace voxelformat {

class TrenchblocksFormatTest : public AbstractFormatTest {
};

TEST_F(TrenchblocksFormatTest, testVXLTrenchblocksVXLRoundtrip) {
	AoSVXLFormat vxl;
	TrenchblocksFormat trenchblocks;
	scenegraph::SceneGraph source;
	ASSERT_TRUE(vxl.load("aceofspades.vxl", helper_filesystemarchive(), source, testLoadCtx));
	ASSERT_EQ(source.size(), 1u);

	const io::MemoryArchivePtr archive = io::openMemoryArchive();
	ASSERT_TRUE(trenchblocks.save(source, "map.vox", archive, testSaveCtx));
	scenegraph::SceneGraph tiles;
	ASSERT_TRUE(trenchblocks.load("map.vox", archive, tiles, testLoadCtx));
	ASSERT_EQ(tiles.size(), 4u);

	ASSERT_TRUE(vxl.save(tiles, "roundtrip.vxl", archive, testSaveCtx));
	scenegraph::SceneGraph loaded;
	ASSERT_TRUE(vxl.load("roundtrip.vxl", archive, loaded, testLoadCtx));
	ASSERT_EQ(loaded.size(), 1u);
	const scenegraph::SceneGraphNode &src = *source.firstModelNode();
	const scenegraph::SceneGraphNode &dst = *loaded.firstModelNode();
	EXPECT_EQ(dst.region().getDimensionsInVoxels(), math::Vec3i(512, 64, 512));
	EXPECT_EQ(src.region().getDimensionsInVoxels(), dst.region().getDimensionsInVoxels());
	// AoS maps always keep a solid bottom layer; only assert source solids survived.
	int solidSrc = 0;
	int missing = 0;
	voxelutil::visitVolume(
		*src.volume(),
		[&](int x, int y, int z, const voxel::Voxel &) {
			++solidSrc;
			if (voxel::isAir(dst.volume()->voxel(x, y, z).getMaterial())) {
				++missing;
			}
		},
		voxelutil::VisitSolid());
	EXPECT_GT(solidSrc, 0);
	EXPECT_EQ(missing, 0);
}

} // namespace voxelformat
