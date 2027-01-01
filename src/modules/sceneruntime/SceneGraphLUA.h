/**
 * @file
 */

#pragma once

#include "SceneRuntime.h"
#include "SceneScriptHud.h"

#include "app/i18n/Dictionary.h"
#include "commonlua/LUA.h"
#include "commonlua/LUAFunctions.h"
#include "core/ScopedPtr.h"
#include "core/collection/DynamicMap.h"
#include "math/Axis.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphKeyFrame.h"
#include "voxel/Face.h"
#include "voxel/RawVolumeWrapper.h"
#include "voxel/Region.h"
#include "voxel/Voxel.h"

namespace palette {
class Palette;
class NormalPalette;
} // namespace palette

namespace voxel {
class SparseVolume;
} // namespace voxel

namespace scenegraph {

class SceneGraph;
class SceneGraphNode;

using LuaDirtyRegions = core::DynamicMap<int, voxel::Region>;

template<class T>
T *luaVoxel_checkedPointer(lua_State *s, int n, const char *meta) {
	T *value = *clua_getudata<T **>(s, n, meta);
	luaL_argcheck(s, value != nullptr, n, "userdata has been released");
	return value;
}

template<class T>
T *luaVoxel_release(lua_State *s, const char *meta) {
	T **slot = clua_getudata<T **>(s, 1, meta);
	T *value = *slot;
	*slot = nullptr;
	return value;
}

struct LuaSceneGraphNode {
	SceneGraphNode *node;
	LuaSceneGraphNode(SceneGraphNode *_node) : node(_node) {
	}
};

struct LuaKeyFrame {
	SceneGraphNode *node;
	KeyFrameIndex keyFrameIdx;
	FrameIndex frame;
	core::String animation;
	lua_Integer generation;

	SceneGraphKeyFrame &keyFrame();
};

/**
 * @brief This wrapper is able to replace the whole volume in the node if some action replaced the volume to operate on.
 */
class LuaRawVolumeWrapper : public voxel::RawVolumeWrapper {
private:
	using Super = voxel::RawVolumeWrapper;
	SceneGraphNode *_node;
	SceneGraph *_sceneGraph;

public:
	LuaRawVolumeWrapper(SceneGraphNode *node, SceneGraph *sceneGraph);
	~LuaRawVolumeWrapper();

	SceneGraphNode *node() const {
		return _node;
	}

