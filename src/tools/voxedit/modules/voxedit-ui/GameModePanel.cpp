/**
 * @file
 */

#include "GameModePanel.h"
#include "core/TraceScoped.h"
#include "MainWindow.h"
#include "command/CommandHandler.h"
#include "ui/IMGUIEx.h"
#include "ui/IconsLucide.h"
#include "ui/ScopedPanel.h"
#include "util/TextProcessor.h"
#include "voxedit-ui/Viewport.h"
#include "voxedit-util/Config.h"
#include "voxedit-util/SceneManager.h"

namespace voxedit {

void GameModePanel::init() {
	_clipping = core::getVar(cfg::GameModeClipping);
	_applyGravity = core::getVar(cfg::GameModeApplyGravity);
	_movementSpeed = core::getVar(cfg::GameModeMovementSpeed);
	_sprintMultiplier = core::getVar(cfg::GameModeSprintMultiplier);
	_jumpVelocity = core::getVar(cfg::GameModeJumpVelocity);
	_bodyHeight = core::getVar(cfg::GameModeBodyHeight);
	_gravity = core::getVar(cfg::GameModeGravity);
	_friction = core::getVar(cfg::GameModeFriction);
	_bodySize = core::getVar(cfg::GameModeBodySize);
}

void GameModePanel::update(const char *id, command::CommandExecutionListener &listener) {
	core_trace_scoped(NetworkPanel);
	static ui::ScopedPanel panel(cfg::VoxEditShowGameMode);
	if (!panel.isOpen()) {
		return;
	}
	const core::String &title = makeTitle(ICON_LC_GAMEPAD, _("Game mode"), id);
	if (ui::ScopedPanel::Scope scope = panel.begin(title.c_str(), ImGuiWindowFlags_NoFocusOnAppearing)) {
		scenegraph::SceneGraph &graph = _sceneMgr->sceneGraph();
		bool simulationEnabled = graph.physics().enabled();
		if (ImGui::Checkbox(_("Physics simulation"), &simulationEnabled)) {
			graph.physics().setEnabled(simulationEnabled);
		}
		ImGui::TooltipTextUnformatted(_("Preview physics-enabled models. Stopping restores their authored transforms."));

		ImGui::BeginDisabled(!simulationEnabled || _sceneMgr->sceneScriptEnabled());
		bool fallingParts = _sceneMgr->fallingPartsEnabled();
		if (ImGui::Checkbox(_("Falling parts"), &fallingParts)) {
			_sceneMgr->setFallingPartsEnabled(fallingParts);
		}
		ImGui::TooltipTextUnformatted(
			_("Preview unsupported parts of static models in the Scene viewport. "
			  "Voxels connected by faces to the bottom layer stay fixed. Edits restart the preview."));
		ImGui::EndDisabled();
		if (_sceneMgr->fallingPartsSkipped()) {
			ImGui::TextWrappedUnformatted(
				_("Some static models were skipped. Check locks, references, collision settings and size limits."));
		} else if (fallingParts && _sceneMgr->previewScene().nodeSize() == graph.nodeSize()) {
			ImGui::TextWrappedUnformatted(
				_("No loose parts. Set the model to Static in the Node Inspector and remove a support."));
		}

		bool firstPersonEnabled = _firstPersonEnabled;
		if (ImGui::IconCheckbox(ICON_LC_GAMEPAD, _("First-person controls"), &firstPersonEnabled)) {
			if (Viewport *viewport = _mainWindow->activeViewport()) {
				_clipping->setVal(firstPersonEnabled);
				_applyGravity->setVal(firstPersonEnabled);
				if (firstPersonEnabled) {
					viewport->camera().setRotationType(video::CameraRotationType::Eye);
					viewport->resetCamera();
				}
				_firstPersonEnabled = firstPersonEnabled;
			}
		}

		const char *text = _("Move with <cmd:+move_forward>, <cmd:+move_left>, <cmd:+move_backward> and "
							 "<cmd:+move_right>. Use <cmd:+jump> to jump and <cmd:+sprint> to sprint.");
		static char buf[4096];
		if (util::replacePlaceholders(_app->keybindingHandler(), text, buf, sizeof(buf))) {
			ImGui::TextWrappedUnformatted(buf);
		}
		ImGui::BeginDisabled(!_firstPersonEnabled);
		ImGui::InputVarFloat(_movementSpeed, 0.1f, 100.0f);
		ImGui::InputVarFloat(_sprintMultiplier, 0.1f, 0.5f);
		ImGui::InputVarFloat(_jumpVelocity, 0.1f, 100.0f);
		ImGui::InputVarFloat(_bodyHeight, 0.1f, 10.0f);
		ImGui::InputVarFloat(_gravity, 0.01f, 100.0f);
		ImGui::InputVarFloat(_friction, 0.001f, 1.0f);
		ImGui::InputVarFloat(_bodySize, 0.2f, 0.4998f);

		if (ImGui::Button(C_("Game mode preset", "Minecraft"))) {
			_bodyHeight->setVal(1.8f);
		}
		ImGui::SameLine();
		if (ImGui::Button(C_("Game mode preset", "Ace Of Spades"))) {
			_bodyHeight->setVal(2.8f);
		}
		ImGui::SameLine();
		if (ImGui::Button(C_("Game mode preset", "Teardown"))) {
			_bodyHeight->setVal(18.8f);
		}
		ImGui::EndDisabled();
	}
}

} // namespace voxedit
