/**
 * @file
 */

#include "SceneSettingsPanel.h"
#include "scenegraph/SceneGraphNodeData.h"
#include "color/ColorUtil.h"
#include "math/Vec3f.h"
#include "math/Vec4f.h"
#include "scenegraph/SceneGraphNodeProperties.h"
#include "voxelrender/RenderUtil.h"
#include "core/Log.h"
#include "ui/IMGUIEx.h"
#include "ui/IconsLucide.h"
#include "ui/ScopedPanel.h"
#include "voxedit-util/Config.h"
#include "voxedit-util/SceneManager.h"

namespace voxedit {

SceneSettingsPanel::SceneSettingsPanel(ui::IMGUIApp *app, const SceneManagerPtr &sceneMgr)
	: Super(app, "scenesettings"), _sceneMgr(sceneMgr) {
}

void SceneSettingsPanel::init() {
	_rendershadow = core::getVar(cfg::VoxEditRendershadow);
	_shadingMode = core::getVar(cfg::VoxEditShadingMode);
}

void SceneSettingsPanel::sceneColors(ShadingMode shadingMode) {
	const scenegraph::SceneGraphNode &root = _sceneMgr->sceneGraph().root();
	const core::String &storedColor = root.property(scenegraph::PropAmbientColor);
	math::Vec3f ambient(color::fromRGBA(color::fromHex(
		storedColor.empty() ? scenegraph::DefaultAmbientColor : storedColor.c_str())));

	ImGui::BeginDisabled(shadingMode == ShadingMode::Unlit);
	if (ImGui::ColorEdit3(_("Ambient color"), &ambient[0])) {
		_sceneMgr->nodeSetProperty(root.uuid(), scenegraph::PropAmbientColor,
								   color::toHex(color::getRGBA(math::Vec4f(ambient, 1.0f)), true));
	}
	const core::String &storedIntensity = root.property(scenegraph::PropAmbientIntensity);
	float intensity = storedIntensity.empty() ? 1.0f : storedIntensity.toFloat();
	if (ImGui::SliderFloat(_("Ambient intensity"), &intensity, 0.0f, 1.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp)) {
		_sceneMgr->nodeSetProperty(root.uuid(), scenegraph::PropAmbientIntensity, core::string::toString(intensity));
	}
	ImGui::SetItemTooltipUnformatted(_("Set to zero to light the scene using only its light nodes."));
	ImGui::ComboVar(cfg::RenderToneMapping, voxelrender::ToneMappingItems, voxelrender::ToneMappingMax);
	ImGui::SetItemTooltipUnformatted(_("Tone mapping preserves detail in bright areas. None clips highlights."));
	ImGui::EndDisabled();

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
		ShadingMode shadingMode = shadingModeFromValue(_shadingMode->intVal());
		int currentShadingMode = (int)shadingMode;

		if (ImGui::Combo(_("Shading Mode"), &currentShadingMode, shadingModeItems, lengthof(shadingModeItems))) {
			shadingMode = (ShadingMode)currentShadingMode;
			_sceneMgr->setShadingMode(shadingMode);
		}

		ImGui::SetItemTooltipUnformatted(_("Shadows uses the first visible directional light to cast shadows."));

		sceneColors(shadingMode);

		ImGui::Separator();
		ImGui::TextUnformatted(_("Scene Script"));

		bool scriptEnabled = _sceneMgr->sceneScriptEnabled();
		ImGui::BeginDisabled(!_sceneMgr->canRunSceneScript() || !_sceneMgr->hasSceneScript());
		if (ImGui::Checkbox(_("Enable scene script"), &scriptEnabled)) {
			_sceneMgr->setSceneScriptEnabled(scriptEnabled);
		}
		ImGui::EndDisabled();
		if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
			ImGui::SetTooltip("%s", _sceneMgr->canRunSceneScript()
									? _("Enable only scripts and embedded modules you trust. Changes require approval again.")
									: _("Scene scripts run on the host."));
		}

		if (ImGui::IconButton(ICON_LC_CODE, _("Edit scene script"))) {
			core::String script = _sceneMgr->sceneScript();
			if (script.empty()) {
				script =
					"function init()\n"
					"end\n\n"
					"function tick(dt, now, frame)\n"
					"end\n\n"
					"function fixedTick(dt)\n"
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
		for (const core::UUID &uuid : graph.root().children()) {
			const scenegraph::SceneGraphNodeData *module = scenegraph::toDataNode(graph.findNodeByUUID(uuid));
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
