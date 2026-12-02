/**
 * @file
 */

#include "ScriptPanel.h"
#include "core/TraceScoped.h"
#include "command/CommandHandler.h"
#include "core/Log.h"
#include "core/StringUtil.h"
#include "core/collection/DynamicArray.h"
#include "ui/IMGUIApp.h"
#include "ui/IMGUIEx.h"
#include "ui/IconsLucide.h"
#include "ui/ScopedPanel.h"
#include "voxedit-util/Config.h"
#include "voxedit-util/SceneManager.h"
#include "voxelgenerator/LUAApi.h"
#include "voxelui/LUAApiWidget.h"
#include "voxelui/ScriptBrowserPanel.h"
#include "WindowTitles.h"


namespace voxedit {

ScriptPanel::ScriptPanel(ui::IMGUIApp *app, const SceneManagerPtr &sceneMgr, voxelui::ScriptBrowserPanel *scriptBrowserPanel)
	: Super(app, "script"), _sceneMgr(sceneMgr), _scriptBrowserPanel(scriptBrowserPanel) {
}

namespace priv {
struct ScriptPanelExecutorContext : public voxelui::LUAApiExecutorContext {
	SceneManagerPtr _sceneMgr;

	ScriptPanelExecutorContext(const SceneManagerPtr &sceneMgr, command::CommandExecutionListener &listenerRef)
		: _sceneMgr(sceneMgr) {
		listener = &listenerRef;
		isRunning = _sceneMgr->isScriptRunning();
	}
	virtual void runScript(const core::String &script, const core::DynamicArray<core::String> &args) {
		_sceneMgr->runScript(script, args);
	}
};
} // namespace priv

void ScriptPanel::update(const char *id, command::CommandExecutionListener &listener) {
	core_trace_scoped(ScriptPanel);
	static ui::ScopedPanel panel(cfg::VoxEditShowScript);
	if (panel.isOpen()) {
		const core::String &title = makeTitle(ICON_LC_CODE, _("Scripts"), id);
		if (ui::ScopedPanel::Scope scope =
				panel.begin(title.c_str(), ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_MenuBar)) {
			voxelgenerator::LUAApi &luaApi = _sceneMgr->luaApi();
			_luaApiWidget.ensureCurrentScript(luaApi);
			if (ImGui::BeginMenuBar()) {
				if (ImGui::BeginIconMenu(ICON_LC_FILE, _("File"))) {
					if (ImGui::IconMenuItem(ICON_LC_SQUARE, _("New"))) {
						const core::String savePath = _app->filesystem()->homeWritePath("scripts");
						_app->filesystem()->sysCreateDir(savePath);
						core::String content = _luaApiWidget._activeScript;
						if (content.empty()) {
							content = "function main(node, region, color)\nend\n";
						}
						_app->saveDialog([this, content](const core::String &file, const io::FormatDescription *desc) {
							if (_app->filesystem()->sysWrite(file, content)) {
								_luaApiWidget.clear();
							}
						}, {}, io::format::lua(), core::string::path(savePath, "new_script.lua"));
					}
					ImGui::TooltipTextUnformatted(_("Create a new lua script"));

					if (_luaApiWidget.currentScript().valid) {
						if (ImGui::IconMenuItem(ICON_LC_FILE_INPUT, _("Edit script"))) {
							_activeScriptFilename = _luaApiWidget.currentScript().filename;
							_scriptEditor.open(_luaApiWidget._activeScript);
						}
						ImGui::TooltipTextUnformatted(_("Edit the selected lua script"));
						if (ImGui::IconMenuItem(ICON_LC_LOADER_CIRCLE, _("Reload script"))) {
							_luaApiWidget.reloadCurrentScript(luaApi);
						}
						if (ImGui::IconMenuItem(ICON_LC_LOADER_CIRCLE, _("Reload all scripts"))) {
							_luaApiWidget.clear();
						}
					}
					if (ImGui::IconMenuItem(ICON_LC_DOWNLOAD, _("Download scripts..."))) {
						if (_scriptBrowserPanel) {
							_scriptBrowserPanel->open();
						}
					}
					ImGui::TooltipTextUnformatted(_("Browse and download scripts from the online repository"));
					ImGui::CommandIconMenuItem(ICON_LC_FILE_PLUS, _("Install script..."), "script_install", true, &listener);
					ImGui::EndMenu();
				}
				if (ImGui::BeginIconMenu(ICON_LC_LIGHTBULB, _("Help"))) {
					// TODO: open the embedded manual
					ImGui::URLIconButton(ICON_LC_BOOK, _("Scripting manual"), "https://vengi-voxel.github.io/vengi/LUAScript/");
					ImGui::EndMenu();
				}
				ImGui::EndMenuBar();
			}

			priv::ScriptPanelExecutorContext ctx(_sceneMgr, listener);
			_luaApiWidget.updateScriptExecutionPanel(luaApi, _sceneMgr->activePalette(), ctx,
																		voxelui::LUAAPI_WIDGET_FLAG_RUN_BUTTON);
		}
	}

	if (_scriptBrowserPanel && _scriptBrowserPanel->needsReload()) {
		_luaApiWidget.clear();
	}
}

bool ScriptPanel::updateEditor(const char *id) {
	if (!_scriptEditor.isOpen()) {
		return false;
	}
	const core::String &title = makeTitle(ICON_LC_CODE, _("Script Editor"), id);
	voxelgenerator::LUAApi &luaApi = _sceneMgr->luaApi();
	ui::ScriptEditorCallbacks callbacks;
	callbacks.onReload = [&]() {
		_luaApiWidget.reloadCurrentScript(luaApi);
		_scriptEditor.setText(_luaApiWidget._activeScript);
	};
	if (!_activeScriptFilename.empty()) {
		callbacks.saveTooltip = core::String::format(_("Overwrite scripts/%s"), _activeScriptFilename.c_str());
		callbacks.onSave = [&](const core::String &text) {
			if (_app->filesystem()->homeWrite(core::string::path("scripts", _activeScriptFilename), text)) {
				_luaApiWidget.reloadScriptParameters(luaApi, _luaScript, text);
			}
		};
	}
	callbacks.onSaveAs = [&](const core::String &text) {
		core::getVar(cfg::UILastDirectory)->setVal("scripts/");
		const core::String savePath = _app->filesystem()->homeWritePath("scripts");
		_app->saveDialog(
			[this, text](const core::String &file, const io::FormatDescription *desc) {
				if (_app->filesystem()->sysWrite(file, text)) {
					_luaApiWidget.clear();
					Log::info("Saved script to %s", file.c_str());
				} else {
					Log::warn("Failed to save script %s", file.c_str());
				}
			},
			{}, io::format::lua(), core::string::path(savePath, _activeScriptFilename));
	};
	return _scriptEditor.update(title.c_str(), id, callbacks);
}

} // namespace voxedit
