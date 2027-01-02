/**
 * @file
 */

#include "VoxEdit.h"
#include "voxedit-util/modifier/Modifier.h"
#include "app/App.h"
#include "app/I18N.h"
#include "command/Command.h"
#include "command/CommandCompleter.h"
#include "core/BindingContext.h"
#include "core/Log.h"
#include "core/StringUtil.h"
#include "core/TimeProvider.h"
#include "core/Var.h"
#include "core/concurrent/Concurrency.h"
#include "core/concurrent/ThreadPool.h"
#include "io/Filesystem.h"
#include "io/FormatDescription.h"
#include "palette/PaletteFormatDescription.h"
#include "video/KeyboardLayout.h"
#include "video/WindowedApp.h"
#include "voxedit-ui/QuitDisallowReason.h"
#include "voxedit-ui/Viewport.h"

#include "engine-git.h"
#include "voxedit-ui/MainWindow.h"
#include "voxedit-util/Config.h"
#include "voxedit-util/SceneManager.h"
#include "voxedit-util/modifier/ScriptManager.h"
#include "voxedit-util/modifier/ModifierType.h"
#include "voxedit-util/network/McpConfig.h"
#include "voxelformat/VolumeFormat.h"
#include "voxelformat/private/vengi/VENGIFormat.h"
#include "voxelui/FileDialogOptions.h"
#include "voxelui/ScriptApi.h"
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_mouse.h>

bool VoxEdit::onMouseWheel(void *windowHandle, float x, float y, int32_t mouseId) {
	if (_mainWindow && _mainWindow->isSlicePanelHovered()) {
		// The slice canvas handles zoom itself, before the model viewport bindings consume it.
		ImGui::GetIO().AddMouseWheelEvent(x, y);
		return true;
	}
	return Super::onMouseWheel(windowHandle, x, y, mouseId);
}

VoxEdit::VoxEdit(const io::FilesystemPtr &filesystem, const core::TimeProviderPtr &timeProvider,
				 const voxedit::SceneManagerPtr &sceneMgr, const voxelcollection::CollectionManagerPtr &collectionMgr,
				 const video::TexturePoolPtr &texturePool, const voxedit::SceneRendererPtr &sceneRenderer)
	: Super(filesystem, timeProvider, core::mostcpus()), _sceneMgr(sceneMgr), _sceneRenderer(sceneRenderer),
	  _collectionMgr(collectionMgr), _texturePool(texturePool), _paletteCache(sceneMgr, filesystem),
	  _fileDialogPreview(timeProvider) {
	init(ORGANISATION, "voxedit");
	core::registerBindingContext("scene", core::BindingContext::Context1);
	core::registerBindingContext("model", core::BindingContext::Context2);
	core::registerBindingContext("game", core::BindingContext::Context3);
	core::registerBindingContext("editing", core::BindingContext::Context1 + core::BindingContext::Context2 + core::BindingContext::Context3);
	// gizmo-hovered contexts (Context4 = gizmo); exclusive match via !scenegizmo / !editgizmo in bindings
	core::registerBindingContext("scenegizmo", core::BindingContext::Context1 | core::BindingContext::Context4);
	core::registerBindingContext("editgizmo", core::BindingContext::Context2 | core::BindingContext::Context4);
	core::registerBindingContext("particle", core::BindingContext::Context5);
	_allowRelativeMouseMode = true;
	_iniVersion = 13;
	_keybindingsVersion = 7;
	_wantCrashLogs = true;

	// see KeyBindings enum
	_uiKeyMaps.push_back("Magicavoxel");
	_uiKeyMaps.push_back("Blender");
	_uiKeyMaps.push_back("Vengi");
	_uiKeyMaps.push_back("Qubicle");
	_uiKeyMaps.push_back("Goxel");
	_uiKeyMaps.push_back("3dsMax");
	core_assert(KeyBindings::Max == (int)_uiKeyMaps.size());
}

void VoxEdit::printUsageHeader() const {
	Super::printUsageHeader();
	Log::info("Git commit " GIT_COMMIT " - " GIT_COMMIT_DATE);
}

static void initEditorState() {
	video::clearColor(::color::Black());
	video::enable(video::State::DepthTest);
	video::depthFunc(video::CompareFunc::LessEqual);
	video::enable(video::State::CullFace);
	video::enable(video::State::DepthMask);
	video::enable(video::State::Blend);
}

bool VoxEdit::recoverDevice() {
	const voxel::Region slice = _sceneRenderer->sliceRegion();
	_mainWindow->shutdownGraphics();
	_fileDialogPreview.shutdown();
	_texturePool->shutdown();
	_sceneMgr->modifier().shutdownRenderer();
	_sceneRenderer->clear();
	_sceneRenderer->update();
	_sceneRenderer->shutdown();
	if (!recreateUIContext() || !_sceneRenderer->init() || !_sceneMgr->modifier().initRenderer() ||
		!_texturePool->init() || !_mainWindow->restoreGraphics()) {
		return false;
	}
	_sceneRenderer->setSliceRegion(slice);
	_sceneRenderer->markDirty();
	initEditorState();
	return true;
}

app::AppState VoxEdit::onCleanup() {
	if (_mainWindow) {
		_mainWindow->stopViewportRecordings();
	}
	// shut down the thread pool first to ensure no background tasks reference
	// objects that are about to be destroyed (e.g. AssetPanel::_images)
	_threadPool->shutdown();
	_sceneMgr->shutdown();
	if (_mainWindow) {
		_mainWindow->shutdown();
		delete _mainWindow;
	}
	_collectionMgr->shutdown();
	_texturePool->shutdown();
	_fileDialogPreview.shutdown();
	return Super::onCleanup();
}

void VoxEdit::onDropFile(void *, const core::String &file) {
	if (_mainWindow == nullptr) {
		return;
	}
	if (_mainWindow->isPaletteWidgetDropTarget()) {
		if (_sceneMgr->importPalette(file, true, true)) {
			core::String paletteName(core::string::extractFilename(file));
			_mainWindow->onNewPaletteImport(paletteName, true, true);
			return;
		}
	}
	if (_sceneMgr->import(file)) {
		return;
	}
	Log::warn("Failed to handle %s as drop file event", file.c_str());
}

