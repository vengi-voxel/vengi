/**
 * @file
 */

#include "SceneGraphLUA.h"
#include "core/Unicode.h"
#include "math/Conversions.h"
#include "math/Vec2f.h"
#include "math/Vec3f.h"
#include "math/Vec4f.h"
#include "noise/Noise.h"
#include "noise/Simplex.h"
#include "scenegraph/SceneGraphNode.h"
#include "voxelfont/VoxelFont.h"
#include "voxelutil/Shadow.h"
#include "voxelutil/VolumeSculpt.h"

namespace scenegraph {

const char *luaVoxel_metaalgorithm() {
	return "__meta_algorithm";
}

const char *luaVoxel_metanoise() {
	return "__meta_noise";
}

const char *luaVoxel_metasculpt() {
	return "__meta_sculpt";
}

const char *luaVoxel_metavoxelfontglobal() {
	return "__meta_voxelfont_global";
}

const char *luaVoxel_metavoxelfont() {
	return "__meta_voxelfont";
}

namespace {

static voxelfont::VoxelFont* luaVoxel_toVoxelFont(lua_State* s, int n) {
	return *(voxelfont::VoxelFont**)clua_getudata<voxelfont::VoxelFont*>(s, n, luaVoxel_metavoxelfont());
}

static int luaVoxel_pushvoxelfont(lua_State* s, voxelfont::VoxelFont* font) {
	if (font == nullptr) {
		return clua_error(s, "No font given - can't push");
	}
	return clua_pushudata(s, font, luaVoxel_metavoxelfont());
}

static int luaVoxel_volumewrapper_text(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const voxel::Region &region = volume->region();
	const char *ttffont = lua_tostring(s, 2);
	const char *text = lua_tostring(s, 3);
	int x = (int)luaL_optinteger(s, 4, region.getLowerX());
	const int y = (int)luaL_optinteger(s, 5, region.getLowerY());
	const int z = (int)luaL_optinteger(s, 6, region.getLowerZ());
	const int size = (int)luaL_optinteger(s, 7, 16);
	const int thickness = (int)luaL_optinteger(s, 8, 1);
	const int spacing = (int)luaL_optinteger(s, 9, 0);
	voxelfont::VoxelFont font;
	if (!font.init(ttffont)) {
		clua_error(s, "Could not initialize font %s", ttffont);
	}
	const char **str = &text;
	math::Vec3i pos(x, y, z);
	const voxel::Voxel voxel = voxel::createVoxel(voxel::VoxelType::Generic, 0);
	for (int c = core::unicode::next(str); c != -1; c = core::unicode::next(str)) {
		pos.x += font.renderCharacter(c, size, thickness, pos, *volume, voxel);
		pos.x += spacing;
	}
	font.shutdown();
	return 0;
}

static math::Vec2f to_vec2(lua_State*s, int &n) {
	if (clua_isvec<math::Vec2f>(s, n)) {
		return clua_tovec<math::Vec2f>(s, n);
	}
	const float x = (float)lua_tonumber(s, n++);
	const float y = (float)luaL_optnumber(s, n++, x);
	return math::Vec2f(x, y);
}

static math::Vec3f to_vec3(lua_State*s, int &n) {
	if (clua_isvec<math::Vec3f>(s, n)) {
		return clua_tovec<math::Vec3f>(s, n);
	}
	const float x = (float)lua_tonumber(s, n++);
	const float y = (float)luaL_optnumber(s, n++, x);
	const float z = (float)luaL_optnumber(s, n++, y);
	return math::Vec3f(x, y, z);
}

static math::Vec4f to_vec4(lua_State*s, int &n) {
	if (clua_isvec<math::Vec4f>(s, n)) {
		return clua_tovec<math::Vec4f>(s, n);
	}
	const float x = (float)lua_tonumber(s, n++);
	const float y = (float)luaL_optnumber(s, n++, x);
	const float z = (float)luaL_optnumber(s, n++, y);
	const float w = (float)luaL_optnumber(s, n++, z);
	return math::Vec4f(x, y, z, w);
}

static int luaVoxel_noise_simplex2(lua_State* s) {
	int n = 1;
	lua_pushnumber(s, noise::noise(to_vec2(s, n)));
	return 1;
}

static int luaVoxel_noise_simplex3(lua_State* s) {
	int n = 1;
	lua_pushnumber(s, noise::noise(to_vec3(s, n)));
	return 1;
}

static int luaVoxel_noise_simplex4(lua_State* s) {
	int n = 1;
	lua_pushnumber(s, noise::noise(to_vec4(s, n)));
	return 1;
}

static int luaVoxel_noise_fBm2(lua_State* s) {
	int n = 1;
	const uint8_t octaves = luaL_optinteger(s, n + 1, 4);
	const float lacunarity = (float)luaL_optnumber(s, n + 2, 2.0f);
	const float gain = (float)luaL_optnumber(s, n + 3, 0.5f);
	lua_pushnumber(s, noise::fBm(to_vec2(s, n), octaves, lacunarity, gain));
	return 1;
}

static int luaVoxel_noise_fBm3(lua_State* s) {
	int n = 1;
	const uint8_t octaves = luaL_optinteger(s, n + 1, 4);
	const float lacunarity = (float)luaL_optnumber(s, n + 2, 2.0f);
	const float gain = (float)luaL_optnumber(s, n + 3, 0.5f);
	lua_pushnumber(s, noise::fBm(to_vec3(s, n), octaves, lacunarity, gain));
	return 1;
}

static int luaVoxel_noise_fBm4(lua_State* s) {
	int n = 1;
	const uint8_t octaves = luaL_optinteger(s, n + 1, 4);
	const float lacunarity = (float)luaL_optnumber(s, n + 2, 2.0f);
	const float gain = (float)luaL_optnumber(s, n + 3, 0.5f);
	lua_pushnumber(s, noise::fBm(to_vec4(s, n), octaves, lacunarity, gain));
	return 1;
}

static int luaVoxel_noise_voronoi(lua_State* s) {
	int n = 1;
	const math::Vec3f v = to_vec3(s, n);
	const float frequency = (float)luaL_optnumber(s, n + 1, 1.0f);
	const int seed = (int)luaL_optinteger(s, n + 2, 0);
	bool enableDistance = clua_optboolean(s, n + 3, true);
	lua_pushnumber(s, noise::Noise().voronoi(v, enableDistance, frequency, seed));
	return 1;
}

static int luaVoxel_noise_swissturbulence(lua_State* s) {
	int n = 1;
	const math::Vec2f v = to_vec2(s, n);
	const float offset = (float)luaL_optnumber(s, n + 1, 1.0f);
	const uint8_t octaves = luaL_optinteger(s, n + 2, 4);
	const float lacunarity = (float)luaL_optnumber(s, n + 3, 2.0f);
	const float gain = (float)luaL_optnumber(s, n + 4, 0.6f);
	const float warp = (float)luaL_optnumber(s, n + 5, 0.15f);
	lua_pushnumber(s, noise::Noise().swissTurbulence(v, offset, octaves, lacunarity, gain, warp));
	return 1;
}

static int luaVoxel_noise_ridgedMF2(lua_State* s) {
	int n = 1;
	const math::Vec2f v = to_vec2(s, n);
	const float ridgeOffset = (float)luaL_optnumber(s, n + 1, 1.0f);
	const uint8_t octaves = luaL_optinteger(s, n + 2, 4);
	const float lacunarity = (float)luaL_optnumber(s, n + 3, 2.0f);
	const float gain = (float)luaL_optnumber(s, n + 4, 0.5f);
	lua_pushnumber(s, noise::ridgedMF(v, ridgeOffset, octaves, lacunarity, gain));
	return 1;
}

static int luaVoxel_noise_ridgedMF3(lua_State* s) {
	int n = 1;
	const math::Vec3f v = to_vec3(s, n);
	const float ridgeOffset = (float)luaL_optnumber(s, n + 1, 1.0f);
	const uint8_t octaves = luaL_optinteger(s, n + 2, 4);
	const float lacunarity = (float)luaL_optnumber(s, n + 3, 2.0f);
	const float gain = (float)luaL_optnumber(s, n + 4, 0.5f);
	lua_pushnumber(s, noise::ridgedMF(v, ridgeOffset, octaves, lacunarity, gain));
	return 1;
}

static int luaVoxel_noise_ridgedMF4(lua_State* s) {
	int n = 1;
	const math::Vec4f v = to_vec4(s, n);
	const float ridgeOffset = (float)luaL_optnumber(s, n + 1, 1.0f);
	const uint8_t octaves = luaL_optinteger(s, n + 2, 4);
	const float lacunarity = (float)luaL_optnumber(s, n + 3, 2.0f);
	const float gain = (float)luaL_optnumber(s, n + 4, 0.5f);
	lua_pushnumber(s, noise::ridgedMF(v, ridgeOffset, octaves, lacunarity, gain));
	return 1;
}

static int luaVoxel_noise_worley2(lua_State* s) {
	int n = 1;
	lua_pushnumber(s, noise::worleyNoise(to_vec2(s, n)));
	return 1;
}

static int luaVoxel_noise_worley3(lua_State* s) {
	int n = 1;
	lua_pushnumber(s, noise::worleyNoise(to_vec3(s, n)));
	return 1;
}

// LSystem bindings

static int luaVoxel_shadow(lua_State *s) {
	const LuaRawVolumeWrapper* volume = luaVoxel_tovolumewrapper(s, 1);
	const int lightStep = (int)luaL_optinteger(s, 2, 8);
	voxelutil::shadow(*volume, volume->node()->palette(), lightStep);
	return 0;
}

// Sculpt bindings

static int luaVoxel_sculpt_erode(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const float strength = (float)luaL_optnumber(s, 2, 0.5);
	const int iterations = (int)luaL_optinteger(s, 3, 1);
	const int changed = voxelutil::sculptErode(*volume->volume(), volume->volume()->region(), strength, iterations);
	lua_pushinteger(s, changed);
	return 1;
}

static int luaVoxel_sculpt_erode_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "erode",
		"summary": "Erode surface voxels based on their solid face-neighbor count. Voxels with fewer neighbors are more exposed and get removed first.",
		"parameters": [
			{"name": "volume", "type": "volume", "description": "The volume to erode."},
			{"name": "strength", "type": "number", "description": "Erosion strength in [0, 1] (optional, default 0.5)."},
			{"name": "iterations", "type": "integer", "description": "Number of erosion passes (optional, default 1)."}
		],
		"returns": [
			{"type": "integer", "description": "Number of voxels changed."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_sculpt_grow(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const float strength = (float)luaL_optnumber(s, 2, 0.5);
	const int iterations = (int)luaL_optinteger(s, 3, 1);
	const int color = (int)luaL_optinteger(s, 4, 1);
	const voxel::Voxel fillVoxel = voxel::createVoxel(voxel::VoxelType::Generic, color);
	const int changed =
		voxelutil::sculptGrow(*volume->volume(), volume->volume()->region(), strength, iterations, fillVoxel);
	lua_pushinteger(s, changed);
	return 1;
}

static int luaVoxel_sculpt_grow_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "grow",
		"summary": "Grow into air positions adjacent to the surface. Air with more solid neighbors fills first.",
		"parameters": [
			{"name": "volume", "type": "volume", "description": "The volume to grow."},
			{"name": "strength", "type": "number", "description": "Growth strength in [0, 1] (optional, default 0.5)."},
			{"name": "iterations", "type": "integer", "description": "Number of growth passes (optional, default 1)."},
			{"name": "color", "type": "integer", "description": "Palette color index for new voxels (optional, default 1)."}
		],
		"returns": [
			{"type": "integer", "description": "Number of voxels changed."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_sculpt_flatten(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const voxel::FaceNames face = luaVoxel_getFace(s, 2);
	const int iterations = (int)luaL_optinteger(s, 3, 1);
	const int changed = voxelutil::sculptFlatten(*volume->volume(), volume->volume()->region(), face, iterations);
	lua_pushinteger(s, changed);
	return 1;
}

static int luaVoxel_sculpt_flatten_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "flatten",
		"summary": "Flatten by peeling layers from the outermost surface along a face normal direction.",
		"parameters": [
			{"name": "volume", "type": "volume", "description": "The volume to flatten."},
			{"name": "face", "type": "string", "description": "Face direction: 'up', 'down', 'left', 'right', 'front', 'back'."},
			{"name": "iterations", "type": "integer", "description": "Number of layers to peel (optional, default 1)."}
		],
		"returns": [
			{"type": "integer", "description": "Number of voxels changed."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_sculpt_smoothadditive(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const voxel::FaceNames face = luaVoxel_getFace(s, 2);
	const int heightThreshold = (int)luaL_optinteger(s, 3, 1);
	const int iterations = (int)luaL_optinteger(s, 4, 1);
	const int color = (int)luaL_optinteger(s, 5, 1);
	const voxel::Voxel fillVoxel = voxel::createVoxel(voxel::VoxelType::Generic, color);
	const int changed = voxelutil::sculptSmoothAdditive(*volume->volume(), volume->volume()->region(), face,
														heightThreshold, iterations, fillVoxel);
	lua_pushinteger(s, changed);
	return 1;
}

static int luaVoxel_sculpt_smoothadditive_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "smoothadditive",
		"summary": "Fill height gaps by scanning layers along a face normal. Air voxels on solid ground get filled when a neighbor column is significantly taller. Each iteration adds at most one voxel per column.",
		"parameters": [
			{"name": "volume", "type": "volume", "description": "The volume to smooth."},
			{"name": "face", "type": "string", "description": "Face direction defining 'up': 'up', 'down', 'left', 'right', 'front', 'back'."},
			{"name": "heightThreshold", "type": "integer", "description": "Minimum height difference in voxels for filling (optional, default 1). 1 = aggressive, higher = conservative."},
			{"name": "iterations", "type": "integer", "description": "Number of smoothing passes (optional, default 1). Each pass adds at most one voxel per column."},
			{"name": "color", "type": "integer", "description": "Palette color index for new voxels (optional, default 1)."}
		],
		"returns": [
			{"type": "integer", "description": "Number of voxels changed."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_sculpt_smootherode(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const voxel::FaceNames face = luaVoxel_getFace(s, 2);
	const int iterations = (int)luaL_optinteger(s, 3, 1);
	const bool preserveTopHeight = lua_toboolean(s, 4) != 0;
	const int trimPerStep = (int)luaL_optinteger(s, 5, 1);
	const int changed = voxelutil::sculptSmoothErode(*volume->volume(), volume->volume()->region(), face, iterations, preserveTopHeight, trimPerStep);
	lua_pushinteger(s, changed);
	return 1;
}

static int luaVoxel_sculpt_smootherode_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "smootherode",
		"summary": "Remove edge voxels from the top of columns along a face normal. Scans top-to-bottom, removing top-of-column voxels that have fewer than 4 solid planar neighbors. Each iteration removes at most one voxel per column.",
		"parameters": [
			{"name": "volume", "type": "volume", "description": "The volume to erode."},
			{"name": "face", "type": "string", "description": "Face direction defining 'up': 'up', 'down', 'left', 'right', 'front', 'back'."},
			{"name": "iterations", "type": "integer", "description": "Number of erosion passes (optional, default 1). Each pass removes at most one voxel per column."},
			{"name": "preserveTopHeight", "type": "boolean", "description": "If true, use island-based slope trimming to create pyramid shapes instead of uniform erosion (optional, default false)."},
			{"name": "trimPerStep", "type": "integer", "description": "When preserveTopHeight is true, number of voxels trimmed per unit distance from island center (optional, default 1). Higher values create steeper slopes."}
		],
		"returns": [
			{"type": "integer", "description": "Number of voxels changed."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_sculpt_bridgegap(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const int color = (int)luaL_optinteger(s, 2, 1);
	const voxel::Voxel fillVoxel = voxel::createVoxel(voxel::VoxelType::Generic, color);
	const int changed = voxelutil::sculptBridgeGap(*volume->volume(), volume->volume()->region(), fillVoxel);
	lua_pushinteger(s, changed);
	return 1;
}

static int luaVoxel_sculpt_bridgegap_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "bridgegap",
		"summary": "Connect boundary voxels by drawing 3D lines between all pairs, filling air along each line. Bridges gaps and cracks across openings.",
		"parameters": [
			{"name": "volume", "type": "volume", "description": "The volume to bridge."},
			{"name": "color", "type": "integer", "description": "Palette color index for new voxels (optional, default 1)."}
		],
		"returns": [
			{"type": "integer", "description": "Number of voxels changed."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_sculpt_squashtoplane(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const voxel::FaceNames face = luaVoxel_getFace(s, 2);
	const int planeCoord = (int)luaL_checkinteger(s, 3);
	const int changed = voxelutil::sculptSquashToPlane(*volume->volume(), volume->volume()->region(), face, planeCoord);
	lua_pushinteger(s, changed);
	return 1;
}

static int luaVoxel_sculpt_reskin(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	LuaRawVolumeWrapper *skinVolume = luaVoxel_tovolumewrapper(s, 2);
	const voxel::FaceNames face = luaVoxel_getFace(s, 3);
	const char *modeStr = luaL_optstring(s, 4, "blend");
	const char *followStr = luaL_optstring(s, 5, "voxel");
	const int skinDepth = (int)luaL_optinteger(s, 6, 0);
	const int surfaceOffset = (int)luaL_optinteger(s, 7, 0);

	voxelutil::ReskinConfig config;
	config.preview = false;

	if (core::string::iequals(modeStr, "replace")) {
		config.mode = voxelutil::ReskinMode::Replace;
	} else if (core::string::iequals(modeStr, "negate")) {
		config.mode = voxelutil::ReskinMode::Negate;
	} else {
		config.mode = voxelutil::ReskinMode::Blend;
	}

	if (core::string::iequals(followStr, "none")) {
		config.follow = voxelutil::ReskinFollow::None;
	} else if (core::string::iequals(followStr, "median")) {
		config.follow = voxelutil::ReskinFollow::Median;
	} else if (core::string::iequals(followStr, "corneraverage")) {
		config.follow = voxelutil::ReskinFollow::CornerAverage;
	} else {
		config.follow = voxelutil::ReskinFollow::Voxel;
	}

	const voxel::Region &skinRegion = skinVolume->volume()->region();
	// Auto-detect depth axis from thinnest dimension
	const math::Vec3i skinExtents = skinRegion.getUpperCorner() - skinRegion.getLowerCorner() + 1;
	if (skinExtents.x <= skinExtents.y && skinExtents.x <= skinExtents.z) {
		config.skinFace = voxel::FaceNames::PositiveX;
	} else if (skinExtents.z <= skinExtents.x && skinExtents.z <= skinExtents.y) {
		config.skinFace = voxel::FaceNames::PositiveZ;
	} else {
		config.skinFace = voxel::FaceNames::PositiveY;
	}
	const int depthIdx = math::getIndexForAxis(voxel::faceToAxis(config.skinFace));
	const int defaultDepth = skinExtents[depthIdx];
	config.skinDepth = skinDepth > 0 ? skinDepth : defaultDepth;
	config.zOffset = surfaceOffset;

	const int changed = voxelutil::sculptReskin(*volume->volume(), volume->volume()->region(),
												*skinVolume->volume(), face, config);
	lua_pushinteger(s, changed);
	return 1;
}

static int luaVoxel_sculpt_squashtoplane_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "squashtoplane",
		"summary": "Project all solid voxels onto a single plane. For each column along the face normal, if any voxel exists, one is placed at the plane coordinate. All others are removed.",
		"parameters": [
			{"name": "volume", "type": "volume", "description": "The volume to squash."},
			{"name": "face", "type": "string", "description": "Face direction defining the column axis: 'up', 'down', 'left', 'right', 'front', 'back'."},
			{"name": "planeCoord", "type": "integer", "description": "The coordinate along the face axis where voxels are projected to."}
		],
		"returns": [
			{"type": "integer", "description": "Number of voxels changed."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_sculpt_reskin_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "reskin",
		"summary": "Apply a skin volume (texture pattern) onto the selected surface. The skin tiles across the selection and can replace, blend, or carve voxels.",
		"parameters": [
			{"name": "volume", "type": "volume", "description": "The target volume to reskin."},
			{"name": "skin", "type": "volume", "description": "The skin volume providing the pattern."},
			{"name": "face", "type": "string", "description": "Face direction defining surface normal: 'up', 'down', 'left', 'right', 'front', 'back'."},
			{"name": "mode", "type": "string", "description": "Reskin mode: 'replace' (skin overwrites, air removes), 'blend' (skin overwrites, air preserves), 'negate' (skin removes, air preserves) (optional, default 'blend')."},
			{"name": "follow", "type": "string", "description": "Surface follow mode: 'none' (flat plane), 'median' (median height plane), 'voxel' (per-column), 'corneraverage' (bilinear from corners) (optional, default 'voxel')."},
			{"name": "skinDepth", "type": "integer", "description": "Number of skin layers to apply (optional, default: full skin Y-axis depth)."},
			{"name": "surfaceOffset", "type": "integer", "description": "Offset from surface: positive = above, negative = below (optional, default 0)."}
		],
		"returns": [
			{"type": "integer", "description": "Number of voxels changed."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_sculpt_smoothgaussian(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const voxel::FaceNames face = luaVoxel_getFace(s, 2);
	const int kernelSize = (int)luaL_optinteger(s, 3, 1);
	const float sigma = (float)luaL_optnumber(s, 4, 1.0);
	const int iterations = (int)luaL_optinteger(s, 5, 1);
	const int color = (int)luaL_optinteger(s, 6, 1);
	const voxel::Voxel fillVoxel = voxel::createVoxel(voxel::VoxelType::Generic, color);
	const int changed = voxelutil::sculptSmoothGaussian(*volume->volume(), volume->volume()->region(), face,
														kernelSize, sigma, iterations, fillVoxel);
	lua_pushinteger(s, changed);
	return 1;
}

static int luaVoxel_sculpt_smoothgaussian_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "smoothgaussian",
		"summary": "Blur the height map using a 2D Gaussian kernel along a face normal. Columns taller than the weighted average are trimmed, shorter ones are filled. Uses circular sampling within the kernel radius.",
		"parameters": [
			{"name": "volume", "type": "volume", "description": "The volume to smooth."},
			{"name": "face", "type": "string", "description": "Face direction defining 'up': 'up', 'down', 'left', 'right', 'front', 'back'."},
			{"name": "kernelSize", "type": "integer", "description": "Radius of the Gaussian kernel (optional, default 1). 1=3x3, 2=5x5, 3=7x7, 4=9x9."},
			{"name": "sigma", "type": "number", "description": "Standard deviation of the Gaussian bell curve (optional, default 1.0). Lower = sharper, higher = broader smoothing."},
			{"name": "iterations", "type": "integer", "description": "Number of blur passes (optional, default 1)."},
			{"name": "color", "type": "integer", "description": "Palette color index for new voxels (optional, default 1)."}
		],
		"returns": [
			{"type": "integer", "description": "Number of voxels changed."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static voxelutil::SmoothWallInterp luaVoxel_parseSmoothWallInterp(const char *str) {
	if (SDL_strcmp(str, "linear") == 0) {
		return voxelutil::SmoothWallInterp::Linear;
	}
	if (SDL_strcmp(str, "edgeaware") == 0) {
		return voxelutil::SmoothWallInterp::EdgeAware;
	}
	return voxelutil::SmoothWallInterp::InverseDistance;
}

static int luaVoxel_sculpt_smoothwall(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const voxel::FaceNames face = luaVoxel_getFace(s, 2);
	const int iterations = (int)luaL_optinteger(s, 3, 1);
	const int color = (int)luaL_optinteger(s, 4, 1);
	const int removeAboveDepth = (int)luaL_optinteger(s, 5, 0);
	const char *interpStr = luaL_optstring(s, 6, "inversedistance");
	const voxelutil::SmoothWallInterp interp = luaVoxel_parseSmoothWallInterp(interpStr);
	const bool fillHoles = lua_toboolean(s, 7) != 0 || lua_isnoneornil(s, 7);
	const voxel::Voxel fillVoxel = voxel::createVoxel(voxel::VoxelType::Generic, color);
	const int changed = voxelutil::sculptSmoothWall(*volume->volume(), volume->volume()->region(), face,
													iterations, fillVoxel, removeAboveDepth, interp, fillHoles);
	lua_pushinteger(s, changed);
	return 1;
}

static int luaVoxel_sculpt_smoothwall_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "smoothwall",
		"summary": "Smooth a wall surface by interpolating interior column heights from edge columns. For each interior (U,V) position, computes a target height from the nearest boundary columns in 4 directions. Edge columns are preserved for seamless blending.",
		"parameters": [
			{"name": "volume", "type": "volume", "description": "The volume to smooth."},
			{"name": "face", "type": "string", "description": "Face direction defining the surface normal: 'up', 'down', 'left', 'right', 'front', 'back'."},
			{"name": "iterations", "type": "integer", "description": "Number of smoothing passes (optional, default 1)."},
			{"name": "color", "type": "integer", "description": "Palette color index for new voxels (optional, default 1)."},
			{"name": "removeAboveDepth", "type": "integer", "description": "How many voxels above the smooth surface to clear (optional, default 0 = don't clear)."},
			{"name": "interpolation", "type": "string", "description": "Interpolation mode: 'linear', 'inversedistance' (default, smooth curves), or 'edgeaware' (follows sharp corners by favoring edges with similar height)."},
			{"name": "fillHoles", "type": "boolean", "description": "Fill enclosed empty areas with interpolated heights (optional, default true). When false, empty columns are skipped and only solid columns are smoothed."}
		],
		"returns": [
			{"type": "integer", "description": "Number of voxels changed."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

// VoxelFont bindings

static int luaVoxel_voxelfont_new(lua_State *s) {
	const char *fontPath = luaL_checkstring(s, 1);
	voxelfont::VoxelFont *font = new voxelfont::VoxelFont();
	if (!font->init(fontPath)) {
		delete font;
		return clua_error(s, "Could not initialize font %s", fontPath);
	}
	return luaVoxel_pushvoxelfont(s, font);
}

static int luaVoxel_voxelfont_gc(lua_State *s) {
	voxelfont::VoxelFont *font = luaVoxel_toVoxelFont(s, 1);
	font->shutdown();
	delete font;
	return 0;
}

static int luaVoxel_voxelfont_tostring(lua_State *s) {
	lua_pushfstring(s, "voxelfont");
	return 1;
}

static int luaVoxel_voxelfont_dimensions(lua_State *s) {
	voxelfont::VoxelFont *font = luaVoxel_toVoxelFont(s, 1);
	const char *text = luaL_checkstring(s, 2);
	const uint8_t size = (uint8_t)luaL_optinteger(s, 3, 16);
	int w = 0, h = 0;
	font->dimensions(text, size, w, h);
	lua_pushinteger(s, w);
	lua_pushinteger(s, h);
	return 2;
}

static int luaVoxel_voxelfont_render(lua_State *s) {
	voxelfont::VoxelFont *font = luaVoxel_toVoxelFont(s, 1);
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 2);
	const char *text = luaL_checkstring(s, 3);
	const int x = (int)luaL_checkinteger(s, 4);
	const int y = (int)luaL_checkinteger(s, 5);
	const int z = (int)luaL_checkinteger(s, 6);
	const int size = (int)luaL_optinteger(s, 7, 16);
	const int thickness = (int)luaL_optinteger(s, 8, 1);
	const int color = (int)luaL_optinteger(s, 9, 0);
	const int spacing = (int)luaL_optinteger(s, 10, 0);
	const voxel::Voxel voxel = voxel::createVoxel(voxel::VoxelType::Generic, color);
	math::Vec3i pos(x, y, z);
	const char **str = &text;
	for (int c = core::unicode::next(str); c != -1; c = core::unicode::next(str)) {
		pos.x += font->renderCharacter(c, size, thickness, pos, *volume, voxel);
		pos.x += spacing;
	}
	lua_pushinteger(s, pos.x - x);
	return 1;
}

static int luaVoxel_volumewrapper_text_jsonhelp(lua_State* s) {
	const char *json = R"({
		"name": "text",
		"summary": "Render text into the volume using a TrueType font.",
		"parameters": [
			{"name": "font", "type": "string", "description": "Path to the TrueType font file."},
			{"name": "text", "type": "string", "description": "The text to render."},
			{"name": "x", "type": "integer", "description": "The x position (optional, default region lower x)."},
			{"name": "y", "type": "integer", "description": "The y position (optional, default region lower y)."},
			{"name": "z", "type": "integer", "description": "The z position (optional, default region lower z)."},
			{"name": "size", "type": "integer", "description": "Font size (optional, default 16)."},
			{"name": "thickness", "type": "integer", "description": "Voxel thickness (optional, default 1)."},
			{"name": "spacing", "type": "integer", "description": "Character spacing (optional, default 0)."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

// VoxelFont jsonhelp functions

static int luaVoxel_voxelfont_new_jsonhelp(lua_State* s) {
	const char *json = R"({
		"name": "new",
		"summary": "Create a new VoxelFont from a TrueType font file.",
		"parameters": [
			{"name": "font", "type": "string", "description": "The path to the TrueType font file."}
		],
		"returns": [
			{"type": "font", "description": "The created VoxelFont object."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_voxelfont_dimensions_jsonhelp(lua_State* s) {
	const char *json = R"({
		"name": "dimensions",
		"summary": "Get the width and height of the rendered text in voxels.",
		"parameters": [
			{"name": "text", "type": "string", "description": "The text to measure."},
			{"name": "size", "type": "integer", "description": "The font size in pixels (optional, default 16)."}
		],
		"returns": [
			{"type": "integer", "description": "The width in voxels."},
			{"type": "integer", "description": "The height in voxels."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_voxelfont_render_jsonhelp(lua_State* s) {
	const char *json = R"({
		"name": "render",
		"summary": "Render text into a volume at the specified position.",
		"parameters": [
			{"name": "volume", "type": "volume", "description": "The volume to render into."},
			{"name": "text", "type": "string", "description": "The text to render."},
			{"name": "x", "type": "integer", "description": "The x start position."},
			{"name": "y", "type": "integer", "description": "The y start position."},
			{"name": "z", "type": "integer", "description": "The z start position."},
			{"name": "size", "type": "integer", "description": "The font size in pixels (optional, default 16)."},
			{"name": "thickness", "type": "integer", "description": "The thickness in voxels (optional, default 1)."},
			{"name": "color", "type": "integer", "description": "The color index (optional, default 0)."},
			{"name": "spacing", "type": "integer", "description": "Extra spacing between characters (optional, default 0)."}
		],
		"returns": [
			{"type": "integer", "description": "The total advance width in voxels."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

// Shape jsonhelp functions
static int luaVoxel_noise_simplex2_jsonhelp(lua_State* s) {
	const char *json = R"({
		"name": "noise2",
		"summary": "Generate 2D simplex noise.",
		"parameters": [
			{"name": "x", "type": "number", "description": "The x coordinate (or vec2)."},
			{"name": "y", "type": "number", "description": "The y coordinate (optional if vec2 provided)."}
		],
		"returns": [
			{"type": "number", "description": "Noise value in range [-1, 1]."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_noise_simplex3_jsonhelp(lua_State* s) {
	const char *json = R"({
		"name": "noise3",
		"summary": "Generate 3D simplex noise.",
		"parameters": [
			{"name": "x", "type": "number", "description": "The x coordinate (or vec3)."},
			{"name": "y", "type": "number", "description": "The y coordinate (optional if vec3 provided)."},
			{"name": "z", "type": "number", "description": "The z coordinate (optional if vec3 provided)."}
		],
		"returns": [
			{"type": "number", "description": "Noise value in range [-1, 1]."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_noise_simplex4_jsonhelp(lua_State* s) {
	const char *json = R"({
		"name": "noise4",
		"summary": "Generate 4D simplex noise.",
		"parameters": [
			{"name": "x", "type": "number", "description": "The x coordinate (or vec4)."},
			{"name": "y", "type": "number", "description": "The y coordinate (optional if vec4 provided)."},
			{"name": "z", "type": "number", "description": "The z coordinate (optional if vec4 provided)."},
			{"name": "w", "type": "number", "description": "The w coordinate (optional if vec4 provided)."}
		],
		"returns": [
			{"type": "number", "description": "Noise value in range [-1, 1]."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_noise_fBm2_jsonhelp(lua_State* s) {
	const char *json = R"({
		"name": "fBm2",
		"summary": "Generate 2D fractal Brownian motion noise.",
		"parameters": [
			{"name": "pos", "type": "vec2", "description": "The 2D position."},
			{"name": "octaves", "type": "integer", "description": "Number of octaves (optional, default 4)."},
			{"name": "lacunarity", "type": "number", "description": "Lacunarity (optional, default 2.0)."},
			{"name": "gain", "type": "number", "description": "Gain (optional, default 0.5)."}
		],
		"returns": [
			{"type": "number", "description": "fBm noise value."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_noise_fBm3_jsonhelp(lua_State* s) {
	const char *json = R"({
		"name": "fBm3",
		"summary": "Generate 3D fractal Brownian motion noise.",
		"parameters": [
			{"name": "pos", "type": "vec3", "description": "The 3D position."},
			{"name": "octaves", "type": "integer", "description": "Number of octaves (optional, default 4)."},
			{"name": "lacunarity", "type": "number", "description": "Lacunarity (optional, default 2.0)."},
			{"name": "gain", "type": "number", "description": "Gain (optional, default 0.5)."}
		],
		"returns": [
			{"type": "number", "description": "fBm noise value."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_noise_fBm4_jsonhelp(lua_State* s) {
	const char *json = R"({
		"name": "fBm4",
		"summary": "Generate 4D fractal Brownian motion noise.",
		"parameters": [
			{"name": "pos", "type": "vec4", "description": "The 4D position."},
			{"name": "octaves", "type": "integer", "description": "Number of octaves (optional, default 4)."},
			{"name": "lacunarity", "type": "number", "description": "Lacunarity (optional, default 2.0)."},
			{"name": "gain", "type": "number", "description": "Gain (optional, default 0.5)."}
		],
		"returns": [
			{"type": "number", "description": "fBm noise value."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_noise_voronoi_jsonhelp(lua_State* s) {
	const char *json = R"({
		"name": "voronoi",
		"summary": "Generate Voronoi noise.",
		"parameters": [
			{"name": "pos", "type": "vec3", "description": "The 3D position."},
			{"name": "frequency", "type": "number", "description": "Frequency (optional, default 1.0)."},
			{"name": "seed", "type": "integer", "description": "Random seed (optional, default 0)."},
			{"name": "enableDistance", "type": "boolean", "description": "Enable distance output (optional, default true)."}
		],
		"returns": [
			{"type": "number", "description": "Voronoi noise value."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_noise_swissturbulence_jsonhelp(lua_State* s) {
	const char *json = R"({
		"name": "swissTurbulence",
		"summary": "Generate Swiss turbulence noise.",
		"parameters": [
			{"name": "pos", "type": "vec2", "description": "The 2D position."},
			{"name": "offset", "type": "number", "description": "Offset (optional, default 1.0)."},
			{"name": "octaves", "type": "integer", "description": "Number of octaves (optional, default 4)."},
			{"name": "lacunarity", "type": "number", "description": "Lacunarity (optional, default 2.0)."},
			{"name": "gain", "type": "number", "description": "Gain (optional, default 0.6)."},
			{"name": "warp", "type": "number", "description": "Warp amount (optional, default 0.15)."}
		],
		"returns": [
			{"type": "number", "description": "Swiss turbulence noise value."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_noise_ridgedMF2_jsonhelp(lua_State* s) {
	const char *json = R"({
		"name": "ridgedMF2",
		"summary": "Generate 2D ridged multi-fractal noise.",
		"parameters": [
			{"name": "pos", "type": "vec2", "description": "The 2D position."},
			{"name": "ridgeOffset", "type": "number", "description": "Ridge offset (optional, default 1.0)."},
			{"name": "octaves", "type": "integer", "description": "Number of octaves (optional, default 4)."},
			{"name": "lacunarity", "type": "number", "description": "Lacunarity (optional, default 2.0)."},
			{"name": "gain", "type": "number", "description": "Gain (optional, default 0.5)."}
		],
		"returns": [
			{"type": "number", "description": "Ridged multi-fractal noise value."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_noise_ridgedMF3_jsonhelp(lua_State* s) {
	const char *json = R"({
		"name": "ridgedMF3",
		"summary": "Generate 3D ridged multi-fractal noise.",
		"parameters": [
			{"name": "pos", "type": "vec3", "description": "The 3D position."},
			{"name": "ridgeOffset", "type": "number", "description": "Ridge offset (optional, default 1.0)."},
			{"name": "octaves", "type": "integer", "description": "Number of octaves (optional, default 4)."},
			{"name": "lacunarity", "type": "number", "description": "Lacunarity (optional, default 2.0)."},
			{"name": "gain", "type": "number", "description": "Gain (optional, default 0.5)."}
		],
		"returns": [
			{"type": "number", "description": "Ridged multi-fractal noise value."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_noise_ridgedMF4_jsonhelp(lua_State* s) {
	const char *json = R"({
		"name": "ridgedMF4",
		"summary": "Generate 4D ridged multi-fractal noise.",
		"parameters": [
			{"name": "pos", "type": "vec4", "description": "The 4D position."},
			{"name": "ridgeOffset", "type": "number", "description": "Ridge offset (optional, default 1.0)."},
			{"name": "octaves", "type": "integer", "description": "Number of octaves (optional, default 4)."},
			{"name": "lacunarity", "type": "number", "description": "Lacunarity (optional, default 2.0)."},
			{"name": "gain", "type": "number", "description": "Gain (optional, default 0.5)."}
		],
		"returns": [
			{"type": "number", "description": "Ridged multi-fractal noise value."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_noise_worley2_jsonhelp(lua_State* s) {
	const char *json = R"({
		"name": "worley2",
		"summary": "Generate 2D Worley (cellular) noise.",
		"parameters": [
			{"name": "pos", "type": "vec2", "description": "The 2D position."}
		],
		"returns": [
			{"type": "number", "description": "Worley noise value."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_noise_worley3_jsonhelp(lua_State* s) {
	const char *json = R"({
		"name": "worley3",
		"summary": "Generate 3D Worley (cellular) noise.",
		"parameters": [
			{"name": "pos", "type": "vec3", "description": "The 3D position."}
		],
		"returns": [
			{"type": "number", "description": "Worley noise value."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_shadow_jsonhelp(lua_State* s) {
	const char *json = R"({
		"name": "shadow",
		"summary": "Add shadow coloring to a volume.",
		"parameters": [
			{"name": "volume", "type": "volume", "description": "The volume to add shadows to."},
			{"name": "lightStep", "type": "integer", "description": "Light step value (optional, default 8)."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

} // namespace

void registerLuaUtilityBindings(lua_State *s) {
	static const clua_Reg volumeTextFuncs[] = {
		{"text", luaVoxel_volumewrapper_text, luaVoxel_volumewrapper_text_jsonhelp},
		{nullptr, nullptr, nullptr}
	};
	clua_addfuncs(s, volumeTextFuncs, scenegraph::luaVoxel_metavolumewrapper());

	static const clua_Reg fontFuncs[] = {
		{"dimensions", luaVoxel_voxelfont_dimensions, luaVoxel_voxelfont_dimensions_jsonhelp},
		{"render", luaVoxel_voxelfont_render, luaVoxel_voxelfont_render_jsonhelp},
		{"__tostring", luaVoxel_voxelfont_tostring, nullptr},
		{"__gc", luaVoxel_voxelfont_gc, nullptr},
		{nullptr, nullptr, nullptr}
	};
	clua_registerfuncs(s, fontFuncs, luaVoxel_metavoxelfont());

	static const clua_Reg fontGlobalsFuncs[] = {
		{"new", luaVoxel_voxelfont_new, luaVoxel_voxelfont_new_jsonhelp},
		{nullptr, nullptr, nullptr}
	};
	clua_registerfuncsglobal(s, fontGlobalsFuncs, luaVoxel_metavoxelfontglobal(), "g_font");

	static const clua_Reg noiseFuncs[] = {
		{"noise2", luaVoxel_noise_simplex2, luaVoxel_noise_simplex2_jsonhelp},
		{"noise3", luaVoxel_noise_simplex3, luaVoxel_noise_simplex3_jsonhelp},
		{"noise4", luaVoxel_noise_simplex4, luaVoxel_noise_simplex4_jsonhelp},
		{"fBm2", luaVoxel_noise_fBm2, luaVoxel_noise_fBm2_jsonhelp},
		{"fBm3", luaVoxel_noise_fBm3, luaVoxel_noise_fBm3_jsonhelp},
		{"fBm4", luaVoxel_noise_fBm4, luaVoxel_noise_fBm4_jsonhelp},
		{"swissTurbulence", luaVoxel_noise_swissturbulence, luaVoxel_noise_swissturbulence_jsonhelp},
		{"voronoi", luaVoxel_noise_voronoi, luaVoxel_noise_voronoi_jsonhelp},
		{"ridgedMF2", luaVoxel_noise_ridgedMF2, luaVoxel_noise_ridgedMF2_jsonhelp},
		{"ridgedMF3", luaVoxel_noise_ridgedMF3, luaVoxel_noise_ridgedMF3_jsonhelp},
		{"ridgedMF4", luaVoxel_noise_ridgedMF4, luaVoxel_noise_ridgedMF4_jsonhelp},
		{"worley2", luaVoxel_noise_worley2, luaVoxel_noise_worley2_jsonhelp},
		{"worley3", luaVoxel_noise_worley3, luaVoxel_noise_worley3_jsonhelp},
		{nullptr, nullptr, nullptr}
	};
	clua_registerfuncsglobal(s, noiseFuncs, luaVoxel_metanoise(), "g_noise");

	static const clua_Reg algorithmFuncs[] = {
		{"shadow", luaVoxel_shadow, luaVoxel_shadow_jsonhelp}, {nullptr, nullptr, nullptr}};
	clua_registerfuncsglobal(s, algorithmFuncs, luaVoxel_metaalgorithm(), "g_algorithm");

	static const clua_Reg sculptFuncs[] = {
		{"erode", luaVoxel_sculpt_erode, luaVoxel_sculpt_erode_jsonhelp},
		{"grow", luaVoxel_sculpt_grow, luaVoxel_sculpt_grow_jsonhelp},
		{"flatten", luaVoxel_sculpt_flatten, luaVoxel_sculpt_flatten_jsonhelp},
		{"smoothadditive", luaVoxel_sculpt_smoothadditive, luaVoxel_sculpt_smoothadditive_jsonhelp},
		{"smootherode", luaVoxel_sculpt_smootherode, luaVoxel_sculpt_smootherode_jsonhelp},
		{"smoothgaussian", luaVoxel_sculpt_smoothgaussian, luaVoxel_sculpt_smoothgaussian_jsonhelp},
		{"bridgegap", luaVoxel_sculpt_bridgegap, luaVoxel_sculpt_bridgegap_jsonhelp},
		{"squashtoplane", luaVoxel_sculpt_squashtoplane, luaVoxel_sculpt_squashtoplane_jsonhelp},
		{"reskin", luaVoxel_sculpt_reskin, luaVoxel_sculpt_reskin_jsonhelp},
		{"smoothwall", luaVoxel_sculpt_smoothwall, luaVoxel_sculpt_smoothwall_jsonhelp},
		{nullptr, nullptr, nullptr}
	};
	clua_registerfuncsglobal(s, sculptFuncs, luaVoxel_metasculpt(), "g_sculpt");

	clua_imageregister(s);
	clua_streamregister(s);
	clua_httpregister(s);
	clua_mathregister(s);
}

} // namespace scenegraph
