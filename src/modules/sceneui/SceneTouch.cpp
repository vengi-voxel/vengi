/**
 * @file
 */
#include "SceneTouch.h"
#include "SceneUI.h"
#include "math/Scalar.h"
#include "sceneruntime/SceneScriptInput.h"
#include "ui/IMGUIEx.h"
#include "ui/dearimgui/imgui_internal.h"
#include "video/Camera.h"
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_timer.h>
#include <SDL3/SDL_touch.h>
#include <SDL3/SDL_video.h>

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#endif

namespace sceneui {

#ifdef __EMSCRIPTEN__
// SDL registers a default mouse and keyboard even in touch-only browsers.
EM_JS(int, webInputDevices, (), {
	const canvas = Module["canvas"];
	if (!canvas.vengiPointers) {
		canvas.vengiPointers = matchMedia("(any-pointer: fine)");
		canvas.addEventListener("pointerdown", e => {
			if (e.pointerType === "mouse" && !canvas.vengiPointers.matches) canvas.vengiMouse = true;
		});
		window.addEventListener("keydown", e => {
			if (e.isTrusted && e.code && e.code !== "Unidentified" && !e.isComposing &&
				e.target instanceof Element && !e.target.matches("input,textarea,[contenteditable]")) {
				canvas.vengiKeys = true;
			}
		});
	}
	const touch = navigator.maxTouchPoints > 0;
	return (touch ? 1 : 0) | (canvas.vengiPointers.matches || canvas.vengiMouse ? 2 : 0) |
		   (!touch || canvas.vengiKeys ? 4 : 0);
});
#else
static bool hasTouchScreen() {
	int count = 0;
	SDL_TouchID *devices = SDL_GetTouchDevices(&count);
	bool direct = false;
	for (int i = 0; i < count; ++i) {
		if (devices[i] != SDL_MOUSE_TOUCHID && devices[i] != SDL_PEN_TOUCHID &&
			SDL_GetTouchDeviceType(devices[i]) == SDL_TOUCH_DEVICE_DIRECT) {
			direct = true;
			break;
		}
	}
	SDL_free(devices);
	return direct;
}
#endif

static bool contains(const math::Vec4f &canvas, const math::Vec2f &point) {
	return point.x >= canvas.x && point.x < canvas.x + canvas.z &&
		   point.y >= canvas.y && point.y < canvas.y + canvas.w;
}

bool SceneTouch::handle(const SDL_TouchFingerEvent &event, const math::Vec4f &canvas, const char *windowName) {
	if (event.touchID == SDL_PEN_TOUCHID || event.touchID == SDL_MOUSE_TOUCHID) {
		return false;
	}
	const SDL_TouchDeviceType type = SDL_GetTouchDeviceType(event.touchID);
	if (type == SDL_TOUCH_DEVICE_INDIRECT_ABSOLUTE || type == SDL_TOUCH_DEVICE_INDIRECT_RELATIVE) {
		return false;
	}
	if (_count && (_device != event.touchID || _window != event.windowID)) {
		return false;
	}
	SDL_Window *window = SDL_GetWindowFromID(event.windowID);
	int width, height;
	if (!window || !SDL_GetWindowSize(window, &width, &height)) {
		return false;
	}
	math::Vec2f position(event.x * width, event.y * height);
	if (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_ViewportsEnable) {
		int x, y;
		if (SDL_GetWindowPosition(window, &x, &y)) {
			position += math::Vec2f(x, y);
		}
	}
	int index = 0;
	while (index < MaxTouches && (!_contacts[index].down || _ids[index] != event.fingerID)) {
		++index;
	}
	if (event.type == SDL_EVENT_FINGER_DOWN) {
		if (index < MaxTouches || _count == MaxTouches) {
			return true;
		}
		if (_count == 0) {
			if (!windowName || !contains(canvas, position) || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)) {
				return false;
			}
			// A menu tap selects touch controls even when ImGui owns the contact.
			_menuTouch = true;
			ImGuiWindow *hovered = nullptr;
			ImGuiWindow *underMoving = nullptr;
			ImGui::FindHoveredWindowEx({position.x, position.y}, true, &hovered, &underMoving);
			if (!hovered || hovered != ImGui::FindWindowByName(windowName)) {
				return false;
			}
			_device = event.touchID;
			_window = event.windowID;
			_pointer = position;
			_pressed = true;
			_gesture = false;
		} else if (_count == 1) {
			_gesture = true;
			_canceled = true;
			_pressed = false;
		}
		// Keep the other finger in its original slot when one finger lifts.
		index = 0;
		while (_contacts[index].down) {
			++index;
		}
		_ids[index] = event.fingerID;
		_contacts[index] = {position, position, true, false};
		++_count;
		return true;
	}
	if (index == MaxTouches) {
		return _count > 0;
	}
	if (event.type == SDL_EVENT_FINGER_CANCELED) {
		cancel();
	} else if (event.type == SDL_EVENT_FINGER_UP) {
		_pointer = position;
		_released = !_gesture && contains(canvas, position);
		_canceled = _canceled || (!_gesture && !_released);
		_contacts[index].position = position;
		_contacts[index].down = false;
		_contacts[index].released = true;
		--_count;
	} else if (event.type == SDL_EVENT_FINGER_MOTION) {
		math::Vec2f &previous = _contacts[index].position;
		if (_count == 2 && _contacts[0].down && _contacts[1].down) {
			const math::Vec2f other = _contacts[1 - index].position;
			const float before = math::length(previous - other);
			const float after = math::length(position - other);
			if (before > 1.0f && after > 1.0f) {
				_zoom += math::log(after / before) * 9.0f;
			}
			_orbit += (position - previous) * 0.5f;
		} else if (!_gesture) {
			_pointer = position;
			if (!contains(canvas, position)) {
				_gesture = true;
				_canceled = true;
			}
		}
		previous = position;
	}
	return true;
}

