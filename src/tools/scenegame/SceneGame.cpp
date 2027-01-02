/**
 * @file
 */

#include "app/I18N.h"
#include "color/ColorUtil.h"
#include "core/Algorithm.h"
#include "core/ConfigVar.h"
#include "core/Log.h"
#include "core/Path.h"
#include "core/Platform.h"
#include "core/StringUtil.h"
#include "core/TimeProvider.h"
#include "core/concurrent/Concurrency.h"
#include "http/Client.h"
#include "io/MemoryArchive.h"
#include "io/Filesystem.h"
#include "io/FilesystemArchive.h"
#include "metric/MetricFacade.h"
#include "network/MessageTransport.h"
#include "network/Network.h"
#include "particle/ParticleRenderer.h"
#include "particle/ParticleSystem.h"
#include "scenegraph/SceneGraphNodeData.h"
#include "sceneruntime/AmbientSounds.h"
#include "sceneruntime/SceneRuntime.h"
#include "sceneruntime/SceneScriptHud.h"
#include "sceneui/Leaderboard.h"
#include "sceneui/SceneAIView.h"
#include "sceneui/SceneNetworkMenu.h"
#include "sceneui/SceneQuality.h"
#include "sceneui/SceneTouch.h"
#include "sceneui/SceneFog.h"
#include "sceneui/SceneUIAssets.h"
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

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>

EM_JS(int, sceneMouseLocked, (), {
	return document.pointerLockElement === Module["canvas"] ? 1 : 0;
});

EM_JS(void, sceneStartupFinished, (int success, int customMenu), {
	if (Module["onSceneReady"]) {
		Module["onSceneReady"](success, customMenu);
	}
});

EM_JS(void, sceneFrame, (int enabled, int playing, int width, int height), {
	if (Module["onSceneFrame"]) {
		Module["onSceneFrame"](enabled, playing, width, height);
	}
});

// Uploaded and externally hosted scenes must not run with the player site's session.
EM_JS(int, sceneHttpAllowed, (const char *source), {
	return location.origin != "null" && UTF8ToString(source).startsWith(location.origin + "/");
});

EM_JS(int, sceneMetricsConsent, (), {
	const consent = Module["sceneMetricsEnabled"];
	return typeof consent === "boolean" ? Number(consent) : -1;
});

EM_JS(void, sceneQuit, (), {
	if (Module["onSceneQuit"]) {
		Module["onSceneQuit"]();
	}
});
#else
static constexpr int sceneMetricsConsent() {
	return -1;
}
#endif

