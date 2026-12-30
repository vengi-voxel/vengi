/**
 * @file
 */

#include "app/tests/AbstractTest.h"
#include "core/ConfigVar.h"
#include "image/Image.h"
#include "video/Shader.h"
#include "video/ShaderStorageBuffer.h"
#include "video/Renderer.h"
#include "video/TextureConfig.h"
#include "video/Texture.h"
#include "video/Buffer.h"
#include "video/UploadRing.h"
#include "video/tests/AbstractGLTest.h"
#ifdef USE_VK_RENDERER
#include "video/vk/VkMapping.h"
#include "video/vk/VkMemoryRanges.h"
#include "math/Vec4f.h"
#include "math/Vec3f.h"
#endif

namespace video {

class RendererTest : public app::AbstractTest {};

class RendererStreamingTest : public AbstractGLTest {};

TEST_F(RendererStreamingTest, testTimerQueryReuse) {
	Id timer = createTimerQuery();
	if (timer == InvalidId) {
		GTEST_SKIP() << "GPU timestamps unavailable";
	}
	uint64_t total = 0;
	for (int i = 0; i < 3; ++i) {
		startFrame(_window, _ctx);
		ASSERT_TRUE(beginTimerQuery(timer));
		EXPECT_FALSE(beginTimerQuery(timer));
		clear(ClearFlag::Color);
		endTimerQuery();
		if (isVulkanRenderer()) {
			EXPECT_FALSE(timerQueryAvailable(timer));
		}
		endFrame(_window);
		const uint64_t elapsed = timerQueryResult(timer);
		total += elapsed;
		EXPECT_TRUE(timerQueryAvailable(timer));
		EXPECT_EQ(elapsed, timerQueryResult(timer));
	}
	EXPECT_GT(total, 0u);
	deleteTimerQuery(timer);
	EXPECT_EQ(InvalidId, timer);
	EXPECT_FALSE(timerQueryAvailable(timer));
}

TEST_F(RendererStreamingTest, testTextureUploadAndReadback) {
	const uint8_t input[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
	Texture texture(createDefaultTextureConfig());
	texture.upload(TextureFormat::RGBA, 2, 2, input);
	uint8_t *pixels = texture.data();
	ASSERT_NE(nullptr, pixels);
	EXPECT_EQ(0, core_memcmp(input, pixels, sizeof(input)));
	core_free(pixels);

	texture.upload(TextureFormat::RGB, 2, 2, input);
	pixels = texture.data();
	ASSERT_NE(nullptr, pixels);
	EXPECT_EQ(0, core_memcmp(input, pixels, 2 * 2 * 3));
	core_free(pixels);
}

TEST_F(RendererTest, testSupportedSamplesRespectsMissingLevels) {
	RenderState state;
	state.limits[core::enumVal(Limit::MaxSamples)] = 8;
	state.sampleCounts = 1u | 4u | 8u;
	EXPECT_EQ(0, state.supportedSamples(0));
	EXPECT_EQ(0, state.supportedSamples(2));
	EXPECT_EQ(4, state.supportedSamples(7));
	EXPECT_EQ(8, state.supportedSamples(16));
	state.sampleCounts = 0;
	EXPECT_EQ(0, state.supportedSamples(4));
}

#ifdef USE_VK_RENDERER
TEST_F(RendererStreamingTest, testVulkanRecreateAfterDeviceLossAndLateUpload) {
	if (!isVulkanRenderer()) {
		GTEST_SKIP() << "Requires Vulkan";
	}
	startFrame(_window, _ctx);
	rendererState().deviceLost = true;
	EXPECT_EQ(nullptr, getVulkanCommandBuffer());
	waitDeviceIdle();
	destroyContext(_ctx);
	_ctx = createContext(_window);
	ASSERT_NE(nullptr, _ctx);
	ASSERT_TRUE(video::init(640, 480, 1.0f));
	ASSERT_FALSE(rendererState().deviceLost);

	TextureConfig config = createDefaultTextureConfig();
	config.type(TextureType::Texture3D).format(TextureFormat::R32U).filter(TextureFilter::Nearest);
	Texture texture(config);
	const uint32_t words[8] = {};
	texture.upload(2, 2, (const uint8_t *)words, 2);
	startFrame(_window, _ctx);
	const TextureRegion3D region{{0, 0, 0}, {1, 1, 1}};
	ASSERT_TRUE(texture.uploadRegions(&region, 1, words, 1));
	EXPECT_EQ(nullptr, getVulkanCommandBuffer());
	nextSubpass();
	EXPECT_NE(nullptr, getVulkanCommandBuffer());
	endFrame(_window);
	waitDeviceIdle();
	EXPECT_FALSE(rendererState().deviceLost);
}

TEST_F(RendererStreamingTest, testVulkanBufferHandlesSurviveGrowthAndRemoval) {
	if (!isVulkanRenderer()) {
		GTEST_SKIP() << "Requires Vulkan handle lookup";
	}
	Id vao = genVertexArray();
	Id ids[65];
	genBuffers(lengthof(ids), ids);
	const uint32_t value = 1234;
	const BufferType type = BufferType::ShaderStorageBuffer;
	bufferData(ids[64], type, BufferMode::Stream, &value, sizeof(value));
	const Id stale = ids[0];
	deleteBuffer(ids[0]);
	ids[0] = genBuffer();
	EXPECT_NE(stale, ids[0]);
	EXPECT_EQ(nullptr, mapBuffer(stale, type, AccessMode::Read));
	EXPECT_EQ(nullptr, mapBuffer(vao, type, AccessMode::Read));
	const uint32_t *data = (const uint32_t *)mapBuffer(ids[64], type, AccessMode::Read);
	ASSERT_NE(nullptr, data);
	EXPECT_EQ(value, *data);
	EXPECT_TRUE(unmapBuffer(ids[64], type));
	deleteBuffers(lengthof(ids), ids);
	deleteVertexArray(vao);
}

TEST_F(RendererTest, testVulkanPresentModeFollowsVSync) {
	const VkPresentModeKHR modes[] = {VK_PRESENT_MODE_FIFO_KHR, VK_PRESENT_MODE_MAILBOX_KHR, VK_PRESENT_MODE_IMMEDIATE_KHR};
	EXPECT_EQ(VK_PRESENT_MODE_FIFO_KHR, _priv::choosePresentMode(true, modes, 3));
	EXPECT_EQ(VK_PRESENT_MODE_IMMEDIATE_KHR, _priv::choosePresentMode(false, modes, 3));
	EXPECT_EQ(VK_PRESENT_MODE_MAILBOX_KHR, _priv::choosePresentMode(false, modes, 2));
	EXPECT_EQ(VK_PRESENT_MODE_FIFO_KHR, _priv::choosePresentMode(false, modes, 1));
}

TEST_F(RendererTest, testVulkanSlabReusesAlignedRanges) {
	_priv::VkMemoryRanges ranges;
	ranges.reset(1024);
	_priv::VkMemoryRange first, second, third, reuse;
	ASSERT_TRUE(ranges.allocate(100, 1, first));
	ASSERT_TRUE(ranges.allocate(256, 256, second));
	EXPECT_EQ(256u, second.offset);
	ASSERT_TRUE(ranges.allocate(512, 512, third));
	EXPECT_FALSE(ranges.allocate(256, 1, reuse));

	ranges.release(second);
	ASSERT_TRUE(ranges.allocate(400, 16, reuse));
	EXPECT_EQ(112u, reuse.offset);
	ranges.release(first);
	ranges.release(third);
	ranges.release(reuse);
	EXPECT_TRUE(ranges.allFree(1024));
	ASSERT_TRUE(ranges.allocate(1024, 256, reuse));
	EXPECT_EQ(0u, reuse.offset);
}
#endif

TEST_F(RendererStreamingTest, SelectsReadOnlyBackendAtStartup) {
	const core::VarPtr renderer = core::getVar(cfg::RenderBackend);
	ASSERT_TRUE(renderer);
	EXPECT_TRUE(renderer->isReadOnly());

#if defined(USE_GL_RENDERER) && defined(USE_VK_RENDERER)
	EXPECT_EQ(renderer->strVal() == "vulkan", isVulkanRenderer());
#endif
	EXPECT_EQ(isVulkanRenderer(), (SDL_GetWindowFlags(_window) & SDL_WINDOW_VULKAN) != 0);
	EXPECT_EQ(isVulkanRenderer(), Shader::vulkan);
	EXPECT_FALSE(renderer->setVal(isVulkanRenderer() ? "opengl" : "vulkan"));
}

TEST_F(RendererStreamingTest, testLineAndPointState) {
	if (isVulkanRenderer()) {
		GTEST_SKIP() << "Requires an OpenGL context";
	}
	enable(State::MultiSample);
	enable(State::LineSmooth);
	lineWidth(1.0f);
	pointSize(2.0f);
	clear(ClearFlag::Color);
	EXPECT_FALSE(checkError(false));
	disable(State::LineSmooth);
	disable(State::MultiSample);
	clear(ClearFlag::Color);
	EXPECT_FALSE(checkError(false));
}

TEST_F(RendererStreamingTest, testTextureWithOptionalSamplerParameters) {
	if (isVulkanRenderer()) {
		GTEST_SKIP() << "Requires an OpenGL context";
	}
	TextureConfig config = createDefaultTextureConfig();
	config.wrapS(TextureWrap::ClampToBorder);
	config.wrapT(TextureWrap::ClampToBorder);
	config.borderColor(math::Vec4f(0.0f));
	config.lodBias(0.5f);
	const TexturePtr texture = createTexture(config, 8, 8);
	ASSERT_TRUE(texture);
	EXPECT_FALSE(checkError(false));
}

TEST_F(RendererStreamingTest, testCreateTextureFromImageRetainsImagePtr) {
	const uint8_t pixel[] = {255, 0, 0, 255};
	const image::ImagePtr image = image::createEmptyImage("retained-image");
	ASSERT_TRUE(image->loadRGBA(pixel, 1, 1));
	const TexturePtr texture = createTextureFromImage(image);
	ASSERT_TRUE(texture);
	EXPECT_EQ(image, texture->image());
	texture->shutdown();
	EXPECT_FALSE(texture->image());
}

TEST_F(RendererStreamingTest, testDynamicUploadsPreserveContentsWhenResizingAndOrphaning) {
	Buffer buffer;
	const int index = buffer.create();
	ASSERT_GE(index, 0);
	buffer.setMode(index, BufferMode::Stream);
	alignas(16) uint32_t payload[16];
	for (int pass = 0; pass < 4; ++pass) {
		const size_t words = pass == 0 ? 4 : (pass == 1 ? 16 : 8);
		for (size_t word = 0; word < words; ++word) {
			payload[word] = (uint32_t)(pass * 100 + word);
		}
		ASSERT_TRUE(buffer.update(index, payload, words * sizeof(uint32_t), pass == 3));
		const uint32_t *data =
			(const uint32_t *)mapBuffer(buffer.bufferHandle(index), BufferType::ArrayBuffer, AccessMode::Read);
		ASSERT_NE(nullptr, data);
		for (size_t word = 0; word < words; ++word) {
			EXPECT_EQ(payload[word], data[word]);
		}
		ASSERT_TRUE(unmapBuffer(buffer.bufferHandle(index), BufferType::ArrayBuffer));
	}
	buffer.shutdown();
}

TEST_F(RendererStreamingTest, EmptyInitialDataStillAllocatesWritableStorage) {
	Buffer buffer;
	const int index = buffer.create(nullptr, 16);
	ASSERT_GE(index, 0);
	auto *data = (uint32_t *)mapBuffer(buffer.bufferHandle(index), BufferType::ArrayBuffer, AccessMode::Write);
	ASSERT_NE(nullptr, data);
	data[0] = 1741;
	data[3] = 2701;
	ASSERT_TRUE(unmapBuffer(buffer.bufferHandle(index), BufferType::ArrayBuffer));
	data = (uint32_t *)mapBuffer(buffer.bufferHandle(index), BufferType::ArrayBuffer, AccessMode::Read);
	ASSERT_NE(nullptr, data);
	EXPECT_EQ(1741u, data[0]);
	EXPECT_EQ(2701u, data[3]);
	ASSERT_TRUE(unmapBuffer(buffer.bufferHandle(index), BufferType::ArrayBuffer));
	buffer.shutdown();
}

TEST_F(RendererStreamingTest, testIndexedBufferBindingsAreIndependent) {
	if (!hasFeature(Feature::ShaderStorageBufferObject)) {
		GTEST_SKIP() << "Shader storage buffers unavailable";
	}
	Id uniform = genBuffer();
	Id storage = genBuffer();
	bufferData(uniform, BufferType::UniformBuffer, BufferMode::Dynamic, nullptr, 16u);
	bufferData(storage, BufferType::ShaderStorageBuffer, BufferMode::Dynamic, nullptr, 16u);
	EXPECT_TRUE(bindBufferBase(BufferType::UniformBuffer, uniform, 3));
	EXPECT_TRUE(bindBufferBase(BufferType::ShaderStorageBuffer, storage, 3));
	EXPECT_TRUE(bindBufferBase(BufferType::UniformBuffer, uniform, 0));
	EXPECT_FALSE(bindBufferBase(BufferType::UniformBuffer, uniform, 3));
	EXPECT_FALSE(bindBufferBase(BufferType::ShaderStorageBuffer, storage, 3));
	EXPECT_TRUE(bindBufferBase(BufferType::UniformBuffer, InvalidId, 3));
	EXPECT_FALSE(bindBufferBase(BufferType::UniformBuffer, uniform, 0));
	EXPECT_TRUE(bindBufferBase(BufferType::UniformBuffer, InvalidId, 0));
	EXPECT_TRUE(bindBufferBase(BufferType::ShaderStorageBuffer, InvalidId, 3));
	deleteBuffer(storage);
	deleteBuffer(uniform);
}

TEST_F(RendererStreamingTest, testDeletingBuffersClearsIndexedBindings) {
	if (!hasFeature(Feature::ShaderStorageBufferObject)) {
		GTEST_SKIP() << "Shader storage buffers unavailable";
	}
	Id ids[2];
	genBuffers(lengthof(ids), ids);
	bufferData(ids[0], BufferType::UniformBuffer, BufferMode::Dynamic, nullptr, 16u);
	bufferData(ids[1], BufferType::ShaderStorageBuffer, BufferMode::Dynamic, nullptr, 16u);
	EXPECT_TRUE(bindBufferBase(BufferType::UniformBuffer, ids[0], 3));
	EXPECT_TRUE(bindBufferBase(BufferType::ShaderStorageBuffer, ids[1], 3));
	EXPECT_TRUE(bindBufferBase(BufferType::ShaderStorageBuffer, ids[1], 1));
	deleteBuffers(1, &ids[1]);
	EXPECT_FALSE(bindBufferBase(BufferType::ShaderStorageBuffer, InvalidId, 3));
	EXPECT_FALSE(bindBufferBase(BufferType::ShaderStorageBuffer, InvalidId, 1));
	EXPECT_FALSE(bindBufferBase(BufferType::UniformBuffer, ids[0], 3));
	deleteBuffers(1, &ids[0]);
	EXPECT_FALSE(bindBufferBase(BufferType::UniformBuffer, InvalidId, 3));
}

TEST_F(RendererStreamingTest, testDrawStreamPreservesPartialUpdatesAfterResize) {
	if (!hasFeature(Feature::ShaderStorageBufferObject)) {
		GTEST_SKIP() << "Shader storage buffers unavailable";
	}
	ShaderStorageBuffer buffer(BufferMode::Stream);
	const uint32_t values[] = {11, 22, 33, 44};
	ASSERT_TRUE(buffer.create(values, sizeof(values[0])));
	const Id handle = buffer.handle();
	ASSERT_TRUE(buffer.update(values, sizeof(values)));
	EXPECT_EQ(handle, buffer.handle());
	ASSERT_TRUE(buffer.update(sizeof(uint32_t), &values[2], sizeof(uint32_t)));
	uint32_t *data = (uint32_t *)buffer.map(AccessMode::ReadWrite);
	ASSERT_NE(nullptr, data);
	EXPECT_EQ(11u, data[0]);
	EXPECT_EQ(33u, data[1]);
	EXPECT_EQ(44u, data[3]);
	data[2] = 77;
	buffer.unmap();
	data = (uint32_t *)buffer.map(AccessMode::Read);
	ASSERT_NE(nullptr, data);
	EXPECT_EQ(77u, data[2]);
	buffer.unmap();
	buffer.shutdown();
}

TEST_F(RendererStreamingTest, CompletionFencesCanBeQueriedAndReleased) {
	Fence fence = createFence();
	if (!fence)
		GTEST_SKIP() << "Completion fences unavailable";
	video::finish();
	EXPECT_TRUE(fenceSignaled(fence));
	deleteFence(fence);
	EXPECT_EQ(nullptr, fence);
	EXPECT_TRUE(fenceSignaled(nullptr));
}

TEST_F(RendererStreamingTest, QueuedUploadsPreserveEveryFrameAcrossRingReuseAndOrphaning) {
	if (!uploadRingEnabled() && !isVulkanRenderer())
		GTEST_SKIP() << "Persistent upload ring unavailable";
	constexpr int frames = 12, words = 65536;
	alignas(16) uint32_t payload[words];
	for (bool orphaning : {false, true}) {
		Buffer source;
		const int index = source.create();
		source.setMode(index, BufferMode::Stream);
		ASSERT_TRUE(source.update(index, nullptr, sizeof(payload), orphaning));
		Id snapshots[frames];
		for (int frame = 0; frame < frames; ++frame) {
			for (int word = 0; word < words; ++word)
				payload[word] = (uint32_t)(frame * words + word);
			uploadRingBeginFrame();
			ASSERT_TRUE(source.update(index, payload, sizeof(payload), orphaning));
			snapshots[frame] = genBuffer();
			bufferData(snapshots[frame], BufferType::ArrayBuffer, BufferMode::Static, nullptr, sizeof(payload));
			ASSERT_TRUE(copyBufferSubData(source.bufferHandle(index), 0, snapshots[frame], 0, sizeof(payload)));
			uploadRingEndFrame();
		}
		video::finish();
		for (int frame = 0; frame < frames; ++frame) {
			const auto *data = (const uint32_t *)mapBuffer(snapshots[frame], BufferType::ArrayBuffer, AccessMode::Read);
			ASSERT_NE(nullptr, data);
			for (int word = 0; word < words; word += 17)
				EXPECT_EQ((uint32_t)(frame * words + word), data[word]);
			ASSERT_TRUE(unmapBuffer(snapshots[frame], BufferType::ArrayBuffer));
			deleteBuffer(snapshots[frame]);
		}
		source.shutdown();
	}
}

TEST_F(RendererTest, testMapType) {
	ASSERT_EQ(DataType::Float, mapType<decltype(math::Vec3f::x)>());
}

TEST_F(RendererTest, testMapTypeStructOffset) {
	struct Buf {
		unsigned char c;
		int8_t b;
		uint8_t ub;
		int32_t i;
		uint32_t ui;
		int16_t s;
		uint16_t us;
	};
	ASSERT_EQ(DataType::UnsignedByte, mapType<decltype(Buf::c)>());
	ASSERT_EQ(DataType::Byte, mapType<decltype(Buf::b)>());
	ASSERT_EQ(DataType::UnsignedByte, mapType<decltype(Buf::ub)>());
	ASSERT_EQ(DataType::Int, mapType<decltype(Buf::i)>());
	ASSERT_EQ(DataType::UnsignedInt, mapType<decltype(Buf::ui)>());
	ASSERT_EQ(DataType::Short, mapType<decltype(Buf::s)>());
	ASSERT_EQ(DataType::UnsignedShort, mapType<decltype(Buf::us)>());
}

TEST_F(RendererTest, testFramebufferUvUIncreasesLeftToRight) {
	const math::Vec4f &uv = framebufferUV();
	EXPECT_LT(uv.x, uv.z);
}

TEST_F(RendererTest, testFramebufferUvYFlippedWhenClipOriginLowerLeft) {
	const math::Vec4f &uv = framebufferUV();
	if (clipOriginLowerLeft()) {
		EXPECT_GT(uv.y, uv.w);
	} else {
		EXPECT_LT(uv.y, uv.w);
	}
}

TEST_F(RendererTest, testIntegerTextureFormat) {
	EXPECT_TRUE(isIntegerTextureFormat(TextureFormat::R8U));
	EXPECT_TRUE(isIntegerTextureFormat(TextureFormat::R16U));
	EXPECT_TRUE(isIntegerTextureFormat(TextureFormat::R32U));
	EXPECT_TRUE(isIntegerTextureFormat(TextureFormat::RG16U));
	EXPECT_FALSE(isIntegerTextureFormat(TextureFormat::RGBA));
	EXPECT_FALSE(isIntegerTextureFormat(TextureFormat::RGBA16F));
}

TEST_F(RendererTest, testIntegerTextureConfigForcesNearest) {
	TextureConfig cfg;
	cfg.filter(TextureFilter::Linear);
	cfg.format(TextureFormat::R8U);
	EXPECT_EQ(TextureFilter::Nearest, cfg.filterMag());
	EXPECT_EQ(TextureFilter::Nearest, cfg.filterMin());
	EXPECT_FLOAT_EQ(0.0f, cfg.maxAnisotropy());

	cfg.filter(TextureFilter::LinearMipmapLinear);
	EXPECT_EQ(TextureFilter::Nearest, cfg.filterMag());
	EXPECT_EQ(TextureFilter::Nearest, cfg.filterMin());

	cfg.maxAnisotropy(16.0f);
	EXPECT_FLOAT_EQ(0.0f, cfg.maxAnisotropy());
}

TEST_F(RendererStreamingTest, testAABBAccelerationStructureLifecycle) {
	if (!hasFeature(Feature::RayQuery)) {
		GTEST_SKIP() << "Feature::RayQuery unavailable on this Vulkan device";
	}
	const AccelerationStructureAABB aabbs[2] = {
		{0.0f, 0.0f, 0.0f, 8.0f, 8.0f, 8.0f},
		{16.0f, 0.0f, 0.0f, 24.0f, 8.0f, 8.0f},
	};
	Id as = createAABBAccelerationStructure(aabbs, 2u);
	ASSERT_NE(InvalidId, as);
	EXPECT_TRUE(bindAccelerationStructure(as, 8u));
	EXPECT_FALSE(bindAccelerationStructure(as, 8u));
	EXPECT_TRUE(bindAccelerationStructure(InvalidId, 8u));
	deleteAccelerationStructure(as);
	EXPECT_EQ(InvalidId, as);
	EXPECT_EQ(InvalidId, createAABBAccelerationStructure(nullptr, 0u));
}

} // namespace video
