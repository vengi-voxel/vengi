/**
 * @file
 */

#include "LUAApiWidget.h"
#include "IMGUIEx.h"
#include "LUAScriptParameters.h"
#include "command/CommandHandler.h"
#include "imgui.h"
#include "palette/Palette.h"
#include "voxelgenerator/LUAApi.h"

namespace voxelui {

void LUAApiWidget::clear() {
	_scripts.clear();
	_currentScript = -1;
}

bool LUAApiWidget::ensureCurrentScript(voxelgenerator::LUAApi &luaApi) {
	if (_scripts.empty()) {
		_scripts = luaApi.listScripts();
	}
	if (_scripts.empty()) {
		return false;
	}
	if (_currentScript == -1) {
		_currentScript = 0;
		if (!_scripts[0].valid) {
			reloadScriptParameters(luaApi, _scripts[0]);
		}
	}
	return currentScript().valid;
}

void LUAApiWidget::selectScript(voxelgenerator::LUAApi &luaApi, const core::String &filename) {
	if (_scripts.empty()) {
		_scripts = luaApi.listScripts();
	}
	if (currentScript().filename == filename) {
		return;
	}
	for (int i = 0; i < (int)_scripts.size(); ++i) {
		if (_scripts[i].filename == filename) {
			_currentScript = i;
			loadCurrentScript(luaApi);
			return;
		}
	}
	_currentScript = (int)_scripts.size();
	_scripts.emplace_back();
	_scripts.back().filename = filename;
	loadCurrentScript(luaApi);
}

bool LUAApiWidget::updateScriptParameters(voxelgenerator::LUAScript &script, const palette::Palette &palette) {
	renderScriptParameters(script.parameterDescription, script.parameters, &palette);
	return true;
}

bool LUAApiWidget::updateScriptExecutionPanel(voxelgenerator::LUAApi &luaApi, const palette::Palette &palette,
											  LUAApiExecutorContext &ctx, uint32_t flags) {
	const bool optional = (flags & LUAAPI_WIDGET_FLAG_COMBOBOX_NONE) != 0;
	if (!optional) {
		ensureCurrentScript(luaApi);
	} else if (_scripts.empty()) {
		_scripts = luaApi.listScripts();
	}
	if (_scripts.empty()) {
		return false;
	}
	if (ctx.isRunning) {
		ImGui::Spinner("running_scripts", ImGui::Size(1.0f));
		return true;
	}

	if (ImGui::SearchableComboItems("##script", &_currentScript, _scripts, _scriptSearchFilter, optional)) {
		if (_currentScript < 0) {
			_activeScript.clear();
		} else {
			loadCurrentScript(luaApi);
		}
	}
	ImGui::TooltipTextUnformatted(_("LUA scripts for manipulating the voxel volumes"));

	const voxelgenerator::LUAScript &script = currentScript();
	const bool validScriptIndex = script.valid;
	if (flags & LUAAPI_WIDGET_FLAG_RUN_BUTTON) {
		ImGui::SameLine();

		if (ImGui::DisabledButton(_("Run"), !validScriptIndex)) {
			ctx.runScript(_activeScript, script.parameters);
			core::DynamicArray<core::String> args;
			args.reserve(script.parameters.size() + 1);
			args.push_back(_scripts[_currentScript].filename);
			args.append(script.parameters);
			if (ctx.listener) {
				(*ctx.listener)("xs", script.parameters);
			}
		}
		ImGui::TooltipTextUnformatted(_("Execute the selected script for the currently loaded voxel volumes"));
	}

	if (validScriptIndex) {
		ImGui::TextWrappedUnformatted(script.desc.c_str());
	}

	if (voxelgenerator::LUAScript *s = currentScriptPointer()) {
		updateScriptParameters(*s, palette);
	}

	ctx.notify(script.filename, script.parameters);
	return validScriptIndex;
}

void LUAApiWidget::reloadScriptParameters(voxelgenerator::LUAApi &luaApi, voxelgenerator::LUAScript &script) {
	reloadScriptParameters(luaApi, script, luaApi.load(script.filename));
}

void LUAApiWidget::reloadScriptParameters(voxelgenerator::LUAApi &luaApi, voxelgenerator::LUAScript &s, const core::String &luaScript) {
	_activeScript = luaScript;
	if (s.cached) {
		return;
	}
	luaApi.reloadScriptParameters(s, _activeScript);
}

void LUAApiWidget::reloadCurrentScript(voxelgenerator::LUAApi &luaApi) {
	if (voxelgenerator::LUAScript *s = currentScriptPointer()) {
		s->cached = false;
		reloadScriptParameters(luaApi, *s);
	}
}

void LUAApiWidget::loadCurrentScript(voxelgenerator::LUAApi &luaApi) {
	if (voxelgenerator::LUAScript *s = currentScriptPointer()) {
		reloadScriptParameters(luaApi, *s);
	}
}

} // namespace voxelui
