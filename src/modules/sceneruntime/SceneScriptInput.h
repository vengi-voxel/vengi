/**
 * @file
 */

#pragma once

#include "core/collection/DynamicSet.h"
#include "math/Ray.h"
#include "math/Vec2f.h"

namespace scenegraph {

/**
 * Input supplied by a scene host, using keycodes, button IDs and modifier flags matching SDL.
 */
struct SceneScriptInput {
	core::DynamicSet<uint32_t> keys;
	uint16_t modifiers = 0;
	math::Vec2f mousePosition{0.0f};
	bool mouseInViewport = false;
	math::Ray viewportRay{math::Vec3f(0.0f), math::Vec3f(0.0f)};
	bool hasViewportRay = false;
	uint32_t mouseButtons = 0;
	uint32_t mousePressed = 0;
	uint32_t mouseReleased = 0;

	void clearMouseEdges() {
		mousePressed = 0;
		mouseReleased = 0;
	}

	void clearMouse() {
		mouseInViewport = false;
		hasViewportRay = false;
		mouseButtons = 0;
		clearMouseEdges();
	}

	void clear() {
		keys.clear();
		modifiers = 0;
		clearMouse();
	}
};

} // namespace scenegraph
