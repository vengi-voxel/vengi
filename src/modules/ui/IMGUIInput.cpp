/**
 * @file
 */

#include "IMGUIInput.h"
#include "dearimgui/imgui_internal.h"

namespace ui {

static bool canProcessWheelAndMotionTogether(const ImGuiContext &context) {
	const ImGuiIO &io = context.IO;
	const ImGuiWindow *window = context.HoveredWindow;
	if (context.InputEventsQueue.Size < 2 || !window || window->ScrollMax.y <= 0.0f ||
		(window->Flags & ImGuiWindowFlags_NoScrollWithMouse) || context.ActiveId || context.MovingWindow ||
		!context.OpenPopupStack.empty() || io.AppFocusLost || io.KeyCtrl || io.KeyShift ||
		(context.WheelingWindow && context.WheelingWindow != window) ||
		!ImGui::TestKeyOwner(ImGuiKey_MouseWheelY, window->ID)) {
		return false;
	}
	for (bool down : io.MouseDown) {
		if (down) {
			return false;
		}
	}

	bool hasMotion = false;
	float wheelDirection = 0.0f;
	for (const ImGuiInputEvent &event : context.InputEventsQueue) {
		switch (event.Type) {
		case ImGuiInputEventType_MousePos:
			if (event.MousePos.MouseSource != ImGuiMouseSource_Mouse) {
				return false;
			}
			hasMotion = true;
			break;
		case ImGuiInputEventType_MouseWheel:
			if (event.MouseWheel.MouseSource != ImGuiMouseSource_Mouse || event.MouseWheel.WheelX != 0.0f ||
				wheelDirection * event.MouseWheel.WheelY < 0.0f) {
				return false;
			}
			wheelDirection = event.MouseWheel.WheelY;
			break;
		case ImGuiInputEventType_MouseViewport:
			if (event.MouseViewport.HoveredViewportID != window->Viewport->ID) {
				return false;
			}
			break;
		default:
			return false;
		}
	}
	if (!hasMotion || wheelDirection == 0.0f) {
		return false;
	}

	for (const ImGuiInputEvent &event : context.InputEventsQueue) {
		if (event.Type == ImGuiInputEventType_MousePos) {
			ImGuiWindow *hovered = nullptr;
			ImGui::FindHoveredWindowEx({event.MousePos.PosX, event.MousePos.PosY}, true, &hovered, nullptr);
			if (hovered != window) {
				return false;
			}
		}
	}
	return true;
}

void beginImGuiFrame() {
	ImGuiIO &io = ImGui::GetIO();
	const bool trickle = io.ConfigInputTrickleEventQueue;
	// Alternating wheel and motion events otherwise defer each other by a frame.
	if (trickle && canProcessWheelAndMotionTogether(*ImGui::GetCurrentContext())) {
		io.ConfigInputTrickleEventQueue = false;
	}
	ImGui::NewFrame();
	io.ConfigInputTrickleEventQueue = trickle;
}

} // namespace ui
