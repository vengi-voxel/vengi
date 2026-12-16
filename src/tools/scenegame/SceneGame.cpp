/**
 * @file
 */

#include "color/ColorUtil.h"
#include "core/ConfigVar.h"
#include "core/Log.h"
#include "core/StringUtil.h"
#include "core/TimeProvider.h"
#include "io/Filesystem.h"
#include "io/FilesystemArchive.h"
#include "network/Network.h"
#include "particle/ParticleRenderer.h"
#include "particle/ParticleSystem.h"
#include "scenegraph/SceneGraphNodeData.h"
#include "sceneruntime/SceneRuntime.h"
#include "sceneruntime/SceneScriptHud.h"
#include "sceneui/SceneNetworkMenu.h"
#include "sceneui/SceneTouch.h"
#include "sceneui/SceneThumbnails.h"
#include "sceneui/SceneUI.h"
#include "sound/SoundManager.h"
#include "ui/IMGUIApp.h"
#include "ui/IMGUIEx.h"
#include "ui/ScopedStyle.h"
#include "video/ScopedState.h"
#include "voxelformat/FormatConfig.h"
#include "voxelformat/VolumeFormat.h"
#include "voxelrender/RenderContext.h"
#include "voxelrender/SceneGraphRenderer.h"

#undef SDL_MAIN_HANDLED
#include <SDL3/SDL_main.h>

/**
 * @brief Standalone vengi scene launcher
 */
class SceneGame : public ui::IMGUIApp {
private:
	static constexpr const char *WindowName = "Scene Player###app";
	using Super = ui::IMGUIApp;
	scenegraph::SceneGraph _scene;
	scenegraph::SceneRuntime _runtime;
	sceneui::SceneNetworkMenu _networkMenu;
	sceneui::SceneThumbnails _thumbnails;
	voxel::MeshStatePtr _mesh = core::make_shared<voxel::MeshState>();
	voxelrender::SceneGraphRenderer _renderer;
	voxelrender::RenderContext _target;
	video::Camera _camera;
	sound::SoundManager _sound;
	core::DynamicArray<sound::SoundHandle> _voices;
	particle::ParticleSystem _particles;
	particle::ParticleRenderer _particleRenderer;
	sceneui::GameCameraState _cameraState;
	sceneui::SceneTouch _touch;
	math::Vec4f _gameCanvas{0.0f};
	bool _rendererReady = false;

	bool configureNetwork() {
		const bool host = hasArg("--host");
		const bool connect = hasArg("--connect");
		if (!host && !connect) {
			return true;
		}
		if (host && connect) {
			Log::error("Choose either --host or --connect");
			return false;
		}
		if (!network::isNetworkSupported()) {
			Log::error("Scene networking is unavailable on this platform");
			return false;
		}
		core::String address = getArgVal("--bind", "127.0.0.1");
		core::String port = getArgVal("--host");
		if (connect) {
			const core::String endpoint = getArgVal("--connect");
			const size_t separator = endpoint.rfind(':');
			if (separator == core::String::npos || separator == 0) {
				Log::error("Expected --connect address:port");
				return false;
			}
			address = endpoint.substr(0, separator);
			port = endpoint.substr(separator + 1);
		}
		const int portValue = port.size() <= 5 && core::string::isInteger(port) ? port.toInt() : 0;
		if (portValue < 1 || portValue > UINT16_MAX) {
			Log::error("Expected a TCP port in [1, 65535]");
			return false;
		}
		if (!_networkMenu.open(_runtime, host, address, (uint16_t)portValue)) {
			Log::error("Could not start scene networking: %s", _networkMenu.error().c_str());
			return false;
		}
		return true;
	}

	void collectMouse(const math::Vec4f &canvas) {
		scenegraph::SceneScriptInput &input = _runtime.input();
		const ImGuiIO &io = ImGui::GetIO();
		if (io.AppFocusLost || io.MouseSource != ImGuiMouseSource_Mouse) {
			input.clearMouse();
			return;
		}
		const ImVec2 min(canvas.x, canvas.y);
		const ImVec2 max(canvas.x + canvas.z, canvas.y + canvas.w);
		input.mouseInViewport = ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(min, max);
		input.hasViewportRay =
			input.mouseInViewport && _camera.mouseRay(canvas, {io.MousePos.x, io.MousePos.y}, input.viewportRay);
		input.mousePosition = {io.MousePos.x - canvas.x, io.MousePos.y - canvas.y};

		constexpr uint8_t mouseButtons[] = {SDL_BUTTON_LEFT, SDL_BUTTON_RIGHT, SDL_BUTTON_MIDDLE, SDL_BUTTON_X1,
											SDL_BUTTON_X2};
		for (int i = 0; i < lengthof(mouseButtons); ++i) {
			const uint32_t mask = SDL_BUTTON_MASK(mouseButtons[i]);
			if (input.mouseInViewport && ImGui::IsMouseClicked(i)) {
				input.mousePressed |= mask;
				input.mouseButtons |= mask;
			}
			if ((input.mouseButtons & mask) && !ImGui::IsMouseDown(i)) {
				input.mouseButtons &= ~mask;
				if (ImGui::IsMouseReleased(i)) {
					input.mouseReleased |= mask;
				}
			}
		}
	}

