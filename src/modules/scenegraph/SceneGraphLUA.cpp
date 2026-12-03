/**
 * @file
 */

#include "SceneGraphLUA.h"
#include "SceneGraphScript.h"
#include "app/App.h"
#include "color/ColorUtil.h"
#include "core/StandardLib.h"
#include "core/StringUtil.h"
#include "image/Image.h"
#include "io/Stream.h"
#include "math/Axis.h"
#include "math/Mat3f.h"
#include "math/Mat4Ops.h"
#include "math/Scalar.h"
#include "math/Quatf.h"
#include "math/Vec2f.h"
#include "math/Vec3f.h"
#include "math/Vec3i.h"
#include "math/Vec4f.h"
#include "math/Vec4i.h"
#include "palette/NormalPalette.h"
#include "palette/Palette.h"
#include "palette/PaletteFormatDescription.h"
#include "palette/PaletteLookup.h"
#include "palette/PaletteUtil.h"
#include "scenegraph/FrameTransform.h"
#include "scenegraph/Physics.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphAnimation.h"
#include "scenegraph/SceneGraphBodyPart.h"
#include "scenegraph/SceneGraphKeyFrame.h"
#include "scenegraph/SceneGraphNode.h"
#include "scenegraph/SceneGraphNodeProperties.h"
#include "scenegraph/SceneGraphTransform.h"
#include "scenegraph/SceneGraphUtil.h"
#include "scenegraph/SceneUtil.h"
#include "voxel/Face.h"
#include "voxel/MaterialColor.h"
#include "voxel/RawVolume.h"
#include "voxel/RawVolumeMoveWrapper.h"
#include "voxel/RawVolumeWrapper.h"
#include "voxel/Region.h"
#include "voxel/SparseVolume.h"
#include "voxel/Voxel.h"
#include "voxelutil/AStarPathfinder.h"
#include "voxelutil/FillHollow.h"
#include "voxelutil/Hollow.h"
#include "voxelutil/ImageUtils.h"
#include "voxelutil/Raycast.h"
#include "voxelutil/VolumeCropper.h"
#include "voxelutil/VolumeMerger.h"
#include "voxelutil/VolumeMover.h"
#include "voxelutil/VolumeRescaler.h"
#include "voxelutil/VolumeResizer.h"
#include "voxelutil/VolumeRotator.h"
#include "voxelutil/VolumeSelect.h"
#include "voxelutil/VolumeSplitter.h"
#include "voxelutil/VolumeVisitor.h"
#include "voxelutil/VoxelUtil.h"

#include <limits.h>

namespace scenegraph {

void registerLuaUtilityBindings(lua_State *s);

SceneGraphKeyFrame &LuaKeyFrame::keyFrame() {
	return node->keyFrame(keyFrameIdx);
}

LuaRawVolumeWrapper::LuaRawVolumeWrapper(SceneGraphNode *node, SceneGraph *sceneGraph)
	: Super(node->volume()), _node(node), _sceneGraph(sceneGraph) {
}

LuaRawVolumeWrapper::~LuaRawVolumeWrapper() {
	update();
}

void LuaRawVolumeWrapper::setVolume(voxel::RawVolume *replacement) {
	const voxel::Region previous = _node->volume()->region();
	if (_node->volume() != replacement) {
		// Publish ownership immediately. Other Lua views refresh on their next
		// access; their finalizers must never publish an obsolete pointer.
		_node->setVolume(replacement);
	}
	Super::setVolume(replacement);
	_region = replacement->region();
	_dirtyRegion = previous;
	_dirtyRegion.accumulate(_region);
	if (_sceneGraph) {
		_sceneGraph->markDirty();
	}
}

void LuaRawVolumeWrapper::update() {
	if (_node->volume() == volume()) {
		return;
	}
	const voxel::Region previousDirty = _dirtyRegion;
	Super::setVolume(_node->volume());
	_region = _node->volume()->region();
	if (previousDirty.isValid()) {
		_dirtyRegion = previousDirty;
	}
}

const char *luaVoxel_globalscenegraph() {
	return "__global_scenegraph";
}

const char *luaVoxel_globalnodeid() {
	return "__global_nodeid";
}

const char *luaVoxel_globaldirtyregions() {
	return "__global_dirtyregions";
}

const char *luaVoxel_metascenegraphnode() {
	return "__meta_scenegraphnode";
}

const char *luaVoxel_metascenegraph() {
	return "__meta_scenegraph";
}

const char *luaVoxel_metaregionglobal() {
	return "__meta_sceneregionglobal";
}

const char *luaVoxel_metaregion_gc() {
	return "__meta_region_gc";
}

const char *luaVoxel_metakeyframe() {
	return "__meta_keyframe";
}

const char *luaVoxel_metavolumewrapper() {
	return "__meta_volumewrapper";
}

const char *luaVoxel_metasparsevolume() {
	return "__meta_sparsevolume";
}

const char *luaVoxel_metasparsevolumeglobal() {
	return "__meta_sparsevolume_global";
}

const char *luaVoxel_metapaletteglobal() {
	return "__meta_palette_global";
}

const char *luaVoxel_metapalette() {
	return "__meta_palette";
}

const char *luaVoxel_metapalette_gc() {
	return "__meta_palette_gc";
}

const char *luaVoxel_metanormalpaletteglobal() {
	return "__meta_normalpalette_global";
}

const char *luaVoxel_metanormalpalette() {
	return "__meta_normalpalette";
}

const char *luaVoxel_metanormalpalette_gc() {
	return "__meta_normalpalette_gc";
}

void luaVoxel_setGlobalData(lua_State *L, const char *name, void *userData) {
	lua_pushlightuserdata(L, userData);
	lua_setglobal(L, name);
}

const char *luaVoxel_metaregion() {
	return "__meta_region";
}

scenegraph::SceneGraph *luaVoxel_scenegraph(lua_State *s) {
	return luaVoxel_globalData<scenegraph::SceneGraph>(s, luaVoxel_globalscenegraph());
}

bool luaVoxel_isregion(lua_State *s, int n) {
	return luaL_testudata(s, n, luaVoxel_metaregion()) != nullptr ||
		   luaL_testudata(s, n, luaVoxel_metaregion_gc()) != nullptr;
}

voxel::Region *luaVoxel_toregion(lua_State *s, int n) {
	voxel::Region **region = (voxel::Region **)luaL_testudata(s, n, luaVoxel_metaregion_gc());
	if (region != nullptr) {
		return *region;
	}
	return *(voxel::Region **)clua_getudata<voxel::Region *>(s, n, luaVoxel_metaregion());
}

int luaVoxel_pushregion(lua_State *s, const voxel::Region &region) {
	return clua_pushudata(s, new voxel::Region(region), luaVoxel_metaregion_gc());
}

LuaSceneGraphNode *luaVoxel_toscenegraphnode(lua_State *s, int n) {
	return *(LuaSceneGraphNode **)clua_getudata<LuaSceneGraphNode *>(s, n, luaVoxel_metascenegraphnode());
}

int luaVoxel_pushscenegraphnode(lua_State *s, scenegraph::SceneGraphNode &node) {
	LuaSceneGraphNode *wrapper = new LuaSceneGraphNode(&node);
	return clua_pushudata(s, wrapper, luaVoxel_metascenegraphnode());
}

bool luaVoxel_ispalette(lua_State *s, int n) {
	return luaL_testudata(s, n, luaVoxel_metapalette()) != nullptr ||
		   luaL_testudata(s, n, luaVoxel_metapalette_gc()) != nullptr;
}

palette::Palette *luaVoxel_toPalette(lua_State *s, int n) {
	palette::Palette **palette = (palette::Palette **)luaL_testudata(s, n, luaVoxel_metapalette_gc());
	if (palette != nullptr) {
		return *palette;
	}
	return *(palette::Palette **)clua_getudata<palette::Palette *>(s, n, luaVoxel_metapalette());
}

int luaVoxel_pushpalette(lua_State *s, palette::Palette &palette) {
	return clua_pushudata(s, &palette, luaVoxel_metapalette());
}

int luaVoxel_pushpalette(lua_State *s, palette::Palette *palette) {
	if (palette == nullptr) {
		return clua_error(s, "No palette given - can't push");
	}
	return clua_pushudata(s, palette, luaVoxel_metapalette_gc());
}

palette::NormalPalette *luaVoxel_toNormalPalette(lua_State *s, int n) {
	palette::NormalPalette **pal = (palette::NormalPalette **)luaL_testudata(s, n, luaVoxel_metanormalpalette_gc());
	if (pal != nullptr) {
		return *pal;
	}
	return *(palette::NormalPalette **)clua_getudata<palette::NormalPalette *>(s, n, luaVoxel_metanormalpalette());
}

int luaVoxel_pushnormalpalette(lua_State *s, palette::NormalPalette &palette) {
	return clua_pushudata(s, &palette, luaVoxel_metanormalpalette());
}

int luaVoxel_pushnormalpalette(lua_State *s, palette::NormalPalette *palette) {
	if (palette == nullptr) {
		return clua_error(s, "No normal palette given - can't push");
	}
	return clua_pushudata(s, palette, luaVoxel_metanormalpalette_gc());
}

voxel::FaceNames luaVoxel_getFace(lua_State *s, int index) {
	const char *face = luaL_checkstring(s, index);
	return voxel::toFaceNames(face);
}

int luaVoxel_pushkeyframe(lua_State *s, scenegraph::SceneGraphNode &node, scenegraph::KeyFrameIndex keyFrameIdx) {
	LuaKeyFrame *keyframe = new LuaKeyFrame(&node, keyFrameIdx);
	return clua_pushudata(s, keyframe, luaVoxel_metakeyframe());
}

LuaKeyFrame *luaVoxel_tokeyframe(lua_State *s, int n) {
	return *(LuaKeyFrame **)clua_getudata<LuaKeyFrame *>(s, n, luaVoxel_metakeyframe());
}

LuaRawVolumeWrapper *luaVoxel_tovolumewrapper(lua_State *s, int n) {
	LuaRawVolumeWrapper *wrapper =
		*(LuaRawVolumeWrapper **)clua_getudata<LuaRawVolumeWrapper *>(s, n, luaVoxel_metavolumewrapper());
	wrapper->update();
	return wrapper;
}

int luaVoxel_pushvolumewrapper(lua_State *s, LuaSceneGraphNode *node) {
	if (node == nullptr) {
		return clua_error(s, "No node given - can't push");
	}
	scenegraph::SceneGraph *sceneGraph = luaVoxel_scenegraph(s);
	LuaRawVolumeWrapper *wrapper = new LuaRawVolumeWrapper(node->node, sceneGraph);
	return clua_pushudata(s, wrapper, luaVoxel_metavolumewrapper());
}

static int luaVoxel_volumewrapper_voxel_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "voxel",
		"summary": "Get the voxel at the specified coordinates.",
		"parameters": [
			{"name": "x", "type": "integer", "description": "The x coordinate."},
			{"name": "y", "type": "integer", "description": "The y coordinate."},
			{"name": "z", "type": "integer", "description": "The z coordinate."}
		],
		"returns": [
			{"type": "integer", "description": "The color index of the voxel at the specified coordinates, or -1 if the voxel is air." }
		]})";

	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_flags(lua_State *s) {
	const LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const int x = (int)luaL_checkinteger(s, 2);
	const int y = (int)luaL_checkinteger(s, 3);
	const int z = (int)luaL_checkinteger(s, 4);
	const voxel::Voxel &voxel = volume->voxel(x, y, z);
	lua_pushinteger(s, voxel.getFlags());
	return 1;
}

static int luaVoxel_volumewrapper_region(lua_State *s) {
	const LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	return luaVoxel_pushregion(s, volume->region());
}

static int luaVoxel_volumewrapper_region_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "region",
		"summary": "Get the region of the volume.",
		"parameters": [],
		"returns": [
			{"type": "region", "description": "The region of the volume."}
		]})";

	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_translate(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const int x = (int)luaL_checkinteger(s, 2);
	const int y = (int)luaL_optinteger(s, 3, 0);
	const int z = (int)luaL_optinteger(s, 4, 0);
	volume->volume()->translate(math::Vec3i(x, y, z));
	return 0;
}

static int luaVoxel_volumewrapper_translate_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "translate",
		"summary": "Translate the region of the volume without moving the voxels.",
		"parameters": [
			{"name": "x", "type": "integer", "description": "The x translation."},
			{"name": "y", "type": "integer", "description": "The y translation (optional, default 0)."},
			{"name": "z", "type": "integer", "description": "The z translation (optional, default 0)."}
		],
		"returns": []})";

	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_move(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const int x = (int)luaL_checkinteger(s, 2);
	const int y = (int)luaL_optinteger(s, 3, 0);
	const int z = (int)luaL_optinteger(s, 4, 0);

	voxel::RawVolume *newVolume = new voxel::RawVolume(volume->region());
	voxel::RawVolumeMoveWrapper wrapper(newVolume);
	math::Vec3i offsets(x, y, z);
	voxelutil::moveVolume(&wrapper, volume, offsets);
	volume->setVolume(newVolume);
	return 0;
}

static int luaVoxel_volumewrapper_move_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "move",
		"summary": "Move the voxels within the volume by the specified offset.",
		"parameters": [
			{"name": "x", "type": "integer", "description": "The x offset."},
			{"name": "y", "type": "integer", "description": "The y offset (optional, default 0)."},
			{"name": "z", "type": "integer", "description": "The z offset (optional, default 0)."}
		],
		"returns": []})";

	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_resize(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const int w = (int)luaL_checkinteger(s, 2);
	const int h = (int)luaL_optinteger(s, 3, 0);
	const int d = (int)luaL_optinteger(s, 4, 0);
	const bool extendMins = (int)clua_optboolean(s, 5, false);
	voxel::RawVolume *v = voxelutil::resize(volume->volume(), math::Vec3i(w, h, d), extendMins);
	if (v == nullptr) {
		return clua_error(s, "Failed to resize the volume");
	}
	volume->setVolume(v);
	volume->update();
	return 0;
}

static int luaVoxel_volumewrapper_resize_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "resize",
		"summary": "Resize the volume by the specified amounts.",
		"parameters": [
			{"name": "w", "type": "integer", "description": "Width change."},
			{"name": "h", "type": "integer", "description": "Height change (optional, default 0)."},
			{"name": "d", "type": "integer", "description": "Depth change (optional, default 0)."},
			{"name": "extendMins", "type": "boolean", "description": "Extend the minimum corner (optional, default false)."}
		],
		"returns": []})";

	lua_pushstring(s, json);
	return 1;
}

voxel::Voxel luaVoxel_createVoxel(const LuaRawVolumeWrapper *volume, int color, int normalIdx) {
	if (color < 0) {
		return voxel::createVoxel(voxel::VoxelType::Air, 0);
	}
	if (volume != nullptr && volume->node() != nullptr) {
		return voxel::createVoxel(volume->node()->palette(), (uint8_t)color, (uint8_t)normalIdx);
	}
	return voxel::createVoxel(voxel::VoxelType::Generic, (uint8_t)color, (uint8_t)normalIdx);
}

voxel::Voxel luaVoxel_getVoxel(lua_State *s, int index, int defaultColor) {
	const int color = (int)luaL_optinteger(s, index, defaultColor);
	return luaVoxel_createVoxel(nullptr, color);
}

math::Axis luaVoxel_getAxis(lua_State *s, int index) {
	const char *axis = luaL_optstring(s, index, "y");
	return math::toAxis(axis);
}

static int luaVoxel_volumewrapper_mirroraxis(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	voxel::RawVolume *v = voxelutil::mirrorAxis(volume->volume(), luaVoxel_getAxis(s, 2));
	if (v != nullptr) {
		volume->setVolume(v);
		volume->update();
	}
	return 0;
}

static int luaVoxel_volumewrapper_rotateaxis(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	voxel::RawVolume *v = voxelutil::rotateAxis(volume->volume(), luaVoxel_getAxis(s, 2));
	if (v != nullptr) {
		volume->setVolume(v);
		volume->update();
	}
	return 0;
}

static int luaVoxel_volumewrapper_fillhollow(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const voxel::Voxel voxel = luaVoxel_getVoxel(s, 2);
	voxelutil::fillHollow(*volume, voxel);
	return 0;
}

static int luaVoxel_volumewrapper_hollow(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	voxelutil::hollow(*volume);
	return 0;
}

static int luaVoxel_volumewrapper_importimageasvolume(lua_State *s) {
	int idx = 1;
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, idx++);
	const core::String nameTexture = luaL_checkstring(s, idx++);
	const core::String nameDepthMap =
		lua_isstring(s, idx) ? luaL_checkstring(s, idx++) : voxelutil::getDefaultDepthMapFile(nameTexture);
	const image::ImagePtr imageTexture = image::loadImage(nameTexture);
	const image::ImagePtr imageDepthMap = image::loadImage(nameDepthMap);
	const bool hasPalette = luaVoxel_ispalette(s, idx);
	const palette::Palette *palette = hasPalette ? luaVoxel_toPalette(s, idx++) : &voxel::getPalette();
	const uint8_t thickness = (int)luaL_optinteger(s, idx++, 8);
	const bool bothSides = (int)clua_optboolean(s, idx++, false);
	voxel::RawVolume *v = voxelutil::importAsVolume(imageTexture, imageDepthMap, *palette, thickness, bothSides);
	if (v == nullptr) {
		return clua_error(s, "Failed to import image as volume from image %s", nameTexture.c_str());
	}
	volume->setVolume(v);
	volume->update();
	return 0;
}

static int luaVoxel_volumewrapper_importheightmap(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const core::String imageName = lua_tostring(s, 2);
	const image::ImagePtr &image = image::loadImage(imageName);
	if (!image || !image->isLoaded()) {
		return clua_error(s, "Image %s could not get loaded", imageName.c_str());
	}
	const voxel::Voxel dirt = voxel::createVoxel(voxel::VoxelType::Generic, 0);
	const voxel::Voxel underground = luaVoxel_getVoxel(s, 3, dirt.getColor());
	const voxel::Voxel grass = voxel::createVoxel(voxel::VoxelType::Generic, 0);
	const voxel::Voxel surface = luaVoxel_getVoxel(s, 4, grass.getColor());
	voxelutil::importHeightmap(*volume, image, underground, surface);
	return 0;
}

static int luaVoxel_volumewrapper_importcoloredheightmap(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const core::String imageName = lua_tostring(s, 2);
	const image::ImagePtr &image = image::loadImage(imageName);
	if (!image || !image->isLoaded()) {
		return clua_error(s, "Image %s could not get loaded", imageName.c_str());
	}
	const voxel::Voxel dirt = voxel::createVoxel(voxel::VoxelType::Generic, 0);
	const voxel::Voxel underground = luaVoxel_getVoxel(s, 3, dirt.getColor());
	voxelutil::importColoredHeightmap(*volume, volume->node()->palette(), image, underground);
	return 0;
}

static int luaVoxel_volumewrapper_crop(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	voxel::RawVolume *v = voxelutil::cropVolume(volume->volume());
	if (v != nullptr) {
		volume->setVolume(v);
		volume->update();
	}
	return 0;
}

static int luaVoxel_volumewrapper_setnormal(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const int x = (int)luaL_checkinteger(s, 2);
	const int y = (int)luaL_checkinteger(s, 3);
	const int z = (int)luaL_checkinteger(s, 4);
	const int normalIdx = (int)luaL_checkinteger(s, 5);
	voxel::Voxel voxel = volume->voxel(x, y, z);
	if (voxel::isAir(voxel.getMaterial())) {
		lua_pushboolean(s, 0);
		return 1;
	}
	voxel.setNormal(normalIdx);
	const bool insideRegion = volume->setVoxel(x, y, z, voxel);
	lua_pushboolean(s, insideRegion ? 1 : 0);
	return 1;
}

static int luaVoxel_volumewrapper_normal(lua_State *s) {
	const LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const int x = (int)luaL_checkinteger(s, 2);
	const int y = (int)luaL_checkinteger(s, 3);
	const int z = (int)luaL_checkinteger(s, 4);
	const voxel::Voxel &voxel = volume->voxel(x, y, z);
	lua_pushinteger(s, voxel.getNormal());
	return 1;
}

static int luaVoxel_volumewrapper_isselected(lua_State *s) {
	const LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const int x = (int)luaL_checkinteger(s, 2);
	const int y = (int)luaL_checkinteger(s, 3);
	const int z = (int)luaL_checkinteger(s, 4);
	const voxel::Voxel &voxel = volume->voxel(x, y, z);
	lua_pushboolean(s, (voxel.getFlags() & voxel::FlagOutline) != 0 ? 1 : 0);
	return 1;
}

static int luaVoxel_volumewrapper_setselected(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const int x = (int)luaL_checkinteger(s, 2);
	const int y = (int)luaL_checkinteger(s, 3);
	const int z = (int)luaL_checkinteger(s, 4);
	const bool selected = clua_optboolean(s, 5, true);
	voxel::Voxel voxel = volume->voxel(x, y, z);
	if (voxel::isAir(voxel.getMaterial())) {
		lua_pushboolean(s, 0);
		return 1;
	}
	if (selected) {
		voxel.setFlags(voxel.getFlags() | voxel::FlagOutline);
	} else {
		voxel.setFlags(voxel.getFlags() & ~voxel::FlagOutline);
	}
	const bool insideRegion = volume->setVoxel(x, y, z, voxel);
	lua_pushboolean(s, insideRegion ? 1 : 0);
	return 1;
}

static int luaVoxel_volumewrapper_visitslopesurface(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const int x = (int)luaL_checkinteger(s, 2);
	const int y = (int)luaL_checkinteger(s, 3);
	const int z = (int)luaL_checkinteger(s, 4);
	const voxel::FaceNames face = luaVoxel_getFace(s, 5);
	const int maxDeviation = (int)luaL_checkinteger(s, 6);
	const int sampleDistance = (int)luaL_checkinteger(s, 7);
	luaL_checktype(s, 8, LUA_TFUNCTION);
	const math::Vec3i position(x, y, z);
	const voxel::RawVolumeWrapper &wrapper = static_cast<const voxel::RawVolumeWrapper &>(*volume);
	int cnt = voxelutil::visitSlopeSurface(wrapper, position, face, maxDeviation, sampleDistance,
										   [s](int vx, int vy, int vz, const voxel::Voxel &) {
											   lua_pushvalue(s, 8);
											   lua_pushinteger(s, vx);
											   lua_pushinteger(s, vy);
											   lua_pushinteger(s, vz);
											   lua_pcall(s, 3, 0, 0);
										   });
	lua_pushinteger(s, cnt);
	return 1;
}

static int luaVoxel_volumewrapper_lassocontains(lua_State *s) {
	luaVoxel_tovolumewrapper(s, 1);
	luaL_checktype(s, 2, LUA_TTABLE);
	const int pu = (int)luaL_checkinteger(s, 3);
	const int pv = (int)luaL_checkinteger(s, 4);
	const int uAxis = (int)luaL_checkinteger(s, 5);
	const int vAxis = (int)luaL_checkinteger(s, 6);
	core::DynamicArray<math::Vec3i> path;
	const int len = (int)lua_rawlen(s, 2);
	path.reserve(len);
	for (int i = 1; i <= len; ++i) {
		lua_rawgeti(s, 2, i);
		lua_getfield(s, -1, "x");
		const int px = (int)lua_tointeger(s, -1);
		lua_pop(s, 1);
		lua_getfield(s, -1, "y");
		const int py = (int)lua_tointeger(s, -1);
		lua_pop(s, 1);
		lua_getfield(s, -1, "z");
		const int pz = (int)lua_tointeger(s, -1);
		lua_pop(s, 1);
		lua_pop(s, 1);
		path.push_back(math::Vec3i(px, py, pz));
	}
	lua_pushboolean(s, voxelutil::lassoContains(path, pu, pv, uAxis, vAxis) ? 1 : 0);
	return 1;
}

static void luaVoxel_facePlaneAxes(voxel::FaceNames face, int &uAxis, int &vAxis, int &wAxis, bool &positiveNormal) {
	const math::Axis axis = voxel::faceToAxis(face);
	wAxis = math::getIndexForAxis(axis);
	uAxis = (wAxis + 1) % 3;
	vAxis = (wAxis + 2) % 3;
	positiveNormal = voxel::isPositiveFace(face);
}

static int luaVoxel_volumewrapper_linedrapesurface(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const math::Vec3i a((int)luaL_checkinteger(s, 2), (int)luaL_checkinteger(s, 3), (int)luaL_checkinteger(s, 4));
	const math::Vec3i b((int)luaL_checkinteger(s, 5), (int)luaL_checkinteger(s, 6), (int)luaL_checkinteger(s, 7));
	const voxel::FaceNames face = luaVoxel_getFace(s, 8);
	const int width = (int)luaL_checkinteger(s, 9);
	luaL_checktype(s, 10, LUA_TFUNCTION);
	int uAxis;
	int vAxis;
	int wAxis;
	bool positiveNormal;
	luaVoxel_facePlaneAxes(face, uAxis, vAxis, wAxis, positiveNormal);
	const voxel::Region &region = volume->region();
	const voxel::RawVolumeWrapper &wrapper = static_cast<const voxel::RawVolumeWrapper &>(*volume);
	voxelutil::lineDrapeSurface(wrapper, a, b, uAxis, vAxis, wAxis, positiveNormal, width, region,
								[s](int vx, int vy, int vz, const voxel::Voxel &) {
									lua_pushvalue(s, 10);
									lua_pushinteger(s, vx);
									lua_pushinteger(s, vy);
									lua_pushinteger(s, vz);
									lua_pcall(s, 3, 0, 0);
								});
	return 0;
}

static int luaVoxel_volumewrapper_linemarksolid(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const math::Vec3i a((int)luaL_checkinteger(s, 2), (int)luaL_checkinteger(s, 3), (int)luaL_checkinteger(s, 4));
	const math::Vec3i b((int)luaL_checkinteger(s, 5), (int)luaL_checkinteger(s, 6), (int)luaL_checkinteger(s, 7));
	const int width = (int)luaL_checkinteger(s, 8);
	luaL_checktype(s, 9, LUA_TFUNCTION);
	const voxel::Region &region = volume->region();
	const voxel::RawVolumeWrapper &wrapper = static_cast<const voxel::RawVolumeWrapper &>(*volume);
	voxelutil::lineMarkSolid(wrapper, a, b, width, region, [s](int vx, int vy, int vz, const voxel::Voxel &) {
		lua_pushvalue(s, 9);
		lua_pushinteger(s, vx);
		lua_pushinteger(s, vy);
		lua_pushinteger(s, vz);
		lua_pcall(s, 3, 0, 0);
	});
	return 0;
}

