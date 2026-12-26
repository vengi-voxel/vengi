/**
 * @file
 */

#include "voxelutil/VolumeRescaler.h"
#include "app/tests/AbstractTest.h"
#include "core/ScopedPtr.h"
#include "voxel/RawVolume.h"
#include "voxel/Region.h"
#include "voxel/Voxel.h"
#include "voxelutil/VolumeVisitor.h"
#include "math/Vec3i.h"
#include "math/Vec3f.h"

namespace voxelutil {

class VolumeRescalerTest : public app::AbstractTest {
protected:
	void testScaleUpFull(int lower, int upper) {
		voxel::RawVolume volume({lower, upper});
		auto func = [&](int x, int y, int z, const voxel::Voxel &voxel) {
			volume.setVoxel(x, y, z, voxel::createVoxel(voxel::VoxelType::Generic, 0));
		};
		const int n = voxelutil::visitVolumeParallel(volume, func, VisitAll());
		ASSERT_GT(n, 0);
		core::ScopedPtr<voxel::RawVolume> v(voxelutil::scaleUp(volume));
		ASSERT_TRUE(v);
		const voxel::Region scaledRegion = v->region();
		EXPECT_EQ(v->region().voxels(), n * 8);
		const math::Vec3i dims = scaledRegion.getDimensionsInVoxels();
		const math::Vec3i mins = scaledRegion.getLowerCorner();
		ASSERT_EQ(dims, volume.region().getDimensionsInVoxels() * 2);
		ASSERT_EQ(mins, volume.region().getLowerCorner());
		EXPECT_EQ(voxelutil::countVoxels(*v), n * 8) << "Expected " << n * 8 << " voxels, but got " << countVoxels(*v);
	}
};

TEST_F(VolumeRescalerTest, testPartialDownsampleMatchesFullVolume) {
	voxel::RawVolume src(voxel::Region(-17, -5, 3, 17, 22, 37));
	voxelutil::visitVolume(src, [&](int x, int y, int z, const voxel::Voxel &) {
		src.setVoxel(x, y, z, voxel::createVoxel(voxel::VoxelType::Generic, (uint8_t)(x + y + z)));
	}, voxelutil::VisitAll());
	for (int lod = 1; lod <= 3; ++lod) {
		const int step = 1 << lod;
		const math::Vec3i dims = (src.region().getDimensionsInVoxels() + (step - 1)) / step;
		voxel::RawVolume full(voxel::Region::fromSize(dims));
		voxel::RawVolume part(voxel::Region::fromSize(math::Vec3i(3)));
		downsampleOpaqueVolume(src, full, lod);
		downsampleOpaqueVolume(src, part, lod, (dims - 3) * step);
		voxelutil::visitVolume(part, [&](int x, int y, int z, const voxel::Voxel &v) {
			EXPECT_EQ(full.voxel(dims - 3 + math::Vec3i(x, y, z)), v);
		}, voxelutil::VisitAll());
	}
}

TEST_F(VolumeRescalerTest, testScaleUpEmpty) {
	voxel::RawVolume volume({-8, 8});
	core::ScopedPtr<voxel::RawVolume> v(voxelutil::scaleUp(volume));
	ASSERT_TRUE(v);
	const voxel::Region scaledRegion = v->region();
	const math::Vec3i dims = scaledRegion.getDimensionsInVoxels();
	const math::Vec3i mins = scaledRegion.getLowerCorner();
	ASSERT_EQ(dims, volume.region().getDimensionsInVoxels() * 2);
	ASSERT_EQ(mins, volume.region().getLowerCorner());
}

TEST_F(VolumeRescalerTest, testScaleUpFull) {
	testScaleUpFull(-8, 8);
	testScaleUpFull(7, 8);
}

TEST_F(VolumeRescalerTest, testScaleDown) {
	voxel::RawVolume volume({-8, 8});
	// Fill a solid 5x5x17 column
	for (int y = -8; y <= 8; ++y) {
		for (int x = -2; x <= 2; ++x) {
			for (int z = -2; z <= 2; ++z) {
				volume.setVoxel(x, y, z, voxel::createVoxel(voxel::VoxelType::Generic, y + 8));
			}
		}
	}
	palette::Palette pal;
	pal.nippon();
	ASSERT_EQ(5 * 5 * 17, voxelutil::countVoxels(volume));
	const voxel::Region &srcRegion = volume.region();
	const math::Vec3i &targetDimensionsHalf = (srcRegion.getDimensionsInVoxels() / 2) - 1;
	const voxel::Region destRegion(srcRegion.getLowerCorner(), srcRegion.getLowerCorner() + targetDimensionsHalf);
	voxel::RawVolume destVolume(destRegion);
	voxelutil::scaleDown(volume, pal, destVolume);
	const int voxelCount = voxelutil::countVoxels(destVolume);
	// The column should survive the downscale - with the adaptive threshold for thin surfaces
	// we expect more voxels to be preserved than with the old fixed threshold
	ASSERT_GT(voxelCount, 0) << "Downscaled volume should not be empty";
	// The downscaled volume can't have more voxels than the destination region
	ASSERT_LE(voxelCount, destRegion.voxels());

	// Test that a thin 1-voxel-thick wall survives the downscale
	voxel::RawVolume thinVolume({0, 7});
	for (int y = 0; y <= 7; ++y) {
		for (int z = 0; z <= 7; ++z) {
			thinVolume.setVoxel(3, y, z, voxel::createVoxel(voxel::VoxelType::Generic, 1));
		}
	}
	const voxel::Region &thinSrcRegion = thinVolume.region();
	const math::Vec3i &thinTargetDims = (thinSrcRegion.getDimensionsInVoxels() / 2) - 1;
	const voxel::Region thinDestRegion(thinSrcRegion.getLowerCorner(), thinSrcRegion.getLowerCorner() + thinTargetDims);
	voxel::RawVolume thinDestVolume(thinDestRegion);
	voxelutil::scaleDown(thinVolume, pal, thinDestVolume);
	const int thinVoxelCount = voxelutil::countVoxels(thinDestVolume);
	ASSERT_GT(thinVoxelCount, 0) << "Thin 1-voxel wall should survive the downscale";
}

TEST_F(VolumeRescalerTest, testScaleDownUniformColorPreserved) {
	// A solid cube of a single palette index should keep that index after downscale
	// (same-color fast path must not remap via getClosestMatch).
	voxel::RawVolume volume({0, 7});
	const uint8_t colorIdx = 42u;
	for (int z = 0; z <= 7; ++z) {
		for (int y = 0; y <= 7; ++y) {
			for (int x = 0; x <= 7; ++x) {
				volume.setVoxel(x, y, z, voxel::createVoxel(voxel::VoxelType::Generic, colorIdx));
			}
		}
	}
	palette::Palette pal;
	pal.nippon();
	const voxel::Region &srcRegion = volume.region();
	const math::Vec3i targetDims = (srcRegion.getDimensionsInVoxels() / 2) - 1;
	const voxel::Region destRegion(srcRegion.getLowerCorner(), srcRegion.getLowerCorner() + targetDims);
	voxel::RawVolume destVolume(destRegion);
	voxelutil::scaleDown(volume, pal, destVolume);
	ASSERT_GT(voxelutil::countVoxels(destVolume), 0);
	voxelutil::visitVolumeParallel(destVolume, [&](int, int, int, const voxel::Voxel &voxel) {
		if (!voxel::isAir(voxel.getMaterial())) {
			EXPECT_EQ(voxel.getColor(), colorIdx);
		}
	});
}

TEST_F(VolumeRescalerTest, testScaleDownSurfaceColorFromNeighborhood) {
	// Thin shell of a second color must still influence boundary colors in pass 2.
	voxel::RawVolume volume({0, 7});
	const uint8_t coreColor = 10u;
	const uint8_t shellColor = 200u;
	for (int z = 1; z <= 6; ++z) {
		for (int y = 1; y <= 6; ++y) {
			for (int x = 1; x <= 6; ++x) {
				volume.setVoxel(x, y, z, voxel::createVoxel(voxel::VoxelType::Generic, coreColor));
			}
		}
	}
	for (int z = 0; z <= 7; ++z) {
		for (int y = 0; y <= 7; ++y) {
			volume.setVoxel(0, y, z, voxel::createVoxel(voxel::VoxelType::Generic, shellColor));
			volume.setVoxel(7, y, z, voxel::createVoxel(voxel::VoxelType::Generic, shellColor));
		}
	}
	palette::Palette pal;
	pal.nippon();
	const voxel::Region &srcRegion = volume.region();
	const math::Vec3i targetDims = (srcRegion.getDimensionsInVoxels() / 2) - 1;
	const voxel::Region destRegion(srcRegion.getLowerCorner(), srcRegion.getLowerCorner() + targetDims);
	voxel::RawVolume destVolume(destRegion);
	voxelutil::scaleDown(volume, pal, destVolume);
	ASSERT_GT(voxelutil::countVoxels(destVolume), 0);
	bool sawShellish = false;
	voxelutil::visitVolume(destVolume, [&](int, int, int, const voxel::Voxel &voxel) {
		if (!voxel::isAir(voxel.getMaterial()) && voxel.getColor() != coreColor) {
			sawShellish = true;
		}
	});
	EXPECT_TRUE(sawShellish) << "Pass-2 neighborhood recolor should preserve shell tint on the boundary";
}

TEST_F(VolumeRescalerTest, testScaleVolumeDoubleSize) {
	voxel::RawVolume volume({0, 3});
	volume.setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	volume.setVoxel(1, 1, 1, voxel::createVoxel(voxel::VoxelType::Generic, 2));
	volume.setVoxel(2, 2, 2, voxel::createVoxel(voxel::VoxelType::Generic, 3));
	core::ScopedPtr<voxel::RawVolume> scaled(voxelutil::scaleVolume(&volume, math::Vec3f(2.0f)));
	ASSERT_TRUE(scaled);
	const voxel::Region &scaledRegion = scaled->region();
	const math::Vec3i dims = scaledRegion.getDimensionsInVoxels();
	// Source is 4x4x4 (0-3), scaled by 2 should be 8x8x8
	EXPECT_EQ(dims.x, 8);
	EXPECT_EQ(dims.y, 8);
	EXPECT_EQ(dims.z, 8);
	// Check that we have voxels at scaled positions
	EXPECT_FALSE(voxel::isAir(scaled->voxel(0, 0, 0).getMaterial()));
}

TEST_F(VolumeRescalerTest, testScaleVolumeHalfSize) {
	voxel::RawVolume volume({0, 7});
	// Fill a 2x2x2 cube to ensure we get at least one voxel after scaling down
	for (int z = 0; z < 2; ++z) {
		for (int y = 0; y < 2; ++y) {
			for (int x = 0; x < 2; ++x) {
				volume.setVoxel(x, y, z, voxel::createVoxel(voxel::VoxelType::Generic, 1));
			}
		}
	}
	core::ScopedPtr<voxel::RawVolume> scaled(voxelutil::scaleVolume(&volume, math::Vec3f(0.5f)));
	ASSERT_TRUE(scaled);
	const voxel::Region &scaledRegion = scaled->region();
	const math::Vec3i dims = scaledRegion.getDimensionsInVoxels();
	// Source is 8x8x8 (0-7), scaled by 0.5 should be 4x4x4
	EXPECT_EQ(dims.x, 4);
	EXPECT_EQ(dims.y, 4);
	EXPECT_EQ(dims.z, 4);
	const int voxelCount = voxelutil::countVoxels(*scaled);
	EXPECT_GT(voxelCount, 0);
}

TEST_F(VolumeRescalerTest, testScaleVolumeFractional) {
	voxel::RawVolume volume({0, 3});
	volume.setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	volume.setVoxel(1, 1, 1, voxel::createVoxel(voxel::VoxelType::Generic, 2));
	volume.setVoxel(2, 2, 2, voxel::createVoxel(voxel::VoxelType::Generic, 3));
	volume.setVoxel(3, 3, 3, voxel::createVoxel(voxel::VoxelType::Generic, 4));
	core::ScopedPtr<voxel::RawVolume> scaled(voxelutil::scaleVolume(&volume, math::Vec3f(1.5f)));
	ASSERT_TRUE(scaled);
	const voxel::Region &scaledRegion = scaled->region();
	const math::Vec3i dims = scaledRegion.getDimensionsInVoxels();
	EXPECT_EQ(dims.x, 6);
	EXPECT_EQ(dims.y, 6);
	EXPECT_EQ(dims.z, 6);
	const int voxelCount = voxelutil::countVoxels(*scaled);
	EXPECT_GT(voxelCount, 0);
}

TEST_F(VolumeRescalerTest, testScaleVolumeNonUniform) {
	voxel::RawVolume volume({0, 3});
	volume.setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	volume.setVoxel(1, 1, 1, voxel::createVoxel(voxel::VoxelType::Generic, 2));
	core::ScopedPtr<voxel::RawVolume> scaled(voxelutil::scaleVolume(&volume, math::Vec3f(2.0f, 1.0f, 0.5f)));
	ASSERT_TRUE(scaled);
	const voxel::Region &scaledRegion = scaled->region();
	const math::Vec3i dims = scaledRegion.getDimensionsInVoxels();
	// Source is 4x4x4 (0-3), scaled by (2, 1, 0.5) should give (8, 4, 2)
	EXPECT_EQ(dims.x, 8);
	EXPECT_EQ(dims.y, 4);
	EXPECT_EQ(dims.z, 2);
}

TEST_F(VolumeRescalerTest, testScaleVolumeEmpty) {
	voxel::RawVolume volume({0, 3});
	core::ScopedPtr<voxel::RawVolume> scaled(voxelutil::scaleVolume(&volume, math::Vec3f(2.0f)));
	ASSERT_TRUE(scaled);
	const int voxelCount = voxelutil::countVoxels(*scaled);
	EXPECT_EQ(voxelCount, 0);
}

TEST_F(VolumeRescalerTest, testScaleVolumeNull) {
	core::ScopedPtr<voxel::RawVolume> scaled(voxelutil::scaleVolume(nullptr, math::Vec3f(2.0f)));
	EXPECT_FALSE(scaled);
}

TEST_F(VolumeRescalerTest, testScaleVolumeWithCenterPivot) {
	// Volume from 0 to 3 (4x4x4), center pivot at (0.5, 0.5, 0.5)
	voxel::RawVolume volume({0, 3});
	// Place voxel at center
	volume.setVoxel(2, 2, 2, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	const math::Vec3f centerPivot(0.5f, 0.5f, 0.5f);
	core::ScopedPtr<voxel::RawVolume> scaled(voxelutil::scaleVolume(&volume, math::Vec3f(2.0f), centerPivot));
	ASSERT_TRUE(scaled);
	// With center pivot, the region should expand equally in all directions
	const voxel::Region &scaledRegion = scaled->region();
	const math::Vec3i dims = scaledRegion.getDimensionsInVoxels();
	// Source is 4x4x4, scaled by 2 with center pivot should give 8x8x8
	EXPECT_EQ(dims.x, 8);
	EXPECT_EQ(dims.y, 8);
	EXPECT_EQ(dims.z, 8);
	// The center should still have voxels
	const int voxelCount = voxelutil::countVoxels(*scaled);
	EXPECT_GT(voxelCount, 0);
}

TEST_F(VolumeRescalerTest, testScaleVolumeWithCornerPivot) {
	// Volume from 0 to 3 (4x4x4), corner pivot at (0, 0, 0)
	// The pivot is at the center of voxel (0,0,0), so scaling expands in all directions from there
	voxel::RawVolume volume({0, 3});
	volume.setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	const math::Vec3f cornerPivot(0.0f, 0.0f, 0.0f);
	core::ScopedPtr<voxel::RawVolume> scaled(voxelutil::scaleVolume(&volume, math::Vec3f(2.0f), cornerPivot));
	ASSERT_TRUE(scaled);
	// The region expands in all directions from the pivot point
	const voxel::Region &scaledRegion = scaled->region();
	const math::Vec3i dims = scaledRegion.getDimensionsInVoxels();
	EXPECT_EQ(dims.x, 8);
	EXPECT_EQ(dims.y, 8);
	EXPECT_EQ(dims.z, 8);
	// Voxel at origin should still have a voxel (scaled region includes origin)
	EXPECT_FALSE(voxel::isAir(scaled->voxel(0, 0, 0).getMaterial()));
}

TEST_F(VolumeRescalerTest, testScaleVolumePreservesVoxelCount) {
	// When scaling up by integer factor, voxel count should increase predictably
	voxel::RawVolume volume({0, 1});
	volume.setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	volume.setVoxel(1, 1, 1, voxel::createVoxel(voxel::VoxelType::Generic, 2));
	const int originalCount = voxelutil::countVoxels(volume);
	core::ScopedPtr<voxel::RawVolume> scaled(voxelutil::scaleVolume(&volume, math::Vec3f(2.0f)));
	ASSERT_TRUE(scaled);
	const int scaledCount = voxelutil::countVoxels(*scaled);
	// Each voxel should become approximately 8 voxels (2^3) when scaling by 2
	EXPECT_GE(scaledCount, originalCount);
}

TEST_F(VolumeRescalerTest, testScaleVolumeSparseInLargeEmptyVolume) {
	// Scattered solids in a large empty region must still appear after scale-up.
	// Exercises the solid-influence dest scan used for sparse volumes.
	voxel::RawVolume volume({0, 31});
	volume.setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	volume.setVoxel(15, 8, 4, voxel::createVoxel(voxel::VoxelType::Generic, 2));
	volume.setVoxel(30, 30, 30, voxel::createVoxel(voxel::VoxelType::Generic, 3));
	core::ScopedPtr<voxel::RawVolume> scaled(voxelutil::scaleVolume(&volume, math::Vec3f(2.0f)));
	ASSERT_TRUE(scaled);
	EXPECT_GT(voxelutil::countVoxels(*scaled), 0);
	EXPECT_FALSE(voxel::isAir(scaled->voxel(0, 0, 0).getMaterial()));
	// Gap-fill nearest may shift by a cell; require a solid near the mapped centers.
	auto hasSolidNear = [&](int x, int y, int z) {
		for (int dz = -1; dz <= 1; ++dz) {
			for (int dy = -1; dy <= 1; ++dy) {
				for (int dx = -1; dx <= 1; ++dx) {
					if (!voxel::isAir(scaled->voxel(x + dx, y + dy, z + dz).getMaterial())) {
						return true;
					}
				}
			}
		}
		return false;
	};
	EXPECT_TRUE(hasSolidNear(30, 16, 8));
	EXPECT_TRUE(hasSolidNear(60, 60, 60));
}

TEST_F(VolumeRescalerTest, testScaleVolumeNoGaps3x) {
	// A solid 4x4x4 cube scaled up 3x should have no gaps inside.
	// This verifies sampleNearest doesn't create checkerboard holes.
	voxel::RawVolume volume({0, 3});
	for (int z = 0; z <= 3; ++z) {
		for (int y = 0; y <= 3; ++y) {
			for (int x = 0; x <= 3; ++x) {
				volume.setVoxel(x, y, z, voxel::createVoxel(voxel::VoxelType::Generic, 1));
			}
		}
	}
	core::ScopedPtr<voxel::RawVolume> scaled(voxelutil::scaleVolume(&volume, math::Vec3f(3.0f)));
	ASSERT_TRUE(scaled);
	// Every interior dest voxel should be solid - no gaps
	const voxel::Region &region = scaled->region();
	int gapCount = 0;
	for (int z = region.getLowerZ() + 1; z < region.getUpperZ(); ++z) {
		for (int y = region.getLowerY() + 1; y < region.getUpperY(); ++y) {
			for (int x = region.getLowerX() + 1; x < region.getUpperX(); ++x) {
				if (voxel::isAir(scaled->voxel(x, y, z).getMaterial())) {
					++gapCount;
				}
			}
		}
	}
	EXPECT_EQ(0, gapCount) << "Found " << gapCount << " gaps in interior of 3x scaled solid cube";
}

TEST_F(VolumeRescalerTest, testScaleVolumeThinWallPreserved) {
	// A 1-voxel-thick wall scaled up 3x should produce a 3-voxel-thick wall with no gaps
	voxel::RawVolume volume({0, 7});
	for (int z = 0; z <= 7; ++z) {
		for (int y = 0; y <= 7; ++y) {
			volume.setVoxel(4, y, z, voxel::createVoxel(voxel::VoxelType::Generic, 1));
		}
	}
	core::ScopedPtr<voxel::RawVolume> scaled(voxelutil::scaleVolume(&volume, math::Vec3f(3.0f)));
	ASSERT_TRUE(scaled);
	// The wall at x=4 in source should map to 3 consecutive x values in dest
	// Check the center row for solid voxels
	const math::Vec3i center = scaled->region().getCenter();
	const int centerY = center.y;
	const int centerZ = center.z;
	int wallThickness = 0;
	for (int x = scaled->region().getLowerX(); x <= scaled->region().getUpperX(); ++x) {
		if (!voxel::isAir(scaled->voxel(x, centerY, centerZ).getMaterial())) {
			++wallThickness;
		}
	}
	EXPECT_GE(wallThickness, 3) << "Thin wall should be at least 3 voxels thick after 3x scale";
}

TEST_F(VolumeRescalerTest, testDownsampleOpaqueVolumeBasic) {
	voxel::RawVolume src({-4, 11});
	const voxel::Voxel v1 = voxel::createVoxel(voxel::VoxelType::Generic, 5);
	const voxel::Voxel v2 = voxel::createVoxel(voxel::VoxelType::Generic, 12);
	const voxel::Voxel t1 = voxel::createVoxel(voxel::VoxelType::Transparent, 3);
	const voxel::Voxel t2 = voxel::createVoxel(voxel::VoxelType::Transparent, 9);

	src.setVoxel(-4, -4, -4, v1); // rel (0, 0, 0)
	src.setVoxel(-3, -4, -4, t2); // rel (1, 0, 0) - transparent in same cell must not overwrite v1
	src.setVoxel(-1, 2, 7, v2);	  // rel (3, 6, 11)
	src.setVoxel(10, 10, 10, t1); // rel (14, 14, 14) - transparent must be skipped

	{
		voxel::RawVolume dst({0, 7});
		voxelutil::downsampleOpaqueVolume(src, dst, 1);
		EXPECT_EQ(2, voxelutil::countVoxels(dst));
		EXPECT_EQ(v1, dst.voxel(0, 0, 0));
		EXPECT_EQ(v2, dst.voxel(1, 3, 5));
		EXPECT_TRUE(voxel::isAir(dst.voxel(7, 7, 7).getMaterial()));
	}
	{
		voxel::RawVolume dst({0, 3});
		voxelutil::downsampleOpaqueVolume(src, dst, 2);
		EXPECT_EQ(2, voxelutil::countVoxels(dst));
		EXPECT_EQ(v1, dst.voxel(0, 0, 0));
		EXPECT_EQ(v2, dst.voxel(0, 1, 2));
		EXPECT_TRUE(voxel::isAir(dst.voxel(3, 3, 3).getMaterial()));
	}
	{
		voxel::RawVolume dst({0, 1});
		voxelutil::downsampleOpaqueVolume(src, dst, 3);
		EXPECT_EQ(2, voxelutil::countVoxels(dst));
		EXPECT_EQ(v1, dst.voxel(0, 0, 0));
		EXPECT_EQ(v2, dst.voxel(0, 0, 1));
		EXPECT_TRUE(voxel::isAir(dst.voxel(1, 1, 1).getMaterial()));
	}

	// Odd dimensions: partial trailing block at index 4 maps to cell 2 at LOD 1
	voxel::RawVolume oddSrc({0, 4});
	oddSrc.setVoxel(4, 4, 4, v1);
	oddSrc.setVoxel(0, 0, 0, t1);
	voxel::RawVolume oddDst({0, 2});
	voxelutil::downsampleOpaqueVolume(oddSrc, oddDst, 1);
	EXPECT_EQ(1, voxelutil::countVoxels(oddDst));
	EXPECT_EQ(v1, oddDst.voxel(2, 2, 2));
	EXPECT_TRUE(voxel::isAir(oddDst.voxel(0, 0, 0).getMaterial()));
}

TEST_F(VolumeRescalerTest, testDownsampleOpaqueVolumeParallelPath) {
	voxel::RawVolume src({0, 63});
	const voxel::Voxel v1 = voxel::createVoxel(voxel::VoxelType::Generic, 1);
	const voxel::Voxel v2 = voxel::createVoxel(voxel::VoxelType::Generic, 2);
	const voxel::Voxel v3 = voxel::createVoxel(voxel::VoxelType::Generic, 3);
	const voxel::Voxel t1 = voxel::createVoxel(voxel::VoxelType::Transparent, 4);

	src.setVoxel(0, 0, 0, v1);
	src.setVoxel(3, 5, 7, v2);
	src.setVoxel(63, 63, 63, v3);
	src.setVoxel(10, 10, 10, t1);

	voxel::RawVolume dst({0, 31});
	voxelutil::downsampleOpaqueVolume(src, dst, 1);
	EXPECT_EQ(3, voxelutil::countVoxels(dst));
	EXPECT_EQ(v1, dst.voxel(0, 0, 0));
	EXPECT_EQ(v2, dst.voxel(1, 2, 3));
	EXPECT_EQ(v3, dst.voxel(31, 31, 31));
	EXPECT_TRUE(voxel::isAir(dst.voxel(5, 5, 5).getMaterial()));
}

TEST_F(VolumeRescalerTest, testDownsampleOpaqueVolumeSparseAndDstOffset) {
	struct ScopedChunkThreshold {
		int prev;
		explicit ScopedChunkThreshold(int next) : prev(voxel::RawVolume::chunkedStorageThreshold()) {
			voxel::RawVolume::setChunkedStorageThreshold(next);
		}
		~ScopedChunkThreshold() {
			voxel::RawVolume::setChunkedStorageThreshold(prev);
		}
	} scopedThreshold(16);

	voxel::RawVolume src({-8, 15});
	ASSERT_TRUE(src.isSparse());
	ASSERT_EQ(nullptr, src.linearVoxels());

	const voxel::Voxel v1 = voxel::createVoxel(voxel::VoxelType::Generic, 7);
	const voxel::Voxel v2 = voxel::createVoxel(voxel::VoxelType::Generic, 19);
	const voxel::Voxel t1 = voxel::createVoxel(voxel::VoxelType::Transparent, 8);

	src.setVoxel(-8, -8, -8, v1); // rel (0, 0, 0) -> (0, 0, 0)
	src.setVoxel(-7, -8, -8, t1); // rel (1, 0, 0) -> same cell, transparent skipped
	src.setVoxel(-4, -4, -4, t1); // rel (4, 4, 4) -> (1, 1, 1), transparent skipped
	src.setVoxel(15, 7, -1, v2);  // rel (23, 15, 7) -> (5, 3, 1)

	voxel::RawVolume dst(voxel::Region(10, 20, 30, 15, 25, 35));
	voxelutil::downsampleOpaqueVolume(src, dst, 2);
	EXPECT_EQ(2, voxelutil::countVoxels(dst));
	EXPECT_EQ(v1, dst.voxel(10, 20, 30));
	EXPECT_EQ(v2, dst.voxel(15, 23, 31));
	EXPECT_TRUE(voxel::isAir(dst.voxel(11, 21, 31).getMaterial()));
}

TEST_F(VolumeRescalerTest, testDownsampleOpaqueVolumeEdgeCases) {
	voxel::RawVolume src({0, 7});
	const voxel::Voxel v1 = voxel::createVoxel(voxel::VoxelType::Generic, 4);
	const voxel::Voxel v2 = voxel::createVoxel(voxel::VoxelType::Generic, 5);
	src.setVoxel(1, 1, 1, v1);
	src.setVoxel(7, 7, 7, v2);

	{
		voxel::RawVolume dst({0, 3});
		voxelutil::downsampleOpaqueVolume(src, dst, -1);
		EXPECT_EQ(0, voxelutil::countVoxels(dst));
		voxelutil::downsampleOpaqueVolume(src, dst, 31);
		EXPECT_EQ(0, voxelutil::countVoxels(dst));
	}
	{
		// Smaller dst than ceil(srcDim / step) should safely downsample the overlapping prefix
		voxel::RawVolume smallDst({0, 1});
		voxelutil::downsampleOpaqueVolume(src, smallDst, 1);
		EXPECT_EQ(1, voxelutil::countVoxels(smallDst));
		EXPECT_EQ(v1, smallDst.voxel(0, 0, 0));
	}
}

} // namespace voxelutil
