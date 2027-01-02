/**
 * @file
 */

#include "Viewport.h"
#include "core/TraceScoped.h"
#include "BrushHandleUI.h"
#include "memento/MementoHandler.h"
#include "voxelrender/CameraMovement.h"
#include "voxedit-util/modifier/Modifier.h"
#include "DragAndDropPayload.h"
#include "Gizmo.h"
#include "ViewMode.h"
#include "app/App.h"
#include "command/CommandHandler.h"
#include "core/ArrayLength.h"
#include "color/Color.h"
#include "core/Common.h"
#include "core/ConfigVar.h"
#include "core/Log.h"
#include "core/String.h"
#include "core/StringUtil.h"
#include "core/Var.h"
#include "image/Image.h"
#include "io/FileStream.h"
#include "io/Filesystem.h"
#include "math/Axis.h"
#include "palette/Palette.h"
#include "scenegraph/SceneGraphAnimation.h"
#include "scenegraph/SceneGraphKeyFrame.h"
#include "scenegraph/SceneGraphNode.h"
#include "sceneruntime/SceneScriptHud.h"
#include "sceneui/SceneUI.h"
#include "scenegraph/IKSolver.h"
#include "sound/SoundManager.h"
#include "ui/IMGUIApp.h"
#include "ui/IMGUIEx.h"
#include "ui/IconsLucide.h"
#include "ui/ScopedStyle.h"
#include "ui/dearimgui/ImGuizmo.h"
#include "video/Camera.h"
#include "video/Renderer.h"
#include "video/TouchGesture.h"
#include "video/WindowedApp.h"
#include "voxedit-ui/ViewportHud.h"
#include "voxedit-ui/CameraPanel.h"
#include "voxedit-ui/MenuBar.h"
#include "voxedit-util/Config.h"
#include "voxedit-util/SceneManager.h"
#include "voxedit-util/modifier/ModifierType.h"
#include "voxedit-util/modifier/brush/Brush.h"
#include "voxedit-util/modifier/brush/BrushGizmo.h"
#include "ui/Style.h"
#include "voxel/RawVolume.h"
#include "voxel/Region.h"
#include "voxel/Voxel.h"
#include "voxelui/ScenePreview.h"
#include "math/Quatf.h"
#include "math/Mat4f.h"
#include "math/Mat3f.h"
#include "math/Vec4f.h"
#include "math/Vec3i.h"
#include "math/Vec3f.h"
#include "math/Vec2i.h"
#include "math/Vec2f.h"
#include "math/Mat4Ops.h"
#include "math/QuatOps.h"
#include <float.h>


