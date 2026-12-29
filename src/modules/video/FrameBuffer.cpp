/**
 * @file
 */

#include "FrameBuffer.h"
#include "Texture.h"
#include "RenderBuffer.h"
#include "ScopedFrameBuffer.h"
#include "core/Log.h"
#include "core/Assert.h"
#include "core/ArrayLength.h"
#include "core/Common.h"
#include "Renderer.h"
#include "image/Image.h"
#include "math/Vec4f.h"
#include "math/Vec2i.h"

namespace video {

FrameBuffer::~FrameBuffer() {
	core_assert_msg(_fbo == video::InvalidId, "Framebuffer was not properly shut down");
	shutdown();
}

void FrameBuffer::addColorAttachment(FrameBufferAttachment attachment, const TexturePtr& texture) {
	if (texture && texture->config().samples() != _samples) {
		Log::error("Texture samples do not match framebuffer samples for attachment %i", (int)attachment);
	}
	_colorAttachments[core::enumVal(attachment)] = texture;
}

bool FrameBuffer::hasColorAttachment(FrameBufferAttachment attachment) {
	return (bool)_colorAttachments[core::enumVal(attachment)];
}

void FrameBuffer::addBufferAttachment(FrameBufferAttachment attachment, const RenderBufferPtr& renderBuffer) {
	if (renderBuffer && renderBuffer->samples() != _samples) {
		Log::error("Renderbuffer samples do not match framebuffer samples for attachment %i", (int)attachment);
	}
	_bufferAttachments[core::enumVal(attachment)] = renderBuffer;
}

bool FrameBuffer::hasBufferAttachment(FrameBufferAttachment attachment) {
	return (bool)_bufferAttachments[core::enumVal(attachment)];
}

bool FrameBuffer::prepareAttachments(const FrameBufferConfig& cfg) {
	_samples = cfg.samples();
	const math::Vec2i& dim = cfg.dimension();
	for (const auto& a : cfg.textureAttachments()) {
		const FrameBufferAttachment key = a->key;
		const TextureConfig& textureConfig = a->value;
		addColorAttachment(key, video::createTexture(textureConfig, dim.x, dim.y));
		if (key == FrameBufferAttachment::Depth) {
			_clearFlag |= ClearFlag::Depth;
		} else if (key == FrameBufferAttachment::DepthStencil) {
			_clearFlag |= ClearFlag::Depth;
			_clearFlag |= ClearFlag::Stencil;
		} else if (key == FrameBufferAttachment::Stencil) {
			_clearFlag |= ClearFlag::Stencil;
		} else {
			_clearFlag |= ClearFlag::Color;
		}
	}
	TextureConfig textureCfg;
	textureCfg.samples(_samples);
	if (_samples > 1) {
		textureCfg.type(TextureType::Texture2DMultisample);
	}
	if (cfg.useColorTexture() && !hasColorAttachment(FrameBufferAttachment::Color0) && !hasBufferAttachment(FrameBufferAttachment::Color0)) {
		textureCfg.format(cfg.colorTextureFormat());
		addColorAttachment(FrameBufferAttachment::Color0, video::createTexture(textureCfg, dim.x, dim.y));
		_clearFlag |= ClearFlag::Color;
	}

	const bool depthStencil = hasColorAttachment(FrameBufferAttachment::Depth)
					&& hasBufferAttachment(FrameBufferAttachment::Depth)
					&& hasColorAttachment(FrameBufferAttachment::DepthStencil)
					&& hasBufferAttachment(FrameBufferAttachment::DepthStencil);
	if (cfg.useDepthTexture() && !depthStencil) {
		// WebGL requires nearest filtering for depth textures sampled without comparison.
		textureCfg.format(cfg.depthTextureFormat()).filter(TextureFilter::Nearest);
		addColorAttachment(FrameBufferAttachment::Depth, video::createTexture(textureCfg, dim.x, dim.y));
		_clearFlag |= ClearFlag::Depth;
	} else if (cfg.useDepthBuffer() && !depthStencil) {
		if (cfg.useStencilBuffer()) {
			addBufferAttachment(FrameBufferAttachment::DepthStencil, video::createRenderBuffer(cfg.depthBufferFormat(), dim.x, dim.y, cfg.samples()));
			_clearFlag |= ClearFlag::Depth;
			_clearFlag |= ClearFlag::Stencil;
		} else {
			addBufferAttachment(FrameBufferAttachment::Depth, video::createRenderBuffer(cfg.depthBufferFormat(), dim.x, dim.y, cfg.samples()));
			_clearFlag |= ClearFlag::Depth;
		}
	} else if (cfg.useStencilBuffer()) {
		addBufferAttachment(FrameBufferAttachment::Stencil, video::createRenderBuffer(TextureFormat::S8, dim.x, dim.y, cfg.samples()));
		_clearFlag |= ClearFlag::Stencil;
	}

	return true;
}

bool FrameBuffer::init(const FrameBufferConfig& cfg, const FrameBuffer *depthSource) {
	const int depth = core::enumVal(FrameBufferAttachment::Depth);
	_dimension = cfg.dimension();
	_fbo = genFramebuffer();
	Id prev = video::bindFramebuffer(_fbo);
	bool retVal = prepareAttachments(cfg);
	const bool hasDepthOrStencil = (_clearFlag & (ClearFlag::Depth | ClearFlag::Stencil)) != ClearFlag::None;
	if (depthSource && (hasDepthOrStencil || depthSource->_dimension != _dimension || depthSource->_samples != _samples ||
						(!depthSource->_colorAttachments[depth] && !depthSource->_bufferAttachments[depth]))) {
		Log::error("Cannot share a depth attachment with this framebuffer");
		retVal = false;
	}
	if (retVal) {
		if (depthSource) {
			_colorAttachments[depth] = depthSource->_colorAttachments[depth];
			_bufferAttachments[depth] = depthSource->_bufferAttachments[depth];
			_clearFlag |= ClearFlag::Depth;
		}
		retVal = video::setupFramebuffer(_fbo, _colorAttachments, _bufferAttachments);
		if (depthSource) {
			// Only the owner shuts down the borrowed attachment.
			_colorAttachments[depth] = TexturePtr();
			_bufferAttachments[depth] = RenderBufferPtr();
		}
	}
	video::bindFramebuffer(prev);
	return retVal;
}

math::Vec4f FrameBuffer::uv() const {
	return video::framebufferUV();
}

Id FrameBuffer::colorOnlyHandle() const {
	if (_colorOnly != InvalidId) {
		return _colorOnly;
	}
	const TexturePtr &depth = _colorAttachments[core::enumVal(FrameBufferAttachment::Depth)];
	if (!depth || depth->type() != TextureType::Texture2D ||
		depth->config().compareMode() == TextureCompareMode::RefToTexture ||
		depth->config().filterMin() != TextureFilter::Nearest || depth->config().filterMag() != TextureFilter::Nearest ||
		!_colorAttachments[core::enumVal(FrameBufferAttachment::Color0)]) {
		return InvalidId;
	}
	_colorOnly = createColorView(FrameBufferAttachment::Max);
	return _colorOnly;
}

Id FrameBuffer::primaryColorHandle() const {
	if (_primaryColor == InvalidId && _colorAttachments[core::enumVal(FrameBufferAttachment::Color0)]) {
		_primaryColor = createColorView(FrameBufferAttachment::Color1);
	}
	return _primaryColor;
}

Id FrameBuffer::createColorView(FrameBufferAttachment end) const {
	TexturePtr colors[core::enumVal(FrameBufferAttachment::Max)];
	RenderBufferPtr buffers[core::enumVal(FrameBufferAttachment::Max)];
	for (int i = core::enumVal(FrameBufferAttachment::Color0); i < core::enumVal(end); ++i) {
		if (_colorAttachments[i] && _colorAttachments[i]->type() != TextureType::Texture2D) {
			return InvalidId;
		}
		colors[i] = _colorAttachments[i];
	}
	Id view = genFramebuffer();
	if (view != InvalidId) {
		const ScopedFrameBuffer scoped(view);
		if (!setupFramebuffer(view, colors, buffers)) {
			deleteFramebuffer(view);
		}
	}
	return view;
}

void FrameBuffer::resolveTo(const FrameBuffer &target) const {
	core_assert(_dimension == target._dimension);
	core_assert(_samples > 1 && target._samples <= 1);
	FrameBufferAttachment colors[core::enumVal(FrameBufferAttachment::Max)];
	uint8_t count = 0;
	for (int i = core::enumVal(FrameBufferAttachment::Color0); i < lengthof(_colorAttachments); ++i) {
		core_assert((bool)_colorAttachments[i] == (bool)target._colorAttachments[i]);
		if (_colorAttachments[i]) {
			colors[count++] = (FrameBufferAttachment)i;
			blitFramebuffer(_fbo, target._fbo, (FrameBufferAttachment)i, _dimension.x, _dimension.y);
		}
	}
	// OpenGL selects individual draw buffers during a color blit.
	if (count > 0 && !isVulkanRenderer()) {
		const ScopedFrameBuffer scoped(target);
		drawBuffers(count, colors);
		bindFramebuffer(_fbo);
		drawBuffers(count, colors);
	}
	if ((_clearFlag & target._clearFlag & ClearFlag::Depth) != ClearFlag::None) {
		blitFramebuffer(_fbo, target._fbo, ClearFlag::Depth, _dimension.x, _dimension.y);
	}
}

void FrameBuffer::shutdown() {
	video::deleteFramebuffer(_colorOnly);
	video::deleteFramebuffer(_backColorOnly);
	video::deleteFramebuffer(_primaryColor);
	video::deleteFramebuffer(_backPrimaryColor);
	_backColor = TexturePtr();
	for (int i = 0; i < lengthof(_colorAttachments); ++i) {
		if (_colorAttachments[i]) {
			_colorAttachments[i]->shutdown();
			_colorAttachments[i] = TexturePtr();
		}
	}
	for (int i = 0; i < lengthof(_bufferAttachments); ++i) {
		if (_bufferAttachments[i]) {
			_bufferAttachments[i]->shutdown();
			_bufferAttachments[i] = RenderBufferPtr();
		}
	}

	video::deleteFramebuffer(_fbo);
	_clearFlag = ClearFlag::None;
	_oldFramebuffer = InvalidId;
	for (int i = 0; i < lengthof(_viewport); ++i) {
		_viewport[i] = 0;
	}
	_dimension = math::Vec2i(0);
}

TexturePtr FrameBuffer::texture(FrameBufferAttachment attachment) const {
	const TexturePtr& tex = _colorAttachments[core::enumVal(attachment)];
	if (!tex) {
		Log::warn("Could not find framebuffer texture for %i", (int)attachment);
	}
	return tex;
}

image::ImagePtr FrameBuffer::image(const core::String &name, FrameBufferAttachment attachment) const {
	const video::TexturePtr &fboTexture = texture(attachment);
	if (!fboTexture || fboTexture->format() == TextureFormat::R16F) {
		// A single half-float channel cannot be read as RGBA bytes.
		return {};
	}
	uint8_t *pixels = nullptr;
	image::ImagePtr image;
	if (video::readTexture(video::TextureUnit::Upload, fboTexture->type(), fboTexture->format(), fboTexture->handle(),
						   fboTexture->width(), fboTexture->height(), &pixels)) {
		// With lower-left clip origin, GL stores FBO rows bottom-up. UPPER_LEFT matches image/Vulkan layout.
		if (video::clipOriginLowerLeft()) {
			image::Image::flipVerticalRGBA(pixels, fboTexture->width(), fboTexture->height());
		}
		image = image::createEmptyImage(name);
		image->loadRGBA(pixels, fboTexture->width(), fboTexture->height());
	} else {
		Log::error("Failed to read framebuffer");
	}
	core_free(pixels);
	return image;
}

void FrameBuffer::bind(bool clear) {
	video::getViewport(_viewport[0], _viewport[1], _viewport[2], _viewport[3]);
	video::viewport(0, 0, _dimension.x, _dimension.y);
	video::scissor(0, 0, _dimension.x, _dimension.y);
	_oldFramebuffer = video::bindFramebuffer(_fbo);
	if (clear) {
		video::clear(_clearFlag);
	}
}

bool FrameBuffer::bindTextureAttachment(FrameBufferAttachment attachment, int layerIndex, bool clear) {
	auto tex = _colorAttachments[core::enumVal(attachment)];
	if (!tex) {
		Log::warn("Could not find texture attachment for attachment %i", (int)attachment);
		return false;
	}
	if (layerIndex < 0 || layerIndex >= tex->layers()) {
		Log::warn("Given layer index (%i) is out of bounds: %i", layerIndex, (int)tex->layers());
		return false;
	}
	return video::bindFrameBufferAttachment(_fbo, tex->handle(), attachment, layerIndex, clear);
}

bool FrameBuffer::swapColorBuffer() {
	TexturePtr &color = _colorAttachments[core::enumVal(FrameBufferAttachment::Color0)];
	if (video::currentFramebuffer() != _fbo || !color || color->type() != TextureType::Texture2D) {
		return false;
	}
	if (!_backColor) {
		_backColor = createTexture(color->config(), _dimension.x, _dimension.y);
		if (!_backColor) {
			return false;
		}
	}
	if (!video::bindFrameBufferAttachment(_fbo, _backColor->handle(), FrameBufferAttachment::Color0, 0, false)) {
		bindTextureAttachment(FrameBufferAttachment::Color0, 0, false);
		return false;
	}
	core::exchange(color, _backColor);
	core::exchange(_colorOnly, _backColorOnly);
	core::exchange(_primaryColor, _backPrimaryColor);
	return true;
}

void FrameBuffer::unbind() {
	video::viewport(_viewport[0], _viewport[1], _viewport[2], _viewport[3]);
	video::bindFramebuffer(_oldFramebuffer);
	_oldFramebuffer = InvalidId;
}

bool bindTexture(TextureUnit unit, const FrameBuffer& frameBuffer, FrameBufferAttachment attachment) {
	const TexturePtr& tex = frameBuffer.texture(attachment);
	if (!tex) {
		return false;
	}
	video::bindTexture(unit, tex->type(), tex->handle());
	return true;
}

}
