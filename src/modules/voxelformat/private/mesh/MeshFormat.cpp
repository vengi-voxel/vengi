/**
 * @file
 */

#include "MeshFormat.h"
#include "voxelformat/VolumeFormat.h"
#include "app/App.h"
#include "app/ForParallel.h"
#include "core/ConfigVar.h"
#include "math/TriangleAABB.h"
#include "core/IProgress.h"
#include "core/Log.h"
#include "color/RGBA.h"
#include "core/StringUtil.h"
#include "core/UUID.h"
#include "core/Var.h"
#include "core/collection/Buffer.h"
#include "core/collection/DynamicArray.h"
#include "core/collection/Map.h"
#include "core/concurrent/Atomic.h"
#include "io/Archive.h"
#include "meshoptimizer.h"
#include "palette/NormalPalette.h"
#include "palette/NormalPaletteLookup.h"
#include "palette/Palette.h"
#include "palette/PaletteLookup.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNode.h"
#include "voxel/ChunkMesh.h"
#include "voxel/MaterialColor.h"
#include "voxel/Mesh.h"
#include "voxel/RawVolume.h"
#include "voxel/RawVolumeWrapper.h"
#include "voxel/SurfaceExtractor.h"
#include "voxel/Voxel.h"
#include "voxelformat/Format.h"
#include "voxelformat/FormatConfig.h"
#include "voxelformat/external/earcut.hpp"
#include "voxelformat/private/mesh/MeshMaterial.h"
#include "voxel/VolumeSamplerUtil.h"
#include "voxelutil/FillHollow.h"
#include "voxelutil/VolumeVisitor.h"
#include "voxelutil/VoxelUtil.h"
#include <array>
#include <limits>
#include "math/Mat4f.h"
#include "math/Mat3f.h"
#include "math/Vec4f.h"
#include "math/Vec3i.h"
#include "math/Vec3f.h"
#include "math/Vec2f.h"
#include "math/Mat4Ops.h"
#include "math/Constants.h"
#include "math/Scalar.h"

