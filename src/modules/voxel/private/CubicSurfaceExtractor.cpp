/**
 * @file
 */

#include "CubicSurfaceExtractor.h"
#include "core/TraceScoped.h"
#include "core/Common.h"
#include "voxel/ChunkMesh.h"
#include "voxel/RawVolume.h"
#include "voxel/Voxel.h"
#include "voxel/VoxelVertex.h"
#include "core/Assert.h"
#include "core/Enum.h"
#include "core/Log.h"
#include "core/StandardLib.h"
#include "core/NonCopyable.h"
#include "core/collection/DynamicArray.h"
#include "core/collection/DynamicMap.h"
#include "voxel/Region.h"
#include "voxel/Face.h"
#include <limits.h>
#include <list>
#include <vector>
#include "math/Vec3i.h"

namespace voxel {

/**
 * This constant defines the maximum number of quads which can share a vertex in a cubic style mesh.
 *
 * We try to avoid duplicate vertices by checking whether a vertex has already been added at a given position.
 * However, it is possible that vertices have the same position but different materials. In this case, the
 * vertices are not true duplicates and both must be added to the mesh. As far as I can tell, it is possible to have
 * at most eight vertices with the same position but different materials. For example, this worst-case scenario
 * happens when we have a 2x2x2 group of voxels, all with different materials and some/all partially transparent.
 * The vertex position at the center of this group is then going to be used by all eight voxels all with different
 * materials.
 */
const uint32_t MaxVerticesPerPosition = 8;

/**
 * @section Data structures
 */

struct Quad {
	inline Quad(IndexType v0, IndexType v1, IndexType v2, IndexType v3) : vertices{v0, v1, v2, v3} {
	}

	IndexType vertices[4];
};

struct VertexData {
	int32_t index;
	Voxel voxel;
	uint8_t ambientOcclusion;
};
static_assert(sizeof(VertexData) == 12, "Unexpected size of VertexData");

class Array : public core::NonCopyable {
private:
	uint32_t _width;
	uint32_t _height;
	uint32_t _depth;
	VertexData* _elements;
public:
	Array(uint32_t width, uint32_t height, uint32_t depth) :
			_width(width), _height(height), _depth(depth) {
		_elements = (VertexData*)core_malloc((size_t)width * height * depth * sizeof(VertexData));
		clear();
	}

	~Array() {
		core_free(_elements);
	}

	void clear() {
		core_memset((void*)_elements, 0x0, (size_t)_width * _height * _depth * sizeof(VertexData));
	}

	inline VertexData& operator()(uint32_t x, uint32_t y, uint32_t z) {
		core_assert_msg(x < _width && y < _height && z < _depth, "Array access is out-of-range.");
		return _elements[(size_t)z * _width * _height + (size_t)y * _width + x];
	}

