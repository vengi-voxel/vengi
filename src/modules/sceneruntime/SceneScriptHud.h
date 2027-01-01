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
	struct FogOfWar {
		math::Vec3f origin{0.0f};
		math::Vec3f cellSize{1.0f};
		int width = 0;
		int depth = 0;
		int layers = 0;
		core::DynamicArray<uint8_t> visibility;
	};
	FogOfWar fog;
	struct Text {
		math::Vec2f position;
		core::String text;
	};
	struct WorldLine {
		math::Vec3f from;
		math::Vec3f to;
		math::Vec4f color;
	};
	struct WorldPolygon {
		math::Vec3f anchor;
		math::Vec3f toward;
		math::Vec4f color;
		math::Vec2f points[4];
		int count;
	};

	core::DynamicArray<Text> texts;
	core::DynamicArray<WorldLine> worldLines;
	core::DynamicArray<WorldPolygon> worldPolygons;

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
	bool mouseLook = false;
	bool customGameMenu = false;
	bool playing = false;
	bool leaveGame = false;
	bool closeNetwork = false;
	bool pauseSimulation = false;

	void clear() {
		fog.visibility.clear();
		viewport = math::Vec4f(0.0f);
		cameraYaw = DefaultYaw;
		cameraPitch = DefaultPitch;
		cameraOrbitSeconds = 0.0f;
		cameraTarget = cameraFollow = InvalidNodeId;
		cameraKeyboardPan = false;
		mouseLook = customGameMenu = playing = leaveGame = closeNetwork = pauseSimulation = false;
		ui.clear();
		texts.clear();
		worldLines.clear();
		worldPolygons.clear();
	}
};

} // namespace scenegraph