namespace voxedit {

static void renderCenteredProgress(const char *title, float progress, const core::String &progressText) {
	const ImVec2 windowSize = ImGui::GetWindowSize();
	const float barWidth = ImGui::GetFontSize() * 24.0f;
	const float barHeight = ImGui::GetFrameHeight();
	const float spacing = ImGui::GetStyle().ItemSpacing.y;

	ImVec2 titleSize;
	{
		ui::ScopedStyle style;
		style.pushFontSize(imguiApp()->bigFontSize());
		titleSize = ImGui::CalcTextSize(title);
	}
	const float blockHeight = titleSize.y + spacing + barHeight;
	const float startY = (windowSize.y - blockHeight) * 0.5f;

	{
		ui::ScopedStyle style;
		style.pushFontSize(imguiApp()->bigFontSize());
		ImGui::SetCursorPosX((windowSize.x - titleSize.x) * 0.5f);
		ImGui::SetCursorPosY(startY);
		ImGui::TextUnformatted(title);
	}

	ImGui::SetCursorPosX((windowSize.x - barWidth) * 0.5f);
	ImGui::SetCursorPosY(startY + titleSize.y + spacing);
	char overlay[96];
	if (progressText.empty()) {
		core::String::formatBuf(overlay, sizeof(overlay), "%.0f%%", (double)(progress * 100.0f));
	} else {
		core::String::formatBuf(overlay, sizeof(overlay), "%s %.0f%%", progressText.c_str(),
								(double)(progress * 100.0f));
	}
	ImGui::ProgressBar(progress, ImVec2(barWidth, 0.0f), overlay);
}

static void renderSceneJobQueue(SceneManager &sceneMgr) {
	if (!sceneMgr.isSceneJobRunning() && sceneMgr.pendingSceneJobs() == 0) {
		return;
	}

	const ImGuiViewport *viewport = ImGui::GetMainViewport();
	const ImVec2 padding(ImGui::GetStyle().WindowPadding.x, ImGui::GetStyle().WindowPadding.y);
	const ImVec2 pos(viewport->Pos.x + viewport->Size.x - padding.x, viewport->Pos.y + viewport->Size.y - padding.y);
	ImGui::SetNextWindowPos(pos, ImGuiCond_Always, ImVec2(1.0f, 1.0f));
	ImGui::SetNextWindowBgAlpha(0.9f);
	ImGui::SetNextWindowSizeConstraints(ImVec2(ImGui::GetFontSize() * 18.0f, 0.0f),
										ImVec2(ImGui::GetFontSize() * 32.0f, FLT_MAX));
	const ImGuiWindowFlags flags = ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoDecoration |
								   ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoSavedSettings |
								   ImGuiWindowFlags_NoFocusOnAppearing;
	if (!ImGui::Begin("##scenejobqueue", nullptr, flags)) {
		ImGui::End();
		return;
	}

	ImGui::TextUnformatted(_("Scene jobs"));
	ImGui::Separator();

	if (sceneMgr.isSceneJobRunning()) {
		ImGui::Text("%s %s", ICON_LC_LOADER, sceneMgr.sceneJobText().c_str());
		ImGui::ProgressBar(sceneMgr.sceneJobProgress(), ImVec2(-1.0f, 0.0f));
		if (ImGui::SmallButton(_("Abort"))) {
			sceneMgr.cancelSceneJob();
		}
	}

	const int pending = sceneMgr.pendingSceneJobs();
	if (pending > 0) {
		if (sceneMgr.isSceneJobRunning()) {
			ImGui::Separator();
		}
		ImGui::Text(_("Pending: %i"), pending);
		for (int i = 0; i < pending; ++i) {
			ImGui::PushID(i);
			ImGui::Text("%i. %s", i + 1, sceneMgr.pendingSceneJobText(i).c_str());
			ImGui::SameLine();
			if (ImGui::SmallButton(ICON_LC_X)) {
				sceneMgr.cancelPendingSceneJob(i);
				ImGui::PopID();
				break;
			}
			ImGui::PopID();
		}
		if (ImGui::SmallButton(_("Clear pending"))) {
			sceneMgr.clearPendingSceneJobs();
		}
		ImGui::SameLine();
		if (ImGui::SmallButton(_("Abort all"))) {
			sceneMgr.clearPendingSceneJobs();
			sceneMgr.cancelSceneJob();
		}
	}

	ImGui::End();
}

static bool s_hideAxis[3]{false, false, false};

core::String Viewport::viewportId(int id, bool printable) {
	if (printable)
		return core::String::format("Viewport %i###viewport%i", id, id);
	return core::String::format("###viewport%i", id);
}

Viewport::Viewport(ui::IMGUIApp *app, const SceneManagerPtr &sceneMgr, int id, voxelrender::RenderMode renderMode,
				   bool detailedTitle)
	: Super(app, viewportId(id, true).c_str()), _id(id), _uiId(viewportId(id)), _detailedTitle(detailedTitle),
	  _sceneMgr(sceneMgr) {
	setRenderMode(renderMode);
}

Viewport::~Viewport() {
	shutdown();
}

bool Viewport::initFrameBuffers() {
	const math::Vec2i size = _app->frameBufferDimension();
	return _renderContext.init(size) && _modifierRenderContext.init(size);
}

bool Viewport::init() {
	_cursorDetails = core::getVar(cfg::VoxEditCursorDetails);
	_showAxisVar = core::getVar(cfg::VoxEditShowaxis);
	_gizmoOperations = core::getVar(cfg::VoxEditGizmoOperations);
	_gizmoAllowAxisFlip = core::getVar(cfg::VoxEditGizmoAllowAxisFlip);
	_gizmoSnap = core::getVar(cfg::VoxEditGizmoSnap);
	_modelGizmo = core::getVar(cfg::VoxEditModelGizmo);
	_viewDistance = core::getVar(cfg::VoxEditViewdistance);
	_viewMode = core::getVar(cfg::VoxEditViewMode);
	_pivotMode = core::getVar(cfg::VoxEditGizmoPivot);
	_hideInactive = core::getVar(cfg::VoxEditHideInactive);
	_gridSize = core::getVar(cfg::VoxEditGridsize);
	_sceneMode = core::getVar(cfg::VoxEditSceneMode);
	_autoKeyFrame = core::getVar(cfg::VoxEditAutoKeyFrame);
	_localSpace = core::getVar(cfg::VoxEditLocalSpace);
	_renderNormals = core::getVar(cfg::RenderNormals);
	_animationPlaying = core::getVar(cfg::VoxEditAnimationPlaying);
	_clipping = core::getVar(cfg::GameModeClipping);
	_brushGizmo = core::getVar(cfg::VoxEditBrushGizmo);
	_viewportHud = core::getVar(cfg::VoxEditViewportHud);
	// Use the actual framebuffer pixel dimensions (not logical window size) to ensure
	// crisp rendering on HiDPI displays
	if (!initFrameBuffers()) {
		return false;
	}

	_camera.setRotationType(video::CameraRotationType::Target);
	_camera.setSize(_app->frameBufferDimension());
	if (viewModeAllViewports(_viewMode->intVal())) {
		_renderContext.renderMode = _sceneMode->boolVal() ? voxelrender::RenderMode::Scene : voxelrender::RenderMode::Edit;
	}
	resetCamera();

	return true;
}

// delay the resize a few frames to avoid performance issues while
// the user is resizing the window
void Viewport::delayResize(const math::Vec2i &frameBufferSize) {
	if (_resizeRequestSize == frameBufferSize) {
		return;
	}
	_resizeRequestSize = frameBufferSize;
	_resizeRequestSeconds = _nowSeconds + 0.2;

	resizeCamera(frameBufferSize);
}

math::Vec2f Viewport::dpiScale() const {
	const math::Vec2f &windowSize = _app->windowDimension();
	const math::Vec2f &windowFrameBufferSize = _app->frameBufferDimension();
	return windowFrameBufferSize / windowSize;
}

void Viewport::resizeCamera(const math::Vec2i &contentSize) {
	const math::Vec2f scale = dpiScale();
	const math::Vec2i cameraSize((float)contentSize.x * scale.x, (float)contentSize.y * scale.y);
	_camera.setSize(cameraSize);
}

void Viewport::resize(const math::Vec2i &contentSize) {
	resizeCamera(contentSize);
	// Apply DPI scaling so that the framebuffer matches the actual pixel resolution.
	// Without this, HiDPI displays create a framebuffer at logical (window) coordinates
	// that is smaller than what the camera expects, causing a pixelated/blurry viewport.
	const math::Vec2f scale = dpiScale();
	const math::Vec2i pixelSize((float)contentSize.x * scale.x, (float)contentSize.y * scale.y);
	_renderContext.resize(pixelSize);
	_modifierRenderContext.resize(pixelSize);
}

bool Viewport::isFixedCamera() const {
	return _camMode != voxelrender::SceneCameraMode::Free;
}

void Viewport::updateViewportInput() {
	const ImVec2 mouse = ImGui::GetIO().MousePos;
	updateCanvasInput({mouse.x, mouse.y});
}

bool Viewport::containsCanvas(const char *windowName, const math::Vec2f &position) const {
	return _visible && _windowTitle == windowName && position.x >= _canvasMin.x && position.y >= _canvasMin.y &&
		   position.x < _canvasMax.x && position.y < _canvasMax.y &&
		   (position.x >= _sliceControlsMax.x || position.y >= _sliceControlsMax.y);
}

bool Viewport::canvasRay(const math::Vec2f &position, math::Ray &ray) const {
	const math::Vec2f size = _canvasMax - _canvasMin;
	return camera().mouseRay(math::Vec4f(_canvasMin.x, _canvasMin.y, size.x, size.y), position, ray);
}

void Viewport::updateCanvasInput(const math::Vec2f &position) {
	_sceneMgr->modifier().setSliceMode(false);
	_sceneMgr->modifier().setSliceRegion(voxel::Region::InvalidRegion);
	const math::Vec2f mouse = canvasPosition(position);
	_sceneMgr->setMousePos((int)mouse.x, (int)mouse.y);
	_sceneMgr->setActiveCamera(&camera(), isFixedCamera());
	const math::Mat4f &worldToModel = math::inverse(_sceneMgr->worldMatrix(_renderContext.frame, _renderContext.applyTransforms()));
	_sceneMgr->trace(_renderContext.isSceneMode(), false, worldToModel);
	if (_renderContext.isSceneMode() && _sceneMgr->isAddNodeModeActive()) {
		_sceneMgr->updateAddNodeHover(_renderContext.frame);
	}
}

void Viewport::dragModel() {
	const ImGuiDragDropFlags flags = ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoPreviewTooltip;
	voxelui::ScenePreview *preview = voxelui::dragdrop::acceptModelPayload(flags);
	if (!preview || preview->empty() || _sceneMgr->isLocked() || _sceneMgr->isLoading()) {
		return;
	}
	const ImVec2 mouse = ImGui::GetIO().MousePos;
	math::Ray ray({}, {});
	if (!canvasRay({mouse.x, mouse.y}, ray)) {
		return;
	}
	const bool transforms = _renderContext.applyTransforms();
	const ModelPlacement placement = _sceneMgr->modelPlacement(ray, _camera.farPlane(), isSceneMode(), transforms,
															 preview->bounds());
	if (ImGui::GetDragDropPayload()->IsDelivery()) {
		const core::String name = core::string::extractFilename(preview->loadedPath());
		scenegraph::SceneGraph graph = preview->takeSceneGraph();
		_sceneMgr->importSceneGraph(graph, name, placement);
		return;
	}
	const scenegraph::SceneGraph &graph = _sceneMgr->sceneGraph();
	const scenegraph::SceneGraphNode &parent = graph.node(placement.parent);
	math::Mat4f matrix(1.0f);
	if (transforms) {
		matrix = graph.transformForFrame(parent, _renderContext.frame).worldMatrix();
	} else if (parent.isAnyModelNode()) {
		matrix = math::translate(parent.pivot() * math::Vec3f(graph.resolveRegion(parent).getDimensionsInVoxels()));
	}
	preview->renderOverlay(_renderContext, _camera, math::translate(matrix, placement.translation));
}

void Viewport::dragAndDrop() {
	if (ImGui::BeginDragDropTarget()) {
		if (!isSceneMode()) {
			if (const image::ImagePtr image = voxelui::dragdrop::acceptImagePayload()) {
				updateViewportInput();
				_sceneMgr->fillPlane(image);
			}
		}
		if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload(voxelui::dragdrop::PaletteIndexPayload)) {
			const int dragPalIdx = (int)(intptr_t)payload->Data;
			const int nodeId = _sceneMgr->sceneGraph().activeNode();
			if (scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraphNode(nodeId)) {
				if (node->visible() && node->isModelNode()) {
					updateViewportInput();
					Modifier &modifier = _sceneMgr->modifier();
					modifier.setCursorVoxel(voxel::createVoxel(node->palette(), dragPalIdx));
					modifier.beginBrush();
					auto callback = [nodeId, this](const voxel::Region &region, ModifierType type,
												   SceneModifiedFlags flags) {
						if (type == ModifierType::ColorPicker) {
							return;
						}
						_sceneMgr->modified(_sceneMgr->sceneGraph().uuid(nodeId), region, flags);
					};
					modifier.execute(_sceneMgr->sceneGraph(), *node, callback);
					modifier.endBrush();
				}
			}
		}
		dragModel();

		ImGui::EndDragDropTarget();
	}
}

