/**
 * @file
 */

#pragma once

#include "http/Client.h"

#include "core/collection/Buffer.h"
#include "io/FormatDescription.h"
#include "palette/PaletteCache.h"
#include "ui/IMGUIEx.h"
#include "ui/Panel.h"
#include "video/TexturePool.h"
#include "voxedit-ui/AnimationPanel.h"
#include "voxedit-ui/AnimationTimeline.h"
#include "voxedit-ui/ModelAssetPanel.h"
#include "voxedit-ui/BrushPanel.h"
#include "voxedit-ui/CameraPanel.h"
#include "voxedit-ui/SlicePanel.h"
#include "voxedit-ui/GameModePanel.h"
#include "voxedit-ui/ParticlePanel.h"
#include "voxedit-ui/HelpPanel.h"
#include "voxedit-ui/LSystemPanel.h"
#include "voxedit-ui/MementoPanel.h"
#include "voxedit-ui/MenuBar.h"
#include "voxedit-ui/NetworkPanel.h"
#include "voxedit-ui/NodeInspectorPanel.h"
#include "voxedit-ui/NodePropertiesPanel.h"
#include "voxedit-ui/NormalPalettePanel.h"
#include "voxedit-ui/OptionsPanel.h"
#include "voxelui/ScriptBrowserPanel.h"
#include "voxedit-ui/VoxBoxBrowserPanel.h"
#include "voxedit-ui/PalettePanel.h"
#include "voxedit-ui/PixelArtPanel.h"
#include "voxedit-ui/OSMImportPanel.h"
#include "voxedit-ui/QuitDisallowReason.h"
#include "voxedit-ui/SceneDebugPanel.h"
#include "voxedit-ui/SceneGraphPanel.h"
#include "voxedit-ui/SceneSettingsPanel.h"
#include "voxedit-ui/ScriptPanel.h"
#include "voxedit-ui/StatusBar.h"
#include "voxedit-ui/ToolsPanel.h"
#include "voxedit-util/ModelNodeSettings.h"
#include "voxedit-util/SceneManager.h"
#include "engine-config.h"
#include "voxedit-util/Config.h"

#include "voxedit-ui/BuildPanel.h"
#include "voxedit-ui/RenderPanel.h"
#include "voxelrender/RenderUtil.h"

namespace network {
class MessageTransport;
}

namespace voxedit {

class Viewport;

class MainWindow : public ui::Panel {
private:
	using Super = ui::Panel;

	core::VarPtr _viewMode;
	core::VarPtr _numViewports;
	core::VarPtr _tipOfTheDay;
	core::VarPtr _popupTipOfTheDay;
	core::VarPtr _popupWelcome;
	core::VarPtr _popupMinecraftMapping;
	core::VarPtr _popupAbout;
	core::VarPtr _popupRenameNode;

	core::Buffer<Viewport *> _viewports;
	core::ScopedPtr<Viewport> _gameViewport;
	core::SharedPtr<network::MessageTransport> _gameNetwork;
	core::String _gameAddress = "127.0.0.1";
	int _gamePort = 24800;
	void gameNetworkMenu();
	Viewport *_lastHoveredViewport = nullptr;

	bool _popupUnsaved = false;
	bool _popupNewScene = false;
	bool _popupFailedToSave = false;
	bool _popupVolumeSplit = false;
	bool _popupUnsavedChangesQuit = false;
	bool _forceQuit = false;
	bool _lastSceneMode = false;
	bool _isNewVersionAvailable = false;
	http::Client _httpClient;
	bool _requestResetDockLayout = false;
	bool _compactLayout = false;
	bool _allViewports = false;
	uint32_t _currentTip = 0;

	core::String _currentNodeName;
	core::String _imguiWindowTitle;
	ImGuiID _editorDockSpace = 0;
	core::String _cachedLastOpenedForTitle;

	ModelNodeSettings _modelNodeSettings;
	io::FileDescription _loadFile;
	video::TexturePoolPtr _texturePool;
	SceneManagerPtr _sceneMgr;

	RenderPanel _renderPanel;
	BuildPanel _buildPanel;
	LSystemPanel _lsystemPanel;
	BrushPanel _brushPanel;
	SceneGraphPanel _sceneGraphPanel;
	ToolsPanel _toolsPanel;
	ModelAssetPanel _modelAssetPanel;
	ModelBrowserState _newSceneBrowser;
	bool _showPosition = false;
	MementoPanel _mementoPanel;
	NodeInspectorPanel _nodeInspectorPanel;
	NodePropertiesPanel _nodePropertiesPanel;
	PalettePanel _palettePanel;
	NormalPalettePanel _normalPalettePanel;
	OptionsPanel _optionsPanel;
	voxelui::ScriptBrowserPanel _scriptBrowserPanel;
	VoxBoxBrowserPanel _voxBoxBrowserPanel;
	OSMImportPanel _osmImportPanel;
	MenuBar _menuBar;
	NetworkPanel _networkPanel;
	GameModePanel _gameModePanel;
	ParticlePanel _particlePanel;
	StatusBar _statusBar;
	ScriptPanel _scriptPanel;
	AnimationTimeline _animationTimeline;
	AnimationPanel _animationPanel;
	CameraPanel _cameraPanel;
	SlicePanel _slicePanel;
	SceneDebugPanel _sceneDebugPanel;
	SceneSettingsPanel _sceneSettingsPanel;
	HelpPanel _helpPanel;
	PixelArtPanel _pixelArtPanel;

