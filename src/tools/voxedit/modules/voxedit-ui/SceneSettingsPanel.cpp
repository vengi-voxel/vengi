/**
 * @file
 */

#include "SceneSettingsPanel.h"
#include "SunAngleSettings.h"
#include "core/Log.h"
#include "ui/IMGUIEx.h"
#include "ui/IconsLucide.h"
#include "ui/ScopedPanel.h"
#include "ui/ScopedStyle.h"
#include "voxedit-util/Config.h"
#include "voxedit-util/SceneManager.h"

namespace voxedit {

SceneSettingsPanel::SceneSettingsPanel(ui::IMGUIApp *app, const SceneManagerPtr &sceneMgr)
	: Super(app, "scenesettings"), _sceneMgr(sceneMgr) {
}

void SceneSettingsPanel::init() {
	_rendershadow = core::getVar(cfg::VoxEditRendershadow);
	_ambientColor = core::getVar(cfg::VoxEditAmbientColor);
	_diffuseColor = core::getVar(cfg::VoxEditDiffuseColor);
	_sunAngle = core::getVar(cfg::VoxEditSunAngle);
	_shadingMode = core::getVar(cfg::VoxEditShadingMode);
}

void SceneSettingsPanel::sceneColors(ShadingMode shadingMode) {
	const bool lightingEnabled = (shadingMode != ShadingMode::Unlit);

	ui::ScopedStyle style;
	if (!lightingEnabled) {
		style.setAlpha(ImGui::GetStyle().Alpha * 0.5f);
	}

	ImGui::ColorEdit3Var(cfg::VoxEditAmbientColor);
	if (lightingEnabled) {
		ImGui::SetItemTooltipUnformatted(_("Base lighting that affects all surfaces equally"));
	} else {
		ImGui::SetItemTooltipUnformatted(_("Ambient color is disabled in Unlit mode"));
	}

	ImGui::ColorEdit3Var(cfg::VoxEditDiffuseColor);
	if (lightingEnabled) {
		ImGui::SetItemTooltipUnformatted(_("Directional lighting that varies based on surface angle"));
	} else {
		ImGui::SetItemTooltipUnformatted(_("Diffuse color is disabled in Unlit mode"));
	}
}

void SceneSettingsPanel::sceneShadowAndSun(ShadingMode shadingMode) {
	if (sunAngleSettings(_sunAngle, shadingMode == ShadingMode::Shadows))
		_sceneMgr->markDirty();
	sceneSunSettings(*_sceneMgr.get());
}

void SceneSettingsPanel::update(const char *id, command::CommandExecutionListener &listener) {
	static ui::ScopedPanel panel(cfg::VoxEditShowSceneSettings);
	if (!panel.isOpen()) {
		return;
	}
	const core::String &title = makeTitle(ICON_LC_SPOTLIGHT, _("Scene settings"), id);
	if (ui::ScopedPanel::Scope scope = panel.begin(title.c_str(), ImGuiWindowFlags_NoFocusOnAppearing)) {
		ImGui::TextUnformatted(_("Scene settings"));
		ImGui::Separator();

		const char *shadingModeItems[] = {_("Unlit (Pure Colors)"), _("Lit (No Shadows)"), _("Shadows")};
		int currentShadingMode = _shadingMode->intVal();
		ShadingMode shadingMode = (ShadingMode)currentShadingMode;

		if (ImGui::Combo(_("Shading Mode"), &currentShadingMode, shadingModeItems, lengthof(shadingModeItems))) {
			_shadingMode->setVal(currentShadingMode);
			_sceneMgr->markDirty();
			shadingMode = (ShadingMode)currentShadingMode;

			switch (shadingMode) {
			case ShadingMode::Unlit:
				_rendershadow->setVal(false);
				_ambientColor->setVal("1.0 1.0 1.0");
				_diffuseColor->setVal("0.0 0.0 0.0");
				break;
			case ShadingMode::Lit:
				_rendershadow->setVal(false);
				_ambientColor->setVal("0.3 0.3 0.3");
				_diffuseColor->setVal("0.7 0.7 0.7");
				break;
			case ShadingMode::Shadows:
				_rendershadow->setVal(true);
				_ambientColor->setVal("0.3 0.3 0.3");
				_diffuseColor->setVal("0.7 0.7 0.7");
				break;
			}
		}

		sceneColors(shadingMode);
		sceneShadowAndSun(shadingMode);

		ImGui::Separator();
		ImGui::TextUnformatted(_("Scene Script"));

			const bool playing = _sceneMgr->playScene() != nullptr;
		bool scriptEnabled = _sceneMgr->sceneScriptEnabled();
			ImGui::BeginDisabled(playing || !_sceneMgr->canRunSceneScript() || !_sceneMgr->hasSceneScript());
		if (ImGui::Checkbox(_("Enable scene script"), &scriptEnabled)) {
			_sceneMgr->setSceneScriptEnabled(scriptEnabled);
		}
		ImGui::EndDisabled();
		if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
			ImGui::SetTooltip("%s", _sceneMgr->canRunSceneScript()
									? _("Enable only scripts and embedded modules you trust. Changes require approval again.")
									: _("Scene scripts run on the host."));
		}

			ImGui::SameLine();
			ImGui::BeginDisabled(!playing && !_sceneMgr->canStartScenePlay());
			if (ImGui::Button(playing ? _("Stop") : _("Play"))) {
				if (playing) {
					_sceneMgr->stopScenePlay();
				} else if (!_sceneMgr->startScenePlay()) {
					Log::warn("Could not start scene play");
				}
			}
			ImGui::EndDisabled();
			if (!playing) {
				ImGui::SetItemTooltipUnformatted(_("Run trusted embedded Lua on a temporary copy of this scene"));
			}

		if (ImGui::IconButton(ICON_LC_CODE, _("Edit scene script"))) {
			core::String script = _sceneMgr->sceneScript();
			if (script.empty()) {
				script =
					"function init()\n"
					"end\n\n"
					"function tick(dt, now, frame)\n"
					"end\n";
			}
			_sceneScriptEditor.open(script);
		}
		if (_sceneMgr->hasSceneScript()) {
			ImGui::SameLine();
			if (ImGui::IconButton(ICON_LC_ROTATE_CCW, _("Reset"))) {
				_sceneMgr->resetSceneScript();
			}
			ImGui::SameLine();
			if (ImGui::IconButton(ICON_LC_TRASH, _("Clear")) && _sceneMgr->setSceneScript("")) {
				_sceneScriptEditor.setText("");
			}
		}

		const scenegraph::SceneGraph &graph = _sceneMgr->sceneGraph();
		if (ImGui::TreeNode(_("Play actions"))) {
			core::String text = graph.root().property(scenegraph::ScenePlayActionsProperty);
			ImGui::BeginDisabled(playing);
			if (ImGui::InputTextMultiline("##play-actions", &text, ImVec2(-1, ImGui::Height(4.0f)),
										 ImGuiInputTextFlags_EnterReturnsTrue)) {
				_sceneMgr->nodeSetProperty(graph.root().uuid(), scenegraph::ScenePlayActionsProperty, text);
			}
			ImGui::SetItemTooltipUnformatted(_("One action=key per line. Press Ctrl+Enter to apply."));
			ImGui::EndDisabled();
			ImGui::TreePop();
		}

		if (_sceneMgr->hasSceneScript()) {
			const int limitMillis = core::getVar(cfg::VoxEditSceneScriptTimeoutMillis)->intVal();
				const double lastUpdateMillis = _sceneMgr->sceneScriptLastUpdateMillis();
			if (lastUpdateMillis >= 0.0) {
				ImGui::Text(_("Last scene script update %.2f ms (limit %d ms)"), lastUpdateMillis, limitMillis);
			} else {
				ImGui::Text(_("Scene script time limit %d ms"), limitMillis);
			}
		}
		for (const core::UUID &uuid : graph.root().children()) {
			const scenegraph::SceneGraphNode *module = graph.findNodeByUUID(uuid);
			if (!module || !module->isSceneScriptModule()) {
				continue;
			}
			ImGui::PushID(module->id());
			if (ImGui::TreeNode("module", _("Lua module: %s"), module->name().c_str())) {
				if (ImGui::BeginChild("source", ImVec2(0, ImGui::GetTextLineHeightWithSpacing() * 12.0f),
									 ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar)) {
					const auto &blob = module->blobData();
					const char *source = (const char *)blob->data();
					ImGui::TextUnformatted(source, source + blob->size());
				}
				ImGui::EndChild();
				ImGui::TreePop();
			}
			ImGui::PopID();
		}

		const core::String &err = _sceneMgr->sceneScriptError();
		if (!err.empty()) {
			ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.35f, 0.35f, 1.0f));
			ImGui::TextWrapped("%s", err.c_str());
			ImGui::PopStyleColor();
		}
	}
}

bool SceneSettingsPanel::updateEditor(const char *id) {
	if (!_sceneScriptEditor.isOpen()) {
		return false;
	}
	_sceneScriptEditor.setError(_sceneMgr->sceneScriptError());
	const core::String &title = makeTitle(ICON_LC_CODE, _("Scene Script Editor"), id);
	ui::ScriptEditorCallbacks callbacks;
	callbacks.saveTooltip = _("Store Lua script in the scene");
	callbacks.onReload = [&]() {
		_sceneScriptEditor.setText(_sceneMgr->sceneScript());
		_sceneMgr->resetSceneScript();
	};
	callbacks.onSave = [&](const core::String &text) {
		if (!_sceneMgr->setSceneScript(text)) {
			Log::warn("Could not store scene script");
		}
	};
	return _sceneScriptEditor.update(title.c_str(), id, callbacks);
}

} // namespace voxedit