namespace voxelformat {

MeshFormat::MeshFormat() {
	_weightedAverage = core::getVar(cfg::VoxformatRGBWeightedAverage)->boolVal();
}

namespace {

void reportTriProgress(core::IProgress *progress, int index, int total) {
	if (progress == nullptr || total <= 0) {
		return;
	}
	const int step = core_max(1, total / 100);
	if ((index % step) != 0 && index + 1 != total) {
		return;
	}
	progress->setProgress((float)(index + 1) / (float)total);
}

} // namespace

MeshFormat::ChunkMeshExt *MeshFormat::getParent(const scenegraph::SceneGraph &sceneGraph, MeshFormat::ChunkMeshes &meshes,
										   int nodeId) {
	if (!sceneGraph.hasNode(nodeId)) {
		return nullptr;
	}
	const int parent = sceneGraph.parentId(sceneGraph.node(nodeId));
	for (ChunkMeshExt &me : meshes) {
		if (me.nodeId == parent) {
			return &me;
		}
	}
	return nullptr;
}

math::Vec3f MeshFormat::getScale() {
	const float scale = core::getVar(cfg::VoxformatScale)->floatVal();
	float scaleX = core::getVar(cfg::VoxformatScaleX)->floatVal();
	float scaleY = core::getVar(cfg::VoxformatScaleY)->floatVal();
	float scaleZ = core::getVar(cfg::VoxformatScaleZ)->floatVal();
	scaleX = math::epsilonNotEqual(scaleX, 1.0f, math::epsilonf) ? scaleX : scale;
	scaleY = math::epsilonNotEqual(scaleY, 1.0f, math::epsilonf) ? scaleY : scale;
	scaleZ = math::epsilonNotEqual(scaleZ, 1.0f, math::epsilonf) ? scaleZ : scale;
	Log::debug("scale: %f:%f:%f", scaleX, scaleY, scaleZ);
	return {scaleX, scaleY, scaleZ};
}

math::Vec3f MeshFormat::getInputScale(const math::Vec3f &meshMins, const math::Vec3f &meshMaxs) const {
	if (_collectInputBounds) {
		return math::Vec3f(1.0f);
	}
	if (_useSceneInputScale) {
		return _sceneInputScale;
	}
	const int voxelSize = core::getVar(cfg::VoxformatVoxelSize)->intVal();
	if (voxelSize > 0) {
		const math::Vec3f meshSize = meshMaxs - meshMins;
		const float largestAxis = math::max(meshSize.x, math::max(meshSize.y, meshSize.z));
		if (largestAxis > 0.0f) {
			const float uniformScale = (float)voxelSize / largestAxis;
			Log::info("voxelsize: %i, largest axis: %f, uniform scale: %f", voxelSize, largestAxis, uniformScale);
			return math::Vec3f(uniformScale);
		}
	}
	return getScale();
}

bool MeshFormat::subdivideTri(const voxelformat::MeshTri &meshTri, MeshTriCollection &tinyTris, int depth) {
	// Keep in sync with MeshTri::subdivideTriCount() depth cap.
	static const int MaxSubdivideDepth = 16;
	// 4^12 ~= 16M is already pathological; refuse to expand further once we hit this many tris.
	static const size_t MaxSubdivideTris = 1u << 20;

	if (!math::all(math::isfinite(meshTri.vertex0())) || !math::all(math::isfinite(meshTri.vertex1())) ||
		!math::all(math::isfinite(meshTri.vertex2()))) {
		Log::warn("Skipping triangle with non-finite vertices during subdivision");
		return false;
	}
	if (depth > MaxSubdivideDepth || tinyTris.size() >= MaxSubdivideTris) {
		const math::Vec3f &mins = meshTri.mins();
		const math::Vec3f &maxs = meshTri.maxs();
		const math::Vec3f size = maxs - mins;
		Log::warn("Max subdivision depth/budget reached for tri with size %f:%f:%f (depth %i, tris %i)", size.x,
				  size.y, size.z, depth, (int)tinyTris.size());

		tinyTris.push_back(meshTri);
		return false;
	}
	if (stopExecution()) {
		return false;
	}
	const math::Vec3f &mins = meshTri.mins();
	const math::Vec3f &maxs = meshTri.maxs();
	const math::Vec3f size = maxs - mins;
	if (math::any(math::greaterThan(size, math::Vec3f(1.0f)))) {
		// Remaining depth cannot shrink AABB below 1 - avoid a 4^depth explosion.
		const float maxResolvable = (float)(1u << (MaxSubdivideDepth - depth));
		if (math::any(math::greaterThan(size, math::Vec3f(maxResolvable)))) {
			Log::warn("Triangle too large to subdivide within depth budget (size %f:%f:%f, depth %i)", size.x, size.y,
					  size.z, depth);
			tinyTris.push_back(meshTri);
			return false;
		}
		voxelformat::MeshTri out[4];
		subdivide(meshTri, out);
		for (int i = 0; i < lengthof(out); ++i) {
			subdivideTri(out[i], tinyTris, depth + 1);
		}
		return true;
	}
	tinyTris.push_back(meshTri);
	return true;
}

static void convertToVoxelGrid(math::Vec3f &v) {
	// convert into voxel grid coordinates
	if (v.x < 0.0f) {
		v.x -= 1.0f;
	}
	if (v.y < 0.0f) {
		v.y -= 1.0f;
	}
	if (v.z < 0.0f) {
		v.z -= 1.0f;
	}
}

math::Vec2f MeshFormat::paletteUV(int colorIndex) {
	// 1 x 256 is the texture format that we are using for our palette
	// sample the center of the palette pixels
	// see https://github.com/vengi-voxel/vengi/issues/403
	const float u = (((float)colorIndex) + 0.5f) / (float)palette::PaletteMaxColors;
	const float v = 0.5f;
	return {u, v};
}

void MeshFormat::addToPosMap(PosMap &posMap, const voxel::Region &region, color::RGBA rgba, uint32_t area, uint8_t normalIdx, const math::Vec3i &pos,
							 MeshMaterialIndex materialIdx) const {
	if (rgba.a <= AlphaThreshold) {
		return;
	}
	const int64_t idx = region.index(pos);
	auto iter = posMap.find(idx);
	if (iter == posMap.end()) {
		posMap.emplace(idx, {area, rgba, normalIdx, materialIdx});
	} else {
		PosSampling &posSampling = iter->value;
		posSampling.add(area, rgba, normalIdx, materialIdx);
	}
}

void MeshFormat::sampleTriToPosMap(PosMap &posMap, const voxel::Region &region, const MeshTri &meshTri,
								   const MeshMaterialArray &meshMaterialArray,
								   palette::NormalPaletteLookup &normalLookup) const {
	const math::Vec2f &uv = meshTri.centerUV();
	const color::RGBA rgba = colorAt(meshTri, meshMaterialArray, uv);
	if (rgba.a <= AlphaThreshold) {
		return;
	}
	const uint32_t area = (uint32_t)(meshTri.area() * 1000.0f);
	math::Vec3f c = meshTri.center();
	convertToVoxelGrid(c);
	int normalIdx = normalLookup.getClosestMatch(meshTri.normal());
	if (normalIdx == palette::PaletteNormalNotFound) {
		normalIdx = NO_NORMAL;
	} else {
		normalIdx += NORMAL_PALETTE_OFFSET;
	}
	addToPosMap(posMap, region, rgba, area, normalIdx, math::Vec3i(c), meshTri.materialIdx);
}

void MeshFormat::subdivideTriToPosMap(PosMap &posMap, const voxel::Region &region, const MeshTri &meshTri,
									  const MeshMaterialArray &meshMaterialArray,
									  palette::NormalPaletteLookup &normalLookup, int depth, const core::IProgress &progress) const {
	// Keep in sync with subdivideTri() / MeshTri::subdivideTriCount() depth cap.
	static const int MaxSubdivideDepth = 16;

	if (!math::all(math::isfinite(meshTri.vertex0())) || !math::all(math::isfinite(meshTri.vertex1())) ||
		!math::all(math::isfinite(meshTri.vertex2()))) {
		Log::warn("Skipping triangle with non-finite vertices during subdivision");
		return;
	}
	if (stopExecution() || progress.cancelled()) {
		return;
	}
	const math::Vec3f &mins = meshTri.mins();
	const math::Vec3f &maxs = meshTri.maxs();
	const math::Vec3f size = maxs - mins;
	if (depth > MaxSubdivideDepth) {
		Log::warn("Max subdivision depth reached for tri with size %f:%f:%f (depth %i)", size.x, size.y, size.z, depth);
		sampleTriToPosMap(posMap, region, meshTri, meshMaterialArray, normalLookup);
		return;
	}
	if (math::any(math::greaterThan(size, math::Vec3f(1.0f)))) {
		const float maxResolvable = (float)(1u << (MaxSubdivideDepth - depth));
		if (math::any(math::greaterThan(size, math::Vec3f(maxResolvable)))) {
			Log::warn("Triangle too large to subdivide within depth budget (size %f:%f:%f, depth %i)", size.x, size.y,
					  size.z, depth);
			sampleTriToPosMap(posMap, region, meshTri, meshMaterialArray, normalLookup);
			return;
		}
		voxelformat::MeshTri out[4];
		subdivide(meshTri, out);
		for (int i = 0; i < lengthof(out); ++i) {
			subdivideTriToPosMap(posMap, region, out[i], meshMaterialArray, normalLookup, depth + 1, progress);
		}
		return;
	}
	sampleTriToPosMap(posMap, region, meshTri, meshMaterialArray, normalLookup);
}

static void mergePosMap(PosMap &target, const PosMap &source) {
	for (const auto &entry : source) {
		auto iter = target.find(entry->key);
		if (iter == target.end()) {
			PosSampling copy = entry->second;
			target.emplace(entry->key, core::move(copy));
		} else {
			const PosSampling &src = entry->second;
			PosSampling &dst = iter->value;
			for (int i = 0; i < MaxTriangleColorContributions; ++i) {
				const PosSamplingEntry &e = src.entry(i);
				if (e.area == 0) {
					break;
				}
				dst.add(e.area, e.color, e.normal, e.materialIdx);
			}
		}
	}
}

void MeshFormat::transformTris(const voxel::Region &region, const MeshTriCollection &tris, PosMap &posMap,
							   const MeshMaterialArray &meshMaterialArray,
							   const palette::NormalPalette &normalPalette, core::IProgress *progress) const {
	Log::debug("subdivided into %i triangles", (int)tris.size());
	if (progress != nullptr) {
		progress->setProgress(0.0f);
	}
	palette::NormalPaletteLookup normalLookup(normalPalette);
	const int parallel = app::for_parallel_size(0, tris.size());
	core::DynamicArray<PosMap> localMaps;
	localMaps.resize(parallel);
	core::AtomicInt mapIdx(0);
	core::AtomicInt done(0);
	const int triCount = (int)tris.size();
	auto fn = [&tris, &region, &normalLookup, &localMaps, &mapIdx, &meshMaterialArray, &done, triCount, progress,
			   this](int start, int end) {
		const int idx = mapIdx.increment();
		PosMap &localMap = localMaps[idx];
		for (int i = start; i < end; ++i) {
			if (stopExecution() || (progress && progress->cancelled())) {
				return;
			}
			sampleTriToPosMap(localMap, region, tris[i], meshMaterialArray, normalLookup);
			reportTriProgress(progress, done.increment(), triCount);
		}
	};
	app::for_parallel(0, tris.size(), fn);
	if (progress && progress->cancelled()) {
		return;
	}
	for (const PosMap &localMap : localMaps) {
		mergePosMap(posMap, localMap);
	}
	if (progress != nullptr) {
		progress->setProgress(1.0f);
	}
}

void MeshFormat::transformTrisAxisAligned(const voxel::Region &region, const MeshTriCollection &tris, PosMap &posMap,
										  const MeshMaterialArray &meshMaterialArray,
										  const palette::NormalPalette &normalPalette,
										  core::IProgress *progress) const {
	Log::debug("axis aligned %i triangles", (int)tris.size());
	if (progress != nullptr) {
		progress->setProgress(0.0f);
	}
	palette::NormalPaletteLookup normalLookup(normalPalette);
	const int parallel = app::for_parallel_size(0, tris.size());
	core::DynamicArray<PosMap> localMaps;
	localMaps.resize(parallel);
	core::AtomicInt mapIdx(0);
	core::AtomicInt done(0);
	const int triCount = (int)tris.size();
	auto fn = [&tris, &normalLookup, region, &localMaps, &mapIdx, &meshMaterialArray, &done, triCount, progress,
			   this](int start, int end) {
		const int idx = mapIdx.increment();
		PosMap &localMap = localMaps[idx];
		for (int i = start; i < end; ++i) {
			if (stopExecution() || (progress && progress->cancelled())) {
				break;
			}
			const voxelformat::MeshTri &meshTri = tris[i];
			const uint32_t area = (uint32_t)(meshTri.area() * 1000.0f);
			const math::Vec3f &normal = math::normalize(meshTri.normal());
			const math::Vec3i sideDelta(normal.x <= 0 ? 0 : -1, normal.y <= 0 ? 0 : -1, normal.z <= 0 ? 0 : -1);
			const math::Vec3i mins = meshTri.roundedMins();
			const math::Vec3i maxs = meshTri.roundedMaxs() + math::Vec3i(math::round(math::abs(normal)));
			Log::trace("mins: %i:%i:%i", mins.x, mins.y, mins.z);
			Log::trace("maxs: %i:%i:%i", maxs.x, maxs.y, maxs.z);
			Log::trace("normal: %f:%f:%f", normal.x, normal.y, normal.z);
			Log::trace("sideDelta: %i:%i:%i", sideDelta.x, sideDelta.y, sideDelta.z);
			int normalIdx = normalLookup.getClosestMatch(normal);
			if (normalIdx == palette::PaletteNormalNotFound) {
				normalIdx = NO_NORMAL;
			} else {
				normalIdx += NORMAL_PALETTE_OFFSET;
			}
			for (int x = mins.x; x < maxs.x; x++) {
				if (!region.containsPointInX(x + sideDelta.x)) {
					continue;
				}
				for (int y = mins.y; y < maxs.y; y++) {
					if (progress && progress->cancelled()) {
						return;
					}
					if (!region.containsPointInY(y + sideDelta.y)) {
						continue;
					}
					for (int z = mins.z; z < maxs.z; z++) {
						if (!region.containsPointInZ(z + sideDelta.z)) {
							continue;
						}
						const math::Vec3f surfacePoint(x + 0.5f, y + 0.5f, z + 0.5f);
						math::Vec2f uv;
						// Do not fall back to centerUV() here: for textured faces the
						// triangle center color would pollute voxels that belong to a
						// different UV region (e.g. greedy texture atlas export).
						if (!meshTri.calcUVs(surfacePoint, uv)) {
							continue;
						}
						const color::RGBA rgba = colorAt(meshTri, meshMaterialArray, uv);
						if (rgba.a <= AlphaThreshold) {
							continue;
						}
						const math::Vec3i p(x + sideDelta.x, y + sideDelta.y, z + sideDelta.z);
						addToPosMap(localMap, region, rgba, area, normalIdx, p, meshTri.materialIdx);
					}
				}
			}
			reportTriProgress(progress, done.increment(), triCount);
		}
	};
	app::for_parallel(0, tris.size(), fn);
	if (progress && progress->cancelled()) {
		return;
	}
	for (const PosMap &localMap : localMaps) {
		mergePosMap(posMap, localMap);
	}
	if (progress != nullptr) {
		progress->setProgress(1.0f);
	}
}

bool MeshFormat::isVoxelMesh(const MeshTriCollection &tris) {
	for (const voxelformat::MeshTri &meshTri : tris) {
		if (!meshTri.flat()) {
			Log::debug("No axis aligned mesh found");
			return false;
		}
	}
	Log::debug("Found axis aligned mesh");
	return true;
}

template<class FUNC>
static void voxelizeTriangle(const math::Vec3f &trisMins, const voxelformat::MeshTri &meshTri,
						   const core::IProgress &progress, FUNC &&func) {
	const math::Vec3f voxelHalf(0.5f);
	const math::Vec3f shiftedTrisMins = trisMins + voxelHalf;
	const math::Vec3i itrisMins(trisMins);
	const math::Vec3f &v0 = meshTri.vertex0();
	const math::Vec3f &v1 = meshTri.vertex1();
	const math::Vec3f &v2 = meshTri.vertex2();
	const math::Vec3f mins = meshTri.mins();
	const math::Vec3f maxs = meshTri.maxs();
	const math::Vec3i imins(math::floor(mins - shiftedTrisMins));
	const math::Vec3i imaxs(math::Vec3i(math::ceil(maxs - shiftedTrisMins)) + 1);

	math::TriangleAABBPrep prep;
	math::prepareTriangleAABB(v0, v1, v2, voxelHalf, prep);

	math::Vec3f center{};
	for (int x = imins.x; x < imaxs.x; x++) {
		center.x = trisMins.x + x;
		for (int y = imins.y; y < imaxs.y; y++) {
			if (progress.cancelled()) {
				return;
			}
			center.y = trisMins.y + y;
			for (int z = imins.z; z < imaxs.z; z++) {
				center.z = trisMins.z + z;
				if (math::intersectTriangleAABB(center, prep, v0, v1, v2)) {
					math::Vec2f uv;
					if (!meshTri.calcUVs(center, uv)) {
						// The voxel center is outside the triangle but the triangle still
						// intersects this voxel. Use the triangle center UV as a fallback
						// to avoid dropping valid voxels.
						uv = meshTri.centerUV();
					}
					// Clamp projected weights for cells intersecting a triangle edge.
					math::Vec3f weights = math::max(meshTri.calculateBarycentric(center), math::Vec3f(0.0f));
					weights /= weights.x + weights.y + weights.z;
					func(meshTri, uv, weights, itrisMins.x + x, itrisMins.y + y, itrisMins.z + z);
				}
			}
		}
	}
}

static constexpr int MaxSingleVolumeDim = 256;

int MeshFormat::voxelizeNodeChunked(const core::String &name, scenegraph::SceneGraph &sceneGraph,
									MeshTriCollection &&tris, const MeshMaterialArray &meshMaterialArray,
									const math::Vec3f &trisMins, const voxel::Region &region,
									const palette::NormalPalette &normalPalette, int parent, bool resetOrigin,
									core::IProgress *progress) const {
	const int chunkSize = math::clamp(core::getVar(cfg::VoxformatVoxelizeChunkSize)->intVal(), 16, 512);
	const math::Vec3i &vdim = region.getDimensionsInVoxels();
	Log::debug("Chunked voxelization (%i^3 chunks) for region %s (%i:%i:%i), %i triangles",
			   chunkSize, region.toString().c_str(), vdim.x, vdim.y, vdim.z, (int)tris.size());

	core::IProgress &progressRef = core::progressOrNull(progress);
	progressRef.setText(name.c_str());
	core::ProgressRange indexRange(progressRef, 0.0f, 0.2f);
	core::ProgressRange paletteRange(progressRef, 0.2f, 0.35f);
	core::ProgressRange batchRange(progressRef, 0.35f, 1.0f);
	indexRange.setProgress(0.0f);

	const bool fillHollow = core::getVar(cfg::VoxformatFillHollow)->boolVal();
	if (fillHollow) {
		Log::warn("Fill hollow is not supported with chunked voxelization and will be skipped");
	}
	Log::warn("Per-triangle mesh normals are skipped in chunked voxelization mode - "
			  "surface normals will be computed from voxel geometry instead");

	const math::Vec3i &regionMins = region.getLowerCorner();
	const math::Vec3i &regionMaxs = region.getUpperCorner();

	// Build spatial index: map each chunk coordinate to the triangle indices that overlap it
	static constexpr int ChunkIndexBuckets = 1031;
	const math::Vec3f voxelHalf(0.5f);
	const math::Vec3f shiftedTrisMins = trisMins + voxelHalf;
	using ChunkTriIndex = core::Map<math::Vec3i, core::DynamicArray<int>, ChunkIndexBuckets, math::Vec3iHash>;
	ChunkTriIndex chunkTriIndex;

	for (int triIdx = 0; triIdx < (int)tris.size(); ++triIdx) {
		if (progressRef.cancelled()) {
			return InvalidNodeId;
		}
		reportTriProgress(&indexRange, triIdx, (int)tris.size());
		const voxelformat::MeshTri &tri = tris[triIdx];
		const math::Vec3f triAabbMins = tri.mins();
		const math::Vec3f triAabbMaxs = tri.maxs();
		const math::Vec3i voxMins(math::floor(triAabbMins - shiftedTrisMins));
		const math::Vec3i voxMaxs(math::Vec3i(math::ceil(triAabbMaxs - shiftedTrisMins)) + 1);
		const math::Vec3i chunkMin = (math::Vec3i(trisMins) + voxMins - regionMins) / chunkSize;
		const math::Vec3i chunkMax = (math::Vec3i(trisMins) + voxMaxs - regionMins) / chunkSize;
		for (int cx = chunkMin.x; cx <= chunkMax.x; ++cx) {
			if (progressRef.cancelled()) {
				return InvalidNodeId;
			}
			for (int cy = chunkMin.y; cy <= chunkMax.y; ++cy) {
				for (int cz = chunkMin.z; cz <= chunkMax.z; ++cz) {
					const math::Vec3i chunkCoord(cx, cy, cz);
					auto iter = chunkTriIndex.find(chunkCoord);
					if (iter == chunkTriIndex.end()) {
						core::DynamicArray<int> triIndices;
						triIndices.push_back(triIdx);
						chunkTriIndex.put(chunkCoord, core::move(triIndices));
					} else {
						iter->value.push_back(triIdx);
					}
				}
			}
		}
	}

	Log::debug("Spatial index built: %i occupied chunks from %i triangles", (int)chunkTriIndex.size(), (int)tris.size());
	indexRange.setProgress(1.0f);

	palette::Palette palette;
	const bool shouldCreatePalette = core::getVar(cfg::VoxelCreatePalette)->boolVal();
	paletteRange.setProgress(0.0f);
	if (shouldCreatePalette) {
		palette::RGBAMaterialMap colorMaterials;
		int triIdx = 0;
		for (const voxelformat::MeshTri &meshTri : tris) {
			if (progressRef.cancelled()) {
				return InvalidNodeId;
			}
			reportTriProgress(&paletteRange, triIdx++, (int)tris.size());
			voxelizeTriangle(
				trisMins, meshTri, progressRef,
				[this, &colorMaterials, &meshMaterialArray](const voxelformat::MeshTri &tri, const math::Vec2f &uv, const math::Vec3f &weights, int x, int y, int z) {
					const color::RGBA rgba = flattenRGB(colorAt(tri, meshMaterialArray, uv, false, &weights));
					const palette::Material *newMat = tri.materialIdx >= 0 && tri.materialIdx < (int)meshMaterialArray.size() ? &meshMaterialArray[tri.materialIdx]->material : nullptr;
					auto iter = colorMaterials.find(rgba);
					if (iter == colorMaterials.end() || (newMat && (!iter->value || newMat->mask > iter->value->mask))) {
						colorMaterials.put(rgba, newMat);
					}
				});
		}
		createPalette(colorMaterials, palette);
	} else {
		palette = voxel::getPalette();
	}
	paletteRange.setProgress(1.0f);

	if (palette.colorCount() == 1) {
		color::RGBA singleColor = palette.color(0);
		if (singleColor.a == 0) {
			singleColor.a = 255;
			palette.setColor(0, singleColor);
		}
	}

	// Collect chunk coordinates into an array for parallel iteration
	core::DynamicArray<math::Vec3i> chunkCoords;
	chunkCoords.reserve((int)chunkTriIndex.size());
	for (auto iter = chunkTriIndex.begin(); iter != chunkTriIndex.end(); ++iter) {
		chunkCoords.push_back(iter->key);
	}

	struct VoxelEntry {
		math::Vec3i pos;
		voxel::Voxel voxel;
	};

	const int totalChunks = (int)chunkCoords.size();
	palette::PaletteLookup palLookup(palette);

	scenegraph::SceneGraphNode groupNode(scenegraph::SceneGraphNodeType::Group);
	groupNode.setName(name);
	const int groupId = sceneGraph.emplace(core::move(groupNode), parent);

	// Process chunks in batches to bound peak memory. Each batch voxelizes in
	// parallel, inserts volumes into the scene graph, then frees the entries
	// before the next batch starts.
	static constexpr int DefaultBatchSize = 64;
	const int batchSize = DefaultBatchSize;
	Log::debug("Processing %i chunks in batches of %i", totalChunks, batchSize);
	int chunkIdx = 0;
	batchRange.setProgress(0.0f);

	for (int batchStart = 0; batchStart < totalChunks; batchStart += batchSize) {
		if (stopExecution() || progressRef.cancelled()) {
			break;
		}
		if (totalChunks > 0) {
			batchRange.setProgress((float)batchStart / (float)totalChunks);
		}
		const int batchEnd = math::min(batchStart + batchSize, totalChunks);
		const int batchCount = batchEnd - batchStart;

		core::DynamicArray<core::DynamicArray<VoxelEntry>> batchEntries;
		batchEntries.resize(batchCount);

		app::for_parallel(0, batchCount, [&](int start, int end) {
			for (int batchIdx = start; batchIdx < end; ++batchIdx) {
				if (stopExecution() || progressRef.cancelled()) {
					break;
				}
				const int globalIdx = batchStart + batchIdx;
				const math::Vec3i &chunkCoord = chunkCoords[globalIdx];

				auto triIter = chunkTriIndex.find(chunkCoord);
				if (triIter == chunkTriIndex.end()) {
					continue;
				}

				const math::Vec3i chunkMins = regionMins + chunkCoord * chunkSize;
				const math::Vec3i chunkMaxs = math::min(chunkMins + math::Vec3i(chunkSize - 1), regionMaxs);
				const voxel::Region chunkRegion(chunkMins, chunkMaxs);

				core::DynamicArray<VoxelEntry> &entries = batchEntries[batchIdx];

				for (int triIdx : triIter->value) {
					if (progressRef.cancelled()) {
						return;
					}
					const voxelformat::MeshTri &meshTri = tris[triIdx];
					auto fn = [&](const voxelformat::MeshTri &tri, const math::Vec2f &uv, const math::Vec3f &weights, int x, int y, int z) {
						if (!chunkRegion.containsPoint(x, y, z)) {
							return;
						}
						const color::RGBA color = flattenRGB(colorAt(tri, meshMaterialArray, uv, false, &weights));
						if (color.a <= AlphaThreshold) {
							return;
						}
						// Skip per-triangle mesh normals for chunked mode: they cause
						// inconsistent shading across chunk boundaries.
						const voxel::Voxel vxl = voxel::createVoxel(palette, palLookup.findClosestIndex(color));
						entries.push_back({math::Vec3i(x, y, z), vxl});
					};
					voxelizeTriangle(trisMins, meshTri, progressRef, fn);
				}
			}
		});

		if (progressRef.cancelled()) {
			return InvalidNodeId;
		}

		// Insert completed batch into scene graph and free entries immediately
		for (int batchIdx = 0; batchIdx < batchCount; ++batchIdx) {
			core::DynamicArray<VoxelEntry> &entries = batchEntries[batchIdx];
			if (entries.empty()) {
				continue;
			}

			// Compute tight bounding box from actual voxel positions to avoid
			// allocating full chunk-size volumes (128^3 = 8MB) for sparse chunks
			math::Vec3i tightMins = entries[0].pos;
			math::Vec3i tightMaxs = entries[0].pos;
			for (const VoxelEntry &entry : entries) {
				tightMins = math::min(tightMins, entry.pos);
				tightMaxs = math::max(tightMaxs, entry.pos);
			}
			const voxel::Region tightRegion(tightMins, tightMaxs);
			voxel::RawVolume *volume = new voxel::RawVolume(tightRegion);
			for (const VoxelEntry &entry : entries) {
				volume->setVoxel(entry.pos, entry.voxel);
			}
			entries.release();

			scenegraph::SceneGraphNode chunkNode(scenegraph::SceneGraphNodeType::Model);
			chunkNode.setName(core::String::format("%s_%i", name.c_str(), chunkIdx++));
			if (resetOrigin) {
				scenegraph::SceneGraphTransform transform;
				transform.setLocalTranslation(tightRegion.getLowerCornerf());
				scenegraph::KeyFrameIndex keyFrameIdx = 0;
				chunkNode.setTransform(keyFrameIdx, transform);
				volume->translate(-tightRegion.getLowerCorner());
			}
			chunkNode.setVolume(volume);
			chunkNode.setPalette(palette);
			chunkNode.setNormalPalette(normalPalette);
			sceneGraph.emplace(core::move(chunkNode), groupId);
		}
		// batchEntries destroyed here, freeing all remaining memory from this batch
	}

	tris.release();
	chunkTriIndex.clear();

	Log::debug("Chunked voxelization: %i chunks created", chunkIdx);
	batchRange.setProgress(1.0f);
	return groupId;
}

int MeshFormat::voxelizeNode(const core::UUID &uuid, const core::String &name, scenegraph::SceneGraph &sceneGraph,
							 MeshTriCollection &&tris, const MeshMaterialArray &meshMaterialArray, int parent,
							 bool resetOrigin, core::IProgress *progress, bool forceFast) const {
	if (tris.empty()) {
		Log::warn("Empty volume - no triangles given");
		return InvalidNodeId;
	}

	core::IProgress &progressRef = core::progressOrNull(progress);
	progressRef.setText(name.c_str());
	progressRef.setProgress(0.0f);

	const int voxelizeMode = forceFast ? VoxelizeMode::Fast :
		core::getVar(cfg::VoxformatVoxelizeMode)->intVal();
	// Fast mode must win over the axis-aligned shortcut: transformTrisAxisAligned rejects
	// voxel centers via strict barycentric UV tests, which leaves holes/cracks in large
	// scaled quads (e.g. Crocotile). voxelizeTriangle uses AABB intersection instead.
	const bool useAxisAligned = voxelizeMode != VoxelizeMode::Fast && isVoxelMesh(tris);

	math::Vec3f trisMins{0};
	math::Vec3f trisMaxs{0};
	core_assert_always(calculateAABB(tris, trisMins, trisMaxs));
	Log::debug("mins: %f:%f:%f, maxs: %f:%f:%f", trisMins.x, trisMins.y, trisMins.z, trisMaxs.x, trisMaxs.y,
			   trisMaxs.z);

	trisMins = math::floor(trisMins);
	trisMaxs = math::ceil(trisMaxs);

	if (useAxisAligned) {
		// A planar surface can face into the voxel just below its only plane.
		// Include that layer so positive normals do not produce an empty model.
		for (int axis = 0; axis < 3; ++axis) {
			if (trisMins[axis] == trisMaxs[axis]) {
				trisMins[axis] -= 1.0f;
			}
		}
	} else {
		convertToVoxelGrid(trisMins);
		convertToVoxelGrid(trisMaxs);
	}

	const voxel::Region region(trisMins, trisMaxs);
	if (!region.isValid()) {
		Log::error("Invalid region: %s", region.toString().c_str());
		return InvalidNodeId;
	}

	const math::Vec3i &vdim = region.getDimensionsInVoxels();
	if (math::any(math::greaterThan(vdim, math::Vec3i(512)))) {
		Log::warn("Large meshes will take a lot of time and use a lot of memory. Consider scaling the mesh! (%i:%i:%i)",
				  vdim.x, vdim.y, vdim.z);
		if (voxelizeMode != VoxelizeMode::Fast) {
			Log::warn("Another option when using very large meshes is to use the fast voxelization mode (%s)",
					  cfg::VoxformatVoxelizeMode);
		}
	}

	const bool chunkedVoxelization = core::getVar(cfg::VoxformatVoxelizeChunked)->boolVal();
	if (chunkedVoxelization && math::any(math::greaterThan(vdim, math::Vec3i(MaxSingleVolumeDim)))) {
		palette::NormalPalette normalPalette;
		const core::VarPtr &normalPaletteVar = core::getVar(cfg::NormalPalette);
		if (!normalPalette.load(normalPaletteVar->strVal().c_str())) {
			normalPalette.redAlert2();
		}
		return voxelizeNodeChunked(name, sceneGraph, core::move(tris), meshMaterialArray,
								   trisMins, region, normalPalette, parent, resetOrigin, progress);
	}

	if (!checkValidRegion(region)) {
		Log::error("Invalid region: %s", region.toString().c_str());
		return InvalidNodeId;
	}
	scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model, uuid);
	node.setName(name);
	palette::NormalPalette normalPalette;
	const core::VarPtr &normalPaletteVar = core::getVar(cfg::NormalPalette);
	if (!normalPalette.load(normalPaletteVar->strVal().c_str())) {
		Log::debug("Failed to load normal palette %s - use redalert2 as default", normalPaletteVar->strVal().c_str());
		normalPalette.redAlert2();
	} else {
		Log::debug("Loaded normal palette %s", normalPaletteVar->strVal().c_str());
	}
	// TODO: VOXELFORMAT: auto generate the normal palette from the input tris?
	node.setNormalPalette(normalPalette);

