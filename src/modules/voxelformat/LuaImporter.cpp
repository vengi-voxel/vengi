/**
 * @file
 */

#include "LuaImporter.h"
#include "VolumeFormat.h"
#include "app/App.h"
#include "image/Image.h"
#include "io/FilesystemArchive.h"
#include "io/StreamArchive.h"
#include "palette/Palette.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphLUA.h"
#include "scenegraph/SceneGraphUtil.h"
#include "voxelutil/ImageUtils.h"

namespace voxelformat {

const char *luaImporterMeta() {
	return "__meta_importer";
}

namespace {

using namespace scenegraph;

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
	const image::Image* image = clua_toimage(s, 1);
	const palette::Palette *palette = luaVoxel_toPalette(s, 2);
	const int thickness = (int)luaL_optinteger(s, 3, 1);
	voxel::RawVolume* v = voxelutil::importAsPlane(image, *palette, thickness);
	if (v == nullptr) {
		return clua_error(s, "Failed to import image as plane");
	}
	scenegraph::SceneGraph* sceneGraph = luaVoxel_scenegraph(s);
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
	if (!sceneGraph->hasNode((int)parentArg)) {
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

} // namespace

void registerLuaImportBindings(lua_State *s) {
	static const clua_Reg importerFuncs[] = {
		{"palette", luaVoxel_load_palette, luaVoxel_load_palette_jsonhelp},
		{"image", luaVoxel_load_image, luaVoxel_load_image_jsonhelp},
		{"scene", luaVoxel_import_scene, luaVoxel_import_scene_jsonhelp},
		{"imageAsPlane", luaVoxel_import_imageasplane, luaVoxel_import_imageasplane_jsonhelp},
		{nullptr, nullptr, nullptr}
	};
	clua_registerfuncsglobal(s, importerFuncs, luaImporterMeta(), "g_import");
}

} // namespace voxelformat
