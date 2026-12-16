/**
 * @file
 */

#include "MainWindow.h"
#include "network/MessageTransport.h"
#include "network/Network.h"
#include "core/TraceScoped.h"
#include "voxedit-util/modifier/Modifier.h"
#include "ImGuizmo.h"
#include "ViewMode.h"
#include "Viewport.h"
#include "WindowTitles.h"
#include "command/Command.h"
#include "core/ArrayLength.h"
#include "core/Platform.h"
#include "core/ConfigVar.h"
#include "core/Log.h"
#include "core/String.h"
#include "core/StringUtil.h"
#include "engine-config.h"
#include "io/Filesystem.h"
#include "io/FormatDescription.h"
#include "palette/PaletteFormatDescription.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNode.h"
#include "ui/IMGUIApp.h"
#include "ui/IMGUIEx.h"
#include "ui/IconsLucide.h"
#include "ui/PopupAbout.h"
#include "ui/ScopedStyle.h"
#include "ui/dearimgui/imgui_internal.h"
#include "util/TextProcessor.h"
#include "util/VersionCheck.h"
#include "video/Texture.h"
#include "voxedit-ui/TipOfTheDay.h"
#include "voxedit-util/Config.h"
#include "voxedit-util/SceneManager.h"
#include "voxelformat/VolumeFormat.h"
#include "voxelformat/private/minecraft/MinecraftPaletteMap.h"
#include "voxelformat/private/vengi/VENGIFormat.h"

#include "math/Vec3i.h"
#include "math/Vec3f.h"

namespace voxedit {

bool MainWindow::_popupModelUnreference = false;

MainWindow::MainWindow(ui::IMGUIApp *app, const SceneManagerPtr &sceneMgr, const video::TexturePoolPtr &texturePool,
					   const voxelcollection::CollectionManagerPtr &collectionMgr, const io::FilesystemPtr &filesystem,
					   palette::PaletteCache &paletteCache, const SceneRendererPtr &sceneRenderer)
	: Super(app, "main"), _texturePool(texturePool), _sceneMgr(sceneMgr), _renderPanel(app, _sceneMgr),
	  _buildPanel(app, _sceneMgr), _lsystemPanel(app, _sceneMgr), _brushPanel(app, _sceneMgr, texturePool),
	  _sceneGraphPanel(app, _sceneMgr), _toolsPanel(app, _sceneMgr),
	  _modelAssetPanel(app, _sceneMgr, collectionMgr, texturePool, filesystem), _mementoPanel(app, _sceneMgr),
	  _nodeInspectorPanel(app, _sceneMgr), _nodePropertiesPanel(app, _sceneMgr),
	  _palettePanel(app, _sceneMgr, paletteCache), _normalPalettePanel(app, _sceneMgr),
	  _optionsPanel(app, *_sceneMgr.get()), _scriptBrowserPanel(app), _voxBoxBrowserPanel(app, _sceneMgr, texturePool),
	  _osmImportPanel(app, _sceneMgr), _menuBar(app, _sceneMgr, &_optionsPanel, &_sceneDebugPanel, &_scriptBrowserPanel,
												&_voxBoxBrowserPanel, _osmImportPanel),
	  _networkPanel(app, _sceneMgr), _gameModePanel(app, this, _sceneMgr), _particlePanel(app, _sceneMgr),
	  _statusBar(app, _sceneMgr), _scriptPanel(app, _sceneMgr, &_scriptBrowserPanel),
	  _animationTimeline(app, _sceneMgr), _animationPanel(app, _sceneMgr), _cameraPanel(app, _sceneMgr),
	  _slicePanel(app, _sceneMgr), _sceneDebugPanel(app, _sceneMgr, sceneRenderer, this),
	  _sceneSettingsPanel(app, _sceneMgr), _helpPanel(this, app), _pixelArtPanel(app, _sceneMgr) {

	_currentTip = (uint32_t)((uint64_t)app->nowSeconds()) % ((uint64_t)lengthof(tips));
}

MainWindow::~MainWindow() {
	shutdownViewports();
}

const char *MainWindow::getTip() const {
	static char buf[4096];
	const char *tip = _(tips[_currentTip]);
	if (!util::replacePlaceholders(_app->keybindingHandler(), tip, buf, sizeof(buf))) {
		return tip;
	}
	return buf;
}

void MainWindow::shutdownViewports() {
	for (size_t i = 0; i < _viewports.size(); ++i) {
		delete _viewports[i];
	}
	_sceneMgr->setActiveCamera(nullptr, false);
	_viewports.clear();
	_lastHoveredViewport = nullptr;
}

bool MainWindow::initViewports() {
	shutdownViewports();

	_allViewports = viewModeAllViewports(_viewMode->intVal());
	if (_allViewports) {
		_viewports.resize(_numViewports->intVal());
		bool sceneMode = true;
		for (int i = 0; i < _numViewports->intVal(); ++i) {
			_viewports[i] = new Viewport(_app, _sceneMgr, i, sceneMode ? voxelrender::RenderMode::Scene : voxelrender::RenderMode::Edit, true);
			sceneMode = false;
		}
	} else {
		_viewports.resize(2);
		_viewports[0] = new Viewport(_app, _sceneMgr, 0, voxelrender::RenderMode::Scene, false);
		_viewports[1] = new Viewport(_app, _sceneMgr, 1, voxelrender::RenderMode::Edit, false);
	}
	bool success = true;
	for (size_t i = 0; i < _viewports.size(); ++i) {
		if (!_viewports[i]->init()) {
			Log::error("Failed to initialize viewport %i", (int)i);
			success = false;
		}
	}
	_lastHoveredViewport = _viewports[0];

#ifdef IMGUI_ENABLE_TEST_ENGINE
	for (unsigned int i = 0; i < _viewports.size(); i++) {
		_viewports[i]->registerUITests(_app->imguiTestEngine(), nullptr);
	}
#endif

	_viewMode->markClean();
	_numViewports->markClean();
	return success;
}

bool MainWindow::init() {
	_viewMode = core::getVar(cfg::VoxEditViewMode);
	const uint32_t viewModeFlags = _viewMode->getFlags();
	if (core::isMobilePlatform() && (viewModeFlags & (core::CV_FROMFILE | core::CV_FROMCOMMANDLINE | core::CV_FROMENV)) == 0) {
		const math::Vec2i &size = _app->windowDimension();
		if (mobileViewMode(size.x, size.y, _app->windowDisplayScale()) == ViewMode::Compact) {
			_viewMode->setVal((int)ViewMode::Compact);
			_requestResetDockLayout = true;
		}
	}
	_compactLayout = _viewMode->intVal() == (int)ViewMode::Compact;
	_numViewports = core::getVar(cfg::VoxEditViewports);
	_tipOfTheDay = core::getVar(cfg::VoxEditTipOftheDay);
	_popupTipOfTheDay = core::getVar(cfg::VoxEditPopupTipOfTheDay);
	_popupWelcome = core::getVar(cfg::VoxEditPopupWelcome);
	_popupMinecraftMapping = core::getVar(cfg::VoxEditPopupMinecraftMapping);
	_popupAbout = core::getVar(cfg::VoxEditPopupAbout);
	_popupRenameNode = core::getVar(cfg::VoxEditPopupRenameNode);

	util::checkLatestVersion(_httpClient, [this](bool available) { _isNewVersionAvailable = available; });
	if (!initViewports()) {
		return false;
	}

	_popupTipOfTheDay->setVal(_tipOfTheDay->boolVal());

	const core::VarPtr &appVersion = core::getVar(cfg::AppVersion);
	if (appVersion->strVal().empty() || util::isNewerVersion(PROJECT_VERSION, appVersion->strVal())) {
		appVersion->setVal(PROJECT_VERSION);
		_popupWelcome->setVal("true");
	}

	_renderPanel.init();
	_buildPanel.init();
	_sceneSettingsPanel.init();
	_sceneGraphPanel.init();
	_lsystemPanel.init();
	_nodeInspectorPanel.init();
	_nodePropertiesPanel.init();
	_toolsPanel.init();
	_modelAssetPanel.init();
	_animationTimeline.init();
	_animationPanel.init();
	_menuBar.init();
	_networkPanel.init();
	_pixelArtPanel.init();
	_gameModePanel.init();
	_normalPalettePanel.init();
	_brushPanel.init();
	_helpPanel.init();

	voxel::Region region = _modelNodeSettings.region();
	if (!region.isValid()) {
		_modelNodeSettings.reset();
		region = _modelNodeSettings.region();
	}

	updateViewMode();

	if (!_sceneMgr->newScene(true, _modelNodeSettings.name, region)) {
		return false;
	}
	afterLoad();
	return true;
}

void MainWindow::stopViewportRecordings() {
	for (size_t i = 0; i < _viewports.size(); ++i) {
		_viewports[i]->stopVideoRecording();
	}
}

void MainWindow::shutdown() {
	stopPlay();
	_osmImportPanel.shutdown();
	for (size_t i = 0; i < _viewports.size(); ++i) {
		_viewports[i]->shutdown();
	}
	_particlePanel.shutdown();
	_sceneGraphPanel.shutdown();
	_renderPanel.shutdown();
	_buildPanel.shutdown();
	_lsystemPanel.shutdown();
	_nodeInspectorPanel.shutdown();
	_nodePropertiesPanel.shutdown();
	_toolsPanel.shutdown();
	_modelAssetPanel.shutdown();
}

bool MainWindow::save(const core::String &file, const io::FormatDescription *desc, SceneSaveMode mode) {
	io::FileDescription fd;
	const core::String &ext = core::string::extractExtension(file);
	if (ext.empty()) {
		core::String newExt = voxelformat::VENGIFormat::format().mainExtension();
		if (desc && !desc->exts.empty()) {
			newExt = desc->exts[0];
		}
		fd.set(file + "." + newExt, desc);
	} else {
		fd.set(file, desc);
	}
	if (!_sceneMgr->save(fd, mode)) {
		Log::warn("Failed to save the model");
		_popupFailedToSave = true;
		return false;
	}
	Log::info("Saved the model to %s", fd.c_str());
	return true;
}

bool MainWindow::load(const core::String &file, const io::FormatDescription *formatDesc) {
	if (file.empty()) {
		_app->openDialog([this](const core::String filename, const io::FormatDescription *desc) { load(filename, desc); }, {},
						 voxelformat::voxelLoad());
		return true;
	}

	if (!_sceneMgr->dirty()) {
		io::FileDescription fd;
		fd.set(file, formatDesc);
		if (_sceneMgr->load(fd)) {
			afterLoad();
			return true;
		}
		return false;
	}

	_loadFile.set(file, formatDesc);
	_popupUnsaved = true;
	return false;
}

void MainWindow::onNewScene() {
	resetCamera();
	_animationTimeline.resetFrames();
	checkPossibleVolumeSplit();
}

void MainWindow::onNewPaletteImport(const core::String &paletteName, bool setActive, bool searchBestColors) {
	_palettePanel.onNewPaletteImport(paletteName, setActive, searchBestColors);
}

void MainWindow::afterLoad() {
	resetCamera();
}

void MainWindow::checkPossibleVolumeSplit() {
	if (viewModeNoSplit(_viewMode->intVal())) {
		return;
	}
	_popupVolumeSplit = _sceneMgr->exceedsMaxSuggestedVolumeSize();
}

bool MainWindow::createNew(bool force) {
	if (!force && _sceneMgr->dirty()) {
		_loadFile.clear();
		_popupUnsaved = true;
	} else {
		_popupNewScene = true;
	}
	return false;
}

bool MainWindow::isSceneGraphDropTarget() const {
	return _sceneGraphPanel.hasFocus();
}

bool MainWindow::isPaletteWidgetDropTarget() const {
	return _palettePanel.hasFocus();
}

const Viewport *MainWindow::focusedSceneViewport() const {
	const ImGuiContext *ctx = ImGui::GetCurrentContext();
	if (!ctx || !ctx->NavWindow || ctx->IO.WantTextInput || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)) {
		return nullptr;
	}
	const ImGuiWindow *root = ctx->NavWindow->RootWindow;
	const auto focused = [root](const Viewport *viewport) {
		return viewport->isVisible() && root == ImGui::FindWindowByName(Viewport::viewportId(viewport->id()).c_str());
	};
	if (_gameViewport) {
		const Viewport *viewport = _gameViewport;
		return focused(viewport) ? viewport : nullptr;
	}
	for (const Viewport *viewport : _viewports) {
		if (viewport->isSceneMode() && focused(viewport)) {
			return viewport;
		}
	}
	return nullptr;
}