	const bool fillHollow = core::getVar(cfg::VoxformatFillHollow)->boolVal();
	const int64_t maxVoxels = (int64_t)vdim.x * vdim.y * vdim.z;
	core::ProgressRange transformRange(progressRef, 0.0f, 0.85f);
	core::ProgressRange finalizeRange(progressRef, 0.85f, 1.0f);
	if (useAxisAligned) {
		// estimate capacity from triangle bounding volumes (each axis-aligned tri covers a 2D area)
		int64_t estimatedVoxels = 0;
		for (const voxelformat::MeshTri &tri : tris) {
			const math::Vec3i mins = tri.roundedMins();
			const math::Vec3i maxs = tri.roundedMaxs() + math::Vec3i(math::round(math::abs(math::normalize(tri.normal()))));
			const math::Vec3i size = math::max(maxs - mins, math::Vec3i(1));
			estimatedVoxels += (int64_t)size.x * size.y * size.z;
		}
		const int64_t posMapCapacity = (int64_t)core_min((int64_t)maxVoxels, estimatedVoxels);
		Log::debug("max voxels: %i, estimated: %i (%i:%i:%i)", (int)maxVoxels, (int)posMapCapacity, vdim.x, vdim.y, vdim.z);
		PosMap posMap;
		posMap.reserve(posMapCapacity);
		transformTrisAxisAligned(region, tris, posMap, meshMaterialArray, normalPalette, &transformRange);
		tris.release();
		if (progressRef.cancelled()) {
			return InvalidNodeId;
		}
		finalizeRange.setProgress(0.0f);
		node.createVolume(region);
		voxelizeTris(node, posMap, meshMaterialArray, fillHollow, finalizeRange);
		finalizeRange.setProgress(1.0f);
	} else if (voxelizeMode == VoxelizeMode::Fast) {
		palette::Palette palette;

		const bool shouldCreatePalette = core::getVar(cfg::VoxelCreatePalette)->boolVal();
		core::ProgressRange paletteRange(transformRange, 0.0f, 0.3f);
		core::ProgressRange voxelRange(transformRange, 0.3f, 1.0f);
		if (shouldCreatePalette) {
			palette::RGBAMaterialMap colorMaterials;
			Log::debug("create palette");
			int triIdx = 0;
			const int triCount = (int)tris.size();
			for (const voxelformat::MeshTri &meshTri : tris) {
				if (progressRef.cancelled()) {
					return InvalidNodeId;
				}
				reportTriProgress(&paletteRange, triIdx++, triCount);
#if 1
				voxelizeTriangle(
					trisMins, meshTri, progressRef,
					[this, &colorMaterials, &meshMaterialArray](const voxelformat::MeshTri &tri, const math::Vec2f &uv, const math::Vec3f &weights, int x, int y, int z) {
						const color::RGBA rgba = flattenRGB(colorAt(tri, meshMaterialArray, uv, false, &weights));
						const palette::Material *newMat = tri.materialIdx >= 0 && tri.materialIdx < (int)meshMaterialArray.size() ? &meshMaterialArray[tri.materialIdx]->material : nullptr;
						auto iter = colorMaterials.find(rgba);
						if (iter == colorMaterials.end()) {
							colorMaterials.put(rgba, newMat);
						} else if (newMat && (!iter->value || newMat->mask > iter->value->mask)) {
							colorMaterials.put(rgba, newMat);
						}
					});
#else
				const math::Vec2f &uv = meshTri.centerUV();
				const color::RGBA rgba = flattenRGB(colorAt(meshTri, materials, uv));
				colorMaterials.put(rgba, meshTri.material > 0 && meshTri.material < (int)materials.size() ? &materials[meshTri.material]->material : nullptr);
#endif
			}
			createPalette(colorMaterials, palette);
			paletteRange.setProgress(1.0f);
		} else {
			palette = voxel::getPalette();
			paletteRange.setProgress(1.0f);
		}

		Log::debug("create voxels from %i tris", (int)tris.size());
		palette::PaletteLookup palLookup(palette);
		node.createVolume(region);
		voxel::RawVolumeWrapper wrapper(node.volume());
		palette::NormalPaletteLookup normalLookup(normalPalette);
		int triIdx = 0;
		const int triCount = (int)tris.size();
		for (const voxelformat::MeshTri &meshTri : tris) {
			if (progressRef.cancelled()) {
				return InvalidNodeId;
			}
			reportTriProgress(&voxelRange, triIdx++, triCount);
			auto fn = [&](const voxelformat::MeshTri &tri, const math::Vec2f &uv, const math::Vec3f &weights, int x, int y, int z) {
				const color::RGBA color = flattenRGB(colorAt(tri, meshMaterialArray, uv, false, &weights));
				const math::Vec3f &normal = tri.normal();
				int normalIdx = normalLookup.getClosestMatch(normal);
				if (normalIdx == palette::PaletteNormalNotFound) {
					normalIdx = NO_NORMAL;
				} else {
					normalIdx += NORMAL_PALETTE_OFFSET;
				}
				const voxel::Voxel voxel = voxel::createVoxel(palette, palLookup.findClosestIndex(color), normalIdx);
				wrapper.setVoxel(x, y, z, voxel);
			};
			voxelizeTriangle(trisMins, meshTri, progressRef, fn);
		}
		tris.release();
		voxelRange.setProgress(1.0f);

		if (palette.colorCount() == 1) {
			color::RGBA c = palette.color(0);
			if (c.a == 0) {
				c.a = 255;
				palette.setColor(0, c);
			}
		}
		node.setPalette(palette);
		finalizeRange.setProgress(0.0f);
		if (fillHollow && !stopExecution() && !progressRef.cancelled()) {
			Log::debug("fill hollows");
			const voxel::Voxel voxel = voxel::createVoxel(palette, FillColorIndex);
			voxelutil::fillHollow(wrapper, voxel, &finalizeRange);
		}
		finalizeRange.setProgress(1.0f);
	} else {
		// Match subdivideTri(): only AABB extent > 1 needs splitting. Dense meshes that
		// already fit in a voxel cell (common after scale-down) must not be copied through
		// the parallel subdivide/merge path - that was a full O(n) MeshTri clone for no gain.
		bool needsSubdivision = false;
		for (const voxelformat::MeshTri &tri : tris) {
			const math::Vec3f size = tri.maxs() - tri.mins();
			if (math::any(math::greaterThan(size, math::Vec3f(1.0f)))) {
				needsSubdivision = true;
				break;
			}
		}

		core::ProgressRange subdivideRange(transformRange, 0.0f, 0.35f);
		core::ProgressRange sampleRange(transformRange, 0.35f, 1.0f);
		PosMap posMap;
		if (needsSubdivision) {
			subdivideRange.setProgress(0.0f);
			const int parallel = app::for_parallel_size(0, tris.size());
			Log::debug("Subdivide %i triangles (%i parallel)", (int)tris.size(), (int)parallel);
			core::DynamicArray<PosMap> localMaps;
			localMaps.resize(parallel);
			core::AtomicInt mapIdx(0);
			core::AtomicInt done(0);
			const int triCount = (int)tris.size();
			palette::NormalPaletteLookup normalLookup(normalPalette);
			app::for_parallel(0, tris.size(), [this, &localMaps, &tris, &region, &meshMaterialArray, &normalLookup,
											   &mapIdx, &done, triCount, &subdivideRange](int start, int end) {
				const int idx = mapIdx.increment();
				PosMap &localMap = localMaps[idx];
				for (int i = start; i < end; ++i) {
					if (stopExecution() || subdivideRange.cancelled()) {
						return;
					}
					subdivideTriToPosMap(localMap, region, tris[i], meshMaterialArray, normalLookup, 0, subdivideRange);
					reportTriProgress(&subdivideRange, done.increment(), triCount);
				}
			});
			if (progressRef.cancelled()) {
				return InvalidNodeId;
			}
			Log::debug("Subdivision done");
			tris.release();
			subdivideRange.setProgress(1.0f);
			sampleRange.setProgress(0.0f);
			for (const PosMap &localMap : localMaps) {
				mergePosMap(posMap, localMap);
			}
			sampleRange.setProgress(1.0f);
		} else {
			Log::debug("Skip subdivision - all %i tris already fit in a voxel cell", (int)tris.size());
			subdivideRange.setProgress(1.0f);
			if (tris.empty()) {
				Log::warn("Empty volume - could not subdivide");
				return InvalidNodeId;
			}
			transformTris(region, tris, posMap, meshMaterialArray, normalPalette, &sampleRange);
			tris.release();
		}

		if (progressRef.cancelled()) {
			return InvalidNodeId;
		}
		if (posMap.empty()) {
			Log::warn("Empty volume - could not subdivide");
			return InvalidNodeId;
		}

		finalizeRange.setProgress(0.0f);
		node.createVolume(region);
		voxelizeTris(node, posMap, meshMaterialArray, fillHollow, finalizeRange);
		finalizeRange.setProgress(1.0f);
	}