void VoxEdit::onDropText(void *, const core::String& text) {
	onDropFile(nullptr, text);
}

void VoxEdit::toggleScene() {
	if (_mainWindow == nullptr) {
		return;
	}
	_mainWindow->toggleScene();
}

void VoxEdit::saveProjectAs() {
	static const io::FormatDescription formats[] = {voxelformat::VENGIFormat::format(), io::FormatDescription::END};
	saveDialog([this](const core::String &file, const io::FormatDescription *desc) {
		_mainWindow->save(file, desc, voxedit::SceneSaveMode::Project);
	}, voxelui::FileDialogOptions::build(_paletteCache, false, &_fileDialogPreview), formats,
		_sceneMgr->getSuggestedFilename());
}

app::AppState VoxEdit::onConstruct() {
	const app::AppState state = Super::onConstruct();
	registerArg("--play").setDescription(
		"Open the given VENGI scene directly in Game View and run its embedded script");
	command::Command::registerCommand("play_scene")
		.setHandler([this](const command::CommandArgs &) { _playRequested = true; })
		.setHelp(_("Start the current scene in Game View"));
	registerArg("--mcpjson")
		.setDescription(_("Print mcp.json for MCP clients using the current network settings and quit"))
		.addFlag(ARGUMENT_FLAG_BOOL);
	_framesPerSecondsCap->setVal(60.0f);
	_touchDraw = core::Var::registerVar(core::VarDef(cfg::VoxEditTouchDraw, false, N_("Draw with one finger"),
		N_("In Edit Mode, drag one finger to use the brush and two fingers to move or zoom the camera")));
	_penPressureAffectsRadius = core::Var::registerVar(
		core::VarDef(cfg::VoxEditPenPressureAffectsRadius, true, N_("Pen pressure controls radius"),
					 N_("Map pen pressure to brush radius for radius-based brushes")));
	_penRadiusMin = core::Var::registerVar(
		core::VarDef(cfg::VoxEditPenRadiusMin, 1, 1, 64, N_("Pen minimum radius"),
					 N_("Minimum brush radius when pressure mapping is active")));
	_penRadiusMax = core::Var::registerVar(
		core::VarDef(cfg::VoxEditPenRadiusMax, 12, 1, 64, N_("Pen maximum radius"),
					 N_("Maximum brush radius when pressure mapping is active")));
	_penEraserSwitchesMode = core::Var::registerVar(
		core::VarDef(cfg::VoxEditPenEraserSwitchesMode, true, N_("Pen eraser switches mode"),
					 N_("Temporarily switch to erase mode while pen eraser is active")));
	_emulatePen = core::Var::registerVar(
		core::VarDef(cfg::VoxEditEmulatePen, false, N_("Emulate pen"),
					 N_("Map mouse movement speed to pressure in Edit Mode")));

	for (const io::FormatDescription *desc = palette::palettes(); desc->valid(); ++desc) {
		_paletteFormats.push_back(*desc);
	}
	for (const io::FormatDescription *desc = voxelformat::voxelLoad(); desc->valid(); ++desc) {
		if (desc->flags & VOX_FORMAT_FLAG_PALETTE_EMBEDDED) {
			_paletteFormats.push_back(*desc);
		}
	}
	_paletteFormats.push_back(io::FormatDescription::END);

	_sceneMgr->construct();
	_collectionMgr->construct();
	_texturePool->construct();

	if (hasArg("--mcpjson")) {
		const int port = core::getVar(cfg::VoxEditNetPort)->intVal();
		const core::String iface = core::getVar(cfg::VoxEditNetServerInterface)->strVal();
		voxedit::printMcpConfig(port, iface);
		return app::AppState::Destroy;
	}

	command::Command::registerCommand("screenshot")
		.addArg({"viewport", command::ArgType::String, true, "", "Viewport ID"})
		.addArg({"file", command::ArgType::String, true, "", "Output file path"})
		.setHandler([this](const command::CommandArgs &args) {
			if (_mainWindow == nullptr) {
				return;
			}
			const core::String &viewportId = args.str("viewport");
			const core::String &file = args.str("file");
			if (file.empty()) {
				const core::String filename = _sceneMgr->getSuggestedFilename(io::format::png().mainExtension(false));
				saveDialog([this, viewportId] (const core::String &f, const io::FormatDescription *desc) {_mainWindow->saveScreenshot(f, viewportId); }, voxelui::FileDialogOptions::build(_paletteCache, false), io::format::images(), filename);
				return;
			}
			_mainWindow->saveScreenshot(file, viewportId);
		}).setArgumentCompleter(command::fileCompleter(io::filesystem(), _lastDirectory)).setHelp(_("Save the current viewport as screenshot"));

	command::Command::registerCommand("togglescene")
		.setHandler([this](const command::CommandArgs &args) {
			toggleScene();
		}).setHelp(_("Toggle scene mode on/off"));

	command::Command::registerCommand("camera_mouselook")
		.setHandler([this](const command::CommandArgs &args) {
			const bool active = !isRelativeMouseMode();
			setRelativeMouseMode(active);
			_sceneMgr->setMouseLook(active);
		}).setHelp(_("Toggle locked mouse look (FPS-style camera rotation)"));

	command::Command::registerCommand("save")
		.addArg({"file", command::ArgType::String, true, "", "Output file path"})
		.setHandler([this](const command::CommandArgs &args) {
			if (_mainWindow == nullptr) {
				return;
			}
			const core::String &file = args.str("file");
			if (file.empty()) {
				const core::String filename = _sceneMgr->projectFilename();
				if (filename.empty()) {
					saveProjectAs();
				} else {
					_mainWindow->save(filename, nullptr, voxedit::SceneSaveMode::Project);
				}
				return;
			}
			_mainWindow->save(file, nullptr);
		}).setArgumentCompleter(command::fileCompleter(io::filesystem(), _lastDirectory)).setHelp(_("Save the current scene to the given file"));

	command::Command::registerCommand("saveas")
		.setHandler([this](const command::CommandArgs &args) {
			if (_mainWindow != nullptr) {
				saveProjectAs();
			}
		}).setHelp(_("Save the scene as a Vengi project"));

	command::Command::registerCommand("export")
		.setHandler([this](const command::CommandArgs &args) {
			if (_mainWindow == nullptr) {
				return;
			}
			const core::String filename = core::string::stripExtension(_sceneMgr->getSuggestedFilename("vox")) + "-export.vox";
			saveDialog([this](const core::String &file, const io::FormatDescription *desc) {
				_mainWindow->save(file, desc, voxedit::SceneSaveMode::Export);
			}, voxelui::FileDialogOptions::build(_paletteCache, false, &_fileDialogPreview), voxelformat::voxelSave(), filename);
		}).setHelp(_("Export a copy of the current scene"));

	command::Command::registerCommand("exportselection")
		.setHandler([&] (const command::CommandArgs& args) {
			static auto func = [this] (const core::String &file, const io::FormatDescription *desc) {
				io::FileDescription fd;
				fd.set(file, desc);
				_sceneMgr->saveSelection(fd);
			};
			saveDialog(func, voxelui::FileDialogOptions::build(_paletteCache, false, &_fileDialogPreview), voxelformat::voxelSave());
		}).setHelp(_("Save the selection from the current active model node"));

	command::Command::registerCommand("load")
		.addArg({"file", command::ArgType::String, true, "", "File to load"})
		.setHandler([this](const command::CommandArgs &args) {
			if (_mainWindow == nullptr) {
				return;
			}
			const core::String &file = args.str("file");
			if (file.empty()) {
				openDialog([this] (const core::String &f, const io::FormatDescription *desc) {_mainWindow->load(f, desc); }, voxelui::FileDialogOptions::build(_paletteCache, false, &_fileDialogPreview), voxelformat::voxelLoad());
				return;
			}
			_mainWindow->load(file, nullptr);
		}).setArgumentCompleter(command::fileCompleter(io::filesystem(), _lastDirectory)).setHelp(_("Load a scene from the given volume file"));

	command::Command::registerCommand("import")
		.addArg({"file", command::ArgType::String, true, "", "File to import"})
		.setHandler([this](const command::CommandArgs &args) {
			const core::String &file = args.str("file");
			if (file.empty()) {
				openDialog([this](const core::String &f, const io::FormatDescription *desc) { _sceneMgr->import(f); }, voxelui::FileDialogOptions::build(_paletteCache, false, &_fileDialogPreview), voxelformat::voxelLoad());
				return;
			}
			_sceneMgr->import(file);
		}).setArgumentCompleter(command::fileCompleter(io::filesystem(), _lastDirectory)).setHelp(_("Add a volume to the existing scene from the given file"));

	command::Command::registerCommand("importdirectory")
		.addArg({"directory", command::ArgType::String, true, "", "Directory to import from"})
		.addArg({"extension", command::ArgType::String, true, "", "File extension filter"})
		.setHandler([this](const command::CommandArgs &args) {
			const core::String &directory = args.str("directory");
			const core::String &extension = args.str("extension");
			if (directory.empty()) {
				directoryDialog([this](const core::String &file, const io::FormatDescription *desc) { _sceneMgr->importDirectory(file); }, voxelui::FileDialogOptions::build(_paletteCache, false));
				return;
			}
			const io::FormatDescription* format = nullptr;
			if (!extension.empty()) {
				for (const io::FormatDescription *desc = voxelformat::voxelLoad(); desc->valid(); ++desc) {
					if (desc->matchesExtension(extension)) {
						format = desc;
						break;
					}
				}
				if (format == nullptr) {
					Log::error("Could not find a supported format for %s", extension.c_str());
					return;
				}
			}
			_sceneMgr->importDirectory(directory, format);
		}).setHelp(_("Import all files from a given directory")).setArgumentCompleter(command::dirCompleter(_filesystem, _lastDirectory));

	command::Command::registerCommand("importpalette")
		.addArg({"file", command::ArgType::String, true, "", "Palette file to import"})
		.setHandler([this](const command::CommandArgs &args) {
			const core::String &file = args.str("file");
			if (file.empty()) {
				openDialog([this] (const core::String &f, const io::FormatDescription *desc) { importPalette(f); }, voxelui::FileDialogOptions::build(_paletteCache, true), &_paletteFormats[0]);
				return;
			}
			importPalette(file);
		}).setArgumentCompleter(command::fileCompleter(io::filesystem(), _lastDirectory, &_paletteFormats[0])).setHelp(_("Import an image as a palette"));

	static const io::FormatDescription vrecFormats[] = {{"VoxEdit Recording", "", {"vrec"}, {}}, io::FormatDescription::END};

	command::Command::registerCommand("record_start")
		.addArg({"file", command::ArgType::String, true, "", "Recording output file"})
		.setHandler([this](const command::CommandArgs &args) {
			const core::String &file = args.str("file");
			if (file.empty()) {
				saveDialog([this](const core::String &f, const io::FormatDescription *desc) {
					_sceneMgr->startRecording(f);
				}, {}, vrecFormats, "session.vrec");
				return;
			}
			_sceneMgr->startRecording(file);
		}).setHelp(_("Start recording the editing session"));

	command::Command::registerCommand("record_stop")
		.setHandler([this](const command::CommandArgs &args) {
			_sceneMgr->stopRecording();
		}).setHelp(_("Stop recording the editing session"));

	command::Command::registerCommand("record_playback")
		.addArg({"file", command::ArgType::String, true, "", "Recording file to play back"})
		.setHandler([this](const command::CommandArgs &args) {
			const core::String &file = args.str("file");
			if (file.empty()) {
				openDialog([this](const core::String &f, const io::FormatDescription *desc) {
					_sceneMgr->startPlayback(f);
				}, {}, vrecFormats);
				return;
			}
			_sceneMgr->startPlayback(file);
		}).setHelp(_("Play back a recorded editing session"));

	command::Command::registerCommand("record_playback_stop")
		.setHandler([this](const command::CommandArgs &args) {
			_sceneMgr->stopPlayback();
		}).setHelp(_("Stop playback of a recorded editing session"));

	command::Command::registerCommand("record_playback_pause")
		.setHandler([this](const command::CommandArgs &args) {
			_sceneMgr->setPlaybackPaused(true);
		}).setHelp(_("Pause playback of a recorded editing session"));

	command::Command::registerCommand("record_playback_resume")
		.setHandler([this](const command::CommandArgs &args) {
			_sceneMgr->setPlaybackPaused(false);
		}).setHelp(_("Resume playback of a recorded editing session"));

	command::Command::registerCommand("new")
		.setHandler([this] (const command::CommandArgs& args) {
			if (_mainWindow == nullptr) {
				return;
			}
			_mainWindow->createNew(false);
		}).setHelp(_("Create a new scene with ui interaction"));

	command::Command::registerCommand("camera_zoom")
		.addArg({"value", command::ArgType::Float, false, "", "Absolute orthographic zoom or perspective target distance"})
		.setHandler([this](const command::CommandArgs &args) {
			video::Camera *camera = _sceneMgr->activeCamera();
			const float value = args.floatVal("value");
			const float speed = core::getVar(cfg::ClientCameraZoomSpeed)->floatVal();
			if (camera == nullptr || !math::isfinite(value) || value <= 0.0f || speed <= 0.0f) {
				Log::error("camera_zoom needs an active camera and a positive finite value");
				return;
			}
			const float current = camera->isOrthographic() ? camera->orthoZoom() : camera->targetDistance();
			if (current > 0.0f) {
				camera->zoom(math::log(value / current) / speed);
				camera->update(0.0);
			}
		}).setHelp(_("Set camera zoom for repeatable framing, respecting configured zoom limits"));

	command::Command::registerCommand("camera_reset")
		.setHandler([this] (const command::CommandArgs& args) {
			if (_mainWindow == nullptr) {
				return;
			}
			if (core::bindingContext() == core::BindingContext::Context5) {
				_mainWindow->resetParticleCamera();
			} else {
				_mainWindow->resetCamera();
			}
		}).setHelp(_("Reset the camera in the viewport or Particle Editor"));

	command::Command::registerCommand("camera_mode")
		.addArg({"mode", command::ArgType::String, false, "", "Scene camera mode: free|top|bottom|left|right|front|back"})
		.setHandler([this] (const command::CommandArgs& args) {
			if (_mainWindow == nullptr) {
				return;
			}
			const core::String &modeStr = args.str("mode");
			for (int i = 0; i < (int)voxelrender::SceneCameraMode::Max; ++i) {
				if (core::string::iequals(modeStr, voxelrender::SceneCameraModeArgs[i])) {
					_mainWindow->setCameraMode((voxelrender::SceneCameraMode)i);
					return;
				}
			}
			Log::error("Unknown camera mode: %s", modeStr.c_str());
		}).setHelp(_("Set the scene camera mode")).setArgumentCompleter(command::valueCompleter({"free", "top", "bottom", "left", "right", "front", "back"}));

	command::Command::registerCommand("script_install")
		.addArg({"source", command::ArgType::String, true, "", "Local file path, file:// URI, or http(s):// URL of a .lua script"})
		.setHandler([this](const command::CommandArgs &args) {
			const core::String &source = args.str("source");
			if (source.empty()) {
				openDialog(
					[this](const core::String &file, const io::FormatDescription *desc) {
						_scriptApi.install(filesystem(), file, [this](bool installed) {
							if (installed) {
								voxedit::ScriptManager &scriptMgr = _sceneMgr->modifier().scriptManager();
								scriptMgr.reloadBrushScripts();
								scriptMgr.reloadSelectionModeScripts();
							}
						});
					},
					{}, io::format::lua());
				return;
			}
			_scriptApi.install(filesystem(), source, [this](bool installed) {
				if (installed) {
					voxedit::ScriptManager &scriptMgr = _sceneMgr->modifier().scriptManager();
					scriptMgr.reloadBrushScripts();
					scriptMgr.reloadSelectionModeScripts();
				}
			});
		}).setArgumentCompleter(command::fileCompleter(io::filesystem(), _lastDirectory)).setHelp(_("Install a lua script from a file path, file:// URI or http(s):// URL"));

	command::Command::registerCommand("script_uninstall")
		.addArg({"filename", command::ArgType::String, false, "", "Filename of the script to uninstall (e.g. myscript.lua)"})
		.setHandler([this](const command::CommandArgs &args) {
			const core::String &filename = args.str("filename");
			voxelui::ScriptApi api;
			if (api.uninstallByFilename(filesystem(), filename)) {
				voxedit::ScriptManager &scriptMgr = _sceneMgr->modifier().scriptManager();
				scriptMgr.reloadBrushScripts();
				scriptMgr.reloadSelectionModeScripts();
			}
		}).setHelp(_("Uninstall a previously installed lua script by filename"));

	return state;
}

