/**
 * @file
 */

#include "ParticleRenderer.h"
#include "voxelrender/VoxelBVH.h"
#include "core/ArrayLength.h"
#include "core/Log.h"
#include "video/Camera.h"
#include "video/Renderer.h"
#include "video/ScopedBlendMode.h"
#include "video/ScopedFrameBuffer.h"
#include "video/ScopedState.h"
#include "video/ScopedViewPort.h"
#include "math/Vec2f.h"
#include "math/Vec4f.h"
#include "math/Vec2i.h"

namespace particle {

// The first face also supplies the XY corners for billboards.
static const math::Vec3f Corners[] = {
	{-1, -1, 1}, {1, -1, 1}, {1, 1, 1}, {-1, 1, 1},
	{-1, -1, -1}, {1, -1, -1}, {1, 1, -1}, {-1, 1, -1}
};
static const uint16_t Indices[] = {
	0, 1, 2, 2, 3, 0, 5, 4, 7, 7, 6, 5,
	1, 5, 6, 6, 2, 1, 4, 0, 3, 3, 7, 4,
	3, 2, 6, 6, 7, 3, 4, 5, 1, 1, 0, 4
};

ParticleRenderer::ParticleRenderer() : _shader(shader::ParticleShader::getInstance()) {
}

bool ParticleRenderer::init() {
	if (_initialized) {
		return true;
	}
	if (!_shader.setup()) {
		Log::error("Failed to setup particle shader");
		return false;
	}
	alignas(16) shader::ParticleData::VertData vert{};
	alignas(16) shader::ParticleData::ParamsData frag{};
	alignas(16) shader::ParticleData::FragData unlit{};
	if (!_uniforms.create(vert) || !_uniforms.create(frag) || !_uniforms.create(unlit) ||
		!_emptyShadowMap.init(video::defaultDepthBufferConfig(math::Vec2i(1), 1))) {
		Log::error("Failed to create particle uniforms");
		shutdown();
		_shader.shutdown();
		return false;
	}
	_whiteTexture = video::createWhiteTexture("particle fallback");
	if (!_whiteTexture) {
		shutdown();
		_shader.shutdown();
		return false;
	}
	int corners;
	_instanced = video::hasFeature(video::Feature::InstancedArrays);
	if (_instanced) {
		corners = _buffer.create(Corners, sizeof(Corners));
		_buffer.create(Indices, sizeof(Indices), video::BufferType::IndexBuffer);
		_instances = _buffer.create();
	} else {
		_instances = corners = _buffer.create();
	}
	if (_instances < 0) {
		shutdown();
		_shader.shutdown();
		return false;
	}
	_buffer.setMode(_instances, video::BufferMode::Stream);
	video::Attribute corner = _shader.getCornerAttribute(corners, &Vertex::corner);
	corner.stride = _instanced ? sizeof(math::Vec3f) : sizeof(Vertex);
	corner.offset = 0;
	if (!_buffer.addAttribute(corner)) {
		shutdown();
		_shader.shutdown();
		return false;
	}
	video::Attribute attributes[] = {_shader.getCentersizeAttribute(_instances, &Instance::centerSize),
									 _shader.getColorAttribute(_instances, &Instance::color),
									 _shader.getStyleAttribute(_instances, &Instance::style),
									 _shader.getEffectAttribute(_instances, &Instance::effect)};
	for (video::Attribute &attribute : attributes) {
		attribute.divisor = _instanced ? 1 : 0;
		if (!_instanced) {
			attribute.stride = sizeof(Vertex);
			attribute.offset += offsetof(Vertex, instance);
		}
		if (!_buffer.addAttribute(attribute)) {
			shutdown();
			_shader.shutdown();
			return false;
		}
	}
	_initialized = true;
	return true;
}

void ParticleRenderer::shutdown() {
	_sprites.clear();
	_activeSprites.clear();
	_whiteTexture = nullptr;
	_buffer.shutdown();
	_emptyShadowMap.shutdown();
	_depth.shutdown();
	_uniforms.shutdown();
	if (_bvhReady) {
		_bvhShader.shutdown();
		_bvhReady = false;
	}
	if (_initialized) {
		_shader.shutdown();
	}
	_initialized = false;
	_instances = -1;
	_stats = {};
}

bool ParticleRenderer::bindSprite(const image::ImagePtr &image) {
	for (const video::TexturePtr &texture : _activeSprites) {
		if (texture->image() == image) {
			return video::bindTexture(_shader.getBoundSpriteTexUnit(), texture);
		}
	}
	if (_activeSprites.size() >= MaxSprites) {
		return false;
	}
	video::TexturePtr texture;
	for (const video::TexturePtr &cached : _sprites) {
		if (cached->image() == image) {
			texture = cached;
			break;
		}
	}
	if (!texture) {
		texture = video::createTextureFromImage(image);
		if (!texture) {
			return false;
		}
	}
	_activeSprites.push_back(texture);
	return video::bindTexture(_shader.getBoundSpriteTexUnit(), texture);
}

bool ParticleRenderer::draw(size_t first, size_t count, Blend blend) {
	if (count == 0) {
		return true;
	}
	if (_batch[first].shape == Shape::Sprite && !bindSprite(_batch[first].sprite)) {
		return false;
	}
	_upload.clear();
	for (size_t i = first; i < first + count; ++i) {
		const Particle &p = _batch[i];
		Instance instance;
		instance.centerSize = math::Vec4f(p.position, math::clamp(p.size, 0.01f, 256.0f));
		instance.color = p.color;
		// Sparks use projected velocity for orientation. Only fire and smoke need a noise seed.
		const bool spark = p.shape == Shape::Spark;
		const float x = spark ? math::dot(p.velocity, _right) : p.rotation;
		const float y = spark ? math::dot(p.velocity, _up) : p.seed;
		instance.style = math::Vec4f(x, math::clamp(p.aspect, 0.05f, 20.0f), (int)p.shape, p.softness);
		instance.effect = math::Vec4f(p.emission, p.age, y, (int)blend);
		_upload.push_back(instance);
	}
	video::BlendMode source = video::BlendMode::SourceAlpha;
	video::BlendMode dest = video::BlendMode::OneMinusSourceAlpha;
	video::BlendEquation equation = video::BlendEquation::Add;
	switch (blend) {
	case Blend::Alpha:
		break;
	case Blend::Additive:
		dest = video::BlendMode::One;
		break;
	case Blend::Opaque:
		source = video::BlendMode::One;
		dest = video::BlendMode::Zero;
		break;
	case Blend::Multiply:
		source = video::BlendMode::DestinationColor;
		break;
	case Blend::Subtract:
		dest = video::BlendMode::One;
		equation = video::BlendEquation::ReverseSubtract;
		break;
	case Blend::Max:
		return false;
	}
	const bool voxel = _batch[first].shape == Shape::Voxel;
	const int indexCount = voxel ? lengthof(Indices) : 6;
	video::ScopedState cull(video::State::CullFace, voxel);
	video::ScopedState depthWrite(video::State::DepthMask, voxel && blend == Blend::Opaque);
	video::ScopedBlendMode blendMode(source, dest, equation);
	video::bindVertexArray(video::InvalidId);
	if (_instanced) {
		_buffer.update(_instances, _upload.data(), _upload.size() * sizeof(Instance), true);
		_buffer.bind();
		video::drawElementsInstanced(video::Primitive::Triangles, indexCount, video::DataType::UnsignedShort, count);
	} else {
		_fallback.clear();
		for (const Instance &instance : _upload) {
			for (int i = 0; i < indexCount; ++i) {
				_fallback.push_back(Vertex{Corners[Indices[i]], instance});
			}
		}
		_buffer.update(_instances, _fallback.data(), _fallback.size() * sizeof(Vertex), true);
		_buffer.bind();
		video::drawArrays(video::Primitive::Triangles, _fallback.size());
	}
	_buffer.unbind();
	++_stats.draws;
	return true;
}

bool ParticleRenderer::render(const core::DynamicArray<Particle> &particles, const video::Camera &camera,
							  voxelrender::RenderContext &context) {
	_batch.prepare(particles, camera);
	_stats.submitted = particles.size();
	// Non-emissive particles still occlude existing glow behind them.
	const bool glow = context.sceneHasGlow || _batch.hasEmission();
	if (!renderBatch(camera, context.displayFrameBuffer(), glow, true, context.lighting)) {
		return false;
	}
	context.sceneHasGlow = glow;
	return true;
}

bool ParticleRenderer::render(const core::DynamicArray<Particle> &particles, const video::Camera &camera,
							  const video::FrameBuffer &target, bool glowAttachment, bool softIntersections,
							  const voxelrender::SceneLighting &lighting) {
	_batch.prepare(particles, camera);
	_stats.submitted = particles.size();
	return renderBatch(camera, target, glowAttachment, softIntersections, lighting);
}

bool ParticleRenderer::renderBatch(const video::Camera &camera, const video::FrameBuffer &target, bool glowAttachment,
								   bool softIntersections, const voxelrender::SceneLighting &lighting) {
	_stats.draws = 0;
	_stats.instanced = _instanced;
	_stats.visible = _batch.size();
	if (_batch.size() == 0) {
		_sprites.clear();
		return true;
	}
	if (!_initialized) {
		return false;
	}
	const math::Vec2i dimensions = target.dimension();
	video::Id colorOnly = video::InvalidId;
	if (softIntersections) {
		softIntersections = _batch.hasSoftParticles();
		// The soft fade discards fragments at or behind scene depth. No depth attachment
		// is needed unless a hard particle tests it or an opaque voxel writes it.
		const video::CompareFunc func = video::getDepthFunc();
		if (!_batch.needsDepthAttachment() && (func == video::CompareFunc::Less || func == video::CompareFunc::LessEqual) &&
			!video::currentState(video::State::StencilTest)) {
			colorOnly = target.colorOnlyHandle();
		}
	}
	const bool sampleScene = colorOnly != video::InvalidId;
	if (softIntersections && !sampleScene) {
		const video::Id previous = video::currentFramebuffer();
		if (_depth.dimension() != dimensions) {
			_depth.shutdown();
			video::FrameBufferConfig cfg;
			cfg.dimension(dimensions).depthTexture(true).depthTextureFormat(video::TextureFormat::D32F);
			if (!_depth.init(cfg)) {
				_depth.shutdown();
				Log::error("Failed to initialize depth framebuffer for soft intersections");
				return false;
			}
		}
		video::blitFramebuffer(target.handle(), _depth.handle(), video::ClearFlag::Depth, dimensions.x, dimensions.y);
		video::bindFramebuffer(previous);
	}
	video::ScopedFrameBuffer framebuffer(sampleScene ? colorOnly : target.handle());
	video::ScopedViewPort viewport(0, 0, dimensions.x, dimensions.y);
	video::ScopedState depthTest(video::State::DepthTest, !sampleScene);
	const video::FrameBufferAttachment attachments[] = {video::FrameBufferAttachment::Color0,
														video::FrameBufferAttachment::Color1};
	video::drawBuffers(glowAttachment ? 2 : 1, attachments);
	alignas(16) shader::ParticleData::VertData vert{};
	vert.viewprojection = camera.viewProjectionMatrix();
	vert.right = math::Vec4f(camera.right(), 0);
	vert.up = math::Vec4f(camera.up(), 0);
	_right = camera.right();
	_up = camera.up();
	alignas(16) shader::ParticleData::ParamsData frag{};
	frag.lit = lighting.uniforms != nullptr;
	frag.inverseprojection = camera.inverseProjectionMatrix();
	frag.viewport = math::Vec4f(1.0f / dimensions.x, 1.0f / dimensions.y, softIntersections ? 1 : 0,
							  video::clipDepthZeroToOne() ? 1 : 0);
	_uniforms.update(vert);
	_uniforms.update(frag);
	const auto activate = [&](auto &program) {
		program.activate();
		program.setVert(_uniforms.getVertUniformBuffer());
		program.setParams(_uniforms.getParamsUniformBuffer());
		program.setFrag(lighting.uniforms ? *lighting.uniforms : _uniforms.getFragUniformBuffer());
	};
	if (lighting.sunBVH) {
		if (!_bvhReady) {
			_bvhReady = _bvhShader.setup();
			if (!_bvhReady) {
				return false;
			}
		}
		activate(_bvhShader);
		lighting.sunBVH->bindShadowTextures();
		_bvhShader.setTree(lighting.sunBVH->tree());
	} else {
		activate(_shader);
	}
	video::bindTexture(_shader.getBoundShadowmaptexTexUnit(), lighting.shadowMap ? *lighting.shadowMap : _emptyShadowMap,
					   video::FrameBufferAttachment::Depth);
	video::bindTexture(_shader.getBoundLocalshadowtexTexUnit(), lighting.localShadowMap ? *lighting.localShadowMap : _emptyShadowMap,
					   video::FrameBufferAttachment::Depth);
	video::bindTexture(_shader.getBoundSpriteTexUnit(), _whiteTexture);
	if (softIntersections) {
		video::bindTexture(_shader.getBoundDepthTexUnit(), sampleScene ? target : _depth,
						   video::FrameBufferAttachment::Depth);
	} else {
		video::bindTexture(_shader.getBoundDepthTexUnit(), _whiteTexture);
	}
	_activeSprites.clear();
	bool rendered = true;
	const auto spriteImage = [](const Particle &p) {
		return p.shape == Shape::Sprite ? p.sprite.get() : nullptr;
	};
	for (size_t first = 0; first < _batch.size();) {
		size_t end = first + 1;
		const Blend blend = _batch[first].blend;
		const image::Image *sprite = spriteImage(_batch[first]);
		const bool voxel = _batch[first].shape == Shape::Voxel;
		while (end < _batch.size() && _batch[end].blend == blend && spriteImage(_batch[end]) == sprite &&
			   (_batch[end].shape == Shape::Voxel) == voxel) {
			++end;
		}
		rendered &= draw(first, end - first, blend);
		first = end;
	}
	if (lighting.sunBVH) {
		_bvhShader.deactivate();
	} else {
		_shader.deactivate();
	}
	core::exchange(_sprites, _activeSprites);
	_activeSprites.clear();
	return rendered;
}

} // namespace particle
