/**
 * @file
 */

#pragma once

#include "core/String.h"
#include "core/collection/DynamicStringMap.h"
#include "core/collection/DynamicSet.h"
#include "math/Ray.h"
#include "math/Vec2f.h"

namespace scenegraph {

class SceneGraphNode;

// One host-owned slot for validated sibling maps.
struct SceneScriptMap {
	enum class State { Idle, Requested, Loading, Ready, Failed };
	State state = State::Idle;
	core::String key;
	const SceneGraphNode *model = nullptr;
};

struct TouchGesture {
	math::Vec2f pan{0.0f};
	float pinch = 1.0f;
	float rotation = 0.0f;

	void move(const math::Vec2f &previous, const math::Vec2f &position, const math::Vec2f &other, float minSpan) {
		pan += (position - previous) * 0.5f;
		const math::Vec2f a = previous - other;
		const math::Vec2f b = position - other;
		const float before = math::length(a);
		const float after = math::length(b);
		if (before > minSpan && after > minSpan) {
			pinch *= after / before;
			rotation += math::atan(a.x * b.y - a.y * b.x, math::dot(a, b));
		}
	}
};

/**
 * Input supplied by a scene host, using keycodes, button IDs and modifier flags matching SDL.
 */
struct SceneScriptInput {
	SceneScriptMap *map = nullptr;
	bool allowHttp = false; // Host permission checked when opening the script.
	struct Touch {
		math::Vec2f position{0.0f};
		math::Vec2f origin{0.0f};
		bool down = false;
		bool released = false;
	};
	static constexpr int MaxTouches = 4;
	Touch touches[MaxTouches];
	TouchGesture gesture;
	core::DynamicSet<uint32_t> keys;
	uint16_t modifiers = 0;
	math::Vec2f mousePosition{0.0f};
	math::Vec2f uiSize{0.0f};
	struct Pointer {
		math::Vec2f position{0.0f};
		uint32_t down = 0;
		uint32_t pressed = 0;
		uint32_t released = 0;
		bool inside = false;
	} uiPointer;
	// Device availability is independent of the last input and survives focus changes.
	bool hasTouch = false;
	bool hasMouse = false;
	bool hasKeyboard = false;
	bool touchMode = false;
	math::Vec2f mouseDelta{0.0f};
	float mouseWheel = 0.0f;
	bool mouseLocked = false;
	bool mouseInViewport = false;
	math::Ray viewportRay{math::Vec3f(0.0f), math::Vec3f(0.0f)};
	bool hasViewportRay = false;
	uint32_t mouseButtons = 0;
	uint32_t mousePressed = 0;
	uint32_t mouseReleased = 0;

	// A render update may have no physics step, or several.
	float fixedMouseWheel = 0.0f;
	uint32_t fixedMousePressed = 0;
	uint32_t fixedMouseReleased = 0;
	core::DynamicStringMap<float> uiValues;

	void clearFixedEdges() {
		fixedMouseWheel = 0.0f;
		fixedMousePressed = 0;
		fixedMouseReleased = 0;
	}

	void clearStep() {
		gesture = {};
		for (Touch &touch : touches) {
			touch.released = false;
		}
		uiValues.clear();
		uiPointer = {};
		clearMouseEdges();
	}

	void clearMouseEdges() {
		mouseWheel = 0.0f;
		mouseDelta = math::Vec2f(0.0f);
		mousePressed = 0;
		mouseReleased = 0;
	}

	void clearMouse() {
		gesture = {};
		for (Touch &touch : touches) {
			touch = {};
		}
		mouseLocked = false;
		mouseInViewport = false;
		hasViewportRay = false;
		mouseButtons = 0;
		clearMouseEdges();
		clearFixedEdges();
	}

	void clearControls() {
		uiPointer = {};
		keys.clear();
		modifiers = 0;
		clearMouse();
	}

	void clear() {
		allowHttp = false;
		touchMode = false;
		uiValues.clear();
		uiSize = math::Vec2f(0.0f);
		clearControls();
	}
};

} // namespace scenegraph
