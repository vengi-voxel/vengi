/**
 * @file
 */

#include "Mesh.h"
#include "core/TraceScoped.h"
#include "app/Async.h"
#include "core/Algorithm.h"
#include "core/Assert.h"
#include "core/Common.h"
#include "core/ConfigVar.h"
#include "core/Log.h"
#include "core/collection/Map.h"
#include "core/collection/Set.h"
#include "meshoptimizer.h"
#include "util/BufferUtil.h"
#include "math/Vec3i.h"
#include "math/Vec3f.h"
#include "math/Vec2f.h"
#include "math/Scalar.h"
#include <limits>

namespace voxel {

Mesh::Mesh(int vertices, int indices, bool mayGetResized)
	: _mayGetResized(mayGetResized), _initialVertices(vertices), _initialIndices(indices) {
	if (vertices > 0) {
		_vecVertices.reserve(vertices);
	}
	if (indices > 0) {
		_vecIndices.reserve(indices);
	}
}

Mesh::Mesh(Mesh &&other) noexcept {
	_vecIndices = core::move(other._vecIndices);
	_normals = core::move(other._normals);
	_uvs = core::move(other._uvs);
	_vecVertices = core::move(other._vecVertices);
	_compressedIndices = other._compressedIndices;
	other._compressedIndices = nullptr;
	_compressedIndexSize = other._compressedIndexSize;
	other._compressedIndexSize = 0u;
	_offset = other._offset;
	_mayGetResized = other._mayGetResized;
	_mins = other._mins;
	_maxs = other._maxs;
	_lastCameraPos = other._lastCameraPos;
	_initialVertices = other._initialVertices;
	_initialIndices = other._initialIndices;
}

Mesh::Mesh(const Mesh &other) {
	_vecIndices = other._vecIndices;
	_normals = other._normals;
	_uvs = other._uvs;
	_vecVertices = other._vecVertices;
	_compressedIndexSize = other._compressedIndexSize;
	if (other._compressedIndices != nullptr) {
		_compressedIndices = (uint8_t *)core_malloc(_vecIndices.size() * _compressedIndexSize);
		core_memcpy(_compressedIndices, other._compressedIndices, _vecIndices.size() * _compressedIndexSize);
	} else {
		_compressedIndices = nullptr;
	}
	_offset = other._offset;
	_mayGetResized = other._mayGetResized;
	_mins = other._mins;
	_maxs = other._maxs;
	_lastCameraPos = other._lastCameraPos;
	_initialVertices = other._initialVertices;
	_initialIndices = other._initialIndices;
}

Mesh &Mesh::operator=(const Mesh &other) {
	if (&other == this) {
		return *this;
	}
	_vecIndices = other._vecIndices;
	_normals = other._normals;
	_uvs = other._uvs;
	_vecVertices = other._vecVertices;
	_compressedIndexSize = other._compressedIndexSize;
	core_free(_compressedIndices);
	if (other._compressedIndices != nullptr) {
		_compressedIndices = (uint8_t *)core_malloc(_vecIndices.size() * _compressedIndexSize);
		core_memcpy(_compressedIndices, other._compressedIndices, _vecIndices.size() * _compressedIndexSize);
	} else {
		_compressedIndices = nullptr;
	}
	_offset = other._offset;
	_mayGetResized = other._mayGetResized;
	_mins = other._mins;
	_maxs = other._maxs;
	_lastCameraPos = other._lastCameraPos;
	_initialVertices = other._initialVertices;
	_initialIndices = other._initialIndices;
	return *this;
}

Mesh &Mesh::operator=(Mesh &&other) noexcept {
	_vecIndices = core::move(other._vecIndices);
	_normals = core::move(other._normals);
	_uvs = core::move(other._uvs);
	_vecVertices = core::move(other._vecVertices);
	core_free(_compressedIndices);
	_compressedIndices = other._compressedIndices;
	other._compressedIndices = nullptr;
	_compressedIndexSize = other._compressedIndexSize;
	other._compressedIndexSize = 0u;
	_offset = other._offset;
	_mayGetResized = other._mayGetResized;
	_mins = other._mins;
	_maxs = other._maxs;
	_lastCameraPos = other._lastCameraPos;
	_initialVertices = other._initialVertices;
	_initialIndices = other._initialIndices;

	return *this;
}

Mesh::~Mesh() {
	if (_compressedIndices != nullptr) {
		core_free(_compressedIndices);
	}
}

const NormalArray &Mesh::getNormalVector() const {
	return _normals;
}

const IndexArray &Mesh::getIndexVector() const {
	return _vecIndices;
}

const VertexArray &Mesh::getVertexVector() const {
	return _vecVertices;
}

IndexArray &Mesh::getIndexVector() {
	return _vecIndices;
}

VertexArray &Mesh::getVertexVector() {
	return _vecVertices;
}

NormalArray &Mesh::getNormalVector() {
	return _normals;
}

const UVArray& Mesh::getUVVector() const {
	return _uvs;
}

UVArray& Mesh::getUVVector() {
	return _uvs;
}

size_t Mesh::getNoOfVertices() const {
	return _vecVertices.size();
}

const VoxelVertex &Mesh::getVertex(IndexType index) const {
	return _vecVertices[index];
}

const VoxelVertex *Mesh::getRawVertexData() const {
	return _vecVertices.data();
}

size_t Mesh::getNoOfIndices() const {
	return _vecIndices.size();
}

IndexType Mesh::getIndex(IndexType index) const {
	return _vecIndices[index];
}

const IndexType *Mesh::getRawIndexData() const {
	return _vecIndices.data();
}

const math::Vec3i &Mesh::getOffset() const {
	return _offset;
}

void Mesh::setOffset(const math::Vec3i &offset) {
	_offset = offset;
}

void Mesh::reset() {
	_vecVertices.clear();
	_vecIndices.clear();
	_normals.clear();
	_uvs.clear();
	core_free(_compressedIndices);
	_compressedIndices = nullptr;
	_compressedIndexSize = 0u;
	_offset = math::Vec3i(0);
	_mins = _maxs = math::Vec3f(0.0f);
	_lastCameraPos = math::Vec3f(0.0f);
}

void Mesh::clear() {
	reset();
	_vecVertices.release();
	_vecIndices.release();
	_normals.release();
	_uvs.release();
}

bool Mesh::isEmpty() const {
	return getNoOfVertices() == 0 || getNoOfIndices() == 0;
}

static size_t nextMeshCapacity(size_t capacity, int initial) {
	return capacity + core_max(capacity / 2, (size_t)core_max(0, initial));
}

void Mesh::addTriangle(IndexType index0, IndexType index1, IndexType index2) {
	// Make sure the specified indices correspond to valid vertices.
	core_assert_msg(index0 < _vecVertices.size(), "Index points at an invalid vertex (%i/%i).", (int)index0,
					(int)_vecVertices.size());
	core_assert_msg(index1 < _vecVertices.size(), "Index points at an invalid vertex (%i/%i).", (int)index1,
					(int)_vecVertices.size());
	core_assert_msg(index2 < _vecVertices.size(), "Index points at an invalid vertex (%i/%i).", (int)index2,
					(int)_vecVertices.size());
	if (!_mayGetResized) {
		core_assert_msg(
			_vecIndices.size() + 3 <= _vecIndices.capacity(),
			"addTriangle() call exceeds the capacity of the indices vector and will trigger a realloc (%i vs %i)",
			(int)_vecIndices.size(), (int)_vecIndices.capacity());
	}

	if (_vecIndices.capacity() < _vecIndices.size() + 3) {
		_vecIndices.reserve(nextMeshCapacity(_vecIndices.capacity(), _initialIndices));
	}

	_vecIndices.push_back(index0);
	_vecIndices.push_back(index1);
	_vecIndices.push_back(index2);
}

void Mesh::addQuad(const VoxelVertex (&vertices)[4], bool flipped) {
	const size_t base = _vecVertices.size();
	core_assert(base <= (std::numeric_limits<IndexType>::max)() - 3u);
	core_assert(_mayGetResized || (base + 4 <= _vecVertices.capacity() && _vecIndices.size() + 6 <= _vecIndices.capacity()));
	if (base + 4 > _vecVertices.capacity()) {
		_vecVertices.reserve(nextMeshCapacity(_vecVertices.capacity(), _initialVertices));
	}
	if (_vecIndices.size() + 6 > _vecIndices.capacity()) {
		_vecIndices.reserve(nextMeshCapacity(_vecIndices.capacity(), _initialIndices));
	}
	_vecVertices.append(vertices, 4);
	const IndexType i = (IndexType)base;
	if (flipped) {
		const IndexType indices[] = {i, i + 1, i + 2, i + 2, i + 3, i};
		_vecIndices.append(indices, 6);
	} else {
		const IndexType indices[] = {i, i + 1, i + 3, i + 3, i + 1, i + 2};
		_vecIndices.append(indices, 6);
	}
}

IndexType Mesh::addVertex(const VoxelVertex &vertex) {
	// We should not add more vertices than our chosen index type will let us index.
	core_assert_msg(_vecVertices.size() < (std::numeric_limits<IndexType>::max)(),
					"Mesh has more vertices that the chosen index type allows.");
	if (!_mayGetResized) {
		core_assert_msg(
			_vecVertices.size() + 1 <= _vecVertices.capacity(),
			"addVertex() call exceeds the capacity of the vertices vector and will trigger a realloc (%i vs %i)",
			(int)_vecVertices.size(), (int)_vecVertices.capacity());
	}

	if (_vecVertices.capacity() < _vecVertices.size() + 1) {
		_vecVertices.reserve(nextMeshCapacity(_vecVertices.capacity(), _initialVertices));
	}
	_vecVertices.push_back(vertex);
	return (IndexType)_vecVertices.size() - 1;
}

IndexType Mesh::addVertex(const VoxelVertex &vertex, const math::Vec2f &uv) {
	IndexType idx = addVertex(vertex);
	// keep UVs in sync
	if (_uvs.capacity() < _uvs.size() + 1) {
		_uvs.reserve(nextMeshCapacity(_uvs.capacity(), _initialVertices));
	}
	_uvs.push_back(uv);
	return idx;
}

void Mesh::setNormal(IndexType index, const math::Vec3f &normal) {
	// We should not add more vertices than our chosen index type will let us index.
	core_assert_msg(_normals.size() < (std::numeric_limits<IndexType>::max)(),
					"Mesh has more normals that the chosen index type allows.");
	_normals.resize(_vecVertices.size());
	_normals[index] = normal;
}

void Mesh::removeUnusedVertices() {
	if (_vecVertices.empty()) {
		return;
	}
	if (_vecIndices.empty()) {
		return;
	}
	const size_t vertices = _vecVertices.size();
	const size_t indices = _vecIndices.size();
	core::Buffer<bool> isVertexUsed(vertices);
	isVertexUsed.fill(false);

	for (size_t triCt = 0u; triCt < indices; ++triCt) {
		IndexType v = _vecIndices[triCt];
		isVertexUsed[v] = true;
	}

	size_t noOfUsedVertices = 0;
	IndexArray newPos(vertices);
	for (size_t vertCt = 0u; vertCt < vertices; ++vertCt) {
		if (!isVertexUsed[vertCt]) {
			continue;
		}
		_vecVertices[noOfUsedVertices] = _vecVertices[vertCt];
		// here the assumption that a normal is added for each vertex if
		// at least one normal was added holds
		if (!_normals.empty()) {
			_normals[noOfUsedVertices] = _normals[vertCt];
		}
		newPos[vertCt] = noOfUsedVertices;
		++noOfUsedVertices;
	}

	_vecVertices.shrink(noOfUsedVertices);

	for (size_t triCt = 0u; triCt < indices; ++triCt) {
		_vecIndices[triCt] = newPos[_vecIndices[triCt]];
	}
	_vecIndices.shrink(indices);
}

void Mesh::compressIndices() {
	if (_vecIndices.empty()) {
		core_free(_compressedIndices);
		_compressedIndices = nullptr;
		_compressedIndexSize = 0;
		return;
	}
	const size_t maxSize = _vecIndices.size() * sizeof(voxel::IndexType);
	core_free(_compressedIndices);
	_compressedIndices = (uint8_t *)core_malloc(maxSize);
	util::indexCompress(&_vecIndices.front(), maxSize, _compressedIndexSize, _compressedIndices, maxSize);
}

void Mesh::calculateNormals() {
	if (!_normals.empty()) {
		return;
	}
	_normals.resize(_vecVertices.size());
	_normals.fill(math::Vec3f(0.0f));

	for (size_t i = 0; i < _vecIndices.size(); i += 3) {
		IndexType index0 = _vecIndices[i + 0];
		IndexType index1 = _vecIndices[i + 1];
		IndexType index2 = _vecIndices[i + 2];

		const math::Vec3f &v0 = _vecVertices[index0].position;
		const math::Vec3f &v1 = _vecVertices[index1].position;
		const math::Vec3f &v2 = _vecVertices[index2].position;

		math::Vec3f normal = math::normalize(math::cross(v1 - v0, v2 - v0));

		_normals[index0] += normal;
		_normals[index1] += normal;
		_normals[index2] += normal;
	}

	for (size_t i = 0; i < _normals.size(); ++i) {
		if (math::length(_normals[i]) > 0.0f) {
			_normals[i] = math::normalize(_normals[i]);
		}
	}
}

void Mesh::calculateBounds() {
	_mins = math::Vec3f(std::numeric_limits<float>::max());
	_maxs = math::Vec3f(std::numeric_limits<float>::lowest());
	for (const VoxelVertex &vertex : _vecVertices) {
		_mins = math::min(_mins, vertex.position);
		_maxs = math::max(_maxs, vertex.position);
	}
}

bool Mesh::operator<(const Mesh &rhs) const {
	return math::all(math::lessThan(getOffset(), rhs.getOffset()));
}

struct Triangle {
	const VoxelVertex *v0;
	const VoxelVertex *v1;
	const VoxelVertex *v2;
	voxel::IndexType *i0;
	voxel::IndexType *i1;
	voxel::IndexType *i2;
	voxel::IndexType vi0;
	voxel::IndexType vi1;
	voxel::IndexType vi2;