	if (progressRef.cancelled()) {
		return InvalidNodeId;
	}
	if (resetOrigin) {
		node.volume()->translate(-region.getLowerCorner());
	}

	progressRef.setProgress(1.0f);

	const int nodeId = sceneGraph.emplace(core::move(node), parent);

	if (resetOrigin && nodeId != InvalidNodeId) {
		scenegraph::SceneGraphNode &n = sceneGraph.node(nodeId);
		scenegraph::KeyFrameIndex keyFrameIdx = 0;
		n.transform(keyFrameIdx).setLocalTranslation(region.getLowerCornerf());
		n.transform(keyFrameIdx).update(sceneGraph, n, 0, true);
	}

	return nodeId;
}

bool MeshFormat::calculateAABB(const MeshTriCollection &tris, math::Vec3f &mins, math::Vec3f &maxs) {
	if (tris.empty()) {
		mins = maxs = math::Vec3f(0.0f);
		return false;
	}

	maxs = tris[0].mins();
	mins = tris[0].maxs();

	for (const voxelformat::MeshTri &meshTri : tris) {
		maxs = math::max(maxs, meshTri.maxs());
		mins = math::min(mins, meshTri.mins());
	}
	return true;
}

void MeshFormat::voxelizeTris(scenegraph::SceneGraphNode &node, const PosMap &posMap, const MeshMaterialArray &meshMaterialArray,
							  bool fillHollow, core::IProgress &progress) const {
	if (posMap.empty()) {
		Log::debug("Empty volume - no positions given");
		return;
	}
	palette::Palette palette;
	const bool shouldCreatePalette = core::getVar(cfg::VoxelCreatePalette)->boolVal();
	if (shouldCreatePalette) {
		palette::RGBAMaterialMap colorMaterials;
		Log::debug("create palette");
		for (const auto &entry : posMap) {
			if (stopExecution() || progress.cancelled()) {
				return;
			}
			const PosSampling &pos = entry->second;
			// TODO: PERF: don't do pos.getColor call twice
			const color::RGBA rgba = pos.getColor(_flattenFactor, _weightedAverage);
			if (rgba.a <= AlphaThreshold) {
				continue;
			}
			MeshMaterialIndex materialIdx = pos.getMaterialIndex();
			const palette::Material *newMat = materialIdx >= 0 && materialIdx < (int)meshMaterialArray.size() ? &meshMaterialArray[materialIdx]->material : nullptr;
			auto iter = colorMaterials.find(rgba);
			if (iter == colorMaterials.end()) {
				colorMaterials.put(rgba, newMat);
			} else if (newMat && (!iter->value || newMat->mask > iter->value->mask)) {
				colorMaterials.put(rgba, newMat);
			}
		}
		createPalette(colorMaterials, palette);
	} else {
		palette = voxel::getPalette();
	}

	Log::debug("create voxels for %i positions", (int)posMap.size());
	voxel::RawVolume *volume = node.volume();
	palette::PaletteLookup palLookup(palette);
	auto fn = [&palette, volume, &palLookup, &progress, this](int idx, const PosSampling &posSampling) {
		if (stopExecution() || progress.cancelled()) {
			return;
		}
		const color::RGBA rgba = posSampling.getColor(_flattenFactor, _weightedAverage);
		if (rgba.a <= AlphaThreshold) {
			return;
		}
		const uint8_t colorIndex = palLookup.findClosestIndex(rgba);
		const voxel::Voxel voxel = voxel::createVoxel(palette, colorIndex, posSampling.getNormal());
		core_assert_msg_always(volume->setVoxel(idx, voxel), "Failed to set voxel at index %i (%s)", idx, volume->region().toString().c_str());
	};
	posMap.for_parallel(fn);
	if (palette.colorCount() == 1) {
		color::RGBA c = palette.color(0);
		if (c.a == 0) {
			c.a = 255;
			palette.setColor(0, c);
		}
	}
	node.setPalette(palette);
	if (fillHollow) {
		if (stopExecution() || progress.cancelled()) {
			return;
		}
		Log::debug("fill hollows");
		const voxel::Voxel voxel = voxel::createVoxel(palette, FillColorIndex);
		voxelutil::fillHollow(*volume, voxel, &progress);
	}
}

math::Mat3f MeshFormat::ChunkMeshExt::normalMatrix(
		const scenegraph::SceneGraphTransform &transform, const math::Vec3f &scale) const {
	math::Mat3f matrix(1.0f);
	if (applyTransform) {
		matrix = math::Mat3f(transform.worldMatrix());
	}
	matrix = math::Mat3f(math::Vec3f(scale.x, 0, 0), math::Vec3f(0, scale.y, 0), math::Vec3f(0, 0, scale.z)) * matrix;
	if (math::determinant(matrix) == 0.0f) {
		return math::Mat3f(1.0f);
	}
	return math::transpose(math::inverse(matrix));
}

MeshFormat::ChunkMeshExt::ChunkMeshExt(voxel::ChunkMesh *_mesh, const scenegraph::SceneGraphNode &node, bool _applyTransform)
	: mesh(_mesh), name(node.name()), applyTransform(_applyTransform), size(node.region().getDimensionsInVoxels()),
	  pivot(node.pivot()), nodeId(node.id()) {
}

void MeshFormat::ChunkMeshExt::visitByMaterial(
	int materialIndex,
	const std::function<void(const voxel::Mesh &, voxel::IndexType, voxel::IndexType, voxel::IndexType)> &callback)
	const {
	if (!mesh) {
		return;
	}
	for (int i = 0; i < voxel::ChunkMesh::Meshes; ++i) {
		const voxel::Mesh &vmesh = mesh->mesh[i];
		if (vmesh.isEmpty()) {
			continue;
		}
		const int ni = vmesh.getNoOfIndices();
		const voxel::IndexArray &indices = vmesh.getIndexVector();
		for (int j = 0; j < ni; j += 3) {
			const voxel::IndexType i0 = indices[j + 0];
			if (vmesh.getVertex(i0).colorIndex != materialIndex) {
				continue;
			}
			const voxel::IndexType i1 = indices[j + 1];
			const voxel::IndexType i2 = indices[j + 2];
			callback(vmesh, i0, i1, i2);
		}
	}
}

void MeshFormat::InputBounds::calculateAABB(const math::Mat4f &matrix, math::Vec3f &worldMins,
										  math::Vec3f &worldMaxs) const {
	// Each output axis must depend on at most one input axis for transforming
	// only the two local extrema to preserve exact bounds. Do not use an epsilon:
	// even small rotations can mix axes significantly for very large meshes.
	bool axisAligned = true;
	for (int row = 0; row < 3 && axisAligned; ++row) {
		int components = 0;
		for (int col = 0; col < 3; ++col) {
			components += matrix[col][row] != 0.0f ? 1 : 0;
		}
		axisAligned = components <= 1;
	}
	if (axisAligned) {
		const math::Vec3f a(matrix * math::Vec4f(mins - origin, 1.0f));
		const math::Vec3f b(matrix * math::Vec4f(maxs - origin, 1.0f));
		worldMins = math::min(worldMins, math::min(a, b));
		worldMaxs = math::max(worldMaxs, math::max(a, b));
		return;
	}
	for (const math::Vec3f &vertex : vertices) {
		const math::Vec3f pos(matrix * math::Vec4f(vertex - origin, 1.0f));
		worldMins = math::min(worldMins, pos);
		worldMaxs = math::max(worldMaxs, pos);
	}
}

