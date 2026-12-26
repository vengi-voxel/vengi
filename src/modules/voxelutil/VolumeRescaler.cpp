/**
 * @file
 */

#include "VolumeRescaler.h"
#include "app/App.h"
#include "app/ForParallel.h"
#include "core/ProgressScope.h"
#include "voxel/VolumeSamplerUtil.h"
#include "math/Vec3i.h"
#include "math/Vec3f.h"

namespace voxelutil {

[[nodiscard]] voxel::RawVolume *scaleUp(const voxel::RawVolume &sourceVolume) {
	const voxel::Region srcRegion = sourceVolume.region();
	const math::Vec3i &targetDimensions = srcRegion.getDimensionsInVoxels() * 2 - 1;
	const voxel::Region destRegion(srcRegion.getLowerCorner(), srcRegion.getLowerCorner() + targetDimensions);
	if (!app::App::getInstance()->hasEnoughMemory(voxel::RawVolume::size(destRegion))) {
		return nullptr;
	}

	static const math::Vec3i directions[8] = {math::Vec3i(0, 0, 0), math::Vec3i(1, 0, 0), math::Vec3i(0, 1, 0),
											 math::Vec3i(1, 1, 0), math::Vec3i(0, 0, 1), math::Vec3i(1, 0, 1),
											 math::Vec3i(0, 1, 1), math::Vec3i(1, 1, 1)};

	voxel::RawVolume *destVolume = new voxel::RawVolume(destRegion);
	const int depth = srcRegion.getDepthInVoxels();
	core::ParallelProgress progress(depth);
	app::for_parallel(0, depth, [&sourceVolume, destVolume, &progress](int start, int end) {
		voxel::RawVolume::Sampler sourceSampler(sourceVolume);
		const math::Vec3i &dim = sourceVolume.region().getDimensionsInVoxels();
		const math::Vec3i &mins = sourceVolume.region().getLowerCorner();
		sourceSampler.setPosition(mins.x, mins.y, mins.z + start);
		for (int32_t z = start; z < end; ++z) {
			voxel::RawVolume::Sampler sourceSampler2 = sourceSampler;
			for (int32_t y = 0; y < dim.y; ++y) {
				voxel::RawVolume::Sampler sourceSampler3 = sourceSampler2;
				for (int32_t x = 0; x < dim.x; ++x) {
					const voxel::Voxel &voxel = sourceSampler3.voxel();
					const math::Vec3i targetPos(mins.x + x * 2, mins.y + y * 2, mins.z + z * 2);
					for (int i = 0; i < 8; ++i) {
						destVolume->setVoxel(targetPos + directions[i], voxel);
					}
					sourceSampler3.movePositiveX();
				}
				sourceSampler2.movePositiveY();
			}
			sourceSampler.movePositiveZ();
		}
		progress.add(end - start);
	});
	return destVolume;
}

[[nodiscard]] voxel::RawVolume *scaleVolume(const voxel::RawVolume *srcVolume, const math::Vec3f &scale,
										   const math::Vec3f &normalizedPivot, voxel::VoxelSampling sampling) {
	if (srcVolume == nullptr) {
		return nullptr;
	}

	const voxel::Region &srcRegion = srcVolume->region();
	const math::Vec3f srcDims(srcRegion.getDimensionsInVoxels());
	const math::Vec3f srcMinsF(srcRegion.getLowerCorner());

	// Compute the pivot point in source space
	const math::Vec3f srcPivot = srcMinsF + normalizedPivot * srcDims;

	// Use 0.5 offsets to represent voxel extents (each voxel is centered at its integer coordinate)
	// This is consistent with Region::rotate
	const math::Vec3f srcMinsEdge = srcMinsF - 0.5f;
	const math::Vec3f srcMaxsEdge = math::Vec3f(srcRegion.getUpperCorner()) + 0.5f;

	// Scale the edges relative to the pivot
	const math::Vec3f destMinsEdge = srcPivot + (srcMinsEdge - srcPivot) * scale;
	const math::Vec3f destMaxsEdge = srcPivot + (srcMaxsEdge - srcPivot) * scale;

	// Convert back to integer voxel coordinates
	const math::Vec3i destMins(math::floor(math::min(destMinsEdge, destMaxsEdge) + 0.5f));
	const math::Vec3i destMaxs(math::Vec3i(math::floor(math::max(destMinsEdge, destMaxsEdge) + 0.5f)) - 1);

	const voxel::Region destRegion(destMins, destMaxs);
	if (!app::App::getInstance()->hasEnoughMemory(voxel::RawVolume::size(destRegion))) {
		return nullptr;
	}

	voxel::RawVolume *destVolume = new voxel::RawVolume(destRegion);

	// Inverse scale for backward mapping
	const math::Vec3f invScale = math::Vec3f(1.0f) / scale;

	// Backward mapping: iterate over destination and sample from source
	// For scaling around pivot: srcPos = pivot + (destPos - pivot) * invScale
	const int destDepth = destMaxs.z + 1 - destMins.z;
	core::ParallelProgress progress(destDepth);
	app::for_parallel(destMins.z, destMaxs.z + 1, [&](int start, int end) {
		for (int32_t z = start; z < end; ++z) {
			for (int32_t y = destMins.y; y <= destMaxs.y; ++y) {
				for (int32_t x = destMins.x; x <= destMaxs.x; ++x) {
					// Transform destination coordinate back to source space relative to pivot
					const math::Vec3f destPos(x, y, z);
					const math::Vec3f srcPos = srcPivot + (destPos - srcPivot) * invScale;

					voxel::RawVolume::Sampler srcSampler(srcVolume);
					voxel::Voxel voxel = voxel::sampleVoxel(srcSampler, sampling, srcPos);
					if (!voxel::isAir(voxel.getMaterial())) {
						destVolume->setVoxel(x, y, z, voxel);
					}
				}
			}
		}
		progress.add(end - start);
	});

	return destVolume;
}

CORE_NO_SANITIZE_ADDRESS static void downsampleOpaqueSliceRange(const voxel::Voxel *srcData, int32_t sw, int32_t maxW,
																int32_t maxH, int32_t sd, int64_t srcZStride,
																voxel::Voxel *dstData, int32_t dw, int64_t dstZStride,
																int lod, int32_t lzStart, int32_t lzEnd) {
	const int step = 1 << lod;
	for (int32_t lz = lzStart; lz < lzEnd; ++lz) {
		const int64_t z0 = (int64_t)lz * step;
		const int32_t z1 = (int32_t)core_min(z0 + step, (int64_t)sd);
		voxel::Voxel *dstSlice = dstData + (int64_t)lz * dstZStride;
		for (int32_t z = (int32_t)z0; z < z1; ++z) {
			const voxel::Voxel *srcSlice = srcData + (int64_t)z * srcZStride;
			for (int32_t y = 0; y < maxH; ++y) {
				const voxel::Voxel *srcRow = srcSlice + (int64_t)y * sw;
				voxel::Voxel *dstRow = dstSlice + (int64_t)(y >> lod) * dw;
				for (int32_t x = 0; x < maxW; ++x) {
					const voxel::Voxel &v = srcRow[x];
					const voxel::VoxelType mat = v.getMaterial();
					if (voxel::isBlocked(mat) && !voxel::isTransparent(mat)) {
						dstRow[x >> lod].overwrite(v);
					}
				}
			}
		}
	}
}

CORE_NO_SANITIZE_ADDRESS void downsampleOpaqueVolume(const voxel::RawVolume &srcVol, voxel::RawVolume &dstVol,
													 int lod, const math::Vec3i &srcOffset) {
	if (!srcVol.valid() || !dstVol.valid() || lod < 0 || lod >= 31) {
		return;
	}
	core_trace_scoped(DownsampleOpaqueVolume);

	const int step = 1 << lod;
	const voxel::Region &srcRegion = srcVol.region();
	const math::Vec3i dims = srcRegion.getDimensionsInVoxels();
	if (srcOffset.x < 0 || srcOffset.y < 0 || srcOffset.z < 0 ||
		srcOffset.x >= dims.x || srcOffset.y >= dims.y || srcOffset.z >= dims.z) {
		return;
	}
	const int32_t sw = dims.x - srcOffset.x;
	const int32_t sh = dims.y - srcOffset.y;
	const int32_t sd = dims.z - srcOffset.z;
	const int64_t srcZStride = srcRegion.stride();
	const voxel::Voxel *srcData = srcVol.linearVoxels();

	const voxel::Region &dstRegion = dstVol.region();
	const int32_t dw = dstRegion.getWidthInVoxels();
	const int32_t dh = dstRegion.getHeightInVoxels();
	const int32_t dd = dstRegion.getDepthInVoxels();
	const int64_t dstZStride = dstRegion.stride();
	voxel::Voxel *dstData = dstVol.linearVoxels();

	const int32_t lxMax = (int32_t)core_min((int64_t)dw, ((int64_t)sw + step - 1) / step);
	const int32_t lyMax = (int32_t)core_min((int64_t)dh, ((int64_t)sh + step - 1) / step);
	const int32_t lzMax = (int32_t)core_min((int64_t)dd, ((int64_t)sd + step - 1) / step);
	if (lxMax <= 0 || lyMax <= 0 || lzMax <= 0) {
		return;
	}

	if (srcData == nullptr || dstData == nullptr) {
		const math::Vec3i srcLower = srcRegion.getLowerCorner() + srcOffset;
		const math::Vec3i dstLower = dstRegion.getLowerCorner();
		for (int32_t lz = 0; lz < lzMax; ++lz) {
			const int64_t z0 = (int64_t)lz * step;
			const int32_t z1 = (int32_t)core_min(z0 + step, (int64_t)sd);
			for (int32_t ly = 0; ly < lyMax; ++ly) {
				const int64_t y0 = (int64_t)ly * step;
				const int32_t y1 = (int32_t)core_min(y0 + step, (int64_t)sh);
				for (int32_t lx = 0; lx < lxMax; ++lx) {
					const int64_t x0 = (int64_t)lx * step;
					const int32_t x1 = (int32_t)core_min(x0 + step, (int64_t)sw);
					bool found = false;
					for (int32_t y = y1 - 1; y >= (int32_t)y0 && !found; --y) {
						for (int32_t z = (int32_t)z0; z < z1 && !found; ++z) {
							for (int32_t x = (int32_t)x0; x < x1; ++x) {
								const voxel::Voxel &v = srcVol.voxel(srcLower.x + x, srcLower.y + y, srcLower.z + z);
								if (voxel::isBlocked(v.getMaterial()) && !voxel::isTransparent(v.getMaterial())) {
									dstVol.setVoxelOverwrite(dstLower.x + lx, dstLower.y + ly, dstLower.z + lz, v);
									found = true;
									break;
								}
							}
						}
					}
				}
			}
		}
		return;
	}

	srcData += srcOffset.z * srcZStride + (int64_t)srcOffset.y * dims.x + srcOffset.x;
	const int32_t maxW = (int32_t)core_min((int64_t)sw, (int64_t)dw * step);
	const int32_t maxH = (int32_t)core_min((int64_t)sh, (int64_t)dh * step);
	if (lzMax >= 8 && (int64_t)lxMax * lyMax * lzMax > 512 && (int64_t)maxW * maxH * sd >= 65536) {
		app::for_parallel(0, lzMax, [=](int start, int end) {
			downsampleOpaqueSliceRange(srcData, dims.x, maxW, maxH, sd, srcZStride, dstData, dw, dstZStride, lod, start,
									   end);
		});
	} else {
		downsampleOpaqueSliceRange(srcData, dims.x, maxW, maxH, sd, srcZStride, dstData, dw, dstZStride, lod, 0, lzMax);
	}
}

} // namespace voxelutil
