/**
 * @file
 */

#pragma once

#include "SceneGraph.h"
#include "commonlua/LUA.h"
#include "core/TimeProvider.h"

namespace scenegraph {

struct SceneScriptLuaContext {
	static constexpr const char *TimeoutError = "Scene script exceeded the %d ms time limit";

	lua_State *state;
	SceneGraph &graph;
	SceneScriptChanges &changes;
	const SceneInput *input;
	const FrameIndex frame;
	const uint64_t started;
	const int timeoutMillis;
	double &lastUpdateMillis;
	int remainingInstructions = 0;
	int64_t editVoxels = 0;
	size_t remainingWork = 65536;

	SceneScriptLuaContext(lua_State *luaState, SceneGraph &sceneGraph, SceneScriptChanges &nodeChanges,
						  FrameIndex frameIndex, uint64_t startTime, int limitMillis, double &durationMillis,
						  const SceneInput *inputState)
		: state(luaState), graph(sceneGraph), changes(nodeChanges), input(inputState), frame(frameIndex), started(startTime),
		  timeoutMillis(core_max(1, limitMillis)), lastUpdateMillis(durationMillis) {
		*(SceneScriptLuaContext **)lua_getextraspace(state) = this;
	}

	~SceneScriptLuaContext() {
		lastUpdateMillis = elapsedMillis(started);
		*(SceneScriptLuaContext **)lua_getextraspace(state) = nullptr;
	}

	static SceneScriptLuaContext &get(lua_State *s) {
		return **(SceneScriptLuaContext **)lua_getextraspace(s);
	}

	static double elapsedMillis(uint64_t started) {
		const uint64_t now = core::TimeProvider::highResTime();
		return now >= started ? (now - started) * 1000.0 / core::TimeProvider::highResTimeResolution() : 0.0;
	}

	bool timedOut() const {
		return elapsedMillis(started) >= timeoutMillis;
	}

	void checkDeadline() const {
		if (timedOut()) {
			luaL_error(state, TimeoutError, timeoutMillis);
		}
	}

	bool spendWork(size_t steps = 1) {
		constexpr size_t CheckInterval = 256;
		if (steps > remainingWork ||
			(remainingWork / CheckInterval != (remainingWork - steps) / CheckInterval && timedOut())) {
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
	double _lastUpdateMillis = -1.0;
	bool _loaded = false;
	bool _hasTick = true;
	bool _failed = false;

	bool open();
	bool call(int arguments, int results = 0);
	bool checkDeadline(const SceneScriptLuaContext &context);

public:
	SceneGraphScript() = default;
	~SceneGraphScript() = default;

	bool tick(SceneGraph &sceneGraph, const SceneGraphNodeBlobData &blob, double deltaSeconds, double nowSeconds,
			  FrameIndex frameIdx, int timeoutMillis, const SceneInput *input);
	void reset();

	const core::String &error() const {
		return _error;
	}

	double lastUpdateMillis() const {
		return _lastUpdateMillis;
	}

	const SceneScriptChanges &changes() const {
		return _changes;
	}
};

} // namespace scenegraph
