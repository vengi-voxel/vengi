/**
 * @file
 */

#include "SceneGraphLUA.h"
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif
#include "SceneAI.h"
#include "SceneScriptInput.h"
#include "app/App.h"
#include "app/i18n/POParser.h"
#include "color/ColorUtil.h"
#include "commonlua/NetworkLUA.h"
#include "core/Log.h"
#include "core/MD5.h"
#include "core/StandardLib.h"
#include "core/StringUtil.h"
#include "core/UUID.h"
#include "core/Var.h"
#include "core/collection/DynamicMap.h"
#include "core/collection/DynamicStringMap.h"
#ifdef TRACY_ENABLE
#include "core/tracy/public/tracy/TracyLua.hpp"
#endif
#include "image/Image.h"
#include "io/MemoryReadStream.h"
#include "io/Stream.h"
#include "json/JSON.h"
#include "math/Axis.h"
#include "math/Mat3f.h"
#include "math/Quatf.h"
#include "math/Scalar.h"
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
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphAnimation.h"
#include "scenegraph/SceneGraphBodyPart.h"
#include "scenegraph/SceneGraphKeyFrame.h"
#include "scenegraph/SceneGraphNode.h"
#include "scenegraph/SceneGraphNodeData.h"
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

#include <SDL3/SDL_keycode.h>
#include <SDL3/SDL_mouse.h>
#include <limits.h>

namespace scenegraph {

namespace {

int checkedInt(lua_State *s, int arg, lua_Integer min, lua_Integer max);
math::Vec3i position(lua_State *s);
SceneGraph &bindingGraph(lua_State *s);
int pushBindingNode(lua_State *s, SceneGraphNode &node);
void spendSceneScriptWork(lua_State *s, size_t work);
void prepareSceneScriptNodeCreation(lua_State *s, int parentId, const voxel::Region *region);
void recordSceneScriptNodeCreation(lua_State *s, int nodeId);
void prepareSceneScriptAlignment(lua_State *s, int padding);
void recordSceneScriptAlignment(lua_State *s);
void prepareSceneScriptAnimation(lua_State *s, bool addsAnimation, const char *source = nullptr);
void recordSceneScriptAnimation(lua_State *s);

} // namespace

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
		if (_sceneGraph) {
			_sceneGraph->setNodeVolume(*_node, replacement);
		} else {
			_node->setVolume(replacement);
		}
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
	const char *meta = luaL_testudata(s, n, luaVoxel_metaregion_gc()) ? luaVoxel_metaregion_gc() : luaVoxel_metaregion();
	return luaVoxel_checkedPointer<voxel::Region>(s, n, meta);
}

int luaVoxel_pushregion(lua_State *s, const voxel::Region &region) {
	return clua_pushudata(s, new voxel::Region(region), luaVoxel_metaregion_gc());
}

LuaSceneGraphNode *luaVoxel_toscenegraphnode(lua_State *s, int n) {
	return luaVoxel_checkedPointer<LuaSceneGraphNode>(s, n, luaVoxel_metascenegraphnode());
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
	const char *meta = luaL_testudata(s, n, luaVoxel_metapalette_gc()) ? luaVoxel_metapalette_gc() : luaVoxel_metapalette();
	return luaVoxel_checkedPointer<palette::Palette>(s, n, meta);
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
	const char *meta = luaL_testudata(s, n, luaVoxel_metanormalpalette_gc()) ? luaVoxel_metanormalpalette_gc() : luaVoxel_metanormalpalette();
	return luaVoxel_checkedPointer<palette::NormalPalette>(s, n, meta);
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

// Removing the last animation can recreate the default track under the same name.
static lua_Integer animationGeneration(lua_State *s, const char *name, bool removed = false) {
	luaL_getsubtable(s, LUA_REGISTRYINDEX, "vengi.animationGenerations");
	lua_getfield(s, -1, name);
	lua_Integer generation = lua_tointeger(s, -1);
	lua_pop(s, 1);
	if (removed) {
		lua_pushinteger(s, ++generation);
		lua_setfield(s, -2, name);
	}
	lua_pop(s, 1);
	return generation;
}

int luaVoxel_pushkeyframe(lua_State *s, scenegraph::SceneGraphNode &node, scenegraph::KeyFrameIndex keyFrameIdx) {
	const core::String &animation = luaVoxel_scenegraph(s)->activeAnimation();
	const lua_Integer generation = animationGeneration(s, animation.c_str());
	LuaKeyFrame *keyframe = new LuaKeyFrame{&node, keyFrameIdx, node.keyFrame(keyFrameIdx).frameIdx, animation, generation};
	return clua_pushudata(s, keyframe, luaVoxel_metakeyframe());
}

LuaKeyFrame *luaVoxel_tokeyframe(lua_State *s, int n) {
	LuaKeyFrame *key = luaVoxel_checkedPointer<LuaKeyFrame>(s, n, luaVoxel_metakeyframe());
	luaL_argcheck(s, key->animation == luaVoxel_scenegraph(s)->activeAnimation() &&
						key->generation == animationGeneration(s, key->animation.c_str()) &&
						key->node->hasKeyFrameForFrame(key->frame, &key->keyFrameIdx),
				  n, "keyframe no longer belongs to the active track");
	return key;
}

LuaRawVolumeWrapper *luaVoxel_tovolumewrapper(lua_State *s, int n) {
	LuaRawVolumeWrapper *wrapper =
		luaVoxel_checkedPointer<LuaRawVolumeWrapper>(s, n, luaVoxel_metavolumewrapper());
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

static int luaVoxel_volumewrapper_voxel(lua_State *s) {
	const LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const math::Vec3i pos = position(s);
	const voxel::Voxel &voxel = volume->voxel(pos);
	if (voxel::isAir(voxel.getMaterial())) {
		lua_pushinteger(s, -1);
	} else {
		lua_pushinteger(s, voxel.getColor());
	}
	return 1;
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
	if (SceneGraph *graph = luaVoxel_scenegraph(s)) {
		graph->invalidateFrameTransformCache(InvalidNodeId);
	}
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
	const bool extendMins = clua_optboolean(s, 5, false);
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

int luaVoxel_checkColor(lua_State *s, int index, int minimum) {
	return checkedInt(s, index, minimum, palette::PaletteMaxColors - 1);
}

voxel::Voxel luaVoxel_getVoxel(lua_State *s, int index, int defaultColor) {
	const int color = lua_isnoneornil(s, index) ? defaultColor : luaVoxel_checkColor(s, index, -1);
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
	const bool bothSides = clua_optboolean(s, idx++, false);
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
	const core::String imageName = luaL_checkstring(s, 2);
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
	const core::String imageName = luaL_checkstring(s, 2);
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

template<class Volume>
static bool writeVoxel(Volume &volume, const math::Vec3i &pos, const voxel::Voxel &voxel) {
	if (volume.voxel(pos) == voxel) {
		return false;
	}
	return volume.setVoxel(pos, voxel);
}

static int luaVoxel_volumewrapper_setvoxel(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const math::Vec3i pos = position(s);
	const int color = lua_isnoneornil(s, 5) ? 1 : luaVoxel_checkColor(s, 5, -1);
	const int normalIdx = lua_isnoneornil(s, 6) ? NO_NORMAL : checkedInt(s, 6, 0, UINT8_MAX);
	const voxel::Voxel voxel = luaVoxel_createVoxel(volume, color, normalIdx);
	lua_pushboolean(s, writeVoxel(*volume, pos, voxel));
	return 1;
}

static int luaVoxel_volumewrapper_setnormal(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const math::Vec3i pos = position(s);
	const int normalIdx = checkedInt(s, 5, 0, UINT8_MAX);
	voxel::Voxel voxel = volume->voxel(pos);
	if (voxel::isAir(voxel.getMaterial())) {
		lua_pushboolean(s, 0);
		return 1;
	}
	voxel.setNormal(normalIdx);
	lua_pushboolean(s, writeVoxel(*volume, pos, voxel));
	return 1;
}

static int luaVoxel_volumewrapper_normal(lua_State *s) {
	const LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const math::Vec3i pos = position(s);
	const voxel::Voxel &voxel = volume->voxel(pos);
	lua_pushinteger(s, voxel.getNormal());
	return 1;
}

static int luaVoxel_volumewrapper_isselected(lua_State *s) {
	const LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const math::Vec3i pos = position(s);
	const voxel::Voxel &voxel = volume->voxel(pos);
	lua_pushboolean(s, (voxel.getFlags() & voxel::FlagOutline) != 0 ? 1 : 0);
	return 1;
}

static int luaVoxel_volumewrapper_setselected(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const math::Vec3i pos = position(s);
	const bool selected = clua_optboolean(s, 5, true);
	voxel::Voxel voxel = volume->voxel(pos);
	if (voxel::isAir(voxel.getMaterial())) {
		lua_pushboolean(s, 0);
		return 1;
	}
	if (selected) {
		voxel.setFlags(voxel.getFlags() | voxel::FlagOutline);
	} else {
		voxel.setFlags(voxel.getFlags() & ~voxel::FlagOutline);
	}
	lua_pushboolean(s, writeVoxel(*volume, pos, voxel));
	return 1;
}

struct VolumeVisitor {
	lua_State *s;
	int callback;
	bool &failed;

	void operator()(int x, int y, int z, const voxel::Voxel &) const {
		// Leave just the first error on the stack until the native traversal returns.
		if (failed) {
			return;
		}
		lua_pushvalue(s, callback);
		lua_pushinteger(s, x);
		lua_pushinteger(s, y);
		lua_pushinteger(s, z);
		failed = lua_pcall(s, 3, 0, 0) != LUA_OK;
	}
};

static int luaVoxel_volumewrapper_visitslopesurface(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const int x = (int)luaL_checkinteger(s, 2);
	const int y = (int)luaL_checkinteger(s, 3);
	const int z = (int)luaL_checkinteger(s, 4);
	const voxel::FaceNames face = luaVoxel_getFace(s, 5);
	const int maxDeviation = (int)luaL_checkinteger(s, 6);
	const int sampleDistance = (int)luaL_checkinteger(s, 7);
	luaL_checktype(s, 8, LUA_TFUNCTION);
	bool failed = false;
	const VolumeVisitor visitor{s, 8, failed};
	const math::Vec3i position(x, y, z);
	const voxel::RawVolumeWrapper &wrapper = static_cast<const voxel::RawVolumeWrapper &>(*volume);
	int cnt = voxelutil::visitSlopeSurface(wrapper, position, face, maxDeviation, sampleDistance, visitor);
	if (failed) {
		return lua_error(s);
	}
	lua_pushinteger(s, cnt);
	return 1;
}

static int luaVoxel_volumewrapper_lassocontains(lua_State *s) {
	luaVoxel_tovolumewrapper(s, 1);
	luaL_checktype(s, 2, LUA_TTABLE);
	const int pu = checkedInt(s, 3, INT_MIN, INT_MAX);
	const int pv = checkedInt(s, 4, INT_MIN, INT_MAX);
	const int uAxis = checkedInt(s, 5, 0, 2);
	const int vAxis = checkedInt(s, 6, 0, 2);
	const size_t len = lua_rawlen(s, 2);
	luaL_argcheck(s, len <= INT_MAX, 2, "path too long");
	size_t i = 1;
	{
		core::DynamicArray<math::Vec3i> path;
		path.reserve(len);
		for (; i <= len; ++i) {
			lua_rawgeti(s, 2, i);
			if (!lua_istable(s, -1)) {
				break;
			}
			math::Vec3i point;
			int axis = 0;
			const char *fields[] = {"x", "y", "z"};
			for (; axis < 3; ++axis) {
				lua_pushstring(s, fields[axis]);
				lua_rawget(s, -2);
				int valid;
				const lua_Integer value = lua_tointegerx(s, -1, &valid);
				lua_pop(s, 1);
				if (!valid || value < INT_MIN || value > INT_MAX) {
					break;
				}
				point[axis] = (int)value;
			}
			lua_pop(s, 1);
			if (axis != 3) {
				break;
			}
			path.push_back(point);
		}
		if (i > len) {
			lua_pushboolean(s, voxelutil::lassoContains(path, pu, pv, uAxis, vAxis));
			return 1;
		}
	}
	return luaL_error(s, "Expected integer x, y, z at path[%d]", (int)i);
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
	bool failed = false;
	const VolumeVisitor visitor{s, 10, failed};
	int uAxis;
	int vAxis;
	int wAxis;
	bool positiveNormal;
	luaVoxel_facePlaneAxes(face, uAxis, vAxis, wAxis, positiveNormal);
	const voxel::Region &region = volume->region();
	const voxel::RawVolumeWrapper &wrapper = static_cast<const voxel::RawVolumeWrapper &>(*volume);
	voxelutil::lineDrapeSurface(wrapper, a, b, uAxis, vAxis, wAxis, positiveNormal, width, region, visitor);
	if (failed) {
		return lua_error(s);
	}
	return 0;
}

static int luaVoxel_volumewrapper_linemarksolid(lua_State *s) {
	LuaRawVolumeWrapper *volume = luaVoxel_tovolumewrapper(s, 1);
	const math::Vec3i a((int)luaL_checkinteger(s, 2), (int)luaL_checkinteger(s, 3), (int)luaL_checkinteger(s, 4));
	const math::Vec3i b((int)luaL_checkinteger(s, 5), (int)luaL_checkinteger(s, 6), (int)luaL_checkinteger(s, 7));
	const int width = (int)luaL_checkinteger(s, 8);
	luaL_checktype(s, 9, LUA_TFUNCTION);
	bool failed = false;
	const VolumeVisitor visitor{s, 9, failed};
	const voxel::Region &region = volume->region();
	const voxel::RawVolumeWrapper &wrapper = static_cast<const voxel::RawVolumeWrapper &>(*volume);
	voxelutil::lineMarkSolid(wrapper, a, b, width, region, visitor);
	if (failed) {
		return lua_error(s);
	}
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
	bool failed = false;
	const VolumeVisitor visitor{s, 2, failed};
	const voxel::RawVolumeWrapper &wrapper = (const voxel::RawVolumeWrapper &)*volume;
	int cnt = voxelutil::visitSurfaceVolume(wrapper, visitor);
	if (failed) {
		return lua_error(s);
	}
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
	LuaRawVolumeWrapper *volume = luaVoxel_release<LuaRawVolumeWrapper>(s, luaVoxel_metavolumewrapper());
	if (!volume) {
		return 0;
	}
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
	return luaVoxel_checkedPointer<voxel::SparseVolume>(s, n, luaVoxel_metasparsevolume());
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
	delete luaVoxel_release<voxel::SparseVolume>(s, luaVoxel_metasparsevolume());
	return 0;
}

static int luaVoxel_sparsevolume_voxel(lua_State *s) {
	const voxel::SparseVolume *vol = luaVoxel_tosparsevolume(s, 1);
	const math::Vec3i pos = position(s);
	const voxel::Voxel &v = vol->voxel(pos);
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
	const math::Vec3i pos = position(s);
	const int color = lua_isnoneornil(s, 5) ? 1 : luaVoxel_checkColor(s, 5, -1);
	const int normalIdx = lua_isnoneornil(s, 6) ? NO_NORMAL : checkedInt(s, 6, 0, UINT8_MAX);
	const voxel::Voxel voxel = luaVoxel_createVoxel(nullptr, color, normalIdx);
	lua_pushboolean(s, writeVoxel(*vol, pos, voxel));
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
	delete luaVoxel_release<palette::Palette>(s, luaVoxel_metapalette_gc());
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

static int luaVoxel_palette_rgba(lua_State *s) {
	const palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const int color = luaVoxel_checkColor(s, 2);
	const color::RGBA rgba = palette->color(color);
	lua_pushinteger(s, rgba.r);
	lua_pushinteger(s, rgba.g);
	lua_pushinteger(s, rgba.b);
	lua_pushinteger(s, rgba.a);
	return 4;
}

static int luaVoxel_palette_color(lua_State *s) {
	const palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const int color = luaVoxel_checkColor(s, 2);
	const math::Vec4f &rgba = color::fromRGBA(palette->color(color));
	return clua_push(s, rgba);
}

static color::RGBA checkedPaletteColor(lua_State *s) {
	const int r = checkedInt(s, 3, 0, UINT8_MAX);
	const int g = checkedInt(s, 4, 0, UINT8_MAX);
	const int b = checkedInt(s, 5, 0, UINT8_MAX);
	const int a = lua_isnoneornil(s, 6) ? 255 : checkedInt(s, 6, 0, UINT8_MAX);
	return color::RGBA(r, g, b, a);
}

static bool paletteColorChanged(const palette::Palette &palette, int index, color::RGBA color) {
	return palette.color(index) != color || (color.a != 0 && (size_t)index >= palette.size());
}

static int luaVoxel_palette_setcolor(lua_State *s) {
	palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const int index = luaVoxel_checkColor(s, 2);
	const color::RGBA color = checkedPaletteColor(s);
	const bool changed = paletteColorChanged(*palette, index, color);
	if (changed) {
		palette->setColor(index, color);
	}
	lua_pushboolean(s, changed);
	return 1;
}

static int luaVoxel_palette_setmaterialproperty(lua_State *s) {
	palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const int idx = luaVoxel_checkColor(s, 2);
	const char *name = luaL_checkstring(s, 3);
	const float value = (float)luaL_checknumber(s, 4);
	palette->setMaterialProperty(idx, name, value);
	return 0;
}

static int luaVoxel_palette_setmaterialtype(lua_State *s) {
	palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const int idx = luaVoxel_checkColor(s, 2);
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
	const int idx = luaVoxel_checkColor(s, 2);
	lua_pushstring(s, palette::MaterialTypeName(palette->material(idx).type));
	return 1;
}

static int luaVoxel_palette_materialproperty(lua_State *s) {
	palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const int idx = luaVoxel_checkColor(s, 2);
	const char *name = luaL_checkstring(s, 3);
	const float value = palette->materialProperty(idx, name);
	lua_pushnumber(s, value);
	return 1;
}

static int luaVoxel_palette_delta_e(lua_State *s) {
	const palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const int idx = luaVoxel_checkColor(s, 2);
	const int idx2 = luaVoxel_checkColor(s, 3);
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
	const int idx = luaVoxel_checkColor(s, 2);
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
	const int paletteIndex = checkedInt(s, 2, 0, pal->colorCount() - 1);
	const int colorCount = checkedInt(s, 3, 0, pal->colorCount() - 1);
	palette::Palette palette = *pal;
	uint8_t newColorIndices[palette::PaletteMaxColors];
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

	lua_createtable(s, maxColorIndices, 0);
	for (int i = 0; i < maxColorIndices; ++i) {
		lua_pushinteger(s, (int)i + 1);
		lua_pushinteger(s, newColorIndices[i]);
		lua_settable(s, -3);
	}

	return 1;
}

static int luaVoxel_palette_hascolor(lua_State *s) {
	palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const int r = checkedInt(s, 2, 0, UINT8_MAX);
	const int g = checkedInt(s, 3, 0, UINT8_MAX);
	const int b = checkedInt(s, 4, 0, UINT8_MAX);
	lua_pushboolean(s, palette->hasColor(color::RGBA(r, g, b, 255)));
	return 1;
}

static int luaVoxel_palette_tryadd(lua_State *s) {
	palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const int r = checkedInt(s, 2, 0, UINT8_MAX);
	const int g = checkedInt(s, 3, 0, UINT8_MAX);
	const int b = checkedInt(s, 4, 0, UINT8_MAX);
	const int a = lua_isnoneornil(s, 5) ? 255 : checkedInt(s, 5, 0, UINT8_MAX);
	const bool skipSimilar = clua_optboolean(s, 6, true);
	uint8_t index = 0;
	const bool added = palette->tryAdd(color::RGBA(r, g, b, a), skipSimilar, &index);
	lua_pushboolean(s, added);
	lua_pushinteger(s, index);
	return 2;
}

static int luaVoxel_palette_removecolor(lua_State *s) {
	palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const int idx = luaVoxel_checkColor(s, 2);
	lua_pushboolean(s, palette->removeColor(idx));
	return 1;
}

static int luaVoxel_palette_duplicatecolor(lua_State *s) {
	palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const int idx = luaVoxel_checkColor(s, 2);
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
	const int idx = luaVoxel_checkColor(s, 2);
	lua_pushboolean(s, palette->hasAlpha(idx));
	return 1;
}

static int luaVoxel_palette_hasemit(lua_State *s) {
	const palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const int idx = luaVoxel_checkColor(s, 2);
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
	const int value = lua_isnoneornil(s, 2) ? 10 : checkedInt(s, 2, 0, UINT8_MAX);
	palette->changeWarmer(value);
	return 0;
}

static int luaVoxel_palette_changecolder(lua_State *s) {
	palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const int value = lua_isnoneornil(s, 2) ? 10 : checkedInt(s, 2, 0, UINT8_MAX);
	palette->changeColder(value);
	return 0;
}

static int luaVoxel_palette_reduce(lua_State *s) {
	palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const int targetColors = checkedInt(s, 2, 0, UINT8_MAX);
	palette->reduce(targetColors);
	return 0;
}

static int luaVoxel_palette_colorname(lua_State *s) {
	const palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const int idx = luaVoxel_checkColor(s, 2);
	const core::String &name = palette->colorName(idx);
	lua_pushstring(s, name.c_str());
	return 1;
}

static int luaVoxel_palette_setcolorname(lua_State *s) {
	palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const int idx = luaVoxel_checkColor(s, 2);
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
	const int idx1 = luaVoxel_checkColor(s, 2);
	const int idx2 = luaVoxel_checkColor(s, 3);
	palette->exchange(idx1, idx2);
	return 0;
}

static int luaVoxel_palette_copy(lua_State *s) {
	palette::Palette *palette = luaVoxel_toPalette(s, 1);
	const int from = luaVoxel_checkColor(s, 2);
	const int to = luaVoxel_checkColor(s, 3);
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
	delete luaVoxel_release<palette::NormalPalette>(s, luaVoxel_metanormalpalette_gc());
	return 0;
}

static int luaVoxel_normalpalette_size(lua_State *s) {
	const palette::NormalPalette *pal = luaVoxel_toNormalPalette(s, 1);
	lua_pushinteger(s, (int)pal->size());
	return 1;
}

static int luaVoxel_normalpalette_normal(lua_State *s) {
	const palette::NormalPalette *pal = luaVoxel_toNormalPalette(s, 1);
	const int idx = checkedInt(s, 2, 0, palette::NormalPaletteMaxNormals - 1);
	const math::Vec3f n = pal->normal3f(idx);
	return clua_push(s, n);
}

static int luaVoxel_normalpalette_setnormal(lua_State *s) {
	palette::NormalPalette *pal = luaVoxel_toNormalPalette(s, 1);
	const int idx = checkedInt(s, 2, 0, palette::NormalPaletteMaxNormals - 1);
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
	delete luaVoxel_release<voxel::Region>(s, luaVoxel_metaregion_gc());
	return 0;
}

static int luaVoxel_scenegraph_updatetransforms(lua_State *s) {
	SceneGraph &graph = bindingGraph(s);
	spendSceneScriptWork(s, graph.nodeSize());
	graph.updateTransforms();
	return 0;
}

static int luaVoxel_scenegraph_align(lua_State *s) {
	SceneGraph &graph = bindingGraph(s);
	const lua_Integer padding = luaL_optinteger(s, 1, 2);
	luaL_argcheck(s, padding >= INT_MIN && padding <= INT_MAX, 1, "padding is out of range");
	prepareSceneScriptAlignment(s, (int)padding);
	graph.align((int)padding);
	recordSceneScriptAlignment(s);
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
	for (int i = 0; i < (int)SceneGraphNodeType::Max; ++i) {
		if (core::string::iequals(type, scenegraph::SceneGraphNodeTypeStr[i])) {
			return (scenegraph::SceneGraphNodeType)i;
		}
	}
	return scenegraph::SceneGraphNodeType::Unknown;
}

static int luaVoxel_scenegraph_new_node(lua_State *s) {
	const char *name = luaL_checkstring(s, 1);
	SceneGraph &graph = bindingGraph(s);
	const bool visible = clua_optboolean(s, 3, true);
	const int parentId = lua_isnoneornil(s, 4) ? graph.activeNode() : checkedInt(s, 4, 0, INT_MAX);
	if (!graph.hasNode(parentId)) {
		return clua_error(s, "Invalid parent node %d", parentId);
	}
	const voxel::Region *region = nullptr;
	scenegraph::SceneGraphNodeType type;
	if (luaVoxel_isregion(s, 2)) {
		region = luaVoxel_toregion(s, 2);
		type = scenegraph::SceneGraphNodeType::Model;
	} else {
		const char *nodeTypeStr = luaL_optstring(s, 2, "Group");
		type = toNodeType(nodeTypeStr);
		if (type == SceneGraphNodeType::Root || type == SceneGraphNodeType::Data) {
			return clua_error(s, "Cannot create a %s node with new()", nodeTypeStr);
		}
		if (type == scenegraph::SceneGraphNodeType::Model) {
			return clua_error(s, "No region defined for model node");
		}
		if (type == scenegraph::SceneGraphNodeType::Unknown) {
			return clua_error(s, "Unknown node type %s", nodeTypeStr);
		}
		if (type == scenegraph::SceneGraphNodeType::ModelReference) {
			return clua_error(s, "Model references require a source model and a generator script");
		}
	}
	prepareSceneScriptNodeCreation(s, parentId, region);
	scenegraph::SceneGraphNode node(type);
	if (type == scenegraph::SceneGraphNodeType::Model) {
		node.setVolume(new voxel::RawVolume(*region));
	}
	node.setName(name);
	node.setVisible(visible);
	const int nodeId = graph.emplace(core::move(node), parentId);
	if (nodeId == InvalidNodeId) {
		return clua_error(s, "Failed to add new %s node", scenegraph::SceneGraphNodeTypeStr[(int)type]);
	}

	recordSceneScriptNodeCreation(s, nodeId);
	return pushBindingNode(s, graph.node(nodeId));
}

static int luaVoxel_scenegraph_add_data(lua_State *s) {
	size_t nameSize, mimeSize, size, roleSize;
	const char *name = luaL_checklstring(s, 1, &nameSize);
	const char *mime = luaL_checklstring(s, 2, &mimeSize);
	const char *bytes = luaL_checklstring(s, 3, &size);
	const char *role = luaL_optlstring(s, 4, "", &roleSize);
	luaL_argcheck(s, nameSize > 0 && nameSize <= 255 && core::string::len(name) == nameSize, 1, "invalid Data node name");
	luaL_argcheck(s, mimeSize > 0 && mimeSize <= 128 && core::string::len(mime) == mimeSize, 2, "invalid MIME type");
	luaL_argcheck(s, size <= SceneGraphNodeData::MaxBlobBytes, 3, "Data node exceeds the blob size limit");
	luaL_argcheck(s, roleSize <= 128 && core::string::len(role) == roleSize, 4, "invalid Data node role");

	SceneGraph &graph = bindingGraph(s);
	spendSceneScriptWork(s, graph.root().children().size() + (size + 63) / 64);
	bool ambiguous;
	if (graph.rootDataNode(name, &ambiguous) || ambiguous) {
		return clua_error(s, "Data node '%s' already exists", name);
	}
	prepareSceneScriptNodeCreation(s, 0, nullptr);
	int id = InvalidNodeId;
	{
		SceneGraphNodeData node;
		node.setName(name);
		node.setProperty(scenegraph::PropMimetype, mime);
		if (*role) {
			node.setProperty(scenegraph::PropRole, role);
		}
		if (node.setBlobData(bytes, size)) {
			id = graph.emplace(core::move(node), 0);
		}
	}
	if (id == InvalidNodeId) {
		return clua_error(s, "Failed to add Data node '%s'", name);
	}
	recordSceneScriptNodeCreation(s, id);
	return pushBindingNode(s, graph.node(id));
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

static int luaVoxel_scenegraph_removeanimation(lua_State *s) {
	size_t length;
	const char *name = luaL_checklstring(s, 1, &length);
	luaL_argcheck(s, length > 0 && core::string::len(name) == length, 1, "invalid animation name");
	SceneGraph &graph = bindingGraph(s);
	const bool removed = graph.removeAnimation(name);
	if (removed) {
		animationGeneration(s, name, true);
		graph.markDirty();
	}
	lua_pushboolean(s, removed);
	return 1;
}

static int luaVoxel_scenegraph_addanimation(lua_State *s) {
	SceneGraph &graph = bindingGraph(s);
	const char *name = luaL_checkstring(s, 1);
	prepareSceneScriptAnimation(s, true);
	const bool added = graph.addAnimation(name);
	if (added) {
		recordSceneScriptAnimation(s);
	}
	lua_pushboolean(s, added);
	return 1;
}

static int luaVoxel_scenegraph_hasanimation(lua_State *s) {
	SceneGraph &graph = bindingGraph(s);
	const char *name = luaL_checkstring(s, 1);
	lua_pushboolean(s, graph.hasAnimation(name));
	return 1;
}

static int luaVoxel_scenegraph_setanimation(lua_State *s) {
	SceneGraph &graph = bindingGraph(s);
	const char *name = luaL_checkstring(s, 1);
	prepareSceneScriptAnimation(s, false);
	lua_pushboolean(s, graph.setAnimation(name));
	return 1;
}

static int luaVoxel_scenegraph_activeanimation(lua_State *s) {
	lua_pushstring(s, bindingGraph(s).activeAnimation().c_str());
	return 1;
}

static int luaVoxel_scenegraph_animations(lua_State *s) {
	const scenegraph::SceneGraphAnimationIds &animations = bindingGraph(s).animations();
	spendSceneScriptWork(s, animations.size());
	lua_createtable(s, (int)animations.size(), 0);
	for (size_t i = 0; i < animations.size(); ++i) {
		lua_pushstring(s, animations[i].c_str());
		lua_rawseti(s, -2, (int)i + 1);
	}
	return 1;
}

static int luaVoxel_scenegraph_duplicateanimation(lua_State *s) {
	SceneGraph &graph = bindingGraph(s);
	const char *animation = luaL_checkstring(s, 1);
	const char *newName = luaL_checkstring(s, 2);
	prepareSceneScriptAnimation(s, true, animation);
	const bool added = graph.duplicateAnimation(animation, newName);
	if (added) {
		recordSceneScriptAnimation(s);
	}
	lua_pushboolean(s, added);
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


static int luaVoxel_scenegraphnode_setname(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	const char *newName = luaL_checkstring(s, 2);
	node->node->setName(newName);
	return 0;
}

static int luaVoxel_scenegraphnode_keyframe(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	const int keyFrameIdx = checkedInt(s, 2, INT_MIN, INT_MAX);
	scenegraph::SceneGraphKeyFrames *keyFrames = node->node->keyFrames();
	if (keyFrameIdx < 0 || keyFrameIdx >= (int)keyFrames->size()) {
		lua_pushnil(s);
		return 1;
	}
	luaVoxel_pushkeyframe(s, *node->node, keyFrameIdx);
	return 1;
}

static int luaVoxel_scenegraphnode_keyframeforframe(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	const int frame = checkedInt(s, 2, INT_MIN, INT_MAX);
	scenegraph::KeyFrameIndex keyFrameIdx = InvalidKeyFrame;
	if (!node->node->hasKeyFrameForFrame(frame, &keyFrameIdx)) {
		lua_pushnil(s);
		return 1;
	}
	luaVoxel_pushkeyframe(s, *node->node, keyFrameIdx);
	return 1;
}

static int luaVoxel_scenegraphnode_hasframe(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	const int frame = checkedInt(s, 2, INT_MIN, INT_MAX);
	lua_pushboolean(s, node->node->hasKeyFrameForFrame(frame));
	return 1;
}

static int luaVoxel_scenegraphnode_removekeyframeforframe(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	scenegraph::FrameIndex frame = checkedInt(s, 2, 0, INT_MAX);
	scenegraph::KeyFrameIndex existingIndex = InvalidKeyFrame;
	if (!node->node->hasKeyFrameForFrame(frame, &existingIndex)) {
		return clua_error(s, "Failed to remove keyframe for frame %d", frame);
	}
	if (!node->node->removeKeyFrameByIndex(existingIndex)) {
		return clua_error(s, "Failed to remove keyframe %d", existingIndex);
	}
	scenegraph::SceneGraph *sceneGraph = luaVoxel_scenegraph(s);
	sceneGraph->markKeyFramesDirty(node->node->id());
	return 0;
}

static int luaVoxel_scenegraphnode_removekeyframe(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	const int keyFrameIdx = checkedInt(s, 2, 0, (int)node->node->keyFrames()->size() - 1);
	if (!node->node->removeKeyFrameByIndex(keyFrameIdx)) {
		return clua_error(s, "Failed to remove keyframe %d", keyFrameIdx);
	}
	scenegraph::SceneGraph *sceneGraph = luaVoxel_scenegraph(s);
	sceneGraph->markKeyFramesDirty(node->node->id());
	return 0;
}

static InterpolationType checkedInterpolation(lua_State *s, int arg) {
	luaL_checktype(s, arg, LUA_TSTRING);
	size_t length;
	const char *name = lua_tolstring(s, arg, &length);
	for (int i = 0; i < lengthof(InterpolationTypeStr); ++i) {
		if (length == core::string::len(InterpolationTypeStr[i]) && SDL_strcmp(name, InterpolationTypeStr[i]) == 0) {
			return (InterpolationType)i;
		}
	}
	luaL_argerror(s, arg, "unknown interpolation type");
	return InterpolationType::Max;
}

static int luaVoxel_scenegraphnode_addframe(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	const int frameIdx = checkedInt(s, 2, 0, INT_MAX);
	const InterpolationType interpolation = lua_isnoneornil(s, 3) ? InterpolationType::Linear : checkedInterpolation(s, 3);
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
	if (newKeyFrameIdx > 0) {
		const SceneGraphKeyFrame &prevKf = node->node->keyFrame(newKeyFrameIdx - 1);
		kf.transform() = prevKf.transform();
		kf.longRotation = prevKf.longRotation;
	}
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

static int luaVoxel_keyframe_interpolation(lua_State *s) {
	LuaKeyFrame *keyFrame = luaVoxel_tokeyframe(s, 1);
	const scenegraph::SceneGraphKeyFrame &kf = keyFrame->keyFrame();
	lua_pushstring(s, scenegraph::InterpolationTypeStr[(int)kf.interpolation]);
	return 1;
}

static int luaVoxel_keyframe_setinterpolation(lua_State *s) {
	LuaKeyFrame *keyFrame = luaVoxel_tokeyframe(s, 1);
	const InterpolationType interpolation = checkedInterpolation(s, 2);
	scenegraph::SceneGraphKeyFrame &kf = keyFrame->keyFrame();
	kf.interpolation = interpolation;
	return 0;
}

static int luaVoxel_keyframe_setvisible(lua_State *s) {
	LuaKeyFrame *keyFrame = luaVoxel_tokeyframe(s, 1);
	scenegraph::SceneGraphKeyFrame &kf = keyFrame->keyFrame();
	using Visibility = scenegraph::KeyFrameVisibility;
	if (lua_isnil(s, 2)) {
		kf.visibility = Visibility::Inherit;
	} else {
		luaL_checktype(s, 2, LUA_TBOOLEAN);
		kf.visibility = lua_toboolean(s, 2) ? Visibility::Visible : Visibility::Hidden;
	}
	luaVoxel_scenegraph(s)->markKeyFramesDirty(keyFrame->node->id());
	return 0;
}

static int luaVoxel_keyframe_eventenabled(lua_State *s) {
	LuaKeyFrame *keyFrame = luaVoxel_tokeyframe(s, 1);
	lua_pushboolean(s, keyFrame->keyFrame().triggerEvent);
	return 1;
}

static int luaVoxel_keyframe_seteventenabled(lua_State *s) {
	LuaKeyFrame *keyFrame = luaVoxel_tokeyframe(s, 1);
	luaL_checktype(s, 2, LUA_TBOOLEAN);
	const bool enabled = lua_toboolean(s, 2);
	if (enabled && !SceneGraph::supportsAnimationEvents(*keyFrame->node)) {
		return luaL_error(s, "Expected a particle emitter or audio data node");
	}
	keyFrame->keyFrame().triggerEvent = enabled;
	luaVoxel_scenegraph(s)->markKeyFramesDirty(keyFrame->node->id());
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
	delete luaVoxel_release<LuaKeyFrame>(s, luaVoxel_metakeyframe());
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
	if (!node->node->isModelNode() || !node->node->hasNormalPalette()) {
		lua_pushnil(s);
		return 1;
	}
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
	const int translateArg = clua_isvec<math::Vec3f>(s, 2) ? 3 : 5;
	const bool translate = clua_optboolean(s, translateArg, true);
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


static int luaVoxel_scenegraphnode_region(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	if (!node->node->isModelNode()) {
		lua_pushnil(s);
		return 1;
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

static int luaVoxel_scenegraphnode_islocked(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	lua_pushboolean(s, node->node->locked() ? 1 : 0);
	return 1;
}

static const char *checkedPropertyKey(lua_State *s) {
	size_t length;
	const char *key = luaL_checklstring(s, 2, &length);
	luaL_argcheck(s, length > 0 && length < UINT16_MAX && core::string::len(key) == length, 2, "invalid property key");
	return key;
}

static int luaVoxel_scenegraphnode_removeproperty(lua_State *s) {
	SceneGraphNode &node = *luaVoxel_toscenegraphnode(s, 1)->node;
	const char *key = checkedPropertyKey(s);
	const bool removed = node.removeProperty(key);
	if (removed) {
		bindingGraph(s).markDirty();
	}
	lua_pushboolean(s, removed);
	return 1;
}

static float ikAngleField(lua_State *s, int table, const char *name, float defaultValue, float min, float max) {
	lua_pushstring(s, name);
	lua_rawget(s, table);
	const float value = (float)luaL_optnumber(s, -1, defaultValue);
	if (!math::isfinite(value) || value < min || value > max) {
		luaL_error(s, "IK angle %s is out of range", name);
	}
	lua_pop(s, 1);
	return value;
}

static scenegraph::IKConstraint::RadiusConstraint ikSwingLimit(lua_State *s, int table, int index) {
	lua_rawgeti(s, table, index);
	luaL_checktype(s, -1, LUA_TTABLE);
	const int limitTable = lua_gettop(s);
	scenegraph::IKConstraint::RadiusConstraint limit;
	limit.center.x = ikAngleField(s, limitTable, "yaw", 0.0f, -math::pi, math::pi);
	limit.center.y = ikAngleField(s, limitTable, "pitch", 0.0f, -math::pi, math::pi);
	limit.radius = ikAngleField(s, limitTable, "radius", 0.0f, 0.0f, math::pi);
	lua_pop(s, 1);
	return limit;
}

static int luaVoxel_scenegraphnode_setikconstraint(lua_State *s) {
	SceneGraphNode &node = *luaVoxel_toscenegraphnode(s, 1)->node;
	SceneGraph &graph = bindingGraph(s);
	luaL_checktype(s, 2, LUA_TTABLE);
	lua_getfield(s, 2, "effector");
	const int effectorId = lua_isnil(s, -1) ? InvalidNodeId : checkedInt(s, -1, InvalidNodeId, INT_MAX);
	lua_pop(s, 1);
	if (effectorId != InvalidNodeId && (!graph.hasNode(effectorId) || effectorId == node.id())) {
		return clua_error(s, "Invalid IK effector node %d", effectorId);
	}
	scenegraph::IKConstraint constraint;
	constraint.rollMin = ikAngleField(s, 2, "rollMin", constraint.rollMin, -math::twoPi, math::twoPi);
	constraint.rollMax = ikAngleField(s, 2, "rollMax", constraint.rollMax, -math::twoPi, math::twoPi);
	if (constraint.rollMin > constraint.rollMax) {
		return clua_error(s, "IK rollMin must be less than or equal to rollMax");
	}
	lua_getfield(s, 2, "anchor");
	if (!lua_isnil(s, -1)) {
		luaL_checktype(s, -1, LUA_TBOOLEAN);
	}
	constraint.anchor = lua_toboolean(s, -1);
	lua_pop(s, 1);
	lua_getfield(s, 2, "visible");
	if (!lua_isnil(s, -1)) {
		luaL_checktype(s, -1, LUA_TBOOLEAN);
	}
	constraint.visible = lua_isnil(s, -1) || lua_toboolean(s, -1);
	lua_pop(s, 1);
	lua_getfield(s, 2, "swingLimits");
	if (!lua_isnil(s, -1)) {
		luaL_checktype(s, -1, LUA_TTABLE);
		const int limitsTable = lua_gettop(s);
		const size_t count = lua_rawlen(s, limitsTable);
		luaL_argcheck(s, count <= INT_MAX, 2, "too many IK swing limits");
		// Validate before allocating the constraint array (Lua errors unwind via longjmp).
		for (size_t i = 1; i <= count; ++i) {
			ikSwingLimit(s, limitsTable, (int)i);
		}
		for (size_t i = 1; i <= count; ++i) {
			constraint.swingLimits.push_back(ikSwingLimit(s, limitsTable, (int)i));
		}
	}
	lua_pop(s, 1);
	if (effectorId != InvalidNodeId) {
		constraint.effectorUUID = graph.node(effectorId).uuid();
	}
	node.setIkConstraint(constraint);
	graph.markDirty();
	return 0;
}

static int luaVoxel_scenegraphnode_ikconstraint(lua_State *s) {
	const SceneGraphNode &node = *luaVoxel_toscenegraphnode(s, 1)->node;
	const scenegraph::IKConstraint *constraint = node.ikConstraint();
	if (constraint == nullptr) {
		lua_pushnil(s);
		return 1;
	}
	const SceneGraphNode *effector = bindingGraph(s).findNodeByUUID(constraint->effectorUUID);
	lua_createtable(s, 0, 6);
	lua_pushinteger(s, effector ? effector->id() : InvalidNodeId);
	lua_setfield(s, -2, "effector");
	lua_pushboolean(s, constraint->anchor);
	lua_setfield(s, -2, "anchor");
	lua_pushboolean(s, constraint->visible);
	lua_setfield(s, -2, "visible");
	lua_pushnumber(s, constraint->rollMin);
	lua_setfield(s, -2, "rollMin");
	lua_pushnumber(s, constraint->rollMax);
	lua_setfield(s, -2, "rollMax");
	lua_createtable(s, (int)constraint->swingLimits.size(), 0);
	for (size_t i = 0; i < constraint->swingLimits.size(); ++i) {
		const scenegraph::IKConstraint::RadiusConstraint &limit = constraint->swingLimits[i];
		lua_createtable(s, 0, 3);
		lua_pushnumber(s, limit.center.x);
		lua_setfield(s, -2, "yaw");
		lua_pushnumber(s, limit.center.y);
		lua_setfield(s, -2, "pitch");
		lua_pushnumber(s, limit.radius);
		lua_setfield(s, -2, "radius");
		lua_rawseti(s, -2, i + 1);
	}
	lua_setfield(s, -2, "swingLimits");
	return 1;
}

static int luaVoxel_scenegraphnode_removeikconstraint(lua_State *s) {
	SceneGraphNode &node = *luaVoxel_toscenegraphnode(s, 1)->node;
	if (node.hasIKConstraint()) {
		node.removeIkConstraint();
		bindingGraph(s).markDirty();
	}
	return 0;
}

static int luaVoxel_scenegraphnode_setikconstraint_jsonhelp(lua_State *s) {
	lua_pushliteral(s, R"({
		"name": "setIKConstraint",
		"summary": "Set the node's inverse kinematics constraint. The end of a chain references a target node; the chain extends up to an anchor. Call g_scenegraph.updateTransforms() to solve it.",
		"parameters": [{"name": "constraint", "type": "table", "description": "Optional fields: effector (target node ID, -1 for no target), anchor (boolean), visible (boolean), rollMin and rollMax (radians), swingLimits (array of tables with yaw, pitch and radius in radians)."}],
		"returns": []})");
	return 1;
}

static int luaVoxel_scenegraphnode_ikconstraint_jsonhelp(lua_State *s) {
	lua_pushliteral(s, R"({
		"name": "ikConstraint",
		"summary": "Get the inverse kinematics constraint of the node.",
		"parameters": [],
		"returns": [{"type": "table", "description": "Constraint fields as described by setIKConstraint, or nil if disabled."}]})");
	return 1;
}

static int luaVoxel_scenegraphnode_removeikconstraint_jsonhelp(lua_State *s) {
	lua_pushliteral(s, R"({
		"name": "removeIKConstraint",
		"summary": "Remove the inverse kinematics constraint from the node.",
		"parameters": [], "returns": []})");
	return 1;
}

static int luaVoxel_scenegraphnode_tostring(lua_State *s) {
	LuaSceneGraphNode *node = luaVoxel_toscenegraphnode(s, 1);
	lua_pushfstring(s, "node: [%d, %s]", node->node->id(), node->node->name().c_str());
	return 1;
}

static int luaVoxel_scenegraphnode_gc(lua_State *s) {
	delete luaVoxel_release<LuaSceneGraphNode>(s, luaVoxel_metascenegraphnode());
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

static int setVolumeVoxel_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "setVoxel",
		"summary": "Write one voxel.",
		"parameters": [
			{"name": "x", "type": "integer", "description": "Voxel X coordinate."},
			{"name": "y", "type": "integer", "description": "Voxel Y coordinate."},
			{"name": "z", "type": "integer", "description": "Voxel Z coordinate."},
			{"name": "color", "type": "integer", "description": "Palette index or -1 for air. Defaults to 1.", "optional": true},
			{"name": "normal", "type": "integer", "description": "Normal index.", "optional": true}
		],
		"returns": [
			{"type": "boolean", "description": "True if the voxel changed."}
		]})");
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
			{"type": "boolean", "description": "True if the voxel changed."}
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
			{"type": "boolean", "description": "True if the voxel changed."}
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
			{"name": "a", "type": "integer", "description": "Alpha component (0-255, default 255).", "optional": true}
		],
		"returns": [
			{"type": "boolean", "description": "True if the palette changed."}
		]})";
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
			{"type": "normalpalette", "description": "Normal palette, or nil if unavailable."}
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
		"summary": "Create a model from a region or another node from its type name. Use addData for data and model:createReference for references in generators.",
		"parameters": [
			{"name": "name", "type": "string", "description": "Node name."},
			{"name": "regionOrType", "type": "region or string", "description": "Model bounds or a node type such as Group (default), Camera, Point, Light or ParticleEmitter."},
			{"name": "visible", "type": "boolean", "description": "Whether the node is visible (default true).", "optional": true},
			{"name": "parentId", "type": "integer", "description": "Numeric parent ID (default active node).", "optional": true}
		],
		"returns": [
			{"type": "node", "description": "The newly created node."}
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

static int luaVoxel_scenegraph_removeanimation_jsonhelp(lua_State *s) {
	lua_pushliteral(s, R"({
		"name": "removeAnimation",
		"summary": "Remove an animation and invalidate its keyframe handles. Removing the active animation selects the first remaining animation. Removing the last restores the default animation. Generator scripts only.",
		"parameters": [
			{"name": "name", "type": "string", "description": "Animation name."}
		],
		"returns": [
			{"type": "boolean", "description": "True if the animation existed and was removed."}
		]})");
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

static int luaVoxel_scenegraphnode_referenceuuid_jsonhelp(lua_State *s) {
	lua_pushliteral(s, R"({
		"name": "referenceUUID",
		"summary": "Get the UUID of the model targeted by this reference.",
		"parameters": [],
		"returns": [
			{"type": "string", "description": "Target UUID for g_scenegraph.getByUUID, or nil for other node types."}
		]})");
	return 1;
}

static int nodeParentId_jsonhelp(lua_State *s) {
	lua_pushliteral(s, R"({
		"name": "parentId",
		"summary": "Get the numeric ID of the parent node.",
		"parameters": [],
		"returns": [
			{"type": "integer", "description": "Parent ID, or nil for the root."}
		]})");
	return 1;
}

static int nodeReferenceId_jsonhelp(lua_State *s) {
	lua_pushliteral(s, R"({
		"name": "referenceId",
		"summary": "Get the numeric ID of the model targeted by this reference.",
		"parameters": [],
		"returns": [
			{"type": "integer", "description": "Target ID, or nil if no target exists."}
		]})");
	return 1;
}

static int luaVoxel_scenegraphnode_volume_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "volume",
		"summary": "Get the volume of a model node.",
		"parameters": [],
		"returns": [
			{"type": "volume", "description": "Volume, or nil for non-model nodes and references."}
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
			{"type": "palette", "description": "Palette, or nil for non-model nodes and references."}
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
			{"name": "pivot", "type": "vec3", "description": "The new pivot point as a vec3 or three coordinates x, y, z."},
			{"name": "translate", "type": "boolean", "description": "Whether to compensate the translation when changing the pivot. Default is true.", "optional": true}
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


static int luaVoxel_scenegraphnode_region_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "region",
		"summary": "Get the region of the model node.",
		"parameters": [],
		"returns": [
			{"type": "region", "description": "Region, or nil for non-model nodes and references."}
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
			{"type": "keyframe", "description": "The keyframe or nil if no exact match exists."}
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
			{"type": "keyframe", "description": "The keyframe or nil if no exact match exists."}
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
			{"name": "interpolation", "type": "string", "description": "Interpolation name as in setInterpolation (optional, default Linear)."}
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
		"summary": "Read the node visibility flag. Animation keyframes can override it.",
		"parameters": [],
		"returns": [
			{"type": "boolean", "description": "True if node is visible."}
		]})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_scenegraphnode_setvisible_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "setVisible",
		"summary": "Set the node visibility flag. Animation keyframes can override it.",
		"parameters": [
			{"name": "visible", "type": "boolean", "description": "Whether the node should be visible."}
		],
		"returns": []})");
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

