/**
 * @file
 * GPU completion is included so buffer hazards cannot hide in an asynchronous queue.
 */

#include "app/benchmark/AbstractBenchmark.h"
#include "particle/ParticleRenderer.h"
#include "particle/ParticleSystem.h"
#include "render/CanvasRenderer.h"
#include "video/Camera.h"
#include "video/UploadRing.h"
#include "video/benchmark/AbstractGLBenchmark.h"
#include "math/Vec3f.h"
#include "math/Vec2i.h"

class ParticleRendererBenchmark : public video::AbstractGLBenchmark {};

BENCHMARK_DEFINE_F(ParticleRendererBenchmark, MixedBatches)(benchmark::State &state) {
	if (!ready()) {
		state.SkipWithError("A working GPU context is required");
		return;
	}
	particle::ParticleRenderer renderer;
	video::FrameBuffer target;
	video::FrameBufferConfig cfg;
	cfg.dimension(math::Vec2i(640, 480)).depthTexture(true).depthTextureFormat(video::TextureFormat::D32F);
	cfg.addTextureAttachment(video::createDefaultTextureConfig(), video::FrameBufferAttachment::Color0);
	cfg.addTextureAttachment(video::createDefaultTextureConfig(), video::FrameBufferAttachment::Color1);
	if (!target.init(cfg) || !renderer.init()) {
		renderer.shutdown();
		target.shutdown();
		state.SkipWithError("Renderer initialization failed");
		return;
	}
	video::Camera camera;
	camera.setSize(math::Vec2i(640, 480));
	camera.setNearPlane(0.1f);
	camera.setFarPlane(100);
	camera.setWorldPosition(math::Vec3f(0, 0, 10));
	camera.lookAt(math::Vec3f(0));
	camera.update(0);
	core::DynamicArray<particle::Particle> particles;
	for (int i = 0; i < state.range(0); ++i) {
		particle::Particle p;
		p.position = math::Vec3f((i % 32 - 16) * 0.15f, (i / 32 % 32 - 16) * 0.15f, 0);
		p.size = 0.08f;
		p.blend = i % 2 ? particle::Blend::Additive : particle::Blend::Alpha;
		particles.push_back(p);
	}
	for (auto _ : state) {
		video::uploadRingBeginFrame();
		target.bind(true);
		target.unbind();
		renderer.render(particles, camera, target, true, state.range(1) != 0);
		video::uploadRingEndFrame();
		video::finish();
	}
	state.counters["draws"] = renderer.stats().draws;
	state.counters["particles"] = renderer.stats().visible;
	renderer.shutdown();
	target.shutdown();
}

BENCHMARK_REGISTER_F(ParticleRendererBenchmark, MixedBatches)
	->Args({256, 0})
	->Args({256, 1})
	->Args({2048, 1})
	->UseRealTime();

class ParticlePreparationBenchmark : public app::AbstractBenchmark {};

BENCHMARK_DEFINE_F(ParticlePreparationBenchmark, Coplanar)(benchmark::State &state) {
	video::Camera camera;
	camera.setSize(math::Vec2i(640, 480));
	camera.setNearPlane(0.1f);
	camera.setFarPlane(100);
	camera.setWorldPosition(math::Vec3f(0, 0, 10));
	camera.lookAt(math::Vec3f(0));
	camera.update(0);
	core::DynamicArray<particle::Particle> particles, batch;
	for (int i = 0; i < state.range(0); ++i) {
		particle::Particle p;
		p.blend = i % 2 ? particle::Blend::Alpha : particle::Blend::Additive;
		particles.push_back(p);
	}
	for (auto _ : state) {
		particle::prepare(particles, camera, batch);
		benchmark::DoNotOptimize(batch.data());
	}
}

BENCHMARK_REGISTER_F(ParticlePreparationBenchmark, Coplanar)->Arg(256)->Arg(2048)->Arg(8192);

