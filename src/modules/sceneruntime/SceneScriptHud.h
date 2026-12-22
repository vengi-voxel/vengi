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
#include "scenegraph/SceneGraphAnimation.h"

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
	struct WorldArrow {
		enum class Style { Arrow, Band, Marker };
		math::Vec3f from;
		math::Vec3f to;
		float length;
		bool anchorTip;
		Style style;
	};

	core::DynamicArray<Text> texts;
	core::DynamicArray<WorldLine> worldLines;
	core::DynamicArray<WorldArrow> worldArrows;

	core::DynamicArray<SceneUICommand> ui;
	math::Vec4f viewport{0.0f};
	static constexpr float DefaultYaw = 0.65f;
	static constexpr float DefaultPitch = 0.87f;
	float cameraYaw = DefaultYaw;
	float cameraPitch = DefaultPitch;
	float cameraOrbitSeconds = 0.0f;
	int cameraTarget = InvalidNodeId;
	int cameraFollow = InvalidNodeId;
	bool cameraKeyboardPan = false;
	bool customGameMenu = false;
	bool leaveGame = false;
	bool closeNetwork = false;
	bool pauseSimulation = false;

	void clear() {
		viewport = math::Vec4f(0.0f);
		cameraYaw = DefaultYaw;
		cameraPitch = DefaultPitch;
		cameraOrbitSeconds = 0.0f;
		cameraTarget = cameraFollow = InvalidNodeId;
		cameraKeyboardPan = false;
		customGameMenu = leaveGame = closeNetwork = pauseSimulation = false;
		ui.clear();
		texts.clear();
		worldLines.clear();
		worldArrows.clear();
	}
};

} // namespace scenegraph