static int luaVoxel_scenegraphnode_removeproperty_jsonhelp(lua_State *s) {
	lua_pushliteral(s, R"({
		"name": "removeProperty",
		"summary": "Remove a property from a node.",
		"parameters": [
			{"name": "key", "type": "string", "description": "Property name."}
		],
		"returns": [
			{"type": "boolean", "description": "True if the property existed and was removed."}
		]})");
	return 1;
}

static int luaVoxel_scenegraphnode_setproperty_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "setProperty",
		"summary": "Set a custom property on any node type. In game view, render_gray set to true displays the node and its descendants in grayscale.",
		"parameters": [
			{"name": "key", "type": "string", "description": "The property key."},
			{"name": "value", "type": "string", "description": "The property value."}
		],
		"returns": [
			{"type": "boolean", "description": "True if the property changed."}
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

static int luaVoxel_keyframe_setvisible_jsonhelp(lua_State *s) {
	const char *json = R"({
		"name": "setVisible",
		"summary": "Set the keyframe visibility override.",
		"parameters": [
			{"name": "visible", "type": "boolean or nil", "description": "True to show, false to hide, nil to inherit visibility."}
		],
		"returns": []})";
	lua_pushstring(s, json);
	return 1;
}

static int luaVoxel_keyframe_eventenabled_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "eventEnabled",
		"summary": "Check whether this keyframe triggers an animation event.",
		"returns": [
			{"type": "boolean", "description": "True if the keyframe triggers an event."}
		]})");
	return 1;
}

static int luaVoxel_keyframe_seteventenabled_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "setEventEnabled",
		"summary": "Schedule a particle burst or one-shot audio playback at this keyframe.",
		"parameters": [
			{"name": "enabled", "type": "boolean", "description": "Whether the keyframe triggers the event."}
		]})");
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
struct ScriptContext;
void registerSceneGraphGlobals(lua_State *s);
void registerSceneGraphNodeBindings(lua_State *s, bool sceneScript);
} // namespace

static void registerRegionBindings(lua_State *s) {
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

	static const clua_Reg regionFuncs_gc[] = {
		{"isOnBorder", luaVoxel_region_isonborder, luaVoxel_region_isonborder_jsonhelp},
		{"intersects", luaVoxel_region_intersects, luaVoxel_region_intersects_jsonhelp},
		{"contains", luaVoxel_region_contains, luaVoxel_region_contains_jsonhelp},
		{"setMins", luaVoxel_region_setmins, luaVoxel_region_setmins_jsonhelp},
		{"setMaxs", luaVoxel_region_setmaxs, luaVoxel_region_setmaxs_jsonhelp},
		{"__eq", luaVoxel_region_eq, nullptr},
		{"__gc", luaVoxel_region_gc, nullptr},
		{nullptr, nullptr, nullptr}};
	clua_registerfuncs(s, regionFuncs, luaVoxel_metaregion_gc());
	clua_addfuncs(s, regionFuncs_gc, luaVoxel_metaregion_gc());

	static const clua_Reg globalRegionFuncs[] = {{"new", luaVoxel_region_new, luaVoxel_region_new_jsonhelp},
												 {nullptr, nullptr, nullptr}};
	clua_registerfuncsglobal(s, globalRegionFuncs, luaVoxel_metaregionglobal(), "g_region");
}

