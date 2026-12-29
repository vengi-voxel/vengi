/**
 * @file
 */

#include "particle/Particle.h"
#include "app/tests/AbstractTest.h"
#include "image/Image.h"
#include "particle/ParticleRenderer.h"
#include "render/ShapeRenderer.h"
#include "util/VarUtil.h"
#include "video/Camera.h"
#include "video/Renderer.h"
#include "video/RenderStats.h"
#include "video/ScopedState.h"
#include "video/tests/AbstractGLTest.h"
#include "voxelrender/RenderContext.h"
#include "math/Vec3f.h"
#include "math/Vec4f.h"
#include "math/Vec2i.h"
#include <math.h>

namespace particle {

class ParticleTest : public app::AbstractTest {};

TEST_F(ParticleTest, testRejectsNonFiniteAttributes) {
	Particle p;
	ASSERT_TRUE(p.isValid());
	for (float *field : {&p.size, &p.rotation, &p.aspect, &p.age, &p.seed, &p.softness, &p.emission,
						 &p.position.x, &p.position.y, &p.position.z, &p.velocity.x, &p.velocity.y, &p.velocity.z,
						 &p.color.x, &p.color.y, &p.color.z, &p.color.w}) {
		const float original = *field;
		for (float invalid : {NAN, INFINITY, -INFINITY}) {
			*field = invalid;
			EXPECT_FALSE(p.isValid());
		}
		*field = original;
	}
}

TEST_F(ParticleTest, testBatchReusesSortedReferencesAndResetsDepthFlags) {
	video::Camera camera;
	camera.setSize(math::Vec2i(64));
	camera.setNearPlane(0.1f);
	camera.setFarPlane(100);
	camera.setWorldPosition(math::Vec3f(0));
	camera.lookAt(math::Vec3f(0, 0, -1));
	camera.update(0);
	core::DynamicArray<Particle> input;
	Particle p;
	p.position.z = -2;
	input.push_back(p);
	p.position.z = -5;
	input.push_back(p);
	ParticleBatch batch;
	batch.prepare(input, camera);
	ASSERT_EQ(2u, batch.size());
	EXPECT_EQ(&input[1], &batch[0]);
	EXPECT_EQ(&input[0], &batch[1]);
	EXPECT_TRUE(batch.hasSoftParticles());
	EXPECT_FALSE(batch.needsDepthAttachment());

	input[0].position.z = 1;
	input[1].softness = 0;
	batch.prepare(input, camera);
	ASSERT_EQ(1u, batch.size());
	EXPECT_FALSE(batch.hasSoftParticles());
	EXPECT_TRUE(batch.needsDepthAttachment());

	input.clear();
	batch.prepare(input, camera);
	EXPECT_EQ(0u, batch.size());
	EXPECT_FALSE(batch.hasSoftParticles());
	EXPECT_FALSE(batch.needsDepthAttachment());
}

TEST_F(ParticleTest, testAlphaSortsBackToFrontAndAdditiveUsesASeparateBatch) {
	video::Camera camera;
	camera.setSize(math::Vec2i(64));
	camera.setNearPlane(0.1f);
	camera.setFarPlane(100);
	camera.setWorldPosition(math::Vec3f(0));
	camera.lookAt(math::Vec3f(0, 0, -1));
	camera.update(0);
	core::DynamicArray<Particle> input;
	core::DynamicArray<Particle> batch;
	Particle p;
	p.position.z = -5;
	input.push_back(p);
	p.position.z = -20;
	input.push_back(p);
	p.position.z = -30;
	p.blend = Blend::Additive;
	input.push_back(p);
	p.position.z = 10;
	input.push_back(p);
	p.position.z = -10;
	p.size = NAN;
	input.push_back(p);
	prepare(input, camera, batch);
	ASSERT_EQ(3u, batch.size());
	EXPECT_EQ(-20, batch[0].position.z);
	EXPECT_EQ(-5, batch[1].position.z);
	EXPECT_EQ(Blend::Additive, batch[2].blend);
}

TEST_F(ParticleTest, testMixedCompositingModesKeepDepthOrderBeforeAdditiveParticles) {
	video::Camera camera;
	camera.setSize(math::Vec2i(64));
	camera.setNearPlane(0.1f);
	camera.setFarPlane(100);
	camera.setWorldPosition(math::Vec3f(0));
	camera.lookAt(math::Vec3f(0, 0, -1));
	camera.update(0);
	core::DynamicArray<Particle> input;
	Particle p;
	p.position.z = -5;
	p.blend = Blend::Multiply;
	input.push_back(p);
	p.position.z = -20;
	p.blend = Blend::Subtract;
	input.push_back(p);
	p.position.z = -10;
	p.blend = Blend::Opaque;
	input.push_back(p);
	p.position.z = -30;
	p.blend = Blend::Additive;
	input.push_back(p);
	p.blend = Blend::Max;
	input.push_back(p);
	p.blend = Blend::Alpha;
	p.shape = (Shape)255;
	input.push_back(p);
	core::DynamicArray<Particle> batch;
	prepare(input, camera, batch);
	ASSERT_EQ(4u, batch.size());
	EXPECT_EQ(Blend::Subtract, batch[0].blend);
	EXPECT_EQ(Blend::Opaque, batch[1].blend);
	EXPECT_EQ(Blend::Multiply, batch[2].blend);
	EXPECT_EQ(Blend::Additive, batch[3].blend);
}

class ParticleShaderTest : public video::AbstractShaderTest {};

TEST_F(ParticleTest, testCoplanarCloudsKeepStableOrderAndRespectTheParticleLimit) {
	video::Camera camera;
	camera.setSize(math::Vec2i(64));
	camera.setNearPlane(0.1f);
	camera.setFarPlane(100);
	camera.setWorldPosition(math::Vec3f(0, 0, 10));
	camera.lookAt(math::Vec3f(0));
	camera.update(0);
	core::DynamicArray<Particle> input;
	input.reserve(8300);
	core::DynamicArray<Particle> batch;
	for (size_t i = 0; i < input.capacity(); ++i) {
		Particle p;
		p.seed = (float)i;
		p.blend = i % 2 ? Blend::Additive : Blend::Alpha;
		input.push_back(p);
	}
	prepare(input, camera, batch);
	ASSERT_EQ(8192u, batch.size());
	for (size_t i = 0; i < 4096; ++i) {
		EXPECT_EQ((float)(2 * i), batch[i].seed);
		EXPECT_EQ((float)(2 * i + 1), batch[i + 4096].seed);
	}

	camera.setMode(video::CameraMode::Orthogonal);
	camera.setOrthoDepth(100.0f);
	camera.update(0);
	input[0].position.z = 15.0f;
	input[2].position.z = 10.0f;
	prepare(input, camera, batch);
	ASSERT_EQ(8192u, batch.size());
	EXPECT_EQ(4.0f, batch.front().seed);
	EXPECT_EQ(2.0f, batch[4094].seed);
	EXPECT_EQ(0.0f, batch[4095].seed);
}

TEST_P(ParticleShaderTest, testCompiles) {
	shader::ParticleShader shader;
	EXPECT_TRUE(shader.setup());
	shader.shutdown();
}

TEST_P(ParticleShaderTest, testBVHSunShader) {
	shader::ParticlebvhShader shader;
	EXPECT_TRUE(shader.setup());
	shader.shutdown();
}

VIDEO_SHADERTEST(ParticleShaderTest)

class ParticleRendererTest : public video::AbstractGLTest {
protected:
	video::FrameBuffer _target;
	ParticleRenderer _renderer;
	video::Camera _camera;
	math::Vec4f _previousClearColor{0.0f};
	bool _initialized = false;