bool MeshFormat::calculateInputBounds(const scenegraph::SceneGraph &sceneGraph, math::Vec3f &mins,
									math::Vec3f &maxs) const {
	mins = math::Vec3f(std::numeric_limits<float>::max());
	maxs = math::Vec3f(std::numeric_limits<float>::lowest());
	bool hasBounds = false;
	for (const InputBounds &bounds : _inputBounds) {
		if (!sceneGraph.hasNode(bounds.nodeId)) {
			continue;
		}
		const math::Mat4f &matrix = sceneGraph.node(bounds.nodeId).transform(0).worldMatrix();
		bounds.calculateAABB(matrix, mins, maxs);
		hasBounds = true;
	}
	return hasBounds;
}

bool MeshFormat::prepareInputScale(const core::String &filename, const io::ArchivePtr &archive,
								 const LoadContext &ctx) {
	// Measure geometry in scene space before voxelizing. Keep only positions
	// until the hierarchy is known, then release them before the real import.
	scenegraph::SceneGraph boundsGraph;
	_collectInputBounds = true;
	const bool loaded = voxelizeGroups(filename, archive, boundsGraph, ctx);
	_collectInputBounds = false;
	if (!loaded) {
		_inputBounds.release();
		return false;
	}
	boundsGraph.updateTransforms();
	math::Vec3f mins, maxs;
	const bool hasBounds = calculateInputBounds(boundsGraph, mins, maxs);
	_inputBounds.release();
	if (hasBounds) {
		_sceneInputScale = getInputScale(mins, maxs);
		_useSceneInputScale = true;
	}
	return true;
}

bool MeshFormat::loadGroups(const core::String &filename, const io::ArchivePtr &archive,
							scenegraph::SceneGraph &sceneGraph, const LoadContext &ctx) {
	ctx.setProgressText(filename.c_str());
	ctx.setProgress(0.0f);
	const bool measureBounds = core::getVar(cfg::VoxformatVoxelSize)->intVal() > 0;
	core::ProgressRange boundsRange(ctx.progressRef(), 0.0f, 0.15f);
	core::ProgressRange voxelRange(ctx.progressRef(), measureBounds ? 0.15f : 0.0f, 1.0f);
	if (measureBounds && !prepareInputScale(filename, archive, ctx.nested(boundsRange))) {
		return false;
	}
	const bool retVal = voxelizeGroups(filename, archive, sceneGraph, ctx.nested(voxelRange));
	_useSceneInputScale = false;
	sceneGraph.updateTransforms();
	ctx.setProgress(1.0f);
	return retVal;
}

/**
 * @param[out] indices The indices of the triangles
 * @param[in] polygons The indices of the polygon
 */
void MeshFormat::triangulatePolygons(const core::DynamicArray<voxel::IndexArray> &polygons,
									const core::DynamicArray<MeshVertex> &vertices,
									voxel::IndexArray &indices) const {
	if (polygons.empty()) {
		Log::debug("No polygons to triangulate");
		return;
	}

	Log::debug("triangulate %i polygons", (int)polygons.size());

	// this code was taken from tinyobjloader - Newell's method for polygon normal
	for (const voxel::IndexArray &p : polygons) {
		const size_t nPolygons = p.size();
		math::Vec3f norm(0.0f);
		for (size_t k = 0; k < nPolygons; ++k) {
			const int i0 = p[k % nPolygons];
			const int i0_2 = p[(k + 1) % nPolygons];
			const math::Vec3f &point1 = vertices[i0].pos;
			const math::Vec3f &point2 = vertices[i0_2].pos;
			const math::Vec3f a(point1 - point2);
			const math::Vec3f b(point1 + point2);
			norm.x += a.y * b.z;
			norm.y += a.z * b.x;
			norm.z += a.x * b.y;
		}
		const float len = math::length(norm);
		if (len <= 0.0f) {
			continue;
		}
		const float invLength = -1.0f / len;
		norm *= invLength;

		const math::Vec3f &axis_w = norm;
		math::Vec3f a;
		if (math::abs(axis_w.x) > 0.9999999f) {
			a = math::Vec3f(0.0f, 1.0f, 0.0f);
		} else {
			a = math::Vec3f(1.0f, 0.0f, 0.0f);
		}
		const math::Vec3f axis_v = math::normalize(math::cross(axis_w, a));
		const math::Vec3f axis_u = math::cross(axis_w, axis_v);
		// TODO: VOXELFORMAT: reduce code duplication with Polygon class
		using Point = std::array<float, 2>;
		using Points = std::vector<Point>;
		Points polyline;
		std::vector<Points> polygon;

		for (size_t k = 0; k < nPolygons; k++) {
			const math::Vec3f &polypoint = vertices[p[k]].pos;
			const math::Vec3f loc(math::dot(polypoint, axis_u), math::dot(polypoint, axis_v), math::dot(polypoint, axis_w));
			polyline.push_back({loc.x, loc.y});
		}

		polygon.push_back(polyline);

		std::vector<voxel::IndexType> indicesEarCut = mapbox::earcut<voxel::IndexType>(polygon);
		core_assert((int)indicesEarCut.size() % 3 == 0);
		Log::debug("triangulated %i tris", (int)indicesEarCut.size() / 3);

		for (size_t k = 0; k < indicesEarCut.size() / 3; k++) {
			// earcut returns local indices (0 to nPolygons-1), map them back to global vertex indices
			const int idx0 = indicesEarCut[3 * k + 0];
			const int idx1 = indicesEarCut[3 * k + 1];
			const int idx2 = indicesEarCut[3 * k + 2];

			indices.push_back(p[idx0]);
			indices.push_back(p[idx1]);
			indices.push_back(p[idx2]);
		}
	}
}

int MeshFormat::collectInputBounds(const core::UUID &uuid, const core::String &name,
								  scenegraph::SceneGraph &sceneGraph, const Mesh &mesh, int parent, bool resetOrigin) const {
	math::Vec3f mins, maxs;
	if (!mesh.calculateAABB(mins, maxs)) {
		return InvalidNodeId;
	}
	scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model, uuid);
	node.setName(name);
	const math::Vec3f origin = resetOrigin ? math::floor(mins) : math::Vec3f(0.0f);
	// Let importers attach properties and transforms without allocating a full volume.
	node.createVolume(voxel::Region(math::Vec3i(0), math::Vec3i(0)));
	node.transform(0).setLocalTranslation(origin);
	const int nodeId = sceneGraph.emplace(core::move(node), parent);
	if (nodeId == InvalidNodeId) {
		return nodeId;
	}
	InputBounds bounds;
	bounds.nodeId = nodeId;
	bounds.origin = origin;
	bounds.mins = mins;
	bounds.maxs = maxs;
	bounds.vertices.reserve(mesh.vertices.size());
	for (const MeshVertex &vertex : mesh.vertices) {
		bounds.vertices.push_back(vertex.pos);
	}
	_inputBounds.push_back(core::move(bounds));
	return nodeId;
}

int MeshFormat::importMesh(const core::UUID &uuid, const core::String &name, scenegraph::SceneGraph &sceneGraph,
						  Mesh &&mesh, int parent, bool resetOrigin, core::IProgress *progress, bool forceFast) const {
	if (_collectInputBounds) {
		return collectInputBounds(uuid, name, sceneGraph, mesh, parent, resetOrigin);
	}
	return voxelizeMesh(uuid, name, sceneGraph, core::move(mesh), parent, resetOrigin, progress, forceFast);
}

int MeshFormat::voxelizeMesh(const core::UUID &uuid, const core::String &name, scenegraph::SceneGraph &sceneGraph, Mesh &&mesh, int parent, bool resetOrigin, core::IProgress *progress, bool forceFast) const {
	core::IProgress &progressRef = core::progressOrNull(progress);
	progressRef.setText(name.c_str());
	core::ProgressRange prepareRange(progressRef, 0.0f, 0.15f);
	core::ProgressRange voxelizeRange(progressRef, 0.15f, 1.0f);
	prepareRange.setProgress(0.0f);

	triangulatePolygons(mesh.polygons, mesh.vertices, mesh.indices);
	Log::debug("Total vertices: %i, indices: %i", (int)mesh.vertices.size(), (int)mesh.indices.size());
	math::Vec3f meshMins, meshMaxs;
	mesh.calculateAABB(meshMins, meshMaxs);
	const math::Vec3f &scale = getInputScale(meshMins, meshMaxs);
	const size_t maxIndices = simplify(mesh.indices, mesh.vertices);
	MeshTriCollection tris;
	tris.reserve(maxIndices / 3);
	const int triTotal = (int)(maxIndices / 3);
	int triBuilt = 0;
	for (size_t i = 0; i < maxIndices; i += 3) {
		if (progressRef.cancelled()) {
			return InvalidNodeId;
		}
		voxelformat::MeshTri meshTri;
		const MeshVertex &vertex0 = mesh.vertices[mesh.indices[i + 0]];
		const MeshVertex &vertex1 = mesh.vertices[mesh.indices[i + 1]];
		const MeshVertex &vertex2 = mesh.vertices[mesh.indices[i + 2]];
		if (vertex0.materialIdx != vertex1.materialIdx ||
			vertex0.materialIdx != vertex2.materialIdx) {
			Log::warn("Different materials for triangle vertices is not supported, falling back to first vertex material");
		}
		meshTri.materialIdx = vertex0.materialIdx;
		meshTri.setUVs(vertex0.uv, vertex1.uv, vertex2.uv);
		// not all formats provide a color value
		if (vertex0.color.a > 0 && vertex1.color.a > 0 && vertex2.color.a > 0) {
			meshTri.setColor(vertex0.color, vertex1.color, vertex2.color);
		}
		meshTri.setVertices(vertex0.pos, vertex1.pos, vertex2.pos);
		meshTri.scaleVertices(scale);
		tris.emplace_back(core::move(meshTri));
		reportTriProgress(&prepareRange, triBuilt++, triTotal);
	}
	mesh.clearAfterTriangulation();
	prepareRange.setProgress(1.0f);
	return voxelizeNode(uuid, name, sceneGraph, core::move(tris), mesh.materials, parent, resetOrigin, &voxelizeRange, forceFast);
}

int MeshFormat::voxelizePointCloud(const core::String &filename, scenegraph::SceneGraph &sceneGraph,
									PointCloud &&vertices) const {
	math::Vec3f rawMins{std::numeric_limits<float>::max()};
	math::Vec3f rawMaxs{std::numeric_limits<float>::lowest()};
	for (const PointCloudVertex &v : vertices) {
		rawMins = math::min(rawMins, v.position);
		rawMaxs = math::max(rawMaxs, v.position);
	}
	const math::Vec3f scale = getInputScale(rawMins, rawMaxs);
	math::Vec3f mins{std::numeric_limits<float>::max()};
	math::Vec3f maxs{std::numeric_limits<float>::lowest()};
	for (PointCloudVertex &v : vertices) {
		v.position *= scale;
		mins = math::min(mins, v.position);
		maxs = math::max(maxs, v.position);
	}
	const int pointSize = core_max(1, core::getVar(cfg::VoxformatPointCloudSize)->intVal());
	const voxel::Region region(math::floor(mins), math::ceil(maxs) + math::Vec3f((float)(pointSize - 1)));
	if (!checkValidRegion(region)) {
		Log::error("Invalid region: %s", region.toString().c_str());
		return InvalidNodeId;
	}
	simplifyPointCloud(vertices);

	voxel::RawVolume *v = new voxel::RawVolume(region);
	const palette::Palette &palette = voxel::getPalette();
	palette::PaletteLookup palLookup(palette);
	auto fn = [&vertices, &palLookup, &palette, pointSize, v](int start, int end) {
		for (int i = start; i < end; ++i) {
			if (stopExecution()) {
				return;
			}
			const PointCloudVertex &vertex = vertices[i];
			const math::Vec3i pos = math::round(vertex.position);
			const voxel::Voxel voxel = voxel::createVoxel(palette, palLookup.findClosestIndex(vertex.color));
			if (pointSize == 1) {
				v->setVoxel(pos, voxel);
				return;
			}
			voxel::RawVolume::Sampler sampler(v);
			sampler.setPosition(pos);
			for (int z = 0; z < pointSize; ++z) {
				voxel::RawVolume::Sampler sampler2 = sampler;
				for (int y = 0; y < pointSize; ++y) {
					voxel::RawVolume::Sampler sampler3 = sampler2;
					for (int x = 0; x < pointSize; ++x) {
						sampler3.setVoxel(voxel);
						sampler3.movePositiveX();
					}
					sampler2.movePositiveY();
				}
				sampler.movePositiveZ();
			}
		}
	};
	app::for_parallel(0, vertices.size(), fn);
	vertices.release();

	scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
	node.setVolume(v);
	node.setName(core::string::extractFilename(filename));
	node.setPalette(palette);
	return sceneGraph.emplace(core::move(node));
}