void VoxEdit::importPalette(const core::String &file) {
	if (_sceneMgr->importPalette(file, false, false)) {
		core::String paletteName(core::string::extractFilename(file));
		_mainWindow->onNewPaletteImport(paletteName, false, false);
	} else {
		Log::error("Failed to execute 'importpalette' for file '%s'", file.c_str());
	}
}

void VoxEdit::loadKeymap(int keymap) {
	Super::loadKeymap(keymap);
	_keybindingHandler.registerBinding("ctrl+z",               "undo",                         "all");
	_keybindingHandler.registerBinding("shift+ctrl+z",         "redo",                         "all");
	_keybindingHandler.registerBinding("ctrl+y",               "redo",                         "all");
	_keybindingHandler.registerBinding("ctrl+o",               "load",                         "all");
	_keybindingHandler.registerBinding("ctrl+s",               "save",                         "all");
	_keybindingHandler.registerBinding("ctrl+shift+s",         "saveas",                       "all");
	_keybindingHandler.registerBinding("ctrl+n",               "new",                          "all");
	_keybindingHandler.registerBinding("tab",                  "togglescene",                  "editing");
	_keybindingHandler.registerBinding("delete",               "nodedelete",                   "scene");
	_keybindingHandler.registerBinding("shift+h",              "nodetogglevisible",            "editing");
	_keybindingHandler.registerBinding("shift+l",              "nodetogglelock",               "editing");
	_keybindingHandler.registerBinding("ctrl+c",               "copy",                         "editing");
	_keybindingHandler.registerBinding("h",                    "toggle ve_hideinactive",       "editing");
	_keybindingHandler.registerBinding("ctrl+v",               "paste",                        "editing");
	_keybindingHandler.registerBinding("ctrl+x",               "cut",                          "editing");
	_keybindingHandler.registerBinding("ctrl+shift+v",         "pastecursor",                  "editing");
	_keybindingHandler.registerBinding("left_mouse",           "mouse_scene",                  "scene");
	_keybindingHandler.registerBinding("escape",               "abortaction",                  "scene");
	_keybindingHandler.registerBinding("shift+double_left_mouse", "mouse_node_lock",           "scene");
	_keybindingHandler.registerBinding("ctrl+a",               "select all",                   "model");
	_keybindingHandler.registerBinding("ctrl+d",               "select none",                  "model");
	_keybindingHandler.registerBinding("ctrl+i",               "select invert",                "model");
	_keybindingHandler.registerBinding("ctrl+shift+n",         "selectiontonewnode",           "model");
	_keybindingHandler.registerBinding("+",                    "modelsize 1",                  "model");
	_keybindingHandler.registerBinding("-",                    "modelsize -1",                 "model");
	_keybindingHandler.registerBinding("left",                 "+movecursorleft",              "model");
	_keybindingHandler.registerBinding("right",                "+movecursorright",             "model");
	_keybindingHandler.registerBinding("up",                   "+movecursorforward",           "model");
	_keybindingHandler.registerBinding("down",                 "+movecursorbackward",          "model");
	_keybindingHandler.registerBinding("ctrl+up",              "+movecursorup",                "model");
	_keybindingHandler.registerBinding("ctrl+down",            "+movecursordown",              "model");
	_keybindingHandler.registerBinding("left_mouse",           "+actionexecute",               "model");
	_keybindingHandler.registerBinding("escape",               "abortaction",                  "model");
	_keybindingHandler.registerBinding("c",                    "pickcolor",                    "model");
	_keybindingHandler.registerBinding("ctrl+r",               "camera_rotation",              "editing");
	_keybindingHandler.registerBinding("return",               "setreferencepositiontocursor", "model");
	_keybindingHandler.registerBinding("keypad_enter",         "setreferencepositiontocursor", "model");
	_keybindingHandler.registerBinding("shift+r",              "setreferenceposition 0 0 0",   "model");
	_keybindingHandler.registerBinding("shift+d",              "actionerase",                  "model");
	_keybindingHandler.registerBinding("shift+p",              "actionplace",                  "model");
	_keybindingHandler.registerBinding("shift+o",              "actionoverride",               "model");
	_keybindingHandler.registerBinding("shift+x",              "lockx",                        "model");
	_keybindingHandler.registerBinding("shift+y",              "locky",                        "model");
	_keybindingHandler.registerBinding("shift+z",              "lockz",                        "model");
	_keybindingHandler.registerBinding("shift+1",              "lockx",                        "model");
	_keybindingHandler.registerBinding("shift+2",              "locky",                        "model");
	_keybindingHandler.registerBinding("shift+3",              "lockz",                        "model");
	_keybindingHandler.registerBinding("ctrl+1",               "mirroraxisshapebrushx",        "model");
	_keybindingHandler.registerBinding("ctrl+2",               "mirroraxisshapebrushy",        "model");
	_keybindingHandler.registerBinding("ctrl+3",               "mirroraxisshapebrushz",        "model");
	_keybindingHandler.registerBinding("ctrl+4",               "mirroraxisshapebrushnone",     "model");
	_keybindingHandler.registerBinding("wheelup",              "+zoom_in",                     "editing");
	_keybindingHandler.registerBinding("wheeldown",            "+zoom_out",                    "editing");
	_keybindingHandler.registerBinding("wheelleft",            "+zoom_in",                     "editing");
	_keybindingHandler.registerBinding("wheelright",           "+zoom_out",                    "editing");
	_keybindingHandler.registerBinding("one_finger_drag",      "+camera_rotate",               "editing");
	_keybindingHandler.registerBinding("two_finger_drag",      "+camera_pan",                  "editing");
	_keybindingHandler.registerBinding("ctrl+e",               "toggle r_renderoutline",       "all");
	_keybindingHandler.registerBinding("ctrl+g",               "toggle ve_showgrid",           "all");
	_keybindingHandler.registerBinding("ctrl+f",               "toggle ve_showaabb",           "all");
	_keybindingHandler.registerBinding("ctrl+w",               "toggle ve_rendershadow",       "all");
	_keybindingHandler.registerBinding("shift+c",              "brushpaint",                   "model");
	_keybindingHandler.registerBinding("l",                    "brushline",                    "model");
	_keybindingHandler.registerBinding("v",                    "brushshape",                   "model");
	_keybindingHandler.registerBinding("p",                    "brushstamp",                   "model");
	_keybindingHandler.registerBinding("f2",                   "toggle ve_popuprenamenode",    "all");
	_keybindingHandler.registerBinding("space",                "nodeduplicate",                "!scene");
	_keybindingHandler.registerBinding("shift",                "+addnode_mode",                "!scene");
	_keybindingHandler.registerBinding("shift+left_mouse",     "+createreference",             "!scenegizmo");

	if (keymap != KeyBindings::Qubicle) {
		if (keymap != KeyBindings::_3dsMax) {
			_keybindingHandler.registerBinding("left_alt",           "+camera_pan",                "editing");
		}
		if (_keyboardLayout == video::KeyboardLayout::AZERTY) {
			_keybindingHandler.registerBinding("z",                  "+move_forward",              "editing");
			_keybindingHandler.registerBinding("q",                  "+move_left",                 "editing");
			_keybindingHandler.registerBinding("a",                  "+move_up",                   "editing");
		} else {
			_keybindingHandler.registerBinding("w",                  "+move_forward",              "editing");
			_keybindingHandler.registerBinding("a",                  "+move_left",                 "editing");
			_keybindingHandler.registerBinding("q",                  "+move_up",                   "editing");
		}
		_keybindingHandler.registerBinding("s",                      "+move_backward",             "editing");
		_keybindingHandler.registerBinding("d",                      "+move_right",                "editing");
		// Vengi binds e to +actionexecute; use r for move_down there instead
		if (keymap == KeyBindings::Vengi) {
			_keybindingHandler.registerBinding("r",                  "+move_down",                 "editing");
		} else {
			_keybindingHandler.registerBinding("e",                  "+move_down",                 "editing");
		}
		_keybindingHandler.registerBinding("space",                  "+jump",                      "game");
		_keybindingHandler.registerBinding("left_shift",             "+sprint",                    "game");
	}

	if (keymap == KeyBindings::_3dsMax) {
		_keybindingHandler.registerBinding("ctrl+left_mouse",        "+actionexecutedelete",       "model");
		_keybindingHandler.registerBinding("1",                      "toggle ve_hideinactive",     "editing");
		_keybindingHandler.registerBinding("f5",                     "screenshot",                 "all");
		_keybindingHandler.registerBinding(",",                      "camera_reset",               "editing");
		_keybindingHandler.registerBinding("alt+middle_mouse",       "+camera_rotate",             "editing");
		_keybindingHandler.registerBinding("middle_mouse",           "+camera_pan",                "editing");
	} else if (keymap == KeyBindings::Blender) {
		_keybindingHandler.registerBinding("ctrl+left_mouse",        "+actionexecutedelete",       "model");
		_keybindingHandler.registerBinding("1",                      "toggle ve_hideinactive",     "editing");
		_keybindingHandler.registerBinding("f5",                     "screenshot",                 "all");
		_keybindingHandler.registerBinding(",",                      "camera_reset",               "editing");
		_keybindingHandler.registerBinding("middle_mouse",           "+camera_rotate",             "editing");
		_keybindingHandler.registerBinding("alt+left_mouse",         "+camera_rotate",             "editing");
		_keybindingHandler.registerBinding("shift+middle_mouse",     "+camera_pan",                "editing");
	} else if (keymap == KeyBindings::Goxel) {
		_keybindingHandler.registerBinding("ctrl+left_mouse",        "+actionexecutedelete",       "model");
		_keybindingHandler.registerBinding("1",                      "toggle ve_hideinactive",     "editing");
		_keybindingHandler.registerBinding("f5",                     "screenshot",                 "all");
		_keybindingHandler.registerBinding(",",                      "camera_reset",               "editing");
		_keybindingHandler.registerBinding("right_mouse",            "+camera_pan",                "editing");
		_keybindingHandler.registerBinding("middle_mouse",           "+camera_rotate",             "editing");
		_keybindingHandler.registerBinding("alt+right_mouse",        "+camera_rotate",             "editing");
	} else if (keymap == KeyBindings::Magicavoxel) {
		_keybindingHandler.registerBinding("shift+left_mouse",       "+actionexecutedelete",       "model");
		_keybindingHandler.registerBinding("ctrl+shift+p",           "nodeduplicate",              "editing");
		_keybindingHandler.registerBinding("1",                      "mirroraxisshapebrushx",      "model");
		_keybindingHandler.registerBinding("2",                      "mirroraxisshapebrushz",      "model");
		_keybindingHandler.registerBinding("3",                      "mirroraxisshapebrushy",      "model");
		_keybindingHandler.registerBinding("4",                      "camera_reset",               "editing");
		_keybindingHandler.registerBinding("6",                      "screenshot",                 "editing");
		_keybindingHandler.registerBinding("f6",                     "screenshot",                 "all");
		_keybindingHandler.registerBinding("right_mouse",            "+camera_rotate",             "editing");
		_keybindingHandler.registerBinding("middle_mouse",           "+camera_pan",                "editing");
		_keybindingHandler.registerBinding("alt+left_mouse",         "pickcolor",                  "model");
		_keybindingHandler.registerBinding("r",                      "actionerase",                "model");
		_keybindingHandler.registerBinding("g",                      "brushpaint",                 "model");
		_keybindingHandler.registerBinding("t",                      "actionplace",                "model");
		_keybindingHandler.registerBinding("n",                      "brushselect",                "model");
		_keybindingHandler.registerBinding("ctrl+h",                 "nodetogglevisible",          "editing");
	} else if (keymap == KeyBindings::Qubicle) {
		_keybindingHandler.registerBinding("ctrl+left_mouse",        "+actionexecutedelete",       "model");
		_keybindingHandler.registerBinding("1",                      "toggle ve_hideinactive",     "editing");
		_keybindingHandler.registerBinding("f5",                     "screenshot",                 "all");
		_keybindingHandler.registerBinding(",",                      "camera_reset",               "editing");
		_keybindingHandler.registerBinding("left_alt+left_mouse",    "+camera_rotate",             "editing");
		_keybindingHandler.registerBinding("right_alt+left_mouse",   "+camera_rotate",             "editing");
		_keybindingHandler.registerBinding("right_mouse",            "+camera_rotate",             "editing");
		_keybindingHandler.registerBinding("left_alt+middle_mouse",  "+camera_pan",                "editing");
		_keybindingHandler.registerBinding("right_alt+middle_mouse", "+camera_pan",                "editing");
		_keybindingHandler.registerBinding("middle_mouse",           "+camera_pan",                "editing");
		_keybindingHandler.registerBinding("i",                      "pickcolor",                  "model");
		_keybindingHandler.registerBinding("e",                      "actionerase",                "model");
		_keybindingHandler.registerBinding("a",                      "actionplace",                "model");
		_keybindingHandler.registerBinding("b",                      "brushpaint",                 "model");
		_keybindingHandler.registerBinding("m",                      "brushselect",                "model");
		// TODO: move bindings
	} else /*if (keymap == KeyBindings::Vengi) */ {
		_keybindingHandler.registerBinding("ctrl+left_mouse",        "+actionexecutedelete",       "model");
		_keybindingHandler.registerBinding("1",                      "toggle ve_hideinactive",     "editing");
		_keybindingHandler.registerBinding("f5",                     "screenshot",                 "all");
		_keybindingHandler.registerBinding("e",                      "+actionexecute",             "model");
		_keybindingHandler.registerBinding(",",                      "camera_reset",               "editing");
		_keybindingHandler.registerBinding("right_mouse",            "+camera_pan",                "editing");
		_keybindingHandler.registerBinding("middle_mouse",           "+camera_rotate",             "editing");
		_keybindingHandler.registerBinding("right_alt",              "+camera_pan",                "editing");
	}

	_keybindingHandler.registerBinding(keymap == KeyBindings::Magicavoxel ? "4" : ",", "camera_reset", "particle");
	validateKeyBindings();
}

