/**
 * @file
 */
#include "RaycastRenderer.h"
#include "BrickGrid.h"
#include "RaycastShaderConstants.h"
#include "math/Mat4Ops.h"
#include "video/Renderer.h"
#include "video/ScopedBlendMode.h"
#include "video/ScopedFrameBuffer.h"
#include "video/ScopedState.h"
#include "video/ScopedViewPort.h"
#include "video/Texture.h"
#include "voxel/RawVolume.h"
#include "voxelutil/VolumeRescaler.h"
#include "voxelutil/VolumeVisitor.h"

namespace voxelrender {

static constexpr int BrickSize = shader::RaycastShaderConstants::getBrickSize();
static constexpr int BrickWords = BrickSize * BrickSize * BrickSize;
static constexpr int MaxTextureWords = 128 * 1024 * 1024;

bool RaycastRenderer::init() {
	if (video::isVulkanRenderer() && !video::hasFeature(video::Feature::SampleRateShading)) {
		return false;
	}
	_maxAxis = video::limiti(video::Limit::Max3DTextureSize);
	const int position = _quad.createFullscreenQuad();
	const uint16_t indices[] = {0, 1, 2, 3, 4, 5};
	if (_quad.create(indices, sizeof(indices), video::BufferType::IndexBuffer) < 0) {
		return false;
	}
	alignas(16) shader::RaybounceData::TraceData trace{};
	alignas(16) shader::RaylightData::FragData light{};
	alignas(16) shader::RaycastData::RayData ray{};
	alignas(16) shader::RaycastData::BoundsData bounds{};
	alignas(16) shader::RaycastData::VertData colors{};
	static_assert(sizeof(colors) == sizeof(shader::VoxelData::VertData));
	static_assert(sizeof(ray) == sizeof(shader::RaycastshadowData::RayData));
	return _maxAxis >= BrickSize && position >= 0 && _shader.setup() && _solid.setup() && _shadow.setup() &&
		   _light.setup() && _bounce.setup() && _bounceData.create(trace) && _lightData.create(light) && _data.create(ray) &&
		   _data.create(bounds) && _data.create(colors) &&
		   _quad.addAttribute(_shader.getPosAttribute(position, &math::Vec2f::x));
}

void RaycastRenderer::shutdown() {
	_volumes.release();
	_quad.shutdown();
	_depth.shutdown();
	_world.shutdown();
	for (video::FrameBuffer &buffer : _history) {
		buffer.shutdown();
	}
	_bounceData.shutdown();
	_bounce.shutdown();
	_lightData.shutdown();
	_light.shutdown();
	_data.shutdown();
	_shader.shutdown();
	_solid.shutdown();
	_shadow.shutdown();
}

void RaycastRenderer::invalidate(int idx) {
	if (idx >= 0 && idx < (int)_volumes.size()) {
		_volumes[idx] = Volume{};
		_world.invalidate(idx);
	}
}

static video::TexturePtr upload3D(const char *name, const math::Vec3i &size, const uint32_t *data) {
	video::TextureConfig cfg;
	cfg.type(video::TextureType::Texture3D).format(video::TextureFormat::R32U).layers(size.z);
	cfg.filter(video::TextureFilter::Nearest).wrap(video::TextureWrap::ClampToEdge);
	video::TexturePtr tex = core::make_shared<video::Texture>(cfg, size.x, size.y, name);
	tex->upload((const uint8_t *)data, size.z);
	return tex;
}

static uint32_t packVoxel(const voxel::Voxel &v, RaycastRenderer::Counts &counts) {
	const bool transparent = voxel::isTransparent(v.getMaterial());
	if (transparent) {
		++counts.transparent;
	} else {
		++counts.opaque;
	}
	return v.getColor() | (v.getNormal() << 8u) | (v.getFlags() << 16u) | ((transparent ? 2u : 1u) << 24u);
}

static int cellIndex(const math::Vec3i &p, const math::Vec3i &size) {
	return (p.z * size.y + p.y) * size.x + p.x;
}

bool RaycastRenderer::upload(const voxel::RawVolume &volume, Level &level, int reserve) {
	const math::Vec3i lower = volume.region().getLowerCorner();
	const math::Vec3i gridSize = (volume.region().getDimensionsInVoxels() + (BrickSize - 1)) / BrickSize;
	const int64_t cells = (int64_t)gridSize.x * gridSize.y * gridSize.z;
	if (gridSize.x > _maxAxis || gridSize.y > _maxAxis || gridSize.z > _maxAxis || cells > MaxTextureWords) {
		return false;
	}
	level.gridSize = gridSize;
	level.entries.resize((size_t)cells);
	core::Buffer<uint32_t> &grid = level.entries;
	const auto entry = [&](const math::Vec3i &p) -> uint32_t & { return grid[cellIndex(p / BrickSize, gridSize)]; };
	int count = 0;
	// Entries 0..3 are empty-space skip levels in the shared path tracer traversal.
	voxelutil::visitVolume(
		volume,
		[&](int x, int y, int z, const voxel::Voxel &v) {
			const math::Vec3i cell = math::Vec3i(x, y, z) - lower;
			uint32_t &id = entry(cell);
			if (!id) {
				id = BrickIdBias + (uint32_t)count++;
			}
			if (voxel::isTransparent(v.getMaterial())) {
				level.includeGlass(cell);
				++level.transparent;
			} else {
				++level.opaque;
			}
		},
		voxelutil::VisitSolid());
	if (count == 0) {
		level.ready = true;
		return true;
	}
	buildEmptySpaceHierarchy(grid.data(), gridSize);
	const int limit = _maxAxis / BrickSize;
	math::Vec3i layout = brickAtlasDimensions(core_max(count, core_min(reserve, (int)cells)), limit);
	if (layout.z > limit || (int64_t)layout.x * layout.y * layout.z > MaxTextureWords / BrickWords) {
		layout = brickAtlasDimensions(count, limit);
	}
	level.columns = layout.x;
	level.rows = layout.y;
	const int plane = level.columns * level.rows;
	const math::Vec3i size = layout * BrickSize;
	const int64_t words = (int64_t)size.x * size.y * size.z;
	if (layout.z > limit || words > MaxTextureWords) {
		return false;
	}
	level.capacity = plane * layout.z;
	level.counts.resize(count);
	core::Buffer<uint32_t> atlas((size_t)words, 0);
	voxelutil::visitVolume(
		volume,
		[&](int x, int y, int z, const voxel::Voxel &v) {
			const math::Vec3i p = math::Vec3i(x, y, z) - lower;
			const int brick = (int)(entry(p) - BrickIdBias);
			const int ax = (brick % level.columns) * BrickSize + p.x % BrickSize;
			const int ay = (brick / level.columns % level.rows) * BrickSize + p.y % BrickSize;
			const int az = (brick / plane) * BrickSize + p.z % BrickSize;
			atlas[(az * size.y + ay) * size.x + ax] = packVoxel(v, level.counts[brick]);
		},
		voxelutil::VisitSolid());
	level.grid = upload3D("voxel-grid", gridSize, grid.data());
	level.bricks = upload3D("voxel-bricks", size, atlas.data());
	level.ready = level.grid->handle() != video::InvalidId && level.bricks->handle() != video::InvalidId;
	return level.ready;
}

void RaycastRenderer::markDirty(int idx, voxel::Region region) {
	if (idx < 0 || idx >= (int)_volumes.size()) {
		return;
	}
	_world.edit(idx, region);
	Volume &model = _volumes[idx];
	if (!model.region.isValid() || !region.cropTo(model.region)) {
		return;
	}
	const math::Vec3i lower = model.region.getLowerCorner();
	for (int lod = 0; lod < RenderState::MaxLodLevels; ++lod) {
		Level &level = model.levels[lod];
		if (!level.ready) {
			continue;
		}
		const int width = BrickSize << lod;
		const math::Vec3i start = (region.getLowerCorner() - lower) / width;
		const math::Vec3i end = (region.getUpperCorner() - lower) / width;
		// Full replacement is cheaper than enumerating millions of potentially empty cells.
		const math::Vec3i span = end - start + 1;
		if ((int64_t)span.x * span.y * span.z > 65536) {
			level = Level{};
			continue;
		}
		if (!level.pending.bits()) {
			level.pending = core::DynamicBitSet(level.entries.size());
		}
		for (int z = start.z; z <= end.z; ++z) {
			for (int y = start.y; y <= end.y; ++y) {
				for (int x = start.x; x <= end.x; ++x) {
					const math::Vec3i p(x, y, z);
					const int index = cellIndex(p, level.gridSize);
					if (!level.pending[index]) {
						if (level.dirty.size() == level.dirty.capacity()) {
							level.dirty.reserve(2 * level.dirty.size() + 1);
						}
						level.pending.set(index, true);
						level.dirty.push_back(p);
					}
				}
			}
		}
	}
}

// A skip never crosses an aligned block of 8 grid cells. Clear old skips before rebuilding.
static bool updateGrid(RaycastRenderer::Level &level, const core::Buffer<math::Vec3i> &blocks) {
	if (blocks.empty()) {
		return true;
	}
	core::Buffer<video::TextureRegion3D> regions;
	core::Buffer<uint32_t> words;
	regions.reserve(blocks.size());
	words.reserve(blocks.size() * 512);
	for (const math::Vec3i &p : blocks) {
		const math::Vec3i size = math::min(level.gridSize - p, math::Vec3i(8));
		regions.push_back({p, size});
		const size_t offset = words.size();
		words.resize(offset + size.x * size.y * size.z);
		uint32_t *block = words.data() + offset;
		for (int z = 0; z < size.z; ++z) {
			for (int y = 0; y < size.y; ++y) {
				const math::Vec3i row(0, y, z);
				const uint32_t *ids = level.entries.data() + cellIndex(p + row, level.gridSize);
				uint32_t *dst = block + cellIndex(row, size);
				for (int x = 0; x < size.x; ++x) {
					dst[x] = ids[x] >= BrickIdBias ? ids[x] : 0;
				}
			}
		}
		buildEmptySpaceHierarchy(block, size);
	}
	return level.grid->uploadRegions(regions.data(), (uint32_t)regions.size(), words.data(), words.size());
}

bool RaycastRenderer::update(const voxel::RawVolume &volume, Level &level, int lod) {
	if (level.dirty.empty()) {
		return true;
	}
	if (!level.capacity) {
		return false;
	}
	const int step = 1 << lod;
	const math::Vec3i dims = (volume.region().getDimensionsInVoxels() + (step - 1)) / step;
	const math::Vec3i blockDims = (level.gridSize + 7) / 8;
	core::DynamicBitSet changed;
	core::Buffer<math::Vec3i> blocks;
	core::Buffer<video::TextureRegion3D> regions;
	core::Buffer<uint32_t> words;
	regions.reserve(level.dirty.size());
	words.reserve(core_min(level.dirty.size(), (size_t)level.capacity) * BrickWords);
	for (const math::Vec3i &p : level.dirty) {
		const int index = cellIndex(p, level.gridSize);
		level.pending.set(index, false);
		uint32_t &id = level.entries[index];
		const math::Vec3i origin = p * BrickSize;
		const math::Vec3i size = math::min(dims - origin, math::Vec3i(BrickSize));
		Counts counts;
		uint32_t data[BrickWords] = {};
		const auto pack = [&](const voxel::RawVolume &src, const math::Vec3i &start) {
			for (int z = 0; z < size.z; ++z) {
				for (int y = 0; y < size.y; ++y) {
					for (int x = 0; x < size.x; ++x) {
						const math::Vec3i local(x, y, z);
						const voxel::Voxel &v = src.voxel(start + local);
						if (!voxel::isAir(v.getMaterial())) {
							data[cellIndex(local, math::Vec3i(BrickSize))] = packVoxel(v, counts);
							if (voxel::isTransparent(v.getMaterial())) {
								level.includeGlass(origin + local);
							}
						}
					}
				}
			}
		};
		if (lod == 0) {
			pack(volume, volume.region().getLowerCorner() + origin);
		} else {
			voxel::RawVolume brick(voxel::Region::fromSize(size));
			if (!brick.valid()) {
				return false;
			}
			voxelutil::downsampleOpaqueVolume(volume, brick, lod, origin * step);
			pack(brick, math::Vec3i(0));
		}
		const bool occupied = counts.opaque || counts.transparent;
		const bool wasOccupied = id >= BrickIdBias;
		if (wasOccupied) {
			const Counts &old = level.counts[id - BrickIdBias];
			level.opaque -= old.opaque;
			level.transparent -= old.transparent;
		}
		if (occupied != wasOccupied) {
			const math::Vec3i block = p / 8;
			if (!changed.bits()) {
				changed = core::DynamicBitSet(blockDims.x * blockDims.y * blockDims.z);
			}
			const int b = cellIndex(block, blockDims);
			if (!changed[b]) {
				blocks.push_back(block * 8);
				changed.set(b, true);
			}
			if (!occupied) {
				level.freeSlots.push_back((int)(id - BrickIdBias));
				id = 0;
			} else if (!level.freeSlots.empty()) {
				id = BrickIdBias + level.freeSlots.back();
				level.freeSlots.pop();
			} else {
				if ((int)level.counts.size() == level.capacity) {
					return false;
				}
				id = BrickIdBias + (uint32_t)level.counts.size();
				level.counts.push_back({});
			}
		}
		if (!occupied) {
			continue;
		}
		const int slot = (int)(id - BrickIdBias);
		level.counts[slot] = counts;
		level.opaque += counts.opaque;
		level.transparent += counts.transparent;
		const math::Vec3i offset(slot % level.columns, slot / level.columns % level.rows,
								 slot / (level.columns * level.rows));
		regions.push_back({offset * BrickSize, math::Vec3i(BrickSize)});
		words.append(data, BrickWords);
	}
	level.dirty.clear();
	if (!regions.empty() &&
		!level.bricks->uploadRegions(regions.data(), (uint32_t)regions.size(), words.data(), words.size())) {
		return false;
	}
	return updateGrid(level, blocks);
}

const RaycastRenderer::Level &RaycastRenderer::base(int idx) const {
	return _volumes[idx].levels[0];
}

bool RaycastRenderer::prepare(const voxel::MeshState &state, const math::Vec2i &size) {
	if (!_reflections || _depth.dimension() != size) {
		_phase = 0;
	}
	_reflections = false;
	_worldReady = false;
	if (_depth.dimension() != size) {
		_depth.shutdown();
		video::FrameBufferConfig cfg;
		cfg.dimension(size).colorTexture(true).depthTexture(true).depthTextureFormat(video::TextureFormat::D32F);
		if (!_depth.init(cfg)) {
			return false;
		}
	}
	if ((int)_volumes.size() < state.maxSize()) {
		_volumes.resize(state.maxSize());
	}
	for (int idx : state.activeIndices()) {
		if (state.hidden(idx) || state.opacity(idx) <= 0.0f) {
			continue;
		}
		const int source = state.resolveIdx(idx);
		Volume &model = _volumes[source];
		const voxel::RawVolume *v = state.volume(source);
		if (!v) {
			continue;
		}
		if (model.region != v->region()) {
			model = Volume{};
			model.region = v->region();
		}
		Level &level = model.levels[0];
		if (!level.ready || !update(*v, level, 0)) {
			const int reserve = level.capacity + level.capacity / 4 + 1;
			level = Level{};
			if (!upload(*v, level, reserve)) {
				return false;
			}
		}
	}
	return true;
}

int RaycastRenderer::resolveLod(const voxel::MeshState &state, int idx, int desired) {
	const voxel::RawVolume &volume = *state.volume(idx);
	const math::Vec3i size = volume.region().getDimensionsInVoxels();
	for (int lod = desired; lod > 0; --lod) {
		const int step = 1 << lod;
		if (core_max(size.x, core_max(size.y, size.z)) < 4 * step) {
			continue;
		}
		Level &level = _volumes[idx].levels[lod];
		if (!level.ready || !update(volume, level, lod)) {
			const int reserve = level.capacity + level.capacity / 4 + 1;
			level = Level{};
			voxel::RawVolume downsampled(voxel::Region::fromSize((size + (step - 1)) / step));
			if (!downsampled.valid()) {
				continue;
			}
			voxelutil::downsampleOpaqueVolume(volume, downsampled, lod);
			if (!upload(downsampled, level, reserve)) {
				level = Level{};
				continue;
			}
		}
		if (level.opaque) {
			return lod;
		}
	}
	return 0;
}

void RaycastRenderer::copyDepth(video::Id source) {
	const math::Vec2i size = _depth.dimension();
	video::blitFramebuffer(source, _depth.handle(), video::ClearFlag::Depth, size.x, size.y);
	video::bindFramebuffer(source);
}

bool RaycastRenderer::prepareWorld(const voxel::MeshState &state, const math::Vec3f &center) {
	if (!_worldReady) {
		_worldReady = _world.update(state, center);
	}
	return _worldReady;
}

void RaycastRenderer::applyIndirectLight(const voxel::MeshState &state, const video::Camera &camera,
										 const video::UniformBuffer &lighting, const video::FrameBuffer &shadowMap) {
	const math::Vec2i size = _depth.dimension();
	if (!prepareWorld(state, camera.target())) {
		return;
	}
	const math::Vec2i half = (size + 1) / 2;
	for (video::FrameBuffer &buffer : _history) {
		if (buffer.dimension() != half) {
			buffer.shutdown();
			video::FrameBufferConfig cfg;
			cfg.dimension(half).colorTexture(true).colorTextureFormat(video::TextureFormat::RGBA16F);
			if (!buffer.init(cfg)) {
				return;
			}
			_phase = 0;
		}
	}
	const math::Mat4f &projection = camera.viewProjectionMatrix();
	const math::Vec4f view(camera.forward(), -math::dot(camera.forward(), camera.eye()));
	_reflections = true;
	const video::Id scene = video::currentFramebuffer();
	video::blitFramebuffer(scene, _depth.handle(), video::FrameBufferAttachment::Color0, size.x, size.y);
	video::bindFramebuffer(scene);
	video::ScopedState depth(video::State::DepthTest, false);
	video::ScopedState write(video::State::DepthMask, false);
	video::ScopedState cull(video::State::CullFace, false);
	alignas(16) shader::RaybounceData::TraceData trace{};
	trace.unproject = math::inverse(projection);
	trace.previous = _previous;
	trace.previousview = _previousView;
	trace.worldlower = _world.lower();
	trace.phase = _phase;
	trace.changedmin = _world.changedMin();
	trace.changedmax = _world.changedMax();
	{
		video::ScopedFrameBuffer target(_history[_write]);
		video::ScopedViewPort viewport(0, 0, half.x, half.y);
		video::ScopedState disableBlend(video::State::Blend, false);
		const video::ScopedShader shader(_bounce);
		core_assert_always(_bounceData.update(trace));
		core_assert_always(_bounce.setTrace(_bounceData.getTraceUniformBuffer()));
		core_assert_always(_bounce.setFrag(lighting));
		core_assert_always(video::bindTexture(_bounce.getBoundSceneTexUnit(), _depth));
		core_assert_always(
			video::bindTexture(_bounce.getBoundDepthTexUnit(), _depth, video::FrameBufferAttachment::Depth));
		core_assert_always(
			video::bindTexture(_bounce.getBoundShadowmaptexTexUnit(), shadowMap, video::FrameBufferAttachment::Depth));
		core_assert_always(video::bindTexture(_bounce.getBoundWorldTexUnit(), _world.texture()));
		core_assert_always(
			video::bindTexture(_bounce.getBoundHistoryTexUnit(), _phase ? _history[1 - _write] : _depth));
		core_assert_always(_quad.bind());
		video::drawArrays(video::Primitive::Triangles, 6);
		_quad.unbind();
	}
	video::ScopedBlendMode blend(video::BlendMode::One, video::BlendMode::OneMinusSourceAlpha,
								 video::BlendEquation::Add);
	alignas(16) shader::RaylightData::FragData light{};
	light.unproject = trace.unproject;
	light.view = view;
	const video::ScopedShader shader(_light);
	core_assert_always(video::bindTexture(_light.getBoundBounceTexUnit(), _history[_write]));
	core_assert_always(_lightData.update(light));
	core_assert_always(_light.setFrag(_lightData.getFragUniformBuffer()));
	core_assert_always(video::bindTexture(_light.getBoundSceneTexUnit(), _depth, video::FrameBufferAttachment::Color0));
	core_assert_always(video::bindTexture(_light.getBoundDepthTexUnit(), _depth, video::FrameBufferAttachment::Depth));
	core_assert_always(_quad.bind());
	video::drawArrays(video::Primitive::Triangles, 6);
	_quad.unbind();
	_previous = projection;
	_previousView = view;
	_write = 1 - _write;
	_phase = _phase % 1024 + 1;
}

void RaycastRenderer::begin(Pass pass, const video::UniformBuffer &lighting) {
	if (pass == Pass::Shadow) {
		_shadow.activate();
		core_assert_always(_shadow.setRay(_data.getRayUniformBuffer()));
		core_assert_always(_shadow.setBounds(_data.getBoundsUniformBuffer()));
	} else if (pass == Pass::Solid) {
		_solid.activate();
		core_assert_always(_solid.setRay(_data.getRayUniformBuffer()));
		core_assert_always(_solid.setBounds(_data.getBoundsUniformBuffer()));
		core_assert_always(_solid.setVert(_data.getVertUniformBuffer()));
		core_assert_always(_solid.setFrag(lighting));
	} else {
		_shader.activate();
		core_assert_always(_shader.setRay(_data.getRayUniformBuffer()));
		core_assert_always(_shader.setBounds(_data.getBoundsUniformBuffer()));
		core_assert_always(_shader.setVert(_data.getVertUniformBuffer()));
		core_assert_always(_shader.setFrag(lighting));
		core_assert_always(
			video::bindTexture(_shader.getBoundOpaquecolorTexUnit(), _depth, video::FrameBufferAttachment::Color0));
		core_assert_always(
			video::bindTexture(_shader.getBoundOpaquedepthTexUnit(), _depth, video::FrameBufferAttachment::Depth));
	}
	core_assert_always(_quad.bind());
}

void RaycastRenderer::end(Pass pass) {
	_quad.unbind();
	if (pass == Pass::Shadow) {
		_shadow.deactivate();
	} else if (pass == Pass::Solid) {
		_solid.deactivate();
	} else {
		_shader.deactivate();
	}
}

void RaycastRenderer::draw(Pass pass, const voxel::MeshState &state, const int *indices, int count, int lod,
						   const math::Mat4f &projection, const math::Mat4f &inverseProjection,
						   const shader::VoxelData::VertData &colors, bool paletteChanged) {
	const int source = state.resolveIdx(indices[0]);
	const Level &level = _volumes[source].levels[lod];
	const voxel::Region &region = state.volume(source)->region();
	const int step = 1 << lod;
	alignas(16) shader::RaycastData::RayData ray{};
	ray.lower = region.getLowerCornerf();
	ray.step = (float)step;
	ray.volumesize = (region.getDimensionsInVoxels() + (step - 1)) / step;
	ray.bricksperrow = level.columns;
	ray.brickspercol = level.rows;
	ray.pass = (int)pass;
	ray.worldlower = _world.lower();
	ray.glassmin = level.glassMin;
	ray.glassmax = level.glassMax;
	ray.binary = state.meshMode() == voxel::SurfaceExtractionType::Binary;
	alignas(16) shader::RaycastData::BoundsData bounds{};
	static_assert(lengthof(ray.project) == lengthof(bounds.projector));
	int instances = 0;
	for (int i = 0; i < count; ++i) {
		const int idx = indices[i];
		const math::Mat4f &model = state.model(idx);
		const float det = math::det3x3(model);
		if (!math::isfinite(det) || det == 0.0f) {
			continue;
		}
		const math::Mat4f local = math::translate(model, ray.lower);
		const math::Mat4f projected = projection * local;
		ray.project[instances] = math::scale(projected, math::Vec3f(ray.step));
		ray.unproject[instances] = math::inverse(math::scale(local, math::Vec3f(ray.step))) * inverseProjection;
		ray.models[instances] = model;
		ray.options[instances] = math::Vec4f(state.opacity(idx), state.grayed(idx), state.locked(idx), _reflections);
		bounds.projector[instances] = math::scale(projected, math::Vec3f(ray.volumesize) * ray.step);
		++instances;
	}
	if (instances == 0) {
		return;
	}
	core_assert_always(_data.update(bounds));
	core_assert_always(_data.update(ray));
	if (pass != Pass::Shadow && paletteChanged) {
		core_assert_always(_data._vert.update(&colors, sizeof(colors)));
	}
	if (pass == Pass::Oit || pass == Pass::Sorted) {
		core_assert_always(
			video::bindTexture(_shader.getBoundWorldTexUnit(), _worldReady ? _world.texture() : level.bricks));
	}
	core_assert_always(video::bindTexture(_shader.getBoundBricksTexUnit(), level.bricks));
	core_assert_always(video::bindTexture(_shader.getBoundIndirectionTexUnit(), level.grid));
	if (instances == 1) {
		video::drawArrays(video::Primitive::Triangles, 6);
	} else {
		video::drawElementsInstanced(video::Primitive::Triangles, 6, video::DataType::UnsignedShort, instances);
	}
}

} // namespace voxelrender
