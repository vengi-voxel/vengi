/**
 * @file
 */

#include "ScenePreview.h"
#include "app/App.h"
#include "app/I18N.h"
#include "core/Common.h"
#include "core/Log.h"
#include "io/Filesystem.h"
#include "io/FilesystemArchive.h"
#include "io/FilesystemEntry.h"
#include "io/FormatDescription.h"
#include "math/Scalar.h"
#include "math/Vec2f.h"
#include "math/Vec2i.h"
#include "math/Vec3f.h"
#include "math/Vec4f.h"
#include "ui/IMGUIApp.h"
#include "ui/IMGUIEx.h"
#include "video/Renderer.h"
#include "video/ScopedState.h"
#include "voxelformat/Preview.h"
#include "voxelrender/RenderUtil.h"

namespace voxelui {

ScenePreview::ScenePreview(const core::TimeProviderPtr &timeProvider)
	: _timeProvider(timeProvider), _renderer(timeProvider) {
	core_assert_msg((bool)timeProvider, "ScenePreview requires a TimeProvider");
	_renderContext.sceneGraph = &_sceneGraph;
	_renderContext.renderMode = voxelrender::RenderMode::Scene;
	_renderContext.onlyModels = true;
	_renderContext.enableBloom = false;
}

ScenePreview::~ScenePreview() {
	shutdown();
}

bool ScenePreview::ensureInit() {
	if (_initialized) {
		return true;
	}
	return init();
}

bool ScenePreview::init() {
	if (_initialized) {
		return true;
	}
	_meshState = core::make_shared<voxel::MeshState>();
	_meshState->construct();
	if (!_meshState->init()) {
		Log::error("Failed to init MeshState for ScenePreview");
		_meshState.release();
		return false;
	}
	_renderer.construct();
	constexpr int MaxShadowMapSize = 512;
	if (!_renderer.init(_meshState->hasNormals(), MaxShadowMapSize)) {
		Log::error("Failed to init SceneGraphRenderer for ScenePreview");
		_meshState.release();
		return false;
	}
	if (!_renderContext.init(math::Vec2i(64, 64))) {
		Log::error("Failed to init RenderContext for ScenePreview");
		return false;
	}
	_renderContext.sceneGraph = &_sceneGraph;
	_camera.setMode(video::CameraMode::Perspective);
	_camera.setType(video::CameraType::Free);
	_camera.setRotationType(video::CameraRotationType::Target);
	_camera.setFieldOfView(45.0f);
	_initialized = true;
	return true;
}

void ScenePreview::shutdown() {
	if (!_initialized) {
		return;
	}
	_renderer.clear(_meshState);
	_renderer.shutdown();
	_renderContext.shutdown();
	if (_meshState) {
		(void)_meshState->shutdown();
		_meshState = voxel::MeshStatePtr();
	}
	_sceneGraph.clear();
	_loadedPath.clear();
	_fbSize = math::Vec2i(0);
	_initialized = false;
}

void ScenePreview::clear() {
	if (_initialized) {
		_renderer.clear(_meshState);
	}
	_sceneGraph.clear();
	_loadedPath.clear();
	_cameraDirty = true;
	_renderContext.sceneGraph = &_sceneGraph;
}

bool ScenePreview::empty() const {
	return _sceneGraph.empty();
}

const core::String &ScenePreview::loadedPath() const {
	return _loadedPath;
}

bool ScenePreview::load(const core::String &path) {
	if (path.empty()) {
		clear();
		return false;
	}
	if (path == _loadedPath && !empty()) {
		return true;
	}
	if (!voxelformat::canPreviewModel(path, io::createFilesystemEntry(path).size)) {
		clear();
		_loadedPath = path;
		return false;
	}

	scenegraph::SceneGraph loaded;
	voxelformat::LoadContext loadCtx;
	io::FileDescription fileDesc;
	fileDesc.set(path);
	const io::ArchivePtr &archive = io::openFilesystemArchive(io::filesystem());
	if (!voxelformat::loadFormat(fileDesc, archive, loaded, loadCtx)) {
		clear();
		_loadedPath = path; // avoid reload spam on persistent failure
		return false;
	}
	return setSceneGraph(core::move(loaded), path);
}

bool ScenePreview::setSceneGraph(scenegraph::SceneGraph &&sceneGraph, const core::String &path) {
	if (!ensureInit()) {
		return false;
	}
	_renderer.clear(_meshState);
	_sceneGraph = core::move(sceneGraph);
	_renderContext.sceneGraph = &_sceneGraph;
	_loadedPath = path;
	_bounds = _sceneGraph.sceneRegion();
	_cameraDirty = true;
	return !empty();
}

scenegraph::SceneGraph ScenePreview::takeSceneGraph() {
	_renderer.clear(_meshState);
	_loadedPath.clear();
	return core::move(_sceneGraph);
}

void ScenePreview::renderOverlay(voxelrender::RenderContext &target, const video::Camera &camera,
								 const math::Mat4f &transform) {
	if (empty()) {
		return;
	}
	scenegraph::SceneGraphTransform &root = _sceneGraph.node(0).transform();
	if (root.localMatrix() != transform) {
		root.setLocalMatrix(transform);
		_sceneGraph.updateTransforms();
	}
	video::FrameBuffer &buffer = target.displayFrameBuffer();
	resize(buffer.dimension());
	buffer.bind(false);
	if (target.surfaceOverlay.begin(buffer.dimension())) {
		const video::ScopedState depth(video::State::DepthTest, true);
		const video::ScopedState writeDepth(video::State::DepthMask, true);
		const video::ScopedState blend(video::State::Blend, false);
		_renderer.render(_meshState, _renderContext, camera, false, true);
		target.surfaceOverlay.end(math::Vec4f(0.0f));
	}
	target.endFrame();
}

void ScenePreview::resetCamera() {
	if (empty()) {
		return;
	}
	const voxel::Region &region = _bounds;
	if (!region.isValid()) {
		return;
	}
	const math::Vec3f angles(math::radians(-25.0f), math::radians(45.0f), 0.0f);
	voxelrender::configureCamera(_camera, region, voxelrender::SceneCameraMode::Free, 5000.0f, angles);
	_cameraDirty = false;
}

math::Vec2i ScenePreview::pixelSizeFor(const math::Vec2f &widgetSize) const {
	math::Vec2f scale(1.0f);
	if (ui::IMGUIApp *app = imguiApp()) {
		const math::Vec2f &windowSize = app->windowDimension();
		const math::Vec2f &fbSize = app->frameBufferDimension();
		if (windowSize.x > 0.0f && windowSize.y > 0.0f) {
			scale = fbSize / windowSize;
		}
	}
	const int w = core_max(1, (int)(widgetSize.x * scale.x));
	const int h = core_max(1, (int)(widgetSize.y * scale.y));
	return math::Vec2i(w, h);
}

void ScenePreview::resize(const math::Vec2i &pixelSize) {
	if (_fbSize == pixelSize) {
		return;
	}
	_fbSize = pixelSize;
	_camera.setSize(pixelSize);
	_renderContext.resize(pixelSize);
}

void ScenePreview::handleOrbitInput(const math::Vec2f &size) {
	ImGui::InvisibleButton("##scenepreview_orbit", ImVec2(size.x, size.y));
	const bool hovered = ImGui::IsItemHovered();
	if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
		const ImVec2 delta = ImGui::GetIO().MouseDelta;
		_camera.turn(delta.x * 0.01f);
		_camera.setPitch(-delta.y * 0.01f);
	}
	if (hovered) {
		const float wheel = ImGui::GetIO().MouseWheel;
		if (wheel != 0.0f) {
			const float dist = _camera.targetDistance();
			_camera.setTargetDistance(core_max(1.0f, dist - wheel * core_max(1.0f, dist * 0.08f)));
		}
		if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
			_cameraDirty = true;
		}
	}
}