void VoxEdit::validateKeyBindings() {
	Super::validateKeyBindings();

	// Context meanings are app-specific:
	// Context1 = scene, Context2 = model, Context3 = game, Context4 = gizmo hovered, Context5 = particle editor
	// editing = scene|model|game; scenegizmo = scene|gizmo; editgizmo = model|gizmo
	// runtime may also be game|scene or game|model (with optional gizmo bit)
	auto isSuitableForRuntime = [](core::BindingContext bindingCtx, core::BindingContext runtimeCtx) {
		if (bindingCtx == core::BindingContext::All) {
			return true;
		}
		if ((bindingCtx & core::BindingContext::ContextExclusive) != 0) {
			return runtimeCtx == (core::BindingContext)(bindingCtx & ~core::BindingContext::ContextExclusive);
		}
		return (runtimeCtx & bindingCtx) != 0;
	};
	auto contextsOverlap = [&](core::BindingContext contextA, core::BindingContext contextB) {
		if (contextA == contextB) {
			return false; // same-context duplicates are handled by the base validator
		}
		static const core::BindingContext runtimes[] = {
			core::BindingContext::UI,
			core::BindingContext::Context1,
			core::BindingContext::Context2,
			core::BindingContext::Context3,
			core::BindingContext::Context5,
			(core::BindingContext)(core::BindingContext::Context1 | core::BindingContext::Context3),
			(core::BindingContext)(core::BindingContext::Context2 | core::BindingContext::Context3),
			(core::BindingContext)(core::BindingContext::Context1 | core::BindingContext::Context4),
			(core::BindingContext)(core::BindingContext::Context2 | core::BindingContext::Context4),
			(core::BindingContext)(core::BindingContext::Context1 | core::BindingContext::Context3 |
								  core::BindingContext::Context4),
			(core::BindingContext)(core::BindingContext::Context2 | core::BindingContext::Context3 |
								  core::BindingContext::Context4)};
		for (const core::BindingContext runtime : runtimes) {
			if (isSuitableForRuntime(contextA, runtime) && isSuitableForRuntime(contextB, runtime)) {
				return true;
			}
		}
		return false;
	};

	struct BindingEntry {
		int32_t key;
		util::CommandModifierPair pair;
	};
	core::DynamicArray<BindingEntry> entries;
	const util::BindMap bindings = _keybindingHandler.bindings();
	entries.reserve(bindings.size());
	for (const auto &binding : bindings) {
		entries.push_back(BindingEntry{binding.first, binding.second});
	}

	int conflicts = 0;
	for (size_t i = 0; i < entries.size(); ++i) {
		for (size_t j = i + 1; j < entries.size(); ++j) {
			const BindingEntry &a = entries[i];
			const BindingEntry &b = entries[j];
			if (a.key != b.key || a.pair.count != b.pair.count) {
				continue;
			}
			if (!contextsOverlap(a.pair.context, b.pair.context)) {
				continue;
			}
			if (!util::modifiersConflict(a.pair.modifier, b.pair.modifier)) {
				continue;
			}
			const core::String &desc = util::KeyBindingHandler::toString(a.key, a.pair.modifier, a.pair.count);
			Log::error("Overlapping key bindings for %s: '%s' (%s) vs '%s' (%s)", desc.c_str(), a.pair.command.c_str(),
					   core::bindingContextString(a.pair.context).c_str(), b.pair.command.c_str(),
					   core::bindingContextString(b.pair.context).c_str());
			++conflicts;
		}
	}
	if (conflicts > 0) {
		Log::warn("Found %i overlapping key binding pair(s) across contexts", conflicts);
	}
}

