/**
 * @file
 */

#include "../MainWindow.h"
#include "../Viewport.h"
#include "../WindowTitles.h"
#include "app/Async.h"
#include "core/ConfigVar.h"
#include "TestUtil.h"
#include "network/MessageTransport.h"
#include "network/Network.h"
#include "../ViewMode.h"
#include "core/StringUtil.h"
#include "io/Filesystem.h"
#include "io/ScopedTempFile.h"
#include "ui/PopupAbout.h"
#include "util/KeybindingHandler.h"
#include "util/VarUtil.h"
#include "voxedit-util/Config.h"
#include "voxedit-util/SceneManager.h"
#include "voxel/RawVolume.h"
#include "voxelui/ScenePreview.h"
#include "math/Vec3i.h"

namespace voxedit {

void MainWindow::registerUITests(ImGuiTestEngine *engine, const char *id) {
	_animationPanel.registerUITests(engine, TITLE_ANIMATION_SETTINGS);
	_animationTimeline.registerUITests(engine, TITLE_ANIMATION_TIMELINE);
	_modelAssetPanel.registerUITests(engine, TITLE_ASSET_MODELS);
	// collection panel tests belong to the asset panel
	_brushPanel.registerUITests(engine, TITLE_BRUSH_TOOLBAR);
	_cameraPanel.registerUITests(engine, TITLE_CAMERA);
	_slicePanel.registerUITests(engine, TITLE_SLICES);
	_gameModePanel.registerUITests(engine, TITLE_GAMEMODE);
	_particlePanel.registerUITests(engine, TITLE_PARTICLES);
	_helpPanel.registerUITests(engine, TITLE_HELP);
	_lsystemPanel.registerUITests(engine, TITLE_LSYSTEMPANEL);
	_mementoPanel.registerUITests(engine, TITLE_MEMENTO);
	_menuBar.registerUITests(engine, "##MenuBar");
	_networkPanel.registerUITests(engine, TITLE_NETWORK);
	_nodeInspectorPanel.registerUITests(engine, TITLE_NODE_INSPECTOR);
	_nodePropertiesPanel.registerUITests(engine, TITLE_NODE_PROPERTIES);
	_normalPalettePanel.registerUITests(engine, TITLE_NORMALPALETTE);
	_optionsPanel.registerUITests(engine, TITLE_OPTIONS);
	_palettePanel.registerUITests(engine, TITLE_PALETTE);
	_pixelArtPanel.registerUITests(engine, TITLE_PIXELART);
	_renderPanel.registerUITests(engine, TITLE_RENDER);
	_buildPanel.registerUITests(engine, TITLE_BUILD);
	_voxBoxBrowserPanel.registerUITests(engine, TITLE_VOXBOX_BROWSER);
	_sceneDebugPanel.registerUITests(engine, TITLE_SCENEDEBUGPANEL);
	_sceneGraphPanel.registerUITests(engine, TITLE_SCENEGRAPH);
	_sceneSettingsPanel.registerUITests(engine, TITLE_SCENE_SETTINGS);
	_scriptPanel.registerUITests(engine, TITLE_SCRIPT);
	_statusBar.registerUITests(engine, TITLE_STATUSBAR);
	_toolsPanel.registerUITests(engine, TITLE_TOOLS);
	// viewport tests are registered at init phase

	// main window itself
	struct PreviewVars {
		voxelui::ScenePreview preview{app::App::getInstance()->timeProvider()};
		bool clipped = true;
	};
	ImGuiTest *previewTest = IM_REGISTER_TEST(engine, testCategory(), "defer clipped file preview");
	previewTest->SetVarsDataType<PreviewVars>();
	previewTest->GuiFunc = [](ImGuiTestContext *ctx) {
		PreviewVars &vars = ctx->GetVars<PreviewVars>();
		ImGui::SetNextWindowSize(ImVec2(480, 480));
		if (ImGui::Begin("File preview test", nullptr, ImGuiWindowFlags_NoSavedSettings)) {
			if (vars.clipped) {
				ImGui::SetCursorPosX(ImGui::GetWindowWidth() + 1.0f);
			}
			io::FilesystemEntry entry;
			entry.name = "test.kvx";
			vars.preview.renderForFileDialog(entry, video::OpenFileMode::Open, nullptr);
		}
		ImGui::End();
	};
	previewTest->TestFunc = [](ImGuiTestContext *ctx) {
		PreviewVars &vars = ctx->GetVars<PreviewVars>();
		ctx->Yield(2);
		IM_CHECK(vars.preview.loadedPath().empty());
		vars.clipped = false;
		ctx->Yield(2);
		IM_CHECK(!vars.preview.empty());
	};

	IM_REGISTER_TEST(engine, testCategory(), "play network")->TestFunc = [=](ImGuiTestContext *ctx) {
		if (!network::isNetworkSupported()) {
			ctx->LogInfo("SKIP: Native TCP is unavailable");
			return;
		}
		IM_CHECK(prepareUITest(ctx));
		network::MessageTransport host;
		IM_CHECK(host.host(0));
		const int port = host.port();
		IM_CHECK(_sceneMgr->sceneGraph().setScript(R"(
			function tick()
				local role, id, state = g_net.status()
				g_scenegraph.get(0):setProperty("state", state)
			end
		)"));
		// The game viewport needs the main thread's graphics context.
		IM_CHECK(app::runOnMainThread([this]() { startPlay(true); }, false));
		ctx->Yield(3);
		IM_CHECK(gameViewport() != nullptr);
		IM_CHECK(_sceneMgr->playScene() != nullptr);
		ctx->SetRef("###viewport-2");
		ctx->MenuClick("Network");
		ctx->SetRef("###Menu_00");
		ctx->ItemInputValue("Port", port);
		ctx->ItemClick("Connect");
		const auto &root = _sceneMgr->playScene()->root();
		for (int i = 0; i < 60 && root.property("state") != "connected"; ++i) {
			host.update();
			ctx->Yield();
		}
		IM_CHECK(root.property("state") == "connected");
		ctx->ItemClick("Close");
		ctx->Yield(3);
		IM_CHECK(root.property("state") == "offline");
		host.close();
		ctx->ItemClick("Host");
		ctx->Yield(3);
		IM_CHECK(root.property("state") == "listening");
		IM_CHECK(app::runOnMainThread([this]() { stopPlay(); }, false));
		ctx->Yield(2);
		IM_CHECK(gameViewport() == nullptr);
		IM_CHECK(_sceneMgr->playScene() == nullptr);
		IM_CHECK(host.host(port));
	};
	IM_REGISTER_TEST(engine, testCategory(), "resize volume with pending extraction")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		const core::UUID uuid = _sceneMgr->sceneGraph().activeNodeUUID();
		const voxel::Region original = _sceneMgr->volume(uuid)->region();
		_sceneMgr->modified(uuid, original, SceneModifiedFlags::NoUndo);
		IM_CHECK(_sceneMgr->runScript("function main(node) node:volume():resize(1, 0, 0) end", {}));
		ctx->Yield(2);
		IM_CHECK(!_sceneMgr->isScriptRunning());
		IM_CHECK_EQ(_sceneMgr->volume(uuid)->region().getWidthInVoxels(), original.getWidthInVoxels() + 1);
		IM_CHECK(_sceneMgr->undo());
		ctx->Yield();
		IM_CHECK(_sceneMgr->volume(uuid)->region() == original);
	};

	IM_REGISTER_TEST(engine, testCategory(), "compact docking layout")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		const math::Vec2i &size = _app->windowDimension();
		IM_CHECK(size.x > 0 && size.y > 0);
		IM_CHECK(_app->windowDisplayScale() > 0.0f);
		IM_CHECK(mobileViewMode(390.0f, 844.0f, 1.0f) == ViewMode::Compact);
		IM_CHECK(mobileViewMode(844.0f, 390.0f, 1.0f) == ViewMode::Compact);
		IM_CHECK(mobileViewMode(1080.0f, 2400.0f, 2.625f) == ViewMode::Compact);
		IM_CHECK(mobileViewMode(2560.0f, 1600.0f, 2.0f) == ViewMode::Default);

		const core::VarPtr &viewMode = core::getVar(cfg::VoxEditViewMode);
		viewMode->setVal((int)ViewMode::Compact);
		ctx->Yield(6);
		const ImGuiWindow *palette = ImGui::FindWindowByName(TITLE_PALETTE);
		const ImGuiWindow *brushes = ImGui::FindWindowByName(TITLE_BRUSH_TOOLBAR);
		const ImGuiWindow *viewport = ImGui::FindWindowByName(Viewport::viewportId(0).c_str());
		IM_CHECK(palette != nullptr && brushes != nullptr && viewport != nullptr);
		IM_CHECK(palette->DockId != 0 && palette->DockId == brushes->DockId);
		IM_CHECK(viewport->DockId != 0 && viewport->DockId != palette->DockId);
		IM_CHECK(core::getVar(cfg::VoxEditShowBrushes)->boolVal());
		IM_CHECK(!core::getVar(cfg::VoxEditShowTools)->boolVal());
		IM_CHECK(!core::getVar(cfg::VoxEditShowScene)->boolVal());
		IM_CHECK(!core::getVar(cfg::UIShowConsole)->boolVal());

		viewMode->setVal((int)ViewMode::Default);
		ctx->Yield(6);
		IM_CHECK(core::getVar(cfg::VoxEditShowTools)->boolVal());
		IM_CHECK(palette->DockId != brushes->DockId);
	};