void registerLuaBindings(lua_State *s) {
	*(ScriptContext **)lua_getextraspace(s) = nullptr;
	static const clua_Reg volumeFuncs[] = {
		{"voxel", luaVoxel_volumewrapper_voxel, luaVoxel_volumewrapper_voxel_jsonhelp},
		{"region", luaVoxel_volumewrapper_region, luaVoxel_volumewrapper_region_jsonhelp},
		{"translate", luaVoxel_volumewrapper_translate, luaVoxel_volumewrapper_translate_jsonhelp},
		{"move", luaVoxel_volumewrapper_move, luaVoxel_volumewrapper_move_jsonhelp},
		{"resize", luaVoxel_volumewrapper_resize, luaVoxel_volumewrapper_resize_jsonhelp},
		{"crop", luaVoxel_volumewrapper_crop, luaVoxel_volumewrapper_crop_jsonhelp},
		{"fillHollow", luaVoxel_volumewrapper_fillhollow, luaVoxel_volumewrapper_fillhollow_jsonhelp},
		{"hollow", luaVoxel_volumewrapper_hollow, luaVoxel_volumewrapper_hollow_jsonhelp},
		{"importHeightmap", luaVoxel_volumewrapper_importheightmap, luaVoxel_volumewrapper_importheightmap_jsonhelp},
		{"importColoredHeightmap", luaVoxel_volumewrapper_importcoloredheightmap,
		 luaVoxel_volumewrapper_importcoloredheightmap_jsonhelp},
		{"importImageAsVolume", luaVoxel_volumewrapper_importimageasvolume,
		 luaVoxel_volumewrapper_importimageasvolume_jsonhelp},
		{"mirrorAxis", luaVoxel_volumewrapper_mirroraxis, luaVoxel_volumewrapper_mirroraxis_jsonhelp},
		{"rotateAxis", luaVoxel_volumewrapper_rotateaxis, luaVoxel_volumewrapper_rotateaxis_jsonhelp},
		{"setVoxel", luaVoxel_volumewrapper_setvoxel, setVolumeVoxel_jsonhelp},
		{"setNormal", luaVoxel_volumewrapper_setnormal, luaVoxel_volumewrapper_setnormal_jsonhelp},
		{"normal", luaVoxel_volumewrapper_normal, luaVoxel_volumewrapper_normal_jsonhelp},
		{"flags", luaVoxel_volumewrapper_flags, luaVoxel_volumewrapper_flags_jsonhelp},
		{"isSelected", luaVoxel_volumewrapper_isselected, luaVoxel_volumewrapper_isselected_jsonhelp},
		{"setSelected", luaVoxel_volumewrapper_setselected, luaVoxel_volumewrapper_setselected_jsonhelp},
		{"visitSlopeSurface", luaVoxel_volumewrapper_visitslopesurface,
		 luaVoxel_volumewrapper_visitslopesurface_jsonhelp},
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
		{"rotateDegrees", luaVoxel_volumewrapper_rotateVolumeDegrees,
		 luaVoxel_volumewrapper_rotateVolumeDegrees_jsonhelp},
		{"scaleUp", luaVoxel_volumewrapper_scaleUp, luaVoxel_volumewrapper_scaleUp_jsonhelp},
		{"scaleDown", luaVoxel_volumewrapper_scaleDown, luaVoxel_volumewrapper_scaleDown_jsonhelp},
		{"downsampleOpaque", luaVoxel_volumewrapper_downsampleOpaque, luaVoxel_volumewrapper_downsampleOpaque_jsonhelp},
		{"scale", luaVoxel_volumewrapper_scaleVolume, luaVoxel_volumewrapper_scaleVolume_jsonhelp},
		{"remapToPalette", luaVoxel_volumewrapper_remapToPalette, luaVoxel_volumewrapper_remapToPalette_jsonhelp},
		{"fillPlane", luaVoxel_volumewrapper_fillPlane, luaVoxel_volumewrapper_fillPlane_jsonhelp},
		{"renderToImage", luaVoxel_volumewrapper_renderToImage, luaVoxel_volumewrapper_renderToImage_jsonhelp},
		{"renderIsometricImage", luaVoxel_volumewrapper_renderIsometricImage,
		 luaVoxel_volumewrapper_renderIsometricImage_jsonhelp},
		{"__gc", luaVoxel_volumewrapper_gc, nullptr},
		{nullptr, nullptr, nullptr}};
	clua_registerfuncs(s, volumeFuncs, luaVoxel_metavolumewrapper());

	static const clua_Reg sparseVolumeFuncs[] = {
		{"voxel", luaVoxel_sparsevolume_voxel, luaVoxel_sparsevolume_voxel_jsonhelp},
		{"setVoxel", luaVoxel_sparsevolume_setvoxel, setVolumeVoxel_jsonhelp},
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

	registerRegionBindings(s);

	registerSceneGraphGlobals(s);
	static const clua_Reg generatorGraphFuncs[] = {
		{"removeAnimation", luaVoxel_scenegraph_removeanimation, luaVoxel_scenegraph_removeanimation_jsonhelp},
		{nullptr, nullptr, nullptr}};
	clua_addfuncs(s, generatorGraphFuncs, luaVoxel_metascenegraph());

	registerSceneGraphNodeBindings(s, false);

	static const clua_Reg keyframeFuncs[] = {
		{"index", luaVoxel_keyframe_index, luaVoxel_keyframe_index_jsonhelp},
		{"frame", luaVoxel_keyframe_frame, luaVoxel_keyframe_frame_jsonhelp},
		{"interpolation", luaVoxel_keyframe_interpolation, luaVoxel_keyframe_interpolation_jsonhelp},
		{"setInterpolation", luaVoxel_keyframe_setinterpolation, luaVoxel_keyframe_setinterpolation_jsonhelp},
		{"setVisible", luaVoxel_keyframe_setvisible, luaVoxel_keyframe_setvisible_jsonhelp},
		{"eventEnabled", luaVoxel_keyframe_eventenabled, luaVoxel_keyframe_eventenabled_jsonhelp},
		{"setEventEnabled", luaVoxel_keyframe_seteventenabled, luaVoxel_keyframe_seteventenabled_jsonhelp},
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
		{"rgba", luaVoxel_palette_rgba, luaVoxel_palette_rgba_jsonhelp},
		{"load", luaVoxel_palette_load, luaVoxel_palette_load_jsonhelp},
		{"save", luaVoxel_palette_save, luaVoxel_palette_save_jsonhelp},
		{"setColor", luaVoxel_palette_setcolor, luaVoxel_palette_setcolor_jsonhelp},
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

	static const clua_Reg paletteFuncs_gc[] = {
		{"__gc", luaVoxel_palette_gc, nullptr},
		{nullptr, nullptr, nullptr}};
	clua_registerfuncs(s, paletteFuncs, luaVoxel_metapalette_gc());
	clua_addfuncs(s, paletteFuncs_gc, luaVoxel_metapalette_gc());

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

	static const clua_Reg normalPaletteFuncs_gc[] = {
		{"__gc", luaVoxel_normalpalette_gc, nullptr},
		{nullptr, nullptr, nullptr}};
	clua_registerfuncs(s, normalPaletteFuncs, luaVoxel_metanormalpalette_gc());
	clua_addfuncs(s, normalPaletteFuncs_gc, luaVoxel_metanormalpalette_gc());

	static const clua_Reg normalPaletteGlobalsFuncs[] = {
		{"new", luaVoxel_normalpalette_new, luaVoxel_normalpalette_new_jsonhelp}, {nullptr, nullptr, nullptr}};
	clua_registerfuncsglobal(s, normalPaletteGlobalsFuncs, luaVoxel_metanormalpaletteglobal(), "g_normalpalette");
}

namespace {

constexpr int MaxInstructions = 1000000;
constexpr size_t MaxMemoryBytes = 16u * 1024u * 1024u;
constexpr int64_t MaxEditVoxels = 1024 * 1024;
constexpr size_t MaxEvents = 32;
constexpr size_t MaxHudTexts = 32;
constexpr size_t MaxHudTextBytes = 256;
constexpr size_t MaxHudWorldShapes = 256;
constexpr size_t MaxQueryWork = 65536;
constexpr double CoordinateLimit = 1 << 20;
constexpr const char *SceneModulesRegistryKey = "vengi.sceneModules";
constexpr const char *AIDebugRegistryKey = "vengi.aiDebug";

const char *luaVoxel_metascenescriptnode() {
	return "__meta_scene_script_node";
}

const char *luaVoxel_metascenescriptvolume() {
	return "__meta_scene_script_volume";
}

const char *luaVoxel_metascenescriptpalette() {
	return "__meta_scene_script_palette";
}

const char *luaVoxel_metascenescriptinput() {
	return "__meta_scene_script_input";
}

const char *luaVoxel_metascenescripthud() {
	return "__meta_scene_script_hud";
}

struct ScriptContext {
	lua_State *state;
	const ISceneRuntime &runtime;
	SceneGraph &graph;
	SceneScriptChanges &changes;
	SceneScriptEvents &events;
	SceneScriptHud &hud;
	core::ScopedPtr<app::Dictionary> &dictionary;
	const SceneScriptInput *input;
	const FrameIndex frame;
	int64_t editVoxels;
	const size_t maxChangedNodes =
		(size_t)math::clamp(core::getVar(cfg::SceneScriptMaxChangedNodes)->intVal(), 1, 65536);
	size_t remainingWork = MaxQueryWork;
	bool queriedRootData = false;
#ifdef TRACY_ENABLE
	int traceDepth = 0;
#endif
	bool fixed = false;
	bool inWindow = false;
	int styleVars = 0;
	int styleColors = 0;
	int windowVars = 0;
	int windowColors = 0;

	ScriptContext(lua_State *luaState, const ISceneRuntime &owner, SceneGraph &sceneGraph, SceneScriptChanges &nodeChanges,
				  SceneScriptEvents &sceneEvents, SceneScriptHud &sceneHud, core::ScopedPtr<app::Dictionary> &catalog,
				  int64_t editedVoxels, FrameIndex frameIdx,
				  const SceneScriptInput *keyboard, network::MessageChannel *channel)
		: state(luaState), runtime(owner), graph(sceneGraph), changes(nodeChanges), events(sceneEvents), hud(sceneHud),
		  dictionary(catalog), input(keyboard), frame(frameIdx), editVoxels(editedVoxels) {
		*(ScriptContext **)lua_getextraspace(state) = this;
		clua_setnetworkchannel(state, channel);
	}

	~ScriptContext() {
		clua_setnetworkchannel(state, nullptr);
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

ScriptContext *activeSceneScript(lua_State *s) {
	return *(ScriptContext **)lua_getextraspace(s);
}

bool queueSceneScriptEvent(lua_State *s, SceneScriptEvent::Type type, int nodeId) {
	ScriptContext *ctx = activeSceneScript(s);
	if (!ctx || ctx->events.size() >= MaxEvents) {
		return false;
	}
	ctx->events.push_back({type, nodeId});
	return true;
}

SceneGraph &bindingGraph(lua_State *s) {
	if (ScriptContext *ctx = activeSceneScript(s)) {
		return ctx->graph;
	}
	SceneGraph *graph = luaVoxel_scenegraph(s);
	if (!graph) {
		luaL_error(s, "No active scene graph");
	}
	return *graph;
}

FrameIndex bindingFrame(lua_State *s) {
	const ScriptContext *ctx = activeSceneScript(s);
	return ctx ? ctx->frame : 0;
}

void spendSceneScriptWork(lua_State *s, size_t work) {
	ScriptContext *ctx = activeSceneScript(s);
	if (ctx && !ctx->spendWork(work)) {
		luaL_error(s, "Scene script query budget exceeded");
	}
}

int checkedInt(lua_State *s, int arg, lua_Integer min, lua_Integer max) {
	const lua_Integer value = luaL_checkinteger(s, arg);
	luaL_argcheck(s, value >= min && value <= max, arg, "integer is out of range");
	return (int)value;
}

SceneScriptNodeChanges &changesFor(lua_State *s, int id) {
	ScriptContext &ctx = context(s);
	SceneScriptChanges &changes = ctx.changes;
	auto entry = changes.find(id);
	if (entry == changes.end()) {
		if (changes.size() >= ctx.maxChangedNodes) {
			luaL_error(s, "Scene script changed too many nodes in one update (%s=%d)", cfg::SceneScriptMaxChangedNodes,
					   (int)ctx.maxChangedNodes);
		}
		changes.emplace(id, {});
		entry = changes.find(id);
	}
	return entry->value;
}

void prepareSceneScriptNodeCreation(lua_State *s, int parentId, const voxel::Region *region) {
	ScriptContext *ctx = activeSceneScript(s);
	if (!ctx) {
		return;
	}
	spendSceneScriptWork(s, ctx->graph.nodeSize());
	if (ctx->graph.node(parentId).locked() || ctx->changes.size() >= ctx->maxChangedNodes) {
		luaL_error(s, "Cannot add a scene node to a locked parent or beyond the update limit");
	}
	if (!region) {
		return;
	}
	int64_t voxels = 1;
	for (int axis = 0; axis < 3; ++axis) {
		const int64_t extent = (int64_t)region->getUpperCorner()[axis] - region->getLowerCorner()[axis] + 1;
		if (extent <= 0 || extent > (MaxEditVoxels - ctx->editVoxels) / voxels) {
			luaL_error(s, "Scene script volume exceeds the voxel edit limit");
		}
		voxels *= extent;
	}
	ctx->editVoxels += voxels;
}

void recordSceneScriptNodeCreation(lua_State *s, int nodeId) {
	if (ScriptContext *ctx = activeSceneScript(s)) {
		ctx->queriedRootData = false;
		changesFor(s, nodeId).added = true;
	}
}

void prepareSceneScriptAlignment(lua_State *s, int padding) {
	ScriptContext *ctx = activeSceneScript(s);
	if (!ctx) {
		return;
	}
	luaL_argcheck(s, padding >= 0 && padding <= 4096, 1, "padding is out of range");
	spendSceneScriptWork(s, ctx->graph.nodeSize());
	int64_t totalVoxels = 0;
	for (const auto *entry : ctx->graph.nodes()) {
		const SceneGraphNode &node = entry->value;
		if (!node.isModelNode()) {
			continue;
		}
		if (node.locked() || !node.volume()) {
			luaL_error(s, "Cannot align a locked model or a model without a volume");
		}
		const int64_t voxels = node.region().voxels();
		if (voxels > MaxEditVoxels - ctx->editVoxels - totalVoxels) {
			luaL_error(s, "Scene script alignment exceeds the voxel edit limit");
		}
		totalVoxels += voxels;
		changesFor(s, node.id());
	}
	ctx->editVoxels += totalVoxels;
}

void recordSceneScriptAlignment(lua_State *s) {
	if (ScriptContext *ctx = activeSceneScript(s)) {
		for (const auto *entry : ctx->graph.nodes()) {
			const SceneGraphNode &node = entry->value;
			if (node.isModelNode()) {
				SceneScriptNodeChanges &changes = changesFor(s, node.id());
				changes.volume.accumulate(node.region());
				changes.wholeVolume = true;
				changes.transform = true;
			}
		}
	}
}

void prepareSceneScriptAnimation(lua_State *s, bool addsAnimation, const char *source) {
	ScriptContext *ctx = activeSceneScript(s);
	if (!ctx) {
		return;
	}
	spendSceneScriptWork(s, ctx->graph.nodeSize() + ctx->graph.animations().size());
	if (addsAnimation) {
		changesFor(s, ctx->graph.root().id());
	}
	if (source && ctx->graph.hasAnimation(source)) {
		size_t keyFrames = 0;
		{
			const core::String animation(source);
			for (const auto *entry : ctx->graph.nodes()) {
				keyFrames += entry->value.keyFrames(animation).size();
			}
		}
		spendSceneScriptWork(s, keyFrames);
	}
}

void recordSceneScriptAnimation(lua_State *s) {
	if (ScriptContext *ctx = activeSceneScript(s)) {
		changesFor(s, ctx->graph.root().id()).animations = true;
	}
}

int pushHandle(lua_State *s, int id, const char *meta) {
	return clua_pushudata(s, id, meta);
}

int pushBindingNode(lua_State *s, SceneGraphNode &node) {
	if (activeSceneScript(s)) {
		return pushHandle(s, node.id(), luaVoxel_metascenescriptnode());
	}
	return luaVoxel_pushscenegraphnode(s, node);
}

SceneGraphNode &getNode(lua_State *s, const char *meta = luaVoxel_metascenescriptnode()) {
	if (!activeSceneScript(s) && meta == luaVoxel_metascenescriptnode()) {
		return *luaVoxel_toscenegraphnode(s, 1)->node;
	}
	const int id = *(int *)luaL_checkudata(s, 1, meta);
	SceneGraph &graph = bindingGraph(s);
	if (!graph.hasNode(id)) {
		luaL_error(s, "Scene node no longer exists");
	}
	return graph.node(id);
}

SceneGraphNode &getModelNode(lua_State *s, const char *meta = luaVoxel_metascenescriptnode()) {
	SceneGraphNode &node = getNode(s, meta);
	if (node.isReferenceNode() && meta == luaVoxel_metascenescriptnode()) {
		return node;
	}
	if (!node.isModelNode() || !node.volume()) {
		luaL_error(s, "Expected a model node");
	}
	return node;
}

int getById(lua_State *s) {
	SceneGraph &graph = bindingGraph(s);
	const int id = lua_isnoneornil(s, 1) ? graph.activeNode() : checkedInt(s, 1, INT_MIN, INT_MAX);
	if (!graph.hasNode(id)) {
		lua_pushnil(s);
		return 1;
	}
	return pushBindingNode(s, graph.node(id));
}

int getByName(lua_State *s) {
	size_t length;
	const char *name = luaL_checklstring(s, 1, &length);
	luaL_argcheck(s, length <= UINT16_MAX, 1, "node name is too long");
	SceneGraph &graph = bindingGraph(s);
	spendSceneScriptWork(s, graph.nodes().size());
	if (SceneGraphNode *node = graph.findNodeByName(core::String(name, length))) {
		return pushBindingNode(s, *node);
	}
	lua_pushnil(s);
	return 1;
}

int getByUUID(lua_State *s) {
	size_t length;
	const char *uuid = luaL_checklstring(s, 1, &length);
	if (SceneGraphNode *node = bindingGraph(s).findNodeByUUID(core::UUID(uuid, length))) {
		return pushBindingNode(s, *node);
	}
	lua_pushnil(s);
	return 1;
}

static int listNodeIds(lua_State *s, SceneGraphNodeType filter) {
	const SceneGraph &graph = bindingGraph(s);
	spendSceneScriptWork(s, graph.nodeSize());
	lua_createtable(s, filter == SceneGraphNodeType::All ? (int)graph.nodeSize() : 0, 0);
	lua_Integer i = 1;
	for (SceneGraph::iterator node = graph.begin(filter); node != graph.end(); ++node) {
		const SceneGraphNodeType type = (*node).type();
		if (type != SceneGraphNodeType::Root && type != SceneGraphNodeType::Data) {
			lua_pushinteger(s, (*node).id());
			lua_rawseti(s, -2, i++);
		}
	}
	return 1;
}

int nodeIds(lua_State *s) {
	luaL_argcheck(s, lua_gettop(s) == 0, 1, "use modelIds(includeReferences) to filter models");
	return listNodeIds(s, SceneGraphNodeType::All);
}

int modelIds(lua_State *s) {
	return listNodeIds(s, clua_optboolean(s, 1, false) ? SceneGraphNodeType::AllModels : SceneGraphNodeType::Model);
}

int nodeName(lua_State *s) {
	lua_pushstring(s, getNode(s).name().c_str());
	return 1;
}

int nodeId(lua_State *s) {
	lua_pushinteger(s, getNode(s).id());
	return 1;
}

int nodeUUID(lua_State *s) {
	const core::String uuid = getNode(s).uuid().str();
	lua_pushlstring(s, uuid.c_str(), uuid.size());
	return 1;
}

static int luaVoxel_scenegraphnode_is_point(lua_State *s) {
	const SceneGraphNode &node = getNode(s);
	lua_pushboolean(s, node.type() == scenegraph::SceneGraphNodeType::Point);
	return 1;
}

static int luaVoxel_scenegraphnode_is_camera(lua_State *s) {
	const SceneGraphNode &node = getNode(s);
	lua_pushboolean(s, node.type() == scenegraph::SceneGraphNodeType::Camera);
	return 1;
}

static int luaVoxel_scenegraphnode_is_particle_emitter(lua_State *s) {
	const SceneGraphNode &node = getNode(s);
	lua_pushboolean(s, node.isParticleEmitterNode());
	return 1;
}

static int luaVoxel_scenegraphnode_is_group(lua_State *s) {
	const SceneGraphNode &node = getNode(s);
	lua_pushboolean(s, node.type() == scenegraph::SceneGraphNodeType::Group);
	return 1;
}

static int luaVoxel_scenegraphnode_is_model(lua_State *s) {
	const SceneGraphNode &node = getNode(s);
	lua_pushboolean(s, node.isModelNode());
	return 1;
}

static int luaVoxel_scenegraphnode_is_modelref(lua_State *s) {
	const SceneGraphNode &node = getNode(s);
	lua_pushboolean(s, node.isReferenceNode());
	return 1;
}

static int luaVoxel_scenegraphnode_referenceuuid(lua_State *s) {
	const SceneGraphNode &node = getNode(s);
	if (!node.isReferenceNode()) {
		lua_pushnil(s);
		return 1;
	}
	const core::String uuid = node.referenceUUID().str();
	lua_pushlstring(s, uuid.c_str(), uuid.size());
	return 1;
}

int nodeParentId(lua_State *s) {
	const int id = bindingGraph(s).parentId(getNode(s));
	if (id == InvalidNodeId) {
		lua_pushnil(s);
	} else {
		lua_pushinteger(s, id);
	}
	return 1;
}

int nodeReferenceId(lua_State *s) {
	const SceneGraphNode &node = getNode(s);
	const SceneGraphNode *target = node.isReferenceNode() ? bindingGraph(s).findNodeByUUID(node.referenceUUID()) : nullptr;
	if (target) {
		lua_pushinteger(s, target->id());
	} else {
		lua_pushnil(s);
	}
	return 1;
}

int nodeChildIds(lua_State *s) {
	const SceneGraphNode &node = getNode(s);
	size_t roleLength;
	const char *role = luaL_optlstring(s, 2, "", &roleLength);
	luaL_argcheck(s, core::string::len(role) == roleLength, 2, "invalid node role");
	const bool recursive = clua_optboolean(s, 3, false);
	const SceneGraph &graph = bindingGraph(s);

	lua_createtable(s, roleLength == 0 ? (int)node.children().size() : 0, 0);
	if (node.children().empty()) {
		return 1;
	}
	const int result = lua_gettop(s);
	lua_createtable(s, 1, 0);
	const int pending = lua_gettop(s);
	lua_pushinteger(s, node.id());
	lua_rawseti(s, pending, 1);
	lua_Integer pendingCount = 1;
	lua_Integer resultCount = 0;
	for (lua_Integer index = 1; index <= pendingCount; ++index) {
		lua_rawgeti(s, pending, index);
		const int parentId = (int)lua_tointeger(s, -1);
		lua_pop(s, 1);
		for (const core::UUID &uuid : graph.node(parentId).children()) {
			spendSceneScriptWork(s, 1);
			const SceneGraphNode *child = graph.findNodeByUUID(uuid);
			if (!child) {
				continue;
			}
			if (roleLength == 0 || child->property(PropRole) == role) {
				lua_pushinteger(s, child->id());
				lua_rawseti(s, result, ++resultCount);
			}
			if (recursive && !child->children().empty()) {
				lua_pushinteger(s, child->id());
				lua_rawseti(s, pending, ++pendingCount);
			}
		}
	}
	lua_pop(s, 1);
	return 1;
}

int nodeVolume(lua_State *s) {
	const SceneGraphNode &node = getNode(s);
	if (!node.isModelNode()) {
		lua_pushnil(s);
		return 1;
	}
	if (!activeSceneScript(s)) {
		return luaVoxel_pushvolumewrapper(s, luaVoxel_toscenegraphnode(s, 1));
	}
	return pushHandle(s, node.id(), luaVoxel_metascenescriptvolume());
}

int nodePalette(lua_State *s) {
	SceneGraphNode &node = getNode(s);
	if (!node.isModelNode()) {
		lua_pushnil(s);
		return 1;
	}
	if (!activeSceneScript(s)) {
		return luaVoxel_pushpalette(s, node.palette());
	}
	return pushHandle(s, node.id(), luaVoxel_metascenescriptpalette());
}

int nodeProperty(lua_State *s) {
	const SceneGraphNode &node = getNode(s);
	const core::String key = checkedPropertyKey(s);
	if (!node.properties().hasKey(key)) {
		lua_pushnil(s);
		return 1;
	}
	const core::String &value = node.property(key);
	lua_pushlstring(s, value.c_str(), value.size());
	return 1;
}

bool setNodePropertyValue(lua_State *s, SceneGraphNode &node, const core::String &key, const core::String &value) {
	const bool exists = node.properties().hasKey(key);
	if (!exists && node.properties().size() >= UINT16_MAX) {
		luaL_error(s, "Node has too many properties");
	}
	const bool changed = !exists || node.property(key) != value;
	if (changed) {
		if (activeSceneScript(s)) {
			SceneScriptNodeChanges &changes = changesFor(s, node.id());
			changes.properties |= node.setProperty(key, value);
		} else if (node.setProperty(key, value)) {
			bindingGraph(s).markDirty();
		}
	}
	return changed;
}

int setNodeProperty(lua_State *s) {
	SceneGraphNode &node = getNode(s);
	const char *key = checkedPropertyKey(s);
	size_t valueSize;
	const char *value = luaL_checklstring(s, 3, &valueSize);
	luaL_argcheck(s, valueSize < UINT16_MAX && core::string::len(value) == valueSize, 3, "invalid property value");
	lua_pushboolean(s, setNodePropertyValue(s, node, key, value));
	return 1;
}

math::Vec3f checkedPoint(lua_State *s, int arg, const char *error) {
	math::Vec3f point;
	for (int axis = 0; axis < 3; ++axis) {
		const double value = luaL_checknumber(s, arg + axis);
		luaL_argcheck(s, math::abs(value) <= CoordinateLimit, arg + axis, error);
		point[axis] = (float)value;
	}
	return point;
}

void setNodeVisible(lua_State *s, bool visible) {
	SceneGraphNode &node = getNode(s);
	if (node.visible() == visible) {
		return;
	}
	SceneGraph &graph = bindingGraph(s);
	spendSceneScriptWork(s, 1);
	node.setVisible(visible);
	graph.markDirty();
}

int nodeSetVisible(lua_State *s) {
	setNodeVisible(s, clua_checkboolean(s, 2));
	return 0;
}

int nodeHide(lua_State *s) {
	setNodeVisible(s, false);
	return 0;
}

int nodeShow(lua_State *s) {
	setNodeVisible(s, true);
	return 0;
}

int nodeIsVisible(lua_State *s) {
	lua_pushboolean(s, getNode(s).visible());
	return 1;
}

static int luaVoxel_scenegraphnode_playsound_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "playSound",
		"summary": "Request one-shot playback of an audio data node using its volume and pitch.",
		"parameters": [],
		"returns": [
			{"type": "boolean", "description": "Whether the request was queued by a running scene script."}
		]})");
	return 1;
}

int nodePlaySound(lua_State *s) {
	const SceneGraphNode &node = getNode(s);
	const SceneGraphNodeData *data = toDataNode(&node);
	const bool queued = data && data->audioDataFormat() && data->hasBlobData() &&
						queueSceneScriptEvent(s, SceneScriptEvent::Type::PlaySound, node.id());
	lua_pushboolean(s, queued);
	return 1;
}

static int luaVoxel_scenegraphnode_emitparticles_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "emitParticles",
		"summary": "Request one burst using the particle emitter node's settings and world transform.",
		"parameters": [],
		"returns": [
			{"type": "boolean", "description": "Whether the request was queued by a running scene script."}
		]})");
	return 1;
}

int nodeEmitParticles(lua_State *s) {
	const SceneGraphNode &node = getNode(s);
	const bool queued =
		node.isParticleEmitterNode() && queueSceneScriptEvent(s, SceneScriptEvent::Type::EmitParticles, node.id());
	lua_pushboolean(s, queued);
	return 1;
}

static int nodeMetricGauge_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "metricGauge",
		"summary": "Queue the current value of a measurement for this node and scene.",
		"parameters": [
			{"name": "key", "type": "string", "description": "1 to 32 ASCII letters, digits or underscores."},
			{"name": "value", "type": "integer", "description": "Value from 0 to 2147483647."}
		],
		"returns": [{"type": "boolean", "description": "Whether the event was queued."}]})");
	return 1;
}

static int nodeMetricCount_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "metricCount",
		"summary": "Queue a change to a counter for this node and scene.",
		"parameters": [
			{"name": "key", "type": "string", "description": "1 to 32 ASCII letters, digits or underscores."},
			{"name": "delta", "type": "integer", "description": "Signed 32-bit change. Defaults to 1.", "optional": true}
		],
		"returns": [{"type": "boolean", "description": "Whether the event was queued."}]})");
	return 1;
}

static int nodeMetric(lua_State *s, SceneScriptEvent::Type type, int value) {
	const SceneGraphNode &node = getNode(s);
	size_t len;
	const char *key = luaL_checklstring(s, 2, &len);
	luaL_argcheck(s, len > 0 && len <= 32, 2, "invalid metric key length");
	for (size_t i = 0; i < len; ++i) {
		luaL_argcheck(s, core::string::isAlphaNum(key[i]) || key[i] == '_', 2, "invalid metric key");
	}
	ScriptContext *ctx = activeSceneScript(s);
	const bool queued = ctx && !ctx->fixed && queueSceneScriptEvent(s, type, node.id());
	if (queued) {
		ctx->events.back().key = key;
		ctx->events.back().value = value;
	}
	lua_pushboolean(s, queued);
	return 1;
}

static int nodeMetricGauge(lua_State *s) {
	return nodeMetric(s, SceneScriptEvent::Type::MetricGauge, checkedInt(s, 3, 0, INT32_MAX));
}

static int nodeMetricCount(lua_State *s) {
	const int delta = lua_isnoneornil(s, 3) ? 1 : checkedInt(s, 3, INT32_MIN, INT32_MAX);
	return nodeMetric(s, SceneScriptEvent::Type::MetricCount, delta);
}

static int nodeSampleLocalTransform(lua_State *s) {
	const SceneGraphNode &node = getNode(s);
	size_t len;
	const char *name = luaL_checklstring(s, 2, &len);
	luaL_argcheck(s, len > 0 && core::string::len(name) == len, 2, "invalid animation name");
	const int frame = checkedInt(s, 3, 0, INT_MAX);
	const SceneGraphKeyFramesMap &tracks = node.allKeyFrames();
	const auto iter = tracks.find(name);
	luaL_argcheck(s, iter != tracks.end() && !iter->value.empty(), 2, "missing animation track");
	spendSceneScriptWork(s, iter->value.size());
	const SceneGraphTransform pose = sampleLocalTransform(iter->value, frame);
	clua_push(s, pose.localTranslation());
	clua_push(s, pose.localOrientation());
	clua_push(s, pose.localScale());
	return 3;
}

int nodeLocalPosition(lua_State *s) {
	const SceneGraphNode &node = getNode(s);
	const SceneGraphKeyFrames &keys = node.keyFrames();
	const math::Vec3f local =
		keys.empty() ? math::Vec3f(0.0f) : sampleLocalTransform(keys, bindingFrame(s)).localTranslation();
	return clua_push(s, local);
}

int nodeWorldPosition(lua_State *s) {
	const SceneGraphNode &node = getNode(s);
	return clua_push(s, bindingGraph(s).transformForFrame(node, bindingFrame(s)).worldTranslation());
}

template<class T>
int setNodeLocalTransform(lua_State *s, SceneGraphNode &node, const T &value,
						  const T &(SceneGraphTransform::*read)() const,
						  void (SceneGraphTransform::*write)(const T &)) {
	SceneGraph &graph = bindingGraph(s);
	const FrameIndex frame = bindingFrame(s);
	const SceneGraphKeyFrames *keys = node.keyFrames();
	if (!keys || keys->empty() || frame < 0) {
		return luaL_error(s, "Expected a valid frame in the active animation");
	}
	const SceneGraphTransform pose = sampleLocalTransform(*keys, frame);
	if ((pose.*read)() == value) {
		return 0;
	}
	if (activeSceneScript(s)) {
		// updateNodeTransforms visits this subtree, independent of other models in the scene.
		size_t work = 1 + keys->size();
		const SceneGraph &scene = graph;
		scene.visitChildren(node.id(), true, [&](const SceneGraphNode &child) {
			work += 1 + child.keyFrames().size();
		});
		spendSceneScriptWork(s, work);
	}
	const int id = node.id();
	SceneScriptNodeChanges *changes = activeSceneScript(s) ? &changesFor(s, id) : nullptr;
	KeyFrameIndex index;
	if (!node.hasKeyFrameForFrame(frame, &index)) {
		const SceneGraphKeyFrame previous = node.keyFrame(node.previousKeyFrameForFrame(frame));
		index = node.addKeyFrame(frame);
		if (index == InvalidKeyFrame) {
			return luaL_error(s, "Could not create transform keyframe");
		}
		SceneGraphKeyFrame &key = node.keyFrame(index);
		key.setTransform(pose);
		key.interpolation = previous.interpolation;
		key.longRotation = previous.longRotation;
		key.visibility = previous.visibility;
		graph.markMaxFramesDirty();
	}
	(node.transform(index).*write)(value);
	graph.updateNodeTransforms(&id, 1, true, false);
	if (changes) {
		changes->transform = true;
	} else {
		graph.markDirty();
	}
	return 0;
}

int nodeSetLocalPosition(lua_State *s) {
	SceneGraphNode &node = getNode(s);
	luaL_argcheck(s, !node.isRootNode() && !node.isDataNode() && !node.locked(), 1, "expected an unlocked scene node");
	const math::Vec3f position = checkedPoint(s, 2, "position coordinate is out of range");
	return setNodeLocalTransform(s, node, position, &SceneGraphTransform::localTranslation,
								 &SceneGraphTransform::setLocalTranslation);
}

int nodeLocalScale(lua_State *s) {
	const SceneGraphKeyFrames *keys = getNode(s).keyFrames();
	const math::Vec3f scale =
		!keys || keys->empty() ? math::Vec3f(1.0f) : sampleLocalTransform(*keys, bindingFrame(s)).localScale();
	return clua_push(s, scale);
}

int nodeSetLocalScale(lua_State *s) {
	SceneGraphNode &node = getNode(s);
	luaL_argcheck(s, !node.isRootNode() && !node.isDataNode() && !node.locked(), 1, "expected an unlocked scene node");
	luaL_argcheck(s, !bindingGraph(s).physics().body(node.id()), 1, "cannot scale an active physics body");
	const math::Vec3f scale = checkedPoint(s, 2, "scale is out of range");
	for (int axis = 0; axis < 3; ++axis) {
		luaL_argcheck(s, scale[axis] > 0.0f, axis + 2, "expected a positive scale");
	}
	return setNodeLocalTransform(s, node, scale, &SceneGraphTransform::localScale, &SceneGraphTransform::setLocalScale);
}

int nodeLocalOrientation(lua_State *s) {
	const SceneGraphNode &node = getNode(s);
	const SceneGraphKeyFrames &keys = node.keyFrames();
	const math::Quatf orientation =
		keys.empty() ? math::Quatf::identity() : sampleLocalTransform(keys, bindingFrame(s)).localOrientation();
	return clua_push(s, orientation);
}

int nodeWorldOrientation(lua_State *s) {
	const SceneGraphNode &node = getNode(s);
	const FrameTransform transform = bindingGraph(s).transformForFrame(node, bindingFrame(s));
	math::Vec3f scale, translation;
	math::Quatf orientation = math::Quatf::identity();
	transform.decompose(scale, orientation, translation);
	return clua_push(s, orientation);
}

math::Quatf checkedOrientation(lua_State *s, int arg) {
	const math::Quatf orientation = clua_toquat(s, arg);
	const math::Vec4f components(orientation.x, orientation.y, orientation.z, orientation.w);
	luaL_argcheck(s, math::all(math::isfinite(components)), arg, "expected a finite quaternion");
	const math::Vec4f magnitude = math::abs(components);
	const float maxComponent = core_max(core_max(magnitude.x, magnitude.y), core_max(magnitude.z, magnitude.w));
	luaL_argcheck(s, maxComponent > 0.0f, arg, "expected a nonzero quaternion");
	return math::normalize(orientation / maxComponent);
}

