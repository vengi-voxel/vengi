/**
 * @file
 */

#include "SceneGraphScript.h"
#include "commonlua/LUAFunctions.h"
#include "core/Log.h"
#include "core/StandardLib.h"
#include "core/StringUtil.h"
#include "math/Mat4Ops.h"
#include "math/Scalar.h"
#include "math/Vec4f.h"
#include "palette/Palette.h"
#include "voxel/RawVolume.h"
#include "voxelutil/Raycast.h"
#include <limits.h>

namespace scenegraph {

namespace {

constexpr int MaxInstructions = 1000000;
constexpr size_t MaxMemoryBytes = 16u * 1024u * 1024u;
constexpr int64_t MaxEditVoxels = 1024 * 1024;
constexpr size_t MaxChangedNodes = 32;
constexpr size_t MaxQueryWork = 65536;
constexpr const char *NodeMeta = "SceneScriptNode";
constexpr const char *VolumeMeta = "SceneScriptVolume";
constexpr const char *PaletteMeta = "SceneScriptPalette";

struct ScriptContext {
	lua_State *state;
	SceneGraph &graph;
	SceneScriptChanges &changes;
	const FrameIndex frame;
	int64_t editVoxels = 0;
	size_t remainingWork = MaxQueryWork;

	ScriptContext(lua_State *luaState, SceneGraph &sceneGraph, SceneScriptChanges &nodeChanges, FrameIndex frameIndex)
		: state(luaState), graph(sceneGraph), changes(nodeChanges), frame(frameIndex) {
		*(ScriptContext **)lua_getextraspace(state) = this;
	}

	~ScriptContext() {
		*(ScriptContext **)lua_getextraspace(state) = nullptr;
	}