app::AppState VoxEdit::onInit() {
	// Dispatch direct pointers once, through their native event streams.
	SDL_SetHintWithPriority(SDL_HINT_TOUCH_MOUSE_EVENTS, "0", SDL_HINT_OVERRIDE);
	SDL_SetHintWithPriority(SDL_HINT_PEN_MOUSE_EVENTS, "0", SDL_HINT_OVERRIDE);
	SDL_SetHintWithPriority(SDL_HINT_PEN_TOUCH_EVENTS, "0", SDL_HINT_OVERRIDE);
	const app::AppState state = Super::onInit();
	if (state != app::AppState::Running) {
		return state;
	}

	// needed for handling the module includes
	if (!filesystem()->registerPath("scripts/")) {
		Log::error("Failed to register lua generator script path");
		return app::AppState::InitFailure;
	}
	if (!filesystem()->registerPath("brushes/")) {
		Log::error("Failed to register brush script path");
		return app::AppState::InitFailure;
	}
	if (!filesystem()->registerPath("selectionmodes/")) {
		Log::error("Failed to register selection mode script path");
		return app::AppState::InitFailure;
	}

	if (_keybindingHandler.bindings().empty()) {
		loadKeymap(_uiKeyMap->intVal());
	} else {
		validateKeyBindings();
	}

	if (!_sceneMgr->init()) {
		Log::error("Failed to initialize the scene manager");
		return app::AppState::InitFailure;
	}

	if (!_texturePool->init()) {
		Log::error("Failed to initialize the texture pool");
		return app::AppState::InitFailure;
	}

	if (!_collectionMgr->init()) {
		Log::error("Failed to initialize the collection manager");
		return app::AppState::InitFailure;
	}

	_mainWindow = new voxedit::MainWindow(this, _sceneMgr, _texturePool, _collectionMgr, _filesystem, _paletteCache,
										  _sceneRenderer);
	if (!_mainWindow->init()) {
		Log::error("Failed to initialize the main window");
		return app::AppState::InitFailure;
	}

	initEditorState();

	setRelativeMouseMode(false);

	core::setBindingContext(core::BindingContext::UI);

	_launchGame = hasArg("--play");
	_launchPending = _launchGame;
	if (_launchGame) {
		_persistUISettings = false;
		_showConsole = false;
		_showTestEngine = false;
		const core::String path = getArgVal("--play");
		io::FileDescription file;
		file.set(path);
		if (!core::string::endsWith(path, ".vengi", true) || !_sceneMgr->load(file)) {
			Log::error("Expected a VENGI scene for --play");
			return app::AppState::InitFailure;
		}
	} else if (_argc >= 2) {
		const char *file = _argv[_argc - 1];
		const io::FilePtr &filePtr = filesystem()->open(file);
		if (filePtr->exists()) {
			const core::String &filePath = filesystem()->sysAbsolutePath(filePtr->name());
			_mainWindow->load(filePath, nullptr);
		}
	} else {
		const core::String &file = loadingDocument();
		if (!file.empty()) {
			const io::FilePtr &filePtr = filesystem()->open(file);
			if (filePtr->exists()) {
				const core::String &filePath = filesystem()->sysAbsolutePath(filePtr->name());
				_mainWindow->load(filePath, nullptr);
			}
		}
	}

#ifdef IMGUI_ENABLE_TEST_ENGINE
	// register the ui tests late - as we need the main window
	_mainWindow->registerUITests(_imguiTestEngine, "###app");
#endif

	if (!_launchGame) {
		_paletteCache.detectPalettes();
	}

	return state;
}

