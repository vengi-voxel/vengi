/**
 * @file
 */

#include "LUAApi.h"
#include "app/App.h"
#include "commonlua/LUA.h"
#include "commonlua/LUAFunctions.h"
#include "core/Algorithm.h"
#include "core/StringUtil.h"
#include "core/Unicode.h"
#include "image/Image.h"
#include "io/FilesystemArchive.h"
#include "io/Stream.h"
#include "io/StreamArchive.h"
#include "math/Axis.h"
#include "math/Conversions.h"
#include "noise/Simplex.h"
#include "palette/Palette.h"
#include "scenegraph/SceneGraph.h"
#include "sceneruntime/SceneGraphLUA.h"
#include "scenegraph/SceneGraphUtil.h"
#include "voxel/Face.h"
#include "voxel/RawVolume.h"
#include "voxelfont/VoxelFont.h"
#include "voxelformat/Format.h"
#include "voxelformat/VolumeFormat.h"
#include "voxelgenerator/Genland.h"
#include "voxelgenerator/LSystem.h"
#include "voxelgenerator/ShapeGenerator.h"
#include "voxelutil/ImageUtils.h"
#include "voxelutil/Shadow.h"
#include "voxelutil/VolumeSculpt.h"
#include "voxelutil/VolumeVisitor.h"
#include "voxelutil/VoxelUtil.h"
#include "json/JSON.h"

#include <limits.h>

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

const char *luaVoxel_globalnoise() {
	return "__global_noise";
}

static const char *luaVoxel_metanoise() {
	return "__meta_noise";
}

static const char *luaVoxel_metashape() {
	return "__meta_shape";
}

static const char *luaVoxel_metaimporter() {
	return "__meta_importer";
}

static const char *luaVoxel_metaalgorithm() {
	return "__meta_algorithm";
}

static const char *luaVoxel_metasculpt() {
	return "__meta_sculpt";
}

static const char *luaVoxel_metalsystem() {
	return "__meta_lsystem";
}

static const char *luaVoxel_metavoxelfontglobal() {
	return "__meta_voxelfont_global";
}

static const char *luaVoxel_metavoxelfont() {
	return "__meta_voxelfont";
}

static voxelfont::VoxelFont* luaVoxel_toVoxelFont(lua_State* s, int n) {
	return luaVoxel_checkedPointer<voxelfont::VoxelFont>(s, n, luaVoxel_metavoxelfont());
}

static int luaVoxel_pushvoxelfont(lua_State* s, voxelfont::VoxelFont* font) {
	if (font == nullptr) {
		return clua_error(s, "No font given - can't push");
	}
	return clua_pushudata(s, font, luaVoxel_metavoxelfont());
}

static uint8_t fontSize(lua_State *s, int index) {
	const lua_Integer size = luaL_optinteger(s, index, 16);
	luaL_argcheck(s, size > 0 && size <= UINT8_MAX, index, "font size must be in 1..255");
	return (uint8_t)size;
}

static int renderText(voxelfont::VoxelFont &font, LuaRawVolumeWrapper &volume, const char *text, math::Vec3i pos,
					  uint8_t size, int thickness, int spacing, int color) {
	const int start = pos.x;
	const voxel::Voxel voxel = voxel::createVoxel(voxel::VoxelType::Generic, color);
	for (int c = core::unicode::next(&text); c != -1; c = core::unicode::next(&text)) {
		pos.x += font.renderCharacter(c, size, thickness, pos, volume, voxel);
		pos.x += spacing;
	}
	return pos.x - start;
}