size_t MeshFormat::simplify(voxel::IndexArray &indices, const core::DynamicArray<MeshVertex> &vertices) const {
	if (!core::getVar(cfg::VoxformatMeshSimplify)->boolVal()) {
		return indices.size();
	}
	const float simplifyRatio = core::getVar(cfg::VoxformatMeshSimplifyRatio)->floatVal();
	if (simplifyRatio <= 0.0f || simplifyRatio >= 1.0f || indices.size() < 9u || vertices.empty()) {
		return indices.size();
	}

	const size_t oldIndexCount = indices.size();
	const size_t vertexCount = vertices.size();
	const size_t targetIndexCount = core_max((size_t)3, (size_t)((float)oldIndexCount * simplifyRatio));
	const float targetError = 1e-2f;
	// Attribute-aware path preserves colors/UVs/materials better than sloppy for voxelization.
	constexpr size_t attributeCount = 7;
	constexpr size_t attributeStride = attributeCount * sizeof(float);
	static const float attributeWeights[attributeCount] = {
		10.0f, 10.0f, 10.0f, 5.0f, // rgba
		4.0f,  4.0f,			   // uv
		8.0f					   // material
	};
	core::Buffer<float> attributes(vertexCount * attributeCount);
	for (size_t i = 0; i < vertexCount; ++i) {
		const MeshVertex &vertex = vertices[i];
		attributes[i * attributeCount + 0] = (float)vertex.color.r / 255.0f;
		attributes[i * attributeCount + 1] = (float)vertex.color.g / 255.0f;
		attributes[i * attributeCount + 2] = (float)vertex.color.b / 255.0f;
		attributes[i * attributeCount + 3] = (float)vertex.color.a / 255.0f;
		attributes[i * attributeCount + 4] = vertex.uv.x;
		attributes[i * attributeCount + 5] = vertex.uv.y;
		attributes[i * attributeCount + 6] = (float)vertex.materialIdx;
	}

	voxel::IndexArray simplifiedIndices;
	simplifiedIndices.resize(oldIndexCount);
	const unsigned int options =
		meshopt_SimplifyLockBorder | meshopt_SimplifyErrorClamped | meshopt_SimplifyPermissive;
	float resultError = 0.0f;
	const size_t maxIndices = meshopt_simplifyWithAttributes(
		simplifiedIndices.data(), indices.data(), oldIndexCount, &vertices.data()->pos.x, vertexCount,
		sizeof(MeshVertex), attributes.data(), attributeStride, attributeWeights, attributeCount, nullptr,
		targetIndexCount, targetError, options, &resultError);
	Log::debug("Simplified mesh - reducing indices from %i to %i (target %i): result error %f", (int)oldIndexCount,
			   (int)maxIndices, (int)targetIndexCount, resultError);
	if (maxIndices < oldIndexCount && maxIndices >= 3u) {
		simplifiedIndices.resize(maxIndices);
		indices = core::move(simplifiedIndices);
		return maxIndices;
	}
	return oldIndexCount;
}

void MeshFormat::simplifyPointCloud(PointCloud &vertices) const {
	if (!core::getVar(cfg::VoxformatMeshSimplify)->boolVal()) {
		return;
	}
	if (vertices.empty()) {
		return;
	}

	// TODO: VOXELFORMAT: implement point cloud simplification using meshopt_simplifyPoints - our color is unsigned int,
	// meshoptimizer expects 3 or 4 float values for the color
}

bool MeshFormat::savePointClouds(const scenegraph::SceneGraph &sceneGraph, const core::String &filename,
								 const io::ArchivePtr &archive, const math::Vec3f &scale,
								 bool withColor) const {
	const bool applyTransform = core::getVar(cfg::VoxformatTransform)->boolVal();
	const int pointSize = core_max(1, core::getVar(cfg::VoxformatPointCloudSize)->intVal());
	PointCloud pointCloud;
	for (auto iter = sceneGraph.beginAll(); iter != sceneGraph.end(); ++iter) {
		const scenegraph::SceneGraphNode &node = *iter;
		if (node.isPointNode()) {
			PointCloudVertex point;
			if (applyTransform) {
				point.position = sceneGraph.transformForFrame(node, 0).worldTranslation();
			} else {
				point.position = node.transform(0).localTranslation();
			}
			point.color = node.color();
			pointCloud.push_back(point);
			continue;
		}
		if (!node.isAnyModelNode()) {
			continue;
		}

		const voxel::RawVolume *volume = sceneGraph.resolveVolume(node);
		if (volume == nullptr) {
			continue;
		}
		const palette::Palette &palette = sceneGraph.resolvePalette(node);
		const voxel::Region region = sceneGraph.resolveRegion(node);
		const math::Vec3f dimensions(region.getDimensionsInVoxels());
		const math::Mat4f worldMatrix = sceneGraph.transformForFrame(node, 0).calculateWorldMatrix(node.pivot(), dimensions);
		if (pointSize <= 1) {
			voxelutil::visitVolume(*volume, [&pointCloud, &palette, applyTransform, &worldMatrix] (int x, int y, int z, const voxel::Voxel &voxel) {
				PointCloudVertex point;
				point.position = math::Vec3f((float)x + 0.5f, (float)y + 0.5f, (float)z + 0.5f);
				if (applyTransform) {
					point.position = math::Vec3f(worldMatrix * math::Vec4f(point.position, 1.0f));
				}
				point.color = palette.color(voxel.getColor());
				pointCloud.push_back(point);
			}, voxelutil::VisitSolid());
		} else {
			const math::Vec3i &lower = region.getLowerCorner();
			const math::Vec3i &upper = region.getUpperCorner();
			voxel::RawVolume::Sampler sampler(volume);
			for (int z = lower.z; z <= upper.z; z += pointSize) {
				for (int y = lower.y; y <= upper.y; y += pointSize) {
					for (int x = lower.x; x <= upper.x; x += pointSize) {
						const int maxX = math::min(x + pointSize - 1, upper.x);
						const int maxY = math::min(y + pointSize - 1, upper.y);
						const int maxZ = math::min(z + pointSize - 1, upper.z);
						const math::Vec3f srcPos((float)x + (float)(maxX - x + 1) * 0.5f,
											  (float)y + (float)(maxY - y + 1) * 0.5f,
											  (float)z + (float)(maxZ - z + 1) * 0.5f);
						const voxel::Voxel v = voxel::sampleVoxel(sampler, voxel::VoxelSampling::Linear, srcPos);
						if (voxel::isAir(v.getMaterial())) {
							continue;
						}
						PointCloudVertex point;
						point.position = srcPos;
						if (applyTransform) {
							point.position = math::Vec3f(worldMatrix * math::Vec4f(point.position, 1.0f));
						}
						point.color = palette.color(v.getColor());
						pointCloud.push_back(point);
					}
				}
			}
		}
	}

	if (pointCloud.empty()) {
		Log::warn("Empty scene can't get saved as point cloud");
		return false;
	}
	return savePointCloud(sceneGraph, pointCloud, filename, archive, scale, withColor);
}