bool VoxEdit::allowedToQuit() {
	if (_launchGame) {
		return true;
	}
	voxedit::QuitDisallowReason reason = _mainWindow->allowToQuit();
	if (reason == voxedit::QuitDisallowReason::UnsavedChanges) {
		_showFileDialog = false;
		return false;
	}
	return true;
}

bool VoxEdit::startGameView(bool approveScript) {
	if (!_mainWindow->startPlay(approveScript)) {
		return false;
	}
	sceneScriptInput().clear();
	_stopPlayRequested = false;
	setRelativeMouseMode(false);
	closeTransientDialogs();
	_showConsoleBeforePlay = _showConsole;
	_showTestEngineBeforePlay = _showTestEngine;
	_showConsole = false;
	_showTestEngine = false;
	return true;
}

void VoxEdit::onRenderUI() {
	applyTouchGesture();
	bool startPlay = false;
	bool approveScript = false;
	const char *approval = _("Run scene script in Game View?");
	if (_playRequested) {
		_playRequested = false;
		if (_sceneMgr->sceneGraph().hasScript() && !_sceneMgr->sceneScriptEnabled()) {
			ImGui::OpenPopup(approval);
		} else {
			startPlay = true;
		}
	}
	if (ImGui::BeginPopupModal(approval, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
		ImGui::TextUnformatted(_("Play runs the embedded Lua script in a temporary scene."));
		if (ImGui::Button(_("Play"))) {
			startPlay = approveScript = true;
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if (ImGui::Button(_("Cancel"))) {
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
	if (startPlay) {
		if (!startGameView(approveScript)) {
			Log::warn("Could not start Game View. Finish any editing or network session first.");
		}
	}
	if (_sceneMgr->playScene()) {
		const voxedit::Viewport *viewport = sceneScriptViewport();
		if (viewport) {
			collectSceneScriptMouse(*viewport);
		} else {
			sceneScriptInput().clearControls();
		}
		if (_mainWindow->updateGameView(_nowSeconds, _stopPlayRequested)) {
			_stopPlayRequested = false;
			sceneScriptInput().clear();
			_sceneScriptViewportId = -1;
			_mainWindow->stopPlay();
			_showConsole = _showConsoleBeforePlay;
			_showTestEngine = _showTestEngineBeforePlay;
			if (_launchGame) {
				requestQuit();
			}
		}
		return;
	}
	if (_launchGame && !_launchPending) {
		return;
	}
	if (_mainWindow->willRebuildViewports()) {
		sceneScriptInput().clearMouse();
		cancelTouch();
		if (_penId != 0) {
			endPen({}, true);
		}
	}
	_mainWindow->syncActiveCamera();
	if (_touchKey != 0) {
		_sceneMgr->setMouseDelta(0, 0);
	}
	const voxedit::Viewport *sceneInputViewport = sceneScriptViewport();
	if (sceneInputViewport) {
		collectSceneScriptMouse(*sceneInputViewport);
	} else {
		sceneScriptInput().clear();
		_sceneScriptViewportId = -1;
	}
	const bool loaded = _sceneMgr->update(_nowSeconds);
	if (loaded) {
		sceneScriptInput().clear();
		_mainWindow->onNewScene();
	}
	if (_launchPending) {
		if (!_sceneMgr->isLoading()) {
			_launchPending = false;
			if (!loaded || !startGameView(true)) {
				Log::error("Failed to start the requested VENGI scene");
				_exitCode = 1;
				requestQuit();
			}
		}
		return;
	}
	_mainWindow->update(_nowSeconds);
	updateSlicePointer();
}

app::AppState VoxEdit::onRunning() {
	app::AppState state = Super::onRunning();
	if (state != app::AppState::Running) {
		return state;
	}
	if (_sceneMgr->playScene() || _launchGame) {
		clearWindowProgress();
		return state;
	}

	if (isRelativeMouseMode()) {
		_sceneMgr->setMouseDelta((int)_mouseRelativePos.x, (int)_mouseRelativePos.y);
	}

	_collectionMgr->update(_nowSeconds);

	if (_sceneMgr->isLoading()) {
		setWindowProgress(_sceneMgr->loadingProgress());
	} else if (_sceneMgr->isSceneJobRunning()) {
		setWindowProgress(_sceneMgr->sceneJobProgress());
	} else if (_mainWindow->isRenderPanelPreparing()) {
		setWindowProgress(_mainWindow->renderPanelPrepProgress());
	} else {
		clearWindowProgress();
	}

	const bool renderHovered = _mainWindow->isRenderPanelHovered();
	const voxedit::Viewport *viewport = renderHovered ? nullptr : _mainWindow->hoveredViewport();
	if (renderHovered) {
		core::setBindingContext(core::BindingContext::Context1);
	} else if (_mainWindow->isParticlePanelHovered() && !ImGui::GetIO().WantTextInput) {
		core::setBindingContext(core::BindingContext::Context5);
	} else if (_mainWindow->isSlicePanelHovered()) {
		core::setBindingContext(core::BindingContext::Context2);
	} else if (viewport) {
		core::setBindingContext(viewportBindingContext(*viewport));
	} else {
		core::setBindingContext(core::BindingContext::UI);
	}
	return state;
}
