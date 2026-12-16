/**
 * @file
 */

#include "SceneUI.h"
#include "SceneThumbnails.h"
#include "math/Scalar.h"
#include "sceneruntime/SceneRuntime.h"
#include "sceneruntime/SceneScriptHud.h"
#include "ui/IMGUIEx.h"
#include "video/Camera.h"

namespace sceneui {

static_assert(lengthof(scenegraph::SceneStyleVars) == ImGuiStyleVar_COUNT);
static_assert(lengthof(scenegraph::SceneStyleColors) == ImGuiCol_COUNT + 1);

static void orbitGameCamera(video::Camera &camera, float yaw, float pitch) {
	const math::Vec3f target = camera.target();
	const math::Vec3f offset(math::sin(yaw) * math::cos(pitch), math::sin(pitch), math::cos(yaw) * math::cos(pitch));
	camera.setWorldPosition(target + offset * camera.targetDistance());
	camera.lookAt(target);
}

void orientGameCamera(video::Camera &camera) {
	camera.setTargetDistance(camera.targetDistance() * 1.15f);
	orbitGameCamera(camera, 0.65f, 0.87f);
}

void navigateGameCamera(video::Camera &camera, const math::Vec4f &canvas) {
	if (!ImGui::IsWindowHovered() ||
		!ImGui::IsMouseHoveringRect({canvas.x, canvas.y}, {canvas.x + canvas.z, canvas.y + canvas.w}) ||
		ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
		return;
	}
	const ImGuiIO &io = ImGui::GetIO();
	const bool right = ImGui::IsMouseDragging(ImGuiMouseButton_Right, 0.0f);
	if (ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.0f) || (right && io.KeyShift)) {
		const math::Vec3f offset = camera.worldPosition() - camera.target();
		const float yaw = math::atan(offset.x, offset.z);
		const float units = camera.worldUnitsPerPixel();
		const math::Vec3f horizontal(math::cos(yaw), 0.0f, -math::sin(yaw));
		const math::Vec3f vertical(-math::sin(yaw), 0.0f, -math::cos(yaw));
		camera.setTarget(camera.target() + (vertical * io.MouseDelta.y - horizontal * io.MouseDelta.x) * units);
	} else if (right) {
		const math::Vec3f offset = camera.worldPosition() - camera.target();
		const float yaw = math::atan(offset.x, offset.z) - io.MouseDelta.x * 0.008f;
		const float pitch =
			math::atan(offset.y, math::length(math::Vec2f(offset.x, offset.z))) + io.MouseDelta.y * 0.006f;
		orbitGameCamera(camera, yaw, math::clamp(pitch, 0.25f, 1.45f));
	}
	if (io.MouseWheel != 0.0f) {
		camera.zoom(-io.MouseWheel);
	}
}

math::Vec4f gameViewport(const scenegraph::ISceneRuntime &runtime, const math::Vec4f &canvas) {
	const math::Vec4f &requested = runtime.hud().viewport;
	if (requested.z <= 0.0f || canvas.z < 1.0f || canvas.w < 1.0f) {
		return canvas;
	}
	const float left = math::clamp(requested.x, 0.0f, canvas.z - 1.0f);
	const float top = math::clamp(requested.y, 0.0f, canvas.w - 1.0f);
	return {canvas.x + left, canvas.y + top, math::clamp(requested.z, 1.0f, canvas.z - left),
			math::clamp(requested.w, 1.0f, canvas.w - top)};
}

static void renderText(const char *text, int size) {
	if (size > 0) {
		ImGui::PushFont(nullptr, (float)size);
		ImGui::TextUnformatted(text);
		ImGui::PopFont();
	} else {
		ImGui::TextUnformatted(text);
	}
}

void render(scenegraph::ISceneRuntime &runtime, const scenegraph::SceneGraph &graph, SceneThumbnails &thumbnails,
			const math::Vec2f &origin, const math::Vec2f &size) {
	const core::DynamicArray<scenegraph::SceneUICommand> &commands = runtime.hud().ui;
	if (commands.empty()) {
		return;
	}
	thumbnails.beginFrame();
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
				renderText(cmd.id.c_str(), cmd.style);
				ImGui::Separator();
			}
			break;
		case Type::EndWindow:
			ImGui::EndChild();
			visible = true;
			break;
		case Type::Text:
			renderText(cmd.label.c_str(), cmd.style);
			break;
		case Type::Thumbnail: {
			const ImVec2 dimensions(a.x, a.y);
			const video::TexturePtr texture =
				ImGui::IsRectVisible(dimensions) ? thumbnails.get(graph, cmd.nodeId) : nullptr;
			if (texture) {
				ImGui::Image(texture->handle(), dimensions);
			} else {
				ImGui::Dummy(dimensions);
			}
			break;
		}
		case Type::Button:
		case Type::Checkbox:
		case Type::Slider: {
			const core::String label = cmd.label + "###" + cmd.id;
			float value = a.x;
			values.get(cmd.id, value);
			if (cmd.type == Type::Button) {
				if (ImGui::Button(label.c_str(), {a.y, a.z})) {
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
