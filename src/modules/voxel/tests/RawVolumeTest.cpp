/**
 * @file
 */

#include "AbstractVoxelTest.h"
#include "core/Algorithm.h"
#include "core/ArrayLength.h"
#include "core/collection/Buffer.h"
#include "math/Axis.h"
#include "voxel/RawVolume.h"
#include "voxel/Voxel.h"
#include "math/Vec3i.h"

namespace voxel {

int countVoxels(const voxel::RawVolume &volume) {
	int cnt = 0;
	for (int z = 0; z < volume.depth(); ++z) {
		for (int y = 0; y < volume.height(); ++y) {
			for (int x = 0; x < volume.width(); ++x) {
				if (!voxel::isAir(volume.voxel(x, y, z).getMaterial())) {
					++cnt;
				}
			}
		}
	}
	return cnt;
}

class RawVolumeTest: public AbstractVoxelTest {
protected:
	bool pageIn(const voxel::Region& region, RawVolume &v) {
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
		return true;
	}
};

TEST_F(RawVolumeTest, testReadPaddedRegion) {
	RawVolume volume(Region(-2, -1, 2, 1, 2, 4));
	volume.setBorderValue(createVoxel(VoxelType::Generic, 3));
	volume.setVoxel(-2, 1, 4, createVoxel(VoxelType::Transparent, 5));
	const Region region(-3, 0, 3, 0, 3, 5);
	Voxel data[4 * 4 * 3];
	volume.readRegion(region, data);
	for (int z = 0; z < 3; ++z) {
		for (int y = 0; y < 4; ++y) {
			for (int x = 0; x < 4; ++x) {
				EXPECT_EQ(volume.voxel(x - 3, y, z + 3), data[x + y * 4 + z * 16]);
			}
		}
	}
	volume.readRegion(region, data, Voxel());
	EXPECT_EQ(Voxel(), data[0]);
	EXPECT_EQ(createVoxel(VoxelType::Transparent, 5), data[21]);
	volume.readRegion(Region(10, 11), data, Voxel());
	EXPECT_EQ(Voxel(), data[7]);
}

TEST_F(RawVolumeTest, testDenseOccupancyFollowsEdits) {
	const Region region(-2, -3, 0, 3, 1, 2);
	RawVolume volume(region);
	const Voxel solid(VoxelType::Transparent, 2);
	const Voxel markedAir(VoxelType::Air, 0, NO_NORMAL, FlagOutline);
	volume.setVoxel(-2, -3, 0, solid);
	volume.enableOccupancy();
	ASSERT_NE(nullptr, volume.occupancy());
	EXPECT_EQ(1, volume.occupancy()[0]);
	volume.setOccupiedHeight(1);
	EXPECT_EQ(1, volume.occupiedHeight());
	volume.setVoxelOverwrite(0, 1, 0, solid);
	EXPECT_EQ(volume.height(), volume.occupiedHeight());
	volume.setVoxel(region.index(-2, -3, 0), markedAir);
	volume.setVoxelsRow(-2, -2, 1, 6, solid);
	const Voxel column[] = {solid, markedAir, solid};
	ASSERT_TRUE(volume.setVoxelsColumn(-2, -2, 0, 3, column));
	volume.clearVoxels(region.index(-1, -2, 1), 6);
	for (int64_t i = 0; i < region.voxels(); ++i) {
		EXPECT_EQ(isBlocked(volume.voxel(region.fromIndex(i)).getMaterial()), volume.occupancy()[i] != 0);
	}
	volume.fill(solid);
	EXPECT_EQ(nullptr, core::memchr_not(volume.occupancy(), 1, region.voxels()));
	volume.clear();
	EXPECT_EQ(nullptr, core::memchr_not(volume.occupancy(), 0, region.voxels()));
	RawVolume moved(core::move(volume));
	ASSERT_NE(nullptr, moved.occupancy());
	RawVolume source(region);
	source.fill(solid);
	ASSERT_TRUE(moved.copyInto(source));
	EXPECT_EQ(nullptr, moved.occupancy());
	moved.enableOccupancy();
	ASSERT_NE(nullptr, moved.occupancy());
	EXPECT_EQ(1, moved.occupancy()[0]);
	ASSERT_TRUE(moved.move({1, 0, 0}));
	EXPECT_EQ(nullptr, moved.occupancy());
}

TEST_F(RawVolumeTest, testWritableStorageDisablesOccupancy) {
	for (bool linear : {true, false}) {
		RawVolume volume(Region(0, 4));
		volume.enableOccupancy();
		volume.setOccupiedHeight(0);
		Voxel *cells = linear ? volume.linearVoxels() : volume.voxels();
		volume.enableOccupancy();
		volume.setOccupiedHeight(0);
		cells[volume.region().index(0, 4, 0)] = Voxel(VoxelType::Generic, 1);
		EXPECT_EQ(nullptr, volume.occupancy());
		EXPECT_EQ(5, volume.occupiedHeight());
	}
}

TEST_F(RawVolumeTest, testIsEmpty) {
	RawVolume v(_region);
	pageIn(v.region(), v);
	ASSERT_EQ(VoxelType::Generic, v.voxel(1, 2, 1).getMaterial());
	ASSERT_EQ(VoxelType::Generic, v.voxel(1, 1, 1).getMaterial());
	ASSERT_EQ(VoxelType::Generic, v.voxel(1, 0, 1).getMaterial());
	ASSERT_FALSE(v.isEmpty(v.region()));
	ASSERT_FALSE(v.isEmpty(Region{0, 2}));
	ASSERT_TRUE(v.isEmpty(Region{30, 63}));
}

TEST_F(RawVolumeTest, testCopyRegions) {
	RawVolume v(_region);
	pageIn(v.region(), v);

	core::Buffer<voxel::Region> regions;
	regions.push_back(Region(0, 0, 2, 0, 0, 2)); // color index 7
	regions.push_back(Region(2, 0, 0, 2, 0, 0)); // color index 3
	RawVolume v2(v, regions);
	EXPECT_EQ(v2.region(), Region(0, 0, 0, 2, 0, 2));
	EXPECT_EQ(7, v2.voxel(0, 0, 2).getColor());
	EXPECT_EQ(3, v2.voxel(2, 0, 0).getColor());
}

TEST_F(RawVolumeTest, testCopy) {
	RawVolume v(_region);
	pageIn(v.region(), v);

	RawVolume v2(v, Region{0, 2});
	EXPECT_EQ(19, countVoxels(v2));

	RawVolume v3(v, Region{3, 5});
	EXPECT_EQ(0, countVoxels(v3));
}

TEST_F(RawVolumeTest, testCopyInto) {
	RawVolume v(_region);
	pageIn(v.region(), v);

	RawVolume v2(_region);
	v2.setVoxel(1, 1, 1, voxel::createVoxel(VoxelType::Generic, 42));
	v.copyInto(v2, {1, 1});
	ASSERT_EQ(42, v.voxel(1, 1, 1).getColor());
}

// https://github.com/vengi-voxel/vengi/issues/770
TEST_F(RawVolumeTest, testCopyIntoOutsideSource) {
	RawVolume src(Region{0, 3});
	const Region copyRegion(0, 0, 5, 3, 3, 5);
	RawVolume dst(copyRegion);
	const Voxel original = voxel::createVoxel(VoxelType::Generic, 42);
	dst.fill(original);

	EXPECT_FALSE(dst.copyInto(src, copyRegion));
	for (int y = 0; y <= 3; ++y) {
		for (int x = 0; x <= 3; ++x) {
			EXPECT_EQ(original, dst.voxel(x, y, 5));
		}
	}
}

TEST_F(RawVolumeTest, testCopyIntoDisjointRegions) {
	const Voxel original = voxel::createVoxel(VoxelType::Generic, 42);
	for (int axis = 0; axis < 3; ++axis) {
		for (int direction = -1; direction <= 1; direction += 2) {
			RawVolume src(Region{0, 3});
			Region dstRegion = src.region();
			math::Vec3i offset(0);
			offset[axis] = direction * 5;
			dstRegion.shift(offset);
			RawVolume dst(dstRegion);
			dst.fill(original);
			EXPECT_FALSE(dst.copyInto(src));
			// The request overlaps both volumes, but they have no common voxels.
			Region request = src.region();
			request.accumulate(dstRegion);
			EXPECT_FALSE(dst.copyInto(src, request));
			EXPECT_EQ(original, dst.voxel(dstRegion.getLowerCorner()));
			EXPECT_EQ(original, dst.voxel(dstRegion.getUpperCorner()));
		}
	}
}

TEST_F(RawVolumeTest, testCopyIntoPartialOverlap) {
	RawVolume src(Region{-2, 1});
	const Voxel copied = voxel::createVoxel(VoxelType::Generic, 7);
	src.fill(copied);
	RawVolume dst(Region{0, 3});
	const Voxel original = voxel::createVoxel(VoxelType::Generic, 42);
	dst.fill(original);
	ASSERT_TRUE(dst.copyInto(src, Region{-3, 2}));
	for (int z = 0; z <= 3; ++z) {
		for (int y = 0; y <= 3; ++y) {
			for (int x = 0; x <= 3; ++x) {
				EXPECT_EQ(x <= 1 && y <= 1 && z <= 1 ? copied : original, dst.voxel(x, y, z));
			}
		}
	}
}

TEST_F(RawVolumeTest, testSamplerPeek) {
	RawVolume v(_region);
	pageIn(v.region(), v);
	ASSERT_EQ(VoxelType::Generic, v.voxel(1, 2, 1).getMaterial());
	ASSERT_EQ(VoxelType::Generic, v.voxel(1, 1, 1).getMaterial());
	ASSERT_EQ(VoxelType::Generic, v.voxel(1, 0, 1).getMaterial());

	RawVolume::Sampler sampler(v);
	sampler.setPosition(1, 1, 1);
	ASSERT_EQ(VoxelType::Generic, sampler.peekVoxel0px1py0pz().getMaterial()) << "The voxel above the current position should have a different ";
	ASSERT_EQ(VoxelType::Generic, sampler.voxel().getMaterial()) << "The current voxel should have a different material";
	ASSERT_EQ(VoxelType::Generic, sampler.peekVoxel0px1ny0pz().getMaterial()) << "The voxel below the current position should have a different ";
}

TEST_F(RawVolumeTest, testSamplerPeekWithMovingX) {
	RawVolume v(_region);
	pageIn(v.region(), v);
	RawVolume::Sampler sampler(v);
	sampler.setPosition(0, 1, 1);
	sampler.movePositiveX();
	ASSERT_EQ(VoxelType::Generic, sampler.peekVoxel0px1py0pz().getMaterial()) << "The voxel above the current position should have a different ";
	ASSERT_EQ(VoxelType::Generic, sampler.voxel().getMaterial()) << "The current voxel should have a different material";
	ASSERT_EQ(VoxelType::Generic, sampler.peekVoxel0px1ny0pz().getMaterial()) << "The voxel below the current position should have a different ";
}

TEST_F(RawVolumeTest, testAirHasNoColorOrNormal) {
	const Voxel air(VoxelType::Air, 7, 11, FlagOutline);
	EXPECT_EQ(0, air.getColor());
	EXPECT_EQ(NO_NORMAL, air.getNormal());
	EXPECT_EQ(FlagOutline, air.getFlags());
	Voxel v(VoxelType::Transparent, 9, 3);
	v.setMaterial(VoxelType::Air);
	EXPECT_EQ(Voxel(), v);
	v.setColor(7);
	v.setNormal(11);
	EXPECT_EQ(Voxel(), v);
}

TEST_F(RawVolumeTest, testSamplerPeekWithAir) {
	RawVolume v(_region);
	pageIn(v.region(), v);
	RawVolume::Sampler sampler(v);
	sampler.setPosition(1, 3, 1);
	ASSERT_EQ(VoxelType::Air, sampler.peekVoxel0px1py0pz().getMaterial()) << "The voxel above the current position should have a different material";
	ASSERT_EQ(VoxelType::Air, sampler.voxel().getMaterial()) << "The current voxel should have a different material";
	ASSERT_EQ(VoxelType::Generic, sampler.peekVoxel0px1ny0pz().getMaterial()) << "The voxel below the current position should have a different ";
}

TEST_F(RawVolumeTest, testSamplerPeekWithTipOfTheGeom) {
	RawVolume v(_region);
	pageIn(v.region(), v);
	RawVolume::Sampler sampler(v);
	sampler.setPosition(1, 2, 1);
	ASSERT_EQ(VoxelType::Air, sampler.peekVoxel0px1py0pz().getMaterial()) << "The voxel above the current position should have a different material";
	ASSERT_EQ(VoxelType::Generic, sampler.voxel().getMaterial()) << "The current voxel should have a different material";
	ASSERT_EQ(VoxelType::Generic, sampler.peekVoxel0px1ny0pz().getMaterial()) << "The voxel below the current position should have a different ";
}

TEST_F(RawVolumeTest, testMove) {
	RawVolume v(voxel::Region::fromSize(2));
	v.setVoxel(0, 0, 0, voxel::createVoxel(VoxelType::Generic, 1));
	v.move({1, 0, 0});
	EXPECT_EQ((int)v.voxel(0, 0, 0).getColor(), 0);
	EXPECT_EQ((int)v.voxel(0, 0, 0).getMaterial(), (int)VoxelType::Air);
	EXPECT_EQ((int)v.voxel(1, 0, 0).getColor(), 1);
	EXPECT_EQ((int)v.voxel(1, 0, 0).getMaterial(), (int)VoxelType::Generic);
}

TEST_F(RawVolumeTest, testSetFlags) {
	RawVolume v(voxel::Region::fromSize(4));
	// Set some voxels
	for (int z = 0; z <= 3; ++z) {
		for (int y = 0; y <= 3; ++y) {
			for (int x = 0; x <= 3; ++x) {
				v.setVoxel(x, y, z, voxel::createVoxel(VoxelType::Generic, 1));
			}
		}
	}

	// Test setting flags on a subregion
	v.setFlags(Region(1, 1, 1, 2, 2, 2), 1); // FlagOutline

	// Verify flags are set in the region
	EXPECT_EQ(1, (int)v.voxel(1, 1, 1).getFlags());
	EXPECT_EQ(1, (int)v.voxel(2, 2, 2).getFlags());

	// Verify flags are not set outside the region
	EXPECT_EQ(0, (int)v.voxel(0, 0, 0).getFlags());
	EXPECT_EQ(0, (int)v.voxel(3, 3, 3).getFlags());
}

TEST_F(RawVolumeTest, testRemoveFlags) {
	RawVolume v(voxel::Region::fromSize(4));
	// Set all voxels with flag 1
	for (int z = 0; z <= 3; ++z) {
		for (int y = 0; y <= 3; ++y) {
			for (int x = 0; x <= 3; ++x) {
				v.setVoxel(x, y, z, voxel::createVoxel(VoxelType::Generic, 1, NO_NORMAL, 1));
			}
		}
	}

	// Verify flags are initially set
	EXPECT_EQ(1, (int)v.voxel(0, 0, 0).getFlags());
	EXPECT_EQ(1, (int)v.voxel(2, 2, 2).getFlags());

	// Remove flags from a subregion
	v.removeFlags(Region(1, 1, 1, 2, 2, 2), 1);

	// Verify flags are removed in the region
	EXPECT_EQ(0, (int)v.voxel(1, 1, 1).getFlags());
	EXPECT_EQ(0, (int)v.voxel(2, 2, 2).getFlags());

	// Verify flags are still set outside the region
	EXPECT_EQ(1, (int)v.voxel(0, 0, 0).getFlags());
	EXPECT_EQ(1, (int)v.voxel(3, 3, 3).getFlags());
}

TEST_F(RawVolumeTest, testSetFlagsOddWidth) {
	// Test with odd line length to cover the remaining voxel handling
	RawVolume v(voxel::Region::fromSize(math::Vec3i(5, 3, 3)));
	for (int z = 0; z <= 2; ++z) {
		for (int y = 0; y <= 2; ++y) {
			for (int x = 0; x <= 4; ++x) {
				v.setVoxel(x, y, z, voxel::createVoxel(VoxelType::Generic, 1));
			}
		}
	}

	// Set flags on a region with odd width (5 voxels wide)
	v.setFlags(voxel::Region::fromSize(math::Vec3i(5, 3, 3)), 1);

	// Verify all voxels in the region have flags set
	for (int z = 0; z <= 2; ++z) {
		for (int y = 0; y <= 2; ++y) {
			for (int x = 0; x <= 4; ++x) {
				EXPECT_EQ(1, (int)v.voxel(x, y, z).getFlags()) << "Flag not set at " << x << "," << y << "," << z;
			}
		}
	}
}

TEST_F(RawVolumeTest, testHasFlags) {
	RawVolume v(voxel::Region::fromSize(4));
	// Set voxels without flags
	for (int z = 0; z <= 3; ++z) {
		for (int y = 0; y <= 3; ++y) {
			for (int x = 0; x <= 3; ++x) {
				v.setVoxel(x, y, z, voxel::createVoxel(VoxelType::Generic, 1));
			}
		}
	}

	// No flags should be set initially
	EXPECT_FALSE(v.hasFlags(v.region(), 1));

	// Set a flag on one voxel
	v.setVoxel(2, 2, 2, voxel::createVoxel(VoxelType::Generic, 1, NO_NORMAL, 1));

	// Now hasFlags should return true for the full region
	EXPECT_TRUE(v.hasFlags(v.region(), 1));

	// hasFlags should return false for a region without the flagged voxel
	EXPECT_FALSE(v.hasFlags(Region(0, 0, 0, 1, 1, 1), 1));

	// hasFlags should return true for a region containing the flagged voxel
	EXPECT_TRUE(v.hasFlags(Region(2, 2, 2, 3, 3, 3), 1));
}

// Test alignment issues with odd starting coordinates
TEST_F(RawVolumeTest, testFlagsAlignment) {
	// Create a volume where odd x-coordinates will cause misaligned 64-bit accesses
	RawVolume v(voxel::Region::fromSize(math::Vec3i(10, 4, 4)));
	for (int z = 0; z <= 3; ++z) {
		for (int y = 0; y <= 3; ++y) {
			for (int x = 0; x <= 9; ++x) {
				v.setVoxel(x, y, z, voxel::createVoxel(VoxelType::Generic, 1));
			}
		}
	}

	// Test setFlags with odd starting x-coordinate (causes misaligned access)
	v.setFlags(Region(1, 0, 0, 8, 3, 3), 1);
	for (int z = 0; z <= 3; ++z) {
		for (int y = 0; y <= 3; ++y) {
			EXPECT_EQ(0, (int)v.voxel(0, y, z).getFlags()) << "Flag incorrectly set at 0," << y << "," << z;
			for (int x = 1; x <= 8; ++x) {
				EXPECT_EQ(1, (int)v.voxel(x, y, z).getFlags()) << "Flag not set at " << x << "," << y << "," << z;
			}
			EXPECT_EQ(0, (int)v.voxel(9, y, z).getFlags()) << "Flag incorrectly set at 9," << y << "," << z;
		}
	}

	// Test hasFlags with odd starting x-coordinate
	EXPECT_TRUE(v.hasFlags(Region(1, 0, 0, 8, 3, 3), 1));
	EXPECT_FALSE(v.hasFlags(Region(0, 0, 0, 0, 3, 3), 1));
	EXPECT_FALSE(v.hasFlags(Region(9, 0, 0, 9, 3, 3), 1));

	// Test removeFlags with odd starting x-coordinate
	v.removeFlags(Region(3, 1, 1, 6, 2, 2), 1);
	for (int z = 1; z <= 2; ++z) {
		for (int y = 1; y <= 2; ++y) {
			for (int x = 3; x <= 6; ++x) {
				EXPECT_EQ(0, (int)v.voxel(x, y, z).getFlags()) << "Flag not removed at " << x << "," << y << "," << z;
			}
		}
	}
	// Flags should still be set at the edges
	EXPECT_EQ(1, (int)v.voxel(1, 0, 0).getFlags());
	EXPECT_EQ(1, (int)v.voxel(2, 1, 1).getFlags());
	EXPECT_EQ(1, (int)v.voxel(7, 1, 1).getFlags());
}

TEST_F(RawVolumeTest, testFullSamplerLoop) {
	RawVolume v(_region);
	pageIn(v.region(), v);
	RawVolume::Sampler volumeSampler(v);

	const voxel::Region &region = v.region();
	ASSERT_EQ(0, region.getLowerX());
	ASSERT_EQ(0, region.getLowerY());
	ASSERT_EQ(0, region.getLowerZ());

	for (int32_t z = region.getLowerZ(); z <= region.getUpperZ(); z++) {
		for (int32_t y = region.getLowerY(); y <= region.getUpperY(); y++) {
			volumeSampler.setPosition(region.getLowerX(), y, z);

			for (int32_t x = region.getLowerX(); x <= region.getUpperX(); x++) {
				const Voxel voxelCurrent          = volumeSampler.voxel();
				const Voxel voxelLeft             = volumeSampler.peekVoxel1nx0py0pz();
				const Voxel voxelRight            = volumeSampler.peekVoxel1px0py0pz();
				const Voxel voxelBefore           = volumeSampler.peekVoxel0px0py1nz();
				const Voxel voxelBehind           = volumeSampler.peekVoxel0px0py1pz();
				const Voxel voxelLeftBefore       = volumeSampler.peekVoxel1nx0py1nz();
				const Voxel voxelRightBefore      = volumeSampler.peekVoxel1px0py1nz();
				const Voxel voxelLeftBehind       = volumeSampler.peekVoxel1nx0py1pz();
				const Voxel voxelRightBehind      = volumeSampler.peekVoxel1px0py1pz();

				const Voxel voxelAbove            = volumeSampler.peekVoxel0px1py0pz();
				const Voxel voxelAboveLeft        = volumeSampler.peekVoxel1nx1py0pz();
				const Voxel voxelAboveRight       = volumeSampler.peekVoxel1px1py0pz();
				const Voxel voxelAboveBefore      = volumeSampler.peekVoxel0px1py1nz();
				const Voxel voxelAboveBehind      = volumeSampler.peekVoxel0px1py1pz();
				const Voxel voxelAboveLeftBefore  = volumeSampler.peekVoxel1nx1py1nz();
				const Voxel voxelAboveRightBefore = volumeSampler.peekVoxel1px1py1nz();
				const Voxel voxelAboveLeftBehind  = volumeSampler.peekVoxel1nx1py1pz();
				const Voxel voxelAboveRightBehind = volumeSampler.peekVoxel1px1py1pz();

				const Voxel voxelBelow            = volumeSampler.peekVoxel0px1ny0pz();

				if (y == 0) {
					if (x == 0 && z == 0) {
						ASSERT_EQ(VoxelType::Air, voxelLeft.getMaterial()) << "Wrong left voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelRight.getMaterial()) << "Wrong right voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelBehind.getMaterial()) << "Wrong behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelBefore.getMaterial()) << "Wrong before voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelLeftBefore.getMaterial()) << "Wrong left before voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelRightBefore.getMaterial()) << "Wrong right before voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelLeftBehind.getMaterial()) << "Wrong left behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelRightBehind.getMaterial()) << "Wrong right behind voxel " << x << ":" << y << ":" << z;

						ASSERT_EQ(VoxelType::Generic, voxelAbove.getMaterial()) << "Wrong above voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelAboveLeft.getMaterial()) << "Wrong above left voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelAboveRight.getMaterial()) << "Wrong above right voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelAboveBefore.getMaterial()) << "Wrong above before voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelAboveBehind.getMaterial()) << "Wrong above behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelAboveLeftBefore.getMaterial()) << "Wrong above behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelAboveRightBefore.getMaterial()) << "Wrong above behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelAboveLeftBehind.getMaterial()) << "Wrong above behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelAboveRightBehind.getMaterial()) << "Wrong above behind voxel " << x << ":" << y << ":" << z;

						ASSERT_EQ(VoxelType::Air, voxelBelow.getMaterial()) << "Wrong below voxel " << x << ":" << y << ":" << z;
					}
					if (x == 1 && z == 1) {
						ASSERT_EQ(VoxelType::Generic, voxelLeft.getMaterial()) << "Wrong left voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelRight.getMaterial()) << "Wrong right voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelBehind.getMaterial()) << "Wrong behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelBefore.getMaterial()) << "Wrong before voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelLeftBefore.getMaterial()) << "Wrong left before voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelRightBefore.getMaterial()) << "Wrong right before voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelLeftBehind.getMaterial()) << "Wrong left behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelRightBehind.getMaterial()) << "Wrong right behind voxel " << x << ":" << y << ":" << z;

						ASSERT_EQ(VoxelType::Generic, voxelAbove.getMaterial()) << "Wrong above voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelAboveLeft.getMaterial()) << "Wrong above left voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelAboveRight.getMaterial()) << "Wrong above right voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelAboveBehind.getMaterial()) << "Wrong above behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelAboveBefore.getMaterial()) << "Wrong above before voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelAboveLeftBefore.getMaterial()) << "Wrong above behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelAboveRightBefore.getMaterial()) << "Wrong above behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelAboveLeftBehind.getMaterial()) << "Wrong above behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelAboveRightBehind.getMaterial()) << "Wrong above behind voxel " << x << ":" << y << ":" << z;

						ASSERT_EQ(VoxelType::Air, voxelBelow.getMaterial()) << "Wrong below voxel " << x << ":" << y << ":" << z;
					}
				} else if (y == 1) {
					if (x == 0 && z == 0) {
						ASSERT_EQ(VoxelType::Air, voxelLeft.getMaterial()) << "Wrong left voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelRight.getMaterial()) << "Wrong right voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelBehind.getMaterial()) << "Wrong behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelBefore.getMaterial()) << "Wrong before voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelLeftBefore.getMaterial()) << "Wrong left before voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelRightBefore.getMaterial()) << "Wrong right before voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelLeftBehind.getMaterial()) << "Wrong left behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelRightBehind.getMaterial()) << "Wrong right behind voxel " << x << ":" << y << ":" << z;

						ASSERT_EQ(VoxelType::Air, voxelAbove.getMaterial()) << "Wrong above voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelAboveLeft.getMaterial()) << "Wrong above left voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelAboveRight.getMaterial()) << "Wrong above right voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelAboveBefore.getMaterial()) << "Wrong above before voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelAboveBehind.getMaterial()) << "Wrong above behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelAboveLeftBefore.getMaterial()) << "Wrong above behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelAboveRightBefore.getMaterial()) << "Wrong above behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelAboveLeftBehind.getMaterial()) << "Wrong above behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelAboveRightBehind.getMaterial()) << "Wrong above behind voxel " << x << ":" << y << ":" << z;

						ASSERT_EQ(VoxelType::Generic, voxelBelow.getMaterial()) << "Wrong below voxel " << x << ":" << y << ":" << z;
					}
					if (x == 1 && z == 1) {
						ASSERT_EQ(VoxelType::Generic, voxelLeft.getMaterial()) << "Wrong left voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelRight.getMaterial()) << "Wrong right voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelBehind.getMaterial()) << "Wrong behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelBefore.getMaterial()) << "Wrong before voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelLeftBefore.getMaterial()) << "Wrong left before voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelRightBefore.getMaterial()) << "Wrong right before voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelLeftBehind.getMaterial()) << "Wrong left behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Generic, voxelRightBehind.getMaterial()) << "Wrong right behind voxel " << x << ":" << y << ":" << z;

						ASSERT_EQ(VoxelType::Generic, voxelAbove.getMaterial()) << "Wrong above voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelAboveLeft.getMaterial()) << "Wrong above left voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelAboveRight.getMaterial()) << "Wrong above right voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelAboveBehind.getMaterial()) << "Wrong above behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelAboveBefore.getMaterial()) << "Wrong above before voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelAboveLeftBefore.getMaterial()) << "Wrong above behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelAboveRightBefore.getMaterial()) << "Wrong above behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelAboveLeftBehind.getMaterial()) << "Wrong above behind voxel " << x << ":" << y << ":" << z;
						ASSERT_EQ(VoxelType::Air, voxelAboveRightBehind.getMaterial()) << "Wrong above behind voxel " << x << ":" << y << ":" << z;

						ASSERT_EQ(VoxelType::Generic, voxelBelow.getMaterial()) << "Wrong below voxel " << x << ":" << y << ":" << z;
					}
				} else if (y == 2) {
					// 25
					if (x == 1 && z == 1) {
						ASSERT_EQ(VoxelType::Generic, voxelCurrent.getMaterial()) << "Wrong voxel at coordinate " << x << ":" << y << ":" << z;
					}
				}

				volumeSampler.movePositiveX();
			}
		}
	}
}

