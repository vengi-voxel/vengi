/**
 * @file
 */

#pragma once

#include "Particle.h"
#include "ParticleData.h"
#include "ParticleShader.h"
#include "ParticlebvhShader.h"
#include "core/collection/Buffer.h"
#include "core/collection/DynamicArray.h"
#include "video/Buffer.h"
#include "video/FrameBuffer.h"
#include "video/Texture.h"
#include "voxelrender/RenderContext.h"
#include "math/Vec2f.h"
#include "math/Vec3f.h"
#include "math/Vec4f.h"

namespace particle {

struct RendererStats {
	size_t submitted = 0;
	size_t visible = 0;
	int draws = 0;
	bool instanced = false;
};

/**
 * Depth-tested billboards and voxels, sorted alpha/additive batches, soft intersections and bloom
 */
class ParticleRenderer {
private:
	core::DynamicArray<video::TexturePtr> _sprites;
	core::DynamicArray<video::TexturePtr> _activeSprites;
	bool bindSprite(const image::ImagePtr &image);
	struct Instance {
		math::Vec4f centerSize;
		math::Vec4f color;
		math::Vec4f style;
		math::Vec4f effect;
	};
	struct Vertex {
		math::Vec3f corner;
		Instance instance;
	};
	shader::ParticleShader &_shader;
	shader::ParticleData _uniforms;
	shader::ParticlebvhShader &_bvhShader = shader::ParticlebvhShader::getInstance();
	bool _bvhReady = false;
	video::Buffer _buffer;
	video::FrameBuffer _depth;
	video::FrameBuffer _emptyShadowMap;
	video::TexturePtr _whiteTexture;
	int _instances = -1;
	bool _initialized = false;
	bool _instanced = false;
	ParticleBatch _batch;
	core::Buffer<Instance> _upload;
	core::Buffer<Vertex> _fallback;
	RendererStats _stats;
	math::Vec3f _right{1, 0, 0};
	math::Vec3f _up{0, 1, 0};
	bool draw(size_t first, size_t count, Blend blend);
	bool renderBatch(const video::Camera &camera, const video::FrameBuffer &target, bool glowAttachment,
					 bool softIntersections, const voxelrender::SceneLighting &lighting);

public:
	ParticleRenderer();
	bool init();
	void shutdown();
	bool render(const core::DynamicArray<Particle> &particles, const video::Camera &camera,
				voxelrender::RenderContext &context);
	bool render(const core::DynamicArray<Particle> &particles, const video::Camera &camera,
				const video::FrameBuffer &target, bool glowAttachment = true, bool softIntersections = true,
				const voxelrender::SceneLighting &lighting = {});
	const RendererStats &stats() const {
		return _stats;
	}
};

} // namespace particle
