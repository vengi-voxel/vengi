/**
 * @file
 */

#include "BuildPanel.h"
#include "app/App.h"
#include "color/Color.h"
#include "core/Hash.h"
#include "core/Log.h"
#include "core/TraceScoped.h"
#include "core/Var.h"
#include "imgui.h"
#include "io/FormatDescription.h"
#include "ui/IMGUIApp.h"
#include "ui/IMGUIEx.h"
#include "ui/IconsLucide.h"
#include "ui/ScopedPanel.h"
#include "video/Renderer.h"
#include "video/ScopedState.h"
#include "voxedit-util/Config.h"
#include "voxedit-util/SceneManager.h"
#include "voxedit-util/modifier/Modifier.h"
#include "voxelrender/ImageGenerator.h"
#include "math/Scalar.h"
#include "math/Vec2f.h"
#include "math/Vec2i.h"
#include "math/Vec4f.h"

namespace voxedit {

namespace {
constexpr float PreviewMinimum = 128.0f;

math::Vec2i previewPixelSize(const ImVec2 &size) {
	const ImVec2 &scale = ImGui::GetWindowViewport()->FramebufferScale;
	return math::Vec2i(math::max(1, (int)(size.x * scale.x)), math::max(1, (int)(size.y * scale.y)));
}
}

BuildPanel::BuildPanel(ui::IMGUIApp *app, const SceneManagerPtr &sceneMgr)
	: Super(app, "build"), _sceneMgr(sceneMgr) {
}

bool BuildPanel::init() {
	if (_initialized) {
		return true;
	}
	if (!_context.init(math::Vec2i(256, 256))) {
		Log::error("Failed to init build panel framebuffer");
		return false;
	}
	if (!_renderer.init()) {
		_context.shutdown();
		Log::error("Failed to init build view renderer");
		return false;
	}
	_camera.setMode(video::CameraMode::Perspective);
	_camera.setNearPlane(0.1f);
	_camera.setFarPlane(10000.0f);
	_initialized = true;
	_lastFrame = _app->nowSeconds();
	return true;
}

void BuildPanel::shutdown() {
	_requestedFrame = -1;
	_sceneStamp = 0;
	_renderer.shutdown();
	_context.shutdown();
	_initialized = false;
}

uint64_t BuildPanel::sceneContentStamp() const {
	uint64_t stamp = _sceneMgr->calculateHash();
	const uint64_t revision = _sceneMgr->modifier().renderRevision();
	if (revision != 0u) {
		stamp ^= revision + 0x9e3779b97f4a7c15ull + (stamp << 6u) + (stamp >> 2u);
	}
	stamp ^= core::hash(_sceneMgr->sceneGraph().activeAnimation().c_str()) + 0x9e3779b97f4a7c15ull;
	return stamp;
}

void BuildPanel::resetCameraToBounds() {
	if (!_renderer.hasBounds()) {
		_target = math::Vec3f(0.0f);
		_distance = 80.0f;
		return;
	}
	_target = _renderer.bounds().getCenter();
	const math::Vec3f extents = _renderer.bounds().getWidth();
	_distance = math::max(16.0f, math::length(extents) * 1.6f);
	_cameraInitialized = true;
}

void BuildPanel::updatePreview() {
	if (_sceneMgr->isLoading()) {
		return;
	}
	const uint64_t stamp = sceneContentStamp();
	const scenegraph::FrameIndex frame = _sceneMgr->currentFrame();
	if (_extracting && !_sceneMgr->isBuildViewJobRunning()) {
		_extracting = false;
		auto preview = _sceneMgr->takeBuildViewPreview();
		if (stamp == _sceneStamp) {
			_retryBuild = !preview || !_renderer.upload(core::move(*preview.get()));
			if (!_retryBuild && !_cameraInitialized) {
				resetCameraToBounds();
			}
		}
	}
	if (_sceneMgr->isSceneJobRunning()) {
		return;
	}
	if (stamp != _sceneStamp || (!_retryBuild && frame != _requestedFrame)) {
		_sceneStamp = stamp;
		_requestedFrame = frame;
		_extracting = _sceneMgr->startBuildViewJob();
		_retryBuild = !_extracting;
	}
}

void BuildPanel::updatePlayback(double nowSeconds) {
	const float delta = (float)(nowSeconds - _lastFrame);
	_lastFrame = nowSeconds;
	if (!_playing || _seconds <= 0.0f || _renderer.voxelCount() <= 0) {
		return;
	}
	_progress += delta / _seconds;
	if (_progress >= 1.0f) {
		if (_loop) {
			_progress = math::fract(_progress);
		} else {
			_progress = 1.0f;
			_playing = false;
		}
	}
}

void BuildPanel::exportVideo() {
	if (_renderer.voxelCount() <= 0) {
		Log::warn("No voxels to export for build video");
		return;
	}
	_app->saveDialog(
		[this](const core::String &file, const io::FormatDescription *) {
			voxelrender::BuildVideoSettings settings;
			settings.size = math::Vec2i(512, 512);
			settings.seconds = _seconds;
			settings.bounce = _bounce;
			settings.mode = _mode;
			settings.frame = _sceneMgr->currentFrame();
			settings.useCameraPose = true;
			settings.cameraTarget = _target;
			settings.cameraYaw = _yaw;
			settings.cameraPitch = _pitch;
			settings.cameraDistance = _distance;
			const scenegraph::SceneGraph &source = _sceneMgr->modifier().renderSceneGraph();
			if (!voxelrender::volumeBuildVideo(source, file, settings)) {
				Log::error("Failed to export build video to %s", file.c_str());
			}
		},
		{}, io::format::videos(), "build.avi");
}

void BuildPanel::renderMenuBar() {
	if (!ImGui::BeginMenuBar()) {
		return;
	}
	if (ImGui::BeginIconMenu(ICON_LC_SETTINGS, _("Playback"))) {
		if (ImGui::MenuItem(_playing ? _("Pause") : _("Play"))) {
			_playing = !_playing;
			_lastFrame = _app->nowSeconds();
		}
		if (ImGui::MenuItem(_("Restart"))) {
			_progress = 0.0f;
			_playing = true;
			_lastFrame = _app->nowSeconds();
		}
		ImGui::Checkbox(_("Loop"), &_loop);
		ImGui::SliderFloat(_("Seconds"), &_seconds, voxelrender::buildview::MinSeconds,
						   voxelrender::buildview::MaxSeconds, "%.1f");
		ImGui::SliderFloat(_("Bounce"), &_bounce, 0.0f, 1.0f, "%.2f");
		const int modeCount = (int)voxelrender::buildview::BuildMode::Max;
		const int modeIdx = math::clamp((int)_mode, 0, modeCount - 1);
		if (ImGui::BeginCombo(_("Mode"), _(voxelrender::buildview::BuildModeStr[modeIdx]))) {
			for (int i = 0; i < modeCount; ++i) {
				const bool selected = modeIdx == i;
				if (ImGui::Selectable(_(voxelrender::buildview::BuildModeStr[i]), selected)) {
					_mode = (voxelrender::buildview::BuildMode)i;
				}
				if (selected) {
					ImGui::SetItemDefaultFocus();
				}
			}
			ImGui::EndCombo();
		}
		ImGui::EndMenu();
	}
	if (ImGui::BeginIconMenu(ICON_LC_CAMERA, _("Camera"))) {
		if (ImGui::MenuItem(_("Fit to model"))) {
			resetCameraToBounds();
		}
		ImGui::EndMenu();
	}
	if (ImGui::IconMenuItem(ICON_LC_CLAPPERBOARD, _("Export video..."), nullptr, false, !_extracting && !_retryBuild)) {
		exportVideo();
	}
	ImGui::EndMenuBar();

	if (_extracting) {
		ImGui::ProgressBar(_sceneMgr->sceneJobProgress(), ImVec2(-1.0f, 0.0f),
						   _sceneMgr->sceneJobProgressText().c_str());
		if (ImGui::Button(_("Cancel"))) {
			_sceneMgr->cancelSceneJob();
		}
	} else if (_retryBuild && ImGui::Button(_("Retry build preview"))) {
		_retryBuild = false;
		_requestedFrame = -1;
	}

	ImGui::Text("%s: %i", _("Voxels"), _renderer.voxelCount());
	ImGui::SameLine();
	ImGui::Text("%s: %.0f%%", _("Progress"), _progress * 100.0f);
	if (_renderer.truncated()) {
		ImGui::SameLine();
		ImGui::TextUnformatted(_("truncated"));
		ImGui::SetItemTooltip(_("Scene exceeds the build view soft cap of %i voxels."),
							  voxelrender::buildview::MaxVoxels);
	}
	ImGui::SliderFloat("##buildprogress", &_progress, 0.0f, 1.0f, "");
	if (ImGui::IsItemActivated()) {
		_playing = false;
	}
}

void BuildPanel::renderCanvas() {
	const ImVec2 available = ImGui::GetContentRegionAvail();
	const float minimum = ImGui::Size(PreviewMinimum);
	const ImVec2 size(math::max(minimum, available.x), math::max(minimum, available.y));
	const math::Vec2i pixelSize = previewPixelSize(size);
	_context.enableBloom = false;
	if (!_context.resize(pixelSize)) {
		ImGui::TextUnformatted(_("Build view resize failed."));
		return;
	}

	_camera.setSize(pixelSize);
	const math::Vec3f worldPos =
		_target + math::Vec3f(math::sin(_yaw) * math::cos(_pitch), math::sin(_pitch),
							  math::cos(_yaw) * math::cos(_pitch)) *
					  _distance;
	_camera.setWorldPosition(worldPos);
	_camera.lookAt(_target);
	_camera.update(0.0);

	const video::FrameBuffer &target = _context.displayFrameBuffer();
	const math::Vec4f old = video::currentClearColor();
	video::clearColor(color::Clear());
	{
		video::ScopedState depth(video::State::DepthTest, true);
		video::ScopedState mask(video::State::DepthMask, true);
		_context.beginFrame();
		_renderer.render(_camera, _progress, _bounce, _mode);
		_context.resolveMultisampling();
		_context.sceneHasGlow = false;
		_context.applyBloom();
		_context.beginOverlays();
		_context.endFrame();
	}
	video::clearColor(old);

	const math::Vec4f uv = target.uv();
	ImGui::Image(target.texture()->handle(), size, math::Vec2f(uv.x, uv.y), math::Vec2f(uv.z, uv.w));
	_hovered = ImGui::IsItemHovered();
	updateCameraInput();
}

void BuildPanel::updateCameraInput() {
	if (_hovered) {
		_distance = math::clamp(_distance * math::pow(0.85f, ImGui::GetIO().MouseWheel), 8.0f, 2000.0f);
		if (ImGui::IsMouseClicked(ImGuiMouseButton_Middle) || ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
			_draggingCamera = true;
		}
	}
	if (!ImGui::IsMouseDown(ImGuiMouseButton_Middle) && !ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
		_draggingCamera = false;
	}
	if (_hovered || _draggingCamera) {
		if (ImGui::IsMouseDragging(ImGuiMouseButton_Middle)) {
			const ImVec2 delta = ImGui::GetIO().MouseDelta;
			_target += (_camera.up() * delta.y - _camera.right() * delta.x) * _distance * 0.002f;
		}
		if (ImGui::IsMouseDragging(ImGuiMouseButton_Right)) {
			_yaw -= ImGui::GetIO().MouseDelta.x * 0.008f;
			_pitch = math::clamp(_pitch + ImGui::GetIO().MouseDelta.y * 0.006f, 0.05f, 1.5f);
		}
	}
}

void BuildPanel::update(const char *id) {
	core_trace_scoped(BuildPanel);
	static ui::ScopedPanel panel(cfg::VoxEditShowBuild);
	const core::String &title = makeTitle(ICON_LC_BRICK_WALL, _("Build"), id);
	ui::ScopedPanel::Scope scope =
		panel.begin(title.c_str(), ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_MenuBar |
									   ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
	_hovered = false;
	if (!scope) {
		return;
	}
	if (!_initialized && !init()) {
		ImGui::TextUnformatted(_("Failed to initialize build view."));
		return;
	}

	updatePreview();
	updatePlayback(_app->nowSeconds());
	renderMenuBar();
	renderCanvas();

	if (_hovered) {
		_sceneMgr->setActiveCamera(&_camera, false);
	}
}

} // namespace voxedit
