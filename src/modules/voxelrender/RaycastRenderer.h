/**
 * @file
 */
#pragma once

#include "RaybounceShader.h"
#include "RaycastShader.h"
#include "RaycastdirectShader.h"
#include "RaycastshadowShader.h"
#include "RaycastsolidShader.h"
#include "RaylightShader.h"
#include "RenderState.h"
#include "VoxelData.h"
#include "WorldGrid.h"
#include "core/collection/DynamicBitSet.h"
#include "video/Buffer.h"
#include "video/Camera.h"
#include "video/FrameBuffer.h"
#include "voxel/MeshState.h"
#include <limits.h>

namespace voxelrender {

/** Object-local voxel textures shared by instances, color and shadow passes. */
class RaycastRenderer {
public:
	enum class Pass { Solid, Oit, Sorted, Shadow };
	struct Counts {
		uint16_t opaque = 0;
		uint16_t transparent = 0;
	};
	struct Level {
		math::Vec3i gridSize{0};
		core::Buffer<uint32_t> entries;
		core::Buffer<Counts> counts;
		core::Buffer<int> freeSlots;
		core::Buffer<math::Vec3i> dirty;
		core::DynamicBitSet pending;
		int capacity = 0;
		video::TexturePtr bricks;
		video::TexturePtr grid;
		int columns = 0;
		int rows = 0;
		uint32_t opaque = 0;
		uint32_t transparent = 0;
		// Exclusive upper bound. Edits may leave conservative bounds until the next upload.
		math::Vec3i glassMin{INT_MAX};
		math::Vec3i glassMax{0};
		void includeGlass(const math::Vec3i &cell) {
			glassMin = math::min(glassMin, cell);
			glassMax = math::max(glassMax, cell + 1);
		}
		bool ready = false;
		bool empty() const {
			return opaque == 0 && transparent == 0;
		}
	};

private:
	struct Volume {
		voxel::Region region = voxel::Region::InvalidRegion;
		Level levels[RenderState::MaxLodLevels];
	};
	core::DynamicArray<Volume> _volumes;
	video::Buffer _quad;
	video::FrameBuffer _depth;
	WorldGrid _world;
	shader::RaybounceShader &_bounce = shader::RaybounceShader::getInstance();
	shader::RaybounceData _bounceData;
	video::FrameBuffer _history[2];
	math::Mat4f _previous{1.0f};
	math::Vec4f _previousView{0.0f};
	int _phase = 0;
	int _write = 0;
	shader::RaylightShader &_light = shader::RaylightShader::getInstance();
	shader::RaylightData _lightData;
	shader::RaycastData _data;
	shader::RaycastShader &_shader = shader::RaycastShader::getInstance();
	shader::RaycastdirectShader &_direct = shader::RaycastdirectShader::getInstance();
	shader::RaycastsolidShader &_solid = shader::RaycastsolidShader::getInstance();
	shader::RaycastshadowShader &_shadow = shader::RaycastshadowShader::getInstance();
	int _maxAxis = 0;
	bool _reflections = false;
	bool _worldReady = false;
	bool upload(const voxel::RawVolume &volume, Level &level, int reserve);
	bool update(const voxel::RawVolume &volume, Level &level, int lod);

public:
	bool init();
	void shutdown();
	void invalidate(int idx);
	void markDirty(int idx, voxel::Region region);
	bool prepare(const voxel::MeshState &state, const math::Vec2i &size);
	const Level &base(int idx) const;
	int resolveLod(const voxel::MeshState &state, int idx, int desired);
	void copyDepth(video::Id source);
	bool prepareWorld(const voxel::MeshState &state, const math::Vec3f &center);
	void applyIndirectLight(const voxel::MeshState &state, const video::Camera &camera,
							const video::UniformBuffer &lighting, const video::FrameBuffer &shadowMap);
	void begin(Pass pass, const video::UniformBuffer &lighting);
	void draw(Pass pass, const voxel::MeshState &state, const int *indices, int count, int lod,
			  const math::Mat4f &projection, const math::Mat4f &inverseProjection,
			  const shader::VoxelData::VertData &colors, bool paletteChanged);
	void end(Pass pass);
};

} // namespace voxelrender