	void updateEffects() {
		_sound.update(nowSeconds());
		for (size_t i = _voices.size(); i > 0; --i) {
			const sound::SoundHandle voice = _voices[i - 1];
			if (!_sound.isSoundPlaying(voice)) {
				_sound.freeSound(voice);
				_voices.erase(i - 1);
			}
		}
		for (const scenegraph::SceneScriptEvent &event : _runtime.events()) {
			if (!_scene.hasNode(event.nodeId)) {
				continue;
			}
			if (event.type == scenegraph::SceneScriptEvent::Type::EmitParticles) {
				if (!_particles.running()) {
					_particles.start(_scene);
				}
				_particles.emit(event.nodeId);
			} else if (_voices.size() < 32) {
				const scenegraph::SceneGraphNodeData *audio = scenegraph::toDataNode(&_scene.node(event.nodeId));
				if (!audio || !audio->blobData()) {
					continue;
				}
				const scenegraph::SceneGraphNodeBlobData &blob = audio->blobData();
				const sound::SoundHandle voice = _sound.loadSound(blob->data(), blob->size(), true);
				if (_sound.playSound(voice, audio->audioVolume(), audio->audioPitch())) {
					_voices.push_back(voice);
				} else {
					_sound.freeSound(voice);
				}
			}
		}
		if (_particles.running()) {
			_particles.update(deltaFrameSeconds(), false);
		}
	}

	void drawHud(const math::Vec4f &canvas) const {
		const scenegraph::SceneScriptHud &hud = _runtime.hud();
		const math::Vec2f origin(canvas.x, canvas.y);
		const math::Vec2f scale = math::Vec2f(canvas.z, canvas.w) / math::Vec2f(_camera.size());
		ImDrawList *drawList = ImGui::GetWindowDrawList();
		const ImU32 color = ImGui::GetColorU32(ImGuiCol_Text);
		const ImU32 contrast = ImGui::GetColorU32(ImGuiCol_WindowBg);
		drawList->PushClipRect({canvas.x, canvas.y}, {canvas.x + canvas.z, canvas.y + canvas.w}, true);
		for (const scenegraph::SceneScriptHud::WorldLine &line : hud.worldLines) {
			math::Vec2i from, to;
			if (_camera.worldSegmentToScreen(line.from, line.to, from, to)) {
				const math::Vec2f a = origin + math::Vec2f(from) * scale;
				const math::Vec2f b = origin + math::Vec2f(to) * scale;
				drawList->AddLine({a.x, a.y}, {b.x, b.y}, contrast, 4.0f);
				drawList->AddLine({a.x, a.y}, {b.x, b.y}, color, 2.0f);
			}
		}
		for (const scenegraph::SceneScriptHud::Text &label : hud.texts) {
			const math::Vec2f position = origin + label.position;
			drawList->AddText({position.x + 1.0f, position.y + 1.0f}, contrast, label.text.c_str());
			drawList->AddText({position.x, position.y}, color, label.text.c_str());
		}
		drawList->PopClipRect();
	}