#ifdef SDL_PLATFORM_IOS
#define SDL_MAIN_USE_CALLBACKS 1
#endif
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
	sceneui::SceneQuality _quality;
	core::VarPtr _qualityMode;
	bool _raycastRequested = false;
	sceneui::SceneAIView _aiView;
	core::ScopedPtr<network::MessageTransport> _aiClient;
	bool _showAI = false;
	bool _waiting = false;
	sceneui::SceneUIAssets _sceneAssets;
	sceneui::SceneFog _fog;
	voxel::MeshStatePtr _mesh = core::make_shared<voxel::MeshState>();
	voxelrender::SceneGraphRenderer _renderer;
	voxelrender::RenderContext _target;
	video::Camera _camera;
	sound::SoundManager _sound;
	scenegraph::AmbientSounds _ambientSounds;
	core::DynamicArray<sound::SoundHandle> _voices;
	particle::ParticleSystem _particles;
	particle::ParticleRenderer _particleRenderer;
	sceneui::GameCameraState _cameraState;
	sceneui::SceneTouch _touch;
	math::Vec4f _gameCanvas{0.0f};
	math::Vec4f _clearColor{0.0f};
	bool _rendererReady = false;
	bool _webStartup = core::isWebPlatform();
	core::String _sceneName;
	double _nextMetric = 0.0;
	sceneui::MetricsSettings _metrics;
	sceneui::Leaderboard _leaderboard;
	bool _metricsRunning = false;
	bool _loadReported = false;
	core::String _mapPrefix;
	scenegraph::SceneScriptMap _map;
	scenegraph::SceneGraph _staged;
	http::Client _mapClient;
	http::RequestId _mapRequest = 0;

	void readMap(const core::String &path, const io::ArchivePtr &archive) {
		voxelformat::LoadContext ctx;
		if (!voxelformat::loadVengi(path, archive, _staged, ctx) || _staged.nodeSize() != 2) {
			return;
		}
		const scenegraph::SceneGraphNode *model = _staged.firstModelNode();
		if (!model || !model->isModelNode() || !model->volume() || model->region().voxels() > 16 * 1024 * 1024 ||
			model->property("map_id") != _map.key || model->property("layout").empty() ||
			model->property("layout").size() > 65536) {
			return;
		}
		_map.model = model;
		_map.state = scenegraph::SceneScriptMap::State::Ready;
	}

	void updateMap() {
		using State = scenegraph::SceneScriptMap::State;
		if (_mapRequest && _map.state != State::Loading) {
			_mapClient.cancel(_mapRequest);
			_mapRequest = 0;
		}
		if (_map.state != State::Requested) {
			if (_map.state == State::Idle && _staged.nodeSize() > 1) {
				_staged.clear();
			}
			return;
		}
		_staged.clear();
		const core::String path = _mapPrefix + _map.key + ".vengi";
#ifdef __EMSCRIPTEN__
		http::Request request(path, http::RequestType::GET);
		request.setTimeoutSecond(15);
		request.setFollowRedirects(false);
		_map.state = State::Loading;
		_mapRequest = _mapClient.execute(request, [this](const http::Response &response) {
			_mapRequest = 0;
			if (_map.state != State::Loading) {
				return;
			}
			_map.state = State::Failed;
			if (!response.success || response.statusCode != 200 || response.body.empty() ||
				response.body.size() > 16 * 1024 * 1024) {
				return;
			}
			const io::MemoryArchivePtr &archive = io::openMemoryArchive();
			if (archive->add("map.vengi", response.body.data(), response.body.size())) {
				readMap("map.vengi", archive);
			}
		});
		if (!_mapRequest) {
			_map.state = State::Failed;
		}
#else
		_map.state = State::Failed;
		readMap(path, io::openFilesystemArchive(filesystem()));
#endif
	}

	void updateMetrics(bool defaultJson) {
		if (!_metrics.enabled && _metricsRunning) {
			metric::shutdown();
			_metricsRunning = false;
		}
		if (_metrics.visible || !_metrics.enabled || _metricsRunning) {
			return;
		}
		if (!defaultJson && core::getVar(cfg::MetricFlavor)->strVal().empty()) {
			return;
		}
		_metricsRunning = metric::init(fullAppname(), defaultJson);
		if (_metricsRunning && !_loadReported) {
			metric::count("start", 1, {{"os", _osName}, {"os_version", _osVersion}});
			metric::count("scene_load", 1, {{"scene", _sceneName}});
			_loadReported = true;
		}
	}

	static int parsePort(const core::String &port) {
		const int value = port.size() <= 5 && core::string::isInteger(port) ? port.toInt() : 0;
		if (value < 1 || value > UINT16_MAX) {
			Log::error("Expected a TCP port in [1, 65535]");
			return 0;
		}
		return value;
	}

	bool configureNetwork() {
#ifndef __EMSCRIPTEN__
		if (hasArg("--ai-debug")) {
			const int port = parsePort(getArgVal("--ai-debug"));
			if (!port) {
				return false;
			}
			const core::SharedPtr<network::MessageTransport> debugger = core::make_shared<network::MessageTransport>();
			if (!debugger->host((uint16_t)port)) {
				Log::error("Could not start AI debugger: %s", debugger->error().c_str());
				return false;
			}
			_runtime.setAIDebugger(debugger);
		}
#endif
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
#ifdef __EMSCRIPTEN__
			if (core::string::startsWith(endpoint, "/")) {
				return _networkMenu.open(_runtime, false, endpoint, 0);
			}
#endif
			const size_t separator = endpoint.rfind(':');
			if (separator == core::String::npos || separator == 0) {
				Log::error("Expected --connect address:port");
				return false;
			}
			address = endpoint.substr(0, separator);
			port = endpoint.substr(separator + 1);
		}
		const int portValue = parsePort(port);
		if (!portValue) {
			return false;
		}
		if (!_networkMenu.open(_runtime, host, address, (uint16_t)portValue)) {
			Log::error("Could not start scene networking: %s", _networkMenu.error().c_str());
			return false;
		}
		return true;
	}

	void remoteAI() {
		scenegraph::SceneAIDebugger &debug = _runtime.aiDebugger();
		_aiClient->update();
		network::MessageEvent event;
		while (_aiClient->receive(event)) {
			if (event.type == network::MessageEventType::Message) {
				debug.response = event.payload;
				debug.request.clear();
				_waiting = false;
			}
		}
		if (_aiClient->localPeer() <= 0) {
			ImGui::Text("%s %s", _aiClient->connectionState(), _aiClient->error().c_str());
			return;
		}
		_aiView.render(debug);
		if (!_waiting && !debug.request.empty()) {
			_waiting = _aiClient->send(0, debug.request);
		}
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
		input.mouseLocked = isRelativeMouseMode();
#ifdef __EMSCRIPTEN__
		// SDL keeps relative mode requested while the browser waits for a click or handles Escape.
		input.mouseLocked = input.mouseLocked && sceneMouseLocked();
#endif
		if (input.mouseLocked) {
			input.mouseDelta = _mouseRelativePos;
		}
		input.mouseInViewport = input.mouseLocked || (ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(min, max));
		input.hasViewportRay =
			input.mouseInViewport && _camera.mouseRay(canvas, {io.MousePos.x, io.MousePos.y}, input.viewportRay);
		input.mousePosition = {io.MousePos.x - canvas.x, io.MousePos.y - canvas.y};
		input.mouseWheel = input.mouseInViewport ? io.MouseWheel : 0.0f;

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

	void updateSceneColors() {
		_clearColor = sceneui::gameClearColor(_scene);
		const scenegraph::SceneGraphNode &root = _scene.root();
		const core::String ambient = root.property(scenegraph::PropAmbientColor);
		const math::Vec3f rgb(
			color::fromRGBA(color::fromHex(ambient.empty() ? scenegraph::DefaultAmbientColor : ambient.c_str())));
		const core::String intensity = root.property(scenegraph::PropAmbientIntensity);
		const float strength = intensity.empty() ? 1.0f : intensity.toFloat();
		_renderer.setAmbientColor(color::linearToSrgb(
			color::srgbToLinear(rgb) * (math::isfinite(strength) ? math::clamp(strength, 0.0f, 1.0f) : 1.0f)));
	}

	void updateEffects() {
		_sound.update(nowSeconds());
		_ambientSounds.update(_sound, _scene, 0, _camera.eye());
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
			if (event.type == scenegraph::SceneScriptEvent::Type::MetricGauge ||
				event.type == scenegraph::SceneScriptEvent::Type::MetricCount) {
				const core::String &nodeName = _scene.node(event.nodeId).name();
				if (_metricsRunning && nowSeconds() >= _nextMetric && !nodeName.empty() && nodeName.size() <= 64) {
					_nextMetric = nowSeconds() + 5.0;
					const metric::TagMap tags = {{"scene", _sceneName}, {"node", nodeName}, {"key", event.key}};
					if (event.type == scenegraph::SceneScriptEvent::Type::MetricCount) {
						metric::count("scene_count", event.value, tags);
					} else {
						metric::gauge("scene_metric", event.value, tags);
					}
				}
			} else if (event.type == scenegraph::SceneScriptEvent::Type::EmitParticles) {
				if (!_particles.running()) {
					_particles.start(_scene);
				}
				_particles.setSceneFrame(event.frame == InvalidFrame ? 0 : event.frame);
				_particles.emit(event.nodeId, event.frame != InvalidFrame);
			} else if (_voices.size() < 32) {
				const scenegraph::SceneGraphNodeData *audio = scenegraph::toDataNode(&_scene.node(event.nodeId));
				if (!audio || !audio->blobData()) {
					continue;
				}
				const scenegraph::SceneGraphNodeBlobData &blob = audio->blobData();
				const sound::SoundHandle voice = _sound.loadSound(blob->data(), blob->size(), true);
				if (_sound.playSound(voice, audio->audioVolume(), audio->audioPitch(), false,
									 audio->property(scenegraph::PropAudioChannel))) {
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

	void playNotice() {
		if (_voices.size() >= 32) {
			return;
		}
		// 200 ms rising ping, mono unsigned PCM at 8 kHz.
		uint8_t wav[44 + 1600] = {'R', 'I', 'F', 'F', 100, 6, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ',
								  16, 0, 0, 0, 1, 0, 1, 0, 64, 31, 0, 0, 64, 31, 0, 0, 1, 0, 8, 0,
								  'd', 'a', 't', 'a', 64, 6, 0, 0};
		for (int i = 0; i < 1600; ++i) {
			const float t = (float)i / 8000.0f;
			const float gain = math::min(1.0f, (float)i / 40.0f) * (1.0f - (float)i / 1600.0f);
			wav[44 + i] = (uint8_t)(128 + 100 * gain * gain * math::sin(6.2831853f * (720 + 650 * t) * t));
		}
		const sound::SoundHandle voice = _sound.loadSound(wav, sizeof(wav), true);
		if (_sound.playSound(voice, 0.5f)) {
			_voices.push_back(voice);
		} else {
			_sound.freeSound(voice);
		}
	}

	void updateQuality(const math::Vec2i &view) {
		const bool visible = !(SDL_GetWindowFlags(_window) & (SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED));
		// Apply the preset on the first frame of a toggle, then respect renderer fallbacks.
		const bool requested = core::getVar(cfg::RenderRaycast)->boolVal();
		const bool raycast = requested && (!_raycastRequested || _renderer.raycasting());
		_raycastRequested = requested;
		if (!_quality.update(_qualityMode->strVal(), deltaFrameSeconds(), _framesPerSecondsCap->floatVal(), visible,
							 raycast ? view.x * view.y : 0)) {
			return;
		}
		const bool high = _quality.level() == sceneui::SceneQuality::High;
		const bool direct = _quality.level() == sceneui::SceneQuality::RaycastLow;
		const bool low = direct || _quality.level() == sceneui::SceneQuality::Low;
		_target.enableIndirectLight = !direct;
		const auto set = [](const char *name, int value) {
			const core::VarPtr &var = core::getVar(name);
			if (!(var->getFlags() & (core::CV_FROMCOMMANDLINE | core::CV_FROMENV))) {
				var->setVal(value);
			}
		};
		set(cfg::ClientShadowMap, !low);
		set(cfg::ClientShadowCascades, high ? 4 : low ? 2 : 3);
		set(cfg::ClientLocalShadows, high ? 4 : low ? 0 : 1);
		set(cfg::ClientBloom, !low);
		set(cfg::ClientBloomPasses, high ? 3 : 1);
		set(cfg::ClientMultiSampleSamples, high ? 4 : 0);
		Log::info("Scene quality %s (%s)", direct ? "raycast low" : high ? "high" : low ? "low" : "medium",
				  _qualityMode->strVal().c_str());
	}

	void graphicsMenu() {
		ui::ScopedStyle style;
		style.setWindowPadding({8, 6});
		if (!ImGui::BeginMenu(_("Options"))) {
			return;
		}
		if (ImGui::BeginMenu(_("Quality"))) {
			const char *labels[] = {_("Auto"), _("High"), _("Medium"), _("Low")};
			const core::DynamicArray<core::String> &modes = _qualityMode->validValues();
			for (int i = 0; i < lengthof(labels); ++i) {
				if (ImGui::MenuItem(labels[i], nullptr, _qualityMode->strVal() == modes[i])) {
					_qualityMode->setVal(modes[i]);
				}
			}
			ImGui::EndMenu();
		}
		const core::VarPtr &raycast = core::getVar(cfg::RenderRaycast);
		if (ImGui::MenuItem(_("Voxel ray casting"), nullptr, raycast->boolVal())) {
			raycast->toggleBool();
		}
		ImGui::EndMenu();
	}

	bool drawScene(const math::Vec2i &size, const math::Vec4f &canvas) {
		_runtime.input().uiSize = {canvas.z, canvas.w};
		const math::Vec4f previous = sceneui::gameViewport(_runtime, canvas);
		const math::Vec2f scale = math::Vec2f(size) / math::max(math::Vec2f(1.0f), math::Vec2f(windowDimension()));
		const math::Vec2f viewport = math::Vec2f(previous.z, previous.w) * scale;
		updateQuality(math::max(math::Vec2i(1), math::Vec2i(viewport)));
		const auto pixelSize = [scale = scale * _quality.resolution()](const math::Vec4f &view) {
			return math::max(math::Vec2i(1), math::Vec2i(math::Vec2f(view.z, view.w) * scale));
		};
		const math::Vec2i previousSize = pixelSize(previous);
		// Changing only the render scale must not reframe a manually navigated camera.
		const bool viewportChanged = previous != _gameCanvas;
		if (!viewportChanged) {
			_camera.setSize(previousSize);
		}
		const bool firstCameraFrame = !_cameraState.initialized;
		const int previousTarget = _runtime.hud().cameraTarget;
		const bool navigable = sceneui::updateGameCamera(_camera, _cameraState, _scene, 0, _runtime.hud(),
														 previousSize, deltaFrameSeconds());
		if (navigable) {
			sceneui::navigateGameCamera(_camera, previous, _runtime.hud().cameraKeyboardPan);
			_camera.update(0.0);
		}
		if (ImGui::GetIO().WantTextInput) {
			_runtime.input().keys.clear();
		}
		if (ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)) {
			_runtime.input().clearControls();
			_touch.cancel();
		} else if (!_touch.collect(_runtime.input(), _camera, previous)) {
			collectMouse(previous);
		} else if (navigable) {
			sceneui::SceneTouch::navigate(_camera, _runtime.input().gesture);
			_camera.update(0.0);
		}
		updateMap();
		if (!_runtime.tick(_scene, deltaFrameSeconds(), nowSeconds())) {
			Log::error("Scene tick failed: %s", _runtime.error().c_str());
			return false;
		}
		const bool capture = _runtime.hud().mouseLook && !_runtime.input().touchMode &&
							 (SDL_GetWindowFlags(_window) & SDL_WINDOW_INPUT_FOCUS) != 0 &&
							 !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
		if (capture != isRelativeMouseMode()) {
			setRelativeMouseMode(capture);
		}
		if (_runtime.hud().leaveGame) {
			requestQuit();
			return true;
		}
		const math::Vec4f view = sceneui::gameViewport(_runtime, canvas);
		_gameCanvas = view;
		const math::Vec2i pixels = pixelSize(view);
		if (_target.frameBuffer.dimension() != pixels) {
			Log::debug("Scene render size %d x %d", pixels.x, pixels.y);
		}
		if (!_target.resize(pixels)) {
			return false;
		}
		for (const auto *change : _runtime.changes()) {
			if (change->key == _scene.root().id() && change->value.properties) {
				updateSceneColors();
			}
			if (change->value.volume.isValid() && _scene.hasNode(change->key)) {
				const scenegraph::SceneScriptNodeChanges &edits = change->value;
				const core::UUID &uuid = _scene.node(change->key).uuid();
				if (_renderer.raycasting() && !edits.wholeVolume && !edits.editedTiles.empty()) {
					for (const math::Vec3i &start : edits.editedTiles) {
						const voxel::Region tile(start, start + (scenegraph::SceneScriptNodeChanges::TileSize - 1));
						_renderer.scheduleRegionExtraction(_mesh, uuid, tile);
					}
				} else {
					_renderer.scheduleRegionExtraction(_mesh, uuid, edits.volume);
				}
			}
		}
		const int target = _runtime.hud().cameraTarget;
		// Scripts can rescale the framing target in response to the new viewport during tick().
		const bool refitTarget = viewportChanged && target != InvalidNodeId;
		if (refitTarget || !navigable || pixels != _camera.size() || previousTarget != target ||
			_runtime.hud().cameraFollow != InvalidNodeId) {
			if (firstCameraFrame || refitTarget) {
				_cameraState.initialized = false;
			}
			sceneui::updateGameCamera(_camera, _cameraState, _scene, 0, _runtime.hud(), pixels);
		}
		sceneui::MetricsSettings *settings = &_metrics;
		const int consent = sceneMetricsConsent();
		if (consent >= 0) {
			settings = nullptr;
			_metrics.enabled = consent == 1;
			updateMetrics(true);
		}
		updateEffects();

		video::ScopedState depth(video::State::DepthTest, true);
		video::clearColor(_clearColor);
		_target.enableBloom = core::getVar(cfg::ClientBloom)->boolVal();
		_target.beginFrame();
		_renderer.update(_mesh);
		// Without workers, incremental mesh extraction can leave the scene incomplete for hundreds of frames.
		const bool waitPending = _webStartup || (threads() == 0 && (firstCameraFrame || _mesh->pendingExtractions() > 0));
		_renderer.render(_mesh, _target, _camera, true, waitPending);
		_target.resolveMultisampling();
		_target.renderDecals(_camera);
		if (!_particles.particles().empty() && _particleRenderer.init()) {
			_particleRenderer.render(_particles.particles(), _camera, _target);
		}
		_target.applyBloom();
		_target.beginOverlays();
		_target.endFrame();

		const video::FrameBuffer &display = _fog.render(_target.displayFrameBuffer(), _camera, _runtime.hud().fog);
		const video::TexturePtr &texture = display.texture(video::FrameBufferAttachment::Color0);
		const math::Vec4f &uv = display.uv();
		ImGui::SetCursorScreenPos({view.x, view.y});
		ImGui::Image(texture->handle(), ImVec2(view.z, view.w), {uv.x, uv.y}, {uv.z, uv.w});
		sceneui::renderHud(_runtime.hud(), _camera, view);
		const sceneui::MetricsSettings previousMetrics = _metrics;
		sceneui::render(_runtime, _scene, _sceneAssets, {canvas.x, canvas.y}, {canvas.z, canvas.w}, &_networkMenu,
						settings, &_leaderboard);
		if (_leaderboard.renderNotice()) {
			playNotice();
		}
		if (settings) {
			if (_metrics.enabled != previousMetrics.enabled &&
				!filesystem()->homeWrite("scene-metrics", _metrics.enabled ? "on" : "off")) {
				Log::warn("Could not save metrics preference");
			}
			updateMetrics(previousMetrics.visible);
		}
#ifdef __EMSCRIPTEN__
		const scenegraph::SceneScriptHud &hud = _runtime.hud();
		bool playing = (!hud.customGameMenu || hud.playing) && !hud.pauseSimulation && !_metrics.visible &&
							 !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
		if (!hud.customGameMenu) {
			for (const scenegraph::SceneUICommand &cmd : hud.ui) {
				if (cmd.type == scenegraph::SceneUICommand::Type::Leaderboard) {
					playing = false;
					break;
				}
			}
		}
		sceneFrame(_metrics.enabled, playing, pixels.x, pixels.y);
		if (_webStartup) {
			_webStartup = false;
			sceneStartupFinished(true, _runtime.hud().customGameMenu);
		}
#endif
		return true;
	}

	bool initGraphics() {
		_rendererReady = true;
		if (!_renderer.init(_mesh->hasNormals()) || !_target.init(frameBufferDimension())) {
			return false;
		}
		_target.sceneGraph = &_scene;
		_target.renderMode = voxelrender::RenderMode::Scene;
		_target.onlyModels = true;
		_target.gameView = true;
		_target.markLocked = false;
		_target.shadowSceneLight = true;
		updateSceneColors();
		return true;
	}

	void shutdownGraphics() {
		_fog.shutdown();
		_sceneAssets.clear();
		_particleRenderer.shutdown();
		if (_rendererReady) {
			_renderer.clear(_mesh);
			_renderer.shutdown();
			_rendererReady = false;
		}
		_target.shutdown();
	}

	bool recoverDevice() override {
		shutdownGraphics();
		return recreateUIContext() && (_aiClient || initGraphics());
	}

#ifdef VENGI_SCENEGAME_EXTERNAL_FONTS
	static void loadExternalFonts(ImFontAtlas &fonts, const ImFontConfig &icons) {
		fonts.AddFontFromFileTTF("/Arimo-Regular.ttf");
		fonts.AddFontFromFileTTF("/lucide.ttf", 0.0f, &icons);
	}
#endif

public:
	SceneGame(const io::FilesystemPtr &filesystem, const core::TimeProviderPtr &timeProvider)
#ifdef VENGI_SCENEGAME_EXTERNAL_FONTS
		: Super(filesystem, timeProvider, core::mostcpus(), loadExternalFonts), _renderer(timeProvider) {
#else
		: Super(filesystem, timeProvider, core::mostcpus()), _renderer(timeProvider) {
#endif
		init(ORGANISATION, "scenegame");
		_showConsole = false;
		_showTestEngine = false;
		_persistUISettings = false;
		_deferMetrics = true;
#ifdef SDL_PLATFORM_IOS
		// UIKit suspends the display link while the window is hidden.
		_powerSaveMode = false;
#endif
	}

#ifdef SDL_PLATFORM_IOS
	SDL_AppResult iterate() {
		onFrame();
		if (state() != app::AppState::InvalidAppState) {
			return SDL_APP_CONTINUE;
		}
		return _exitCode == 0 ? SDL_APP_SUCCESS : SDL_APP_FAILURE;
	}
#endif

	app::AppState onConstruct() override {
		const app::AppState state = Super::onConstruct();
		const core::VarDef quality("cl_quality", "auto", {"auto", "high", "medium", "low"}, N_("Quality"),
								   _("Choose a preset or adapt to the scene frame rate"));
		_qualityMode = core::Var::registerVar(quality);
		const core::DynamicArray<core::String> &modes = _qualityMode->validValues();
		if (core::find(modes.begin(), modes.end(), _qualityMode->strVal()) == modes.end()) {
			_qualityMode->reset();
		}
		registerArg("--ai-view").setDescription("Show the behaviour tree inspector (F8)").addFlag(ARGUMENT_FLAG_BOOL);
		registerArg("--scene")
			.setDescription("VENGI scene to run, including its embedded Lua script")
			.addFlag(ARGUMENT_FLAG_FILE);
#ifdef __EMSCRIPTEN__
		registerArg("--map-prefix").setDescription("Same-origin map prefix for a hosted scene");
		registerArg("--scene-source").setDescription("Scene URL used for local saves");
#else
		registerArg("--ai-connect").setDescription("Inspect a Scene Player on a local or forwarded TCP port");
		registerArg("--ai-debug")
			.setDescription("Listen on 127.0.0.1 for behaviour tree debugging on the given TCP port");
#endif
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
		_showAI = hasArg("--ai-view");
#ifndef __EMSCRIPTEN__
		if (hasArg("--ai-connect")) {
			const int port = parsePort(getArgVal("--ai-connect"));
			_aiClient = new network::MessageTransport();
			if (!port || !_aiClient->connect("127.0.0.1", (uint16_t)port)) {
				Log::error("Could not connect AI debugger: %s", _aiClient->error().c_str());
				return app::AppState::InitFailure;
			}
			return state;
		}
#endif
		core::String path = getArgVal("--scene");
		if (path.empty() && _argc == 2 && _argv[1][0] != '-') {
			path = _argv[1];
		}
		if (!core::string::endsWith(path, ".vengi", true)) {
			Log::error("Expected a VENGI scene. Use vengi-scenegame --scene path/to/scene.vengi");
			return app::AppState::InitFailure;
		}
		const io::ArchivePtr &archive = io::openFilesystemArchive(filesystem());
		voxelformat::LoadContext loadContext;
#ifdef VENGI_SCENEGAME_VENGI_ONLY
		const bool loaded = voxelformat::loadVengi(path, archive, _scene, loadContext);
#else
		io::FileDescription file;
		file.set(path);
		const bool loaded = voxelformat::loadFormat(file, archive, _scene, loadContext);
#endif
		if (!loaded) {
			Log::error("Could not load scene '%s'", path.c_str());
			return app::AppState::InitFailure;
		}
		if (!configureNetwork()) {
			return app::AppState::InitFailure;
		}
		if (!_mesh->init()) {
			return app::AppState::InitFailure;
		}
		if (!initGraphics()) {
			return app::AppState::InitFailure;
		}
		_sound.init();
		// Scene script setters update the affected subtrees as they go.
		_scene.updateTransforms();
		_scene.physics().setEnabled(true);
#ifdef __EMSCRIPTEN__
		const core::String source = getArgVal("--scene-source");
#else
		const core::String source = filesystem()->sysAbsolutePath(path);
#endif
		_runtime.setScriptEnabled(_scene, true, source);
#ifdef __EMSCRIPTEN__
		_runtime.input().allowHttp = sceneHttpAllowed(source.c_str());
		_mapPrefix = getArgVal("--map-prefix");
#else
		_runtime.input().allowHttp = true;
		_mapPrefix = core::Path(source).removeExtension().str() + "--";
#endif
		if (!_mapPrefix.empty()) {
			_runtime.input().map = &_map;
		}
		_leaderboard.init();
		_sceneName = core::Path(path).basename().str();
		_metrics.enabled = sceneMetricsConsent() < 0 && filesystem()->load("scene-metrics") != "off";
		setRelativeMouseMode(false);
		return state;
	}

	bool handleSDLEvent(SDL_Event &event) override {
		scenegraph::SceneScriptInput &input = _runtime.input();
		if (event.type == SDL_EVENT_KEY_DOWN) {
			if (event.key.key == SDLK_F8 && !event.key.repeat && !_aiClient) {
				_showAI = !_showAI;
				return false;
			}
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
		if (_aiClient) {
			if (ImGui::Begin("AI Debugger", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoDocking)) {
				remoteAI();
			}
			ImGui::End();
			return;
		}
		ui::ScopedStyle style;
		style.setWindowPadding(ImVec2());
		style.setWindowBorderSize(0.0f);
		const ImGuiWindowFlags flags =
			ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings |
			(!_runtime.hud().customGameMenu ? ImGuiWindowFlags_MenuBar : 0);
		if (ImGui::Begin(WindowName, nullptr, flags)) {
			if (ImGui::BeginMenuBar()) {
				if (ImGui::MenuItem(_("Quit"), "Esc")) {
					requestQuit();
				}
				_networkMenu.render(_runtime);
				graphicsMenu();
				ImGui::MenuItem(_("Behaviour tree"), "F8", &_showAI);
				ImGui::EndMenuBar();
			}
			const ImVec2 origin = ImGui::GetCursorScreenPos();
			const ImVec2 available = ImGui::GetContentRegionAvail();
			const math::Vec2i size = frameBufferDimension();
			if (size.x > 0 && size.y > 0 && available.x > 0 && available.y > 0) {
				const float sidebar = _showAI ? core_min(available.x * 0.48f, ImGui::GetFontSize() * 27.0f) : 0.0f;
				const math::Vec4f canvas(origin.x, origin.y, available.x - sidebar, available.y);
				if (!drawScene(size, canvas)) {
					_exitCode = 1;
					requestQuit();
				}
				if (_showAI) {
					ImGui::SetCursorScreenPos({origin.x + canvas.z, origin.y});
					ui::ScopedStyle sidebarStyle;
					sidebarStyle.setWindowPadding({12, 10});
					if (ImGui::BeginChild("##ai", {sidebar, available.y}, ImGuiChildFlags_AlwaysUseWindowPadding)) {
						_aiView.render(_runtime.aiDebugger());
					}
					ImGui::EndChild();
				}
			}
		}
		ImGui::End();
	}

	app::AppState onCleanup() override {
		setRelativeMouseMode(false);
#ifdef __EMSCRIPTEN__
		if (_webStartup) {
			sceneStartupFinished(false, false);
		} else if (_exitCode == 0) {
			sceneQuit();
		}
#endif
		_networkMenu.reset(_runtime);
		_runtime.reset();
		_particles.stop();
		_ambientSounds.stop(_sound);
		_sound.shutdown();
		shutdownGraphics();
		(void)_mesh->shutdown();
		return Super::onCleanup();
	}
};

#ifdef SDL_PLATFORM_IOS
SDL_AppResult SDL_AppInit(void **appstate, int argc, char *argv[]) {
	SceneGame *player = new SceneGame(core::make_shared<io::Filesystem>(), core::make_shared<core::TimeProvider>());
	*appstate = player;
	player->setArgs(argc, argv);
	// Create the window before SDL hands control back to UIKit.
	while (player->state() < app::AppState::Running) {
		player->onFrame();
	}
	return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppIterate(void *appstate) {
	return ((SceneGame *)appstate)->iterate();
}

SDL_AppResult SDL_AppEvent(void *appstate, SDL_Event *event) {
	SceneGame *player = (SceneGame *)appstate;
	if (player->state() == app::AppState::Running && player->handleSDLEvent(*event)) {
		player->requestQuit();
	}
	return SDL_APP_CONTINUE;
}

void SDL_AppQuit(void *appstate, SDL_AppResult) {
	SceneGame *player = (SceneGame *)appstate;
	if (player->state() == app::AppState::Running) {
		player->requestQuit();
	}
	while (player->shouldQuit()) {
		player->onFrame();
	}
	delete player;
}
#else
int main(int argc, char *argv[]) {
	const io::FilesystemPtr filesystem = core::make_shared<io::Filesystem>();
	const core::TimeProviderPtr timeProvider = core::make_shared<core::TimeProvider>();
	const core::SharedPtr<SceneGame> app = core::make_shared<SceneGame>(filesystem, timeProvider);
	return app->startMainLoop(argc, argv);
}
#endif
