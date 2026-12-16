/**
 * @file
 */

#pragma once

#include "SceneScriptUI.h"
#include "core/String.h"
#include "core/collection/DynamicArray.h"
#include "math/Vec2f.h"
#include "math/Vec3f.h"
#include "math/Vec4f.h"

namespace scenegraph {

/** Viewport overlay from the latest scene script step. */
struct SceneScriptHud {
	struct Text {
		math::Vec2f position;
		core::String text;
	};
	struct WorldLine {
		math::Vec3f from;
		math::Vec3f to;
	};

	core::DynamicArray<Text> texts;
	core::DynamicArray<WorldLine> worldLines;

	core::DynamicArray<SceneUICommand> ui;
	math::Vec4f viewport{0.0f};

	void clear() {
		viewport = math::Vec4f(0.0f);
		ui.clear();
		texts.clear();
		worldLines.clear();
	}
};

} // namespace scenegraph