bool SceneTouch::collect(scenegraph::SceneScriptInput &input, const video::Camera &camera,
						 const math::Vec4f &canvas) {
#ifdef __EMSCRIPTEN__
	const int devices = webInputDevices();
	input.hasTouch = (devices & 1) != 0;
	input.hasMouse = (devices & 2) != 0;
	input.hasKeyboard = (devices & 4) != 0;
#else
	// SDL allocates the list and has no dedicated touch hotplug event.
	const uint64_t now = SDL_GetTicks();
	if (now >= _nextTouchCheck) {
		input.hasTouch = hasTouchScreen();
		_nextTouchCheck = now + 1000;
	}
	input.hasMouse = SDL_HasMouse();
#ifdef __ANDROID__
	// SDL does not enumerate physical keyboards on Android.
	input.hasKeyboard = input.hasKeyboard || (!ImGui::GetIO().WantTextInput && !input.keys.empty());
#else
	input.hasKeyboard = SDL_HasKeyboard();
#endif
#endif
	if (_menuTouch || _count || _pressed) {
		input.hasTouch = true;
	}
	const math::Vec2f offset(canvas.x, canvas.y);
	bool lifted = false;
	for (int i = 0; i < MaxTouches; ++i) {
		lifted |= _contacts[i].released;
		input.touches[i] = _contacts[i];
		input.touches[i].position -= offset;
		input.touches[i].origin -= offset;
		_contacts[i].released = false;
	}
	if (!input.keys.empty() || (ImGui::GetIO().MouseSource == ImGuiMouseSource_Mouse && ImGui::IsAnyMouseDown())) {
		input.touchMode = false;
	} else if (_menuTouch || _pressed || _count) {
		input.touchMode = true;
	}
	_menuTouch = false;
	if (!_count && !_pressed && !_released && !_canceled && !lifted) {
		return false;
	}
	const uint32_t left = SDL_BUTTON_MASK(SDL_BUTTON_LEFT);
	input.mouseInViewport = !_gesture && !_canceled && contains(canvas, _pointer);
	input.hasViewportRay = input.mouseInViewport && camera.mouseRay(canvas, _pointer, input.viewportRay);
	input.mousePosition = _pointer - offset;
	input.mouseButtons = input.mouseInViewport && _count > 0 ? left : 0;
	input.mousePressed |= input.mouseInViewport && _pressed ? left : 0;
	input.mouseReleased |= input.mouseInViewport && _released ? left : 0;
	if (_canceled) {
		input.mousePressed |= SDL_BUTTON_MASK(SDL_BUTTON_RIGHT);
	}
	_pressed = _released = _canceled = false;
	return true;
}

void SceneTouch::navigate(video::Camera &camera) {
	if (_orbit != math::Vec2f(0.0f)) {
		rotateGameCamera(camera, _orbit);
	}
	if (_zoom != 0.0f) {
		camera.zoom(-_zoom);
	}
	_orbit = math::Vec2f(0.0f);
	_zoom = 0.0f;
}

void SceneTouch::cancel() {
	for (scenegraph::SceneScriptInput::Touch &contact : _contacts) {
		contact = {};
	}
	_canceled = _count > 0 || _pressed || _released;
	_count = 0;
	_menuTouch = _pressed = _released = false;
	_gesture = true;
	_orbit = math::Vec2f(0.0f);
	_zoom = 0.0f;
}

} // namespace sceneui