static int luaVoxel_volumewrapper_findsurfacenear(lua_State *s) {
	const LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const int u = (int)luaL_checkinteger(s, 2);
	const int v = (int)luaL_checkinteger(s, 3);
	const int refW = (int)luaL_checkinteger(s, 4);
	const int tolerance = (int)luaL_checkinteger(s, 5);
	const voxel::FaceNames face = luaVoxel_getFace(s, 6);
	int uAxis;
	int vAxis;
	int wAxis;
	bool positiveNormal;
	luaVoxel_facePlaneAxes(face, uAxis, vAxis, wAxis, positiveNormal);
	const voxel::Region &region = volume->region();
	const voxel::RawVolumeWrapper &wrapper = static_cast<const voxel::RawVolumeWrapper &>(*volume);
	int outW = 0;
	if (voxelutil::findSurfaceNear(wrapper, u, v, refW, tolerance, uAxis, vAxis, wAxis, positiveNormal, region, outW)) {
		lua_pushinteger(s, outW);
		return 1;
	}
	lua_pushnil(s);
	return 1;
}

static int luaVoxel_volumewrapper_fill(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const voxel::Voxel voxel = luaVoxel_getVoxel(s, 2);
	const bool overwrite = clua_optboolean(s, 3, true);
	voxelutil::fill(*volume, voxel, overwrite);
	return 0;
}

static int luaVoxel_volumewrapper_clear(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	voxelutil::clear(*volume);
	return 0;
}

static int luaVoxel_volumewrapper_isempty(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	voxel::Region region;
	if (lua_gettop(s) >= 7) {
		const int minsx = (int)luaL_checkinteger(s, 2);
		const int minsy = (int)luaL_checkinteger(s, 3);
		const int minsz = (int)luaL_checkinteger(s, 4);
		const int maxsx = (int)luaL_checkinteger(s, 5);
		const int maxsy = (int)luaL_checkinteger(s, 6);
		const int maxsz = (int)luaL_checkinteger(s, 7);
		region = voxel::Region(minsx, minsy, minsz, maxsx, maxsy, maxsz);
	} else {
		region = volume->region();
	}
	lua_pushboolean(s, voxelutil::isEmpty(*volume->volume(), region) ? 1 : 0);
	return 1;
}

static int luaVoxel_volumewrapper_istouching(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const int x = (int)luaL_checkinteger(s, 2);
	const int y = (int)luaL_checkinteger(s, 3);
	const int z = (int)luaL_checkinteger(s, 4);
	const char *connectivityStr = luaL_optstring(s, 5, "6");
	voxel::Connectivity connectivity = voxel::Connectivity::SixConnected;
	if (SDL_strcmp(connectivityStr, "18") == 0) {
		connectivity = voxel::Connectivity::EighteenConnected;
	} else if (SDL_strcmp(connectivityStr, "26") == 0) {
		connectivity = voxel::Connectivity::TwentySixConnected;
	}
	lua_pushboolean(s, voxelutil::isTouching(*volume->volume(), math::Vec3i(x, y, z), connectivity) ? 1 : 0);
	return 1;
}

static int luaVoxel_volumewrapper_visitsurface(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	luaL_checktype(s, 2, LUA_TFUNCTION);
	const voxel::RawVolumeWrapper &wrapper = (const voxel::RawVolumeWrapper &)*volume;
	int cnt = voxelutil::visitSurfaceVolume(wrapper, [s](int vx, int vy, int vz, const voxel::Voxel &) {
		lua_pushvalue(s, 2);
		lua_pushinteger(s, vx);
		lua_pushinteger(s, vy);
		lua_pushinteger(s, vz);
		lua_pcall(s, 3, 0, 0);
	});
	lua_pushinteger(s, cnt);
	return 1;
}

static int luaVoxel_volumewrapper_issurface(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const int x = (int)luaL_checkinteger(s, 2);
	const int y = (int)luaL_checkinteger(s, 3);
	const int z = (int)luaL_checkinteger(s, 4);
	const voxel::RawVolumeWrapper &wrapper = (const voxel::RawVolumeWrapper &)*volume;
	lua_pushboolean(s, voxel::visibleFaces(wrapper, x, y, z) != voxel::FaceBits::None ? 1 : 0);
	return 1;
}

static int luaVoxel_volumewrapper_isair(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const int x = (int)luaL_checkinteger(s, 2);
	const int y = (int)luaL_checkinteger(s, 3);
	const int z = (int)luaL_checkinteger(s, 4);
	lua_pushboolean(s, voxel::isAir(volume->voxel(x, y, z).getMaterial()) ? 1 : 0);
	return 1;
}

static int luaVoxel_volumewrapper_containspoint(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const int x = (int)luaL_checkinteger(s, 2);
	const int y = (int)luaL_checkinteger(s, 3);
	const int z = (int)luaL_checkinteger(s, 4);
	lua_pushboolean(s, volume->region().containsPoint(x, y, z) ? 1 : 0);
	return 1;
}

static int luaVoxel_volumewrapper_pathfinder(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const int startX = (int)luaL_checkinteger(s, 2);
	const int startY = (int)luaL_checkinteger(s, 3);
	const int startZ = (int)luaL_checkinteger(s, 4);
	const int endX = (int)luaL_checkinteger(s, 5);
	const int endY = (int)luaL_checkinteger(s, 6);
	const int endZ = (int)luaL_checkinteger(s, 7);
	const char *connectivityStr = luaL_optstring(s, 8, "18");
	voxel::Connectivity connectivity = voxel::Connectivity::EighteenConnected;
	if (SDL_strcmp(connectivityStr, "6") == 0) {
		connectivity = voxel::Connectivity::SixConnected;
	} else if (SDL_strcmp(connectivityStr, "26") == 0) {
		connectivity = voxel::Connectivity::TwentySixConnected;
	}
	const float hBias = (float)luaL_optnumber(s, 9, 4.0);
	const int maxNodes = (int)luaL_optinteger(s, 10, 10000);

	const math::Vec3i start(startX, startY, startZ);
	const math::Vec3i end(endX, endY, endZ);

	core::List<math::Vec3i> listResult(4096);
	const voxel::RawVolume *vol = volume->volume();
	auto func = [connectivity](const voxel::RawVolume *v, const math::Vec3i &pos) {
		if (!v->region().containsPoint(pos)) {
			return false;
		}
		if (voxel::isBlocked(v->voxel(pos).getMaterial())) {
			return false;
		}
		return voxelutil::isTouching(*v, pos, connectivity);
	};
	voxelutil::AStarPathfinderParams<voxel::RawVolume> params(vol, start, end, &listResult, func, hBias,
															  (uint32_t)maxNodes, connectivity);
	voxelutil::AStarPathfinder pathfinder(params);
	if (!pathfinder.execute()) {
		lua_pushnil(s);
		return 1;
	}

	int idx = 1;
	lua_createtable(s, (int)listResult.size(), 0);
	for (const math::Vec3i &p : listResult) {
		lua_pushinteger(s, idx++);
		lua_createtable(s, 0, 3);
		lua_pushinteger(s, p.x);
		lua_setfield(s, -2, "x");
		lua_pushinteger(s, p.y);
		lua_setfield(s, -2, "y");
		lua_pushinteger(s, p.z);
		lua_setfield(s, -2, "z");
		lua_settable(s, -3);
	}
	return 1;
}

static int luaVoxel_volumewrapper_erasePlane(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const int x = (int)luaL_checkinteger(s, 2);
	const int y = (int)luaL_checkinteger(s, 3);
	const int z = (int)luaL_checkinteger(s, 4);
	const voxel::FaceNames face = luaVoxel_getFace(s, 5);
	const voxel::Voxel groundVoxel = luaVoxel_getVoxel(s, 6);
	const int thickness = (int)luaL_optinteger(s, 7, 1);
	const int count = voxelutil::erasePlane(*volume, math::Vec3i(x, y, z), face, groundVoxel, thickness);
	lua_pushinteger(s, count);
	return 1;
}

static int luaVoxel_volumewrapper_extrudePlane(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const int x = (int)luaL_checkinteger(s, 2);
	const int y = (int)luaL_checkinteger(s, 3);
	const int z = (int)luaL_checkinteger(s, 4);
	const voxel::FaceNames face = luaVoxel_getFace(s, 5);
	const voxel::Voxel groundVoxel = luaVoxel_getVoxel(s, 6);
	const voxel::Voxel newPlaneVoxel = luaVoxel_getVoxel(s, 7);
	const int thickness = (int)luaL_optinteger(s, 8, 1);
	const int count =
		voxelutil::extrudePlane(*volume, math::Vec3i(x, y, z), face, groundVoxel, newPlaneVoxel, thickness);
	lua_pushinteger(s, count);
	return 1;
}

static int luaVoxel_volumewrapper_overridePlane(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const int x = (int)luaL_checkinteger(s, 2);
	const int y = (int)luaL_checkinteger(s, 3);
	const int z = (int)luaL_checkinteger(s, 4);
	const voxel::FaceNames face = luaVoxel_getFace(s, 5);
	const voxel::Voxel replaceVoxel = luaVoxel_getVoxel(s, 6);
	const int thickness = (int)luaL_optinteger(s, 7, 1);
	const int count = voxelutil::overridePlane(*volume, math::Vec3i(x, y, z), face, replaceVoxel, thickness);
	lua_pushinteger(s, count);
	return 1;
}

static int luaVoxel_volumewrapper_paintPlane(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const int x = (int)luaL_checkinteger(s, 2);
	const int y = (int)luaL_checkinteger(s, 3);
	const int z = (int)luaL_checkinteger(s, 4);
	const voxel::FaceNames face = luaVoxel_getFace(s, 5);
	const voxel::Voxel searchVoxel = luaVoxel_getVoxel(s, 6);
	const voxel::Voxel replaceVoxel = luaVoxel_getVoxel(s, 7);
	const int count = voxelutil::paintPlane(*volume, math::Vec3i(x, y, z), face, searchVoxel, replaceVoxel);
	lua_pushinteger(s, count);
	return 1;
}

static int luaVoxel_volumewrapper_merge(lua_State *s) {
	LuaRawVolumeWrapper *dest = luaVoxel_tovolumewrapper(s, 1);
	LuaRawVolumeWrapper *source = luaVoxel_tovolumewrapper(s, 2);
	const int count = voxelutil::mergeVolumes(dest, source, dest->region(), source->region());
	lua_pushinteger(s, count);
	return 1;
}

static int luaVoxel_volumewrapper_rotateVolumeDegrees(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const int angx = (int)luaL_checkinteger(s, 2);
	const int angy = (int)luaL_optinteger(s, 3, 0);
	const int angz = (int)luaL_optinteger(s, 4, 0);
	const float px = (float)luaL_optnumber(s, 5, 0.5);
	const float py = (float)luaL_optnumber(s, 6, 0.5);
	const float pz = (float)luaL_optnumber(s, 7, 0.5);
	voxel::RawVolume *v =
		voxelutil::rotateVolumeDegrees(volume->volume(), math::Vec3i(angx, angy, angz), math::Vec3f(px, py, pz));
	if (v == nullptr) {
		return clua_error(s, "Failed to rotate volume");
	}
	volume->setVolume(v);
	volume->update();
	return 0;
}

static int luaVoxel_volumewrapper_scaleUp(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	voxel::RawVolume *v = voxelutil::scaleUp(*volume->volume());
	if (v == nullptr) {
		return clua_error(s, "Failed to scale up volume");
	}
	volume->setVolume(v);
	volume->update();
	return 0;
}

static int luaVoxel_volumewrapper_scaleDown(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const voxel::Region &srcRegion = volume->region();
	const math::Vec3i &srcDims = srcRegion.getDimensionsInVoxels();
	const math::Vec3i destDims = srcDims / 2;
	if (destDims.x <= 0 || destDims.y <= 0 || destDims.z <= 0) {
		return clua_error(s, "Volume too small to scale down");
	}
	const voxel::Region destRegion(math::Vec3i(0), destDims - 1);
	voxel::RawVolume *destVolume = new voxel::RawVolume(destRegion);
	voxelutil::scaleDown(*volume->volume(), volume->node()->palette(), srcRegion, *destVolume, destRegion);
	volume->setVolume(destVolume);
	volume->update();
	return 0;
}

static int luaVoxel_volumewrapper_downsampleOpaque(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const int lod = (int)luaL_optinteger(s, 2, 1);
	if (lod < 0 || lod >= 31) {
		return clua_error(s, "Invalid lod level %i (expected 0..30)", lod);
	}
	const voxel::RawVolume *srcVolume = volume->volume();
	if (srcVolume == nullptr || !srcVolume->valid()) {
		return clua_error(s, "Invalid volume");
	}
	const int step = 1 << lod;
	const math::Vec3i &srcDims = srcVolume->region().getDimensionsInVoxels();
	const int32_t dw = (int32_t)(((int64_t)srcDims.x + step - 1) / step);
	const int32_t dh = (int32_t)(((int64_t)srcDims.y + step - 1) / step);
	const int32_t dd = (int32_t)(((int64_t)srcDims.z + step - 1) / step);
	const voxel::Region destRegion(0, 0, 0, dw - 1, dh - 1, dd - 1);
	if (!app::App::getInstance()->hasEnoughMemory(voxel::RawVolume::size(destRegion))) {
		return clua_error(s, "Not enough memory to downsample volume");
	}
	voxel::RawVolume *destVolume = new voxel::RawVolume(destRegion);
	if (!destVolume->valid()) {
		delete destVolume;
		return clua_error(s, "Failed to allocate destination volume");
	}
	voxelutil::downsampleOpaqueVolume(*srcVolume, *destVolume, lod);
	volume->setVolume(destVolume);
	volume->update();
	return 0;
}

static int luaVoxel_volumewrapper_scaleVolume(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const float sx = (float)luaL_checknumber(s, 2);
	const float sy = (float)luaL_optnumber(s, 3, sx);
	const float sz = (float)luaL_optnumber(s, 4, sx);
	const float px = (float)luaL_optnumber(s, 5, 0.0);
	const float py = (float)luaL_optnumber(s, 6, 0.0);
	const float pz = (float)luaL_optnumber(s, 7, 0.0);
	voxel::RawVolume *v = voxelutil::scaleVolume(volume->volume(), math::Vec3f(sx, sy, sz), math::Vec3f(px, py, pz));
	if (v == nullptr) {
		return clua_error(s, "Failed to scale volume");
	}
	volume->setVolume(v);
	volume->update();
	return 0;
}

static int luaVoxel_volumewrapper_remapToPalette(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const palette::Palette *oldPalette = luaVoxel_toPalette(s, 2);
	const palette::Palette *newPalette = luaVoxel_toPalette(s, 3);
	const int skipColorIndex = (int)luaL_optinteger(s, 4, -1);
	voxelutil::remapToPalette(volume->volume(), *oldPalette, *newPalette, skipColorIndex);
	return 0;
}

static int luaVoxel_volumewrapper_fillPlane(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const image::Image *image = clua_toimage(s, 2);
	const voxel::Voxel searchedVoxel = luaVoxel_getVoxel(s, 3);
	const int x = (int)luaL_checkinteger(s, 4);
	const int y = (int)luaL_checkinteger(s, 5);
	const int z = (int)luaL_checkinteger(s, 6);
	const voxel::FaceNames face = luaVoxel_getFace(s, 7);
	const int count = voxelutil::fillPlane(*volume, image, searchedVoxel, math::Vec3i(x, y, z), face);
	lua_pushinteger(s, count);
	return 1;
}

static int luaVoxel_volumewrapper_renderToImage(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const char *faceStr = luaL_optstring(s, 2, "front");
	voxel::FaceNames face = voxel::toFaceNames(faceStr);
	if (face == voxel::FaceNames::Max) {
		face = voxel::FaceNames::Front;
	}
	voxelutil::ImageRenderConfig config;
	config.frontFace = face;
	image::ImagePtr img = voxelutil::renderToImage(volume->volume(), volume->node()->palette(), config);
	if (!img || !img->isLoaded()) {
		return clua_error(s, "Failed to render volume to image");
	}
	// Create a new Image owned by Lua (allocated with new, freed by Lua GC via delete)
	image::Image *luaImage = new image::Image(img->name());
	luaImage->loadRGBA(img->data(), img->width(), img->height());
	return clua_pushimage(s, luaImage);
}

static int luaVoxel_volumewrapper_renderIsometricImage(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const char *faceStr = luaL_optstring(s, 2, "front");
	voxel::FaceNames face = voxel::toFaceNames(faceStr);
	if (face == voxel::FaceNames::Max) {
		face = voxel::FaceNames::Front;
	}
	voxelutil::IsoRenderConfig config = voxelutil::IsoRenderConfig::fromCvars();
	config.frontFace = face;
	const palette::NormalPalette *normals = nullptr;
	if (volume->node()->hasNormalPalette() && volume->node()->normalPalette().size() > 0) {
		normals = &volume->node()->normalPalette();
	}
	image::ImagePtr img = voxelutil::renderIsometricImage(volume->volume(), volume->node()->palette(), config, normals);
	if (!img || !img->isLoaded()) {
		return clua_error(s, "Failed to render isometric image");
	}
	// Create a new Image owned by Lua (allocated with new, freed by Lua GC via delete)
	image::Image *luaImage = new image::Image(img->name());
	luaImage->loadRGBA(img->data(), img->width(), img->height());
	return clua_pushimage(s, luaImage);
}

static int luaVoxel_volumewrapper_gc(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	if (volume->dirtyRegion().isValid()) {
		LuaDirtyRegions *dirtyRegions = luaVoxel_globalData<LuaDirtyRegions>(s, luaVoxel_globaldirtyregions());
		if (dirtyRegions != nullptr) {
			const int nodeId = volume->node()->id();
			if (dirtyRegions->hasKey(nodeId)) {
				voxel::Region region;
				dirtyRegions->get(nodeId, region);
				region.accumulate(volume->dirtyRegion());
				dirtyRegions->put(nodeId, region);
			} else {
				dirtyRegions->put(nodeId, volume->dirtyRegion());
			}
		}
	}
	delete volume;
	return 0;
}

voxel::SparseVolume *luaVoxel_tosparsevolume(lua_State *s, int n) {
	return *(voxel::SparseVolume **)clua_getudata<voxel::SparseVolume *>(s, n, luaVoxel_metasparsevolume());
}

int luaVoxel_pushsparsevolume(lua_State *s, voxel::SparseVolume *vol) {
	return clua_pushudata(s, vol, luaVoxel_metasparsevolume());
}

static int luaVoxel_sparsevolume_new(lua_State *s) {
	voxel::SparseVolume *vol;
	if (lua_gettop(s) >= 6) {
		const int minsx = (int)luaL_checkinteger(s, 1);
		const int minsy = (int)luaL_checkinteger(s, 2);
		const int minsz = (int)luaL_checkinteger(s, 3);
		const int maxsx = (int)luaL_checkinteger(s, 4);
		const int maxsy = (int)luaL_checkinteger(s, 5);
		const int maxsz = (int)luaL_checkinteger(s, 6);
		vol = new voxel::SparseVolume(voxel::Region(minsx, minsy, minsz, maxsx, maxsy, maxsz));
	} else {
		vol = new voxel::SparseVolume();
	}
	return luaVoxel_pushsparsevolume(s, vol);
}