void Viewport::renderViewportImage(const math::Vec2i &contentSize) {
	core_trace_scoped(ViewportImage);

	// Choose the correct framebuffer based on multisampling
	const video::FrameBuffer &scene = _renderContext.displayFrameBuffer();
	const video::FrameBuffer &displayFrameBuffer =
		isSceneMode() ? _fog.render(scene, camera(), _sceneMgr->sceneRuntime().hud().fog) : scene;

	// use the uv coords here to take a potential fb flip into account
	const math::Vec4f &uv = displayFrameBuffer.uv();
	const math::Vec2f uva(uv.x, uv.y);
	const math::Vec2f uvc(uv.z, uv.w);
	const video::TexturePtr &texture = displayFrameBuffer.texture(video::FrameBufferAttachment::Color0);
	ImGui::Image(texture->handle(), contentSize, uva, uvc);
}

void Viewport::renderSceneScriptHud() const {
	if (!isSceneMode()) {
		return;
	}
	const math::Vec2f size = _canvasMax - _canvasMin;
	sceneui::renderHud(_sceneMgr->sceneRuntime().hud(), camera(), {_canvasMin.x, _canvasMin.y, size.x, size.y});
}

void Viewport::renderCursorDetails() const {
	if (_viewportUIElementHovered) {
		return;
	}
	const Modifier &modifier = _sceneMgr->modifier();
	const int cursorDetailsLevel = _cursorDetails->intVal();
	if (cursorDetailsLevel == 0) {
		return;
	}

	const bool sliceActive = _sceneMgr->isSliceModeActive();
	const math::Vec3i &cursorPos = modifier.cursorPosition();
	if (sliceActive) {
		ImGui::TooltipText(_("Slice at %s: %i"), math::getCharForAxis(_sliceAxis),
						   cursorPos[math::getIndexForAxis(_sliceAxis)]);
	}
	if (cursorDetailsLevel == 1) {
		ImGui::TooltipText("%i:%i:%i", cursorPos.x, cursorPos.y, cursorPos.z);
		return;
	}

	const voxel::RawVolume *v = _sceneMgr->volume(_sceneMgr->activeNodeUUID());
	if (v == nullptr) {
		return;
	}
	if (cursorDetailsLevel == 2) {
		const math::Vec3i &mins = v->region().getLowerCorner();
		const math::Vec3i &size = v->region().getDimensionsInVoxels();
		ImGui::TooltipText(_("pos: %i:%i:%i"), mins.x, mins.y, mins.z);
		ImGui::TooltipText(_("size: %i:%i:%i"), size.x, size.y, size.z);
		ImGui::TooltipText(_("cursor: %i:%i:%i"), cursorPos.x, cursorPos.y, cursorPos.z);
		if (mins.x != 0 || mins.y != 0 || mins.z != 0) {
			const math::Vec3i relativePos = cursorPos - mins;
			ImGui::TooltipText(_("rel cursor: %i:%i:%i"), relativePos.x, relativePos.y, relativePos.z);
		}
	} else if (cursorDetailsLevel == 3) {
		const math::Vec3i &refPos = modifier.referencePosition();
		const math::Vec3i delta = math::abs(cursorPos - refPos);
		ImGui::TooltipText(_("dist: %i:%i:%i"), delta.x, delta.y, delta.z);
	}
}

void Viewport::renderCursor() {
	if (isSceneMode()) {
		return;
	}

	const Modifier &modifier = _sceneMgr->modifier();
	if (modifier.isMode(ModifierType::ColorPicker) || modifier.brushType() == BrushType::Select ||
		modifier.brushType() == BrushType::Paint) {
		ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
	} else if (modifier.brushType() == BrushType::Plane) {
		ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
	} else if (modifier.brushType() == BrushType::Text) {
		ImGui::SetMouseCursor(ImGuiMouseCursor_TextInput);
	}

	if (const Brush *brush = modifier.currentBrush()) {
		if (!brush->errorReason().empty()) {
			ImGui::TooltipTextUnformatted(brush->errorReason().c_str());
			return;
		}
	}

	renderCursorDetails();
}

bool Viewport::renderSlicer(const math::Vec2i &contentSize) {
	const scenegraph::SceneGraph &sceneGraph = _sceneMgr->sceneGraph();
	const int axis = math::getIndexForAxis(_sliceAxis);
	bool changed = false;
	if (const scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraphModelNodeByUUID(sceneGraph.activeNodeUUID())) {
		bool sliceActive = _sceneMgr->isSliceModeActive();
		const ImVec2 cursorStart = ImGui::GetCursorScreenPos();
		if (ImGui::Checkbox("##sliceactive", &sliceActive)) {
			if (!sliceActive) {
				_sceneMgr->setSliceRegion(voxel::Region::InvalidRegion);
			} else {
				const voxel::Region &nodeRegion = sceneGraph.resolveRegion(*node);
				math::Vec3i nodeMaxs = nodeRegion.getUpperCorner();
				math::Vec3i nodeMins = nodeRegion.getLowerCorner();
				nodeMaxs[axis] = nodeMins[axis];
				_sceneMgr->setSliceRegion({nodeMins, nodeMaxs});
			}
			changed = true;
		}
		_sliceControlsMax = ImGui::GetItemRectMax();
		if (ImGui::IsItemHovered()) {
			ImGui::SetItemTooltipUnformatted(_("Slice view"));
			_viewportUIElementHovered = true;
		}
		if (sliceActive) {
			const ImVec2 cursorEnd = ImGui::GetCursorScreenPos();
			const float usedHeight = cursorEnd.y - cursorStart.y;
			const voxel::Region &sliceRegion = _sceneMgr->sliceRegion();
			math::Vec3i mins = sliceRegion.getLowerCorner();
			const voxel::Region &nodeRegion = sceneGraph.resolveRegion(*node);
			if (ImGui::VSliderInt("##slicepos", {ImGui::Size(3.0f), (float)contentSize.y - usedHeight}, &mins[axis],
								  nodeRegion.getLowerY(), nodeRegion.getUpperY())) {
				changed = true;
			}
			const ImVec2 sliderMax = ImGui::GetItemRectMax();
			_sliceControlsMax.x = math::max(_sliceControlsMax.x, sliderMax.x);
			_sliceControlsMax.y = sliderMax.y;
			if (ImGui::IsItemHovered()) {
				_viewportUIElementHovered = true;
			}
			math::Vec3i nodeMaxs = nodeRegion.getUpperCorner();
			math::Vec3i nodeMins = nodeRegion.getLowerCorner();
			nodeMaxs[axis] = mins[axis];
			nodeMins[axis] = mins[axis];
			_sceneMgr->setSliceRegion({nodeMins, nodeMaxs});
		}
	}
	return changed;
}