// left side

void MainWindow::configureLeftTopWidgetDock(ImGuiID dockId) {
	ImGui::DockBuilderDockWindow(TITLE_PALETTE, dockId);
	ImGui::DockBuilderDockWindow(TITLE_NORMALPALETTE, dockId);
}

void MainWindow::configureBrushToolbarDock(ImGuiID dockId) {
	ImGui::DockBuilderDockWindow(TITLE_BRUSH_TOOLBAR, dockId);
}

void MainWindow::configureLeftBottomWidgetDock(ImGuiID dockId) {
	ImGui::DockBuilderDockWindow(TITLE_BRUSH_SETTINGS, dockId);
	ImGui::DockBuilderDockWindow(TITLE_NODE_INSPECTOR, dockId);
	ImGui::DockBuilderDockWindow(TITLE_NODE_PROPERTIES, dockId);
}

void MainWindow::leftWidget() {
	command::CommandExecutionListener &listener = _app->commandListener();
	_palettePanel.update(TITLE_PALETTE, listener);
	_normalPalettePanel.update(TITLE_NORMALPALETTE, listener);
	_brushPanel.updateToolbar(TITLE_BRUSH_TOOLBAR, _lastSceneMode, listener);
	_brushPanel.updateSettings(TITLE_BRUSH_SETTINGS, _lastSceneMode, listener);
	_nodeInspectorPanel.update(TITLE_NODE_INSPECTOR, _lastSceneMode, listener);
	_nodePropertiesPanel.update(TITLE_NODE_PROPERTIES, listener);
}

// end of left side

// main space

void MainWindow::configureMainTopWidgetDock(ImGuiID dockId) {
	ImGui::DockBuilderDockWindow(TITLE_RENDER, dockId);
	ImGui::DockBuilderDockWindow(TITLE_BUILD, dockId);
	ImGui::DockBuilderDockWindow(TITLE_PARTICLES, dockId);
	for (int i = 0; i < cfg::MaxViewports; ++i) {
		ImGui::DockBuilderDockWindow(Viewport::viewportId(i).c_str(), dockId);
	}
	ImGui::DockBuilderDockWindow(TITLE_OPTIONS, dockId);
	ImGui::DockBuilderDockWindow(TITLE_SCRIPT_BROWSER, dockId);
	ImGui::DockBuilderDockWindow(TITLE_VOXBOX_BROWSER, dockId);
}

void MainWindow::configureMainBottomWidgetDock(ImGuiID dockId) {
	ImGui::DockBuilderDockWindow("Dear ImGui Metrics/Debugger", dockId);
#ifdef IMGUI_ENABLE_TEST_ENGINE
	ImGui::DockBuilderDockWindow("Dear ImGui Test Engine", dockId);
#endif

	ImGui::DockBuilderDockWindow(TITLE_SCRIPT_EDITOR, dockId);
	ImGui::DockBuilderDockWindow(TITLE_HELP, dockId);
	ImGui::DockBuilderDockWindow(TITLE_ASSET_MODELS, dockId);
	ImGui::DockBuilderDockWindow(TITLE_ANIMATION_TIMELINE, dockId);
	ImGui::DockBuilderDockWindow(UI_CONSOLE_WINDOW_TITLE, dockId);
}