	inline math::Vec3f center() const {
		return (v0->position + v1->position + v2->position) / 3.0f;
	}

	Triangle(const VoxelVertex *_v0, const VoxelVertex *_v1, const VoxelVertex *_v2, voxel::IndexType *_i0,
			 voxel::IndexType *_i1, voxel::IndexType *_i2)
		: v0(_v0), v1(_v1), v2(_v2), i0(_i0), i1(_i1), i2(_i2) {
		if (_i0 != nullptr) {
			vi0 = *_i0;
			vi1 = *_i1;
			vi2 = *_i2;
		} else {
			vi0 = -1;
			vi1 = -1;
			vi2 = -1;
		}
	}

	Triangle(const Triangle &rhs)
		: v0(rhs.v0), v1(rhs.v1), v2(rhs.v2), i0(rhs.i0), i1(rhs.i1), i2(rhs.i2), vi0(rhs.vi0), vi1(rhs.vi1),
		  vi2(rhs.vi2) {
	}

	Triangle(Triangle &&rhs) noexcept
		: v0(rhs.v0), v1(rhs.v1), v2(rhs.v2), i0(rhs.i0), i1(rhs.i1), i2(rhs.i2), vi0(rhs.vi0), vi1(rhs.vi1),
		  vi2(rhs.vi2) {
	}