int nodeSetLocalOrientation(lua_State *s) {
	SceneGraphNode &node = getNode(s);
	luaL_argcheck(s, !node.isRootNode() && !node.isDataNode() && !node.locked(), 1, "expected an unlocked scene node");
	luaL_argcheck(s, !bindingGraph(s).physics().body(node.id()), 1, "cannot set orientation on an active physics body");
	return setNodeLocalTransform(s, node, checkedOrientation(s, 2), &SceneGraphTransform::localOrientation,
								 &SceneGraphTransform::setLocalOrientation);
}

int queryModels(lua_State *s, const math::AABB<float> &area, const math::Vec3f *center = nullptr, float radius = 0.0f) {
	const SceneGraph &graph = bindingGraph(s);
	const FrameIndex frame = bindingFrame(s);
	spendSceneScriptWork(s, graph.nodeSize());
	core::Buffer<const SceneGraphNode *> candidates;
	graph.querySpatialNodes(candidates, frame, area);
	lua_createtable(s, (int)candidates.size(), 0);
	lua_Integer i = 1;
	for (const SceneGraphNode *node : candidates) {
		if (!node->isAnyModelNode() || !graph.visibleForFrame(*node, frame) || node->opacity() <= 0.0f) {
			continue;
		}
		const math::AABB<float> box = worldBounds(toAABB(graph.resolveRegion(*node)), graph.worldMatrix(*node, frame));
		if (center) {
			const math::Vec3f nearest = math::min(box.maxs(), math::max(box.mins(), *center));
			if (math::distance2(nearest, *center) > radius * radius) {
				continue;
			}
		} else if (!math::intersects(box, area)) {
			continue;
		}
		lua_pushinteger(s, node->id());
		lua_rawseti(s, -2, i++);
	}
	return 1;
}

int queryAABB(lua_State *s) {
	const math::Vec3f mins = checkedPoint(s, 1, "invalid box minimum");
	const math::Vec3f maxs = checkedPoint(s, 4, "invalid box maximum");
	luaL_argcheck(s, math::all(math::lessThanEqual(mins, maxs)), 4, "box maximum below minimum");
	return queryModels(s, {mins, maxs});
}

int querySphere(lua_State *s) {
	const math::Vec3f center = checkedPoint(s, 1, "invalid sphere center");
	const double radius = luaL_checknumber(s, 4);
	luaL_argcheck(s, radius >= 0.0 && radius <= CoordinateLimit, 4, "invalid sphere radius");
	return queryModels(s, {center - (float)radius, center + (float)radius}, &center, (float)radius);
}

int raycast(lua_State *s) {
	const math::Vec3f from = checkedPoint(s, 1, "ray coordinate is out of range");
	const math::Vec3f to = checkedPoint(s, 4, "ray coordinate is out of range");
	const int ignore = lua_isnoneornil(s, 7) ? InvalidNodeId : checkedInt(s, 7, 0, INT_MAX);
	const SceneGraph &graph = bindingGraph(s);
	const FrameIndex frame = bindingFrame(s);
	ScriptContext *ctx = activeSceneScript(s);
	size_t remainingWork = MaxQueryWork;
	size_t &work = ctx ? ctx->remainingWork : remainingWork;
	if (graph.nodeSize() > work) {
		return luaL_error(s, "Scene script query budget exceeded");
	}
	work -= graph.nodeSize();
	core::Buffer<const SceneGraphNode *> candidates;
	graph.querySpatialNodes(candidates, frame, {math::min(from, to), math::max(from, to)});
	int hit = InvalidNodeId;
	float fraction = 1.0f;
	math::Vec3f normal(0.0f);
	for (const SceneGraphNode *candidate : candidates) {
		const SceneGraphNode &node = *candidate;
		math::Mat4f worldToModel;
		const voxel::RawVolume *volume =
			node.id() == ignore ? nullptr : graph.collisionVolume(node, frame, worldToModel);
		if (!volume) {
			continue;
		}
		const math::Vec3f start(worldToModel * math::Vec4f(from, 1.0f));
		const math::Vec3f end(worldToModel * math::Vec4f(to, 1.0f));
		// The voxel raycast converts model-space coordinates to signed integer cells.
		const math::Vec3f cellLimit((float)(1 << 30));
		if (!math::all(math::lessThan(math::abs(start), cellLimit)) ||
			!math::all(math::lessThan(math::abs(end), cellLimit))) {
			continue;
		}
		bool exhausted = false;
		const auto result =
			voxelutil::raycastWithEndpoints(volume, start, end, [&](const voxel::RawVolume::Sampler &sampler) {
				if (work == 0) {
					exhausted = true;
					return false;
				}
				--work;
				return !voxel::isBlocked(sampler.voxel().getMaterial());
			});
		if (exhausted) {
			candidates.release();
			return luaL_error(s, "Scene script query budget exceeded");
		}
		if (result.isInterrupted() && (result.fract < fraction ||
										   (result.fract == fraction && (hit == InvalidNodeId || node.id() < hit)))) {
			hit = node.id();
			fraction = result.fract;
			normal = math::Vec3f(math::transpose(worldToModel) * math::Vec4f(math::Vec3f(result.normal), 0.0f));
		}
	}
	if (hit == InvalidNodeId) {
		lua_pushnil(s);
		return 1;
	}
	const math::Vec3f point = from + (to - from) * fraction;
	const float normalScale = core_max(math::abs(normal.x), core_max(math::abs(normal.y), math::abs(normal.z)));
	if (normalScale > 0.0f) {
		normal = math::normalize(normal / normalScale);
	}
	lua_pushinteger(s, hit);
	lua_pushnumber(s, fraction);
	lua_pushnumber(s, point.x);
	lua_pushnumber(s, point.y);
	lua_pushnumber(s, point.z);
	lua_pushnumber(s, normal.x);
	lua_pushnumber(s, normal.y);
	lua_pushnumber(s, normal.z);
	return 8;
}

int simulationEnabled(lua_State *s) {
	lua_pushboolean(s, bindingGraph(s).physics().enabled());
	return 1;
}

int physicsTriggerEvents(lua_State *s) {
	const ScriptContext *ctx = activeSceneScript(s);
	if (!ctx || !ctx->fixed) {
		lua_newtable(s);
		return 1;
	}
	const core::DynamicArray<PhysicsTriggerEvent> &events = ctx->graph.physics().triggerEvents();
	spendSceneScriptWork(s, events.size());
	lua_createtable(s, (int)events.size(), 0);
	for (size_t i = 0; i < events.size(); ++i) {
		const PhysicsTriggerEvent &event = events[i];
		lua_createtable(s, 0, 3);
		lua_pushstring(s, event.entered ? "begin" : "end");
		lua_setfield(s, -2, "type");
		lua_pushinteger(s, event.triggerId);
		lua_setfield(s, -2, "trigger");
		lua_pushinteger(s, event.bodyId);
		lua_setfield(s, -2, "body");
		lua_rawseti(s, -2, (lua_Integer)i + 1);
	}
	return 1;
}

int physicsSetting(lua_State *s, const char *key, float (SceneGraphNode::*read)() const, double min, double max) {
	SceneGraphNode &node = getModelNode(s);
	if (!lua_isnoneornil(s, 2)) {
		const double value = luaL_checknumber(s, 2);
		luaL_argcheck(s, value >= min && value <= max, 2, "physics value is out of range");
		if ((float)value != (node.*read)()) {
			setNodePropertyValue(s, node, key, core::string::toString((float)value));
		}
	}
	lua_pushnumber(s, (node.*read)());
	return 1;
}

int detachUnsupported(lua_State *s) {
	const SceneGraphNode &node = getModelNode(s);
	ScriptContext &ctx = context(s);
	if (!node.isModelNode() || node.region().voxels() > MaxEditVoxels) {
		lua_pushnil(s);
		return 1;
	}
	const size_t nodes = ctx.graph.nodeSize();
	spendSceneScriptWork(s, nodes + ((size_t)node.region().voxels() + 7) / 8);
	const auto previous = ctx.changes.find(node.id());
	const bool tracked = previous != ctx.changes.end();
	const int64_t edited = tracked && previous->value.volume.isValid() ? previous->value.volume.voxels() : 0;
	const size_t used = ctx.changes.size() + (tracked ? 0 : 1);
	const size_t available = used < ctx.maxChangedNodes ? ctx.maxChangedNodes - used : 0;
	// Reserve the graph traversal cost for each new node before moving any voxels.
	size_t limit = 0;
	while (limit < available && limit + 1 <= ctx.remainingWork / (nodes + limit + 1)) {
		++limit;
	}
	core::DynamicArray<int> pieces;
	if (!ctx.graph.physics().detachUnsupported(node.id(), pieces, limit, MaxEditVoxels - ctx.editVoxels + edited)) {
		lua_pushnil(s);
		return 1;
	}
	if (!pieces.empty()) {
		ctx.remainingWork -= pieces.size() * (nodes + pieces.size());
		SceneScriptNodeChanges &changes = changesFor(s, node.id());
		changes.volume = node.region();
		changes.wholeVolume = true;
		ctx.editVoxels += node.region().voxels() - edited;
		for (int id : pieces) {
			recordSceneScriptNodeCreation(s, id);
			changesFor(s, id).properties = true;
			ctx.editVoxels += ctx.graph.node(id).region().voxels();
		}
	}
	lua_createtable(s, (int)pieces.size(), 0);
	int index = 1;
	for (int id : pieces) {
		lua_pushinteger(s, id);
		lua_rawseti(s, -2, index++);
	}
	return 1;
}

int physicsBodyType(lua_State *s) {
	SceneGraphNode &node = getModelNode(s);
	if (!lua_isnoneornil(s, 2)) {
		const int type = luaL_checkoption(s, 2, nullptr, PhysicsBodyTypeNames);
		setNodePropertyValue(s, node, PropPhysicsBodyType, PhysicsBodyTypeNames[type]);
	}
	lua_pushstring(s, PhysicsBodyTypeNames[(int)node.physicsBodyType()]);
	return 1;
}

int physicsMass(lua_State *s) {
	return physicsSetting(s, PropPhysicsMass, &SceneGraphNode::physicsMass, KinematicBody::MinMass, KinematicBody::MaxMass);
}

int physicsColliderBounds(lua_State *s) {
	SceneGraphNode &node = getModelNode(s);
	if (lua_gettop(s) == 2 && lua_isnil(s, 2)) {
		setNodePropertyValue(s, node, PropPhysicsColliderBounds, "");
	} else if (lua_gettop(s) != 1) {
		luaL_argcheck(s, lua_gettop(s) == 7, 2, "expected six local bounds coordinates or nil");
		const math::Vec3f mins = checkedPoint(s, 2, "invalid collider minimum");
		const math::Vec3f maxs = checkedPoint(s, 5, "invalid collider maximum");
		luaL_argcheck(s, math::all(math::lessThan(mins, maxs)), 5, "collider size must be positive");
		setNodePropertyValue(s, node, PropPhysicsColliderBounds, SceneGraphNode::encodeColliderBounds({mins, maxs}));
	}
	math::AABB<float> bounds;
	if (!node.physicsColliderBounds(bounds)) {
		lua_pushnil(s);
		return 1;
	}
	for (int axis = 0; axis < 3; ++axis) {
		lua_pushnumber(s, bounds.mins()[axis]);
	}
	for (int axis = 0; axis < 3; ++axis) {
		lua_pushnumber(s, bounds.maxs()[axis]);
	}
	return 6;
}

int physicsColliderShape(lua_State *s) {
	SceneGraphNode &node = getModelNode(s);
	if (!lua_isnoneornil(s, 2)) {
		const int shape = luaL_checkoption(s, 2, nullptr, PhysicsColliderShapeNames);
		setNodePropertyValue(s, node, PropPhysicsColliderShape, PhysicsColliderShapeNames[shape]);
	}
	lua_pushstring(s, PhysicsColliderShapeNames[(int)node.physicsColliderShape()]);
	return 1;
}

int physicsBounciness(lua_State *s) {
	return physicsSetting(s, PropPhysicsBounciness, &SceneGraphNode::physicsBounciness, 0.0, 1.0);
}

int physicsFriction(lua_State *s) {
	return physicsSetting(s, PropPhysicsFriction, &SceneGraphNode::physicsFriction, 0.0, 1.0);
}

int physicsStepUp(lua_State *s) {
	SceneGraphNode &node = getModelNode(s);
	if (!lua_isnoneornil(s, 2)) {
		luaL_checktype(s, 2, LUA_TBOOLEAN);
		const bool enabled = lua_toboolean(s, 2);
		if (enabled != node.physicsStepUp()) {
			setNodePropertyValue(s, node, PropPhysicsStepUp, enabled ? "true" : "false");
		}
	}
	lua_pushboolean(s, node.physicsStepUp());
	return 1;
}

int physicsBitSetting(lua_State *s, const char *key, uint16_t (SceneGraphNode::*read)() const) {
	SceneGraphNode &node = getModelNode(s);
	if (!lua_isnoneornil(s, 2)) {
		const int value = checkedInt(s, 2, 0, UINT16_MAX);
		if (value != (node.*read)()) {
			setNodePropertyValue(s, node, key, core::string::toString(value));
		}
	}
	lua_pushinteger(s, (node.*read)());
	return 1;
}

int physicsCollisionGroup(lua_State *s) {
	return physicsBitSetting(s, PropPhysicsCollisionGroup, &SceneGraphNode::physicsCollisionGroup);
}

int physicsCollisionLayers(lua_State *s) {
	return physicsBitSetting(s, PropPhysicsCollisionLayers, &SceneGraphNode::physicsCollisionLayers);
}

int physicsCollisionMask(lua_State *s) {
	return physicsBitSetting(s, PropPhysicsCollisionMask, &SceneGraphNode::physicsCollisionMask);
}

int applyImpulse(lua_State *s) {
	const SceneGraphNode &node = getModelNode(s);
	math::Vec3f impulse;
	for (int axis = 0; axis < 3; ++axis) {
		impulse[axis] = (float)luaL_checknumber(s, axis + 2);
	}
	if (!bindingGraph(s).physics().applyImpulse(node.id(), impulse)) {
		return luaL_error(s, "Expected an active physics body and impulse components within [-128, 128]");
	}
	return 0;
}

int resetPhysicsBody(lua_State *s) {
	const SceneGraphNode &node = getModelNode(s);
	const math::Vec3f position = clua_tovec<math::Vec3f>(s, 2);
	const bool hasOrientation = !lua_isnoneornil(s, 3);
	const math::Quatf orientation = hasOrientation ? checkedOrientation(s, 3) : math::Quatf::identity();
	const math::Vec3f velocity = lua_isnoneornil(s, 4) ? math::Vec3f(0.0f) : clua_tovec<math::Vec3f>(s, 4);
	const math::Vec3f angularVelocity = lua_isnoneornil(s, 5) ? math::Vec3f(0.0f) : clua_tovec<math::Vec3f>(s, 5);
	lua_pushboolean(s, bindingGraph(s).physics().resetBody(node.id(), position, hasOrientation ? &orientation : nullptr,
														  velocity, angularVelocity));
	return 1;
}

int physicsState(lua_State *s) {
	const SceneGraphNode &node = getModelNode(s);
	const KinematicBody *body = bindingGraph(s).physics().body(node.id());
	if (!body) {
		lua_pushnil(s);
		return 1;
	}
	const math::Vec3f origin = body->modelOrigin();
	lua_pushnumber(s, origin.x);
	lua_pushnumber(s, origin.y);
	lua_pushnumber(s, origin.z);
	lua_pushnumber(s, body->velocity.x);
	lua_pushnumber(s, body->velocity.y);
	lua_pushnumber(s, body->velocity.z);
	lua_pushboolean(s, body->isGrounded());
	return 7;
}

int physicsRotation(lua_State *s) {
	const SceneGraphNode &node = getModelNode(s);
	const KinematicBody *body = bindingGraph(s).physics().body(node.id());
	if (!body) {
		lua_pushnil(s);
		return 1;
	}
	clua_push(s, body->rotation);
	clua_push(s, body->angularVelocity);
	return 2;
}

int physicsContacts(lua_State *s) {
	const SceneGraphNode &node = getModelNode(s);
	const KinematicBody *body = bindingGraph(s).physics().body(node.id());
	if (!body) {
		lua_pushnil(s);
		return 1;
	}
	lua_pushboolean(s, body->collidedX);
	lua_pushboolean(s, body->collidedY);
	lua_pushboolean(s, body->collidedZ);
	lua_pushboolean(s, body->exchangedImpulse);
	return 4;
}

int physicsTrajectory(lua_State *s) {
	const SceneGraphNode &node = getModelNode(s);
	const math::Vec3f impulse = checkedPoint(s, 2, "impulse is out of range");
	luaL_argcheck(s, math::all(math::lessThanEqual(math::abs(impulse), math::Vec3f(KinematicBody::MaxSpeed))),
				  2, "impulse components must be in [-128, 128]");
	const int steps = checkedInt(s, 5, 1, 180);
	ScriptContext *ctx = activeSceneScript(s);
	size_t remainingWork = MaxQueryWork;
	core::DynamicArray<math::Vec3f> points;
	if (!bindingGraph(s).physics().traceImpulse(node.id(), bindingFrame(s), impulse, steps, points,
											   ctx ? ctx->remainingWork : remainingWork)) {
		lua_pushnil(s);
		return 1;
	}
	lua_createtable(s, (int)points.size(), 0);
	for (size_t i = 0; i < points.size(); ++i) {
		clua_pushvec(s, points[i]);
		lua_rawseti(s, -2, (lua_Integer)i + 1);
	}
	return 1;
}

math::Vec3i position(lua_State *s) {
	return {checkedInt(s, 2, INT_MIN, INT_MAX), checkedInt(s, 3, INT_MIN, INT_MAX),
			checkedInt(s, 4, INT_MIN, INT_MAX)};
}

bool traceVolume(lua_State *s, const voxel::RawVolume *volume, const math::Vec3f &from, const math::Vec3f &to,
				 math::Vec3i *hit) {
	ScriptContext &ctx = context(s);
	bool exhausted = false;
	const voxelutil::RaycastResult result =
		voxelutil::raycastWithEndpoints(volume, from, to, [&](const voxel::RawVolume::Sampler &sampler) {
			exhausted = !ctx.spendWork();
			const bool blocked = voxel::isBlocked(sampler.voxel().getMaterial());
			if (blocked && hit) {
				*hit = sampler.position();
			}
			return !exhausted && !blocked;
		});
	if (exhausted) {
		luaL_error(s, "Scene script query budget exceeded");
	}
	return result.isInterrupted();
}

int volumeTrace(lua_State *s) {
	const voxel::RawVolume *volume = getModelNode(s, luaVoxel_metascenescriptvolume()).volume();
	const math::Vec3f from = checkedPoint(s, 2, "ray coordinate is out of range");
	const math::Vec3f to = checkedPoint(s, 5, "ray coordinate is out of range");
	spendSceneScriptWork(s, 1);
	math::Vec3i hit(0);
	if (!traceVolume(s, volume, from, to, &hit)) {
		lua_pushnil(s);
		return 1;
	}
	return clua_pushvec(s, hit);
}

int volumeVisibilityMask(lua_State *s) {
	const voxel::RawVolume *volume = getModelNode(s, luaVoxel_metascenescriptvolume()).volume();
	const math::Vec3f from = checkedPoint(s, 2, "ray coordinate is out of range");
	const int coords = lua_gettop(s) - 4;
	constexpr int maxTargets = sizeof(lua_Integer) * 8 - 1;
	luaL_argcheck(s, coords > 0 && coords % 3 == 0 && coords <= maxTargets * 3, 5,
				  "expected target XYZ triples within mask capacity");
	const int count = coords / 3;
	spendSceneScriptWork(s, count);
	lua_Integer visible = 0;
	for (int i = 0; i < count; ++i) {
		const math::Vec3f to = checkedPoint(s, 5 + i * 3, "ray coordinate is out of range");
		if (!traceVolume(s, volume, from, to, nullptr)) {
			visible |= (lua_Integer)1 << i;
		}
	}
	lua_pushinteger(s, visible);
	return 1;
}

math::Vec3i walkCell(lua_State *s, int arg) {
	luaL_checktype(s, arg, LUA_TTABLE);
	math::Vec3i cell;
	for (int axis = 0; axis < 3; ++axis) {
		lua_getfield(s, arg, VEC_MEMBERS[axis]);
		cell[axis] = checkedInt(s, -1, -CoordinateLimit, CoordinateLimit);
		lua_pop(s, 1);
	}
	return cell;
}

int pushWalkPath(lua_State *s) {
	const core::List<math::Vec3i> &path = *(const core::List<math::Vec3i> *)lua_touserdata(s, 1);
	lua_createtable(s, (int)path.size(), 0);
	int i = 0;
	for (const math::Vec3i &point : path) {
		clua_pushvec(s, point);
		lua_rawseti(s, -2, ++i);
	}
	return 1;
}

int volumeWalkPath(lua_State *s) {
	const math::Vec3i start = walkCell(s, 2);
	const math::Vec3i end = walkCell(s, 3);
	const int height = checkedInt(s, 4, 1, 8);
	const int radius = checkedInt(s, 5, 0, 3);
	luaL_checktype(s, 6, LUA_TTABLE);
	const size_t count = lua_rawlen(s, 6);
	const int budget = lua_isnoneornil(s, 7) ? -1 : checkedInt(s, 7, 0, UINT16_MAX);
	const bool geometric = budget < 0 && lua_isnoneornil(s, 8);
	const int stepCost = lua_isnoneornil(s, 8) ? 1 : checkedInt(s, 8, 1, UINT8_MAX);
	const bool limited = !lua_isnoneornil(s, 9);
	size_t work = limited ? (size_t)checkedInt(s, 9, 1, MaxQueryWork) : MaxQueryWork;
	math::Vec3i occupied[128];
	luaL_argcheck(s, count <= lengthof(occupied), 6, "too many occupied cells");
	for (size_t i = 0; i < count; ++i) {
		lua_rawgeti(s, 6, i + 1);
		occupied[i] = walkCell(s, -1);
		lua_pop(s, 1);
	}
	const voxel::RawVolume *volume = getModelNode(s, luaVoxel_metascenescriptvolume()).volume();
	ScriptContext &ctx = context(s);
	spendSceneScriptWork(s, 64);
	bool exhausted = false;
	const int side = 2 * radius + 1;
	const voxel::Region &region = volume->region();
	const auto fits = [&](const voxel::RawVolume *v, const math::Vec3i &p) {
		if (!region.containsPoint(p - math::Vec3i(radius, 1, radius)) ||
			!region.containsPoint(p + math::Vec3i(radius, height - 1, radius))) {
			return false;
		}
		for (size_t i = 0; i < count; ++i) {
			const math::Vec3i &cell = occupied[i];
			if (cell.y == p.y && cell.x >= p.x - radius && cell.x <= p.x + radius &&
				cell.z >= p.z - radius && cell.z <= p.z + radius) {
				return false;
			}
		}
		for (int x = p.x - radius; x <= p.x + radius; ++x) {
			for (int z = p.z - radius; z <= p.z + radius; ++z) {
				if (!voxel::isBlocked(v->voxel(x, p.y - 1, z).getMaterial())) {
					return false;
				}
				for (int y = p.y; y < p.y + height; ++y) {
					if (voxel::isBlocked(v->voxel(x, y, z).getMaterial())) {
						return false;
					}
				}
			}
		}
		return true;
	};
	{
		// Adjacent steps and diagonal corner checks can share footprint tests within this search.
		core::DynamicMap<math::Vec3i, bool, 257, math::Vec3iHash> clearance;
		const auto passable = [&](const voxel::RawVolume *v, const math::Vec3i &p) {
			bool valid = false;
			const bool cached = radius > 0 && clearance.get(p, valid);
			const size_t cost = cached ? 1 : side * side;
			if (exhausted || cost > work || !ctx.spendWork(cost)) {
				exhausted = true;
				return false;
			}
			work -= cost;
			if (!cached) {
				valid = fits(v, p);
				if (radius > 0) {
					clearance.put(p, valid);
				}
			}
			return valid;
		};
		constexpr int maxNodes = 2048;
		core::List<math::Vec3i> path(maxNodes);
		voxelutil::AStarPathfinderParams<voxel::RawVolume> params(volume, start, end, &path, passable, 1.0f, maxNodes,
																  voxel::Connectivity::EighteenConnected);
		params.maxCost = (float)budget;
		params.distance = [geometric, stepCost](const math::Vec3i &a, const math::Vec3i &b) {
			if (geometric) {
				return math::length(math::Vec3f(a - b));
			}
			const int dx = math::abs(a.x - b.x);
			const int dz = math::abs(a.z - b.z);
			const int horizontal = math::max(dx, dz) * stepCost + math::min(dx, dz);
			return (float)math::max(horizontal, math::abs(a.y - b.y) * stepCost);
		};
		params.isStepValid = [&](const math::Vec3i &a, const math::Vec3i &b) {
			if (exhausted || (a.x == b.x && a.z == b.z)) {
				return false;
			}
			if (a.x != b.x && a.z != b.z) {
				// Both intermediate footprints must fit to clear the corner.
				return passable(volume, {a.x, a.y, b.z}) && passable(volume, {b.x, a.y, a.z});
			}
			if (a.y == b.y) {
				return true;
			}
			const math::Vec3i &lower = a.y < b.y ? a : b;
			return radius == 0 && !voxel::isBlocked(volume->voxel(lower.x, lower.y + height, lower.z).getMaterial());
		};
		if (passable(volume, start) && passable(volume, end) && voxelutil::AStarPathfinder(params).execute() &&
			!exhausted) {
			// Release the native path even if creating the Lua result runs out of memory.
			lua_pushcfunction(s, pushWalkPath);
			lua_pushlightuserdata(s, &path);
			if (lua_pcall(s, 1, 1, 0) == LUA_OK) {
				return 1;
			}
		} else if (!exhausted || limited) {
			lua_pushnil(s);
			return 1;
		}
	}
	return exhausted ? luaL_error(s, "Scene script query budget exceeded") : lua_error(s);
}

int volumeVoxel(lua_State *s) {
	const auto &voxel = getModelNode(s, luaVoxel_metascenescriptvolume()).volume()->voxel(position(s));
	lua_pushinteger(s, voxel::isAir(voxel.getMaterial()) ? -1 : voxel.getColor());
	return 1;
}

int setVolumeVoxel(lua_State *s) {
	SceneGraphNode &node = getModelNode(s, luaVoxel_metascenescriptvolume());
	const math::Vec3i pos = position(s);
	const int color = lua_isnoneornil(s, 5) ? 1 : luaVoxel_checkColor(s, 5, -1);
	const int normal = lua_isnoneornil(s, 6) ? NO_NORMAL : checkedInt(s, 6, 0, UINT8_MAX);
	voxel::RawVolume &volume = *node.volume();
	const voxel::Voxel voxel = color < 0 ? voxel::Voxel() : voxel::createVoxel(node.palette(), color, normal);
	if (!volume.region().containsPoint(pos) || volume.voxel(pos) == voxel) {
		lua_pushboolean(s, false);
		return 1;
	}

	ScriptContext &ctx = context(s);
	auto &changes = changesFor(s, node.id());
	const int64_t previous = changes.volume.isValid() ? changes.volume.voxels() : 0;
	voxel::Region region(pos, pos);
	if (previous > 0) {
		region.accumulate(changes.volume);
	}
	if (region.voxels() > MaxEditVoxels - (ctx.editVoxels - previous)) {
		return luaL_error(s, "Scene script voxel edits span too large a region in one update");
	}
	const bool changed = volume.setVoxel(pos, voxel);
	if (changed) {
		ctx.editVoxels += region.voxels() - previous;
		changes.volume = region;
		// Preserve the bounds for script limits and mesh extraction, but report sparse writes separately.
		if (!changes.wholeVolume) {
			constexpr int width = SceneScriptNodeChanges::TileSize;
			const math::Vec3i lower = volume.region().getLowerCorner();
			const math::Vec3i tile = (pos - lower) / width;
			const math::Vec3i dims = (volume.region().getDimensionsInVoxels() + (width - 1)) / width;
			const size_t index = ((size_t)tile.z * dims.y + tile.y) * dims.x + tile.x;
			if (!changes.pendingTiles.bits()) {
				changes.pendingTiles = core::DynamicBitSet((size_t)dims.x * dims.y * dims.z);
			}
			if (!changes.pendingTiles[index]) {
				changes.pendingTiles.set(index, true);
				changes.editedTiles.push_back(lower + tile * width);
			}
		}
	}
	lua_pushboolean(s, changed);
	return 1;
}

int paletteRGBA(lua_State *s) {
	const auto &palette = getModelNode(s, luaVoxel_metascenescriptpalette()).palette();
	const int index = luaVoxel_checkColor(s, 2);
	const color::RGBA color = palette.color(index);
	lua_pushinteger(s, color.r);
	lua_pushinteger(s, color.g);
	lua_pushinteger(s, color.b);
	lua_pushinteger(s, color.a);
	return 4;
}

int setPaletteColor(lua_State *s) {
	SceneGraphNode &node = getModelNode(s, luaVoxel_metascenescriptpalette());
	const int index = luaVoxel_checkColor(s, 2);
	const color::RGBA color = checkedPaletteColor(s);
	const bool changed = paletteColorChanged(node.palette(), index, color);
	if (changed) {
		changesFor(s, node.id()).palette = true;
		if (node.palette().isBuiltIn()) {
			node.palette().setName(node.palette().name() + " (edited)");
		}
		node.palette().setColor(index, color);
	}
	lua_pushboolean(s, changed);
	return 1;
}

const char *dataName(lua_State *s, int arg = 1) {
	size_t length;
	const char *name = luaL_checklstring(s, arg, &length);
	luaL_argcheck(s, length > 0 && length <= 255 && core::string::len(name) == length, arg, "invalid Data node name");
	return name;
}

const SceneGraphNodeData *namedData(lua_State *s, const char *name, bool *ambiguous = nullptr) {
	const SceneGraph &graph = bindingGraph(s);
	ScriptContext *ctx = activeSceneScript(s);
	if (!ctx) {
		return graph.rootDataNode(name, ambiguous);
	}
	if (!ctx->queriedRootData) {
		spendSceneScriptWork(s, graph.root().children().size());
		ctx->queriedRootData = true;
	}
	spendSceneScriptWork(s, 1);
	return graph.rootDataNode(name, ambiguous);
}