BENCHMARK_DEFINE_F(ParticleRendererBenchmark, NativeHud)(benchmark::State &state) {
	if (!ready()) {
		state.SkipWithError("A working GPU context is required");
		return;
	}
	render::CanvasRenderer canvas;
	if (!canvas.init()) {
		state.SkipWithError("Canvas initialization failed");
		return;
	}
	for (auto _ : state) {
		video::uploadRingBeginFrame();
		video::beginFrameStats();
		canvas.begin({640, 480});
		for (int i = 0; i < state.range(0); ++i) {
			const float x = (i % 8) * 78.0f, y = (i / 8) * 38.0f;
			canvas.rect({x, y, 74, 34}, {.1f, .2f, .2f, 1}, 5);
			canvas.text({x + 5, y + 8}, "DEFENSE", {1, 1, 1, 1}, 14);
		}
		canvas.render();
		state.counters["draws"] = video::renderStats().drawCalls;
		video::endFrameStats();
		video::uploadRingEndFrame();
		video::finish();
	}
	canvas.shutdown();
}
BENCHMARK_REGISTER_F(ParticleRendererBenchmark, NativeHud)->Arg(24)->Arg(64)->UseRealTime();

namespace {

// Snow uses slow voxel flakes. Rain uses streaks with a quarter of the lifetime
// and four times the birth rate, keeping both populations at 240 * density.
struct Weather {
	scenegraph::SceneGraph scene;
	particle::ParticleSystem system;
	video::Camera camera;

	bool init(bool rain, int density) {
		using Param = scenegraph::SceneGraphNodeParticleEmitter::Parameter;
		scenegraph::SceneGraphNodeParticleEmitter emitter;
		emitter.setAutoEmit(true);
		emitter.setRate(60.0f);
		emitter.setCount((float)(density * (rain ? 4 : 1)));
		emitter.setLife((rain ? 60.5f : 240.5f) / 60.0f);
		emitter.setParameter(Param::LifeVariation, 0.0f);
		emitter.setParameter(Param::Distribution, 3.0f);
		emitter.setParameter(Param::Radius, 24.0f);
		emitter.setDirection({0, -1, 0});
		emitter.setTranslation({0, 12, 0});
		emitter.setParameter(Param::Speed, rain ? 25.0f : 6.5f);
		emitter.setParameter(Param::SpeedVariation, 0.12f);
		emitter.setParameter(Param::Gravity, rain ? 4.0f : 0.5f);
		emitter.setParameter(Param::Drag, rain ? 0.0f : 0.1f);
		emitter.setParameter(Param::Spread, rain ? 3.0f : 22.0f);
		emitter.setParameter(Param::Size, rain ? 0.55f : 0.16f);
		emitter.setParameter(Param::Aspect, rain ? 0.1f : 1.0f);
		emitter.setParameter(Param::Emission, 0.0f);
		emitter.setShape((int)(rain ? particle::Shape::Spark : particle::Shape::Voxel));
		emitter.setParameter(Param::Blend, (float)particle::Blend::Alpha);
		for (Param color : {Param::Red, Param::RedMid, Param::RedEnd, Param::Green, Param::GreenMid,
							Param::GreenEnd, Param::Blue, Param::BlueMid, Param::BlueEnd}) {
			emitter.setParameter(color, 1.0f);
		}
		scene.emplace(core::move(emitter));
		scene.updateTransforms();
		camera.setSize({1280, 720});
		camera.setNearPlane(0.1f);
		camera.setFarPlane(150.0f);
		camera.setWorldPosition({0, 0, 50});
		camera.lookAt(math::Vec3f(0));
		camera.update(0);
		if (!system.start(scene)) {
			return false;
		}
		// Prime beyond a full lifetime to include births and expirations in every frame.
		for (int i = 0; i < 245; ++i) {
			if (!system.update(particle::ParticleSystem::FixedTimeStep)) {
				return false;
			}
		}
		return system.particles().size() == (size_t)density * 240;
	}
};

} // namespace