void Viewport::renderViewport() {
	core_trace_scoped(Viewport);
	math::Vec2i contentSize = ImGui::GetContentRegionAvail();
	ImVec2 cursorPos = ImGui::GetCursorPos();
	const float headerSize = cursorPos.y;
	if (setupFrameBuffer(contentSize)) {
		_camera.update(_app->deltaFrameSeconds());

		renderToFrameBuffer();
		renderSlicer(contentSize);
		ImGui::SetCursorPos(cursorPos);
		renderViewportImage(contentSize);
		const ImVec2 canvasMin = ImGui::GetItemRectMin();
		const ImVec2 canvasMax = ImGui::GetItemRectMax();
		_canvasMin = {canvasMin.x, canvasMin.y};
		_canvasMax = {canvasMax.x, canvasMax.y};
		renderIK();
		renderSceneScriptHud();
		const bool modifiedRegion = renderGizmo(camera(), headerSize, contentSize);

		if (_sceneMgr->isLoading()) {
			renderCenteredProgress(_("Loading"), _sceneMgr->loadingProgress(), _sceneMgr->loadingProgressText());
		} else if (_sceneMgr->isSceneJobRunning()) {
			renderCenteredProgress(_("Working"), _sceneMgr->sceneJobProgress(), _sceneMgr->sceneJobProgressText());
			if (ImGui::Button(_("Cancel"))) {
				_sceneMgr->cancelSceneJob();
			}
		} else if (ImGui::IsItemHovered() && !modifiedRegion) {
			renderCursor();
			updateViewportInput();
			_hovered = true;
		}

		dragAndDrop();
		if (isSceneMode()) {
			sceneui::render(_sceneMgr->sceneRuntime(), _sceneMgr->sceneGraph(), _sceneAssets, _canvasMin,
							_canvasMax - _canvasMin);
		}
	}
	renderSceneJobQueue(*_sceneMgr.get());
}

void Viewport::renderHud() {
	if (!_visible || !_viewportHud->boolVal()) {
		return;
	}
	const ImVec2 contentSize(_camera.size().x, _camera.size().y);
	const float headerSize = _size.y - contentSize.y;
	viewporthud::render(_sceneMgr, isSceneMode(), _pos, contentSize, headerSize);
}

bool Viewport::isGameMode() const {
	return _clipping->boolVal() && _camera.rotationType() == video::CameraRotationType::Eye;
}

bool Viewport::isSceneMode() const {
	return _renderContext.isSceneMode();
}

void Viewport::toggleScene() {
	if (!viewModeAllViewports(_viewMode->intVal())) {
		return;
	}
	if (isSceneMode()) {
		setRenderMode(voxelrender::RenderMode::Edit);
	} else {
		setRenderMode(voxelrender::RenderMode::Scene);
	}
}

void Viewport::setRenderMode(voxelrender::RenderMode renderMode) {
	_renderContext.renderMode = renderMode;
}

void Viewport::toggleVideoRecording() {
	if (_captureTool.isRecording()) {
		Log::debug("Stop recording");
		stopVideoRecording();
		return;
	}
	auto callback = [this](const core::String &file, const io::FormatDescription *desc) {
		const math::Vec2i &dim = _renderContext.frameBuffer.dimension();
		if (_captureTool.startRecording(file.c_str(), dim.x, dim.y, sound::SoundManager::SceneCaptureRate,
									   sound::SoundManager::SceneCaptureChannels) &&
			_captureTool.recordsAudio()) {
			_capturingSceneAudio = _sceneMgr->soundManager().startSceneCapture();
			if (!_capturingSceneAudio) {
				Log::warn("Scene audio is unavailable for this recording");
			}
		}
	};
	const char *filename = "video.avi";
	if (_captureTool.type() == image::CaptureType::MPEG2) {
		filename = "video.mpeg2";
	} else if (_captureTool.type() == image::CaptureType::GIF) {
		filename = "video.gif";
	}
	video::WindowedApp::getInstance()->saveDialog(callback, {}, nullptr, filename);
}

void Viewport::stopVideoRecording() {
	if (_capturingSceneAudio) {
		_sceneMgr->soundManager().stopSceneCapture();
		_capturingSceneAudio = false;
	}
	_captureTool.stopRecording();
}

void Viewport::menuBarPolygonModeOptions() {
	const char *polygonModes[] = {_("Points"), _("Lines"), _("Solid")};
	static_assert(lengthof(polygonModes) == (int)video::PolygonMode::Max, "Array size doesn't match enum values");
	const int currentPolygonMode = (int)camera().polygonMode();
	if (ImGui::BeginCombo(_("Render mode"), polygonModes[currentPolygonMode])) {
		for (int n = 0; n < lengthof(polygonModes); n++) {
			const bool isSelected = (currentPolygonMode == n);
			if (ImGui::Selectable(polygonModes[n], isSelected)) {
				camera().setPolygonMode((video::PolygonMode)n);
			}
			if (isSelected) {
				ImGui::SetItemDefaultFocus();
			}
		}
		ImGui::EndCombo();
	}
}

void Viewport::menuBarCaptureOptions() {
	const char *icon = ICON_LC_CLAPPERBOARD;
	const char *text = _("Video");
	if (_captureTool.isRecording()) {
		icon = ICON_LC_CIRCLE_STOP;
		text = _("Stop recording");
	} else if (!_captureTool.hasFinished()) {
		icon = ICON_LC_LOADER_CIRCLE;
		text = _("Finishing...");
	}
	if (ImGui::IconMenuItem(icon, text)) {
		toggleVideoRecording();
	}
	const uint32_t pendingFrames = _captureTool.pendingFrames();
	if (pendingFrames > 0u) {
		ImGui::SameLine();
		ImGui::Text(_("Pending frames: %u"), pendingFrames);
	} else {
		ImGui::TooltipText(_("Recording at %i fps\nPending frames: %u"),
						   _captureTool.fps(), pendingFrames);
	}
}

void Viewport::menuBarScreenshotOptions(command::CommandExecutionListener *listener) {
	if (_screenshotCommand.empty()) {
		_screenshotCommand = core::String::format("screenshot %i", _id);
	}
	ImGui::CommandIconMenuItem(ICON_LC_CAMERA, _("Screenshot"), _screenshotCommand.c_str(), listener);
}

void Viewport::menuBarView(command::CommandExecutionListener *listener) {
	if (ImGui::BeginIconMenu(ICON_LC_EYE, _("View"))) {
		menuBarScreenshotOptions(listener);
		menuBarCaptureOptions();
		ImGui::CommandIconMenuItem(ICON_LC_VIDEO, _("Reset camera"), "camera_reset", true, listener);
		CameraPanel::cameraOptions(listener, camera(), _camMode);
		menuBarPolygonModeOptions();
		MenuBar::viewportOptions(*_sceneMgr.get());
		ImGui::EndMenu();
	}
}

void Viewport::menuBarRenderModeToggle() {
	if (!viewModeAllViewports(_viewMode->intVal())) {
		return;
	}
	bool sceneMode = isSceneMode();
	if (ImGui::Checkbox(_("Scene Mode"), &sceneMode)) {
		if (sceneMode) {
			_renderContext.renderMode = voxelrender::RenderMode::Scene;
		} else {
			_renderContext.renderMode = voxelrender::RenderMode::Edit;
		}
		_sceneMode->setVal(sceneMode);
	}
	if (!sceneMode) {
		ImGui::SameLine();
		ImGui::Checkbox(_("Apply transforms"), &_renderContext.applyTransformsInEditMode);
	}
}

void Viewport::menuBarMementoOptions(command::CommandExecutionListener *listener) {
	const memento::MementoHandler &mementoHandler = _sceneMgr->mementoHandler();
	ImGui::CommandIconMenuItem(ICON_LC_UNDO, _("Undo"), "undo", mementoHandler.canUndo(), listener);
	ImGui::CommandIconMenuItem(ICON_LC_REDO, _("Redo"), "redo", mementoHandler.canRedo(), listener);
}