namespace {

struct QuantizedPosKey {
	int64_t x;
	int64_t y;
	int64_t z;
	bool operator==(const QuantizedPosKey &o) const {
		return x == o.x && y == o.y && z == o.z;
	}
};

struct QuantizedPosHash {
	size_t operator()(const QuantizedPosKey &k) const {
		uint64_t h = (uint64_t)k.x * 73856093ull;
		h ^= (uint64_t)k.y * 19349663ull;
		h ^= (uint64_t)k.z * 83492791ull;
		return (size_t)h;
	}
};

struct PairKey {
	int64_t a;
	int64_t b;
	bool operator==(const PairKey &o) const {
		return a == o.a && b == o.b;
	}
};

struct PairKeyHash {
	size_t operator()(const PairKey &k) const {
		return (size_t)(((uint64_t)k.a * 73856093ull) ^ ((uint64_t)k.b * 19349663ull));
	}
};

struct EdgeKeyHash {
	size_t operator()(uint64_t k) const {
		return (size_t)((k ^ (k >> 32)) * 2654435761ull);
	}
};

static inline uint64_t makeEdgeKey(int u, int v) {
	return ((uint64_t)(uint32_t)u << 32) | (uint64_t)(uint32_t)v;
}

struct SplitPoint {
	int posIdx;
	double t;
};

static void buildQuantizedPositions(const voxel::VertexArray &vertices, core::DynamicArray<math::Vec3f> &uniquePos,
									core::DynamicArray<QuantizedPosKey> &uniqueQPos,
									core::DynamicArray<int> &vertPosId) {
	constexpr double QuantScale = 10000.0;
	uniquePos.clear();
	uniqueQPos.clear();
	uniquePos.reserve(vertices.size());
	uniqueQPos.reserve(vertices.size());
	vertPosId.resize(vertices.size());
	core::Map<QuantizedPosKey, int, 1031, QuantizedPosHash> posMap(core_max(16, (int)vertices.size()));
	for (size_t vi = 0; vi < vertices.size(); ++vi) {
		const math::Vec3f &pos = vertices[vi].position;
		const QuantizedPosKey key{
			(int64_t)math::round((double)pos.x * QuantScale),
			(int64_t)math::round((double)pos.y * QuantScale),
			(int64_t)math::round((double)pos.z * QuantScale)
		};
		auto it = posMap.find(key);
		if (it != posMap.end()) {
			vertPosId[vi] = it->value;
		} else {
			const int id = (int)uniquePos.size();
			uniquePos.push_back(pos);
			uniqueQPos.push_back(key);
			posMap.put(key, id);
			vertPosId[vi] = id;
		}
	}
}

static void splitTJunctions(voxel::Mesh &mesh) {
	voxel::VertexArray &vertices = mesh.getVertexVector();
	voxel::IndexArray &indices = mesh.getIndexVector();
	if (mesh.isEmpty() || vertices.empty() || indices.size() % 3u != 0u) {
		return;
	}

	core::DynamicArray<math::Vec3f> uniquePos;
	core::DynamicArray<QuantizedPosKey> uniqueQPos;
	core::DynamicArray<int> vertPosId;
	buildQuantizedPositions(vertices, uniquePos, uniqueQPos, vertPosId);

	core::Map<uint64_t, int, 1031, EdgeKeyHash> edgeCounts(core_max(16, (int)indices.size()));
	for (size_t i = 0; i < indices.size(); i += 3) {
		const int p0 = vertPosId[indices[i]];
		const int p1 = vertPosId[indices[i + 1]];
		const int p2 = vertPosId[indices[i + 2]];
		if (p0 == p1 || p1 == p2 || p2 == p0) {
			continue;
		}
		const uint64_t edges[3] = {
			makeEdgeKey(p0, p1),
			makeEdgeKey(p1, p2),
			makeEdgeKey(p2, p0)
		};
		for (int e = 0; e < 3; ++e) {
			auto iter = edgeCounts.find(edges[e]);
			edgeCounts.put(edges[e], iter != edgeCounts.end() ? iter->value + 1 : 1);
		}
	}

	auto isOpenEdge = [&edgeCounts](int pu, int pv) -> bool {
		auto itFwd = edgeCounts.find(makeEdgeKey(pu, pv));
		auto itRev = edgeCounts.find(makeEdgeKey(pv, pu));
		const int cFwd = itFwd != edgeCounts.end() ? itFwd->value : 0;
		const int cRev = itRev != edgeCounts.end() ? itRev->value : 0;
		return cFwd != cRev;
	};

	core::DynamicArray<uint8_t> isOpenPos;
	isOpenPos.resize(uniquePos.size());
	isOpenPos.fill(0);
	bool anyOpen = false;
	for (auto iter = edgeCounts.begin(); iter != edgeCounts.end(); ++iter) {
		const uint64_t key = iter->key;
		const int pu = (int)(uint32_t)(key >> 32);
		const int pv = (int)(uint32_t)(key & 0xffffffffull);
		auto revIter = edgeCounts.find(makeEdgeKey(pv, pu));
		const int revCount = revIter != edgeCounts.end() ? revIter->value : 0;
		if (iter->value != revCount) {
			isOpenPos[pu] = 1;
			isOpenPos[pv] = 1;
			anyOpen = true;
		}
	}
	if (!anyOpen) {
		return;
	}

	core::DynamicArray<int> openPosList;
	openPosList.reserve(uniquePos.size());
	for (int i = 0; i < (int)isOpenPos.size(); ++i) {
		if (isOpenPos[i] != 0) {
			openPosList.push_back(i);
		}
	}

	const int openMapCap = core_max(4096, (int)openPosList.size());
	core::Map<PairKey, int, 1031, PairKeyHash> headYZ(openMapCap);
	core::Map<PairKey, int, 1031, PairKeyHash> headXZ(openMapCap);
	core::Map<PairKey, int, 1031, PairKeyHash> headXY(openMapCap);
	core::DynamicArray<int> nextYZ;
	core::DynamicArray<int> nextXZ;
	core::DynamicArray<int> nextXY;
	nextYZ.resize(uniquePos.size());
	nextYZ.fill(-1);
	nextXZ.resize(uniquePos.size());
	nextXZ.fill(-1);
	nextXY.resize(uniquePos.size());
	nextXY.fill(-1);

	for (int pi : openPosList) {
		const QuantizedPosKey &q = uniqueQPos[pi];
		{
			const PairKey k{q.y, q.z};
			auto it = headYZ.find(k);
			nextYZ[pi] = it != headYZ.end() ? it->value : -1;
			headYZ.put(k, pi);
		}
		{
			const PairKey k{q.x, q.z};
			auto it = headXZ.find(k);
			nextXZ[pi] = it != headXZ.end() ? it->value : -1;
			headXZ.put(k, pi);
		}
		{
			const PairKey k{q.x, q.y};
			auto it = headXY.find(k);
			nextXY[pi] = it != headXY.end() ? it->value : -1;
			headXY.put(k, pi);
		}
	}

	voxel::NormalArray &normals = mesh.getNormalVector();
	voxel::UVArray &uvs = mesh.getUVVector();
	const bool hasUVs = !uvs.empty() && uvs.size() == vertices.size();
	const bool hasNormals = !normals.empty() && normals.size() == vertices.size();

	core::DynamicArray<SplitPoint> splits;
	core::DynamicArray<voxel::IndexType> splitVertIndices;
	for (int pass = 0; pass < 3; ++pass) {
		bool anySplit = false;
		voxel::IndexArray nextIndices;
		nextIndices.reserve(indices.size());

		for (size_t idx = 0; idx < indices.size(); idx += 3) {
			const voxel::IndexType t0 = indices[idx];
			const voxel::IndexType t1 = indices[idx + 1];
			const voxel::IndexType t2 = indices[idx + 2];
			const voxel::IndexType triVerts[3][3] = {
				{t0, t1, t2},
				{t1, t2, t0},
				{t2, t0, t1}
			};
			bool triSplit = false;
			const int tp0 = vertPosId[t0];
			const int tp1 = vertPosId[t1];
			const int tp2 = vertPosId[t2];
			if (tp0 != tp1 && tp1 != tp2 && tp2 != tp0) {
				for (int e = 0; e < 3; ++e) {
					const voxel::IndexType u = triVerts[e][0];
					const voxel::IndexType v = triVerts[e][1];
					const voxel::IndexType w = triVerts[e][2];
					const int pu = vertPosId[u];
					const int pv = vertPosId[v];
					const int pw = vertPosId[w];
					if (!isOpenEdge(pu, pv)) {
						continue;
					}
					const QuantizedPosKey &qu = uniqueQPos[pu];
					const QuantizedPosKey &qv = uniqueQPos[pv];
					splits.clear();

					if (qu.y == qv.y && qu.z == qv.z && qu.x != qv.x) {
						const int64_t lo = qu.x < qv.x ? qu.x : qv.x;
						const int64_t hi = qu.x > qv.x ? qu.x : qv.x;
						auto it = headYZ.find(PairKey{qu.y, qu.z});
						for (int pi = it != headYZ.end() ? it->value : -1; pi >= 0; pi = nextYZ[pi]) {
							if (pi == pu || pi == pv || pi == pw) {
								continue;
							}
							const int64_t qx = uniqueQPos[pi].x;
							if (qx > lo && qx < hi) {
								const double t = (double)(qx - qu.x) / (double)(qv.x - qu.x);
								splits.push_back(SplitPoint{pi, t});
							}
						}
					} else if (qu.x == qv.x && qu.z == qv.z && qu.y != qv.y) {
						const int64_t lo = qu.y < qv.y ? qu.y : qv.y;
						const int64_t hi = qu.y > qv.y ? qu.y : qv.y;
						auto it = headXZ.find(PairKey{qu.x, qu.z});
						for (int pi = it != headXZ.end() ? it->value : -1; pi >= 0; pi = nextXZ[pi]) {
							if (pi == pu || pi == pv || pi == pw) {
								continue;
							}
							const int64_t qy = uniqueQPos[pi].y;
							if (qy > lo && qy < hi) {
								const double t = (double)(qy - qu.y) / (double)(qv.y - qu.y);
								splits.push_back(SplitPoint{pi, t});
							}
						}
					} else if (qu.x == qv.x && qu.y == qv.y && qu.z != qv.z) {
						const int64_t lo = qu.z < qv.z ? qu.z : qv.z;
						const int64_t hi = qu.z > qv.z ? qu.z : qv.z;
						auto it = headXY.find(PairKey{qu.x, qu.y});
						for (int pi = it != headXY.end() ? it->value : -1; pi >= 0; pi = nextXY[pi]) {
							if (pi == pu || pi == pv || pi == pw) {
								continue;
							}
							const int64_t qz = uniqueQPos[pi].z;
							if (qz > lo && qz < hi) {
								const double t = (double)(qz - qu.z) / (double)(qv.z - qu.z);
								splits.push_back(SplitPoint{pi, t});
							}
						}
					} else if (openPosList.size() <= 4096) {
						const math::Vec3f &au = uniquePos[pu];
						const math::Vec3f &av = uniquePos[pv];
						const double abx = (double)av.x - (double)au.x;
						const double aby = (double)av.y - (double)au.y;
						const double abz = (double)av.z - (double)au.z;
						const double ab2 = abx * abx + aby * aby + abz * abz;
						if (ab2 > 1e-10) {
							const float minX = core_min(au.x, av.x) - 1e-4f;
							const float maxX = core_max(au.x, av.x) + 1e-4f;
							const float minY = core_min(au.y, av.y) - 1e-4f;
							const float maxY = core_max(au.y, av.y) + 1e-4f;
							const float minZ = core_min(au.z, av.z) - 1e-4f;
							const float maxZ = core_max(au.z, av.z) + 1e-4f;
							for (int pi : openPosList) {
								if (pi == pu || pi == pv || pi == pw) {
									continue;
								}
								const math::Vec3f &p = uniquePos[pi];
								if (p.x < minX || p.x > maxX || p.y < minY || p.y > maxY || p.z < minZ || p.z > maxZ) {
									continue;
								}
								const double apx = (double)p.x - (double)au.x;
								const double apy = (double)p.y - (double)au.y;
								const double apz = (double)p.z - (double)au.z;
								const double t = (apx * abx + apy * aby + apz * abz) / ab2;
								if (t <= 1e-5 || t >= 1.0 - 1e-5) {
									continue;
								}
								const double dx = (double)au.x + t * abx - (double)p.x;
								const double dy = (double)au.y + t * aby - (double)p.y;
								const double dz = (double)au.z + t * abz - (double)p.z;
								if (dx * dx + dy * dy + dz * dz < 1e-8) {
									splits.push_back(SplitPoint{pi, t});
								}
							}
						}
					}

					if (!splits.empty()) {
						for (size_t i = 1; i < splits.size(); ++i) {
							const SplitPoint key = splits[i];
							size_t j = i;
							while (j > 0 && splits[j - 1].t > key.t) {
								splits[j] = splits[j - 1];
								--j;
							}
							splits[j] = key;
						}
						splitVertIndices.clear();
						splitVertIndices.reserve(splits.size());
						for (const SplitPoint &sp : splits) {
							voxel::VoxelVertex nv = vertices[u];
							nv.position = uniquePos[sp.posIdx];
							const double ao = (1.0 - sp.t) * (double)vertices[u].ambientOcclusion +
											  sp.t * (double)vertices[v].ambientOcclusion;
							nv.ambientOcclusion = (uint8_t)math::clamp((int)math::round(ao), 0, 3);
							const voxel::IndexType newIdx = (voxel::IndexType)vertices.size();
							vertices.push_back(nv);
							vertPosId.push_back(sp.posIdx);
							if (hasUVs) {
								uvs.push_back(uvs[u] * (float)(1.0 - sp.t) + uvs[v] * (float)sp.t);
							}
							if (hasNormals) {
								const math::Vec3f n =
									normals[u] * (float)(1.0 - sp.t) + normals[v] * (float)sp.t;
								normals.push_back(math::dot(n, n) > math::epsilonSqf ? math::normalize(n) : normals[u]);
							}
							splitVertIndices.push_back(newIdx);
						}
						voxel::IndexType prev = u;
						for (const voxel::IndexType nextV : splitVertIndices) {
							nextIndices.push_back(prev);
							nextIndices.push_back(nextV);
							nextIndices.push_back(w);
							prev = nextV;
						}
						nextIndices.push_back(prev);
						nextIndices.push_back(v);
						nextIndices.push_back(w);
						triSplit = true;
						anySplit = true;
						break;
					}
				}
			}
			if (!triSplit) {
				nextIndices.push_back(t0);
				nextIndices.push_back(t1);
				nextIndices.push_back(t2);
			}
		}

		indices = core::move(nextIndices);
		if (!anySplit) {
			break;
		}
	}
}

static inline uint64_t makeUndirPosKey(int a, int b) {
	const int lo = a < b ? a : b;
	const int hi = a < b ? b : a;
	return makeEdgeKey(lo, hi);
}

struct NonManifoldHalfEdge {
	int tri;
	int oppPos;
	voxel::IndexType uVert;
	voxel::IndexType vVert;
	voxel::IndexType oppVert;
	bool fwd;
	int next;
};

struct NonManifoldAngleEntry {
	int heIdx;
	double ang;
};

// Repair remaining non-manifold edges (such as genus-1 diagonal pinch edges where both endpoints
// belong to one vertex fan) by beveling secondary triangle pairs slightly inward at the midpoint.
static void repairNonManifoldEdges(voxel::Mesh &mesh) {
	voxel::VertexArray &vertices = mesh.getVertexVector();
	voxel::IndexArray &indices = mesh.getIndexVector();
	voxel::UVArray &uvs = mesh.getUVVector();
	voxel::NormalArray &normals = mesh.getNormalVector();
	if (mesh.isEmpty() || vertices.empty() || indices.size() % 3u != 0u) {
		return;
	}
	const bool hasUVs = !uvs.empty() && uvs.size() == vertices.size();
	const bool hasNormals = !normals.empty() && normals.size() == vertices.size();

	core::DynamicArray<math::Vec3f> uniquePos;
	core::DynamicArray<QuantizedPosKey> uniqueQPos;
	core::DynamicArray<int> vertPosId;
	core::DynamicArray<NonManifoldHalfEdge> halfEdges;
	core::DynamicArray<uint64_t> undirKeys;
	core::DynamicArray<uint8_t> triTouched;
	core::DynamicArray<int> inc;
	core::DynamicArray<NonManifoldAngleEntry> ordered;

	for (int pass = 0; pass < 4; ++pass) {
		buildQuantizedPositions(vertices, uniquePos, uniqueQPos, vertPosId);
		const int triCount = (int)(indices.size() / 3u);
		if (triCount <= 0) {
			break;
		}

		halfEdges.clear();
		halfEdges.reserve((size_t)triCount * 3u);
		undirKeys.clear();
		undirKeys.reserve((size_t)triCount * 2u);
		core::Map<uint64_t, int, 1031, EdgeKeyHash> undirHead(core_max(16, triCount * 3));

		for (int ti = 0; ti < triCount; ++ti) {
			const voxel::IndexType iv[3] = {
				indices[(size_t)ti * 3u + 0u],
				indices[(size_t)ti * 3u + 1u],
				indices[(size_t)ti * 3u + 2u]
			};
			const int pv[3] = {vertPosId[iv[0]], vertPosId[iv[1]], vertPosId[iv[2]]};
			if (pv[0] == pv[1] || pv[1] == pv[2] || pv[2] == pv[0]) {
				continue;
			}
			for (int ei = 0; ei < 3; ++ei) {
				const int ni = (ei + 1) % 3;
				const int oi = (ei + 2) % 3;
				const int pu = pv[ei];
				const int pvNext = pv[ni];
				const uint64_t key = makeUndirPosKey(pu, pvNext);
				auto it = undirHead.find(key);
				int prevHead = -1;
				if (it == undirHead.end()) {
					undirKeys.push_back(key);
				} else {
					prevHead = it->value;
				}
				const int heIdx = (int)halfEdges.size();
				halfEdges.push_back(NonManifoldHalfEdge{ti, pv[oi], iv[ei], iv[ni], iv[oi], pu < pvNext, prevHead});
				undirHead.put(key, heIdx);
			}
		}

		triTouched.resize((size_t)triCount);
		triTouched.fill(0);
		bool anySplit = false;

		auto makeMidVertex = [&](voxel::IndexType uVert, voxel::IndexType vVert, const math::Vec3f &midPos) {
			voxel::VoxelVertex nv = vertices[uVert];
			nv.position = midPos;
			const double ao = 0.5 * ((double)vertices[uVert].ambientOcclusion + (double)vertices[vVert].ambientOcclusion);
			nv.ambientOcclusion = (uint8_t)math::clamp((int)math::round(ao), 0, 3);
			const voxel::IndexType newIdx = (voxel::IndexType)vertices.size();
			vertices.push_back(nv);
			if (hasUVs) {
				const math::Vec2f uv = (uvs[uVert] + uvs[vVert]) * 0.5f;
				uvs.push_back(uv);
			}
			if (hasNormals) {
				const math::Vec3f n = normals[uVert] + normals[vVert];
				const math::Vec3f fallback = normals[uVert];
				normals.push_back(math::dot(n, n) > math::epsilonSqf ? math::normalize(n) : fallback);
			}
			return newIdx;
		};

		for (const uint64_t key : undirKeys) {
			auto it = undirHead.find(key);
			if (it == undirHead.end()) {
				continue;
			}
			inc.clear();
			for (int heIdx = it->value; heIdx >= 0; heIdx = halfEdges[heIdx].next) {
				inc.push_back(heIdx);
			}
			if (inc.size() < 4u || (inc.size() % 2u) != 0u) {
				continue;
			}
			const int lo = (int)(uint32_t)(key >> 32);
			const int hi = (int)(uint32_t)(key & 0xffffffffull);
			const math::Vec3f diff = uniquePos[hi] - uniquePos[lo];
			const float lenSq = math::dot(diff, diff);
			if (lenSq <= math::epsilonSqf) {
				continue;
			}
			const float edgeLen = math::sqrt(lenSq);
			const math::Vec3f dir = diff / edgeLen;
			const math::Vec3f ref =
				math::abs(dir.x) < 0.9f ? math::Vec3f(1.0f, 0.0f, 0.0f) : math::Vec3f(0.0f, 1.0f, 0.0f);
			const math::Vec3f b1 = math::normalize(math::cross(dir, ref));
			const math::Vec3f b2 = math::cross(dir, b1);

			ordered.clear();
			ordered.reserve(inc.size());
			for (int heIdx : inc) {
				const math::Vec3f vOpp = uniquePos[halfEdges[heIdx].oppPos] - uniquePos[lo];
				const math::Vec3f perp = vOpp - dir * math::dot(vOpp, dir);
				const math::Vec3f w = math::dot(perp, perp) > math::epsilonSqf ? math::normalize(perp) : b1;
				const double ang = math::atan((double)math::dot(w, b2), (double)math::dot(w, b1));
				ordered.push_back(NonManifoldAngleEntry{heIdx, ang});
			}
			for (size_t i = 1; i < ordered.size(); ++i) {
				const NonManifoldAngleEntry k = ordered[i];
				size_t j = i;
				while (j > 0 && ordered[j - 1].ang > k.ang) {
					ordered[j] = ordered[j - 1];
					--j;
				}
				ordered[j] = k;
			}

			const size_t n = ordered.size();
			int pairIdx = 0;
			for (size_t idx = 0; idx < n; ++idx) {
				const NonManifoldHalfEdge &cur = halfEdges[ordered[idx].heIdx];
				if (cur.fwd) {
					continue;
				}
				const NonManifoldHalfEdge &nxt = halfEdges[ordered[(idx + 1u) % n].heIdx];
				if (!nxt.fwd) {
					continue;
				}
				if (pairIdx == 0) {
					++pairIdx;
					continue;
				}
				++pairIdx;
				if (cur.tri == nxt.tri || triTouched[cur.tri] != 0 || triTouched[nxt.tri] != 0) {
					continue;
				}
				const math::Vec3f vF = uniquePos[nxt.oppPos] - uniquePos[lo];
				const math::Vec3f pF = vF - dir * math::dot(vF, dir);
				const math::Vec3f uF = math::dot(pF, pF) > math::epsilonSqf ? math::normalize(pF) : b1;
				const math::Vec3f vR = uniquePos[cur.oppPos] - uniquePos[lo];
				const math::Vec3f pR = vR - dir * math::dot(vR, dir);
				const math::Vec3f uR = math::dot(pR, pR) > math::epsilonSqf ? math::normalize(pR) : b1;
				const math::Vec3f bisector = uF + uR;
				const math::Vec3f offsetDir = math::dot(bisector, bisector) > math::epsilonSqf
												  ? math::normalize(bisector)
												  : math::normalize(math::cross(dir, uF));
				const float bevel = math::clamp(edgeLen * 1e-3f, 5e-4f, 1e-3f);
				const math::Vec3f midPos = (uniquePos[lo] + uniquePos[hi]) * 0.5f + offsetDir * bevel;

				const voxel::IndexType midFwd = makeMidVertex(nxt.uVert, nxt.vVert, midPos);
				const voxel::IndexType midRev = makeMidVertex(cur.uVert, cur.vVert, midPos);

				indices[(size_t)nxt.tri * 3u + 0u] = nxt.uVert;
				indices[(size_t)nxt.tri * 3u + 1u] = midFwd;
				indices[(size_t)nxt.tri * 3u + 2u] = nxt.oppVert;
				indices.push_back(midFwd);
				indices.push_back(nxt.vVert);
				indices.push_back(nxt.oppVert);

				indices[(size_t)cur.tri * 3u + 0u] = cur.uVert;
				indices[(size_t)cur.tri * 3u + 1u] = midRev;
				indices[(size_t)cur.tri * 3u + 2u] = cur.oppVert;
				indices.push_back(midRev);
				indices.push_back(cur.vVert);
				indices.push_back(cur.oppVert);

				triTouched[nxt.tri] = 1;
				triTouched[cur.tri] = 1;
				anySplit = true;
			}
		}
		if (!anySplit) {
			break;
		}
	}
}

} // namespace

