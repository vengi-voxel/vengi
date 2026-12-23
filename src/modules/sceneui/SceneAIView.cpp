/**
 * @file
 */
#include "SceneAIView.h"
#include "app/I18N.h"
#include "core/StringUtil.h"
#include "math/Scalar.h"
#include "sceneruntime/SceneRuntime.h"
#include "ui/IMGUIEx.h"

namespace sceneui {

static ImU32 stateColor(const core::String &state) {
	if (state == "running") {
		return IM_COL32(72, 196, 255, 255);
	}
	if (state == "success") {
		return IM_COL32(106, 215, 144, 255);
	}
	if (state == "failure" || state == "aborted") {
		return IM_COL32(255, 132, 108, 255);
	}
	if (state == "blocked") {
		return IM_COL32(248, 192, 90, 255);
	}
	return IM_COL32(178, 186, 193, 255);
}

void SceneAIView::read(const core::String &snapshot) {
	_agents.clear();
	_values.clear();
	_details.clear();
	core::DynamicArray<core::String> lines;
	core::string::splitString(snapshot, lines, "\n");
	const core::String previous = _selected;
	_selected.clear();
	size_t states = 0;
	for (const core::String &line : lines) {
		core::DynamicArray<core::String> row;
		core::string::splitString(line, row, "\t");
		if (row.size() < 2) {
			continue;
		}
		if (row[0] == "agent" && row.size() == 11) {
			_agents.push_back({row[1], row[2], row[3], row[6], row[4] == "paused", row[5].toInt(), row[7] != "-",
							   row[7].toFloat(), row[8].toFloat(), row[9].toFloat(), row[10].toFloat()});
		} else if (row[0] == "tree" && row.size() == 5) {
			_selected = row[1];
			if (_revision != row[2]) {
				_nodes.clear();
				_revision = row[2];
			}
			_pages = core_max(1, row[4].toInt());
			_page = math::clamp(row[3].toInt(), 1, _pages);
		} else if (row[0] == "node" && row.size() == 7) {
			_nodes.push_back({row[1], row[2], math::clamp(row[3].toInt(), 0, 64), row[4], row[5], row[6], {}, {}, {}});
		} else if (row[0] == "state" && row.size() == 5 && states < _nodes.size()) {
			Node &node = _nodes[states++];
			node.status = row[1];
			node.breakpoint = row[2] == "*";
			node.last = row[3];
			node.reason = row[4];
		} else if (row[0] == "value" && row.size() == 6) {
			_values.push_back({row[1], row[2], row[3], row[4].toFloat(), row[5].toFloat()});
		} else if (row[0] == "selection") {
			_details.push_back(core::String(_("Selection")) + "    " + row[1]);
		} else if (row[0] == "group" && row.size() == 3) {
			_details.push_back(core::String(_("Group")) + " " + row[1] + "    " + row[2]);
		} else if (row[0] == "aggro" && row.size() == 4) {
			_details.push_back("Aggro #" + row[1] + "    " + row[2] + "    " + row[3]);
		}
	}
	if (_selected.empty() || states != _nodes.size()) {
		_revision.clear();
		_nodes.clear();
	}
	if (previous != _selected) {
		_editor.clear();
		_node.clear();
		_message.clear();
	}
}

// A top-down view in world X/Z coordinates.
void SceneAIView::map() {
	const ImVec2 origin = ImGui::GetCursorScreenPos();
	const ImVec2 size(core_max(1.0f, ImGui::GetContentRegionAvail().x), ImGui::GetFontSize() * 8);
	ImGui::InvisibleButton("##map", size);
	ImDrawList *draw = ImGui::GetWindowDrawList();
	const ImVec2 end(origin.x + size.x, origin.y + size.y);
	draw->PushClipRect(origin, end, true);
	draw->AddRectFilled(origin, end, ImGui::GetColorU32(ImGuiCol_FrameBg), 5);
	const ImVec2 center(origin.x + size.x / 2, origin.y + size.y / 2);
	const ImU32 grid = ImGui::GetColorU32(ImGuiCol_Border);
	draw->AddLine({center.x, origin.y}, {center.x, end.y}, grid);
	draw->AddLine({origin.x, center.y}, {end.x, center.y}, grid);
	float radius = 1.0f;
	for (const Agent &agent : _agents) {
		if (agent.positioned) {
			radius = core_max(radius, core_max(math::abs(agent.x), math::abs(agent.z)));
		}
	}
	const float scale = 0.39f * core_min(size.x, size.y) / radius;
	for (const Agent &agent : _agents) {
		if (!agent.positioned) {
			continue;
		}
		const ImVec2 pos(center.x + scale * agent.x, center.y + scale * agent.z);
		const float angle = agent.angle;
		if (!math::isfinite(pos.x) || !math::isfinite(pos.y) || !math::isfinite(angle)) {
			continue;
		}
		const ImU32 color = stateColor(agent.status);
		draw->AddCircleFilled(pos, 5, color);
		draw->AddLine(pos, {pos.x + math::sin(angle) * 13, pos.y + math::cos(angle) * 13}, color, 2);
		if (agent.id == _selected) {
			draw->AddCircle(pos, 9, ImGui::GetColorU32(ImGuiCol_Text));
		}
		draw->AddText({pos.x + 12, pos.y - 9}, ImGui::GetColorU32(ImGuiCol_Text), agent.name.c_str());
		const ImVec2 mouse = ImGui::GetMousePos();
		if (ImGui::IsItemClicked() && math::abs(mouse.x - pos.x) < 10 && math::abs(mouse.y - pos.y) < 10) {
			_wanted = agent.id;
		}
	}
	draw->PopClipRect();
}

void SceneAIView::tree() {
	ImDrawList *draw = ImGui::GetWindowDrawList();
	const float font = ImGui::GetFontSize();
	const float height = font * 1.7f;
	ImVec2 parents[65]{};
	if (_pages > 1) {
		if (ImGui::ArrowButton("##prev", ImGuiDir_Left) && _page > 1) {
			--_page;
		}
		ImGui::SameLine();
		ImGui::Text("%d / %d", _page, _pages);
		ImGui::SameLine();
		if (ImGui::ArrowButton("##next", ImGuiDir_Right) && _page < _pages) {
			++_page;
		}
	}
	for (const Node &node : _nodes) {
		const int depth = node.depth;
		const ImU32 color = stateColor(node.status);
		const ImVec2 start = ImGui::GetCursorScreenPos();
		const ImVec2 pos(start.x + font * (0.65f + depth * 1.35f), start.y + height * 0.5f);
		parents[depth] = pos;
		ImGui::PushID(node.uuid.c_str());
		if (ImGui::Selectable("##node", _node == node.uuid, 0, {0, height})) {
			_node = node.uuid;
			_editor = "update " + _selected + " " + _node + " Keep Keep " + node.name;
		}
		if (ImGui::IsItemHovered()) {
			ImGui::SetTooltip("#%s   %s\n%s: %s\n%s: %s", node.number.c_str(),
							  (node.reason == "-" ? node.type : node.reason).c_str(), _("Condition"),
							  node.condition.c_str(), _("Last visit (s)"), node.last.c_str());
		}
		if (ImGui::BeginPopupContextItem()) {
			if (ImGui::MenuItem(node.breakpoint ? _("Clear breakpoint") : _("Set breakpoint"))) {
				_command = node.breakpoint ? "clear " + _selected : "break " + _selected + " " + node.uuid;
			}
			if (ImGui::MenuItem(_("Add child"))) {
				_editor = "add " + _selected + " " + node.uuid + " Idle{500} True wait";
			}
			if (depth > 0 && ImGui::MenuItem(_("Delete subtree"))) {
				_command = "delete " + _selected + " " + node.uuid;
			}
			ImGui::EndPopup();
		}
		if (depth > 0 && parents[depth - 1].x != 0) {
			const ImVec2 parent = parents[depth - 1];
			const ImU32 line = node.status == "running" ? color : ImGui::GetColorU32(ImGuiCol_Border);
			draw->AddLine({parent.x, parent.y + 6}, {parent.x, pos.y}, line, 2);
			draw->AddLine({parent.x, pos.y}, pos, line, 2);
		}
		draw->AddCircleFilled(pos, font * 0.28f, color);
		if (node.breakpoint) {
			draw->AddCircle(pos, font * 0.48f, IM_COL32(255, 90, 70, 255), 0, 2);
		}
		const float right = start.x + ImGui::GetContentRegionAvail().x;
		const float badge = right - font * 5.4f;
		const float top = pos.y - font * 0.5f;
		if (badge > pos.x + font) {
			draw->PushClipRect({pos.x, start.y}, {badge - 2, start.y + height}, true);
			draw->AddText({pos.x + font * 0.7f, top}, ImGui::GetColorU32(ImGuiCol_Text), node.name.c_str());
			draw->PopClipRect();
		}
		draw->AddRectFilled({badge, start.y + 2}, {right, start.y + height - 2}, (color & 0x00ffffff) | 0x28000000, 5);
		draw->AddText({(badge + right - ImGui::CalcTextSize(node.status.c_str()).x) / 2, top}, color,
					  node.status.c_str());
		ImGui::PopID();
	}
}

void SceneAIView::board() {
	for (const Value &entry : _values) {
		ImGui::PushID(entry.key.c_str());
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted(entry.key.c_str());
		ImGui::SameLine(ImGui::GetWindowWidth() * 0.38f);
		ImGui::SetNextItemWidth(-1);
		const core::String prefix = "set " + _selected + " " + entry.key + " ";
		if (entry.type == "number") {
			float value = entry.text.toFloat();
			const float low = entry.low;
			const float high = entry.high;
			if (!(low >= -math::MaxFloat / 2 && low < high && high <= math::MaxFloat / 2 && math::isfinite(value))) {
				ImGui::TextUnformatted(entry.text.c_str());
			} else if (ImGui::SliderFloat("##value", &value, low, high, "%.2f", ImGuiSliderFlags_AlwaysClamp)) {
				_command = prefix + core::String::format("%.8g", value);
			}
		} else if (entry.type == "boolean") {
			bool value = entry.text == "true";
			if (ImGui::Checkbox("##value", &value)) {
				_command = prefix + (value ? "true" : "false");
			}
		} else if (entry.type == "string") {
			core::String value = entry.text;
			if (ImGui::InputText("##value", &value, ImGuiInputTextFlags_EnterReturnsTrue)) {
				_command = prefix + value;
			}
		} else {
			ImGui::TextUnformatted(entry.text.c_str());
		}
		ImGui::PopID();
	}
	for (const core::String &detail : _details) {
		ImGui::TextUnformatted(detail.c_str());
	}
}

void SceneAIView::render(scenegraph::SceneAIDebugger &debugger) {
	if (!debugger.response.empty()) {
		if (core::string::startsWith(debugger.response, "snapshot")) {
			read(debugger.response);
		} else {
			if (debugger.response == "No agents") {
				read("");
			}
			_message = debugger.response;
		}
		debugger.response.clear();
	}
	ImGui::SeparatorText(_("Behaviour tree"));
	const Agent *selected = nullptr;
	for (const Agent &agent : _agents) {
		if (agent.id == _selected) {
			selected = &agent;
			break;
		}
	}
	if (selected) {
		ImGui::SetNextItemWidth(-1);
		if (ImGui::BeginCombo("##agent", (selected->zone + "   /   " + selected->name + "   #" + _selected).c_str())) {
			for (const Agent &agent : _agents) {
				if (ImGui::Selectable((agent.zone + " / " + agent.name + " #" + agent.id).c_str(),
									  agent.id == _selected)) {
					_wanted = agent.id;
				}
			}
			ImGui::EndCombo();
		}
		const bool paused = selected->paused;
		ImGui::Text("%s   %s %d    (%.1f, %.1f, %.1f)", paused ? _("paused") : _("active"), _("Tick"), selected->ticks,
					selected->x, selected->y, selected->z);
		ImGui::Checkbox(_("Zone"), &_all);
		const auto control = [&](const char *op) {
			_command = _all ? "zone " + selected->zone + " " + op : core::String(op) + " " + _selected;
		};
		ImGui::SameLine();
		if (ImGui::Button(paused ? _("Resume") : _("Pause"))) {
			control(paused ? "resume" : "pause");
		}
		ImGui::SameLine();
		if (ImGui::Button(_("Step"))) {
			control("step");
		}
		ImGui::SameLine();
		if (ImGui::Button(_("Reset"))) {
			control("reset");
		}
		if (ImGui::CollapsingHeader(_("World map"))) {
			map();
		}
		if (ImGui::CollapsingHeader(_("Execution"), ImGuiTreeNodeFlags_DefaultOpen)) {
			tree();
		}
		if (ImGui::CollapsingHeader(_("Blackboard"), ImGuiTreeNodeFlags_DefaultOpen)) {
			board();
		}
		ImGui::Separator();
		ImGui::SetNextItemWidth(-1);
		if (ImGui::InputText("##command", &_editor, ImGuiInputTextFlags_EnterReturnsTrue)) {
			_command = _editor;
		}
		ImGui::TextWrappedUnformatted(_("Select a node to edit. Right-click for actions."));
	}
	if (!_message.empty()) {
		ImGui::TextWrappedUnformatted(_message.c_str());
	}
	if (debugger.request.empty()) {
		if (!_command.empty()) {
			debugger.request = _command;
			_command.clear();
		} else {
			debugger.request = "snapshot " + (!_wanted.empty()	  ? _wanted
											  : _selected.empty() ? core::String("0")
																  : _selected);
			if (!_wanted.empty()) {
				_page = 1;
			}
			if (!_revision.empty()) {
				debugger.request += core::String::format(" @%d ", _page) + _revision;
			}
			_wanted.clear();
		}
	}
}

} // namespace sceneui