int registerCatalog(lua_State *s) {
	const SceneGraphNodeData *node = namedData(s, dataName(s));
	if (!node || !node->blobData() || node->blobData()->empty()) {
		lua_pushboolean(s, false);
		return 1;
	}
	const SceneGraphNodeBlobData &blob = node->blobData();
	spendSceneScriptWork(s, (blob->size() + 63) / 64);
	io::MemoryReadStream stream(blob->data(), blob->size());
	core::ScopedPtr<app::Dictionary> dictionary(new app::Dictionary());
	const bool parsed = app::POParser::parse(node->name(), stream, *dictionary);
	if (parsed) {
		dictionary->setLogMissingTranslations(false);
		context(s).dictionary = dictionary.release();
	}
	lua_pushboolean(s, parsed);
	return 1;
}

int registerCatalog_jsonhelp(lua_State *s) {
	lua_pushliteral(s, R"({
		"name": "register",
		"summary": "Load a supplemental gettext PO catalog from an embedded Data node. Replaces only the current scene catalog on success.",
		"parameters": [{"name": "name", "type": "string", "description": "Unique Data node name."}],
		"returns": [{"type": "boolean", "description": "True if the catalog was loaded."}]
	})");
	return 1;
}

const char *translationKey(lua_State *s, int arg) {
	size_t length;
	const char *msgid = luaL_checklstring(s, arg, &length);
	luaL_argcheck(s, length <= 4096 && core::string::len(msgid) == length, arg, "invalid translation key");
	spendSceneScriptWork(s, 1 + length / 64);
	return msgid;
}

int translateMessage(lua_State *s, const char *ctxt, const char *msgid) {
	const app::Dictionary *dict = context(s).dictionary;
	const char *text = msgid;
	if (dict) {
		text = ctxt ? dict->translateCtxt(ctxt, msgid) : dict->translate(msgid);
	}
	if (text == msgid) {
		const app::App *application = app::App::getInstance();
		text = ctxt ? application->translateCtxt(ctxt, msgid) : application->translate(msgid);
	}
	lua_pushstring(s, text);
	return 1;
}

int translate(lua_State *s) {
	return translateMessage(s, nullptr, translationKey(s, 1));
}

int translate_jsonhelp(lua_State *s) {
	lua_pushliteral(s, R"({
		"name": "translate",
		"summary": "Look up a message in the scene catalog, then the application catalog.",
		"parameters": [{"name": "msgid", "type": "string", "description": "Source message."}],
		"returns": [{"type": "string", "description": "Translation or original message."}]
	})");
	return 1;
}

int translateCtxt(lua_State *s) {
	return translateMessage(s, translationKey(s, 1), translationKey(s, 2));
}

int translateCtxt_jsonhelp(lua_State *s) {
	lua_pushliteral(s, R"({
		"name": "translateCtxt",
		"summary": "Look up a message with gettext context.",
		"parameters": [
			{"name": "context", "type": "string", "description": "Translation context."},
			{"name": "msgid", "type": "string", "description": "Source message."}
		],
		"returns": [{"type": "string", "description": "Translation or original message."}]
	})");
	return 1;
}

int embeddedData(lua_State *s) {
	const SceneGraphNodeData *node = namedData(s, dataName(s));
	if (!node) {
		lua_pushnil(s);
		return 1;
	}
	const auto &blob = node->blobData();
	const size_t size = blob ? blob->size() : 0;
	spendSceneScriptWork(s, (size + 63) / 64);
	const auto &properties = node->properties();
	const auto entry = properties.find(scenegraph::PropMimetype);
	const core::String &mime = entry != properties.end() ? entry->value : core::String::Empty;
	lua_pushlstring(s, size > 0 ? (const char *)blob->data() : "", size);
	lua_pushlstring(s, mime.c_str(), mime.size());
	return 2;
}

int embeddedModule(lua_State *s) {
	const char *name = dataName(s);
	// A false cache entry guards against cyclic imports during module initialization.
	luaL_getsubtable(s, LUA_REGISTRYINDEX, SceneModulesRegistryKey);
	lua_getfield(s, -1, name);
	if (lua_istable(s, -1)) {
		return 1;
	}
	if (!lua_isnil(s, -1)) {
		return luaL_error(s, "Cyclic scene module dependency: %s", name);
	}
	lua_pop(s, 1);
	bool ambiguous;
	const SceneGraphNodeData *node = namedData(s, name, &ambiguous);
	const ScriptContext *ctx = activeSceneScript(s);
	const char *source = nullptr;
	size_t length = 0;
	bool tree = false;
	if (node && node->isSceneScriptModule()) {
		source = (const char *)node->blobData()->data();
		length = node->blobData()->size();
	} else if (ctx && !node && !ambiguous) {
		source = sceneAIModule(name, length);
		tree = strcmp(name, "ai.tree") == 0;
	}
	if (!source) {
		return luaL_error(s, "No unique Lua scene module named '%s'", name);
	}
	// A script can change Data node roles and MIME types before the next tick.
	if (ctx && !ctx->runtime.scriptEnabled(ctx->graph)) {
		return luaL_error(s, "Scene module requires approval");
	}
	spendSceneScriptWork(s, (length + 63) / 64);
	lua_pushboolean(s, false);
	lua_setfield(s, -2, name);
	if (luaL_loadbufferx(s, source, length, name, "t") != LUA_OK) {
		return lua_error(s);
	}
	if (tree) {
		lua_newtable(s);
		lua_newtable(s);
		lua_pushliteral(s, "v");
		lua_setfield(s, -2, "__mode");
		lua_setmetatable(s, -2);
		const char *debugSource = sceneAIDebugger(length);
		if (luaL_loadbufferx(s, debugSource, length, "ai.debug", "t") != LUA_OK) {
			return lua_error(s);
		}
		lua_pushcfunction(s, [](lua_State *state) {
			lua_pushstring(state, core::UUID::generate().str().c_str());
			return 1;
		});
		lua_call(s, 3, 2);
		lua_setfield(s, LUA_REGISTRYINDEX, AIDebugRegistryKey);
	} else {
		lua_call(s, 0, 1);
	}
	if (!lua_istable(s, -1)) {
		return luaL_error(s, "Scene module '%s' must return a table", name);
	}
	lua_pushvalue(s, -1);
	lua_setfield(s, -3, name);
	return 1;
}

int inputDown(lua_State *s) {
	luaL_checktype(s, 1, LUA_TNUMBER);
	const lua_Integer key = luaL_checkinteger(s, 1);
	const SceneScriptInput *input = context(s).input;
	lua_pushboolean(s, input && key > 0 && key <= UINT32_MAX && input->keys.has((uint32_t)key));
	return 1;
}

int inputModifiers(lua_State *s) {
	const SceneScriptInput *input = context(s).input;
	lua_pushinteger(s, input ? input->modifiers : 0);
	return 1;
}

int inputHasKeyboard(lua_State *s) {
	const SceneScriptInput *input = context(s).input;
	lua_pushboolean(s, input && input->hasKeyboard);
	return 1;
}

int inputHasMouse(lua_State *s) {
	const SceneScriptInput *input = context(s).input;
	lua_pushboolean(s, input && input->hasMouse);
	return 1;
}

int inputHasTouch(lua_State *s) {
	const SceneScriptInput *input = context(s).input;
	lua_pushboolean(s, input && input->hasTouch);
	return 1;
}

int inputTouchMode(lua_State *s) {
	const SceneScriptInput *input = context(s).input;
	lua_pushboolean(s, input && input->touchMode);
	return 1;
}

int inputPan(lua_State *s) {
	const SceneScriptInput *input = context(s).input;
	clua_push(s, input && !context(s).fixed ? input->gesture.pan : math::Vec2f(0.0f));
	return 1;
}

int inputPinch(lua_State *s) {
	const SceneScriptInput *input = context(s).input;
	lua_pushnumber(s, input && !context(s).fixed ? input->gesture.pinch : 1.0f);
	return 1;
}

int inputRotation(lua_State *s) {
	const SceneScriptInput *input = context(s).input;
	lua_pushnumber(s, input && !context(s).fixed ? input->gesture.rotation : 0.0f);
	return 1;
}

int inputTouch(lua_State *s) {
	const lua_Integer slot = luaL_checkinteger(s, 1);
	luaL_argcheck(s, slot >= 1 && slot <= SceneScriptInput::MaxTouches, 1, "expected touch slot 1 to 4");
	const SceneScriptInput *input = context(s).input;
	if (!input || context(s).fixed) {
		return 0;
	}
	const SceneScriptInput::Touch &touch = input->touches[slot - 1];
	if (!touch.down && !touch.released) {
		return 0;
	}
	clua_push(s, touch.position);
	clua_push(s, touch.origin);
	lua_pushboolean(s, touch.down);
	return 3;
}

int inputMouseLook(lua_State *s) {
	ScriptContext &ctx = context(s);
	ctx.hud.mouseLook = true;
	const SceneScriptInput *input = ctx.input;
	const bool locked = input && input->mouseLocked;
	lua_pushnumber(s, locked ? input->mouseDelta.x : 0);
	lua_pushnumber(s, locked ? input->mouseDelta.y : 0);
	lua_pushboolean(s, locked);
	return 3;
}

int inputMouseWheel(lua_State *s) {
	const ScriptContext &ctx = context(s);
	const SceneScriptInput *input = ctx.input;
	lua_pushnumber(s, input ? (ctx.fixed ? input->fixedMouseWheel : input->mouseWheel) : 0.0f);
	return 1;
}

int inputMousePosition(lua_State *s) {
	const SceneScriptInput *input = context(s).input;
	if (!input || !input->mouseInViewport) {
		lua_pushnil(s);
		return 1;
	}
	return clua_push(s, input->mousePosition);
}

int inputViewportRay(lua_State *s) {
	const SceneScriptInput *input = context(s).input;
	if (!input || !input->hasViewportRay) {
		lua_pushnil(s);
		lua_pushnil(s);
		return 2;
	}
	clua_push(s, input->viewportRay.origin);
	clua_push(s, input->viewportRay.direction);
	return 2;
}

int inputViewportRay_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "viewportRay",
		"summary": "Read the world-space ray through the mouse position in the focused scene viewport.",
		"parameters": [],
		"returns": [
			{"type": "g_vec3", "description": "World-space ray origin, or nil when the ray is unavailable."},
			{"type": "g_vec3", "description": "World-space ray direction, or nil when the ray is unavailable."}
		]})");
	return 1;
}

int inputMouseButton(lua_State *s, uint32_t SceneScriptInput::*buttons) {
	luaL_checktype(s, 1, LUA_TNUMBER);
	const lua_Integer button = luaL_checkinteger(s, 1);
	const SceneScriptInput *input = context(s).input;
	const bool active = input && button > 0 && button <= 32 && (input->*buttons & SDL_BUTTON_MASK(button)) != 0;
	lua_pushboolean(s, active);
	return 1;
}

int inputMouseDown(lua_State *s) {
	return inputMouseButton(s, &SceneScriptInput::mouseButtons);
}

int inputMousePressed(lua_State *s) {
	return inputMouseButton(s,
							context(s).fixed ? &SceneScriptInput::fixedMousePressed : &SceneScriptInput::mousePressed);
}

int inputMouseReleased(lua_State *s) {
	return inputMouseButton(s, context(s).fixed ? &SceneScriptInput::fixedMouseReleased
												: &SceneScriptInput::mouseReleased);
}

int inputPan_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "pan",
		"summary": "Read two-finger movement in tick.",
		"parameters": [],
		"returns": [
			{"type": "g_vec2", "description": "Center displacement in UI pixels."}
		]})");
	return 1;
}

int inputPinch_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "pinch",
		"summary": "Read two-finger scaling in tick.",
		"parameters": [],
		"returns": [
			{"type": "number", "description": "Span ratio, 1 when unchanged."}
		]})");
	return 1;
}

int inputRotation_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "rotation",
		"summary": "Read two-finger rotation in tick.",
		"parameters": [],
		"returns": [
			{"type": "number", "description": "Clockwise angle in radians, 0 when unchanged."}
		]})");
	return 1;
}

int inputTouch_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "touch",
		"summary": "Read a finger independently of mouse emulation and camera gestures in tick. The first contact must start in the viewport.",
		"parameters": [
			{"name": "slot", "type": "integer", "description": "1 to 4. A finger keeps its slot until lifted."}
		],
		"returns": [
			{"type": "g_vec2", "description": "Position in UI pixels relative to the viewport, or nil when inactive."},
			{"type": "g_vec2", "description": "Position where the finger first touched the screen."},
			{"type": "boolean", "description": "True while held, false for one tick on release."}
		]})");
	return 1;
}

int inputHasKeyboard_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "hasKeyboard",
		"summary": "Check for a hardware keyboard. On touch browsers this may require a key press outside a text field.",
		"parameters": [],
		"returns": [
			{"type": "boolean", "description": "True when detected by the player."}
		]})");
	return 1;
}

int inputHasMouse_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "hasMouse",
		"summary": "Check for a mouse or trackpad. Browsers report fine pointers.",
		"parameters": [],
		"returns": [
			{"type": "boolean", "description": "True when detected by the player."}
		]})");
	return 1;
}

int inputHasTouch_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "hasTouch",
		"summary": "Check for a touch screen, independently of the current control mode.",
		"parameters": [],
		"returns": [
			{"type": "boolean", "description": "True when detected by the player."}
		]})");
	return 1;
}

int inputTouchMode_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "touchMode",
		"summary": "Check whether the player is using touch controls.",
		"parameters": [],
		"returns": [
			{"type": "boolean", "description": "True after a touch in the viewport until a mouse button or key is pressed."}
		]})");
	return 1;
}

int inputMouseLook_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "mouseLook",
		"summary": "Request relative mouse mode for this frame. Call once per tick during gameplay and omit in menus to release the pointer. Browsers may require a click.",
		"parameters": [],
		"returns": [
			{"type": "number", "description": "Horizontal movement this frame, positive to the right."},
			{"type": "number", "description": "Vertical movement this frame, positive down."},
			{"type": "boolean", "description": "Whether the player has captured the mouse."}
		]})");
	return 1;
}

int inputMouseWheel_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "mouseWheel",
		"summary": "Read vertical scrolling over the viewport, including while the mouse is captured. Fixed steps receive accumulated scrolling once.",
		"parameters": [],
		"returns": [
			{"type": "number", "description": "Wheel delta, positive up and negative down. May be fractional."}
		]})");
	return 1;
}

int inputMousePosition_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "mousePosition",
		"summary": "Read the mouse position in viewport coordinates with the origin at the top left.",
		"parameters": [],
		"returns": [
			{"type": "g_vec2", "description": "Mouse position in UI pixels, or nil outside the focused scene viewport."}
		]})");
	return 1;
}

int inputMouseDown_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "mouseDown",
		"summary": "Check whether a mouse button pressed in the scene viewport is still held.",
		"parameters": [
			{"name": "button", "type": "integer", "description": "Mouse button ID from g_input.MOUSE."}
		],
		"returns": [
			{"type": "boolean", "description": "True while the button is held, including during a drag outside the viewport."}
		]})");
	return 1;
}

int inputMousePressed_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "mousePressed",
		"summary": "Check for a mouse press in the scene viewport since the last call to this callback.",
		"parameters": [
			{"name": "button", "type": "integer", "description": "Mouse button ID from g_input.MOUSE."}
		],
		"returns": [
			{"type": "boolean", "description": "True once each for tick and fixedTick after a press."}
		]})");
	return 1;
}

int inputMouseReleased_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "mouseReleased",
		"summary": "Check for the release of a mouse button that was pressed in the scene viewport.",
		"parameters": [
			{"name": "button", "type": "integer", "description": "Mouse button ID from g_input.MOUSE."}
		],
		"returns": [
			{"type": "boolean", "description": "True once each for tick and fixedTick after a release, even if the pointer left the viewport."}
		]})");
	return 1;
}

int inputDown_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "down",
		"summary": "Check whether a layout-dependent keycode from g_input.KEY is held for this callback. Without scene input, all keys read as up.",
		"parameters": [
			{"name": "key", "type": "integer", "description": "Keyboard keycode."}
		],
		"returns": [
			{"type": "boolean", "description": "True while the key is held."}
		]})");
	return 1;
}

int inputModifiers_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "modifiers",
		"summary": "Read the held keyboard modifiers for this callback. Without scene input, the mask is zero.",
		"parameters": [],
		"returns": [
			{"type": "integer", "description": "Bitmask to test against g_input.MOD constants, such as SHIFT, CTRL or RSHIFT."}
		]})");
	return 1;
}

int getById_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "get",
		"summary": "Get a scene node by ID, or use the active node when the ID is omitted.",
		"parameters": [
			{"name": "id", "type": "integer", "description": "Scene node ID.", "optional": true}
		],
		"returns": [
			{"type": "node", "description": "Matching node, or nil."}
		]})");
	return 1;
}

int getByName_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "getByName",
		"summary": "Find a scene node by name.",
		"parameters": [
			{"name": "name", "type": "string", "description": "Exact node name."}
		],
		"returns": [
			{"type": "node", "description": "Matching node, or nil."}
		]})");
	return 1;
}

int getByUUID_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "getByUUID",
		"summary": "Find a scene node by UUID.",
		"parameters": [
			{"name": "uuid", "type": "string", "description": "Node UUID."}
		],
		"returns": [
			{"type": "node", "description": "Matching node, or nil."}
		]})");
	return 1;
}

int nodeIds_jsonhelp(lua_State *s) {
	lua_pushliteral(s, R"({
		"name": "nodeIds",
		"summary": "List scene nodes excluding the root and embedded data.",
		"parameters": [],
		"returns": [
			{"type": "table", "description": "Array of numeric node IDs."}
		]})");
	return 1;
}

int modelIds_jsonhelp(lua_State *s) {
	lua_pushliteral(s, R"({
		"name": "modelIds",
		"summary": "List models, optionally including model references.",
		"parameters": [
			{"name": "includeReferences", "type": "boolean", "description": "Include references (default false).", "optional": true}
		],
		"returns": [
			{"type": "table", "description": "Array of numeric node IDs."}
		]})");
	return 1;
}

int embeddedData_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "data",
		"summary": "Read a uniquely named embedded Data node.",
		"parameters": [
			{"name": "name", "type": "string", "description": "Data node name."}
		],
		"returns": [
			{"type": "string", "description": "Embedded bytes, or nil."},
			{"type": "string", "description": "MIME type on success."}
		]})");
	return 1;
}

int embeddedModule_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "module",
		"summary": "Load a uniquely named embedded Lua module. Scene scripts can also load built-in ai.* modules for behaviour trees. See SceneAI.md.",
		"parameters": [
			{"name": "name", "type": "string", "description": "Scene module name."}
		],
		"returns": [
			{"type": "table", "description": "Module exports."}
		]})");
	return 1;
}

int simulationEnabled_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "simulationEnabled",
		"summary": "Check whether scene simulation is enabled.",
		"parameters": [],
		"returns": [
			{"type": "boolean", "description": "Current simulation mode."}
		]})");
	return 1;
}

int queryAABB_jsonhelp(lua_State *s) {
	lua_pushliteral(s, R"({
		"name": "queryAABB",
		"summary": "Find visible models and references whose world-space bounding boxes touch or overlap a box. Empty voxels are included.",
		"parameters": [
			{"name": "minX", "type": "number", "description": "Minimum X."},
			{"name": "minY", "type": "number", "description": "Minimum Y."},
			{"name": "minZ", "type": "number", "description": "Minimum Z."},
			{"name": "maxX", "type": "number", "description": "Maximum X."},
			{"name": "maxY", "type": "number", "description": "Maximum Y."},
			{"name": "maxZ", "type": "number", "description": "Maximum Z."}
		],
		"returns": [{"type": "table", "description": "Array of node IDs in unspecified order."}]})");
	return 1;
}

int querySphere_jsonhelp(lua_State *s) {
	lua_pushliteral(s, R"({
		"name": "querySphere",
		"summary": "Find visible models and references whose world-space bounding boxes touch or overlap a sphere. Empty voxels are included.",
		"parameters": [
			{"name": "x", "type": "number", "description": "Center X."},
			{"name": "y", "type": "number", "description": "Center Y."},
			{"name": "z", "type": "number", "description": "Center Z."},
			{"name": "radius", "type": "number", "description": "Radius from 0 to 1048576."}
		],
		"returns": [{"type": "table", "description": "Array of node IDs in unspecified order."}]})");
	return 1;
}

int raycast_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "raycast",
		"summary": "Find the nearest solid voxel on a world-space segment. Coordinates are bounded to +/- 1048576. A ray starting inside a solid voxel hits at fraction zero with a zero normal.",
		"parameters": [
			{"name": "x0", "type": "number", "description": "Start X coordinate."},
			{"name": "y0", "type": "number", "description": "Start Y coordinate."},
			{"name": "z0", "type": "number", "description": "Start Z coordinate."},
			{"name": "x1", "type": "number", "description": "End X coordinate."},
			{"name": "y1", "type": "number", "description": "End Y coordinate."},
			{"name": "z1", "type": "number", "description": "End Z coordinate."},
			{"name": "ignoreId", "type": "integer", "description": "Node ID to exclude.", "optional": true}
		],
		"returns": [
			{"type": "integer", "description": "Hit node ID, or nil on a miss."},
			{"type": "number", "description": "Segment fraction from 0 to 1."},
			{"type": "number", "description": "World-space X coordinate."},
			{"type": "number", "description": "World-space Y coordinate."},
			{"type": "number", "description": "World-space Z coordinate."},
			{"type": "number", "description": "Unit normal X component."},
			{"type": "number", "description": "Unit normal Y component."},
			{"type": "number", "description": "Unit normal Z component."}
		]})");
	return 1;
}

int nodeChildIds_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "childIds",
		"summary": "List direct children in scene order, or traverse descendants level by level.",
		"parameters": [
			{"name": "role", "type": "string", "description": "Filter by the child role property.", "optional": true},
			{"name": "recursive", "type": "boolean", "description": "Include descendants. Defaults to false.", "optional": true}
		],
		"returns": [
			{"type": "table", "description": "Array of node IDs."}
		]})");
	return 1;
}

static int nodeSampleLocalTransform_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "sampleLocalTransform",
		"summary": "Sample an animation track relative to the parent without changing the active animation.",
		"parameters": [
			{"name": "animation", "type": "string", "description": "Name of an animation on this node."},
			{"name": "frame", "type": "integer", "description": "Non-negative frame to sample."}
		],
		"returns": [
			{"type": "vec3", "description": "Local translation."},
			{"type": "quat", "description": "Local orientation."},
			{"type": "vec3", "description": "Local scale."}
		]})");
	return 1;
}

int nodeLocalPosition_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "localPosition",
		"summary": "Get the sampled position relative to the parent for the current animation frame.",
		"parameters": [],
		"returns": [
			{"type": "g_vec3", "description": "Local position."}
		]})");
	return 1;
}

int nodeWorldPosition_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "worldPosition",
		"summary": "Get the world-space position for the current animation frame, including the simulated transform when applicable.",
		"parameters": [],
		"returns": [
			{"type": "g_vec3", "description": "World-space position."}
		]})");
	return 1;
}

int nodeSetLocalPosition_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "setLocalPosition",
		"summary": "Set the translation of an unlocked scene node in the current animation frame. If needed, a new keyframe starts from the sampled pose. SceneScript edits are undoable in VoxEdit. Use applyImpulse to move an active kinematic body.",
		"parameters": [
			{"name": "x", "type": "number", "description": "Local X coordinate, bounded to +/- 1048576."},
			{"name": "y", "type": "number", "description": "Local Y coordinate, bounded to +/- 1048576."},
			{"name": "z", "type": "number", "description": "Local Z coordinate, bounded to +/- 1048576."}
		],
		"returns": []})");
	return 1;
}

int nodeLocalScale_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "localScale",
		"summary": "Get the sampled scale relative to the parent in the current animation frame.",
		"parameters": [],
		"returns": [{"type": "g_vec3", "description": "Local scale factors."}]})");
	return 1;
}

int nodeSetLocalScale_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "setLocalScale",
		"summary": "Set the local scale of an unlocked node in the current animation frame. A missing keyframe starts from the sampled pose. Active physics bodies cannot be scaled.",
		"parameters": [
			{"name": "x", "type": "number", "description": "Positive X scale up to 1048576."},
			{"name": "y", "type": "number", "description": "Positive Y scale up to 1048576."},
			{"name": "z", "type": "number", "description": "Positive Z scale up to 1048576."}
		],
		"returns": []})");
	return 1;
}

int nodeLocalOrientation_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "localOrientation",
		"summary": "Get the sampled orientation relative to the parent for the current animation frame.",
		"parameters": [],
		"returns": [
			{"type": "g_quat", "description": "Local orientation."}
		]})");
	return 1;
}

int nodeWorldOrientation_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "worldOrientation",
		"summary": "Get the world orientation for the current animation frame, including any simulated rotation.",
		"parameters": [],
		"returns": [
			{"type": "g_quat", "description": "World orientation."}
		]})");
	return 1;
}

int nodeSetLocalOrientation_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "setLocalOrientation",
		"summary": "Set the local orientation of an unlocked node in the current animation frame. A missing keyframe starts from the sampled pose. Active physics bodies control their own orientation. SceneScript edits are undoable in VoxEdit.",
		"parameters": [
			{"name": "orientation", "type": "g_quat", "description": "Finite, nonzero quaternion. It is normalized before use."}
		],
		"returns": []})");
	return 1;
}

int applyImpulse_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "applyImpulse",
		"summary": "Apply a world-space impulse to an active body. The body's mass determines the velocity change.",
		"parameters": [
			{"name": "x", "type": "number", "description": "Impulse along X, from -128 to 128."},
			{"name": "y", "type": "number", "description": "Impulse along Y, from -128 to 128."},
			{"name": "z", "type": "number", "description": "Impulse along Z, from -128 to 128."}
		],
		"returns": []})");
	return 1;
}

int physicsState_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "physicsState",
		"summary": "Read the simulated body state in world space.",
		"parameters": [],
		"returns": [
			{"type": "number", "description": "X position, or nil without an active body."},
			{"type": "number", "description": "Y position."},
			{"type": "number", "description": "Z position."},
			{"type": "number", "description": "X velocity."},
			{"type": "number", "description": "Y velocity."},
			{"type": "number", "description": "Z velocity."},
			{"type": "boolean", "description": "Whether the body is grounded."}
		]})");
	return 1;
}

int physicsRotation_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "physicsRotation",
		"summary": "Read the simulated orientation and angular velocity in world space.",
		"returns": [
			{"type": "g_quat", "description": "World orientation, or nil without an active body."},
			{"type": "g_vec3", "description": "World angular velocity in radians per second."}
		]})");
	return 1;
}

int physicsContacts_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "physicsContacts",
		"summary": "Read the body's contacts from the last simulation step.",
		"returns": [
			{"type": "boolean", "description": "Contact along world X, or nil without an active body."},
			{"type": "boolean", "description": "Contact along world Y."},
			{"type": "boolean", "description": "Contact along world Z."},
			{"type": "boolean", "description": "Whether the body exchanged an impulse with another body during the step."}
		]})");
	return 1;
}

int physicsTrajectory_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "physicsTrajectory",
		"summary": "Predict a world-space impulse using this collider and the current obstacle poses. Stop at the first new impact.",
		"parameters": [
			{"name": "x", "type": "number", "description": "World impulse along X, from -128 to 128."},
			{"name": "y", "type": "number", "description": "World impulse along Y, from -128 to 128."},
			{"name": "z", "type": "number", "description": "World impulse along Z, from -128 to 128."},
			{"name": "steps", "type": "integer", "description": "Number of 60 Hz simulation steps, from 1 to 180."}
		],
		"returns": [
			{"type": "table", "description": "World-space g_vec3 positions from the launch point to the impact or horizon, or nil if no collider can be sampled."}
		]})");
	return 1;
}

int physicsFriction_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "physicsFriction",
		"summary": "Get or set how quickly the body slows down on the ground.",
		"parameters": [
			{"name": "value", "type": "number", "description": "Ground friction from 0 to 1.", "optional": true}
		],
		"returns": [
			{"type": "number", "description": "Current ground friction."}
		]})");
	return 1;
}

int physicsColliderBounds_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "physicsColliderBounds",
		"summary": "Get or set local collider bounds before pivot and scale. Pass nil to restore automatic fitting. A capsule uses radius r for X/Z half-size and length/2 + r for Y half-size.",
		"parameters": [
			{"name": "minX", "type": "number", "description": "Minimum X, or nil to reset.", "optional": true},
			{"name": "minY", "type": "number", "description": "Minimum Y.", "optional": true},
			{"name": "minZ", "type": "number", "description": "Minimum Z.", "optional": true},
			{"name": "maxX", "type": "number", "description": "Maximum X.", "optional": true},
			{"name": "maxY", "type": "number", "description": "Maximum Y.", "optional": true},
			{"name": "maxZ", "type": "number", "description": "Maximum Z.", "optional": true}
		],
		"returns": [
			{"type": "number", "description": "Minimum X, or nil for automatic fitting."},
			{"type": "number", "description": "Minimum Y."},
			{"type": "number", "description": "Minimum Z."},
			{"type": "number", "description": "Maximum X."},
			{"type": "number", "description": "Maximum Y."},
			{"type": "number", "description": "Maximum Z."}
		]})");
	return 1;
}

int physicsColliderShape_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "physicsColliderShape",
		"summary": "Get or set the shape of the model's kinematic collider.",
		"parameters": [
			{"name": "shape", "type": "string", "description": "box, sphere or capsule. A sphere uses half of the largest collider dimension. A capsule extends along local Y and uses half of the larger X/Z dimension as its radius.", "optional": true}
		],
		"returns": [
			{"type": "string", "description": "Current collider shape."}
		]})");
	return 1;
}