	void setVolume(voxel::RawVolume *replacement);
	void update();
};

const char *luaVoxel_globalscenegraph();
const char *luaVoxel_globalnodeid();
const char *luaVoxel_globaldirtyregions();

const char *luaVoxel_metascenegraphnode();
const char *luaVoxel_metascenegraph();
const char *luaVoxel_metaregion();
const char *luaVoxel_metaregion_gc();
const char *luaVoxel_metaregionglobal();
const char *luaVoxel_metakeyframe();
const char *luaVoxel_metavolumewrapper();
const char *luaVoxel_metasparsevolume();
const char *luaVoxel_metasparsevolumeglobal();
const char *luaVoxel_metapaletteglobal();
const char *luaVoxel_metapalette();
const char *luaVoxel_metapalette_gc();
const char *luaVoxel_metanormalpaletteglobal();
const char *luaVoxel_metanormalpalette();
const char *luaVoxel_metanormalpalette_gc();

void luaVoxel_setGlobalData(lua_State *L, const char *name, void *userData);

template<class T>
T *luaVoxel_globalData(lua_State *L, const core::String &prefix) {
	lua_getglobal(L, prefix.c_str());
	T *data = (T *)lua_touserdata(L, -1);
	lua_pop(L, 1);
	return data;
}

template<class V>
V luaVoxel_getvec(lua_State *s, int idx) {
	V val(0);
	if (clua_isvec<V>(s, idx)) {
		val = clua_tovec<V>(s, idx);
	} else {
		val[0] = (typename V::value_type)luaL_checknumber(s, idx);
		if (V::length() > 1) {
			val[1] = (typename V::value_type)luaL_optnumber(s, idx + 1, val[0]);
		}
		if (V::length() > 2) {
			val[2] = (typename V::value_type)luaL_optnumber(s, idx + 2, val[1]);
		}
		if (V::length() > 3) {
			val[3] = (typename V::value_type)luaL_optnumber(s, idx + 3, val[2]);
		}
	}
	return val;
}

SceneGraph *luaVoxel_scenegraph(lua_State *s);

bool luaVoxel_isregion(lua_State *s, int n);
voxel::Region *luaVoxel_toregion(lua_State *s, int n);

/**
 * @brief Push a region as userdata onto the Lua stack (with __gc)
 * @return number of values pushed (1 on success, 0 on failure)
 */
int luaVoxel_pushregion(lua_State *s, const voxel::Region &region);

LuaSceneGraphNode *luaVoxel_toscenegraphnode(lua_State *s, int n);

/**
 * @brief Push a scene graph node as userdata onto the Lua stack
 * @return number of values pushed (1 on success, 0 on failure)
 */
int luaVoxel_pushscenegraphnode(lua_State *s, SceneGraphNode &node);

bool luaVoxel_ispalette(lua_State *s, int n);
palette::Palette *luaVoxel_toPalette(lua_State *s, int n);
int luaVoxel_pushpalette(lua_State *s, palette::Palette &palette);
int luaVoxel_pushpalette(lua_State *s, palette::Palette *palette);

palette::NormalPalette *luaVoxel_toNormalPalette(lua_State *s, int n);
int luaVoxel_pushnormalpalette(lua_State *s, palette::NormalPalette &palette);
int luaVoxel_pushnormalpalette(lua_State *s, palette::NormalPalette *palette);

voxel::FaceNames luaVoxel_getFace(lua_State *s, int index);
math::Axis luaVoxel_getAxis(lua_State *s, int index);
voxel::Voxel luaVoxel_createVoxel(const LuaRawVolumeWrapper *volume, int color, int normalIdx = NO_NORMAL);
int luaVoxel_checkColor(lua_State *s, int index, int minimum = 0);
voxel::Voxel luaVoxel_getVoxel(lua_State *s, int index, int defaultColor = 1);

int luaVoxel_pushkeyframe(lua_State *s, SceneGraphNode &node, KeyFrameIndex keyFrameIdx);
LuaKeyFrame *luaVoxel_tokeyframe(lua_State *s, int n);

LuaRawVolumeWrapper *luaVoxel_tovolumewrapper(lua_State *s, int n);
int luaVoxel_pushvolumewrapper(lua_State *s, LuaSceneGraphNode *node);

voxel::SparseVolume *luaVoxel_tosparsevolume(lua_State *s, int n);
int luaVoxel_pushsparsevolume(lua_State *s, voxel::SparseVolume *vol);

/**
 * @brief Register the shared scenegraph, node, keyframe, volume, sparsevolume, region, palette, and normalpalette Lua
 * bindings.
 */
void registerLuaBindings(lua_State *s);
bool sceneScriptApiJsonToStream(io::WriteStream &stream, core::StringSet *globals = nullptr);
void resetLuaSceneModuleCache(lua_State *s);

/**
 * @brief Per-SceneGraph Lua runtime supporting optional @c init(), @c tick(dt, now, frame) and @c fixedTick(dt) callbacks.
 *
 * The script source is stored in a Data node under the scene root.
 */
class SceneGraphScript {
private:
	const ISceneRuntime &_runtime;
	SceneScriptChanges _changes;
	SceneScriptEvents _events;
	SceneScriptHud _hud;
	core::ScopedPtr<app::Dictionary> _dictionary;
	int64_t _editVoxels = 0;
	lua::LUA _lua{false, lua::Libraries::None};
	core::String _error;
	bool _loaded = false;
	bool _hasTick = true;
	bool _hasFixedTick = false;
	bool _failed = false;

	bool open(bool allowHttp);
	bool call(int arguments, int results = 0);
	bool runScript(const SceneGraphNodeBlobData &blob, double dt, double now, FrameIndex frame);

public:
	explicit SceneGraphScript(const ISceneRuntime &runtime) : _runtime(runtime) {}
	~SceneGraphScript() = default;

	bool tick(SceneGraph &sceneGraph, const SceneGraphNodeBlobData &blob, double deltaSeconds, double nowSeconds,
			  FrameIndex frameIdx, const SceneScriptInput *input, network::MessageChannel *channel, bool fixed = false,
			  SceneAIDebugger *aiDebugger = nullptr);
	void beginUpdate();
	void reset();

	const core::String &error() const {
		return _error;
	}

	const SceneScriptChanges &changes() const {
		return _changes;
	}

	const SceneScriptEvents &events() const {
		return _events;
	}

	const SceneScriptHud &hud() const {
		return _hud;
	}
};

} // namespace scenegraph
