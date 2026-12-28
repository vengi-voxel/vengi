/**
 * @file
 */
#pragma once

#include "core/UUID.h"
#include "core/collection/DynamicMap.h"
#include "scenegraph/SceneGraphNodeBlob.h"
#include "video/TexturePool.h"

struct ImFont;

namespace scenegraph {
class SceneGraph;
}

namespace sceneui {

class SceneUIAssets {
private:
	struct Font {
		scenegraph::SceneGraphNodeBlobData data;
		int nodeId = -1;
		unsigned int fontId = 0;

		ImFont *find() const;
		void clear();
	};
	Font _fonts[8];
	core::DynamicMap<core::UUID, core::String, 31, core::UUIDHash> _keys;
	video::TexturePool _textures;
	bool _loadedThisFrame = false;

public:
	void beginFrame(const scenegraph::SceneGraph &graph);
	void clear();
	ImFont *font(const scenegraph::SceneGraph &graph, int nodeId);
	video::TexturePtr image(const scenegraph::SceneGraph &graph, int nodeId);
};

} // namespace sceneui
