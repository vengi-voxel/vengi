/**
 * @file
 */
#pragma once

#include "math/Vec2f.h"
#include "math/Vec2i.h"
#include "math/Vec3f.h"
#include "math/Vec4f.h"
#include "scenegraph/SceneGraphAnimation.h"

namespace scenegraph {
class ISceneRuntime;
class SceneGraph;
struct SceneScriptHud;
}

namespace video {
class Camera;
}

namespace sceneui {

class SceneUIAssets;
class SceneNetworkMenu;
class Leaderboard;

struct MetricsSettings {
	bool enabled = true;
	bool visible = false;
};

struct GameCameraState {
	bool initialized = false;
	int target = InvalidNodeId;
	int follow = InvalidNodeId;
	math::Vec3f followPosition{0.0f};
	math::Vec2f orbitStart{0.0f};
	float orbitDuration = 0.0f;
	float orbitElapsed = 0.0f;
};

/** Returns whether the camera can be navigated by the player. */
bool updateGameCamera(video::Camera &camera, GameCameraState &state, const scenegraph::SceneGraph &graph,
					  scenegraph::FrameIndex frame, const scenegraph::SceneScriptHud &hud, const math::Vec2i &size,
					  double deltaSeconds = 0.0);
void navigateGameCamera(video::Camera &camera, const math::Vec4f &canvas, bool keyboardPan = false);
void rotateGameCamera(video::Camera &camera, const math::Vec2f &pixels, float rotation = 0.0f);
math::Vec4f gameClearColor(const scenegraph::SceneGraph &graph);
math::Vec4f gameViewport(const scenegraph::ISceneRuntime &runtime, const math::Vec4f &canvas);
void renderHud(const scenegraph::SceneScriptHud &hud, const video::Camera &camera, const math::Vec4f &canvas);
void render(scenegraph::ISceneRuntime &runtime, const scenegraph::SceneGraph &graph, SceneUIAssets &assets,
			const math::Vec2f &origin, const math::Vec2f &size, SceneNetworkMenu *networkMenu = nullptr,
			MetricsSettings *metrics = nullptr, Leaderboard *leaderboard = nullptr);

} // namespace sceneui