	bool drawScene(const math::Vec2i &size, const math::Vec4f &canvas) {
		_runtime.input().uiSize = {canvas.z, canvas.w};
		const math::Vec2f scale = math::Vec2f(size) / math::max(math::Vec2f(1.0f), math::Vec2f(windowDimension()));
		const auto pixelSize = [&scale](const math::Vec4f &view) {
			return math::max(math::Vec2i(1), math::Vec2i(math::Vec2f(view.z, view.w) * scale));
		};
		const math::Vec4f previous = sceneui::gameViewport(_runtime, canvas);
		const bool firstCameraFrame = !_cameraState.initialized;
		const int previousTarget = _runtime.hud().cameraTarget;
		if (sceneui::updateGameCamera(_camera, _cameraState, _scene, 0, previousTarget,
									  pixelSize(previous))) {
			sceneui::navigateGameCamera(_camera, previous);
			_touch.navigate(_camera);
			_camera.update(0.0);
		}
		if (ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)) {
			_runtime.input().clearControls();
			_touch.cancel();
		} else if (!_touch.collect(_runtime.input(), _camera, previous)) {
			collectMouse(previous);
		}
		if (!_runtime.tick(_scene, deltaFrameSeconds(), nowSeconds())) {
			return false;
		}
		if (_runtime.hud().leaveGame) {
			requestQuit();
			return true;
		}
		const math::Vec4f view = sceneui::gameViewport(_runtime, canvas);
		_gameCanvas = view;
		const math::Vec2i pixels = pixelSize(view);
		if (_target.frameBuffer.dimension() != pixels && !_target.resize(pixels)) {
			return false;
		}
		for (const auto *change : _runtime.changes()) {
			if (change->value.volume.isValid() && _scene.hasNode(change->key)) {
				_renderer.scheduleRegionExtraction(_mesh, _scene.node(change->key).uuid(), change->value.volume);
			}
		}
		_scene.updateTransforms();
		const int target = _runtime.hud().cameraTarget;
		if (pixels != _camera.size() || previousTarget != target) {
			if (firstCameraFrame) {
				_cameraState.initialized = false;
			}
			sceneui::updateGameCamera(_camera, _cameraState, _scene, 0, target, pixels);
		}
		updateEffects();

		video::ScopedState depth(video::State::DepthTest, true);
		video::clearColor(color::Clear());
		_target.enableBloom = core::getVar(cfg::ClientBloom)->boolVal();
		_target.beginFrame();
		_renderer.update(_mesh);
		_renderer.render(_mesh, _target, _camera);
		_target.resolveMultisampling();
		if (!_particles.particles().empty() && _particleRenderer.init() &&
			_particleRenderer.render(_particles.particles(), _camera, _target.displayFrameBuffer())) {
			_target.sceneHasGlow |= _particleRenderer.stats().visible > 0;
		}
		_target.applyBloom();
		_target.beginOverlays();
		_target.endFrame();

		const video::FrameBuffer &display = _target.displayFrameBuffer();
		const video::TexturePtr &texture = display.texture(video::FrameBufferAttachment::Color0);
		const math::Vec4f &uv = display.uv();
		ImGui::SetCursorScreenPos({view.x, view.y});
		ImGui::Image(texture->handle(), ImVec2(view.z, view.w), {uv.x, uv.y}, {uv.z, uv.w});
		drawHud(view);
		sceneui::render(_runtime, _scene, _thumbnails, {canvas.x, canvas.y}, {canvas.z, canvas.w}, &_networkMenu);
		return true;
	}