int physicsCollisionGroup_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "physicsCollisionGroup",
		"summary": "Get or set a collision exclusion group. Bodies with the same nonzero group do not collide.",
		"parameters": [
			{"name": "group", "type": "integer", "description": "Optional group ID in [0, 65535]. Zero applies no group exclusion.", "optional": true}
		],
		"returns": [
			{"type": "integer", "description": "Current collision group."}
		]})");
	return 1;
}

int physicsCollisionLayers_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "physicsCollisionLayers",
		"summary": "Get or set which of the 16 collision layers this body belongs to.",
		"parameters": [
			{"name": "layers", "type": "integer", "description": "Layer bits in [0, 65535]. Defaults to 1.", "optional": true}
		],
		"returns": [
			{"type": "integer", "description": "Current layer bits."}
		]})");
	return 1;
}

int physicsCollisionMask_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "physicsCollisionMask",
		"summary": "Get or set which layers this body accepts. Each body's mask must include a layer of the other body.",
		"parameters": [
			{"name": "mask", "type": "integer", "description": "Accepted layer bits in [0, 65535]. Defaults to 65535. Zero disables contacts.", "optional": true}
		],
		"returns": [
			{"type": "integer", "description": "Current mask bits."}
		]})");
	return 1;
}

int physicsStepUp_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "physicsStepUp",
		"summary": "Get or set whether a grounded body can automatically step over low obstacles.",
		"parameters": [
			{"name": "enabled", "type": "boolean", "description": "Allow automatic stepping. Enabled by default.", "optional": true}
		],
		"returns": [
			{"type": "boolean", "description": "Current automatic stepping setting."}
		]})");
	return 1;
}

int resetPhysicsBody_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "resetPhysicsBody",
		"summary": "Move an active body to a free world-space position and clear its contacts.",
		"parameters": [
			{"name": "position", "type": "g_vec3", "description": "World position of the model origin, as returned by worldPosition(). The destination must be clear of obstacles."},
			{"name": "orientation", "type": "g_quat", "description": "World orientation. Defaults to the current orientation.", "optional": true},
			{"name": "velocity", "type": "g_vec3", "description": "World linear velocity, with components from -128 to 128. Defaults to zero.", "optional": true},
			{"name": "angularVelocity", "type": "g_vec3", "description": "World angular velocity, up to 30 radians per second. Defaults to zero.", "optional": true}
		],
		"returns": [
			{"type": "boolean", "description": "Whether an active body was reset to a valid position."}
		]})");
	return 1;
}

int nodeId_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "id",
		"summary": "Get the node ID.",
		"parameters": [],
		"returns": [
			{"type": "integer", "description": "Node ID."}
		]})");
	return 1;
}

int nodeName_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "name",
		"summary": "Get the node name.",
		"parameters": [],
		"returns": [
			{"type": "string", "description": "Node name."}
		]})");
	return 1;
}

int nodeUUID_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "uuid",
		"summary": "Get the node UUID.",
		"parameters": [],
		"returns": [
			{"type": "string", "description": "Node UUID."}
		]})");
	return 1;
}

int nodeVolume_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "volume",
		"summary": "Get the editable volume of a model.",
		"parameters": [],
		"returns": [
			{"type": "scene-script-volume", "description": "Volume, or nil for other nodes including model references."}
		]})");
	return 1;
}

int nodePalette_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "palette",
		"summary": "Get the editable palette of a model.",
		"parameters": [],
		"returns": [
			{"type": "scene-script-palette", "description": "Palette, or nil for other nodes including model references."}
		]})");
	return 1;
}

int nodeProperty_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "property",
		"summary": "Read a node property.",
		"parameters": [
			{"name": "key", "type": "string", "description": "Property name."}
		],
		"returns": [
			{"type": "string", "description": "Property value, or nil if absent."}
		]})");
	return 1;
}

int physicsTriggerEvents_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "physicsTriggerEvents",
		"summary": "Read the trigger events from the preceding physics step. The list is empty outside fixedTick.",
		"returns": [
			{"type": "table", "description": "Events with type (begin or end), trigger (node ID) and body (node ID). A removed node may appear in an end event."}
		]})");
	return 1;
}

int detachUnsupported_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "detachUnsupported",
		"summary": "After voxel edits, detach each component without a face-connected path to the model's bottom layer. Requires an unlocked, unshared static model with voxel collision.",
		"parameters": [],
		"returns": [
			{"type": "table", "description": "IDs of new kinematic children, empty if still supported. Returns nil without detaching on an unsuitable model or insufficient edit capacity."}
		]})");
	return 1;
}

int physicsBodyType_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "physicsBodyType",
		"summary": "Get or set the body type on a model or model reference. Changes take effect at the next physics step.",
		"parameters": [
			{"name": "type", "type": "string", "description": "none, static, kinematic or trigger. Triggers detect kinematic bodies without blocking them, even when hidden.", "optional": true}
		],
		"returns": [
			{"type": "string", "description": "Current body type."}
		]})");
	return 1;
}

int physicsMass_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "physicsMass",
		"summary": "Get or set the body mass.",
		"parameters": [
			{"name": "value", "type": "number", "description": "Mass between 0.01 and 1000. Defaults to 1.", "optional": true}
		],
		"returns": [
			{"type": "number", "description": "Current mass."}
		]})");
	return 1;
}

int physicsBounciness_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "physicsBounciness",
		"summary": "Get or set the fraction of speed reflected along the blocked axis on impact.",
		"parameters": [
			{"name": "value", "type": "number", "description": "Bounciness between 0 and 1. Defaults to 0.", "optional": true}
		],
		"returns": [
			{"type": "number", "description": "Current bounciness."}
		]})");
	return 1;
}

int volumeTrace_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "trace",
		"summary": "Trace a model-space segment against this volume, even when hidden.",
		"parameters": [
			{"name": "x0", "type": "number", "description": "Start X."},
			{"name": "y0", "type": "number", "description": "Start Y."},
			{"name": "z0", "type": "number", "description": "Start Z."},
			{"name": "x1", "type": "number", "description": "End X."},
			{"name": "y1", "type": "number", "description": "End Y."},
			{"name": "z1", "type": "number", "description": "End Z."}
		],
		"returns": [{"type": "ivec3", "description": "First blocked cell, or nil."}]})");
	return 1;
}

int volumeVisibilityMask_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "visibilityMask",
		"summary": "Trace from one model-space point to multiple targets against this volume, even when hidden. Each ray costs the same query work as trace.",
		"parameters": [
			{"name": "x", "type": "number", "description": "Start X."},
			{"name": "y", "type": "number", "description": "Start Y."},
			{"name": "z", "type": "number", "description": "Start Z."},
			{"name": "...", "type": "number", "description": "One or more target X, Y, Z triples. Up to 63 targets with 64-bit Lua integers."}
		],
		"returns": [{"type": "integer", "description": "One bit per unobstructed ray. Bit 0 represents the first target."}]})");
	return 1;
}

int volumeWalkPath_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "walkPath",
		"summary": "Find a supported eight-direction A* path in model space. Diagonals require both adjacent footprints to be clear on the same level. Single-cell walkers can climb one voxel on straight steps.",
		"parameters": [
			{"name": "start", "type": "ivec3", "description": "First free cell above the ground."},
			{"name": "goal", "type": "ivec3", "description": "Destination foot cell."},
			{"name": "height", "type": "integer", "description": "Required clearance from 1 to 8 cells."},
			{"name": "radius", "type": "integer", "description": "0 for a walker, 1 to 3 for a flat square footprint of side 2 * radius + 1."},
			{"name": "occupied", "type": "table", "description": "Array of up to 128 unavailable foot cells."},
			{"name": "budget", "type": "integer", "description": "Optional maximum path cost from 0 to 65535. Without either cost parameter, use geometric distance.", "optional": true},
			{"name": "stepCost", "type": "integer", "description": "Straight step cost from 1 to 255, default 1. Diagonal steps cost one more.", "optional": true},
			{"name": "queryLimit", "type": "integer", "description": "Optional work limit for this search, 1 to 65536. Return nil when reached.", "optional": true}
		],
		"returns": [{"type": "table", "description": "Array of cells including both endpoints, or nil if no path is found within 2048 nodes."}]})");
	return 1;
}

int volumeVoxel_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "voxel",
		"summary": "Read one voxel.",
		"parameters": [
			{"name": "x", "type": "integer", "description": "Voxel X coordinate."},
			{"name": "y", "type": "integer", "description": "Voxel Y coordinate."},
			{"name": "z", "type": "integer", "description": "Voxel Z coordinate."}
		],
		"returns": [
			{"type": "integer", "description": "Palette index, or -1 for air."}
		]})");
	return 1;
}

int paletteRGBA_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "rgba",
		"summary": "Read the color at a palette index.",
		"parameters": [
			{"name": "index", "type": "integer", "description": "Palette index."}
		],
		"returns": [
			{"type": "integer", "description": "Red component."},
			{"type": "integer", "description": "Green component."},
			{"type": "integer", "description": "Blue component."},
			{"type": "integer", "description": "Alpha component."}
		]})");
	return 1;
}

void registerInput(lua_State *s) {
	struct Constant {
		const char *name;
		lua_Integer value;
	};
#define KEY(name) {#name, SDLK_##name}
	constexpr Constant keys[] = {
		KEY(A), KEY(B), KEY(C), KEY(D), KEY(E), KEY(F), KEY(G), KEY(H), KEY(I), KEY(J), KEY(K), KEY(L), KEY(M),
		KEY(N), KEY(O), KEY(P), KEY(Q), KEY(R), KEY(S), KEY(T), KEY(U), KEY(V), KEY(W), KEY(X), KEY(Y), KEY(Z),
		{"NUM_0", SDLK_0}, {"NUM_1", SDLK_1}, {"NUM_2", SDLK_2}, {"NUM_3", SDLK_3}, {"NUM_4", SDLK_4},
		{"NUM_5", SDLK_5}, {"NUM_6", SDLK_6}, {"NUM_7", SDLK_7}, {"NUM_8", SDLK_8}, {"NUM_9", SDLK_9},
		KEY(SPACE), KEY(RETURN), KEY(ESCAPE), KEY(TAB), KEY(BACKSPACE), KEY(INSERT), KEY(DELETE),
		KEY(HOME), KEY(END), KEY(PAGEUP), KEY(PAGEDOWN), KEY(UP), KEY(DOWN), KEY(LEFT), KEY(RIGHT),
		KEY(LSHIFT), KEY(RSHIFT), KEY(LCTRL), KEY(RCTRL), KEY(LALT), KEY(RALT), KEY(LGUI), KEY(RGUI),
		KEY(F1), KEY(F2), KEY(F3), KEY(F4), KEY(F5), KEY(F6), KEY(F7), KEY(F8), KEY(F9), KEY(F10), KEY(F11), KEY(F12),
		KEY(KP_0), KEY(KP_1), KEY(KP_2), KEY(KP_3), KEY(KP_4), KEY(KP_5), KEY(KP_6), KEY(KP_7), KEY(KP_8), KEY(KP_9),
		KEY(KP_DIVIDE), KEY(KP_MULTIPLY), KEY(KP_MINUS), KEY(KP_PLUS), KEY(KP_ENTER), KEY(KP_PERIOD),
		KEY(MINUS), KEY(EQUALS), KEY(COMMA), KEY(PERIOD), KEY(SLASH), KEY(BACKSLASH), KEY(SEMICOLON),
		KEY(APOSTROPHE), KEY(LEFTBRACKET), KEY(RIGHTBRACKET), KEY(GRAVE),
	};
#undef KEY
#define MOD(name) {#name, SDL_KMOD_##name}
	constexpr Constant modifiers[] = {
		MOD(NONE), MOD(SHIFT), MOD(CTRL), MOD(ALT), MOD(GUI),
		MOD(LSHIFT), MOD(RSHIFT), MOD(LCTRL), MOD(RCTRL), MOD(LALT), MOD(RALT), MOD(LGUI), MOD(RGUI),
		MOD(CAPS), MOD(NUM), MOD(SCROLL), MOD(MODE),
	};
#undef MOD
	// clang-format off
	constexpr Constant mouseButtons[] = {
		{"LEFT", SDL_BUTTON_LEFT}, {"MIDDLE", SDL_BUTTON_MIDDLE}, {"RIGHT", SDL_BUTTON_RIGHT},
		{"X1", SDL_BUTTON_X1}, {"X2", SDL_BUTTON_X2},
	};
	static const clua_Reg inputFuncs[] = {
		{"down", inputDown, inputDown_jsonhelp},
		{"hasKeyboard", inputHasKeyboard, inputHasKeyboard_jsonhelp},
		{"hasMouse", inputHasMouse, inputHasMouse_jsonhelp},
		{"hasTouch", inputHasTouch, inputHasTouch_jsonhelp},
		{"modifiers", inputModifiers, inputModifiers_jsonhelp},
		{"mouseDown", inputMouseDown, inputMouseDown_jsonhelp},
		{"mouseLook", inputMouseLook, inputMouseLook_jsonhelp},
		{"mouseWheel", inputMouseWheel, inputMouseWheel_jsonhelp},
		{"mousePosition", inputMousePosition, inputMousePosition_jsonhelp},
		{"mousePressed", inputMousePressed, inputMousePressed_jsonhelp},
		{"mouseReleased", inputMouseReleased, inputMouseReleased_jsonhelp},
		{"pan", inputPan, inputPan_jsonhelp},
		{"pinch", inputPinch, inputPinch_jsonhelp},
		{"rotation", inputRotation, inputRotation_jsonhelp},
		{"touch", inputTouch, inputTouch_jsonhelp},
		{"touchMode", inputTouchMode, inputTouchMode_jsonhelp},
		{"viewportRay", inputViewportRay, inputViewportRay_jsonhelp},
		{nullptr, nullptr, nullptr},
	};
	// clang-format on
	clua_registerfuncsglobal(s, inputFuncs, luaVoxel_metascenescriptinput(), "g_input");
	lua_getglobal(s, "g_input");
	const auto setConstants = [s](const char *name, const Constant *constants, int size) {
		lua_createtable(s, 0, size);
		for (int i = 0; i < size; ++i) {
			lua_pushinteger(s, constants[i].value);
			lua_setfield(s, -2, constants[i].name);
		}
		lua_setfield(s, -2, name);
	};
	setConstants("KEY", keys, lengthof(keys));
	setConstants("MOD", modifiers, lengthof(modifiers));
	setConstants("MOUSE", mouseButtons, lengthof(mouseButtons));
	lua_pop(s, 1);
}

int hudText(lua_State *s) {
	const math::Vec2f position = clua_tovec<math::Vec2f>(s, 1);
	size_t length;
	const char *text = luaL_checklstring(s, 2, &length);
	luaL_argcheck(s, math::all(math::lessThanEqual(math::abs(position), math::Vec2f(CoordinateLimit))), 1,
				  "HUD position is out of range");
	luaL_argcheck(s, length <= MaxHudTextBytes && core::string::len(text) == length, 2, "invalid HUD text");
	SceneScriptHud &hud = context(s).hud;
	const bool accepted = hud.texts.size() < MaxHudTexts;
	if (accepted) {
		hud.texts.push_back({position, core::String(text, length)});
	}
	lua_pushboolean(s, accepted);
	return 1;
}

int hudText_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "text",
		"summary": "Add a label to the HUD for this scene update.",
		"parameters": [
			{"name": "position", "type": "g_vec2", "description": "UI pixels from the top left of the scene viewport."},
			{"name": "text", "type": "string", "description": "Label text, up to 256 bytes."}
		],
		"returns": [
			{"type": "boolean", "description": "True if the label fits in the HUD's 32-label budget for this update."}
		]})");
	return 1;
}

int hudFogOfWar(lua_State *s) {
	const math::Vec3f origin = clua_tovec<math::Vec3f>(s, 1);
	const math::Vec3f cellSize = clua_tovec<math::Vec3f>(s, 2);
	const math::Vec3f limit(CoordinateLimit);
	luaL_argcheck(s, math::all(math::lessThanEqual(math::abs(origin), limit)), 1, "invalid fog origin");
	luaL_argcheck(s, math::all(math::greaterThanEqual(cellSize, math::Vec3f(0.001f))) &&
						 math::all(math::lessThanEqual(cellSize, limit)), 2, "invalid fog cell size");
	const int width = checkedInt(s, 3, 1, 256);
	const int depth = checkedInt(s, 4, 1, 256);
	const int layers = checkedInt(s, 5, 1, 8);
	size_t len;
	const char *bytes = luaL_checklstring(s, 6, &len);
	luaL_argcheck(s, len == (size_t)(width * depth * layers), 6, "invalid fog data size");
	SceneScriptHud::FogOfWar &fog = context(s).hud.fog;
	luaL_argcheck(s, fog.visibility.empty(), 6, "fog already set");
	fog.origin = origin;
	fog.cellSize = cellSize;
	fog.width = width;
	fog.depth = depth;
	fog.layers = layers;
	fog.visibility.resize(len);
	core_memcpy(fog.visibility.data(), bytes, len);
	return 0;
}

int hudFogOfWar_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "fogOfWar",
		"summary": "Shade the scene by world-space visibility for this update. The nearest layer applies above or below the grid.",
		"parameters": [
			{"name": "origin", "type": "g_vec3", "description": "Minimum world corner."},
			{"name": "cellSize", "type": "g_vec3", "description": "Positive world size of one cell, Y is the layer height."},
			{"name": "width", "type": "integer", "description": "Cells along X, 1 to 256."},
			{"name": "depth", "type": "integer", "description": "Cells along Z, 1 to 256."},
			{"name": "layers", "type": "integer", "description": "Layers along Y, 1 to 8."},
			{"name": "visibility", "type": "string", "description": "One byte per cell, X fastest, then Z, then Y. 0 unknown, 128 explored, 255 visible."}
		]})");
	return 1;
}

int hudWorldLine(lua_State *s) {
	const math::Vec3f from = clua_tovec<math::Vec3f>(s, 1);
	const math::Vec3f to = clua_tovec<math::Vec3f>(s, 2);
	const math::Vec3f limit(CoordinateLimit);
	luaL_argcheck(s, math::all(math::lessThanEqual(math::abs(from), limit)), 1, "line endpoint is out of range");
	luaL_argcheck(s, math::all(math::lessThanEqual(math::abs(to), limit)), 2, "line endpoint is out of range");
	SceneScriptHud &hud = context(s).hud;
	const bool accepted = hud.worldLines.size() + hud.worldPolygons.size() < MaxHudWorldShapes;
	if (accepted) {
		math::Vec4f color(-1.0f);
		if (!lua_isnoneornil(s, 3)) {
			color = clua_tovec<math::Vec4f>(s, 3);
			luaL_argcheck(s, math::all(math::greaterThanEqual(color, math::Vec4f(0.0f))) &&
								 math::all(math::lessThanEqual(color, math::Vec4f(1.0f))), 3, "invalid line color");
		}
		hud.worldLines.push_back({from, to, color});
	}
	lua_pushboolean(s, accepted);
	return 1;
}

int hudWorldLine_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "worldLine",
		"summary": "Add a world-space line segment to the HUD for this scene update.",
		"parameters": [
			{"name": "from", "type": "g_vec3", "description": "Start of the segment in world coordinates."},
			{"name": "to", "type": "g_vec3", "description": "End of the segment in world coordinates."},
			{"name": "color", "type": "g_vec4", "description": "Optional RGBA stroke in the range 0 to 1.", "optional": true}
		],
		"returns": [
			{"type": "boolean", "description": "True if the segment fits in the shared budget of 256 lines and polygons per update."}
		]})");
	return 1;
}

int hudWorldPolygon(lua_State *s) {
	SceneScriptHud::WorldPolygon polygon{};
	polygon.count = lua_gettop(s) - 3;
	luaL_argcheck(s, polygon.count == 3 || polygon.count == 4, 4, "expected three or four vertices");
	polygon.anchor = clua_tovec<math::Vec3f>(s, 1);
	polygon.toward = clua_tovec<math::Vec3f>(s, 2);
	const math::Vec3f limit(CoordinateLimit);
	luaL_argcheck(s, math::all(math::lessThanEqual(math::abs(polygon.anchor), limit)), 1, "anchor is out of range");
	luaL_argcheck(s, math::all(math::lessThanEqual(math::abs(polygon.toward), limit)), 2, "target is out of range");
	polygon.color = clua_tovec<math::Vec4f>(s, 3);
	luaL_argcheck(s, math::all(math::greaterThanEqual(polygon.color, math::Vec4f(0.0f))) &&
						 math::all(math::lessThanEqual(polygon.color, math::Vec4f(1.0f))), 3, "invalid RGBA color");
	for (int i = 0; i < polygon.count; ++i) {
		polygon.points[i] = clua_tovec<math::Vec2f>(s, 4 + i);
		luaL_argcheck(s, math::all(math::lessThanEqual(math::abs(polygon.points[i]), math::Vec2f(16384.0f))),
					  4 + i, "vertex is out of range");
	}
	SceneScriptHud &hud = context(s).hud;
	const bool accepted = hud.worldLines.size() + hud.worldPolygons.size() < MaxHudWorldShapes;
	if (accepted) {
		hud.worldPolygons.push_back(polygon);
	}
	lua_pushboolean(s, accepted);
	return 1;
}

int hudWorldPolygon_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "worldPolygon",
		"summary": "Draw a filled, camera-facing triangle or convex quad. Supply clockwise offsets in world units at the anchor depth. Local X points toward the projected target and local Y points down when X points right.",
		"parameters": [
			{"name": "anchor", "type": "g_vec3", "description": "World position of the local origin."},
			{"name": "toward", "type": "g_vec3", "description": "World position defining the local X direction."},
			{"name": "color", "type": "g_vec4", "description": "RGBA components from 0 to 1."},
			{"name": "a", "type": "g_vec2", "description": "First vertex offset."},
			{"name": "b", "type": "g_vec2", "description": "Second vertex offset."},
			{"name": "c", "type": "g_vec2", "description": "Third vertex offset."},
			{"name": "d", "type": "g_vec2", "description": "Fourth vertex offset for a quad.", "optional": true}
		],
		"returns": [
			{"type": "boolean", "description": "True if the polygon fits in the shared budget of 256 lines and polygons per update."}
		]})");
	return 1;
}

void registerHud(lua_State *s) {
	// clang-format off
	static const clua_Reg hudFuncs[] = {
		{"text", hudText, hudText_jsonhelp},
		{"fogOfWar", hudFogOfWar, hudFogOfWar_jsonhelp},
		{"worldLine", hudWorldLine, hudWorldLine_jsonhelp},
		{"worldPolygon", hudWorldPolygon, hudWorldPolygon_jsonhelp},
		{nullptr, nullptr, nullptr},
	};
	// clang-format on
	clua_registerfuncsglobal(s, hudFuncs, luaVoxel_metascenescripthud(), "g_hud");
}

using UIType = SceneUICommand::Type;

const char *uiString(lua_State *s, int arg) {
	size_t length;
	const char *str = luaL_checklstring(s, arg, &length);
	luaL_argcheck(s, length <= MaxHudTextBytes && core::string::len(str) == length, arg, "invalid UI string");
	return str;
}

float uiNumber(lua_State *s, int arg, float min, float max) {
	const double value = luaL_checknumber(s, arg);
	luaL_argcheck(s, value >= min && value <= max, arg, "UI value out of range");
	return (float)value;
}

SceneUICommand &uiCommand(lua_State *s, UIType type) {
	ScriptContext &ctx = context(s);
	core::DynamicArray<SceneUICommand> &commands = ctx.hud.ui;
	if (commands.size() >= 256) {
		luaL_error(s, "UI command limit exceeded");
	}
	if (!ctx.inWindow && type >= UIType::Text && type <= UIType::Separator) {
		luaL_error(s, "Expected g_ui.beginWindow");
	}
	commands.emplace_back();
	SceneUICommand &cmd = commands.back();
	cmd.type = type;
	return cmd;
}

void uiId(lua_State *s, SceneUICommand &cmd, int idx = 1) {
	const char *id = uiString(s, idx);
	luaL_argcheck(s, *id && !SDL_strstr(id, "##"), idx, "invalid UI id");
	for (const SceneUICommand &other : context(s).hud.ui) {
		luaL_argcheck(s, other.id != id, idx, "duplicate UI id");
	}
	cmd.id = id;
}

static int uiFont(lua_State *s, int arg) {
	if (lua_isnoneornil(s, arg)) {
		return InvalidNodeId;
	}
	const SceneGraphNodeData *node = namedData(s, dataName(s, arg));
	luaL_argcheck(s, node && node->fontDataFormat() && node->hasBlobData(), arg, "expected an embedded font");
	return node->id();
}

int uiBeginWindow(lua_State *s) {
	ScriptContext &ctx = context(s);
	luaL_argcheck(s, !ctx.inWindow, 1, "nested UI windows");
	SceneUICommand &cmd = uiCommand(s, UIType::BeginWindow);
	uiId(s, cmd);
	cmd.args = {uiNumber(s, 2, 0, 16384), uiNumber(s, 3, 0, 16384), uiNumber(s, 4, 1, 16384), uiNumber(s, 5, 1, 16384)};
	if (!lua_isnoneornil(s, 6)) {
		const int size = checkedInt(s, 6, 0, 64);
		luaL_argcheck(s, size == 0 || size >= 8, 6, "expected 0 or a title size from 8 to 64");
		cmd.style = size == 0 ? -1 : size;
	}
	if (!lua_isnoneornil(s, 7)) {
		cmd.value = checkedInt(s, 7, 8, 64);
	}
	cmd.nodeId = uiFont(s, 8);
	ctx.inWindow = true;
	ctx.windowVars = ctx.styleVars;
	ctx.windowColors = ctx.styleColors;
	return 0;
}

int uiSize(lua_State *s) {
	const SceneScriptInput *input = context(s).input;
	return clua_pushvec(s, input ? input->uiSize : math::Vec2f(0.0f));
}

int uiPointer(lua_State *s) {
	const ScriptContext &ctx = context(s);
	const uint32_t mask = SDL_BUTTON_MASK(checkedInt(s, 1, SDL_BUTTON_LEFT, SDL_BUTTON_RIGHT));
	if (!ctx.input || !ctx.input->uiPointer.inside || ctx.fixed) {
		lua_pushnil(s);
		return 1;
	}
	const SceneScriptInput::Pointer &p = ctx.input->uiPointer;
	lua_pushnumber(s, p.position.x);
	lua_pushnumber(s, p.position.y);
	lua_pushboolean(s, (p.pressed & mask) != 0);
	lua_pushboolean(s, (p.down & mask) != 0);
	lua_pushboolean(s, (p.released & mask) != 0);
	return 5;
}

int uiSetViewport(lua_State *s) {
	ScriptContext &ctx = context(s);
	luaL_argcheck(s, !ctx.fixed, 1, "viewport layout requires tick");
	ctx.hud.viewport = {uiNumber(s, 1, 0, 16384), uiNumber(s, 2, 0, 16384),
						uiNumber(s, 3, 1, 16384), uiNumber(s, 4, 1, 16384)};
	return 0;
}

int uiFrameCamera(lua_State *s) {
	ScriptContext &ctx = context(s);
	luaL_argcheck(s, !ctx.fixed, 1, "camera framing requires tick");
	ctx.hud.cameraTarget = InvalidNodeId;
	if (!lua_isnoneornil(s, 1)) {
		const SceneGraphNode &node = getNode(s);
		luaL_argcheck(s, node.isGroupNode() || node.isAnyModelNode(), 1, "expected a model or group");
		ctx.hud.cameraTarget = node.id();
	}
	ctx.hud.cameraFollow = InvalidNodeId;
	if (!lua_isnoneornil(s, 2)) {
		const int id = *static_cast<const int *>(luaL_checkudata(s, 2, luaVoxel_metascenescriptnode()));
		luaL_argcheck(s, bindingGraph(s).hasNode(id), 2, "scene node no longer exists");
		ctx.hud.cameraFollow = id;
	}
	ctx.hud.cameraYaw = (float)luaL_optnumber(s, 3, SceneScriptHud::DefaultYaw);
	ctx.hud.cameraPitch = (float)luaL_optnumber(s, 4, SceneScriptHud::DefaultPitch);
	ctx.hud.cameraKeyboardPan = clua_optboolean(s, 5, false);
	ctx.hud.cameraOrbitSeconds = (float)luaL_optnumber(s, 6, 0.0);
	luaL_argcheck(s, math::isfinite(ctx.hud.cameraYaw), 3, "expected a finite yaw");
	luaL_argcheck(s, math::abs(ctx.hud.cameraPitch) < math::pi * 0.5f, 4, "expected pitch between -pi/2 and pi/2");
	luaL_argcheck(s, math::isfinite(ctx.hud.cameraOrbitSeconds) && ctx.hud.cameraOrbitSeconds >= 0.0f, 6,
				  "expected a finite non-negative orbit duration");
	return 0;
}

int uiEndWindow(lua_State *s) {
	ScriptContext &ctx = context(s);
	if (!ctx.inWindow || ctx.styleVars != ctx.windowVars || ctx.styleColors != ctx.windowColors) {
		return luaL_error(s, "Unbalanced g_ui window or style stack");
	}
	ctx.inWindow = false;
	uiCommand(s, UIType::EndWindow);
	return 0;
}

int uiUseGameMenu(lua_State *s) {
	ScriptContext &ctx = context(s);
	luaL_argcheck(s, !ctx.fixed, 1, "game menus require tick");
	ctx.hud.customGameMenu = true;
	ctx.hud.playing = lua_toboolean(s, 1);
	return 0;
}

