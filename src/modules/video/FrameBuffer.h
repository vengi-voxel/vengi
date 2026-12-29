/**
 * @file
 */

#pragma once

#include "FrameBufferConfig.h"
#include "Texture.h"
#include "core/NonCopyable.h"
#include "core/SharedPtr.h"
#include "math/Vec4f.h"
#include "math/Vec2i.h"

namespace video {

class RenderBuffer;
typedef core::SharedPtr<RenderBuffer> RenderBufferPtr;

/**
 * @brief A frame buffer is a collection of buffers that can be used as the destination for rendering.
 *
 * @sa FrameBufferConfig
 * @ingroup Video
 */
class FrameBuffer : public core::NonCopyable {
	friend class ScopedFrameBuffer;
private:
	ClearFlag _clearFlag = ClearFlag::None;
	Id _fbo = video::InvalidId;
	mutable Id _colorOnly = video::InvalidId;
	mutable Id _primaryColor = video::InvalidId;
	Id _oldFramebuffer = video::InvalidId;
	TexturePtr _colorAttachments[core::enumVal(FrameBufferAttachment::Max)];
	TexturePtr _backColor;
	Id _backColorOnly = video::InvalidId;
	Id _backPrimaryColor = video::InvalidId;
	RenderBufferPtr _bufferAttachments[core::enumVal(FrameBufferAttachment::Max)];

	math::Vec2i _dimension { 0 };
	int _samples = 0;

	int32_t _viewport[4] = {0, 0, 0, 0};

	void addColorAttachment(FrameBufferAttachment attachment, const TexturePtr& texture);
	bool hasColorAttachment(FrameBufferAttachment attachment);

	void addBufferAttachment(FrameBufferAttachment attachment, const RenderBufferPtr& renderBuffer);
	bool hasBufferAttachment(FrameBufferAttachment attachment);

	Id createColorView(FrameBufferAttachment end) const;
	bool prepareAttachments(const FrameBufferConfig& cfg);
public:
	~FrameBuffer();

	/** An optional depth attachment is borrowed from depthSource, which must outlive this framebuffer. */
	bool init(const FrameBufferConfig& cfg, const FrameBuffer *depthSource = nullptr);
	void shutdown();

	bool bindTextureAttachment(FrameBufferAttachment attachment, int layerIndex, bool clear);
	/** Alternate the bound framebuffer's 2D Color0 textures before clearing a new frame. */
	bool swapColorBuffer();
	void bind(bool clear);
	void unbind();

	video::Id handle() const;
	/**
	 * Draw target sharing the color attachments while the depth texture is sampled.
	 * Returns InvalidId if the target has no sampleable single-sample depth texture.
	 */
	Id colorOnlyHandle() const;
	/** Draw only to Color0 while sampling the other attachments. */
	Id primaryColorHandle() const;
	/** Resolve color and depth to a single-sample target with matching dimensions and color attachments. */
	void resolveTo(const FrameBuffer &target) const;
	TexturePtr texture(FrameBufferAttachment attachment = FrameBufferAttachment::Color0) const;
	image::ImagePtr image(const core::String &name, FrameBufferAttachment attachment = FrameBufferAttachment::Color0) const;

	/**
	 * @return two uv coordinates lower left and upper right (a and c)
	 */
	math::Vec4f uv() const;

	const math::Vec2i& dimension() const;
};

inline const math::Vec2i& FrameBuffer::dimension() const {
	return _dimension;
}

inline video::Id FrameBuffer::handle() const {
	return _fbo;
}

extern bool bindTexture(TextureUnit unit, const FrameBuffer& frameBuffer, FrameBufferAttachment attachment = FrameBufferAttachment::Color0);

}