void MainWindow::mainWidget(double nowSeconds, ImGuiID dockSpace) {
	// main
	Viewport *viewport = hoveredViewport();
	if (viewport != nullptr) {
		_lastHoveredViewport = viewport;
	}
	Viewport *bloomViewport = activeViewport();
	command::CommandExecutionListener &listener = _app->commandListener();
	ImGuizmo::BeginFrame();
	_sceneMgr->resetViewportMouseBlock();
	const bool bloomCvar = core::getVar(cfg::ClientBloom)->boolVal();
	for (size_t i = 0; i < _viewports.size(); ++i) {
		// Bloom FBO resize is expensive; keep FBOs allocated and only run the post-process on the
		// active viewport (or all of them when there is just one).
		_viewports[i]->setEnableBloom(bloomCvar && (_viewports.size() == 1 || _viewports[i] == bloomViewport));
		_viewports[i]->update(nowSeconds, &listener);
	}
	// Select the HUD after all viewport images have updated their hover state.
	if (Viewport *hovered = hoveredViewport()) {
		_lastHoveredViewport = hovered;
	}
	if (Viewport *active = activeViewport()) {
		active->renderHud();
	}
	_renderPanel.update(TITLE_RENDER, _sceneMgr->sceneGraph());
	_buildPanel.update(TITLE_BUILD);
	if (const ImGuiDockNode *dock = ImGui::DockBuilderGetCentralNode(dockSpace)) {
		ImGui::SetNextWindowDockID(dock->ID, ImGuiCond_FirstUseEver);
	}
	const bool previewStarted = _particlePanel.update(TITLE_PARTICLES);
	if (previewStarted) {
		core::getVar(cfg::VoxEditShowAnimationTimeline)->setVal(true);
		core::getVar(cfg::VoxEditAnimationPlaying)->setVal(true);
		_animationTimeline.resetFrames();
	}
	_optionsPanel.update(TITLE_OPTIONS);
	_scriptBrowserPanel.update(TITLE_SCRIPT_BROWSER, &listener);
	_voxBoxBrowserPanel.update(TITLE_VOXBOX_BROWSER, &listener);

	// bottom
	_scriptPanel.updateEditor(TITLE_SCRIPT_EDITOR);
	_sceneSettingsPanel.updateEditor(TITLE_SCENE_SCRIPT_EDITOR);
	_helpPanel.update(TITLE_HELP);
	_modelAssetPanel.update(TITLE_ASSET_MODELS, listener);
	if (isSceneMode() || _sceneMgr->hasParticlePreview()) {
		_animationTimeline.update(TITLE_ANIMATION_TIMELINE, _app->deltaFrameSeconds());
	}
	if (previewStarted && !_viewports.empty()) {
		Viewport *previewViewport = _viewports.front();
		for (Viewport *candidate : _viewports) {
			if (candidate->isSceneMode()) {
				previewViewport = candidate;
				break;
			}
		}
		ImGui::SetWindowFocus(Viewport::viewportId(previewViewport->id()).c_str());
	}
}

bool MainWindow::isSceneMode() const {
	for (size_t i = 0; i < _viewports.size(); ++i) {
		if (_viewports[i]->isSceneMode()) {
			return true;
		}
	}
	return false;
}

// end of main space

// right side

void MainWindow::configureRightTopWidgetDock(ImGuiID dockId) {
	ImGui::DockBuilderDockWindow(TITLE_TOOLS, dockId);
	ImGui::DockBuilderDockWindow(TITLE_ANIMATION_SETTINGS, dockId);
	ImGui::DockBuilderDockWindow(TITLE_MEMENTO, dockId);
	ImGui::DockBuilderDockWindow(TITLE_CAMERA, dockId);
	ImGui::DockBuilderDockWindow(TITLE_SLICES, dockId);
	ImGui::DockBuilderDockWindow(TITLE_PIXELART, dockId);
	ImGui::DockBuilderDockWindow(TITLE_GAMEMODE, dockId);
	ImGui::DockBuilderDockWindow(TITLE_SCENE_SETTINGS, dockId);
	ImGui::DockBuilderDockWindow(TITLE_NETWORK, dockId);
}

void MainWindow::configureRightBottomWidgetDock(ImGuiID dockId) {
	ImGui::DockBuilderDockWindow(TITLE_SCENEGRAPH, dockId);
	ImGui::DockBuilderDockWindow(TITLE_LSYSTEMPANEL, dockId);
	ImGui::DockBuilderDockWindow(TITLE_SCRIPT, dockId);
}

void MainWindow::rightWidget() {
	if (const Viewport *viewport = hoveredViewport()) {
		_lastSceneMode = viewport->isSceneMode();
	}
	command::CommandExecutionListener &listener = _app->commandListener();
	// top
	_toolsPanel.update(TITLE_TOOLS, _lastSceneMode, listener);
	_animationPanel.update(TITLE_ANIMATION_SETTINGS, listener, &_animationTimeline);
	_mementoPanel.update(TITLE_MEMENTO, listener);
	video::Camera *camera = nullptr;
	if (_buildPanel.isHovered()) {
		camera = &_buildPanel.camera();
	} else if (_renderPanel.isHovered()) {
		camera = &_renderPanel.camera();
	} else if (Viewport *hovered = hoveredViewport()) {
		camera = &hovered->camera();
	} else if (Viewport *visible = visibleViewport()) {
		camera = &visible->camera();
	} else {
		camera = &_renderPanel.camera();
	}
	_cameraPanel.update(TITLE_CAMERA, *camera, listener);
	_slicePanel.update(TITLE_SLICES);
	_pixelArtPanel.update(TITLE_PIXELART);
	_sceneSettingsPanel.update(TITLE_SCENE_SETTINGS, listener);
	_sceneDebugPanel.update(TITLE_SCENEDEBUGPANEL);

	// bottom
	_sceneGraphPanel.update(*camera, TITLE_SCENEGRAPH, &_modelNodeSettings, listener);
	_lsystemPanel.update(TITLE_LSYSTEMPANEL);
	_scriptPanel.update(TITLE_SCRIPT, listener);
	_networkPanel.update(TITLE_NETWORK, listener);
	_gameModePanel.update(TITLE_GAMEMODE, listener);
}

// end of right side

void MainWindow::popupTipOfTheDay() {
	ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 30, 0));
	const core::String &title = makeTitle(_("Tip of the day"), POPUP_TITLE_TIPOFTHEDAY);
	if (ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_NoSavedSettings)) {
		const char *tip = getTip();
		ImGui::IconDialog(ICON_LC_LIGHTBULB, tip, true);
		float height = ImGui::Height(8.0f) - ImGui::GetCursorPosY();
		if (height > 0.0f) {
			ImGui::Dummy(ImVec2(0, height));
		}
		ImGui::CheckboxVar(_tipOfTheDay);
		if (ImGui::IconButton(ICON_LC_CHECK, _("Next"))) {
			++_currentTip;
			_currentTip %= (uint32_t)lengthof(tips);
		}
		ImGui::SetItemDefaultFocus();
		ImGui::SameLine();
		if (ImGui::IconButton(ICON_LC_X, _("Close"))) {
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
}

void MainWindow::popupMinecraftMapping() {
	ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 30, 0));
	const core::String &title = makeTitle(_("Minecraft mapping"), POPUP_TITLE_MINECRAFTMAPPING);
	if (ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_NoSavedSettings)) {
		ImGui::IconDialog(ICON_LC_CIRCLE_QUESTION_MARK,
						  _("The voxel editor uses a different mapping than Minecraft.\n\nHere you can see which block "
							"type is mapped to which color"),
						  true);
		const voxelformat::McPaletteArray &minecraftPaletteMap = voxelformat::getPaletteArray();
		palette::Palette mcPal;
		mcPal.minecraft();
		static const uint32_t TableFlags = ImGuiTableFlags_Reorderable | ImGuiTableFlags_Resizable |
										   ImGuiTableFlags_Hideable | ImGuiTableFlags_BordersInner |
										   ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY;
		const ImVec2 outerSize(0.0f, ImGui::Height(25.0f));
		if (ImGui::BeginTable("##minecraftmapping", 2, TableFlags, outerSize)) {
			ImGui::TableSetupColumn(_("Name"), ImGuiTableColumnFlags_WidthStretch);
			ImGui::TableSetupColumn(_("Color"), ImGuiTableColumnFlags_WidthFixed);
			ImGui::TableHeadersRow();
			for (size_t i = 0; i < minecraftPaletteMap.size(); ++i) {
				const core::String &name = minecraftPaletteMap[i].name;
				const color::RGBA &color = mcPal.color(minecraftPaletteMap[i].palIdx);
				ImGui::TableNextColumn();
				ImGui::TextUnformatted(name.c_str());
				ImGui::TableNextColumn();
				ImGui::ColorButton(name.c_str(), ImColor(color.rgba), ImGuiColorEditFlags_NoInputs);
			}
			ImGui::EndTable();
		}
		if (ImGui::IconButton(ICON_LC_X, _("Close"))) {
			ImGui::CloseCurrentPopup();
		}
		ImGui::SetItemDefaultFocus();
		ImGui::EndPopup();
	}
}

