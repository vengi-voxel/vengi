/**
 * @file
 */
#pragma once

#include "math/Vec4f.h"
#include "sceneruntime/SceneScriptInput.h"
#include "video/TouchGesture.h"
#include <SDL3/SDL_events.h>

namespace video {
class Camera;
}

namespace sceneui {

class SceneTouch {
	static constexpr int MaxTouches = scenegraph::SceneScriptInput::MaxTouches;
	SDL_FingerID _ids[MaxTouches]{};
	scenegraph::SceneScriptInput::Touch _contacts[MaxTouches];
	SDL_TouchID _device = 0;
	SDL_WindowID _window = 0;
	math::Vec2f _pointer{0.0f};
	video::TouchGesture _motion;
	int _count = 0;
#ifndef __EMSCRIPTEN__
	uint64_t _nextTouchCheck = 0;
#endif
	bool _menuTouch = false;
	bool _gesture = false;
	bool _pressed = false;
	bool _released = false;
	bool _canceled = false;

public:
	bool handle(const SDL_TouchFingerEvent &event, const math::Vec4f &canvas, const char *windowName);
	bool collect(scenegraph::SceneScriptInput &input, const video::Camera &camera, const math::Vec4f &canvas);
	static void navigate(video::Camera &camera, const video::TouchGesture &gesture);
	void cancel();
};

} // namespace sceneui
