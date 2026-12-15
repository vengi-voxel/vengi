/**
 * @file
 */
#pragma once

#include "math/Vec2f.h"

namespace scenegraph {
class ISceneRuntime;
}

namespace sceneui {

void render(scenegraph::ISceneRuntime &runtime, const math::Vec2f &origin, const math::Vec2f &size);

} // namespace sceneui