static int luaVoxel_volumewrapper_text(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const voxel::Region &region = volume->region();
	const char *ttffont = luaL_checkstring(s, 2);
	const char *text = luaL_checkstring(s, 3);
	int x = (int)luaL_optinteger(s, 4, region.getLowerX());
	const int y = (int)luaL_optinteger(s, 5, region.getLowerY());
	const int z = (int)luaL_optinteger(s, 6, region.getLowerZ());
	const uint8_t size = fontSize(s, 7);
	const int thickness = (int)luaL_optinteger(s, 8, 1);
	const int spacing = (int)luaL_optinteger(s, 9, 0);
	voxelfont::VoxelFont font;
	if (!font.init(ttffont)) {
		return clua_error(s, "Could not initialize font %s", ttffont);
	}
	renderText(font, *volume, text, math::Vec3i(x, y, z), size, thickness, spacing, 0);
	font.shutdown();
	return 0;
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
	const bool negative = clua_optboolean(s, 4, false);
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
	const bool negative = clua_optboolean(s, 4, false);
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
	const bool skipFirst = clua_optboolean(s, 6, false);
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

static int luaVoxel_load_palette(lua_State *s) {
	const char *filename = luaL_checkstring(s, 1);
	io::SeekableReadStream *readStream = clua_tostream(s, 2);
	io::FileDescription fileDesc;
	fileDesc.set(filename);
	voxelformat::LoadContext ctx;
	palette::Palette *palette = new palette::Palette();
	bool ret;
	{
		auto archive = core::make_shared<io::StreamArchive>(readStream);
		ret = voxelformat::loadPalette(filename, archive, *palette, ctx);
	}
	if (!ret) {
		delete palette;
		return clua_error(s, "Could not load palette %s from string", filename);
	}
	return luaVoxel_pushpalette(s, palette);
}

static int luaVoxel_load_image(lua_State *s) {
	const char *filename = luaL_checkstring(s, 1);
	io::SeekableReadWriteStream *readStream = clua_tostream(s, 2);
	image::Image* image = new image::Image(filename);
	if (!image->load(image::ImageType::Unknown, *readStream, readStream->size())) {
		delete image;
		return clua_error(s, "Image %s could not get loaded from stream", filename);
	}
	return clua_pushimage(s, image);
}

static int luaVoxel_import_imageasplane(lua_State *s) {
	scenegraph::SceneGraph *sceneGraph = luaVoxel_scenegraph(s);
	if (!sceneGraph) {
		return clua_error(s, "No active scene graph");
	}
	const image::Image* image = clua_toimage(s, 1);
	const palette::Palette *palette = luaVoxel_toPalette(s, 2);
	const int thickness = (int)luaL_optinteger(s, 3, 1);
	voxel::RawVolume* v = voxelutil::importAsPlane(image, *palette, thickness);
	if (v == nullptr) {
		return clua_error(s, "Failed to import image as plane");
	}
	scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
	node.setVolume(v);
	node.setName(image->name());
	int newNodeId = sceneGraph->emplace(core::move(node));
	if (newNodeId == InvalidNodeId) {
		return clua_error(s, "Failed to add plane node to scene graph");
	}
	return luaVoxel_pushscenegraphnode(s, sceneGraph->node(newNodeId));
}

static int luaVoxel_import_scene(lua_State *s) {
	const char *filename = luaL_checkstring(s, 1);
	const lua_Integer parentArg = luaL_optinteger(s, 3, 0);
	scenegraph::SceneGraph *sceneGraph = luaVoxel_scenegraph(s);
	if (!sceneGraph || !sceneGraph->hasNode((int)parentArg)) {
		return clua_error(s, "Invalid import parent");
	}
	io::SeekableReadStream *readStream = nullptr;
	if (clua_isstream(s, 2)) {
		readStream = clua_tostream(s, 2);
	}
	io::FileDescription fileDesc;
	fileDesc.set(filename);
	voxelformat::LoadContext ctx;
	scenegraph::SceneGraph newSceneGraph;
	bool ret;
	{
		auto archive = readStream ? core::make_shared<io::StreamArchive>(readStream) : io::openFilesystemArchive(io::filesystem());
		ret = voxelformat::loadFormat(fileDesc, archive, newSceneGraph, ctx);
	}
	if (!ret) {
		newSceneGraph.~SceneGraph();
		return clua_error(s, "Could not load file %s", filename);
	}
	if (scenegraph::addSceneGraphNodes(*sceneGraph, newSceneGraph, (int)parentArg) <= 0) {
		newSceneGraph.~SceneGraph();
		return clua_error(s, "Could not import scene graph nodes");
	}
	return 0;
}

template<class V>
static V noisePosition(lua_State *s, int &n) {
	if (clua_isvec<V>(s, n)) {
		return clua_tovec<V>(s, n++);
	}
	V pos((float)luaL_checknumber(s, n++));
	for (int axis = 1; axis < V::length(); ++axis) {
		pos[axis] = (float)luaL_optnumber(s, n++, pos[axis - 1]);
	}
	return pos;
}

static uint8_t noiseOctaves(lua_State *s, int index) {
	const lua_Integer octaves = luaL_optinteger(s, index, 4);
	luaL_argcheck(s, octaves >= 0 && octaves <= UINT8_MAX, index, "invalid octave count");
	return (uint8_t)octaves;
}

static int luaVoxel_noise_simplex2(lua_State* s) {
	int n = 1;
	lua_pushnumber(s, noise::noise(noisePosition<math::Vec2f>(s, n)));
	return 1;
}

static int luaVoxel_noise_simplex3(lua_State* s) {
	int n = 1;
	lua_pushnumber(s, noise::noise(noisePosition<math::Vec3f>(s, n)));
	return 1;
}

static int luaVoxel_noise_simplex4(lua_State* s) {
	int n = 1;
	lua_pushnumber(s, noise::noise(noisePosition<math::Vec4f>(s, n)));
	return 1;
}

template<class V>
static int luaVoxel_noise_fBm(lua_State *s) {
	int n = 1;
	const V pos = noisePosition<V>(s, n);
	const uint8_t octaves = noiseOctaves(s, n++);
	const float lacunarity = (float)luaL_optnumber(s, n++, 2.0f);
	const float gain = (float)luaL_optnumber(s, n, 0.5f);
	lua_pushnumber(s, noise::fBm(pos, octaves, lacunarity, gain));
	return 1;
}

static noise::Noise *luaVoxel_globalnoise(lua_State* s) {
	return luaVoxel_globalData<noise::Noise>(s, luaVoxel_globalnoise());
}

static int luaVoxel_noise_voronoi(lua_State* s) {
	noise::Noise* noise = luaVoxel_globalnoise(s);
	int n = 1;
	const math::Vec3f v = noisePosition<math::Vec3f>(s, n);
	const float frequency = (float)luaL_optnumber(s, n++, 1.0f);
	const int seed = (int)luaL_optinteger(s, n++, 0);
	bool enableDistance = clua_optboolean(s, n, true);
	lua_pushnumber(s, noise->voronoi(v, enableDistance, frequency, seed));
	return 1;
}

static int luaVoxel_noise_swissturbulence(lua_State* s) {
	noise::Noise* noise = luaVoxel_globalnoise(s);
	int n = 1;
	const math::Vec2f v = noisePosition<math::Vec2f>(s, n);
	const float offset = (float)luaL_optnumber(s, n++, 1.0f);
	const uint8_t octaves = noiseOctaves(s, n++);
	const float lacunarity = (float)luaL_optnumber(s, n++, 2.0f);
	const float gain = (float)luaL_optnumber(s, n++, 0.6f);
	const float warp = (float)luaL_optnumber(s, n, 0.15f);
	lua_pushnumber(s, noise->swissTurbulence(v, offset, octaves, lacunarity, gain, warp));
	return 1;
}

template<class V>
static int luaVoxel_noise_ridgedMF(lua_State *s) {
	int n = 1;
	const V pos = noisePosition<V>(s, n);
	const float ridgeOffset = (float)luaL_optnumber(s, n++, 1.0f);
	const uint8_t octaves = noiseOctaves(s, n++);
	const float lacunarity = (float)luaL_optnumber(s, n++, 2.0f);
	const float gain = (float)luaL_optnumber(s, n, 0.5f);
	lua_pushnumber(s, noise::ridgedMF(pos, ridgeOffset, octaves, lacunarity, gain));
	return 1;
}

static int luaVoxel_noise_worley2(lua_State* s) {
	int n = 1;
	lua_pushnumber(s, noise::worleyNoise(noisePosition<math::Vec2f>(s, n)));
	return 1;
}

static int luaVoxel_noise_worley3(lua_State* s) {
	int n = 1;
	lua_pushnumber(s, noise::worleyNoise(noisePosition<math::Vec3f>(s, n)));
	return 1;
}

// LSystem bindings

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
	if (!sceneGraph) {
		return clua_error(s, "No active scene graph");
	}
	lua_getglobal(s, luaVoxel_globalnodeid());
	int currentNodeId = lua_tointeger(s, -1);
	lua_pop(s, 1);
	const scenegraph::SceneGraphNode &currentNode = sceneGraph->node(currentNodeId);

	const palette::Palette &palette = currentNode.palette();
	if (lua_gettop(s) >= 23) {
		if (!lua_isnoneornil(s, 23)) {
			settings.ground = palette.color(luaVoxel_checkColor(s, 23));
		}
		if (!lua_isnoneornil(s, 24)) {
			settings.grass = palette.color(luaVoxel_checkColor(s, 24));
		}
		if (!lua_isnoneornil(s, 25)) {
			settings.grass2 = palette.color(luaVoxel_checkColor(s, 25));
		}
		if (!lua_isnoneornil(s, 26)) {
			settings.water = palette.color(luaVoxel_checkColor(s, 26));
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
	const int color = lua_isnoneornil(s, 4) ? 1 : luaVoxel_checkColor(s, 4);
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
	const int color = lua_isnoneornil(s, 5) ? 1 : luaVoxel_checkColor(s, 5);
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
	const bool preserveTopHeight = clua_optboolean(s, 4, false);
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
	const int color = lua_isnoneornil(s, 2) ? 1 : luaVoxel_checkColor(s, 2);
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
	const int color = lua_isnoneornil(s, 6) ? 1 : luaVoxel_checkColor(s, 6);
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
	const int color = lua_isnoneornil(s, 4) ? 1 : luaVoxel_checkColor(s, 4);
	const int removeAboveDepth = (int)luaL_optinteger(s, 5, 0);
	const char *interpStr = luaL_optstring(s, 6, "inversedistance");
	const voxelutil::SmoothWallInterp interp = luaVoxel_parseSmoothWallInterp(interpStr);
	const bool fillHoles = clua_optboolean(s, 7, true);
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
	voxelfont::VoxelFont *font = luaVoxel_release<voxelfont::VoxelFont>(s, luaVoxel_metavoxelfont());
	if (!font) {
		return 0;
	}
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
	const uint8_t size = fontSize(s, 3);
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
	const uint8_t size = fontSize(s, 7);
	const int thickness = (int)luaL_optinteger(s, 8, 1);
	const int color = lua_isnoneornil(s, 9) ? 0 : luaVoxel_checkColor(s, 9);
	const int spacing = (int)luaL_optinteger(s, 10, 0);
	lua_pushinteger(s, renderText(*font, *volume, text, math::Vec3i(x, y, z), size, thickness, spacing, color));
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
			{"name": "pos", "type": "vec2", "description": "Position as a vector or 2 separate coordinates."},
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
			{"name": "pos", "type": "vec3", "description": "Position as a vector or 3 separate coordinates."},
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
			{"name": "pos", "type": "vec4", "description": "Position as a vector or 4 separate coordinates."},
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
			{"name": "pos", "type": "vec3", "description": "Position as a vector or 3 separate coordinates."},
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
			{"name": "pos", "type": "vec2", "description": "Position as a vector or 2 separate coordinates."},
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
			{"name": "pos", "type": "vec2", "description": "Position as a vector or 2 separate coordinates."},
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
			{"name": "pos", "type": "vec3", "description": "Position as a vector or 3 separate coordinates."},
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
			{"name": "pos", "type": "vec4", "description": "Position as a vector or 4 separate coordinates."},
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
			{"name": "pos", "type": "vec2", "description": "Position as a vector or 2 separate coordinates."}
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
			{"name": "pos", "type": "vec3", "description": "Position as a vector or 3 separate coordinates."}
		],
		"returns": [
			{"type": "number", "description": "Worley noise value."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_load_palette_jsonhelp(lua_State* s) {
	const char *json = R"({
		"name": "palette",
		"summary": "Load a palette from a stream.",
		"parameters": [
			{"name": "filename", "type": "string", "description": "The filename for format detection."},
			{"name": "stream", "type": "stream", "description": "The stream to read from."}
		],
		"returns": [
			{"type": "palette", "description": "The loaded palette."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_load_image_jsonhelp(lua_State* s) {
	const char *json = R"({
		"name": "image",
		"summary": "Load an image from a stream.",
		"parameters": [
			{"name": "filename", "type": "string", "description": "The filename for format detection."},
			{"name": "stream", "type": "stream", "description": "The stream to read from."}
		],
		"returns": [
			{"type": "image", "description": "The loaded image."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_import_scene_jsonhelp(lua_State* s) {
	const char *json = R"({
		"name": "scene",
		"summary": "Import a scene from a file or stream.",
		"parameters": [
			{"name": "filename", "type": "string", "description": "The filename to load."},
			{"name": "stream", "type": "stream", "description": "Optional stream to read from (nil for a file)."},
			{"name": "parent", "type": "integer", "description": "Destination parent node id (optional, default root)."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_import_imageasplane_jsonhelp(lua_State* s) {
	const char *json = R"({
		"name": "imageAsPlane",
		"summary": "Import an image as a voxel plane.",
		"parameters": [
			{"name": "image", "type": "image", "description": "The image to convert."},
			{"name": "palette", "type": "palette", "description": "The palette to use."},
			{"name": "thickness", "type": "integer", "description": "The plane thickness (optional, default 1)."}
		],
		"returns": [
			{"type": "node", "description": "The created node."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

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

void luaVoxel_prepareState(lua_State* s) {
	scenegraph::registerLuaBindings(s);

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
		{"fBm2", luaVoxel_noise_fBm<math::Vec2f>, luaVoxel_noise_fBm2_jsonhelp},
		{"fBm3", luaVoxel_noise_fBm<math::Vec3f>, luaVoxel_noise_fBm3_jsonhelp},
		{"fBm4", luaVoxel_noise_fBm<math::Vec4f>, luaVoxel_noise_fBm4_jsonhelp},
		{"swissTurbulence", luaVoxel_noise_swissturbulence, luaVoxel_noise_swissturbulence_jsonhelp},
		{"voronoi", luaVoxel_noise_voronoi, luaVoxel_noise_voronoi_jsonhelp},
		{"ridgedMF2", luaVoxel_noise_ridgedMF<math::Vec2f>, luaVoxel_noise_ridgedMF2_jsonhelp},
		{"ridgedMF3", luaVoxel_noise_ridgedMF<math::Vec3f>, luaVoxel_noise_ridgedMF3_jsonhelp},
		{"ridgedMF4", luaVoxel_noise_ridgedMF<math::Vec4f>, luaVoxel_noise_ridgedMF4_jsonhelp},
		{"worley2", luaVoxel_noise_worley2, luaVoxel_noise_worley2_jsonhelp},
		{"worley3", luaVoxel_noise_worley3, luaVoxel_noise_worley3_jsonhelp},
		{nullptr, nullptr, nullptr}
	};
	clua_registerfuncsglobal(s, noiseFuncs, luaVoxel_metanoise(), "g_noise");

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

	static const clua_Reg importerFuncs[] = {
		{"palette", luaVoxel_load_palette, luaVoxel_load_palette_jsonhelp},
		{"image", luaVoxel_load_image, luaVoxel_load_image_jsonhelp},
		{"scene", luaVoxel_import_scene, luaVoxel_import_scene_jsonhelp},
		{"imageAsPlane", luaVoxel_import_imageasplane, luaVoxel_import_imageasplane_jsonhelp},
		{nullptr, nullptr, nullptr}
	};
	clua_registerfuncsglobal(s, importerFuncs, luaVoxel_metaimporter(), "g_import");

	static const clua_Reg algorithmFuncs[] = {
		{"genland", luaVoxel_genland, luaVoxel_genland_jsonhelp},
		{"shadow", luaVoxel_shadow, luaVoxel_shadow_jsonhelp},
		{nullptr, nullptr, nullptr}
	};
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

	static const clua_Reg lsystemFuncs[] = {
		{"generate", luaVoxel_lsystem_generate, luaVoxel_lsystem_generate_jsonhelp},
		{"templates", luaVoxel_lsystem_templates, luaVoxel_lsystem_templates_jsonhelp},
		{"commands", luaVoxel_lsystem_commands, luaVoxel_lsystem_commands_jsonhelp},
		{nullptr, nullptr, nullptr}
	};
	clua_registerfuncsglobal(s, lsystemFuncs, luaVoxel_metalsystem(), "g_lsystem");

	clua_imageregister(s);
	clua_streamregister(s);
	clua_httpregister(s);
	clua_mathregister(s);
}

LUAApi::LUAApi(const io::FilesystemPtr &filesystem) : _filesystem(filesystem) {
}

bool LUAApi::init() {
	if (!_noise.init()) {
		Log::warn("Failed to initialize noise");
	}
	registerBindings(_lua);
	return true;
}

void LUAApi::registerBindings(lua::LUA &lua) {
	luaVoxel_setGlobalData(lua, luaVoxel_globalnoise(), &_noise);
	luaVoxel_prepareState(lua);
}

bool LUAApi::resetScript() {
	_scriptStillRunning = false;
	_nargs = 0;
	const core::String error = _lua.error();
	// Close while the current graph is alive, including wrappers held in globals.
	if (!_lua.resetState()) {
		return false;
	}
	registerBindings(_lua);
	_lua.setError(error);
	return true;
}

ScriptState LUAApi::update(double nowSeconds) {
	if (_scriptStillRunning) {
		int nres = 0;
		const int error = lua_resume(_lua, nullptr, _nargs, &nres);
		_nargs = 0;
		if (error == LUA_YIELD || error == LUA_OK) {
			lua_pop(_lua, nres);
		}
		if (error == LUA_OK) {
			return resetScript() ? ScriptState::Finished : ScriptState::Error;
		} else if (error != LUA_YIELD) {
			const char *message = lua_tostring(_lua, -1);
			if (!message) {
				message = "Non-string Lua error";
			}
			// lua_resume leaves the failing frame active, with no guaranteed scratch space.
			if (lua_checkstack(_lua, LUA_MINSTACK)) {
				luaL_traceback(_lua, _lua, message, 0);
				message = lua_tostring(_lua, -1);
			}
			_lua.setError(message);
			Log::error("Error running script: %s", _lua.error().c_str());
			resetScript();
			return ScriptState::Error;
		}
		return ScriptState::Running;
	}
	return ScriptState::Inactive;
}

void LUAApi::shutdown() {
	lua_gc(_lua, LUA_GCCOLLECT, 0);
	_noise.shutdown();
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
		if (!lua_isnil(lua, -1)) {
			lua.setError("Expected description to be a function");
		}
		lua_pop(lua, 1);
		return "";
	}

	const int error = lua_pcall(lua, 0, 1, 0);
	if (error != LUA_OK) {
		lua.setError(lua_isstring(lua, -1) ? lua_tostring(lua, -1) : "Non-string error in description()");
		Log::error("Lua description(): %s", lua.error().c_str());
		lua_pop(lua, 1);
		return "";
	}

	core::String desc;
	if (lua_type(lua, -1) == LUA_TSTRING) {
		desc = lua_tostring(lua, -1);
	} else {
		lua.setError("Expected description() to return a string");
	}
	lua_pop(lua, 1);

	return desc;
}

bool LUAApi::prepare(lua::LUA &lua, const core::String &luaScript) const {
	lua::StackChecker stackCheck(lua);
	if (!_moduleDir.empty()) {
		clua_setmoduledir(lua, _moduleDir.str());
	}
	const int top = lua_gettop(lua);
	if (luaL_dostring(lua, luaScript.c_str())) {
		lua.setError(lua_isstring(lua, -1) ? lua_tostring(lua, -1) : "Non-string Lua error");
		Log::error("%s", lua.error().c_str());
		lua_pop(lua, 1);
		return false;
	}
	lua_settop(lua, top);
	return true;
}

bool LUAApi::argumentInfo(const core::String& luaScript, core::DynamicArray<LUAParameterDescription>& params) {
	lua::LUA lua;
	registerBindings(lua);
	const bool ok = prepare(lua, luaScript) && argumentInfo(lua, params);
	_lua.setError(lua.error());
	return ok;
}

static bool fitsInteger(double value) {
	return value >= INT_MIN && value <= INT_MAX && value == (int)value;
}

static bool validScalar(LUAParameterType type, const core::String &value) {
	// Omitted defaults use zero or false.
	if (value.empty()) {
		return true;
	}
	switch (type) {
	case LUAParameterType::Integer:
	case LUAParameterType::ColorIndex:
		return core::string::isNumber(value) && fitsInteger(core::string::toDouble(value));
	case LUAParameterType::Float:
		return core::string::isNumber(value);
	case LUAParameterType::Boolean:
		return value == "true" || value == "false" || value == "1" || value == "0";
	default:
		return true;
	}
}

static bool invalidParameter(lua::LUA &lua, int top, int index, const core::String &name, const char *field) {
	lua.setError(core::String::format("Argument %d ('%s') has invalid %s", index, name.c_str(), field));
	Log::error("%s", lua.error().c_str());
	lua_settop(lua, top);
	return false;
}

bool LUAApi::argumentInfo(lua::LUA &lua, core::DynamicArray<LUAParameterDescription>& params) {
	lua::StackChecker stackCheck(lua);
	const int preTop = lua_gettop(lua);

	// get arguments method
	lua_getglobal(lua, "arguments");
	if (!lua_isfunction(lua, -1)) {
		const bool absent = lua_isnil(lua, -1);
		if (!absent) {
			lua.setError("Expected arguments to be a function");
		}
		lua_pop(lua, 1);
		return absent;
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
		lua_rawgeti(lua, -1, i + 1);
		if (!lua_istable(lua, -1)) {
			const core::String &errorMsg = core::String::format("Expected to return tables of { name = 'name', desc = 'description', type = 'int' } at %i", i + 1);
			Log::error("%s", errorMsg.c_str());
			lua.setError(errorMsg);
			lua_settop(lua, preTop);
			return false;
		}

		lua_pushliteral(lua, "name");
		lua_rawget(lua, -2);
		const core::String name = lua_type(lua, -1) == LUA_TSTRING ? lua_tostring(lua, -1) : "";
		lua_pop(lua, 1);
		if (name.empty()) {
			return invalidParameter(lua, preTop, i + 1, name, "name");
		}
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
				return invalidParameter(lua, preTop, i + 1, name, "key");
			}
			if (key == "name") {
				lua_pop(lua, 1);
				continue;
			}
			core::String value;
			const int luaType = lua_type(lua, -1);
			if (luaType == LUA_TSTRING || luaType == LUA_TNUMBER) {
				value = lua_tostring(lua, -1);
			} else if (luaType == LUA_TBOOLEAN) {
				value = lua_toboolean(lua, -1) ? "true" : "false";
			} else {
				return invalidParameter(lua, preTop, i + 1, name, key.c_str());
			}
			if (key == "desc" || key == "description") {
				description = value;
			} else if (key == "enum" || key == "enumValues") {
				enumValues = value;
			} else if (key == "default") {
				defaultValue = value;
				defaultSet = true;
			} else if (key == "min" || key == "minimum") {
				if (!core::string::isNumber(value)) {
					return invalidParameter(lua, preTop, i + 1, name, key.c_str());
				}
				minValue = core::string::toDouble(value);
				minSet = true;
			} else if (key == "max" || key == "maximum") {
				if (!core::string::isNumber(value)) {
					return invalidParameter(lua, preTop, i + 1, name, key.c_str());
				}
				maxValue = core::string::toDouble(value);
				maxSet = true;
			} else if (key == "type") {
				if (value == "int" || value == "integer") {
					type = LUAParameterType::Integer;
				} else if (value == "float") {
					type = LUAParameterType::Float;
				} else if (value == "colorindex") {
					type = LUAParameterType::ColorIndex;
					if (!minSet) {
						minValue = -1; // empty voxel is lua bindings
					}
					if (!maxSet) {
						maxValue = palette::PaletteMaxColors - 1;
					}
					if (!defaultSet) {
						defaultValue = "1";
					}
				} else if (value == "hexcolor") {
					type = LUAParameterType::HexColor;
					if (!defaultSet) {
						defaultValue = "#FF00FF";
					}
				} else if (value == "str" || value == "string") {
					type = LUAParameterType::String;
				} else if (value == "file") {
					type = LUAParameterType::File;
				} else if (value == "enummulti") {
					type = LUAParameterType::EnumMulti;
				} else if (value == "enum") {
					type = LUAParameterType::Enum;
				} else if (value == "bool" || value == "boolean") {
					type = LUAParameterType::Boolean;
				} else {
					return invalidParameter(lua, preTop, i + 1, name, "type");
				}
			} else {
				Log::warn("Invalid key found: %s", key.c_str());
			}
			lua_pop(lua, 1); // remove value, keep key for lua_next
		}

		if (type == LUAParameterType::Max) {
			return invalidParameter(lua, preTop, i + 1, name, "type");
		}
		if (!validScalar(type, defaultValue)) {
			return invalidParameter(lua, preTop, i + 1, name, "default");
		}
		if ((type == LUAParameterType::Integer || type == LUAParameterType::ColorIndex) &&
			(!fitsInteger(minValue) || !fitsInteger(maxValue))) {
			return invalidParameter(lua, preTop, i + 1, name, "integer bounds");
		}
		if (type == LUAParameterType::ColorIndex && (minValue < -1 || maxValue >= palette::PaletteMaxColors)) {
			return invalidParameter(lua, preTop, i + 1, name, "color index range");
		}
		if (minValue > maxValue) {
			return invalidParameter(lua, preTop, i + 1, name, "min/max range");
		}
		if ((type == LUAParameterType::Enum || type == LUAParameterType::EnumMulti) && enumValues.empty()) {
			return invalidParameter(lua, preTop, i + 1, name, "enum");
		}

		params.emplace_back(name, description, defaultValue, enumValues, minValue, maxValue, type);
		lua_pop(lua, 1); // remove table
	}
	lua_pop(lua, 1); // pop return table
	return true;
}

static bool invalidValue(lua_State *s, int base, size_t index, const LUAParameterDescription &param,
						 const core::String &value, core::String *error) {
	lua_settop(s, base);
	const core::String message = core::String::format("Argument %d ('%s') has invalid %s value '%s'",
		(int)index + 1, param.name.c_str(), luaParameterTypeName(param.type), value.c_str());
	if (error) {
		*error = message;
	}
	Log::error("%s", message.c_str());
	return false;
}

bool luaVoxel_pushargs(lua_State *s, const core::DynamicArray<core::String> &args,
					   const core::DynamicArray<LUAParameterDescription> &argsInfo, const palette::Palette &palette,
					   core::String *error) {
	const int base = lua_gettop(s);
	if (!lua_checkstack(s, (int)argsInfo.size())) {
		if (error) {
			*error = "Failed to grow Lua stack for arguments";
		}
		Log::error("Failed to grow lua stack for %i arguments", (int)argsInfo.size());
		return false;
	}
	for (size_t i = 0u; i < argsInfo.size(); ++i) {
		const LUAParameterDescription &d = argsInfo[i];
		const core::String &arg = args.size() > i ? args[i] : d.defaultValue;
		if (!validScalar(d.type, arg)) {
			return invalidValue(s, base, i, d, arg, error);
		}
		switch (d.type) {
		case LUAParameterType::String:
		case LUAParameterType::File:
			lua_pushstring(s, arg.c_str());
			break;
		case LUAParameterType::Enum:
		case LUAParameterType::EnumMulti: {
			core::DynamicArray<core::String> options;
			luaParameterEnumValues(d.enumValues, options);
			core::DynamicArray<core::String> selected;
			if (d.type == LUAParameterType::Enum) {
				selected.push_back(arg);
			} else {
				luaParameterEnumValues(arg, selected);
			}
			for (const core::String &value : selected) {
				if (core::find(options.begin(), options.end(), value) == options.end()) {
					return invalidValue(s, base, i, d, value, error);
				}
			}
			if (d.type == LUAParameterType::Enum) {
				lua_pushstring(s, arg.c_str());
				break;
			}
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
			lua_pushinteger(s, math::clamp((int)core::string::toDouble(arg), (int)d.minValue, (int)d.maxValue));
			break;
		case LUAParameterType::Float:
			lua_pushnumber(s, math::clamp(core::string::toDouble(arg), d.minValue, d.maxValue));
			break;
		case LUAParameterType::HexColor: {
			uint8_t r, g, b, a;
			if (core::string::parseHex(arg.c_str(), r, g, b, a) < 0) {
				return invalidValue(s, base, i, d, arg, error);
			}
			const color::RGBA rgba(r, g, b, a);
			const int idx = palette.getClosestMatch(rgba);
			lua_pushinteger(s, idx < 0 ? 0 : idx);
			break;
		}
		case LUAParameterType::Max:
			return invalidValue(s, base, i, d, arg, error);
		}
	}
	return true;
}

core::String LUAApi::load(const core::String &scriptName, core::Path *moduleDir) const {
	core::String filename = scriptName;
	io::normalizePath(filename);
	if (!_filesystem->exists(filename)) {
		if (core::string::extractExtension(filename) != "lua") {
			filename.append(".lua");
		}
		filename = core::string::path("scripts", filename);
	}
	const io::FilePtr &file = _filesystem->open(filename);
	if (moduleDir) {
		*moduleDir = file->dir();
		if (moduleDir->empty()) {
			*moduleDir = core::Path(".");
		}
	}
#if LUA_VERSION_NUM < 504
	core::String luaStr = file->load();
	return core::string::replaceAll(luaStr, "<const>", "");
#else
	return file->load();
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
	lua::LUA metadata;
	registerBindings(metadata);
	s.valid = false;
	s.cached = false;
	s.desc.clear();
	s.parameterDescription.clear();
	s.parameters.clear();
	s.enumValues.clear();

	_lua.setError("");
	if (luaScript.empty() || !prepare(metadata, luaScript) || !argumentInfo(metadata, s.parameterDescription)) {
		s.parameterDescription.clear();
		_lua.setError(luaScript.empty() ? "Empty Lua script" : metadata.error());
		return false;
	}
	s.desc = description(metadata);
	if (!metadata.error().empty()) {
		s.parameterDescription.clear();
		_lua.setError(metadata.error());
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

	_lua.setError("");
	_dirtyRegions.clear();
	const bool ok = schedule(luaScript, sceneGraph, nodeId, region, voxel, args);
	if (!_scriptStillRunning && !resetScript()) {
		return false;
	}
	return ok;
}

bool LUAApi::schedule(const core::String &luaScript, scenegraph::SceneGraph &sceneGraph, int nodeId,
					  const voxel::Region &region, const voxel::Voxel &voxel,
					  const core::DynamicArray<core::String> &args) {
	_argsInfo.clear();
	if (!args.empty() && args[0] == "help") {
		if (!argumentInfo(luaScript, _argsInfo)) {
			return false;
		}
		Log::info("Parameter description");
		for (const LUAParameterDescription &e : _argsInfo) {
			Log::info(" %s: %s (default: '%s')", e.name.c_str(), e.description.c_str(), e.defaultValue.c_str());
		}
		return true;
	}

	if (!sceneGraph.hasNode(nodeId) || !sceneGraph.node(nodeId).volume()) {
		_lua.setError(core::String::format("Node %i is missing or has no volume", nodeId));
		Log::error("%s", _lua.error().c_str());
		return false;
	}
	scenegraph::SceneGraphNode &node = sceneGraph.node(nodeId);

	lua_State *s = _lua.state();
	luaVoxel_setGlobalData(s, luaVoxel_globalscenegraph(), &sceneGraph);
	luaVoxel_setGlobalData(s, luaVoxel_globaldirtyregions(), &_dirtyRegions);

	lua_pushinteger(s, nodeId);
	lua_setglobal(s, luaVoxel_globalnodeid());

	// arguments() and main() share the same chunk and its local state.
	if (!prepare(_lua, luaScript) || !argumentInfo(_lua, _argsInfo)) {
		return false;
	}

	// get main(node, region, color) method
	lua_getglobal(s, "main");
	if (!lua_isfunction(s, -1)) {
		_lua.setError("Expected a main(node, region, color) function");
		Log::error("%s", _lua.error().c_str());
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

	core::String error;
	if (!luaVoxel_pushargs(s, args, _argsInfo, node.palette(), &error)) {
		_lua.setError(error);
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
		json.set("default", core::String::format("%i", (int)core::string::toDouble(param.defaultValue)));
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

bool LUAApi::apiJsonToStream(io::WriteStream &stream, core::StringSet *globals) const {
	lua_State *s = _lua.state();
	if (globals != nullptr) {
		clua_collectglobals(s, *globals);
	}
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
					metaName = luaVoxel_metaimporter();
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
