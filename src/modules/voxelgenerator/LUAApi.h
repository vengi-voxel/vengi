/**
 * @file
 */

#pragma once

#include "command/CommandCompleter.h"
#include "commonlua/LUA.h"
#include "core/IComponent.h"
#include "core/String.h"
#include "core/collection/DynamicArray.h"
#include "core/collection/StringSet.h"
#include "io/Filesystem.h"
#include "noise/Noise.h"
#include "sceneruntime/SceneGraphLUA.h"
#include "scenegraph/SceneGraphNode.h"
#include "voxel/Region.h"

struct lua_State;

namespace scenegraph {
class SceneGraph;
}

namespace palette {
class Palette;
}

namespace voxel {
class RawVolumeWrapper;
class Voxel;
} // namespace voxel

namespace voxelgenerator {

enum class LUAParameterType {
	String,
	Integer,
	Float,
	Boolean,
	ColorIndex,
	Enum,
	EnumMulti,
	File,
	HexColor,

	Max
};

struct LUAParameterDescription {
	core::String name;
	core::String description;
	core::String defaultValue;
	core::String enumValues; /**< separated by ; */
	double minValue = 1.0;
	double maxValue = 0.0;
	LUAParameterType type;

	LUAParameterDescription(const core::String &_name, const core::String &_description,
							const core::String &_defaultValue, const core::String &_enumValues, double _minValue,
							double _maxValue, LUAParameterType _type)
		: name(_name), description(_description), defaultValue(_defaultValue), enumValues(_enumValues),
		  minValue(_minValue), maxValue(_maxValue), type(_type) {
	}
	LUAParameterDescription() : type(LUAParameterType::Max) {
	}

	inline bool shouldClamp() const {
		return minValue < maxValue;
	}
};

const char *luaParameterTypeName(LUAParameterType type);
void luaParameterEnumValues(const core::String &enumValues, core::DynamicArray<core::String> &out);

struct LUAScript {
	core::String filename;
	bool valid = false; // main() was found
	bool cached = false;
	core::String desc;

	core::DynamicArray<voxelgenerator::LUAParameterDescription> parameterDescription;
	core::DynamicArray<core::String> enumValues;
	core::DynamicArray<core::String> parameters;

	const char *c_str() const {
		return filename.c_str();
	}
};

enum class ScriptState { Running, Finished, Inactive, Error };

using LuaDirtyRegions = scenegraph::LuaDirtyRegions;

class LUAApi : public core::IComponent {
private:
	noise::Noise _noise;
	io::FilesystemPtr _filesystem;
	core::Path _moduleDir;
	lua::LUA _lua;
	core::DynamicArray<LUAParameterDescription> _argsInfo;
	LuaDirtyRegions _dirtyRegions;
	bool _scriptStillRunning = false;
	int _nargs = 0;

	void registerBindings(lua::LUA &lua);
	core::String load(const core::String &scriptName, core::Path *moduleDir) const;
	bool resetScript();
	bool schedule(const core::String &script, scenegraph::SceneGraph &graph, int nodeId, const voxel::Region &region,
				  const voxel::Voxel &voxel, const core::DynamicArray<core::String> &args);

public:
	LUAApi(const io::FilesystemPtr &filesystem);
	virtual ~LUAApi() {
	}
	bool init() override;
	ScriptState update(double nowSeconds);
	void shutdown() override;

	bool reloadScriptParameters(voxelgenerator::LUAScript &s);
	bool reloadScriptParameters(voxelgenerator::LUAScript &s, const core::String &luaScript);

	bool scriptStillRunning() const {
		return _scriptStillRunning;
	}

	const core::String &error() const;

	core::String load(const core::String &scriptName) const {
		return load(scriptName, nullptr);
	}
	/** @brief Prefer modules beside the loaded script for subsequent executions on this instance. */
	core::String loadWithModules(const core::String &scriptName) {
		return load(scriptName, &_moduleDir);
	}
	bool prepare(lua::LUA &lua, const core::String &luaScript) const;
	core::DynamicArray<LUAScript> listScripts() const;
	bool argumentInfo(lua::LUA& lua, core::DynamicArray<LUAParameterDescription> &params);
	core::String description(lua::LUA& lua) const;
	bool argumentInfo(const core::String &luaScript, core::DynamicArray<LUAParameterDescription> &params);
	core::String description(const core::String &luaScript) const;
	/**
	 * @note The real execution happens in the @c update() method
	 * @param luaScript The lua script string to execute
	 * @param sceneGraph The scene graph to operate on - this is the active scene graph and a pointer is stored until @c
	 * update() returned @c ScriptState::Finished
	 * @param nodeId The node ID of the active node
	 * @param region The region to operate on
	 * @param voxel The voxel color and material that is currently selected
	 * @param args The arguments to pass to the script
	 * @return @c true if the script was scheduled successfully, @c false otherwise
	 */
	bool exec(const core::String &luaScript, scenegraph::SceneGraph &sceneGraph, int nodeId,
			  const voxel::Region &region, const voxel::Voxel &voxel,
			  const core::DynamicArray<core::String> &args = {});

	const LuaDirtyRegions &dirtyRegions() const;

	/**
	 * @brief Generate a JSON representation of the Lua API to a stream
	 * @param stream The stream to write the JSON to
	 * @return true if successful, false otherwise
	 */
	bool apiJsonToStream(io::WriteStream &stream, core::StringSet *globals = nullptr) const;
	/**
	 * @brief Dump installed generator scripts as JSON for tools (voxconvert --print-scripts)
	 * @param stream The stream to write the JSON to
	 * @return true if successful, false otherwise
	 */
	bool scriptsJsonToStream(io::WriteStream &stream);
};

inline const core::String &LUAApi::error() const {
	return _lua.error();
}

inline const LuaDirtyRegions &LUAApi::dirtyRegions() const {
	return _dirtyRegions;
}

/**
 * @brief Register all voxelgenerator Lua bindings on the given lua_State
 *
 * This registers volume, region, palette, scene graph, noise, shape helpers,
 * and all other Lua API functions. It does NOT set up global data pointers
 * (noise, dirty regions, scenegraph) - those must be set separately via
 * @c luaVoxel_setGlobalNoise(), @c luaVoxel_setGlobalDirtyRegions(), etc.
 */
void luaVoxel_prepareState(lua_State *s);

/**
 * @brief Set a global light userdata pointer on the Lua state
 */
using scenegraph::luaVoxel_setGlobalData;

/**
 * @brief Push script arguments onto the Lua stack according to their parameter descriptions
 */
bool luaVoxel_pushargs(lua_State *s, const core::DynamicArray<core::String> &args,
					   const core::DynamicArray<LUAParameterDescription> &argsInfo,
					   const palette::Palette &palette, core::String *error = nullptr);

const char *luaVoxel_globalnoise();
using scenegraph::luaVoxel_globaldirtyregions;
using scenegraph::luaVoxel_globalscenegraph;

using scenegraph::luaVoxel_pushscenegraphnode;
using scenegraph::luaVoxel_pushregion;

inline auto scriptCompleter(const io::FilesystemPtr &filesystem) {
	return [=](const core::String &str, core::DynamicArray<core::String> &matches) -> int {
		return command::complete(filesystem, "scripts", str, matches, "*.lua");
	};
}

} // namespace voxelgenerator
