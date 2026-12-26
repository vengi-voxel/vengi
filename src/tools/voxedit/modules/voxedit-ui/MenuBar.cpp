/**
 * @file
 */

#include "MenuBar.h"
#include "core/TraceScoped.h"
#include "memento/MementoHandler.h"
#include "OptionsPanel.h"
#include "OSMImportPanel.h"
#include "SceneDebugPanel.h"
#include "ScriptPanel.h"
#include "ViewMode.h"
#include "app/App.h"
#include "command/CommandHandler.h"
#include "core/ConfigVar.h"
#include "core/collection/Array.h"
#include "engine-config.h"
#include "imgui.h"
#include "ui/IMGUIApp.h"
#include "ui/IMGUIEx.h"
#include "ui/IconsLucide.h"
#include "voxedit-util/Config.h"
#include "voxedit-util/SceneManager.h"
#include "voxedit-util/ShadingMode.h"
#include "voxel/SurfaceExtractor.h"
#include "voxelrender/RenderUtil.h"

namespace voxedit {

void MenuBar::viewportOptions(SceneManager &sceneMgr) {
	ImGui::IconCheckboxVar(ICON_LC_GRID_3X3, cfg::VoxEditShowgrid);
	ImGui::IconCheckboxVar(ICON_LC_ROTATE_3D, cfg::VoxEditShowaxis);
	ImGui::IconCheckboxVar(ICON_LC_LOCK, cfg::VoxEditShowlockedaxis);
	ImGui::IconCheckboxVar(ICON_LC_BOX, cfg::VoxEditShowaabb);
	ImGui::IconCheckboxVar(ICON_LC_BOXES, cfg::VoxEditShowColliders);
	static const char *ikModes[] = {N_("Off"), N_("Selected chain"), N_("All chains")};
	ImGui::ComboVar(cfg::VoxEditShowIK, ikModes, lengthof(ikModes));
	ImGui::IconCheckboxVar(ICON_LC_BONE, cfg::VoxEditShowBones);
	ImGui::IconCheckboxVar(ICON_LC_FRAME, cfg::VoxEditShowPlane);
	ImGui::IconSliderVarInt(ICON_LC_GRIP, cfg::VoxEditPlaneSize);

	const voxel::SurfaceExtractionType meshMode = (voxel::SurfaceExtractionType)core::getVar(cfg::VoxelMeshMode)->intVal();
	ImGui::BeginDisabled(voxel::hasGeneratedNormals(meshMode));
	ImGui::IconCheckboxVar(ICON_LC_BOX, cfg::RenderOutline);
	if (core::getVar(cfg::VoxEditShowNormalPalette)->boolVal()) {
		ImGui::IconCheckboxVar(ICON_LC_BOX, cfg::RenderNormals);
	}
	ImGui::IconCheckboxVar(ICON_LC_BRICK_WALL, cfg::RenderCheckerBoard);
	ImGui::IconCheckboxVar(ICON_LC_SCAN, cfg::RenderRaycast);
	ImGui::EndDisabled();
	int currentShadingMode = core::getVar(cfg::VoxEditShadingMode)->intVal();
	const char* currentLabel = (currentShadingMode >= 0 && currentShadingMode < (int)lengthof(ShadingModeLabels)) ?
		_(ShadingModeLabels[currentShadingMode]) : _("Unknown");

	if (ImGui::BeginIconCombo(ICON_LC_SPOTLIGHT, _("Shading"), currentLabel)) {
		for (int i = 0; i < (int)lengthof(ShadingModeLabels); ++i) {
			const bool isSelected = (currentShadingMode == i);
			if (ImGui::Selectable(_(ShadingModeLabels[i]), isSelected)) {
				sceneMgr.setShadingMode((ShadingMode)i);
			}
			if (isSelected) {
				ImGui::SetItemDefaultFocus();
			}
		}
		ImGui::EndCombo();
	}
	ImGui::IconCheckboxVar(ICON_LC_SUN, cfg::ClientBloom);
	ImGui::ComboVar(cfg::RenderToneMapping, voxelrender::ToneMappingItems, voxelrender::ToneMappingMax);
	ImGui::Separator();
	ImGui::IconCheckboxVar(ICON_LC_MESSAGE_SQUARE, cfg::VoxEditViewportHud);
	ImGui::IconCheckboxVar(ICON_LC_BOX, cfg::VoxEditAddNode);
}

void MenuBar::init() {
}

void MenuBar::viewModeOption() {
	const core::Array<core::String, (int)ViewMode::Max> viewModes = {
		getViewModeString(ViewMode::Default),			// Default
		getViewModeString(ViewMode::Simple),			// Simple
		getViewModeString(ViewMode::All),				// All
		getViewModeString(ViewMode::TiberianSun),		// TiberianSun
		getViewModeString(ViewMode::RedAlert2),		// RedAlert2
		getViewModeString(ViewMode::MinecraftSkin),	// MinecraftSkin
		getViewModeString(ViewMode::AceOfSpades),		// AceOfSpades
		getViewModeString(ViewMode::Minimal),
		getViewModeString(ViewMode::Compact)
	};
	static_assert(9 == (size_t)ViewMode::Max, "Unexpected viewmode array size");
	const core::VarPtr &viewMode = core::getVar(cfg::VoxEditViewMode);
	ImGui::ComboVar(viewMode, viewModes);
}

bool MenuBar::update(ui::IMGUIApp *app, command::CommandExecutionListener &listener, ScriptPanel &scriptPanel) {
	core_trace_scoped(MenuBar);
	bool resetDockLayout = false;
	if (ImGui::BeginMenuBar()) {
		ImGui::Dummy({});

		const core::UUID &activeNodeUUID = _sceneMgr->activeNodeUUID();

		if (ImGui::BeginIconMenu(ICON_LC_FILE, _("File"))) {
			const bool hasSelection = _sceneMgr->hasSelection(activeNodeUUID);
			ImGui::CommandIconMenuItem(ICON_LC_SQUARE, _("New"), "new", true, &listener);
			ImGui::CommandIconMenuItem(ICON_LC_FILE_INPUT, _("Load"), "load", true, &listener);
			_app->lastOpenedMenu();

			ImGui::CommandIconMenuItem(ICON_LC_SAVE, _("Save"), "save", true, &listener);
			ImGui::CommandIconMenuItem(ICON_LC_SAVE, _("Save as"), "saveas", true, &listener);
			ImGui::CommandIconMenuItem(ICON_LC_FILE_OUTPUT, _("Export"), "export", true, &listener);
			ImGui::CommandIconMenuItem(ICON_LC_FILE, _("Save selection"), "exportselection", hasSelection, &listener);
			ImGui::Separator();

			ImGui::CommandIconMenuItem(ICON_LC_SQUARE_PLUS, _("Add file to scene"), "import", true, &listener);
			ImGui::CommandIconMenuItem(ICON_LC_SQUARE_PLUS, _("Add directory to scene"), "importdirectory", true,
									   &listener);
			if (ImGui::IconMenuItem(ICON_LC_MAP, _("Import OpenStreetMap..."))) {
				_osmImportPanel.open();
			}
			ImGui::Separator();
			if (ImGui::BeginIconMenu(ICON_LC_CIRCLE, _("Record"))) {
				const bool isRecording = _sceneMgr->isRecording();
				const bool isPlaying = _sceneMgr->isPlaying();
				if (!isRecording) {
					ImGui::CommandIconMenuItem(ICON_LC_CIRCLE, _("Start recording"), "record_start", !isPlaying, &listener);
				} else {
					ImGui::CommandIconMenuItem(ICON_LC_SQUARE, _("Stop recording"), "record_stop", true, &listener);
				}
				ImGui::Separator();
				if (!isPlaying) {
					ImGui::CommandIconMenuItem(ICON_LC_PLAY, _("Playback"), "record_playback", !isRecording, &listener);
				} else {
					ImGui::CommandIconMenuItem(ICON_LC_SQUARE, _("Stop playback"), "record_playback_stop", true, &listener);
					const bool isPaused = _sceneMgr->isPlaybackPaused();
					if (isPaused) {
						ImGui::CommandIconMenuItem(ICON_LC_PLAY, _("Resume"), "record_playback_resume", true, &listener);
					} else {
						ImGui::CommandIconMenuItem(ICON_LC_PAUSE, _("Pause"), "record_playback_pause", true, &listener);
					}
				}
				float speed = _sceneMgr->playbackSpeed();
				if (ImGui::SliderFloat(_("Speed (s)"), &speed, 0.0f, 2.0f, "%.1f s")) {
					_sceneMgr->setPlaybackSpeed(speed);
				}
				ImGui::EndMenu();
			}
			ImGui::Separator();
			if (ImGui::IconMenuItem(ICON_LC_DOOR_CLOSED, _("Quit"))) {
				app->requestQuit();
			}
			ImGui::EndMenu();
		}
		if (ImGui::BeginIconMenu(ICON_LC_MENU, _("Edit"))) {
			const bool hasSelection = _sceneMgr->hasSelection(activeNodeUUID);
			const memento::MementoHandler &mementoHandler = _sceneMgr->mementoHandler();
			ImGui::CommandIconMenuItem(ICON_LC_UNDO, _("Undo"), "undo", mementoHandler.canUndo(), &listener);
			ImGui::CommandIconMenuItem(ICON_LC_REDO, _("Redo"), "redo", mementoHandler.canRedo(), &listener);
			ImGui::Separator();
			ImGui::CommandIconMenuItem(ICON_LC_CLIPBOARD_COPY, _("Copy"), "copy", hasSelection, &listener);
			ImGui::CommandIconMenuItem(ICON_LC_SCISSORS, _("Cut"), "cut", hasSelection, &listener);
			ImGui::CommandIconMenuItem(ICON_LC_CLIPBOARD_PASTE, _("Paste at reference"), "paste",
									   _sceneMgr->clipboardData(), &listener);
			ImGui::CommandIconMenuItem(ICON_LC_CLIPBOARD_PASTE, _("Paste at cursor"), "pastecursor",
									   _sceneMgr->clipboardData(), &listener);
			ImGui::CommandIconMenuItem(ICON_LC_CLIPBOARD_PASTE, _("Paste as new node"), "pastenewnode",
									   _sceneMgr->clipboardData(), &listener);
			ImGui::CommandIconMenuItem(ICON_LC_BOX, _("New model from selection"), "selectiontonewnode",
									   hasSelection, &listener);
			ImGui::CommandIconMenuItem(ICON_LC_CLIPBOARD_PASTE, _("Paste as stamp"), "stampbrushpaste",
									   _sceneMgr->clipboardData(), &listener);
			ImGui::Separator();
			ImGui::CommandIconMenuItem(ICON_LC_CLIPBOARD_COPY, _("Global copy selected"), "globalcopy", hasSelection, &listener);
			ImGui::CommandIconMenuItem(ICON_LC_CLIPBOARD_COPY, _("Global copy visible"), "globalcopyvisible", true, &listener);
			ImGui::CommandIconMenuItem(ICON_LC_CLIPBOARD_PASTE, _("Global paste to ref"), "globalpastetoref", true, &listener);
			ImGui::CommandIconMenuItem(ICON_LC_CLIPBOARD_PASTE, _("Global paste as node"), "globalpastenode", true, &listener);
			ImGui::Separator();
			if (ImGui::IconMenuItem(ICON_LC_SETTINGS, _("Options"))) {
				if (_optionsPanel) {
					_optionsPanel->toggleVisible();
				}
			}
			ImGui::Separator();
			if (ImGui::ButtonFullWidth(_("Bindings"))) {
				app->showBindingsDialog();
			}
			ImGui::EndMenu();
		}
		if (ImGui::BeginIconMenu(ICON_LC_SCAN, _("Select"))) {
			ImGui::CommandIconMenuItem(ICON_LC_SCAN, _("None"), "select none", true, &listener);
			ImGui::CommandIconMenuItem(ICON_LC_SQUARE_DASHED_MOUSE_POINTER, _("Select"), "brushselect", true, &listener);
			ImGui::CommandIconMenuItem(ICON_LC_SCAN, _("Invert"), "select invert", true, &listener);
			ImGui::CommandIconMenuItem(ICON_LC_SCAN, _("All"), "select all", true, &listener);
			ImGui::Separator();
			ImGui::CommandIconMenuItem(ICON_LC_PAINTBRUSH, _("Paint selection"), "colorselected", true, &listener);
			ImGui::CommandIconMenuItem(ICON_LC_SCAN, _("Select voxels by color"), "selectcolors", true, &listener);
			ImGui::CommandIconMenuItem(ICON_LC_SCAN, _("Deselect by color"), "deselectcolor", true, &listener);
			ImGui::CommandIconMenuItem(ICON_LC_SCAN, _("Keep only color in selection"), "selectonlycolor", true, &listener);
			ImGui::CommandIconMenuItem(ICON_LC_TRASH, _("Delete voxels by color"), "deletecolors", true, &listener);
			ImGui::CommandIconMenuItem(ICON_LC_SCAN, _("Select Only Edges"), "selectonlyedges", true, &listener);
			ImGui::CommandIconMenuItem(ICON_LC_SCAN, _("Select Only Wall Edges"), "selectonlywalledges", true, &listener);
			ImGui::CommandIconMenuItem(ICON_LC_SCAN, _("Select Only Corners"), "selectonlycorners", true, &listener);
			ImGui::Separator();
			ImGui::CommandIconMenuItem(ICON_LC_EXPAND, _("Grow Selection"), "selectiongrow", true, &listener);
			ImGui::CheckboxVar(cfg::VoxEditAutoSelect);
			ImGui::EndMenu();
		}
		if (ImGui::BeginIconMenu(ICON_LC_EYE, _("View"))) {
			viewModeOption();
			ImGui::Separator();
			ImGui::CheckboxVar(cfg::VoxEditShowScene);
			ImGui::CheckboxVar(cfg::VoxEditShowTools);
			ImGui::CheckboxVar(cfg::VoxEditShowBrushes);
			ImGui::CheckboxVar(cfg::VoxEditShowPalette);
			ImGui::CheckboxVar(cfg::VoxEditShowNormalPalette);
			ImGui::CheckboxVar(cfg::VoxEditShowNodeInspector);
			ImGui::CheckboxVar(cfg::VoxEditShowNodeProperties);
			ImGui::CheckboxVar(cfg::VoxEditShowSceneSettings);
			ImGui::CheckboxVar(cfg::VoxEditShowAnimationSettings);
			ImGui::CheckboxVar(cfg::VoxEditShowAnimationTimeline);
			ImGui::CheckboxVar(cfg::VoxEditShowMemento);
			ImGui::CheckboxVar(cfg::VoxEditShowCamera);
			ImGui::CheckboxVar(cfg::VoxEditShowSlices);
			ImGui::CheckboxVar(cfg::VoxEditShowNetwork);
			ImGui::CheckboxVar(cfg::VoxEditShowGameMode);
			ImGui::CheckboxVar(cfg::VoxEditShowAssets);
			ImGui::CheckboxVar(cfg::VoxEditShowParticleEditor);
			ImGui::CheckboxVar(cfg::VoxEditShowRender);
			ImGui::CheckboxVar(cfg::VoxEditShowBuild);
			ImGui::CheckboxVar(cfg::UIShowConsole);
			ImGui::CheckboxVar(cfg::VoxEditShowHelp);
			ImGui::CheckboxVar(cfg::VoxEditShowPixelArt);
			ImGui::Separator();
			if (ImGui::IconMenuItem(ICON_LC_LAYOUT_DASHBOARD, _("Reset layout"))) {
				resetDockLayout = true;
			}
			ImGui::EndMenu();
		}
		if (ImGui::BeginIconMenu(ICON_LC_WAND_SPARKLES, _("Generate"))) {
			scriptPanel.updateMenu();
			ImGui::CheckboxVar(cfg::VoxEditShowLSystem);
			ImGui::EndMenu();
		}
		if (ImGui::BeginIconMenu(ICON_LC_PUZZLE, _("Extensions"))) {
			if (ImGui::IconMenuItem(ICON_LC_DOWNLOAD, _("Download scripts..."))) {
				if (_scriptBrowserPanel) {
					_scriptBrowserPanel->open();
				}
			}
			ImGui::CommandIconMenuItem(ICON_LC_FILE_PLUS, _("Install script..."), "script_install", true, &listener);
			ImGui::Separator();
			if (ImGui::IconMenuItem(ICON_LC_CLOUD_DOWNLOAD, _("VoxBox Browser..."))) {
				if (_voxBoxBrowserPanel) {
					_voxBoxBrowserPanel->open();
				}
			}
			ImGui::EndMenu();
		}
		if (ImGui::BeginIconMenu(ICON_LC_CIRCLE_QUESTION_MARK, _("Help"))) {
#ifdef DEBUG
			if (ImGui::BeginIconMenu(ICON_LC_BUG, _("Debug"))) {
				if (ImGui::IconMenuItem(ICON_LC_BUG, _("Scene insights"))) {
					if (_sceneDebugPanel) {
						_sceneDebugPanel->setVisible(true);
					}
				}
				if (ImGui::IconMenuItem(ICON_LC_IMAGE, _("Textures"))) {
					app->showTexturesDialog();
				}
				if (ImGui::IconMenuItem(ICON_LC_APP_WINDOW, _("UI"))) {
					core::getVar(cfg::UIShowMetrics)->setVal(true);
				}
				ImGui::EndMenu();
			}
#endif
			ImGui::CommandIconMenuItem(ICON_LC_SEARCH, _("Command Palette"), "ui_commandpalette", true, &listener);
			if (ImGui::IconMenuItem(ICON_LC_TERMINAL, _("Show all commands"))) {
				app->showCommandDialog();
			}
			if (ImGui::IconMenuItem(ICON_LC_TIMER, _("Show FPS stats"))) {
				app->showFPSDialog();
			}
			if (ImGui::IconMenuItem(ICON_LC_LIGHTBULB, _("Tip of the day"))) {
				core::getVar(cfg::VoxEditPopupTipOfTheDay)->setVal(true);
			}
			if (ImGui::MenuItem(_("Welcome screen"))) {
				core::getVar(cfg::VoxEditPopupWelcome)->setVal(true);
			}
			ImGui::Separator();
			if (ImGui::MenuItem(_("Minecraft mapping"))) {
				core::getVar(cfg::VoxEditPopupMinecraftMapping)->setVal(true);
			}
			ImGui::Separator();
			if (ImGui::IconMenuItem(ICON_LC_INFO, _("About"))) {
				core::getVar(cfg::VoxEditPopupAbout)->setVal(true);
			}
			ImGui::EndMenu();
		}

		const char *playLabel = _("Play");
		const float playWidth = ImGui::CalcTextSize(ICON_LC_PLAY " ").x + ImGui::CalcTextSize(playLabel).x;
		const float playX = ImGui::GetWindowWidth() - playWidth - ImGui::GetStyle().ItemSpacing.x;
		if (playX > ImGui::GetCursorPosX()) {
			ImGui::SetCursorPosX(playX);
		}
		ImGui::CommandIconMenuItem(ICON_LC_PLAY, playLabel, "play_scene", true, &listener);
		ImGui::EndMenuBar();
	}
	if (_optionsPanel && _optionsPanel->shouldResetDockLayout()) {
		resetDockLayout = true;
	}
	return resetDockLayout;
}

} // namespace voxedit
