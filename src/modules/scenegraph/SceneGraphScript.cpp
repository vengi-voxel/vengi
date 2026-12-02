/**
 * @file
 */

#include "SceneGraphScript.h"
#include "SceneGraph.h"
#include "SceneGraphLUA.h"
#include "commonlua/LUAFunctions.h"
#include "core/Log.h"

namespace scenegraph {

static constexpr int MaxSceneScriptInstructions = 1000000;
static constexpr size_t MaxSceneScriptMemoryBytes = 16u * 1024u * 1024u;

static void sceneScriptInstructionHook(lua_State *s, lua_Debug *) {
	luaL_error(s, "Scene script exceeded instruction limit");
}

void SceneGraphScript::reset() {
	_dirtyRegions.clear();
	_error.clear();
	_loadedBlob = nullptr;
	_initialized = false;
	_hasTick = false;
	_failed = false;
	_lua.resetState();
}

bool SceneGraphScript::load(SceneGraph &sceneGraph, const SceneGraphNodeBlobData &blob) {
	reset();
	_loadedBlob = blob.get();

	lua_State *s = _lua.state();
	if (s == nullptr) {
		_error = "Failed to initialize Lua state";
		_failed = true;
		return false;
	}

	_lua.setMemoryLimit(MaxSceneScriptMemoryBytes);
	registerLuaBindings(s);
	clua_mathregister(s);
	clua_imageregister(s);

	luaVoxel_setGlobalData(s, luaVoxel_globalscenegraph(), &sceneGraph);
	luaVoxel_setGlobalData(s, luaVoxel_globaldirtyregions(), &_dirtyRegions);
	lua_pushinteger(s, sceneGraph.activeNode());
	lua_setglobal(s, luaVoxel_globalnodeid());

	// Remove I/O, OS, networking, and command globals for untrusted scene files
	if (luaL_dostring(s, "io = nil os = nil debug = nil dofile = nil loadfile = nil package = nil g_cmd = nil g_http = nil g_io = nil g_sys = nil") != LUA_OK) {
		const char *msg = lua_tostring(s, -1);
		_error = msg != nullptr ? msg : "Failed to configure Lua sandbox";
		lua_pop(s, 1);
		_failed = true;
		Log::error("SceneGraphScript sandbox error: %s", _error.c_str());
		return false;
	}

	if (luaL_loadbuffer(s, (const char *)blob->data(), blob->size(), "scene_script") != LUA_OK) {
		const char *msg = lua_tostring(s, -1);
		_error = msg != nullptr ? msg : "Failed to parse scene script";
		lua_pop(s, 1);
		_failed = true;
		Log::error("SceneGraphScript parse error: %s", _error.c_str());
		return false;
	}

	lua_sethook(s, sceneScriptInstructionHook, LUA_MASKCOUNT, MaxSceneScriptInstructions);
	const int loadErr = lua_pcall(s, 0, 0, 0);
	lua_sethook(s, nullptr, 0, 0);
	if (loadErr != LUA_OK) {
		const char *msg = lua_tostring(s, -1);
		_error = msg != nullptr ? msg : "Failed to execute scene script";
		lua_pop(s, 1);
		_failed = true;
		Log::error("SceneGraphScript load error: %s", _error.c_str());
		return false;
	}

	lua_getglobal(s, "init");
	if (lua_isfunction(s, -1)) {
		lua_sethook(s, sceneScriptInstructionHook, LUA_MASKCOUNT, MaxSceneScriptInstructions);
		const int initErr = lua_pcall(s, 0, 0, 0);
		lua_sethook(s, nullptr, 0, 0);
		if (initErr != LUA_OK) {
			const char *msg = lua_tostring(s, -1);
			_error = msg != nullptr ? msg : "Error in scene script init()";
			lua_pop(s, 1);
			_failed = true;
			Log::error("SceneGraphScript init() error: %s", _error.c_str());
			return false;
		}
	} else {
		lua_pop(s, 1);
	}

	lua_getglobal(s, "tick");
	_hasTick = lua_isfunction(s, -1);
	lua_pop(s, 1);

	_initialized = true;
	lua_gc(s, LUA_GCCOLLECT, 0);
	return true;
}

bool SceneGraphScript::tick(SceneGraph &sceneGraph, double deltaSeconds, double nowSeconds, FrameIndex frameIdx) {
	_dirtyRegions.clear();
	if (!sceneGraph.root().hasBlobData()) {
		reset();
		return false;
	}

	const SceneGraphNodeBlobData &blob = sceneGraph.root().blobData();
	if (blob.get() != _loadedBlob) {
		if (!load(sceneGraph, blob)) {
			return false;
		}
	}

	if (_failed || !_initialized || !_hasTick) {
		return false;
	}

	lua_State *s = _lua.state();
	if (s == nullptr) {
		return false;
	}

	luaVoxel_setGlobalData(s, luaVoxel_globalscenegraph(), &sceneGraph);
	luaVoxel_setGlobalData(s, luaVoxel_globaldirtyregions(), &_dirtyRegions);
	lua_pushinteger(s, sceneGraph.activeNode());
	lua_setglobal(s, luaVoxel_globalnodeid());

	lua_getglobal(s, "tick");
	if (!lua_isfunction(s, -1)) {
		lua_pop(s, 1);
		_hasTick = false;
		return false;
	}

	lua_pushnumber(s, deltaSeconds);
	lua_pushnumber(s, nowSeconds);
	lua_pushinteger(s, (lua_Integer)frameIdx);

	lua_sethook(s, sceneScriptInstructionHook, LUA_MASKCOUNT, MaxSceneScriptInstructions);
	const int tickErr = lua_pcall(s, 3, 0, 0);
	lua_sethook(s, nullptr, 0, 0);
	if (tickErr != LUA_OK) {
		const char *msg = lua_tostring(s, -1);
		_error = msg != nullptr ? msg : "Error in scene script tick()";
		lua_pop(s, 1);
		_failed = true;
		Log::error("SceneGraphScript tick() error: %s", _error.c_str());
		return false;
	}

	lua_gc(s, LUA_GCCOLLECT, 0);
	return true;
}

} // namespace scenegraph
