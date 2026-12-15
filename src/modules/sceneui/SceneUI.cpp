/**
 * @file
 */

#include "SceneUI.h"
#include "sceneruntime/SceneRuntime.h"
#include "sceneruntime/SceneScriptHud.h"
#include "ui/dearimgui/imgui.h"

namespace sceneui {

static_assert(lengthof(scenegraph::SceneStyleVars) == ImGuiStyleVar_COUNT);
static_assert(lengthof(scenegraph::SceneStyleColors) == ImGuiCol_COUNT + 1);

void render(scenegraph::ISceneRuntime &runtime, const math::Vec2f &origin, const math::Vec2f &size) {
	const core::DynamicArray<scenegraph::SceneUICommand> &commands = runtime.hud().ui;
	if (commands.empty()) {
		return;
	}
	using Type = scenegraph::SceneUICommand::Type;
	core::DynamicStringMap<float> &values = runtime.input().uiValues;
	ImGui::PushID("SceneScriptUI");
	ImGui::PushClipRect({origin.x, origin.y}, {origin.x + size.x, origin.y + size.y}, true);
	ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::GetStyleColorVec4(ImGuiCol_WindowBg));
	int window = 0;
	bool visible = true;
	for (const scenegraph::SceneUICommand &cmd : commands) {
		if (!visible && cmd.type != Type::EndWindow) {
			continue;
		}
		const math::Vec4f &a = cmd.args;
		switch (cmd.type) {
		case Type::BeginWindow:
			// Bound ImGui's persistent child windows even when a script changes titles every tick.
			ImGui::SetCursorScreenPos({origin.x + a.x, origin.y + a.y});
			visible = ImGui::BeginChild(ImGui::GetID(++window), {a.z, a.w}, ImGuiChildFlags_Borders,
										ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove);
			if (visible) {
				ImGui::TextUnformatted(cmd.id.c_str());
				ImGui::Separator();
			}
			break;
		case Type::EndWindow:
			ImGui::EndChild();
			visible = true;
			break;
		case Type::Text:
			ImGui::TextUnformatted(cmd.label.c_str());
			break;
		case Type::Button:
		case Type::Checkbox:
		case Type::Slider: {
			const core::String label = cmd.label + "###" + cmd.id;
			float value = a.x;
			values.get(cmd.id, value);
			if (cmd.type == Type::Button) {
				if (ImGui::Button(label.c_str())) {
					values.put(cmd.id, 1.0f);
				}
			} else if (cmd.type == Type::Checkbox) {
				bool checked = value != 0.0f;
				if (ImGui::Checkbox(label.c_str(), &checked)) {
					values.put(cmd.id, (float)checked);
				}
			} else if (ImGui::SliderFloat(label.c_str(), &value, a.y, a.z, "%.3f", ImGuiSliderFlags_NoInput)) {
				values.put(cmd.id, value);
			}
			break;
		}
		case Type::SameLine:
			ImGui::SameLine();
			break;
		case Type::Separator:
			ImGui::Separator();
			break;
		case Type::PushStyleVar:
			if (scenegraph::SceneStyleVars[cmd.style].components == 2) {
				ImGui::PushStyleVar(cmd.style, {a.x, a.y});
			} else {
				ImGui::PushStyleVar(cmd.style, a.x);
			}
			break;
		case Type::PopStyleVar:
			ImGui::PopStyleVar();
			break;
		case Type::PushStyleColor:
			ImGui::PushStyleColor(cmd.style, {a.x, a.y, a.z, a.w});
			break;
		case Type::PopStyleColor:
			ImGui::PopStyleColor();
			break;
		}
	}
	ImGui::PopStyleColor();
	ImGui::PopClipRect();
	ImGui::PopID();
}

} // namespace sceneui
