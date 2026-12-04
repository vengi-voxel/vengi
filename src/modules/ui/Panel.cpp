/**
 * @file
 */

#include "Panel.h"
#include "IMGUIApp.h"
#include "core/Log.h"
#include "core/StringCache.h"
#ifdef IMGUI_ENABLE_TEST_ENGINE
#include "FileDialog.h"
#include "core/Assert.h"
#include "core/StringUtil.h"
#include "core/Var.h"
#endif

namespace ui {

Panel::Panel(IMGUIApp *app, const char *title) : _app(app), _title(title) {
	Log::debug("create panel %s", _title.c_str());
	_app->addPanel(this);
}

Panel::~Panel() {
#ifdef IMGUI_ENABLE_TEST_ENGINE
	unregisterUITests(_app->imguiTestEngine());
#endif
	_app->removePanel(this);
}

const core::String &Panel::makeTitle(const char *icon, const char *title, const char *id) {
	static core::StringCache cache(256);
	const char *safeTitle = title != nullptr ? title : "";
	const char *safeId = id != nullptr ? id : "";
	if (icon != nullptr && icon[0] != '\0') {
		return cache.getFormat("%s %s%s", icon, safeTitle, safeId);
	}
	return cache.getFormat("%s%s", safeTitle, safeId);
}

const core::String &Panel::makeTitle(const char *title, const char *id) {
	return makeTitle(nullptr, title, id);
}

#ifdef IMGUI_ENABLE_TEST_ENGINE
SDL_Window *Panel::sdlWindowFromImGui(const ImGuiWindow *window) {
	if (window != nullptr && window->Viewport != nullptr && window->Viewport->PlatformHandle != nullptr) {
		return SDL_GetWindowFromID((SDL_WindowID)(intptr_t)window->Viewport->PlatformHandle);
	}
	return nullptr;
}

SDL_Window *Panel::sdlWindow(const char *windowName) const {
	if (windowName != nullptr) {
		return sdlWindowFromImGui(ImGui::FindWindowByName(windowName));
	}
	ImGuiContext *imguiCtx = ImGui::GetCurrentContext();
	if (imguiCtx != nullptr) {
		SDL_Window *navWindow = sdlWindowFromImGui(imguiCtx->NavWindow);
		if (navWindow != nullptr) {
			return navWindow;
		}
	}
	return (SDL_Window *)_app->windowHandle();
}

ImVec2 Panel::toWindowLocalPos(SDL_Window *window, const ImVec2 &position) {
	if (window != nullptr && (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_ViewportsEnable)) {
		int x = 0;
		int y = 0;
		SDL_GetWindowPosition(window, &x, &y);
		return {position.x - (float)x, position.y - (float)y};
	}
	return position;
}

bool Panel::pushKeyEvent(SDL_Window *window, SDL_Keycode key, bool pressed, SDL_Keymod mod, bool repeat) {
	if (window == nullptr) {
		return false;
	}
	SDL_Event event{};
	event.type = pressed ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
	event.key.windowID = SDL_GetWindowID(window);
	event.key.key = key;
	event.key.scancode = SDL_GetScancodeFromKey(key, nullptr);
	event.key.mod = mod;
	event.key.down = pressed;
	event.key.repeat = repeat;
	return SDL_PushEvent(&event);
}

bool Panel::pushKeyEvent(SDL_Keycode key, bool pressed, SDL_Keymod mod, bool repeat) const {
	return pushKeyEvent(sdlWindow(), key, pressed, mod, repeat);
}

bool Panel::pressKey(ImGuiTestContext *ctx, SDL_Window *window, SDL_Keycode key, SDL_Keymod mod, int holdYields) {
	if (!pushKeyEvent(window, key, true, mod)) {
		return false;
	}
	ctx->Yield(holdYields);
	if (!pushKeyEvent(window, key, false, mod)) {
		return false;
	}
	ctx->Yield();
	return true;
}

bool Panel::pressKey(ImGuiTestContext *ctx, SDL_Keycode key, SDL_Keymod mod, int holdYields) const {
	return pressKey(ctx, sdlWindow(), key, mod, holdYields);
}

bool Panel::pushTouchEvent(SDL_Window *window, SDL_EventType type, SDL_FingerID finger, const ImVec2 &position,
						   float pressure, SDL_TouchID touchId) {
	if (window == nullptr) {
		return false;
	}
	int width = 0;
	int height = 0;
	SDL_GetWindowSize(window, &width, &height);
	if (width <= 0 || height <= 0) {
		return false;
	}
	const ImVec2 local = toWindowLocalPos(window, position);
	SDL_Event event{};
	event.type = type;
	event.tfinger.windowID = SDL_GetWindowID(window);
	event.tfinger.touchID = touchId;
	event.tfinger.fingerID = finger;
	event.tfinger.x = local.x / (float)width;
	event.tfinger.y = local.y / (float)height;
	event.tfinger.pressure = pressure;
	return SDL_PushEvent(&event);
}

bool Panel::pushTouchEvent(SDL_EventType type, SDL_FingerID finger, const ImVec2 &position, float pressure,
						   SDL_TouchID touchId) const {
	return pushTouchEvent(sdlWindow(), type, finger, position, pressure, touchId);
}

bool Panel::pushPenAxisEvent(SDL_Window *window, const ImVec2 &position, SDL_PenAxis axis, float value,
							 SDL_PenID which) {
	if (window == nullptr) {
		return false;
	}
	const ImVec2 local = toWindowLocalPos(window, position);
	SDL_Event event{};
	event.type = SDL_EVENT_PEN_AXIS;
	event.paxis.windowID = SDL_GetWindowID(window);
	event.paxis.which = which;
	event.paxis.axis = axis;
	event.paxis.x = local.x;
	event.paxis.y = local.y;
	event.paxis.value = value;
	return SDL_PushEvent(&event);
}

bool Panel::pushPenAxisEvent(const ImVec2 &position, SDL_PenAxis axis, float value, SDL_PenID which) const {
	return pushPenAxisEvent(sdlWindow(), position, axis, value, which);
}

bool Panel::pushPenPressureEvent(SDL_Window *window, const ImVec2 &position, float value, SDL_PenID which) {
	return pushPenAxisEvent(window, position, SDL_PEN_AXIS_PRESSURE, value, which);
}

bool Panel::pushPenPressureEvent(const ImVec2 &position, float value, SDL_PenID which) const {
	return pushPenPressureEvent(sdlWindow(), position, value, which);
}

bool Panel::pushPenEvent(SDL_Window *window, SDL_EventType type, const ImVec2 &position, bool eraser, SDL_PenID which) {
	if (window == nullptr) {
		return false;
	}
	SDL_Event event{};
	event.type = type;
	const SDL_WindowID windowID = SDL_GetWindowID(window);
	if (type == SDL_EVENT_PEN_PROXIMITY_IN || type == SDL_EVENT_PEN_PROXIMITY_OUT) {
		event.pproximity.windowID = windowID;
		event.pproximity.which = which;
	} else if (type == SDL_EVENT_PEN_MOTION) {
		const ImVec2 local = toWindowLocalPos(window, position);
		event.pmotion.windowID = windowID;
		event.pmotion.which = which;
		event.pmotion.x = local.x;
		event.pmotion.y = local.y;
	} else {
		const ImVec2 local = toWindowLocalPos(window, position);
		event.ptouch.windowID = windowID;
		event.ptouch.which = which;
		event.ptouch.x = local.x;
		event.ptouch.y = local.y;
		event.ptouch.eraser = eraser;
		event.ptouch.down = (type == SDL_EVENT_PEN_DOWN);
	}
	return SDL_PushEvent(&event);
}

bool Panel::pushPenEvent(SDL_EventType type, const ImVec2 &position, bool eraser, SDL_PenID which) const {
	return pushPenEvent(sdlWindow(), type, position, eraser, which);
}

bool Panel::pushPenButtonEvent(SDL_Window *window, bool pressed, const ImVec2 &position, Uint8 button,
							   SDL_PenID which) {
	if (window == nullptr) {
		return false;
	}
	const ImVec2 local = toWindowLocalPos(window, position);
	SDL_Event event{};
	event.type = pressed ? SDL_EVENT_PEN_BUTTON_DOWN : SDL_EVENT_PEN_BUTTON_UP;
	event.pbutton.windowID = SDL_GetWindowID(window);
	event.pbutton.which = which;
	event.pbutton.x = local.x;
	event.pbutton.y = local.y;
	event.pbutton.button = button;
	event.pbutton.down = pressed;
	return SDL_PushEvent(&event);
}

bool Panel::pushPenButtonEvent(bool pressed, const ImVec2 &position, Uint8 button, SDL_PenID which) const {
	return pushPenButtonEvent(sdlWindow(), pressed, position, button, which);
}

bool Panel::pushMouseMotionEvent(SDL_Window *window, const ImVec2 &position, const ImVec2 &rel, SDL_MouseID which) {
	if (window == nullptr) {
		return false;
	}
	const ImVec2 local = toWindowLocalPos(window, position);
	SDL_Event event{};
	event.type = SDL_EVENT_MOUSE_MOTION;
	event.motion.windowID = SDL_GetWindowID(window);
	event.motion.which = which;
	event.motion.x = local.x;
	event.motion.y = local.y;
	event.motion.xrel = rel.x;
	event.motion.yrel = rel.y;
	return SDL_PushEvent(&event);
}

bool Panel::pushMouseMotionEvent(const ImVec2 &position, const ImVec2 &rel, SDL_MouseID which) const {
	return pushMouseMotionEvent(sdlWindow(), position, rel, which);
}

bool Panel::pushMouseButtonEvent(SDL_Window *window, Uint8 button, bool pressed, const ImVec2 &position, Uint8 clicks,
								 SDL_MouseID which) {
	if (window == nullptr) {
		return false;
	}
	const ImVec2 local = toWindowLocalPos(window, position);
	SDL_Event event{};
	event.type = pressed ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
	event.button.windowID = SDL_GetWindowID(window);
	event.button.which = which;
	event.button.button = button;
	event.button.down = pressed;
	event.button.clicks = clicks;
	event.button.x = local.x;
	event.button.y = local.y;
	return SDL_PushEvent(&event);
}

bool Panel::pushMouseButtonEvent(Uint8 button, bool pressed, const ImVec2 &position, Uint8 clicks,
								 SDL_MouseID which) const {
	return pushMouseButtonEvent(sdlWindow(), button, pressed, position, clicks, which);
}

bool Panel::pushMouseWheelEvent(SDL_Window *window, float x, float y, SDL_MouseID which) {
	if (window == nullptr) {
		return false;
	}
	SDL_Event event{};
	event.type = SDL_EVENT_MOUSE_WHEEL;
	event.wheel.windowID = SDL_GetWindowID(window);
	event.wheel.which = which;
	event.wheel.x = x;
	event.wheel.y = y;
	return SDL_PushEvent(&event);
}

bool Panel::pushMouseWheelEvent(float x, float y, SDL_MouseID which) const {
	return pushMouseWheelEvent(sdlWindow(), x, y, which);
}

void Panel::registerUITests(ImGuiTestEngine *, const char *) {
	Log::warn("No tests registered for panel %s", _title.c_str());
}

bool Panel::changeSlider(ImGuiTestContext *ctx, const char *path, bool left) {
	ctx->MouseMove(path);
	ctx->MouseDown();
	ctx->MouseMove(path, left ? ImGuiTestOpFlags_MoveToEdgeL : ImGuiTestOpFlags_MoveToEdgeR);
	ctx->MouseUp();
	return true;
}

bool Panel::isPopupOpen(const char *name) {
	ImGuiWindow *window = ImGui::FindWindowByName(name);
	return window != nullptr && window->Active;
}

bool Panel::saveFile(ImGuiTestContext *ctx, const char *filename) {
	IM_CHECK_RETV(focusWindow(ctx, "Save file"), false);
	// Use ItemInput + KeyCharsReplace instead of ItemInputValue to avoid
	// pressing Enter, which would auto-close the dialog before clicking Save.
	ctx->ItemInput("Filename");
	ctx->KeyCharsReplace(filename);
	ctx->Yield();
	ctx->ItemClick("Save");
	ctx->Yield();

	// Handle overwrite popup if the file already exists
	if (isPopupOpen(FILE_ALREADY_EXISTS_POPUP)) {
		IM_CHECK_RETV(focusWindow(ctx, FILE_ALREADY_EXISTS_POPUP), false);
		ctx->ItemClick("###Yes");
		ctx->Yield();
	}

	// Handle format options popup if it appeared
	if (isPopupOpen(OPTIONS_POPUP)) {
		IM_CHECK_RETV(focusWindow(ctx, OPTIONS_POPUP), false);
		ctx->ItemClick("###Ok");
		ctx->Yield();
	}

	return true;
}

bool Panel::cancelSaveFile(ImGuiTestContext *ctx) {
	IM_CHECK_RETV(focusWindow(ctx, "Save file"), false);
	ctx->ItemClick("###Cancel");
	ctx->Yield();
	return true;
}

bool Panel::focusWindow(ImGuiTestContext *ctx, const char *title) {
	IM_CHECK_SILENT_RETV(title != nullptr, false);
	ImGuiWindow* window = ImGui::FindWindowByName(title);
	if (window == nullptr) {
		ctx->LogError("Error: could not find window with title/id %s", title);
		IM_CHECK_SILENT_RETV(window != nullptr, false);
	}
	ctx->WindowFocus(window->ID);
	ctx->SetRef(window);
	return true;
}

ImGuiWindow *Panel::findChildWindow(const char *parentName, const char *childName) {
	if (parentName == nullptr || childName == nullptr) {
		return nullptr;
	}
	const ImGuiWindow *parent = ImGui::FindWindowByName(parentName);
	if (parent != nullptr) {
		for (ImGuiWindow *child : parent->DC.ChildWindows) {
			if (core::string::contains(child->Name, childName)) {
				return child;
			}
		}
	}
	return nullptr;
}

void Panel::dragFromTo(ImGuiTestContext *ctx, const ImVec2 &from, const ImVec2 &to) {
	ctx->MouseMoveToPos(from);
	ctx->SleepStandard();
	ctx->MouseDown(ImGuiMouseButton_Left);
	ctx->Yield();
	ctx->MouseLiftDragThreshold();
	ctx->MouseMoveToPos(to);
	ctx->SleepStandard();
	ctx->MouseUp(ImGuiMouseButton_Left);
	ctx->Yield();
}

bool Panel::toggleMenuCheckbox(ImGuiTestContext *ctx, const char *menuPath, const char *cvarName) {
	core::VarPtr var = core::getVar(cvarName);
	IM_CHECK_RETV(var, false);
	const bool before = var->boolVal();
	ctx->MenuClick(menuPath);
	ctx->Yield();
	IM_CHECK_RETV(var->boolVal() != before, false);
	ctx->MenuClick(menuPath);
	ctx->Yield();
	IM_CHECK_RETV(var->boolVal() == before, false);
	return true;
}

bool Panel::ensurePanelVisible(ImGuiTestContext *ctx, const char *menuPath, const char *cvarName,
							   const char *appWindowTitle) {
	core::VarPtr var = core::getVar(cvarName);
	IM_CHECK_RETV(var, false);
	if (var->boolVal()) {
		return true;
	}
	IM_CHECK_RETV(focusWindow(ctx, appWindowTitle), false);
	ctx->MenuClick(menuPath);
	ctx->Yield(2);
	IM_CHECK_RETV(var->boolVal(), false);
	return true;
}

void Panel::unregisterUITests(ImGuiTestEngine *engine) {
	if (engine == nullptr) {
		return;
	}
	while (ImGuiTest* test = ImGuiTestEngine_FindTestByName(engine, testCategory(), nullptr)) {
		ImGuiTestEngine_UnregisterTest(engine, test);
	}
}

#endif

} // namespace ui
