/**
 * @file
 */

#include "SceneUI.h"
#include "Leaderboard.h"
#include "SceneNetworkMenu.h"
#include "SceneUIAssets.h"
#include "app/I18N.h"
#include "color/Color.h"
#include "color/ColorUtil.h"
#include "math/Scalar.h"
#include "scenegraph/SceneGraph.h"
#include "sceneruntime/SceneRuntime.h"
#include "sceneruntime/SceneScriptHud.h"
#include "ui/IMGUIEx.h"
#include "video/Camera.h"
#include "voxelrender/RenderUtil.h"

namespace sceneui {

static_assert(lengthof(scenegraph::SceneStyleVars) == ImGuiStyleVar_COUNT);
static_assert(lengthof(scenegraph::SceneStyleColors) == ImGuiCol_COUNT + 1);

math::Vec4f gameClearColor(const scenegraph::SceneGraph &graph) {
	const core::String &value = graph.root().property(scenegraph::PropClearColor);
	color::RGBA rgba;
	return !value.empty() && color::parseColor(value, rgba) ? color::fromRGBA(rgba) : color::Clear();
}

void renderHud(const scenegraph::SceneScriptHud &hud, const video::Camera &camera, const math::Vec4f &canvas) {
	if ((hud.texts.empty() && hud.worldLines.empty() && hud.worldPolygons.empty()) ||
		camera.size().x <= 0 || camera.size().y <= 0) {
		return;
	}
	const math::Vec2f origin(canvas.x, canvas.y);
	const math::Vec2f scale = math::Vec2f(canvas.z, canvas.w) / math::Vec2f(camera.size());
	const ImU32 color = ImGui::GetColorU32(ImGuiCol_Text);
	const ImU32 contrast = ImGui::GetColorU32(ImGuiCol_WindowBg);
	ImDrawList *drawList = ImGui::GetWindowDrawList();
	drawList->PushClipRect({canvas.x, canvas.y}, {canvas.x + canvas.z, canvas.y + canvas.w}, true);
	const auto strokeLines = [&](ImU32 stroke, float width) {
		math::Vec2i previous;
		bool connected = false;
		ImU32 active = stroke;
		for (const scenegraph::SceneScriptHud::WorldLine &line : hud.worldLines) {
			math::Vec2i from, to;
			if (!camera.worldSegmentToScreen(line.from, line.to, from, to)) {
				drawList->PathStroke(active, width);
				connected = false;
				continue;
			}
			if (from == to) {
				continue;
			}
			const math::Vec4f &c = line.color;
			const ImU32 next = width == 2.0f && c.w >= 0.0f ? ImGui::GetColorU32(ImVec4(c.x, c.y, c.z, c.w)) : stroke;
			if (!connected || previous != from || active != next) {
				drawList->PathStroke(active, width);
				active = next;
				const math::Vec2f a = origin + math::Vec2f(from) * scale;
				drawList->PathLineTo({a.x, a.y});
			}
			const math::Vec2f b = origin + math::Vec2f(to) * scale;
			drawList->PathLineTo({b.x, b.y});
			previous = to;
			connected = true;
		}
		drawList->PathStroke(active, width);
	};
	strokeLines(contrast, 4.0f);
	strokeLines(color, 2.0f);
	for (const scenegraph::SceneScriptHud::WorldPolygon &polygon : hud.worldPolygons) {
		math::Vec2i from, to;
		if (!camera.worldSegmentToScreen(polygon.anchor, polygon.toward, from, to) || from == to) {
			continue;
		}
		const float w = (camera.viewProjectionMatrix() * math::Vec4f(polygon.anchor, 1.0f)).w;
		if (w <= 0.000001f) {
			continue;
		}
		const float pixels = 0.5f * canvas.w * math::abs(camera.projectionMatrix()[1][1]) / w;
		const math::Vec2f anchor = origin + math::Vec2f(from) * scale;
		const math::Vec2f axis = math::normalize(math::Vec2f(to - from) * scale) * pixels;
		const math::Vec2f normal(-axis.y, axis.x);
		for (int i = 0; i < polygon.count; ++i) {
			const math::Vec2f point = anchor + axis * polygon.points[i].x + normal * polygon.points[i].y;
			drawList->PathLineTo({point.x, point.y});
		}
		const math::Vec4f &c = polygon.color;
		drawList->PathFillConvex(ImGui::GetColorU32(ImVec4(c.x, c.y, c.z, c.w)));
	}
	for (const scenegraph::SceneScriptHud::Text &label : hud.texts) {
		const math::Vec2f position = origin + label.position;
		drawList->AddText({position.x + 1.0f, position.y + 1.0f}, contrast, label.text.c_str());
		drawList->AddText({position.x, position.y}, color, label.text.c_str());
	}
	drawList->PopClipRect();
}

static void orbitGameCamera(video::Camera &camera, float yaw, float pitch) {
	const math::Vec3f target = camera.target();
	const math::Vec3f offset(math::sin(yaw) * math::cos(pitch), math::sin(pitch), math::cos(yaw) * math::cos(pitch));
	camera.setWorldPosition(target + offset * camera.targetDistance());
	camera.lookAt(target);
}

static math::Vec2f gameCameraAngles(const video::Camera &camera) {
	const math::Vec3f offset = camera.worldPosition() - camera.target();
	return {math::atan(offset.x, offset.z), math::atan(offset.y, math::length(math::Vec2f(offset.x, offset.z)))};
}

bool updateGameCamera(video::Camera &camera, GameCameraState &state, const scenegraph::SceneGraph &graph,
					  scenegraph::FrameIndex frame, const scenegraph::SceneScriptHud &hud, const math::Vec2i &size,
					  double deltaSeconds) {
	const scenegraph::SceneGraph::iterator cameraNode = graph.begin(scenegraph::SceneGraphNodeType::Camera);
	if (cameraNode != graph.end()) {
		camera = voxelrender::toCamera(size, graph, scenegraph::toCameraNode(*cameraNode), frame);
		state.initialized = false;
		camera.update(0.0);
		return false;
	}
	const bool resized = camera.size() != size;
	camera.setSize(size);
	const int target = hud.cameraTarget;
	const bool reframed = !state.initialized || state.target != target || resized;
	if (!state.initialized || hud.cameraOrbitSeconds == 0.0f) {
		state.orbitDuration = state.orbitElapsed = hud.cameraOrbitSeconds;
	} else if (state.target != target || state.orbitDuration == 0.0f) {
		state.orbitDuration = hud.cameraOrbitSeconds;
		state.orbitElapsed = 0.0f;
		state.orbitStart = gameCameraAngles(camera);
		// Choose the shortest arc across the yaw wrap.
		const float delta = state.orbitStart.x - hud.cameraYaw;
		state.orbitStart.x = hud.cameraYaw + math::atan(math::sin(delta), math::cos(delta));
	}
	if (reframed) {
		const scenegraph::SceneGraphNode *node = graph.hasNode(target) ? &graph.node(target) : nullptr;
		const voxel::Region visible = graph.sceneRegion(frame, true);
		const voxel::Region region = node ? graph.sceneRegion(*node, frame) : visible;
		// Zoom can move the camera 1000 units away from a target at the edge of the scene.
		const float span = visible.isValid() ? math::length(math::Vec3f(visible.getDimensionsInVoxels())) : 0.0f;
		voxelrender::configureCamera(camera, region.isValid() ? region : voxel::Region(0, 1),
									 voxelrender::SceneCameraMode::Top, 1024.0f + span);
		float distance = camera.targetDistance() * 1.15f;
		if (region.isValid()) {
			const float radius = 0.5f * math::length(math::Vec3f(region.getDimensionsInVoxels()));
			const float vertical = math::radians(camera.fieldOfView()) * 0.5f;
			const float horizontal = math::atan(math::tan(vertical) * (float)size.x / (float)size.y);
			distance = 1.05f * radius / math::sin(math::min(vertical, horizontal));
			camera.setFarPlane(math::max(camera.farPlane(), distance + radius));
		}
		camera.setTargetDistance(distance);
		state.initialized = true;
		state.target = target;
	}
	if (state.orbitElapsed < state.orbitDuration) {
		state.orbitElapsed += (float)deltaSeconds;
		const float t = math::smoothstep(0.0f, state.orbitDuration, state.orbitElapsed);
		orbitGameCamera(camera, math::mix(state.orbitStart.x, hud.cameraYaw, t),
						math::mix(state.orbitStart.y, hud.cameraPitch, t));
	} else if (reframed) {
		orbitGameCamera(camera, hud.cameraYaw, hud.cameraPitch);
	}
	if (graph.hasNode(hud.cameraFollow)) {
		const math::Vec3f position = graph.transformForFrame(graph.node(hud.cameraFollow), frame).worldTranslation();
		if (!reframed && state.follow == hud.cameraFollow) {
			const math::Vec3f movement = position - state.followPosition;
			camera.setTarget(camera.target() + movement);
			camera.setWorldPosition(camera.worldPosition() + movement);
		}
		state.followPosition = position;
	}
	state.follow = hud.cameraFollow;
	// Preserve depth precision between stacked surfaces at large orbit distances.
	if (!camera.isOrthographic()) {
		camera.setNearPlane(math::max(0.1f, camera.targetDistance() * 0.002f));
	}
	camera.update(0.0);
	return true;
}

void rotateGameCamera(video::Camera &camera, const math::Vec2f &pixels, float rotation) {
	const math::Vec2f angles = gameCameraAngles(camera);
	const float yaw = angles.x + rotation - pixels.x * 0.008f;
	const float pitch = angles.y + pixels.y * 0.006f;
	orbitGameCamera(camera, yaw, pixels.y == 0.0f ? angles.y : math::clamp(pitch, 0.25f, 1.45f));
}

static void panGameCamera(video::Camera &camera, const math::Vec2f &pixels) {
	const math::Vec3f offset = camera.worldPosition() - camera.target();
	const float yaw = math::atan(offset.x, offset.z);
	const math::Vec3f right(math::cos(yaw), 0.0f, -math::sin(yaw));
	const math::Vec3f forward(-math::sin(yaw), 0.0f, -math::cos(yaw));
	camera.setTarget(camera.target() + (right * pixels.x + forward * pixels.y) * camera.worldUnitsPerPixel());
}

void navigateGameCamera(video::Camera &camera, const math::Vec4f &canvas, bool keyboardPan) {
	if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
		return;
	}
	const ImGuiIO &io = ImGui::GetIO();
	if (keyboardPan && !io.WantTextInput && !io.KeyCtrl && !io.KeyAlt && !io.KeySuper &&
		ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) {
		const math::Vec2f direction(ImGui::IsKeyDown(ImGuiKey_D) - ImGui::IsKeyDown(ImGuiKey_A),
									ImGui::IsKeyDown(ImGuiKey_W) - ImGui::IsKeyDown(ImGuiKey_S));
		if (direction != math::Vec2f(0.0f)) {
			const float pixels = (float)camera.size().y * 0.65f * math::min(io.DeltaTime, 0.1f);
			panGameCamera(camera, math::normalize(direction) * pixels);
		}
	}
	if (!ImGui::IsWindowHovered() ||
		!ImGui::IsMouseHoveringRect({canvas.x, canvas.y}, {canvas.x + canvas.z, canvas.y + canvas.w})) {
		return;
	}
	const bool right = ImGui::IsMouseDragging(ImGuiMouseButton_Right, 0.0f);
	if (ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.0f) || (right && io.KeyShift)) {
		panGameCamera(camera, {-io.MouseDelta.x, io.MouseDelta.y});
	} else if (right) {
		rotateGameCamera(camera, {io.MouseDelta.x, io.MouseDelta.y});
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

static void renderText(const char *text, int size, ImFont *font) {
	if (size > 0 || font) {
		ImGui::PushFont(font, (float)size);
		ImGui::TextUnformatted(text);
		ImGui::PopFont();
	} else {
		ImGui::TextUnformatted(text);
	}
}

void render(scenegraph::ISceneRuntime &runtime, const scenegraph::SceneGraph &graph, SceneUIAssets &assets,
			const math::Vec2f &origin, const math::Vec2f &size, SceneNetworkMenu *networkMenu, MetricsSettings *metrics,
			Leaderboard *leaderboard) {
	if (metrics) {
		metrics->visible = false;
	}
	if (networkMenu && runtime.hud().closeNetwork) {
		networkMenu->reset(runtime);
	}
	const core::DynamicArray<scenegraph::SceneUICommand> &commands = runtime.hud().ui;
	scenegraph::SceneScriptInput::Pointer &pointer = runtime.input().uiPointer;
	pointer = {};
	if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) &&
		ImGui::IsMouseHoveringRect({origin.x, origin.y}, {origin.x + size.x, origin.y + size.y})) {
		const ImVec2 pos = ImGui::GetMousePos();
		pointer.position = {pos.x - origin.x, pos.y - origin.y};
		pointer.inside = true;
		constexpr int buttons[] = {ImGuiMouseButton_Left, ImGuiMouseButton_Middle, ImGuiMouseButton_Right};
		for (int i = 0; i < lengthof(buttons); ++i) {
			pointer.down |= (uint32_t)ImGui::IsMouseDown(buttons[i]) << i;
			pointer.pressed |= (uint32_t)ImGui::IsMouseClicked(buttons[i]) << i;
			pointer.released |= (uint32_t)ImGui::IsMouseReleased(buttons[i]) << i;
		}
	}
	if (commands.empty()) {
		return;
	}
	assets.beginFrame(graph);
	using Type = scenegraph::SceneUICommand::Type;
	core::DynamicStringMap<float> &values = runtime.input().uiValues;
	ImGui::PushID("SceneScriptUI");
	ImGui::PushClipRect({origin.x, origin.y}, {origin.x + size.x, origin.y + size.y}, true);
	ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::GetStyleColorVec4(ImGuiCol_WindowBg));
	int window = 0;
	bool visible = true;
	bool windowFont = false;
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
				ImFont *font = assets.font(graph, cmd.nodeId);
				if (cmd.style >= 0) {
					renderText(cmd.id.c_str(), cmd.style, font);
					ImGui::Separator();
				}
				if (cmd.value > 0 || font) {
					ImGui::PushFont(font, (float)cmd.value);
					windowFont = true;
				}
			}
			break;
		case Type::EndWindow:
			if (windowFont) {
				ImGui::PopFont();
				windowFont = false;
			}
			ImGui::EndChild();
			visible = true;
			break;
		case Type::Text:
			renderText(cmd.label.c_str(), cmd.style, assets.font(graph, cmd.nodeId));
			break;
		case Type::MetricsSettings:
			if (metrics) {
				ImGui::Checkbox(_("Share scene name & metrics"), &metrics->enabled);
				if (!cmd.label.empty()) {
					renderText(cmd.label.c_str(), 13, nullptr);
				}
				metrics->visible = true;
			}
			break;
		case Type::PublishScore:
			if (leaderboard) {
				leaderboard->publish(cmd.id, cmd.value);
			}
			break;
		case Type::Leaderboard:
			if (leaderboard) {
				leaderboard->render(cmd.id, cmd.value);
			} else {
				ImGui::TextDisabled("%s", _("Open in Scene Player to view scores."));
			}
			break;
		case Type::NetworkSetup:
			if (networkMenu) {
				networkMenu->renderControls(runtime, cmd.label);
			}
			break;
		case Type::Image: {
			const bool positioned = cmd.value != 0;
			const ImVec2 pos = positioned ? ImVec2(origin.x + a.x, origin.y + a.y) : ImGui::GetCursorScreenPos();
			if (!positioned) {
				ImGui::Dummy({a.z, a.w});
				if (!ImGui::IsItemVisible()) {
					break;
				}
			}
			const video::TexturePtr image = assets.image(graph, cmd.nodeId);
			if (!image) {
				break;
			}
			const ImTextureID textureId = ImGui::toImTextureID(image->handle());
			if (textureId == ImTextureID_Invalid) {
				break;
			}
			const float ratio = a.z * (float)image->height() / (a.w * (float)image->width());
			const float u = 0.5f * math::max(0.0f, 1.0f - ratio);
			const float v = 0.5f * math::max(0.0f, 1.0f - 1.0f / ratio);
			const float x = cmd.label == "contain" ? v * a.z : 0.0f;
			const float y = cmd.label == "contain" ? u * a.w : 0.0f;
			const ImVec2 uv = cmd.label == "cover" ? ImVec2(u, v) : ImVec2(0, 0);
			const bool overlay = cmd.value == 2;
			ImDrawList *draw = overlay ? ImGui::GetForegroundDrawList() : ImGui::GetWindowDrawList();
			if (overlay) {
				draw->PushClipRect({origin.x, origin.y}, {origin.x + size.x, origin.y + size.y}, true);
			}
			draw->AddImage(textureId, {pos.x + x, pos.y + y}, {pos.x + a.z - x, pos.y + a.w - y}, uv,
						   {1.0f - uv.x, 1.0f - uv.y}, IM_COL32(255, 255, 255, cmd.style));
			if (overlay) {
				draw->PopClipRect();
			}
			break;
		}
		case Type::ProgressBar:
			ImGui::ProgressBar(a.x, {a.y, a.z}, cmd.label.c_str());
			break;
		case Type::Thumbnail: {
			const ImVec2 dimensions(a.x, a.y);
			const video::TexturePtr texture =
				ImGui::IsRectVisible(dimensions) ? assets.image(graph, cmd.nodeId) : nullptr;
			if (texture && !cmd.id.empty()) {
				ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0, 0));
				if (ImGui::ImageButton(cmd.id.c_str(), texture->handle(), dimensions)) {
					values.put(cmd.id, 1.0f);
				}
				ImGui::PopStyleVar();
			} else if (texture) {
				ImGui::Image(texture->handle(), dimensions);
			} else {
				ImGui::Dummy(dimensions);
			}
			if (a.z != 0.0f && ImGui::IsItemVisible()) {
				ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
													ImGui::GetColorU32(ImGuiCol_CheckMark), 3.0f, 3.0f);
			}
			if (!cmd.label.empty()) {
				ImGui::SetItemTooltipUnformatted(cmd.label.c_str());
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