void Viewport::menuBarRecentColors() {
	if (isSceneMode()) {
		return;
	}
	// TODO: UI: don't allow to overlap any of the toolbar menu items on the left side. collapse the colors into a single menu entry and show the
	// colors in a popup or something liek that.
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	const scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraphModelNode(nodeId);
	if (node == nullptr) {
		return;
	}

	const uint8_t currentIdx = _sceneMgr->modifier().cursorVoxel().getColor();
	const color::RGBA currentColor = node->palette().color(currentIdx);
	if (currentColor != _lastTrackedColor || _recentColors.empty()) {
		_lastTrackedColor = currentColor;
		_recentColors.push(currentColor);
	}

	if (_recentColors.empty()) {
		return;
	}

	const palette::Palette &palette = node->palette();
	const float height = ImGui::GetFrameHeight();
	const float spacing = ImGui::GetStyle().ItemSpacing.x;
	const float elementWidth = height + spacing;
	const float availWidth = ImGui::GetContentRegionAvail().x;
	if (availWidth < elementWidth) {
		return;
	}

	const size_t maxColors = (size_t)(availWidth / elementWidth);
	const size_t count = _recentColors.size() < maxColors ? _recentColors.size() : maxColors;
	if (count <= 0) {
		return;
	}
	ImGui::SameLine(ImGui::GetWindowWidth() - (count * elementWidth));

	for (size_t i = 0; i < count; ++i) {
		const color::RGBA color = _recentColors[i];
		char id[32];
		core::String::formatBuf(id, sizeof(id), "##recentcol%i", (int)i);
		if (ImGui::ColorButton(id, ImColor(color.rgba), ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoPicker, ImVec2(height, height))) {
			const int palIdx = palette.getClosestMatch(color);
			if (palIdx != palette::PaletteColorNotFound) {
				_sceneMgr->modifier().setCursorVoxel(voxel::createVoxel(palette, palIdx));
			}
		}
		if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID)) {
			ImVec4 col_rgb = ImColor(color.rgba);
			ImGui::SetDragDropPayload(voxelui::dragdrop::RGBAPayload, &col_rgb, sizeof(float) * 4, ImGuiCond_Once);
			const ImVec2 rectMins = ImGui::GetCursorScreenPos();
			const ImVec2 rectMaxs(rectMins.x + height, rectMins.y + height);
			ImGui::GetWindowDrawList()->AddRectFilled(rectMins, rectMaxs, ImColor(color.rgba));
			ImGui::Dummy(ImVec2(height, height));
			ImGui::EndDragDropSource();
		}
	}
}

void Viewport::renderMenuBar(command::CommandExecutionListener *listener) {
	core_trace_scoped(Menubar);
	if (ImGui::BeginMenuBar()) {
		menuBarMementoOptions(listener);
		ImGui::Dummy(ImVec2(20, 0));
		CameraPanel::cameraProjectionCombo(camera());
		CameraPanel::cameraModeCombo(listener, _camMode);
		menuBarRenderModeToggle();
		menuBarView(listener);
		menuBarRecentColors();

		ImGui::EndMenuBar();
	}
}

void Viewport::update(double nowSeconds, command::CommandExecutionListener *listener) {
	core_trace_scoped(ViewportPanel);
	_camera.setFarPlane(_viewDistance->floatVal());

	_viewportUIElementHovered = false;
	_hovered = false;
	_visible = false;
	_canvasMin = _canvasMax = math::Vec2f(0.0f);
	_sliceControlsMax = ImVec2(0.0f, 0.0f);
	_cameraManipulated = false;
	_nowSeconds = nowSeconds;

	{
		const scenegraph::FrameIndex currentFrame = _sceneMgr->currentFrame();
		const bool frameChanged = currentFrame != _lastFrameIdx;
		_lastFrameIdx = currentFrame;
		const scenegraph::SceneGraphNodeCamera *activeCam = _sceneMgr->activeCameraNode();
		if (activeCam && (frameChanged || _animationPlaying->boolVal() || _lastActiveCameraNodeId != activeCam->id())) {
			_lastActiveCameraNodeId = activeCam->id();
			_camera = voxelrender::toCamera(_camera.size(), _sceneMgr->sceneGraph(), *activeCam, currentFrame);
		} else if (!activeCam) {
			_lastActiveCameraNodeId = InvalidNodeId;
		}
	}

	ui::ScopedStyle style;
	style.setWindowRounding(0.0f);
	style.setWindowBorderSize(0.0f);
	style.setWindowPadding(ImVec2(0.0f, 0.0f));
	const int sceneWindowFlags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
								 ImGuiWindowFlags_MenuBar | ImGuiWindowFlags_NoFocusOnAppearing;

	_renderContext.renderNormals = _renderNormals->boolVal();

	const bool sceneMode = isSceneMode();
	if (_windowTitle.empty() || _cachedTitleSceneMode != sceneMode || _cachedTitleCamMode != _camMode) {
		_cachedTitleSceneMode = sceneMode;
		_cachedTitleCamMode = _camMode;
		const char *modeStr = sceneMode ? _("SceneMode") : _("EditMode");
		if (_detailedTitle) {
			_windowTitle = core::String::format("%s %s%s", _(voxelrender::SceneCameraModeStr[(int)_camMode]), modeStr,
												_uiId.c_str());
		} else {
			_windowTitle = core::String::format("%s%s", modeStr, _uiId.c_str());
		}
	}
	if (ImGui::Begin(_windowTitle.c_str(), nullptr, sceneWindowFlags)) {
		_pos = ImGui::GetWindowPos();
		_size = ImGui::GetWindowSize();
		_visible = true;
		renderMenuBar(listener);
		renderViewport();
	}
	ImGui::End();

	if (_captureTool.isRecording()) {
		if (_captureTool.shouldCaptureFrame(_nowSeconds)) {
			_captureTool.enqueueFrame(renderToImage("**video**"), _nowSeconds, [this](uint8_t *pcm, int size) {
				return _capturingSceneAudio ? _sceneMgr->soundManager().readSceneCapture(pcm, size) : 0;
			});
		}
	} else if (_captureTool.hasFinished()) {
		_captureTool.flush();
	}
}

bool Viewport::initGame() {
	_windowTitle = core::String::format("%s%s", _("Game View"), _uiId.c_str());
	if (!_renderContext.init(_app->frameBufferDimension())) {
		return false;
	}
	_renderContext.enableBloom = core::getVar(cfg::ClientBloom)->boolVal();
	_camera.setSize(_app->frameBufferDimension());
	return true;
}

bool Viewport::handleGameTouch(const SDL_TouchFingerEvent &event) {
	const math::Vec2f size = _canvasMax - _canvasMin;
	return _gameTouch.handle(event, {_canvasMin.x, _canvasMin.y, size.x, size.y}, _windowTitle.c_str());
}

bool Viewport::updateGame(double nowSeconds, sceneui::SceneNetworkMenu &networkMenu,
						  const core::Function<bool()> &menuBar) {
	const scenegraph::SceneGraph &graph = *_sceneMgr->playScene();
	const ImGuiViewport &viewport = *ImGui::GetMainViewport();
	ImGui::SetNextWindowPos(viewport.WorkPos);
	ImGui::SetNextWindowSize(viewport.WorkSize);
	ImGui::SetNextWindowViewport(viewport.ID);
	if (!_visible) {
		ImGui::SetNextWindowFocus();
	}
	ui::ScopedStyle style;
	style.setWindowPadding(ImVec2(0, 0));
	style.setWindowBorderSize(0.0f);
	const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoDocking |
								   ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_MenuBar;
	bool stop = false;
	_visible = ImGui::Begin(_windowTitle.c_str(), nullptr, flags);
	if (_visible) {
		if (ImGui::BeginMenuBar()) {
			stop = menuBar();
			ImGui::EndMenuBar();
		}
		const ImVec2 origin = ImGui::GetCursorScreenPos();
		const ImVec2 available = ImGui::GetContentRegionAvail();
		scenegraph::ISceneRuntime &runtime = _sceneMgr->sceneRuntime();
		runtime.input().uiSize = {available.x, available.y};
		if (!stop && available.x >= 1.0f && available.y >= 1.0f) {
			const math::Vec2f previousSize = _canvasMax - _canvasMin;
			if (ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)) {
				_gameTouch.cancel();
			}
			_gameTouch.collect(runtime.input(), _camera, {_canvasMin.x, _canvasMin.y, previousSize.x, previousSize.y});
			const video::TouchGesture gesture = runtime.input().gesture;
			_sceneMgr->updatePlay(nowSeconds);
			const math::Vec4f view = sceneui::gameViewport(runtime, {origin.x, origin.y, available.x, available.y});
			const math::Vec2i size(view.z, view.w);
			const math::Vec2i pixels = math::max(math::Vec2i(1), math::Vec2i(math::Vec2f(size) * dpiScale()));
			_renderContext.resize(pixels);
			const scenegraph::FrameIndex frame = _sceneMgr->playFrame();
			if (sceneui::updateGameCamera(_camera, _gameCameraState, graph, frame, runtime.hud(), pixels,
										  _app->deltaFrameSeconds())) {
				sceneui::navigateGameCamera(_camera, view, runtime.hud().cameraKeyboardPan);
				sceneui::SceneTouch::navigate(_camera, gesture);
				_camera.update(0.0);
			}
			video::clearColor(color::Clear());
			_sceneMgr->renderPlay(_renderContext, _camera);
			ImGui::SetCursorScreenPos({view.x, view.y});
			renderViewportImage(size);
			const ImVec2 min = ImGui::GetItemRectMin();
			const ImVec2 max = ImGui::GetItemRectMax();
			_canvasMin = {min.x, min.y};
			_canvasMax = {max.x, max.y};
			renderSceneScriptHud();
			sceneui::render(runtime, graph, _sceneAssets, {origin.x, origin.y}, {available.x, available.y}, &networkMenu);
			stop = runtime.hud().leaveGame;
		}
	}
	ImGui::End();
	return stop;
}

