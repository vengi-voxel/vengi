/**
 * @file
 * Deterministic GPU particle showcase, including a depth occluder and all preset families.
 */
#include "testcore/TestApp.h"
#include "testcore/TestAppMain.h"
#include "render/CanvasRenderer.h"
#include "particle/ParticleRenderer.h"
#include "render/ShapeRenderer.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNodeParticleEmitter.h"
#include "particle/ParticleSystem.h"
#include "video/Camera.h"
#include "video/ScopedState.h"
#include "voxelrender/RenderContext.h"
#include "math/Vec2f.h"
#include "math/Vec3f.h"
#include "math/Vec4f.h"
#include "math/Vec2i.h"

class TestParticle : public TestApp {
	scenegraph::SceneGraph _scene;
	particle::ParticleSystem _runtime;
	render::CanvasRenderer _canvas;
	particle::ParticleRenderer _particles;
	shader::ParticleData _lights;
	render::ShapeRenderer _shapes;
	voxelrender::RenderContext _context;
	video::Camera _camera;
	image::ImagePtr _sprite;
	int _floor = -1;

public:
	TestParticle(const io::FilesystemPtr &fs, const core::TimeProviderPtr &time) : TestApp(fs, time) {
		init(ORGANISATION, "testparticle");
		setCameraMotion(false);
		setRenderPlane(false);
		setRenderAxis(false);
#ifdef IMGUI_ENABLE_TEST_ENGINE
		_showTestEngine = false;
#endif
		_windowWidth = 1200;
		_windowHeight = 800;
	}

	app::AppState onInit() override {
		app::AppState state = TestApp::onInit();
		if (state != app::AppState::Running) {
			return state;
		}
		if (!_particles.init() || !_shapes.init() || !_canvas.init() || !_context.init(math::Vec2i(1200, 700))) {
			return app::AppState::InitFailure;
		}
		alignas(16) shader::ParticleData::FragData light{};
		light.gamma = 1.0f;
		light.camerapos = math::Vec4f(55, 40, 78, 1);
		light.lightdir = math::Vec3f(0, 1, 0);
		light.ambientcolor = math::Vec3f(0.28f);
		light.sceneLightCount = 2;
		for (int i = 0; i < 2; ++i) {
			light.sceneLightData[i * 3] = math::Vec4f(i == 0 ? -13 : 13, 30, 14, 22);
			light.sceneLightData[i * 3 + 1] = math::Vec4f(0, 0, 0, -1);
			light.sceneLightData[i * 3 + 2] = i == 0 ? math::Vec4f(450, 180, 40, 0) : math::Vec4f(40, 220, 450, 0);
		}
		if (!_lights.create(light)) {
			return app::AppState::InitFailure;
		}
		video::ShapeBuilder builder;
		// Keep the explosion's shockwave clear of the floor and preserve the depth occluder.
		constexpr float groundY = -5.0f;
		builder.setColor(math::Vec4f(.13f, .18f, .20f, 1));
		builder.cube(math::Vec3f(-60, groundY - 1.0f, -30), math::Vec3f(60, groundY, 30));
		builder.setColor(math::Vec4f(.2f, .25f, .27f, 1));
		builder.cube(math::Vec3f(-3, groundY, -2), math::Vec3f(3, 8, 2));
		_floor = _shapes.create(builder);
		_sprite = image::createEmptyImage("Particle sprite sample");
		if (!_sprite->load(16, 16, [](int x, int y, color::RGBA &rgba) {
				const int radius = math::abs(x * 2 - 15) + math::abs(y * 2 - 15);
				rgba = color::RGBA(255, 215, 125, radius >= 8 && radius <= 14 ? 255 : 0);
			})) {
			return app::AppState::InitFailure;
		}
		const char *presets[] = {"explosion", "repair", "smoke", "sparks"};
		const math::Vec3f positions[] = {{-24, 4, 0}, {0, 4, 0}, {24, 4, 0}, {0, 8, 0}};
		int emitter = 0;
		for (int i = 0; i < 4; ++i) {
			scenegraph::SceneGraphNodeParticleEmitter node;
			scenegraph::SceneGraphNodeParticleEmitter::Settings presetSettings;
			scenegraph::SceneGraphNodeParticleEmitter::builtinPresetSettings(presets[i], presetSettings);
			node.applySettings(presetSettings);
			node.setAutoEmit(true);
			node.setTranslation(i == 0 ? positions[i] : positions[i] - positions[0]);
			const int id = _scene.emplace(core::move(node), emitter);
			if (i == 0) {
				emitter = id;
			}
		}
		_scene.updateTransforms();
		if (!_runtime.start(_scene) || !_runtime.emit(emitter)) {
			return app::AppState::InitFailure;
		}
		for (int i = 0; i < 18; ++i) {
			_runtime.update(particle::ParticleSystem::FixedTimeStep, false);
		}
		return state;
	}

