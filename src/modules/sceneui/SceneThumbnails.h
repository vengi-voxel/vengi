/**
 * @file
 */
#pragma once

#include "core/UUID.h"
#include "core/collection/DynamicMap.h"
#include "video/TexturePool.h"

namespace scenegraph {
class SceneGraph;
}

namespace sceneui {

class SceneThumbnails {
private:
	core::DynamicMap<core::UUID, core::String, 31, core::UUIDHash> _keys;
	video::TexturePool _textures;
	bool _loadedThisFrame = false;

public:
	void beginFrame();
	void clear();
	video::TexturePtr get(const scenegraph::SceneGraph &graph, int nodeId);
};

} // namespace sceneui