void Viewport::shutdown() {
	_fog.shutdown();
	_sceneAssets.clear();
	stopVideoRecording();
	_captureTool.abort();
	_renderContext.shutdown();
	_modifierRenderContext.shutdown();
}

image::ImagePtr Viewport::renderToImage(const char *imageName) {
	const bool prevBloom = _renderContext.enableBloom;
	const core::VarPtr &bloomVar = core::getVar(cfg::ClientBloom);
	_renderContext.enableBloom = bloomVar != nullptr && bloomVar->boolVal();
	_sceneMgr->render(_renderContext, _modifierRenderContext, camera(), SceneManager::RenderScene);
	_renderContext.enableBloom = prevBloom;
	video::FrameBuffer &display = _renderContext.displayFrameBuffer();
	return display.image(imageName, video::FrameBufferAttachment::Color0);
}

bool Viewport::saveImage(const char *filename) {
	const image::ImagePtr &image = renderToImage(filename);
	if (!image) {
		Log::error("Failed to read texture");
		return false;
	}
	const io::FilePtr &file = io::filesystem()->open(image->name(), io::FileMode::SysWrite);
	io::FileStream stream(file);
	if (!stream.valid()) {
		return false;
	}
	return image->writePNG(stream);
}

void Viewport::setCamMode(voxelrender::SceneCameraMode mode) {
	_camMode = mode;
	resetCamera();
}

void Viewport::resetCamera() {
	const scenegraph::SceneGraph &sceneGraph = _sceneMgr->sceneGraph();
	voxel::Region region;

	const core::UUID &activeNodeUUID = sceneGraph.activeNodeUUID();
	if (_renderContext.applyTransforms()) {
		if (sceneGraph.hasNode(activeNodeUUID)) {
			scenegraph::SceneGraphNode &node = sceneGraph.node(activeNodeUUID);
			scenegraph::KeyFrameIndex keyFrameIndex = node.keyFrameForFrame(_sceneMgr->currentFrame());
			region = sceneGraph.sceneRegion(node, keyFrameIndex);
		} else {
			region = sceneGraph.sceneRegion(_sceneMgr->currentFrame(), true);
		}
	} else if (const voxel::RawVolume *v = _sceneMgr->volume(activeNodeUUID)) {
		// active node has a volume - use that region
		region = v->region();
	} else {
		// center an the accumulated region of the scene - without transforms - we are not in scene mode, but model mode
		region = sceneGraph.region();
	}
	const video::CameraRotationType rotationType = _camera.rotationType();
	voxelrender::SceneCameraMode cameraMode = _camMode;
	if (isGameMode()) {
		cameraMode = voxelrender::SceneCameraMode::Top;
	}
	voxelrender::configureCamera(_camera, region, cameraMode, _viewDistance->floatVal());
	_camera.setRotationType(rotationType);
	_sceneMgr->cameraMovement().updateBodyPosition(_camera);
	_sceneMgr->cameraMovement().body().velocity = math::Vec3f(0.0f);
}


bool Viewport::setupFrameBuffer(const math::Vec2i &contentSize) {
	if (contentSize.x <= 0 || contentSize.y <= 0) {
		return false;
	}
	// Compare against the DPI-scaled pixel size (the framebuffer is now stored at pixel resolution)
	const math::Vec2f scale = dpiScale();
	const math::Vec2i pixelSize((float)contentSize.x * scale.x, (float)contentSize.y * scale.y);
	if (_renderContext.frameBuffer.dimension() == pixelSize) {
		return _renderContext.updateMultisampling() && _modifierRenderContext.updateMultisampling();
	}
	if (_resizeRequestSeconds > 0.0 && _resizeRequestSeconds < _nowSeconds) {
		resize(contentSize);
		_resizeRequestSeconds = 0.0;
		return true;
	}
	delayResize(contentSize);
	return true;
}

void Viewport::reset() {
	if (_transformMementoLocked) {
		Log::debug("Unlock memento state in reset()");
		_sceneMgr->mementoHandler().unlock();
		_sceneMgr->modifier().unlock();
		_transformMementoLocked = false;
	}
}

void Viewport::unlock(const scenegraph::SceneGraphNode &node, scenegraph::KeyFrameIndex keyFrameIdx) {
	if (!_transformMementoLocked) {
		return;
	}
	Log::debug("Unlock memento state");
	memento::MementoHandler &mementoHandler = _sceneMgr->mementoHandler();
	mementoHandler.unlock();
	_sceneMgr->modifier().unlock();
	if (keyFrameIdx == InvalidKeyFrame) {
		// there is no valid key frame idx given in edit mode
		mementoHandler.markModification(_sceneMgr->sceneGraph(), node, node.region());
	} else {
		if (!math::equal(_transformLocalMatrix, node.transform(keyFrameIdx).localMatrix())) {
			// we have a valid key frame idx in scene mode
			mementoHandler.markNodeTransform(_sceneMgr->sceneGraph(), node);
			_transformLocalMatrix = math::Mat4f(1.0f);
		}
	}
	_transformMementoLocked = false;
}

void Viewport::lock(const scenegraph::SceneGraphNode &node, scenegraph::KeyFrameIndex keyFrameIdx) {
	if (_transformMementoLocked) {
		return;
	}
	Log::debug("Lock memento state");
	memento::MementoHandler &mementoHandler = _sceneMgr->mementoHandler();
	mementoHandler.lock();
	_sceneMgr->modifier().lock();
	_transformMementoLocked = true;
	if (keyFrameIdx == InvalidKeyFrame) {
		_transformLocalMatrix = math::Mat4f(1.0f);
	} else {
		_transformLocalMatrix = node.transform(keyFrameIdx).localMatrix();
	}
}

void Viewport::updateGizmoValues(const scenegraph::SceneGraphNode &node, scenegraph::KeyFrameIndex keyFrameIdx,
								 const math::Mat4f &matrix) {
	if (ImGuizmo::IsUsing()) {
		lock(node, keyFrameIdx);
		math::Vec3f scale;
		math::Vec3f translation;
		math::Quatf orientation;
		math::Vec3f skew;
		math::Vec4f perspective;
		math::decompose(matrix, scale, orientation, translation, skew, perspective);
		if (math::all(math::greaterThan(scale, math::Vec3f(0)))) {
			_bounds.maxs = _boundsNode.maxs * scale;
		}
	} else if (_transformMementoLocked) {
		unlock(node, keyFrameIdx);
		if (!node.isModelNode()) {
			return;
		}
		const voxel::Region &region = node.region();
		const voxel::Region newRegion(region.getLowerCorner(),
									  region.getLowerCorner() + math::Vec3i(math::ceil(_bounds.maxs)) - 1);
		if (newRegion.isValid() && region != newRegion) {
			_sceneMgr->nodeResize(node.uuid(), newRegion);
			updateBounds(node);
		}
	}
}

