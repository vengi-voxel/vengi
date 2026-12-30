/**
 * @file
 */
#pragma once

#include "BvhShader.h"
#include "BvhoitShader.h"
#include "BvhpagesShader.h"
#include "BvhpageshadowShader.h"
#include "BvhshadowShader.h"
#include "Shadow.h"
#include "core/collection/Buffer.h"
#include "core/collection/DynamicArray.h"
#include "video/Buffer.h"
#include "video/ShaderStorageBuffer.h"
#include "video/Texture.h"
#include "voxel/MeshState.h"

namespace voxelrender {

// Compare the complete opaque pass, including the cost of collecting and resolving pages.
class BVHShadowTimings {
	uint64_t _times[6]{};
	int _count = 0;

public:
	bool complete() const { return _count == 6; }
	bool usePages() const;
	void record(uint64_t ns);
};

/** Threaded BVH over transformed instances. Leaves share model-local voxel bricks. */
class VoxelBVH {
	struct Source {
		const voxel::RawVolume *volume = nullptr;
		math::Vec3i size{0};
		voxel::Region bounds = voxel::Region::InvalidRegion;
		core::Buffer<voxel::Region, 1> blocks;
		int paletteRow = -1;
		uint32_t start = 0;
		uint32_t capacity = 0;
		uint64_t paletteHash = 0;
		uint32_t normalsHash = 0;
		bool queued = false;
		bool buildGrid = false;
		bool empty = true;
	};
	struct Instance {
		math::Vec3f mins;
		math::Vec3f maxs;
		int placement;
		int node;
	};
	struct Placement {
		math::Mat4f model;
		int idx;
		int source;
		float opacity;
		bool grayed;
		bool locked;
		bool operator==(const Placement &other) const {
			return idx == other.idx && source == other.source && opacity == other.opacity && grayed == other.grayed &&
				   locked == other.locked && model == other.model;
		}
	};
	core::Buffer<Placement> _placements;
	core::DynamicArray<Source> _sources;
	core::Buffer<int> _pendingGrids;
	core::Buffer<Instance> _instances;
	core::Buffer<math::Vec4f> _nodes;
	core::Buffer<math::Vec4f> _colors;
	core::Buffer<uint32_t> _words;
	video::TexturePtr _tree;
	video::TexturePtr _tiles;
	core::Buffer<math::Vec4f> _bins;
	math::Mat4f _tileProjection{0.0f};
	video::TexturePtr _palettes;
	video::TexturePtr _atlas;
	shader::BvhShader &_shader = shader::BvhShader::getInstance();
	shader::BvhshadowShader &_shadow = shader::BvhshadowShader::getInstance();
	shader::BvhData _data;
	shader::BvhoitShader &_oit = shader::BvhoitShader::getInstance();
	video::Buffer _quad;
	shader::BvhpagesShader &_pages = shader::BvhpagesShader::getInstance();
	shader::BvhpageshadowShader &_pageShadow = shader::BvhpageshadowShader::getInstance();
	video::ShaderStorageBuffer _requests{video::BufferMode::GpuStorage};
	video::ShaderStorageBuffer _hits{video::BufferMode::GpuStorage};
	uint32_t _pageStamp = 0;
	bool _paged = false;
	math::Vec2i _hitSize{0};
	Shadow::Cascades _pageCascades{};
	Shadow::Distances _pageDistances{};
	uint64_t _depthRevision = 0;
	int _pageLayers = 0;
	BVHShadowTimings _timings;
	video::Id _timer = video::InvalidId;
	bool _pending = false;
	int _coveredTiles = 0;
	uint64_t _sampleArea = 0;
	int _shadowSize = 0;
	math::Vec3f _eye{0.0f};
	int _nodeCount = 0;
	int _limit = 0;
	bool _ready = false;
	bool _atlasFull = false;
	bool _treeDirty = true;
	bool _colorsDirty = false;
	bool _repack = false;
	bool init();
	bool pack(Source &src, const voxel::RawVolume &volume);
	bool upload();
	bool prepareTiles(const math::Mat4f &projection);
	void build(int first, int end, const math::Vec3f &eye, float parentArea);
	void bind(const math::Mat4f &projection, bool binary, const math::Vec4i &pages = math::Vec4i(0));
	bool autoPages(const Shadow &shadow, bool &measuring);
	void drawDirect(const math::Mat4f &projection, const video::UniformBuffer &palette,
					const video::UniformBuffer &lighting, bool binary);
	bool drawPages(const math::Mat4f &projection, const video::UniformBuffer &palette,
				   const video::UniformBuffer &lighting, bool binary, Shadow &shadow);

public:
	bool ready() const { return _ready; }
	void invalidate(int source);
	void shutdown();
	bool prepare(const voxel::MeshState &state, const math::Vec3f &eye, const math::Mat4f &projection);
	void draw(const math::Mat4f &projection, const video::UniformBuffer &palette, const video::UniformBuffer &lighting,
			  bool binary, Shadow *pages, bool automatic);
	bool usingPages() const { return _paged; }
	shader::BvhoitShader &oit() { return _oit; }
	void bindShadowTextures() const;
	const video::UniformBuffer &tree() const { return _data.getTreeUniformBuffer(); }
	void drawShadow(const math::Mat4f &projection);
};

} // namespace voxelrender