	bool isSceneMode() const;

	void shutdownViewports();
	bool initViewports();

	void leftWidget();
	void mainWidget(double nowSeconds, ImGuiID dockSpace);
	void rightWidget();

	void configureMainBottomWidgetDock(ImGuiID dockId);
	void configureMainTopWidgetDock(ImGuiID dockId);
	void configureRightTopWidgetDock(ImGuiID dockId);
	void configureRightBottomWidgetDock(ImGuiID dockId);
	void configureLeftTopWidgetDock(ImGuiID dockId);
	void configureBrushToolbarDock(ImGuiID dockId);
	void configureLeftBottomWidgetDock(ImGuiID dockId);

	const char *getTip() const;

	/**
	 * called directly after loading a file. But the loading is async and might not yet have finished
	 * @sa onNewScene()
	 */
	void afterLoad();
	void checkPossibleVolumeSplit();
	void popupNewScene();
	void popupModelUnreference();
	void popupWelcome();
	void popupMinecraftMapping();
	void popupNodeRename();
	void popupNodeResize();
	void popupNodeRescale();
	void popupTipOfTheDay();
	void popupFailedSave();
	void popupUnsavedChanges();
	void popupUnsavedDiscard();
	void popupAbout();
	void popupModelNodeSettings();
	void popupVolumeSplit();
	void registerPopups();
	void updateViewMode();

public:
	MainWindow(ui::IMGUIApp *app, const SceneManagerPtr &sceneMgr, const video::TexturePoolPtr &texturePool,
			   const voxelcollection::CollectionManagerPtr &collectionMgr, const io::FilesystemPtr &filesystem,
			   palette::PaletteCache &paletteCache, const SceneRendererPtr &sceneRenderer);
	virtual ~MainWindow();
	bool init();
	void shutdown();
	static bool _popupModelUnreference;

	void stopViewportRecordings();

	// commands
	bool save(const core::String &file, const io::FormatDescription *desc, SceneSaveMode mode = SceneSaveMode::ByExtension);
	bool load(const core::String &file, const io::FormatDescription *desc);
	bool createNew(bool force);

	bool isSceneGraphDropTarget() const;
	bool isPaletteWidgetDropTarget() const;

#ifdef IMGUI_ENABLE_TEST_ENGINE
	void registerUITests(ImGuiTestEngine *engine, const char *id) override;
#endif

	const video::TexturePoolPtr &texturePool() const;
	const SceneManagerPtr &sceneManager() const {
		return _sceneMgr;
	}

	void toggleScene();
	void resetCamera();
	void resetParticleCamera() {
		_particlePanel.resetCamera();
	}
	void setCameraMode(voxelrender::SceneCameraMode mode);
	/** @brief Rebuild the default dock layout on the next frame (same as View/Reset layout). */
	void requestResetDockLayout();
	bool willRebuildViewports() const;
	/**
	 * called directly after the scene manager has finished loading a new scene
	 * @sa afterLoad()
	 */
	void onNewScene();
	void onNewPaletteImport(const core::String &paletteName, bool setActive, bool searchBestColors);
	void update(double nowSeconds);
	bool startPlay(bool approveScript = false);
	void stopPlay();
	bool updateGameView(double nowSeconds, bool stopRequested);
	QuitDisallowReason allowToQuit();
	Viewport *hoveredViewport();
	Viewport *viewportAt(const math::Vec2f &position);
	Viewport *visibleViewport();
	Viewport *activeViewport() const;
	const Viewport *focusedSceneViewport() const;
	bool isRenderPanelHovered() const;
	bool isParticlePanelHovered() const {
		return _particlePanel.isHovered();
	}
	bool isSlicePanelHovered() const { return _slicePanel.isHovered(); }
	bool isRenderPanelPreparing() const;
	float renderPanelPrepProgress() const;
	void syncActiveCamera();
	/**
	 * @brief Checks if any of the viewports is in edit mode
	 */
	bool isAnyEditMode() const;

	bool saveScreenshot(const core::String &file, const core::String &viewportId = "");
};

inline const video::TexturePoolPtr &MainWindow::texturePool() const {
	return _texturePool;
}

inline Viewport *MainWindow::activeViewport() const {
	if (_lastHoveredViewport == nullptr) {
		return _viewports[0];
	}
	return _lastHoveredViewport;
}

} // namespace voxedit
