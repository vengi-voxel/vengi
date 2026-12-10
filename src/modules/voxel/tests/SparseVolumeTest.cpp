/**
 * @file
 */

#include "voxel/SparseVolume.h"
#include "app/tests/AbstractTest.h"
#include "core/collection/Vector.h"
#include "voxel/RawVolume.h"
#include "voxel/RawVolumeWrapper.h"
#include "voxel/Region.h"
#include "voxel/Voxel.h"
#include "voxelformat/tests/TestHelper.h"
#include "math/Vec3i.h"

namespace voxel {

class SparseVolumeTest : public app::AbstractTest {};

TEST_F(SparseVolumeTest, testSetVoxel) {
	voxel::SparseVolume v(voxel::Region(0, 10));
	ASSERT_EQ(0u, v.size());
	ASSERT_TRUE(v.empty());
	ASSERT_TRUE(v.setVoxel(0, 0, 0, voxel::createVoxel(VoxelType::Generic, 0)));
	ASSERT_EQ(1u, v.size());
	ASSERT_FALSE(v.empty());
	ASSERT_TRUE(v.setVoxel(10, 10, 10, voxel::createVoxel(VoxelType::Generic, 0)));
	ASSERT_EQ(2u, v.size());
	ASSERT_FALSE(v.empty());
	ASSERT_FALSE(v.setVoxel(11, 11, 11, voxel::createVoxel(VoxelType::Generic, 0)));
	ASSERT_EQ(2u, v.size());
	ASSERT_FALSE(v.empty());
	ASSERT_TRUE(v.setVoxel(0, 0, 0, voxel::createVoxel(VoxelType::Air, 0)));
	ASSERT_EQ(1u, v.size());
	ASSERT_FALSE(v.empty());
}

TEST_F(SparseVolumeTest, testCopyToRawVolume) {
	const voxel::Region region(0, 30);
	const voxel::Voxel voxel = voxel::createVoxel(VoxelType::Generic, 0);
	voxel::SparseVolume v(region);
	voxel::RawVolume rv(region);
	for (int x = region.getLowerX(); x <= region.getUpperX(); ++x) {
		for (int y = region.getLowerY(); y <= region.getUpperY(); ++y) {
			for (int z = region.getLowerZ(); z <= region.getUpperZ(); ++z) {
				ASSERT_TRUE(v.setVoxel(x, y, z, voxel));
			}
		}
	}
	voxel::RawVolumeWrapper rvw(&rv);
	v.copyTo(rvw);
	for (int x = region.getLowerX(); x <= region.getUpperX(); ++x) {
		for (int y = region.getLowerY(); y <= region.getUpperY(); ++y) {
			for (int z = region.getLowerZ(); z <= region.getUpperZ(); ++z) {
				ASSERT_TRUE(voxel.isSameType(rv.voxel(x, y, z)));
			}
		}
	}
}

TEST_F(SparseVolumeTest, testSetVoxels) {
	const voxel::Voxel voxel = voxel::createVoxel(voxel::VoxelType::Generic, 1);
	core::Vector<voxel::Voxel, 7> voxels;
	voxels.assign(voxel, voxels.capacity());
	voxel::SparseVolume v{voxel::Region{0, 0, 0, 3, 6, 3}};
	voxel::setVoxels(v, 0, 0, 0, v.region().getWidthInVoxels(), v.region().getDepthInVoxels(), &voxels.front(),
				v.region().getHeightInVoxels());
	const int vxls = voxelutil::countVoxels(v);
	ASSERT_EQ(v.region().voxels(), vxls);
}

TEST_F(SparseVolumeTest, testFullSamplerLoop) {
	const voxel::Region &region = voxel::Region::fromSize(math::Vec3i(64));
	SparseVolume v(region);
	v.setVoxel(1, 2, 1, voxel::createVoxel(VoxelType::Generic, 0));

	v.setVoxel(0, 1, 0, voxel::createVoxel(VoxelType::Generic, 0));
	v.setVoxel(1, 1, 0, voxel::createVoxel(VoxelType::Generic, 0));
	v.setVoxel(2, 1, 0, voxel::createVoxel(VoxelType::Generic, 0));
	v.setVoxel(0, 1, 1, voxel::createVoxel(VoxelType::Generic, 0));
	v.setVoxel(1, 1, 1, voxel::createVoxel(VoxelType::Generic, 0));
	v.setVoxel(2, 1, 1, voxel::createVoxel(VoxelType::Generic, 0));
	v.setVoxel(0, 1, 2, voxel::createVoxel(VoxelType::Generic, 0));
	v.setVoxel(1, 1, 2, voxel::createVoxel(VoxelType::Generic, 0));
	v.setVoxel(2, 1, 2, voxel::createVoxel(VoxelType::Generic, 0));

	v.setVoxel(0, 0, 0, voxel::createVoxel(VoxelType::Generic, 1));
	v.setVoxel(1, 0, 0, voxel::createVoxel(VoxelType::Generic, 2));
	v.setVoxel(2, 0, 0, voxel::createVoxel(VoxelType::Generic, 3));
	v.setVoxel(0, 0, 1, voxel::createVoxel(VoxelType::Generic, 4));
	v.setVoxel(1, 0, 1, voxel::createVoxel(VoxelType::Generic, 5));
	v.setVoxel(2, 0, 1, voxel::createVoxel(VoxelType::Generic, 6));
	v.setVoxel(0, 0, 2, voxel::createVoxel(VoxelType::Generic, 7));
	v.setVoxel(1, 0, 2, voxel::createVoxel(VoxelType::Generic, 8));
	v.setVoxel(2, 0, 2, voxel::createVoxel(VoxelType::Generic, 9));
	SparseVolume::Sampler volumeSampler(v);

	ASSERT_EQ(0, region.getLowerX());
	ASSERT_EQ(0, region.getLowerY());
	ASSERT_EQ(0, region.getLowerZ());

	for (int32_t z = region.getLowerZ(); z <= region.getUpperZ(); z++) {
		for (int32_t y = region.getLowerY(); y <= region.getUpperY(); y++) {
			volumeSampler.setPosition(region.getLowerX(), y, z);

			for (int32_t x = region.getLowerX(); x <= region.getUpperX(); x++) {
				const Voxel voxelCurrent = volumeSampler.voxel();
				const Voxel voxelLeft = volumeSampler.peekVoxel1nx0py0pz();
				const Voxel voxelRight = volumeSampler.peekVoxel1px0py0pz();
				const Voxel voxelBefore = volumeSampler.peekVoxel0px0py1nz();
				const Voxel voxelBehind = volumeSampler.peekVoxel0px0py1pz();
				const Voxel voxelLeftBefore = volumeSampler.peekVoxel1nx0py1nz();
				const Voxel voxelRightBefore = volumeSampler.peekVoxel1px0py1nz();
				const Voxel voxelLeftBehind = volumeSampler.peekVoxel1nx0py1pz();
				const Voxel voxelRightBehind = volumeSampler.peekVoxel1px0py1pz();

				const Voxel voxelAbove = volumeSampler.peekVoxel0px1py0pz();
				const Voxel voxelAboveLeft = volumeSampler.peekVoxel1nx1py0pz();
				const Voxel voxelAboveRight = volumeSampler.peekVoxel1px1py0pz();
				const Voxel voxelAboveBefore = volumeSampler.peekVoxel0px1py1nz();
				const Voxel voxelAboveBehind = volumeSampler.peekVoxel0px1py1pz();
				const Voxel voxelAboveLeftBefore = volumeSampler.peekVoxel1nx1py1nz();
				const Voxel voxelAboveRightBefore = volumeSampler.peekVoxel1px1py1nz();
				const Voxel voxelAboveLeftBehind = volumeSampler.peekVoxel1nx1py1pz();
				const Voxel voxelAboveRightBehind = volumeSampler.peekVoxel1px1py1pz();

				const Voxel voxelBelow = volumeSampler.peekVoxel0px1ny0pz();

				if (y == 0) {
					if (x == 0 && z == 0) {
						ASSERT_EQ(VoxelType::Air, voxelLeft.getMaterial())
							<< "Wrong left voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelRight.getMaterial())
							<< "Wrong right voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelBehind.getMaterial())
							<< "Wrong behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelBefore.getMaterial())
							<< "Wrong before voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelLeftBefore.getMaterial())
							<< "Wrong left before voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelRightBefore.getMaterial())
							<< "Wrong right before voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelLeftBehind.getMaterial())
							<< "Wrong left behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelRightBehind.getMaterial())
							<< "Wrong right behind voxel " << x << ":" << y << ":" << z;

						ASSERT_EQ(VoxelType::Generic, voxelAbove.getMaterial())
							<< "Wrong above voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelAboveLeft.getMaterial())
							<< "Wrong above left voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelAboveRight.getMaterial())
							<< "Wrong above right voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelAboveBefore.getMaterial())
							<< "Wrong above before voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelAboveBehind.getMaterial())
							<< "Wrong above behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelAboveLeftBefore.getMaterial())
							<< "Wrong above behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelAboveRightBefore.getMaterial())
							<< "Wrong above behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelAboveLeftBehind.getMaterial())
							<< "Wrong above behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelAboveRightBehind.getMaterial())
							<< "Wrong above behind voxel " << x << ":" << y << ":" << z;

						ASSERT_EQ(VoxelType::Air, voxelBelow.getMaterial())
							<< "Wrong below voxel " << x << ":" << y << ":" << z;
					}
					if (x == 1 && z == 1) {
						ASSERT_EQ(VoxelType::Generic, voxelLeft.getMaterial())
							<< "Wrong left voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelRight.getMaterial())
							<< "Wrong right voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelBehind.getMaterial())
							<< "Wrong behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelBefore.getMaterial())
							<< "Wrong before voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelLeftBefore.getMaterial())
							<< "Wrong left before voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelRightBefore.getMaterial())
							<< "Wrong right before voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelLeftBehind.getMaterial())
							<< "Wrong left behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelRightBehind.getMaterial())
							<< "Wrong right behind voxel " << x << ":" << y << ":" << z;

						ASSERT_EQ(VoxelType::Generic, voxelAbove.getMaterial())
							<< "Wrong above voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelAboveLeft.getMaterial())
							<< "Wrong above left voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelAboveRight.getMaterial())
							<< "Wrong above right voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelAboveBehind.getMaterial())
							<< "Wrong above behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelAboveBefore.getMaterial())
							<< "Wrong above before voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelAboveLeftBefore.getMaterial())
							<< "Wrong above behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelAboveRightBefore.getMaterial())
							<< "Wrong above behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelAboveLeftBehind.getMaterial())
							<< "Wrong above behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelAboveRightBehind.getMaterial())
							<< "Wrong above behind voxel " << x << ":" << y << ":" << z;

						ASSERT_EQ(VoxelType::Air, voxelBelow.getMaterial())
							<< "Wrong below voxel " << x << ":" << y << ":" << z;
					}
				} else if (y == 1) {
					if (x == 0 && z == 0) {
						ASSERT_EQ(VoxelType::Air, voxelLeft.getMaterial())
							<< "Wrong left voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelRight.getMaterial())
							<< "Wrong right voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelBehind.getMaterial())
							<< "Wrong behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelBefore.getMaterial())
							<< "Wrong before voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelLeftBefore.getMaterial())
							<< "Wrong left before voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelRightBefore.getMaterial())
							<< "Wrong right before voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelLeftBehind.getMaterial())
							<< "Wrong left behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelRightBehind.getMaterial())
							<< "Wrong right behind voxel " << x << ":" << y << ":" << z;

						ASSERT_EQ(VoxelType::Air, voxelAbove.getMaterial())
							<< "Wrong above voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelAboveLeft.getMaterial())
							<< "Wrong above left voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelAboveRight.getMaterial())
							<< "Wrong above right voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelAboveBefore.getMaterial())
							<< "Wrong above before voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelAboveBehind.getMaterial())
							<< "Wrong above behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelAboveLeftBefore.getMaterial())
							<< "Wrong above behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelAboveRightBefore.getMaterial())
							<< "Wrong above behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelAboveLeftBehind.getMaterial())
							<< "Wrong above behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelAboveRightBehind.getMaterial())
							<< "Wrong above behind voxel " << x << ":" << y << ":" << z;

						ASSERT_EQ(VoxelType::Generic, voxelBelow.getMaterial())
							<< "Wrong below voxel " << x << ":" << y << ":" << z;
					}
					if (x == 1 && z == 1) {
						ASSERT_EQ(VoxelType::Generic, voxelLeft.getMaterial())
							<< "Wrong left voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelRight.getMaterial())
							<< "Wrong right voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelBehind.getMaterial())
							<< "Wrong behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelBefore.getMaterial())
							<< "Wrong before voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelLeftBefore.getMaterial())
							<< "Wrong left before voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelRightBefore.getMaterial())
							<< "Wrong right before voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelLeftBehind.getMaterial())
							<< "Wrong left behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelRightBehind.getMaterial())
							<< "Wrong right behind voxel " << x << ":" << y << ":" << z;

						ASSERT_EQ(VoxelType::Generic, voxelAbove.getMaterial())
							<< "Wrong above voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelAboveLeft.getMaterial())
							<< "Wrong above left voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelAboveRight.getMaterial())
							<< "Wrong above right voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelAboveBehind.getMaterial())
							<< "Wrong above behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelAboveBefore.getMaterial())
							<< "Wrong above before voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelAboveLeftBefore.getMaterial())
							<< "Wrong above behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelAboveRightBefore.getMaterial())
							<< "Wrong above behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelAboveLeftBehind.getMaterial())
							<< "Wrong above behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelAboveRightBehind.getMaterial())
							<< "Wrong above behind voxel " << x << ":" << y << ":" << z;

						ASSERT_EQ(VoxelType::Generic, voxelBelow.getMaterial())
							<< "Wrong below voxel " << x << ":" << y << ":" << z;
					}
				} else if (y == 2) {
					if (x == 1 && z == 1) {
						ASSERT_EQ(VoxelType::Generic, voxelCurrent.getMaterial())
							<< "Wrong voxel at coordinate " << x << ":" << y << ":" << z;
					}
				}

				volumeSampler.movePositiveX();
			}
		}
	}
}

TEST_F(SparseVolumeTest, testChunkBoundariesAndRegion) {
	SparseVolume v;
	const voxel::Voxel voxel = voxel::createVoxel(VoxelType::Generic, 2);
	ASSERT_TRUE(v.setVoxel(255, 255, 255, voxel));
	ASSERT_TRUE(v.setVoxel(256, 0, 0, voxel));
	ASSERT_TRUE(v.setVoxel(-1, -1, -1, voxel));

	EXPECT_EQ(3u, v.size());
	EXPECT_TRUE(v.hasVoxel(255, 255, 255));
	EXPECT_TRUE(v.hasVoxel(256, 0, 0));
	EXPECT_TRUE(v.hasVoxel(-1, -1, -1));

	const Region region = v.calculateRegion();
	ASSERT_TRUE(region.isValid());
	EXPECT_EQ(-1, region.getLowerX());
	EXPECT_EQ(-1, region.getLowerY());
	EXPECT_EQ(-1, region.getLowerZ());
	EXPECT_EQ(256, region.getUpperX());
	EXPECT_EQ(255, region.getUpperY());
	EXPECT_EQ(255, region.getUpperZ());
}

TEST_F(SparseVolumeTest, testSetVoxelsRowAcrossChunks) {
	SparseVolume v;
	const voxel::Voxel voxel = voxel::createVoxel(VoxelType::Generic, 2);
	v.setVoxelsRow(-300, -1, 257, 600, voxel);
	EXPECT_EQ(600u, v.size());
	EXPECT_FALSE(v.hasVoxel(-301, -1, 257));
	for (int x = -300; x < 300; ++x) {
		ASSERT_TRUE(v.hasVoxel(x, -1, 257)) << x;
		ASSERT_EQ(2, v.voxel(x, -1, 257).getColor()) << x;
	}
	EXPECT_FALSE(v.hasVoxel(300, -1, 257));
	v.setVoxelsRow(-10, -1, 257, 20, voxel);
	EXPECT_EQ(600u, v.size());
	const Region region = v.calculateRegion();
	EXPECT_EQ(math::Vec3i(-300, -1, 257), region.getLowerCorner());
	EXPECT_EQ(math::Vec3i(299, -1, 257), region.getUpperCorner());

	v.setVoxelsRow(-300, -1, 257, 600, voxel::Voxel());
	EXPECT_TRUE(v.empty());
	EXPECT_FALSE(v.calculateRegion().isValid());
}

TEST_F(SparseVolumeTest, testStoreEmptyVoxels) {
	SparseVolume v;
	v.setStoreEmptyVoxels(true);
	const voxel::Voxel air = voxel::createVoxel(VoxelType::Air, 5);
	ASSERT_TRUE(v.setVoxel(3, 4, 5, air));
	EXPECT_EQ(1u, v.size());
	EXPECT_TRUE(v.hasVoxel(3, 4, 5));
	EXPECT_EQ(5, v.voxel(3, 4, 5).getColor());
	EXPECT_FALSE(v.hasVoxel(3, 4, 6));

	int visited = 0;
	voxel::RawVolume rv(voxel::Region(0, 7));
	rv.setVoxel(3, 4, 5, voxel::createVoxel(VoxelType::Generic, 1));
	v.copyTo(rv);
	EXPECT_TRUE(voxel::isAir(rv.voxel(3, 4, 5).getMaterial()));
	EXPECT_EQ(5, rv.voxel(3, 4, 5).getColor());
	visited = voxelutil::countVoxels(rv);
	EXPECT_EQ(0, visited);
}

TEST_F(SparseVolumeTest, testCopyToRegion) {
	SparseVolume v;
	const voxel::Voxel voxel = voxel::createVoxel(VoxelType::Generic, 1);
	ASSERT_TRUE(v.setVoxel(1, 1, 1, voxel));
	ASSERT_TRUE(v.setVoxel(5, 5, 5, voxel));
	ASSERT_TRUE(v.setVoxel(-300, 1, 1, voxel));
	ASSERT_TRUE(v.setVoxel(600, 1, 1, voxel));
	voxel::RawVolume rv(voxel::Region(0, 7));
	v.copyTo(rv, voxel::Region(0, 3));
	EXPECT_EQ(1, voxelutil::countVoxels(rv));
	EXPECT_TRUE(voxel::isBlocked(rv.voxel(1, 1, 1).getMaterial()));
}

TEST_F(SparseVolumeTest, testRemoveReleasesChunk) {
	SparseVolume v;
	const voxel::Voxel voxel = voxel::createVoxel(VoxelType::Generic, 1, 3);
	ASSERT_TRUE(v.setVoxel(-5, 7, 300, voxel));
	ASSERT_TRUE(v.setVoxel(-5, 7, 300, voxel::Voxel()));
	EXPECT_TRUE(v.empty());
	EXPECT_FALSE(v.hasVoxel(-5, 7, 300));
	ASSERT_TRUE(v.setVoxel(-5, 7, 300, voxel::createVoxel(VoxelType::Generic, 2)));
	EXPECT_EQ(1u, v.size());
	EXPECT_EQ(2, v.voxel(-5, 7, 300).getColor());
	EXPECT_EQ(NO_NORMAL, v.voxel(-5, 7, 300).getNormal());
}

TEST_F(SparseVolumeTest, testSamplerSetVoxelAcrossChunks) {
	SparseVolume v;
	SparseVolume::Sampler sampler(v);
	const voxel::Voxel voxel = voxel::createVoxel(VoxelType::Generic, 1);
	sampler.setPosition(250, -3, 0);
	for (int i = 0; i < 12; ++i) {
		ASSERT_TRUE(sampler.setVoxel(voxel));
		sampler.movePositiveX();
	}
	EXPECT_EQ(12u, v.size());
	for (int x = 250; x < 262; ++x) {
		EXPECT_TRUE(v.hasVoxel(x, -3, 0)) << x;
	}
	sampler.setPosition(255, -3, 0);
	EXPECT_TRUE(voxel::isBlocked(sampler.voxel().getMaterial()));
	EXPECT_TRUE(sampler.setVoxel(voxel::Voxel()));
	EXPECT_TRUE(voxel::isAir(sampler.voxel().getMaterial()));
	EXPECT_EQ(11u, v.size());
	sampler.movePositiveX();
	EXPECT_TRUE(voxel::isBlocked(sampler.voxel().getMaterial()));
	sampler.moveNegativeX(2);
	EXPECT_TRUE(voxel::isBlocked(sampler.voxel().getMaterial()));
}

TEST_F(SparseVolumeTest, testSamplerMovesAcrossBricks) {
	SparseVolume v;
	// unique color per position to detect wrong index arithmetic
	auto colorAt = [](int x, int y, int z) { return (uint8_t)(1 + ((x * 7 + y * 13 + z * 29) & 0x7f)); };
	for (int z = -10; z <= 10; ++z) {
		for (int y = -10; y <= 10; ++y) {
			for (int x = -10; x <= 10; ++x) {
				v.setVoxel(x, y, z, voxel::createVoxel(VoxelType::Generic, colorAt(x, y, z)));
			}
		}
	}
	SparseVolume::Sampler sampler(v);
	sampler.setPosition(-10, -10, -10);
	for (int i = -10; i <= 10; ++i) {
		EXPECT_EQ(colorAt(i, -10, -10), sampler.voxel().getColor()) << "x " << i;
		sampler.movePositiveX();
	}
	sampler.setPosition(10, 10, 10);
	for (int i = 10; i >= -10; --i) {
		EXPECT_EQ(colorAt(10, i, 10), sampler.voxel().getColor()) << "y " << i;
		sampler.moveNegativeY();
	}
	sampler.setPosition(3, -2, -10);
	for (int i = -10; i <= 10; i += 3) {
		EXPECT_EQ(colorAt(3, -2, i), sampler.voxel().getColor()) << "z " << i;
		sampler.movePositiveZ(3);
	}
	// chunk border: 255 -> 256 -> 255
	v.setVoxel(255, 0, 0, voxel::createVoxel(VoxelType::Generic, 1));
	v.setVoxel(256, 0, 0, voxel::createVoxel(VoxelType::Generic, 2));
	sampler.setPosition(255, 0, 0);
	EXPECT_EQ(1, sampler.voxel().getColor());
	sampler.movePositiveX();
	EXPECT_EQ(2, sampler.voxel().getColor());
	sampler.moveNegativeX();
	EXPECT_EQ(1, sampler.voxel().getColor());
}

TEST_F(SparseVolumeTest, testSetVoxelsClipsToRegion) {
	SparseVolume v(voxel::Region(0, 3));
	const voxel::Voxel column[6] = {
		voxel::createVoxel(VoxelType::Generic, 1), voxel::createVoxel(VoxelType::Generic, 2),
		voxel::createVoxel(VoxelType::Generic, 3), voxel::createVoxel(VoxelType::Generic, 4),
		voxel::createVoxel(VoxelType::Generic, 5), voxel::createVoxel(VoxelType::Generic, 6)};
	// starts two voxels below the lower corner on every axis - the first two column entries are below the region
	voxel::setVoxels(v, -2, -2, -2, 6, 6, column, 6);
	EXPECT_EQ(64u, v.size());
	EXPECT_EQ(3, v.voxel(0, 0, 0).getColor());
	EXPECT_EQ(4, v.voxel(0, 1, 0).getColor());
	EXPECT_EQ(6, v.voxel(3, 3, 3).getColor());
}

TEST_F(SparseVolumeTest, testWrappedSparseBulkWrite) {
	RawVolume volume(Region(0, 0, 0, 1024, 8, 24));
	ASSERT_TRUE(volume.isSparse());
	RawVolumeWrapper wrapper(&volume, Region(2, 1, 2, 18, 3, 18));
	const Voxel column[] = {createVoxel(VoxelType::Generic, 1), createVoxel(VoxelType::Generic, 2),
						   createVoxel(VoxelType::Generic, 3), createVoxel(VoxelType::Generic, 4)};
	ASSERT_TRUE(setVoxels(wrapper, 0, 0, 0, 24, 24, column, 4));
	EXPECT_EQ(Region(2, 1, 2, 18, 3, 18), wrapper.dirtyRegion());
	for (int z = 2; z <= 18; ++z) {
		for (int y = 1; y <= 3; ++y) {
			for (int x = 2; x <= 18; ++x) {
				EXPECT_EQ(column[y], volume.voxel(x, y, z));
			}
		}
	}
	EXPECT_TRUE(isAir(volume.voxel(1, 1, 2).getMaterial()));
	EXPECT_TRUE(isAir(volume.voxel(18, 4, 18).getMaterial()));
}

TEST_F(SparseVolumeTest, testSamplerLeavesAndReentersRegion) {
	SparseVolume v(voxel::Region(0, 3));
	v.setVoxel(0, 0, 0, voxel::createVoxel(VoxelType::Generic, 1));
	v.setVoxel(3, 0, 0, voxel::createVoxel(VoxelType::Generic, 2));
	SparseVolume::Sampler sampler(v);
	EXPECT_TRUE(sampler.setPosition(3, 0, 0));
	sampler.movePositiveX();
	EXPECT_FALSE(sampler.currentPositionValid());
	EXPECT_FALSE(sampler.setVoxel(voxel::createVoxel(VoxelType::Generic, 3)));
	EXPECT_TRUE(voxel::isAir(sampler.voxel().getMaterial()));
	EXPECT_EQ(2, sampler.peekVoxel1nx0py0pz().getColor());
	sampler.moveNegativeX();
	EXPECT_TRUE(sampler.currentPositionValid());
	EXPECT_EQ(2, sampler.voxel().getColor());
	sampler.moveNegativeX(3);
	EXPECT_EQ(1, sampler.voxel().getColor());
	sampler.moveNegativeY();
	EXPECT_FALSE(sampler.currentPositionValid());
	sampler.movePositiveY();
	EXPECT_EQ(1, sampler.voxel().getColor());
}

TEST_F(SparseVolumeTest, testSamplerSeesBrickReleasedByVolume) {
	SparseVolume v;
	v.setVoxel(1, 1, 1, voxel::createVoxel(VoxelType::Generic, 1));
	v.setVoxel(2, 1, 1, voxel::createVoxel(VoxelType::Generic, 2));
	SparseVolume::Sampler sampler(v);
	sampler.setPosition(1, 1, 1);
	EXPECT_EQ(1, sampler.voxel().getColor());

	// releases the brick (and the chunk) the sampler points into
	v.setVoxel(1, 1, 1, voxel::Voxel());
	v.setVoxel(2, 1, 1, voxel::Voxel());
	EXPECT_EQ(0u, v.size());
	sampler.movePositiveX();
	EXPECT_TRUE(voxel::isAir(sampler.voxel().getMaterial()));
	EXPECT_TRUE(sampler.setVoxel(voxel::createVoxel(VoxelType::Generic, 3)));
	EXPECT_EQ(3, v.voxel(2, 1, 1).getColor());
	EXPECT_EQ(1u, v.size());

	// a brick created by another writer is picked up
	v.setVoxel(3, 1, 1, voxel::createVoxel(VoxelType::Generic, 4));
	sampler.movePositiveX();
	EXPECT_EQ(4, sampler.voxel().getColor());

	// sampler removal releases the brick - writing again has to allocate a new one
	sampler.setPosition(2, 1, 1);
	EXPECT_TRUE(sampler.setVoxel(voxel::Voxel()));
	sampler.movePositiveX();
	EXPECT_TRUE(sampler.setVoxel(voxel::Voxel()));
	EXPECT_EQ(0u, v.size());
	EXPECT_TRUE(sampler.setVoxel(voxel::createVoxel(VoxelType::Generic, 5)));
	EXPECT_EQ(5, v.voxel(3, 1, 1).getColor());
	EXPECT_EQ(1u, v.size());
}

TEST_F(SparseVolumeTest, testSamplerBorrowedRowAfterPackedEdits) {
	SparseVolume v(voxel::Region(0, 10));
	const Voxel row = createVoxel(VoxelType::Generic, 1, 7);
	const Voxel other = createVoxel(VoxelType::Generic, 2);
	v.setVoxelsRow(0, 1, 0, SparseChunk::BrickSide, row);

	SparseVolume::Sampler sampler(v);
	ASSERT_TRUE(sampler.setPosition(0, 1, 0));
	sampler.movePositiveX(2);
	EXPECT_EQ(row, sampler.peekVoxel0px0py0pz());
	auto copy = sampler;

	// Inserting an earlier row shifts the packed indices even if the allocation stays put.
	v.setVoxelsRow(0, 0, 0, SparseChunk::BrickSide, other);
	copy.movePositiveX();
	EXPECT_EQ(row, copy.voxel());

	// Inserting with a borrowed voxel must work even when the packed payload grows.
	ASSERT_TRUE(v.setVoxel(0, 2, 0, copy.voxel()));
	EXPECT_EQ(row, v.voxel(0, 2, 0));
	sampler.movePositiveX();
	EXPECT_EQ(row, sampler.voxel());

	ASSERT_TRUE(v.setVoxel(4, 1, 0, Voxel()));
	sampler.movePositiveX();
	EXPECT_TRUE(isAir(sampler.voxel().getMaterial()));
	EXPECT_TRUE(sampler.setVoxel(other));
	EXPECT_EQ(other, sampler.voxel());
	sampler.movePositiveX();
	EXPECT_EQ(row, sampler.voxel());

	// Warm the cache again, then replace the packed storage with a dense brick.
	ASSERT_TRUE(sampler.setPosition(0, 1, 0));
	for (int y = 0; y < SparseChunk::BrickSide; ++y) {
		v.setVoxelsRow(0, y, 1, SparseChunk::BrickSide, other);
	}
	sampler.movePositiveX();
	EXPECT_EQ(row, sampler.voxel());
	sampler.movePositiveZ();
	EXPECT_EQ(other, sampler.voxel());
}

TEST_F(SparseVolumeTest, testSamplerBorrowedAirAndRegionBoundary) {
	SparseVolume v(voxel::Region(-10, 0, 0, 2, 7, 7));
	SparseVolume::Sampler sampler(v);
	ASSERT_TRUE(sampler.setPosition(-2, 0, 0));
	sampler.movePositiveX();
	EXPECT_TRUE(isAir(sampler.voxel().getMaterial()));
	sampler.movePositiveX();
	EXPECT_TRUE(isAir(sampler.voxel().getMaterial()));

	const Voxel solid = createVoxel(VoxelType::Generic, 3);
	ASSERT_TRUE(v.setVoxel(1, 0, 0, solid));
	sampler.movePositiveX();
	EXPECT_EQ(solid, sampler.voxel());

	// Make this brick dense while keeping the region boundary inside the row.
	for (int z = 0; z < 3; ++z) {
		for (int y = 0; y < SparseChunk::BrickSide; ++y) {
			v.setVoxelsRow(0, y, z, 3, solid);
		}
	}
	ASSERT_TRUE(sampler.setPosition(1, 0, 0));
	sampler.movePositiveX();
	EXPECT_EQ(solid, sampler.voxel());
	sampler.movePositiveX();
	EXPECT_FALSE(sampler.currentPositionValid());
	sampler.moveNegativeX();
	EXPECT_EQ(solid, sampler.voxel());

	v.clear();
	sampler.moveNegativeX();
	EXPECT_TRUE(isAir(sampler.voxel().getMaterial()));
}

TEST_F(SparseVolumeTest, testSamplerDenseBrickMixedMoves) {
	SparseVolume v(voxel::Region(-5, 1));
	for (int z = -5; z < 0; ++z) {
		for (int y = -5; y < 0; ++y) {
			for (int x = -5; x < 0; ++x) {
				const int color = 1 + (x + 5) + 5 * (y + 5) + 25 * (z + 5);
				ASSERT_TRUE(v.setVoxel(x, y, z, createVoxel(VoxelType::Generic, (uint8_t)color)));
			}
		}
	}

	SparseVolume::Sampler sampler(v);
	ASSERT_TRUE(sampler.setPosition(-4, -4, -4));
	const auto expectAt = [&](int x, int y, int z) {
		EXPECT_EQ(math::Vec3i(x, y, z), sampler.position());
		EXPECT_EQ(v.voxel(x, y, z), sampler.voxel());
	};
	sampler.movePositiveX(2);
	expectAt(-2, -4, -4);
	sampler.movePositiveY(3);
	expectAt(-2, -1, -4);
	sampler.movePositiveZ(2);
	expectAt(-2, -1, -2);
	sampler.moveNegativeX();
	expectAt(-3, -1, -2);
	sampler.moveNegative(math::Axis::Y, 4);
	expectAt(-3, -5, -2);
	sampler.moveNegativeZ(3);
	expectAt(-3, -5, -5);
	sampler.moveNegativeY();
	EXPECT_FALSE(sampler.currentPositionValid());
	sampler.movePositiveY(2);
	expectAt(-3, -4, -5);

	auto copy = sampler;
	const Voxel edited = createVoxel(VoxelType::Generic, 130);
	ASSERT_TRUE(sampler.setVoxel(edited));
	EXPECT_EQ(edited, copy.voxel());
	v.clear();
	copy.movePositiveY();
	EXPECT_TRUE(isAir(copy.voxel().getMaterial()));
	copy.movePositiveZ(2);
	EXPECT_TRUE(isAir(copy.voxel().getMaterial()));

	sampler.setPosition(-3, -4, -5);
	ASSERT_TRUE(v.setVoxel(-3, -3, -5, edited));
	sampler.movePositiveY();
	EXPECT_EQ(edited, sampler.voxel());
}

TEST_F(SparseVolumeTest, testSamplerCurrentVoxelMatchesStoredVoxel) {
	SparseVolume v;
	SparseVolume::Sampler sampler(v);
	sampler.setPosition(3, 4, 5);
	ASSERT_TRUE(sampler.setVoxel(voxel::createVoxel(VoxelType::Generic, 1, 7)));
	EXPECT_EQ(v.voxel(3, 4, 5), sampler.voxel());

	// no normal given - the stored normal is kept
	ASSERT_TRUE(sampler.setVoxel(voxel::createVoxel(VoxelType::Generic, 2)));
	EXPECT_EQ(7, v.voxel(3, 4, 5).getNormal());
	EXPECT_EQ(v.voxel(3, 4, 5), sampler.voxel());

	voxel::Voxel reset = voxel::createVoxel(VoxelType::Generic, 3);
	reset.setNormalReset();
	ASSERT_TRUE(sampler.setVoxel(reset));
	EXPECT_EQ(NO_NORMAL, v.voxel(3, 4, 5).getNormal());
	EXPECT_EQ(v.voxel(3, 4, 5), sampler.voxel());
}

} // namespace voxel