	void swap(Array& other) {
		core::exchange(_elements, other._elements);
	}
};

/**
 * @brief Should be a list because random erase in @c performQuadMerging is O(1)
 */
typedef std::list<Quad> QuadList;
typedef std::vector<QuadList> QuadListVector;

/**
 * Undirected edge key for adjacent-quad lookup during merging.
 */
static CORE_FORCE_INLINE uint64_t quadEdgeKey(IndexType a, IndexType b) {
	const uint64_t minV = a < b ? (uint64_t)a : (uint64_t)b;
	const uint64_t maxV = a < b ? (uint64_t)b : (uint64_t)a;
	return (minV << 32) | maxV;
}

/**
 * @section Surface extraction
 */

/**
 * @brief implementation of a function object for deciding when
 * the cubic surface extractor should insert a face between two voxels.
 *
 * The criteria used here are that the voxel in front of the potential
 * quad should have a value of zero (which would typically indicate empty
 * space) while the voxel behind the potential quad would have a value
 * greater than zero (typically indicating it is solid).
 */
static CORE_FORCE_INLINE bool isQuadNeeded(VoxelType back, VoxelType front, FaceNames face) {
	return back == VoxelType::Generic && front <= VoxelType::Transparent;
}

static CORE_FORCE_INLINE bool isTransparentQuadNeeded(VoxelType back, VoxelType front, FaceNames face) {
	if (!isTransparent(back)) {
		return false;
	}
	return !isTransparent(front);
}

static CORE_FORCE_INLINE bool isSameVertex(const VoxelVertex& v1, const VoxelVertex& v2) {
	return v1.colorIndex == v2.colorIndex && v1.info == v2.info && v1.normalIndex == v2.normalIndex;
}

static CORE_FORCE_INLINE bool isSameColor(const VoxelVertex& v1, const VoxelVertex& v2) {
	return v1.colorIndex == v2.colorIndex;
}

static bool mergeQuads(Quad& q1, Quad& q2, Mesh* meshCurrent) {
	core_trace_scoped(MergeQuads);
	const VertexArray& vv = meshCurrent->getVertexVector();
	const VoxelVertex& v11 = vv[q1.vertices[0]];
	const VoxelVertex& v21 = vv[q2.vertices[0]];
	if (!isSameColor(v11, v21)) {
		return false;
	}
	const VoxelVertex& v12 = vv[q1.vertices[1]];
	const VoxelVertex& v22 = vv[q2.vertices[1]];
	if (!isSameColor(v12, v22)) {
		return false;
	}
	const VoxelVertex& v13 = vv[q1.vertices[2]];
	const VoxelVertex& v23 = vv[q2.vertices[2]];
	if (!isSameColor(v13, v23)) {
		return false;
	}
	const VoxelVertex& v14 = vv[q1.vertices[3]];
	const VoxelVertex& v24 = vv[q2.vertices[3]];
	if (!isSameColor(v14, v24)) {
		return false;
	}
	//Now check whether quad 2 is adjacent to quad one by comparing vertices.
	//Adjacent quads must share two vertices, and the second quad could be to the
	//top, bottom, left, of right of the first one. This gives four combinations to test.
	if (q1.vertices[0] == q2.vertices[1] && q1.vertices[3] == q2.vertices[2]) {
		q1.vertices[0] = q2.vertices[0];
		q1.vertices[3] = q2.vertices[3];
		return true;
	}
	if (q1.vertices[3] == q2.vertices[0] && q1.vertices[2] == q2.vertices[1]) {
		q1.vertices[3] = q2.vertices[3];
		q1.vertices[2] = q2.vertices[2];
		return true;
	}
	if (q1.vertices[1] == q2.vertices[0] && q1.vertices[2] == q2.vertices[3]) {
		q1.vertices[1] = q2.vertices[1];
		q1.vertices[2] = q2.vertices[2];
		return true;
	}
	if (q1.vertices[0] == q2.vertices[3] && q1.vertices[1] == q2.vertices[2]) {
		q1.vertices[0] = q2.vertices[0];
		q1.vertices[1] = q2.vertices[1];
		return true;
	}

	// Quads cannot be merged.
	return false;
}

static bool mergeQuadsAO(Quad& q1, Quad& q2, Mesh* meshCurrent) {
	core_trace_scoped(MergeQuads);
	const VertexArray& vv = meshCurrent->getVertexVector();
	const VoxelVertex& v11 = vv[q1.vertices[0]];
	const VoxelVertex& v21 = vv[q2.vertices[0]];
	if (!isSameVertex(v11, v21)) {
		return false;
	}
	const VoxelVertex& v12 = vv[q1.vertices[1]];
	const VoxelVertex& v22 = vv[q2.vertices[1]];
	if (!isSameVertex(v12, v22)) {
		return false;
	}
	const VoxelVertex& v13 = vv[q1.vertices[2]];
	const VoxelVertex& v23 = vv[q2.vertices[2]];
	if (!isSameVertex(v13, v23)) {
		return false;
	}
	const VoxelVertex& v14 = vv[q1.vertices[3]];
	const VoxelVertex& v24 = vv[q2.vertices[3]];
	if (!isSameVertex(v14, v24)) {
		return false;
	}
	//Now check whether quad 2 is adjacent to quad one by comparing vertices.
	//Adjacent quads must share two vertices, and the second quad could be to the
	//top, bottom, left, of right of the first one. This gives four combinations to test.
	if (q1.vertices[0] == q2.vertices[1] && q1.vertices[3] == q2.vertices[2]) {
		q1.vertices[0] = q2.vertices[0];
		q1.vertices[3] = q2.vertices[3];
		return true;
	}
	if (q1.vertices[3] == q2.vertices[0] && q1.vertices[2] == q2.vertices[1]) {
		q1.vertices[3] = q2.vertices[3];
		q1.vertices[2] = q2.vertices[2];
		return true;
	}
	if (q1.vertices[1] == q2.vertices[0] && q1.vertices[2] == q2.vertices[3]) {
		q1.vertices[1] = q2.vertices[1];
		q1.vertices[2] = q2.vertices[2];
		return true;
	}
	if (q1.vertices[0] == q2.vertices[3] && q1.vertices[1] == q2.vertices[2]) {
		q1.vertices[0] = q2.vertices[0];
		q1.vertices[1] = q2.vertices[1];
		return true;
	}

	// Quads cannot be merged.
	return false;
}

template<bool AmbientOcclusion>
static bool performQuadMerging(QuadList &quads, Mesh *meshCurrent) {
	if (quads.size() < 2) {
		return false;
	}
	core_trace_scoped(PerformQuadMerging);
	Log::trace("Merge quads: starting with %i quads", (int)quads.size());

	// Only quads that share an edge can merge. Map each undirected edge to the
	// earlier quad that owns it and match later quads against that map (O(n)
	// instead of the previous all-pairs O(n^2) scan).
	using EdgeMap = core::DynamicMap<uint64_t, QuadList::iterator, 4093>;
	EdgeMap edgeMap;
	edgeMap.reserve(quads.size() * 2);

	auto removeEdgeIfOwner = [&edgeMap](uint64_t key, QuadList::iterator expected) {
		QuadList::iterator current;
		if (edgeMap.get(key, current) && current == expected) {
			edgeMap.remove(key);
		}
	};

	bool didMerge = false;
	for (QuadList::iterator iter = quads.begin(); iter != quads.end(); ++iter) {
		for (;;) {
			const Quad &q = *iter;
			const uint64_t keys[4] = {quadEdgeKey(q.vertices[0], q.vertices[1]),
									  quadEdgeKey(q.vertices[1], q.vertices[2]),
									  quadEdgeKey(q.vertices[2], q.vertices[3]),
									  quadEdgeKey(q.vertices[3], q.vertices[0])};

			bool merged = false;
			for (int e = 0; e < 4; ++e) {
				QuadList::iterator other;
				if (!edgeMap.get(keys[e], other) || other == iter) {
					continue;
				}

				bool result;
				if constexpr (AmbientOcclusion) {
					result = mergeQuadsAO(*iter, *other, meshCurrent);
				} else {
					result = mergeQuads(*iter, *other, meshCurrent);
				}
				if (!result) {
					continue;
				}

				const IndexType ov0 = other->vertices[0];
				const IndexType ov1 = other->vertices[1];
				const IndexType ov2 = other->vertices[2];
				const IndexType ov3 = other->vertices[3];
				removeEdgeIfOwner(quadEdgeKey(ov0, ov1), other);
				removeEdgeIfOwner(quadEdgeKey(ov1, ov2), other);
				removeEdgeIfOwner(quadEdgeKey(ov2, ov3), other);
				removeEdgeIfOwner(quadEdgeKey(ov3, ov0), other);
				quads.erase(other);
				didMerge = true;
				merged = true;
				break;
			}
			if (!merged) {
				break;
			}
		}

		const Quad &q = *iter;
		edgeMap.putIfAbsent(quadEdgeKey(q.vertices[0], q.vertices[1]), iter);
		edgeMap.putIfAbsent(quadEdgeKey(q.vertices[1], q.vertices[2]), iter);
		edgeMap.putIfAbsent(quadEdgeKey(q.vertices[2], q.vertices[3]), iter);
		edgeMap.putIfAbsent(quadEdgeKey(q.vertices[3], q.vertices[0]), iter);
	}

	return didMerge;
}

/**
 * @brief We are checking the voxels above us. There are four possible ambient occlusion values
 * for a vertex.
 *
 * @li https://0fps.net/2013/07/03/ambient-occlusion-for-minecraft-like-worlds/
 * @li https://www.reddit.com/r/gamedev/comments/1gvk18/comment/cao9n91/
 *
 * There are four states for the ambient occlusion value.
 * @li @c 0: full occluded in the corner of three voxels
 * @li @c 3: no occluded at all
 */
CORE_FORCE_INLINE uint8_t vertexAmbientOcclusion(bool side1, bool side2, bool corner) {
	if (side1 && side2) {
		return 0;
	}
	return 3 - (side1 + side2 + corner);
}

/**
 * @note Notice that the ambient occlusion is different for the vertices on the side than it is for the
 * vertices on the top and bottom. To fix this, we just need to pick a consistent orientation for
 * the quads. This can be done by comparing the ambient occlusion values for each quad and selecting
 * an appropriate orientation. Quad vertices must be sorted in clockwise order.
 */
CORE_FORCE_INLINE bool isQuadFlipped(const VoxelVertex& v00, const VoxelVertex& v01, const VoxelVertex& v10, const VoxelVertex& v11) {
	return v00.ambientOcclusion + v11.ambientOcclusion > v01.ambientOcclusion + v10.ambientOcclusion;
}

static void meshify(Mesh* result, bool mergeQuads, bool ambientOcclusion, QuadListVector& vecListQuads) {
	core_trace_scoped(GenerateMeshify);
	for (QuadList& listQuads : vecListQuads) {
		if (mergeQuads) {
			core_trace_scoped(MergeQuads);
			// Repeatedly call this function until it returns
			// false to indicate nothing more can be done.
			if (ambientOcclusion) {
				while (performQuadMerging<true>(listQuads, result)) {
				}
			} else {
				while (performQuadMerging<false>(listQuads, result)) {
				}
			}
		}

		for (const Quad& quad : listQuads) {
			const IndexType i0 = quad.vertices[0];
			const IndexType i1 = quad.vertices[1];
			const IndexType i2 = quad.vertices[2];
			const IndexType i3 = quad.vertices[3];
			const VoxelVertex& v00 = result->getVertex(i3);
			const VoxelVertex& v01 = result->getVertex(i0);
			const VoxelVertex& v10 = result->getVertex(i2);
			const VoxelVertex& v11 = result->getVertex(i1);

			if (isQuadFlipped(v00, v01, v10, v11)) {
				result->addTriangle(i1, i2, i3);
				result->addTriangle(i1, i3, i0);
			} else {
				result->addTriangle(i0, i1, i2);
				result->addTriangle(i0, i2, i3);
			}
		}
	}
}

static IndexType addVertex(bool reuseVertices, bool computeAmbientOcclusion, uint32_t x, uint32_t y, uint32_t z, const Voxel& materialIn, Array& existingVertices,
		Mesh* meshCurrent, const VoxelType face1, const VoxelType face2, const VoxelType corner, const math::Vec3i& offset) {
	core_trace_scoped(AddVertex);
	// When AO is disabled, use a constant so adjacent same-material faces share indices
	// and mergeQuads can collapse long coplanar runs (see issue #72).
	const uint8_t ambientOcclusion = computeAmbientOcclusion ? vertexAmbientOcclusion(
		!isAir(face1) && !isTransparent(face1),
		!isAir(face2) && !isTransparent(face2),
		!isAir(corner) && !isTransparent(corner)) : (uint8_t)3;

	for (uint32_t ct = 0; ct < MaxVerticesPerPosition; ++ct) {
		VertexData& entry = existingVertices(x, y, ct);

		if (entry.index == 0) {
			// No vertices matched and we've now hit an empty space. Fill it by creating a vertex.
			VoxelVertex vertex;
			vertex.position = math::Vec3i(x, y, z) + offset;
			vertex.colorIndex = materialIn.getColor();
			vertex.normalIndex = materialIn.getNormal();
			vertex.ambientOcclusion = ambientOcclusion;
			vertex.flags = materialIn.getFlags();
			vertex.padding = 0u; // Voxel::_unused
			vertex.padding2 = 0u;

			entry.index = (int32_t)meshCurrent->addVertex(vertex) + 1;
			entry.voxel = materialIn;
			entry.ambientOcclusion = vertex.ambientOcclusion;

			return entry.index - 1;
		}

		// If we have an existing vertex and the material matches then we can return it.
		if (reuseVertices && entry.ambientOcclusion == ambientOcclusion && entry.voxel.getFlags() == materialIn.getFlags() && entry.voxel.isSame(materialIn)) {
			return entry.index - 1;
		}
	}

	// If we exit the loop here then apparently all the slots were full but none of them matched.
	// This shouldn't ever happen, so if it does it is probably a bug in PolyVox. Please report it to us!
	core_assert_msg(false, "All slots full but no matches during cubic surface extraction. This is probably a bug in PolyVox");
	return 0; //Should never happen.
}

CORE_NO_SANITIZE_ADDRESS void extractCubicMesh(const voxel::RawVolume *volData, const Region &region, ChunkMesh *result,
												const math::Vec3i &translation, bool ambientOcclusion, bool mergeQuads,
												bool reuseVertices, bool preserveVoxelNormals) {
	core_trace_scoped(ExtractCubicMesh);

	// A face belongs to the greater of its two cell coordinates. Keep the original
	// chunk offset for mesh replacement even when we can skip most of the chunk.
	result->setOffset(region.getLowerCorner());
	const Region &bounds = volData->region();
	const math::Vec3i offset = math::max(region.getLowerCorner(), bounds.getLowerCorner());
	const math::Vec3i upper = math::min(region.getUpperCorner(), math::min(bounds.getUpperCorner(), INT_MAX - 1) + 1);
	if (math::any(math::greaterThan(offset, upper))) {
		return;
	}
	const math::Vec3i translate = translation + (offset - region.getLowerCorner());

	// Used to avoid creating duplicate vertices.
	const int widthInCells = upper.x - offset.x;
	const int heightInCells = upper.y - offset.y;
	Array previousSliceVertices(widthInCells + 2, heightInCells + 2, MaxVerticesPerPosition);
	Array currentSliceVertices(widthInCells + 2, heightInCells + 2, MaxVerticesPerPosition);

	Array previousSliceVerticesT(widthInCells + 2, heightInCells + 2, MaxVerticesPerPosition);
	Array currentSliceVerticesT(widthInCells + 2, heightInCells + 2, MaxVerticesPerPosition);

	// During extraction we create a number of different lists of quads. All the
	// quads in a given list are in the same plane and facing in the same direction.
	QuadListVector vecQuads[core::enumVal(FaceNames::Max)];
	QuadListVector vecQuadsT[core::enumVal(FaceNames::Max)];

	const int32_t xSize = upper.x - offset.x + 2;
	const int32_t ySize = upper.y - offset.y + 2;
	const int32_t zSize = upper.z - offset.z + 2;
	vecQuads[core::enumVal(FaceNames::NegativeX)].resize(xSize);
	vecQuads[core::enumVal(FaceNames::PositiveX)].resize(xSize);
	vecQuadsT[core::enumVal(FaceNames::NegativeX)].resize(xSize);
	vecQuadsT[core::enumVal(FaceNames::PositiveX)].resize(xSize);

	vecQuads[core::enumVal(FaceNames::NegativeY)].resize(ySize);
	vecQuads[core::enumVal(FaceNames::PositiveY)].resize(ySize);
	vecQuadsT[core::enumVal(FaceNames::NegativeY)].resize(ySize);
	vecQuadsT[core::enumVal(FaceNames::PositiveY)].resize(ySize);

	vecQuads[core::enumVal(FaceNames::NegativeZ)].resize(zSize);
	vecQuads[core::enumVal(FaceNames::PositiveZ)].resize(zSize);
	vecQuadsT[core::enumVal(FaceNames::NegativeZ)].resize(zSize);
	vecQuadsT[core::enumVal(FaceNames::PositiveZ)].resize(zSize);

	{
	core_trace_scoped(QuadGeneration);
	const uint32_t w = upper.x - offset.x;
	const uint32_t h = upper.y - offset.y;
	const uint32_t d = upper.z - offset.z;

	// Keep three XY planes with a one-voxel border for the face and AO samples.
	// Reading the overlap in bulk also avoids a sparse lookup per neighbor.
	const int stride = w + 3;
	const size_t planeSize = (size_t)stride * (h + 3);
	core::DynamicArray<Voxel> planes(3 * planeSize);
	const int x0 = offset.x > bounds.getLowerX() ? offset.x - 1 : offset.x;
	const int y0 = offset.y > bounds.getLowerY() ? offset.y - 1 : offset.y;
	const int x1 = upper.x < bounds.getUpperX() ? upper.x + 1 : bounds.getUpperX();
	const int y1 = upper.y < bounds.getUpperY() ? upper.y + 1 : bounds.getUpperY();
	const int width = x1 - x0 + 1;
	const int height = y1 - y0 + 1;
	const bool padded = width != stride || height != (int)h + 3;
	core::DynamicArray<Voxel> scratch(padded ? (size_t)width * height : 0);
	uint32_t border;
	core_memcpy(&border, &volData->borderValue(), sizeof(border));
	const auto readPlane = [&](int64_t z, Voxel *plane) {
		if (z < bounds.getLowerZ() || z > bounds.getUpperZ()) {
			core_memset4(plane, border, planeSize);
			return;
		}
		const Region slice(x0, y0, (int)z, x1, y1, (int)z);
		if (!padded) {
			volData->readRegion(slice, plane);
			return;
		}
		core_memset4(plane, border, planeSize);
		volData->readRegion(slice, scratch.data());
		Voxel *dst = plane + (y0 - offset.y + 1) * stride + (x0 - offset.x + 1);
		for (int y = 0; y < height; ++y) {
			core_memcpy((void *)(dst + (size_t)y * stride), scratch.data() + (size_t)y * width, width * sizeof(Voxel));
		}
	};
	Voxel *before = planes.data();
	Voxel *current = before + planeSize;
	Voxel *behind = current + planeSize;
	readPlane((int64_t)offset.z - 1, before);
	readPlane(offset.z, current);
	for (uint32_t regZ = 0; regZ <= d; ++regZ) {
		readPlane((int64_t)offset.z + regZ + 1, behind);
		for (uint32_t regY = 0; regY <= h; ++regY) {
			const size_t row = (size_t)(regY + 1) * stride + 1;
			for (uint32_t regX = 0; regX <= w; ++regX) {
				const size_t i = row + regX;
				const VoxelType voxelCurrentMaterial = current[i].getMaterial();
				const VoxelType voxelLeftMaterial = current[i - 1].getMaterial();
				const VoxelType voxelBelowMaterial = current[i - stride].getMaterial();
				const VoxelType voxelBeforeMaterial = before[i].getMaterial();
				if (voxelCurrentMaterial == voxelLeftMaterial && voxelCurrentMaterial == voxelBelowMaterial &&
					voxelCurrentMaterial == voxelBeforeMaterial) {
					continue;
				}

				/**
				 *
				 *
				 *                  [D]
				 *            8 ____________ 7
				 *             /|          /|
				 *            / |         / |              ABOVE [D] |
				 *           /  |    [F] /  |              BELOW [C]
				 *        5 /___|_______/ 6 |  [B]       y           BEHIND  [F]
				 *    [A]   |   |_______|___|              |      z  BEFORE [E] /
				 *          | 4 /       |   / 3            |   /
				 *          |  / [E]    |  /               |  /   . center
				 *          | /         | /                | /
				 *          |/__________|/                 |/________   LEFT  RIGHT
				 *        1               2                          x   [A] - [B]
				 *               [C]
				 */

				Voxel voxelCurrent                 = current[i];
				Voxel voxelLeft                    = current[i - 1];
				Voxel voxelBefore                  = before[i];
				const Voxel& voxelLeftBefore       = before[i - 1];
				const Voxel& voxelRightBefore      = before[i + 1];
				const Voxel& voxelLeftBehind       = behind[i - 1];

				const Voxel& voxelAboveLeft        = current[i + stride - 1];
				const Voxel& voxelAboveBefore      = before[i + stride];
				const Voxel& voxelAboveLeftBefore  = before[i + stride - 1];
				const Voxel& voxelAboveRightBefore = before[i + stride + 1];
				const Voxel& voxelAboveLeftBehind  = behind[i + stride - 1];

				Voxel voxelBelow                   = current[i - stride];
				const Voxel& voxelBelowLeft        = current[i - stride - 1];
				const Voxel& voxelBelowBefore      = before[i - stride];
				const Voxel& voxelBelowLeftBefore  = before[i - stride - 1];
				const Voxel& voxelBelowRightBefore = before[i - stride + 1];
				const Voxel& voxelBelowLeftBehind  = behind[i - stride - 1];

				if (!preserveVoxelNormals) {
					voxelCurrent.setNormal(NO_NORMAL);
					voxelLeft.setNormal(NO_NORMAL);
					voxelBefore.setNormal(NO_NORMAL);
					voxelBelow.setNormal(NO_NORMAL);
				}

				const VoxelType voxelLeftBeforeMaterial       = voxelLeftBefore.getMaterial();
				const VoxelType voxelBelowLeftMaterial        = voxelBelowLeft.getMaterial();
				const VoxelType voxelBelowLeftBeforeMaterial  = voxelBelowLeftBefore.getMaterial();
				const VoxelType voxelLeftBehindMaterial       = voxelLeftBehind.getMaterial();
				const VoxelType voxelBelowLeftBehindMaterial  = voxelBelowLeftBehind.getMaterial();
				const VoxelType voxelAboveLeftMaterial        = voxelAboveLeft.getMaterial();
				const VoxelType voxelAboveLeftBehindMaterial  = voxelAboveLeftBehind.getMaterial();
				const VoxelType voxelAboveLeftBeforeMaterial  = voxelAboveLeftBefore.getMaterial();

				// X [A] LEFT
				if (isQuadNeeded(voxelCurrentMaterial, voxelLeftMaterial, FaceNames::NegativeX)) {
					const IndexType v_0_1 = addVertex(reuseVertices, ambientOcclusion, regX, regY,     regZ,     voxelCurrent, previousSliceVertices, &result->mesh[0],
							voxelLeftBeforeMaterial, voxelBelowLeftMaterial, voxelBelowLeftBeforeMaterial, translate);
					const IndexType v_1_4 = addVertex(reuseVertices, ambientOcclusion, regX, regY,     regZ + 1, voxelCurrent, currentSliceVertices,  &result->mesh[0],
							voxelBelowLeftMaterial, voxelLeftBehindMaterial, voxelBelowLeftBehindMaterial, translate);
					const IndexType v_2_8 = addVertex(reuseVertices, ambientOcclusion, regX, regY + 1, regZ + 1, voxelCurrent, currentSliceVertices,  &result->mesh[0],
							voxelLeftBehindMaterial, voxelAboveLeftMaterial, voxelAboveLeftBehindMaterial, translate);
					const IndexType v_3_5 = addVertex(reuseVertices, ambientOcclusion, regX, regY + 1, regZ,     voxelCurrent, previousSliceVertices, &result->mesh[0],
							voxelAboveLeftMaterial, voxelLeftBeforeMaterial, voxelAboveLeftBeforeMaterial, translate);
					vecQuads[core::enumVal(FaceNames::NegativeX)][regX].emplace_back(v_0_1, v_1_4, v_2_8, v_3_5);
				} else if (isTransparentQuadNeeded(voxelCurrentMaterial, voxelLeftMaterial, FaceNames::NegativeX)) {
					const IndexType v_0_1 = addVertex(reuseVertices, ambientOcclusion, regX, regY,     regZ,     voxelCurrent, previousSliceVerticesT, &result->mesh[1],
							voxelLeftBeforeMaterial, voxelBelowLeftMaterial, voxelBelowLeftBeforeMaterial, translate);
					const IndexType v_1_4 = addVertex(reuseVertices, ambientOcclusion, regX, regY,     regZ + 1, voxelCurrent, currentSliceVerticesT,  &result->mesh[1],
							voxelBelowLeftMaterial, voxelLeftBehindMaterial, voxelBelowLeftBehindMaterial, translate);
					const IndexType v_2_8 = addVertex(reuseVertices, ambientOcclusion, regX, regY + 1, regZ + 1, voxelCurrent, currentSliceVerticesT,  &result->mesh[1],
							voxelLeftBehindMaterial, voxelAboveLeftMaterial, voxelAboveLeftBehindMaterial, translate);
					const IndexType v_3_5 = addVertex(reuseVertices, ambientOcclusion, regX, regY + 1, regZ,     voxelCurrent, previousSliceVerticesT, &result->mesh[1],
							voxelAboveLeftMaterial, voxelLeftBeforeMaterial, voxelAboveLeftBeforeMaterial, translate);
					vecQuadsT[core::enumVal(FaceNames::NegativeX)][regX].emplace_back(v_0_1, v_1_4, v_2_8, v_3_5);
				}

				// X [B] RIGHT
				if (isQuadNeeded(voxelLeftMaterial, voxelCurrentMaterial, FaceNames::PositiveX)) {
					const VoxelType _voxelRightBehind      = behind[i].getMaterial();
					const VoxelType _voxelAboveRight       = current[i + stride].getMaterial();
					const VoxelType _voxelAboveRightBehind = behind[i + stride].getMaterial();
					const VoxelType _voxelBelowRightBehind = behind[i - stride].getMaterial();

					const VoxelType _voxelAboveRightBefore = voxelAboveBefore.getMaterial();
					const VoxelType _voxelBelowRightBefore = voxelBelowBefore.getMaterial();

					const IndexType v_0_2 = addVertex(reuseVertices, ambientOcclusion, regX, regY,     regZ,     voxelLeft, previousSliceVertices, &result->mesh[0],
							voxelBelowMaterial, voxelBeforeMaterial, _voxelBelowRightBefore, translate);
					const IndexType v_1_3 = addVertex(reuseVertices, ambientOcclusion, regX, regY,     regZ + 1, voxelLeft, currentSliceVertices,  &result->mesh[0],
							voxelBelowMaterial, _voxelRightBehind, _voxelBelowRightBehind, translate);
					const IndexType v_2_7 = addVertex(reuseVertices, ambientOcclusion, regX, regY + 1, regZ + 1, voxelLeft, currentSliceVertices,  &result->mesh[0],
							_voxelAboveRight, _voxelRightBehind, _voxelAboveRightBehind, translate);
					const IndexType v_3_6 = addVertex(reuseVertices, ambientOcclusion, regX, regY + 1, regZ,     voxelLeft, previousSliceVertices, &result->mesh[0],
							_voxelAboveRight, voxelBeforeMaterial, _voxelAboveRightBefore, translate);
					vecQuads[core::enumVal(FaceNames::PositiveX)][regX].emplace_back(v_0_2, v_3_6, v_2_7, v_1_3);
				} else if (isTransparentQuadNeeded(voxelLeftMaterial, voxelCurrentMaterial, FaceNames::PositiveX)) {
					const VoxelType _voxelRightBehind      = behind[i].getMaterial();
					const VoxelType _voxelAboveRight       = current[i + stride].getMaterial();
					const VoxelType _voxelAboveRightBehind = behind[i + stride].getMaterial();
					const VoxelType _voxelBelowRightBehind = behind[i - stride].getMaterial();

					const VoxelType _voxelAboveRightBefore = voxelAboveBefore.getMaterial();
					const VoxelType _voxelBelowRightBefore = voxelBelowBefore.getMaterial();

					const IndexType v_0_2 = addVertex(reuseVertices, ambientOcclusion, regX, regY,     regZ,     voxelLeft, previousSliceVerticesT, &result->mesh[1],
							voxelBelowMaterial, voxelBeforeMaterial, _voxelBelowRightBefore, translate);
					const IndexType v_1_3 = addVertex(reuseVertices, ambientOcclusion, regX, regY,     regZ + 1, voxelLeft, currentSliceVerticesT,  &result->mesh[1],
							voxelBelowMaterial, _voxelRightBehind, _voxelBelowRightBehind, translate);
					const IndexType v_2_7 = addVertex(reuseVertices, ambientOcclusion, regX, regY + 1, regZ + 1, voxelLeft, currentSliceVerticesT,  &result->mesh[1],
							_voxelAboveRight, _voxelRightBehind, _voxelAboveRightBehind, translate);
					const IndexType v_3_6 = addVertex(reuseVertices, ambientOcclusion, regX, regY + 1, regZ,     voxelLeft, previousSliceVerticesT, &result->mesh[1],
							_voxelAboveRight, voxelBeforeMaterial, _voxelAboveRightBefore, translate);
					vecQuadsT[core::enumVal(FaceNames::PositiveX)][regX].emplace_back(v_0_2, v_3_6, v_2_7, v_1_3);
				}

				// Y [C] BELOW
				if (isQuadNeeded(voxelCurrentMaterial, voxelBelowMaterial, FaceNames::NegativeY)) {
					const Voxel& voxelBelowRightBehind = behind[i - stride + 1];
					const Voxel& voxelBelowRight       = current[i - stride + 1];
					const Voxel& voxelBelowBehind      = behind[i - stride];

					const VoxelType voxelBelowRightMaterial       = voxelBelowRight.getMaterial();
					const VoxelType voxelBelowBeforeMaterial      = voxelBelowBefore.getMaterial();
					const VoxelType voxelBelowRightBeforeMaterial = voxelBelowRightBefore.getMaterial();
					const VoxelType voxelBelowBehindMaterial      = voxelBelowBehind.getMaterial();
					const VoxelType voxelBelowRightBehindMaterial = voxelBelowRightBehind.getMaterial();

					const IndexType v_0_1 = addVertex(reuseVertices, ambientOcclusion, regX,     regY, regZ,     voxelCurrent, previousSliceVertices, &result->mesh[0],
							voxelBelowBeforeMaterial, voxelBelowLeftMaterial, voxelBelowLeftBeforeMaterial, translate);
					const IndexType v_1_2 = addVertex(reuseVertices, ambientOcclusion, regX + 1, regY, regZ,     voxelCurrent, previousSliceVertices, &result->mesh[0],
							voxelBelowRightMaterial, voxelBelowBeforeMaterial, voxelBelowRightBeforeMaterial, translate);
					const IndexType v_2_3 = addVertex(reuseVertices, ambientOcclusion, regX + 1, regY, regZ + 1, voxelCurrent, currentSliceVertices,  &result->mesh[0],
							voxelBelowBehindMaterial, voxelBelowRightMaterial, voxelBelowRightBehindMaterial, translate);
					const IndexType v_3_4 = addVertex(reuseVertices, ambientOcclusion, regX,     regY, regZ + 1, voxelCurrent, currentSliceVertices,  &result->mesh[0],
							voxelBelowLeftMaterial, voxelBelowBehindMaterial, voxelBelowLeftBehindMaterial, translate);
					vecQuads[core::enumVal(FaceNames::NegativeY)][regY].emplace_back(v_0_1, v_1_2, v_2_3, v_3_4);
				} else if (isTransparentQuadNeeded(voxelCurrentMaterial, voxelBelowMaterial, FaceNames::NegativeY)) {
					const Voxel& voxelBelowRightBehind = behind[i - stride + 1];
					const Voxel& voxelBelowRight       = current[i - stride + 1];
					const Voxel& voxelBelowBehind      = behind[i - stride];

					const VoxelType voxelBelowRightMaterial       = voxelBelowRight.getMaterial();
					const VoxelType voxelBelowBeforeMaterial      = voxelBelowBefore.getMaterial();
					const VoxelType voxelBelowRightBeforeMaterial = voxelBelowRightBefore.getMaterial();
					const VoxelType voxelBelowBehindMaterial      = voxelBelowBehind.getMaterial();
					const VoxelType voxelBelowRightBehindMaterial = voxelBelowRightBehind.getMaterial();

					const IndexType v_0_1 = addVertex(reuseVertices, ambientOcclusion, regX,     regY, regZ,     voxelCurrent, previousSliceVerticesT, &result->mesh[1],
							voxelBelowBeforeMaterial, voxelBelowLeftMaterial, voxelBelowLeftBeforeMaterial, translate);
					const IndexType v_1_2 = addVertex(reuseVertices, ambientOcclusion, regX + 1, regY, regZ,     voxelCurrent, previousSliceVerticesT, &result->mesh[1],
							voxelBelowRightMaterial, voxelBelowBeforeMaterial, voxelBelowRightBeforeMaterial, translate);
					const IndexType v_2_3 = addVertex(reuseVertices, ambientOcclusion, regX + 1, regY, regZ + 1, voxelCurrent, currentSliceVerticesT,  &result->mesh[1],
							voxelBelowBehindMaterial, voxelBelowRightMaterial, voxelBelowRightBehindMaterial, translate);
					const IndexType v_3_4 = addVertex(reuseVertices, ambientOcclusion, regX,     regY, regZ + 1, voxelCurrent, currentSliceVerticesT,  &result->mesh[1],
							voxelBelowLeftMaterial, voxelBelowBehindMaterial, voxelBelowLeftBehindMaterial, translate);
					vecQuadsT[core::enumVal(FaceNames::NegativeY)][regY].emplace_back(v_0_1, v_1_2, v_2_3, v_3_4);
				}


				// Y [D] ABOVE
				if (isQuadNeeded(voxelBelowMaterial, voxelCurrentMaterial, FaceNames::PositiveY)) {
					const VoxelType _voxelAboveRight       = current[i + 1].getMaterial();
					const VoxelType _voxelAboveBehind      = behind[i].getMaterial();
					const VoxelType _voxelAboveRightBehind = behind[i + 1].getMaterial();

					const VoxelType _voxelAboveRightBefore = voxelRightBefore.getMaterial();
					const VoxelType _voxelAboveLeftBehind  = voxelLeftBehind.getMaterial();

					const IndexType v_0_5 = addVertex(reuseVertices, ambientOcclusion, regX,     regY, regZ,     voxelBelow, previousSliceVertices, &result->mesh[0],
							voxelBeforeMaterial, voxelLeftMaterial, voxelLeftBeforeMaterial, translate);
					const IndexType v_1_6 = addVertex(reuseVertices, ambientOcclusion, regX + 1, regY, regZ,     voxelBelow, previousSliceVertices, &result->mesh[0],
							_voxelAboveRight, voxelBeforeMaterial, _voxelAboveRightBefore, translate);
					const IndexType v_2_7 = addVertex(reuseVertices, ambientOcclusion, regX + 1, regY, regZ + 1, voxelBelow, currentSliceVertices,  &result->mesh[0],
							_voxelAboveBehind, _voxelAboveRight, _voxelAboveRightBehind, translate);
					const IndexType v_3_8 = addVertex(reuseVertices, ambientOcclusion, regX,     regY, regZ + 1, voxelBelow, currentSliceVertices,  &result->mesh[0],
							voxelLeftMaterial, _voxelAboveBehind, _voxelAboveLeftBehind, translate);
					vecQuads[core::enumVal(FaceNames::PositiveY)][regY].emplace_back(v_0_5, v_3_8, v_2_7, v_1_6);
				} else if (isTransparentQuadNeeded(voxelBelowMaterial, voxelCurrentMaterial, FaceNames::PositiveY)) {
					const VoxelType _voxelAboveRight       = current[i + 1].getMaterial();
					const VoxelType _voxelAboveBehind      = behind[i].getMaterial();
					const VoxelType _voxelAboveRightBehind = behind[i + 1].getMaterial();

					const VoxelType _voxelAboveRightBefore = voxelRightBefore.getMaterial();
					const VoxelType _voxelAboveLeftBehind  = voxelLeftBehind.getMaterial();

					const IndexType v_0_5 = addVertex(reuseVertices, ambientOcclusion, regX,     regY, regZ,     voxelBelow, previousSliceVerticesT, &result->mesh[1],
							voxelBeforeMaterial, voxelLeftMaterial, voxelLeftBeforeMaterial, translate);
					const IndexType v_1_6 = addVertex(reuseVertices, ambientOcclusion, regX + 1, regY, regZ,     voxelBelow, previousSliceVerticesT, &result->mesh[1],
							_voxelAboveRight, voxelBeforeMaterial, _voxelAboveRightBefore, translate);
					const IndexType v_2_7 = addVertex(reuseVertices, ambientOcclusion, regX + 1, regY, regZ + 1, voxelBelow, currentSliceVerticesT,  &result->mesh[1],
							_voxelAboveBehind, _voxelAboveRight, _voxelAboveRightBehind, translate);
					const IndexType v_3_8 = addVertex(reuseVertices, ambientOcclusion, regX,     regY, regZ + 1, voxelBelow, currentSliceVerticesT,  &result->mesh[1],
							voxelLeftMaterial, _voxelAboveBehind, _voxelAboveLeftBehind, translate);
					vecQuadsT[core::enumVal(FaceNames::PositiveY)][regY].emplace_back(v_0_5, v_3_8, v_2_7, v_1_6);
				}

				// Z [E] BEFORE
				if (isQuadNeeded(voxelCurrentMaterial, voxelBeforeMaterial, FaceNames::NegativeZ)) {
					const VoxelType voxelBelowBeforeMaterial = voxelBelowBefore.getMaterial();
					const VoxelType voxelAboveBeforeMaterial = voxelAboveBefore.getMaterial();
					const VoxelType voxelRightBeforeMaterial = voxelRightBefore.getMaterial();
					const VoxelType voxelAboveRightBeforeMaterial = voxelAboveRightBefore.getMaterial();
					const VoxelType voxelBelowRightBeforeMaterial = voxelBelowRightBefore.getMaterial();

					const IndexType v_0_1 = addVertex(reuseVertices, ambientOcclusion, regX,     regY,     regZ, voxelCurrent, previousSliceVertices, &result->mesh[0],
							voxelBelowBeforeMaterial, voxelLeftBeforeMaterial, voxelBelowLeftBeforeMaterial, translate); //1
					const IndexType v_1_5 = addVertex(reuseVertices, ambientOcclusion, regX,     regY + 1, regZ, voxelCurrent, previousSliceVertices, &result->mesh[0],
							voxelAboveBeforeMaterial, voxelLeftBeforeMaterial, voxelAboveLeftBeforeMaterial, translate); //5
					const IndexType v_2_6 = addVertex(reuseVertices, ambientOcclusion, regX + 1, regY + 1, regZ, voxelCurrent, previousSliceVertices, &result->mesh[0],
							voxelAboveBeforeMaterial, voxelRightBeforeMaterial, voxelAboveRightBeforeMaterial, translate); //6
					const IndexType v_3_2 = addVertex(reuseVertices, ambientOcclusion, regX + 1, regY,     regZ, voxelCurrent, previousSliceVertices, &result->mesh[0],
							voxelBelowBeforeMaterial, voxelRightBeforeMaterial, voxelBelowRightBeforeMaterial, translate); //2
					vecQuads[core::enumVal(FaceNames::NegativeZ)][regZ].emplace_back(v_0_1, v_1_5, v_2_6, v_3_2);
				} else if (isTransparentQuadNeeded(voxelCurrentMaterial, voxelBeforeMaterial, FaceNames::NegativeZ)) {
					const VoxelType voxelBelowBeforeMaterial = voxelBelowBefore.getMaterial();
					const VoxelType voxelAboveBeforeMaterial = voxelAboveBefore.getMaterial();
					const VoxelType voxelRightBeforeMaterial = voxelRightBefore.getMaterial();
					const VoxelType voxelAboveRightBeforeMaterial = voxelAboveRightBefore.getMaterial();
					const VoxelType voxelBelowRightBeforeMaterial = voxelBelowRightBefore.getMaterial();

					const IndexType v_0_1 = addVertex(reuseVertices, ambientOcclusion, regX,     regY,     regZ, voxelCurrent, previousSliceVerticesT, &result->mesh[1],
							voxelBelowBeforeMaterial, voxelLeftBeforeMaterial, voxelBelowLeftBeforeMaterial, translate); //1
					const IndexType v_1_5 = addVertex(reuseVertices, ambientOcclusion, regX,     regY + 1, regZ, voxelCurrent, previousSliceVerticesT, &result->mesh[1],
							voxelAboveBeforeMaterial, voxelLeftBeforeMaterial, voxelAboveLeftBeforeMaterial, translate); //5
					const IndexType v_2_6 = addVertex(reuseVertices, ambientOcclusion, regX + 1, regY + 1, regZ, voxelCurrent, previousSliceVerticesT, &result->mesh[1],
							voxelAboveBeforeMaterial, voxelRightBeforeMaterial, voxelAboveRightBeforeMaterial, translate); //6
					const IndexType v_3_2 = addVertex(reuseVertices, ambientOcclusion, regX + 1, regY,     regZ, voxelCurrent, previousSliceVerticesT, &result->mesh[1],
							voxelBelowBeforeMaterial, voxelRightBeforeMaterial, voxelBelowRightBeforeMaterial, translate); //2
					vecQuadsT[core::enumVal(FaceNames::NegativeZ)][regZ].emplace_back(v_0_1, v_1_5, v_2_6, v_3_2);
				}

				// Z [F] BEHIND
				if (isQuadNeeded(voxelBeforeMaterial, voxelCurrentMaterial, FaceNames::PositiveZ)) {
					const VoxelType _voxelRightBehind      = behind[i + 1].getMaterial();
					const VoxelType _voxelAboveBehind      = current[i + stride].getMaterial();
					const VoxelType _voxelAboveRightBehind = current[i + stride + 1].getMaterial();
					const VoxelType _voxelBelowRightBehind = current[i - stride + 1].getMaterial();

					const IndexType v_0_4 = addVertex(reuseVertices, ambientOcclusion, regX,     regY,     regZ, voxelBefore, previousSliceVertices, &result->mesh[0],
							voxelBelowMaterial, voxelLeftMaterial, voxelBelowLeftMaterial, translate); //4
					const IndexType v_1_8 = addVertex(reuseVertices, ambientOcclusion, regX,     regY + 1, regZ, voxelBefore, previousSliceVertices, &result->mesh[0],
							_voxelAboveBehind, voxelLeftMaterial, voxelAboveLeftMaterial, translate); //8
					const IndexType v_2_7 = addVertex(reuseVertices, ambientOcclusion, regX + 1, regY + 1, regZ, voxelBefore, previousSliceVertices, &result->mesh[0],
							_voxelAboveBehind, _voxelRightBehind, _voxelAboveRightBehind, translate); //7
					const IndexType v_3_3 = addVertex(reuseVertices, ambientOcclusion, regX + 1, regY,     regZ, voxelBefore, previousSliceVertices, &result->mesh[0],
							voxelBelowMaterial, _voxelRightBehind, _voxelBelowRightBehind, translate); //3
					vecQuads[core::enumVal(FaceNames::PositiveZ)][regZ].emplace_back(v_0_4, v_3_3, v_2_7, v_1_8);
				} else if (isTransparentQuadNeeded(voxelBeforeMaterial, voxelCurrentMaterial, FaceNames::PositiveZ)) {
					const VoxelType _voxelRightBehind      = behind[i + 1].getMaterial();
					const VoxelType _voxelAboveBehind      = current[i + stride].getMaterial();
					const VoxelType _voxelAboveRightBehind = current[i + stride + 1].getMaterial();
					const VoxelType _voxelBelowRightBehind = current[i - stride + 1].getMaterial();

					const IndexType v_0_4 = addVertex(reuseVertices, ambientOcclusion, regX,     regY,     regZ, voxelBefore, previousSliceVerticesT, &result->mesh[1],
							voxelBelowMaterial, voxelLeftMaterial, voxelBelowLeftMaterial, translate); //4
					const IndexType v_1_8 = addVertex(reuseVertices, ambientOcclusion, regX,     regY + 1, regZ, voxelBefore, previousSliceVerticesT, &result->mesh[1],
							_voxelAboveBehind, voxelLeftMaterial, voxelAboveLeftMaterial, translate); //8
					const IndexType v_2_7 = addVertex(reuseVertices, ambientOcclusion, regX + 1, regY + 1, regZ, voxelBefore, previousSliceVerticesT, &result->mesh[1],
							_voxelAboveBehind, _voxelRightBehind, _voxelAboveRightBehind, translate); //7
					const IndexType v_3_3 = addVertex(reuseVertices, ambientOcclusion, regX + 1, regY,     regZ, voxelBefore, previousSliceVerticesT, &result->mesh[1],
							voxelBelowMaterial, _voxelRightBehind, _voxelBelowRightBehind, translate); //3
					vecQuadsT[core::enumVal(FaceNames::PositiveZ)][regZ].emplace_back(v_0_4, v_3_3, v_2_7, v_1_8);
				}
			}
		}
		Voxel *recycled = before;
		before = current;
		current = behind;
		behind = recycled;

		previousSliceVertices.swap(currentSliceVertices);
		previousSliceVerticesT.swap(currentSliceVerticesT);
		currentSliceVertices.clear();
		currentSliceVerticesT.clear();
	}
	}

	{
		core_trace_scoped(GenerateMesh);
		for (QuadListVector& vecListQuads : vecQuads) {
			meshify(&result->mesh[0], mergeQuads, ambientOcclusion, vecListQuads);
		}
		for (QuadListVector& vecListQuads : vecQuadsT) {
			meshify(&result->mesh[1], mergeQuads, ambientOcclusion, vecListQuads);
		}
	}
}
}