bool Viewport::wantGizmo() const {
	if (isSceneMode()) {
		return true;
	}
	const scenegraph::SceneGraph &sceneGraph = _sceneMgr->sceneGraph();
	if (sceneGraph.hasNode(sceneGraph.activeNode())) {
		const scenegraph::SceneGraphNode &node = sceneGraph.node(sceneGraph.activeNode());
		if (node.isPointNode() || node.isParticleEmitterNode() || node.isCameraNode() || node.isLightNode()) {
			return true;
		}
	}
	if (_modelGizmo->boolVal()) {
		return true;
	}
	return false;
}

uint32_t Viewport::gizmoOperation(const scenegraph::SceneGraphNode &node) const {
	if (node.isPointNode() && _sceneMgr->sceneGraph().isEffector(node.uuid())) {
		return ImGuizmo::TRANSLATE;
	}
	if (node.isLightNode() || (isSceneMode() && !_pivotMode->boolVal())) {
		// create reference mode - only allow translation
		if (node.isModelNode() && _sceneMgr->isCreateReferencePressed()) {
			return ImGuizmo::TRANSLATE;
		}

		const uint32_t mask = _gizmoOperations->intVal();
		uint32_t operation = 0;
		if (mask & GizmoOperation_Translate) {
			operation |= ImGuizmo::TRANSLATE;
		}
		if (mask & GizmoOperation_Bounds) {
			operation |= ImGuizmo::BOUNDS;
		}
		if (mask & GizmoOperation_Scale) {
			operation |= ImGuizmo::SCALE;
		}
		if (mask & GizmoOperation_Rotate) {
			operation |= ImGuizmo::ROTATE;
		}
		return operation;
	}
	return ImGuizmo::TRANSLATE;
}

math::Mat4f Viewport::gizmoMatrix(const scenegraph::SceneGraphNode &node, scenegraph::KeyFrameIndex &keyFrameIdx) const {
	const scenegraph::SceneGraph &sceneGraph = _sceneMgr->sceneGraph();
	if (!isSceneMode() && node.isAnyModelNode()) {
		const voxel::Region &region = sceneGraph.resolveRegion(node);
		return math::translate(region.getLowerCornerf());
	}
	keyFrameIdx = node.keyFrameForFrame(_sceneMgr->currentFrame());
	if (_autoKeyFrame->boolVal() && node.isPointNode() && sceneGraph.isEffector(node.uuid())) {
		return sceneGraph.transformForFrame(node, _sceneMgr->currentFrame()).worldMatrix();
	}
	const scenegraph::SceneGraphTransform &transform = node.transform(keyFrameIdx);
	return transform.worldMatrix();
}

uint32_t Viewport::gizmoMode() const {
	return _localSpace->boolVal() ? ImGuizmo::MODE::LOCAL : ImGuizmo::MODE::WORLD;
}

void Viewport::updateBounds(const scenegraph::SceneGraphNode &node) {
	const scenegraph::SceneGraph &sceneGraph = _sceneMgr->sceneGraph();
	const voxel::Region &region = sceneGraph.resolveRegion(node);
	_bounds.mins = region.getLowerCornerf();
	_bounds.maxs = region.getUpperCornerf() + 1.0f;
}

const float *Viewport::gizmoBounds(const scenegraph::SceneGraphNode &node) {
	const float *boundsPtr = nullptr;
	if (isSceneMode() && node.isModelNode() && (_gizmoOperations->uintVal() & GizmoOperation_Bounds) != 0) {
		if (!ImGuizmo::IsUsing()) {
			updateBounds(node);
		}
		boundsPtr = math::value_ptr(_bounds.mins);
	}
	return boundsPtr;
}

bool Viewport::gizmoManipulate(const video::Camera &camera, const float *boundsPtr, math::Mat4f &matrix,
							   math::Mat4f &deltaMatrix, uint32_t operation) const {
	static const float boundsSnap[] = {1.0f, 1.0f, 1.0f};
	float *mPtr = math::value_ptr(matrix);
	float *dMatPtr = math::value_ptr(deltaMatrix);
	const ImGuizmo::OPERATION op = (ImGuizmo::OPERATION)operation;
	const ImGuizmo::MODE mode = (ImGuizmo::MODE)gizmoMode();
	const float *vMatPtr = math::value_ptr(camera.viewMatrix());
	const float *pMatPtr = math::value_ptr(camera.projectionMatrix());
	const math::Vec3i gridRes = parseGridResolution(_gridSize->strVal());
	const float snap[]{(float)gridRes.x, (float)gridRes.y, (float)gridRes.z};
	const float *snapPtr = _gizmoSnap->boolVal() ? snap : nullptr;
	return ImGuizmo::Manipulate(vMatPtr, pMatPtr, op, mode, mPtr, dMatPtr, snapPtr, boundsPtr, boundsSnap);
}

static math::Mat4f parentWorldMatrix(const scenegraph::SceneGraph &sceneGraph, const scenegraph::SceneGraphNode &node,
								   scenegraph::KeyFrameIndex keyFrameIdx) {
	const scenegraph::SceneGraphNode *parentNode = sceneGraph.parentNode(node);
	if (parentNode == nullptr || keyFrameIdx == InvalidKeyFrame) {
		return math::Mat4f(1.0f);
	}
	if (const scenegraph::SceneGraphKeyFrame *keyFrame = node.keyFrame(keyFrameIdx)) {
		const scenegraph::KeyFrameIndex parentKeyFrameIdx = parentNode->keyFrameForFrame(keyFrame->frameIdx);
		if (parentKeyFrameIdx == InvalidKeyFrame) {
			return math::Mat4f(1.0f);
		}
		return parentNode->transform(parentKeyFrameIdx).worldMatrix();
	}
	return math::Mat4f(1.0f);
}

// https://github.com/vengi-voxel/vengi/issues/611
void Viewport::manipulatePivot(scenegraph::SceneGraphNode &node, const math::Mat4f &deltaMatrix) {
	const voxel::Region &region = _sceneMgr->sceneGraph().resolveRegion(node);
	const math::Vec3f size = region.getDimensionsInVoxels();
	const math::Vec3f worldDelta(deltaMatrix[3]);
	// The delta from ImGuizmo is in world space. The pivot is in the node's local
	// (unrotated) space, so we need to undo the node's rotation to get the correct
	// axis-aligned delta for the pivot adjustment.
	const scenegraph::KeyFrameIndex keyFrameIdx = node.keyFrameForFrame(_sceneMgr->currentFrame());
	const math::Mat4f &worldMat = node.transform(keyFrameIdx).worldMatrix();
	const math::Mat3f rotation(worldMat);
	const math::Vec3f localDelta = math::inverse(rotation) * worldDelta;
	const math::Vec3f pivot = localDelta / size;
	_sceneMgr->nodeUpdatePivot(node.uuid(), node.pivot() + pivot);
}