	Triangle &operator=(const Triangle &rhs) {
		if (this == &rhs) {
			return *this;
		}
		v0 = rhs.v0;
		v1 = rhs.v1;
		v2 = rhs.v2;
		vi0 = rhs.vi0;
		vi1 = rhs.vi1;
		vi2 = rhs.vi2;
		if (rhs.v0 != nullptr) {
			*i0 = vi0;
			*i1 = vi1;
			*i2 = vi2;
		} else {
			i0 = nullptr;
			i1 = nullptr;
			i2 = nullptr;
		}
		return *this;
	}

	Triangle &operator=(Triangle &&rhs) noexcept {
		if (this == &rhs) {
			return *this;
		}
		v0 = rhs.v0;
		v1 = rhs.v1;
		v2 = rhs.v2;
		vi0 = rhs.vi0;
		vi1 = rhs.vi1;
		vi2 = rhs.vi2;
		if (rhs.i0 != nullptr) {
			*i0 = vi0;
			*i1 = vi1;
			*i2 = vi2;
		} else {
			i0 = nullptr;
			i1 = nullptr;
			i2 = nullptr;
		}
		return *this;
	}
};

struct TriangleView {
	TriangleView(const VertexArray &vecVertices, IndexArray &vecIndices)
		: _vecVertices(vecVertices), _vecIndices(vecIndices) {
	}
	const VertexArray &_vecVertices;
	IndexArray &_vecIndices;