public:
	SceneGame(const io::FilesystemPtr &filesystem, const core::TimeProviderPtr &timeProvider)
		: Super(filesystem, timeProvider), _renderer(timeProvider) {
		init(ORGANISATION, "scenegame");
		_showConsole = false;
		_showTestEngine = false;
		_persistUISettings = false;
	}

	app::AppState onConstruct() override {
		const app::AppState state = Super::onConstruct();
		registerArg("--scene")
			.setDescription("VENGI scene to run, including its embedded Lua script")
			.addFlag(ARGUMENT_FLAG_FILE);
		registerArg("--host").setDescription("Host the scene over TCP on the given port");
		registerArg("--bind").setDescription("IPv4 address for --host").setDefaultValue("127.0.0.1");
		registerArg("--connect").setDescription("Connect this scene to address:port over TCP");
		voxelformat::FormatConfig::init();
		_renderer.construct();
		_mesh->construct();
		_sound.construct();
		return state;
	}

	app::AppState onInit() override {
		const app::AppState state = Super::onInit();
		if (state != app::AppState::Running) {
			return state;
		}
		core::String path = getArgVal("--scene");
		if (path.empty() && _argc == 2 && _argv[1][0] != '-') {
			path = _argv[1];
		}
		if (!core::string::endsWith(path, ".vengi", true)) {
			Log::error("Expected a VENGI scene. Use vengi-scenegame --scene path/to/scene.vengi");
			return app::AppState::InitFailure;
		}
		io::FileDescription file;
		file.set(path);
		voxelformat::LoadContext loadContext;
		if (!voxelformat::loadFormat(file, io::openFilesystemArchive(filesystem()), _scene, loadContext)) {
			Log::error("Could not load scene '%s'", path.c_str());
			return app::AppState::InitFailure;
		}
		if (!configureNetwork()) {
			return app::AppState::InitFailure;
		}
		if (!_mesh->init()) {
			return app::AppState::InitFailure;
		}
		_rendererReady = true;
		if (!_renderer.init(_mesh->hasNormals()) || !_target.init(frameBufferDimension())) {
			return app::AppState::InitFailure;
		}
		_sound.init();
		_target.sceneGraph = &_scene;
		_target.renderMode = voxelrender::RenderMode::Scene;
		_target.onlyModels = true;
		_target.gameView = true;
		_target.markLocked = false;
		_target.shadowSceneLight = true;
		const scenegraph::SceneGraphNode &root = _scene.root();
		const core::String ambient = root.property(scenegraph::PropAmbientColor);
		const math::Vec3f rgb(
			color::fromRGBA(color::fromHex(ambient.empty() ? scenegraph::DefaultAmbientColor : ambient.c_str())));
		const core::String intensity = root.property(scenegraph::PropAmbientIntensity);
		const float strength = intensity.empty() ? 1.0f : intensity.toFloat();
		_renderer.setAmbientColor(color::linearToSrgb(
			color::srgbToLinear(rgb) * (math::isfinite(strength) ? math::clamp(strength, 0.0f, 1.0f) : 1.0f)));
		_scene.physics().setEnabled(true);
		_runtime.setScriptEnabled(_scene, true);
		setRelativeMouseMode(false);
		return state;
	}

	bool handleSDLEvent(SDL_Event &event) override {
		scenegraph::SceneScriptInput &input = _runtime.input();
		if (event.type == SDL_EVENT_KEY_DOWN) {
			if (event.key.key == SDLK_ESCAPE && !_runtime.hud().customGameMenu) {
				requestQuit();
				return false;
			}
			input.keys.insert(event.key.key);
			input.modifiers = event.key.mod;
		} else if (event.type == SDL_EVENT_KEY_UP) {
			input.keys.remove(event.key.key);
			input.modifiers = event.key.mod;
		} else if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST || event.type == SDL_EVENT_WINDOW_HIDDEN ||
				   event.type == SDL_EVENT_WILL_ENTER_BACKGROUND) {
			input.clear();
			_touch.cancel();
		} else if (event.type == SDL_EVENT_FINGER_DOWN || event.type == SDL_EVENT_FINGER_MOTION ||
				   event.type == SDL_EVENT_FINGER_UP || event.type == SDL_EVENT_FINGER_CANCELED) {
			_touch.handle(event.tfinger, _gameCanvas, WindowName);
		}
		return Super::handleSDLEvent(event);
	}

	void onRenderUI() override {
		const ImGuiViewport &viewport = *ImGui::GetMainViewport();
		ImGui::SetNextWindowPos(viewport.WorkPos);
		ImGui::SetNextWindowSize(viewport.WorkSize);
		ui::ScopedStyle style;
		style.setWindowPadding(ImVec2());
		style.setWindowBorderSize(0.0f);
		const ImGuiWindowFlags flags =
			ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings |
			(network::isNetworkSupported() && !_runtime.hud().customGameMenu ? ImGuiWindowFlags_MenuBar : 0);
		if (ImGui::Begin(WindowName, nullptr, flags)) {
			if (ImGui::BeginMenuBar()) {
				_networkMenu.render(_runtime);
				ImGui::EndMenuBar();
			}
			const ImVec2 origin = ImGui::GetCursorScreenPos();
			const ImVec2 available = ImGui::GetContentRegionAvail();
			const math::Vec2i size = frameBufferDimension();
			if (size.x > 0 && size.y > 0 && available.x > 0 && available.y > 0) {
				const math::Vec4f canvas(origin.x, origin.y, available.x, available.y);
				if (!drawScene(size, canvas)) {
					_exitCode = 1;
					requestQuit();
				}
			}
		}
		ImGui::End();
	}

	app::AppState onCleanup() override {
		_thumbnails.clear();
		_networkMenu.reset(_runtime);
		_runtime.reset();
		_particles.stop();
		_particleRenderer.shutdown();
		_sound.shutdown();
		if (_rendererReady) {
			_renderer.clear(_mesh);
			_renderer.shutdown();
		}
		(void)_mesh->shutdown();
		_target.shutdown();
		return Super::onCleanup();
	}
};

int main(int argc, char *argv[]) {
	const io::FilesystemPtr filesystem = core::make_shared<io::Filesystem>();
	const core::TimeProviderPtr timeProvider = core::make_shared<core::TimeProvider>();
	const core::SharedPtr<SceneGame> app = core::make_shared<SceneGame>(filesystem, timeProvider);
	return app->startMainLoop(argc, argv);
}