BENCHMARK_DEFINE_F(ParticlePreparationBenchmark, WeatherUpdate)(benchmark::State &state) {
	Weather weather;
	if (!weather.init(state.range(0) != 0, (int)state.range(1))) {
		state.SkipWithError("Weather emitter failed to reach steady state");
		return;
	}
	for (auto _ : state) {
		if (!weather.system.update(particle::ParticleSystem::FixedTimeStep * state.range(2))) {
			state.SkipWithError("Weather simulation failed");
			break;
		}
		benchmark::DoNotOptimize(weather.system.particles().data());
	}
	state.counters["particles"] = weather.system.particles().size();
}

BENCHMARK_REGISTER_F(ParticlePreparationBenchmark, WeatherUpdate)->ArgNames({"rain", "density", "ticks"})
	->Args({0, 4, 1})->Args({1, 4, 1})->Args({0, 16, 1})->Args({1, 16, 1})->Args({0, 16, 4})->Args({1, 16, 4});

BENCHMARK_DEFINE_F(ParticlePreparationBenchmark, WeatherPrepare)(benchmark::State &state) {
	Weather weather;
	if (!weather.init(state.range(0) != 0, (int)state.range(1))) {
		state.SkipWithError("Weather emitter failed to reach steady state");
		return;
	}
	core::DynamicArray<particle::Particle> batch;
	for (auto _ : state) {
		particle::prepare(weather.system.particles(), weather.camera, batch);
		benchmark::DoNotOptimize(batch.data());
	}
	state.counters["visible"] = batch.size();
}

BENCHMARK_REGISTER_F(ParticlePreparationBenchmark, WeatherPrepare)->ArgNames({"rain", "density"})
	->Args({0, 4})->Args({1, 4})->Args({0, 16})->Args({1, 16});

BENCHMARK_DEFINE_F(ParticleRendererBenchmark, WeatherRender)(benchmark::State &state) {
	if (!ready()) {
		state.SkipWithError("A working GPU context is required");
		return;
	}
	Weather weather;
	if (!weather.init(state.range(0) != 0, (int)state.range(1))) {
		state.SkipWithError("Weather emitter failed to reach steady state");
		return;
	}
	particle::ParticleRenderer renderer;
	video::FrameBuffer target;
	video::FrameBufferConfig cfg;
	cfg.dimension({1280, 720}).depthTexture(true).depthTextureFormat(video::TextureFormat::D32F);
	cfg.addTextureAttachment(video::createDefaultTextureConfig(), video::FrameBufferAttachment::Color0);
	cfg.addTextureAttachment(video::createDefaultTextureConfig(), video::FrameBufferAttachment::Color1);
	if (!target.init(cfg) || !renderer.init()) {
		renderer.shutdown();
		target.shutdown();
		state.SkipWithError("Renderer initialization failed");
		return;
	}
	for (auto _ : state) {
		video::uploadRingBeginFrame();
		target.bind(true);
		target.unbind();
		const bool ok = renderer.render(weather.system.particles(), weather.camera, target, true, state.range(2) != 0);
		video::uploadRingEndFrame();
		video::finish();
		if (!ok) {
			state.SkipWithError("Weather rendering failed");
			break;
		}
	}
	state.counters["draws"] = renderer.stats().draws;
	state.counters["particles"] = renderer.stats().visible;
	renderer.shutdown();
	target.shutdown();
}

BENCHMARK_REGISTER_F(ParticleRendererBenchmark, WeatherRender)->ArgNames({"rain", "density", "soft"})
	->Args({0, 4, 1})->Args({1, 4, 1})
	->Args({0, 16, 0})->Args({1, 16, 0})
	->Args({0, 16, 1})->Args({1, 16, 1})
	->UseRealTime();

BENCHMARK_MAIN();
