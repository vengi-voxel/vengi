/**
 * @file
 */

#include "LUAApi.h"
#include "scenegraph/SceneGraphLUA.h"
#include "app/App.h"
#include "commonlua/LUA.h"
#include "commonlua/LUAFunctions.h"
#include "core/StringUtil.h"
#include "io/Stream.h"
#include "json/JSON.h"
#include "image/Image.h"
#include "lauxlib.h"
#include "math/Axis.h"
#include "palette/Palette.h"
#include "palette/PaletteLookup.h"
#include "scenegraph/FrameTransform.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphAnimation.h"
#include "scenegraph/SceneGraphNode.h"
#include "scenegraph/SceneGraphNodeProperties.h"
#include "scenegraph/SceneGraphTransform.h"
#include "scenegraph/SceneGraphUtil.h"
#include "voxel/MaterialColor.h"
#include "voxel/RawVolume.h"
#include "voxel/Region.h"
#include "voxel/Voxel.h"
#include "voxelformat/LuaImporter.h"
#include "voxelgenerator/Genland.h"
#include "voxelgenerator/LSystem.h"
#include "voxelgenerator/ShapeGenerator.h"
#include "voxel/Face.h"
#include "math/Vec3i.h"
#include "math/Vec3f.h"
#include "math/Vec2i.h"
#include "math/Vec2f.h"
#include "math/Vec4i.h"
#include "math/Vec4f.h"
#include "math/Quatf.h"
#include "math/Conversions.h"
#include "math/Scalar.h"

#define GENERATOR_LUA_SANTITY 1

namespace voxelgenerator {
using namespace scenegraph;

class LuaStipplePattern {
private:
	const char *_pattern;
	int _bits;

public:
	explicit LuaStipplePattern(const char *pattern) : _pattern(pattern), _bits((int)strlen(pattern)) {
	}

	inline int bits() const {
		return _bits;
	}

