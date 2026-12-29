/**
 * @file
 */

#include "color/RGBA.h"
#include "image/Image.h"
#include "util/VarUtil.h"
#include "video/FrameBuffer.h"
#include "video/FrameBufferConfig.h"
#include "video/Renderer.h"
#include "video/TextureConfig.h"
#include "video/tests/AbstractGLTest.h"
#include "math/Vec4f.h"
#include "math/Vec2i.h"
#ifdef USE_GL_RENDERER
#include "video/gl/flextGL.h"
#endif

namespace video {

class FrameBufferTest : public AbstractGLTest {};

#ifdef USE_GL_RENDERER
TEST_F(FrameBufferTest, testInitPreservesWindowFramebuffer) {
	if (IsSkipped() || isVulkanRenderer()) {
		GTEST_SKIP();
	}
	const Id previous = currentFramebuffer();
	Id window = genFramebuffer();
	glBindFramebuffer(GL_FRAMEBUFFER, window);
	ASSERT_TRUE(video::init(640, 480, 1.0f));
	EXPECT_EQ(window, currentFramebuffer());
	Id target = genFramebuffer();
	const Id restore = bindFramebuffer(target);
	bindFramebuffer(restore);
	GLint bound;
	glGetIntegerv(GL_FRAMEBUFFER_BINDING, &bound);
	EXPECT_EQ(window, (Id)bound);
	bindFramebuffer(previous);
	deleteFramebuffers(1, &target);
	deleteFramebuffers(1, &window);
}

TEST_F(FrameBufferTest, testDeleteBoundFramebuffer) {
	if (IsSkipped() || isVulkanRenderer()) {
		GTEST_SKIP();
	}
	const Id previous = currentFramebuffer();
	Id handle = genFramebuffer();
	bindFramebuffer(handle);
	const Id original = handle;
	EXPECT_TRUE(glIsFramebuffer(original));
	deleteFramebuffers(1, &handle);
	EXPECT_EQ(InvalidId, handle);
	EXPECT_EQ(InvalidId, currentFramebuffer());
	EXPECT_FALSE(glIsFramebuffer(original));
	bindFramebuffer(previous);
}
#endif

TEST_F(FrameBufferTest, testColorOnlyHandle) {
	if (IsSkipped()) {
		GTEST_SKIP();
	}
	FrameBufferConfig cfg;
	cfg.dimension(math::Vec2i(16)).colorTexture(true).depthTexture(true).depthTextureFormat(TextureFormat::D32F);
	FrameBuffer fb;
	ASSERT_TRUE(fb.init(cfg));
	fb.bind(true);
	const Id colorOnly = fb.colorOnlyHandle();
	EXPECT_NE(InvalidId, colorOnly);
	EXPECT_NE(fb.handle(), colorOnly);
	EXPECT_EQ(colorOnly, fb.colorOnlyHandle());
	EXPECT_EQ(fb.handle(), currentFramebuffer());
	fb.unbind();
	fb.shutdown();
	ASSERT_TRUE(fb.init(cfg.depthTexture(false).depthBuffer(true).depthBufferFormat(TextureFormat::D32F)));
	EXPECT_EQ(InvalidId, fb.colorOnlyHandle());
	fb.shutdown();
}

TEST_F(FrameBufferTest, testResolveWithMultisampledDepthRenderbuffer) {
	if (IsSkipped() || supportedSamples(4) != 4) {
		GTEST_SKIP() << "4x MSAA unavailable";
	}
	FrameBufferConfig cfg;
	cfg.dimension(math::Vec2i(16)).colorTexture(true).depthBuffer(true).depthBufferFormat(TextureFormat::D32F);
	FrameBuffer src;
	FrameBuffer dst;
	ASSERT_TRUE(src.init(cfg.samples(4)));
	ASSERT_TRUE(dst.init(cfg.samples(0)));
	clearColor(math::Vec4f(0, 1, 0, 1));
	src.bind(true);
	src.unbind();
	blitFramebuffer(src.handle(), dst.handle(), ClearFlag::Color | ClearFlag::Depth, 16, 16);
	const image::ImagePtr image = dst.image("resolved");
	ASSERT_TRUE(image);
	EXPECT_EQ(color::RGBA(0, 255, 0, 255), image->colorAt(8, 8));
	src.shutdown();
	dst.shutdown();
}

TEST_F(FrameBufferTest, testSwitchDepthLayersAndReplaceAttachment) {
	if (IsSkipped()) {
		return;
	}
	util::ScopedVarChange anisotropy(cfg::RenderMaxAnisotropy, -1);
	const FrameBufferConfig cfg = defaultDepthBufferConfig(math::Vec2i(16), 4);
	FrameBuffer fb;
	FrameBuffer other;
	ASSERT_TRUE(fb.init(cfg));
	ASSERT_TRUE(other.init(cfg));
	const FrameBufferAttachment depth = FrameBufferAttachment::Depth;
	EXPECT_LE(fb.texture(depth)->config().maxAnisotropy(), 1.0f);
	fb.bind(false);
	for (int layer = 0; layer < 4; ++layer) {
		EXPECT_TRUE(fb.bindTextureAttachment(depth, layer, true));
	}
	EXPECT_TRUE(fb.bindTextureAttachment(depth, 0, false));
	EXPECT_TRUE(bindFrameBufferAttachment(fb.handle(), other.texture(depth)->handle(), depth, 2, true));
	EXPECT_TRUE(fb.bindTextureAttachment(depth, 2, true));
	EXPECT_TRUE(fb.bindTextureAttachment(depth, 0, false));
	fb.unbind();
	fb.shutdown();
	other.shutdown();
}

static void restoreColorDrawBuffers(FrameBuffer &fb) {
	const Id prev = bindFramebuffer(fb.handle());
	const FrameBufferAttachment color01[] = {FrameBufferAttachment::Color0, FrameBufferAttachment::Color1};
	drawBuffers(2, color01);
	bindFramebuffer(prev);
}

static void fillAttachment(FrameBuffer &fb, FrameBufferAttachment attachment, const math::Vec4f &color) {
	fb.bind(false);
	drawBuffers(1, &attachment);
	clearColor(color);
	clear(ClearFlag::Color);
	restoreColorDrawBuffers(fb);
	fb.unbind();
}

static FrameBufferConfig twoColorConfig(const math::Vec2i &size) {
	FrameBufferConfig cfg;
	cfg.dimension(size);
	cfg.addTextureAttachment(createDefaultTextureConfig(), FrameBufferAttachment::Color0);
	cfg.addTextureAttachment(createDefaultTextureConfig(), FrameBufferAttachment::Color1);
	return cfg;
}

TEST_F(FrameBufferTest, testSwapPreservesPreviousFrameAndEmission) {
	if (IsSkipped()) {
		return;
	}
	FrameBuffer fb;
	for (int size : {8, 16}) {
		FrameBufferConfig cfg = twoColorConfig(math::Vec2i(size));
		ASSERT_TRUE(fb.init(cfg.depthTexture(true).depthTextureFormat(TextureFormat::D32F)));
		const Id firstColorOnly = fb.colorOnlyHandle();
		const Id primary = fb.primaryColorHandle();
		ASSERT_NE(InvalidId, primary);
		ASSERT_NE(firstColorOnly, primary);
		ASSERT_NE(InvalidId, firstColorOnly);
		const Id first = fb.texture()->handle();
		const Id glow = fb.texture(FrameBufferAttachment::Color1)->handle();
		fillAttachment(fb, FrameBufferAttachment::Color0, math::Vec4f(1, 0, 0, 1));
		fb.bind(false);
		ASSERT_TRUE(fb.swapColorBuffer());
		EXPECT_NE(first, fb.texture()->handle());
		EXPECT_NE(firstColorOnly, fb.colorOnlyHandle());
		EXPECT_NE(primary, fb.primaryColorHandle());
		EXPECT_EQ(size, fb.texture()->width());
		EXPECT_EQ(glow, fb.texture(FrameBufferAttachment::Color1)->handle());
		fb.unbind();
		fillAttachment(fb, FrameBufferAttachment::Color0, math::Vec4f(0, 1, 0, 1));
		fb.bind(false);
		ASSERT_TRUE(fb.swapColorBuffer());
		fb.unbind();
		EXPECT_EQ(first, fb.texture()->handle());
		EXPECT_EQ(firstColorOnly, fb.colorOnlyHandle());
		EXPECT_EQ(primary, fb.primaryColorHandle());
		const image::ImagePtr previous = fb.image("previous");
		ASSERT_TRUE(previous);
		EXPECT_EQ(color::RGBA(255, 0, 0, 255), previous->colorAt(size - 1, size - 1));
		fb.shutdown();
	}
}

TEST_F(FrameBufferTest, testPerAttachmentClearAndUniformClear) {
	if (IsSkipped()) {
		return;
	}
	FrameBuffer fb;
	ASSERT_TRUE(fb.init(twoColorConfig(math::Vec2i(8))));
	const math::Vec4f colors[] = {math::Vec4f(1, 0, 0, 1), math::Vec4f(0, 1, 0, 1)};
	clearColor(colors[0]);
	fb.bind(true);
	clear(ClearFlag::Color, colors, 2);
	fb.unbind();
	EXPECT_EQ(colors[0], currentClearColor());
	const image::ImagePtr first = fb.image("red");
	const image::ImagePtr second = fb.image("green", FrameBufferAttachment::Color1);
	ASSERT_TRUE(first && second);
	EXPECT_EQ(color::RGBA(255, 0, 0, 255), first->colorAt(0, 0));
	EXPECT_EQ(color::RGBA(0, 255, 0, 255), second->colorAt(0, 0));
	fb.bind(false);
	clear(ClearFlag::Color, colors, 2);
	clear(ClearFlag::Color);
	fb.unbind();
	const image::ImagePtr uniform = fb.image("red", FrameBufferAttachment::Color1);
	ASSERT_TRUE(uniform);
	EXPECT_EQ(color::RGBA(255, 0, 0, 255), uniform->colorAt(0, 0));
	fb.shutdown();
}

TEST_F(FrameBufferTest, testBlitColorAttachmentDoesNotCopyColor0OntoColor1) {
	if (IsSkipped()) {
		return;
	}
	const math::Vec2i size(8, 8);
	FrameBuffer src;
	FrameBuffer dst;
	ASSERT_TRUE(src.init(twoColorConfig(size)));
	ASSERT_TRUE(dst.init(twoColorConfig(size)));

	fillAttachment(src, FrameBufferAttachment::Color0, math::Vec4f(1.0f, 0.0f, 0.0f, 1.0f));
	fillAttachment(src, FrameBufferAttachment::Color1, math::Vec4f(0.0f, 1.0f, 0.0f, 1.0f));
	fillAttachment(dst, FrameBufferAttachment::Color0, math::Vec4f(0.0f, 0.0f, 0.0f, 1.0f));
	fillAttachment(dst, FrameBufferAttachment::Color1, math::Vec4f(0.0f, 0.0f, 1.0f, 1.0f));

	blitFramebuffer(src.handle(), dst.handle(), FrameBufferAttachment::Color0, size.x, size.y);
	blitFramebuffer(src.handle(), dst.handle(), FrameBufferAttachment::Color1, size.x, size.y);
	restoreColorDrawBuffers(dst);
	restoreColorDrawBuffers(src);

	const image::ImagePtr color0 = dst.image("color0", FrameBufferAttachment::Color0);
	const image::ImagePtr color1 = dst.image("color1", FrameBufferAttachment::Color1);
	ASSERT_TRUE(color0);
	ASSERT_TRUE(color1);
	EXPECT_EQ(color::RGBA(255, 0, 0, 255), color0->colorAt(0, 0));
	EXPECT_EQ(color::RGBA(0, 255, 0, 255), color1->colorAt(0, 0));

	src.shutdown();
	dst.shutdown();
}

TEST_F(FrameBufferTest, testColorFlagBlitLeavesColor1Unchanged) {
	if (IsSkipped()) {
		return;
	}
	const math::Vec2i size(8, 8);
	FrameBuffer src;
	FrameBuffer dst;
	ASSERT_TRUE(src.init(twoColorConfig(size)));
	ASSERT_TRUE(dst.init(twoColorConfig(size)));

	fillAttachment(src, FrameBufferAttachment::Color0, math::Vec4f(1.0f, 0.0f, 0.0f, 1.0f));
	fillAttachment(src, FrameBufferAttachment::Color1, math::Vec4f(0.0f, 1.0f, 0.0f, 1.0f));
	fillAttachment(dst, FrameBufferAttachment::Color0, math::Vec4f(0.0f, 0.0f, 0.0f, 1.0f));
	fillAttachment(dst, FrameBufferAttachment::Color1, math::Vec4f(0.0f, 0.0f, 1.0f, 1.0f));

	blitFramebuffer(src.handle(), dst.handle(), ClearFlag::Color, size.x, size.y);
	restoreColorDrawBuffers(dst);
	restoreColorDrawBuffers(src);

	const image::ImagePtr color0 = dst.image("color0", FrameBufferAttachment::Color0);
	const image::ImagePtr color1 = dst.image("color1", FrameBufferAttachment::Color1);
	ASSERT_TRUE(color0);
	ASSERT_TRUE(color1);
	EXPECT_EQ(color::RGBA(255, 0, 0, 255), color0->colorAt(0, 0));
	EXPECT_EQ(color::RGBA(0, 0, 255, 255), color1->colorAt(0, 0));

	src.shutdown();
	dst.shutdown();
}

} // namespace video
