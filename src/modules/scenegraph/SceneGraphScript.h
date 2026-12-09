/**
 * @file
 */

#pragma once

#include "SceneGraph.h"
#include "commonlua/LUA.h"

namespace scenegraph {

/**
 * @brief Per-SceneGraph Lua runtime supporting optional @c init() and @c tick(dt, now, frame) callbacks.
 *
 * The script source is stored in a Data node under the scene root.
 */
class SceneGraphScript {
private:
	SceneScriptChanges _changes;
	lua::LUA _lua{false, lua::Libraries::None};
	core::String _error;
	bool _loaded = false;
	bool _hasTick = true;
	bool _failed = false;

	bool open();
	bool call(int arguments, int results = 0);

public:
	SceneGraphScript() = default;
	~SceneGraphScript() = default;

	bool tick(SceneGraph &sceneGraph, const SceneGraphNodeBlobData &blob, double deltaSeconds, double nowSeconds,
			  FrameIndex frameIdx);
	void reset();

	const core::String &error() const {
		return _error;
	}

	const SceneScriptChanges &changes() const {
		return _changes;
	}
};

} // namespace scenegraph
