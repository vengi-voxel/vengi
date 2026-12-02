/**
 * @file
 */

#include "SceneGraphScript.h"
#include "commonlua/LUAFunctions.h"
#include "core/Log.h"
#include "palette/Palette.h"
#include "voxel/RawVolume.h"
#include <limits.h>

namespace scenegraph {

namespace {

constexpr int MaxInstructions = 1000000;
constexpr size_t MaxMemoryBytes = 16u * 1024u * 1024u;
constexpr int64_t MaxEditVoxels = 1024 * 1024;
constexpr size_t MaxChangedNodes = 32;
constexpr const char *NodeMeta = "SceneScriptNode";
constexpr const char *VolumeMeta = "SceneScriptVolume";
constexpr const char *PaletteMeta = "SceneScriptPalette";

struct ScriptContext {
	lua_State *state;
	SceneGraph &graph;
	SceneScriptChanges &changes;
	int64_t editVoxels = 0;

	ScriptContext(lua_State *luaState, SceneGraph &sceneGraph, SceneScriptChanges &nodeChanges)
		: state(luaState), graph(sceneGraph), changes(nodeChanges) {
		*(ScriptContext **)lua_getextraspace(state) = this;
	}

	~ScriptContext() {
		*(ScriptContext **)lua_getextraspace(state) = nullptr;
	}
};

ScriptContext &context(lua_State *s) {
	return **(ScriptContext **)lua_getextraspace(s);
}

int checkedInt(lua_State *s, int arg, lua_Integer min, lua_Integer max) {
	const lua_Integer value = luaL_checkinteger(s, arg);
	luaL_argcheck(s, value >= min && value <= max, arg, "integer is out of range");
	return (int)value;
}

SceneScriptNodeChanges &changesFor(lua_State *s, int id) {
	auto &changes = context(s).changes;
	auto entry = changes.find(id);
	if (entry == changes.end()) {
		if (changes.size() >= MaxChangedNodes) {
			luaL_error(s, "Scene script changed too many nodes in one update");
		}
		changes.emplace(id, {});
		entry = changes.find(id);
	}
	return entry->value;
}

int pushHandle(lua_State *s, int id, const char *meta) {
	return clua_pushudata(s, id, meta);
}

SceneGraphNode &getNode(lua_State *s, const char *meta) {
	const int id = *(int *)luaL_checkudata(s, 1, meta);
	SceneGraph &graph = context(s).graph;
	if (!graph.hasNode(id) || !graph.node(id).isModelNode() || !graph.node(id).volume()) {
		luaL_error(s, "Model node no longer exists");
	}
	return graph.node(id);
}

int getModel(lua_State *s) {
	const SceneGraph &graph = context(s).graph;
	const int id = lua_isnoneornil(s, 1) ? graph.activeNode() : checkedInt(s, 1, 0, INT_MAX);
	if (!graph.hasNode(id) || !graph.node(id).isModelNode()) {
		return luaL_error(s, "No model node with id %i", id);
	}
	return pushHandle(s, id, NodeMeta);
}

int modelIds(lua_State *s) {
	lua_newtable(s);
	lua_Integer i = 1;
	for (auto node = context(s).graph.beginModel(); node != context(s).graph.end(); ++node) {
		lua_pushinteger(s, (*node).id());
		lua_rawseti(s, -2, i++);
	}
	return 1;
}

int nodeName(lua_State *s) {
	lua_pushstring(s, getNode(s, NodeMeta).name().c_str());
	return 1;
}

int nodeId(lua_State *s) {
	lua_pushinteger(s, getNode(s, NodeMeta).id());
	return 1;
}

int nodeVolume(lua_State *s) {
	return pushHandle(s, getNode(s, NodeMeta).id(), VolumeMeta);
}

int nodePalette(lua_State *s) {
	return pushHandle(s, getNode(s, NodeMeta).id(), PaletteMeta);
}

int nodeProperty(lua_State *s) {
	const auto &value = getNode(s, NodeMeta).property(luaL_checkstring(s, 2));
	lua_pushlstring(s, value.c_str(), value.size());
	return 1;
}

int setNodeProperty(lua_State *s) {
	SceneGraphNode &node = getNode(s, NodeMeta);
	size_t keySize, valueSize;
	const char *key = luaL_checklstring(s, 2, &keySize);
	const char *value = luaL_checklstring(s, 3, &valueSize);
	luaL_argcheck(s, keySize > 0 && keySize < UINT16_MAX, 2, "invalid property key length");
	luaL_argcheck(s, valueSize < UINT16_MAX, 3, "invalid property value length");
	const bool exists = node.properties().hasKey(core::String(key, keySize));
	if (!exists && node.properties().size() >= UINT16_MAX) {
		return luaL_error(s, "Node has too many properties");
	}
	const bool changed = !exists || node.property(core::String(key, keySize)) != core::String(value, valueSize);
	if (changed) {
		auto &changes = changesFor(s, node.id());
		changes.properties |= node.setProperty(core::String(key, keySize), core::String(value, valueSize));
	}
	lua_pushboolean(s, changed);
	return 1;
}

math::Vec3i position(lua_State *s) {
	return {checkedInt(s, 2, INT_MIN, INT_MAX), checkedInt(s, 3, INT_MIN, INT_MAX),
			checkedInt(s, 4, INT_MIN, INT_MAX)};
}

int volumeVoxel(lua_State *s) {
	const auto &voxel = getNode(s, VolumeMeta).volume()->voxel(position(s));
	lua_pushinteger(s, voxel::isAir(voxel.getMaterial()) ? -1 : voxel.getColor());
	return 1;
}

int setVolumeVoxel(lua_State *s) {
	SceneGraphNode &node = getNode(s, VolumeMeta);
	const math::Vec3i pos = position(s);
	const int color = lua_isnoneornil(s, 5) ? 1 : checkedInt(s, 5, -1, palette::PaletteMaxColors - 1);
	const int normal = lua_isnoneornil(s, 6) ? NO_NORMAL : checkedInt(s, 6, 0, UINT8_MAX);
	voxel::RawVolume &volume = *node.volume();
	const voxel::Voxel voxel = color < 0 ? voxel::Voxel() : voxel::createVoxel(node.palette(), color, normal);
	if (!volume.region().containsPoint(pos) || volume.voxel(pos) == voxel) {
		lua_pushboolean(s, false);
		return 1;
	}

	ScriptContext &ctx = context(s);
	auto &changes = changesFor(s, node.id());
	voxel::Region region = changes.volume;
	region.accumulate(pos);
	const int64_t previous = changes.volume.isValid() ? changes.volume.voxels() : 0;
	if (region.voxels() > MaxEditVoxels - (ctx.editVoxels - previous)) {
		return luaL_error(s, "Scene script voxel edits span too large a region in one update");
	}
	const bool changed = volume.setVoxel(pos, voxel);
	if (changed) {
		ctx.editVoxels += region.voxels() - previous;
		changes.volume = region;
	}
	lua_pushboolean(s, changed);
	return 1;
}

int paletteRGBA(lua_State *s) {
	const auto &palette = getNode(s, PaletteMeta).palette();
	const int index = checkedInt(s, 2, 0, palette::PaletteMaxColors - 1);
	const color::RGBA color = palette.color(index);
	lua_pushinteger(s, color.r);
	lua_pushinteger(s, color.g);
	lua_pushinteger(s, color.b);
	lua_pushinteger(s, color.a);
	return 4;
}

int setPaletteColor(lua_State *s) {
	SceneGraphNode &node = getNode(s, PaletteMeta);
	const int index = checkedInt(s, 2, 0, palette::PaletteMaxColors - 1);
	const int r = checkedInt(s, 3, 0, 255);
	const int g = checkedInt(s, 4, 0, 255);
	const int b = checkedInt(s, 5, 0, 255);
	const int a = lua_isnoneornil(s, 6) ? 255 : checkedInt(s, 6, 0, 255);
	const color::RGBA color(r, g, b, a);
	if (node.palette().color(index) != color) {
		changesFor(s, node.id()).palette = true;
		if (node.palette().isBuiltIn()) {
			node.palette().setName(node.palette().name() + " (edited)");
		}
		node.palette().setColor(index, color);
	}
	return 0;
}

void instructionLimit(lua_State *s, lua_Debug *) {
	luaL_error(s, "Scene script exceeded instruction limit");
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

	const luaL_Reg graph[] = {{"get", getModel}, {"nodeIds", modelIds}, {nullptr, nullptr}};
	luaL_newlib(s, graph);
	lua_setglobal(s, "g_scenegraph");
	const luaL_Reg node[] = {{"id", nodeId}, {"name", nodeName}, {"volume", nodeVolume}, {"palette", nodePalette},
							 {"property", nodeProperty}, {"setProperty", setNodeProperty}, {nullptr, nullptr}};
	clua_registerfuncs(s, node, NodeMeta);
	const luaL_Reg volume[] = {{"voxel", volumeVoxel}, {"setVoxel", setVolumeVoxel}, {nullptr, nullptr}};
	clua_registerfuncs(s, volume, VolumeMeta);
	const luaL_Reg palette[] = {{"rgba", paletteRGBA}, {"setColor", setPaletteColor}, {nullptr, nullptr}};
	clua_registerfuncs(s, palette, PaletteMeta);
}

} // namespace

void SceneGraphScript::reset() {
	_lua.shutdown();
	_changes.clear();
	_error.clear();
	_loaded = false;
	_hasTick = true;
	_failed = false;
}

bool SceneGraphScript::call(int arguments, int results) {
	lua_State *s = _lua.state();
	lua_sethook(s, instructionLimit, LUA_MASKCOUNT, MaxInstructions);
	const int result = lua_pcall(s, arguments, results, 0);
	lua_sethook(s, nullptr, 0, 0);
	if (result == LUA_OK) {
		return true;
	}
	const char *message = lua_type(s, -1) == LUA_TSTRING ? lua_tostring(s, -1) : nullptr;
	_error = message ? message : "Scene script error";
	lua_pop(s, 1);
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
							double nowSeconds, FrameIndex frameIdx) {
	_changes.clear();
	if (_failed || (!_loaded && !open())) {
		return false;
	}

	lua_State *s = _lua.state();
	ScriptContext ctx(s, sceneGraph, _changes);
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
	if (!_hasTick) {
		return false;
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