void MainWindow::popupWelcome() {
	ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 30, 0));
	const core::String &title = makeTitle(_("Welcome"), POPUP_TITLE_WELCOME);
	if (ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_NoSavedSettings)) {
		ImGui::IconDialog(ICON_LC_LIGHTBULB, _("Welcome to VoxEdit!"));
		ImGui::TextWrappedUnformatted(_("The mission: Create a free, open-source and multi-platform voxel "
						   "editor with animation support for artists and developers."));
		ImGui::Separator();
		ImGui::TextWrappedUnformatted(_("We would like to enable anonymous usage metrics to improve the editor. "
						   "Please consider enabling it."));
		ui::metricOption();
		ImGui::Separator();
		_app->keyMapOption();
		ImGui::Separator();
		_app->languageOption();
		ImGui::Separator();
		MenuBar::viewModeOption();
		ImGui::Separator();
		if (ImGui::IconButton(ICON_LC_DOWNLOAD, _("Download scripts..."))) {
			_scriptBrowserPanel.open();
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if (ImGui::IconButton(ICON_LC_CLOUD_DOWNLOAD, _("VoxBox Browser..."))) {
			_voxBoxBrowserPanel.open();
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if (ImGui::IconButton(ICON_LC_X, _("Close"))) {
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
}
void MainWindow::popupModelUnreference() {
	ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 30, 0));
	const core::String &title = makeTitle(_("Unreference Model"), POPUP_TITLE_MODEL_UNREFERENCE);
	if (ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_NoSavedSettings)) {
		ImGui::IconDialog(ICON_LC_CIRCLE_QUESTION_MARK, _("You can't edit a model reference.\n\nDo you want to convert the reference into a model?"), true);
		if (ImGui::YesButton()) {
			command::Command::execute("modelunref");
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if (ImGui::NoButton()) {
			ImGui::CloseCurrentPopup();
		}
		ImGui::SetItemDefaultFocus();
		ImGui::EndPopup();
	}
}

static bool sceneDimensions(math::Vec3i &values, bool size) {
	const char *labels[] = {_("Width"), _("Height"), _("Depth")};
	const char *axes[] = {"X", "Y", "Z"};
	bool changed = false;
	const float width = (ImGui::GetContentRegionAvail().x - 2 * ImGui::GetStyle().ItemSpacing.x) / 3;
	for (int i = 0; i < 3; ++i) {
		const char *label = size ? labels[i] : axes[i];
		if (i) {
			ImGui::SameLine();
		}
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted(label);
		ImGui::SameLine();
		ImGui::SetNextItemWidth(width - ImGui::CalcTextSize(label).x - ImGui::GetStyle().ItemSpacing.x);
		if (ImGui::InputInt((core::String("##") + label).c_str(), &values[i], 0)) {
			if (size) {
				values[i] = core_max(1, values[i]);
			}
			changed = true;
		}
	}
	return changed;
}

void MainWindow::popupNewScene() {
	const core::String &title = makeTitle(_("New Scene"), POPUP_TITLE_NEW_SCENE);
	const ImGuiViewport *viewport = ImGui::GetMainViewport();
	const float em = ImGui::GetFontSize();
	ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
	ImGui::SetNextWindowSize(
		ImVec2(core_min(60 * em, viewport->WorkSize.x * 0.95f), core_min(52 * em, viewport->WorkSize.y * 0.92f)));
	ui::ScopedStyle fields;
	fields.setColor(ImGuiCol_TextDisabled, ImGui::ColorConvertU32ToFloat4(ImGui::GetColorU32(ImGuiCol_Text, 0.72f)));
	if (!ImGui::BeginPopupModal(title.c_str(), nullptr,
								ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings |
									ImGuiWindowFlags_NoMove)) {
		return;
	}
	const float row = ImGui::GetFrameHeightWithSpacing();
	const float reserved = _newSceneBrowser.hasSelection() ? 2.5f : (_showPosition ? 5.25f : 4.25f);
	_modelAssetPanel.browser(_newSceneBrowser, row * reserved, false);
	if (!_newSceneBrowser.hasSelection()) {
		const float offset =
			ImGui::GetCursorPosX() + core_max(ImGui::CalcTextSize(_("Name")).x, ImGui::CalcTextSize(_("Size")).x) + em;
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted(_("Name"));
		ImGui::SameLine(offset);
		ImGui::SetNextItemWidth(-1);
		ImGui::InputTextWithHint("##newscenename", _("Untitled"), &_modelNodeSettings.name);
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted(_("Size"));
		ImGui::SameLine(offset);
		if (sceneDimensions(_modelNodeSettings.size, true)) {
			_modelNodeSettings.checkMaxVoxels();
		}
		ImGui::SetNextItemOpen(_showPosition, ImGuiCond_Always);
		_showPosition = ImGui::IconCollapsingHeader(ICON_LC_MOVE, _("Position"));
		if (_showPosition) {
			sceneDimensions(_modelNodeSettings.position, false);
		}
	}
	ImGui::Separator();
	if (ImGui::CancelButton()) {
		ImGui::CloseCurrentPopup();
	}
	ImGui::SameLine();
	if (_modelAssetPanel.action(_newSceneBrowser, false)) {
		if (_newSceneBrowser.hasSelection() ||
			_sceneMgr->newScene(true, _modelNodeSettings.name, _modelNodeSettings.region())) {
			afterLoad();
			ImGui::CloseCurrentPopup();
		}
	}
	ImGui::EndPopup();
}

void MainWindow::popupFailedSave() {
	ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 30, 0));
	const core::String &title = makeTitle(_("Failed to save"), POPUP_TITLE_FAILED_TO_SAVE);
	if (ImGui::BeginPopup(title.c_str(), ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
		ImGui::IconDialog(ICON_LC_TRIANGLE_ALERT, _("Failed to save the model!"));
		if (ImGui::OkButton()) {
			ImGui::CloseCurrentPopup();
		}
		ImGui::SetItemDefaultFocus();
		ImGui::EndPopup();
	}
}