static int leaderboardCommand(lua_State *s, UIType type) {
	const char *key = uiString(s, 1);
	luaL_argcheck(s, *key && core::string::len(key) <= 32, 1, "invalid leaderboard key length");
	for (const char *c = key; *c; ++c) {
		luaL_argcheck(s, (*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '_', 1,
					  "invalid leaderboard key");
	}
	for (const SceneUICommand &other : context(s).hud.ui) {
		luaL_argcheck(s, other.type != UIType::Leaderboard && other.type != UIType::PublishScore, 1,
					  "only one leaderboard command per frame");
	}
	int value = 0;
	if (type == UIType::PublishScore) {
		value = checkedInt(s, 2, 1, INT32_MAX);
	} else if (!lua_isnoneornil(s, 3)) {
		value = checkedInt(s, 3, 1, INT32_MAX);
	}
	SceneUICommand &cmd = uiCommand(s, type);
	cmd.id = key;
	cmd.value = value;
	return 0;
}

int uiLeaderboard(lua_State *s) {
	if (!lua_isnoneornil(s, 2)) {
		checkedInt(s, 2, 0, INT32_MAX);
	}
	return leaderboardCommand(s, UIType::Leaderboard);
}

int uiPublishScore(lua_State *s) {
	return leaderboardCommand(s, UIType::PublishScore);
}

int uiLevelResult(lua_State *s) {
	const int level = checkedInt(s, 1, 1, 999);
	luaL_checktype(s, 2, LUA_TBOOLEAN);
#ifdef __EMSCRIPTEN__
	EM_ASM({
		if (Module["onLevelResult"]) Module["onLevelResult"]($0, !!$1);
	}, level, lua_toboolean(s, 2));
#else
	(void)level;
#endif
	return 0;
}

int uiMetricsSettings(lua_State *s) {
	SceneUICommand &cmd = uiCommand(s, UIType::MetricsSettings);
	if (!lua_isnoneornil(s, 1)) {
		cmd.label = uiString(s, 1);
	}
	return 0;
}

static int embeddedImageId(lua_State *s) {
	const SceneGraphNodeData *node = namedData(s, dataName(s));
	luaL_argcheck(s, node && node->imageDataFormat() && node->hasBlobData(), 1, "expected an embedded image");
	return node->id();
}

int uiImage(lua_State *s) {
	ScriptContext &ctx = context(s);
	luaL_argcheck(s, !ctx.fixed, 1, "images require tick");
	const int image = embeddedImageId(s);
	SceneUICommand &cmd = uiCommand(s, UIType::Image);
	cmd.nodeId = image;
	cmd.args.z = uiNumber(s, 2, 1, 16384);
	cmd.args.w = uiNumber(s, 3, 1, 16384);
	cmd.label = lua_isnoneornil(s, 4) ? "contain" : uiString(s, 4);
	luaL_argcheck(s, cmd.label == "contain" || cmd.label == "cover" || cmd.label == "stretch", 4, "invalid image fit");
	cmd.style = lua_isnoneornil(s, 7) ? 255 : (int)(uiNumber(s, 7, 0, 1) * 255.0f);
	if (!ctx.inWindow || lua_gettop(s) > 4) {
		cmd.args.x = uiNumber(s, 5, -16384, 16384);
		cmd.args.y = uiNumber(s, 6, -16384, 16384);
		cmd.value = clua_optboolean(s, 8, false) ? 2 : 1;
	}
	return 0;
}

int uiNetworkPlayers(lua_State *s) {
	uiCommand(s, UIType::NetworkSetup).label = "players";
	return 0;
}

int uiNetworkSetup(lua_State *s) {
	SceneUICommand &cmd = uiCommand(s, UIType::NetworkSetup);
	if (!lua_isnoneornil(s, 1)) {
		cmd.label = uiString(s, 1);
		luaL_argcheck(s, cmd.label == "create" || cmd.label == "join", 1, "expected create or join");
	}
	return 0;
}

int uiCloseNetwork(lua_State *s) {
	ScriptContext &ctx = context(s);
	luaL_argcheck(s, !ctx.fixed, 1, "closing the game network requires tick");
	ctx.hud.closeNetwork = true;
	return 0;
}

int uiLeaveGame(lua_State *s) {
	ScriptContext &ctx = context(s);
	luaL_argcheck(s, !ctx.fixed, 1, "leaving the game requires tick");
	ctx.hud.leaveGame = true;
	return 0;
}

int uiPauseSimulation(lua_State *s) {
	ScriptContext &ctx = context(s);
	luaL_argcheck(s, !ctx.fixed, 1, "pausing the simulation requires tick");
	ctx.hud.pauseSimulation = true;
	return 0;
}

int uiText(lua_State *s) {
	SceneUICommand &cmd = uiCommand(s, UIType::Text);
	cmd.label = uiString(s, 1);
	if (!lua_isnoneornil(s, 2)) {
		cmd.style = checkedInt(s, 2, 8, 64);
	}
	cmd.nodeId = uiFont(s, 3);
	return 0;
}

int uiProgressBar(lua_State *s) {
	SceneUICommand &cmd = uiCommand(s, UIType::ProgressBar);
	cmd.args.x = uiNumber(s, 1, 0, 1);
	cmd.args.y = uiNumber(s, 2, 1, 16384);
	cmd.args.z = uiNumber(s, 3, 1, 16384);
	if (!lua_isnoneornil(s, 4)) {
		cmd.label = uiString(s, 4);
	}
	return 0;
}

int uiThumbnail(lua_State *s) {
	int nodeId;
	if (lua_type(s, 1) == LUA_TSTRING) {
		nodeId = embeddedImageId(s);
	} else {
		const SceneGraphNode &node = getNode(s);
		luaL_argcheck(s, node.isGroupNode() || node.isAnyModelNode(), 1, "expected a model or group");
		nodeId = node.id();
	}
	const float width = uiNumber(s, 2, 1, 1024);
	const float height = uiNumber(s, 3, 1, 1024);
	SceneUICommand &cmd = uiCommand(s, UIType::Thumbnail);
	cmd.nodeId = nodeId;
	cmd.args = {width, height, lua_toboolean(s, 5) ? 1.0f : 0.0f, 0.0f};
	if (!lua_isnoneornil(s, 6)) {
		cmd.label = uiString(s, 6);
	}
	if (lua_isnoneornil(s, 4)) {
		return 0;
	}
	uiId(s, cmd, 4);
	float clicked = 0.0f;
	if (const SceneScriptInput *input = context(s).input) {
		input->uiValues.get(cmd.id, clicked);
	}
	lua_pushboolean(s, clicked != 0.0f);
	return 1;
}

int uiWidget(lua_State *s, UIType type) {
	SceneUICommand &cmd = uiCommand(s, type);
	uiId(s, cmd);
	cmd.label = uiString(s, 2);
	float &value = cmd.args.x;
	float &minValue = cmd.args.y;
	float &maxValue = cmd.args.z;
	if (type == UIType::Button) {
		if (!lua_isnoneornil(s, 3)) {
			cmd.args.y = uiNumber(s, 3, 0, 16384);
		}
		if (!lua_isnoneornil(s, 4)) {
			cmd.args.z = uiNumber(s, 4, 0, 16384);
		}
	} else if (type == UIType::Checkbox) {
		luaL_checktype(s, 3, LUA_TBOOLEAN);
		value = (float)lua_toboolean(s, 3);
	} else if (type == UIType::Slider) {
		minValue = uiNumber(s, 4, -CoordinateLimit, CoordinateLimit);
		maxValue = uiNumber(s, 5, -CoordinateLimit, CoordinateLimit);
		luaL_argcheck(s, maxValue > minValue, 5, "invalid slider range");
		value = uiNumber(s, 3, -CoordinateLimit, CoordinateLimit);
	}
	if (const SceneScriptInput *input = context(s).input) {
		input->uiValues.get(cmd.id, value);
	}
	if (type == UIType::Slider) {
		value = math::clamp(value, minValue, maxValue);
		lua_pushnumber(s, value);
	} else {
		lua_pushboolean(s, value != 0.0f);
	}
	return 1;
}

int uiButton(lua_State *s) {
	return uiWidget(s, UIType::Button);
}

int uiCheckbox(lua_State *s) {
	return uiWidget(s, UIType::Checkbox);
}

int uiSlider(lua_State *s) {
	return uiWidget(s, UIType::Slider);
}

int uiSameLine(lua_State *s) {
	uiCommand(s, UIType::SameLine);
	return 0;
}

int uiSeparator(lua_State *s) {
	uiCommand(s, UIType::Separator);
	return 0;
}

int uiPushStyleVar(lua_State *s) {
	SceneUICommand &cmd = uiCommand(s, UIType::PushStyleVar);
	const char *name = uiString(s, 1);
	while (cmd.style < lengthof(SceneStyleVars) && SDL_strcmp(name, SceneStyleVars[cmd.style].name) != 0) {
		++cmd.style;
	}
	luaL_argcheck(s, cmd.style < lengthof(SceneStyleVars), 1, "unknown style variable");
	const SceneStyleVar &var = SceneStyleVars[cmd.style];
	luaL_argcheck(s, lua_gettop(s) == var.components + 1, 1, "wrong number of style components");
	cmd.args.x = uiNumber(s, 2, var.min, var.max);
	if (var.components == 2) {
		cmd.args.y = uiNumber(s, 3, var.min, var.max);
	}
	++context(s).styleVars;
	return 0;
}

int uiPopStyleVar(lua_State *s) {
	ScriptContext &ctx = context(s);
	if (ctx.styleVars <= (ctx.inWindow ? ctx.windowVars : 0)) {
		return luaL_error(s, "No style variable to pop in this scope");
	}
	--ctx.styleVars;
	uiCommand(s, UIType::PopStyleVar);
	return 0;
}

int uiPushStyleColor(lua_State *s) {
	SceneUICommand &cmd = uiCommand(s, UIType::PushStyleColor);
	uiString(s, 1);
	cmd.style = luaL_checkoption(s, 1, nullptr, SceneStyleColors);
	cmd.args = {uiNumber(s, 2, 0, 1), uiNumber(s, 3, 0, 1), uiNumber(s, 4, 0, 1),
				lua_isnoneornil(s, 5) ? 1.0f : uiNumber(s, 5, 0, 1)};
	++context(s).styleColors;
	return 0;
}

int uiPopStyleColor(lua_State *s) {
	ScriptContext &ctx = context(s);
	if (ctx.styleColors <= (ctx.inWindow ? ctx.windowColors : 0)) {
		return luaL_error(s, "No style color to pop in this scope");
	}
	--ctx.styleColors;
	uiCommand(s, UIType::PopStyleColor);
	return 0;
}

int uiBeginWindow_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "beginWindow",
		"summary": "Start a viewport panel. Window and widget IDs must be unique per update. Up to 256 commands per update.",
		"parameters": [
			{"name": "title", "type": "string"},
			{"name": "x", "type": "number"},
			{"name": "y", "type": "number"},
			{"name": "width", "type": "number"},
			{"name": "height", "type": "number"},
			{"name": "titleSize", "type": "integer", "description": "Title font size in UI pixels, from 8 to 64. Use 0 to hide the title and separator while keeping the window ID.", "optional": true},
			{"name": "fontSize", "type": "integer", "description": "Text and control font size in UI pixels, from 8 to 64.", "optional": true},
			{"name": "font", "type": "string", "description": "Root Data node (font/ttf or font/otf) for this window, including title and controls. Uses the current font if FreeType is unavailable or loading fails.", "optional": true}
		]})");
	return 1;
}

int uiEndWindow_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "endWindow",
		"summary": "Close the current panel. Pop styles pushed inside it first."})");
	return 1;
}

int uiText_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "text",
		"summary": "Display unformatted text, up to 256 bytes.",
		"parameters": [
			{"name": "text", "type": "string"},
			{"name": "size", "type": "integer", "description": "Font size in UI pixels, from 8 to 64.", "optional": true},
			{"name": "font", "type": "string", "description": "Root Data node (font/ttf or font/otf) for this text only. Omit to inherit the window font.", "optional": true}
		]})");
	return 1;
}

int uiButton_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "button",
		"summary": "Report a click once on the next tick.",
		"parameters": [
			{"name": "id", "type": "string"},
			{"name": "label", "type": "string"},
			{"name": "width", "type": "number", "description": "Button width in UI pixels. Zero uses the label width.", "optional": true},
			{"name": "height", "type": "number", "description": "Button height in UI pixels. Zero uses the label height.", "optional": true}
		],
		"returns": [{"type": "boolean"}]})");
	return 1;
}

int uiProgressBar_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "progressBar",
		"summary": "Display a read-only bar using the PlotHistogram and FrameBg colors.",
		"parameters": [
			{"name": "fraction", "type": "number", "description": "Value between 0 and 1."},
			{"name": "width", "type": "number", "description": "Width in UI pixels."},
			{"name": "height", "type": "number", "description": "Height in UI pixels."},
			{"name": "label", "type": "string", "description": "Optional overlay text.", "optional": true}
		]})");
	return 1;
}

int uiThumbnail_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "thumbnail",
		"summary": "Show an embedded image by name or a preview of a model or group at frame zero, including hidden models.",
		"parameters": [
			{"name": "node", "type": "scene-script-node or string"},
			{"name": "width", "type": "number", "description": "Width in UI pixels."},
			{"name": "height", "type": "number", "description": "Height in UI pixels."},
			{"name": "id", "type": "string", "description": "Optional unique widget ID to make the preview clickable.", "optional": true},
			{"name": "selected", "type": "boolean", "description": "Outline a selected preview using the CheckMark style color. Defaults to false.", "optional": true},
			{"name": "tooltip", "type": "string", "description": "Text shown on hover, including for previews without a widget ID.", "optional": true}
		],
		"returns": [{"type": "boolean", "description": "With an ID, report a click once on the next tick. Without an ID, return no values."}]})");
	return 1;
}

int uiCheckbox_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "checkbox",
		"summary": "Return the edited or current checkbox state.",
		"parameters": [
			{"name": "id", "type": "string"},
			{"name": "label", "type": "string"},
			{"name": "value", "type": "boolean"}
		],
		"returns": [{"type": "boolean"}]})");
	return 1;
}

int uiSlider_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "slider",
		"summary": "Return the edited or current slider value within the given range.",
		"parameters": [
			{"name": "id", "type": "string"},
			{"name": "label", "type": "string"},
			{"name": "value", "type": "number"},
			{"name": "min", "type": "number"},
			{"name": "max", "type": "number"}
		],
		"returns": [{"type": "number"}]})");
	return 1;
}

int uiSameLine_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "sameLine",
		"summary": "Place the next widget on the same line."})");
	return 1;
}

int uiSeparator_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "separator",
		"summary": "Draw a separator."})");
	return 1;
}

int uiPushStyleVar_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "pushStyleVar",
		"summary": "Push an ImGui style variable by name without the ImGuiStyleVar_ prefix. Supply y only for vector variables.",
		"parameters": [
			{"name": "name", "type": "string"},
			{"name": "x", "type": "number"},
			{"name": "y", "type": "number", "optional": true}
		]})");
	return 1;
}

int uiPopStyleVar_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "popStyleVar",
		"summary": "Restore the previous style variable."})");
	return 1;
}

int uiPushStyleColor_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "pushStyleColor",
		"summary": "Push a color by name without the ImGuiCol_ prefix. Components are in [0, 1]. Alpha defaults to 1.",
		"parameters": [
			{"name": "name", "type": "string"},
			{"name": "r", "type": "number"},
			{"name": "g", "type": "number"},
			{"name": "b", "type": "number"},
			{"name": "a", "type": "number", "optional": true}
		]})");
	return 1;
}

int uiPopStyleColor_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "popStyleColor",
		"summary": "Restore the previous style color."})");
	return 1;
}

int uiPointer_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "pointer",
		"summary": "Read the last rendered UI pointer in tick, including over child panels. Returns nil outside the canvas.",
		"parameters": [{"name": "button", "type": "integer", "description": "Left, middle or right from g_input.MOUSE."}],
		"returns": [
			{"type": "number", "description": "Canvas X."},
			{"type": "number", "description": "Canvas Y."},
			{"type": "boolean", "description": "Pressed."},
			{"type": "boolean", "description": "Down."},
			{"type": "boolean", "description": "Released."}
		]})");
	return 1;
}

int uiSize_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "size",
		"summary": "Read the full scene UI area in the player or Game View. Returns zero dimensions when unavailable.",
		"returns": [
			{"type": "g_vec2", "description": "Width and height in UI pixels."}
		]})");
	return 1;
}

int uiSetViewport_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "setViewport",
		"summary": "Place the 3D view inside the player or Game View for this tick. The default fills the available area.",
		"parameters": [
			{"name": "x", "type": "number", "description": "Left position in UI pixels."},
			{"name": "y", "type": "number", "description": "Top position in UI pixels."},
			{"name": "width", "type": "number", "description": "Width in UI pixels."},
			{"name": "height", "type": "number", "description": "Height in UI pixels."}
		]})");
	return 1;
}

int uiFrameCamera_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "frameCamera",
		"summary": "Frame a model or group with the default Game View camera when the target or viewport size changes. Set the target each tick.",
		"parameters": [
			{"name": "node", "type": "scene-script-node", "description": "Model or group to frame. Omit to frame the visible scene.", "optional": true},
			{"name": "follow", "type": "scene-script-node", "description": "Translate the camera with this node after framing.", "optional": true},
			{"name": "yaw", "type": "number", "description": "Initial orbit angle in radians from +Z towards +X. Defaults to 0.65.", "optional": true},
			{"name": "pitch", "type": "number", "description": "Initial elevation in radians, strictly between -pi/2 and pi/2. Defaults to 0.87.", "optional": true},
			{"name": "keyboardPan", "type": "boolean", "description": "Allow WASD to pan the camera on the horizontal plane relative to the view. Defaults to false.", "optional": true},
			{"name": "orbitSeconds", "type": "number", "description": "Ease from the current view angles to yaw and pitch when changing targets or enabling the orbit. Defaults to zero for an immediate turn.", "optional": true}
		]})");
	return 1;
}

int uiUseGameMenu_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "useGameMenu",
		"summary": "Use script menus for this tick. Escape is passed to the script and the host network menu is hidden.",
		"parameters": [
			{"name": "playing", "type": "boolean", "optional": true, "description": "Mark active play for frame statistics. Defaults to false for menus, loading and pauses."}
		]
	})");
	return 1;
}

int uiLeaderboard_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "leaderboard",
		"summary": "Show the public top ten and signed-in friend rankings in a Scene Player window.",
		"parameters": [
			{"name": "key", "type": "string", "description": "Board ID of 1 to 32 lowercase ASCII letters, digits or underscores."},
			{"name": "legacyScore", "type": "integer", "description": "Ignored for compatibility. Pass nil.", "optional": true},
			{"name": "timeBase", "type": "integer", "description": "Display a race time in milliseconds as timeBase minus score. Score 1 is the lower bound for clamped scores.", "optional": true}
		]})");
	return 1;
}

int uiPublishScore_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "publishScore",
		"summary": "Send the current result at game end if signed in with a gamertag. No window is required.",
		"parameters": [
			{"name": "key", "type": "string", "description": "Board ID used by leaderboard."},
			{"name": "value", "type": "integer", "description": "Round score from 1 to 2147483647."}
		]})");
	return 1;
}

int uiLevelResult_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "levelResult",
		"summary": "Report a completed level attempt to the host without publishing a score.",
		"parameters": [
			{"name": "level", "type": "integer", "description": "Level number from 1 to 999."},
			{"name": "won", "type": "boolean", "description": "True if the player cleared the level."}
		]})");
	return 1;
}

int uiMetricsSettings_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "metricsSettings",
		"summary": "Offer the player metrics checkbox unless the host manages consent.",
		"parameters": [
			{"name": "description", "type": "string", "optional": true, "description": "Explain the game metrics below the checkbox."}
		]
	})");
	return 1;
}

int uiImage_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "image",
		"summary": "Draw an embedded image in the current window layout or at canvas coordinates without reserving layout space.",
		"parameters": [
			{"name": "name", "type": "string", "description": "Image Data node under the scene root."},
			{"name": "width", "type": "number", "description": "Width in UI pixels."},
			{"name": "height", "type": "number", "description": "Height in UI pixels."},
			{"name": "fit", "type": "string", "description": "contain (default), cover (center crop) or stretch.", "optional": true},
			{"name": "x", "type": "number", "description": "Left pixel position. Required outside windows only.", "optional": true},
			{"name": "y", "type": "number", "description": "Top pixel position. Required outside windows only.", "optional": true},
			{"name": "opacity", "type": "number", "description": "Positioned image opacity from 0 to 1.", "optional": true},
			{"name": "overlay", "type": "boolean", "description": "Draw above panels, clipped to the canvas.", "optional": true}
		]
	})");
	return 1;
}

int uiNetworkPlayers_jsonhelp(lua_State *s) {
	lua_pushliteral(s, R"({
		"name": "networkPlayers",
		"summary": "Show room members without the connection controls. Tap the names for the full list.",
		"parameters": []
	})");
	return 1;
}

int uiNetworkSetup_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "networkSetup",
		"summary": "Draw connection controls and the current room members inside the scene UI window.",
		"parameters": [{"name": "mode", "type": "string", "description": "Show only create or join. Omit for both.", "optional": true}]
	})");
	return 1;
}

int uiCloseNetwork_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "closeNetwork",
		"summary": "Ask the player to close its active game connection."
	})");
	return 1;
}

int uiLeaveGame_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "leaveGame",
		"summary": "Ask the standalone player to quit or VoxEdit to leave Game View."
	})");
	return 1;
}

int uiPauseSimulation_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "pauseSimulation",
		"summary": "Skip physics and fixedTick for this update. Call again each tick until play resumes."
	})");
	return 1;
}

void registerUI(lua_State *s) {
	// clang-format off
	static const clua_Reg funcs[] = {
		{"size", uiSize, uiSize_jsonhelp},
		{"pointer", uiPointer, uiPointer_jsonhelp},
		{"useGameMenu", uiUseGameMenu, uiUseGameMenu_jsonhelp},
		{"metricsSettings", uiMetricsSettings, uiMetricsSettings_jsonhelp},
		{"leaderboard", uiLeaderboard, uiLeaderboard_jsonhelp},
		{"levelResult", uiLevelResult, uiLevelResult_jsonhelp},
		{"publishScore", uiPublishScore, uiPublishScore_jsonhelp},
		{"image", uiImage, uiImage_jsonhelp},
		{"networkSetup", uiNetworkSetup, uiNetworkSetup_jsonhelp},
		{"networkPlayers", uiNetworkPlayers, uiNetworkPlayers_jsonhelp},
		{"closeNetwork", uiCloseNetwork, uiCloseNetwork_jsonhelp},
		{"leaveGame", uiLeaveGame, uiLeaveGame_jsonhelp},
		{"pauseSimulation", uiPauseSimulation, uiPauseSimulation_jsonhelp},
		{"setViewport", uiSetViewport, uiSetViewport_jsonhelp},
		{"frameCamera", uiFrameCamera, uiFrameCamera_jsonhelp},
		{"beginWindow", uiBeginWindow, uiBeginWindow_jsonhelp},
		{"endWindow", uiEndWindow, uiEndWindow_jsonhelp},
		{"text", uiText, uiText_jsonhelp},
		{"thumbnail", uiThumbnail, uiThumbnail_jsonhelp},
		{"button", uiButton, uiButton_jsonhelp},
		{"checkbox", uiCheckbox, uiCheckbox_jsonhelp},
		{"slider", uiSlider, uiSlider_jsonhelp},
		{"progressBar", uiProgressBar, uiProgressBar_jsonhelp},
		{"sameLine", uiSameLine, uiSameLine_jsonhelp},
		{"separator", uiSeparator, uiSeparator_jsonhelp},
		{"pushStyleVar", uiPushStyleVar, uiPushStyleVar_jsonhelp},
		{"popStyleVar", uiPopStyleVar, uiPopStyleVar_jsonhelp},
		{"pushStyleColor", uiPushStyleColor, uiPushStyleColor_jsonhelp},
		{"popStyleColor", uiPopStyleColor, uiPopStyleColor_jsonhelp},
		{nullptr, nullptr, nullptr},
	};
	// clang-format on
	clua_registerfuncsglobal(s, funcs, "__meta_scene_script_ui", "g_ui");
}

void instructionLimit(lua_State *s, lua_Debug *) {
	luaL_error(s, "Scene script exceeded instruction limit");
}

#ifdef TRACY_ENABLE
void traceScript(lua_State *s, lua_Debug *ar) {
	if (ar->event == LUA_HOOKCOUNT) {
		instructionLimit(s, ar);
		return;
	}
	if (ar->event == LUA_HOOKCALL) {
		++context(s).traceDepth;
	} else if (ar->event == LUA_HOOKRET) {
		--context(s).traceDepth;
	}
	tracy::LuaHook(s, ar);
}
#endif

core::String aiCommand(lua_State *s, const core::String &request) {
	if (request.size() > 1024) {
		return "error: command too long";
	}
	// Isolate inspection failures from the game's callback and instruction budget.
	lua_pushcfunction(s, [](lua_State *state) {
		lua_getfield(state, LUA_REGISTRYINDEX, AIDebugRegistryKey);
		if (!lua_isfunction(state, -1)) {
			lua_pushliteral(state, "No agents");
			return 1;
		}
		lua_pushstring(state, (const char *)lua_touserdata(state, 1));
		lua_call(state, 1, 1);
		return 1;
	});
	lua_pushlightuserdata(s, (void *)request.c_str());
	lua_sethook(s, instructionLimit, LUA_MASKCOUNT, MaxInstructions);
	const int result = lua_pcall(s, 1, 1, 0);
	lua_sethook(s, nullptr, 0, 0);
	size_t length = 0;
	const char *reply = lua_type(s, -1) == LUA_TSTRING ? lua_tolstring(s, -1, &length) : nullptr;
	core::String response;
	if (!reply || !network::MessageChannel::validPayload(reply, length)) {
		response = "error: invalid or oversized AI response";
	} else if (result != LUA_OK) {
		response = core::String::format("error: %.256s", reply);
	} else {
		response = core::String(reply, length);
	}
	lua_pop(s, 1);
	return response;
}

void updateAIDebugger(lua_State *s, SceneAIDebugger &debugger) {
	if (!debugger.request.empty()) {
		debugger.response = aiCommand(s, debugger.request);
		debugger.request.clear();
	}
	if (!debugger.channel) {
		return;
	}
	debugger.channel->update();
	network::MessageEvent event;
	while (debugger.channel->receive(event)) {
		if (event.type == network::MessageEventType::Message) {
			debugger.channel->send(event.peer, aiCommand(s, event.payload));
			break;
		}
	}
}

int invokeCallback(lua_State *s, const char *name) {
	const int arguments = lua_gettop(s);
	lua_getglobal(s, name);
	if (!lua_isnoneornil(s, -1) && !lua_isfunction(s, -1)) {
		return luaL_error(s, "Expected %s to be a function, got %s", name, luaL_typename(s, -1));
	}
	const bool present = lua_isfunction(s, -1);
	if (present) {
		lua_insert(s, 1);
		lua_call(s, arguments, 0);
	}
	lua_pushboolean(s, present);
	return 1;
}

#ifdef __EMSCRIPTEN__
EM_JS(void, sceneProfile, (char *out), {
	const id = Module["sceneProfile"];
	if (/^[a-f0-9]{32}$/.test(id)) stringToUTF8(id + "-", out, 34);
});
EM_JS(void, sceneSaved, (const char *slot), {
	if (Module["onSceneSaved"]) Module["onSceneSaved"](UTF8ToString(slot));
});
#endif

static constexpr size_t MaxSceneStateBytes = 64 * 1024;

static core::String sceneStatePath(const core::String &identity) {
	core::String folder = "scene-state/";
#ifdef __EMSCRIPTEN__
	char prefix[34] = {};
	sceneProfile(prefix);
	folder += prefix;
#endif
	return folder + core::md5sum((const uint8_t *)identity.c_str(), (uint32_t)identity.size()) + ".dat";
}

static core::String scriptStatePath(const SceneGraph &graph) {
	const SceneGraphNodeData *script = graph.scriptNode();
	if (!script || !script->blobData()) {
		return {};
	}
	const SceneGraphNodeBlobData &source = script->blobData();
	core::String signature = core::md5sum(source->data(), (uint32_t)source->size());
	for (const core::UUID &id : graph.root().children()) {
		const SceneGraphNodeData *module = toDataNode(graph.findNodeByUUID(id));
		if (module && module->isSceneScriptModule() && module->blobData()) {
			const SceneGraphNodeBlobData &blob = module->blobData();
			signature += core::md5sum(blob->data(), (uint32_t)blob->size());
		}
	}
	return sceneStatePath(signature);
}

static bool readSceneData(const core::String &slot, core::Buffer<char> &bytes) {
	const io::FilesystemPtr filesystem = io::filesystem();
	const core::String path = filesystem->homeWritePath(slot);
	if (!io::Filesystem::sysExists(path)) {
		return true;
	}
	const io::FilePtr file = filesystem->open(path, io::FileMode::SysRead);
	const long length = file->length();
	if (length <= 0 || length > (long)MaxSceneStateBytes) {
		return false;
	}
	bytes.resize((size_t)length);
	return file->read(bytes.data(), (int)length) == length;
}

static bool writeSceneData(const core::String &slot, const char *bytes, size_t length) {
	const io::FilesystemPtr filesystem = io::filesystem();
	bool saved = false;
	if (!slot.empty()) {
		const core::String temp = slot + "." + core::UUID::generate().str() + ".tmp";
		const core::String tempPath = filesystem->homeWritePath(temp);
		saved = filesystem->homeWrite(temp, (const uint8_t *)bytes, length) &&
				io::Filesystem::sysRenamePath(tempPath, filesystem->homeWritePath(slot));
		if (!saved) {
			io::Filesystem::sysRemoveFile(tempPath);
		}
#ifdef __EMSCRIPTEN__
		if (saved) {
			sceneSaved(slot.c_str());
		}
#endif
	}
	return saved;
}

static core::String scriptSlot(lua_State *s, const char *suffix = "") {
	const ScriptContext *ctx = activeSceneScript(s);
	luaL_argcheck(s, ctx && !ctx->fixed, 1, "expected a scene script outside fixedTick");
	const core::String &source = ctx->runtime.sceneSource();
	return (source.empty() ? scriptStatePath(ctx->graph) : sceneStatePath(source)) + suffix;
}