TEST_F(RawVolumeTest, testRegionForFlagEmpty) {
	RawVolume v(Region(0, 9));
	const Region result = v.regionForFlag(FlagOutline);
	EXPECT_FALSE(result.isValid());
}

TEST_F(RawVolumeTest, testRegionForFlagNoMatch) {
	RawVolume v(Region(0, 9));
	v.setVoxel(5, 5, 5, createVoxel(VoxelType::Generic, 1));
	const Region result = v.regionForFlag(FlagOutline);
	EXPECT_FALSE(result.isValid());
}

TEST_F(RawVolumeTest, testRegionForFlagSingleVoxel) {
	RawVolume v(Region(0, 9));
	Voxel voxel = createVoxel(VoxelType::Generic, 1);
	voxel.setOutline();
	v.setVoxel(5, 5, 5, voxel);
	const Region result = v.regionForFlag(FlagOutline);
	ASSERT_TRUE(result.isValid());
	EXPECT_EQ(result.getLowerCorner(), math::Vec3i(5));
	EXPECT_EQ(result.getUpperCorner(), math::Vec3i(5));
}

TEST_F(RawVolumeTest, testRegionForFlagMultipleVoxels) {
	RawVolume v(Region(0, 9));
	Voxel voxel = createVoxel(VoxelType::Generic, 1);
	voxel.setOutline();
	v.setVoxel(2, 3, 4, voxel);
	v.setVoxel(7, 8, 6, voxel);
	const Region result = v.regionForFlag(FlagOutline);
	ASSERT_TRUE(result.isValid());
	EXPECT_EQ(result.getLowerCorner(), math::Vec3i(2, 3, 4));
	EXPECT_EQ(result.getUpperCorner(), math::Vec3i(7, 8, 6));
}