void Viewport::manipulateNodeTransform(const scenegraph::SceneGraph &sceneGraph, scenegraph::SceneGraphNode &node,
									   scenegraph::KeyFrameIndex &keyFrameIdx, const math::Mat4f &worldMatrix) {
	const bool autoKeyFrame = _autoKeyFrame->boolVal();
	// check if a new keyframe should get generated automatically
	const scenegraph::FrameIndex frameIdx = _sceneMgr->currentFrame();
	if (autoKeyFrame && node.keyFrame(keyFrameIdx).frameIdx != frameIdx) {
		if (_sceneMgr->nodeAddKeyFrame(node.uuid(), frameIdx)) {
			const scenegraph::KeyFrameIndex newKeyFrameIdx = node.keyFrameForFrame(frameIdx);
			core_assert(newKeyFrameIdx != keyFrameIdx);
			core_assert(newKeyFrameIdx != InvalidKeyFrame);
			keyFrameIdx = newKeyFrameIdx;
		}
	}
	const math::Mat4f &worldParentMatrix = parentWorldMatrix(sceneGraph, node, keyFrameIdx);
	math::Mat4f newLocalMatrix = math::inverse(worldParentMatrix) * worldMatrix;

	// Apply IK constraint clamping if the node has an IK constraint
	const scenegraph::IKConstraint *constraint = node.ikConstraint();
	if (constraint != nullptr) {
		math::Vec3f scale;
		math::Vec3f translation;
		math::Quatf orientation;
		math::Vec3f skew;
		math::Vec4f perspective;
		math::decompose(newLocalMatrix, scale, orientation, translation, skew, perspective);

		orientation = scenegraph::IKSolver::clampOrientation(orientation, *constraint);
		newLocalMatrix = math::translate(translation) * math::mat4_cast(orientation) * math::scale(scale);
	}

	_sceneMgr->nodeUpdateTransform(node.uuid(), newLocalMatrix, keyFrameIdx, true);
}

void Viewport::manipulateNodeVolumeRegion(scenegraph::SceneGraphNode &node, const math::Mat4f &worldMatrix) {
	const math::Vec3i shift = math::Vec3f(worldMatrix[3]) - node.region().getLowerCornerf();
	_sceneMgr->nodeShift(node.uuid(), shift);
}

bool Viewport::runGizmo(const video::Camera &camera) {
	const scenegraph::SceneGraph &sceneGraph = _sceneMgr->sceneGraph();
	int activeNode = sceneGraph.activeNode();
	if (activeNode == InvalidNodeId) {
		reset();
		return false;
	}
	const bool sceneMode = isSceneMode();
	scenegraph::SceneGraphNode &node = sceneGraph.node(activeNode);
	const bool transformNode = node.isPointNode() || node.isParticleEmitterNode() || node.isCameraNode() || node.isLightNode();
	if (!sceneMode && !node.isModelNode() && !transformNode) {
		reset();
		return false;
	}

	if (!wantGizmo()) {
		return false;
	}

	scenegraph::KeyFrameIndex keyFrameIdx = InvalidKeyFrame;
	math::Mat4f worldMatrix = gizmoMatrix(node, keyFrameIdx);
	math::Mat4f deltaMatrix(1.0f);
	const float *boundsPtr = gizmoBounds(node);
	const uint32_t operation = gizmoOperation(node);
	const bool manipulated = gizmoManipulate(camera, boundsPtr, worldMatrix, deltaMatrix, operation);
	updateGizmoValues(node, keyFrameIdx, worldMatrix);
	if (_sceneMgr->isCreateReferencePressed() && node.isModelNode()) {
		ImGui::TooltipTextUnformatted(_("Create a reference node"));
	}
	if (!manipulated) {
		return false;
	}
	if (sceneMode || transformNode) {
		if (_pivotMode->boolVal() && node.isModelNode()) {
			manipulatePivot(node, deltaMatrix);
		} else {
			manipulateNodeTransform(sceneGraph, node, keyFrameIdx, worldMatrix);
		}
		return false;
	}

	manipulateNodeVolumeRegion(node, worldMatrix);
	// only true in edit mode
	return true;
}

bool Viewport::runBrushGizmo(const video::Camera &camera, float headerSize) {
	return !isSceneMode() && drawBrushHandles(_sceneMgr->modifier(), camera, headerSize, dpiScale(), _id);
}

void Viewport::renderCameraManipulator(video::Camera &camera, float headerSize) {
	if (isFixedCamera()) {
		return;
	}
	ImVec2 position = ImGui::GetWindowPos();
	const ImVec2 size = ImVec2(128, 128);
	const ImVec2 available = ImGui::GetContentRegionAvail();
	const float contentRegionWidth = available.x + ImGui::GetCursorPosX();
	position.x += contentRegionWidth - size.x;
	position.y += headerSize;
	const ImU32 backgroundColor = 0;
	const float length = camera.targetDistance();

	math::Mat4f viewMatrix = camera.viewMatrix();
	float *viewPtr = math::value_ptr(viewMatrix);

	if (isSceneMode()) {
		ImGuizmo::ViewManipulate(viewPtr, length, position, size, backgroundColor);
	} else {
		const float *projPtr = math::value_ptr(camera.projectionMatrix());
		const ImGuizmo::OPERATION operation = (ImGuizmo::OPERATION)0;
		math::Mat4f transformMatrix = math::Mat4f(1.0f); // not used
		float *matrixPtr = math::value_ptr(transformMatrix);
		const ImGuizmo::MODE mode = ImGuizmo::MODE::LOCAL;
		ImGuizmo::ViewManipulate(viewPtr, projPtr, operation, mode, matrixPtr, length, position, size, backgroundColor);
	}
	if (ImGuizmo::IsViewManipulateHovered()) {
		_cameraManipulated = true;
	}
	if (viewMatrix != camera.viewMatrix()) {
		math::Vec3f scale;
		math::Vec3f translation;
		math::Quatf orientation;
		math::Vec3f skew;
		math::Vec4f perspective;
		math::decompose(viewMatrix, scale, orientation, translation, skew, perspective);
		camera.setOrientation(orientation);
	}
}

bool Viewport::renderGizmo(video::Camera &camera, float headerSize, const ImVec2 &size) {
	if (!_showAxisVar->boolVal()) {
		return false;
	}
	core_trace_scoped(RenderGizmo);

	const bool orthographic = camera.isOrthographic();

	ImGuizmo::PushID(_id);
	ImGuizmo::SetDrawlist();
	ImGuizmo::SetWindow();
	const ImVec2 &windowPos = ImGui::GetWindowPos();
	ImGuizmo::AllowAxisFlip(_gizmoAllowAxisFlip->boolVal());
	ImGuizmo::SetAxisMask(s_hideAxis[0], s_hideAxis[1], s_hideAxis[2]);
	ImGuizmo::SetRect(windowPos.x, windowPos.y + headerSize, size.x, size.y);
	ImGuizmo::SetOrthographic(orthographic);

	const bool brushGizmo = !isSceneMode() && _brushGizmo->boolVal();
	ImGuizmo::Enable(wantGizmo() || brushGizmo);
	const bool editModeModified = !_ikHover && _ikHandle == IKHandle::None && runGizmo(camera);

	renderCameraManipulator(camera, headerSize);
	ImGuizmo::PopID();

	// Run per-brush gizmo (edit mode only) - uses a separate ImGuizmo ID
	bool brushGizmoModified = false;
	if (!editModeModified && brushGizmo) {
		ImGuizmo::PushID("brushgizmo");
		brushGizmoModified = runBrushGizmo(camera, headerSize);
		ImGuizmo::PopID();
	} else {
		_sceneMgr->modifier().setBrushGizmoActive(false);
	}

	const bool gizmoActive = _viewportUIElementHovered || ImGuizmo::IsOver() || ImGuizmo::IsUsing() || ImGuizmo::IsUsingAny() ||
							 ImGuizmo::IsViewManipulateHovered();
	_sceneMgr->setViewportGizmoActive(gizmoActive);

	return editModeModified || brushGizmoModified;
}

void Viewport::renderToFrameBuffer() {
	core_trace_scoped(RenderFramebuffer);
	video::clearColor(color::Clear());
	_sceneMgr->render(_renderContext, _modifierRenderContext, camera());
}

} // namespace voxedit
