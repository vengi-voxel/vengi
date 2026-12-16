/**
 * @file
 */
#pragma once

#include "math/Vec2f.h"
#include "math/Vec4f.h"
#include <SDL3/SDL_events.h>

namespace scenegraph {
struct SceneScriptInput;
}

namespace video {
class Camera;
}

namespace sceneui {

class SceneTouch {
	struct Contact {
		SDL_FingerID id = 0;
		math::Vec2f position{0.0f};
	};
	Contact _contacts[2];
	SDL_TouchID _device = 0;
	SDL_WindowID _window = 0;
	math::Vec2f _pointer{0.0f};
	math::Vec2f _orbit{0.0f};
	float _zoom = 0.0f;
	int _count = 0;
	bool _gesture = false;
	bool _pressed = false;
	bool _released = false;
	bool _canceled = false;

public:
	bool handle(const SDL_TouchFingerEvent &event, const math::Vec4f &canvas, const char *windowName);
	bool collect(scenegraph::SceneScriptInput &input, const video::Camera &camera, const math::Vec4f &canvas);
	void navigate(video::Camera &camera);
	void cancel();
};

} // namespace sceneui