void MainWindow::popupUnsavedChanges() {
	const core::String &title = makeTitle(_("Unsaved Changes"), POPUP_TITLE_UNSAVED_SCENE);
	if (ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
		ImGui::IconDialog(ICON_LC_CIRCLE_QUESTION_MARK, _("Unsaved changes - are you sure to quit?"));
		if (ImGui::OkButton()) {
			_forceQuit = true;
			_app->requestQuit();
			ImGui::CloseCurrentPopup();
		}
		ImGui::SetItemDefaultFocus();
		ImGui::SameLine();
		if (ImGui::CancelButton()) {
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
}

void MainWindow::popupUnsavedDiscard() {
	const core::String &title = makeTitle(_("Unsaved Modifications"), POPUP_TITLE_UNSAVED);
	if (ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
		ImGui::IconDialog(ICON_LC_CIRCLE_QUESTION_MARK, _("There are unsaved modifications.\nDo you wish to discard them?"));
		if (ImGui::YesButton()) {
			ImGui::CloseCurrentPopup();
			if (!_loadFile.empty()) {
				_sceneMgr->load(_loadFile);
				afterLoad();
			} else {
				createNew(true);
			}
		}
		ImGui::SameLine();
		if (ImGui::NoButton()) {
			ImGui::CloseCurrentPopup();
			_loadFile.clear();
		}
		ImGui::SetItemDefaultFocus();
		ImGui::EndPopup();
	}
}

void MainWindow::popupVolumeSplit() {
	ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 50, 0));
	const core::String &title = makeTitle(_("Volume split"), POPUP_TITLE_VOLUME_SPLIT);
	if (ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
		ImGui::IconDialog(ICON_LC_CIRCLE_QUESTION_MARK, _("Some model volumes are too big for optimal performance.\nIt's encouraged to split "
								 "them into smaller volumes.\nDo you wish to split them now?"), true);
		if (ImGui::YesButton()) {
			ImGui::CloseCurrentPopup();
			_sceneMgr->splitVolumes();
		}
		ImGui::SetItemDefaultFocus();
		ImGui::SameLine();
		if (ImGui::NoButton()) {
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
}

void MainWindow::popupModelNodeSettings() {
	const core::String &title = makeTitle(_("Model settings"), POPUP_TITLE_MODEL_NODE_SETTINGS);
	if (ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
		ImGui::TextUnformatted(_("Name"));
		ImGui::Separator();
		ImGui::InputText("##modelsettingsname", &_modelNodeSettings.name);
		ImGui::NewLine();

		ImGui::TextUnformatted(_("Position"));
		ImGui::Separator();
		ImGui::InputAxisInt(math::Axis::X, "##posx", &_modelNodeSettings.position.x);
		ImGui::InputAxisInt(math::Axis::Y, "##posy", &_modelNodeSettings.position.y);
		ImGui::InputAxisInt(math::Axis::Z, "##posz", &_modelNodeSettings.position.z);
		ImGui::NewLine();

		ImGui::TextUnformatted(_("Size"));
		ImGui::Separator();
		ImGui::InputAxisInt(math::Axis::X, _("Width"), &_modelNodeSettings.size.x);
		ImGui::InputAxisInt(math::Axis::Y, _("Height"), &_modelNodeSettings.size.y);
		ImGui::InputAxisInt(math::Axis::Z, _("Depth"), &_modelNodeSettings.size.z);
		ImGui::NewLine();

		if (ImGui::OkButton()) {
			ImGui::CloseCurrentPopup();
			scenegraph::SceneGraphNode newNode(scenegraph::SceneGraphNodeType::Model);
			voxel::RawVolume *v = new voxel::RawVolume(_modelNodeSettings.region());
			newNode.setVolume(v);
			newNode.setName(_modelNodeSettings.name.c_str());
			if (_modelNodeSettings.palette.hasValue()) {
				newNode.setPalette(*_modelNodeSettings.palette.value());
			}
			_sceneMgr->moveNodeToSceneGraph(newNode, _modelNodeSettings.parent);
		}
		ImGui::SetItemDefaultFocus();
		ImGui::SameLine();
		if (ImGui::CancelButton()) {
			ImGui::CloseCurrentPopup();
		}

		ImGui::EndPopup();
	}
}

void MainWindow::registerPopups() {
	if (_popupUnsaved) {
		ImGui::OpenPopup(POPUP_TITLE_UNSAVED);
		_popupUnsaved = false;
	}
	if (_popupNewScene) {
		_newSceneBrowser = {};
		_newSceneBrowser.localSource = ModelBrowserState::Templates;
		_showPosition = false;
		ImGui::OpenPopup(POPUP_TITLE_NEW_SCENE);
		_popupNewScene = false;
	}
	if (_popupModelUnreference) {
		ImGui::OpenPopup(POPUP_TITLE_MODEL_UNREFERENCE);
		_popupModelUnreference = false;
	}
	if (_popupFailedToSave) {
		ImGui::OpenPopup(POPUP_TITLE_FAILED_TO_SAVE);
		_popupFailedToSave = false;
	}
	if (_popupVolumeSplit) {
		ImGui::OpenPopup(POPUP_TITLE_VOLUME_SPLIT);
		_popupVolumeSplit = false;
	}
	if (_popupUnsavedChangesQuit) {
		ImGui::OpenPopup(POPUP_TITLE_UNSAVED_SCENE);
		_popupUnsavedChangesQuit = false;
	}
	if (_sceneGraphPanel._popupNewModelNode) {
		ImGui::OpenPopup(POPUP_TITLE_MODEL_NODE_SETTINGS);
		_sceneGraphPanel._popupNewModelNode = false;
	}
	if (_sceneGraphPanel._popupResizeNode) {
		ImGui::OpenPopup(POPUP_TITLE_RESIZE_NODE);
		_sceneGraphPanel._popupResizeNode = false;
	}
	if (_sceneGraphPanel._popupRescaleNode) {
		ImGui::OpenPopup(POPUP_TITLE_RESCALE_NODE);
		_sceneGraphPanel._popupRescaleNode = false;
	}

	// popups that can get triggers externally
	if (_popupTipOfTheDay->boolVal()) {
		ImGui::OpenPopup(POPUP_TITLE_TIPOFTHEDAY);
		_popupTipOfTheDay->setVal("false");
	}
	if (_popupWelcome->boolVal()) {
		ImGui::OpenPopup(POPUP_TITLE_WELCOME);
		_popupWelcome->setVal("false");
	}
	if (_popupMinecraftMapping->boolVal()) {
		ImGui::OpenPopup(POPUP_TITLE_MINECRAFTMAPPING);
		_popupMinecraftMapping->setVal("false");
	}
	if (_popupAbout->boolVal()) {
		ImGui::OpenPopup(POPUP_TITLE_ABOUT);
		_popupAbout->setVal("false");
	}
	if (_popupRenameNode->boolVal()) {
		ImGui::OpenPopup(POPUP_TITLE_RENAME_NODE);
		const scenegraph::SceneGraph &sceneGraph = _sceneMgr->sceneGraph();
		_currentNodeName = sceneGraph.node(sceneGraph.activeNodeUUID()).name();
		_popupRenameNode->setVal("false");
	}

	popupModelNodeSettings();
	popupUnsavedDiscard();
	popupUnsavedChanges();
	popupFailedSave();
	popupNewScene();
	popupVolumeSplit();
	popupTipOfTheDay();
	popupAbout();
	popupWelcome();
	popupMinecraftMapping();
	popupNodeRename();
	popupModelUnreference();
	popupNodeResize();
	popupNodeRescale();

	_animationPanel.registerPopups();
}

void MainWindow::popupNodeResize() {
	const core::String &title = makeTitle(_("Resize node"), POPUP_TITLE_RESIZE_NODE);
	if (ImGui::BeginPopupModal(title.c_str(), nullptr,
							   ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
		math::Vec3i &mins = _sceneGraphPanel._resizeMins;
		math::Vec3i &maxs = _sceneGraphPanel._resizeMaxs;

		ImGui::TextUnformatted(_("Lower bound"));
		ImGui::Separator();
		ImGui::InputAxisInt(math::Axis::X, "##minx", &mins.x);
		ImGui::InputAxisInt(math::Axis::Y, "##miny", &mins.y);
		ImGui::InputAxisInt(math::Axis::Z, "##minz", &mins.z);
		ImGui::NewLine();

		ImGui::TextUnformatted(_("Upper bound"));
		ImGui::Separator();
		ImGui::InputAxisInt(math::Axis::X, "##maxx", &maxs.x);
		ImGui::InputAxisInt(math::Axis::Y, "##maxy", &maxs.y);
		ImGui::InputAxisInt(math::Axis::Z, "##maxz", &maxs.z);

		maxs = math::max(maxs, mins);

		const math::Vec3i size = maxs - mins + 1;
		ImGui::NewLine();
		ImGui::Text(_("Size: %ix%ix%i"), size.x, size.y, size.z);
		ImGui::NewLine();

		if (ImGui::OkButton()) {
			const int nodeId = _sceneGraphPanel._resizeNodeId;
			voxel::Region newRegion(mins, maxs);
			_sceneMgr->nodeResize(_sceneMgr->sceneGraph().uuid(nodeId), newRegion);
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if (ImGui::CancelButton()) {
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
}

void MainWindow::popupNodeRescale() {
	const core::String &title = makeTitle(_("Rescale content"), POPUP_TITLE_RESCALE_NODE);
	if (ImGui::BeginPopupModal(title.c_str(), nullptr,
							   ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
		const int nodeId = _sceneGraphPanel._rescaleNodeId;
		const scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraphNode(nodeId);
		if (node == nullptr) {
			ImGui::CloseCurrentPopup();
			ImGui::EndPopup();
			return;
		}
		const math::Vec3i originalSize = node->region().getDimensionsInVoxels();
		math::Vec3i &targetSize = _sceneGraphPanel._rescaleTargetSize;
		math::Vec3f &percent = _sceneGraphPanel._rescalePercent;
		bool &maintainAspectRatio = _sceneGraphPanel._rescaleMaintainAspectRatio;
		bool &useVoxelSize = _sceneGraphPanel._rescaleUseVoxelSize;

		ImGui::Text(_("Original: %i x %i x %i"), originalSize.x, originalSize.y, originalSize.z);
		ImGui::NewLine();

		ImGui::Checkbox(_("Voxel size"), &useVoxelSize);
		ImGui::SameLine();
		ImGui::Checkbox(_("Maintain aspect ratio"), &maintainAspectRatio);

		static constexpr int MinTargetSize = 1;
		static constexpr int MaxTargetSize = 4096;
		static constexpr float MinPercent = 1.0f;
		static constexpr float MaxPercent = 1000.0f;

		if (useVoxelSize) {
			ImGui::TextUnformatted(_("Target size"));
			ImGui::Separator();
			const math::Vec3i prevTargetSize = targetSize;
			bool changed = false;
			changed |= ImGui::InputAxisInt(math::Axis::X, "##rsx", &targetSize.x);
			changed |= ImGui::InputAxisInt(math::Axis::Y, "##rsy", &targetSize.y);
			changed |= ImGui::InputAxisInt(math::Axis::Z, "##rsz", &targetSize.z);
			targetSize = math::clamp(targetSize, math::Vec3i(MinTargetSize), math::Vec3i(MaxTargetSize));

			if (changed && maintainAspectRatio && originalSize.x > 0 && originalSize.y > 0 && originalSize.z > 0) {
				const math::Vec3i delta = targetSize - prevTargetSize;
				int changedAxis = -1;
				for (int i = 0; i < 3; ++i) {
					if (delta[i] != 0) {
						changedAxis = i;
						break;
					}
				}
				if (changedAxis >= 0) {
					const float ratio = (float)targetSize[changedAxis] / (float)originalSize[changedAxis];
					for (int i = 0; i < 3; ++i) {
						if (i != changedAxis) {
							targetSize[i] = math::max((int)math::round((float)originalSize[i] * ratio), MinTargetSize);
						}
					}
				}
			}
		} else {
			ImGui::TextUnformatted(_("Scale (%)"));
			ImGui::Separator();
			bool changed = false;
			if (maintainAspectRatio) {
				float uniform = percent.x;
				ImGui::SetNextItemWidth(-1);
				if (ImGui::SliderFloat("##uniform_pct", &uniform, MinPercent, MaxPercent, "%.1f%%")) {
					percent = math::Vec3f(uniform);
					changed = true;
				}
			} else {
				changed |= ImGui::AxisSliders(percent, MinPercent, MaxPercent, "%.1f%%");
			}
			if (changed) {
				const math::Vec3f scale = percent / 100.0f;
				targetSize = math::max(math::Vec3i(math::round(math::Vec3f(originalSize) * scale)), math::Vec3i(MinTargetSize));
			}
			ImGui::TextDisabled(_("Result: %i x %i x %i"), targetSize.x, targetSize.y, targetSize.z);
		}

		ImGui::NewLine();

		if (ImGui::OkButton()) {
			_sceneMgr->nodeRescaleContent(_sceneMgr->sceneGraph().uuid(nodeId), targetSize);
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if (ImGui::CancelButton()) {
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
}

void MainWindow::popupNodeRename() {
	const core::String &title = makeTitle(_("Rename node"), POPUP_TITLE_RENAME_NODE);
	if (ImGui::BeginPopupModal(title.c_str(), nullptr,
							   ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
		if (ImGui::IsWindowAppearing()) {
			ImGui::SetKeyboardFocusHere();
		}
		ImGuiInputTextFlags flags = ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue;
		bool renamed = ImGui::InputText(_("Name"), &_currentNodeName, flags);

		ImGui::IconDialog(ICON_LC_INFO, _("Node names should be unique"));

		if (ImGui::IconButton(ICON_LC_CHECK, _("Apply")) || renamed) {
			const int nodeId = _sceneMgr->sceneGraph().activeNode();
			_sceneMgr->nodeRename(_sceneMgr->sceneGraph().uuid(nodeId), _currentNodeName);
			_currentNodeName = "";
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if (ImGui::IconButton(ICON_LC_X, _("Close"))) {
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
}

void MainWindow::popupAbout() {
	ui::popupAbout([]() {
		if (ImGui::BeginTabItem(_("Formats"))) {
			const ImGuiTableFlags tableFlags = ImGuiTableFlags_Borders | ImGuiTableFlags_Sortable;
			ImGui::TextUnformatted(_("Voxel load"));
			if (ImGui::BeginTable("##voxelload", 2, tableFlags)) {
				ImGui::TableSetupColumn(_("Name"), ImGuiTableColumnFlags_WidthStretch, 0.7f, 0);
				ImGui::TableSetupColumn(_("Extension"), ImGuiTableColumnFlags_WidthStretch, 0.09f, 1);
				ImGui::TableSetupScrollFreeze(0, 1);
				ImGui::TableHeadersRow();
				for (const io::FormatDescription *desc = voxelformat::voxelLoad(); desc->valid(); ++desc) {
					ImGui::TableNextColumn();
					ImGui::TextUnformatted(desc->name.c_str());
					ImGui::TableNextColumn();
					ImGui::TextUnformatted(desc->wildCard().c_str());
				}
				ImGui::EndTable();
			}
			ImGui::Dummy(ImVec2(1, 10));
			ImGui::TextUnformatted(_("Voxel save"));
			if (ImGui::BeginTable("##voxelsave", 2, tableFlags)) {
				ImGui::TableSetupColumn(_("Name"), ImGuiTableColumnFlags_WidthStretch, 0.7f, 0);
				ImGui::TableSetupColumn(_("Extension"), ImGuiTableColumnFlags_WidthStretch, 0.09f, 1);
				ImGui::TableSetupScrollFreeze(0, 1);
				ImGui::TableHeadersRow();
				for (const io::FormatDescription *desc = voxelformat::voxelSave(); desc->valid(); ++desc) {
					ImGui::TableNextColumn();
					ImGui::TextUnformatted(desc->name.c_str());
					ImGui::TableNextColumn();
					ImGui::TextUnformatted(desc->wildCard().c_str());
				}
				ImGui::EndTable();
			}
			ImGui::Dummy(ImVec2(1, 10));
			ImGui::TextUnformatted(_("Palettes"));
			if (ImGui::BeginTable("##palettes", 2, tableFlags)) {
				ImGui::TableSetupColumn(_("Name"), ImGuiTableColumnFlags_WidthStretch, 0.7f, 0);
				ImGui::TableSetupColumn(_("Extension"), ImGuiTableColumnFlags_WidthStretch, 0.09f, 1);
				ImGui::TableSetupScrollFreeze(0, 1);
				ImGui::TableHeadersRow();
				for (const io::FormatDescription *desc = palette::palettes(); desc->valid(); ++desc) {
					ImGui::TableNextColumn();
					ImGui::TextUnformatted(desc->name.c_str());
					ImGui::TableNextColumn();
					ImGui::TextUnformatted(desc->wildCard().c_str());
				}
				ImGui::EndTable();
			}
			ImGui::Dummy(ImVec2(1, 10));
			ImGui::TextUnformatted(_("Images"));
			if (ImGui::BeginTable("##images", 2, tableFlags)) {
				ImGui::TableSetupColumn(_("Name"), ImGuiTableColumnFlags_WidthStretch, 0.7f, 0);
				ImGui::TableSetupColumn(_("Extension"), ImGuiTableColumnFlags_WidthStretch, 0.09f, 1);
				ImGui::TableSetupScrollFreeze(0, 1);
				ImGui::TableHeadersRow();
				for (const io::FormatDescription *desc = io::format::images(); desc->valid(); ++desc) {
					ImGui::TableNextColumn();
					ImGui::TextUnformatted(desc->name.c_str());
					ImGui::TableNextColumn();
					ImGui::TextUnformatted(desc->wildCard().c_str());
				}
				ImGui::EndTable();
			}
			ImGui::EndTabItem();
		}
	}, _isNewVersionAvailable);
}

QuitDisallowReason MainWindow::allowToQuit() {
	if (_forceQuit) {
		return QuitDisallowReason::None;
	}
	if (_sceneMgr->dirty()) {
		_popupUnsavedChangesQuit = true;
		return QuitDisallowReason::UnsavedChanges;
	}
	return QuitDisallowReason::None;
}

void MainWindow::updateViewMode() {
	if (viewModePaletteFormat6Bit(_viewMode->intVal())) {
		core::getVar(cfg::PalformatRGB6Bit)->setVal(true);
	} else {
		core::getVar(cfg::RenderNormals)->setVal(false);
	}

	const ViewMode vMode = (ViewMode)_viewMode->intVal();
	if (ViewMode::AceOfSpades == vMode) {
		core::getVar(cfg::VoxEditMaxSuggestedVolumeSize)->setVal(512);
	} else {
		core::getVar(cfg::VoxEditMaxSuggestedVolumeSize)->setVal(128);
	}

	if (ViewMode::RedAlert2 == vMode) {
		core::getVar(cfg::NormalPalette)->setVal(palette::NormalPalette::builtIn[0]);
	} else if (ViewMode::TiberianSun == vMode) {
		core::getVar(cfg::NormalPalette)->setVal(palette::NormalPalette::builtIn[1]);
	}

	if (!core::getVar(cfg::VoxEditShowNormalPalette)->boolVal() &&
		_sceneMgr->modifier().brushType() == BrushType::Normal) {
		_sceneMgr->modifier().setBrushType(BrushType::Shape);
	}
}

bool MainWindow::willRebuildViewports() const {
	return _numViewports->isDirty() || _allViewports != viewModeAllViewports(_viewMode->intVal());
}

void MainWindow::gameNetworkMenu() {
	if (!network::isNetworkSupported()) {
		return;
	}
	if (!ImGui::BeginMenu(_("Network"))) {
		return;
	}
	const bool active = _gameNetwork && _gameNetwork->active();
	ImGui::BeginDisabled(active);
	ImGui::InputText(_("Address"), &_gameAddress);
	ImGui::InputInt(_("Port"), &_gamePort);
	ImGui::BeginDisabled(_gameAddress.empty() || _gamePort < 1 || _gamePort > 65535);
	const bool host = ImGui::Button(_("Host"));
	ImGui::SameLine();
	const bool connect = ImGui::Button(_("Connect"));
	ImGui::EndDisabled();
	ImGui::EndDisabled();
	if (host || connect) {
		if (!_gameNetwork) {
			_gameNetwork = core::make_shared<network::MessageTransport>();
			_sceneMgr->sceneRuntime().setChannel(_gameNetwork);
		}
		if (host) {
			_gameNetwork->host((uint16_t)_gamePort, _gameAddress);
		} else {
			_gameNetwork->connect(_gameAddress, (uint16_t)_gamePort);
		}
	}
	if (_gameNetwork) {
		ImGui::TextUnformatted(_gameNetwork->connectionState());
		if (!_gameNetwork->error().empty()) {
			ImGui::TextUnformatted(_gameNetwork->error().c_str());
		}
		if (_gameNetwork->active() && ImGui::Button(_("Close"))) {
			_gameNetwork->close();
		}
	}
	ImGui::EndMenu();
}

bool MainWindow::startPlay(bool approveScript) {
	if (_gameViewport || !_sceneMgr->startPlay(approveScript)) {
		return false;
	}
	_gameViewport = new Viewport(_app, _sceneMgr, -2, voxelrender::RenderMode::Scene);
	if (!_gameViewport->initGame()) {
		stopPlay();
		return false;
	}
	return true;
}

void MainWindow::stopPlay() {
	if (_gameNetwork) {
		_gameNetwork->close();
		if (_sceneMgr->playScene()) {
			_sceneMgr->sceneRuntime().setChannel(nullptr);
		}
		_gameNetwork = nullptr;
	}
	_gameViewport.deallocate();
	_sceneMgr->stopPlay();
}

bool MainWindow::updateGameView(double nowSeconds, bool stopRequested) {
	if (_editorDockSpace != 0) {
		ImGui::DockSpace(_editorDockSpace, ImVec2(), ImGuiDockNodeFlags_KeepAliveOnly);
	}
	if (stopRequested) {
		return true;
	}
	return _gameViewport && _gameViewport->updateGame(nowSeconds, [this]() {
		ImGui::TextUnformatted(_("Game View"));
		const bool stop = ImGui::Button(_("Stop"));
		gameNetworkMenu();
		if (!_sceneMgr->sceneRuntime().error().empty()) {
			ImGui::TextUnformatted(_sceneMgr->sceneRuntime().error().c_str());
		}
		return stop;
	});
}

void MainWindow::update(double nowSeconds) {
	core_trace_scoped(MainWindow);
	const bool viewModeDirty = _viewMode->isDirty();
	const bool rebuildViewports = willRebuildViewports();
	if (viewModeDirty || rebuildViewports) {
		if (rebuildViewports && !initViewports()) {
			Log::error("Failed to update scenes");
		}
		_viewMode->markClean();
		if (viewModeDirty) {
			applyViewModePanelCvars((ViewMode)_viewMode->intVal());
			const bool compactLayout = _viewMode->intVal() == (int)ViewMode::Compact;
			_requestResetDockLayout |= _compactLayout != compactLayout;
			_compactLayout = compactLayout;
		}
		updateViewMode();
	}

	ImGuiViewport *viewport = ImGui::GetMainViewport();
	const float statusBarHeight = ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.y * 2.0f;

	ImGui::SetNextWindowPos(viewport->WorkPos);
	ImGui::SetNextWindowSize(ImVec2(viewport->WorkSize.x, viewport->WorkSize.y - statusBarHeight));
	ImGui::SetNextWindowViewport(viewport->ID);
	{
		ui::ScopedStyle style;
		style.setWindowRounding(0.0f);
		style.setWindowBorderSize(0.0f);
		style.setWindowPadding(ImVec2(0.0f, 0.0f));
		ImGuiWindowFlags windowFlags = ImGuiWindowFlags_MenuBar | ImGuiWindowFlags_NoDocking;
		windowFlags |= ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings;
		windowFlags |= ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus | ImGuiWindowFlags_NoMove;
		windowFlags |= ImGuiWindowFlags_NoTitleBar;
		if (_sceneMgr->dirty()) {
			windowFlags |= ImGuiWindowFlags_UnsavedDocument;
		}

		const core::String &lastOpened = core::getVar(cfg::UIFileDialogLastFile)->strVal();
		if (_imguiWindowTitle.empty() || _cachedLastOpenedForTitle != lastOpened) {
			_cachedLastOpenedForTitle = lastOpened;
			_imguiWindowTitle = _app->windowTitle();
			_imguiWindowTitle.append("###app");
		}
		static bool keepRunning = true;
		if (!ImGui::Begin(_imguiWindowTitle.c_str(), &keepRunning, windowFlags)) {
			ImGui::SetWindowCollapsed(ImGui::GetCurrentWindow(), false);
			ImGui::End();
			_app->minimize();
			return;
		}
		if (!keepRunning) {
			_app->requestQuit();
		}
	}

	_editorDockSpace = ImGui::GetID("DockSpace");
	ImGuiID dockIdMain = _editorDockSpace;

	command::CommandExecutionListener &listener = _app->commandListener();
	const bool resetDockLayout = _menuBar.update(_app, listener, _scriptPanel) || _requestResetDockLayout;
	_requestResetDockLayout = false;
	if (resetDockLayout) {
		applyViewModePanelCvars((ViewMode)_viewMode->intVal());
		ImGui::DockBuilderRemoveNode(dockIdMain);
	}

	const bool existingLayout = ImGui::DockBuilderGetNode(dockIdMain);
	ImGui::DockSpace(dockIdMain);

	leftWidget();
	mainWidget(nowSeconds, dockIdMain);
	rightWidget();

	registerPopups();

	ImGui::End();

	_statusBar.update(TITLE_STATUSBAR, statusBarHeight, listener.command);
	_osmImportPanel.update();

	if (!existingLayout && viewport->WorkSize.x > 0.0f) {
		ImGui::DockBuilderAddNode(dockIdMain, ImGuiDockNodeFlags_DockSpace);
		ImGui::DockBuilderSetNodeSize(dockIdMain, viewport->WorkSize);
		if (_compactLayout) {
			const ImGuiID toolsDock = ImGui::DockBuilderSplitNode(dockIdMain, ImGuiDir_Left, 0.25f, nullptr, &dockIdMain);
			configureLeftTopWidgetDock(toolsDock);
			configureBrushToolbarDock(toolsDock);
			configureLeftBottomWidgetDock(toolsDock);
			configureRightTopWidgetDock(toolsDock);
			configureRightBottomWidgetDock(toolsDock);
			configureMainBottomWidgetDock(toolsDock);
			configureMainTopWidgetDock(dockIdMain);
			ImGui::DockBuilderFinish(dockIdMain);
			return;
		}
		ImGuiID dockIdLeft = ImGui::DockBuilderSplitNode(dockIdMain, ImGuiDir_Left, 0.2f, nullptr, &dockIdMain);
		ImGuiID dockIdRight = ImGui::DockBuilderSplitNode(dockIdMain, ImGuiDir_Right, 0.3f, nullptr, &dockIdMain);
		ImGuiID dockIdLeftDown = ImGui::DockBuilderSplitNode(dockIdLeft, ImGuiDir_Down, 0.55f, nullptr, &dockIdLeft);
		ImGuiID dockIdBrushToolbar = 0;
		ImGuiID dockIdLeftBottomRest = dockIdLeftDown;
		const float brushToolbarHeight = _brushPanel.toolbarDockHeight();
		if (ImGuiDockNode *leftDownNode = ImGui::DockBuilderGetNode(dockIdLeftDown)) {
			const float parentHeight = leftDownNode->Size.y;
			const float splitRatio = parentHeight > 0.0f
										 ? math::clamp(brushToolbarHeight / parentHeight, 0.18f, 0.45f)
										 : 0.22f;
			// Brush toolbar on top, settings + inspectors below (both visible, not tabbed together).
			ImGui::DockBuilderSplitNode(dockIdLeftDown, ImGuiDir_Up, splitRatio, &dockIdBrushToolbar,
										&dockIdLeftBottomRest);
		}
		ImGuiID dockIdRightDown = ImGui::DockBuilderSplitNode(dockIdRight, ImGuiDir_Down, 0.5f, nullptr, &dockIdRight);
		ImGuiID dockIdMainDown = ImGui::DockBuilderSplitNode(dockIdMain, ImGuiDir_Down, 0.20f, nullptr, &dockIdMain);

		// left side
		configureLeftTopWidgetDock(dockIdLeft);
		configureBrushToolbarDock(dockIdBrushToolbar);
		configureLeftBottomWidgetDock(dockIdLeftBottomRest);

		// right side
		configureRightTopWidgetDock(dockIdRight);
		configureRightBottomWidgetDock(dockIdRightDown);

		// main
		configureMainTopWidgetDock(dockIdMain);
		configureMainBottomWidgetDock(dockIdMainDown);

		ImGui::DockBuilderFinish(dockIdMain);
	}
}

bool MainWindow::isAnyEditMode() const {
	for (size_t i = 0; i < _viewports.size(); ++i) {
		if (!_viewports[i]->isVisible()) {
			continue;
		}
		if (_viewports[i]->isSceneMode()) {
			continue;
		}
		return true;
	}
	return false;
}

Viewport *MainWindow::hoveredViewport() {
	if (_renderPanel.isHovered()) {
		return nullptr;
	}
	for (size_t i = 0; i < _viewports.size(); ++i) {
		if (_viewports[i]->isHovered()) {
			return _viewports[i];
		}
	}
	return nullptr;
}

Viewport *MainWindow::viewportAt(const math::Vec2f &position) {
	if (ImGui::GetTopMostPopupModal() != nullptr || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)) {
		return nullptr;
	}
	ImGuiWindow *hovered = nullptr;
	ImGuiWindow *underMoving = nullptr;
	ImGui::FindHoveredWindowEx({position.x, position.y}, true, &hovered, &underMoving);
	if (_gameViewport) {
		Viewport *viewport = _gameViewport;
		return hovered && viewport->containsCanvas(hovered->Name, position) ? viewport : nullptr;
	}
	if (hovered != nullptr) {
		for (Viewport *viewport : _viewports) {
			if (viewport->containsCanvas(hovered->Name, position)) {
				return viewport;
			}
		}
	}
	return nullptr;
}

Viewport *MainWindow::visibleViewport() {
	if (_lastHoveredViewport != nullptr && _lastHoveredViewport->isVisible()) {
		return _lastHoveredViewport;
	}
	for (size_t i = 0; i < _viewports.size(); ++i) {
		if (_viewports[i]->isVisible()) {
			return _viewports[i];
		}
	}
	return nullptr;
}

bool MainWindow::isRenderPanelHovered() const {
	return _renderPanel.isHovered();
}

bool MainWindow::isRenderPanelPreparing() const {
	return _renderPanel.isPreparing();
}

float MainWindow::renderPanelPrepProgress() const {
	return _renderPanel.prepProgress();
}

void MainWindow::syncActiveCamera() {
	if (_renderPanel.isHovered()) {
		_sceneMgr->setActiveCamera(&_renderPanel.camera(), false);
	}
}

void MainWindow::requestResetDockLayout() {
	_requestResetDockLayout = true;
}

bool MainWindow::saveScreenshot(const core::String &file, const core::String &viewportId) {
	if (viewportId.empty()) {
		if (_lastHoveredViewport != nullptr) {
			if (!_lastHoveredViewport->saveImage(file.c_str())) {
				Log::warn("Failed to save screenshot to file '%s'", file.c_str());
				return false;
			}
			Log::info("Screenshot created at '%s'", file.c_str());
			return true;
		}
		return false;
	}
	for (Viewport *viewport : _viewports) {
		if (viewport->id() != viewportId.toInt()) {
			continue;
		}
		if (!viewport->saveImage(file.c_str())) {
			Log::warn("Failed to save screenshot to file '%s'", file.c_str());
			return false;
		}
		Log::info("Screenshot created at '%s'", file.c_str());
		return true;
	}
	return false;
}

void MainWindow::resetCamera() {
	if (Viewport *viewport = hoveredViewport()) {
		viewport->resetCamera();
	} else {
		for (size_t i = 0; i < _viewports.size(); ++i) {
			_viewports[i]->resetCamera();
		}
	}
}

void MainWindow::setCameraMode(voxelrender::SceneCameraMode mode) {
	if (Viewport *viewport = hoveredViewport()) {
		viewport->setCamMode(mode);
	} else {
		for (size_t i = 0; i < _viewports.size(); ++i) {
			_viewports[i]->setCamMode(mode);
		}
	}
}

void MainWindow::toggleScene() {
	if (Viewport *viewport = hoveredViewport()) {
		viewport->toggleScene();
	} else {
		for (size_t i = 0; i < _viewports.size(); ++i) {
			_viewports[i]->toggleScene();
		}
	}
}

} // namespace voxedit