	inline bool operator[](int index) const {
		if (_bits <= 0) {
			return true;
		}
		return _pattern[index % _bits] != '0';
	}
};

static const char *luaVoxel_metashape() {
	return "__meta_shape";
}

static const char *luaVoxel_metalsystem() {
	return "__meta_lsystem";
}

static int luaVoxel_shape_cylinder(lua_State* s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const math::Vec3f& centerBottom = clua_tovec<math::Vec3f>(s, 2);
	const math::Axis axis = luaVoxel_getAxis(s, 3);
	const int radius = (int)luaL_checkinteger(s, 4);
	const int height = (int)luaL_checkinteger(s, 5);
	const voxel::Voxel voxel = luaVoxel_getVoxel(s, 6);
	shape::createCylinder(*volume, centerBottom, axis, radius, height, voxel);
	return 0;
}

static int luaVoxel_shape_torus(lua_State* s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const math::Vec3i& center = clua_tovec<math::Vec3i>(s, 2);
	const math::Axis axis = luaVoxel_getAxis(s, 3);
	const int width = (int)luaL_checkinteger(s, 4);
	const int height = (int)luaL_checkinteger(s, 5);
	const int depth = (int)luaL_checkinteger(s, 6);
	const int minorRadius = (int)luaL_optinteger(s, 7, 0);
	const voxel::Voxel voxel = luaVoxel_getVoxel(s, 8);
	shape::createTorus(*volume, center, axis, math::Vec3i(width, height, depth), minorRadius, voxel);
	return 0;
}

static int luaVoxel_shape_ellipse(lua_State* s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const math::Vec3i& centerBottom = clua_tovec<math::Vec3i>(s, 2);
	const math::Axis axis = luaVoxel_getAxis(s, 3);
	const int width = (int)luaL_checkinteger(s, 4);
	const int height = (int)luaL_checkinteger(s, 5);
	const int depth = (int)luaL_checkinteger(s, 6);
	const voxel::Voxel voxel = luaVoxel_getVoxel(s, 7);
	shape::createEllipse(*volume, centerBottom, axis, width, height, depth, voxel);
	return 0;
}

static int luaVoxel_shape_dome(lua_State* s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const math::Vec3i& centerBottom = clua_tovec<math::Vec3i>(s, 2);
	const math::Axis axis = luaVoxel_getAxis(s, 3);
	const bool negative = (int)clua_optboolean(s, 4, false);
	const int width = (int)luaL_checkinteger(s, 5);
	const int height = (int)luaL_checkinteger(s, 6);
	const int depth = (int)luaL_checkinteger(s, 7);
	const voxel::Voxel voxel = luaVoxel_getVoxel(s, 8);
	shape::createDome(*volume, centerBottom, axis, negative, width, height, depth, voxel);
	return 0;
}

static int luaVoxel_shape_cube(lua_State* s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const math::Vec3i& position = clua_tovec<math::Vec3i>(s, 2);
	const int width = (int)luaL_checkinteger(s, 3);
	const int height = (int)luaL_checkinteger(s, 4);
	const int depth = (int)luaL_checkinteger(s, 5);
	const voxel::Voxel voxel = luaVoxel_getVoxel(s, 6);
	shape::createCubeNoCenter(*volume, position, width, height, depth, voxel);
	return 0;
}

static int luaVoxel_shape_cone(lua_State* s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const math::Vec3i& centerBottom = clua_tovec<math::Vec3i>(s, 2);
	const math::Axis axis = luaVoxel_getAxis(s, 3);
	const bool negative = (int)clua_optboolean(s, 4, false);
	const int width = (int)luaL_checkinteger(s, 5);
	const int height = (int)luaL_checkinteger(s, 6);
	const int depth = (int)luaL_checkinteger(s, 7);
	const voxel::Voxel voxel = luaVoxel_getVoxel(s, 8);
	shape::createCone(*volume, centerBottom, axis, negative, width, height, depth, voxel);
	return 0;
}

static int luaVoxel_shape_circle(lua_State* s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const math::Vec3f& centerBottom = clua_tovec<math::Vec3f>(s, 2);
	const math::Axis axis = luaVoxel_getAxis(s, 3);
	const int width = (int)luaL_checkinteger(s, 4);
	const int height = (int)luaL_checkinteger(s, 5);
	const int depth = (int)luaL_checkinteger(s, 6);
	const int thickness = (int)luaL_optinteger(s, 7, 1);
	const voxel::Voxel voxel = luaVoxel_getVoxel(s, 8);
	const double radiusX = width / 2.0;
	const double radiusZ = depth / 2.0;
	const int axisIdx = math::getIndexForAxis(axis);
	math::Vec3i circleCenter = centerBottom;
	math::Vec3i offset{0};
	offset[axisIdx] = 1;
	for (int i = 0; i < height; ++i) {
		shape::createEllipseOutline(*volume, circleCenter, axis, width, depth, radiusX, radiusZ, thickness, voxel);
		circleCenter += offset;
	}
	return 0;
}

static int luaVoxel_shape_line(lua_State* s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const math::Vec3i& start = clua_tovec<math::Vec3i>(s, 2);
	const math::Vec3i& end = clua_tovec<math::Vec3i>(s, 3);
	const voxel::Voxel voxel = luaVoxel_getVoxel(s, 4);
	const int thickness = (int)luaL_optinteger(s, 5, 1);
	shape::createLine(*volume, start, end, voxel, thickness);
	return 0;
}

static int luaVoxel_shape_stippledline(lua_State* s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const math::Vec3i& start = clua_tovec<math::Vec3i>(s, 2);
	const math::Vec3i& end = clua_tovec<math::Vec3i>(s, 3);
	const voxel::Voxel voxel = luaVoxel_getVoxel(s, 4);
	const char *pattern = luaL_optstring(s, 5, "1");
	const bool skipFirst = (int)clua_optboolean(s, 6, false);
	const LuaStipplePattern stipplePattern(pattern);
	int stippleState = 0;
	shape::drawStippledLine(*volume, start, end, voxel, stipplePattern, stippleState, skipFirst);
	return 0;
}

static int luaVoxel_shape_bezier(lua_State* s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const math::Vec3i& start = clua_tovec<math::Vec3i>(s, 2);
	const math::Vec3i& end = clua_tovec<math::Vec3i>(s, 3);
	const math::Vec3i& control = clua_tovec<math::Vec3i>(s, 4);
	const voxel::Voxel voxel = luaVoxel_getVoxel(s, 5);
	const int thickness = (int)luaL_optinteger(s, 6, 1);
	shape::createBezierFunc(*volume, start, end, control, voxel, [&] (LuaRawVolumeWrapper& vol, const math::Vec3i& last, const math::Vec3i& pos, const voxel::Voxel& v) {
		shape::createLine(vol, pos, last, v, thickness);
	});
	return 0;
}

static int luaVoxel_shape_beziersegment(lua_State* s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const math::Vec3i& start = clua_tovec<math::Vec3i>(s, 2);
	const math::Vec3i& end = clua_tovec<math::Vec3i>(s, 3);
	const math::Vec3i& control = clua_tovec<math::Vec3i>(s, 4);
	const voxel::Voxel voxel = luaVoxel_getVoxel(s, 5);
	const char *pattern = luaL_optstring(s, 6, "1");
	const LuaStipplePattern stipplePattern(pattern);
	shape::drawBezierSegment(*volume, math::BezierSegment{start, end, control}, voxel, stipplePattern);
	return 0;
}

static int luaVoxel_lsystem_generate(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const char *axiom = luaL_checkstring(s, 2);
	const char *rulesStr = luaL_checkstring(s, 3);
	const int colorIndex = (int)luaL_optinteger(s, 4, 0);
	const float angle = (float)luaL_optnumber(s, 5, 25.0);
	const float length = (float)luaL_optnumber(s, 6, 1.0);
	const float width = (float)luaL_optnumber(s, 7, 1.0);
	const float widthIncrement = (float)luaL_optnumber(s, 8, 0.5);
	const int iterations = (int)luaL_optinteger(s, 9, 4);
	const float leafRadius = (float)luaL_optnumber(s, 10, 8.0);
	const int posX = (int)luaL_optinteger(s, 11, 0);
	const int posY = (int)luaL_optinteger(s, 12, 0);
	const int posZ = (int)luaL_optinteger(s, 13, 0);

	voxelgenerator::lsystem::LSystemConfig config;
	config.axiom = axiom;
	config.angle = math::radians(angle);
	config.length = length;
	config.width = width;
	config.widthIncrement = widthIncrement;
	config.iterations = iterations;
	config.leafRadius = leafRadius;
	config.position = math::Vec3i(posX, posY, posZ);
	if (!lua_isnoneornil(s, 14)) {
		luaL_checktype(s, 14, LUA_TTABLE);
		lua_getfield(s, 14, "lengthScale");
		config.lengthScale = (float)luaL_optnumber(s, -1, config.lengthScale);
		lua_pop(s, 1);
		lua_getfield(s, 14, "minLength");
		config.minLength = (float)luaL_optnumber(s, -1, config.minLength);
		lua_pop(s, 1);
		lua_getfield(s, 14, "angleVariation");
		config.angleVariation = math::radians((float)luaL_optnumber(s, -1, 0.0));
		lua_pop(s, 1);
		lua_getfield(s, 14, "seed");
		config.seed = (int)luaL_optinteger(s, -1, config.seed);
		lua_pop(s, 1);
		lua_getfield(s, 14, "leafColor");
		config.leafColor = (int)luaL_optinteger(s, -1, config.leafColor);
		lua_pop(s, 1);
	}

	if (!voxelgenerator::lsystem::parseRules(rulesStr, config.rules)) {
		return clua_error(s, "Failed to parse L-system rules. Expected format: '{ A rule } { B rule }'");
	}

	voxelgenerator::lsystem::LSystemState state;
	voxelgenerator::lsystem::prepareState(config, state);

	const voxel::Voxel voxel = voxel::createVoxel(voxel::VoxelType::Generic, colorIndex);
	voxelgenerator::lsystem::LSystemExecutionState execState;
	while (voxelgenerator::lsystem::step(*volume, voxel, state, execState)) {
	}

	return 0;
}

static int luaVoxel_lsystem_templates(lua_State *s) {
	const core::DynamicArray<voxelgenerator::lsystem::LSystemTemplate> templates = voxelgenerator::lsystem::defaultTemplates();
	lua_newtable(s);
	for (size_t i = 0; i < templates.size(); ++i) {
		const auto &t = templates[i];
		lua_newtable(s);

		lua_pushstring(s, t.name.c_str());
		lua_setfield(s, -2, "name");

		lua_pushstring(s, t.description.c_str());
		lua_setfield(s, -2, "description");

		lua_pushstring(s, t.config.axiom.c_str());
		lua_setfield(s, -2, "axiom");

		lua_pushnumber(s, math::degrees(t.config.angle));
		lua_setfield(s, -2, "angle");

		lua_pushnumber(s, t.config.length);
		lua_setfield(s, -2, "length");

		lua_pushnumber(s, t.config.width);
		lua_setfield(s, -2, "width");

		lua_pushnumber(s, t.config.widthIncrement);
		lua_setfield(s, -2, "widthIncrement");

		lua_pushinteger(s, t.config.iterations);
		lua_setfield(s, -2, "iterations");

		lua_pushnumber(s, t.config.leafRadius);
		lua_setfield(s, -2, "leafRadius");

		lua_pushnumber(s, t.config.lengthScale);
		lua_setfield(s, -2, "lengthScale");

		lua_pushnumber(s, t.config.minLength);
		lua_setfield(s, -2, "minLength");

		lua_pushnumber(s, math::degrees(t.config.angleVariation));
		lua_setfield(s, -2, "angleVariation");

		lua_pushinteger(s, t.config.seed);
		lua_setfield(s, -2, "seed");

		lua_pushinteger(s, t.config.leafColor);
		lua_setfield(s, -2, "leafColor");

		// Build rules string in format "{ A rule } { B rule }"
		core::String rulesStr;
		for (size_t j = 0; j < t.config.rules.size(); ++j) {
			const auto &rule = t.config.rules[j];
			if (j > 0) {
				rulesStr += " ";
			}
			rulesStr += "{ ";
			rulesStr += rule.a;
			rulesStr += " ";
			rulesStr += rule.b;
			rulesStr += " }";
		}
		lua_pushstring(s, rulesStr.c_str());
		lua_setfield(s, -2, "rules");

		lua_rawseti(s, -2, (int)(i + 1));
	}
	return 1;
}

static int luaVoxel_lsystem_commands(lua_State *s) {
	const core::DynamicArray<voxelgenerator::lsystem::LSystemCommand> &commands = voxelgenerator::lsystem::getLSystemCommands();
	lua_newtable(s);
	for (size_t i = 0; i < commands.size(); ++i) {
		lua_newtable(s);

		char cmd[2] = { commands[i].command, '\0' };
		lua_pushstring(s, cmd);
		lua_setfield(s, -2, "command");

		lua_pushstring(s, commands[i].description);
		lua_setfield(s, -2, "description");

		lua_rawseti(s, -2, (int)(i + 1));
	}
	return 1;
}

static int luaVoxel_genland(lua_State *s) {
	voxelgenerator::GenlandSettings settings;
	settings.seed = (int)luaL_optinteger(s, 1, 0);
	settings.size = (int)luaL_optinteger(s, 2, 256);
	settings.height = (int)luaL_optinteger(s, 3, 64);
	settings.octaves = (int)luaL_optinteger(s, 4, 10);
	settings.smoothing = (int)luaL_optnumber(s, 5, 1);
	settings.persistence = (double)luaL_optnumber(s, 6, 0.4);
	settings.amplitude = (double)luaL_optnumber(s, 7, 20.0);
	settings.baseHeight = (double)luaL_optnumber(s, 8, 28.0);
	settings.riverWidth = (double)luaL_optnumber(s, 9, 0.02);
	settings.numRivers = (int)luaL_optinteger(s, 10, 1);
	settings.riverPhase = (double)luaL_optnumber(s, 11, 0.75);
	settings.riverMeander = (double)luaL_optnumber(s, 12, 4.0);
	settings.freqGround = (double)luaL_optnumber(s, 13, 9.5);
	settings.freqRiver = (double)luaL_optnumber(s, 14, 13.2);
	settings.grassBias = (double)luaL_optnumber(s, 15, 0.0);
	settings.offset[0] = (int)luaL_optinteger(s, 16, 0);
	settings.offset[1] = (int)luaL_optinteger(s, 17, 0);
	settings.shadow = clua_optboolean(s, 18, true);
	settings.shadowFactor = (int)luaL_optinteger(s, 19, 32);
	settings.river = clua_optboolean(s, 20, true);
	settings.ambience = clua_optboolean(s, 21, true);
	settings.ambienceFactor = (double)luaL_optnumber(s, 22, 0.3);

	scenegraph::SceneGraph* sceneGraph = luaVoxel_scenegraph(s);
	lua_getglobal(s, luaVoxel_globalnodeid());
	int currentNodeId = lua_tointeger(s, -1);
	lua_pop(s, 1);
	const scenegraph::SceneGraphNode &currentNode = sceneGraph->node(currentNodeId);

	const palette::Palette &palette = currentNode.palette();
	if (lua_gettop(s) >= 23) {
		if (lua_isnumber(s, 23)) {
			settings.ground = palette.color((int)luaL_checkinteger(s, 23));
		}
		if (lua_isnumber(s, 24)) {
			settings.grass = palette.color((int)luaL_checkinteger(s, 24));
		}
		if (lua_isnumber(s, 25)) {
			settings.grass2 = palette.color((int)luaL_checkinteger(s, 25));
		}
		if (lua_isnumber(s, 26)) {
			settings.water = palette.color((int)luaL_checkinteger(s, 26));
		}
	}

	voxel::RawVolume *v = voxelgenerator::genland(settings);
	if (v == nullptr) {
		return clua_error(s, "Failed to generate land");
	}
	scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
	node.setVolume(v);
	node.setName("Generated Land");
	node.setProperty(scenegraph::PropGenerator, "Genland by Tom Dobrowolski");
	node.setPalette(palette);
	int newNodeId = sceneGraph->emplace(core::move(node), currentNodeId);
	if (newNodeId == InvalidNodeId) {
		return clua_error(s, "Failed to add generated land node to scene graph");
	}
	return luaVoxel_pushscenegraphnode(s, sceneGraph->node(newNodeId));
}

static int luaVoxel_shape_cylinder_jsonhelp(lua_State* s) {
	const char *json = R"({
		"name": "cylinder",
		"summary": "Create a cylinder shape in the volume.",
		"parameters": [
			{"name": "volume", "type": "volume", "description": "The volume to draw in."},
			{"name": "centerBottom", "type": "vec3", "description": "The center bottom position."},
			{"name": "axis", "type": "string", "description": "The axis: 'x', 'y', or 'z' (default 'y')."},
			{"name": "radius", "type": "integer", "description": "The radius of the cylinder."},
			{"name": "height", "type": "integer", "description": "The height of the cylinder."},
			{"name": "color", "type": "integer", "description": "The color index (optional, default 1)."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_shape_torus_jsonhelp(lua_State* s) {
	const char *json = R"({
		"name": "torus",
		"summary": "Create a torus shape in the volume.",
		"parameters": [
			{"name": "volume", "type": "volume", "description": "The volume to draw in."},
			{"name": "center", "type": "ivec3", "description": "The center position."},
			{"name": "axis", "type": "string", "description": "The axis perpendicular to the torus ring plane: 'x', 'y', or 'z' (default 'y')."},
			{"name": "width", "type": "integer", "description": "The width of the bounding box."},
			{"name": "height", "type": "integer", "description": "The height of the bounding box."},
			{"name": "depth", "type": "integer", "description": "The depth of the bounding box."},
			{"name": "minorRadius", "type": "integer", "description": "The minor (tube) radius (optional, 0 = auto)."},
			{"name": "color", "type": "integer", "description": "The color index (optional, default 1)."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_shape_ellipse_jsonhelp(lua_State* s) {
	const char *json = R"({
		"name": "ellipse",
		"summary": "Create an ellipse (filled oval) shape in the volume.",
		"parameters": [
			{"name": "volume", "type": "volume", "description": "The volume to draw in."},
			{"name": "centerBottom", "type": "ivec3", "description": "The center bottom position."},
			{"name": "axis", "type": "string", "description": "The axis: 'x', 'y', or 'z' (default 'y')."},
			{"name": "width", "type": "integer", "description": "The width of the ellipse."},
			{"name": "height", "type": "integer", "description": "The height of the ellipse."},
			{"name": "depth", "type": "integer", "description": "The depth of the ellipse."},
			{"name": "color", "type": "integer", "description": "The color index (optional, default 1)."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_shape_dome_jsonhelp(lua_State* s) {
	const char *json = R"({
		"name": "dome",
		"summary": "Create a dome (half ellipsoid) shape in the volume.",
		"parameters": [
			{"name": "volume", "type": "volume", "description": "The volume to draw in."},
			{"name": "centerBottom", "type": "ivec3", "description": "The center bottom position."},
			{"name": "axis", "type": "string", "description": "The axis: 'x', 'y', or 'z' (default 'y')."},
			{"name": "negative", "type": "boolean", "description": "Flip the dome direction (optional, default false)."},
			{"name": "width", "type": "integer", "description": "The width of the dome."},
			{"name": "height", "type": "integer", "description": "The height of the dome."},
			{"name": "depth", "type": "integer", "description": "The depth of the dome."},
			{"name": "color", "type": "integer", "description": "The color index (optional, default 1)."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_shape_cube_jsonhelp(lua_State* s) {
	const char *json = R"({
		"name": "cube",
		"summary": "Create a cube shape in the volume.",
		"parameters": [
			{"name": "volume", "type": "volume", "description": "The volume to draw in."},
			{"name": "position", "type": "ivec3", "description": "The corner position."},
			{"name": "width", "type": "integer", "description": "The width of the cube."},
			{"name": "height", "type": "integer", "description": "The height of the cube."},
			{"name": "depth", "type": "integer", "description": "The depth of the cube."},
			{"name": "color", "type": "integer", "description": "The color index (optional, default 1)."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_shape_cone_jsonhelp(lua_State* s) {
	const char *json = R"({
		"name": "cone",
		"summary": "Create a cone shape in the volume.",
		"parameters": [
			{"name": "volume", "type": "volume", "description": "The volume to draw in."},
			{"name": "centerBottom", "type": "ivec3", "description": "The center bottom position."},
			{"name": "axis", "type": "string", "description": "The axis: 'x', 'y', or 'z' (default 'y')."},
			{"name": "negative", "type": "boolean", "description": "Flip the cone direction (optional, default false)."},
			{"name": "width", "type": "integer", "description": "The width of the cone base."},
			{"name": "height", "type": "integer", "description": "The height of the cone."},
			{"name": "depth", "type": "integer", "description": "The depth of the cone base."},
			{"name": "color", "type": "integer", "description": "The color index (optional, default 1)."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_shape_line_jsonhelp(lua_State* s) {
	const char *json = R"({
		"name": "line",
		"summary": "Draw a line between two points in the volume.",
		"parameters": [
			{"name": "volume", "type": "volume", "description": "The volume to draw in."},
			{"name": "start", "type": "ivec3", "description": "The start position."},
			{"name": "end", "type": "ivec3", "description": "The end position."},
			{"name": "color", "type": "integer", "description": "The color index (optional, default 1)."},
			{"name": "thickness", "type": "integer", "description": "The line thickness (optional, default 1)."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_shape_stippledline_jsonhelp(lua_State* s) {
	const char *json = R"({
		"name": "stippledLine",
		"summary": "Draw a stippled line between two points in the volume.",
		"parameters": [
			{"name": "volume", "type": "volume", "description": "The volume to draw in."},
			{"name": "start", "type": "ivec3", "description": "The start position."},
			{"name": "end", "type": "ivec3", "description": "The end position."},
			{"name": "color", "type": "integer", "description": "The color index (optional, default 1)."},
			{"name": "pattern", "type": "string", "description": "A repeating stipple pattern string where '1' draws and '0' skips (optional, default '1')."},
			{"name": "skipFirst", "type": "boolean", "description": "Skip the first visited voxel (optional, default false)."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_shape_bezier_jsonhelp(lua_State* s) {
	const char *json = R"({
		"name": "bezier",
		"summary": "Draw a quadratic bezier curve in the volume.",
		"parameters": [
			{"name": "volume", "type": "volume", "description": "The volume to draw in."},
			{"name": "start", "type": "ivec3", "description": "The start position."},
			{"name": "end", "type": "ivec3", "description": "The end position."},
			{"name": "control", "type": "ivec3", "description": "The control point."},
			{"name": "color", "type": "integer", "description": "The color index (optional, default 1)."},
			{"name": "thickness", "type": "integer", "description": "The line thickness (optional, default 1)."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_shape_beziersegment_jsonhelp(lua_State* s) {
	const char *json = R"({
		"name": "bezierSegment",
		"summary": "Draw a stippled quadratic bezier segment in the volume.",
		"parameters": [
			{"name": "volume", "type": "volume", "description": "The volume to draw in."},
			{"name": "start", "type": "ivec3", "description": "The start position."},
			{"name": "end", "type": "ivec3", "description": "The end position."},
			{"name": "control", "type": "ivec3", "description": "The control point."},
			{"name": "color", "type": "integer", "description": "The color index (optional, default 1)."},
			{"name": "pattern", "type": "string", "description": "A repeating stipple pattern string where '1' draws and '0' skips (optional, default '1')."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_shape_circle_jsonhelp(lua_State* s) {
	const char *json = R"({
		"name": "circle",
		"summary": "Create a hollow cylinder (tube) shape in the volume.",
		"parameters": [
			{"name": "volume", "type": "volume", "description": "The volume to draw in."},
			{"name": "centerBottom", "type": "vec3", "description": "The center bottom position."},
			{"name": "axis", "type": "string", "description": "The axis: 'x', 'y', or 'z' (default 'y')."},
			{"name": "width", "type": "integer", "description": "The width of the ellipse cross-section."},
			{"name": "height", "type": "integer", "description": "The height of the cylinder."},
			{"name": "depth", "type": "integer", "description": "The depth of the ellipse cross-section."},
			{"name": "thickness", "type": "integer", "description": "The wall thickness in voxels (optional, default 1)."},
			{"name": "color", "type": "integer", "description": "The color index (optional, default 1)."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

// Noise jsonhelp functions
static int luaVoxel_lsystem_generate_jsonhelp(lua_State* s) {
	const char *json = R"({
		"name": "generate",
		"summary": "Generate voxels using an L-system (Lindenmayer system). The L-system is executed to completion and the result is placed into the given volume.",
		"parameters": [
			{"name": "volume", "type": "volume", "description": "The volume to place the L-system result into."},
			{"name": "axiom", "type": "string", "description": "The initial axiom string (e.g. 'X' or 'F')."},
			{"name": "rules", "type": "string", "description": "The production rules in format '{ A rule } { B rule }' (e.g. '{ X F[+X][-X] } { F FF }')."},
			{"name": "colorIndex", "type": "integer", "description": "The initial palette color index (optional, default 0)."},
			{"name": "angle", "type": "number", "description": "The rotation angle in degrees (optional, default 25)."},
			{"name": "length", "type": "number", "description": "The line length per step (optional, default 1)."},
			{"name": "width", "type": "number", "description": "The initial line width (optional, default 1)."},
			{"name": "widthIncrement", "type": "number", "description": "Width change per '#' or '!' command (optional, default 0.5)."},
			{"name": "iterations", "type": "integer", "description": "Number of rule expansion iterations (optional, default 4)."},
			{"name": "leafRadius", "type": "number", "description": "Radius for leaf spheres (optional, default 8)."},
			{"name": "posX", "type": "integer", "description": "X position offset (optional, default 0)."},
			{"name": "posY", "type": "integer", "description": "Y position offset (optional, default 0)."},
			{"name": "posZ", "type": "integer", "description": "Z position offset (optional, default 0)."},
			{"name": "options", "type": "table", "description": "Optional settings: lengthScale (default 1), minLength (default 0.5), angleVariation in degrees (default 0), seed (default 1), leafColor palette index (default -1 uses current voxel). A template table can be passed directly."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_lsystem_templates_jsonhelp(lua_State* s) {
	const char *json = R"({
		"name": "templates",
		"summary": "Get all built-in L-system templates. Each template contains name, description, axiom, rules, angle, length, width, widthIncrement, iterations, leafRadius, lengthScale, minLength, angleVariation (degrees), seed, and leafColor.",
		"parameters": [],
		"returns": [
			{"type": "table", "description": "An array of template tables with fields: name, description, axiom, rules, angle, length, width, widthIncrement, iterations, leafRadius, lengthScale, minLength, angleVariation (degrees), seed, leafColor."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_lsystem_commands_jsonhelp(lua_State* s) {
	const char *json = R"({
		"name": "commands",
		"summary": "Get the list of available L-system turtle commands and their descriptions.",
		"parameters": [],
		"returns": [
			{"type": "table", "description": "An array of command tables with fields: command (single character), description."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_genland_jsonhelp(lua_State* s) {
	const char *json = R"({
		"name": "genland",
		"summary": "Generate procedural terrain.",
		"parameters": [
			{"name": "seed", "type": "integer", "description": "Random seed (optional, default 0)."},
			{"name": "size", "type": "integer", "description": "Terrain size (optional, default 256)."},
			{"name": "height", "type": "integer", "description": "Volume height clip (optional, default 64)."},
			{"name": "octaves", "type": "integer", "description": "Noise octaves (optional, default 10)."},
			{"name": "smoothing", "type": "number", "description": "Shadow smoothing iterations (optional, default 1)."},
			{"name": "persistence", "type": "number", "description": "Octave amplitude falloff (optional, default 0.4)."},
			{"name": "amplitude", "type": "number", "description": "Height noise strength from baseHeight (optional, default 20)."},
			{"name": "baseHeight", "type": "number", "description": "Average column height before noise (optional, default 28)."},
			{"name": "riverWidth", "type": "number", "description": "River width (optional, default 0.02)."},
			{"name": "numRivers", "type": "integer", "description": "Number of rivers across the map (optional, default 1)."},
			{"name": "riverPhase", "type": "number", "description": "Horizontal river start position 0-1 (optional, default 0.75)."},
			{"name": "riverMeander", "type": "number", "description": "River path winding strength (optional, default 4)."},
			{"name": "freqGround", "type": "number", "description": "Ground frequency (optional, default 9.5)."},
			{"name": "freqRiver", "type": "number", "description": "River frequency (optional, default 13.2)."},
			{"name": "grassBias", "type": "number", "description": "Grass tint bias, positive = more grass (optional, default 0)."},
			{"name": "offsetX", "type": "integer", "description": "X offset (optional, default 0)."},
			{"name": "offsetZ", "type": "integer", "description": "Z offset (optional, default 0)."},
			{"name": "shadow", "type": "boolean", "description": "Add shadows (optional, default true)."},
			{"name": "shadowFactor", "type": "integer", "description": "Shadow strength 0-255 (optional, default 32)."},
			{"name": "river", "type": "boolean", "description": "Add rivers (optional, default true)."},
			{"name": "ambience", "type": "boolean", "description": "Add ambient lighting (optional, default true)."},
			{"name": "ambienceFactor", "type": "number", "description": "Ambient color scale (optional, default 0.3)."},
			{"name": "groundColor", "type": "integer", "description": "Ground color palette index (optional)."},
			{"name": "grassColor", "type": "integer", "description": "Grass color palette index (optional)."},
			{"name": "grass2Color", "type": "integer", "description": "Secondary grass color palette index (optional)."},
			{"name": "waterColor", "type": "integer", "description": "Water color palette index (optional)."}
		],
		"returns": [
			{"type": "node", "description": "The generated terrain node."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

void luaVoxel_prepareState(lua_State* s) {
	scenegraph::registerLuaBindings(s);
	voxelformat::registerLuaImportBindings(s);

	static const clua_Reg shapeFuncs[] = {
		{"cylinder", luaVoxel_shape_cylinder, luaVoxel_shape_cylinder_jsonhelp},
		{"torus", luaVoxel_shape_torus, luaVoxel_shape_torus_jsonhelp},
		{"ellipse", luaVoxel_shape_ellipse, luaVoxel_shape_ellipse_jsonhelp},
		{"dome", luaVoxel_shape_dome, luaVoxel_shape_dome_jsonhelp},
		{"cube", luaVoxel_shape_cube, luaVoxel_shape_cube_jsonhelp},
		{"cone", luaVoxel_shape_cone, luaVoxel_shape_cone_jsonhelp},
		{"line", luaVoxel_shape_line, luaVoxel_shape_line_jsonhelp},
		{"stippledLine", luaVoxel_shape_stippledline, luaVoxel_shape_stippledline_jsonhelp},
		{"bezier", luaVoxel_shape_bezier, luaVoxel_shape_bezier_jsonhelp},
		{"bezierSegment", luaVoxel_shape_beziersegment, luaVoxel_shape_beziersegment_jsonhelp},
		{"circle", luaVoxel_shape_circle, luaVoxel_shape_circle_jsonhelp},
		{nullptr, nullptr, nullptr}
	};
	clua_registerfuncsglobal(s, shapeFuncs, luaVoxel_metashape(), "g_shape");

	static const clua_Reg algorithmFuncs[] = {
		{"genland", luaVoxel_genland, luaVoxel_genland_jsonhelp},
		{nullptr, nullptr, nullptr}
	};
	clua_addfuncs(s, algorithmFuncs, luaVoxel_metaalgorithm());

	static const clua_Reg lsystemFuncs[] = {
		{"generate", luaVoxel_lsystem_generate, luaVoxel_lsystem_generate_jsonhelp},
		{"templates", luaVoxel_lsystem_templates, luaVoxel_lsystem_templates_jsonhelp},
		{"commands", luaVoxel_lsystem_commands, luaVoxel_lsystem_commands_jsonhelp},
		{nullptr, nullptr, nullptr}
	};
	clua_registerfuncsglobal(s, lsystemFuncs, luaVoxel_metalsystem(), "g_lsystem");


}

LUAApi::LUAApi(const io::FilesystemPtr &filesystem) : _filesystem(filesystem) {
}

bool LUAApi::init() {
	luaVoxel_setGlobalData(_lua, luaVoxel_globaldirtyregions(), &_dirtyRegions);
	luaVoxel_prepareState(_lua);
	return true;
}

ScriptState LUAApi::update(double nowSeconds) {
	if (_scriptStillRunning) {
		int nres = 0;
		const int error = lua_resume(_lua, nullptr, _nargs, &nres);
		_nargs = 0;
		if (error == LUA_OK) {
			_scriptStillRunning = false;
			lua_gc(_lua, LUA_GCCOLLECT, 0);
			return ScriptState::Finished;
		} else if (error != LUA_YIELD) {
			const char *msg = lua_tostring(_lua, -1);
			luaL_traceback(_lua, _lua, msg, 1);
			lua_pop(_lua, 1);
			Log::error("Error running script: %s", lua_tostring(_lua, -1));
			_scriptStillRunning = false;
			// Reset the Lua state after an error to prevent "cannot resume dead coroutine" errors
			_lua.resetState();
			init();
			return ScriptState::Error;
		}
		return ScriptState::Running;
	}
	return ScriptState::Inactive;
}

void LUAApi::shutdown() {
	lua_gc(_lua, LUA_GCCOLLECT, 0);
	_lua.resetState();
}

core::String LUAApi::description(const core::String &luaScript) const {
	lua::LUA lua;
	if (!prepare(lua, luaScript)) {
		return "";
	}
	return description(lua);
}

core::String LUAApi::description(lua::LUA &lua) const {
	lua::StackChecker stackCheck(lua);
	// get description method
	lua_getglobal(lua, "description");
	if (!lua_isfunction(lua, -1)) {
		// this is no error - just no description...
		lua_pop(lua, 1);
		return "";
	}

	const int error = lua_pcall(lua, 0, 1, 0);
	if (error != LUA_OK) {
		Log::error("LUA generate description script: %s", lua_isstring(lua, -1) ? lua_tostring(lua, -1) : "Unknown Error");
		lua_pop(lua, 1);
		return "";
	}

	core::String desc;
	if (lua_isstring(lua, -1)) {
		desc = lua_tostring(lua, -1);
	} else {
		Log::error("Expected to get a string return value");
	}
	lua_pop(lua, 1);

	return desc;
}

bool LUAApi::prepare(lua::LUA &lua, const core::String &luaScript) const {
	lua::StackChecker stackCheck(lua);
	const int top = lua_gettop(lua);
	if (luaL_dostring(lua, luaScript.c_str())) {
		Log::error("%s", lua_tostring(lua, -1));
		lua_pop(lua, 1);
		return false;
	}
	lua_settop(lua, top);
	return true;
}

bool LUAApi::argumentInfo(const core::String& luaScript, core::DynamicArray<LUAParameterDescription>& params) {
	lua::LUA lua;
	if (!prepare(lua, luaScript)) {
		return false;
	}
	return argumentInfo(lua, params);
}

bool LUAApi::argumentInfo(lua::LUA &lua, core::DynamicArray<LUAParameterDescription>& params) {
	lua::StackChecker stackCheck(lua);
	const int preTop = lua_gettop(lua);

	// get arguments method
	lua_getglobal(lua, "arguments");
	if (!lua_isfunction(lua, -1)) {
		// this is no error - just no parameters are needed...
		lua_pop(lua, 1); // pop non-function
		return true;
	}

	// Call arguments() -> should push return values on stack
	const int error = lua_pcall(lua, 0, LUA_MULTRET, 0);
	if (error != LUA_OK) {
		const core::String &errorMsg = lua_isstring(lua, -1) ? lua_tostring(lua, -1) : "Unknown Error";
		lua.setError(errorMsg);
		Log::error("LUA arguments() error: %s", errorMsg.c_str());
		lua_pop(lua, 1); // pop error message
		return false;
	}

	const int retCount = lua_gettop(lua) - preTop;
	if (retCount <= 0) {
		// arguments() returned nothing - treat as optional
		return true;
	}

	// use ONLY the first returned value; pop the rest
	for (int i = 1; i < retCount; ++i) {
		lua_pop(lua, 1);
	}

	if (!lua_istable(lua, -1)) {
		const core::String &errorMsg = "Expected to get a table return value";
		Log::error("%s", errorMsg.c_str());
		lua.setError(errorMsg);
		lua_pop(lua, 1);
		return false;
	}

	const int args = (int)lua_rawlen(lua, -1);

	for (int i = 0; i < args; ++i) {
		lua_pushinteger(lua, i + 1); // lua starts at 1
		lua_gettable(lua, -2);
		if (!lua_istable(lua, -1)) {
			const core::String &errorMsg = core::String::format("Expected to return tables of { name = 'name', desc = 'description', type = 'int' } at %i", i);
			Log::error("%s", errorMsg.c_str());
			lua.setError(errorMsg);
			lua_settop(lua, preTop);
			return false;
		}

		core::String name = "";
		core::String description = "";
		core::String defaultValue = "";
		bool defaultSet = false;
		core::String enumValues = "";
		double minValue = 0.0;
		double maxValue = 100.0;
		bool minSet = false;
		bool maxSet = false;
		LUAParameterType type = LUAParameterType::Max;

		// iterate key/value pairs
		lua_pushnil(lua);					// push nil, so lua_next removes it from stack and puts (k, v) on stack
		while (lua_next(lua, -2) != 0) {	// -2, because we have table at -1
			// stack now: -1 = value, -2 = key
			core::String key;
			if (lua_type(lua, -2) == LUA_TSTRING) {
				key = lua_tostring(lua, -2);
			} else {
				Log::error("Invalid key found in argument list");
				lua_pop(lua, 1); // pop value
				continue;        // skip unsupported keys
			}
			core::String value;

			const int luaType = lua_type(lua, -1);
			if (luaType == LUA_TSTRING) {
				value = lua_tostring(lua, -1);
			} else if (luaType == LUA_TNUMBER) {
				value = core::String::format("%f", (float)lua_tonumber(lua, -1));
			} else if (luaType == LUA_TBOOLEAN) {
				value = lua_toboolean(lua, -1) ? "true" : "false";
			} else {
				Log::warn("Unsupported value type for key '%s' in argument '%s'", key.c_str(), name.c_str());
				lua_pop(lua, 1); // pop value
				continue;        // skip unsupported values
			}
			if (key == "name") {
				name = value;
			} else if (core::string::startsWith(key, "desc")) {
				description = value;
			} else if (core::string::startsWith(key, "enum")) {
				enumValues = value;
			} else if (key == "default") {
				defaultValue = value;
				defaultSet = true;
			} else if (core::string::startsWith(key, "min")) {
				minValue = value.toFloat();
				minSet = true;
			} else if (core::string::startsWith(key, "max")) {
				maxValue = value.toFloat();
				maxSet = true;
			} else if (key == "type") {
				if (core::string::startsWith(value, "int")) {
					type = LUAParameterType::Integer;
				} else if (value == "float") {
					type = LUAParameterType::Float;
				} else if (value == "colorindex") {
					type = LUAParameterType::ColorIndex;
					if (!minSet) {
						minValue = -1; // empty voxel is lua bindings
					}
					if (!maxSet) {
						maxValue = palette::PaletteMaxColors;
					}
					if (!defaultSet) {
						defaultValue = "1";
					}
				} else if (value == "hexcolor") {
					type = LUAParameterType::HexColor;
					if (!defaultSet) {
						defaultValue = "#FF00FF";
					}
				} else if (core::string::startsWith(value, "str")) {
					type = LUAParameterType::String;
				} else if (value == "file") {
					type = LUAParameterType::File;
				} else if (value == "enummulti") {
					type = LUAParameterType::EnumMulti;
				} else if (core::string::startsWith(value, "enum")) {
					type = LUAParameterType::Enum;
				} else if (core::string::startsWith(value, "bool")) {
					type = LUAParameterType::Boolean;
				} else {
					const core::String &errorMsg = core::String::format("Invalid type found: %s", value.c_str());
					Log::error("%s", errorMsg.c_str());
					lua.setError(errorMsg);
					lua_settop(lua, preTop);
					return false;
				}
			} else {
				Log::warn("Invalid key found: %s", key.c_str());
			}
			lua_pop(lua, 1); // remove value, keep key for lua_next
		}

		if (name.empty()) {
			const core::String &errorMsg = "No name = 'myname' key given";
			Log::error("%s", errorMsg.c_str());
			lua.setError(errorMsg);
			lua_settop(lua, preTop);
			return false;
		}

		if (type == LUAParameterType::Max) {
			const core::String &errorMsg = core::String::format("No type = 'int', 'float', 'str', 'bool', 'enum', 'enummulti', 'colorindex' or 'hexcolor' key given for '%s'", name.c_str());
			Log::error("%s", errorMsg.c_str());
			lua.setError(errorMsg);
			lua_settop(lua, preTop);
			return false;
		}

		if ((type == LUAParameterType::Enum || type == LUAParameterType::EnumMulti) && enumValues.empty()) {
			const core::String &errorMsg = core::String::format("No enum property given for argument '%s', but type is '%s'", name.c_str(),
																 type == LUAParameterType::EnumMulti ? "enummulti" : "enum");
			Log::error("%s", errorMsg.c_str());
			lua.setError(errorMsg);
			lua_settop(lua, preTop);
			return false;
		}

		params.emplace_back(name, description, defaultValue, enumValues, minValue, maxValue, type);
		lua_pop(lua, 1); // remove table
	}
	lua_pop(lua, 1); // pop return table
	return true;
}

bool luaVoxel_pushargs(lua_State* s, const core::DynamicArray<core::String>& args, const core::DynamicArray<LUAParameterDescription>& argsInfo, const palette::Palette &palette) {
	if (!lua_checkstack(s, (int)argsInfo.size())) {
		Log::error("Failed to grow lua stack for %i arguments", (int)argsInfo.size());
		return false;
	}
	for (size_t i = 0u; i < argsInfo.size(); ++i) {
		const LUAParameterDescription &d = argsInfo[i];
		const core::String &arg = args.size() > i ? args[i] : d.defaultValue;
		switch (d.type) {
		case LUAParameterType::Enum:
		case LUAParameterType::String:
		case LUAParameterType::File:
			lua_pushstring(s, arg.c_str());
			break;
		case LUAParameterType::EnumMulti: {
			core::DynamicArray<core::String> selected;
			core::string::splitString(arg, selected, ",");
			lua_createtable(s, (int)selected.size(), 0);
			for (int j = 0; j < (int)selected.size(); ++j) {
				lua_pushstring(s, selected[j].c_str());
				lua_rawseti(s, -2, j + 1);
			}
			break;
		}
		case LUAParameterType::Boolean: {
			const bool val = core::string::toBool(arg);
			lua_pushboolean(s, val ? 1 : 0);
			break;
		}
		case LUAParameterType::ColorIndex:
		case LUAParameterType::Integer:
			lua_pushinteger(s, math::clamp(core::string::toInt(arg), (int)d.minValue, (int)d.maxValue));
			break;
		case LUAParameterType::Float:
			lua_pushnumber(s, math::clamp(core::string::toFloat(arg), (float)d.minValue, (float)d.maxValue));
			break;
		case LUAParameterType::HexColor: {
			uint8_t r, g, b, a;
			if (core::string::parseHex(arg.c_str(), r, g, b, a) < 0) {
				Log::error("Invalid hex color value: %s", arg.c_str());
				return false;
			}
			const color::RGBA rgba(r, g, b, a);
			const int idx = palette.getClosestMatch(rgba);
			lua_pushinteger(s, idx < 0 ? 0 : idx);
			break;
		}
		case LUAParameterType::Max:
			Log::error("Invalid argument type");
			return false;
		}
	}
	return true;
}

core::String LUAApi::load(const core::String& scriptName) const {
	core::String filename = scriptName;
	io::normalizePath(filename);
	if (!_filesystem->exists(filename)) {
		if (core::string::extractExtension(filename) != "lua") {
			filename.append(".lua");
		}
		filename = core::string::path("scripts", filename);
	}
#if LUA_VERSION_NUM < 504
	core::String luaStr = _filesystem->load(filename);
	return core::string::replaceAll(luaStr, "<const>", "");
#else
	return _filesystem->load(filename);
#endif
}

core::DynamicArray<LUAScript> LUAApi::listScripts() const {
	core::DynamicArray<LUAScript> scripts;
	core::DynamicArray<io::FilesystemEntry> entities;
	_filesystem->list("scripts", entities, "*.lua");
	scripts.reserve(entities.size());
	for (const auto& e : entities) {
		const core::String path = core::string::path("scripts", e.name);
		LUAScript script;
		script.filename = e.name;
		scripts.emplace_back(core::move(script));
	}
	return scripts;
}

bool LUAApi::reloadScriptParameters(voxelgenerator::LUAScript &s) {
	return reloadScriptParameters(s, load(s.filename));
}

bool LUAApi::reloadScriptParameters(voxelgenerator::LUAScript &s, const core::String &luaScript) {
	lua::StackChecker stackCheck(_lua);
	s.valid = false;
	s.parameterDescription.clear();
	s.parameters.clear();
	s.enumValues.clear();

	if (luaScript.empty() || !prepare(_lua, luaScript)) {
		return false;
	}
	if (!argumentInfo(_lua, s.parameterDescription)) {
		return false;
	}
	const int parameterCount = (int)s.parameterDescription.size();
	s.parameters.resize(parameterCount);
	s.enumValues.resize(parameterCount);
	for (int i = 0; i < parameterCount; ++i) {
		const voxelgenerator::LUAParameterDescription &p = s.parameterDescription[i];
		s.parameters[i] = p.defaultValue;
		s.enumValues[i] = p.enumValues;
	}
	s.desc = description(_lua);
	s.cached = true;
	s.valid = true;
	return true;
}

bool LUAApi::exec(const core::String &luaScript, scenegraph::SceneGraph &sceneGraph, int nodeId,
						const voxel::Region &region, const voxel::Voxel &voxel,
						const core::DynamicArray<core::String> &args) {
	if (_scriptStillRunning) {
		Log::error("Script is still running");
		return false;
	}

	_dirtyRegions.clear();

	_argsInfo.clear();
	if (!argumentInfo(luaScript, _argsInfo)) {
		Log::error("Failed to get argument details");
		return false;
	}

	if (!args.empty() && args[0] == "help") {
		Log::info("Parameter description");
		for (const auto& e : _argsInfo) {
			Log::info(" %s: %s (default: '%s')", e.name.c_str(), e.description.c_str(), e.defaultValue.c_str());
		}
		return true;
	}

	scenegraph::SceneGraphNode &node = sceneGraph.node(nodeId);
	voxel::RawVolume *v = node.volume();
	if (v == nullptr) {
		Log::error("Node %i has no volume", nodeId);
		return false;
	}

	lua_State *s = _lua.state();
	luaVoxel_setGlobalData(s, luaVoxel_globalscenegraph(), &sceneGraph);

	lua_pushinteger(s, nodeId);
	lua_setglobal(s, luaVoxel_globalnodeid());

	// load and run once to initialize the global variables
	if (luaL_dostring(s, luaScript.c_str())) {
		Log::error("Failed to load and run the lua script: %s", lua_tostring(s, -1));
		// Reset the Lua state after a loading error to ensure clean state for next execution
		_lua.resetState();
		init();
		return false;
	}

	// get main(node, region, color) method
	lua_getglobal(s, "main");
	if (!lua_isfunction(s, -1)) {
		Log::error("LUA generator: no main(node, region, color) function found in '%s'", luaScript.c_str());
		lua_pop(s, 1); // pop the non-function value from the stack
		return false;
	}

	// first parameter is scene node
	if (luaVoxel_pushscenegraphnode(s, node) == 0) {
		Log::error("Failed to push scene graph node");
		lua_pop(s, 1); // pop the main function
		return false;
	}

	// second parameter is the region to operate on
	if (luaVoxel_pushregion(s, region) == 0) {
		Log::error("Failed to push region");
		lua_pop(s, 2); // pop the main function and node
		return false;
	}

	// third parameter is the current color
	lua_pushinteger(s, voxel.getColor());

#if GENERATOR_LUA_SANTITY > 0
	if (!lua_isfunction(s, -4)) {
		Log::error("LUA generate: expected to find the main function");
		return false;
	}
	if (luaL_testudata(s, -3, luaVoxel_metascenegraphnode()) == nullptr) {
		Log::error("LUA generate: expected to find scene graph node");
		return false;
	}
	if (!luaVoxel_isregion(s, -2)) {
		Log::error("LUA generate: expected to find region");
		return false;
	}
	if (!lua_isnumber(s, -1)) {
		Log::error("LUA generate: expected to find color");
		return false;
	}
#endif

	if (!luaVoxel_pushargs(s, args, _argsInfo, node.palette())) {
		Log::error("Failed to execute main() function with the given number of arguments. Try calling with 'help' as parameter");
		lua_pop(s, 4); // pop the main function, node, region, and color
		return false;
	}

	_scriptStillRunning = true;
	_nargs = 3 + _argsInfo.size();

	return true;
}

const char *luaParameterTypeName(LUAParameterType type) {
	switch (type) {
	case LUAParameterType::String:
		return "string";
	case LUAParameterType::Integer:
		return "int";
	case LUAParameterType::Float:
		return "float";
	case LUAParameterType::Boolean:
		return "bool";
	case LUAParameterType::ColorIndex:
		return "colorindex";
	case LUAParameterType::Enum:
		return "enum";
	case LUAParameterType::EnumMulti:
		return "enummulti";
	case LUAParameterType::File:
		return "file";
	case LUAParameterType::HexColor:
		return "hexcolor";
	case LUAParameterType::Max:
		break;
	}
	return "string";
}

void luaParameterEnumValues(const core::String &enumValues, core::DynamicArray<core::String> &out) {
	out.clear();
	if (enumValues.empty()) {
		return;
	}
	const core::String normalized = core::string::replaceAll(enumValues, core::String(";"), ",");
	core::DynamicArray<core::String> values;
	core::string::splitString(normalized, values, ",");
	out.reserve(values.size());
	for (core::String &v : values) {
		v = v.trim();
		if (!v.empty()) {
			out.emplace_back(core::move(v));
		}
	}
}

static json::Json parameterToJson(const LUAParameterDescription &param) {
	json::Json json = json::Json::object();
	json.set("name", param.name);
	json.set("type", luaParameterTypeName(param.type));
	json.set("description", param.description);
	if (param.type == LUAParameterType::Integer || param.type == LUAParameterType::ColorIndex) {
		json.set("default", core::String::format("%i", (int)core::string::toFloat(param.defaultValue)));
	} else {
		json.set("default", param.defaultValue);
	}
	if (!param.enumValues.empty()) {
		json::Json enums = json::Json::array();
		core::DynamicArray<core::String> tokens;
		luaParameterEnumValues(param.enumValues, tokens);
		for (const core::String &v : tokens) {
			enums.push(v);
		}
		json.set("enum", enums);
	}
	if (param.shouldClamp()) {
		json.set("min", param.minValue);
		json.set("max", param.maxValue);
	}
	return json;
}

bool LUAApi::scriptsJsonToStream(io::WriteStream &stream) {
	json::Json root = json::Json::object();
	json::Json scriptsJson = json::Json::array();
	core::DynamicArray<LUAScript> scripts = listScripts();
	for (LUAScript &script : scripts) {
		reloadScriptParameters(script);
		json::Json entry = json::Json::object();
		entry.set("name", script.filename);
		entry.set("valid", script.valid);
		entry.set("description", script.desc);
		json::Json parameters = json::Json::array();
		for (const LUAParameterDescription &param : script.parameterDescription) {
			parameters.push(parameterToJson(param));
		}
		entry.set("parameters", parameters);
		scriptsJson.push(entry);
	}
	root.set("scripts", scriptsJson);
	if (!stream.writeString(root.dump(), false)) {
		return false;
	}
	return stream.writeUInt8('\n');
}

bool LUAApi::apiJsonToStream(io::WriteStream &stream) const {
	lua_State *s = _lua.state();
	bool firstGlobal = true;

	if (!stream.writeString("{", false)) {
		return false;
	}

	// Iterate global table to find our registered globals (g_*)
	lua_pushglobaltable(s);
	lua_pushnil(s);
	while (lua_next(s, -2) != 0) {
		if (lua_type(s, -2) == LUA_TSTRING) {
			const char *name = lua_tostring(s, -2);
			// Only include our g_* globals and skip internal Lua globals
			if (name && name[0] == 'g' && name[1] == '_') {
				if (!firstGlobal) {
					if (!stream.writeString(",", false)) {
						lua_pop(s, 2); // pop value and global table
						return false;
					}
				}
				firstGlobal = false;

				core::String header = core::String::format("\"%s\":{\"type\":\"global\",\"methods\":[", name);
				if (!stream.writeString(header.c_str(), false)) {
					lua_pop(s, 2);
					return false;
				}

				// Find the corresponding metatable name for this global
				core::String metaName;
				if (SDL_strcmp(name, "g_scenegraph") == 0) {
					metaName = luaVoxel_metascenegraph();
				} else if (SDL_strcmp(name, "g_region") == 0) {
					metaName = luaVoxel_metaregionglobal();
				} else if (SDL_strcmp(name, "g_palette") == 0) {
					metaName = luaVoxel_metapaletteglobal();
				} else if (SDL_strcmp(name, "g_normalpalette") == 0) {
					metaName = luaVoxel_metanormalpaletteglobal();
				} else if (SDL_strcmp(name, "g_noise") == 0) {
					metaName = luaVoxel_metanoise();
				} else if (SDL_strcmp(name, "g_shape") == 0) {
					metaName = luaVoxel_metashape();
				} else if (SDL_strcmp(name, "g_import") == 0) {
					metaName = voxelformat::luaImporterMeta();
				} else if (SDL_strcmp(name, "g_lsystem") == 0) {
					metaName = luaVoxel_metalsystem();
				} else if (SDL_strcmp(name, "g_algorithm") == 0) {
					metaName = luaVoxel_metaalgorithm();
				} else if (SDL_strcmp(name, "g_sculpt") == 0) {
					metaName = luaVoxel_metasculpt();
				} else if (SDL_strcmp(name, "g_font") == 0) {
					metaName = luaVoxel_metavoxelfontglobal();
				} else if (SDL_strcmp(name, "g_sparsevolume") == 0) {
					metaName = luaVoxel_metasparsevolumeglobal();
				} else if (SDL_strcmp(name, "g_http") == 0) {
					metaName = clua_metahttp();
				} else if (SDL_strcmp(name, "g_io") == 0) {
					metaName = clua_metaio();
				} else if (SDL_strcmp(name, "g_vec2") == 0) {
					metaName = core::String::format("%s_global", clua_meta<math::Vec2f>::name());
				} else if (SDL_strcmp(name, "g_vec3") == 0) {
					metaName = core::String::format("%s_global", clua_meta<math::Vec3f>::name());
				} else if (SDL_strcmp(name, "g_vec4") == 0) {
					metaName = core::String::format("%s_global", clua_meta<math::Vec4f>::name());
				} else if (SDL_strcmp(name, "g_ivec2") == 0) {
					metaName = core::String::format("%s_global", clua_meta<math::Vec2i>::name());
				} else if (SDL_strcmp(name, "g_ivec3") == 0) {
					metaName = core::String::format("%s_global", clua_meta<math::Vec3i>::name());
				} else if (SDL_strcmp(name, "g_ivec4") == 0) {
					metaName = core::String::format("%s_global", clua_meta<math::Vec4i>::name());
				} else if (SDL_strcmp(name, "g_quat") == 0) {
					metaName = core::String::format("%s_global", clua_meta<math::Quatf>::name());
				} else if (SDL_strcmp(name, "g_var") == 0) {
					metaName = clua_metavar();
				} else if (SDL_strcmp(name, "g_log") == 0) {
					metaName = clua_metalog();
				} else if (SDL_strcmp(name, "g_cmd") == 0) {
					metaName = clua_metacmd();
				} else if (SDL_strcmp(name, "g_sys") == 0) {
					metaName = clua_metasys();
				}

				bool firstMethod = true;
				// Iterate through the table's methods
				if (lua_istable(s, -1)) {
					if (!clua_writejsonmethods(s, metaName.c_str(), stream, firstMethod)) {
						lua_pop(s, 2); // pop value, global table
						return false;
					}
				}

				if (!stream.writeString("]}", false)) {
					lua_pop(s, 2);
					return false;
				}
			}
		}
		lua_pop(s, 1);
	}
	lua_pop(s, 1); // pop global table

	// Add metatables info for object types by checking the registry
	struct MetaInfo {
		const char *name;
		const char *displayName;
	};
	const MetaInfo metas[] = {
		{luaVoxel_metavolumewrapper(), "volume"},
		{luaVoxel_metasparsevolume(), "sparsevolume"},
		{luaVoxel_metaregion(), "region"},
		{luaVoxel_metaregion_gc(), "region_gc"},
		{luaVoxel_metascenegraphnode(), "scenegraphnode"},
		{luaVoxel_metakeyframe(), "keyframe"},
		{luaVoxel_metapalette(), "palette"},
		{luaVoxel_metapalette_gc(), "palette_gc"},
		{luaVoxel_metanormalpalette(), "normalpalette"},
		{luaVoxel_metanormalpalette_gc(), "normalpalette_gc"},
		{luaVoxel_metavoxelfont(), "font"},
		{clua_metastream(), "stream"},
		{"httpRequest", "httpRequest"},
		{clua_meta<image::Image>::name(), "image"},
	};

	for (const auto &meta : metas) {
		luaL_getmetatable(s, meta.name);
		if (lua_istable(s, -1)) {
			if (!firstGlobal) {
				if (!stream.writeString(",", false)) {
					lua_pop(s, 1);
					return false;
				}
			}
			firstGlobal = false;

			core::String header = core::String::format("\"%s\":{\"type\":\"metatable\",\"metaname\":\"%s\",\"methods\":[",
				meta.displayName, meta.name);
			if (!stream.writeString(header.c_str(), false)) {
				lua_pop(s, 1);
				return false;
			}

			bool firstMethod = true;
			if (!clua_writejsonmethods(s, meta.name, stream, firstMethod)) {
				lua_pop(s, 1); // pop metatable
				return false;
			}

			if (!stream.writeString("]}", false)) {
				lua_pop(s, 1);
				return false;
			}
		}
		lua_pop(s, 1);
	}

	if (!stream.writeString("}\n", false)) {
		return false;
	}

	return true;
}

}

#undef GENERATOR_LUA_SANTITY
