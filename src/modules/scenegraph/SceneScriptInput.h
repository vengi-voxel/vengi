/**
 * @file
 */

#pragma once

#include "core/collection/DynamicSet.h"

namespace scenegraph {

/**
 * Keyboard state supplied by a scene host for one update, using keycodes and
 * modifier flags matching SDL.
 */
struct SceneScriptInput {
	core::DynamicSet<uint32_t> keys;
	uint16_t modifiers = 0;

	void clear() {
		keys.clear();
		modifiers = 0;
	}
};

} // namespace scenegraph