bool MeshFormat::voxelizeGroups(const core::String &filename, const io::ArchivePtr &, scenegraph::SceneGraph &,
								const LoadContext &) {
	Log::debug("Mesh %s can't get voxelized yet", filename.c_str());
	return false;
}

bool MeshFormat::saveGroups(const scenegraph::SceneGraph &sceneGraph, const core::String &filename,
							const io::ArchivePtr &archive, const SaveContext &saveCtx) {
	const bool withColor = core::getVar(cfg::VoxformatWithColor)->boolVal();
	core::IProgress &progress = saveCtx.progressRef();
	progress.setText("mesh");
	if (core::getVar(cfg::VoxformatPointCloud)->boolVal()) {
		progress.setProgress(0.0f);
		const bool ok = savePointClouds(sceneGraph, filename, archive, math::Vec3f(1.0f), withColor);
		progress.setProgress(1.0f);
		return ok;
	}

	const bool quads = core::getVar(cfg::VoxformatQuads)->boolVal();
	const bool withTexCoords = core::getVar(cfg::VoxformatWithtexcoords)->boolVal();
	const voxel::SurfaceExtractionType type =
		(voxel::SurfaceExtractionType)core::getVar(cfg::VoxformatMeshMode)->intVal();

	core::ProgressRange extractRange(progress, 0.0f, 0.85f);
	core::ProgressRange writeRange(progress, 0.85f, 1.0f);
	extractRange.setProgress(0.0f);

	ChunkMeshes meshes;
	core::DynamicArray<int> modelNodeIds;
	modelNodeIds.reserve(sceneGraph.nodes().size());
	for (const auto &entry : sceneGraph.nodes()) {
		if (entry->value.isAnyModelNode()) {
			modelNodeIds.push_back(entry->value.id());
		}
	}
	meshes.resize(modelNodeIds.size());
	// TODO: VOXELFORMAT: this could get optimized by re-using the same mesh for multiple nodes (in case of reference
	// nodes)
	const io::FormatDescription *desc = io::getDescription(filename, 0, voxelSave());
	const bool supportsNormals = desc && (desc->flags & VOX_FORMAT_FLAG_NORMALS);
	const bool exportQuads =
		(type == voxel::SurfaceExtractionType::Cubic) && quads && (!desc || FormatConfig::meshSaveSupportsQuads(*desc));
	const bool fixTJunctions = forceFixTJunctions() || core::getVar(cfg::VoxformatFixTJunctions)->boolVal();
	app::for_parallel(0, (int)modelNodeIds.size(), [&sceneGraph, type, &meshes, &modelNodeIds, supportsNormals, exportQuads, fixTJunctions] (int start, int end) {
		const bool withNormals = core::getVar(cfg::VoxformatWithNormals)->boolVal();
		const bool withVoxelNormals = supportsNormals && withNormals && core::getVar(cfg::VoxformatWithVoxelNormals)->boolVal() &&
			(type == voxel::SurfaceExtractionType::Cubic || type == voxel::SurfaceExtractionType::Binary);
		const bool optimizeMesh = core::getVar(cfg::VoxformatMeshOptimize)->boolVal();
		const bool mergeQuads = core::getVar(cfg::VoxformatMergequads)->boolVal();
		const bool reuseVertices = core::getVar(cfg::VoxformatReusevertices)->boolVal();
		const bool ambientOcclusion = core::getVar(cfg::VoxformatAmbientocclusion)->boolVal();
		const bool applyTransform = core::getVar(cfg::VoxformatTransform)->boolVal();
		for (int i = start; i < end; ++i) {
			const int nodeId = modelNodeIds[i];
			const scenegraph::SceneGraphNode &node = sceneGraph.node(nodeId);
			if (!node.isAnyModelNode()) {
				continue;
			}
			auto volume = sceneGraph.resolveVolume(node);
			auto region = sceneGraph.resolveRegion(node);
			voxel::ChunkMesh *mesh = new voxel::ChunkMesh();
			voxel::Region regionExt = region;
			// we are increasing the region by one voxel to ensure the inclusion of the boundary voxels in this mesh
			regionExt.shiftUpperCorner(1, 1, 1);
			voxel::SurfaceExtractionContext ctx = voxel::createContext(
				type, volume, regionExt, node.palette(), *mesh, {0, 0, 0}, mergeQuads, reuseVertices, ambientOcclusion, optimizeMesh);
			const scenegraph::SceneGraphNode *normalNode = &node;
			if (node.isReferenceNode()) {
				normalNode = sceneGraph.findNodeByUUID(node.referenceUUID());
			}
			const palette::NormalPalette *normalPalette = withVoxelNormals && normalNode && normalNode->hasNormalPalette()
				? &normalNode->normalPalette() : nullptr;
			ctx.preserveVoxelNormals = normalPalette && normalPalette->size() > 0;
			voxel::extractSurface(ctx);
			if (!exportQuads && fixTJunctions) {
				for (voxel::Mesh &part : mesh->mesh) {
					if (!part.isEmpty()) {
						splitTJunctions(part);
						repairNonManifoldEdges(part);
					}
				}
			}
			if (withNormals) {
				Log::debug("Calculate normals");
				mesh->calculateNormals();
				if (ctx.preserveVoxelNormals) {
					for (voxel::Mesh &part : mesh->mesh) {
						voxel::NormalArray &normals = part.getNormalVector();
						for (size_t j = 0; j < part.getNoOfVertices(); ++j) {
							const uint8_t index = part.getVertex(j).normalIndex;
							if (index == NO_NORMAL || (size_t)(index - NORMAL_PALETTE_OFFSET) >= normalPalette->size()) {
								continue;
							}
							const math::Vec3f normal = normalPalette->normal3f(index - NORMAL_PALETTE_OFFSET);
							if (math::dot(normal, normal) > 0.0f) {
								normals[j] = math::normalize(normal);
							}
						}
					}
				}
			}

			meshes[i] = core::move(ChunkMeshExt(mesh, node, applyTransform));
			if (!ctx.textureData.empty()) {
				core::String texName = node.name();
				if (texName.empty()) {
					texName = core::String::format("texture%i", nodeId);
				}
				texName = core::string::sanitizeFilename(texName);
				texName += ".png";
				meshes[i].texture = image::createEmptyImage(texName);
				meshes[i].texture->loadRGBA(ctx.textureData.data(), ctx.textureWidth, ctx.textureHeight);
			}
		}
	});
	extractRange.setProgress(1.0f);
	ChunkMeshes nonEmptyMeshes;
	nonEmptyMeshes.reserve(meshes.size());

	core::Map<int, int> meshIdxNodeMap(core_max(1, (int)meshes.size()));
	// filter out empty meshes
	for (auto iter = meshes.begin(); iter != meshes.end(); ++iter) {
		if (!iter->mesh || iter->mesh->isEmpty()) {
			continue;
		}
		nonEmptyMeshes.emplace_back(*iter);
		meshIdxNodeMap.put(iter->nodeId, (int)nonEmptyMeshes.size() - 1);
	}
	bool state;
	writeRange.setProgress(0.0f);
	const bool hasLights = supportsLights() && !sceneGraph.empty(scenegraph::SceneGraphNodeType::Light);
	if (nonEmptyMeshes.empty() && sceneGraph.empty(scenegraph::SceneGraphNodeType::Point) &&
		sceneGraph.empty(scenegraph::SceneGraphNodeType::ParticleEmitter) && !hasLights) {
		Log::warn("Empty scene can't get saved as mesh");
		state = false;
	} else {
		Log::debug("Save meshes");
		state = saveMeshes(meshIdxNodeMap, sceneGraph, nonEmptyMeshes, filename, archive, {1.0f, 1.0f, 1.0f},
						   type == voxel::SurfaceExtractionType::Cubic ? quads : false, withColor, withTexCoords);
	}
	writeRange.setProgress(1.0f);
	for (ChunkMeshExt &meshext : meshes) {
		delete meshext.mesh;
	}
	return state;
}

} // namespace voxelformat