	bool spendWork(size_t steps = 1) {
		if (steps > remainingWork) {
			return false;
		}
		remainingWork -= steps;
		return true;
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
	if (!graph.hasNode(id)) {
		luaL_error(s, "Scene node no longer exists");
	}
	return graph.node(id);
}

SceneGraphNode &getModelNode(lua_State *s, const char *meta) {
	SceneGraphNode &node = getNode(s, meta);
	if (!node.isModelNode() || !node.volume()) {
		luaL_error(s, "Scene script operation requires a model node");
	}
	return node;
}

int pushNode(lua_State *s, const SceneGraphNode *node) {
	if (!node) {
		lua_pushnil(s);
		return 1;
	}
	return pushHandle(s, node->id(), NodeMeta);
}

int getById(lua_State *s) {
	const SceneGraph &graph = context(s).graph;
	const int id = lua_isnoneornil(s, 1) ? graph.activeNode() : checkedInt(s, 1, 0, INT_MAX);
	if (!graph.hasNode(id)) {
		return luaL_error(s, "No scene node with id %i", id);
	}
	return pushHandle(s, id, NodeMeta);
}

int getByName(lua_State *s) {
	ScriptContext &ctx = context(s);
	const char *name = luaL_checkstring(s, 1);
	if (!ctx.spendWork(ctx.graph.nodeSize())) {
		return luaL_error(s, "Scene script query budget exceeded");
	}
	return pushNode(s, ctx.graph.findNodeByName(name));
}

int getByUUID(lua_State *s) {
	size_t length;
	const char *uuid = luaL_checklstring(s, 1, &length);
	return pushNode(s, context(s).graph.findNodeByUUID(core::UUID(uuid, length)));
}

int nodeIds(lua_State *s) {
	ScriptContext &ctx = context(s);
	const char *role = luaL_optstring(s, 1, "");
	if (!ctx.spendWork(ctx.graph.nodeSize())) {
		return luaL_error(s, "Scene script query budget exceeded");
	}
	const auto type = *role ? SceneGraphNodeType::All : SceneGraphNodeType::Model;
	lua_newtable(s);
	lua_Integer i = 1;
	for (auto iter = ctx.graph.begin(type); iter != ctx.graph.end(); ++iter) {
		const auto &node = *iter;
		if (*role) {
			const auto entry = node.properties().find("role");
			if (entry == node.properties().end() || entry->value != role) {
				continue;
			}
		}
		lua_pushinteger(s, node.id());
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

int nodeUUID(lua_State *s) {
	char buffer[37];
	{
		const core::String text = getNode(s, NodeMeta).uuid().str();
		core_memcpy(buffer, text.c_str(), text.size() + 1);
	}
	lua_pushstring(s, buffer);
	return 1;
}

int nodeWorldPosition(lua_State *s) {
	const ScriptContext &ctx = context(s);
	const math::Vec3f position = ctx.graph.transformForFrame(getNode(s, NodeMeta), ctx.frame).worldTranslation();
	lua_pushnumber(s, position.x);
	lua_pushnumber(s, position.y);
	lua_pushnumber(s, position.z);
	return 3;
}

int nodeVolume(lua_State *s) {
	return pushHandle(s, getModelNode(s, NodeMeta).id(), VolumeMeta);
}

int nodePalette(lua_State *s) {
	return pushHandle(s, getModelNode(s, NodeMeta).id(), PaletteMeta);
}

int nodeProperty(lua_State *s) {
	const auto &properties = getNode(s, NodeMeta).properties();
	const auto entry = properties.find(luaL_checkstring(s, 2));
	const auto &value = entry != properties.end() ? entry->value : core::String::Empty;
	lua_pushlstring(s, value.c_str(), value.size());
	return 1;
}

int setNodeProperty(lua_State *s) {
	SceneGraphNode &node = getModelNode(s, NodeMeta);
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
	const auto &voxel = getModelNode(s, VolumeMeta).volume()->voxel(position(s));
	lua_pushinteger(s, voxel::isAir(voxel.getMaterial()) ? -1 : voxel.getColor());
	return 1;
}

int setVolumeVoxel(lua_State *s) {
	SceneGraphNode &node = getModelNode(s, VolumeMeta);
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
	const auto &palette = getModelNode(s, PaletteMeta).palette();
	const int index = checkedInt(s, 2, 0, palette::PaletteMaxColors - 1);
	const color::RGBA color = palette.color(index);
	lua_pushinteger(s, color.r);
	lua_pushinteger(s, color.g);
	lua_pushinteger(s, color.b);
	lua_pushinteger(s, color.a);
	return 4;
}

int setPaletteColor(lua_State *s) {
	SceneGraphNode &node = getModelNode(s, PaletteMeta);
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

const char *dataName(lua_State *s) {
	size_t length;
	const char *name = luaL_checklstring(s, 1, &length);
	luaL_argcheck(s, length > 0 && length <= 255 && core::string::len(name) == length, 1, "invalid Data node name");
	return name;
}

const SceneGraphNode *namedData(lua_State *s, const char *name) {
	ScriptContext &ctx = context(s);
	if (!ctx.spendWork(ctx.graph.root().children().size())) {
		luaL_error(s, "Scene script query budget exceeded");
	}
	return ctx.graph.rootDataNode(name);
}

int embeddedData(lua_State *s) {
	const SceneGraphNode *node = namedData(s, dataName(s));
	if (!node) {
		lua_pushnil(s);
		return 1;
	}
	const auto &blob = node->blobData();
	const size_t size = blob ? blob->size() : 0;
	if (!context(s).spendWork((size + 63) / 64)) {
		return luaL_error(s, "Scene script query budget exceeded");
	}
	const auto &properties = node->properties();
	const auto entry = properties.find("mimetype");
	const core::String &mime = entry != properties.end() ? entry->value : core::String::Empty;
	lua_pushlstring(s, size > 0 ? (const char *)blob->data() : "", size);
	lua_pushlstring(s, mime.c_str(), mime.size());
	return 2;
}

int embeddedModule(lua_State *s) {
	const char *name = dataName(s);
	// A false cache entry guards against cyclic imports during module initialization.
	luaL_getsubtable(s, LUA_REGISTRYINDEX, "vengi.sceneModules");
	lua_getfield(s, -1, name);
	if (lua_istable(s, -1)) {
		return 1;
	}
	if (!lua_isnil(s, -1)) {
		return luaL_error(s, "Cyclic scene module dependency: %s", name);
	}
	lua_pop(s, 1);
	const SceneGraphNode *node = namedData(s, name);
	if (!node || !node->isSceneScriptModule()) {
		return luaL_error(s, "No unique Lua scene module named '%s'", name);
	}
	const auto &blob = node->blobData();
	if (!context(s).spendWork((blob->size() + 63) / 64)) {
		return luaL_error(s, "Scene script query budget exceeded");
	}
	lua_pushboolean(s, false);
	lua_setfield(s, -2, name);
	if (luaL_loadbufferx(s, (const char *)blob->data(), blob->size(), name, "t") != LUA_OK) {
		return lua_error(s);
	}
	lua_call(s, 0, 1);
	if (!lua_istable(s, -1)) {
		return luaL_error(s, "Scene module '%s' must return a table", name);
	}
	lua_pushvalue(s, -1);
	lua_setfield(s, -3, name);
	return 1;
}

bool validRayPoint(double x, double y, double z) {
	// The DDA floors points to integer voxel coordinates.
	constexpr double Limit = 1 << 20;
	return math::abs(x) <= Limit && math::abs(y) <= Limit && math::abs(z) <= Limit;
}

math::Vec3f rayPoint(lua_State *s, int arg) {
	const double x = luaL_checknumber(s, arg);
	const double y = luaL_checknumber(s, arg + 1);
	const double z = luaL_checknumber(s, arg + 2);
	luaL_argcheck(s, validRayPoint(x, y, z), arg, "ray coordinates must be finite and within 1048576 units");
	return math::Vec3f((float)x, (float)y, (float)z);
}

int raycast(lua_State *s) {
	const math::Vec3f from = rayPoint(s, 1), to = rayPoint(s, 4);
	const int ignore = lua_isnoneornil(s, 7) ? InvalidNodeId : checkedInt(s, 7, 0, INT_MAX);
	ScriptContext &ctx = context(s);
	const SceneGraphNode *hit = nullptr;
	float fraction = 1.0f;
	math::Vec3f normal(0.0f);
	for (const auto *entry : ctx.graph.nodes()) {
		if (!ctx.spendWork()) {
			return luaL_error(s, "Scene script query budget exceeded");
		}
		const SceneGraphNode &node = entry->value;
		if (!node.isAnyModelNode() || !node.visible() || node.opacity() <= 0.0f || node.id() == ignore) {
			continue;
		}
		const voxel::RawVolume *volume = ctx.graph.resolveVolume(node);
		if (!volume || !volume->valid()) {
			continue;
		}
		const math::Mat4f world = ctx.graph.worldMatrix(node, ctx.frame);
		const float determinant = math::determinant(world);
		if (!math::isfinite(determinant) || math::abs(determinant) < math::epsilonf) {
			continue;
		}
		const math::Mat4f inverse = math::inverse(world);
		const math::Vec3f start(inverse * math::Vec4f(from, 1.0f)), end(inverse * math::Vec4f(to, 1.0f));
		if (!validRayPoint(start.x, start.y, start.z) || !validRayPoint(end.x, end.y, end.z)) {
			continue;
		}
		bool exhausted = false;
		const auto result = voxelutil::raycastWithEndpoints(volume, start, end, [&](const voxel::RawVolume::Sampler &sampler) {
			exhausted = !ctx.spendWork();
			return !exhausted && !voxel::isBlocked(sampler.voxel().getMaterial());
		});
		if (exhausted) {
			return luaL_error(s, "Scene script query budget exceeded");
		}
		if (result.isInterrupted() && (result.fract < fraction ||
									   (result.fract == fraction && (!hit || node.id() < hit->id())))) {
			hit = &node;
			fraction = result.fract;
			normal = math::Vec3f(math::transpose(inverse) * math::Vec4f(math::Vec3f(result.normal), 0.0f));
		}
	}
	if (!hit) {
		lua_pushnil(s);
		return 1;
	}
	const math::Vec3f point = from + (to - from) * fraction;
	const float length = math::length(normal);
	normal = length > 0.0f && math::isfinite(length) ? normal / length : math::Vec3f(0.0f);
	pushNode(s, hit);
	lua_pushnumber(s, fraction);
	lua_pushnumber(s, point.x);
	lua_pushnumber(s, point.y);
	lua_pushnumber(s, point.z);
	lua_pushnumber(s, normal.x);
	lua_pushnumber(s, normal.y);
	lua_pushnumber(s, normal.z);
	return 8;
}

int sceneScriptJsonHelp(lua_State *s) {
	lua_pushliteral(s, R"json({"module":"g_scenegraph","functions":[
		"get([id])","getByName(name)","getByUUID(uuid)","nodeIds([role])","data(name)","module(name)",
		"raycast(x0,y0,z0,x1,y1,z1[,ignore])"],"node":["id()","name()","uuid()","worldPosition()",
		"property(key)","setProperty(key,value)","volume()","palette()"]})json");
	return 1;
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

	const luaL_Reg graph[] = {{"get", getById}, {"getByName", getByName}, {"getByUUID", getByUUID}, {"nodeIds", nodeIds},
							  {"data", embeddedData}, {"module", embeddedModule}, {"raycast", raycast},
							  {"_jsonhelp", sceneScriptJsonHelp}, {nullptr, nullptr}};
	luaL_newlib(s, graph);
	lua_setglobal(s, "g_scenegraph");
	const luaL_Reg node[] = {{"id", nodeId}, {"name", nodeName}, {"uuid", nodeUUID}, {"worldPosition", nodeWorldPosition},
							 {"volume", nodeVolume}, {"palette", nodePalette}, {"property", nodeProperty},
							 {"setProperty", setNodeProperty}, {nullptr, nullptr}};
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
	ScriptContext ctx(s, sceneGraph, _changes, frameIdx);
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
