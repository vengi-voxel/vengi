/**
 * @file
 */
#pragma once

#include "math/Vec2f.h"
#include "math/Vec4f.h"

namespace scenegraph {
class ISceneRuntime;
class SceneGraph;
}

namespace video {
class Camera;
}

namespace sceneui {

class SceneThumbnails;

void orientGameCamera(video::Camera &camera);
void navigateGameCamera(video::Camera &camera, const math::Vec4f &canvas);
math::Vec4f gameViewport(const scenegraph::ISceneRuntime &runtime, const math::Vec4f &canvas);
void render(scenegraph::ISceneRuntime &runtime, const scenegraph::SceneGraph &graph, SceneThumbnails &thumbnails,
			const math::Vec2f &origin, const math::Vec2f &size);

} // namespace sceneui