static int luaVoxel_sparsevolume_new_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "new",
		"summary": "Create a new sparse volume. Optionally specify a limiting region.",
		"parameters": [
			{"name": "minsx", "type": "integer", "description": "The min x coordinate (optional)."},
			{"name": "minsy", "type": "integer", "description": "The min y coordinate (optional)."},
			{"name": "minsz", "type": "integer", "description": "The min z coordinate (optional)."},
			{"name": "maxsx", "type": "integer", "description": "The max x coordinate (optional)."},
			{"name": "maxsy", "type": "integer", "description": "The max y coordinate (optional)."},
			{"name": "maxsz", "type": "integer", "description": "The max z coordinate (optional)."}
		],
		"returns": [
			{"type": "sparsevolume", "description": "A new sparse volume instance."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_sparsevolume_gc(lua_State *s) {
	voxel::SparseVolume *vol = luaVoxel_tosparsevolume(s, 1);
	delete vol;
	return 0;
}

static int luaVoxel_sparsevolume_voxel(lua_State *s) {
	const voxel::SparseVolume *vol = luaVoxel_tosparsevolume(s, 1);
	const int x = (int)luaL_checkinteger(s, 2);
	const int y = (int)luaL_checkinteger(s, 3);
	const int z = (int)luaL_checkinteger(s, 4);
	const voxel::Voxel &v = vol->voxel(x, y, z);
	if (voxel::isAir(v.getMaterial())) {
		lua_pushinteger(s, -1);
	} else {
		lua_pushinteger(s, v.getColor());
	}
	return 1;
}

static int luaVoxel_sparsevolume_voxel_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "voxel",
		"summary": "Get the voxel color index at the specified coordinates.",
		"parameters": [
			{"name": "x", "type": "integer", "description": "The x coordinate."},
			{"name": "y", "type": "integer", "description": "The y coordinate."},
			{"name": "z", "type": "integer", "description": "The z coordinate."}
		],
		"returns": [
			{"type": "integer", "description": "The color index of the voxel, or -1 if air."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_sparsevolume_setvoxel(lua_State *s) {
	voxel::SparseVolume *vol = luaVoxel_tosparsevolume(s, 1);
	const int x = (int)luaL_checkinteger(s, 2);
	const int y = (int)luaL_checkinteger(s, 3);
	const int z = (int)luaL_checkinteger(s, 4);
	const int color = (int)luaL_optinteger(s, 5, 1);
	voxel::Voxel v;
	if (color == -1) {
		v = voxel::createVoxel(voxel::VoxelType::Air, 0);
	} else {
		v = voxel::createVoxel(voxel::VoxelType::Generic, color);
	}
	const bool result = vol->setVoxel(x, y, z, v);
	lua_pushboolean(s, result ? 1 : 0);
	return 1;
}

static int luaVoxel_sparsevolume_setvoxel_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "setVoxel",
		"summary": "Set the voxel at the specified coordinates.",
		"parameters": [
			{"name": "x", "type": "integer", "description": "The x coordinate."},
			{"name": "y", "type": "integer", "description": "The y coordinate."},
			{"name": "z", "type": "integer", "description": "The z coordinate."},
			{"name": "color", "type": "integer", "description": "The color index (optional, default 1). Use -1 to set air."}
		],
		"returns": [
			{"type": "boolean", "description": "True if the voxel was set."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_sparsevolume_empty(lua_State *s) {
	const voxel::SparseVolume *vol = luaVoxel_tosparsevolume(s, 1);
	lua_pushboolean(s, vol->empty() ? 1 : 0);
	return 1;
}

static int luaVoxel_sparsevolume_empty_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "empty",
		"summary": "Check if the sparse volume has no voxels.",
		"parameters": [],
		"returns": [
			{"type": "boolean", "description": "True if the volume is empty."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_sparsevolume_size(lua_State *s) {
	const voxel::SparseVolume *vol = luaVoxel_tosparsevolume(s, 1);
	lua_pushinteger(s, (lua_Integer)vol->size());
	return 1;
}

static int luaVoxel_sparsevolume_size_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "size",
		"summary": "Get the number of stored voxels.",
		"parameters": [],
		"returns": [
			{"type": "integer", "description": "The number of voxels stored."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_sparsevolume_clear(lua_State *s) {
	voxel::SparseVolume *vol = luaVoxel_tosparsevolume(s, 1);
	vol->clear();
	return 0;
}

static int luaVoxel_sparsevolume_clear_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "clear",
		"summary": "Remove all voxels from the sparse volume.",
		"parameters": [],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_sparsevolume_region(lua_State *s) {
	const voxel::SparseVolume *vol = luaVoxel_tosparsevolume(s, 1);
	const voxel::Region &region = vol->region();
	if (region.isValid()) {
		return luaVoxel_pushregion(s, region);
	}
	return luaVoxel_pushregion(s, vol->calculateRegion());
}

static int luaVoxel_sparsevolume_region_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "region",
		"summary": "Get the region of the sparse volume. If no limiting region was set, calculates bounds from stored voxels.",
		"parameters": [],
		"returns": [
			{"type": "region", "description": "The region of the volume."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_sparsevolume_copytovolume(lua_State *s) {
	voxel::SparseVolume *vol = luaVoxel_tosparsevolume(s, 1);
	LuaRawVolumeWrapper *wrapper = luaVoxel_tovolumewrapper(s, 2);
	vol->copyTo(*wrapper);
	return 0;
}

static int luaVoxel_sparsevolume_copytovolume_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "copyToVolume",
		"summary": "Copy all voxels from the sparse volume into a volume.",
		"parameters": [
			{"name": "volume", "type": "volume", "description": "The target volume to copy into."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_sparsevolume_copyfromvolume(lua_State *s) {
	voxel::SparseVolume *vol = luaVoxel_tosparsevolume(s, 1);
	LuaRawVolumeWrapper *wrapper = luaVoxel_tovolumewrapper(s, 2);
	vol->copyFrom(*wrapper);
	return 0;
}

static int luaVoxel_sparsevolume_copyfromvolume_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "copyFromVolume",
		"summary": "Copy all solid voxels from a volume into the sparse volume.",
		"parameters": [
			{"name": "volume", "type": "volume", "description": "The source volume to copy from."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_sparsevolume_tostring(lua_State *s) {
	const voxel::SparseVolume *vol = luaVoxel_tosparsevolume(s, 1);
	lua_pushfstring(s, "sparsevolume[size: %d]", (int)vol->size());
	return 1;
}

static int luaVoxel_palette_eq(lua_State *s) {
	const palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const palette::Palette *palette2 = luaVoxel_toPalette(s, 2);
	lua_pushboolean(s, palette->hash() == palette2->hash());
	return 1;
}

static int luaVoxel_palette_gc(lua_State *s) {
	palette::Palette *palette = luaVoxel_toPalette(s, 1);
	delete palette;
	return 0;
}

static int luaVoxel_palette_size(lua_State *s) {
	const palette::Palette *palette = luaVoxel_toPalette(s, 1);
	lua_pushinteger(s, palette->colorCount());
	return 1;
}

static int luaVoxel_palette_colors(lua_State *s) {
	const palette::Palette *palette = luaVoxel_toPalette(s, 1);
	lua_createtable(s, palette->colorCount(), 0);
	for (int i = 0; i < palette->colorCount(); ++i) {
		const math::Vec4f &c = color::fromRGBA(palette->color(i));
		lua_pushinteger(s, i + 1);
		clua_push(s, c);
		lua_settable(s, -3);
	}
	return 1;
}

static int luaVoxel_palette_load(lua_State *s) {
	palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const char *filename = luaL_checkstring(s, 2);
	if (!palette->load(filename)) {
		core::String builtInPalettes;
		for (int i = 0; i < lengthof(palette::Palette::builtIn); ++i) {
			if (!builtInPalettes.empty()) {
				builtInPalettes.append(", ");
			}
			builtInPalettes.append(palette::Palette::builtIn[i]);
		}
		core::String supportedPaletteFormats;
		for (const io::FormatDescription *desc = palette::palettes(); desc->valid(); ++desc) {
			for (const core::String &ext : desc->exts) {
				if (!supportedPaletteFormats.empty()) {
					supportedPaletteFormats.append(", ");
				}
				supportedPaletteFormats.append(ext);
			}
		}
		return clua_error(s, "Could not load palette %s, built-in palettes are: %s, supported formats are: %s",
						  filename, builtInPalettes.c_str(), supportedPaletteFormats.c_str());
	}
	return 0;
}

static int luaVoxel_palette_color(lua_State *s) {
	const palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const uint8_t color = luaL_checkinteger(s, 2);
	const math::Vec4f &rgba = color::fromRGBA(palette->color(color));
	return clua_push(s, rgba);
}

static int luaVoxel_palette_setmaterialproperty(lua_State *s) {
	palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const uint8_t idx = luaL_checkinteger(s, 2);
	const char *name = luaL_checkstring(s, 3);
	const float value = (float)luaL_checknumber(s, 4);
	palette->setMaterialProperty(idx, name, value);
	return 0;
}

static int luaVoxel_palette_setmaterialtype(lua_State *s) {
	palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const uint8_t idx = luaL_checkinteger(s, 2);
	palette::MaterialType type = palette::MaterialType::Diffuse;
	if (lua_type(s, 3) == LUA_TNUMBER) {
		const int v = (int)luaL_checkinteger(s, 3);
		if (v < 0 || v >= lengthof(palette::MaterialTypeNames)) {
			return luaL_error(s, "invalid material type %d", v);
		}
		type = (palette::MaterialType)v;
	} else {
		const char *name = luaL_checkstring(s, 3);
		if (!palette::materialTypeFromName(name, type)) {
			return luaL_error(s, "invalid material type '%s'", name);
		}
	}
	palette->setMaterialType(idx, type);
	return 0;
}

static int luaVoxel_palette_materialtype(lua_State *s) {
	const palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const uint8_t idx = luaL_checkinteger(s, 2);
	lua_pushstring(s, palette::MaterialTypeName(palette->material(idx).type));
	return 1;
}

static int luaVoxel_palette_materialproperty(lua_State *s) {
	palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const uint8_t idx = luaL_checkinteger(s, 2);
	const char *name = luaL_checkstring(s, 3);
	const float value = palette->materialProperty(idx, name);
	lua_pushnumber(s, value);
	return 1;
}

static int luaVoxel_palette_delta_e(lua_State *s) {
	const palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const uint8_t idx = luaL_checkinteger(s, 2);
	const uint8_t idx2 = luaL_checkinteger(s, 3);
	float distance = 0.0f;
	if (idx != idx2) {
		const color::RGBA c1 = palette->color(idx);
		const color::RGBA c2 = palette->color(idx2);
		distance = color::deltaE76(c1, c2);
	}
	lua_pushnumber(s, distance);
	return 1;
}

static int luaVoxel_palette_color_to_string(lua_State *s) {
	const palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const uint8_t idx = luaL_checkinteger(s, 2);
	const core::String c = color::print(palette->color(idx));
	lua_pushstring(s, c.c_str());
	return 1;
}

static int luaVoxel_palette_tostring(lua_State *s) {
	const palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const core::String pal = palette::toString(*palette);
	lua_pushfstring(s, "%s", pal.c_str());
	return 1;
}

static int luaVoxel_palette_closestmatch(lua_State *s) {
	const palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const float r = (float)luaL_checkinteger(s, 2) / 255.0f;
	const float g = (float)luaL_checkinteger(s, 3) / 255.0f;
	const float b = (float)luaL_checkinteger(s, 4) / 255.0f;
	const int skipIndex = luaL_optinteger(s, 5, -1);
	color::RGBA rgba(r * 255.0f, g * 255.0f, b * 255.0f, 255);
	const int match = palette->getClosestMatch(rgba, skipIndex);
	if (match < 0 || match > palette->colorCount()) {
		return clua_error(s, "Given color index is not valid or palette is not loaded");
	}
	lua_pushinteger(s, match);
	return 1;
}

static int luaVoxel_palette_new(lua_State *s) {
	return luaVoxel_pushpalette(s, new palette::Palette());
}

static int luaVoxel_palette_similar(lua_State *s) {
	const palette::Palette *pal = luaVoxel_toPalette(s, 1);
	palette::Palette palette = *pal;
	const int paletteIndex = lua_tointeger(s, 2);
	const int colorCount = lua_tointeger(s, 3);
	if (paletteIndex < 0 || paletteIndex >= palette.colorCount()) {
		return clua_error(s, "Palette index out of bounds");
	}
	core::Buffer<uint8_t> newColorIndices;
	newColorIndices.resize(colorCount);
	int maxColorIndices = 0;
	for (; maxColorIndices < colorCount; ++maxColorIndices) {
		const int materialIndex = palette.getClosestMatch(palette.color(paletteIndex), paletteIndex);
		if (materialIndex <= palette::PaletteColorNotFound) {
			break;
		}
		palette.setColor(materialIndex, color::RGBA(0));
		newColorIndices[maxColorIndices] = materialIndex;
	}
	if (maxColorIndices <= 0) {
		lua_pushnil(s);
		return 1;
	}

	lua_createtable(s, (int)newColorIndices.size(), 0);
	for (size_t i = 0; i < newColorIndices.size(); ++i) {
		lua_pushinteger(s, (int)i + 1);
		lua_pushinteger(s, newColorIndices[i]);
		lua_settable(s, -3);
	}

	return 1;
}

static int luaVoxel_palette_hascolor(lua_State *s) {
	palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const uint8_t r = luaL_checkinteger(s, 2);
	const uint8_t g = luaL_checkinteger(s, 3);
	const uint8_t b = luaL_checkinteger(s, 4);
	lua_pushboolean(s, palette->hasColor(color::RGBA(r, g, b, 255)));
	return 1;
}

static int luaVoxel_palette_tryadd(lua_State *s) {
	palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const uint8_t r = luaL_checkinteger(s, 2);
	const uint8_t g = luaL_checkinteger(s, 3);
	const uint8_t b = luaL_checkinteger(s, 4);
	const uint8_t a = luaL_optinteger(s, 5, 255);
	const bool skipSimilar = clua_optboolean(s, 6, true);
	uint8_t index = 0;
	const bool added = palette->tryAdd(color::RGBA(r, g, b, a), skipSimilar, &index);
	lua_pushboolean(s, added);
	lua_pushinteger(s, index);
	return 2;
}

static int luaVoxel_palette_removecolor(lua_State *s) {
	palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const uint8_t idx = luaL_checkinteger(s, 2);
	lua_pushboolean(s, palette->removeColor(idx));
	return 1;
}

static int luaVoxel_palette_duplicatecolor(lua_State *s) {
	palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const uint8_t idx = luaL_checkinteger(s, 2);
	lua_pushinteger(s, palette->duplicateColor(idx));
	return 1;
}

static int luaVoxel_palette_hasfreeslot(lua_State *s) {
	const palette::Palette *palette = luaVoxel_toPalette(s, 1);
	lua_pushboolean(s, palette->hasFreeSlot());
	return 1;
}

static int luaVoxel_palette_hasalpha(lua_State *s) {
	const palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const uint8_t idx = luaL_checkinteger(s, 2);
	lua_pushboolean(s, palette->hasAlpha(idx));
	return 1;
}

static int luaVoxel_palette_hasemit(lua_State *s) {
	const palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const uint8_t idx = luaL_checkinteger(s, 2);
	lua_pushboolean(s, palette->hasEmit(idx));
	return 1;
}

static int luaVoxel_palette_hasmaterials(lua_State *s) {
	const palette::Palette *palette = luaVoxel_toPalette(s, 1);
	lua_pushboolean(s, palette->hasMaterials());
	return 1;
}

static int luaVoxel_palette_changeintensity(lua_State *s) {
	palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const float scale = (float)luaL_checknumber(s, 2);
	palette->changeIntensity(scale);
	return 0;
}

static int luaVoxel_palette_changebrighter(lua_State *s) {
	palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const float factor = (float)luaL_optnumber(s, 2, 0.2f);
	palette->changeBrighter(factor);
	return 0;
}

static int luaVoxel_palette_changedarker(lua_State *s) {
	palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const float factor = (float)luaL_optnumber(s, 2, 0.2f);
	palette->changeDarker(factor);
	return 0;
}

static int luaVoxel_palette_changewarmer(lua_State *s) {
	palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const uint8_t value = luaL_optinteger(s, 2, 10);
	palette->changeWarmer(value);
	return 0;
}

static int luaVoxel_palette_changecolder(lua_State *s) {
	palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const uint8_t value = luaL_optinteger(s, 2, 10);
	palette->changeColder(value);
	return 0;
}

static int luaVoxel_palette_reduce(lua_State *s) {
	palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const uint8_t targetColors = luaL_checkinteger(s, 2);
	palette->reduce(targetColors);
	return 0;
}

static int luaVoxel_palette_colorname(lua_State *s) {
	const palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const uint8_t idx = luaL_checkinteger(s, 2);
	const core::String &name = palette->colorName(idx);
	lua_pushstring(s, name.c_str());
	return 1;
}

static int luaVoxel_palette_setcolorname(lua_State *s) {
	palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const uint8_t idx = luaL_checkinteger(s, 2);
	const char *name = luaL_checkstring(s, 3);
	palette->setColorName(idx, name);
	return 0;
}

static int luaVoxel_palette_name(lua_State *s) {
	const palette::Palette *palette = luaVoxel_toPalette(s, 1);
	lua_pushstring(s, palette->name().c_str());
	return 1;
}

static int luaVoxel_palette_setname(lua_State *s) {
	palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const char *name = luaL_checkstring(s, 2);
	palette->setName(name);
	return 0;
}

static int luaVoxel_palette_fill(lua_State *s) {
	palette::Palette *palette = luaVoxel_toPalette(s, 1);
	palette->fill();
	return 0;
}

static int luaVoxel_palette_setsize(lua_State *s) {
	palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const int cnt = (int)luaL_checkinteger(s, 2);
	palette->setSize(cnt);
	return 0;
}

static int luaVoxel_palette_save(lua_State *s) {
	const palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const char *name = luaL_optstring(s, 2, nullptr);
	lua_pushboolean(s, palette->save(name));
	return 1;
}

static int luaVoxel_palette_exchange(lua_State *s) {
	palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const uint8_t idx1 = luaL_checkinteger(s, 2);
	const uint8_t idx2 = luaL_checkinteger(s, 3);
	palette->exchange(idx1, idx2);
	return 0;
}

static int luaVoxel_palette_copy(lua_State *s) {
	palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const uint8_t from = luaL_checkinteger(s, 2);
	const uint8_t to = luaL_checkinteger(s, 3);
	palette->copy(from, to);
	return 0;
}

static int luaVoxel_palette_hash(lua_State *s) {
	const palette::Palette *palette = luaVoxel_toPalette(s, 1);
	lua_pushinteger(s, (lua_Integer)palette->hash());
	return 1;
}

static int luaVoxel_palette_contraststretching(lua_State *s) {
	palette::Palette *palette = luaVoxel_toPalette(s, 1);
	palette->constrastStretching();
	return 0;
}

static int luaVoxel_palette_whitebalance(lua_State *s) {
	palette::Palette *palette = luaVoxel_toPalette(s, 1);
	palette->whiteBalance();
	return 0;
}

// Normal palette functions

static int luaVoxel_normalpalette_eq(lua_State *s) {
	const palette::NormalPalette *pal1 = luaVoxel_toNormalPalette(s, 1);
	const palette::NormalPalette *pal2 = luaVoxel_toNormalPalette(s, 2);
	lua_pushboolean(s, pal1->hash() == pal2->hash());
	return 1;
}

static int luaVoxel_normalpalette_gc(lua_State *s) {
	palette::NormalPalette *pal = luaVoxel_toNormalPalette(s, 1);
	delete pal;
	return 0;
}

static int luaVoxel_normalpalette_size(lua_State *s) {
	const palette::NormalPalette *pal = luaVoxel_toNormalPalette(s, 1);
	lua_pushinteger(s, (int)pal->size());
	return 1;
}

static int luaVoxel_normalpalette_normal(lua_State *s) {
	const palette::NormalPalette *pal = luaVoxel_toNormalPalette(s, 1);
	const uint8_t idx = luaL_checkinteger(s, 2);
	const math::Vec3f n = pal->normal3f(idx);
	return clua_push(s, n);
}

static int luaVoxel_normalpalette_setnormal(lua_State *s) {
	palette::NormalPalette *pal = luaVoxel_toNormalPalette(s, 1);
	const uint8_t idx = luaL_checkinteger(s, 2);
	const math::Vec3f &n = luaVoxel_getvec<math::Vec3f>(s, 3);
	pal->setNormal(idx, n);
	return 0;
}

static int luaVoxel_normalpalette_closestmatch(lua_State *s) {
	const palette::NormalPalette *pal = luaVoxel_toNormalPalette(s, 1);
	const math::Vec3f &n = luaVoxel_getvec<math::Vec3f>(s, 2);
	const int match = pal->getClosestMatch(n);
	if (match == palette::PaletteNormalNotFound) {
		return clua_error(s, "No matching normal found");
	}
	lua_pushinteger(s, match);
	return 1;
}

static int luaVoxel_normalpalette_load(lua_State *s) {
	palette::NormalPalette *pal = luaVoxel_toNormalPalette(s, 1);
	const char *name = luaL_checkstring(s, 2);
	if (!pal->load(name)) {
		core::String builtInPalettes;
		for (int i = 0; i < lengthof(palette::NormalPalette::builtIn); ++i) {
			if (!builtInPalettes.empty()) {
				builtInPalettes.append(", ");
			}
			builtInPalettes.append(palette::NormalPalette::builtIn[i]);
		}
		return clua_error(s, "Could not load normal palette %s, built-in palettes are: %s", name,
						  builtInPalettes.c_str());
	}
	return 0;
}

static int luaVoxel_normalpalette_save(lua_State *s) {
	const palette::NormalPalette *pal = luaVoxel_toNormalPalette(s, 1);
	const char *name = luaL_optstring(s, 2, nullptr);
	lua_pushboolean(s, pal->save(name));
	return 1;
}

static int luaVoxel_normalpalette_name(lua_State *s) {
	const palette::NormalPalette *pal = luaVoxel_toNormalPalette(s, 1);
	lua_pushstring(s, pal->name().c_str());
	return 1;
}

static int luaVoxel_normalpalette_setname(lua_State *s) {
	palette::NormalPalette *pal = luaVoxel_toNormalPalette(s, 1);
	const char *name = luaL_checkstring(s, 2);
	pal->setName(name);
	return 0;
}

static int luaVoxel_normalpalette_hash(lua_State *s) {
	const palette::NormalPalette *pal = luaVoxel_toNormalPalette(s, 1);
	lua_pushinteger(s, (lua_Integer)pal->hash());
	return 1;
}

static int luaVoxel_normalpalette_new(lua_State *s) {
	return luaVoxel_pushnormalpalette(s, new palette::NormalPalette());
}

static int luaVoxel_normalpalette_tostring(lua_State *s) {
	const palette::NormalPalette *pal = luaVoxel_toNormalPalette(s, 1);
	lua_pushfstring(s, "normalpalette: %s [size: %d]", pal->name().c_str(), (int)pal->size());
	return 1;
}

static int luaVoxel_region_width(lua_State *s) {
	const voxel::Region *region = luaVoxel_toregion(s, 1);
	lua_pushinteger(s, region->getWidthInVoxels());
	return 1;
}

static int luaVoxel_region_height(lua_State *s) {
	const voxel::Region *region = luaVoxel_toregion(s, 1);
	lua_pushinteger(s, region->getHeightInVoxels());
	return 1;
}

static int luaVoxel_region_depth(lua_State *s) {
	const voxel::Region *region = luaVoxel_toregion(s, 1);
	lua_pushinteger(s, region->getDepthInVoxels());
	return 1;
}

static int luaVoxel_region_x(lua_State *s) {
	const voxel::Region *region = luaVoxel_toregion(s, 1);
	lua_pushinteger(s, region->getLowerX());
	return 1;
}

static int luaVoxel_region_y(lua_State *s) {
	const voxel::Region *region = luaVoxel_toregion(s, 1);
	lua_pushinteger(s, region->getLowerY());
	return 1;
}

static int luaVoxel_region_z(lua_State *s) {
	const voxel::Region *region = luaVoxel_toregion(s, 1);
	lua_pushinteger(s, region->getLowerZ());
	return 1;
}

static int luaVoxel_region_center(lua_State *s) {
	const voxel::Region *region = luaVoxel_toregion(s, 1);
	clua_push(s, region->getCenter());
	return 1;
}

static int luaVoxel_region_isonborder(lua_State *s) {
	const voxel::Region *region = luaVoxel_toregion(s, 1);
	const math::Vec3i &pos = clua_tovec<math::Vec3i>(s, 2);
	lua_pushboolean(s, region->isOnBorder(pos));
	return 1;
}

static int luaVoxel_region_mins(lua_State *s) {
	const voxel::Region *region = luaVoxel_toregion(s, 1);
	clua_push(s, region->getLowerCorner());
	return 1;
}

static int luaVoxel_region_maxs(lua_State *s) {
	const voxel::Region *region = luaVoxel_toregion(s, 1);
	clua_push(s, region->getUpperCorner());
	return 1;
}

static int luaVoxel_region_size(lua_State *s) {
	const voxel::Region *region = luaVoxel_toregion(s, 1);
	clua_push(s, region->getDimensionsInVoxels());
	return 1;
}

static int luaVoxel_region_intersects(lua_State *s) {
	const voxel::Region *region = luaVoxel_toregion(s, 1);
	const voxel::Region *region2 = luaVoxel_toregion(s, 2);
	lua_pushboolean(s, voxel::intersects(*region, *region2));
	return 1;
}

static int luaVoxel_region_contains(lua_State *s) {
	const voxel::Region *region = luaVoxel_toregion(s, 1);
	const voxel::Region *region2 = luaVoxel_toregion(s, 2);
	lua_pushboolean(s, region->containsRegion(*region2));
	return 1;
}

static int luaVoxel_region_setmins(lua_State *s) {
	voxel::Region *region = luaVoxel_toregion(s, 1);
	const math::Vec3i &mins = clua_tovec<math::Vec3i>(s, 2);
	region->setLowerCorner(mins);
	return 0;
}

static int luaVoxel_region_setmaxs(lua_State *s) {
	voxel::Region *region = luaVoxel_toregion(s, 1);
	const math::Vec3i &maxs = clua_tovec<math::Vec3i>(s, 2);
	region->setUpperCorner(maxs);
	return 0;
}

static int luaVoxel_region_tostring(lua_State *s) {
	const voxel::Region *region = luaVoxel_toregion(s, 1);
	const math::Vec3i &mins = region->getLowerCorner();
	const math::Vec3i &maxs = region->getUpperCorner();
	lua_pushfstring(s, "region: [%d:%d:%d]/[%d:%d:%d]", mins.x, mins.y, mins.z, maxs.x, maxs.y, maxs.z);
	return 1;
}

static int luaVoxel_region_new(lua_State *s) {
	const int minsx = (int)luaL_checkinteger(s, 1);
	const int minsy = (int)luaL_checkinteger(s, 2);
	const int minsz = (int)luaL_checkinteger(s, 3);
	const int maxsx = (int)luaL_checkinteger(s, 4);
	const int maxsy = (int)luaL_checkinteger(s, 5);
	const int maxsz = (int)luaL_checkinteger(s, 6);
	return luaVoxel_pushregion(s, voxel::Region(minsx, minsy, minsz, maxsx, maxsy, maxsz));
}

static int luaVoxel_region_eq(lua_State *s) {
	const voxel::Region *region = luaVoxel_toregion(s, 1);
	const voxel::Region *region2 = luaVoxel_toregion(s, 2);
	lua_pushboolean(s, *region == *region2);
	return 1;
}

static int luaVoxel_region_gc(lua_State *s) {
	voxel::Region *region = luaVoxel_toregion(s, 1);
	delete region;
	return 0;
}

static int luaVoxel_scenegraph_updatetransforms(lua_State *s) {
	scenegraph::SceneGraph *sceneGraph = luaVoxel_scenegraph(s);
	sceneGraph->updateTransforms();
	return 0;
}

static int luaVoxel_scenegraph_align(lua_State *s) {
	scenegraph::SceneGraph *sceneGraph = luaVoxel_scenegraph(s);
	int padding = (int)luaL_optinteger(s, 1, 2);
	sceneGraph->align(padding);
	return 0;
}

static int luaVoxel_scenegraph_identifybodypart(lua_State *s) {
	const char *name = luaL_checkstring(s, 1);
	const core::String part = scenegraph::identifyBodyPart(name);
	if (part.empty()) {
		lua_pushnil(s);
	} else {
		lua_pushstring(s, part.c_str());
	}
	return 1;
}

static int luaVoxel_scenegraph_detectbodypartside(lua_State *s) {
	const char *name = luaL_checkstring(s, 1);
	const core::String side = scenegraph::detectBodyPartSide(name);
	if (side.empty()) {
		lua_pushnil(s);
	} else {
		lua_pushstring(s, side.c_str());
	}
	return 1;
}

static int luaVoxel_scenegraph_identifybodypartskipmessage(lua_State *s) {
	lua_pushstring(s, scenegraph::identifyBodyPartSkipMessage());
	return 1;
}

static scenegraph::SceneGraphNodeType toNodeType(const char *type) {
	for (int i = 0; i < lengthof(scenegraph::SceneGraphNodeTypeStr); ++i) {
		if (core::string::iequals(type, scenegraph::SceneGraphNodeTypeStr[i])) {
			return (scenegraph::SceneGraphNodeType)i;
		}
	}
	return scenegraph::SceneGraphNodeType::Unknown;
}

static int luaVoxel_scenegraph_new_node(lua_State *s) {
	const char *name = lua_tostring(s, 1);
	voxel::RawVolume *v = nullptr;
	bool visible = true;
	scenegraph::SceneGraphNodeType type;
	if (luaVoxel_isregion(s, 2)) {
		const voxel::Region *region = luaVoxel_toregion(s, 2);
		visible = clua_optboolean(s, 3, true);
		v = new voxel::RawVolume(*region);
		type = scenegraph::SceneGraphNodeType::Model;
	} else {
		visible = clua_optboolean(s, 2, true);
		const char *nodeTypeStr =
			luaL_optstring(s, 3, scenegraph::SceneGraphNodeTypeStr[(int)scenegraph::SceneGraphNodeType::Group]);
		type = toNodeType(nodeTypeStr);
		if (type == scenegraph::SceneGraphNodeType::Root) {
			return clua_error(s, "Root node can not be created");
		}
		if (type == scenegraph::SceneGraphNodeType::Model) {
			return clua_error(s, "No region defined for model node");
		}
		if (type == scenegraph::SceneGraphNodeType::Unknown) {
			return clua_error(s, "Unknown node type %s", nodeTypeStr);
		}
		if (type == scenegraph::SceneGraphNodeType::ModelReference) {
			// TODO: not implemented yet a reference node id is missing
			return clua_error(s, "Can't create this type of node");
		}
	}
	scenegraph::SceneGraphNode node(type);
	if (type == scenegraph::SceneGraphNodeType::Model) {
		node.setVolume(v);
	}
	node.setName(name);
	node.setVisible(visible);
	scenegraph::SceneGraph *sceneGraph = luaVoxel_scenegraph(s);
	lua_getglobal(s, luaVoxel_globalnodeid());
	int currentNodeId = lua_tointeger(s, -1);
	lua_pop(s, 1);
	const int nodeId = sceneGraph->emplace(core::move(node), currentNodeId);
	if (nodeId == InvalidNodeId) {
		return clua_error(s, "Failed to add new %s node", scenegraph::SceneGraphNodeTypeStr[(int)type]);
	}

	return luaVoxel_pushscenegraphnode(s, sceneGraph->node(nodeId));
}

static int luaVoxel_scenegraph_add_data(lua_State *s) {
	size_t nameSize, mimeSize, size, roleSize;
	const char *name = luaL_checklstring(s, 1, &nameSize);
	const char *mime = luaL_checklstring(s, 2, &mimeSize);
	const char *bytes = luaL_checklstring(s, 3, &size);
	const char *role = luaL_optlstring(s, 4, "", &roleSize);
	luaL_argcheck(s, nameSize > 0 && nameSize <= 255 && core::string::len(name) == nameSize, 1, "invalid Data node name");
	luaL_argcheck(s, mimeSize > 0 && mimeSize <= 128 && core::string::len(mime) == mimeSize, 2, "invalid MIME type");
	luaL_argcheck(s, size <= SceneGraphNode::MaxBlobBytes, 3, "Data node exceeds the blob size limit");
	luaL_argcheck(s, roleSize <= 128 && core::string::len(role) == roleSize, 4, "invalid Data node role");

	SceneGraph &graph = *luaVoxel_scenegraph(s);
	bool ambiguous;
	if (graph.rootDataNode(name, &ambiguous) || ambiguous) {
		return clua_error(s, "Data node '%s' already exists", name);
	}
	int id = InvalidNodeId;
	{
		SceneGraphNode node(SceneGraphNodeType::Data);
		node.setName(name);
		node.setProperty("mimetype", mime);
		if (*role) {
			node.setProperty("role", role);
		}
		if (node.setBlobData(bytes, size)) {
			id = graph.emplace(core::move(node), 0);
		}
	}
	if (id == InvalidNodeId) {
		return clua_error(s, "Failed to add Data node '%s'", name);
	}
	return luaVoxel_pushscenegraphnode(s, graph.node(id));
}

static int luaVoxel_scenegraph_add_data_jsonhelp(lua_State *s) {
	lua_pushliteral(s, R"({
		"name": "addData",
		"summary": "Add a uniquely named Data node under the scene root. Save as VENGI to keep it in the scene.",
		"parameters": [
			{"name": "name", "type": "string", "description": "Name of the Data node."},
			{"name": "mime", "type": "string", "description": "MIME type of the bytes."},
			{"name": "bytes", "type": "string", "description": "Binary data, up to 1 MiB."},
			{"name": "role", "type": "string", "description": "Optional Data node role."}
		],
		"returns": [{"type": "node", "description": "The embedded Data node."}]
	})");
	return 1;
}

static int luaVoxel_scenegraph_addanimation(lua_State *s) {
	scenegraph::SceneGraph *sceneGraph = luaVoxel_scenegraph(s);
	const char *name = luaL_checkstring(s, 1);
	lua_pushboolean(s, sceneGraph->addAnimation(name));
	return 1;
}

static int luaVoxel_scenegraph_hasanimation(lua_State *s) {
	scenegraph::SceneGraph *sceneGraph = luaVoxel_scenegraph(s);
	const char *name = luaL_checkstring(s, 1);
	lua_pushboolean(s, sceneGraph->hasAnimation(name));
	return 1;
}

static int luaVoxel_scenegraph_setanimation(lua_State *s) {
	scenegraph::SceneGraph *sceneGraph = luaVoxel_scenegraph(s);
	const char *name = luaL_checkstring(s, 1);
	lua_pushboolean(s, sceneGraph->setAnimation(name));
	return 1;
}

static int luaVoxel_scenegraph_activeanimation(lua_State *s) {
	scenegraph::SceneGraph *sceneGraph = luaVoxel_scenegraph(s);
	lua_pushstring(s, sceneGraph->activeAnimation().c_str());
	return 1;
}

static int luaVoxel_scenegraph_animations(lua_State *s) {
	scenegraph::SceneGraph *sceneGraph = luaVoxel_scenegraph(s);
	const scenegraph::SceneGraphAnimationIds &animations = sceneGraph->animations();
	lua_newtable(s);
	for (size_t i = 0; i < animations.size(); ++i) {
		lua_pushstring(s, animations[i].c_str());
		lua_rawseti(s, -2, (int)i + 1);
	}
	return 1;
}

static int luaVoxel_scenegraph_duplicateanimation(lua_State *s) {
	scenegraph::SceneGraph *sceneGraph = luaVoxel_scenegraph(s);
	const char *animation = luaL_checkstring(s, 1);
	const char *newName = luaL_checkstring(s, 2);
	lua_pushboolean(s, sceneGraph->duplicateAnimation(animation, newName));
	return 1;
}

static int luaVoxel_scenegraphnode_volume(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	if (!node->node->isModelNode()) {
		return clua_error(s, "Node is no model node");
	}
	return luaVoxel_pushvolumewrapper(s, node);
}

static int luaVoxel_scenegraphnode_palette(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	palette::Palette &palette = node->node->palette();
	return luaVoxel_pushpalette(s, palette);
}

static int luaVoxel_scenegraphnode_is_point(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	lua_pushboolean(s, node->node->type() == scenegraph::SceneGraphNodeType::Point ? 1 : 0);
	return 1;
}

static int luaVoxel_scenegraphnode_is_camera(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	lua_pushboolean(s, node->node->type() == scenegraph::SceneGraphNodeType::Camera ? 1 : 0);
	return 1;
}

static int luaVoxel_scenegraphnode_is_particle_emitter(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	lua_pushboolean(s, node->node->isParticleEmitterNode() ? 1 : 0);
	return 1;
}

static int luaVoxel_scenegraphnode_is_group(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	lua_pushboolean(s, node->node->type() == scenegraph::SceneGraphNodeType::Group ? 1 : 0);
	return 1;
}

static int luaVoxel_scenegraphnode_is_model(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	lua_pushboolean(s, node->node->isModelNode() ? 1 : 0);
	return 1;
}

static int luaVoxel_scenegraphnode_is_modelref(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	lua_pushboolean(s, node->node->isReferenceNode() ? 1 : 0);
	return 1;
}

static int luaVoxel_scenegraphnode_clone(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	scenegraph::SceneGraph *sceneGraph = luaVoxel_scenegraph(s);
	const int nodeId =
		scenegraph::copyNodeToSceneGraph(*sceneGraph, *node->node, sceneGraph->parentId(*node->node), false);
	if (nodeId == InvalidNodeId) {
		return clua_error(s, "Failed to clone node %d", node->node->id());
	}
	return luaVoxel_pushscenegraphnode(s, sceneGraph->node(nodeId));
}

static int luaVoxel_scenegraphnode_createreference(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	scenegraph::SceneGraph *sceneGraph = luaVoxel_scenegraph(s);
	int parentId = (int)luaL_optinteger(s, 2, -1);
	if (!node->node->isModelNode()) {
		return clua_error(s, "Node %d is not a Model - only Model nodes can be referenced (got type %s)",
						  node->node->id(), scenegraph::SceneGraphNodeTypeStr[(int)node->node->type()]);
	}
	if (!node->node->isReferenceable()) {
		return clua_error(s, "Node %d is not referenceable", node->node->id());
	}
	const int refId = scenegraph::createNodeReference(*sceneGraph, *node->node, parentId);
	if (refId == InvalidNodeId) {
		return clua_error(s, "Failed to create reference for node %d", node->node->id());
	}
	return luaVoxel_pushscenegraphnode(s, sceneGraph->node(refId));
}

static int luaVoxel_scenegraphnode_parent(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	const core::String &parentUUID = node->node->parentUUID().str();
	lua_pushstring(s, parentUUID.c_str());
	return 1;
}

static int luaVoxel_scenegraphnode_setname(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	const char *newName = lua_tostring(s, 2);
	node->node->setName(newName);
	return 0;
}

static int luaVoxel_scenegraphnode_keyframe(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	scenegraph::KeyFrameIndex keyFrameIdx = (scenegraph::KeyFrameIndex)luaL_checkinteger(s, 2);
	scenegraph::SceneGraphKeyFrames *keyFrames = node->node->keyFrames();
	if ((int)keyFrameIdx < 0 || (int)keyFrameIdx >= (int)keyFrames->size()) {
		return clua_error(s, "Keyframe index out of bounds: %i/%i", keyFrameIdx, (int)keyFrames->size());
	}
	luaVoxel_pushkeyframe(s, *node->node, keyFrameIdx);
	return 1;
}

static int luaVoxel_scenegraphnode_keyframeforframe(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	scenegraph::FrameIndex frame = (scenegraph::FrameIndex)luaL_checkinteger(s, 2);
	scenegraph::KeyFrameIndex keyFrameIdx = node->node->keyFrameForFrame(frame);
	if (keyFrameIdx == InvalidKeyFrame) {
		return clua_error(s, "No keyframe for frame %d", frame);
	}
	luaVoxel_pushkeyframe(s, *node->node, keyFrameIdx);
	return 1;
}

static int luaVoxel_scenegraphnode_hasframe(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	scenegraph::FrameIndex frame = (scenegraph::FrameIndex)luaL_checkinteger(s, 2);
	lua_pushboolean(s, node->node->hasKeyFrameForFrame(frame));
	return 1;
}

static int luaVoxel_scenegraphnode_removekeyframeforframe(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	scenegraph::FrameIndex frame = (scenegraph::FrameIndex)luaL_checkinteger(s, 2);
	scenegraph::KeyFrameIndex existingIndex = InvalidKeyFrame;
	if (!node->node->hasKeyFrameForFrame(frame, &existingIndex)) {
		return clua_error(s, "Failed to remove keyframe for frame %d", frame);
	}
	if (!node->node->removeKeyFrame(existingIndex)) {
		return clua_error(s, "Failed to remove keyframe %d", existingIndex);
	}
	scenegraph::SceneGraph *sceneGraph = luaVoxel_scenegraph(s);
	sceneGraph->markKeyFramesDirty(node->node->id());
	return 0;
}

static int luaVoxel_scenegraphnode_removekeyframe(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	scenegraph::KeyFrameIndex keyFrameIdx = (scenegraph::KeyFrameIndex)luaL_checkinteger(s, 2);
	if (!node->node->removeKeyFrameByIndex(keyFrameIdx)) {
		return clua_error(s, "Failed to remove keyframe %d", keyFrameIdx);
	}
	scenegraph::SceneGraph *sceneGraph = luaVoxel_scenegraph(s);
	sceneGraph->markKeyFramesDirty(node->node->id());
	return 0;
}

static int luaVoxel_scenegraphnode_addframe(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	const int frameIdx = (int)luaL_checkinteger(s, 2);
	scenegraph::InterpolationType interpolation =
		(scenegraph::InterpolationType)luaL_optinteger(s, 3, (int)scenegraph::InterpolationType::Linear);
	scenegraph::KeyFrameIndex existingIndex = InvalidKeyFrame;
	if (node->node->hasKeyFrameForFrame(frameIdx, &existingIndex)) {
		return clua_error(s, "Keyframe for frame %d already exists (%d)", frameIdx, (int)existingIndex);
	}
	scenegraph::KeyFrameIndex newKeyFrameIdx = node->node->addKeyFrame(frameIdx);
	if (newKeyFrameIdx == InvalidKeyFrame) {
		return clua_error(s, "Failed to add keyframe for frame %d", frameIdx);
	}
	scenegraph::SceneGraph *sceneGraph = luaVoxel_scenegraph(s);
	sceneGraph->markKeyFramesDirty(node->node->id());
	scenegraph::SceneGraphKeyFrame &kf = node->node->keyFrame(newKeyFrameIdx);
	kf.interpolation = interpolation;
	const scenegraph::SceneGraphKeyFrame &prevKf = node->node->keyFrame(newKeyFrameIdx - 1);
	kf.transform() = prevKf.transform();
	kf.longRotation = prevKf.longRotation;
	luaVoxel_pushkeyframe(s, *node->node, newKeyFrameIdx);
	return 1;
}

static int luaVoxel_keyframe_index(lua_State *s) {
	LuaKeyFrame *keyFrame = luaVoxel_tokeyframe(s, 1);
	lua_pushinteger(s, keyFrame->keyFrameIdx);
	return 1;
}

static int luaVoxel_keyframe_frame(lua_State *s) {
	LuaKeyFrame *keyFrame = luaVoxel_tokeyframe(s, 1);
	const scenegraph::SceneGraphKeyFrame &kf = keyFrame->keyFrame();
	lua_pushinteger(s, kf.frameIdx);
	return 1;
}

static scenegraph::InterpolationType toInterpolationType(const core::String &type) {
	for (int i = 0; i < lengthof(scenegraph::InterpolationTypeStr); ++i) {
		if (type == scenegraph::InterpolationTypeStr[i]) {
			return (scenegraph::InterpolationType)i;
		}
	}
	return scenegraph::InterpolationType::Max;
}

static int luaVoxel_keyframe_interpolation(lua_State *s) {
	LuaKeyFrame *keyFrame = luaVoxel_tokeyframe(s, 1);
	const scenegraph::SceneGraphKeyFrame &kf = keyFrame->keyFrame();
	lua_pushstring(s, scenegraph::InterpolationTypeStr[(int)kf.interpolation]);
	return 1;
}

static int luaVoxel_keyframe_setinterpolation(lua_State *s) {
	LuaKeyFrame *keyFrame = luaVoxel_tokeyframe(s, 1);
	const scenegraph::InterpolationType interpolation = toInterpolationType(luaL_checkstring(s, 2));
	if (interpolation == scenegraph::InterpolationType::Max) {
		return clua_error(s, "Invalid interpolation type given");
	}
	scenegraph::SceneGraphKeyFrame &kf = keyFrame->keyFrame();
	kf.interpolation = interpolation;
	return 0;
}

static int luaVoxel_keyframe_localscale(lua_State *s) {
	LuaKeyFrame *keyFrame = luaVoxel_tokeyframe(s, 1);
	const scenegraph::SceneGraphKeyFrame &kf = keyFrame->keyFrame();
	clua_push(s, kf.transform().localScale());
	return 1;
}

static void luaVoxel_keyframe_updatetransform(lua_State *s, LuaKeyFrame *keyFrame) {
	scenegraph::SceneGraph *sceneGraph = luaVoxel_scenegraph(s);
	scenegraph::SceneGraphKeyFrame &kf = keyFrame->keyFrame();
	kf.transform().update(*sceneGraph, *keyFrame->node, kf.frameIdx, true);
	sceneGraph->markKeyFramesDirty(keyFrame->node->id());
}

static int luaVoxel_keyframe_setlocalscale(lua_State *s) {
	LuaKeyFrame *keyFrame = luaVoxel_tokeyframe(s, 1);
	const math::Vec3f &val = luaVoxel_getvec<math::Vec3f>(s, 2);
	scenegraph::SceneGraphKeyFrame &kf = keyFrame->keyFrame();
	kf.transform().setLocalScale(val);
	luaVoxel_keyframe_updatetransform(s, keyFrame);
	return 0;
}

static int luaVoxel_keyframe_localorientation(lua_State *s) {
	LuaKeyFrame *keyFrame = luaVoxel_tokeyframe(s, 1);
	const scenegraph::SceneGraphKeyFrame &kf = keyFrame->keyFrame();
	clua_push(s, kf.transform().localOrientation());
	return 1;
}

static int luaVoxel_keyframe_setlocalorientation(lua_State *s) {
	LuaKeyFrame *keyFrame = luaVoxel_tokeyframe(s, 1);
	math::Quatf val;
	if (clua_isquat(s, 2)) {
		val = clua_toquat(s, 2);
	} else {
		const float x = (float)luaL_checknumber(s, 2);
		const float y = (float)luaL_checknumber(s, 3);
		const float z = (float)luaL_checknumber(s, 4);
		const float w = (float)luaL_checknumber(s, 5);
		val = math::Quatf::wxyz(w, x, y, z);
	}
	scenegraph::SceneGraphKeyFrame &kf = keyFrame->keyFrame();
	kf.transform().setLocalOrientation(val);
	luaVoxel_keyframe_updatetransform(s, keyFrame);
	return 0;
}

static int luaVoxel_keyframe_localtranslation(lua_State *s) {
	LuaKeyFrame *keyFrame = luaVoxel_tokeyframe(s, 1);
	const scenegraph::SceneGraphKeyFrame &kf = keyFrame->keyFrame();
	clua_push(s, kf.transform().localTranslation());
	return 1;
}

static int luaVoxel_keyframe_setlocaltranslation(lua_State *s) {
	LuaKeyFrame *keyFrame = luaVoxel_tokeyframe(s, 1);
	const math::Vec3f &val = luaVoxel_getvec<math::Vec3f>(s, 2);
	scenegraph::SceneGraphKeyFrame &kf = keyFrame->keyFrame();
	kf.transform().setLocalTranslation(val);
	luaVoxel_keyframe_updatetransform(s, keyFrame);
	return 0;
}

static int luaVoxel_keyframe_worldscale(lua_State *s) {
	LuaKeyFrame *keyFrame = luaVoxel_tokeyframe(s, 1);
	const scenegraph::SceneGraphKeyFrame &kf = keyFrame->keyFrame();
	clua_push(s, kf.transform().worldScale());
	return 1;
}

static int luaVoxel_keyframe_setworldscale(lua_State *s) {
	LuaKeyFrame *keyFrame = luaVoxel_tokeyframe(s, 1);
	const math::Vec3f &val = luaVoxel_getvec<math::Vec3f>(s, 2);
	scenegraph::SceneGraphKeyFrame &kf = keyFrame->keyFrame();
	kf.transform().setWorldScale(val);
	luaVoxel_keyframe_updatetransform(s, keyFrame);
	return 0;
}

static int luaVoxel_keyframe_worldorientation(lua_State *s) {
	LuaKeyFrame *keyFrame = luaVoxel_tokeyframe(s, 1);
	const scenegraph::SceneGraphKeyFrame &kf = keyFrame->keyFrame();
	clua_push(s, kf.transform().worldOrientation());
	return 1;
}

static int luaVoxel_keyframe_setworldorientation(lua_State *s) {
	LuaKeyFrame *keyFrame = luaVoxel_tokeyframe(s, 1);
	math::Quatf val;
	if (clua_isquat(s, 2)) {
		val = clua_toquat(s, 2);
	} else {
		const float x = (float)luaL_checknumber(s, 2);
		const float y = (float)luaL_checknumber(s, 3);
		const float z = (float)luaL_checknumber(s, 4);
		const float w = (float)luaL_checknumber(s, 5);
		val = math::Quatf::wxyz(w, x, y, z);
	}
	scenegraph::SceneGraphKeyFrame &kf = keyFrame->keyFrame();
	kf.transform().setWorldOrientation(val);
	luaVoxel_keyframe_updatetransform(s, keyFrame);
	return 0;
}

static int luaVoxel_keyframe_worldtranslation(lua_State *s) {
	LuaKeyFrame *keyFrame = luaVoxel_tokeyframe(s, 1);
	const scenegraph::SceneGraphKeyFrame &kf = keyFrame->keyFrame();
	clua_push(s, kf.transform().worldTranslation());
	return 1;
}

static int luaVoxel_keyframe_setworldtranslation(lua_State *s) {
	LuaKeyFrame *keyFrame = luaVoxel_tokeyframe(s, 1);
	const math::Vec3f &val = luaVoxel_getvec<math::Vec3f>(s, 2);
	scenegraph::SceneGraphKeyFrame &kf = keyFrame->keyFrame();
	kf.transform().setWorldTranslation(val);
	luaVoxel_keyframe_updatetransform(s, keyFrame);
	return 0;
}

static int luaVoxel_keyframe_gc(lua_State *s) {
	LuaKeyFrame *keyFrame = luaVoxel_tokeyframe(s, 1);
	delete keyFrame;
	return 0;
}

static int luaVoxel_keyframe_tostring(lua_State *s) {
	LuaKeyFrame *keyFrame = luaVoxel_tokeyframe(s, 1);
	const scenegraph::SceneGraphKeyFrame &kf = keyFrame->keyFrame();
	const scenegraph::SceneGraphTransform &transform = kf.transform();
	const math::Vec3f &localTranslation = transform.localTranslation();
	const math::Quatf &localOrientation = transform.localOrientation();
	const math::Vec3f &localScale = transform.localScale();
	const math::Vec3f &worldTranslation = transform.worldTranslation();
	const math::Quatf &worldOrientation = transform.worldOrientation();
	const math::Vec3f &worldScale = transform.worldScale();
	lua_pushfstring(s,
					"keyframe: [frame: %d], [interpolation: %s], "
					"[localTranslation: %f:%f:%f], [localOrientation: %f:%f:%f:%f], [localScale: %f:%f:%f]"
					"[worldTranslation: %f:%f:%f], [worldOrientation: %f:%f:%f:%f], [worldScale: %f:%f:%f]",
					kf.frameIdx, scenegraph::InterpolationTypeStr[(int)kf.interpolation], localTranslation.x,
					localTranslation.y, localTranslation.z, localOrientation.x, localOrientation.y, localOrientation.z,
					localOrientation.w, localScale.x, localScale.y, localScale.z, worldTranslation.x,
					worldTranslation.y, worldTranslation.z, worldOrientation.x, worldOrientation.y, worldOrientation.z,
					worldOrientation.w, worldScale.x, worldScale.y, worldScale.z);
	return 1;
}

static int luaVoxel_scenegraphnode_setpalette(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	palette::Palette *palette = luaVoxel_toPalette(s, 2);
	if (clua_optboolean(s, 3, false)) {
		node->node->remapToPalette(*palette);
	}
	node->node->setPalette(*palette);
	return 0;
}

static int luaVoxel_scenegraphnode_removeunusedcolors(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	const bool reindexPalette = clua_optboolean(s, 2, true);
	lua_pushboolean(s, node->node->removeUnusedColors(reindexPalette) ? 1 : 0);
	return 1;
}

static int luaVoxel_scenegraphnode_normalpalette(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	palette::NormalPalette &pal = node->node->normalPalette();
	return luaVoxel_pushnormalpalette(s, pal);
}

static int luaVoxel_scenegraphnode_setnormalpalette(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	palette::NormalPalette *pal = luaVoxel_toNormalPalette(s, 2);
	node->node->setNormalPalette(*pal);
	return 0;
}

static int luaVoxel_scenegraphnode_hasnormalpalette(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	lua_pushboolean(s, node->node->hasNormalPalette());
	return 1;
}

static int luaVoxel_scenegraphnode_setpivot(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	const math::Vec3f &val = luaVoxel_getvec<math::Vec3f>(s, 2);
	const bool translate = clua_optboolean(s, 3, true);
	const math::Vec3f oldPivot = node->node->pivot();
	if (node->node->setPivot(val)) {
		if (translate) {
			const math::Vec3f deltaPivot = val - oldPivot;
			const math::Vec3f size = node->node->region().getDimensionsInVoxels();
			const math::Vec3f dp = deltaPivot * size;
			for (auto *keyFrames : node->node->allKeyFrames()) {
				for (scenegraph::SceneGraphKeyFrame &keyFrame : keyFrames->value) {
					scenegraph::SceneGraphTransform &transform = keyFrame.transform();
					const math::Mat3f rs(transform.localMatrix());
					transform.setLocalTranslation(transform.localTranslation() + rs * dp);
				}
			}
		}
		scenegraph::SceneGraph *sceneGraph = luaVoxel_scenegraph(s);
		sceneGraph->updateTransforms();
	}
	return 0;
}

static int luaVoxel_scenegraphnode_pivot(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	return clua_push(s, node->node->pivot());
}

static int luaVoxel_scenegraphnode_numkeyframes(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	const scenegraph::SceneGraphKeyFrames *keyFrames = node->node->keyFrames();
	if (keyFrames == nullptr) {
		lua_pushinteger(s, 0);
	} else {
		lua_pushinteger(s, (int)keyFrames->size());
	}
	return 1;
}

static int luaVoxel_scenegraphnode_children(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	const auto &children = node->node->children();
	lua_newtable(s);
	int outIdx = 1;
	for (size_t i = 0; i < children.size(); ++i) {
		if (!children[i].isValid()) {
			continue;
		}
		lua_pushstring(s, children[i].str().c_str());
		lua_rawseti(s, -2, outIdx++);
	}
	return 1;
}

static int luaVoxel_scenegraphnode_region(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	if (!node->node->isAnyModelNode()) {
		return clua_error(s, "Node is not a model node");
	}
	const voxel::Region &region = node->node->region();
	return luaVoxel_pushregion(s, region);
}

static int luaVoxel_scenegraphnode_bounds(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	const lua_Integer frame = luaL_optinteger(s, 2, 0);
	if (frame < 0) {
		return clua_error(s, "Invalid bounds frame");
	}
	scenegraph::SceneGraph &graph = *luaVoxel_scenegraph(s);
	graph.updateTransforms();
	bool found = false;
	math::Vec3f mins(0);
	math::Vec3f maxs(0);
	const auto accumulate = [&](const scenegraph::SceneGraphNode &part) {
		if (!part.isAnyModelNode() || !graph.resolveVolume(part)) {
			return;
		}
		const scenegraph::FrameTransform transform = graph.transformForFrame(part, (scenegraph::FrameIndex)frame);
		const voxel::Region &region = graph.resolveRegion(part);
		const math::OBBF obb = scenegraph::toOBB(true, region, part.pivot(), transform);
		const math::AABB<float> box = scenegraph::toAABB(obb);
		if (!box.isValid()) {
			return;
		}
		mins = found ? math::min(mins, box.mins()) : box.mins();
		maxs = found ? math::max(maxs, box.maxs()) : box.maxs();
		found = true;
	};
	accumulate(*node->node);
	graph.visitChildren(node->node->id(), true, accumulate);
	if (!found) {
		lua_pushnil(s);
		return 1;
	}
	clua_push(s, mins);
	clua_push(s, maxs);
	return 2;
}

static int luaVoxel_scenegraphnode_clearselection(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	node->node->clearSelection();
	return 0;
}

static int luaVoxel_scenegraphnode_hide(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	node->node->setVisible(false);
	return 0;
}

static int luaVoxel_scenegraphnode_show(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	node->node->setVisible(true);
	return 0;
}

static int luaVoxel_scenegraphnode_lock(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	node->node->setLocked(true);
	return 0;
}

static int luaVoxel_scenegraphnode_unlock(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	node->node->setLocked(false);
	return 0;
}

static int luaVoxel_scenegraphnode_isvisible(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	lua_pushboolean(s, node->node->visible() ? 1 : 0);
	return 1;
}

static int luaVoxel_scenegraphnode_islocked(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	lua_pushboolean(s, node->node->locked() ? 1 : 0);
	return 1;
}

static int luaVoxel_scenegraphnode_setproperty(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	const char *key = luaL_checkstring(s, 2);
	if (key == nullptr) {
		return clua_error(s, "Key is nil");
	}
	const char *value = luaL_checkstring(s, 3);
	if (value == nullptr) {
		return clua_error(s, "Value is nil");
	}
	const bool ret = node->node->setProperty(key, value);
	lua_pushboolean(s, ret ? 1 : 0);
	return 1;
}

static int luaVoxel_scenegraphnode_tostring(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	lua_pushfstring(s, "node: [%d, %s]", node->node->id(), node->node->name().c_str());
	return 1;
}

static int luaVoxel_scenegraphnode_gc(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	delete node;
	return 0;
}

static int luaVoxel_volumewrapper_crop_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "crop",
		"summary": "Crop the volume to remove empty space around the voxels.",
		"parameters": [],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_fillhollow_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "fillHollow",
		"summary": "Fill hollow areas in the volume with the specified voxel color.",
		"parameters": [
			{"name": "color", "type": "integer", "description": "The color index to fill with (optional, default 1)."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_hollow_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "hollow",
		"summary": "Make the volume hollow by removing interior voxels.",
		"parameters": [],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_importheightmap_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "importHeightmap",
		"summary": "Import a heightmap image into the volume.",
		"parameters": [
			{"name": "image", "type": "string", "description": "Path to the heightmap image."},
			{"name": "underground", "type": "integer", "description": "Color index for underground voxels (optional)."},
			{"name": "surface", "type": "integer", "description": "Color index for surface voxels (optional)."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_importcoloredheightmap_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "importColoredHeightmap",
		"summary": "Import a colored heightmap image into the volume.",
		"parameters": [
			{"name": "image", "type": "string", "description": "Path to the colored heightmap image."},
			{"name": "underground", "type": "integer", "description": "Color index for underground voxels (optional)."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_importimageasvolume_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "importImageAsVolume",
		"summary": "Import an image as a 3D volume using depth information.",
		"parameters": [
			{"name": "texture", "type": "string", "description": "Path to the texture image."},
			{"name": "depthmap", "type": "string", "description": "Path to the depth map image (optional)."},
			{"name": "palette", "type": "palette", "description": "Palette to use (optional)."},
			{"name": "thickness", "type": "integer", "description": "Thickness of the volume (optional, default 8)."},
			{"name": "bothSides", "type": "boolean", "description": "Create voxels on both sides (optional, default false)."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_mirroraxis_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "mirrorAxis",
		"summary": "Mirror the volume along the specified axis.",
		"parameters": [
			{"name": "axis", "type": "string", "description": "The axis to mirror along: 'x', 'y', or 'z' (default 'y')."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_rotateaxis_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "rotateAxis",
		"summary": "Rotate the volume 90 degrees around the specified axis.",
		"parameters": [
			{"name": "axis", "type": "string", "description": "The axis to rotate around: 'x', 'y', or 'z' (default 'y')."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_setvoxel_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "setVoxel",
		"summary": "Set a voxel at the specified coordinates.",
		"parameters": [
			{"name": "x", "type": "integer", "description": "The x coordinate."},
			{"name": "y", "type": "integer", "description": "The y coordinate."},
			{"name": "z", "type": "integer", "description": "The z coordinate."},
			{"name": "color", "type": "integer", "description": "The color index to set, or -1 for air (optional, default 1)."},
			{"name": "normal", "type": "integer", "description": "The normal palette index (optional, default NO_NORMAL)."}
		],
		"returns": [
			{"type": "boolean", "description": "True if the voxel was set within the region, false otherwise."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_setnormal_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "setNormal",
		"summary": "Set the normal index on an existing voxel at the specified coordinates.",
		"parameters": [
			{"name": "x", "type": "integer", "description": "The x coordinate."},
			{"name": "y", "type": "integer", "description": "The y coordinate."},
			{"name": "z", "type": "integer", "description": "The z coordinate."},
			{"name": "normal", "type": "integer", "description": "The normal palette index."}
		],
		"returns": [
			{"type": "boolean", "description": "True if the voxel was updated, false if the voxel is air or outside the region."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_normal_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "normal",
		"summary": "Get the normal palette index of the voxel at the specified coordinates.",
		"parameters": [
			{"name": "x", "type": "integer", "description": "The x coordinate."},
			{"name": "y", "type": "integer", "description": "The y coordinate."},
			{"name": "z", "type": "integer", "description": "The z coordinate."}
		],
		"returns": [
			{"type": "integer", "description": "The normal palette index of the voxel (0 means no normal)."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_flags_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "flags",
		"summary": "Get the flags of the voxel at the specified coordinates.",
		"parameters": [
			{"name": "x", "type": "integer", "description": "The x coordinate."},
			{"name": "y", "type": "integer", "description": "The y coordinate."},
			{"name": "z", "type": "integer", "description": "The z coordinate."}
		],
		"returns": [
			{"type": "integer", "description": "The flags of the voxel at the specified coordinates." }
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_isselected_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "isSelected",
		"summary": "Check whether the voxel at the specified coordinates is selected (has the outline flag).",
		"parameters": [
			{"name": "x", "type": "integer", "description": "The x coordinate."},
			{"name": "y", "type": "integer", "description": "The y coordinate."},
			{"name": "z", "type": "integer", "description": "The z coordinate."}
		],
		"returns": [
			{"type": "boolean", "description": "True if the voxel is selected, false otherwise."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_setselected_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "setSelected",
		"summary": "Set or clear the selection (outline flag) on a solid voxel at the specified coordinates. Air voxels cannot be selected.",
		"parameters": [
			{"name": "x", "type": "integer", "description": "The x coordinate."},
			{"name": "y", "type": "integer", "description": "The y coordinate."},
			{"name": "z", "type": "integer", "description": "The z coordinate."},
			{"name": "selected", "type": "boolean", "description": "True to select, false to deselect (optional, default true)."}
		],
		"returns": [
			{"type": "boolean", "description": "True if the voxel was inside the region and not air, false otherwise."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_visitslopesurface_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "visitSlopeSurface",
		"summary": "Visit all surface voxels that lie on a slope plane starting from the given position. The visitor callback is called with (x, y, z) for each accepted voxel.",
		"parameters": [
			{"name": "x", "type": "integer", "description": "The x coordinate of the seed voxel."},
			{"name": "y", "type": "integer", "description": "The y coordinate of the seed voxel."},
			{"name": "z", "type": "integer", "description": "The z coordinate of the seed voxel."},
			{"name": "face", "type": "string", "description": "The face direction (e.g. 'up', 'positivey')."},
			{"name": "maxDeviation", "type": "integer", "description": "Maximum height deviation from the slope plane."},
			{"name": "sampleDistance", "type": "integer", "description": "Grid spacing for slope plane computation."},
			{"name": "callback", "type": "function", "description": "Called with (x, y, z) for each slope surface voxel."}
		],
		"returns": [
			{"type": "integer", "description": "The number of voxels visited."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_lassocontains_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "lassoContains",
		"summary": "Test whether a 2D point lies inside a polygon defined by a path of 3D positions, projected onto the given axis plane.",
		"parameters": [
			{"name": "path", "type": "table", "description": "Array of {x, y, z} tables forming the polygon."},
			{"name": "pu", "type": "integer", "description": "The U coordinate of the test point."},
			{"name": "pv", "type": "integer", "description": "The V coordinate of the test point."},
			{"name": "uAxis", "type": "integer", "description": "Axis index for U (0=X, 1=Y, 2=Z)."},
			{"name": "vAxis", "type": "integer", "description": "Axis index for V (0=X, 1=Y, 2=Z)."}
		],
		"returns": [
			{"type": "boolean", "description": "True if the point is inside the polygon."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_linedrapesurface_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "lineDrapeSurface",
		"summary": "Mark voxels along a line draped over the visible surface between two endpoints. The callback is called with (x, y, z) for each selected voxel.",
		"parameters": [
			{"name": "ax", "type": "integer", "description": "Start x coordinate."},
			{"name": "ay", "type": "integer", "description": "Start y coordinate."},
			{"name": "az", "type": "integer", "description": "Start z coordinate."},
			{"name": "bx", "type": "integer", "description": "End x coordinate."},
			{"name": "by", "type": "integer", "description": "End y coordinate."},
			{"name": "bz", "type": "integer", "description": "End z coordinate."},
			{"name": "face", "type": "string", "description": "The face direction (e.g. 'up', 'positivey')."},
			{"name": "width", "type": "integer", "description": "Line thickness in voxels."},
			{"name": "callback", "type": "function", "description": "Called with (x, y, z) for each marked voxel."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_linemarksolid_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "lineMarkSolid",
		"summary": "Mark solid voxels along a straight 3D line between two endpoints within the given width. The callback is called with (x, y, z) for each selected voxel.",
		"parameters": [
			{"name": "ax", "type": "integer", "description": "Start x coordinate."},
			{"name": "ay", "type": "integer", "description": "Start y coordinate."},
			{"name": "az", "type": "integer", "description": "Start z coordinate."},
			{"name": "bx", "type": "integer", "description": "End x coordinate."},
			{"name": "by", "type": "integer", "description": "End y coordinate."},
			{"name": "bz", "type": "integer", "description": "End z coordinate."},
			{"name": "width", "type": "integer", "description": "Line thickness in voxels."},
			{"name": "callback", "type": "function", "description": "Called with (x, y, z) for each marked voxel."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_findsurfacenear_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "findSurfaceNear",
		"summary": "Find the exposed surface voxel depth nearest to a reference depth in a column.",
		"parameters": [
			{"name": "u", "type": "integer", "description": "U coordinate of the column."},
			{"name": "v", "type": "integer", "description": "V coordinate of the column."},
			{"name": "refW", "type": "integer", "description": "Reference depth along the face-normal axis."},
			{"name": "tolerance", "type": "integer", "description": "Maximum search distance from refW."},
			{"name": "face", "type": "string", "description": "The face direction (e.g. 'up', 'positivey')."}
		],
		"returns": [
			{"type": "integer", "description": "The surface depth, or nil if not found."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

// Region jsonhelp functions

static int luaVoxel_volumewrapper_fill_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "fill",
		"summary": "Fill the entire volume with the specified color index.",
		"parameters": [
			{"name": "color", "type": "integer", "description": "The color index to fill with."},
			{"name": "overwrite", "type": "boolean", "description": "If true, overwrite existing voxels. If false, only fill air voxels (optional, default true)."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_clear_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "clear",
		"summary": "Clear all voxels in the volume (set to air).",
		"parameters": [],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_isempty_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "isEmpty",
		"summary": "Check if a region is empty (contains only air).",
		"parameters": [
			{"name": "minsx", "type": "integer", "description": "Minimum x coordinate (optional, defaults to volume region)."},
			{"name": "minsy", "type": "integer", "description": "Minimum y coordinate (optional)."},
			{"name": "minsz", "type": "integer", "description": "Minimum z coordinate (optional)."},
			{"name": "maxsx", "type": "integer", "description": "Maximum x coordinate (optional)."},
			{"name": "maxsy", "type": "integer", "description": "Maximum y coordinate (optional)."},
			{"name": "maxsz", "type": "integer", "description": "Maximum z coordinate (optional)."}
		],
		"returns": [
			{"type": "boolean", "description": "True if the region is empty."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_istouching_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "isTouching",
		"summary": "Check if a position is touching (adjacent to) a solid voxel.",
		"parameters": [
			{"name": "x", "type": "integer", "description": "The x coordinate."},
			{"name": "y", "type": "integer", "description": "The y coordinate."},
			{"name": "z", "type": "integer", "description": "The z coordinate."},
			{"name": "connectivity", "type": "string", "description": "Connectivity type: '6' (faces), '18' (faces+edges), '26' (faces+edges+corners) (optional, default '6')."}
		],
		"returns": [
			{"type": "boolean", "description": "True if the position is adjacent to a solid voxel."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_visitsurface_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "visitSurface",
		"summary": "Visit all surface voxels in the volume. Surface voxels are solid voxels that have at least one air neighbor.",
		"parameters": [
			{"name": "callback", "type": "function", "description": "Called with (x, y, z) for each surface voxel."}
		],
		"returns": [
			{"type": "integer", "description": "The number of surface voxels visited."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_issurface_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "isSurface",
		"summary": "Check if a voxel is a surface voxel (solid with at least one exposed air face).",
		"parameters": [
			{"name": "x", "type": "integer", "description": "The x coordinate."},
			{"name": "y", "type": "integer", "description": "The y coordinate."},
			{"name": "z", "type": "integer", "description": "The z coordinate."}
		],
		"returns": [
			{"type": "boolean", "description": "True if the voxel is on the surface."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_isair_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "isAir",
		"summary": "Check if the voxel at the given position is air (empty).",
		"parameters": [
			{"name": "x", "type": "integer", "description": "The x coordinate."},
			{"name": "y", "type": "integer", "description": "The y coordinate."},
			{"name": "z", "type": "integer", "description": "The z coordinate."}
		],
		"returns": [
			{"type": "boolean", "description": "True if the voxel is air."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_containspoint_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "containsPoint",
		"summary": "Check if a point is inside the volume's region bounds (inclusive).",
		"parameters": [
			{"name": "x", "type": "integer", "description": "The x coordinate."},
			{"name": "y", "type": "integer", "description": "The y coordinate."},
			{"name": "z", "type": "integer", "description": "The z coordinate."}
		],
		"returns": [
			{"type": "boolean", "description": "True if the point is inside the volume region."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_pathfinder_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "pathfinder",
		"summary": "Find a path over existing voxels between two points using A* pathfinding. The path walks over the surface of solid voxels.",
		"parameters": [
			{"name": "startX", "type": "integer", "description": "The x coordinate of the start position."},
			{"name": "startY", "type": "integer", "description": "The y coordinate of the start position."},
			{"name": "startZ", "type": "integer", "description": "The z coordinate of the start position."},
			{"name": "endX", "type": "integer", "description": "The x coordinate of the end position."},
			{"name": "endY", "type": "integer", "description": "The y coordinate of the end position."},
			{"name": "endZ", "type": "integer", "description": "The z coordinate of the end position."},
			{"name": "connectivity", "type": "string", "description": "Connectivity type: '6' (faces), '18' (faces+edges), '26' (faces+edges+corners) (optional, default '18')."},
			{"name": "hBias", "type": "number", "description": "Heuristic bias for pathfinding. Higher values find paths faster but may be less optimal (optional, default 4.0)."},
			{"name": "maxNodes", "type": "integer", "description": "Maximum number of nodes to explore before giving up (optional, default 10000)."}
		],
		"returns": [
			{"type": "table", "description": "An array of tables with x, y, z fields representing the path positions, or nil if no path was found."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_erasePlane_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "erasePlane",
		"summary": "Erase connected voxels on a plane starting from a position.",
		"parameters": [
			{"name": "x", "type": "integer", "description": "The x coordinate."},
			{"name": "y", "type": "integer", "description": "The y coordinate."},
			{"name": "z", "type": "integer", "description": "The z coordinate."},
			{"name": "face", "type": "string", "description": "The face direction (e.g. 'positiveX', 'negativeY', 'up', 'down', etc.)."},
			{"name": "groundColor", "type": "integer", "description": "The color index of the voxels to erase."},
			{"name": "thickness", "type": "integer", "description": "The thickness of the erase (optional, default 1)."}
		],
		"returns": [
			{"type": "integer", "description": "The number of voxels erased."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_extrudePlane_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "extrudePlane",
		"summary": "Extrude a plane of connected voxels from a position.",
		"parameters": [
			{"name": "x", "type": "integer", "description": "The x coordinate."},
			{"name": "y", "type": "integer", "description": "The y coordinate."},
			{"name": "z", "type": "integer", "description": "The z coordinate."},
			{"name": "face", "type": "string", "description": "The face direction (e.g. 'positiveX', 'negativeY', 'up', 'down', etc.)."},
			{"name": "groundColor", "type": "integer", "description": "The color index of the ground voxels to extrude."},
			{"name": "newColor", "type": "integer", "description": "The color index for the new extruded voxels."},
			{"name": "thickness", "type": "integer", "description": "The extrusion thickness (optional, default 1)."}
		],
		"returns": [
			{"type": "integer", "description": "The number of voxels extruded."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_overridePlane_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "overridePlane",
		"summary": "Override existing voxels on a plane with a new color.",
		"parameters": [
			{"name": "x", "type": "integer", "description": "The x coordinate."},
			{"name": "y", "type": "integer", "description": "The y coordinate."},
			{"name": "z", "type": "integer", "description": "The z coordinate."},
			{"name": "face", "type": "string", "description": "The face direction (e.g. 'positiveX', 'negativeY', 'up', 'down', etc.)."},
			{"name": "color", "type": "integer", "description": "The replacement color index."},
			{"name": "thickness", "type": "integer", "description": "The override thickness (optional, default 1)."}
		],
		"returns": [
			{"type": "integer", "description": "The number of voxels overridden."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_paintPlane_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "paintPlane",
		"summary": "Paint connected voxels on a plane with a new color.",
		"parameters": [
			{"name": "x", "type": "integer", "description": "The x coordinate."},
			{"name": "y", "type": "integer", "description": "The y coordinate."},
			{"name": "z", "type": "integer", "description": "The z coordinate."},
			{"name": "face", "type": "string", "description": "The face direction (e.g. 'positiveX', 'negativeY', 'up', 'down', etc.)."},
			{"name": "searchColor", "type": "integer", "description": "The color index to search for."},
			{"name": "replaceColor", "type": "integer", "description": "The color index to replace with."}
		],
		"returns": [
			{"type": "integer", "description": "The number of voxels painted."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_merge_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "merge",
		"summary": "Merge another volume into this one.",
		"parameters": [
			{"name": "source", "type": "volume", "description": "The source volume to merge from."}
		],
		"returns": [
			{"type": "integer", "description": "The number of voxels merged."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_rotateVolumeDegrees_jsonhelp(lua_State *s) {
	const char *json = R"json({
		"name": "rotateDegrees",
		"summary": "Rotate the volume by the given angles in degrees.",
		"parameters": [
			{"name": "angleX", "type": "integer", "description": "The rotation angle around the x axis in degrees (must be a multiple of 90)."},
			{"name": "angleY", "type": "integer", "description": "The rotation angle around the y axis in degrees (must be a multiple of 90). (optional, default: 0)", "optional": true},
			{"name": "angleZ", "type": "integer", "description": "The rotation angle around the z axis in degrees (must be a multiple of 90). (optional, default: 0)", "optional": true},
			{"name": "pivotX", "type": "number", "description": "The normalized x pivot point (optional, default: 0.5).", "optional": true},
			{"name": "pivotY", "type": "number", "description": "The normalized y pivot point (optional, default: 0.5).", "optional": true},
			{"name": "pivotZ", "type": "number", "description": "The normalized z pivot point (optional, default: 0.5).", "optional": true}
		]})json";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_scaleUp_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "scaleUp",
		"summary": "Scale the volume up by a factor of 2."
	})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_scaleDown_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "scaleDown",
		"summary": "Scale the volume down by a factor of 2, averaging the colors."
	})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_downsampleOpaque_jsonhelp(lua_State *s) {
	const char *json = R"json({
		"name": "downsampleOpaque",
		"summary": "Downsample opaque (non-transparent) voxels of the volume by a power-of-two factor (1 << lod).",
		"parameters": [
			{"name": "lod", "type": "integer", "description": "Level of detail shift (step = 1 << lod, valid range 0..30, optional, default: 1).", "optional": true}
		]})json";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_scaleVolume_jsonhelp(lua_State *s) {
	const char *json = R"json({
		"name": "scale",
		"summary": "Scale the volume by the given scale factors.",
		"parameters": [
			{"name": "scaleX", "type": "number", "description": "The scale factor for the x axis."},
			{"name": "scaleY", "type": "number", "description": "The scale factor for the y axis (optional, defaults to scaleX).", "optional": true},
			{"name": "scaleZ", "type": "number", "description": "The scale factor for the z axis (optional, defaults to scaleX).", "optional": true},
			{"name": "pivotX", "type": "number", "description": "The normalized x pivot point (optional, default: 0).", "optional": true},
			{"name": "pivotY", "type": "number", "description": "The normalized y pivot point (optional, default: 0).", "optional": true},
			{"name": "pivotZ", "type": "number", "description": "The normalized z pivot point (optional, default: 0).", "optional": true}
		]})json";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_remapToPalette_jsonhelp(lua_State *s) {
	const char *json = R"json({
		"name": "remapToPalette",
		"summary": "Remap all voxel colors from an old palette to a new palette.",
		"parameters": [
			{"name": "oldPalette", "type": "palette", "description": "The old palette used by the current voxels."},
			{"name": "newPalette", "type": "palette", "description": "The new palette to remap the colors to."},
			{"name": "skipColorIndex", "type": "integer", "description": "An optional color index to skip during remapping (default: -1).", "optional": true}
		]})json";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_fillPlane_jsonhelp(lua_State *s) {
	const char *json = R"json({
		"name": "fillPlane",
		"summary": "Fill a plane at the given position using colors from an image.",
		"parameters": [
			{"name": "image", "type": "image", "description": "The image to use for filling colors."},
			{"name": "searchVoxelColor", "type": "integer", "description": "The color index of the voxel to search for."},
			{"name": "x", "type": "integer", "description": "The x coordinate to start at."},
			{"name": "y", "type": "integer", "description": "The y coordinate to start at."},
			{"name": "z", "type": "integer", "description": "The z coordinate to start at."},
			{"name": "face", "type": "string", "description": "The face direction (e.g. 'positiveX', 'negativeY', 'up', 'down', etc.)."}
		],
		"returns": [
			{"type": "integer", "description": "The number of voxels filled."}
		]})json";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_renderToImage_jsonhelp(lua_State *s) {
	const char *json = R"json({
		"name": "renderToImage",
		"summary": "Render the volume to a 2D image from the given face direction.",
		"parameters": [
			{"name": "face", "type": "string", "description": "The face to render from, e.g. 'front', 'back', 'left', 'right', 'up', 'down'. Optional, default: 'front'.", "optional": true}
		],
		"returns": [
			{"type": "image", "description": "The rendered image."}
		]})json";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_volumewrapper_renderIsometricImage_jsonhelp(lua_State *s) {
	const char *json = R"json({
		"name": "renderIsometricImage",
		"summary": "Render an isometric view of the volume to an image. Voxels with a normal index use the node normal palette for shading.",
		"parameters": [
			{"name": "face", "type": "string", "description": "The front face for the isometric view, e.g. 'front', 'back', 'left', 'right', 'up', 'down'. Optional, default: 'front'.", "optional": true}
		],
		"returns": [
			{"type": "image", "description": "The rendered isometric image."}
		]})json";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_region_width_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "width",
		"summary": "Get the width of the region in voxels.",
		"parameters": [],
		"returns": [
			{"type": "integer", "description": "The width of the region."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_region_height_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "height",
		"summary": "Get the height of the region in voxels.",
		"parameters": [],
		"returns": [
			{"type": "integer", "description": "The height of the region."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_region_depth_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "depth",
		"summary": "Get the depth of the region in voxels.",
		"parameters": [],
		"returns": [
			{"type": "integer", "description": "The depth of the region."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_region_x_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "x",
		"summary": "Get the lower x coordinate of the region.",
		"parameters": [],
		"returns": [
			{"type": "integer", "description": "The lower x coordinate."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_region_y_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "y",
		"summary": "Get the lower y coordinate of the region.",
		"parameters": [],
		"returns": [
			{"type": "integer", "description": "The lower y coordinate."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_region_z_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "z",
		"summary": "Get the lower z coordinate of the region.",
		"parameters": [],
		"returns": [
			{"type": "integer", "description": "The lower z coordinate."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_region_center_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "center",
		"summary": "Get the center point of the region.",
		"parameters": [],
		"returns": [
			{"type": "vec3", "description": "The center point of the region."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_region_mins_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "mins",
		"summary": "Get the lower corner of the region.",
		"parameters": [],
		"returns": [
			{"type": "ivec3", "description": "The lower corner coordinates."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_region_maxs_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "maxs",
		"summary": "Get the upper corner of the region.",
		"parameters": [],
		"returns": [
			{"type": "ivec3", "description": "The upper corner coordinates."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_region_size_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "size",
		"summary": "Get the dimensions of the region.",
		"parameters": [],
		"returns": [
			{"type": "ivec3", "description": "The dimensions in voxels."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_region_isonborder_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "isOnBorder",
		"summary": "Check if a position is on the border of the region.",
		"parameters": [
			{"name": "pos", "type": "ivec3", "description": "The position to check."}
		],
		"returns": [
			{"type": "boolean", "description": "True if on border, false otherwise."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_region_intersects_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "intersects",
		"summary": "Check if this region intersects with another region.",
		"parameters": [
			{"name": "other", "type": "region", "description": "The other region to check."}
		],
		"returns": [
			{"type": "boolean", "description": "True if regions intersect, false otherwise."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_region_contains_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "contains",
		"summary": "Check if this region fully contains another region.",
		"parameters": [
			{"name": "other", "type": "region", "description": "The other region to check."}
		],
		"returns": [
			{"type": "boolean", "description": "True if this region contains the other, false otherwise."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_region_setmins_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "setMins",
		"summary": "Set the lower corner of the region.",
		"parameters": [
			{"name": "mins", "type": "ivec3", "description": "The new lower corner coordinates."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_region_setmaxs_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "setMaxs",
		"summary": "Set the upper corner of the region.",
		"parameters": [
			{"name": "maxs", "type": "ivec3", "description": "The new upper corner coordinates."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_region_new_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "new",
		"summary": "Create a new region with the specified bounds.",
		"parameters": [
			{"name": "minX", "type": "integer", "description": "Minimum x coordinate."},
			{"name": "minY", "type": "integer", "description": "Minimum y coordinate."},
			{"name": "minZ", "type": "integer", "description": "Minimum z coordinate."},
			{"name": "maxX", "type": "integer", "description": "Maximum x coordinate."},
			{"name": "maxY", "type": "integer", "description": "Maximum y coordinate."},
			{"name": "maxZ", "type": "integer", "description": "Maximum z coordinate."}
		],
		"returns": [
			{"type": "region", "description": "The newly created region."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_colors_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "colors",
		"summary": "Get all colors in the palette as a table of vec4.",
		"parameters": [],
		"returns": [
			{"type": "table", "description": "Table of vec4 colors (RGBA, 0-1 range)."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_color_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "color",
		"summary": "Get a color from the palette as vec4.",
		"parameters": [
			{"name": "index", "type": "integer", "description": "The color index (0-255)."}
		],
		"returns": [
			{"type": "vec4", "description": "The color as RGBA vec4 (0-1 range)."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_size_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "size",
		"summary": "Get the number of colors in the palette.",
		"parameters": [],
		"returns": [
			{"type": "integer", "description": "The number of colors."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_rgba_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "rgba",
		"summary": "Get a color from the palette as separate RGBA components.",
		"parameters": [
			{"name": "index", "type": "integer", "description": "The color index (0-255)."}
		],
		"returns": [
			{"type": "integer", "description": "Red component (0-255)."},
			{"type": "integer", "description": "Green component (0-255)."},
			{"type": "integer", "description": "Blue component (0-255)."},
			{"type": "integer", "description": "Alpha component (0-255)."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_load_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "load",
		"summary": "Load a palette from a file or built-in name.",
		"parameters": [
			{"name": "name", "type": "string", "description": "File path or built-in palette name (e.g., 'built-in:minecraft')."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_setcolor_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "setColor",
		"summary": "Set a color in the palette.",
		"parameters": [
			{"name": "index", "type": "integer", "description": "The color index (0-255)."},
			{"name": "r", "type": "integer", "description": "Red component (0-255)."},
			{"name": "g", "type": "integer", "description": "Green component (0-255)."},
			{"name": "b", "type": "integer", "description": "Blue component (0-255)."},
			{"name": "a", "type": "integer", "description": "Alpha component (0-255, optional, default 255)."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_closestmatch_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "match",
		"summary": "Find the closest matching color in the palette.",
		"parameters": [
			{"name": "r", "type": "integer", "description": "Red component (0-255)."},
			{"name": "g", "type": "integer", "description": "Green component (0-255)."},
			{"name": "b", "type": "integer", "description": "Blue component (0-255)."},
			{"name": "skipIndex", "type": "integer", "description": "Index to skip (optional, default -1)."}
		],
		"returns": [
			{"type": "integer", "description": "The index of the closest matching color."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_similar_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "similar",
		"summary": "Find similar colors in the palette.",
		"parameters": [
			{"name": "index", "type": "integer", "description": "The reference color index."},
			{"name": "count", "type": "integer", "description": "Number of similar colors to find."}
		],
		"returns": [
			{"type": "table", "description": "Table of similar color indices, or nil if none found."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_setmaterialproperty_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "setMaterial",
		"summary": "Set a material property for a palette color.",
		"parameters": [
			{"name": "index", "type": "integer", "description": "The color index (0-255)."},
			{"name": "property", "type": "string", "description": "The property name."},
			{"name": "value", "type": "number", "description": "The property value."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_setmaterialtype_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "setMaterialType",
		"summary": "Set the material type for a palette color and apply that type's property defaults.",
		"parameters": [
			{"name": "index", "type": "integer", "description": "The color index (0-255)."},
			{"name": "type", "type": "string", "description": "Diffuse, Metal, Glass, Emit, Blend, or Media (or 0-5)."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_materialtype_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "materialType",
		"summary": "Get the material type name for a palette color.",
		"parameters": [
			{"name": "index", "type": "integer", "description": "The color index (0-255)."}
		],
		"returns": [
			{"type": "string", "description": "Diffuse, Metal, Glass, Emit, Blend, or Media."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_materialproperty_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "material",
		"summary": "Get a material property for a palette color.",
		"parameters": [
			{"name": "index", "type": "integer", "description": "The color index (0-255)."},
			{"name": "property", "type": "string", "description": "The property name."}
		],
		"returns": [
			{"type": "number", "description": "The property value."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_delta_e_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "deltaE",
		"summary": "Calculate the perceptual color difference (Delta E 76) between two palette colors.",
		"parameters": [
			{"name": "index1", "type": "integer", "description": "First color index."},
			{"name": "index2", "type": "integer", "description": "Second color index."}
		],
		"returns": [
			{"type": "number", "description": "The Delta E value (0 = identical colors)."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_color_to_string_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "colorString",
		"summary": "Get a string representation of a palette color.",
		"parameters": [
			{"name": "index", "type": "integer", "description": "The color index (0-255)."}
		],
		"returns": [
			{"type": "string", "description": "String representation of the color."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_new_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "new",
		"summary": "Create a new empty palette.",
		"parameters": [],
		"returns": [
			{"type": "palette", "description": "The newly created palette."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_hascolor_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "hasColor",
		"summary": "Check if a color exists in the palette.",
		"parameters": [
			{"name": "r", "type": "integer", "description": "Red component (0-255)."},
			{"name": "g", "type": "integer", "description": "Green component (0-255)."},
			{"name": "b", "type": "integer", "description": "Blue component (0-255)."}
		],
		"returns": [
			{"type": "boolean", "description": "True if the color exists in the palette."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_tryadd_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "tryAdd",
		"summary": "Try to add a color to the palette.",
		"parameters": [
			{"name": "r", "type": "integer", "description": "Red component (0-255)."},
			{"name": "g", "type": "integer", "description": "Green component (0-255)."},
			{"name": "b", "type": "integer", "description": "Blue component (0-255)."},
			{"name": "a", "type": "integer", "description": "Alpha component (0-255, optional, default 255)."},
			{"name": "skipSimilar", "type": "boolean", "description": "Skip similar colors (optional, default true)."}
		],
		"returns": [
			{"type": "boolean", "description": "True if the color was added."},
			{"type": "integer", "description": "The index of the added or matching color."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_removecolor_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "removeColor",
		"summary": "Remove a color from the palette.",
		"parameters": [
			{"name": "index", "type": "integer", "description": "The color index to remove (0-255)."}
		],
		"returns": [
			{"type": "boolean", "description": "True if the color was removed."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_duplicatecolor_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "duplicateColor",
		"summary": "Duplicate a color to a new slot in the palette.",
		"parameters": [
			{"name": "index", "type": "integer", "description": "The color index to duplicate (0-255)."}
		],
		"returns": [
			{"type": "integer", "description": "The index of the new color slot or -1 if not possible."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_hasfreeslot_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "hasFreeSlot",
		"summary": "Check if the palette has a free slot for a new color.",
		"parameters": [],
		"returns": [
			{"type": "boolean", "description": "True if there is a free slot."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_hasalpha_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "hasAlpha",
		"summary": "Check if a palette color has alpha transparency.",
		"parameters": [
			{"name": "index", "type": "integer", "description": "The color index (0-255)."}
		],
		"returns": [
			{"type": "boolean", "description": "True if the color has alpha."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_hasemit_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "hasEmit",
		"summary": "Check if a palette color is emissive.",
		"parameters": [
			{"name": "index", "type": "integer", "description": "The color index (0-255)."}
		],
		"returns": [
			{"type": "boolean", "description": "True if the color is emissive."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_hasmaterials_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "hasMaterials",
		"summary": "Check if the palette has any materials set.",
		"parameters": [],
		"returns": [
			{"type": "boolean", "description": "True if any materials are set."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_changeintensity_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "changeIntensity",
		"summary": "Change the color intensity of the palette.",
		"parameters": [
			{"name": "scale", "type": "number", "description": "Intensity scale factor."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_changebrighter_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "brighter",
		"summary": "Make the palette colors brighter.",
		"parameters": [
			{"name": "factor", "type": "number", "description": "Brightness factor (optional, default 0.2)."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_changedarker_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "darker",
		"summary": "Make the palette colors darker.",
		"parameters": [
			{"name": "factor", "type": "number", "description": "Darkness factor (optional, default 0.2)."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_changewarmer_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "warmer",
		"summary": "Make the palette colors warmer.",
		"parameters": [
			{"name": "value", "type": "integer", "description": "Warmth value (optional, default 10)."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_changecolder_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "colder",
		"summary": "Make the palette colors colder.",
		"parameters": [
			{"name": "value", "type": "integer", "description": "Cold value (optional, default 10)."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_reduce_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "reduce",
		"summary": "Reduce the palette to a target number of colors.",
		"parameters": [
			{"name": "targetColors", "type": "integer", "description": "Target number of colors."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_colorname_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "colorName",
		"summary": "Get the name of a color in the palette.",
		"parameters": [
			{"name": "index", "type": "integer", "description": "The color index (0-255)."}
		],
		"returns": [
			{"type": "string", "description": "The name of the color."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_setcolorname_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "setColorName",
		"summary": "Set the name of a color in the palette.",
		"parameters": [
			{"name": "index", "type": "integer", "description": "The color index (0-255)."},
			{"name": "name", "type": "string", "description": "The name to set."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_name_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "name",
		"summary": "Get the name of the palette.",
		"parameters": [],
		"returns": [
			{"type": "string", "description": "The palette name."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_setname_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "setName",
		"summary": "Set the name of the palette.",
		"parameters": [
			{"name": "name", "type": "string", "description": "The new name."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_fill_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "fill",
		"summary": "Fill the remaining palette slots with black.",
		"parameters": [],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_setsize_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "setSize",
		"summary": "Set the number of colors in the palette.",
		"parameters": [
			{"name": "count", "type": "integer", "description": "The new color count."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_save_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "save",
		"summary": "Save the palette to a file.",
		"parameters": [
			{"name": "name", "type": "string", "description": "File path to save to (optional)."}
		],
		"returns": [
			{"type": "boolean", "description": "True if the save was successful."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_exchange_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "exchange",
		"summary": "Exchange (swap) two colors in the palette.",
		"parameters": [
			{"name": "index1", "type": "integer", "description": "First color index (0-255)."},
			{"name": "index2", "type": "integer", "description": "Second color index (0-255)."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_copy_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "copy",
		"summary": "Copy a color from one slot to another.",
		"parameters": [
			{"name": "from", "type": "integer", "description": "Source color index (0-255)."},
			{"name": "to", "type": "integer", "description": "Destination color index (0-255)."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_hash_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "hash",
		"summary": "Get the hash of the palette.",
		"parameters": [],
		"returns": [
			{"type": "integer", "description": "The palette hash value."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_contraststretching_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "contrastStretching",
		"summary": "Apply contrast stretching to the palette.",
		"parameters": [],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_palette_whitebalance_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "whiteBalance",
		"summary": "Apply white balance correction to the palette.",
		"parameters": [],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

// Normal palette jsonhelp functions

static int luaVoxel_normalpalette_size_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "size",
		"summary": "Get the number of normals in the normal palette.",
		"parameters": [],
		"returns": [
			{"type": "integer", "description": "The number of normals."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_normalpalette_normal_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "normal",
		"summary": "Get a normal from the palette as vec3.",
		"parameters": [
			{"name": "index", "type": "integer", "description": "The normal index."}
		],
		"returns": [
			{"type": "vec3", "description": "The normal direction vector."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_normalpalette_setnormal_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "setNormal",
		"summary": "Set a normal in the palette.",
		"parameters": [
			{"name": "index", "type": "integer", "description": "The normal index."},
			{"name": "x", "type": "number", "description": "X component of the normal."},
			{"name": "y", "type": "number", "description": "Y component of the normal."},
			{"name": "z", "type": "number", "description": "Z component of the normal."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_normalpalette_closestmatch_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "match",
		"summary": "Find the closest matching normal in the palette.",
		"parameters": [
			{"name": "x", "type": "number", "description": "X component of the normal."},
			{"name": "y", "type": "number", "description": "Y component of the normal."},
			{"name": "z", "type": "number", "description": "Z component of the normal."}
		],
		"returns": [
			{"type": "integer", "description": "The index of the closest matching normal."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_normalpalette_load_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "load",
		"summary": "Load a normal palette from a file or built-in name.",
		"parameters": [
			{"name": "name", "type": "string", "description": "File path or built-in name (e.g., 'built-in:tiberiansun')."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_normalpalette_save_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "save",
		"summary": "Save the normal palette to a file.",
		"parameters": [
			{"name": "name", "type": "string", "description": "File path to save to (optional)."}
		],
		"returns": [
			{"type": "boolean", "description": "True if the save was successful."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_normalpalette_name_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "name",
		"summary": "Get the name of the normal palette.",
		"parameters": [],
		"returns": [
			{"type": "string", "description": "The normal palette name."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_normalpalette_setname_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "setName",
		"summary": "Set the name of the normal palette.",
		"parameters": [
			{"name": "name", "type": "string", "description": "The new name."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_normalpalette_hash_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "hash",
		"summary": "Get the hash of the normal palette.",
		"parameters": [],
		"returns": [
			{"type": "integer", "description": "The normal palette hash value."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_normalpalette_new_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "new",
		"summary": "Create a new empty normal palette.",
		"parameters": [],
		"returns": [
			{"type": "normalpalette", "description": "The newly created normal palette."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_normalpalette_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "normalPalette",
		"summary": "Get the normal palette of the node.",
		"parameters": [],
		"returns": [
			{"type": "normalpalette", "description": "The node's normal palette."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_setnormalpalette_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "setNormalPalette",
		"summary": "Set the normal palette of the node.",
		"parameters": [
			{"name": "normalpalette", "type": "normalpalette", "description": "The new normal palette."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_hasnormalpalette_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "hasNormalPalette",
		"summary": "Check if the node has a normal palette.",
		"parameters": [],
		"returns": [
			{"type": "boolean", "description": "True if the node has a normal palette."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraph_align_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "align",
		"summary": "Align all nodes in the scene graph.",
		"parameters": [
			{"name": "padding", "type": "integer", "description": "Padding between nodes (optional, default 2)."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraph_identifybodypart_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "identifyBodyPart",
		"summary": "Map a node name to an animate.lua body-part key, or nil if unrecognized.",
		"parameters": [
			{"name": "name", "type": "string", "description": "The node name."}
		],
		"returns": [
			{"type": "string", "description": "Body-part key (torso, head, left_arm, ...) or nil."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraph_detectbodypartside_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "detectBodyPartSide",
		"summary": "Detect left/right from a node name.",
		"parameters": [
			{"name": "name", "type": "string", "description": "The node name."}
		],
		"returns": [
			{"type": "string", "description": "'left', 'right', or nil."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraph_identifybodypartskipmessage_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "identifyBodyPartSkipMessage",
		"summary": "Message shown when a node name is not a recognized body part.",
		"parameters": [],
		"returns": [
			{"type": "string", "description": "The skip/error message."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraph_new_node_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "new",
		"summary": "Create a new node in the scene graph for model nodes the parameters differ.",
		"parameters": [
			{"name": "name", "type": "string", "description": "The node name."},
			{"name": "region", "type": "region", "description": "The region for model nodes."},
			{"name": "visible", "type": "boolean", "description": "Whether the node is visible (optional, default true)."},
			{"name": "type", "type": "string", "description": "Node type: 'Model', 'Group', 'Camera', 'Point', 'ParticleEmitter'. Not given for model nodes which have the 2nd parameter as region."}
		],
		"returns": [
			{"type": "node", "description": "The newly created node."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraph_get_node_by_id_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "get",
		"summary": "Get a node by its ID.",
		"parameters": [
			{"name": "id", "type": "integer", "description": "The node ID (optional, defaults to active node)."}
		],
		"returns": [
			{"type": "node", "description": "The node."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraph_get_node_by_name_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "getByName",
		"summary": "Get a node by its name.",
		"parameters": [
			{"name": "name", "type": "string", "description": "The node name."}
		],
		"returns": [
			{"type": "node", "description": "The node, or nil if not found."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraph_get_node_by_uuid_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "getByUUID",
		"summary": "Get a node by its UUID.",
		"parameters": [
			{"name": "uuid", "type": "string", "description": "The node UUID."}
		],
		"returns": [
			{"type": "node", "description": "The node, or nil if not found."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraph_get_all_node_ids_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "nodeIds",
		"summary": "Get all node IDs in the scene graph.",
		"parameters": [],
		"returns": [
			{"type": "table", "description": "Table of node IDs."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraph_updatetransforms_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "updateTransforms",
		"summary": "Update all transforms in the scene graph.",
		"parameters": [],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraph_addanimation_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "addAnimation",
		"summary": "Add a new animation to the scene graph.",
		"parameters": [
			{"name": "name", "type": "string", "description": "The animation name."}
		],
		"returns": [
			{"type": "boolean", "description": "True if animation was added successfully."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraph_setanimation_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "setAnimation",
		"summary": "Set the active animation.",
		"parameters": [
			{"name": "name", "type": "string", "description": "The animation name."}
		],
		"returns": [
			{"type": "boolean", "description": "True if animation was set successfully."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraph_duplicateanimation_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "duplicateAnimation",
		"summary": "Duplicate an existing animation.",
		"parameters": [
			{"name": "source", "type": "string", "description": "The source animation name."},
			{"name": "target", "type": "string", "description": "The new animation name."}
		],
		"returns": [
			{"type": "boolean", "description": "True if animation was duplicated successfully."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraph_hasanimation_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "hasAnimation",
		"summary": "Check if an animation exists.",
		"parameters": [
			{"name": "name", "type": "string", "description": "The animation name."}
		],
		"returns": [
			{"type": "boolean", "description": "True if animation exists."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraph_activeanimation_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "activeAnimation",
		"summary": "Get the name of the active animation.",
		"parameters": [],
		"returns": [
			{"type": "string", "description": "The active animation name."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraph_animations_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "animations",
		"summary": "Get all animation names.",
		"parameters": [],
		"returns": [
			{"type": "table", "description": "A table of animation names."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_name_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "name",
		"summary": "Get the name of the node.",
		"parameters": [],
		"returns": [
			{"type": "string", "description": "The node name."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_id_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "id",
		"summary": "Get the ID of the node.",
		"parameters": [],
		"returns": [
			{"type": "integer", "description": "The node ID."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_uuid_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "uuid",
		"summary": "Get the UUID of the node.",
		"parameters": [],
		"returns": [
			{"type": "string", "description": "The node UUID."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_clone_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "clone",
		"summary": "Create a copy of the node.",
		"parameters": [],
		"returns": [
			{"type": "node", "description": "The cloned node."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_createreference_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "createReference",
		"summary": "Create a ModelReference node that instances this model. Only Model nodes are referenceable.",
		"parameters": [
			{"name": "parentId", "type": "integer", "description": "Optional parent node id (-1 = same parent as the source)."}
		],
		"returns": [
			{"type": "node", "description": "The new ModelReference node."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_parent_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "parent",
		"summary": "Get the parent node UUID.",
		"parameters": [],
		"returns": [
			{"type": "string", "description": "The parent node UUID, or empty if the node has no parent."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_volume_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "volume",
		"summary": "Get the volume of a model node.",
		"parameters": [],
		"returns": [
			{"type": "volume", "description": "The volume."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_is_model_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "isModel",
		"summary": "Check if the node is a model node.",
		"parameters": [],
		"returns": [
			{"type": "boolean", "description": "True if this is a model node."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_is_modelref_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "isReference",
		"summary": "Check if the node is a model reference node.",
		"parameters": [],
		"returns": [
			{"type": "boolean", "description": "True if this is a reference node."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_is_point_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "isPoint",
		"summary": "Check if the node is a point node.",
		"parameters": [],
		"returns": [
			{"type": "boolean", "description": "True if this is a point node."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_is_camera_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "isCamera",
		"summary": "Check if the node is a camera node.",
		"parameters": [],
		"returns": [
			{"type": "boolean", "description": "True if this is a camera node."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_is_particle_emitter_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "isParticleEmitter",
		"summary": "Check if the node is a particle emitter node.",
		"parameters": [],
		"returns": [
			{"type": "boolean", "description": "True if this is a particle emitter node."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_is_group_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "isGroup",
		"summary": "Check if the node is a group node.",
		"parameters": [],
		"returns": [
			{"type": "boolean", "description": "True if this is a group node."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_palette_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "palette",
		"summary": "Get the palette of the node.",
		"parameters": [],
		"returns": [
			{"type": "palette", "description": "The node's palette."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_setname_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "setName",
		"summary": "Set the name of the node.",
		"parameters": [
			{"name": "name", "type": "string", "description": "The new name."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_setpalette_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "setPalette",
		"summary": "Set the palette of the node.",
		"parameters": [
			{"name": "palette", "type": "palette", "description": "The new palette."},
			{"name": "remap", "type": "boolean", "description": "Remap existing colors (optional, default false)."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_removeunusedcolors_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "removeUnusedColors",
		"summary": "Remove unused colors from the node's palette.",
		"parameters": [
			{"name": "reindex", "type": "boolean", "description": "Compact the palette and remap voxel color indices (optional, default true)."}
		],
		"returns": [
			{"type": "boolean", "description": "True if unused colors were removed."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_setpivot_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "setPivot",
		"summary": "Set the pivot point of the node.",
		"parameters": [
			{"name": "pivot", "type": "vec3", "description": "The new pivot point."},
			{"name": "translate", "type": "boolean", "description": "Whether to compensate the translation when changing the pivot. Default is true."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_pivot_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "pivot",
		"summary": "Get the normalized pivot point of the node.",
		"parameters": [],
		"returns": [
			{"type": "vec3", "description": "The pivot point (normalized 0-1 range)."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_numkeyframes_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "numKeyFrames",
		"summary": "Get the number of keyframes for the current animation.",
		"parameters": [],
		"returns": [
			{"type": "integer", "description": "The number of keyframes."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_children_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "children",
		"summary": "Get the child node UUIDs.",
		"parameters": [],
		"returns": [
			{"type": "table", "description": "A table of child node UUID strings."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_region_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "region",
		"summary": "Get the region of the model node.",
		"parameters": [],
		"returns": [
			{"type": "region", "description": "The node's region."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_keyframe_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "keyFrame",
		"summary": "Get a keyframe by index.",
		"parameters": [
			{"name": "index", "type": "integer", "description": "The keyframe index."}
		],
		"returns": [
			{"type": "keyframe", "description": "The keyframe."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_keyframeforframe_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "keyFrameForFrame",
		"summary": "Get the keyframe for a specific frame number.",
		"parameters": [
			{"name": "frame", "type": "integer", "description": "The frame number."}
		],
		"returns": [
			{"type": "keyframe", "description": "The keyframe."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_addframe_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "addKeyFrame",
		"summary": "Add a new keyframe at the specified frame.",
		"parameters": [
			{"name": "frame", "type": "integer", "description": "The frame number."},
			{"name": "interpolation", "type": "integer", "description": "Interpolation type (optional, default Linear)."}
		],
		"returns": [
			{"type": "keyframe", "description": "The newly created keyframe."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_hasframe_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "hasKeyFrameForFrame",
		"summary": "Check if a keyframe exists at the specified frame.",
		"parameters": [
			{"name": "frame", "type": "integer", "description": "The frame number."}
		],
		"returns": [
			{"type": "boolean", "description": "True if keyframe exists."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_removekeyframeforframe_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "removeKeyFrameForFrame",
		"summary": "Remove the keyframe at the specified frame.",
		"parameters": [
			{"name": "frame", "type": "integer", "description": "The frame number."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_removekeyframe_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "removeKeyFrame",
		"summary": "Remove a keyframe by index.",
		"parameters": [
			{"name": "index", "type": "integer", "description": "The keyframe index."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_clearselection_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "clearSelection",
		"summary": "Clear all selection flags from the node's volume.",
		"parameters": [],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_hide_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "hide",
		"summary": "Hide the node.",
		"parameters": [],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_show_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "show",
		"summary": "Show the node.",
		"parameters": [],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_lock_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "lock",
		"summary": "Lock the node.",
		"parameters": [],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_unlock_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "unlock",
		"summary": "Unlock the node.",
		"parameters": [],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_isvisible_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "isVisible",
		"summary": "Check if the node is visible.",
		"parameters": [],
		"returns": [
			{"type": "boolean", "description": "True if node is visible."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_islocked_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "isLocked",
		"summary": "Check if the node is locked.",
		"parameters": [],
		"returns": [
			{"type": "boolean", "description": "True if node is locked."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_setproperty_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "setProperty",
		"summary": "Set a custom property on the node.",
		"parameters": [
			{"name": "key", "type": "string", "description": "The property key."},
			{"name": "value", "type": "string", "description": "The property value."}
		],
		"returns": [
			{"type": "boolean", "description": "True if property was set successfully."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_property_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "property",
		"summary": "Get a custom property from the node.",
		"parameters": [
			{"name": "key", "type": "string", "description": "The property key."}
		],
		"returns": [
			{"type": "string", "description": "The property value."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_keyframe_index_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "index",
		"summary": "Get the keyframe index.",
		"parameters": [],
		"returns": [
			{"type": "integer", "description": "The keyframe index."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_keyframe_frame_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "frame",
		"summary": "Get the frame number of this keyframe.",
		"parameters": [],
		"returns": [
			{"type": "integer", "description": "The frame number."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_keyframe_interpolation_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "interpolation",
		"summary": "Get the interpolation type.",
		"parameters": [],
		"returns": [
			{"type": "string", "description": "The interpolation type name."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_keyframe_setinterpolation_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "setInterpolation",
		"summary": "Set the interpolation type.",
		"parameters": [
			{"name": "type", "type": "string", "description": "The interpolation type: 'Instant', 'Linear', 'QuadEaseIn', etc."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_keyframe_localscale_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "localScale",
		"summary": "Get the local scale.",
		"parameters": [],
		"returns": [
			{"type": "vec3", "description": "The local scale."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_keyframe_setlocalscale_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "setLocalScale",
		"summary": "Set the local scale.",
		"parameters": [
			{"name": "scale", "type": "vec3", "description": "The new local scale."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_keyframe_localorientation_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "localOrientation",
		"summary": "Get the local orientation quaternion.",
		"parameters": [],
		"returns": [
			{"type": "quat", "description": "The local orientation."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_keyframe_setlocalorientation_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "setLocalOrientation",
		"summary": "Set the local orientation.",
		"parameters": [
			{"name": "orientation", "type": "quat", "description": "The new local orientation (quaternion or x,y,z,w components)."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_keyframe_localtranslation_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "localTranslation",
		"summary": "Get the local translation.",
		"parameters": [],
		"returns": [
			{"type": "vec3", "description": "The local translation."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_keyframe_setlocaltranslation_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "setLocalTranslation",
		"summary": "Set the local translation.",
		"parameters": [
			{"name": "translation", "type": "vec3", "description": "The new local translation."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_keyframe_worldscale_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "worldScale",
		"summary": "Get the world scale.",
		"parameters": [],
		"returns": [
			{"type": "vec3", "description": "The world scale."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_keyframe_setworldscale_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "setWorldScale",
		"summary": "Set the world scale.",
		"parameters": [
			{"name": "scale", "type": "vec3", "description": "The new world scale."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_keyframe_worldorientation_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "worldOrientation",
		"summary": "Get the world orientation quaternion.",
		"parameters": [],
		"returns": [
			{"type": "quat", "description": "The world orientation."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_keyframe_setworldorientation_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "setWorldOrientation",
		"summary": "Set the world orientation.",
		"parameters": [
			{"name": "orientation", "type": "quat", "description": "The new world orientation (quaternion or x,y,z,w components)."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_keyframe_worldtranslation_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "worldTranslation",
		"summary": "Get the world translation.",
		"parameters": [],
		"returns": [
			{"type": "vec3", "description": "The world translation."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_keyframe_setworldtranslation_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "setWorldTranslation",
		"summary": "Set the world translation.",
		"parameters": [
			{"name": "translation", "type": "vec3", "description": "The new world translation."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_bounds_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "bounds",
		"summary": "World bounds of model geometry under this node, including hidden models and excluding points/empty groups.",
		"parameters":[
			{"name": "frame", "type": "integer", "description": "Animation frame (optional, default 0)."}
		],
		"returns":[
			{"type": "vec3", "description": "Lower corner, or nil if there is no model geometry."},
			{"type": "vec3", "description": "Upper corner (exclusive voxel edges)."}
		]
	})";
	lua_pushstring(s, json);
	return 1;
}

namespace {

constexpr int64_t MaxEditVoxels = 1024 * 1024;
constexpr size_t MaxChangedNodes = 32;
constexpr const char *NodeMeta = "SceneScriptNode";
constexpr const char *VolumeMeta = "SceneScriptVolume";
constexpr const char *PaletteMeta = "SceneScriptPalette";

SceneScriptLuaContext &context(lua_State *s) {
	return SceneScriptLuaContext::get(s);
}

int queryLimit(lua_State *s) {
	context(s).checkDeadline();
	return luaL_error(s, "Scene script query budget exceeded");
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

enum class LuaAccess { Generator, SceneScript };

template<LuaAccess Access>
SceneGraph &bindingGraph(lua_State *s) {
	if constexpr (Access == LuaAccess::SceneScript) {
		return context(s).graph;
	}
	return *luaVoxel_scenegraph(s);
}

template<LuaAccess Access>
SceneGraphNode &bindingNode(lua_State *s) {
	if constexpr (Access == LuaAccess::SceneScript) {
		return getNode(s, NodeMeta);
	}
	return *luaVoxel_toscenegraphnode(s, 1)->node;
}

template<LuaAccess Access>
int pushNode(lua_State *s, SceneGraphNode *node) {
	if (!node) {
		lua_pushnil(s);
		return 1;
	}
	if constexpr (Access == LuaAccess::SceneScript) {
		return pushHandle(s, node->id(), NodeMeta);
	}
	return luaVoxel_pushscenegraphnode(s, *node);
}

template<LuaAccess Access>
int getById(lua_State *s) {
	SceneGraph &graph = bindingGraph<Access>(s);
	int id = graph.activeNode();
	if constexpr (Access == LuaAccess::SceneScript) {
		if (!lua_isnoneornil(s, 1)) {
			id = checkedInt(s, 1, 0, INT_MAX);
		}
	} else {
		const int arg = (int)luaL_optinteger(s, 1, InvalidNodeId);
		if (arg != InvalidNodeId) {
			id = arg;
		}
	}
	if (!graph.hasNode(id)) {
		return luaL_error(s, "No scene node with id %i", id);
	}
	return pushNode<Access>(s, &graph.node(id));
}

template<LuaAccess Access>
int getByName(lua_State *s) {
	const char *name = luaL_checkstring(s, 1);
	SceneGraph &graph = bindingGraph<Access>(s);
	if constexpr (Access == LuaAccess::SceneScript) {
		if (!context(s).spendWork(graph.nodeSize())) {
			return queryLimit(s);
		}
	}
	return pushNode<Access>(s, graph.findNodeByName(name));
}

template<LuaAccess Access>
int getByUUID(lua_State *s) {
	size_t length;
	const char *uuid = luaL_checklstring(s, 1, &length);
	return pushNode<Access>(s, bindingGraph<Access>(s).findNodeByUUID(core::UUID(uuid, length)));
}

template<LuaAccess Access>
int nodeIds(lua_State *s) {
	const SceneGraph &graph = bindingGraph<Access>(s);
	const char *role = "";
	if constexpr (Access == LuaAccess::SceneScript) {
		role = luaL_optstring(s, 1, "");
		if (!context(s).spendWork(graph.nodeSize())) {
			return queryLimit(s);
		}
	}
	lua_newtable(s);
	lua_Integer i = 1;
	auto append = [&](const SceneGraphNode &node) {
		lua_pushinteger(s, node.id());
		lua_rawseti(s, -2, i++);
	};
	if constexpr (Access == LuaAccess::SceneScript) {
		for (auto iter = graph.begin(*role ? SceneGraphNodeType::All : SceneGraphNodeType::Model); iter != graph.end(); ++iter) {
			const auto &node = *iter;
			if (*role) {
				const auto entry = node.properties().find("role");
				if (entry == node.properties().end() || entry->value != role) {
					continue;
				}
			}
			append(node);
		}
	} else {
		for (const auto *entry : graph.nodes()) {
			const auto &node = entry->value;
			if (node.isAnyModelNode() || node.isPointNode() || node.isGroupNode() || node.isCameraNode() ||
				node.isParticleEmitterNode()) {
				append(node);
			}
		}
	}
	return 1;
}

template<LuaAccess Access>
int nodeName(lua_State *s) {
	lua_pushstring(s, bindingNode<Access>(s).name().c_str());
	return 1;
}

template<LuaAccess Access>
int nodeId(lua_State *s) {
	lua_pushinteger(s, bindingNode<Access>(s).id());
	return 1;
}

template<LuaAccess Access>
int nodeUUID(lua_State *s) {
	char buffer[37];
	{
		const core::String text = bindingNode<Access>(s).uuid().str();
		core_memcpy(buffer, text.c_str(), text.size() + 1);
	}
	lua_pushstring(s, buffer);
	return 1;
}

int nodeIsVisible(lua_State *s) {
	lua_pushboolean(s, getNode(s, NodeMeta).visible());
	return 1;
}

int nodeLocalPosition(lua_State *s) {
	const SceneGraphNode &node = getNode(s, NodeMeta);
	const SceneGraphKeyFrames &keys = node.keyFrames();
	const math::Vec3f position =
		keys.empty() ? math::Vec3f(0.0f) : sampleLocalTransform(keys, context(s).frame).localTranslation();
	lua_pushnumber(s, position.x);
	lua_pushnumber(s, position.y);
	lua_pushnumber(s, position.z);
	return 3;
}

int nodeWorldPosition(lua_State *s) {
	const SceneScriptLuaContext &ctx = context(s);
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

template<LuaAccess Access>
int nodeProperty(lua_State *s) {
	const auto &properties = bindingNode<Access>(s).properties();
	const auto entry = properties.find(luaL_checkstring(s, 2));
	const auto &value = entry != properties.end() ? entry->value : core::String::Empty;
	lua_pushlstring(s, value.c_str(), value.size());
	return 1;
}

int nodeChildIds(lua_State *s) {
	const SceneGraphNode &node = getNode(s, NodeMeta);
	const char *role = luaL_optstring(s, 2, "");
	if (!lua_isnoneornil(s, 3)) {
		luaL_checktype(s, 3, LUA_TBOOLEAN);
	}
	const bool recursive = lua_toboolean(s, 3) != 0;
	SceneScriptLuaContext &ctx = context(s);
	const SceneGraph &graph = ctx.graph;

	lua_newtable(s);
	const int result = lua_gettop(s);
	lua_newtable(s);
	const int parents = lua_gettop(s);
	lua_pushinteger(s, node.id());
	lua_rawseti(s, parents, 1);
	lua_Integer parentCount = 1;
	lua_Integer resultCount = 0;
	for (lua_Integer i = 1; i <= parentCount; ++i) {
		lua_rawgeti(s, parents, i);
		const int parentId = (int)lua_tointeger(s, -1);
		lua_pop(s, 1);
		for (const core::UUID &uuid : graph.node(parentId).children()) {
			if (!ctx.spendWork()) {
				return queryLimit(s);
			}
			const SceneGraphNode *child = graph.findNodeByUUID(uuid);
			if (!child) {
				continue;
			}
			if (!*role || child->property("role") == role) {
				lua_pushinteger(s, child->id());
				lua_rawseti(s, result, ++resultCount);
			}
			if (recursive && !child->children().empty()) {
				lua_pushinteger(s, child->id());
				lua_rawseti(s, parents, ++parentCount);
			}
		}
	}
	lua_pop(s, 1);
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

template<LuaAccess Access>
math::Vec3i voxelPosition(lua_State *s) {
	if constexpr (Access == LuaAccess::SceneScript) {
		return {checkedInt(s, 2, INT_MIN, INT_MAX), checkedInt(s, 3, INT_MIN, INT_MAX),
				checkedInt(s, 4, INT_MIN, INT_MAX)};
	}
	return {(int)luaL_checkinteger(s, 2), (int)luaL_checkinteger(s, 3), (int)luaL_checkinteger(s, 4)};
}

template<LuaAccess Access>
int volumeVoxel(lua_State *s) {
	const math::Vec3i pos = voxelPosition<Access>(s);
	const voxel::RawVolume *volume;
	if constexpr (Access == LuaAccess::SceneScript) {
		volume = getModelNode(s, VolumeMeta).volume();
	} else {
		volume = luaVoxel_tovolumewrapper(s, 1)->volume();
	}
	const voxel::Voxel &voxel = volume->voxel(pos);
	lua_pushinteger(s, voxel::isAir(voxel.getMaterial()) ? -1 : voxel.getColor());
	return 1;
}

template<LuaAccess Access>
int setVolumeVoxel(lua_State *s) {
	const math::Vec3i pos = voxelPosition<Access>(s);
	if constexpr (Access == LuaAccess::Generator) {
		LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
		const int color = (int)luaL_optinteger(s, 5, 1);
		const int normal = (int)luaL_optinteger(s, 6, NO_NORMAL);
		lua_pushboolean(s, volume->setVoxel(pos, luaVoxel_createVoxel(volume, color, normal)));
		return 1;
	}
	SceneGraphNode &node = getModelNode(s, VolumeMeta);
	const int color = lua_isnoneornil(s, 5) ? 1 : checkedInt(s, 5, -1, palette::PaletteMaxColors - 1);
	const int normal = lua_isnoneornil(s, 6) ? NO_NORMAL : checkedInt(s, 6, 0, UINT8_MAX);
	voxel::RawVolume &volume = *node.volume();
	const voxel::Voxel voxel = color < 0 ? voxel::Voxel() : voxel::createVoxel(node.palette(), color, normal);
	if (!volume.region().containsPoint(pos) || volume.voxel(pos) == voxel) {
		lua_pushboolean(s, false);
		return 1;
	}

	SceneScriptLuaContext &ctx = context(s);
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

template<LuaAccess Access>
uint8_t paletteByte(lua_State *s, int arg, int max = UINT8_MAX) {
	if constexpr (Access == LuaAccess::SceneScript) {
		return (uint8_t)checkedInt(s, arg, 0, max);
	}
	return (uint8_t)luaL_checkinteger(s, arg);
}

template<LuaAccess Access>
int paletteRGBA(lua_State *s) {
	const palette::Palette *palette;
	if constexpr (Access == LuaAccess::SceneScript) {
		palette = &getModelNode(s, PaletteMeta).palette();
	} else {
		palette = luaVoxel_toPalette(s, 1);
	}
	const color::RGBA color = palette->color(paletteByte<Access>(s, 2, palette::PaletteMaxColors - 1));
	lua_pushinteger(s, color.r);
	lua_pushinteger(s, color.g);
	lua_pushinteger(s, color.b);
	lua_pushinteger(s, color.a);
	return 4;
}

template<LuaAccess Access>
int setPaletteColor(lua_State *s) {
	palette::Palette *palette;
	int nodeId = InvalidNodeId;
	if constexpr (Access == LuaAccess::SceneScript) {
		SceneGraphNode &node = getModelNode(s, PaletteMeta);
		palette = &node.palette();
		nodeId = node.id();
	} else {
		palette = luaVoxel_toPalette(s, 1);
	}
	const uint8_t index = paletteByte<Access>(s, 2, palette::PaletteMaxColors - 1);
	const uint8_t r = paletteByte<Access>(s, 3);
	const uint8_t g = paletteByte<Access>(s, 4);
	const uint8_t b = paletteByte<Access>(s, 5);
	const uint8_t a = lua_isnoneornil(s, 6) ? 255 : paletteByte<Access>(s, 6);
	const color::RGBA color(r, g, b, a);
	if constexpr (Access == LuaAccess::SceneScript) {
		if (palette->color(index) == color) {
			return 0;
		}
		changesFor(s, nodeId).palette = true;
		if (palette->isBuiltIn()) {
			palette->setName(palette->name() + " (edited)");
		}
	}
	palette->setColor(index, color);
	return 0;
}

const char *dataName(lua_State *s) {
	size_t length;
	const char *name = luaL_checklstring(s, 1, &length);
	luaL_argcheck(s, length > 0 && length <= 255 && core::string::len(name) == length, 1, "invalid Data node name");
	return name;
}

const SceneGraphNode *namedData(lua_State *s, const char *name) {
	SceneScriptLuaContext &ctx = context(s);
	if (!ctx.spendWork(ctx.graph.root().children().size())) {
		queryLimit(s);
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
		return queryLimit(s);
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
		return queryLimit(s);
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

const char *collectSphereVoxels(SceneScriptLuaContext &ctx, const SceneGraphNode &node, const math::Vec3f &center,
								float radius, core::DynamicArray<math::Vec3i> &positions, voxel::Region &dirty) {
	const math::Mat4f world = ctx.graph.worldMatrix(node, ctx.frame);
	const float determinant = math::determinant(world);
	if (!math::isfinite(determinant) || math::abs(determinant) < math::epsilonf) {
		return nullptr;
	}
	const math::Mat4f inverse = math::inverse(world);
	const math::Vec3f local(inverse * math::Vec4f(center, 1));
	math::Vec3f extent;
	for (int axis = 0; axis < 3; ++axis) {
		extent[axis] = (float)radius * math::length(math::Vec3f(inverse[0][axis], inverse[1][axis], inverse[2][axis]));
		if (!math::isfinite(local[axis]) || !math::isfinite(extent[axis])) {
			return nullptr;
		}
	}
	const voxel::RawVolume &volume = *node.volume();
	const voxel::Region &bounds = volume.region();
	const math::Vec3f lower = math::max(math::Vec3f(bounds.getLowerCorner()), math::floor(local - extent - .5f));
	const math::Vec3f upper = math::min(math::Vec3f(bounds.getUpperCorner()), math::ceil(local + extent - .5f));
	if (math::any(math::greaterThan(lower, upper))) {
		return nullptr;
	}
	for (int axis = 0; axis < 3; ++axis) {
		if (lower[axis] <= (float)INT_MIN || upper[axis] >= (float)INT_MAX) {
			return "Voxel edit region exceeds integer coordinate bounds";
		}
	}
	const math::Vec3i mins(lower), maxs(upper);
	const double candidates = ((double)maxs.x - mins.x + 1) * ((double)maxs.y - mins.y + 1) *
							  ((double)maxs.z - mins.z + 1);
	if (candidates > ctx.remainingWork / 2 || !ctx.spendWork((size_t)candidates * 2)) {
		return "Scene script query budget exceeded";
	}
	for (int z = mins.z; z <= maxs.z; ++z) {
		for (int y = mins.y; y <= maxs.y; ++y) {
			for (int x = mins.x; x <= maxs.x; ++x) {
				const math::Vec3i pos(x, y, z);
				if (voxel::isAir(volume.voxel(pos).getMaterial())) {
					continue;
				}
				const math::Vec3f delta = math::Vec3f(world * math::Vec4f(x + .5f, y + .5f, z + .5f, 1)) - center;
				if (math::dot(delta, delta) <= radius * radius) {
					positions.push_back(pos);
					dirty.accumulate(pos);
				}
			}
		}
	}
	return nullptr;
}

const char *eraseSceneSphere(lua_State *s, const math::Vec3f &center, float radius, int &removed) {
	struct Edit {
		int id;
		size_t start;
		size_t end;
		voxel::Region dirty;
	};
	SceneScriptLuaContext &ctx = context(s);
	core::DynamicArray<Edit> edits;
	core::DynamicArray<math::Vec3i> positions;
	int64_t editVoxels = ctx.editVoxels;
	size_t changedNodes = ctx.changes.size();
	for (const auto *entry : ctx.graph.nodes()) {
		if (!ctx.spendWork()) {
			return "Scene script query budget exceeded";
		}
		const SceneGraphNode &node = entry->value;
		if (!node.isModelNode() || !node.volume()) {
			continue;
		}
		const size_t start = positions.size();
		voxel::Region dirty = voxel::Region::InvalidRegion;
		if (const char *error = collectSphereVoxels(ctx, node, center, radius, positions, dirty)) {
			return error;
		}
		if (positions.size() == start) {
			continue;
		}
		const auto previous = ctx.changes.find(node.id());
		if (previous == ctx.changes.end()) {
			if (++changedNodes > MaxChangedNodes) {
				return "Scene script changed too many nodes in one update";
			}
		} else if (previous->value.volume.isValid()) {
			dirty.accumulate(previous->value.volume);
			editVoxels -= previous->value.volume.voxels();
		}
		if (dirty.voxels() > MaxEditVoxels - editVoxels) {
			return "Scene script voxel edits span too large a region in one update";
		}
		editVoxels += dirty.voxels();
		edits.push_back({node.id(), start, positions.size(), dirty});
	}
	if (ctx.timedOut()) {
		return "Scene script timed out while scanning voxels";
	}
	for (const Edit &edit : edits) {
		voxel::RawVolume &volume = *ctx.graph.node(edit.id).volume();
		for (size_t i = edit.start; i < edit.end; ++i) {
			volume.setVoxel(positions[i], voxel::Voxel());
		}
		changesFor(s, edit.id).volume = edit.dirty;
	}
	ctx.editVoxels = editVoxels;
	removed = (int)positions.size();
	return nullptr;
}

int eraseSphere(lua_State *s) {
	const math::Vec3f center = rayPoint(s, 1);
	const double radius = luaL_checknumber(s, 4);
	luaL_argcheck(s, radius > 0 && radius <= 1024, 4, "radius must be within (0, 1024]");
	int removed = 0;
	if (const char *error = eraseSceneSphere(s, center, (float)radius, removed)) {
		return luaL_error(s, "%s", error);
	}
	lua_pushinteger(s, removed);
	return 1;
}

int raycast(lua_State *s) {
	const math::Vec3f from = rayPoint(s, 1), to = rayPoint(s, 4);
	const int ignore = lua_isnoneornil(s, 7) ? InvalidNodeId : checkedInt(s, 7, 0, INT_MAX);
	SceneScriptLuaContext &ctx = context(s);
	const SceneGraphNode *hit = nullptr;
	float fraction = 1.0f;
	math::Vec3f normal(0.0f);
	for (const auto *entry : ctx.graph.nodes()) {
		if (!ctx.spendWork()) {
			return queryLimit(s);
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
			return queryLimit(s);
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
	pushHandle(s, hit->id(), NodeMeta);
	lua_pushnumber(s, fraction);
	lua_pushnumber(s, point.x);
	lua_pushnumber(s, point.y);
	lua_pushnumber(s, point.z);
	lua_pushnumber(s, normal.x);
	lua_pushnumber(s, normal.y);
	lua_pushnumber(s, normal.z);
	return 8;
}

float bodyNumber(lua_State *s, const char *field, double fallback, double min, double max) {
	lua_pushstring(s, field);
	lua_rawget(s, 2);
	const double value = luaL_optnumber(s, -1, fallback);
	if (!(value >= min && value <= max)) {
		luaL_error(s, "Kinematic body field '%s' is out of range", field);
	}
	lua_pop(s, 1);
	return (float)value;
}

bool validCollisionTransform(const math::Mat4f &matrix) {
	const float determinant = math::determinant(matrix);
	return math::isfinite(determinant) && math::abs(determinant) >= math::epsilonf;
}

const char *stepBody(SceneScriptLuaContext &ctx, const SceneGraphNode &model, const voxel::RawVolume &volume,
					 KinematicBody &body, double seconds, float gravity, bool sceneCollisions, bool &grounded) {
	CollisionNodes colliders;
	colliders.emplace_back(&volume, math::Mat4f(1.0f));
	if (sceneCollisions) {
		const math::Mat4f modelToWorld = ctx.graph.worldMatrix(model, ctx.frame);
		if (!validCollisionTransform(modelToWorld)) {
			return "Invalid kinematic collision model transform";
		}
		const math::Mat4f worldToModel = math::inverse(modelToWorld);
		for (const auto *entry : ctx.graph.nodes()) {
			if (!ctx.spendWork()) {
				return "Scene script query budget exceeded";
			}
			const SceneGraphNode &node = entry->value;
			if (!node.isAnyModelNode() || node.id() == model.id() || !node.visible() ||
				node.property("collision") == "false") {
				continue;
			}
			const voxel::RawVolume *other = ctx.graph.resolveVolume(node);
			if (!other || !other->valid()) {
				continue;
			}
			const math::Mat4f relative = worldToModel * ctx.graph.worldMatrix(node, ctx.frame);
			if (validCollisionTransform(relative)) {
				colliders.emplace_back(other, math::inverse(relative));
			}
		}
	}

	// Keep each integration step short enough to sample collisions along the path.
	const float distance =
		(float)(math::length(body.velocity) * seconds + math::abs(gravity) * seconds * seconds);
	const int steps = math::max(1, (int)math::ceil(distance / 0.25f));
	const double dt = seconds / steps;
	const Physics physics(ctx.remainingWork);
	bool collidedX = false;
	bool collidedY = false;
	bool collidedZ = false;
	for (int i = 0; i < steps; ++i) {
		if (ctx.timedOut()) {
			return "Scene script kinematic step timed out";
		}
		const bool falling = body.velocity.y - gravity * (float)dt < 0.0f;
		physics.update(dt, colliders, body, gravity);
		if (physics.exhausted()) {
			ctx.spendWork(physics.work());
			return "Scene script query budget exceeded";
		}
		collidedX |= body.collidedX;
		collidedY |= body.collidedY;
		collidedZ |= body.collidedZ;
		body.collidedY = falling && body.collidedY;
		grounded |= body.collidedY;
	}
	if (!ctx.spendWork(physics.work())) {
		return "Scene script query budget exceeded";
	}
	body.collidedX = collidedX;
	body.collidedY = collidedY;
	body.collidedZ = collidedZ;
	return nullptr;
}

int moveBody(lua_State *s) {
	const SceneGraphNode &model = getNode(s, NodeMeta);
	SceneScriptLuaContext &ctx = context(s);
	luaL_argcheck(s, model.isAnyModelNode(), 1, "expected a model node");
	const voxel::RawVolume *volume = ctx.graph.resolveVolume(model);
	luaL_argcheck(s, volume && volume->valid(), 1, "expected a valid model volume");
	luaL_checktype(s, 2, LUA_TTABLE);
	const double seconds = luaL_checknumber(s, 3);
	luaL_argcheck(s, seconds > 0.0 && seconds <= 0.25, 3, "dt must be within (0, 0.25] seconds");
	const double gravity = luaL_optnumber(s, 4, 9.8);
	luaL_argcheck(s, math::abs(gravity) <= 1000.0, 4, "gravity must be within [-1000, 1000]");
	if (!lua_isnoneornil(s, 5)) {
		luaL_checktype(s, 5, LUA_TBOOLEAN);
	}

	KinematicBody body;
	constexpr double coordinateLimit = 1 << 20;
	const double maxVelocity = math::min(coordinateLimit, 8.0 / seconds);
	const char *const positionFields[] = {"x", "y", "z"};
	const char *const velocityFields[] = {"vx", "vy", "vz"};
	for (int i = 0; i < 3; ++i) {
		body.position[i] = bodyNumber(s, positionFields[i], 0.0, -coordinateLimit, coordinateLimit);
		body.velocity[i] = bodyNumber(s, velocityFields[i], 0.0, -maxVelocity, maxVelocity);
	}
	body.extents.x = bodyNumber(s, "rx", body.extents.x, 0.0, 0.4998);
	body.extents.y = bodyNumber(s, "height", body.extents.y, 0.0, 4.0);
	body.extents.z = bodyNumber(s, "rz", body.extents.z, 0.0, 0.4998);
	luaL_argcheck(s, math::all(math::greaterThan(body.extents, math::Vec3f(0.0f))), 2, "body extents must be positive");
	body.frictionDecay = bodyNumber(s, "frictionDecay", body.frictionDecay, 0.0, 1.0);
	lua_pushliteral(s, "grounded");
	lua_rawget(s, 2);
	body.collidedY = lua_toboolean(s, -1);
	lua_pop(s, 1);

	bool grounded = false;
	const char *error = stepBody(ctx, model, *volume, body, seconds, (float)gravity, lua_toboolean(s, 5), grounded);
	ctx.checkDeadline();
	if (error) {
		return luaL_error(s, "%s", error);
	}
	lua_createtable(s, 0, 10);
	for (int i = 0; i < 3; ++i) {
		lua_pushnumber(s, body.position[i]);
		lua_setfield(s, -2, positionFields[i]);
		lua_pushnumber(s, body.velocity[i]);
		lua_setfield(s, -2, velocityFields[i]);
	}
	lua_pushboolean(s, body.collidedX);
	lua_setfield(s, -2, "collidedX");
	lua_pushboolean(s, body.collidedY);
	lua_setfield(s, -2, "collidedY");
	lua_pushboolean(s, body.collidedZ);
	lua_setfield(s, -2, "collidedZ");
	lua_pushboolean(s, grounded);
	lua_setfield(s, -2, "grounded");
	return 1;
}

int sceneScriptJsonHelp(lua_State *s) {
	lua_pushliteral(s, R"json({"module":"g_scenegraph","functions":[
		"get([id])","getByName(name)","getByUUID(uuid)","nodeIds([role])","data(name)","module(name)",
		"raycast(x0,y0,z0,x1,y1,z1[,ignore])","eraseSphere(x,y,z,radius)"],"node":["id()","name()","uuid()","isVisible()",
		"localPosition()","worldPosition()",
		"property(key)","setProperty(key,value)","volume()","palette()",
		"moveBody(body,dt[,gravity[,sceneCollisions]])","childIds([role[,recursive]])"]})json");
	return 1;
}

} // namespace

void registerSceneScriptLuaBindings(lua_State *s) {
	const luaL_Reg graph[] = {
		{"get", getById<LuaAccess::SceneScript>}, {"getByName", getByName<LuaAccess::SceneScript>},
		{"getByUUID", getByUUID<LuaAccess::SceneScript>}, {"nodeIds", nodeIds<LuaAccess::SceneScript>},
		{"data", embeddedData}, {"module", embeddedModule}, {"raycast", raycast}, {"eraseSphere", eraseSphere},
		{"_jsonhelp", sceneScriptJsonHelp}, {nullptr, nullptr}};
	luaL_newlib(s, graph);
	lua_setglobal(s, "g_scenegraph");
	const luaL_Reg node[] = {
		{"id", nodeId<LuaAccess::SceneScript>}, {"name", nodeName<LuaAccess::SceneScript>},
		{"uuid", nodeUUID<LuaAccess::SceneScript>}, {"isVisible", nodeIsVisible},
		{"localPosition", nodeLocalPosition}, {"worldPosition", nodeWorldPosition},
		{"volume", nodeVolume}, {"palette", nodePalette}, {"property", nodeProperty<LuaAccess::SceneScript>},
		{"setProperty", setNodeProperty}, {"moveBody", moveBody}, {"childIds", nodeChildIds}, {nullptr, nullptr}};
	clua_registerfuncs(s, node, NodeMeta);
	const luaL_Reg volume[] = {
		{"voxel", volumeVoxel<LuaAccess::SceneScript>}, {"setVoxel", setVolumeVoxel<LuaAccess::SceneScript>},
		{nullptr, nullptr}};
	clua_registerfuncs(s, volume, VolumeMeta);
	const luaL_Reg palette[] = {
		{"rgba", paletteRGBA<LuaAccess::SceneScript>}, {"setColor", setPaletteColor<LuaAccess::SceneScript>},
		{nullptr, nullptr}};
	clua_registerfuncs(s, palette, PaletteMeta);
}

void registerLuaBindings(lua_State *s) {
	static const clua_Reg volumeFuncs[] = {
		{"voxel", volumeVoxel<LuaAccess::Generator>, luaVoxel_volumewrapper_voxel_jsonhelp},
		{"region", luaVoxel_volumewrapper_region, luaVoxel_volumewrapper_region_jsonhelp},
		{"translate", luaVoxel_volumewrapper_translate, luaVoxel_volumewrapper_translate_jsonhelp},
		{"move", luaVoxel_volumewrapper_move, luaVoxel_volumewrapper_move_jsonhelp},
		{"resize", luaVoxel_volumewrapper_resize, luaVoxel_volumewrapper_resize_jsonhelp},
		{"crop", luaVoxel_volumewrapper_crop, luaVoxel_volumewrapper_crop_jsonhelp},
		{"fillHollow", luaVoxel_volumewrapper_fillhollow, luaVoxel_volumewrapper_fillhollow_jsonhelp},
		{"hollow", luaVoxel_volumewrapper_hollow, luaVoxel_volumewrapper_hollow_jsonhelp},
		{"importHeightmap", luaVoxel_volumewrapper_importheightmap, luaVoxel_volumewrapper_importheightmap_jsonhelp},
		{"importColoredHeightmap", luaVoxel_volumewrapper_importcoloredheightmap, luaVoxel_volumewrapper_importcoloredheightmap_jsonhelp},
		{"importImageAsVolume", luaVoxel_volumewrapper_importimageasvolume, luaVoxel_volumewrapper_importimageasvolume_jsonhelp},
		{"mirrorAxis", luaVoxel_volumewrapper_mirroraxis, luaVoxel_volumewrapper_mirroraxis_jsonhelp},
		{"rotateAxis", luaVoxel_volumewrapper_rotateaxis, luaVoxel_volumewrapper_rotateaxis_jsonhelp},
		{"setVoxel", setVolumeVoxel<LuaAccess::Generator>, luaVoxel_volumewrapper_setvoxel_jsonhelp},
		{"setNormal", luaVoxel_volumewrapper_setnormal, luaVoxel_volumewrapper_setnormal_jsonhelp},
		{"normal", luaVoxel_volumewrapper_normal, luaVoxel_volumewrapper_normal_jsonhelp},
		{"flags", luaVoxel_volumewrapper_flags, luaVoxel_volumewrapper_flags_jsonhelp},
		{"isSelected", luaVoxel_volumewrapper_isselected, luaVoxel_volumewrapper_isselected_jsonhelp},
		{"setSelected", luaVoxel_volumewrapper_setselected, luaVoxel_volumewrapper_setselected_jsonhelp},
		{"visitSlopeSurface", luaVoxel_volumewrapper_visitslopesurface, luaVoxel_volumewrapper_visitslopesurface_jsonhelp},
		{"lassoContains", luaVoxel_volumewrapper_lassocontains, luaVoxel_volumewrapper_lassocontains_jsonhelp},
		{"lineDrapeSurface", luaVoxel_volumewrapper_linedrapesurface, luaVoxel_volumewrapper_linedrapesurface_jsonhelp},
		{"lineMarkSolid", luaVoxel_volumewrapper_linemarksolid, luaVoxel_volumewrapper_linemarksolid_jsonhelp},
		{"findSurfaceNear", luaVoxel_volumewrapper_findsurfacenear, luaVoxel_volumewrapper_findsurfacenear_jsonhelp},
		{"fill", luaVoxel_volumewrapper_fill, luaVoxel_volumewrapper_fill_jsonhelp},
		{"clear", luaVoxel_volumewrapper_clear, luaVoxel_volumewrapper_clear_jsonhelp},
		{"isEmpty", luaVoxel_volumewrapper_isempty, luaVoxel_volumewrapper_isempty_jsonhelp},
		{"isTouching", luaVoxel_volumewrapper_istouching, luaVoxel_volumewrapper_istouching_jsonhelp},
		{"visitSurface", luaVoxel_volumewrapper_visitsurface, luaVoxel_volumewrapper_visitsurface_jsonhelp},
		{"isSurface", luaVoxel_volumewrapper_issurface, luaVoxel_volumewrapper_issurface_jsonhelp},
		{"isAir", luaVoxel_volumewrapper_isair, luaVoxel_volumewrapper_isair_jsonhelp},
		{"containsPoint", luaVoxel_volumewrapper_containspoint, luaVoxel_volumewrapper_containspoint_jsonhelp},
		{"pathfinder", luaVoxel_volumewrapper_pathfinder, luaVoxel_volumewrapper_pathfinder_jsonhelp},
		{"erasePlane", luaVoxel_volumewrapper_erasePlane, luaVoxel_volumewrapper_erasePlane_jsonhelp},
		{"extrudePlane", luaVoxel_volumewrapper_extrudePlane, luaVoxel_volumewrapper_extrudePlane_jsonhelp},
		{"overridePlane", luaVoxel_volumewrapper_overridePlane, luaVoxel_volumewrapper_overridePlane_jsonhelp},
		{"paintPlane", luaVoxel_volumewrapper_paintPlane, luaVoxel_volumewrapper_paintPlane_jsonhelp},
		{"merge", luaVoxel_volumewrapper_merge, luaVoxel_volumewrapper_merge_jsonhelp},
		{"rotateDegrees", luaVoxel_volumewrapper_rotateVolumeDegrees, luaVoxel_volumewrapper_rotateVolumeDegrees_jsonhelp},
		{"scaleUp", luaVoxel_volumewrapper_scaleUp, luaVoxel_volumewrapper_scaleUp_jsonhelp},
		{"scaleDown", luaVoxel_volumewrapper_scaleDown, luaVoxel_volumewrapper_scaleDown_jsonhelp},
		{"downsampleOpaque", luaVoxel_volumewrapper_downsampleOpaque, luaVoxel_volumewrapper_downsampleOpaque_jsonhelp},
		{"scale", luaVoxel_volumewrapper_scaleVolume, luaVoxel_volumewrapper_scaleVolume_jsonhelp},
		{"remapToPalette", luaVoxel_volumewrapper_remapToPalette, luaVoxel_volumewrapper_remapToPalette_jsonhelp},
		{"fillPlane", luaVoxel_volumewrapper_fillPlane, luaVoxel_volumewrapper_fillPlane_jsonhelp},
		{"renderToImage", luaVoxel_volumewrapper_renderToImage, luaVoxel_volumewrapper_renderToImage_jsonhelp},
		{"renderIsometricImage", luaVoxel_volumewrapper_renderIsometricImage, luaVoxel_volumewrapper_renderIsometricImage_jsonhelp},
		{"__gc", luaVoxel_volumewrapper_gc, nullptr},
		{nullptr, nullptr, nullptr}};
	clua_registerfuncs(s, volumeFuncs, luaVoxel_metavolumewrapper());

	static const clua_Reg sparseVolumeFuncs[] = {
		{"voxel", luaVoxel_sparsevolume_voxel, luaVoxel_sparsevolume_voxel_jsonhelp},
		{"setVoxel", luaVoxel_sparsevolume_setvoxel, luaVoxel_sparsevolume_setvoxel_jsonhelp},
		{"empty", luaVoxel_sparsevolume_empty, luaVoxel_sparsevolume_empty_jsonhelp},
		{"size", luaVoxel_sparsevolume_size, luaVoxel_sparsevolume_size_jsonhelp},
		{"clear", luaVoxel_sparsevolume_clear, luaVoxel_sparsevolume_clear_jsonhelp},
		{"region", luaVoxel_sparsevolume_region, luaVoxel_sparsevolume_region_jsonhelp},
		{"copyToVolume", luaVoxel_sparsevolume_copytovolume, luaVoxel_sparsevolume_copytovolume_jsonhelp},
		{"copyFromVolume", luaVoxel_sparsevolume_copyfromvolume, luaVoxel_sparsevolume_copyfromvolume_jsonhelp},
		{"__tostring", luaVoxel_sparsevolume_tostring, nullptr},
		{"__gc", luaVoxel_sparsevolume_gc, nullptr},
		{nullptr, nullptr, nullptr}};
	clua_registerfuncs(s, sparseVolumeFuncs, luaVoxel_metasparsevolume());

	static const clua_Reg sparseVolumeGlobalFuncs[] = {
		{"new", luaVoxel_sparsevolume_new, luaVoxel_sparsevolume_new_jsonhelp}, {nullptr, nullptr, nullptr}};
	clua_registerfuncsglobal(s, sparseVolumeGlobalFuncs, luaVoxel_metasparsevolumeglobal(), "g_sparsevolume");

	static const clua_Reg regionFuncs[] = {{"width", luaVoxel_region_width, luaVoxel_region_width_jsonhelp},
										   {"height", luaVoxel_region_height, luaVoxel_region_height_jsonhelp},
										   {"depth", luaVoxel_region_depth, luaVoxel_region_depth_jsonhelp},
										   {"x", luaVoxel_region_x, luaVoxel_region_x_jsonhelp},
										   {"y", luaVoxel_region_y, luaVoxel_region_y_jsonhelp},
										   {"z", luaVoxel_region_z, luaVoxel_region_z_jsonhelp},
										   {"center", luaVoxel_region_center, luaVoxel_region_center_jsonhelp},
										   {"mins", luaVoxel_region_mins, luaVoxel_region_mins_jsonhelp},
										   {"maxs", luaVoxel_region_maxs, luaVoxel_region_maxs_jsonhelp},
										   {"size", luaVoxel_region_size, luaVoxel_region_size_jsonhelp},
										   {"__tostring", luaVoxel_region_tostring, nullptr},
										   {nullptr, nullptr, nullptr}};
	clua_registerfuncs(s, regionFuncs, luaVoxel_metaregion());

	clua_registerfuncs(s, regionFuncs, luaVoxel_metaregion_gc());
	static const clua_Reg regionValueFuncs[] = {
		{"isOnBorder", luaVoxel_region_isonborder, luaVoxel_region_isonborder_jsonhelp},
		{"intersects", luaVoxel_region_intersects, luaVoxel_region_intersects_jsonhelp},
		{"contains", luaVoxel_region_contains, luaVoxel_region_contains_jsonhelp},
		{"setMins", luaVoxel_region_setmins, luaVoxel_region_setmins_jsonhelp},
		{"setMaxs", luaVoxel_region_setmaxs, luaVoxel_region_setmaxs_jsonhelp},
		{"__eq", luaVoxel_region_eq, nullptr},
		{"__gc", luaVoxel_region_gc, nullptr},
		{nullptr, nullptr, nullptr}};
	clua_addfuncs(s, regionValueFuncs, luaVoxel_metaregion_gc());

	static const clua_Reg globalRegionFuncs[] = {{"new", luaVoxel_region_new, luaVoxel_region_new_jsonhelp},
												 {nullptr, nullptr, nullptr}};
	clua_registerfuncsglobal(s, globalRegionFuncs, luaVoxel_metaregionglobal(), "g_region");

	static const clua_Reg sceneGraphFuncs[] = {
		{"align", luaVoxel_scenegraph_align, luaVoxel_scenegraph_align_jsonhelp},
		{"identifyBodyPart", luaVoxel_scenegraph_identifybodypart, luaVoxel_scenegraph_identifybodypart_jsonhelp},
		{"detectBodyPartSide", luaVoxel_scenegraph_detectbodypartside, luaVoxel_scenegraph_detectbodypartside_jsonhelp},
		{"identifyBodyPartSkipMessage", luaVoxel_scenegraph_identifybodypartskipmessage, luaVoxel_scenegraph_identifybodypartskipmessage_jsonhelp},
		{"new", luaVoxel_scenegraph_new_node, luaVoxel_scenegraph_new_node_jsonhelp},
		{"addData", luaVoxel_scenegraph_add_data, luaVoxel_scenegraph_add_data_jsonhelp},
		{"get", getById<LuaAccess::Generator>, luaVoxel_scenegraph_get_node_by_id_jsonhelp},
		{"getByName", getByName<LuaAccess::Generator>, luaVoxel_scenegraph_get_node_by_name_jsonhelp},
		{"getByUUID", getByUUID<LuaAccess::Generator>, luaVoxel_scenegraph_get_node_by_uuid_jsonhelp},
		{"nodeIds", nodeIds<LuaAccess::Generator>, luaVoxel_scenegraph_get_all_node_ids_jsonhelp},
		{"updateTransforms", luaVoxel_scenegraph_updatetransforms, luaVoxel_scenegraph_updatetransforms_jsonhelp},
		{"addAnimation", luaVoxel_scenegraph_addanimation, luaVoxel_scenegraph_addanimation_jsonhelp},
		{"setAnimation", luaVoxel_scenegraph_setanimation, luaVoxel_scenegraph_setanimation_jsonhelp},
		{"duplicateAnimation", luaVoxel_scenegraph_duplicateanimation, luaVoxel_scenegraph_duplicateanimation_jsonhelp},
		{"hasAnimation", luaVoxel_scenegraph_hasanimation, luaVoxel_scenegraph_hasanimation_jsonhelp},
		{"activeAnimation", luaVoxel_scenegraph_activeanimation, luaVoxel_scenegraph_activeanimation_jsonhelp},
		{"animations", luaVoxel_scenegraph_animations, luaVoxel_scenegraph_animations_jsonhelp},
		{nullptr, nullptr, nullptr}};
	clua_registerfuncsglobal(s, sceneGraphFuncs, luaVoxel_metascenegraph(), "g_scenegraph");

	static const clua_Reg sceneGraphNodeFuncs[] = {
		{"name", nodeName<LuaAccess::Generator>, luaVoxel_scenegraphnode_name_jsonhelp},
		{"id", nodeId<LuaAccess::Generator>, luaVoxel_scenegraphnode_id_jsonhelp},
		{"uuid", nodeUUID<LuaAccess::Generator>, luaVoxel_scenegraphnode_uuid_jsonhelp},
		{"clone", luaVoxel_scenegraphnode_clone, luaVoxel_scenegraphnode_clone_jsonhelp},
		{"createReference", luaVoxel_scenegraphnode_createreference, luaVoxel_scenegraphnode_createreference_jsonhelp},
		{"parent", luaVoxel_scenegraphnode_parent, luaVoxel_scenegraphnode_parent_jsonhelp},
		{"volume", luaVoxel_scenegraphnode_volume, luaVoxel_scenegraphnode_volume_jsonhelp},
		{"isModel", luaVoxel_scenegraphnode_is_model, luaVoxel_scenegraphnode_is_model_jsonhelp},
		{"isReference", luaVoxel_scenegraphnode_is_modelref, luaVoxel_scenegraphnode_is_modelref_jsonhelp},
		{"isPoint", luaVoxel_scenegraphnode_is_point, luaVoxel_scenegraphnode_is_point_jsonhelp},
		{"isCamera", luaVoxel_scenegraphnode_is_camera, luaVoxel_scenegraphnode_is_camera_jsonhelp},
		{"isParticleEmitter", luaVoxel_scenegraphnode_is_particle_emitter, luaVoxel_scenegraphnode_is_particle_emitter_jsonhelp},
		{"isGroup", luaVoxel_scenegraphnode_is_group, luaVoxel_scenegraphnode_is_group_jsonhelp},
		{"palette", luaVoxel_scenegraphnode_palette, luaVoxel_scenegraphnode_palette_jsonhelp},
		{"normalPalette", luaVoxel_scenegraphnode_normalpalette, luaVoxel_scenegraphnode_normalpalette_jsonhelp},
		{"setNormalPalette", luaVoxel_scenegraphnode_setnormalpalette, luaVoxel_scenegraphnode_setnormalpalette_jsonhelp},
		{"hasNormalPalette", luaVoxel_scenegraphnode_hasnormalpalette, luaVoxel_scenegraphnode_hasnormalpalette_jsonhelp},
		{"setName", luaVoxel_scenegraphnode_setname, luaVoxel_scenegraphnode_setname_jsonhelp},
		{"setPalette", luaVoxel_scenegraphnode_setpalette, luaVoxel_scenegraphnode_setpalette_jsonhelp},
		{"removeUnusedColors", luaVoxel_scenegraphnode_removeunusedcolors, luaVoxel_scenegraphnode_removeunusedcolors_jsonhelp},
		{"setPivot", luaVoxel_scenegraphnode_setpivot, luaVoxel_scenegraphnode_setpivot_jsonhelp},
		{"pivot", luaVoxel_scenegraphnode_pivot, luaVoxel_scenegraphnode_pivot_jsonhelp},
		{"numKeyFrames", luaVoxel_scenegraphnode_numkeyframes, luaVoxel_scenegraphnode_numkeyframes_jsonhelp},
		{"children", luaVoxel_scenegraphnode_children, luaVoxel_scenegraphnode_children_jsonhelp},
		{"region", luaVoxel_scenegraphnode_region, luaVoxel_scenegraphnode_region_jsonhelp},
		{"bounds", luaVoxel_scenegraphnode_bounds, luaVoxel_scenegraphnode_bounds_jsonhelp},
		{"clearSelection", luaVoxel_scenegraphnode_clearselection, luaVoxel_scenegraphnode_clearselection_jsonhelp},
		{"hide", luaVoxel_scenegraphnode_hide, luaVoxel_scenegraphnode_hide_jsonhelp},
		{"show", luaVoxel_scenegraphnode_show, luaVoxel_scenegraphnode_show_jsonhelp},
		{"lock", luaVoxel_scenegraphnode_lock, luaVoxel_scenegraphnode_lock_jsonhelp},
		{"unlock", luaVoxel_scenegraphnode_unlock, luaVoxel_scenegraphnode_unlock_jsonhelp},
		{"isVisible", luaVoxel_scenegraphnode_isvisible, luaVoxel_scenegraphnode_isvisible_jsonhelp},
		{"isLocked", luaVoxel_scenegraphnode_islocked, luaVoxel_scenegraphnode_islocked_jsonhelp},
		{"setProperty", luaVoxel_scenegraphnode_setproperty, luaVoxel_scenegraphnode_setproperty_jsonhelp},
		{"property", nodeProperty<LuaAccess::Generator>, luaVoxel_scenegraphnode_property_jsonhelp},
		{"keyFrame", luaVoxel_scenegraphnode_keyframe, luaVoxel_scenegraphnode_keyframe_jsonhelp},
		{"keyFrameForFrame", luaVoxel_scenegraphnode_keyframeforframe, luaVoxel_scenegraphnode_keyframeforframe_jsonhelp},
		{"addKeyFrame", luaVoxel_scenegraphnode_addframe, luaVoxel_scenegraphnode_addframe_jsonhelp},
		{"hasKeyFrameForFrame", luaVoxel_scenegraphnode_hasframe, luaVoxel_scenegraphnode_hasframe_jsonhelp},
		{"removeKeyFrameForFrame", luaVoxel_scenegraphnode_removekeyframeforframe, luaVoxel_scenegraphnode_removekeyframeforframe_jsonhelp},
		{"removeKeyFrame", luaVoxel_scenegraphnode_removekeyframe, luaVoxel_scenegraphnode_removekeyframe_jsonhelp},
		{"__tostring", luaVoxel_scenegraphnode_tostring, nullptr},
		{"__gc", luaVoxel_scenegraphnode_gc, nullptr},
		{nullptr, nullptr, nullptr}};
	clua_registerfuncs(s, sceneGraphNodeFuncs, luaVoxel_metascenegraphnode());

	static const clua_Reg keyframeFuncs[] = {
		{"index", luaVoxel_keyframe_index, luaVoxel_keyframe_index_jsonhelp},
		{"frame", luaVoxel_keyframe_frame, luaVoxel_keyframe_frame_jsonhelp},
		{"interpolation", luaVoxel_keyframe_interpolation, luaVoxel_keyframe_interpolation_jsonhelp},
		{"setInterpolation", luaVoxel_keyframe_setinterpolation, luaVoxel_keyframe_setinterpolation_jsonhelp},
		{"localScale", luaVoxel_keyframe_localscale, luaVoxel_keyframe_localscale_jsonhelp},
		{"setLocalScale", luaVoxel_keyframe_setlocalscale, luaVoxel_keyframe_setlocalscale_jsonhelp},
		{"localOrientation", luaVoxel_keyframe_localorientation, luaVoxel_keyframe_localorientation_jsonhelp},
		{"setLocalOrientation", luaVoxel_keyframe_setlocalorientation, luaVoxel_keyframe_setlocalorientation_jsonhelp},
		{"localTranslation", luaVoxel_keyframe_localtranslation, luaVoxel_keyframe_localtranslation_jsonhelp},
		{"setLocalTranslation", luaVoxel_keyframe_setlocaltranslation, luaVoxel_keyframe_setlocaltranslation_jsonhelp},
		{"worldScale", luaVoxel_keyframe_worldscale, luaVoxel_keyframe_worldscale_jsonhelp},
		{"setWorldScale", luaVoxel_keyframe_setworldscale, luaVoxel_keyframe_setworldscale_jsonhelp},
		{"worldOrientation", luaVoxel_keyframe_worldorientation, luaVoxel_keyframe_worldorientation_jsonhelp},
		{"setWorldOrientation", luaVoxel_keyframe_setworldorientation, luaVoxel_keyframe_setworldorientation_jsonhelp},
		{"worldTranslation", luaVoxel_keyframe_worldtranslation, luaVoxel_keyframe_worldtranslation_jsonhelp},
		{"setWorldTranslation", luaVoxel_keyframe_setworldtranslation, luaVoxel_keyframe_setworldtranslation_jsonhelp},
		{"__tostring", luaVoxel_keyframe_tostring, nullptr},
		{"__gc", luaVoxel_keyframe_gc, nullptr},
		{nullptr, nullptr, nullptr}};
	clua_registerfuncs(s, keyframeFuncs, luaVoxel_metakeyframe());

	static const clua_Reg paletteFuncs[] = {
		{"colors", luaVoxel_palette_colors, luaVoxel_palette_colors_jsonhelp},
		{"color", luaVoxel_palette_color, luaVoxel_palette_color_jsonhelp},
		{"size", luaVoxel_palette_size, luaVoxel_palette_size_jsonhelp},
		{"rgba", paletteRGBA<LuaAccess::Generator>, luaVoxel_palette_rgba_jsonhelp},
		{"load", luaVoxel_palette_load, luaVoxel_palette_load_jsonhelp},
		{"save", luaVoxel_palette_save, luaVoxel_palette_save_jsonhelp},
		{"setColor", setPaletteColor<LuaAccess::Generator>, luaVoxel_palette_setcolor_jsonhelp},
		{"hasColor", luaVoxel_palette_hascolor, luaVoxel_palette_hascolor_jsonhelp},
		{"tryAdd", luaVoxel_palette_tryadd, luaVoxel_palette_tryadd_jsonhelp},
		{"removeColor", luaVoxel_palette_removecolor, luaVoxel_palette_removecolor_jsonhelp},
		{"duplicateColor", luaVoxel_palette_duplicatecolor, luaVoxel_palette_duplicatecolor_jsonhelp},
		{"match", luaVoxel_palette_closestmatch, luaVoxel_palette_closestmatch_jsonhelp},
		{"similar", luaVoxel_palette_similar, luaVoxel_palette_similar_jsonhelp},
		{"setMaterial", luaVoxel_palette_setmaterialproperty, luaVoxel_palette_setmaterialproperty_jsonhelp},
		{"setMaterialType", luaVoxel_palette_setmaterialtype, luaVoxel_palette_setmaterialtype_jsonhelp},
		{"material", luaVoxel_palette_materialproperty, luaVoxel_palette_materialproperty_jsonhelp},
		{"materialType", luaVoxel_palette_materialtype, luaVoxel_palette_materialtype_jsonhelp},
		{"deltaE", luaVoxel_palette_delta_e, luaVoxel_palette_delta_e_jsonhelp},
		{"colorString", luaVoxel_palette_color_to_string, luaVoxel_palette_color_to_string_jsonhelp},
		{"colorName", luaVoxel_palette_colorname, luaVoxel_palette_colorname_jsonhelp},
		{"setColorName", luaVoxel_palette_setcolorname, luaVoxel_palette_setcolorname_jsonhelp},
		{"name", luaVoxel_palette_name, luaVoxel_palette_name_jsonhelp},
		{"setName", luaVoxel_palette_setname, luaVoxel_palette_setname_jsonhelp},
		{"hash", luaVoxel_palette_hash, luaVoxel_palette_hash_jsonhelp},
		{"hasFreeSlot", luaVoxel_palette_hasfreeslot, luaVoxel_palette_hasfreeslot_jsonhelp},
		{"hasAlpha", luaVoxel_palette_hasalpha, luaVoxel_palette_hasalpha_jsonhelp},
		{"hasEmit", luaVoxel_palette_hasemit, luaVoxel_palette_hasemit_jsonhelp},
		{"hasMaterials", luaVoxel_palette_hasmaterials, luaVoxel_palette_hasmaterials_jsonhelp},
		{"changeIntensity", luaVoxel_palette_changeintensity, luaVoxel_palette_changeintensity_jsonhelp},
		{"brighter", luaVoxel_palette_changebrighter, luaVoxel_palette_changebrighter_jsonhelp},
		{"darker", luaVoxel_palette_changedarker, luaVoxel_palette_changedarker_jsonhelp},
		{"warmer", luaVoxel_palette_changewarmer, luaVoxel_palette_changewarmer_jsonhelp},
		{"colder", luaVoxel_palette_changecolder, luaVoxel_palette_changecolder_jsonhelp},
		{"reduce", luaVoxel_palette_reduce, luaVoxel_palette_reduce_jsonhelp},
		{"fill", luaVoxel_palette_fill, luaVoxel_palette_fill_jsonhelp},
		{"setSize", luaVoxel_palette_setsize, luaVoxel_palette_setsize_jsonhelp},
		{"exchange", luaVoxel_palette_exchange, luaVoxel_palette_exchange_jsonhelp},
		{"copy", luaVoxel_palette_copy, luaVoxel_palette_copy_jsonhelp},
		{"contrastStretching", luaVoxel_palette_contraststretching, luaVoxel_palette_contraststretching_jsonhelp},
		{"whiteBalance", luaVoxel_palette_whitebalance, luaVoxel_palette_whitebalance_jsonhelp},
		{"__tostring", luaVoxel_palette_tostring, nullptr},
		{"__eq", luaVoxel_palette_eq, nullptr},
		{nullptr, nullptr, nullptr}};
	clua_registerfuncs(s, paletteFuncs, luaVoxel_metapalette());

	clua_registerfuncs(s, paletteFuncs, luaVoxel_metapalette_gc());
	static const clua_Reg paletteOwnerFuncs[] = {
		{"__gc", luaVoxel_palette_gc, nullptr},
		{nullptr, nullptr, nullptr}};
	clua_addfuncs(s, paletteOwnerFuncs, luaVoxel_metapalette_gc());

	static const clua_Reg paletteGlobalsFuncs[] = {{"new", luaVoxel_palette_new, luaVoxel_palette_new_jsonhelp},
												   {nullptr, nullptr, nullptr}};
	clua_registerfuncsglobal(s, paletteGlobalsFuncs, luaVoxel_metapaletteglobal(), "g_palette");

	static const clua_Reg normalPaletteFuncs[] = {
		{"size", luaVoxel_normalpalette_size, luaVoxel_normalpalette_size_jsonhelp},
		{"normal", luaVoxel_normalpalette_normal, luaVoxel_normalpalette_normal_jsonhelp},
		{"setNormal", luaVoxel_normalpalette_setnormal, luaVoxel_normalpalette_setnormal_jsonhelp},
		{"match", luaVoxel_normalpalette_closestmatch, luaVoxel_normalpalette_closestmatch_jsonhelp},
		{"load", luaVoxel_normalpalette_load, luaVoxel_normalpalette_load_jsonhelp},
		{"save", luaVoxel_normalpalette_save, luaVoxel_normalpalette_save_jsonhelp},
		{"name", luaVoxel_normalpalette_name, luaVoxel_normalpalette_name_jsonhelp},
		{"setName", luaVoxel_normalpalette_setname, luaVoxel_normalpalette_setname_jsonhelp},
		{"hash", luaVoxel_normalpalette_hash, luaVoxel_normalpalette_hash_jsonhelp},
		{"__tostring", luaVoxel_normalpalette_tostring, nullptr},
		{"__eq", luaVoxel_normalpalette_eq, nullptr},
		{nullptr, nullptr, nullptr}};
	clua_registerfuncs(s, normalPaletteFuncs, luaVoxel_metanormalpalette());

	clua_registerfuncs(s, normalPaletteFuncs, luaVoxel_metanormalpalette_gc());
	static const clua_Reg normalPaletteOwnerFuncs[] = {
		{"__gc", luaVoxel_normalpalette_gc, nullptr},
		{nullptr, nullptr, nullptr}};
	clua_addfuncs(s, normalPaletteOwnerFuncs, luaVoxel_metanormalpalette_gc());

	static const clua_Reg normalPaletteGlobalsFuncs[] = {
		{"new", luaVoxel_normalpalette_new, luaVoxel_normalpalette_new_jsonhelp}, {nullptr, nullptr, nullptr}};
	clua_registerfuncsglobal(s, normalPaletteGlobalsFuncs, luaVoxel_metanormalpaletteglobal(), "g_normalpalette");
	registerLuaUtilityBindings(s);
}

} // namespace scenegraph