	IM_REGISTER_TEST(engine, testCategory(), "viewport hud follows hovered viewport")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		util::ScopedVarChange hudEnabled(cfg::VoxEditViewportHud, "true");
		util::ScopedVarChange count(cfg::VoxEditViewports, "3");
		util::ScopedVarChange overlap(cfg::VoxEditAddNodeIgnoreOverlap, "false");
		util::ScopedVarChange addNode(cfg::VoxEditAddNode, "false");
		ScopedViewMode mode(ctx, ViewMode::All);
		IM_CHECK_EQ(_viewports.size(), 3u);
		for (Viewport *viewport : _viewports) {
			if (!viewport->isSceneMode()) {
				viewport->toggleScene();
			}
		}
		ctx->Yield(3);
		for (Viewport *viewport : _viewports) {
			const core::String name = Viewport::viewportId(viewport->id());
			ctx->UndockWindow(name.c_str());
			ctx->WindowResize(name.c_str(), ImVec2(480, 450));
			ctx->WindowMove(name.c_str(), ImVec2(20 + viewport->id() * 500, 200));
		}
		_sceneMgr->setAddNodeModeActive(true);
		ctx->Yield(3);
		for (Viewport *viewport : _viewports) {
			IM_CHECK(centerOnViewport(ctx, _sceneMgr, viewport->id()));
			ctx->Yield(2);
			IM_CHECK_EQ(hoveredViewport(), viewport);
			IM_CHECK_EQ(activeViewport(), viewport);
			ImGuiWindow *hud = ImGui::FindWindowByName("##viewporthud");
			IM_CHECK(hud != nullptr && hud->Active);
			IM_CHECK_EQ(hud->BeginCount, 1);
			ImGuiWindow *view = ImGui::FindWindowByName(Viewport::viewportId(viewport->id()).c_str());
			IM_CHECK(view != nullptr);
			IM_CHECK(view->Rect().Contains(hud->Rect()));
			const ImVec2 hudPos = hud->Pos;
			IM_CHECK(centerOnViewport(ctx, _sceneMgr, viewport->id(), ImVec2(20, 0)));
			ctx->Yield(2);
			IM_CHECK_EQ(hud->Pos.x, hudPos.x);
			IM_CHECK_EQ(hud->Pos.y, hudPos.y);
			ctx->SetRef("##viewporthud");
			ctx->ItemClick("Allow overlap");
			ctx->Yield(2);
			IM_CHECK(core::getVar(cfg::VoxEditAddNodeIgnoreOverlap)->boolVal());
			IM_CHECK_EQ(activeViewport(), viewport);
			IM_CHECK_EQ(hud->BeginCount, 1);
			ctx->ItemClick("Allow overlap");
			ctx->MouseMoveToPos(ImVec2(0, 0));
			ctx->Yield(2);
			IM_CHECK(hoveredViewport() == nullptr);
			IM_CHECK_EQ(activeViewport(), viewport);
			IM_CHECK(hud->Active);
			IM_CHECK_EQ(hud->Pos.x, hudPos.x);
			IM_CHECK_EQ(hud->Pos.y, hudPos.y);
		}
		_sceneMgr->setAddNodeModeActive(false);
		ctx->Yield(2);
		IM_CHECK(!ImGui::FindWindowByName("##viewporthud")->Active);
	};

	IM_REGISTER_TEST(engine, testCategory(), "new scene unsaved changes")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		_sceneMgr->markDirty();
		IM_CHECK(focusWindow(ctx, id));
		ctx->MenuClick("File/New");
		ctx->Yield();

		IM_CHECK(isPopupOpen(POPUP_TITLE_UNSAVED));
		ctx->SetRef(POPUP_TITLE_UNSAVED);
		ctx->ItemClick("###Yes");
		ctx->SetRef(POPUP_TITLE_NEW_SCENE);
		ctx->ItemInputValue("##newscenename", "Automated ui test");
		ctx->ItemClick("###Ok");
	};

	IM_REGISTER_TEST(engine, testCategory(), "new scene")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));
		ctx->MenuClick("File/New");
		ctx->Yield();
		ctx->SetRef(POPUP_TITLE_NEW_SCENE);
		IM_CHECK_EQ(_newSceneBrowser.localSource, (int)ModelBrowserState::Templates);
		IM_CHECK(!_newSceneBrowser.hasSelection());
		IM_CHECK(ctx->ItemExists("##Width"));
		IM_CHECK(!ctx->ItemExists("##X"));
		ctx->ItemClick("###Position");
		ctx->Yield(2);
		IM_CHECK(ctx->ItemExists("##X"));
		ctx->ItemClick("###Position");
		ctx->Yield(2);
		IM_CHECK(!ctx->ItemExists("##X"));
		ctx->ItemInputValue("##newscenename", "Automated ui test");
		ctx->ItemClick("###Ok");
	};

	IM_REGISTER_TEST(engine, testCategory(), "new scene template")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));
		ctx->MenuClick("File/New");
		ctx->Yield();
		ctx->SetRef(POPUP_TITLE_NEW_SCENE);
		ctx->ItemInputValue("##search", "Knight");
		ctx->ItemClick("**/##Knight");
		IM_CHECK(!ctx->ItemExists("##newscenename"));
		ctx->ItemClick("Empty scene");
		IM_CHECK(ctx->ItemExists("##newscenename"));
		ctx->ItemClick("**/##Knight");
		ctx->ItemClick("###Ok");
		IM_CHECK(_sceneMgr->sceneGraph().findNodeByName("K_Waist") != nullptr);
	};

	IM_REGISTER_TEST(engine, testCategory(), "tip of the day")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));
		ctx->MenuClick("Help/Tip of the day");
		ctx->Yield();
		ctx->SetRef(POPUP_TITLE_TIPOFTHEDAY);
		ctx->ItemClick("###Next");
		ctx->ItemClick("###Next");
		ctx->ItemClick("###Next");
		ctx->ItemClick("###Close");
	};

	IM_REGISTER_TEST(engine, testCategory(), "welcome screen")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));
		ctx->MenuClick("Help/Welcome screen");
		ctx->Yield();
		ctx->SetRef(POPUP_TITLE_WELCOME);
		ctx->ItemClick("###Close");
	};

	IM_REGISTER_TEST(engine, testCategory(), "welcome screen options")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));
		ctx->MenuClick("Help/Welcome screen");
		ctx->Yield();
		ctx->SetRef(POPUP_TITLE_WELCOME);

		// the view mode combo should exist
		const ImGuiTestItemInfo viewMode = ctx->ItemInfo("View mode", ImGuiTestOpFlags_NoError);
		IM_CHECK(viewMode.ID != 0);

		// close
		ctx->ItemClick("Close###Close");
	};

	IM_REGISTER_TEST(engine, testCategory(), "resize node popup")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		// open the resize popup via the scene graph context menu
		IM_CHECK(focusWindow(ctx, TITLE_SCENEGRAPH));
		const scenegraph::SceneGraph &sceneGraph = _sceneMgr->sceneGraph();
		const int nodeId = sceneGraph.activeNode();
		scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraphModelNode(nodeId);
		IM_CHECK(node != nullptr);
		const core::String uiNodeId = "##nodelist/" + node->uuid().str() + "/###node";
		ctx->MouseMove(uiNodeId.c_str());
		ctx->MouseClick(ImGuiMouseButton_Right);
		ctx->MenuClick("//$FOCUSED/Resize");
		ctx->Yield();

		IM_CHECK(focusWindow(ctx, POPUP_TITLE_RESIZE_NODE));
		ctx->ItemInputValue("##minx", 0);
		ctx->ItemInputValue("##miny", 0);
		ctx->ItemInputValue("##minz", 0);
		ctx->ItemInputValue("##maxx", 15);
		ctx->ItemInputValue("##maxy", 15);
		ctx->ItemInputValue("##maxz", 15);
		ctx->ItemClick("###Ok");
		ctx->Yield();

		node = _sceneMgr->sceneGraphModelNode(nodeId);
		IM_CHECK(node != nullptr);
		IM_CHECK_EQ(node->region().getWidthInVoxels(), 16);
	};

	IM_REGISTER_TEST(engine, testCategory(), "rescale node popup")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(newFilledScene(ctx, _sceneMgr, "rescalenodetest"));

		// open the rescale popup via the scene graph context menu
		IM_CHECK(focusWindow(ctx, TITLE_SCENEGRAPH));
		const scenegraph::SceneGraph &sceneGraph = _sceneMgr->sceneGraph();
		const int nodeId = sceneGraph.activeNode();
		scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraphModelNode(nodeId);
		IM_CHECK(node != nullptr);
		const core::String uiNodeId = "##nodelist/" + node->uuid().str() + "/###node";
		ctx->MouseMove(uiNodeId.c_str());
		ctx->MouseClick(ImGuiMouseButton_Right);
		ctx->MenuClick("//$FOCUSED/Rescale content");
		ctx->Yield();

		IM_CHECK(focusWindow(ctx, POPUP_TITLE_RESCALE_NODE));
		// verify the popup opened and has the expected controls
		const ImGuiTestItemInfo voxelSize = ctx->ItemInfo("Voxel size", ImGuiTestOpFlags_NoError);
		IM_CHECK(voxelSize.ID != 0);
		const ImGuiTestItemInfo aspectRatio = ctx->ItemInfo("Maintain aspect ratio", ImGuiTestOpFlags_NoError);
		IM_CHECK(aspectRatio.ID != 0);
		ctx->ItemClick("###Ok");
		ctx->Yield(3);
	};

	IM_REGISTER_TEST(engine, testCategory(), "extensions download scripts")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));
		ctx->MenuClick("Extensions/Download scripts...");
		ctx->Yield();
		IM_CHECK(focusWindow(ctx, TITLE_SCRIPT_BROWSER));
	};

	IM_REGISTER_TEST(engine, testCategory(), "extensions voxbox browser")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));
		ctx->MenuClick("Extensions/VoxBox Browser...");
		ctx->Yield();
		IM_CHECK(focusWindow(ctx, TITLE_VOXBOX_BROWSER));
	};

	IM_REGISTER_TEST(engine, testCategory(), "about screen")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));
		ctx->MenuClick("Help/About");
		ctx->Yield();
		ctx->SetRef(POPUP_TITLE_ABOUT);
		const ImGuiID wrapperId = ctx->WindowInfo("##scrollwindow").ID;
		ctx->SetRef(wrapperId);
		ctx->MouseMove("##abouttabbar/Credits");
		ctx->MouseClick();
		ctx->MouseMove("##abouttabbar/Paths");
		ctx->MouseClick();
		ctx->SetRef(POPUP_TITLE_ABOUT);
		ctx->ItemClick("###Close");
	};

	IM_REGISTER_TEST(engine, testCategory(), "record start")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));
		ctx->MenuClick("File/Record/Start recording");
		ctx->Yield();
		IM_CHECK(saveFile(ctx, "recording.vrec"));
		IM_CHECK(_sceneMgr->isRecording());
		scenegraph::SceneGraphNode *model = _sceneMgr->sceneGraphModelNodeByUUID(_sceneMgr->activeNodeUUID());
		IM_CHECK(model != nullptr);
		IM_CHECK(setVoxel(_sceneMgr, model, math::Vec3i(1, 1, 1), voxel::createVoxel(voxel::VoxelType::Generic, 1)));
		IM_CHECK(setVoxel(_sceneMgr, model, math::Vec3i(2, 2, 2), voxel::createVoxel(voxel::VoxelType::Generic, 2)));
		const core::String recordingFile = _sceneMgr->recorder().filename();
		IM_CHECK(focusWindow(ctx, id));
		ctx->MenuClick("File/Record/Stop recording");
		ctx->Yield();
		IM_CHECK(!_sceneMgr->isRecording());

		IM_CHECK(focusWindow(ctx, id));

		// playback the recorded file
		IM_CHECK(_sceneMgr->startPlayback(recordingFile));
		IM_CHECK(_sceneMgr->isPlaying());
		// process frames until playback finishes or we've waited long enough
		for (int i = 0; i < 60 && _sceneMgr->isPlaying(); ++i) {
			ctx->Yield();
		}
		IM_CHECK(!_sceneMgr->isPlaying());
		scenegraph::SceneGraphNode *model2 = _sceneMgr->sceneGraphModelNodeByUUID(_sceneMgr->activeNodeUUID());
		IM_CHECK(model2 != nullptr);
		IM_CHECK(model2->volume()->voxel(math::Vec3i(1, 1, 1)).getColor() == 1);
		IM_CHECK(model2->volume()->voxel(math::Vec3i(2, 2, 2)).getColor() == 2);
	};

	IM_REGISTER_TEST(engine, testCategory(), "select menu")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));
		ctx->MenuClick("Select/None");
		ctx->Yield();
		IM_CHECK(focusWindow(ctx, id));
		ctx->MenuClick("Select/All");
		ctx->Yield();
		IM_CHECK(focusWindow(ctx, id));
		ctx->MenuClick("Select/Invert");
		ctx->Yield();
	};

	IM_REGISTER_TEST(engine, testCategory(), "file save")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));
		ctx->MenuClick("File/Save");
		ctx->Yield();
	};

	IM_REGISTER_TEST(engine, testCategory(), "file load dialog")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));
		ctx->MenuClick("File/Load");
		ctx->Yield();
		// the load dialog opens the "Select a file" popup
		IM_CHECK(focusWindow(ctx, "Select a file"));
		ctx->ItemClick("###Cancel");
	};

	IM_REGISTER_TEST(engine, testCategory(), "file save as")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));
		ctx->MenuClick("File/Save as");
		ctx->Yield();
		IM_CHECK(saveFile(ctx, "uitest.vengi"));
		const core::String suggestedFilename = _sceneMgr->getSuggestedFilename();
		IM_CHECK(core::string::endsWith(suggestedFilename, "uitest.vengi"));
		// load the saved file and verify the name is still correct
		io::FileDescription fd;
		fd.set(suggestedFilename);
		IM_CHECK(_sceneMgr->load(fd));
		for (int i = 0; i < 20 && _sceneMgr->isLoading(); ++i) {
			ctx->Yield();
		}
		IM_CHECK(!_sceneMgr->isLoading());
		IM_CHECK_STR_EQ(_sceneMgr->getSuggestedFilename().c_str(), suggestedFilename.c_str());
	};

	IM_REGISTER_TEST(engine, testCategory(), "save imported scene as project")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));
		ctx->MenuClick("File/Save");
		ctx->Yield();
		IM_CHECK(cancelSaveFile(ctx));
		IM_CHECK(_sceneMgr->projectFilename().empty());

		const io::FilesystemPtr &filesystem = _app->filesystem();
		const core::String stem = "uitest-project-" + core::UUID::generate().str();
		const core::String sourcePath = filesystem->homeWritePath(stem + ".vox");
		const core::String projectPath = filesystem->homeWritePath(stem + ".vengi");
		const core::String exportName = stem + "-export.vox";
		const core::String exportPath = filesystem->homeWritePath(exportName);
		io::ScopedTempFile cleanupSource(sourcePath);
		io::ScopedTempFile cleanupProject(projectPath);
		io::ScopedTempFile cleanupExport(exportPath);
		IM_CHECK(cleanupSource.valid());
		IM_CHECK(cleanupProject.valid());
		IM_CHECK(cleanupExport.valid());
		IM_CHECK(setVoxel(_sceneMgr, _sceneMgr->sceneGraphModelNode(_sceneMgr->activeNode()), math::Vec3i(1, 1, 1),
						  voxel::createVoxel(voxel::VoxelType::Generic, 1)));
		io::FileDescription source;
		source.set(sourcePath);
		IM_CHECK(_sceneMgr->save(source, SceneSaveMode::Export));
		const core::String original = filesystem->load(sourcePath);
		IM_CHECK(!original.empty());
		const auto sourceUnchanged = [&]() {
			const core::String bytes = filesystem->load(sourcePath);
			return bytes.size() == original.size() && SDL_memcmp(bytes.c_str(), original.c_str(), bytes.size()) == 0;
		};
		IM_CHECK(_sceneMgr->load(source));
		for (int i = 0; i < 60 && _sceneMgr->isLoading(); ++i) {
			ctx->Yield();
		}
		IM_CHECK(!_sceneMgr->isLoading());
		IM_CHECK(_sceneMgr->filename().name == sourcePath);
		_sceneMgr->markDirty();

		IM_CHECK(focusWindow(ctx, id));
		IM_CHECK(pressKey(ctx, SDLK_S, SDL_KMOD_LCTRL));
		IM_CHECK(cancelSaveFile(ctx));
		IM_CHECK(_sceneMgr->dirty());
		IM_CHECK(!filesystem->exists(projectPath));
		IM_CHECK(sourceUnchanged());

		IM_CHECK(focusWindow(ctx, id));
		IM_CHECK(pressKey(ctx, SDLK_S, SDL_KMOD_LCTRL));
		IM_CHECK(saveFile(ctx, stem.c_str()));
		IM_CHECK(_sceneMgr->projectFilename() == projectPath);
		IM_CHECK(!_sceneMgr->dirty());

		_sceneMgr->markDirty();
		IM_CHECK(focusWindow(ctx, id));
		ctx->MenuClick("File/Export");
		ctx->Yield();
		IM_CHECK(saveFile(ctx, exportName.c_str()));
		IM_CHECK(filesystem->exists(exportPath));
		IM_CHECK(_sceneMgr->dirty());
		IM_CHECK(_sceneMgr->projectFilename() == projectPath);

		IM_CHECK(focusWindow(ctx, id));
		IM_CHECK(pressKey(ctx, SDLK_S, SDL_KMOD_LCTRL));
		IM_CHECK(!_sceneMgr->dirty());
		IM_CHECK(sourceUnchanged());
		IM_CHECK(cleanupSource.remove());
		IM_CHECK(cleanupProject.remove());
		IM_CHECK(cleanupExport.remove());
	};

	IM_REGISTER_TEST(engine, testCategory(), "bindings dialog delete")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));
		ctx->MenuClick("Edit/Bindings");
		ctx->Yield();
		IM_CHECK(focusWindow(ctx, "Bindings"));

		// count the bindings before deletion
		const util::BindMap bindingsBefore = app()->keybindingHandler().bindings();
		const int countBefore = (int)bindingsBefore.size();
		IM_CHECK(countBefore > 0);

		// click the first delete button in the bindings table
		ctx->ItemClick("**/###del-key-0");
		ctx->Yield();

		const util::BindMap bindingsAfter = app()->keybindingHandler().bindings();
		const int countAfter = (int)bindingsAfter.size();
		IM_CHECK_EQ(countAfter, countBefore - 1);

		// close the dialog by clicking the window close button
		ctx->WindowClose("");
	};

	IM_REGISTER_TEST(engine, testCategory(), "bindings dialog change binding")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));
		ctx->MenuClick("Edit/Bindings");
		ctx->Yield();
		IM_CHECK(focusWindow(ctx, "Bindings"));

		// double-click first row to start recording a new binding
		ctx->ItemDoubleClick("**/##row-0");
		ctx->Yield();

		// press a key to record (F9 is unlikely to conflict)
		ctx->KeyPress(ImGuiKey_F9);
		ctx->Yield();

		// capture the bindings before applying
		const util::BindMap bindingsBefore = app()->keybindingHandler().bindings();
		const int countBefore = (int)bindingsBefore.size();

		// apply the new binding
		ctx->ItemClick("Apply");
		ctx->Yield();

		// validate the binding: count should remain the same (one removed, one added)
		const util::BindMap bindingsAfter = app()->keybindingHandler().bindings();
		const int countAfter = (int)bindingsAfter.size();
		IM_CHECK_EQ(countAfter, countBefore);

		// verify that a binding with F9 key exists
		bool foundF9 = false;
		for (auto it = bindingsAfter.begin(); it != bindingsAfter.end(); ++it) {
			const core::String &keyBinding = util::KeyBindingHandler::toString(it->first, it->second.modifier, it->second.count);
			if (core::string::icontains(keyBinding, "f9")) {
				foundF9 = true;
				break;
			}
		}
		IM_CHECK(foundF9);

		// close the dialog by clicking the window close button
		ctx->WindowClose("");
	};

	IM_REGISTER_TEST(engine, testCategory(), "bindings dialog change keymap")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));
		ctx->MenuClick("Edit/Bindings");
		ctx->Yield();
		IM_CHECK(focusWindow(ctx, "Bindings"));

		const core::VarPtr uiKeyMap = core::Var::getVar(cfg::UIKeyMap);
		const int initialKeyMap = uiKeyMap->intVal();
		util::ScopedVarChange restoreKeyMap(uiKeyMap, initialKeyMap);

		// change to a different keymap via the combo
		// the keymaps are: 0=Magicavoxel, 1=Blender, 2=Vengi, 3=Qubicle, 4=Goxel, 5=3dsMax
		const int targetKeyMap = (initialKeyMap == 1) ? 2 : 1;
		const char *targetName = (targetKeyMap == 1) ? "Blender" : "Vengi";
		const core::String comboPath = core::String::format("Keymap/%s", targetName);
		ctx->ComboClick(comboPath.c_str());
		ctx->Yield();

		IM_CHECK_EQ(uiKeyMap->intVal(), targetKeyMap);

		// close the dialog by clicking the window close button
		ctx->WindowClose("");
	};

	IM_REGISTER_TEST(engine, testCategory(), "bindings dialog 3dsmax keymap")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));
		ctx->MenuClick("Edit/Bindings");
		ctx->Yield();
		IM_CHECK(focusWindow(ctx, "Bindings"));

		const core::VarPtr uiKeyMap = core::Var::getVar(cfg::UIKeyMap);
		const int initialKeyMap = uiKeyMap->intVal();
		util::ScopedVarChange restoreKeyMap(uiKeyMap, initialKeyMap);

		ctx->ComboClick("Keymap/3dsMax");
		ctx->Yield();

		const util::BindMap bindings = app()->keybindingHandler().bindings();
		bool altMiddleRotate = false;
		bool middlePan = false;
		bool rightMouseRotate = false;
		bool leftAltPan = false;
		for (auto it = bindings.begin(); it != bindings.end(); ++it) {
			const core::String &command = it->second.command;
			const core::String keyBinding = util::KeyBindingHandler::toString(it->first, it->second.modifier, it->second.count);
			if (command == "+camera_rotate" && keyBinding == "alt+middle_mouse") {
				altMiddleRotate = true;
			} else if (command == "+camera_pan" && keyBinding == "middle_mouse") {
				middlePan = true;
			} else if (command == "+camera_rotate" && keyBinding == "right_mouse") {
				rightMouseRotate = true;
			} else if (command == "+camera_pan" && keyBinding == "left_alt") {
				leftAltPan = true;
			}
		}

		IM_CHECK(altMiddleRotate);
		IM_CHECK(middlePan);
		IM_CHECK(!rightMouseRotate);
		IM_CHECK(!leftAltPan);

		ctx->WindowClose("");
	};

	IM_REGISTER_TEST(engine, testCategory(), "model node settings popup")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));

		const scenegraph::SceneGraph &sceneGraph = _sceneMgr->sceneGraph();
		const int modelsBefore = (int)sceneGraph.size(scenegraph::SceneGraphNodeType::Model);

		// open the model node settings popup via the scene graph panel toolbar
		IM_CHECK(focusWindow(ctx, TITLE_SCENEGRAPH));
		ctx->ItemClick("toolbar/###button0");
		ctx->Yield();

		IM_CHECK(focusWindow(ctx, POPUP_TITLE_MODEL_NODE_SETTINGS));
		ctx->ItemInputValue("##modelsettingsname", "test model node");
		ctx->ItemInputValue("##posx", 1);
		ctx->ItemInputValue("##posy", 2);
		ctx->ItemInputValue("##posz", 3);
		ctx->ItemInputValue("Width", 16);
		ctx->ItemInputValue("Height", 16);
		ctx->ItemInputValue("Depth", 16);
		ctx->ItemClick("###Ok");
		ctx->Yield();

		IM_CHECK_EQ((int)sceneGraph.size(scenegraph::SceneGraphNodeType::Model), modelsBefore + 1);
	};

	IM_REGISTER_TEST(engine, testCategory(), "model unreference popup")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		// create a reference node
		scenegraph::SceneGraph &sceneGraph = _sceneMgr->sceneGraph();
		command::executeCommands("modelref");
		ctx->Yield(3);
		const int refsBefore = (int)sceneGraph.size(scenegraph::SceneGraphNodeType::ModelReference);
		IM_CHECK(refsBefore >= 1);

		// find and activate the reference node
		int refNodeId = InvalidNodeId;
		for (auto iter = sceneGraph.beginAllModels(); iter != sceneGraph.end(); ++iter) {
			if ((*iter).isReferenceNode()) {
				refNodeId = (*iter).id();
				break;
			}
		}
		IM_CHECK(refNodeId != InvalidNodeId);
		_sceneMgr->nodeActivate(_sceneMgr->sceneGraph().uuid(refNodeId));
		ctx->Yield();

		// trigger the unreference popup
		_popupModelUnreference = true;
		ctx->Yield(3);

		IM_CHECK(isPopupOpen(POPUP_TITLE_MODEL_UNREFERENCE));
		ctx->SetRef(POPUP_TITLE_MODEL_UNREFERENCE);
		ctx->ItemClick("###Yes");
		ctx->Yield(3);

		const int refsAfter = (int)sceneGraph.size(scenegraph::SceneGraphNodeType::ModelReference);
		IM_CHECK(refsAfter < refsBefore);
	};

	IM_REGISTER_TEST(engine, testCategory(), "failed to save popup")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));

		// trigger the failed to save popup
		_popupFailedToSave = true;
		ctx->Yield(3);

		// the flag should have been consumed by the popup opening
		IM_CHECK(!_popupFailedToSave);

		// try to click Ok if the popup is open
		if (isPopupOpen(POPUP_TITLE_FAILED_TO_SAVE)) {
			ctx->SetRef(POPUP_TITLE_FAILED_TO_SAVE);
			ctx->ItemClick("###Ok");
			ctx->Yield();
		}
	};

	IM_REGISTER_TEST(engine, testCategory(), "volume split suggestion popup")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));

		// trigger the volume split popup
		_popupVolumeSplit = true;
		ctx->Yield(3);

		if (isPopupOpen(POPUP_TITLE_VOLUME_SPLIT)) {
			ctx->SetRef(POPUP_TITLE_VOLUME_SPLIT);
			ctx->ItemClick("###No");
			ctx->Yield();
		}
		IM_CHECK(!_popupVolumeSplit);
	};

	IM_REGISTER_TEST(engine, testCategory(), "minecraft mapping popup")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));
		_popupMinecraftMapping->setVal(true);
		ctx->Yield(3);
		if (isPopupOpen(POPUP_TITLE_MINECRAFTMAPPING)) {
			ctx->SetRef(POPUP_TITLE_MINECRAFTMAPPING);
			const ImGuiTestItemInfo table = ctx->ItemInfo("##minecraftmapping", ImGuiTestOpFlags_NoError);
			IM_CHECK(table.ID != 0);
			ctx->ItemClick("Close###Close");
			ctx->Yield();
		}
		IM_CHECK(!_popupMinecraftMapping->boolVal());
	};

	IM_REGISTER_TEST(engine, testCategory(), "view menu panel visibility")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));
		core::getVar(cfg::VoxEditShowPalette)->setVal(true);
		core::getVar(cfg::VoxEditShowScene)->setVal(true);
		core::getVar(cfg::VoxEditShowBrushes)->setVal(true);
		ctx->Yield();
		IM_CHECK(focusWindow(ctx, TITLE_PALETTE));
		IM_CHECK(focusWindow(ctx, TITLE_SCENEGRAPH));
		IM_CHECK(focusWindow(ctx, TITLE_BRUSH_TOOLBAR));
		IM_CHECK(focusWindow(ctx, TITLE_BRUSH_SETTINGS));

		IM_CHECK(focusWindow(ctx, id));
		IM_CHECK(toggleMenuCheckbox(ctx, "View/Palette", cfg::VoxEditShowPalette));
		IM_CHECK(core::getVar(cfg::VoxEditShowPalette)->boolVal());
		IM_CHECK(focusWindow(ctx, TITLE_PALETTE));

		IM_CHECK(focusWindow(ctx, id));
		IM_CHECK(toggleMenuCheckbox(ctx, "View/Scene", cfg::VoxEditShowScene));
		IM_CHECK(core::getVar(cfg::VoxEditShowScene)->boolVal());
		IM_CHECK(focusWindow(ctx, TITLE_SCENEGRAPH));

		IM_CHECK(focusWindow(ctx, id));
		IM_CHECK(toggleMenuCheckbox(ctx, "View/Brushes", cfg::VoxEditShowBrushes));
		IM_CHECK(core::getVar(cfg::VoxEditShowBrushes)->boolVal());
		IM_CHECK(focusWindow(ctx, TITLE_BRUSH_TOOLBAR));
		IM_CHECK(focusWindow(ctx, TITLE_BRUSH_SETTINGS));
	};
}

} // namespace voxedit
