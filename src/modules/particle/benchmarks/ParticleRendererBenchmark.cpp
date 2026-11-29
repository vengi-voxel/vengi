/**
 * @file
 * GPU completion is included so buffer hazards cannot hide in an asynchronous queue.
 */

#include "app/benchmark/AbstractBenchmark.h"
#include "particle/ParticleRenderer.h"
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
BENCHMARK_MAIN();
