/**
 * @file
 */

#pragma once

#include "core/String.h"

#ifdef IMGUI_ENABLE_TEST_ENGINE
#include "ui/dearimgui/imgui_test_engine/imgui_te_engine.h"
#include "ui/dearimgui/imgui_test_engine/imgui_te_context.h"
#include "color/RGBA.h"
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_video.h>

template<> inline void ImGuiTestEngineUtil_appendf_auto(ImGuiTextBuffer* buf, color::RGBA v)       { buf->appendf("%i:%i:%i:%i", v.r, v.g, v.b, v.a); }

#endif

namespace ui {

class IMGUIApp;

class Panel {
protected:
	friend class IMGUIApp;
	IMGUIApp *_app;
	core::String _title;
	Panel(IMGUIApp *app, const char *title);

public:
	virtual ~Panel();
#ifdef IMGUI_ENABLE_TEST_ENGINE
	IMGUIApp *app() { return _app; }
	virtual void registerUITests(ImGuiTestEngine *, const char *);
	void unregisterUITests(ImGuiTestEngine *);
	const char *testCategory() const {
		if (_title.contains("###")) {
			return _title.c_str() + _title.find("###") + 3;
		}
		return _title.c_str();
	}

	static SDL_Window *sdlWindowFromImGui(const ImGuiWindow *window);
	SDL_Window *sdlWindow(const char *windowName = nullptr) const;
	static ImVec2 toWindowLocalPos(SDL_Window *window, const ImVec2 &position);

	static bool pushKeyEvent(SDL_Window *window, SDL_Keycode key, bool pressed, SDL_Keymod mod = SDL_KMOD_NONE, bool repeat = false);
	bool pushKeyEvent(SDL_Keycode key, bool pressed, SDL_Keymod mod = SDL_KMOD_NONE, bool repeat = false) const;
	static bool pressKey(ImGuiTestContext *ctx, SDL_Window *window, SDL_Keycode key, SDL_Keymod mod = SDL_KMOD_NONE, int holdYields = 2);
	bool pressKey(ImGuiTestContext *ctx, SDL_Keycode key, SDL_Keymod mod = SDL_KMOD_NONE, int holdYields = 2) const;

	static bool pushTouchEvent(SDL_Window *window, SDL_EventType type, SDL_FingerID finger, const ImVec2 &position, float pressure = 0.0f, SDL_TouchID touchId = 100);
	bool pushTouchEvent(SDL_EventType type, SDL_FingerID finger, const ImVec2 &position, float pressure = 0.0f, SDL_TouchID touchId = 100) const;

	static bool pushPenAxisEvent(SDL_Window *window, const ImVec2 &position, SDL_PenAxis axis, float value, SDL_PenID which = 10);
	bool pushPenAxisEvent(const ImVec2 &position, SDL_PenAxis axis, float value, SDL_PenID which = 10) const;
	static bool pushPenPressureEvent(SDL_Window *window, const ImVec2 &position, float value, SDL_PenID which = 10);
	bool pushPenPressureEvent(const ImVec2 &position, float value, SDL_PenID which = 10) const;
	static bool pushPenEvent(SDL_Window *window, SDL_EventType type, const ImVec2 &position, bool eraser = false, SDL_PenID which = 10);
	bool pushPenEvent(SDL_EventType type, const ImVec2 &position, bool eraser = false, SDL_PenID which = 10) const;
	static bool pushPenButtonEvent(SDL_Window *window, bool pressed, const ImVec2 &position, Uint8 button, SDL_PenID which = 10);
	bool pushPenButtonEvent(bool pressed, const ImVec2 &position, Uint8 button, SDL_PenID which = 10) const;

	static bool pushMouseMotionEvent(SDL_Window *window, const ImVec2 &position, const ImVec2 &rel = {0.0f, 0.0f}, SDL_MouseID which = 0);
	bool pushMouseMotionEvent(const ImVec2 &position, const ImVec2 &rel = {0.0f, 0.0f}, SDL_MouseID which = 0) const;
	static bool pushMouseButtonEvent(SDL_Window *window, Uint8 button, bool pressed, const ImVec2 &position, Uint8 clicks = 1, SDL_MouseID which = 0);
	bool pushMouseButtonEvent(Uint8 button, bool pressed, const ImVec2 &position, Uint8 clicks = 1, SDL_MouseID which = 0) const;
	static bool pushMouseWheelEvent(SDL_Window *window, float x, float y, SDL_MouseID which = 0);
	bool pushMouseWheelEvent(float x, float y, SDL_MouseID which = 0) const;

	static bool changeSlider(ImGuiTestContext *ctx, const char *path, bool left);
	static bool saveFile(ImGuiTestContext *ctx, const char *filename);
	static bool cancelSaveFile(ImGuiTestContext *ctx);
	static bool focusWindow(ImGuiTestContext *ctx, const char *title);
	static ImGuiWindow *findChildWindow(const char *parentName, const char *childName);
	static void dragFromTo(ImGuiTestContext *ctx, const ImVec2 &from, const ImVec2 &to);
	static bool toggleMenuCheckbox(ImGuiTestContext *ctx, const char *menuPath, const char *cvarName);
	static bool ensurePanelVisible(ImGuiTestContext *ctx, const char *menuPath, const char *cvarName, const char *appWindowTitle = "###app");
	/**
	 * @brief Check if a popup window with the given name/id is currently active
	 */
	static bool isPopupOpen(const char *name);
#endif

	/**
	 * @param[in] icon Can be null
	 * @param[in] title Translated title
	 * @param[in] id The imgui id @c ###someid
	 * @return Interned title string (short-lived local use only; do not store as a member)
	 */
	static const core::String &makeTitle(const char *icon, const char *title, const char *id);
	/**
	 * @param[in] title Translated title
	 * @param[in] id The imgui id @c ###someid
	 * @return Interned title string (short-lived local use only; do not store as a member)
	 */
	static const core::String &makeTitle(const char *title, const char *id);
};

#define PANEL_CLASS(name)                                                                                         \
private:                                                                                                               \
	using Super = ui::Panel;                                                                                           \
                                                                                                                       \
public:                                                                                                                \
	name(ui::IMGUIApp *app) : Super(app, #name) {}

} // namespace ui
