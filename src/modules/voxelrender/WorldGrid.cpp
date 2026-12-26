/**
 * @file
 */
#include "WorldGrid.h"
#include "core/StandardLib.h"
#include "math/Mat4Ops.h"
#include "voxel/RawVolume.h"

namespace voxelrender {

static constexpr math::Vec3i Size(128, 64, 128);
static constexpr int Tile = 8;
static constexpr int Words = Tile * Tile * Tile;
static constexpr math::Vec3i Tiles = Size / Tile;
static constexpr int Count = Tiles.x * Tiles.y * Tiles.z;

void WorldGrid::shutdown() {
	_instances.release();
	_cache.release();
	_dirty.release();
	_texture = nullptr;
}

static int tileIndex(const math::Vec3i &p) {
	const math::Vec3i t = (p & (Size - 1)) / Tile;
	return (t.z * Tiles.y + t.y) * Tiles.x + t.x;
}

void WorldGrid::mark(const math::Vec3i &start, const math::Vec3i &end) {
	const math::Vec3i lo = math::max(start, _lower) & ~(Tile - 1);
	const math::Vec3i hi = math::min(end, _lower + Size);
	for (int z = lo.z; z < hi.z; z += Tile) {
		for (int y = lo.y; y < hi.y; y += Tile) {
			for (int x = lo.x; x < hi.x; x += Tile) {
				_dirty[tileIndex({x, y, z})] = 1;
			}
		}
	}
}

void WorldGrid::invalidate(int source) {
	for (Instance &instance : _instances) {
		if (instance.source == source && source >= 0) {
			mark(instance.mins, instance.end);
			instance.source = -1;
		}
	}
}

void WorldGrid::edit(int source, const voxel::Region &region) {
	if (source < 0 || !_texture || !region.isValid()) {
		return;
	}
	for (const Instance &instance : _instances) {
		if (instance.source != source) {
			continue;
		}
		math::Vec3f lo, hi;
		voxel::Region(region.getLowerCorner(), region.getUpperCorner() + 1).transformArvo(instance.model, lo, hi);
		mark(math::Vec3i(math::floor(lo)), math::Vec3i(math::ceil(hi)));
	}
}

bool WorldGrid::update(const voxel::MeshState &state, const math::Vec3f &center) {
	const math::Vec3i origin = (math::Vec3i(math::floor(center)) & ~(Tile - 1)) - Size / 2;
	if (!_texture) {
		_lower = origin;
		_dirty.resize(Count);
		_cache.resize(Count * Words);
		video::TextureConfig cfg;
		cfg.type(video::TextureType::Texture3D).format(video::TextureFormat::R32U).layers(Size.z);
		cfg.filter(video::TextureFilter::Nearest).wrap(video::TextureWrap::ClampToEdge);
		_texture = core::make_shared<video::Texture>(cfg, Size.x, Size.y, "world-lighting");
		_texture->upload((const uint8_t *)_cache.data(), Size.z);
	} else if (origin != _lower) {
		const math::Vec3i old = _lower;
		_lower = origin;
		for (int axis = 0; axis < 3; ++axis) {
			math::Vec3i lo = origin;
			math::Vec3i hi = origin + Size;
			if (origin[axis] < old[axis]) {
				hi[axis] = old[axis];
			} else {
				lo[axis] = old[axis] + Size[axis];
			}
			mark(lo, hi);
		}
	}
	if ((int)_instances.size() < state.maxSize()) {
		_instances.resize(state.maxSize());
	}
	for (int idx : state.activeIndices()) {
		if (state.hidden(idx) || state.opacity(idx) < 1.0f) {
			continue;
		}
		const int source = state.resolveIdx(idx);
		if (!state.volume(source)) {
			continue;
		}
		const math::Mat4f &model = state.model(idx);
		const uint64_t hash = state.palette(source).hash();
		Instance &entry = _instances[idx];
		if (entry.source != source || entry.model != model || entry.palette != hash) {
			const float det = math::det3x3(model);
			if (!math::isfinite(det) || det == 0.0f) {
				continue;
			}
			if (entry.source != -1) {
				mark(entry.mins, entry.end);
			}
			entry.source = source;
			entry.model = model;
			entry.inverse = math::inverse(model);
			entry.palette = hash;
			entry.mins = math::Vec3i(math::floor(state.mins(idx)));
			entry.end = math::Vec3i(math::ceil(state.maxs(idx)));
			mark(entry.mins, entry.end);
		}
		entry.seen = true;
	}
	for (Instance &entry : _instances) {
		if (entry.source >= 0 && !entry.seen) {
			mark(entry.mins, entry.end);
			entry.source = -1;
		}
		entry.seen = false;
	}
	if (!flush(state)) {
		shutdown();
		return false;
	}
	return true;
}

bool WorldGrid::flush(const voxel::MeshState &state) {
	_changedMin = _lower + Size;
	_changedMax = _lower;
	int count = 0;
	for (uint8_t dirty : _dirty) {
		count += dirty;
	}
	if (!count) {
		return true;
	}
	core::Buffer<int> active;
	for (int idx : state.activeIndices()) {
		if (_instances[idx].source >= 0) {
			active.push_back(idx);
		}
	}
	core::Buffer<video::TextureRegion3D> boxes;
	core::Buffer<uint32_t> data;
	boxes.reserve(count);
	data.reserve(count * Words);
	for (int i = 0; i < Count; ++i) {
		if (!_dirty[i]) {
			continue;
		}
		_dirty[i] = 0;
		const math::Vec3i offset = math::Vec3i(i % Tiles.x, i / Tiles.x % Tiles.y, i / (Tiles.x * Tiles.y)) * Tile;
		const math::Vec3i base = _lower + ((offset - _lower) & (Size - 1));
		uint32_t tile[Words] = {};
		// Recompose all contributors so moving one model reveals any overlapping models.
		for (int idx : active) {
			const Instance &instance = _instances[idx];
			const math::Vec3i lo = math::max(base, instance.mins);
			const math::Vec3i hi = math::min(base + Tile, instance.end);
			if (lo.x >= hi.x || lo.y >= hi.y || lo.z >= hi.z) {
				continue;
			}
			const voxel::RawVolume &volume = *state.volume(instance.source);
			const palette::Palette &palette = state.palette(instance.source);
			for (int z = lo.z; z < hi.z; ++z) {
				for (int y = lo.y; y < hi.y; ++y) {
					const int row = ((z - base.z) * Tile + y - base.y) * Tile;
					for (int x = lo.x; x < hi.x; ++x) {
						const math::Vec3f p(instance.inverse * math::Vec4f(x + 0.5f, y + 0.5f, z + 0.5f, 1.0f));
						const math::Vec3i local(math::floor(p));
						if (!volume.region().containsPoint(local)) {
							continue;
						}
						const voxel::Voxel &v = volume.voxel(local);
						if (voxel::isAir(v.getMaterial()) || voxel::isTransparent(v.getMaterial())) {
							continue;
						}
						const color::RGBA c = palette.color(v.getColor());
						const float emit = palette.hasEmit(v.getColor()) ? palette.material(v.getColor()).emit : 0.0f;
						const uint32_t strength = 1u + (uint32_t)math::clamp(emit * 32.0f, 0.0f, 254.0f);
						tile[row + x - base.x] = c.r | (c.g << 8u) | (c.b << 16u) | (strength << 24u);
					}
				}
			}
		}
		uint32_t *cached = _cache.data() + i * Words;
		if (core_memcmp(cached, tile, sizeof(tile)) != 0) {
			_changedMin = math::min(_changedMin, base);
			_changedMax = math::max(_changedMax, base + Tile);
			core_memcpy(cached, tile, sizeof(tile));
			boxes.push_back({offset, math::Vec3i(Tile)});
			data.append(tile, Words);
		}
	}
	return boxes.empty() || _texture->uploadRegions(boxes.data(), (uint32_t)boxes.size(), data.data(), data.size());
}

} // namespace voxelrender
