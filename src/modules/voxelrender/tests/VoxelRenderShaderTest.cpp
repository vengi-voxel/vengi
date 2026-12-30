/**
 * @file
 */

#include "video/tests/AbstractGLTest.h"
#include "video/Buffer.h"
#include "video/FrameBuffer.h"
#include "video/FrameBufferConfig.h"
#include "video/ScopedState.h"
#include "video/ShaderStorageBuffer.h"
#include "image/Image.h"
#include "math/Vec2f.h"
#include "math/Vec3f.h"
#include "ShadowmapData.h"
#include "BuildviewShader.h"
#include "BvhShader.h"
#include "BvhoitShader.h"
#include "BvhpagesShader.h"
#include "BvhpageshadowShader.h"
#include "BvhshadowShader.h"
#include "VoxelShader.h"
#include "VoxeldepthShader.h"
#include "VoxelnormShader.h"
#include "VoxeloitShader.h"
#include "VoxelnormoitShader.h"
#include "OitShader.h"
#include "ShadowmapShader.h"

namespace voxelrender {

class VoxelRenderShaderTest : public video::AbstractShaderTest {
};

TEST_P(VoxelRenderShaderTest, testBVHShaders) {
	shader::BvhShader shader;
	EXPECT_TRUE(shader.setup());
	shader.shutdown();
	shader::BvhshadowShader depth;
	EXPECT_TRUE(depth.setup());
	depth.shutdown();
	shader::BvhoitShader oit;
	EXPECT_TRUE(oit.setup());
	oit.shutdown();
	if (video::hasFeature(video::Feature::FragmentStorage)) {
		shader::BvhpagesShader pages;
		EXPECT_TRUE(pages.setup());
		pages.shutdown();
		shader::BvhpageshadowShader shadow;
		EXPECT_TRUE(shadow.setup());
		shadow.shutdown();
	}
}

TEST_P(VoxelRenderShaderTest, testBuildviewShader) {
	shader::BuildviewShader shader;
	EXPECT_TRUE(shader.setup());
	shader.shutdown();
}

TEST_P(VoxelRenderShaderTest, testVoxelShader) {
	shader::VoxelShader shader;
	EXPECT_TRUE(shader.setup());
	shader.shutdown();
}

TEST_P(VoxelRenderShaderTest, testVoxelDepthShader) {
	shader::VoxeldepthShader shader;
	EXPECT_TRUE(shader.setup());
	shader.shutdown();
}

TEST_P(VoxelRenderShaderTest, testVoxelNormShader) {
	shader::VoxelnormShader shader;
	EXPECT_TRUE(shader.setup());
	shader.shutdown();
}

TEST_P(VoxelRenderShaderTest, testVoxelOitShader) {
	shader::VoxeloitShader shader;
	EXPECT_TRUE(shader.setup());
	shader.shutdown();
}

TEST_P(VoxelRenderShaderTest, testVoxelNormOitShader) {
	shader::VoxelnormoitShader shader;
	EXPECT_TRUE(shader.setup());
	shader.shutdown();
}

TEST_P(VoxelRenderShaderTest, testOitShader) {
	shader::OitShader shader;
	EXPECT_TRUE(shader.setup());
	shader.shutdown();
}

class DescriptorBindingTest : public video::AbstractGLTest {};

TEST_F(DescriptorBindingTest, testBufferSnapshotsInvalidateOnWritesAndRebinds) {
	if (!video::isVulkanRenderer()) {
		GTEST_SKIP() << "Requires Vulkan descriptors";
	}
	setShaderVars(video::ShaderVarState{});
	shader::ShadowmapShader shader;
	ASSERT_TRUE(shader.setup());
	video::Buffer quad;
	const int positions = quad.createFullscreenQuad3d();
	ASSERT_TRUE(quad.addAttribute(shader.getPosAttribute(positions, &math::Vec3f::x)));
	alignas(16) shader::ShadowmapData::BlockData block{};
	block.model = block.lightviewprojection = math::Mat4f::identity();
	shader::ShadowmapData uniforms;
	shader::ShadowmapData other;
	ASSERT_TRUE(uniforms.create(block));
	ASSERT_TRUE(other.create(block));
	video::ShaderStorageBuffer instances(video::BufferMode::Stream);
	ASSERT_TRUE(instances.create(&block, sizeof(block)));
	video::FrameBuffer depth;
	ASSERT_TRUE(depth.init(video::defaultDepthBufferConfig(math::Vec2i(16), 2)));
	depth.bind(true);
	{
		video::ScopedShader program(shader);
		video::ScopedBuffer buffer(quad);
		ASSERT_TRUE(buffer.success());
		ASSERT_TRUE(shader.setBlock(uniforms));
		ASSERT_TRUE(instances.bind(3));
		const auto draw = []() {
			video::drawArrays(video::Primitive::Triangles, 6);
			return video::renderStats().descriptorBinds;
		};
		const uint64_t binds = draw();
		ASSERT_GT(binds, 0u);
		EXPECT_EQ(binds, draw());
		block.model[3].x = 0.5f;
		ASSERT_TRUE(uniforms.update(block));
		EXPECT_EQ(binds + 1, draw());
		ASSERT_TRUE(instances.update(0, &block, sizeof(block)));
		EXPECT_EQ(binds + 2, draw());
		ASSERT_TRUE(shader.setBlock(other));
		EXPECT_EQ(binds + 3, draw());
		EXPECT_EQ(binds + 3, draw());
	}
	depth.unbind();
	depth.shutdown();
	instances.shutdown();
	other.shutdown();
	uniforms.shutdown();
	quad.shutdown();
	shader.shutdown();
}

TEST_F(DescriptorBindingTest, testOnlyUsedSamplerChangesRebindDescriptors) {
	if (!video::isVulkanRenderer()) {
		GTEST_SKIP() << "Requires Vulkan descriptors";
	}
	setShaderVars(video::ShaderVarState{});
	shader::OitShader shader;
	ASSERT_TRUE(shader.setup());
	video::Buffer quad;
	const int positions = quad.createFullscreenQuad();
	const int texcoords = quad.createFullscreenTextureBufferForFramebuffer();
	ASSERT_TRUE(quad.addAttribute(shader.getPosAttribute(positions, &math::Vec2f::x)));
	ASSERT_TRUE(quad.addAttribute(shader.getTexcoordAttribute(texcoords, &math::Vec2f::x)));

	video::FrameBufferConfig cfg;
	cfg.dimension(math::Vec2i(16)).colorTexture(true);
	video::FrameBuffer red, green, target;
	ASSERT_TRUE(red.init(cfg));
	ASSERT_TRUE(green.init(cfg));
	ASSERT_TRUE(target.init(cfg));
	video::clearColor(math::Vec4f(1, 0, 0, 1));
	red.bind(true);
	red.unbind();
	video::clearColor(math::Vec4f(0, 1, 0, 1));
	green.bind(true);
	green.unbind();
	video::clearColor(math::Vec4f(0));
	target.bind(true);
	{
		video::ScopedShader program(shader);
		video::ScopedBuffer buffer(quad);
		ASSERT_TRUE(buffer.success());
		video::ScopedState blend(video::State::Blend, false);
		video::ScopedState cull(video::State::CullFace, false);
		ASSERT_TRUE(video::bindTexture(video::TextureUnit::Zero, red));
		ASSERT_TRUE(video::bindTexture(video::TextureUnit::One, red));
		video::drawArrays(video::Primitive::Triangles, 6);
		const uint64_t binds = video::renderStats().descriptorBinds;
		ASSERT_GT(binds, 0u);
		ASSERT_TRUE(video::bindTexture(video::TextureUnit::Nine, green));
		video::drawArrays(video::Primitive::Triangles, 6);
		EXPECT_EQ(binds, video::renderStats().descriptorBinds);
		ASSERT_TRUE(video::bindTexture(video::TextureUnit::Zero, green));
		video::drawArrays(video::Primitive::Triangles, 6);
		EXPECT_EQ(binds + 1, video::renderStats().descriptorBinds);
	}
	target.unbind();
	const image::ImagePtr result = target.image("changed sampler");
	ASSERT_TRUE(result);
	EXPECT_EQ(255, result->colorAt(8, 8).g);
	target.shutdown();
	green.shutdown();
	red.shutdown();
	quad.shutdown();
	shader.shutdown();
}

TEST_P(VoxelRenderShaderTest, testShadowmapShader) {
	for (bool instanced : {false, true}) {
		shader::ShadowmapShader shader;
		if (instanced) {
			shader.addDefine("USEDRAWPARAMETERS", "1");
		}
		EXPECT_TRUE(shader.setup());
		shader.shutdown();
	}
}

VIDEO_SHADERTEST(VoxelRenderShaderTest)

}
