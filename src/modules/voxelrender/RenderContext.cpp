/**
 * @file
 */

#include "RenderContext.h"
#include "core/ConfigVar.h"
#include "core/Log.h"
#include "core/Platform.h"
#include "core/Var.h"
#include "video/FrameBufferConfig.h"
#include "video/Renderer.h"
#include "video/TextureConfig.h"
#include "video/Types.h"
#include "math/Vec4f.h"
#include "math/Vec2i.h"

namespace voxelrender {

bool RenderContext::isEditMode() const {
	return renderMode == RenderMode::Edit;
}

bool RenderContext::isSceneMode() const {
	return renderMode == RenderMode::Scene;
}

bool RenderContext::applyTransforms() const {
	return isSceneMode() || applyTransformsInEditMode;
}

bool RenderContext::showCameras() const {
	return isSceneMode();
}

bool RenderContext::hasOit() const {
	return oitFrameBuffer.handle() != video::InvalidId;
}

video::FrameBuffer &RenderContext::displayFrameBuffer() {
	return enableMultisampling ? resolveFrameBuffer : frameBuffer;
}

const video::FrameBuffer &RenderContext::displayFrameBuffer() const {
	return enableMultisampling ? resolveFrameBuffer : frameBuffer;
}

static void addDepthBuffer(video::FrameBufferConfig &cfg) {
	cfg.depthBufferFormat(video::TextureFormat::D32F);
	cfg.stencilBuffer(false);
	cfg.depthBuffer(true);
}

static bool initOitFrameBuffer(video::FrameBuffer &oitFrameBuffer, const math::Vec2i &size,
							   const video::FrameBuffer *depthSource) {
	if (size.x <= 0 || size.y <= 0) {
		return false;
	}

	video::TextureConfig colorCfg = video::createDefaultTextureConfig();
	colorCfg.format(video::TextureFormat::RGBA16F);
	colorCfg.filter(video::TextureFilter::Nearest);

	const auto init = [&](video::TextureFormat revealFormat) {
		video::FrameBufferConfig cfg;
		cfg.dimension(size);
		cfg.samples(0);
		cfg.addTextureAttachment(colorCfg, video::FrameBufferAttachment::Color0);
		video::TextureConfig revealCfg = colorCfg;
		revealCfg.format(revealFormat);
		cfg.addTextureAttachment(revealCfg, video::FrameBufferAttachment::Color1);
		if (!depthSource) {
			addDepthBuffer(cfg);
		}
		return oitFrameBuffer.init(cfg, depthSource);
	};

	// Log revealage accumulates and samples only the red channel.
	if (video::hasFeature(video::Feature::R16FBlend)) {
		if (init(video::TextureFormat::R16F)) {
			return true;
		}
		oitFrameBuffer.shutdown();
	}
	if (!init(video::TextureFormat::RGBA16F)) {
		Log::warn("Failed to initialize weighted OIT framebuffer");
		oitFrameBuffer.shutdown();
		return false;
	}
	return true;
}

int RenderContext::sceneSamples() const {
	// Scene MSAA requires multisampled textures. WebGL and the Android GLES 3.0 context lack them.
	if (core::isWebPlatform() || core::isAndroidPlatform()) {
		return 0;
	}
	return video::supportedSamples(_samplesVar->intVal());
}

static bool initSceneBuffer(video::FrameBuffer &buffer, const math::Vec2i &size, int samples) {
	video::FrameBufferConfig cfg;
	cfg.dimension(size).samples(samples);
	video::TextureConfig color =
		samples ? video::createDefaultMultiSampleTextureConfig() : video::createDefaultTextureConfig();
	color.samples(samples);
	cfg.addTextureAttachment(color, video::FrameBufferAttachment::Color0);
	cfg.addTextureAttachment(color, video::FrameBufferAttachment::Color1);
	if (samples) {
		video::TextureConfig depth = color;
		depth.format(video::TextureFormat::D32F);
		cfg.addTextureAttachment(depth, video::FrameBufferAttachment::Depth);
	} else {
		addDepthBuffer(cfg);
	}
	return buffer.init(cfg);
}

bool RenderContext::initSceneBuffers(const math::Vec2i &size, int samples) {
	oitFrameBuffer.shutdown();
	frameBuffer.shutdown();
	resolveFrameBuffer.shutdown();
	_requestedSamples = samples;
	enableMultisampling = false;
	multisampleSamples = 0;
	if (samples > 1) {
		if (initSceneBuffer(frameBuffer, size, samples) && initSceneBuffer(resolveFrameBuffer, size, 0)) {
			enableMultisampling = true;
			multisampleSamples = samples;
		} else {
			Log::warn("Failed to initialize %dx MSAA, retrying without multisampling", samples);
			frameBuffer.shutdown();
			resolveFrameBuffer.shutdown();
		}
	}
	if (!enableMultisampling && !initSceneBuffer(frameBuffer, size, 0)) {
		Log::error("Failed to initialize the volume renderer framebuffer");
		return false;
	}
	// OIT tests against resolved opaque depth without writing it.
	const video::FrameBuffer *depthSource = enableMultisampling && video::isVulkanRenderer() ? &resolveFrameBuffer : nullptr;
	if (!initOitFrameBuffer(oitFrameBuffer, size, depthSource)) {
		Log::warn("Weighted OIT disabled: falling back to sorted transparency");
	}
	return true;
}

bool RenderContext::init(const math::Vec2i &size) {
	_samplesVar = core::getVar(cfg::ClientMultiSampleSamples);
	if (!initSceneBuffers(size, sceneSamples())) {
		return false;
	}
	const math::Vec4f &fbUv = video::framebufferUV();
	if (!bloomRenderer.init(fbUv.y > fbUv.w, size.x, size.y)) {
		Log::error("Failed to initialize the bloom renderer");
		return false;
	}
	return true;
}

bool RenderContext::resize(const math::Vec2i &size) {
	if (frameBuffer.dimension() == size) {
		return updateMultisampling();
	}
	if (!initSceneBuffers(size, sceneSamples())) {
		return false;
	}
	if (!bloomRenderer.resize(size.x, size.y)) {
		Log::error("Failed to initialize the bloom renderer");
		return false;
	}
	return true;
}

bool RenderContext::updateMultisampling() {
	const int samples = sceneSamples();
	if (_requestedSamples == samples) {
		return true;
	}
	const math::Vec2i size = frameBuffer.dimension();
	return initSceneBuffers(size, samples);
}

static void restoreColorDrawBuffers(video::Id handle) {
	if (handle == video::InvalidId) {
		return;
	}
	const video::Id prev = video::bindFramebuffer(handle);
	const video::FrameBufferAttachment color01[] = {video::FrameBufferAttachment::Color0,
													video::FrameBufferAttachment::Color1};
	video::drawBuffers(2, color01);
	video::bindFramebuffer(prev);
}

void RenderContext::resolveMultisampling() {
	if (!enableMultisampling) {
		return;
	}
	const math::Vec2i &dim = frameBuffer.dimension();
	const video::Id src = frameBuffer.handle();
	const video::Id dst = resolveFrameBuffer.handle();
	video::blitFramebuffer(src, dst, video::FrameBufferAttachment::Color0, dim.x, dim.y);
	video::blitFramebuffer(src, dst, video::FrameBufferAttachment::Color1, dim.x, dim.y);
	if (!video::isVulkanRenderer()) {
		restoreColorDrawBuffers(dst);
		restoreColorDrawBuffers(src);
	}
	video::blitFramebuffer(src, dst, video::ClearFlag::Depth, dim.x, dim.y);
}

void RenderContext::renderDecals(const video::Camera &camera) {
	if (sceneGraph && (isSceneMode() || gameView)) {
		_decals.render(*sceneGraph, frame, camera, displayFrameBuffer());
	}
}

void RenderContext::applyBloom() {
	if (!enableBloom || !sceneHasGlow) {
		return;
	}
	video::FrameBuffer &display = displayFrameBuffer();
	const video::TexturePtr &color0 = display.texture(video::FrameBufferAttachment::Color0);
	const video::TexturePtr &color1 = display.texture(video::FrameBufferAttachment::Color1);
	if (!color0 || !color1) {
		return;
	}
	const math::Vec2i &dim = display.dimension();
	const video::Id prev = video::bindFramebuffer(display.handle());
	int viewport[4];
	video::getViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
	video::viewport(0, 0, dim.x, dim.y);
	bloomRenderer.render(color0, color1);
	video::bindFramebuffer(prev);
	video::viewport(viewport[0], viewport[1], viewport[2], viewport[3]);
}

void RenderContext::beginFrame() {
	frameBuffer.bind(false);
	const video::FrameBufferAttachment outputs[] = {video::FrameBufferAttachment::Color0,
												  video::FrameBufferAttachment::Color1};
	video::drawBuffers(2, outputs);
	const math::Vec4f colors[] = {video::currentClearColor(), math::Vec4f(0.0f)};
	video::clear(video::ClearFlag::Color | video::ClearFlag::Depth, colors, 2);
}

void RenderContext::beginOverlays() {
	if (enableMultisampling) {
		frameBuffer.unbind();
		resolveFrameBuffer.bind(false);
	}
	const video::FrameBufferAttachment color0[] = {video::FrameBufferAttachment::Color0};
	video::drawBuffers(1, color0);
}

void RenderContext::endFrame() {
	if (video::currentFramebuffer() != video::InvalidId) {
		const video::FrameBufferAttachment color01[] = {video::FrameBufferAttachment::Color0,
														video::FrameBufferAttachment::Color1};
		video::drawBuffers(2, color01);
	}
	if (enableMultisampling) {
		resolveFrameBuffer.unbind();
	} else {
		frameBuffer.unbind();
	}
}

void RenderContext::shutdown() {
	_samplesVar.release();
	_decals.shutdown();
	surfaceOverlay.shutdown();
	oitFrameBuffer.shutdown();
	frameBuffer.shutdown();
	resolveFrameBuffer.shutdown();
	bloomRenderer.shutdown();
}

} // namespace voxelrender