void ScenePreview::renderFrame(double deltaSeconds) {
	if (_cameraDirty) {
		resetCamera();
	}
	_camera.update(deltaSeconds);
	video::clearColor(math::Vec4f(0.15f, 0.15f, 0.15f, 1.0f));
	video::enable(video::State::DepthTest);
	video::depthFunc(video::CompareFunc::LessEqual);
	video::enable(video::State::CullFace);
	video::enable(video::State::DepthMask);
	video::enable(video::State::Blend);
	video::blendFunc(video::BlendMode::SourceAlpha, video::BlendMode::OneMinusSourceAlpha);

	_renderContext.beginFrame();
	_renderer.render(_meshState, _renderContext, _camera, true, true);
	_renderContext.resolveMultisampling();
	_renderContext.renderDecals(_camera);
	_renderContext.applyBloom();
	_renderContext.frameBuffer.unbind();
}

const video::FrameBuffer &ScenePreview::displayFrameBuffer() const {
	return _renderContext.displayFrameBuffer();
}

void ScenePreview::render(double deltaSeconds, const math::Vec2i &pixelSize) {
	if (empty()) {
		return;
	}
	resize(pixelSize);
	renderFrame(deltaSeconds);
}

image::ImagePtr ScenePreview::image() const {
	if (!_initialized) {
		return image::ImagePtr();
	}
	return displayFrameBuffer().image("scenepreview", video::FrameBufferAttachment::Color0);
}