static bool readScriptSlot(lua_State *s, const core::String &slot, const char *suffix, core::Buffer<char> &bytes) {
	if (!readSceneData(slot, bytes)) {
		return false;
	}
	// Promote an existing script-based save on the first load from a known location.
	const ScriptContext &ctx = context(s);
	if (!bytes.empty() || ctx.runtime.sceneSource().empty()) {
		return true;
	}
	const core::String previous = scriptStatePath(ctx.graph) + suffix;
	if (previous == slot) {
		return true;
	}
	return readSceneData(previous, bytes) && (bytes.empty() || writeSceneData(slot, bytes.data(), bytes.size()));
}

static int loadSceneState(lua_State *s) {
	const core::String slot = scriptSlot(s);
	core::Buffer<char> data;
	if (!slot.empty() && !readScriptSlot(s, slot, "", data)) {
		lua_pushnil(s);
		lua_pushliteral(s, "read_failed");
		return 2;
	}
	if (data.empty()) {
		lua_pushnil(s);
	} else {
		lua_pushlstring(s, data.data(), data.size());
	}
	return 1;
}

static int saveSceneState(lua_State *s) {
	size_t length;
	const char *bytes = luaL_checklstring(s, 1, &length);
	luaL_argcheck(s, length > 0 && length <= MaxSceneStateBytes, 1, "expected 1 to 65536 bytes");
	lua_pushboolean(s, writeSceneData(scriptSlot(s), bytes, length));
	return 1;
}

static int sceneSetting(lua_State *s, bool write) {
	size_t len;
	const char *key = luaL_checklstring(s, 1, &len);
	luaL_argcheck(s, len > 0 && len <= 64 && core::string::len(key) == len, 1, "invalid setting key");
	const char *value = nullptr;
	if (write) {
		value = luaL_checklstring(s, 2, &len);
		luaL_argcheck(s, len <= 1024 && core::string::len(value) == len, 2, "invalid setting value");
	}
	const core::String slot = scriptSlot(s, ".settings");
	core::Buffer<char> bytes;
	const bool ok = !slot.empty() && readScriptSlot(s, slot, ".settings", bytes);
	const core::String text = bytes.empty() || !ok ? core::String() : core::String(bytes.data(), bytes.size());
	json::Json settings = text.empty() ? json::Json::object() : json::Json::parseStrict(text);
	if (!ok || text.size() != bytes.size() || !settings.isObject()) {
		lua_pushnil(s);
		lua_pushliteral(s, "read_failed");
		return 2;
	}
	if (write) {
		settings.set(key, value);
		const core::String data = settings.dump();
		lua_pushboolean(s, !data.empty() && data.size() <= MaxSceneStateBytes &&
						   writeSceneData(slot, data.c_str(), data.size()));
	} else {
		const json::Json item = settings.get(key);
		lua_pushstring(s, item.isString() ? item.cStr() : nullptr);
	}
	return 1;
}

static int getSetting(lua_State *s) {
	return sceneSetting(s, false);
}

static int setSetting(lua_State *s) {
	return sceneSetting(s, true);
}

static int getSetting_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "getSetting",
		"summary": "Read a local setting for this scene outside fixedTick. Updates at the same location keep their settings.",
		"parameters": [{"name": "key", "type": "string", "description": "Setting name, 1 to 64 bytes."}],
		"returns": [
			{"type": "string", "description": "Saved value or nil if missing.", "optional": true},
			{"type": "string", "description": "read_failed if the settings could not be read.", "optional": true}
		]})");
	return 1;
}

static int setSetting_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "setSetting",
		"summary": "Store a local setting outside fixedTick. Settings are separate from saveState and limited to 64 KiB per scene.",
		"parameters": [
			{"name": "key", "type": "string", "description": "Setting name, 1 to 64 bytes."},
			{"name": "value", "type": "string", "description": "Text up to 1024 bytes. Numbers are stored as text."}
		],
		"returns": [{"type": "boolean", "description": "True if the setting was saved."}]})");
	return 1;
}

static int loadSceneState_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "loadState",
		"summary": "Load the local save for this scene. Updates at the same location keep their save.",
		"returns": [
			{"type": "string", "description": "Saved bytes. Returns nil if there is no save."},
			{"type": "string", "description": "read_failed if an existing save could not be read.", "optional": true}
		]})");
	return 1;
}

static int saveSceneState_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "saveState",
		"summary": "Atomically replace this scene's local save in the player write path.",
		"parameters": [
			{"name": "data", "type": "string", "description": "1 to 65536 bytes to save."}
		],
		"returns": [{"type": "boolean", "description": "True if the save was written."}]})");
	return 1;
}

void registerSceneGraphGlobals(lua_State *s) {
	// clang-format off
	static const clua_Reg sceneGraphFuncs[] = {
		{"align", luaVoxel_scenegraph_align, luaVoxel_scenegraph_align_jsonhelp},
		{"identifyBodyPart", luaVoxel_scenegraph_identifybodypart, luaVoxel_scenegraph_identifybodypart_jsonhelp},
		{"detectBodyPartSide", luaVoxel_scenegraph_detectbodypartside, luaVoxel_scenegraph_detectbodypartside_jsonhelp},
		{"identifyBodyPartSkipMessage", luaVoxel_scenegraph_identifybodypartskipmessage, luaVoxel_scenegraph_identifybodypartskipmessage_jsonhelp},
		{"new", luaVoxel_scenegraph_new_node, luaVoxel_scenegraph_new_node_jsonhelp},
		{"addData", luaVoxel_scenegraph_add_data, luaVoxel_scenegraph_add_data_jsonhelp},
		{"updateTransforms", luaVoxel_scenegraph_updatetransforms, luaVoxel_scenegraph_updatetransforms_jsonhelp},
		{"addAnimation", luaVoxel_scenegraph_addanimation, luaVoxel_scenegraph_addanimation_jsonhelp},
		{"setAnimation", luaVoxel_scenegraph_setanimation, luaVoxel_scenegraph_setanimation_jsonhelp},
		{"duplicateAnimation", luaVoxel_scenegraph_duplicateanimation, luaVoxel_scenegraph_duplicateanimation_jsonhelp},
		{"hasAnimation", luaVoxel_scenegraph_hasanimation, luaVoxel_scenegraph_hasanimation_jsonhelp},
		{"activeAnimation", luaVoxel_scenegraph_activeanimation, luaVoxel_scenegraph_activeanimation_jsonhelp},
		{"animations", luaVoxel_scenegraph_animations, luaVoxel_scenegraph_animations_jsonhelp},
		{"get", getById, getById_jsonhelp},
		{"getByName", getByName, getByName_jsonhelp},
		{"getByUUID", getByUUID, getByUUID_jsonhelp},
		{"nodeIds", nodeIds, nodeIds_jsonhelp},
		{"modelIds", modelIds, modelIds_jsonhelp},
		{"data", embeddedData, embeddedData_jsonhelp},
		{"module", embeddedModule, embeddedModule_jsonhelp},
		{"simulationEnabled", simulationEnabled, simulationEnabled_jsonhelp},
		{"physicsTriggerEvents", physicsTriggerEvents, physicsTriggerEvents_jsonhelp},
		{"queryAABB", queryAABB, queryAABB_jsonhelp},
		{"querySphere", querySphere, querySphere_jsonhelp},
		{"raycast", raycast, raycast_jsonhelp},
		{"getSetting", getSetting, getSetting_jsonhelp},
		{"setSetting", setSetting, setSetting_jsonhelp},
		{"loadState", loadSceneState, loadSceneState_jsonhelp},
		{"saveState", saveSceneState, saveSceneState_jsonhelp},
		{nullptr, nullptr, nullptr},
	};
	// clang-format on
	clua_registerfuncsglobal(s, sceneGraphFuncs, luaVoxel_metascenegraph(), "g_scenegraph");
}

void registerSceneGraphNodeBindings(lua_State *s, bool sceneScript) {
	// clang-format off
	static const clua_Reg nodeFuncs[] = {
		{"id", nodeId, nodeId_jsonhelp},
		{"name", nodeName, nodeName_jsonhelp},
		{"hide", nodeHide, luaVoxel_scenegraphnode_hide_jsonhelp},
		{"show", nodeShow, luaVoxel_scenegraphnode_show_jsonhelp},
		{"isVisible", nodeIsVisible, luaVoxel_scenegraphnode_isvisible_jsonhelp},
		{"setVisible", nodeSetVisible, luaVoxel_scenegraphnode_setvisible_jsonhelp},
		{"metricGauge", nodeMetricGauge, nodeMetricGauge_jsonhelp},
		{"metricCount", nodeMetricCount, nodeMetricCount_jsonhelp},
		{"playSound", nodePlaySound, luaVoxel_scenegraphnode_playsound_jsonhelp},
		{"emitParticles", nodeEmitParticles, luaVoxel_scenegraphnode_emitparticles_jsonhelp},
		{"uuid", nodeUUID, nodeUUID_jsonhelp},
		{"property", nodeProperty, nodeProperty_jsonhelp},
		{"setProperty", setNodeProperty, luaVoxel_scenegraphnode_setproperty_jsonhelp},
		{"isModel", luaVoxel_scenegraphnode_is_model, luaVoxel_scenegraphnode_is_model_jsonhelp},
		{"isReference", luaVoxel_scenegraphnode_is_modelref, luaVoxel_scenegraphnode_is_modelref_jsonhelp},
		{"isPoint", luaVoxel_scenegraphnode_is_point, luaVoxel_scenegraphnode_is_point_jsonhelp},
		{"isCamera", luaVoxel_scenegraphnode_is_camera, luaVoxel_scenegraphnode_is_camera_jsonhelp},
		{"isParticleEmitter", luaVoxel_scenegraphnode_is_particle_emitter,
		 luaVoxel_scenegraphnode_is_particle_emitter_jsonhelp},
		{"isGroup", luaVoxel_scenegraphnode_is_group, luaVoxel_scenegraphnode_is_group_jsonhelp},
		{"childIds", nodeChildIds, nodeChildIds_jsonhelp},
		{"parentId", nodeParentId, nodeParentId_jsonhelp},
		{"referenceId", nodeReferenceId, nodeReferenceId_jsonhelp},
		{"referenceUUID", luaVoxel_scenegraphnode_referenceuuid, luaVoxel_scenegraphnode_referenceuuid_jsonhelp},
		{"localPosition", nodeLocalPosition, nodeLocalPosition_jsonhelp},
		{"worldPosition", nodeWorldPosition, nodeWorldPosition_jsonhelp},
		{"setLocalPosition", nodeSetLocalPosition, nodeSetLocalPosition_jsonhelp},
		{"localScale", nodeLocalScale, nodeLocalScale_jsonhelp},
		{"setLocalScale", nodeSetLocalScale, nodeSetLocalScale_jsonhelp},
		{"localOrientation", nodeLocalOrientation, nodeLocalOrientation_jsonhelp},
		{"worldOrientation", nodeWorldOrientation, nodeWorldOrientation_jsonhelp},
		{"setLocalOrientation", nodeSetLocalOrientation, nodeSetLocalOrientation_jsonhelp},
		{"applyImpulse", applyImpulse, applyImpulse_jsonhelp},
		{"physicsState", physicsState, physicsState_jsonhelp},
		{"physicsRotation", physicsRotation, physicsRotation_jsonhelp},
		{"physicsContacts", physicsContacts, physicsContacts_jsonhelp},
		{"physicsTrajectory", physicsTrajectory, physicsTrajectory_jsonhelp},
		{"physicsBodyType", physicsBodyType, physicsBodyType_jsonhelp},
		{"physicsColliderBounds", physicsColliderBounds, physicsColliderBounds_jsonhelp},
		{"physicsColliderShape", physicsColliderShape, physicsColliderShape_jsonhelp},
		{"physicsMass", physicsMass, physicsMass_jsonhelp},
		{"physicsBounciness", physicsBounciness, physicsBounciness_jsonhelp},
		{"physicsFriction", physicsFriction, physicsFriction_jsonhelp},
		{"physicsStepUp", physicsStepUp, physicsStepUp_jsonhelp},
		{"physicsCollisionGroup", physicsCollisionGroup, physicsCollisionGroup_jsonhelp},
		{"physicsCollisionLayers", physicsCollisionLayers, physicsCollisionLayers_jsonhelp},
		{"physicsCollisionMask", physicsCollisionMask, physicsCollisionMask_jsonhelp},
		{"resetPhysicsBody", resetPhysicsBody, resetPhysicsBody_jsonhelp},
		{nullptr, nullptr, nullptr},
	};
	static const clua_Reg sceneScriptNodeFuncs[] = {
		{"detachUnsupported", detachUnsupported, detachUnsupported_jsonhelp},
		{"sampleLocalTransform", nodeSampleLocalTransform, nodeSampleLocalTransform_jsonhelp},
		{"volume", nodeVolume, nodeVolume_jsonhelp},
		{"palette", nodePalette, nodePalette_jsonhelp},
		{nullptr, nullptr, nullptr},
	};
	static const clua_Reg generatorNodeFuncs[] = {
		{"clone", luaVoxel_scenegraphnode_clone, luaVoxel_scenegraphnode_clone_jsonhelp},
		{"createReference", luaVoxel_scenegraphnode_createreference, luaVoxel_scenegraphnode_createreference_jsonhelp},
		{"volume", nodeVolume, luaVoxel_scenegraphnode_volume_jsonhelp},
		{"palette", nodePalette, luaVoxel_scenegraphnode_palette_jsonhelp},
		{"normalPalette", luaVoxel_scenegraphnode_normalpalette, luaVoxel_scenegraphnode_normalpalette_jsonhelp},
		{"setNormalPalette", luaVoxel_scenegraphnode_setnormalpalette,
		 luaVoxel_scenegraphnode_setnormalpalette_jsonhelp},
		{"hasNormalPalette", luaVoxel_scenegraphnode_hasnormalpalette,
		 luaVoxel_scenegraphnode_hasnormalpalette_jsonhelp},
		{"setName", luaVoxel_scenegraphnode_setname, luaVoxel_scenegraphnode_setname_jsonhelp},
		{"setPalette", luaVoxel_scenegraphnode_setpalette, luaVoxel_scenegraphnode_setpalette_jsonhelp},
		{"removeUnusedColors", luaVoxel_scenegraphnode_removeunusedcolors,
		 luaVoxel_scenegraphnode_removeunusedcolors_jsonhelp},
		{"setPivot", luaVoxel_scenegraphnode_setpivot, luaVoxel_scenegraphnode_setpivot_jsonhelp},
		{"setIKConstraint", luaVoxel_scenegraphnode_setikconstraint, luaVoxel_scenegraphnode_setikconstraint_jsonhelp},
		{"ikConstraint", luaVoxel_scenegraphnode_ikconstraint, luaVoxel_scenegraphnode_ikconstraint_jsonhelp},
		{"removeIKConstraint", luaVoxel_scenegraphnode_removeikconstraint, luaVoxel_scenegraphnode_removeikconstraint_jsonhelp},
		{"pivot", luaVoxel_scenegraphnode_pivot, luaVoxel_scenegraphnode_pivot_jsonhelp},
		{"numKeyFrames", luaVoxel_scenegraphnode_numkeyframes, luaVoxel_scenegraphnode_numkeyframes_jsonhelp},
		{"region", luaVoxel_scenegraphnode_region, luaVoxel_scenegraphnode_region_jsonhelp},
		{"bounds", luaVoxel_scenegraphnode_bounds, luaVoxel_scenegraphnode_bounds_jsonhelp},
		{"clearSelection", luaVoxel_scenegraphnode_clearselection, luaVoxel_scenegraphnode_clearselection_jsonhelp},
		{"lock", luaVoxel_scenegraphnode_lock, luaVoxel_scenegraphnode_lock_jsonhelp},
		{"unlock", luaVoxel_scenegraphnode_unlock, luaVoxel_scenegraphnode_unlock_jsonhelp},
		{"isLocked", luaVoxel_scenegraphnode_islocked, luaVoxel_scenegraphnode_islocked_jsonhelp},
		{"removeProperty", luaVoxel_scenegraphnode_removeproperty, luaVoxel_scenegraphnode_removeproperty_jsonhelp},
		{"keyFrame", luaVoxel_scenegraphnode_keyframe, luaVoxel_scenegraphnode_keyframe_jsonhelp},
		{"keyFrameForFrame", luaVoxel_scenegraphnode_keyframeforframe,
		 luaVoxel_scenegraphnode_keyframeforframe_jsonhelp},
		{"addKeyFrame", luaVoxel_scenegraphnode_addframe, luaVoxel_scenegraphnode_addframe_jsonhelp},
		{"hasKeyFrameForFrame", luaVoxel_scenegraphnode_hasframe, luaVoxel_scenegraphnode_hasframe_jsonhelp},
		{"removeKeyFrameForFrame", luaVoxel_scenegraphnode_removekeyframeforframe,
		 luaVoxel_scenegraphnode_removekeyframeforframe_jsonhelp},
		{"removeKeyFrame", luaVoxel_scenegraphnode_removekeyframe, luaVoxel_scenegraphnode_removekeyframe_jsonhelp},
		{"__tostring", luaVoxel_scenegraphnode_tostring, nullptr},
		{"__gc", luaVoxel_scenegraphnode_gc, nullptr},
		{nullptr, nullptr, nullptr},
	};
	// clang-format on
	const char *meta = sceneScript ? luaVoxel_metascenescriptnode() : luaVoxel_metascenegraphnode();
	clua_registerfuncs(s, nodeFuncs, meta);
	clua_addfuncs(s, sceneScript ? sceneScriptNodeFuncs : generatorNodeFuncs, meta);
}

int getMap_jsonhelp(lua_State *s) {
	lua_pushliteral(s, R"({
		"name": "getMap",
		"summary": "Poll for a sibling `scene--id.vengi`. SceneGame uses same-origin HTTP on the web and local files on desktop. The map must contain one model with map_id and layout properties.",
		"parameters": [{"name": "id", "type": "string", "description": "1-64 lowercase ASCII letters, digits, underscores or hyphens."}],
		"returns": [{"type": "string", "description": "Layout to validate or nil."},{"type": "string", "description": "pending, ready, failed, busy, invalid or unavailable."}]
	})");
	return 1;
}

int getMap(lua_State *s) {
	const SceneScriptInput *input = context(s).input;
	SceneScriptMap *map = input ? input->map : nullptr;
	size_t len;
	const char *id = luaL_checklstring(s, 1, &len);
	lua_pushnil(s);
	if (!map) {
		lua_pushliteral(s, "unavailable");
		return 2;
	}
	if (len == 0 || len > 64 || strspn(id, "abcdefghijklmnopqrstuvwxyz0123456789_-") != len) {
		lua_pushliteral(s, "invalid");
		return 2;
	}
	if (map->state == SceneScriptMap::State::Idle) {
		map->key = id;
		map->state = SceneScriptMap::State::Requested;
	}
	if (map->key != id) {
		lua_pushliteral(s, "busy");
	} else if (map->state == SceneScriptMap::State::Ready) {
		lua_pop(s, 1);
		lua_pushstring(s, map->model->property("layout").c_str());
		lua_pushliteral(s, "ready");
	} else if (map->state == SceneScriptMap::State::Failed) {
		lua_pushliteral(s, "failed");
	} else {
		lua_pushliteral(s, "pending");
	}
	return 2;
}

int applyMap_jsonhelp(lua_State *s) {
	lua_pushliteral(s, R"({
		"name": "applyMap",
		"summary": "Consume the ready map, copying only its voxels and palette into a model of the same region.",
		"parameters": [{"name": "target", "type": "SceneGraphNode", "description": "Destination model."}],
		"returns": [{"type": "boolean", "description": "True on success."}]
	})");
	return 1;
}

int applyMap(lua_State *s) {
	SceneGraphNode &node = getModelNode(s);
	const SceneScriptInput *input = context(s).input;
	SceneScriptMap *map = input ? input->map : nullptr;
	if (!map || map->state != SceneScriptMap::State::Ready || !node.isModelNode() || node.locked() ||
		node.region() != map->model->region()) {
		lua_pushboolean(s, false);
		return 1;
	}
	SceneScriptNodeChanges &changes = changesFor(s, node.id());
	if (!node.volume()->copyInto(*map->model->volume())) {
		lua_pushboolean(s, false);
		return 1;
	}
	node.setPalette(map->model->palette());
	changes.volume = node.region();
	changes.wholeVolume = true;
	changes.palette = true;
	*map = {};
	lua_pushboolean(s, true);
	return 1;
}

int cancelMap_jsonhelp(lua_State *s) {
	lua_pushliteral(s, R"({
		"name": "cancelMap",
		"summary": "Discard a pending, failed or ready map before requesting another."
	})");
	return 1;
}

int cancelMap(lua_State *s) {
	const SceneScriptInput *input = context(s).input;
	if (input && input->map) {
		*input->map = {};
	}
	return 0;
}

void registerEnvironment(lua_State *s, bool allowHttp) {
	*(ScriptContext **)lua_getextraspace(s) = nullptr;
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

	// clang-format off
	static const luaL_Reg libraries[] = {
		{LUA_TABLIBNAME, luaopen_table},
		{LUA_STRLIBNAME, luaopen_string},
		{LUA_MATHLIBNAME, luaopen_math},
		{LUA_UTF8LIBNAME, luaopen_utf8},
	};
	// clang-format on
	for (const luaL_Reg &library : libraries) {
		luaL_requiref(s, library.name, library.func, 1);
		lua_pop(s, 1);
	}
	clua_mathregister(s);
	clua_varregister(s, true);
	registerRegionBindings(s);
	static const clua_Reg i18nFuncs[] = {
		{"register", registerCatalog, registerCatalog_jsonhelp},
		{"translate", translate, translate_jsonhelp},
		{"translateCtxt", translateCtxt, translateCtxt_jsonhelp},
		{nullptr, nullptr, nullptr},
	};
	clua_registerfuncsglobal(s, i18nFuncs, "__meta_scene_script_i18n", "g_i18n");
	static const clua_Reg mapFuncs[] = {
		{"getMap", getMap, getMap_jsonhelp},
		{"applyMap", applyMap, applyMap_jsonhelp},
		{"cancelMap", cancelMap, cancelMap_jsonhelp},
		{nullptr, nullptr, nullptr},
	};
	if (allowHttp) {
		clua_streamregister(s);
		clua_httpregister(s);
		clua_addfuncs(s, mapFuncs, clua_metahttp());
	} else {
		clua_registerfuncsglobal(s, mapFuncs, clua_metahttp(), "g_http");
	}
	registerInput(s);
	registerHud(s);
	registerUI(s);
	clua_networkregister(s);

	registerSceneGraphGlobals(s);
	registerSceneGraphNodeBindings(s, true);
	// clang-format off
	static const clua_Reg volumeFuncs[] = {
		{"voxel", volumeVoxel, volumeVoxel_jsonhelp},
		{"trace", volumeTrace, volumeTrace_jsonhelp},
		{"visibilityMask", volumeVisibilityMask, volumeVisibilityMask_jsonhelp},
		{"walkPath", volumeWalkPath, volumeWalkPath_jsonhelp},
		{"setVoxel", setVolumeVoxel, setVolumeVoxel_jsonhelp},
		{nullptr, nullptr, nullptr},
	};
	// clang-format on
	clua_registerfuncs(s, volumeFuncs, luaVoxel_metascenescriptvolume());
	// clang-format off
	static const clua_Reg paletteFuncs[] = {
		{"rgba", paletteRGBA, paletteRGBA_jsonhelp},
		{"setColor", setPaletteColor, luaVoxel_palette_setcolor_jsonhelp},
		{nullptr, nullptr, nullptr},
	};
	// clang-format on
	clua_registerfuncs(s, paletteFuncs, luaVoxel_metascenescriptpalette());
}

} // namespace

void resetLuaSceneModuleCache(lua_State *s) {
	lua_pushnil(s);
	lua_setfield(s, LUA_REGISTRYINDEX, SceneModulesRegistryKey);
}

bool sceneScriptApiJsonToStream(io::WriteStream &stream, core::StringSet *globals) {
	lua::LUA lua(false, lua::Libraries::None);
	lua_State *s = lua.state();
	if (!s || !stream.writeString("{", false)) {
		return false;
	}
	registerEnvironment(s, true);
	if (globals != nullptr) {
		clua_collectglobals(s, *globals);
	}
	const struct {
		const char *page;
		const char *meta;
		const char *type;
	} sections[] = {
		{"scene-script-http", clua_metahttp(), "global"},
		{"scene-script-input", luaVoxel_metascenescriptinput(), "global"},
		{"scene-script-i18n", "__meta_scene_script_i18n", "global"},
		{"scene-script-ui", "__meta_scene_script_ui", "global"},
		{"scene-script-hud", luaVoxel_metascenescripthud(), "global"},
		{"scene-script-network", clua_metanet(), "global"},
		{"scene-script-node", luaVoxel_metascenescriptnode(), "metatable"},
		{"scene-script-volume", luaVoxel_metascenescriptvolume(), "metatable"},
		{"scene-script-palette", luaVoxel_metascenescriptpalette(), "metatable"},
	};
	const char *separator = "";
	for (const auto &section : sections) {
		if (!stream.writeString(
				core::String::format("%s\"%s\":{\"type\":\"%s\",\"methods\":[", separator, section.page, section.type),
				false)) {
			return false;
		}
		luaL_getmetatable(s, section.meta);
		bool firstMethod = true;
		if (!lua_istable(s, -1) || !clua_writejsonmethods(s, section.meta, stream, firstMethod) ||
			!stream.writeString("]}", false)) {
			return false;
		}
		lua_pop(s, 1);
		separator = ",";
	}
	return stream.writeString("}", false);
}

void SceneGraphScript::reset() {
	_lua.shutdown();
	_dictionary.deallocate();
	beginUpdate();
	_hud.clear();
	_error.clear();
	_loaded = false;
	_hasTick = true;
	_hasFixedTick = false;
	_failed = false;
}

void SceneGraphScript::beginUpdate() {
	_changes.reset();
	_events.clear();
	_editVoxels = 0;
}

bool SceneGraphScript::call(int arguments, int results) {
	lua_State *s = _lua.state();
	const int handler = lua_gettop(s) - arguments;
	lua_pushcfunction(s, [](lua_State *state) {
		const char *message = lua_tostring(state, 1);
		luaL_traceback(state, state, message ? message : "Scene script error", 1);
		return 1;
	});
	lua_insert(s, handler);
	lua_Hook hook = instructionLimit;
	int mask = LUA_MASKCOUNT;
#ifdef TRACY_ENABLE
	if (tracy::GetProfiler().IsConnected()) {
		hook = traceScript;
		mask |= LUA_MASKCALL | LUA_MASKRET;
	}
#endif
	lua_sethook(s, hook, mask, MaxInstructions);
	const int result = lua_pcall(s, arguments, results, handler);
	lua_remove(s, handler);
	lua_sethook(s, nullptr, 0, 0);
#ifdef TRACY_ENABLE
	// Lua skips return hooks when an error unwinds the stack.
	while (context(s).traceDepth > 0) {
		lua_Debug end{};
		end.event = LUA_HOOKRET;
		traceScript(s, &end);
	}
#endif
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

bool SceneGraphScript::open(bool allowHttp) {
	_lua.setMemoryLimit(MaxMemoryBytes);
	if (!_lua.resetState()) {
		_error = "Failed to initialize scene Lua state";
		_failed = true;
		return false;
	}

	lua_State *s = _lua.state();
	registerEnvironment(s, allowHttp);
	return true;
}

bool SceneGraphScript::runScript(const SceneGraphNodeBlobData &blob, double dt, double now, FrameIndex frame) {
	lua_State *s = _lua.state();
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
		lua_pushcfunction(s, [](lua_State *state) {
			invokeCallback(state, "init");
			lua_getglobal(state, "fixedTick");
			lua_pushboolean(state, !lua_isnil(state, -1));
			return 1;
		});
		if (!call(0, 1)) {
			return false;
		}
		_hasFixedTick = lua_toboolean(s, -1);
		lua_pop(s, 1);
	}
	if (!_hasTick) {
		return true;
	}

	lua_pushcfunction(s, [](lua_State *state) { return invokeCallback(state, "tick"); });
	lua_pushnumber(s, dt);
	lua_pushnumber(s, now);
	lua_pushinteger(s, frame);
	if (!call(3, 1)) {
		return false;
	}
	_hasTick = lua_toboolean(s, -1);
	lua_pop(s, 1);
	return true;
}

bool SceneGraphScript::tick(SceneGraph &sceneGraph, const SceneGraphNodeBlobData &blob, double deltaSeconds,
							double nowSeconds, FrameIndex frameIdx, const SceneScriptInput *input,
							network::MessageChannel *channel, bool fixed, SceneAIDebugger *aiDebugger) {
	if (_failed || (!_loaded && !open(input && input->allowHttp))) {
		return false;
	}
	if (fixed && !_hasFixedTick) {
		return true;
	}
	if (!fixed && (_hasTick || _hasFixedTick)) {
		_hud.clear();
	}
	lua_State *s = _lua.state();
	ScriptContext ctx(s, _runtime, sceneGraph, _changes, _events, _hud, _dictionary, _editVoxels, frameIdx, input, channel);
	ctx.fixed = fixed;
	bool success;
	if (fixed) {
		lua_pushcfunction(s, [](lua_State *state) { return invokeCallback(state, "fixedTick"); });
		lua_pushnumber(s, deltaSeconds);
		success = call(1);
	} else {
		success = runScript(blob, deltaSeconds, nowSeconds, frameIdx);
		if (success && aiDebugger) {
			updateAIDebugger(s, *aiDebugger);
		}
	}
	if (success && (ctx.inWindow || ctx.styleVars || ctx.styleColors)) {
		_error = "Unbalanced g_ui window or style stack";
		_failed = true;
		success = false;
	}
	if (!success) {
		_hud.clear();
	}
	_editVoxels = ctx.editVoxels;
#ifdef TRACY_ENABLE
	tracy::Profiler::PlotData("Scene script query work", (int64_t)(MaxQueryWork - ctx.remainingWork));
#endif
	return success && (fixed || _hasTick);
}

} // namespace scenegraph