	int size() const {
		return (int)_vecIndices.size() / 3;
	}

	class iterator {
	private:
		Triangle _tri{nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
		const VertexArray *_vecVertices;
		IndexArray *_vecIndices;
		int _idx;

		void updateTri() {
			if (_idx < 0 || _idx >= (int)_vecIndices->size() / 3) {
				_tri = Triangle(nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
				return;
			}
			_tri.i0 = &(*_vecIndices)[(_idx * 3) + 0];
			_tri.i1 = &(*_vecIndices)[(_idx * 3) + 1];
			_tri.i2 = &(*_vecIndices)[(_idx * 3) + 2];
			_tri.v0 = &(*_vecVertices)[*_tri.i0];
			_tri.v1 = &(*_vecVertices)[*_tri.i1];
			_tri.v2 = &(*_vecVertices)[*_tri.i2];
			_tri.vi0 = *_tri.i0;
			_tri.vi1 = *_tri.i1;
			_tri.vi2 = *_tri.i2;
		}

	public:
		iterator(const VertexArray *vecVertices, IndexArray *vecIndices, int idx)
			: _vecVertices(vecVertices), _vecIndices(vecIndices), _idx(idx) {
			updateTri();
		}

		iterator(iterator &&i) noexcept : _vecVertices(i._vecVertices), _vecIndices(i._vecIndices), _idx(i._idx) {
			i._vecVertices = nullptr;
			i._vecIndices = nullptr;
			i._idx = -1;
			i.updateTri();
			updateTri();
		}

		iterator(const iterator &i) : _vecVertices(i._vecVertices), _vecIndices(i._vecIndices), _idx(i._idx) {
			updateTri();
		}

		iterator operator=(const iterator &i) {
			if (this == &i) {
				return *this;
			}
			_idx = i._idx;
			updateTri();
			return *this;
		}

		iterator operator=(iterator &&i) noexcept {
			if (this == &i) {
				return *this;
			}
			_idx = i._idx;
			i._vecVertices = nullptr;
			i._vecIndices = nullptr;
			i._idx = -1;
			i.updateTri();
			updateTri();
			return *this;
		}

		Triangle &operator*() {
			return _tri;
		}

		const Triangle &operator*() const {
			return _tri;
		}

		bool operator==(const iterator &rhs) const {
			return _idx == rhs._idx;
		}

		bool operator!=(const iterator &rhs) const {
			return _idx != rhs._idx;
		}

		iterator &operator--() {
			--_idx;
			updateTri();
			return *this;
		}

		iterator &operator++() {
			++_idx;
			updateTri();
			return *this;
		}
	};

	iterator begin() {
		return iterator(&_vecVertices, &_vecIndices, 0);
	}

	iterator end() {
		return iterator(&_vecVertices, &_vecIndices, size());
	}
};

bool Mesh::sort(const math::Vec3f &cameraPos) {
	core_trace_scoped(MeshSort);
	if (math::all(math::epsilonEqual(cameraPos, _lastCameraPos, math::Vec3f(0.5f)))) {
		return false;
	}
	_lastCameraPos = cameraPos;
	TriangleView triView(_vecVertices, _vecIndices);
	app::sort_parallel(triView.begin(), triView.end(), [&cameraPos](const Triangle &lhs, const Triangle &rhs) {
		return math::distance2(lhs.center(), cameraPos) < math::distance2(rhs.center(), cameraPos);
	});
	return true;
}

void Mesh::optimize() {
	if (isEmpty()) {
		return;
	}
	core_trace_scoped(MeshOptimize);

	meshopt_optimizeVertexCache(_vecIndices.data(), _vecIndices.data(), _vecIndices.size(), _vecVertices.size());
	meshopt_optimizeOverdraw(_vecIndices.data(), _vecIndices.data(), _vecIndices.size(), &_vecVertices.data()->position.x,
							 _vecVertices.size(), sizeof(VoxelVertex), 1.05f);

	const float simplifyRatio = core::getVar(cfg::VoxformatMeshSimplifyRatio)->floatVal();
	const size_t oldIndexCount = _vecIndices.size();
	if (simplifyRatio > 0.0f && simplifyRatio < 1.0f && oldIndexCount >= 9) {
		const size_t vertexCount = _vecVertices.size();
		constexpr size_t attributeCount = 3;
		constexpr size_t attributeStride = attributeCount * sizeof(float);
		static const float attributeWeights[attributeCount] = {10.0f, 2.0f, 2.0f};

		core::Buffer<float> attributes(vertexCount * attributeCount);
		for (size_t i = 0; i < vertexCount; ++i) {
			const VoxelVertex &vertex = _vecVertices[i];
			attributes[i * attributeCount + 0] = (float)vertex.colorIndex;
			attributes[i * attributeCount + 1] = (float)vertex.ambientOcclusion;
			attributes[i * attributeCount + 2] = (float)vertex.normalIndex;
		}

		const IndexArray oldIndices(_vecIndices);
		const size_t targetIndexCount =
			core_max((size_t)3, (size_t)((float)oldIndexCount * simplifyRatio));
		const float targetError = 0.02f;
		const unsigned int options =
			meshopt_SimplifyLockBorder | meshopt_SimplifyErrorClamped | meshopt_SimplifyPermissive;
		float resultError = 0.0f;
		const size_t newSize = meshopt_simplifyWithAttributes(
			_vecIndices.data(), oldIndices.data(), oldIndexCount, &_vecVertices.data()->position.x, vertexCount,
			sizeof(VoxelVertex), attributes.data(), attributeStride, attributeWeights, attributeCount, nullptr,
			targetIndexCount, targetError, options, &resultError);
		Log::debug("Mesh simplify: %i -> %i indices (target %i), error %f", (int)oldIndexCount, (int)newSize,
				   (int)targetIndexCount, resultError);
		_vecIndices.shrink(newSize);
	}

	// All vertex streams must use the same fetch remap to preserve their association.
	const size_t vertexCount = _vecVertices.size();
	IndexArray remap(vertexCount);
	const size_t usedVertexCount =
		meshopt_optimizeVertexFetchRemap(remap.data(), _vecIndices.data(), _vecIndices.size(), vertexCount);
	meshopt_remapVertexBuffer(_vecVertices.data(), _vecVertices.data(), vertexCount, sizeof(VoxelVertex), remap.data());
	if (!_normals.empty()) {
		core_assert(_normals.size() == vertexCount);
		meshopt_remapVertexBuffer(_normals.data(), _normals.data(), vertexCount, sizeof(math::Vec3f), remap.data());
		_normals.shrink(usedVertexCount);
	}
	if (!_uvs.empty()) {
		core_assert(_uvs.size() == vertexCount);
		meshopt_remapVertexBuffer(_uvs.data(), _uvs.data(), vertexCount, sizeof(math::Vec2f), remap.data());
		_uvs.shrink(usedVertexCount);
	}
	meshopt_remapIndexBuffer(_vecIndices.data(), _vecIndices.data(), _vecIndices.size(), remap.data());
	_vecVertices.shrink(usedVertexCount);
}

namespace {

struct TopoVertKey {
	int64_t x;
	int64_t y;
	int64_t z;
	bool operator==(const TopoVertKey &o) const {
		return x == o.x && y == o.y && z == o.z;
	}
};

struct TopoVertHash {
	size_t operator()(const TopoVertKey &k) const {
		uint64_t h = (uint64_t)k.x * 73856093ull;
		h ^= (uint64_t)k.y * 19349663ull;
		h ^= (uint64_t)k.z * 83492791ull;
		return (size_t)h;
	}
};

struct TopoEdgeHash {
	size_t operator()(uint64_t k) const {
		return (size_t)((k ^ (k >> 32)) * 2654435761ull);
	}
};

struct TopoTriKey {
	uint32_t a;
	uint32_t b;
	uint32_t c;
	bool operator==(const TopoTriKey &o) const {
		return a == o.a && b == o.b && c == o.c;
	}
};

struct TopoTriHash {
	size_t operator()(const TopoTriKey &k) const {
		uint64_t h = (uint64_t)k.a * 73856093ull;
		h ^= (uint64_t)k.b * 19349663ull;
		h ^= (uint64_t)k.c * 83492791ull;
		return (size_t)h;
	}
};

} // namespace

MeshTopologyStats Mesh::analyzeTopology(double quantScale) const {
	MeshTopologyStats stats;
	if (_vecVertices.empty() || _vecIndices.size() < 3u) {
		return stats;
	}

	const size_t vertCount = _vecVertices.size();
	core::Buffer<uint32_t> vertId(vertCount);
	if (quantScale > 0.0) {
		core::Map<TopoVertKey, uint32_t, 1031, TopoVertHash> vertMap(core_max(16, (int)vertCount));
		uint32_t nextVertId = 0;
		for (size_t v = 0; v < vertCount; ++v) {
			const math::Vec3f &pos = _vecVertices[v].position;
			const TopoVertKey key{
				(int64_t)math::round((double)pos.x * quantScale),
				(int64_t)math::round((double)pos.y * quantScale),
				(int64_t)math::round((double)pos.z * quantScale)
			};
			auto it = vertMap.find(key);
			if (it != vertMap.end()) {
				vertId[v] = it->value;
			} else {
				const uint32_t assigned = nextVertId++;
				vertMap.put(key, assigned);
				vertId[v] = assigned;
			}
		}
	} else {
		for (size_t v = 0; v < vertCount; ++v) {
			vertId[v] = (uint32_t)v;
		}
	}

	const size_t triCount = _vecIndices.size() / 3u;
	const int maxEdges = core_max(16, (int)(triCount * 3u));
	const int maxTris = core_max(16, (int)triCount);
	core::Map<uint64_t, int, 1031, TopoEdgeHash> directedEdges(maxEdges);
	core::Map<uint64_t, int, 1031, TopoEdgeHash> undirEdges(maxEdges);
	core::Set<TopoTriKey, 1031, TopoTriHash> seenTris(maxTris);

	for (size_t i = 0; i + 2u < _vecIndices.size(); i += 3u) {
		++stats.triangles;
		const IndexType i0 = _vecIndices[i + 0u];
		const IndexType i1 = _vecIndices[i + 1u];
		const IndexType i2 = _vecIndices[i + 2u];
		if ((size_t)i0 >= vertCount || (size_t)i1 >= vertCount || (size_t)i2 >= vertCount) {
			++stats.degenerateTriangles;
			continue;
		}
		const uint32_t v0 = vertId[i0];
		const uint32_t v1 = vertId[i1];
		const uint32_t v2 = vertId[i2];
		if (v0 == v1 || v1 == v2 || v2 == v0) {
			++stats.degenerateTriangles;
			continue;
		}

		uint32_t sv[3] = {v0, v1, v2};
		if (sv[0] > sv[1]) {
			core::exchange(sv[0], sv[1]);
		}
		if (sv[1] > sv[2]) {
			core::exchange(sv[1], sv[2]);
		}
		if (sv[0] > sv[1]) {
			core::exchange(sv[0], sv[1]);
		}
		if (!seenTris.insert(TopoTriKey{sv[0], sv[1], sv[2]})) {
			++stats.coincidentTriangles;
		}

		const uint32_t pair[3][2] = {{v0, v1}, {v1, v2}, {v2, v0}};
		for (int e = 0; e < 3; ++e) {
			const uint64_t dk = ((uint64_t)pair[e][0] << 32) | (uint64_t)pair[e][1];
			auto dit = directedEdges.find(dk);
			directedEdges.put(dk, dit != directedEdges.end() ? dit->value + 1 : 1);

			const uint32_t lo = pair[e][0] < pair[e][1] ? pair[e][0] : pair[e][1];
			const uint32_t hi = pair[e][0] < pair[e][1] ? pair[e][1] : pair[e][0];
			const uint64_t uk = ((uint64_t)lo << 32) | (uint64_t)hi;
			auto uit = undirEdges.find(uk);
			undirEdges.put(uk, uit != undirEdges.end() ? uit->value + 1 : 1);
		}
	}

	for (auto it = directedEdges.begin(); it != directedEdges.end(); ++it) {
		const uint64_t u = it->key >> 32;
		const uint64_t v = it->key & 0xffffffffull;
		const uint64_t rev = (v << 32) | u;
		auto revIt = directedEdges.find(rev);
		const int revCount = revIt != directedEdges.end() ? revIt->value : 0;
		if (it->value != revCount) {
			++stats.openEdges;
		}
	}

	for (auto it = undirEdges.begin(); it != undirEdges.end(); ++it) {
		if (it->value != 2) {
			++stats.nonManifoldEdges;
		}
	}

	return stats;
}

bool Mesh::isWatertightAndManifold(double quantScale) const {
	return analyzeTopology(quantScale).isWatertightAndManifold();
}

} // namespace voxel
