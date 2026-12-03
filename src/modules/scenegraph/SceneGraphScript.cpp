/**
 * @file
 */

#include "SceneGraphScript.h"
#include "SceneGraphLUA.h"
#include "core/Log.h"

namespace scenegraph {

namespace {

constexpr int MaxInstructions = 1000000;
constexpr int HookInterval = 1000;
constexpr size_t MaxMemoryBytes = 16u * 1024u * 1024u;

void checkLimits(lua_State *s, lua_Debug *) {
	SceneScriptLuaContext &ctx = SceneScriptLuaContext::get(s);
	ctx.checkDeadline();
	ctx.remainingInstructions -= HookInterval;
	if (ctx.remainingInstructions <= 0) {
		luaL_error(s, "Scene script exceeded instruction limit");
	}
}

int invokeCallback(lua_State *s, const char *name) {
	const int arguments = lua_gettop(s);
	lua_getglobal(s, name);
	const bool present = lua_isfunction(s, -1);
	if (present) {
		lua_insert(s, 1);
		lua_call(s, arguments, 0);
	}
	lua_pushboolean(s, present);
	return 1;
}

void registerEnvironment(lua_State *s) {
	luaL_requiref(s, LUA_GNAME, luaopen_base, 0);

	// Keep the runtime independent of the generator's filesystem and command bindings.
	const char *base[] = {"assert", "error", "ipairs", "next", "pairs", "select", "tonumber", "tostring", "type"};
	lua_newtable(s);
	for (const char *name : base) {
		lua_getfield(s, -2, name);
		lua_setfield(s, -2, name);
	}
	lua_pushvalue(s, -1);
	lua_setfield(s, -2, LUA_GNAME);
	lua_rawseti(s, LUA_REGISTRYINDEX, LUA_RIDX_GLOBALS);
	lua_pop(s, 1);

	const luaL_Reg libraries[] = {{LUA_TABLIBNAME, luaopen_table}, {LUA_STRLIBNAME, luaopen_string},
								 {LUA_MATHLIBNAME, luaopen_math}, {LUA_UTF8LIBNAME, luaopen_utf8}};
	for (const luaL_Reg &library : libraries) {
		luaL_requiref(s, library.name, library.func, 1);
		lua_pop(s, 1);
	}

	registerSceneScriptLuaBindings(s);
}

} // namespace

void SceneGraphScript::reset() {
	_lua.shutdown();
	_changes.clear();
	_error.clear();
	_lastUpdateMillis = -1.0;
	_loaded = false;
	_hasTick = true;
	_failed = false;
}

bool SceneGraphScript::call(int arguments, int results) {
	lua_State *s = _lua.state();
	SceneScriptLuaContext &ctx = SceneScriptLuaContext::get(s);
	if (!checkDeadline(ctx)) {
		lua_settop(s, 0);
		return false;
	}
	ctx.remainingInstructions = MaxInstructions;
	lua_sethook(s, checkLimits, LUA_MASKCOUNT, HookInterval);
	const int result = lua_pcall(s, arguments, results, 0);
	lua_sethook(s, nullptr, 0, 0);
	if (result == LUA_OK) {
		if (checkDeadline(ctx)) {
			return true;
		}
		lua_pop(s, results);
		return false;
	}
	const char *message = lua_type(s, -1) == LUA_TSTRING ? lua_tostring(s, -1) : nullptr;
	_error = message ? message : "Scene script error";
	lua_pop(s, 1);
	_failed = true;
	Log::error("Scene script: %s", _error.c_str());
	return false;
}

bool SceneGraphScript::checkDeadline(const SceneScriptLuaContext &context) {
	if (!context.timedOut()) {
		return true;
	}
	_error = core::String::format(SceneScriptLuaContext::TimeoutError, context.timeoutMillis);
	_failed = true;
	Log::error("Scene script: %s", _error.c_str());
	return false;
}

bool SceneGraphScript::open() {
	_lua.setMemoryLimit(MaxMemoryBytes);
	if (!_lua.resetState()) {
		_error = "Failed to initialize scene Lua state";
		_failed = true;
		return false;
	}

	lua_State *s = _lua.state();
	registerEnvironment(s);
	return true;
}

bool SceneGraphScript::tick(SceneGraph &sceneGraph, const SceneGraphNodeBlobData &blob, double deltaSeconds,
							double nowSeconds, FrameIndex frameIdx, int timeoutMillis, const SceneInput *input) {
	_changes.clear();
	if (_failed || (_loaded && !_hasTick)) {
		return false;
	}
	const uint64_t started = core::TimeProvider::highResTime();
	if (!_loaded && !open()) {
		_lastUpdateMillis = SceneScriptLuaContext::elapsedMillis(started);
		return false;
	}

	lua_State *s = _lua.state();
	luaVoxel_setSceneGraph(s, sceneGraph);
	SceneScriptLuaContext ctx(s, sceneGraph, _changes, frameIdx, started, timeoutMillis, _lastUpdateMillis, input);
	if (!checkDeadline(ctx)) {
		return false;
	}
	if (!_loaded) {
		_loaded = true;
		if (luaL_loadbufferx(s, (const char *)blob->data(), blob->size(), "scene_script", "t") != LUA_OK) {
			const char *message = lua_tostring(s, -1);
			_error = message ? message : "Failed to parse scene script";
			lua_pop(s, 1);
			_failed = true;
			return false;
		}
		if (!call(0)) {
			return false;
		}
		lua_pushcfunction(s, [](lua_State *state) { return invokeCallback(state, "init"); });
		if (!call(0)) {
			return false;
		}
	}
	lua_pushcfunction(s, [](lua_State *state) { return invokeCallback(state, "tick"); });
	lua_pushnumber(s, deltaSeconds);
	lua_pushnumber(s, nowSeconds);
	lua_pushinteger(s, frameIdx);
	if (!call(3, 1)) {
		return false;
	}
	_hasTick = lua_toboolean(s, -1);
	lua_pop(s, 1);
	return _hasTick;
}

} // namespace scenegraph