	void doRender() override {
		const math::Vec2i size = windowDimension() - math::Vec2i(0, 100);
		_context.resize(size);
		_camera.setSize(size);
		_camera.setWorldPosition(math::Vec3f(55, 40, 78));
		_camera.lookAt(math::Vec3f(0, 4, 0));
		_camera.update(0);
		const video::FrameBuffer &target = _context.displayFrameBuffer();
		{
			video::ScopedState depth(video::State::DepthTest, true);
			video::ScopedState mask(video::State::DepthMask, true);
			_context.beginFrame();
			const video::FrameBufferAttachment attachment[] = {video::FrameBufferAttachment::Color0};
			video::drawBuffers(1, attachment);
			_shapes.render(_floor, _camera);
			_context.resolveMultisampling();
			core::DynamicArray<particle::Particle> particles = _runtime.particles();
			for (int mode = 0; mode < (int)particle::Blend::Max; ++mode) {
				particle::Particle sample;
				sample.position = math::Vec3f(-32 + mode * 16, 15, 8);
				sample.size = 3;
				sample.shape = particle::Shape::Spark;
				sample.blend = (particle::Blend)mode;
				sample.color = math::Vec4f(.4f, .75f, .8f, .8f);
				particles.push_back(sample);
			}
			particle::Particle cube;
			cube.shape = particle::Shape::Voxel;
			cube.position = math::Vec3f(-18, 23, 8);
			cube.size = 3;
			cube.color = math::Vec4f(1);
			cube.blend = particle::Blend::Opaque;
			particles.push_back(cube);
			cube.position.x = 18;
			particles.push_back(cube);
			particle::Particle sprite;
			sprite.position = math::Vec3f(0, 23, 8);
			sprite.size = 5;
			sprite.shape = particle::Shape::Sprite;
			sprite.sprite = _sprite;
			particles.push_back(sprite);
			_context.lighting = {&_lights.getFragUniformBuffer(), nullptr};
			_context.sceneHasGlow = false;
			_particles.render(particles, _camera, _context);
			_context.applyBloom();
			_context.beginOverlays();
			_context.endFrame();
		}
		_canvas.begin(math::Vec2f(windowDimension()));
		_canvas.image(math::Vec4f(0, 100, size.x, size.y), target.texture(), target.uv());
		_canvas.text(math::Vec2f(28, 20), "PARTICLE EDITOR PREVIEW", math::Vec4f(.4f, .9f, .7f, 1), 28);
		_canvas.text(math::Vec2f(28, 58),
					 "FIRE / SMOKE / SPARKS / HEALING    |    ALPHA / ADD / OPAQUE / MULTIPLY / SUBTRACT",
					 math::Vec4f(.7f, .8f, .8f, 1), 18);
		_canvas.render();
	}

	app::AppState onCleanup() override {
		_runtime.stop();
		_particles.shutdown();
		_lights.shutdown();
		_shapes.shutdown();
		_context.shutdown();
		_canvas.shutdown();
		return TestApp::onCleanup();
	}
};

TEST_APP(TestParticle)