bool ScenePreview::multisamplingEnabled() const {
	return _renderContext.enableMultisampling;
}

void ScenePreview::drawImage(const math::Vec2f &size) const {
	const video::FrameBuffer &fb = displayFrameBuffer();
	const math::Vec4f &uv = fb.uv();
	const video::TexturePtr &texture = fb.texture(video::FrameBufferAttachment::Color0);
	ImGui::Image(texture->handle(), ImVec2(size.x, size.y), ImVec2(uv.x, uv.y), ImVec2(uv.z, uv.w));
}

void ScenePreview::updateAndRender(double deltaSeconds, const math::Vec2f &size, bool interactive) {
	if (size.x < 1.0f || size.y < 1.0f) {
		return;
	}
	if (empty()) {
		ImGui::BeginChild("##scenepreview_empty", ImVec2(size.x, size.y), ImGuiChildFlags_Borders);
		ImGui::TextWrapped("%s", _("No model"));
		ImGui::EndChild();
		return;
	}

	const ImVec2 cursor = ImGui::GetCursorScreenPos();
	render(deltaSeconds, pixelSizeFor(size));
	drawImage(size);
	if (interactive) {
		ImGui::SetCursorScreenPos(cursor);
		handleOrbitInput(size);
		ImGui::SetItemTooltip("%s", _("Drag to orbit, wheel to zoom, double-click to reset"));
	}
}

void ScenePreview::renderForFileDialog(const io::FilesystemEntry &entry, video::OpenFileMode mode,
									   const io::FormatDescription *desc) {
	(void)desc;
	const float size = 20.0f * ImGui::GetTextLineHeightWithSpacing();
	if (!ImGui::BeginChild("##filedialog_scenepreview", ImVec2(size, size), ImGuiChildFlags_Borders,
						   ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
		ImGui::EndChild();
		return;
	}
	if (mode == video::OpenFileMode::Directory || entry.name.empty() || entry.isDirectory()) {
		ImGui::TextWrapped("%s", _("Select a model"));
		ImGui::EndChild();
		return;
	}

	core::String path = entry.fullPath;
	if (path.empty()) {
		path = entry.name;
	}
	if (!voxelformat::canPreviewModel(path, entry.size)) {
		const char *reason = entry.size > voxelformat::MaxPreviewBytes ? _("File too large for preview")
							 : voxelformat::isMeshFormat(path, false)  ? _("Mesh preview not available")
																	   : _("No preview");
		ImGui::TextWrapped("%s", reason);
		ImGui::EndChild();
		return;
	}

	if (path != _loadedPath) {
		if (!load(path)) {
			ImGui::TextWrapped("%s", _("Failed to load preview"));
			ImGui::EndChild();
			return;
		}
	}

	const ImVec2 avail = ImGui::GetContentRegionAvail();
	const double delta = app::App::getInstance()->deltaFrameSeconds();
	updateAndRender(delta, math::Vec2f(avail.x, avail.y), true);
	ImGui::EndChild();
}

} // namespace voxelui