	bool initRenderer(bool withEmission = false) {
		_previousClearColor = video::currentClearColor();
		video::FrameBufferConfig cfg;
		cfg.dimension(math::Vec2i(64)).depthTexture(true).depthTextureFormat(video::TextureFormat::D32F);
		if (withEmission) {
			cfg.addTextureAttachment(video::createDefaultTextureConfig(), video::FrameBufferAttachment::Color0);
			cfg.addTextureAttachment(video::createDefaultTextureConfig(), video::FrameBufferAttachment::Color1);
		} else {
			cfg.colorTexture(true);
		}
		if (!_target.init(cfg) || !_renderer.init()) {
			return false;
		}
		_camera.setSize(math::Vec2i(64));
		_camera.setNearPlane(0.1f);
		_camera.setFarPlane(100);
		_camera.setWorldPosition(math::Vec3f(0, 0, 10));
		_camera.lookAt(math::Vec3f(0));
		_camera.update(0);
		_initialized = true;
		return true;
	}

	void TearDown() override {
		if (_initialized) {
			video::clearColor(_previousClearColor);
			_renderer.shutdown();
			_target.shutdown();
			_initialized = false;
		}
		video::AbstractGLTest::TearDown();
	}
};

TEST_F(ParticleRendererTest, testSparkOrientationFollowsProjectedVelocity) {
	ASSERT_TRUE(initRenderer());
	video::clearColor(math::Vec4f(0));
	Particle p;
	p.shape = Shape::Spark;
	p.size = 2.0f;
	p.aspect = 0.15f;
	core::DynamicArray<Particle> particles;
	particles.push_back(p);
	const auto sample = [&](const math::Vec3f &velocity) {
		particles[0].velocity = velocity;
		_target.bind(true);
		_target.unbind();
		EXPECT_TRUE(_renderer.render(particles, _camera, _target, false, false));
		return _target.image("spark");
	};
	const image::ImagePtr x = sample({1, 0, 0});
	ASSERT_TRUE(x);
	EXPECT_GT(x->colorAt(32, 39).r, 80);
	EXPECT_EQ(0, x->colorAt(39, 32).r);
	const image::ImagePtr y = sample({0, -1, 0});
	ASSERT_TRUE(y);
	EXPECT_GT(y->colorAt(39, 32).r, 80);
	EXPECT_EQ(0, y->colorAt(32, 39).r);
	const image::ImagePtr stationary = sample({0, 0, 0});
	ASSERT_TRUE(stationary);
	EXPECT_GT(stationary->colorAt(32, 39).r, 80);
	EXPECT_EQ(0, stationary->colorAt(39, 32).r);
}

TEST_F(ParticleRendererTest, testVoxelShowsThreeShadedFacesFromAnObliqueCamera) {
	ASSERT_TRUE(initRenderer());
	_camera.setWorldPosition(math::Vec3f(6, 6, 6));
	_camera.lookAt(math::Vec3f(0));
	_camera.update(0);
	Particle cube;
	cube.shape = Shape::Voxel;
	cube.blend = Blend::Opaque;
	cube.size = 2;
	core::DynamicArray<Particle> input;
	input.push_back(cube);
	video::clearColor(math::Vec4f(0));
	_target.bind(true);
	_target.unbind();
	ASSERT_TRUE(_renderer.render(input, _camera, _target, false, false));
	const image::ImagePtr image = _target.image("voxel faces");
	ASSERT_TRUE(image);
	int top = 0, front = 0, side = 0;
	for (int y = 0; y < 64; ++y) {
		for (int x = 0; x < 64; ++x) {
			const int brightness = image->colorAt(x, y).r;
			top += brightness > 235;
			front += brightness > 195 && brightness <= 235;
			side += brightness > 150 && brightness <= 195;
		}
	}
	EXPECT_GT(top, 20);
	EXPECT_GT(front, 20);
	EXPECT_GT(side, 20);
}

TEST_F(ParticleRendererTest, testSceneLightsAffectVoxelsAndPreserveGlowingParticles) {
	ASSERT_TRUE(initRenderer());
	Particle cube;
	cube.shape = Shape::Voxel;
	cube.blend = Blend::Opaque;
	core::DynamicArray<Particle> input;
	input.push_back(cube);
	shader::ParticleData uniforms;
	alignas(16) shader::ParticleData::FragData light{};
	light.gamma = 1.0f;
	light.camerapos = math::Vec4f(_camera.eye(), 1.0f);
	light.lightdir = math::Vec3f(0, 0, 1);
	light.ambientcolor = math::Vec3f(0.1f, 0.2f, 0.3f);
	ASSERT_TRUE(uniforms.create(light));
	const voxelrender::SceneLighting lighting{&uniforms.getFragUniformBuffer(), nullptr};
	const auto sample = [&]() {
		video::clearColor(math::Vec4f(0));
		_target.bind(true);
		_target.unbind();
		EXPECT_TRUE(uniforms.update(light));
		EXPECT_TRUE(_renderer.render(input, _camera, _target, false, false, lighting));
		return _target.image("lit particle")->colorAt(32, 32);
	};
	const color::RGBA dark = sample();
	EXPECT_NEAR(26, dark.r, 2);
	EXPECT_NEAR(51, dark.g, 2);
	EXPECT_NEAR(77, dark.b, 2);
	light.sceneLightCount = 1;
	light.sceneLightData[0] = math::Vec4f(0, 0, 3, 10);
	light.sceneLightData[1] = math::Vec4f(0, 0, -1, 0.7f);
	light.sceneLightData[2] = math::Vec4f(12, 0, 0, 0.9f);
	const color::RGBA spot = sample();
	EXPECT_GT(spot.r, 200);
	EXPECT_EQ(spot.b, dark.b);
	light.sceneLightData[1].z = 1.0f;
	EXPECT_EQ(sample().r, dark.r);
	input[0].emission = 1.0f;
	EXPECT_GT(sample().r, 200);
	input[0].emission = 0.0f;
	input[0].blend = Blend::Additive;
	EXPECT_GT(sample().r, 200);
}

TEST_F(ParticleRendererTest, testCustomSpritesPreserveCornersTransparencyAndSeparateTextures) {
	ASSERT_TRUE(initRenderer());
	uint8_t pixels[8 * 8 * 4];
	for (size_t i = 0; i < lengthof(pixels); i += 4) {
		pixels[i] = 0;
		pixels[i + 1] = 255;
		pixels[i + 2] = 0;
		pixels[i + 3] = 255;
	}
	for (int y = 2; y < 6; ++y) {
		for (int x = 2; x < 6; ++x) {
			pixels[(y * 8 + x) * 4 + 3] = 0;
		}
	}
	const image::ImagePtr image = image::createEmptyImage("custom shape");
	ASSERT_TRUE(image->loadRGBA(pixels, 8, 8));
	Particle p;
	p.shape = Shape::Sprite;
	p.sprite = image;
	p.size = 2;
	core::DynamicArray<Particle> particles;
	particles.push_back(p);
	video::clearColor(math::Vec4f(0));
	_target.bind(true);
	_target.unbind();
	ASSERT_TRUE(_renderer.render(particles, _camera, _target, false, false));
	image::ImagePtr result = _target.image("sprite corners");
	ASSERT_TRUE(result);
	EXPECT_GT(result->colorAt(20, 20).g, 100);
	EXPECT_EQ(0, result->colorAt(32, 32).g);
	const uint8_t red[] = {255, 0, 0, 255};
	const image::ImagePtr redImage = image::createEmptyImage(image->name());
	ASSERT_TRUE(redImage->loadRGBA(red, 1, 1));
	p.position.x = -2;
	p.size = 1;
	particles.clear();
	particles.push_back(p);
	p.position.x = 2;
	p.sprite = redImage;
	particles.push_back(p);
	_target.bind(true);
	_target.unbind();
	ASSERT_TRUE(_renderer.render(particles, _camera, _target, false, false));
	EXPECT_EQ(2, _renderer.stats().draws);
	result = _target.image("separate sprites");
	ASSERT_TRUE(result);
	EXPECT_GT(result->colorAt(48, 32).r, 100);
	particles.clear();
	ASSERT_TRUE(_renderer.render(particles, _camera, _target, false, false));
	EXPECT_EQ(0, _renderer.stats().draws);
}

TEST_F(ParticleRendererTest, testCompositingModesProduceExpectedFramebufferColors) {
	ASSERT_TRUE(initRenderer());
	const math::Vec3f expected[] = {
		{.45f, .35f, .5f}, {.65f, .6f, .8f}, {.5f, .2f, .4f}, {.3f, .3f, .42f}, {.15f, .4f, .4f}};
	static_assert(lengthof(expected) == (int)Blend::Max, "Cover every compositing mode");
	for (int mode = 0; mode < lengthof(expected); ++mode) {
		video::clearColor(math::Vec4f(.4f, .5f, .6f, 1));
		_target.bind(true);
		_target.unbind();
		Particle p;
		p.shape = Shape::Spark;
		p.size = 2;
		p.color = math::Vec4f(.5f, .2f, .4f, .5f);
		// Opaque sprites use an alpha cutout, so use solid coverage for this mode.
		if ((Blend)mode == Blend::Opaque) {
			p.color.a = 1;
		}
		p.blend = (Blend)mode;
		core::DynamicArray<Particle> particles;
		particles.push_back(p);
		ASSERT_TRUE(_renderer.render(particles, _camera, _target, false, false));
		const image::ImagePtr result = _target.image("particle compositing");
		ASSERT_TRUE(result);
		const color::RGBA color = result->colorAt(32, 32);
		EXPECT_NEAR(expected[mode].r * 255, color.r, 4) << mode;
		EXPECT_NEAR(expected[mode].g * 255, color.g, 4) << mode;
		EXPECT_NEAR(expected[mode].b * 255, color.b, 4) << mode;
	}
}

TEST_F(ParticleRendererTest, testMixedInstancedBatchesKeepSeparateColorsAndSkipEmptyDraws) {
	ASSERT_TRUE(initRenderer());
	core::DynamicArray<Particle> input;
	Particle p;
	p.shape = Shape::Spark;
	p.position.x = -2;
	p.size = 1;
	p.color = math::Vec4f(1, 0, 0, 1);
	input.push_back(p);
	p.position.x = 2;
	p.color = math::Vec4f(0, 1, 0, 1);
	p.blend = Blend::Additive;
	input.push_back(p);
	video::clearColor(math::Vec4f(0));
	_target.bind(true);
	_target.unbind();
	ASSERT_TRUE(_renderer.render(input, _camera, _target, false, false));
	EXPECT_EQ(2, _renderer.stats().draws);
	image::ImagePtr image = _target.image("mixed particles");
	ASSERT_TRUE(image);
	int red = 0, green = 0;
	for (int y = 0; y < 64; ++y) {
		for (int x = 0; x < 64; ++x) {
			const color::RGBA color = image->colorAt(x, y);
			if (color.r > 40 && color.g == 0) {
				++red;
			}
			if (color.g > 40 && color.r == 0) {
				++green;
			}
		}
	}
	EXPECT_GT(red, 0);
	EXPECT_GT(green, 0);
	input.clear();
	ASSERT_TRUE(_renderer.render(input, _camera, _target, false, false));
	EXPECT_EQ(0, _renderer.stats().draws);
}

TEST_F(ParticleRendererTest, testCopiesDepthOnlyWhenNeeded) {
	ASSERT_TRUE(initRenderer(true));
	Particle p;
	p.shape = Shape::Spark;
	core::DynamicArray<Particle> particles;
	particles.push_back(p);
	_target.bind(true);
	const auto blits = [&]() {
		const uint64_t before = video::renderStats().blits;
		EXPECT_TRUE(_renderer.render(particles, _camera, _target, true, true));
		EXPECT_EQ(_target.handle(), video::currentFramebuffer());
		return video::renderStats().blits - before;
	};
	EXPECT_EQ(0u, blits());
	particles[0].softness = 0.0f;
	EXPECT_EQ(0u, blits());
	particles.push_back(p);
	EXPECT_EQ(1u, blits());
	particles[0] = p;
	particles[0].shape = Shape::Voxel;
	particles[0].blend = Blend::Opaque;
	EXPECT_EQ(1u, blits());
	_target.unbind();
}

TEST_F(ParticleRendererTest, testWeatherOnlyTriggersBloomForVisibleEmission) {
	ASSERT_TRUE(initRenderer(true));
	voxelrender::RenderContext context;
	ASSERT_TRUE(context.init(_target.dimension()));
	core::DynamicArray<Particle> input;
	Particle p;
	p.shape = Shape::Voxel;
	input.push_back(p);
	p.shape = Shape::Spark;
	input.push_back(p);
	p.position.z = 20;
	p.emission = 1.0f;
	input.push_back(p);

	context.beginFrame();
	context.resolveMultisampling();
	EXPECT_TRUE(_renderer.render(input, _camera, context));
	EXPECT_FALSE(context.sceneHasGlow);
	input[2].position.z = 0;
	EXPECT_TRUE(_renderer.render(input, _camera, context));
	EXPECT_TRUE(context.sceneHasGlow);
	input[2].emission = 0.0f;
	EXPECT_TRUE(_renderer.render(input, _camera, context));
	EXPECT_TRUE(context.sceneHasGlow);
	context.beginOverlays();
	context.endFrame();
	context.shutdown();
}

TEST_F(ParticleRendererTest, testSoftParticlesSampleSharedResolvedDepth) {
	if (video::supportedSamples(4) < 2) {
		GTEST_SKIP() << "MSAA unavailable";
	}
	ASSERT_TRUE(initRenderer(true));
	util::ScopedVarChange msaa(cfg::ClientMultiSampleSamples, 4);
	voxelrender::RenderContext context;
	ASSERT_TRUE(context.init(_target.dimension()));
	if (!context.enableMultisampling || !context.hasOit()) {
		context.shutdown();
		GTEST_SKIP() << "Requires multisampling and OIT";
	}

	video::clearColor(math::Vec4f(0));
	core::DynamicArray<Particle> particles;
	Particle p;
	p.shape = Shape::Voxel;
	p.blend = Blend::Opaque;
	p.color = math::Vec4f(0, 0, 0, 1);
	p.position.z = 2.0f;
	p.size = 2.0f;
	particles.push_back(p);
	context.beginFrame();
	EXPECT_TRUE(_renderer.render(particles, _camera, context.frameBuffer, true, false));
	context.resolveMultisampling();
	context.beginOverlays();
	context.endFrame();

	p.shape = Shape::Spark;
	p.blend = Blend::Alpha;
	p.color.r = 1.0f;
	p.position.z = 0.0f;
	particles[0] = p;
	const auto sample = [&]() {
		const uint64_t before = video::renderStats().blits;
		EXPECT_TRUE(_renderer.render(particles, _camera, context.displayFrameBuffer()));
		EXPECT_EQ(before, video::renderStats().blits);
		const image::ImagePtr image = context.displayFrameBuffer().image("resolved depth");
		EXPECT_TRUE(image);
		return image ? image->colorAt(32, 32).r : 0;
	};
	EXPECT_EQ(0, sample());
	// Clearing through the borrower must update the owner's depth texture.
	context.oitFrameBuffer.bind(true);
	context.oitFrameBuffer.unbind();
	EXPECT_GT(sample(), 100);
	context.shutdown();
}

TEST_F(ParticleRendererTest, testRendersColorAndEmissionAndRespectsSceneDepth) {
	ASSERT_TRUE(initRenderer(true));
	core::DynamicArray<Particle> particles;
	Particle p;
	p.position = math::Vec3f(0);
	p.color = math::Vec4f(1, 0, 0, 1);
	p.size = 2;
	p.shape = Shape::Spark;
	p.emission = 1;
	particles.push_back(p);
	video::clearColor(math::Vec4f(0));
	_target.bind(true);
	ASSERT_TRUE(_renderer.render(particles, _camera, _target, true, true));
	EXPECT_EQ(1, _renderer.stats().draws);
	EXPECT_EQ(1u, _renderer.stats().visible);
	_target.unbind();
	image::ImagePtr color = _target.image("particle");
	image::ImagePtr glow = _target.image("emission", video::FrameBufferAttachment::Color1);
	ASSERT_TRUE(color && glow);
	EXPECT_GT(color->colorAt(32, 32).r, 100);
	EXPECT_GT(glow->colorAt(32, 32).r, 100);
	_target.bind(true);
	render::ShapeRenderer occluder;
	ASSERT_TRUE(occluder.init());
	video::ShapeBuilder builder;
	builder.setColor(math::Vec4f(0, 0, 0, 1));
	builder.cube(math::Vec3f(-4, -4, 1), math::Vec3f(4, 4, 3));
	const int mesh = occluder.create(builder);
	video::ScopedState depthTest(video::State::DepthTest, true);
	video::ScopedState depthMask(video::State::DepthMask, true);
	ASSERT_TRUE(occluder.render(mesh, _camera));
	ASSERT_TRUE(_renderer.render(particles, _camera, _target));
	_target.unbind();
	color = _target.image("occluded");
	EXPECT_EQ(0, color->colorAt(32, 32).r);

	// Place the spark halfway through its fade in front of the cube.
	particles[0].position.z = 3.25f;
	particles[0].softness = 0.5f;
	const auto sample = [&]() {
		_target.bind(true);
		EXPECT_TRUE(occluder.render(mesh, _camera));
		EXPECT_TRUE(_renderer.render(particles, _camera, _target));
		_target.unbind();
		return _target.image("soft fade")->colorAt(32, 32).r;
	};
	const uint8_t faded = sample();
	EXPECT_GT(faded, 80);
	EXPECT_LT(faded, 160);
	// A hard particle behind the cube forces the depth copy.
	p.softness = 0.0f;
	particles.push_back(p);
	EXPECT_EQ(faded, sample());
	occluder.shutdown();
}

} // namespace particle
