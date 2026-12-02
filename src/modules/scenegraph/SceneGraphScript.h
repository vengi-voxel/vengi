/**
 * @file
 */

#pragma once

#include "SceneGraph.h"
#include "commonlua/LUA.h"

namespace scenegraph {

struct SceneScriptLuaContext {
	lua_State *state;
	SceneGraph &graph;
	SceneScriptChanges &changes;
	const FrameIndex frame;
	int64_t editVoxels = 0;
	size_t remainingWork = 65536;

	SceneScriptLuaContext(lua_State *luaState, SceneGraph &sceneGraph, SceneScriptChanges &nodeChanges, FrameIndex frameIndex)
		: state(luaState), graph(sceneGraph), changes(nodeChanges), frame(frameIndex) {
		*(SceneScriptLuaContext **)lua_getextraspace(state) = this;
	}

	~SceneScriptLuaContext() {
		*(SceneScriptLuaContext **)lua_getextraspace(state) = nullptr;
	}

	bool spendWork(size_t steps = 1) {
		if (steps > remainingWork) {
			return false;
		}
		remainingWork -= steps;
		return true;
	}
};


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
