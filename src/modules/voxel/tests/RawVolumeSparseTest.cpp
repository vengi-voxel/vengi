/**
 * @file
 */

#include "app/tests/AbstractTest.h"
#include "core/concurrent/Atomic.h"
#include "core/concurrent/Thread.h"
#include "voxel/RawVolume.h"
#include "voxel/RawVolumeMoveWrapper.h"
#include "voxel/RawVolumeWrapper.h"
#include "voxel/VolumeSamplerDispatch.h"
#include "voxel/VolumeSamplerUtil.h"
#include "voxel/VolumeTileDispatch.h"
#include "voxelutil/VolumeCropper.h"
#include "voxelutil/VolumeMerger.h"
#include "voxelutil/VolumeMover.h"
#include "voxelutil/VolumeVisitor.h"
#include <limits.h>
#include "math/Vec3i.h"

namespace voxel {

class RawVolumeSparseTest : public app::AbstractTest {
private:
	int _prevThreshold = 256;

protected:
	void SetUp() override {
		app::AbstractTest::SetUp();
		_prevThreshold = RawVolume::chunkedStorageThreshold();
	}

	void TearDown() override {
		RawVolume::setChunkedStorageThreshold(_prevThreshold);
		app::AbstractTest::TearDown();
	}
};

TEST_F(RawVolumeSparseTest, ReadPaddedRowsAcrossChunkBoundary) {
	RawVolume::setChunkedStorageThreshold(16);
	RawVolume volume(Region(0, 0, 0, 257, 31, 31));
	ASSERT_TRUE(volume.isSparse());
	volume.setVoxel(255, 0, 0, createVoxel(VoxelType::Generic, 1));
	volume.setVoxel(256, 0, 0, createVoxel(VoxelType::Transparent, 2));
	const Voxel padding = createVoxel(VoxelType::Generic, 3);
	Voxel data[6];
	volume.readRegion(Region(254, 0, 0, 259, 0, 0), data, padding);
	EXPECT_EQ(Voxel(), data[0]);
	EXPECT_EQ(volume.voxel(255, 0, 0), data[1]);
	EXPECT_EQ(volume.voxel(256, 0, 0), data[2]);
	EXPECT_EQ(Voxel(), data[3]);
	EXPECT_EQ(padding, data[4]);
	EXPECT_EQ(padding, data[5]);
	EXPECT_TRUE(volume.isSparse());
}

TEST_F(RawVolumeSparseTest, EmptyLargeVolumeMemoryFootprint) {
	RawVolume vol(Region(0, 0, 0, 511, 511, 511));
	ASSERT_TRUE(vol.valid());
	EXPECT_TRUE(vol.isSparse());
	EXPECT_FALSE(vol.isContiguous());
	EXPECT_EQ(vol.linearVoxels(), nullptr);
	// 512^3 dense would be 512 MiB; SparseChunk grid is 2x2x2 slots (< 4 KiB).
	EXPECT_LT(vol.allocatedBytes(), 4096u);
	EXPECT_TRUE(vol.isEmpty(vol.region()));
	EXPECT_TRUE(isAir(vol.voxel(0, 0, 0).getMaterial()));
	EXPECT_TRUE(isAir(vol.voxel(511, 511, 511).getMaterial()));
}

TEST_F(RawVolumeSparseTest, ScatteredVoxelsStayPackedAndCompact) {
	RawVolume vol(Region(-256, -256, -256, 255, 255, 255));
	ASSERT_TRUE(vol.isSparse());
	const Voxel v1 = createVoxel(VoxelType::Generic, 42);
	const Voxel v2 = createVoxel(VoxelType::Generic, 99, 5);
	// Place 512 scattered voxels across the 512^3 volume (1 per 32^3 region)
	int count = 0;
	for (int z = -256; z < 256; z += 64) {
		for (int y = -256; y < 256; y += 64) {
			for (int x = -256; x < 256; x += 64) {
				EXPECT_TRUE(vol.setVoxel(x, y, z, (count & 1) ? v1 : v2));
				++count;
			}
		}
	}
	EXPECT_EQ(count, 512);
	// Even with 512 scattered voxels across 8 256^3 chunks, memory is ~600 KiB (vs 512 MiB dense, ~64 MiB for 32^3 chunks)
	EXPECT_LT(vol.allocatedBytes(), 2u * 1024u * 1024u);
	EXPECT_FALSE(vol.isEmpty(vol.region()));

	int idx = 0;
	for (int z = -256; z < 256; z += 64) {
		for (int y = -256; y < 256; y += 64) {
			for (int x = -256; x < 256; x += 64) {
				EXPECT_EQ(vol.voxel(x, y, z), (idx & 1) ? v1 : v2);
				EXPECT_EQ(vol.voxel(x + 1, y, z), Voxel());
				++idx;
			}
		}
	}

	// Erasing all voxels releases chunk memory back to minimal directory size
	for (int z = -256; z < 256; z += 64) {
		for (int y = -256; y < 256; y += 64) {
			for (int x = -256; x < 256; x += 64) {
				Voxel erase;
				erase.setNormalReset();
				EXPECT_TRUE(vol.setVoxel(x, y, z, erase));
				EXPECT_TRUE(vol.setVoxel(x, y, z, Voxel()));
			}
		}
	}
	EXPECT_TRUE(vol.isEmpty(vol.region()));
	EXPECT_LT(vol.allocatedBytes(), 4096u);
}

TEST_F(RawVolumeSparseTest, HollowShellMemoryAndSolidBounds) {
	RawVolume vol(Region(-128, -128, -128, 127, 127, 127));
	ASSERT_TRUE(vol.isSparse());
	const Voxel solid = createVoxel(VoxelType::Generic, 7);
	for (int y = -100; y <= 100; ++y) {
		vol.setVoxelsRow(-100, y, -100, 201, solid);
		vol.setVoxelsRow(-100, y, 100, 201, solid);
	}
	// Two 201x201 faces = 80,802 voxels in a 64 MiB volume: SparseChunk packs 64-voxel face bricks!
	EXPECT_LT(vol.allocatedBytes(), 4u * 1024u * 1024u);

	math::Vec3i mins, maxs;
	ASSERT_TRUE(voxelutil::computeSolidBounds(&vol, mins, maxs));
	EXPECT_EQ(mins, math::Vec3i(-100, -100, -100));
	EXPECT_EQ(maxs, math::Vec3i(100, 100, 100));
	EXPECT_TRUE(vol.isSparse());
}

TEST_F(RawVolumeSparseTest, PackedToDensePromotionAndFillUniform) {
	RawVolume::setChunkedStorageThreshold(16);
	RawVolume vol(Region(0, 0, 0, 31, 31, 31));
	ASSERT_TRUE(vol.isSparse());

	// Fill an entire 8^3 brick (> PackedMaxVoxels = 64) to trigger dense promotion
	for (int z = 0; z < 8; ++z) {
		for (int y = 0; y < 8; ++y) {
			for (int x = 0; x < 8; ++x) {
				vol.setVoxel(x, y, z, createVoxel(VoxelType::Generic, (uint8_t)((x + y * 8 + z * 64) & 0xFF)));
			}
		}
	}
	for (int z = 0; z < 8; ++z) {
		for (int y = 0; y < 8; ++y) {
			for (int x = 0; x < 8; ++x) {
				EXPECT_EQ(vol.voxel(x, y, z).getColor(), (uint8_t)((x + y * 8 + z * 64) & 0xFF));
			}
		}
	}

	// Uniform fill releases all bricks and keeps memory tiny
	const Voxel filled = createVoxel(VoxelType::Generic, 13);
	vol.fill(filled);
	EXPECT_LT(vol.allocatedBytes(), 1024u);
	EXPECT_EQ(vol.voxel(0, 0, 0), filled);
	EXPECT_EQ(vol.voxel(31, 31, 31), filled);

	// Carve a single cell inside uniform-filled volume
	EXPECT_TRUE(vol.setVoxel(5, 6, 7, Voxel()));
	EXPECT_EQ(vol.voxel(5, 6, 7), Voxel());
	EXPECT_EQ(vol.voxel(5, 6, 8), filled);

	// Restore cell to default value releases brick back
	EXPECT_TRUE(vol.setVoxel(5, 6, 7, filled));
	EXPECT_EQ(vol.voxel(5, 6, 7), filled);
}

TEST_F(RawVolumeSparseTest, NormalMergeAndAirMetadataSemantics) {
	RawVolume::setChunkedStorageThreshold(8);
	RawVolume sparse(Region(0, 0, 0, 15, 15, 15));
	RawVolume::setChunkedStorageThreshold(256);
	RawVolume dense(Region(0, 0, 0, 15, 15, 15));
	ASSERT_TRUE(sparse.isSparse());
	ASSERT_TRUE(dense.isContiguous());

	const Voxel withNormal = createVoxel(VoxelType::Generic, 5, 12);
	EXPECT_EQ(sparse.setVoxel(3, 4, 5, withNormal), dense.setVoxel(3, 4, 5, withNormal));
	const Voxel paint = createVoxel(VoxelType::Generic, 9);
	ASSERT_TRUE(sparse.setVoxel(3, 4, 5, paint));
	ASSERT_TRUE(dense.setVoxel(3, 4, 5, paint));
	EXPECT_EQ(12, sparse.voxel(3, 4, 5).getNormal());
	EXPECT_EQ(12, dense.voxel(3, 4, 5).getNormal());
	EXPECT_EQ(sparse.setVoxel(3, 4, 5, Voxel()), dense.setVoxel(3, 4, 5, Voxel()));
	EXPECT_EQ(sparse.voxel(3, 4, 5), dense.voxel(3, 4, 5));
	EXPECT_EQ(Voxel(), sparse.voxel(3, 4, 5));
	EXPECT_TRUE(sparse.isEmpty(sparse.region()));
	EXPECT_TRUE(dense.isEmpty(dense.region()));
	EXPECT_TRUE(sparse.equals(dense));
	EXPECT_TRUE(dense.equals(sparse));

	// Flagged air cell
	sparse.setFlags(Region(1, 1, 1, 2, 2, 2), FlagOutline);
	dense.setFlags(Region(1, 1, 1, 2, 2, 2), FlagOutline);
	EXPECT_TRUE(sparse.equals(dense));
	EXPECT_EQ(sparse.regionForFlag(FlagOutline), dense.regionForFlag(FlagOutline));
	EXPECT_TRUE(sparse.hasFlags(Region(1, 1, 1, 2, 2, 2), FlagOutline));
	sparse.toggleFlags(Region(1, 1, 1, 2, 2, 2), FlagOutline);
	dense.toggleFlags(Region(1, 1, 1, 2, 2, 2), FlagOutline);
	EXPECT_FALSE(sparse.hasFlags(Region(1, 1, 1, 2, 2, 2), FlagOutline));
	EXPECT_TRUE(sparse.equals(dense));
}

TEST_F(RawVolumeSparseTest, SamplerTraversalAndPeeksAcrossBrickAndChunkBoundaries) {
	RawVolume::setChunkedStorageThreshold(16);
	// Span across 256 boundary (2 chunks) and multiple 8^3 bricks
	RawVolume vol(Region(-10, -10, -10, 260, 20, 20));
	ASSERT_TRUE(vol.isSparse());
	const Voxel border = createVoxel(VoxelType::Generic, 200);
	vol.setBorderValue(border);

	for (int x = -10; x <= 260; x += 3) {
		vol.setVoxel(x, 0, 0, createVoxel(VoxelType::Generic, (uint8_t)(x & 0x7F) + 1));
	}
	// Dense brick around x=240..247
	for (int z = -2; z <= 5; ++z) {
		for (int y = -2; y <= 5; ++y) {
			for (int x = 240; x <= 247; ++x) {
				vol.setVoxel(x, y, z, createVoxel(VoxelType::Generic, (uint8_t)((x + y + z) & 0x7F) + 1));
			}
		}
	}

	RawVolume::Sampler s(vol);
	ASSERT_TRUE(s.setPosition(-10, 0, 0));
	for (int x = -10; x <= 260; ++x) {
		EXPECT_EQ(s.voxel(), vol.voxel(x, 0, 0)) << "at x=" << x;
		EXPECT_EQ(s.peekVoxel1nx0py0pz(), vol.voxel(x - 1, 0, 0)) << "peek -x at x=" << x;
		EXPECT_EQ(s.peekVoxel1px0py0pz(), vol.voxel(x + 1, 0, 0)) << "peek +x at x=" << x;
		EXPECT_EQ(s.peekVoxel0px1py0pz(), vol.voxel(x, 1, 0)) << "peek +y at x=" << x;
		EXPECT_EQ(s.peekVoxel0px0py1pz(), vol.voxel(x, 0, 1)) << "peek +z at x=" << x;
		s.movePositiveX();
	}
	EXPECT_FALSE(s.currentPositionValid());
	EXPECT_EQ(s.voxel(), border);
}

TEST_F(RawVolumeSparseTest, SamplerRefreshesAfterBrickAllocationAndRelease) {
	RawVolume::setChunkedStorageThreshold(16);
	RawVolume vol(Region(0, 15));
	ASSERT_TRUE(vol.isSparse());

	RawVolume::Sampler sampler(vol);
	ASSERT_TRUE(sampler.setPosition(0, 0, 0));
	EXPECT_TRUE(isAir(sampler.voxel().getMaterial()));

	const Voxel solid = createVoxel(VoxelType::Generic, 7);
	ASSERT_TRUE(vol.setVoxel(0, 0, 0, solid));
	EXPECT_EQ(sampler.voxel(), solid);

	ASSERT_TRUE(vol.setVoxel(0, 0, 0, Voxel()));
	EXPECT_TRUE(isAir(sampler.voxel().getMaterial()));
}

TEST_F(RawVolumeSparseTest, MoveCopyAndMaterialize) {
	RawVolume::setChunkedStorageThreshold(16);
	RawVolume sparse(Region(-8, -8, -8, 23, 23, 23));
	RawVolume::setChunkedStorageThreshold(256);
	RawVolume dense(Region(-8, -8, -8, 23, 23, 23));
	ASSERT_TRUE(sparse.isSparse());
	ASSERT_TRUE(dense.isContiguous());

	for (int i = -8; i <= 23; ++i) {
		const Voxel v = createVoxel(VoxelType::Generic, (uint8_t)(i + 20));
		sparse.setVoxel(i, (i * 3) & 15, -8 + ((i * 5) & 31), v);
		dense.setVoxel(i, (i * 3) & 15, -8 + ((i * 5) & 31), v);
	}
	EXPECT_TRUE(sparse.equals(dense));

	// Copy constructor preserves sparsity
	RawVolume sparseCopy(sparse);
	EXPECT_TRUE(sparseCopy.isSparse());
	EXPECT_TRUE(sparseCopy.equals(dense));

	// Cyclic move matches dense exactly
	ASSERT_TRUE(sparse.move({5, -3, 11}));
	ASSERT_TRUE(dense.move({5, -3, 11}));
	EXPECT_TRUE(sparse.isSparse());
	EXPECT_TRUE(sparse.equals(dense));

	// Materialize via voxels() switches cleanly to dense with identical data
	Voxel *raw = sparse.voxels();
	ASSERT_NE(raw, nullptr);
	EXPECT_TRUE(sparse.isContiguous());
	EXPECT_FALSE(sparse.isSparse());
	EXPECT_TRUE(sparse.equals(dense));
}

TEST_F(RawVolumeSparseTest, CoordinateLimitsAndConcurrentWritesReads) {
	RawVolume::setChunkedStorageThreshold(2);
	for (int origin : {INT_MIN, 0, INT_MAX - 2}) {
		RawVolume vol(Region(origin, origin + 2));
		ASSERT_TRUE(vol.isSparse());
		const Voxel v = createVoxel(VoxelType::Generic, 11);
		vol.fill(v);
		EXPECT_EQ(vol.voxel(origin, origin, origin), v);
		EXPECT_EQ(vol.voxel(origin + 2, origin + 2, origin + 2), v);
		vol.setFlags(Region(origin + 1, origin + 2), FlagOutline);
		EXPECT_EQ(vol.regionForFlag(FlagOutline), Region(origin + 1, origin + 2));
		vol.clear();
		EXPECT_TRUE(vol.isEmpty(vol.region()));
	}

	// Concurrent writes across threads + concurrent reads
	RawVolume::setChunkedStorageThreshold(16);
	RawVolume vol(Region(0, 0, 0, 63, 63, 63));
	ASSERT_TRUE(vol.isSparse());
	core::Thread writers[4];
	for (int t = 0; t < 4; ++t) {
		writers[t] = core::Thread(
			[&vol, t]() {
				const Voxel v = createVoxel(VoxelType::Generic, (uint8_t)(t + 1));
				for (int z = t * 16; z < (t + 1) * 16; ++z) {
					for (int y = 0; y < 64; y += 2) {
						vol.setVoxel(y, y, z, v);
					}
				}
			},
			"sparse-writer");
	}
	for (auto &th : writers) {
		th.join();
	}

	core::AtomicInt mismatches{0};
	core::Thread readers[4];
	for (int t = 0; t < 4; ++t) {
		readers[t] = core::Thread(
			[&vol, &mismatches]() {
				RawVolume::Sampler s(vol);
				for (int z = 0; z < 64; ++z) {
					const uint8_t expectedColor = (uint8_t)(z / 16 + 1);
					for (int y = 0; y < 64; y += 2) {
						s.setPosition(y, y, z);
						if (s.voxel().getColor() != expectedColor) {
							mismatches.increment(1);
						}
					}
				}
			},
			"sparse-reader");
	}
	for (auto &th : readers) {
		th.join();
	}
	EXPECT_EQ((int)mismatches, 0);
}

TEST_F(RawVolumeSparseTest, ParallelTileDispatchMergeMoveAndCopyMatchDense) {
	RawVolume::setChunkedStorageThreshold(16);
	RawVolume sparseSrc(Region(-16, -16, -16, 47, 47, 47));
	RawVolume sparseDst(Region(-16, -16, -16, 47, 47, 47));
	RawVolume::setChunkedStorageThreshold(256);
	RawVolume denseSrc(Region(-16, -16, -16, 47, 47, 47));
	RawVolume denseDst(Region(-16, -16, -16, 47, 47, 47));
	ASSERT_TRUE(sparseSrc.isSparse());
	ASSERT_TRUE(sparseDst.isSparse());
	ASSERT_TRUE(denseSrc.isContiguous());
	ASSERT_TRUE(denseDst.isContiguous());

	// Populate a mix of packed bricks (hollow shell) and a dense 10x10x10 cube
	for (int z = -10; z <= 30; ++z) {
		for (int y = -10; y <= 30; ++y) {
			for (int x = -10; x <= 30; ++x) {
				const bool onShell = (x == -10 || x == 30 || y == -10 || y == 30 || z == -10 || z == 30);
				const bool inCube = (x >= 0 && x < 10 && y >= 0 && y < 10 && z >= 0 && z < 10);
				if (onShell || inCube) {
					const Voxel v = createVoxel(VoxelType::Generic, (uint8_t)(((x + y * 3 + z * 7) & 0x7F) + 1));
					sparseSrc.setVoxel(x, y, z, v);
					denseSrc.setVoxel(x, y, z, v);
				}
			}
		}
	}
	// Pre-seed destination with a few voxels outside and inside the source to exercise both empty and non-empty tiles
	const Voxel pre = createVoxel(VoxelType::Generic, 250);
	sparseDst.setVoxel(-15, -15, -15, pre);
	denseDst.setVoxel(-15, -15, -15, pre);
	sparseDst.setVoxel(2, 2, 2, pre);
	denseDst.setVoxel(2, 2, 2, pre);

	// 1. mergeVolumes (aligned sparse-to-sparse fast path + non-empty target merge)
	const int sparseMerged = voxelutil::mergeVolumes(&sparseDst, &sparseSrc, sparseDst.region(), sparseSrc.region());
	const int denseMerged = voxelutil::mergeVolumes(&denseDst, &denseSrc, denseDst.region(), denseSrc.region());
	EXPECT_EQ(sparseMerged, denseMerged);
	EXPECT_TRUE(sparseDst.equals(denseDst));
	EXPECT_TRUE(sparseDst.isSparse());

	// 1b. mergeVolumes with palette remapping
	palette::Palette srcPal;
	palette::Palette dstPal;
	srcPal.nippon();
	dstPal.minecraft();
	RawVolume::setChunkedStorageThreshold(16);
	RawVolume sparseRemapped(Region(-16, -16, -16, 47, 47, 47));
	RawVolume::setChunkedStorageThreshold(256);
	RawVolume denseRemapped(Region(-16, -16, -16, 47, 47, 47));
	const int sparsePalMerged =
		voxelutil::mergeVolumes(&sparseRemapped, dstPal, &sparseSrc, srcPal, sparseRemapped.region(), sparseSrc.region());
	const int densePalMerged =
		voxelutil::mergeVolumes(&denseRemapped, dstPal, &denseSrc, srcPal, denseRemapped.region(), denseSrc.region());
	EXPECT_EQ(sparsePalMerged, densePalMerged);
	EXPECT_TRUE(sparseRemapped.equals(denseRemapped));
	EXPECT_TRUE(sparseRemapped.isSparse());

	// 2. moveVolume with non-brick-aligned offset
	RawVolume::setChunkedStorageThreshold(16);
	RawVolume sparseMoved(Region(-16, -16, -16, 47, 47, 47));
	RawVolume::setChunkedStorageThreshold(256);
	RawVolume denseMoved(Region(-16, -16, -16, 47, 47, 47));
	voxelutil::moveVolume(&sparseMoved, &sparseSrc, math::Vec3i(5, 3, 7));
	voxelutil::moveVolume(&denseMoved, &denseSrc, math::Vec3i(5, 3, 7));
	EXPECT_TRUE(sparseMoved.equals(denseMoved));
	EXPECT_TRUE(sparseMoved.isSparse());

	// 3. Large cyclic move (>4096 voxels -> exercises parallel brick-span move path)
	ASSERT_TRUE(sparseDst.move({7, -5, 13}));
	ASSERT_TRUE(denseDst.move({7, -5, 13}));
	EXPECT_TRUE(sparseDst.equals(denseDst));
	EXPECT_TRUE(sparseDst.isSparse());

	// 4. Parallel sparse copyInto
	RawVolume::setChunkedStorageThreshold(16);
	RawVolume sparseCopy(Region(-16, -16, -16, 47, 47, 47));
	ASSERT_TRUE(sparseCopy.copyInto(sparseDst, Region(-12, -12, -12, 35, 35, 35)));
	RawVolume::setChunkedStorageThreshold(256);
	RawVolume denseCopy(Region(-16, -16, -16, 47, 47, 47));
	ASSERT_TRUE(denseCopy.copyInto(denseDst, Region(-12, -12, -12, 35, 35, 35)));
	EXPECT_TRUE(sparseCopy.equals(denseCopy));
	EXPECT_TRUE(sparseCopy.isSparse());
}

TEST_F(RawVolumeSparseTest, SolidMergeSkipsFlaggedAir) {
	RawVolume::setChunkedStorageThreshold(8);
	const Region region(0, 7);
	RawVolume src(region);
	RawVolume dst(region);
	ASSERT_TRUE(src.isSparse());
	ASSERT_TRUE(dst.isSparse());

	const Voxel solid = createVoxel(VoxelType::Generic, 5, 12);
	ASSERT_TRUE(src.setVoxel(0, 0, 0, solid));
	ASSERT_TRUE(src.setVoxel(0, 0, 0, Voxel(VoxelType::Air, 0, 0, FlagOutline)));
	ASSERT_EQ(NO_NORMAL, src.voxel(0, 0, 0).getNormal());
	ASSERT_TRUE(dst.setVoxel(0, 0, 0, solid));
	ASSERT_TRUE(src.setVoxel(1, 0, 0, solid));

	EXPECT_EQ(1, voxelutil::mergeVolumes(&dst, &src, region, region));
	EXPECT_EQ(solid, dst.voxel(0, 0, 0));
	EXPECT_EQ(solid, dst.voxel(1, 0, 0));
}

TEST_F(RawVolumeSparseTest, PartialCopyPreservesSparseDefaultAirMetadata) {
	RawVolume::setChunkedStorageThreshold(8);
	RawVolume src(Region(0, 7));
	RawVolume dst(Region(0, 7));
	ASSERT_TRUE(src.isSparse());
	ASSERT_TRUE(dst.isSparse());

	const Voxel taggedAir = createVoxel(VoxelType::Air, 0, 0, FlagOutline);
	src.fill(taggedAir);
	ASSERT_TRUE(dst.copyInto(src, Region(0, 1)));
	EXPECT_EQ(taggedAir, dst.voxel(0, 0, 0));
	EXPECT_EQ(taggedAir, dst.voxel(1, 1, 1));
	EXPECT_EQ(Voxel(), dst.voxel(2, 2, 2));
}

TEST_F(RawVolumeSparseTest, OccupancyGuidedVisitorAndInPlaceParallelMatchDense) {
	RawVolume::setChunkedStorageThreshold(16);
	RawVolume sparse(Region(-16, -16, -16, 47, 47, 47));
	RawVolume::setChunkedStorageThreshold(256);
	RawVolume dense(Region(-16, -16, -16, 47, 47, 47));
	ASSERT_TRUE(sparse.isSparse());
	ASSERT_TRUE(dense.isContiguous());

	// Mix of packed bricks (shell) and a dense 12x12x12 cube spanning brick boundaries
	for (int z = -10; z <= 30; ++z) {
		for (int y = -10; y <= 30; ++y) {
			for (int x = -10; x <= 30; ++x) {
				const bool onShell = (x == -10 || x == 30 || y == -10 || y == 30 || z == -10 || z == 30);
				const bool inCube = (x >= -2 && x < 10 && y >= -2 && y < 10 && z >= -2 && z < 10);
				if (onShell || inCube) {
					const Voxel v = createVoxel(VoxelType::Generic, (uint8_t)(((x + y * 3 + z * 7) & 0x3F) + 1));
					sparse.setVoxel(x, y, z, v);
					dense.setVoxel(x, y, z, v);
				}
			}
		}
	}

	// 1. Full region countVoxels & ZYX visitVolume exact order match
	EXPECT_EQ(voxelutil::countVoxels(sparse), voxelutil::countVoxels(dense));
	core::DynamicArray<math::Vec3i> sparseOrder;
	core::DynamicArray<math::Vec3i> denseOrder;
	voxelutil::visitVolume(sparse, [&](int x, int y, int z, const Voxel &) { sparseOrder.push_back({x, y, z}); });
	voxelutil::visitVolume(dense, [&](int x, int y, int z, const Voxel &) { denseOrder.push_back({x, y, z}); });
	ASSERT_EQ(sparseOrder.size(), denseOrder.size());
	for (size_t i = 0; i < sparseOrder.size(); ++i) {
		ASSERT_EQ(sparseOrder[i], denseOrder[i]) << "full ZYX mismatch at index " << i;
	}

	// 2. Clipped sub-region (cuts bricks on all 6 faces): ZYX, VisitVoxelColor, VisitVisible, countVoxels, parallel sum
	const Region sub(-5, -3, -7, 25, 19, 27);
	sparseOrder.clear();
	denseOrder.clear();
	voxelutil::visitVolume(sparse, sub, [&](int x, int y, int z, const Voxel &) { sparseOrder.push_back({x, y, z}); });
	voxelutil::visitVolume(dense, sub, [&](int x, int y, int z, const Voxel &) { denseOrder.push_back({x, y, z}); });
	ASSERT_EQ(sparseOrder.size(), denseOrder.size());
	for (size_t i = 0; i < sparseOrder.size(); ++i) {
		ASSERT_EQ(sparseOrder[i], denseOrder[i]) << "sub-region ZYX mismatch at index " << i;
	}
	EXPECT_EQ(voxelutil::visitVolumeParallel(sparse, sub, voxelutil::EmptyVisitor(), voxelutil::VisitSolid()),
			  voxelutil::visitVolumeParallel(dense, sub, voxelutil::EmptyVisitor(), voxelutil::VisitSolid()));
	EXPECT_EQ(voxelutil::visitVolumeParallel(sparse, sub, voxelutil::EmptyVisitor(), voxelutil::VisitVoxelColor(5)),
			  voxelutil::visitVolumeParallel(dense, sub, voxelutil::EmptyVisitor(), voxelutil::VisitVoxelColor(5)));
	EXPECT_EQ(voxelutil::visitVolumeParallel(sparse, sub, voxelutil::EmptyVisitor(), voxelutil::VisitVisible()),
			  voxelutil::visitVolumeParallel(dense, sub, voxelutil::EmptyVisitor(), voxelutil::VisitVisible()));

	// 3. Bool-returning early-break visitor in ZYX order
	sparseOrder.clear();
	denseOrder.clear();
	voxelutil::visitVolume(sparse, sub, [&](int x, int y, int z, const Voxel &) {
		sparseOrder.push_back({x, y, z});
		return true;
	});
	voxelutil::visitVolume(dense, sub, [&](int x, int y, int z, const Voxel &) {
		denseOrder.push_back({x, y, z});
		return true;
	});
	ASSERT_EQ(sparseOrder.size(), denseOrder.size());
	for (size_t i = 0; i < sparseOrder.size(); ++i) {
		ASSERT_EQ(sparseOrder[i], denseOrder[i]) << "early-break ZYX mismatch at index " << i;
	}

	// 4. forEachOccupiedVoxelParallel on clipped sub-region and full region
	voxel::forEachOccupiedVoxelParallel(sparse, sub, [](int, int, int, Voxel &v) {
		v.setColor((uint8_t)((v.getColor() + 3u) & 0xFFu));
	});
	voxel::forEachOccupiedVoxelParallel(dense, sub, [](int, int, int, Voxel &v) {
		v.setColor((uint8_t)((v.getColor() + 3u) & 0xFFu));
	});
	EXPECT_TRUE(sparse.equals(dense));

	voxel::forEachOccupiedVoxelParallel(sparse, sparse.region(), [](int, int, int, Voxel &v) {
		v.setColor((uint8_t)(v.getColor() ^ 1u));
	});
	voxel::forEachOccupiedVoxelParallel(dense, dense.region(), [](int, int, int, Voxel &v) {
		v.setColor((uint8_t)(v.getColor() ^ 1u));
	});
	EXPECT_TRUE(sparse.equals(dense));
	EXPECT_TRUE(sparse.isSparse());
}

} // namespace voxel