TEST_F(RawVolumeTest, testFillBehindPlanePreservesSliceAndSkipsEmpty) {
	const Region region(0, 7);
	RawVolume volume(region);
	const Voxel solid = createVoxel(VoxelType::Generic, 9);
	const Voxel nearer = createVoxel(VoxelType::Generic, 3);
	volume.setVoxel(2, 3, 0, solid);
	volume.setVoxel(1, 3, 2, nearer);
	Voxel out[8 * 8]{};
	const Voxel sliceVoxel = createVoxel(VoxelType::Generic, 7);
	out[3 * 8 + 2] = sliceVoxel;
	volume.fillBehindPlane(math::Axis::Z, 4, 0, 7, 0, 7, out);
	EXPECT_EQ(sliceVoxel, out[3 * 8 + 2]);
	EXPECT_EQ(nearer, out[3 * 8 + 1]);
	EXPECT_TRUE(isAir(out[0].getMaterial()));
	volume.fillBehindPlane(math::Axis::None, 4, 0, 7, 0, 7, out);
	EXPECT_EQ(nearer, out[3 * 8 + 1]);
}

TEST_F(RawVolumeTest, testValidReportsAllocationState) {
	RawVolume volume(Region(0, 7));
	ASSERT_TRUE(volume.valid());
	RawVolume moved(core::move(volume));
	EXPECT_TRUE(moved.valid());
	EXPECT_FALSE(volume.valid());
}

}
