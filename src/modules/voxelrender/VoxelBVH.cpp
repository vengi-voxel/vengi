/**
 * @file
 */
#include "VoxelBVH.h"
#include "BrickGrid.h"
#include "BvhShaderConstants.h"
#include "BvhpagesShaderConstants.h"
#include "Shadow.h"
#include "app/ForParallel.h"
#include "core/Algorithm.h"
#include "core/Log.h"
#include "math/Mat4Ops.h"
#include "palette/NormalPalette.h"
#include "palette/NormalPaletteColorUtil.h"
#include "palette/Palette.h"
#include "palette/PaletteColorUtil.h"
#include "video/ScopedState.h"
#include "voxel/RawVolume.h"
#include "voxelutil/VolumeVisitor.h"

namespace voxelrender {

static constexpr int PageWidth = 256;
static constexpr int PageWords = PageWidth * PageWidth;
static constexpr int PaletteWidth = 3 * palette::PaletteMaxColors;

static video::TexturePtr table(const char *name, int width, int height) {
	video::TextureConfig cfg;
	cfg.format(video::TextureFormat::RGBA32F).filter(video::TextureFilter::Nearest).wrap(video::TextureWrap::ClampToEdge);
	return core::make_shared<video::Texture>(cfg, width, height, name);
}

bool VoxelBVH::init() {
	const int maxAxis = video::limiti(video::Limit::Max3DTextureSize);
	if (maxAxis < PageWidth) {
		return false;
	}
	// A grid entry stores a 24-bit brick index and eight occupancy bits.
	_limit = core_min(2048, maxAxis) * PageWords;
	alignas(16) shader::BvhData::TreeData tree{};
	static_assert(sizeof(tree) == sizeof(shader::BvhshadowData::TreeData));
	const int position = _quad.createFullscreenQuad();
	_ready = position >= 0 && _shader.setup() && _shadow.setup() && _oit.setup() && _data.create(tree) &&
			 _quad.addAttribute(_shader.getPosAttribute(position, &math::Vec2f::x));
	if (!_ready) {
		_shader.shutdown();
		_shadow.shutdown();
		_oit.shutdown();
		_quad.shutdown();
		_data.shutdown();
	}
	return _ready;
}

void VoxelBVH::shutdown() {
	video::deleteTimerQuery(_timer);
	_pending = false;
	_timings = {};
	_sampleArea = 0;
	_requests.shutdown();
	_hits.shutdown();
	if (_pages.isInitialized()) {
		_pages.shutdown();
	}
	if (_pageShadow.isInitialized()) {
		_pageShadow.shutdown();
	}
	_paged = false;
	_hitSize = math::Vec2i(0);
	_placements.release();
	_sources.release();
	_pendingGrids.release();
	_treeDirty = true;
	_instances.release();
	_nodes.release();
	_colors.release();
	_words.release();
	_tree = nullptr;
	_tiles = nullptr;
	_bins.release();
	_atlas = nullptr;
	_palettes = nullptr;
	_quad.shutdown();
	_data.shutdown();
	if (_ready) {
		_shader.shutdown();
		_shadow.shutdown();
		_oit.shutdown();
	}
	_ready = _colorsDirty = _repack = _atlasFull = false;
}

void VoxelBVH::invalidate(int source) {
	if (source >= 0 && source < (int)_sources.size()) {
		_sources[source].volume = nullptr;
		_atlasFull = false;
	}
}

bool VoxelBVH::pack(Source &src, const voxel::RawVolume &volume) {
	const math::Vec3i lower = volume.region().getLowerCorner();
	const math::Vec3i size = (volume.region().getDimensionsInVoxels() + 1) / 2;
	const int64_t cells = (int64_t)size.x * size.y * size.z;
	if (cells <= 0 || cells > _limit) {
		return false;
	}
	const uint32_t first = ((uint32_t)cells + 7u) & ~7u;
	core::Buffer<uint32_t> data(first);
	math::Vec3i mins = volume.region().getUpperCorner();
	math::Vec3i maxs = lower;
	// Project occupied parts of a sparse model separately. Each block is at least
	// eight bricks wide, and references share the same local bounds.
	const math::Vec3i step = math::max((size * 2 + 3) / 4, math::Vec3i(16));
	math::Vec3i blockMin[64], blockMax[64];
	for (int i = 0; i < 64; ++i) {
		blockMin[i] = size * 2;
		blockMax[i] = math::Vec3i(-1);
	}
	bool overflow = false;
	voxelutil::visitVolume(volume, [&](int x, int y, int z, const voxel::Voxel &v) {
		if (voxel::isTransparent(v.getMaterial()) || overflow) {
			return;
		}
		const math::Vec3i p = math::Vec3i(x, y, z) - lower;
		const math::Vec3i block = p / step;
		const int b = block.x + 4 * (block.y + 4 * block.z);
		blockMin[b] = math::min(blockMin[b], p);
		blockMax[b] = math::max(blockMax[b], p);
		// Keep horizontal neighbours together in the atlas. Slots inside a brick stay in XYZ order.
		const int i = p.x / 2 + size.x * (p.z / 2 + size.z * (p.y / 2));
		const int bit = (p.x & 1) + 2 * (p.y & 1) + 4 * (p.z & 1);
		if (!data[i]) {
			if (data.size() + 8 > (size_t)_limit) {
				overflow = true;
				return;
			}
			// The high 24 bits address an aligned group of eight payload words.
			data[i] = (uint32_t)(data.size() / 8) << 8u;
			data.resize(data.size() + 8);
		}
		data[i] |= 1u << bit;
		data[(data[i] >> 8u) * 8 + bit] = v.getColor() | (v.getNormal() << 8u) | (v.getFlags() << 16u);
	}, voxelutil::VisitSolid());
	if (overflow) {
		return false;
	}
	src.blocks.clear();
	src.empty = data.size() == first;
	src.size = size;
	if (src.empty) {
		src.volume = &volume;
		return true;
	}
	int64_t covered = 0;
	int occupied = 0;
	for (int i = 0; i < 64; ++i) {
		if (blockMax[i].x >= 0) {
			mins = math::min(mins, lower + blockMin[i]);
			maxs = math::max(maxs, lower + blockMax[i]);
			covered += voxel::Region(blockMin[i], blockMax[i]).voxels();
			++occupied;
		}
	}
	src.bounds = voxel::Region(mins, maxs + 1);
	// If the blocks cover the entire model box, the root bounds suffice.
	if (covered < voxel::Region(mins, maxs).voxels()) {
		src.blocks.reserve(occupied);
		for (int i = 0; i < 64; ++i) {
			if (blockMax[i].x >= 0) {
				src.blocks.push_back(voxel::Region(lower + blockMin[i], lower + blockMax[i] + 1));
			}
		}
	}
	const uint32_t count = ((uint32_t)data.size() + PageWidth - 1) & ~(PageWidth - 1u);
	if (count > src.capacity) {
		// When an edit outgrows its slot, compact the other sources instead of
		// appending a new copy of the edited model on every growth.
		if (src.capacity > 0 || _words.size() + count > (size_t)_limit) {
			uint32_t used = 0;
			for (const Source &other : _sources) {
				if (&other != &src && other.volume && !other.empty) {
					used += other.capacity;
				}
			}
			if (used + count > (uint32_t)_limit) {
				return false;
			}
			core::Buffer<uint32_t> compact(used + count);
			uint32_t pos = 0;
			for (Source &other : _sources) {
				if (&other == &src) {
					continue;
				}
				if (!other.volume || other.empty) {
					other.capacity = 0;
					continue;
				}
				core_memcpy(compact.data() + pos, _words.data() + other.start, other.capacity * sizeof(uint32_t));
				other.start = pos;
				pos += other.capacity;
			}
			_words = core::move(compact);
			src.start = pos;
		} else {
			src.start = (uint32_t)_words.size();
			_words.resize(_words.size() + count);
		}
		src.capacity = count;
		_repack = true;
	}
	src.volume = &volume;
	core_memcpy(_words.data() + src.start, data.data(), data.size() * sizeof(uint32_t));
	src.buildGrid = true;
	return true;
}

bool VoxelBVH::upload() {
	// Packing may relocate the atlas. Once all ranges are stable, each
	// changed model owns a disjoint range, even if it has many instances.
	app::for_parallel(0, (int)_pendingGrids.size(), [&](int start, int end) {
		for (int i = start; i < end; ++i) {
			Source &src = _sources[_pendingGrids[i]];
			if (!src.buildGrid || !src.volume || src.empty) {
				continue;
			}
			buildBVHShadowGrid(_words.data() + src.start, {src.size.x, src.size.z, src.size.y});
			src.buildGrid = false;
		}
	});

	if (_repack) {
		const int depth = (int)(_words.size() + PageWords - 1) / PageWords;
		_words.resize(depth * PageWords);
		video::TextureConfig cfg;
		cfg.type(video::TextureType::Texture3D).format(video::TextureFormat::R32U).layers(depth);
		cfg.filter(video::TextureFilter::Nearest).wrap(video::TextureWrap::ClampToEdge);
		_atlas = core::make_shared<video::Texture>(cfg, PageWidth, PageWidth, "bvh-bricks");
		_atlas->upload((const uint8_t *)_words.data(), depth);
		if (_atlas->handle() == video::InvalidId) {
			return false;
		}
		Log::debug("Voxel BVH atlas: %i pages", depth);
	}
	while (!_pendingGrids.empty()) {
		Source &src = _sources[_pendingGrids.back()];
		if (!_repack && src.volume && !src.empty) {
			for (uint32_t pos = src.start; pos < src.start + src.capacity;) {
				const int row = (pos / PageWidth) % PageWidth;
				const int rows = core_min(PageWidth - row, (int)((src.start + src.capacity - pos) / PageWidth));
				const video::TextureRegion3D region{{0, row, (int)pos / PageWords}, {PageWidth, rows, 1}};
				if (!_atlas->uploadRegions(&region, 1, _words.data() + pos, rows * PageWidth)) {
					return false;
				}
				pos += rows * PageWidth;
			}
		}
		src.queued = false;
		_pendingGrids.pop();
	}
	_repack = false;
	if (_colorsDirty) {
		_palettes = table("bvh-palettes", PaletteWidth, (int)_colors.size() / PaletteWidth);
		_palettes->upload((const uint8_t *)_colors.data());
		_colorsDirty = false;
	}
	return _atlas && _palettes && _palettes->handle() != video::InvalidId;
}

// Preorder plus an escape index permits stackless traversal. Visit the nearer child first.
void VoxelBVH::build(int first, int end, const math::Vec3f &eye, float parentArea) {
	Instance &instance = _instances[first];
	math::Vec3f mins = instance.mins;
	math::Vec3f maxs = instance.maxs;
	for (int i = first + 1; i < end; ++i) {
		mins = math::min(mins, _instances[i].mins);
		maxs = math::max(maxs, _instances[i].maxs);
	}
	// A binary branch saves two child box tests on a miss. If the surface area
	// predicts fewer than half misses, link its children directly into the parent.
	const math::Vec3f d = maxs - mins;
	const float area = d.x * d.y + d.y * d.z + d.z * d.x;
	const bool leafNode = end - first == 1;
	const bool emit = leafNode || parentArea == 0.0f || 2.0f * area < parentArea;
	const int index = _nodeCount * 2;
	if (emit) {
		++_nodeCount;
		_nodes[index] = math::Vec4f(mins, 0.0f);
		_nodes[index + 1] = math::Vec4f(maxs, 0.0f);
	}
	if (leafNode) {
		instance.node = index;
		const Placement &item = _placements[instance.placement];
		const int leaf = 2 * ((int)_instances.size() * 2 - 1) + 6 * first;
		_nodes[index + 1].w = item.opacity < 1.0f - 1e-5f ? -(float)leaf : (float)leaf;
		const Source &src = _sources[item.source];
		const math::Mat4f inv = math::inverse(item.model);
		const math::Vec3i lower = src.volume->region().getLowerCorner();
		for (int i = 0; i < 3; ++i) {
			_nodes[leaf + i] = math::Vec4f(inv[0][i], inv[1][i], inv[2][i], inv[3][i] - (float)lower[i]);
		}
		_nodes[leaf + 3] = math::Vec4f(math::Vec3f(src.size), (float)(src.start / PageWidth));
		_nodes[leaf + 4] = math::Vec4f(math::Vec3f(lower), (float)src.paletteRow);
		_nodes[leaf + 5] = math::Vec4f(item.opacity, item.grayed ? 1.0f : 0.0f, item.locked ? 1.0f : 0.0f, 0.0f);
	} else {
		// Use a binned surface area heuristic to reduce overlap between siblings.
		constexpr int Bins = 8;
		struct Bin {
			math::Vec3f lo;
			math::Vec3f hi;
			int n = 0;
			void extend(const math::Vec3f &a, const math::Vec3f &b, int count) {
				if (count > 0) {
					lo = n ? math::min(lo, a) : a;
					hi = n ? math::max(hi, b) : b;
					n += count;
				}
			}
			float cost() const {
				const math::Vec3f d = hi - lo;
				return (d.x * d.y + d.y * d.z + d.z * d.x) * (float)n;
			}
		};
		const math::Vec3f scale = math::Vec3f(0.5f * Bins) / math::max(maxs - mins, math::Vec3f(1e-6f));
		const auto binIndex = [&](const Instance &v, int a) {
			return math::clamp((int)((v.mins[a] + v.maxs[a] - 2 * mins[a]) * scale[a]), 0, Bins - 1);
		};
		int axis = 0;
		int split = 0;
		float best = 0.0f;
		for (int a = 0; a < 3; ++a) {
			Bin bins[Bins]{};
			for (int i = first; i < end; ++i) {
				const Instance &v = _instances[i];
				bins[binIndex(v, a)].extend(v.mins, v.maxs, 1);
			}
			Bin left;
			Bin right[Bins]{};
			for (int i = Bins - 1; i > 0; --i) {
				if (i < Bins - 1) {
					right[i] = right[i + 1];
				}
				right[i].extend(bins[i].lo, bins[i].hi, bins[i].n);
			}
			for (int i = 1; i < Bins; ++i) {
				left.extend(bins[i - 1].lo, bins[i - 1].hi, bins[i - 1].n);
				if (!left.n || !right[i].n || core_min(left.n, right[i].n) < (end - first) / Bins) {
					continue;
				}
				const float cost = left.cost() + right[i].cost();
				if (!split || cost < best) {
					split = i;
					axis = a;
					best = cost;
				}
			}
		}
		int mid = first;
		const bool reverse = eye[axis] > 0.5f * (mins[axis] + maxs[axis]);
		if (split) {
			for (int i = first; i < end; ++i) {
				if ((binIndex(_instances[i], axis) < split) != reverse) {
					core::exchange(_instances[i], _instances[mid]);
					++mid;
				}
			}
		} else {
			mid = (first + end) / 2;
		}
		const float enclosingArea = emit ? area : parentArea;
		build(first, mid, eye, enclosingArea);
		build(mid, end, eye, enclosingArea);
	}
	if (emit) {
		_nodes[index].w = (float)_nodeCount;
	}
}

bool VoxelBVH::prepare(const voxel::MeshState &state, const math::Vec3f &eye, const math::Mat4f &projection) {
	if (_atlasFull || (!_ready && !init())) {
		return false;
	}
	const int limit = video::limiti(video::Limit::MaxTextureSize);
	size_t numInstances = 0;
	for (int idx : state.activeIndices()) {
		if (state.hidden(idx) || state.opacity(idx) <= 0.0f) {
			continue;
		}
		const int id = state.resolveIdx(idx);
		if (id < 0) {
			return false;
		}
		const voxel::RawVolume *volume = state.volume(id);
		if (!volume) {
			continue;
		}
		if ((size_t)id >= _sources.size()) {
			_sources.resize(id + 1);
		}
		Source &src = _sources[id];
		const bool changed = src.volume != volume;
		if (changed) {
			_treeDirty = true;
			if (!pack(src, *volume)) {
				// Retry after a volume change, not on every frame of a large scene.
				_atlasFull = true;
				return false;
			}
			if (!src.empty && !src.queued) {
				_pendingGrids.push_back(id);
				src.queued = true;
			}
		}
		if (src.empty) {
			continue;
		}
		const palette::Palette &palette = state.palette(id);
		const palette::NormalPalette &normals = state.normalsPalette(id);
		if (src.paletteRow < 0) {
			const int row = (int)(_colors.size() / PaletteWidth);
			if (row >= limit) {
				return false;
			}
			src.paletteRow = row;
			_colors.resize((row + 1) * PaletteWidth);
			_colorsDirty = true;
		}
		if (changed || src.paletteHash != palette.hash() || src.normalsHash != normals.hash()) {
			math::Vec4f *row = _colors.data() + src.paletteRow * PaletteWidth;
			palette::toVec4f(palette, row, row + palette::PaletteMaxColors);
			row[2 * palette::PaletteMaxColors] = math::Vec4f(1, 0, 0, 1);
			palette::toVec4f(normals, row + 2 * palette::PaletteMaxColors + NORMAL_PALETTE_OFFSET);
			src.paletteHash = palette.hash();
			src.normalsHash = normals.hash();
			_colorsDirty = true;
		}
		const math::Mat4f &model = state.model(idx);
		const float det = math::det3x3(model);
		if (!math::isfinite(det) || math::abs(det) < 1e-8f || !math::all(math::isfinite(state.mins(idx))) ||
			!math::all(math::isfinite(state.maxs(idx)))) {
			return false;
		}
		const Placement placement{model, idx, id, state.opacity(idx), state.grayed(idx), state.locked(idx)};
		if (numInstances >= _placements.size()) {
			_placements.push_back(placement);
			_treeDirty = true;
		} else if (!(_placements[numInstances] == placement)) {
			_placements[numInstances] = placement;
			_treeDirty = true;
		}
		++numInstances;
	}
	if (_placements.size() != numInstances) {
		_placements.resize(numInstances);
		_treeDirty = true;
	}
	if (!numInstances || !upload()) {
		return false;
	}
	if (!_treeDirty) {
		// Reorder near and far children only after a significant change of viewpoint.
		const math::Vec3f size = math::Vec3f(_nodes[1]) - math::Vec3f(_nodes[0]);
		if (math::length(eye - _eye) <= 0.125f * math::length(size)) {
			return (_tiles && _tileProjection == projection) || prepareTiles(projection);
		}
	}
	_paged = false;
	_eye = eye;
	_instances.clear();
	for (int i = 0; i < (int)_placements.size(); ++i) {
		const Placement &placement = _placements[i];
		math::Vec3f mins, maxs;
		_sources[placement.source].bounds.transformArvo(placement.model, mins, maxs);
		_instances.push_back({mins, maxs, i, -1});
	}
	const int height = (10 * (int)_instances.size() + PageWidth - 1) / PageWidth;
	if (height > limit) {
		return false;
	}
	_nodes.resize(height * PageWidth);
	_nodeCount = 0;
	build(0, (int)_instances.size(), eye, 0.0f);
	if (!_tree || _tree->height() != height) {
		_tree = table("bvh-nodes", PageWidth, height);
	}
	_tree->upload((const uint8_t *)_nodes.data());
	_treeDirty = _tree->handle() == video::InvalidId;
	return !_treeDirty && prepareTiles(projection);
}

void VoxelBVH::bind(const math::Mat4f &projection, bool binary, const math::Vec4i &pages) {
	alignas(16) shader::BvhData::TreeData tree{};
	tree.unproject = math::inverse(projection);
	tree.project = projection;
	tree.nodeCount = _nodeCount;
	tree.binary = binary ? 1 : 0;
	tree.pages = pages;
	core_assert_always(_data.update(tree));
	bindShadowTextures();
}

void VoxelBVH::bindShadowTextures() const {
	core_assert_always(video::bindTexture(_shader.getBoundNodesTexUnit(), _tree));
	core_assert_always(video::bindTexture(_shader.getBoundAtlasTexUnit(), _atlas));
}

// Bin projected leaf bounds in traversal order. Overlapping instances can fill a tile,
// in which case its rays walk the complete tree instead of a truncated list.
bool VoxelBVH::prepareTiles(const math::Mat4f &projection) {
	// A new projection or a rebuilt tree changes the per-pixel hit records.
	_hitSize = math::Vec2i(0);
	constexpr int width = shader::BvhShaderConstants::getTileWidth();
	constexpr int height = shader::BvhShaderConstants::getTileHeight();
	constexpr int stride = shader::BvhShaderConstants::getTileStride();
	constexpr int count = stride * 4;
	if (!_tiles) {
		_tiles = table("bvh-tiles", width * stride, height);
		_bins.resize(width * height * stride);
	}
	_coveredTiles = 0;
	for (int i = 0; i < width * height; ++i) {
		_bins[i * stride].x = 0;
	}
	const auto project = [&](const math::Vec3f &lo, const math::Vec3f &hi, math::Vec4i &rect) {
		float minX = 1.0f, minY = 1.0f, maxX = -1.0f, maxY = -1.0f;
		bool front = false;
		for (int j = 0; j < 8; ++j) {
			const math::Vec4f corner(j & 1 ? hi.x : lo.x, j & 2 ? hi.y : lo.y, j & 4 ? hi.z : lo.z, 1.0f);
			const math::Vec4f v = projection * corner;
			if (v.w <= 0.0f) {
				// A corner behind the eye can extend a clipped edge to the viewport boundary.
				if (v.x <= -v.w) {
					minX = -1.0f;
				}
				if (v.x >= v.w) {
					maxX = 1.0f;
				}
				if (v.y <= -v.w) {
					minY = -1.0f;
				}
				if (v.y >= v.w) {
					maxY = 1.0f;
				}
				continue;
			}
			front = true;
			const float rw = 1.0f / v.w;
			minX = core_min(minX, v.x * rw);
			maxX = core_max(maxX, v.x * rw);
			minY = core_min(minY, v.y * rw);
			maxY = core_max(maxY, v.y * rw);
		}
		if (!front || minX >= 1.0f || minY >= 1.0f || maxX <= -1.0f || maxY <= -1.0f) {
			return false;
		}
		rect.x = (int)core_max(0.0f, (1.0f + minX) * (width / 2) - 0.001f);
		rect.z = (int)core_min(width - 1.0f, (1.0f + maxX) * (width / 2) + 0.001f);
		rect.y = (int)core_max(0.0f, (1.0f + minY) * (height / 2) - 0.001f);
		rect.w = (int)core_min(height - 1.0f, (1.0f + maxY) * (height / 2) + 0.001f);
		return true;
	};
	const auto append = [&](const math::Vec4i &rect, int node) {
		for (int y = rect.y; y <= rect.w; ++y) {
			for (int x = rect.x; x <= rect.z; ++x) {
				math::Vec4f *bin = &_bins[(y * width + x) * stride];
				int n = (int)bin->x;
				// Blocks of a leaf are consecutive. Keep one entry per model in BVH order.
				if (n == count || (n > 0 && (int)bin[n / 4][n % 4] == node)) {
					continue;
				}
				if (n < count - 1) {
					++n;
					bin[n / 4][n % 4] = (float)node;
				} else {
					n = count;
				}
				bin->x = (float)n;
			}
		}
	};

	// Keep automatic shadow selection based on whole-model coverage. Subdividing
	// a model must not trigger a new round of GPU timing queries.
	bool covered[width * height]{};
	for (const Instance &instance : _instances) {
		math::Vec4i rect;
		if (_nodes[instance.node + 1].w <= 0.0f || !project(instance.mins, instance.maxs, rect)) {
			continue;
		}
		for (int y = rect.y; y <= rect.w; ++y) {
			for (int x = rect.x; x <= rect.z; ++x) {
				covered[y * width + x] = true;
			}
		}
		const Placement &placement = _placements[instance.placement];
		const Source &src = _sources[placement.source];
		if (src.blocks.empty() || (rect.x == rect.z && rect.y == rect.w)) {
			append(rect, instance.node);
			continue;
		}
		for (const voxel::Region &block : src.blocks) {
			math::Vec3f lo, hi;
			block.transformArvo(placement.model, lo, hi);
			if (project(lo, hi, rect)) {
				append(rect, instance.node);
			}
		}
	}
	for (bool visible : covered) {
		_coveredTiles += visible;
	}
	_tiles->upload((const uint8_t *)_bins.data());
	if (_tiles->handle() == video::InvalidId) {
		_tiles = nullptr;
		return false;
	}
	_tileProjection = projection;
	return true;
}

bool VoxelBVH::drawPages(const math::Mat4f &projection, const video::UniformBuffer &palette,
						 const video::UniformBuffer &lighting, bool binary, Shadow &shadow) {
	if (!video::hasFeature(video::Feature::FragmentStorage)) {
		return false;
	}
	int x, y, width, height;
	video::getViewport(x, y, width, height);
	const math::Vec2i dim = shadow.dimension();
	if (x != 0 || y != 0 || width <= 0 || height <= 0 || dim.x != dim.y || dim.x <= 0) {
		return false;
	}
	constexpr int pageSize = shader::BvhpagesShaderConstants::getPageSize();
	const int columns = (dim.x + pageSize - 1) / pageSize;
	const size_t pageCount = (size_t)columns * columns * shader::VoxelShaderConstants::getMaxDepthBuffers();
	const size_t requests = pageCount * 2 * sizeof(uint32_t);
	const size_t hits = (size_t)width * height * 2 * sizeof(math::Vec4i);
	const int limit = video::limiti(video::Limit::MaxShaderStorageBufferSize);
	if (limit <= 0 || core_max(requests, hits) > (size_t)limit) {
		return false;
	}
	if ((!_pages.isInitialized() && !_pages.setup()) || (!_pageShadow.isInitialized() && !_pageShadow.setup())) {
		return false;
	}
	if ((_requests.size() < requests && !_requests.create(nullptr, requests)) ||
		(_hits.size() < hits && !_hits.create(nullptr, hits))) {
		return false;
	}

	// Keep the previous request list available while the next view marks its pages.
	const int stamp = (int)((_pageStamp + 1u) & 0x7fffffffu);
	video::ScopedState cull(video::State::CullFace, false);
	video::ScopedBuffer buffer(_quad);
	core_assert_always(buffer.success());
	core_assert_always(_requests.bind(_pages.getBindingPageRequests()));
	core_assert_always(_hits.bind(_pages.getBindingPrimaryHits()));
	const auto drawView = [&](int pass) {
		video::ScopedShader scoped(_pages);
		bind(projection, binary, {width, columns, stamp, pass});
		core_assert_always(video::bindTexture(_pages.getBoundTilesTexUnit(), _tiles));
		core_assert_always(video::bindTexture(_pages.getBoundPalettesTexUnit(), _palettes));
		core_assert_always(_pages.setTree(_data.getTreeUniformBuffer()));
		core_assert_always(_pages.setVert(palette));
		core_assert_always(_pages.setFrag(lighting));
		video::drawArrays(video::Primitive::Triangles, 6);
	};
	// Camera intersections are independent of lighting. A moving sun still
	// needs fresh page requests, but can use the existing hit distances.
	const math::Vec2i viewport(width, height);
	const bool reuseHits = _paged && _hitSize == viewport && _tileProjection == projection;
	const bool sameScene = _paged && _depthRevision == shadow.depthRevision();
	const bool reuseDepth = reuseHits && sameScene && _pageLayers == shadow.activeCascades() &&
							core_memcmp(_pageCascades.data(), shadow.cascades().data(), sizeof(_pageCascades)) == 0 &&
							core_memcmp(_pageDistances.data(), shadow.distances().data(), sizeof(_pageDistances)) == 0;
	if (!reuseDepth) {
		video::waitShader(video::MemoryBarrierType::FragmentStorage);
		drawView(reuseHits ? -3 : -1);
		video::waitShader(video::MemoryBarrierType::FragmentStorage);
		_pageStamp = stamp;
		const video::CompareFunc previous = video::getDepthFunc();
		video::depthFunc(video::CompareFunc::Always);
		shadow.render([&](int layer, const math::Mat4f &lightProjection) {
			video::ScopedShader scoped(_pageShadow);
			video::ScopedState doubleSided(video::State::CullFace, false);
			// A negative stamp permits reusing a page rendered by the preceding view.
			const bool keep = sameScene && stamp > 0 && layer < _pageLayers && _pageCascades[layer] == lightProjection;
			bind(lightProjection, false, {dim.x, columns, keep ? -stamp : stamp, layer});
			core_assert_always(_pageShadow.setTree(_data.getTreeUniformBuffer()));
			video::drawArrays(video::Primitive::Triangles, 6);
			return true;
		}, !sameScene);
		video::depthFunc(previous);
		_hitSize = viewport;
		_pageLayers = shadow.activeCascades();
		_pageCascades = shadow.cascades();
		_pageDistances = shadow.distances();
		_depthRevision = shadow.depthRevision();
	}
	core_assert_always(shadow.bind(_pages.getBoundShadowmaptexTexUnit()));
	drawView(-2);
	return true;
}

void BVHShadowTimings::record(uint64_t ns) {
	core_assert(!complete());
	_times[_count++] = ns;
	if (_count == 3 || complete()) {
		core::sort(_times + _count - 3, _times + _count, [](uint64_t a, uint64_t b) { return a < b; });
	}
}

bool BVHShadowTimings::usePages() const {
	// Use medians to reject shader compilation and require a 10% gain for the extra storage.
	if (complete()) {
		return _times[4] > 0 && _times[4] * 10 <= _times[1] * 9;
	}
	return _count >= 3;
}

bool VoxelBVH::autoPages(const Shadow &shadow, bool &measuring) {
	if (!video::hasFeature(video::Feature::FragmentStorage) || !_coveredTiles) {
		return false;
	}
	int x, y, width, height;
	video::getViewport(x, y, width, height);
	if (x || y || width <= 0 || height <= 0) {
		return false;
	}
	// Recheck after large changes in projected coverage, without chasing small camera moves.
	const uint64_t area = (uint64_t)_coveredTiles * width * height;
	if (_shadowSize != shadow.dimension().x || area > 4 * _sampleArea || 4 * area < _sampleArea) {
		video::deleteTimerQuery(_timer);
		_pending = false;
		_timings = {};
		_sampleArea = area;
		_shadowSize = shadow.dimension().x;
		_timer = video::createTimerQuery();
	}
	if (_timer == video::InvalidId) {
		return _timings.usePages();
	}
	if (_pending && video::timerQueryAvailable(_timer)) {
		_timings.record(video::timerQueryResult(_timer));
		_pending = false;
		if (_timings.complete()) {
			video::deleteTimerQuery(_timer);
			if (!_timings.usePages()) {
				_hits.shutdown();
				_requests.shutdown();
			}
		}
	}
	if (!_pending && !_timings.complete()) {
		measuring = video::beginTimerQuery(_timer);
	}
	return _timings.usePages();
}

void VoxelBVH::draw(const math::Mat4f &projection, const video::UniformBuffer &palette,
					const video::UniformBuffer &lighting, bool binary, Shadow *pages, bool automatic) {
	bool measuring = false;
	const bool tryPages = pages && (!automatic || autoPages(*pages, measuring));
	// Measure the cost of a new view even when the camera is stationary.
	if (measuring) {
		_paged = false;
	}
	_paged = tryPages && drawPages(projection, palette, lighting, binary, *pages);
	if (!_paged) {
		drawDirect(projection, palette, lighting, binary);
	}
	if (measuring) {
		video::endTimerQuery();
		_pending = true;
	}
	if (automatic && tryPages && !_paged) {
		// A failed allocation or unsupported viewport must not count as a page sample.
		video::deleteTimerQuery(_timer);
		_pending = false;
		_timings = {};
	}
}

void VoxelBVH::drawDirect(const math::Mat4f &projection, const video::UniformBuffer &palette,
						  const video::UniformBuffer &lighting, bool binary) {
	video::ScopedShader scoped(_shader);
	video::ScopedState cull(video::State::CullFace, false);
	video::ScopedBuffer buffer(_quad);
	core_assert_always(buffer.success());
	bind(projection, binary);
	core_assert_always(video::bindTexture(_shader.getBoundTilesTexUnit(), _tiles));
	core_assert_always(_shader.setTree(_data.getTreeUniformBuffer()));
	core_assert_always(_shader.setVert(palette));
	core_assert_always(_shader.setFrag(lighting));
	core_assert_always(video::bindTexture(_shader.getBoundPalettesTexUnit(), _palettes));
	video::drawArrays(video::Primitive::Triangles, 6);
}

void VoxelBVH::drawShadow(const math::Mat4f &projection) {
	video::ScopedShader scoped(_shadow);
	video::ScopedState cull(video::State::CullFace, false);
	video::ScopedBuffer buffer(_quad);
	core_assert_always(buffer.success());
	bind(projection, false);
	core_assert_always(_shadow.setTree(_data.getTreeUniformBuffer()));
	video::drawArrays(video::Primitive::Triangles, 6);
}

} // namespace voxelrender
