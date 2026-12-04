/**
 * @file
 */

#include "ThreeMFFormat.h"
#include "color/ColorUtil.h"
#include "core/ConfigVar.h"
#include "core/IProgress.h"
#include "core/Log.h"
#include "core/ScopedPtr.h"
#include "core/StringUtil.h"
#include "util/XMLUtil.h"
#include "core/Var.h"
#include "core/collection/DynamicArray.h"
#include "core/collection/Map.h"
#include "core/collection/StringMap.h"
#include "image/Image.h"
#include "io/BufferedReadWriteStream.h"
#include "io/ZipArchive.h"
#include "json/JSON.h"
#include "palette/Palette.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNode.h"
#include "scenegraph/SceneGraphUtil.h"
#include "tinyxml2.h"
#include "voxel/RawVolume.h"
#include "voxel/Voxel.h"
#include "voxelutil/VolumeVisitor.h"
#include "math/CoordinateSystemUtil.h"
#include "math/Mat3f.h"
#include "math/Mat3x4f.h"
#include "math/Mat4Ops.h"
#include "math/Constants.h"
#include "math/Quatf.h"
#include "math/Scalar.h"
#include <stdio.h>

namespace voxelformat {

namespace threemf {

constexpr const char *CoreNs = "http://schemas.microsoft.com/3dmanufacturing/core/2015/02";
constexpr const char *MaterialNs = "http://schemas.microsoft.com/3dmanufacturing/material/2015/02";
constexpr const char *VolumetricNs = "http://schemas.3mf.io/3dmanufacturing/volumetric/2022/01";
constexpr const char *RelNs = "http://schemas.openxmlformats.org/package/2006/relationships";
constexpr const char *TypesNs = "http://schemas.openxmlformats.org/package/2006/content-types";
constexpr const char *ModelRel = "http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel";
constexpr const char *TextureRel = "http://schemas.microsoft.com/3dmanufacturing/2013/01/3dtexture";
constexpr const char *ModelPart = "3D/3dmodel.model";

core::String normalizeZipPath(const core::String &path) {
	core::DynamicArray<core::String> parts;
	core::string::splitString(path, parts, "/");
	core::DynamicArray<core::String> stack;
	for (const core::String &seg : parts) {
		if (seg.empty() || seg == ".") {
			continue;
		}
		if (seg == "..") {
			if (!stack.empty()) {
				stack.pop();
			}
			continue;
		}
		stack.push_back(seg);
	}
	core::String out;
	for (size_t i = 0; i < stack.size(); ++i) {
		if (i > 0) {
			out += "/";
		}
		out += stack[i];
	}
	return out;
}

core::String partPath(const char *target) {
	core::String path(target != nullptr ? target : "");
	core::string::replaceAllChars(path, '\\', '/');
	while (!path.empty() && path[0] == '/') {
		path = path.substr(1);
	}
	return normalizeZipPath(path);
}

core::String resolvePartPath(const io::ArchivePtr &zip, const core::String &currentPart, const core::String &target) {
	if (target.empty()) {
		return currentPart;
	}
	core::String raw = target;
	core::string::replaceAllChars(raw, '\\', '/');
	if (raw[0] == '/') {
		return partPath(raw.c_str());
	}
	const core::String dir = core::string::extractDir(currentPart);
	const core::String joined = normalizeZipPath(dir + raw);
	if (!joined.empty() && zip->exists(joined)) {
		return joined;
	}
	return partPath(raw.c_str());
}

bool writeAll(io::SeekableWriteStream &stream, const char *text) {
	return stream.writeString(text, false);
}

uint8_t linear8(uint8_t srgb) {
	return (uint8_t)(color::srgbToLinear(srgb) * 255.0 + 0.5);
}

uint8_t srgb8(uint8_t linear) {
	return (uint8_t)(color::linearToSrgb((float)linear / 255.0f) * 255.0f + 0.5f);
}

math::Vec3f to3mf(const math::Vec3f &pos, const math::Vec3f &scale) {
	const math::Vec3f s = pos * scale;
	return math::Vec3f(s.x, -s.z, s.y);
}

math::Vec3f from3mf(const math::Vec3f &pos) {
	return math::Vec3f(pos.x, pos.z, -pos.y);
}

size_t countChildElements(const tinyxml2::XMLElement *parent) {
	size_t count = 0;
	for (const tinyxml2::XMLElement *child = parent->FirstChildElement(); child != nullptr;
		 child = child->NextSiblingElement()) {
		++count;
	}
	return count;
}

bool parseFloats(const char *text, float *out, int n) {
	if (text == nullptr) {
		return false;
	}
	const char *cursor = text;
	for (int i = 0; i < n; ++i) {
		if (!core::string::parseReal(&cursor, &out[i])) {
			return false;
		}
	}
	return true;
}

// 3MF writes a row-major 4x3 row-vector affine matrix: m00 m01 m02 m10 m11 m12 m20 m21 m22 m30 m31 m32.
// A point [x y z 1] * M transforms as:
//   x' = x*m00 + y*m10 + z*m20 + m30
//   y' = x*m01 + y*m11 + z*m21 + m31
//   z' = x*m02 + y*m12 + z*m22 + m32
bool parseMatrix(const char *text, math::Mat3x4f &out) {
	float v[12];
	if (!parseFloats(text, v, 12)) {
		return false;
	}
	out = math::Mat3x4f(math::Vec4f(v[0], v[1], v[2], v[9]), math::Vec4f(v[3], v[4], v[5], v[10]),
						math::Vec4f(v[6], v[7], v[8], v[11]));
	return true;
}

math::Mat4f toMat4(const math::Mat3x4f &m) {
	return math::Mat4f(math::Vec4f(m[0].x, m[0].y, m[0].z, 0.0f), math::Vec4f(m[1].x, m[1].y, m[1].z, 0.0f),
					   math::Vec4f(m[2].x, m[2].y, m[2].z, 0.0f), math::Vec4f(m[0].w, m[1].w, m[2].w, 1.0f));
}

bool isIdentityMat4(const math::Mat4f &m) {
	return math::equal(m, math::Mat4f::identity(), 0.0001f);
}

bool diagonalVolume(const math::Mat3x4f &m) {
	return math::abs(m[1].x) < 0.0001f && math::abs(m[2].x) < 0.0001f && math::abs(m[0].y) < 0.0001f &&
		   math::abs(m[2].y) < 0.0001f && math::abs(m[0].z) < 0.0001f && math::abs(m[1].z) < 0.0001f &&
		   math::abs(m[0].x) > 0.0000001f && math::abs(m[1].y) > 0.0000001f && math::abs(m[2].z) > 0.0000001f;
}

math::Vec3f volumeOrigin(const math::Mat3x4f &m) {
	// shortcut: origin only, one texel is one voxel; a scaled field is not resampled
	return math::Vec3f((float)((double)-m[0].w / (double)m[0].x), (float)((double)-m[2].w / (double)m[2].z),
					   (float)((double)m[1].w / (double)m[1].y));
}

bool readText(io::SeekableReadStream &stream, core::String &out) {
	const int64_t size = stream.size();
	// shortcut: model XML is loaded whole, a streaming parser is the upgrade for multi-gigabyte meshes
	if (size <= 0 || size > 512 * 1024 * 1024) {
		Log::error("3MF part has unexpected size %i", (int)size);
		return false;
	}
	stream.seek(0);
	return stream.readString((int)size, out, false);
}

struct ColorGroup {
	int id = 0;
	core::DynamicArray<color::RGBA> colors;
};

struct ImageStack {
	int id = 0;
	int columns = 0;
	int rows = 0;
	int sheets = 0;
	core::DynamicArray<core::String> paths;
};

struct VolumeColor {
	int id = 0;
	int functionId = 0;
	math::Mat3x4f transform = math::Mat3x4f::identity();
	bool hasTransform = false;
};

struct Tri {
	int v[3] = {0, 0, 0};
	int pid = 0;
	int p1 = 0;
	bool hasP1 = false;
};

struct ComponentRef {
	int objectId = 0;
	core::String path;
	math::Mat3x4f transform = math::Mat3x4f::identity();
};

struct Object3MF {
	int id = 0;
	core::String name;
	int pid = 0;
	int pindex = 0;
	int volumeId = 0;
	bool hasMesh = false;
	core::DynamicArray<math::Vec3f> vertices;
	core::DynamicArray<Tri> tris;
	core::DynamicArray<ComponentRef> components;
};

struct BuildItem {
	int objectId = 0;
	core::String path;
	math::Mat3x4f transform = math::Mat3x4f::identity();
};

struct Model3MF {
	core::DynamicArray<ColorGroup> colors;
	core::DynamicArray<ImageStack> images;
	core::DynamicArray<VolumeColor> volumes;
	core::DynamicArray<Object3MF> objects;
	core::Map<int, size_t> objectIndex;
	core::DynamicArray<BuildItem> items;
	bool sawLevelSet = false;
	core::Map<int, int> functionImage;
};

struct ObjectRefKey {
	core::String part;
	int objectId = 0;
};

struct SlicerItemMeta {
	core::String name;
	int extruder = 0;
};

struct SlicerMetadata {
	core::DynamicArray<color::RGBA> filamentColors;
	core::Map<int, SlicerItemMeta> objects;
	core::Map<uint64_t, SlicerItemMeta> parts;

	static uint64_t partKey(int parentObjId, int partObjId) {
		return ((uint64_t)(uint32_t)parentObjId << 32) | (uint64_t)(uint32_t)partObjId;
	}

	bool colorForExtruder(int extruder, color::RGBA &out) const {
		if (extruder <= 0 || extruder > (int)filamentColors.size()) {
			return false;
		}
		out = filamentColors[extruder - 1];
		return true;
	}
};

const ColorGroup *findColors(const Model3MF &model, int id) {
	for (const ColorGroup &group : model.colors) {
		if (group.id == id) {
			return &group;
		}
	}
	return nullptr;
}

const ImageStack *findImage(const Model3MF &model, int id) {
	for (const ImageStack &image : model.images) {
		if (image.id == id) {
			return &image;
		}
	}
	return nullptr;
}

const VolumeColor *findVolume(const Model3MF &model, int id) {
	for (const VolumeColor &volume : model.volumes) {
		if (volume.id == id) {
			return &volume;
		}
	}
	return nullptr;
}

const Object3MF *findObject(const Model3MF &model, int id) {
	auto iter = model.objectIndex.find(id);
	if (iter != model.objectIndex.end()) {
		return &model.objects[iter->value];
	}
	return nullptr;
}

color::RGBA propertyColor(const Model3MF &model, int pid, int pindex,
						  color::RGBA fallback = color::RGBA(255, 255, 255, 255)) {
	const ColorGroup *group = findColors(model, pid);
	if (group == nullptr || pindex < 0 || pindex >= (int)group->colors.size()) {
		return fallback;
	}
	return group->colors[pindex];
}

bool parseColorGroup(const tinyxml2::XMLElement *element, ColorGroup &group) {
	group.id = element->IntAttribute("id");
	const bool base = !strcmp(util::xmlLocalName(element->Name()), "basematerials");
	for (const tinyxml2::XMLElement *child = element->FirstChildElement(); child != nullptr;
		 child = child->NextSiblingElement()) {
		const char *hex = base ? child->Attribute("displaycolor") : child->Attribute("color");
		if (hex == nullptr) {
			continue;
		}
		group.colors.push_back(color::fromHex(hex));
	}
	return group.id > 0 && !group.colors.empty();
}

bool parseImage(const tinyxml2::XMLElement *element, ImageStack &image) {
	image.id = element->IntAttribute("id");
	const tinyxml2::XMLElement *stack = util::xmlFindChild(element, "imagestack");
	if (stack == nullptr) {
		return false;
	}
	image.columns = stack->IntAttribute("columncount");
	image.rows = stack->IntAttribute("rowcount");
	image.sheets = stack->IntAttribute("sheetcount");
	for (const tinyxml2::XMLElement *sheet = stack->FirstChildElement(); sheet != nullptr;
		 sheet = sheet->NextSiblingElement()) {
		if (strcmp(util::xmlLocalName(sheet->Name()), "imagesheet") != 0) {
			continue;
		}
		const char *path = sheet->Attribute("path");
		if (path == nullptr) {
			return false;
		}
		image.paths.push_back(partPath(path));
	}
	return image.id > 0 && image.columns > 0 && image.rows > 0 && (int)image.paths.size() == image.sheets;
}

bool parseObject(const tinyxml2::XMLElement *element, Object3MF &object) {
	object.id = element->IntAttribute("id");
	if (const char *name = element->Attribute("name")) {
		object.name = name;
	}
	object.pid = element->IntAttribute("pid");
	object.pindex = element->IntAttribute("pindex");
	if (const tinyxml2::XMLElement *mesh = util::xmlFindChild(element, "mesh")) {
		object.hasMesh = true;
		object.volumeId = mesh->IntAttribute("volumeid");
		if (const tinyxml2::XMLElement *vertices = util::xmlFindChild(mesh, "vertices")) {
			object.vertices.reserve(object.vertices.size() + countChildElements(vertices));
			for (const tinyxml2::XMLElement *vertex = vertices->FirstChildElement(); vertex != nullptr;
				 vertex = vertex->NextSiblingElement()) {
				if (strcmp(util::xmlLocalName(vertex->Name()), "vertex") != 0) {
					continue;
				}
				math::Vec3f pos;
				if (vertex->QueryFloatAttribute("x", &pos.x) != tinyxml2::XML_SUCCESS ||
					vertex->QueryFloatAttribute("y", &pos.y) != tinyxml2::XML_SUCCESS ||
					vertex->QueryFloatAttribute("z", &pos.z) != tinyxml2::XML_SUCCESS) {
					return false;
				}
				object.vertices.push_back(pos);
			}
		}
		if (const tinyxml2::XMLElement *tris = util::xmlFindChild(mesh, "triangles")) {
			object.tris.reserve(object.tris.size() + countChildElements(tris));
			for (const tinyxml2::XMLElement *triElem = tris->FirstChildElement(); triElem != nullptr;
				 triElem = triElem->NextSiblingElement()) {
				if (strcmp(util::xmlLocalName(triElem->Name()), "triangle") != 0) {
					continue;
				}
				Tri tri;
				if (triElem->QueryIntAttribute("v1", &tri.v[0]) != tinyxml2::XML_SUCCESS ||
					triElem->QueryIntAttribute("v2", &tri.v[1]) != tinyxml2::XML_SUCCESS ||
					triElem->QueryIntAttribute("v3", &tri.v[2]) != tinyxml2::XML_SUCCESS) {
					return false;
				}
				tri.pid = triElem->IntAttribute("pid");
				tri.hasP1 = triElem->QueryIntAttribute("p1", &tri.p1) == tinyxml2::XML_SUCCESS;
				object.tris.push_back(tri);
			}
		}
	}
	if (const tinyxml2::XMLElement *components = util::xmlFindChild(element, "components")) {
		object.components.reserve(object.components.size() + countChildElements(components));
		for (const tinyxml2::XMLElement *comp = components->FirstChildElement(); comp != nullptr;
			 comp = comp->NextSiblingElement()) {
			if (strcmp(util::xmlLocalName(comp->Name()), "component") != 0) {
				continue;
			}
			ComponentRef ref;
			ref.objectId = comp->IntAttribute("objectid");
			if (const char *path = util::xmlFindAttribute(comp, "path")) {
				ref.path = path;
			}
			if (const char *transform = comp->Attribute("transform")) {
				if (!parseMatrix(transform, ref.transform)) {
					return false;
				}
			}
			object.components.push_back(core::move(ref));
		}
	}
	return object.id > 0;
}

bool parseModel(const core::String &xml, Model3MF &model) {
	tinyxml2::XMLDocument doc;
	if (doc.Parse(xml.c_str(), xml.size()) != tinyxml2::XML_SUCCESS) {
		Log::error("Failed to parse 3MF model: %s", doc.ErrorStr());
		return false;
	}
	const tinyxml2::XMLElement *root = doc.RootElement();
	if (root == nullptr || strcmp(util::xmlLocalName(root->Name()), "model") != 0) {
		Log::error("3MF model part has no model root");
		return false;
	}
	if (const tinyxml2::XMLElement *resources = util::xmlFindChild(root, "resources")) {
		for (const tinyxml2::XMLElement *child = resources->FirstChildElement(); child != nullptr;
			 child = child->NextSiblingElement()) {
			const char *name = util::xmlLocalName(child->Name());
			if (!strcmp(name, "colorgroup") || !strcmp(name, "basematerials")) {
				ColorGroup group;
				if (parseColorGroup(child, group)) {
					model.colors.push_back(core::move(group));
				}
			} else if (!strcmp(name, "image3d")) {
				ImageStack image;
				if (!parseImage(child, image)) {
					Log::error("Invalid 3MF image3d");
					return false;
				}
				model.images.push_back(core::move(image));
			} else if (!strcmp(name, "functionfromimage3d")) {
				const int id = child->IntAttribute("id");
				const int imageId = child->IntAttribute("image3did");
				if (id > 0 && imageId > 0) {
					model.functionImage.put(id, imageId);
				}
			} else if (!strcmp(name, "volumedata")) {
				VolumeColor volume;
				volume.id = child->IntAttribute("id");
				if (const tinyxml2::XMLElement *color = util::xmlFindChild(child, "color")) {
					volume.functionId = color->IntAttribute("functionid");
					if (const char *transform = color->Attribute("transform")) {
						volume.hasTransform = parseMatrix(transform, volume.transform);
					}
				}
				if (volume.id > 0) {
					model.volumes.push_back(volume);
				}
			} else if (!strcmp(name, "object")) {
				Object3MF object;
				if (!parseObject(child, object)) {
					Log::error("Invalid 3MF object");
					return false;
				}
				model.objectIndex.put(object.id, model.objects.size());
				model.objects.push_back(core::move(object));
			} else if (!strcmp(name, "levelset")) {
				model.sawLevelSet = true;
			}
		}
	}
	if (model.sawLevelSet) {
		// shortcut: levelset shapes are not evaluated, the mesh (or image stack) is the imported geometry
		Log::warn("3MF levelset is not evaluated");
	}
	if (const tinyxml2::XMLElement *build = util::xmlFindChild(root, "build")) {
		for (const tinyxml2::XMLElement *item = build->FirstChildElement(); item != nullptr;
			 item = item->NextSiblingElement()) {
			if (strcmp(util::xmlLocalName(item->Name()), "item") != 0) {
				continue;
			}
			BuildItem buildItem;
			buildItem.objectId = item->IntAttribute("objectid");
			if (const char *path = util::xmlFindAttribute(item, "path")) {
				buildItem.path = path;
			}
			if (const char *transform = item->Attribute("transform")) {
				if (!parseMatrix(transform, buildItem.transform)) {
					return false;
				}
			}
			if (buildItem.objectId > 0) {
				model.items.push_back(core::move(buildItem));
			}
		}
	}
	if (model.objects.empty() && model.items.empty()) {
		Log::error("3MF model has no objects or build items");
		return false;
	}
	return true;
}

struct ModelCache {
	io::ArchivePtr zip;
	core::StringMap<Model3MF *> models;

	explicit ModelCache(const io::ArchivePtr &archive) : zip(archive) {
	}
	~ModelCache() {
		for (const auto &entry : models) {
			delete entry->value;
		}
	}
	ModelCache(const ModelCache &) = delete;
	ModelCache &operator=(const ModelCache &) = delete;

	const Model3MF *load(const core::String &part, core::IProgress *progress = nullptr) {
		auto iter = models.find(part);
		if (iter != models.end()) {
			return iter->value;
		}
		core::progressOrNull(progress).setText(part.c_str());
		core::ScopedPtr<io::SeekableReadStream> stream(zip->readStream(part));
		if (!stream) {
			Log::error("Could not read 3MF model %s", part.c_str());
			return nullptr;
		}
		core::String xml;
		if (!readText(*stream, xml)) {
			return nullptr;
		}
		Model3MF *model = new Model3MF();
		if (!parseModel(xml, *model)) {
			delete model;
			return nullptr;
		}
		models.put(part, model);
		return model;
	}
};

void parseSlicerItemMeta(const tinyxml2::XMLElement *elem, SlicerItemMeta &out) {
	for (const tinyxml2::XMLElement *metaElem = elem->FirstChildElement("metadata"); metaElem != nullptr;
		 metaElem = metaElem->NextSiblingElement("metadata")) {
		const char *key = metaElem->Attribute("key");
		const char *val = metaElem->Attribute("value");
		if (key == nullptr || val == nullptr) {
			continue;
		}
		if (!strcmp(key, "name")) {
			out.name = val;
		} else if (!strcmp(key, "extruder")) {
			out.extruder = core::string::toInt(val);
		}
	}
}

void parseSlicerMetadata(const io::ArchivePtr &zip, SlicerMetadata &meta) {
	if (zip->exists("Metadata/project_settings.config")) {
		core::ScopedPtr<io::SeekableReadStream> stream(zip->readStream("Metadata/project_settings.config"));
		core::String jsonText;
		if (stream && readText(*stream, jsonText)) {
			const json::Json doc = json::Json::parse(jsonText);
			if (doc.isValid() && doc.isObject()) {
				json::Json colors = doc.get("filament_colour");
				if (!colors.isArray() || colors.size() == 0) {
					colors = doc.get("extruder_colour");
				}
				if (colors.isArray()) {
					for (const json::Json entry : colors) {
						if (entry.isString()) {
							const core::String hex = entry.str();
							if (!hex.empty()) {
								meta.filamentColors.push_back(color::fromHex(hex.c_str()));
								continue;
							}
						}
						meta.filamentColors.push_back(color::RGBA(255, 255, 255, 255));
					}
				}
			}
		}
	}

	if (zip->exists("Metadata/model_settings.config")) {
		core::ScopedPtr<io::SeekableReadStream> stream(zip->readStream("Metadata/model_settings.config"));
		core::String xml;
		if (stream && readText(*stream, xml)) {
			tinyxml2::XMLDocument doc;
			if (doc.Parse(xml.c_str(), xml.size()) == tinyxml2::XML_SUCCESS) {
				const tinyxml2::XMLElement *root = doc.RootElement();
				if (root != nullptr) {
					for (const tinyxml2::XMLElement *objElem = root->FirstChildElement("object"); objElem != nullptr;
						 objElem = objElem->NextSiblingElement("object")) {
						const int objId = objElem->IntAttribute("id");
						if (objId <= 0) {
							continue;
						}
						SlicerItemMeta objMeta;
						parseSlicerItemMeta(objElem, objMeta);
						meta.objects.put(objId, objMeta);

						for (const tinyxml2::XMLElement *partElem = objElem->FirstChildElement("part");
							 partElem != nullptr; partElem = partElem->NextSiblingElement("part")) {
							const int partId = partElem->IntAttribute("id");
							if (partId <= 0) {
								continue;
							}
							SlicerItemMeta partMeta;
							parseSlicerItemMeta(partElem, partMeta);
							meta.parts.put(SlicerMetadata::partKey(objId, partId), partMeta);
						}
					}
				}
			}
		}
	}
}

core::String modelPartPath(const io::ArchivePtr &zip) {
	if (zip->exists(ModelPart)) {
		return ModelPart;
	}
	core::ScopedPtr<io::SeekableReadStream> rels(zip->readStream("_rels/.rels"));
	if (rels) {
		core::String xml;
		if (readText(*rels, xml)) {
			tinyxml2::XMLDocument doc;
			if (doc.Parse(xml.c_str(), xml.size()) == tinyxml2::XML_SUCCESS) {
				const tinyxml2::XMLElement *root = doc.RootElement();
				for (const tinyxml2::XMLElement *rel = root ? root->FirstChildElement() : nullptr; rel != nullptr;
					 rel = rel->NextSiblingElement()) {
					const char *type = rel->Attribute("Type");
					const char *target = rel->Attribute("Target");
					if (type != nullptr && target != nullptr && strstr(type, "3dmodel") != nullptr) {
						return partPath(target);
					}
				}
			}
		}
	}
	io::ArchiveFiles files;
	zip->list("*.model", files);
	if (!files.empty()) {
		return files[0].fullPath;
	}
	return "";
}

int colorIndexFor(palette::Palette &palette, core::Map<uint32_t, uint8_t> &known, color::RGBA rgba) {
	rgba.a = 255;
	auto iter = known.find(rgba.rgba);
	if (iter != known.end()) {
		return iter->value;
	}
	if (palette.colorCount() >= palette::PaletteMaxColors) {
		return 0;
	}
	const int idx = palette.colorCount();
	palette.setSize(idx + 1);
	palette.setColor((uint8_t)idx, rgba);
	known.put(rgba.rgba, (uint8_t)idx);
	return idx;
}

bool loadVolume(const io::ArchivePtr &zip, const Model3MF &model, const VolumeColor &volumeColor,
				scenegraph::SceneGraph &sceneGraph, const core::String &name, const math::Mat3x4f &itemTransform,
				int parentNodeId, core::IProgress *progress) {
	auto fn = model.functionImage.find(volumeColor.functionId);
	if (fn == model.functionImage.end()) {
		return false;
	}
	const ImageStack *image = findImage(model, fn->value);
	if (image == nullptr) {
		return false;
	}
	core::IProgress &progressRef = core::progressOrNull(progress);
	progressRef.setText(name.empty() ? "3mf" : name.c_str());
	math::Vec3i lower(0);
	if (volumeColor.hasTransform && diagonalVolume(volumeColor.transform)) {
		const math::Vec3f origin = volumeOrigin(volumeColor.transform);
		lower.x = (int)math::round((double)origin.x);
		lower.y = (int)math::round((double)origin.y);
		lower.z = (int)math::round((double)origin.z);
	}
	const math::Vec3i upper(lower.x + image->columns - 1, lower.y + image->sheets - 1, lower.z + image->rows - 1);
	voxel::RawVolume *volume = new voxel::RawVolume(voxel::Region(lower, upper));
	palette::Palette palette;
	core::Map<uint32_t, uint8_t> known(512);
	bool any = false;
	for (int sheet = 0; sheet < image->sheets; ++sheet) {
		progressRef.setProgress((float)(sheet + 1) / (float)image->sheets);
		core::ScopedPtr<io::SeekableReadStream> stream(zip->readStream(image->paths[sheet]));
		if (!stream) {
			Log::error("Missing 3MF slice %s", image->paths[sheet].c_str());
			delete volume;
			return false;
		}
		const image::ImagePtr slice = image::loadImage(image->paths[sheet], *stream);
		if (!slice || !slice->isLoaded() || slice->width() != image->columns || slice->height() != image->rows) {
			Log::error("3MF slice %s does not match the image stack", image->paths[sheet].c_str());
			delete volume;
			return false;
		}
		for (int row = 0; row < image->rows; ++row) {
			for (int col = 0; col < image->columns; ++col) {
				const color::RGBA sample = slice->colorAt(col, row);
				if (sample.a == 0) {
					continue;
				}
				const color::RGBA rgba(srgb8(sample.r), srgb8(sample.g), srgb8(sample.b), 255);
				const int idx = colorIndexFor(palette, known, rgba);
				volume->setVoxel(lower.x + col, lower.y + sheet, lower.z + row,
								 voxel::createVoxel(palette, (uint8_t)idx));
				any = true;
			}
		}
	}
	if (!any) {
		delete volume;
		return false;
	}
	scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
	node.setName(name.empty() ? "3mf" : name);
	node.setPalette(palette);
	node.setVolume(volume);
	const math::Mat4f vengiMat = math::convertCoordinateSystem(math::CoordinateSystem::ThreeMF,
															   math::CoordinateSystem::Vengi, toMat4(itemTransform));
	if (!isIdentityMat4(vengiMat)) {
		node.transform(0).setLocalMatrix(vengiMat);
	}
	return sceneGraph.emplace(core::move(node), parentNodeId) != InvalidNodeId;
}

bool appendMesh(const Model3MF &model, const Object3MF &object, const math::Mat3x4f &transform,
				color::RGBA fallbackColor, Mesh &mesh) {
	const int n = (int)object.vertices.size();
	if (n <= 0 || object.tris.empty()) {
		return true;
	}
	const bool flipWinding = math::determinant(toMat4(transform)) < 0.0f;
	const int order[3] = {0, flipWinding ? 2 : 1, flipWinding ? 1 : 2};
	bool uniformColor = true;
	for (const Tri &tri : object.tris) {
		if (tri.pid != 0 || tri.hasP1) {
			uniformColor = false;
			break;
		}
	}
	if (uniformColor) {
		const color::RGBA color = propertyColor(model, object.pid, object.pindex, fallbackColor);
		const int base = (int)mesh.vertices.size();
		mesh.vertices.reserve(mesh.vertices.size() + (size_t)n);
		for (int i = 0; i < n; ++i) {
			MeshVertex vertex;
			vertex.pos = from3mf(math::transform(transform, object.vertices[i]));
			vertex.color = color;
			mesh.vertices.push_back(vertex);
		}
		mesh.indices.reserve(mesh.indices.size() + object.tris.size() * 3u);
		for (const Tri &tri : object.tris) {
			if (tri.v[0] < 0 || tri.v[1] < 0 || tri.v[2] < 0 || tri.v[0] >= n || tri.v[1] >= n || tri.v[2] >= n) {
				Log::error("3MF triangle index out of range");
				return false;
			}
			mesh.indices.push_back(base + tri.v[order[0]]);
			mesh.indices.push_back(base + tri.v[order[1]]);
			mesh.indices.push_back(base + tri.v[order[2]]);
		}
		return true;
	}

	core::DynamicArray<math::Vec3f> transformed;
	transformed.reserve((size_t)n);
	for (int i = 0; i < n; ++i) {
		transformed.push_back(from3mf(math::transform(transform, object.vertices[i])));
	}
	mesh.vertices.reserve(mesh.vertices.size() + object.tris.size() * 3u);
	mesh.indices.reserve(mesh.indices.size() + object.tris.size() * 3u);
	for (const Tri &tri : object.tris) {
		if (tri.v[0] < 0 || tri.v[1] < 0 || tri.v[2] < 0 || tri.v[0] >= n || tri.v[1] >= n || tri.v[2] >= n) {
			Log::error("3MF triangle index out of range");
			return false;
		}
		const int pid = tri.pid != 0 ? tri.pid : object.pid;
		const int pindex = tri.hasP1 ? tri.p1 : object.pindex;
		const color::RGBA color = propertyColor(model, pid, pindex, fallbackColor);
		const int base = (int)mesh.vertices.size();
		for (int i = 0; i < 3; ++i) {
			MeshVertex vertex;
			vertex.pos = transformed[tri.v[order[i]]];
			vertex.color = color;
			mesh.vertices.push_back(vertex);
			mesh.indices.push_back(base + i);
		}
	}
	return true;
}

bool importObject(const ThreeMFFormat &format, ModelCache &cache, const SlicerMetadata &slicerMeta,
				  const core::String &part, int objectId, const math::Mat3x4f &transform,
				  scenegraph::SceneGraph &sceneGraph, core::DynamicArray<ObjectRefKey> &stack, int parentNodeId,
				  int slicerParentObjId, const core::String &inheritedName, color::RGBA fallbackColor,
				  core::IProgress *progress, bool (*stop)()) {
	if (stop != nullptr && stop()) {
		return false;
	}
	for (const ObjectRefKey &seen : stack) {
		if (seen.objectId == objectId && seen.part == part) {
			Log::error("3MF component cycle");
			return false;
		}
	}
	const Model3MF *model = cache.load(part, progress);
	if (model == nullptr) {
		return false;
	}
	const Object3MF *object = findObject(*model, objectId);
	if (object == nullptr) {
		Log::error("3MF build item references missing object %i in %s", objectId, part.c_str());
		return false;
	}

	core::String resolvedName = object->name;
	color::RGBA resolvedFallbackColor = fallbackColor;
	int nextSlicerParentObjId = slicerParentObjId;
	if (slicerParentObjId < 0) {
		nextSlicerParentObjId = objectId;
		auto metaIt = slicerMeta.objects.find(objectId);
		if (metaIt != slicerMeta.objects.end()) {
			if (resolvedName.empty() && !metaIt->value.name.empty()) {
				resolvedName = metaIt->value.name;
			}
			if (metaIt->value.extruder > 0) {
				slicerMeta.colorForExtruder(metaIt->value.extruder, resolvedFallbackColor);
			}
		}
	} else {
		auto metaIt = slicerMeta.parts.find(SlicerMetadata::partKey(slicerParentObjId, objectId));
		if (metaIt != slicerMeta.parts.end()) {
			if (resolvedName.empty() && !metaIt->value.name.empty()) {
				resolvedName = metaIt->value.name;
			}
			if (metaIt->value.extruder > 0) {
				slicerMeta.colorForExtruder(metaIt->value.extruder, resolvedFallbackColor);
			}
		}
	}
	if (resolvedName.empty() && !inheritedName.empty()) {
		resolvedName = inheritedName;
	}

	stack.push_back(ObjectRefKey{part, objectId});
	bool ok = true;
	if (object->volumeId != 0 && !format.collectingBounds()) {
		if (const VolumeColor *volume = findVolume(*model, object->volumeId)) {
			if (loadVolume(cache.zip, *model, *volume, sceneGraph, resolvedName, transform, parentNodeId, progress)) {
				stack.pop();
				return true;
			}
			Log::warn("3MF volume %i could not be read, using the mesh", object->volumeId);
		}
	}
	if (object->hasMesh && !object->tris.empty()) {
		Mesh mesh;
		if (format.collectingBounds() && object->volumeId != 0) {
			if (const VolumeColor *volume = findVolume(*model, object->volumeId)) {
				auto fn = model->functionImage.find(volume->functionId);
				const ImageStack *image = fn != model->functionImage.end() ? findImage(*model, fn->value) : nullptr;
				if (image != nullptr) {
					math::Vec3f corner(0.0f);
					math::Vec3f extent((float)image->columns, (float)image->sheets, (float)image->rows);
					if (volume->hasTransform && diagonalVolume(volume->transform)) {
						corner = volumeOrigin(volume->transform);
						extent += corner;
					}
					const float xs[2] = {corner.x, extent.x};
					const float ys[2] = {corner.y, extent.y};
					const float zs[2] = {corner.z, extent.z};
					const math::Mat4f vengiMat = math::convertCoordinateSystem(
						math::CoordinateSystem::ThreeMF, math::CoordinateSystem::Vengi, toMat4(transform));
					for (int xi = 0; xi < 2; ++xi) {
						for (int yi = 0; yi < 2; ++yi) {
							for (int zi = 0; zi < 2; ++zi) {
								MeshVertex vertex;
								vertex.pos = math::Vec3f(vengiMat * math::Vec4f(xs[xi], ys[yi], zs[zi], 1.0f));
								mesh.vertices.push_back(vertex);
							}
						}
					}
				}
			}
		}
		if (format.collectingBounds() && mesh.vertices.empty()) {
			math::Vec3f mins(0.0f);
			math::Vec3f maxs(0.0f);
			bool first = true;
			for (const math::Vec3f &v : object->vertices) {
				const math::Vec3f p = from3mf(math::transform(transform, v));
				if (first) {
					mins = maxs = p;
					first = false;
				} else {
					mins = math::min(mins, p);
					maxs = math::max(maxs, p);
				}
			}
			if (!first) {
				MeshVertex vMin;
				vMin.pos = mins;
				MeshVertex vMax;
				vMax.pos = maxs;
				mesh.vertices.push_back(vMin);
				mesh.vertices.push_back(vMax);
			}
		}
		if (mesh.vertices.empty()) {
			ok = appendMesh(*model, *object, transform, resolvedFallbackColor, mesh);
		}
		if (ok && !mesh.vertices.empty()) {
			const core::String name = resolvedName.empty() ? "3mf" : resolvedName;
			ok = format.importLoadedMesh(name, sceneGraph, core::move(mesh), parentNodeId, progress) != InvalidNodeId;
		}
	} else if (!object->components.empty()) {
		int childParentId = parentNodeId;
		if (object->components.size() > 1u) {
			scenegraph::SceneGraphNode group(scenegraph::SceneGraphNodeType::Group);
			group.setName(resolvedName.empty() ? core::String::format("object_%i", object->id) : resolvedName);
			childParentId = sceneGraph.emplace(core::move(group), parentNodeId);
			if (childParentId == InvalidNodeId) {
				stack.pop();
				return false;
			}
		}
		const core::String childInheritedName = object->components.size() == 1u ? resolvedName : core::String();
		core::StepProgress compSteps(core::progressOrNull(progress), (int)object->components.size());
		for (int ci = 0; ci < (int)object->components.size(); ++ci) {
			const ComponentRef &comp = object->components[ci];
			core::ProgressRange compRange = compSteps.range(ci);
			const core::String compPart = resolvePartPath(cache.zip, part, comp.path);
			const math::Mat3x4f combined = transform * comp.transform;
			if (!importObject(format, cache, slicerMeta, compPart, comp.objectId, combined, sceneGraph, stack,
							  childParentId, nextSlicerParentObjId, childInheritedName, resolvedFallbackColor,
							  &compRange, stop)) {
				ok = false;
				break;
			}
			compRange.setProgress(1.0f);
		}
	}
	stack.pop();
	return ok;
}

struct ExportedObject {
	int meshIndex = 0;
	int meshPart = -1;
	bool volumetric = false;
	int imageId = 0;
	int functionId = 0;
	int volumeId = 0;
	int objectId = 0;
	int firstColorIndex = 0;
	int singleColorIndex = -1;
	core::String name;
	core::String folder;
	core::String componentGroup;
	core::String componentName;
	math::Vec3i lower{0};
	math::Vec3i dim{0};
	int remap[256];
	bool useColor = false;
};

struct AssemblyObject {
	int objectId = 0;
	core::String groupKey;
	core::String name;
	core::DynamicArray<int> childObjectIds;
};

bool writeSlice(io::ZipArchive &zip, const core::String &zipPath, const voxel::RawVolume &volume,
				const palette::Palette &palette, const math::Vec3i &lower, int dimX, int dimZ, int y) {
	core::DynamicArray<uint8_t> pixels;
	pixels.resize((size_t)dimX * (size_t)dimZ * 4u);
	uint8_t *dst = pixels.data();
	for (int z = 0; z < dimZ; ++z) {
		for (int x = 0; x < dimX; ++x) {
			const voxel::Voxel voxel = volume.voxel(lower.x + x, lower.y + y, lower.z + z);
			if (voxel::isAir(voxel.getMaterial())) {
				dst[0] = dst[1] = dst[2] = dst[3] = 0;
			} else {
				const color::RGBA color = palette.color(voxel.getColor());
				dst[0] = linear8(color.r);
				dst[1] = linear8(color.g);
				dst[2] = linear8(color.b);
				dst[3] = 255;
			}
			dst += 4;
		}
	}
	core::ScopedPtr<io::SeekableWriteStream> stream(zip.writeStream(zipPath));
	return stream && image::Image::writePNG(*stream, pixels.data(), dimX, dimZ, 4);
}

struct QuantizedVertexKey {
	int64_t x;
	int64_t y;
	int64_t z;
	bool operator==(const QuantizedVertexKey &o) const {
		return x == o.x && y == o.y && z == o.z;
	}
};

struct QuantizedVertexHash {
	size_t operator()(const QuantizedVertexKey &k) const {
		uint64_t h = (uint64_t)k.x * 73856093ull;
		h ^= (uint64_t)k.y * 19349663ull;
		h ^= (uint64_t)k.z * 83492791ull;
		return (size_t)h;
	}
};

struct ExportTriangle {
	int v0;
	int v1;
	int v2;
	int p1;
};

struct EdgeKeyHash {
	size_t operator()(uint64_t k) const {
		return (size_t)((k ^ (k >> 32)) * 2654435761ull);
	}
};

static inline uint64_t makeUndirKey(int a, int b) {
	const int lo = a < b ? a : b;
	const int hi = a < b ? b : a;
	return ((uint64_t)(uint32_t)lo << 32) | (uint64_t)(uint32_t)hi;
}

struct HalfEdgeEntry {
	int tri;
	int edge;
	int opp;
	bool fwd;
	int next;
};

struct AngleEntry {
	int heIdx;
	double ang;
};

struct VertCorner {
	int tri;
	int corner;
	int next;
};

struct EdgeMap {
	core::DynamicArray<HalfEdgeEntry> halfEdges;
	core::Map<uint64_t, int, 1031, EdgeKeyHash> undirHead;
	core::DynamicArray<uint64_t> undirKeys;

	EdgeMap(size_t triCount) : undirHead(core_max(4096, (int)triCount * 3)) {
		halfEdges.reserve(triCount * 3u);
		undirKeys.reserve(triCount * 2u);
	}
};

static void buildHalfEdges(const core::DynamicArray<ExportTriangle> &triangles, EdgeMap &edgeMap) {
	for (int ti = 0; ti < (int)triangles.size(); ++ti) {
		const ExportTriangle &tri = triangles[ti];
		const int eVerts[3][3] = {
			{tri.v0, tri.v1, tri.v2},
			{tri.v1, tri.v2, tri.v0},
			{tri.v2, tri.v0, tri.v1}
		};
		for (int ei = 0; ei < 3; ++ei) {
			const int u = eVerts[ei][0];
			const int v = eVerts[ei][1];
			const int opp = eVerts[ei][2];
			const uint64_t key = makeUndirKey(u, v);
			auto it = edgeMap.undirHead.find(key);
			int prevHead = -1;
			if (it == edgeMap.undirHead.end()) {
				edgeMap.undirKeys.push_back(key);
			} else {
				prevHead = it->value;
			}
			const int heIdx = (int)edgeMap.halfEdges.size();
			edgeMap.halfEdges.push_back(HalfEdgeEntry{ti, ei, opp, u < v, prevHead});
			edgeMap.undirHead.put(key, heIdx);
		}
	}
}

static bool sortEdgeHalfEdges(const core::DynamicArray<math::Vec3f> &verts,
							  const core::DynamicArray<HalfEdgeEntry> &halfEdges,
							  const core::DynamicArray<int> &inc, int lo, int hi,
							  core::DynamicArray<AngleEntry> &ordered) {
	const math::Vec3f diff = verts[hi] - verts[lo];
	if (math::dot(diff, diff) <= math::epsilonSqf) {
		return false;
	}
	const math::Vec3f d = math::normalize(diff);
	const math::Vec3f ref =
		math::abs(d.x) < 0.9f ? math::Vec3f(1.0f, 0.0f, 0.0f) : math::Vec3f(0.0f, 1.0f, 0.0f);
	const math::Vec3f b1 = math::normalize(math::cross(d, ref));
	const math::Vec3f b2 = math::cross(d, b1);

	ordered.clear();
	ordered.reserve(inc.size());
	for (int heIdx : inc) {
		const math::Vec3f vOpp = verts[halfEdges[heIdx].opp] - verts[lo];
		const math::Vec3f perp = vOpp - d * math::dot(vOpp, d);
		const math::Vec3f w = math::dot(perp, perp) > math::epsilonSqf ? math::normalize(perp) : b1;
		const double ang = math::atan((double)math::dot(w, b2), (double)math::dot(w, b1));
		ordered.push_back(AngleEntry{heIdx, ang});
	}
	for (size_t i = 1; i < ordered.size(); ++i) {
		const AngleEntry k = ordered[i];
		size_t j = i;
		while (j > 0 && ordered[j - 1].ang > k.ang) {
			ordered[j] = ordered[j - 1];
			--j;
		}
		ordered[j] = k;
	}
	return true;
}

static void splitNonManifoldFans(core::DynamicArray<math::Vec3f> &verts,
								 core::DynamicArray<ExportTriangle> &triangles) {
	if (triangles.empty() || verts.empty()) {
		return;
	}

	EdgeMap edgeMap(triangles.size());
	buildHalfEdges(triangles, edgeMap);

	core::DynamicArray<int> twin;
	twin.resize(triangles.size() * 3u);
	twin.fill(-1);

	core::DynamicArray<int> inc;
	core::DynamicArray<AngleEntry> ordered;
	for (const uint64_t key : edgeMap.undirKeys) {
		auto it = edgeMap.undirHead.find(key);
		if (it == edgeMap.undirHead.end()) {
			continue;
		}
		inc.clear();
		for (int heIdx = it->value; heIdx >= 0; heIdx = edgeMap.halfEdges[heIdx].next) {
			inc.push_back(heIdx);
		}
		if (inc.size() == 2u) {
			const HalfEdgeEntry &h0 = edgeMap.halfEdges[inc[0]];
			const HalfEdgeEntry &h1 = edgeMap.halfEdges[inc[1]];
			if (h0.fwd != h1.fwd) {
				twin[(size_t)h0.tri * 3u + (size_t)h0.edge] = h1.tri * 3 + h1.edge;
				twin[(size_t)h1.tri * 3u + (size_t)h1.edge] = h0.tri * 3 + h0.edge;
			}
		} else if (inc.size() >= 4u && (inc.size() % 2u) == 0u) {
			const int lo = (int)(uint32_t)(key >> 32);
			const int hi = (int)(uint32_t)(key & 0xffffffffull);
			if (!sortEdgeHalfEdges(verts, edgeMap.halfEdges, inc, lo, hi, ordered)) {
				continue;
			}
			const size_t n = ordered.size();
			for (size_t idx = 0; idx < n; ++idx) {
				const HalfEdgeEntry &cur = edgeMap.halfEdges[ordered[idx].heIdx];
				if (!cur.fwd) {
					const HalfEdgeEntry &nxt = edgeMap.halfEdges[ordered[(idx + 1u) % n].heIdx];
					if (nxt.fwd) {
						twin[(size_t)cur.tri * 3u + (size_t)cur.edge] = nxt.tri * 3 + nxt.edge;
						twin[(size_t)nxt.tri * 3u + (size_t)nxt.edge] = cur.tri * 3 + cur.edge;
					}
				}
			}
		}
	}

	const int origVertCount = (int)verts.size();
	core::DynamicArray<int> vertHead;
	vertHead.resize(origVertCount);
	vertHead.fill(-1);
	core::DynamicArray<VertCorner> vertCorners;
	vertCorners.reserve(triangles.size() * 3u);
	for (int ti = 0; ti < (int)triangles.size(); ++ti) {
		const int tv[3] = {triangles[ti].v0, triangles[ti].v1, triangles[ti].v2};
		for (int ci = 0; ci < 3; ++ci) {
			const int vi = tv[ci];
			const int entryIdx = (int)vertCorners.size();
			vertCorners.push_back(VertCorner{ti, ci, vertHead[vi]});
			vertHead[vi] = entryIdx;
		}
	}

	core::DynamicArray<VertCorner> incCorners;
	core::DynamicArray<uint8_t> fanVisited;
	core::DynamicArray<int> queue;
	core::DynamicArray<int> component;
	for (int vi = 0; vi < origVertCount; ++vi) {
		incCorners.clear();
		for (int idx = vertHead[vi]; idx >= 0; idx = vertCorners[idx].next) {
			incCorners.push_back(vertCorners[idx]);
		}
		if (incCorners.size() <= 1u) {
			continue;
		}
		fanVisited.resize(incCorners.size());
		fanVisited.fill(0);

		auto findInc = [&incCorners](int tri) -> int {
			for (int k = 0; k < (int)incCorners.size(); ++k) {
				if (incCorners[k].tri == tri) {
					return k;
				}
			}
			return -1;
		};

		bool firstFan = true;
		for (int seed = 0; seed < (int)incCorners.size(); ++seed) {
			if (fanVisited[seed] != 0) {
				continue;
			}
			queue.clear();
			component.clear();
			fanVisited[seed] = 1;
			queue.push_back(seed);
			size_t qHead = 0;
			while (qHead < queue.size()) {
				const int k = queue[qHead++];
				component.push_back(k);
				const int tri = incCorners[k].tri;
				const int ci = incCorners[k].corner;
				const int edges[2] = {ci, (ci + 2) % 3};
				for (int ei = 0; ei < 2; ++ei) {
					const int tw = twin[(size_t)tri * 3u + (size_t)edges[ei]];
					if (tw < 0) {
						continue;
					}
					const int nk = findInc(tw / 3);
					if (nk >= 0 && fanVisited[nk] == 0) {
						fanVisited[nk] = 1;
						queue.push_back(nk);
					}
				}
			}
			if (firstFan) {
				firstFan = false;
			} else {
				const int newVi = (int)verts.size();
				const math::Vec3f copyPos = verts[vi];
				verts.push_back(copyPos);
				for (int k : component) {
					ExportTriangle &tri = triangles[incCorners[k].tri];
					const int ci = incCorners[k].corner;
					if (ci == 0) {
						tri.v0 = newVi;
					} else if (ci == 1) {
						tri.v1 = newVi;
					} else {
						tri.v2 = newVi;
					}
				}
			}
		}
	}
}

} // namespace

bool ThreeMFFormat::writePackage(io::ZipArchive &zip, const scenegraph::SceneGraph &sceneGraph,
								 const ChunkMeshes &meshes, const math::Vec3f &scale, bool withColor, bool volumetric,
								 bool (*stop)()) {
	core::DynamicArray<threemf::ExportedObject> objects;
	objects.reserve(meshes.size());
	size_t maxGlobalColors = 0;
	for (const ChunkMeshExt &meshExt : meshes) {
		const scenegraph::SceneGraphNode &node = sceneGraph.node(meshExt.nodeId);
		maxGlobalColors += (size_t)core_min(sceneGraph.resolvePalette(node).colorCount(), 256);
	}
	core::DynamicArray<color::RGBA> globalColors;
	globalColors.reserve(core_max((size_t)16, maxGlobalColors));
	core::Map<uint32_t, int, 1031> globalColorMap(core_max(16, (int)maxGlobalColors));

	auto registerColors = [&](threemf::ExportedObject &object, const palette::Palette &palette, const uint8_t *used) {
		if (!withColor) {
			return;
		}
		int firstIdx = -1;
		int lastIdx = -1;
		int uniqueInObj = 0;
		for (int i = 0; i < palette.colorCount() && i < 256; ++i) {
			if (used[i] == 0) {
				continue;
			}
			const color::RGBA rgba = palette.color((uint8_t)i);
			int globalIdx = -1;
			auto it = globalColorMap.find(rgba.rgba);
			if (it != globalColorMap.end()) {
				globalIdx = it->value;
			} else {
				globalIdx = (int)globalColors.size();
				globalColors.push_back(rgba);
				globalColorMap.put(rgba.rgba, globalIdx);
			}
			object.remap[i] = globalIdx;
			object.useColor = true;
			if (firstIdx < 0) {
				firstIdx = globalIdx;
				lastIdx = globalIdx;
				uniqueInObj = 1;
			} else if (globalIdx != lastIdx) {
				// Track whether all used palette entries resolve to the same global color
				bool seenEarlier = false;
				for (int j = 0; j < i; ++j) {
					if (object.remap[j] == globalIdx) {
						seenEarlier = true;
						break;
					}
				}
				if (!seenEarlier) {
					++uniqueInObj;
				}
				lastIdx = globalIdx;
			}
		}
		if (firstIdx >= 0) {
			object.firstColorIndex = firstIdx;
			if (uniqueInObj == 1) {
				object.singleColorIndex = firstIdx;
			}
		}
	};

	for (int meshIndex = 0; meshIndex < (int)meshes.size(); ++meshIndex) {
		if (stop != nullptr && stop()) {
			return false;
		}
		const ChunkMeshExt &meshExt = meshes[meshIndex];
		const scenegraph::SceneGraphNode &node = sceneGraph.node(meshExt.nodeId);
		const palette::Palette &palette = sceneGraph.resolvePalette(node);
		const voxel::RawVolume *volume = sceneGraph.resolveVolume(node);
		if (volumetric && volume != nullptr) {
			threemf::ExportedObject object;
			object.meshIndex = meshIndex;
			object.meshPart = -1;
			object.name = meshExt.name;
			for (int i = 0; i < 256; ++i) {
				object.remap[i] = -1;
			}
			uint8_t used[256] = {};
			for (int part = 0; part < voxel::ChunkMesh::Meshes; ++part) {
				const voxel::Mesh *mesh = &meshExt.mesh->mesh[part];
				if (mesh->isEmpty()) {
					continue;
				}
				const voxel::VertexArray &vertices = mesh->getVertexVector();
				for (const voxel::VoxelVertex &vertex : vertices) {
					if (vertex.colorIndex < palette.colorCount()) {
						used[vertex.colorIndex] = 1;
					}
				}
			}
			registerColors(object, palette, used);
			const voxel::Region region = sceneGraph.resolveRegion(node);
			object.dim = region.getDimensionsInVoxels();
			object.lower = region.getLowerCorner();
			if (object.dim.x > 0 && object.dim.y > 0 && object.dim.z > 0) {
				object.volumetric = true;
				object.folder = core::String::format("3D/volumetric/color%i", (int)objects.size());
				for (int y = 0; y < object.dim.y; ++y) {
					if (stop != nullptr && stop()) {
						return false;
					}
					const core::String path =
						core::String::format("%s/sheet%04i.png", object.folder.c_str(), y);
					if (!threemf::writeSlice(zip, path, *volume, palette, object.lower, object.dim.x, object.dim.z, y)) {
						Log::error("Failed to write 3MF slice %s", path.c_str());
						return false;
					}
				}
			}
			objects.push_back(object);
		} else {
			const bool hasOpaque = !meshExt.mesh->mesh[0].isEmpty();
			const core::String componentGroup = node.property("_3mf_component_group");
			const core::String componentName = node.property("_3mf_component_name");
			for (int part = 0; part < voxel::ChunkMesh::Meshes; ++part) {
				const voxel::Mesh *mesh = &meshExt.mesh->mesh[part];
				if (mesh->isEmpty()) {
					continue;
				}
				threemf::ExportedObject object;
				object.meshIndex = meshIndex;
				object.meshPart = part;
				object.name = (part == 1 && hasOpaque && !meshExt.name.empty()) ? (meshExt.name + "_transparent")
																				: meshExt.name;
				object.componentGroup = componentGroup;
				object.componentName = componentName;
				for (int i = 0; i < 256; ++i) {
					object.remap[i] = -1;
				}
				uint8_t used[256] = {};
				const voxel::VertexArray &vertices = mesh->getVertexVector();
				for (const voxel::VoxelVertex &vertex : vertices) {
					if (vertex.colorIndex < palette.colorCount()) {
						used[vertex.colorIndex] = 1;
					}
				}
				registerColors(object, palette, used);
				objects.push_back(object);
			}
		}
	}
	if (objects.empty()) {
		Log::error("No 3MF objects to write");
		return false;
	}

	int nextId = 1;
	int globalColorGroupId = 0;
	if (!globalColors.empty()) {
		globalColorGroupId = nextId++;
	}
	core::DynamicArray<threemf::AssemblyObject> assemblies;
	for (threemf::ExportedObject &object : objects) {
		if (object.volumetric) {
			object.imageId = nextId++;
			object.functionId = nextId++;
			object.volumeId = nextId++;
		}
		object.objectId = nextId++;
		if (!object.componentGroup.empty()) {
			threemf::AssemblyObject *target = nullptr;
			for (threemf::AssemblyObject &assembly : assemblies) {
				if (assembly.groupKey == object.componentGroup) {
					target = &assembly;
					break;
				}
			}
			if (target == nullptr) {
				threemf::AssemblyObject created;
				created.groupKey = object.componentGroup;
				created.name = object.componentName;
				assemblies.push_back(core::move(created));
				target = &assemblies.back();
			}
			target->childObjectIds.push_back(object.objectId);
		}
	}
	for (threemf::AssemblyObject &assembly : assemblies) {
		assembly.objectId = nextId++;
	}

	{
		core::ScopedPtr<io::SeekableWriteStream> types(zip.writeStream("[Content_Types].xml"));
		if (!types) {
			return false;
		}
		if (!types->writeStringFormat(false,
									  "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
									  "<Types xmlns=\"%s\">\n"
									  "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>\n"
									  "<Default Extension=\"model\" ContentType=\"application/vnd.ms-package.3dmanufacturing-3dmodel+xml\"/>\n"
									  "<Default Extension=\"png\" ContentType=\"image/png\"/>\n"
									  "<Override PartName=\"/3D/3dmodel.model\" ContentType=\"application/vnd.ms-package.3dmanufacturing-3dmodel+xml\"/>\n"
									  "</Types>\n",
									  threemf::TypesNs)) {
			return false;
		}
	}
	{
		core::ScopedPtr<io::SeekableWriteStream> rels(zip.writeStream("_rels/.rels"));
		if (!rels || !rels->writeStringFormat(false,
											  "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
											  "<Relationships xmlns=\"%s\">\n"
											  "<Relationship Target=\"/3D/3dmodel.model\" Id=\"rel-1\" Type=\"%s\"/>\n"
											  "</Relationships>\n",
											  threemf::RelNs, threemf::ModelRel)) {
			return false;
		}
	}

	bool anyVolume = false;
	bool anyColor = false;
	int textureRels = 0;
	for (const threemf::ExportedObject &object : objects) {
		anyVolume = anyVolume || object.volumetric;
		anyColor = anyColor || object.useColor;
		if (object.volumetric) {
			textureRels += object.dim.y;
		}
	}
	if (textureRels > 0) {
		core::ScopedPtr<io::SeekableWriteStream> rels(zip.writeStream("3D/_rels/3dmodel.model.rels"));
		if (!rels || !threemf::writeAll(*rels, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n")) {
			return false;
		}
		if (!rels->writeStringFormat(false, "<Relationships xmlns=\"%s\">\n", threemf::RelNs)) {
			return false;
		}
		int rel = 0;
		for (const threemf::ExportedObject &object : objects) {
			if (!object.volumetric) {
				continue;
			}
			for (int y = 0; y < object.dim.y; ++y) {
				if (!rels->writeStringFormat(false, "<Relationship Target=\"/%s/sheet%04i.png\" Id=\"tex%i\" Type=\"%s\"/>\n",
											 object.folder.c_str(), y, rel++, threemf::TextureRel)) {
					return false;
				}
			}
		}
		if (!threemf::writeAll(*rels, "</Relationships>\n")) {
			return false;
		}
	}

	core::ScopedPtr<io::SeekableWriteStream> model(zip.writeStream(threemf::ModelPart));
	if (!model || !threemf::writeAll(*model, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n")) {
		return false;
	}
	if (!model->writeStringFormat(false, "<model unit=\"millimeter\" xml:lang=\"en-US\" xmlns=\"%s\"", threemf::CoreNs)) {
		return false;
	}
	if (anyColor && !model->writeStringFormat(false, " xmlns:m=\"%s\"", threemf::MaterialNs)) {
		return false;
	}
	if (anyVolume && !model->writeStringFormat(false, " xmlns:v=\"%s\"", threemf::VolumetricNs)) {
		return false;
	}
	if (!threemf::writeAll(*model, ">\n<metadata name=\"Application\">vengi</metadata>\n<resources>\n")) {
		return false;
	}

	if (globalColorGroupId > 0) {
		if (!model->writeStringFormat(false, "<m:colorgroup id=\"%i\">\n", globalColorGroupId)) {
			return false;
		}
		for (const color::RGBA rgba : globalColors) {
			const core::String hex = color::toHex(rgba);
			if (!model->writeStringFormat(false, "<m:color color=\"%s\"/>\n", hex.c_str())) {
				return false;
			}
		}
		if (!threemf::writeAll(*model, "</m:colorgroup>\n")) {
			return false;
		}
	}

	for (const threemf::ExportedObject &object : objects) {
		if (stop != nullptr && stop()) {
			return false;
		}
		const ChunkMeshExt &meshExt = meshes[object.meshIndex];
		const scenegraph::SceneGraphNode &node = sceneGraph.node(meshExt.nodeId);
		const math::Vec3f lowerOffset = sceneGraph.resolveRegion(node).getLowerCornerf();
		const math::Mat4f worldMat =
			sceneGraph.transformForFrame(node, 0).calculateWorldMatrix(meshExt.pivot, meshExt.size);
		const bool flipWinding = !object.volumetric && meshExt.applyTransform && math::determinant(worldMat) < 0.0f;
		if (object.volumetric) {
			const float sx = math::abs(scale.x) < 0.0000001f ? 1.0f : scale.x;
			const float sy = math::abs(scale.y) < 0.0000001f ? 1.0f : scale.y;
			const float sz = math::abs(scale.z) < 0.0000001f ? 1.0f : scale.z;
			const double m00 = 1.0 / ((double)object.dim.x * (double)sx);
			// 3MF +Y is -vengi Z, so the row axis scales the other way
			const double m11 = -1.0 / ((double)object.dim.z * (double)sz);
			const double m22 = 1.0 / ((double)object.dim.y * (double)sy);
			const double tx = -(double)object.lower.x / (double)object.dim.x;
			const double ty = -(double)object.lower.z / (double)object.dim.z;
			const double tz = -(double)object.lower.y / (double)object.dim.y;
			if (!model->writeStringFormat(false,
										  "<v:image3d id=\"%i\"><v:imagestack rowcount=\"%i\" columncount=\"%i\" sheetcount=\"%i\">\n",
										  object.imageId, object.dim.z, object.dim.x, object.dim.y)) {
				return false;
			}
			for (int y = 0; y < object.dim.y; ++y) {
				if (!model->writeStringFormat(false, "<v:imagesheet path=\"/%s/sheet%04i.png\"/>\n", object.folder.c_str(),
											  y)) {
					return false;
				}
			}
			if (!model->writeStringFormat(
					false,
					"</v:imagestack></v:image3d>\n"
					"<v:functionfromimage3d id=\"%i\" image3did=\"%i\" filter=\"nearest\" tilestyleu=\"clamp\" "
					"tilestylev=\"clamp\" tilestylew=\"clamp\"/>\n"
					"<v:volumedata id=\"%i\"><v:color functionid=\"%i\" channel=\"color\" minfeaturesize=\"1\" "
					"transform=\"%.9g 0 0 0 %.9g 0 0 0 %.9g %.9g %.9g %.9g\"/></v:volumedata>\n",
					object.functionId, object.imageId, object.volumeId, object.functionId, m00, m11, m22, tx, ty, tz)) {
				return false;
			}
		}

		const core::String name = util::xmlEscape(object.name.c_str());
		if (!model->writeStringFormat(false, "<object id=\"%i\" type=\"model\"", object.objectId)) {
			return false;
		}
		if (!name.empty() && !model->writeStringFormat(false, " name=\"%s\"", name.c_str())) {
			return false;
		}
		if (object.useColor && globalColorGroupId > 0) {
			const int pindex = object.singleColorIndex >= 0 ? object.singleColorIndex : object.firstColorIndex;
			if (!model->writeStringFormat(false, " pid=\"%i\" pindex=\"%i\"", globalColorGroupId, pindex)) {
				return false;
			}
		}
		if (!threemf::writeAll(*model, ">\n<mesh")) {
			return false;
		}
		if (object.volumetric && !model->writeStringFormat(false, " volumeid=\"%i\"", object.volumeId)) {
			return false;
		}
		if (!threemf::writeAll(*model, ">\n<vertices>\n")) {
			return false;
		}
		const int partStart = object.meshPart >= 0 ? object.meshPart : 0;
		const int partEnd = object.meshPart >= 0 ? object.meshPart : (voxel::ChunkMesh::Meshes - 1);
		size_t totalRawVerts = 0;
		size_t totalTris = 0;
		for (int part = partStart; part <= partEnd; ++part) {
			const voxel::Mesh *mesh = &meshExt.mesh->mesh[part];
			if (mesh->isEmpty()) {
				continue;
			}
			const voxel::IndexArray &indices = mesh->getIndexVector();
			if (indices.size() % 3u != 0u) {
				Log::error("3MF export expected triangle indices");
				return false;
			}
			totalRawVerts += mesh->getVertexVector().size();
			totalTris += indices.size() / 3u;
		}

		core::DynamicArray<math::Vec3f> localVerts;
		core::DynamicArray<threemf::ExportTriangle> triangles;
		localVerts.reserve(totalRawVerts);
		triangles.reserve(totalTris);
		core::Map<threemf::QuantizedVertexKey, int, 1031, threemf::QuantizedVertexHash> vertexMap(core_max(4096, (int)totalRawVerts));
		constexpr double QuantScale = 10000.0;

		for (int part = partStart; part <= partEnd; ++part) {
			const voxel::Mesh *mesh = &meshExt.mesh->mesh[part];
			if (mesh->isEmpty()) {
				continue;
			}
			const voxel::VertexArray &vertices = mesh->getVertexVector();
			const voxel::IndexArray &indices = mesh->getIndexVector();
			core::DynamicArray<int> remapVerts;
			remapVerts.resize(vertices.size());
			for (size_t vi = 0; vi < vertices.size(); ++vi) {
				const math::Vec3f localPos = vertices[vi].position + lowerOffset;
				const threemf::QuantizedVertexKey key{
					(int64_t)math::round((double)localPos.x * QuantScale),
					(int64_t)math::round((double)localPos.y * QuantScale),
					(int64_t)math::round((double)localPos.z * QuantScale)
				};
				auto it = vertexMap.find(key);
				if (it != vertexMap.end()) {
					remapVerts[vi] = it->value;
				} else {
					const int idx = (int)localVerts.size();
					localVerts.push_back(localPos);
					vertexMap.put(key, idx);
					remapVerts[vi] = idx;
				}
			}
			for (size_t i = 0; i < indices.size(); i += 3) {
				const int i0 = remapVerts[indices[i]];
				const int i1 = remapVerts[indices[i + (flipWinding ? 2 : 1)]];
				const int i2 = remapVerts[indices[i + (flipWinding ? 1 : 2)]];
				if (i0 == i1 || i1 == i2 || i2 == i0) {
					continue;
				}
				int p1 = 0;
				if (object.useColor) {
					const int colorIndex = vertices[indices[i]].colorIndex;
					p1 = colorIndex < 256 && object.remap[colorIndex] >= 0 ? object.remap[colorIndex] : 0;
				}
				triangles.push_back(threemf::ExportTriangle{i0, i1, i2, p1});
			}
		}

		core::DynamicArray<math::Vec3f> verts3mf;
		verts3mf.reserve(localVerts.size());
		for (const math::Vec3f &localPos : localVerts) {
			math::Vec3f pos = localPos;
			if (!object.volumetric && meshExt.applyTransform) {
				pos = math::Vec3f(worldMat * math::Vec4f(pos, 1.0f));
			}
			verts3mf.push_back(threemf::to3mf(pos, scale));
		}

		if (!object.volumetric) {
			splitNonManifoldFans(verts3mf, triangles);
		}

		for (const math::Vec3f &pos : verts3mf) {
			if (!model->writeStringFormat(false, "<vertex x=\"%.6f\" y=\"%.6f\" z=\"%.6f\"/>\n", pos.x, pos.y, pos.z)) {
				return false;
			}
		}
		if (!threemf::writeAll(*model, "</vertices>\n<triangles>\n")) {
			return false;
		}
		for (const threemf::ExportTriangle &tri : triangles) {
			if (!model->writeStringFormat(false, "<triangle v1=\"%i\" v2=\"%i\" v3=\"%i\"", tri.v0, tri.v1, tri.v2)) {
				return false;
			}
			if (object.useColor && globalColorGroupId > 0 && object.singleColorIndex < 0 &&
				!model->writeStringFormat(false, " pid=\"%i\" p1=\"%i\"", globalColorGroupId, tri.p1)) {
				return false;
			}
			if (!threemf::writeAll(*model, "/>\n")) {
				return false;
			}
		}
		if (!threemf::writeAll(*model, "</triangles>\n</mesh>\n</object>\n")) {
			return false;
		}
	}
	for (const threemf::AssemblyObject &assembly : assemblies) {
		const core::String name = util::xmlEscape(assembly.name.c_str());
		if (!model->writeStringFormat(false, "<object id=\"%i\" type=\"model\"", assembly.objectId)) {
			return false;
		}
		if (!name.empty() && !model->writeStringFormat(false, " name=\"%s\"", name.c_str())) {
			return false;
		}
		if (!threemf::writeAll(*model, ">\n<components>\n")) {
			return false;
		}
		for (int childId : assembly.childObjectIds) {
			if (!model->writeStringFormat(false, "<component objectid=\"%i\"/>\n", childId)) {
				return false;
			}
		}
		if (!threemf::writeAll(*model, "</components>\n</object>\n")) {
			return false;
		}
	}
	if (!threemf::writeAll(*model, "</resources>\n<build>\n")) {
		return false;
	}
	for (const threemf::ExportedObject &object : objects) {
		if (!object.componentGroup.empty()) {
			continue;
		}
		const ChunkMeshExt &meshExt = meshes[object.meshIndex];
		const scenegraph::SceneGraphNode &node = sceneGraph.node(meshExt.nodeId);
		// Mesh vertices are already baked with pivot and world transform. Only the volumetric
		// path keeps local voxels, so the build item carries the full world transform there.
		if (object.volumetric && meshExt.applyTransform) {
			const math::Mat4f vengiMat =
				sceneGraph.transformForFrame(node, 0).calculateWorldMatrix(meshExt.pivot, meshExt.size);
			math::Mat4f scaledMat = vengiMat;
			const math::Vec3f safeScale(math::abs(scale.x) < 0.0000001f ? 1.0f : scale.x,
										math::abs(scale.y) < 0.0000001f ? 1.0f : scale.y,
										math::abs(scale.z) < 0.0000001f ? 1.0f : scale.z);
			if (!math::all(math::epsilonEqual(safeScale, math::Vec3f(1.0f), 0.0001f))) {
				scaledMat = math::scale(safeScale) * vengiMat * math::scale(math::Vec3f(1.0f) / safeScale);
			}
			const math::Mat4f itemMat3mf = math::convertCoordinateSystem(math::CoordinateSystem::Vengi,
																		 math::CoordinateSystem::ThreeMF, scaledMat);
			if (!threemf::isIdentityMat4(itemMat3mf)) {
				if (!model->writeStringFormat(
						false,
						"<item objectid=\"%i\" transform=\"%.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f\"/>\n",
						object.objectId, itemMat3mf[0][0], itemMat3mf[0][1], itemMat3mf[0][2], itemMat3mf[1][0],
						itemMat3mf[1][1], itemMat3mf[1][2], itemMat3mf[2][0], itemMat3mf[2][1], itemMat3mf[2][2],
						itemMat3mf[3][0], itemMat3mf[3][1], itemMat3mf[3][2])) {
					return false;
				}
				continue;
			}
		}
		if (!model->writeStringFormat(false, "<item objectid=\"%i\"/>\n", object.objectId)) {
			return false;
		}
	}
	for (const threemf::AssemblyObject &assembly : assemblies) {
		if (!model->writeStringFormat(false, "<item objectid=\"%i\"/>\n", assembly.objectId)) {
			return false;
		}
	}
	return threemf::writeAll(*model, "</build>\n</model>\n");
}

bool ThreeMFFormat::save(const scenegraph::SceneGraph &sceneGraph, const core::String &filename,
						 const io::ArchivePtr &archive, const SaveContext &ctx) {
	const_cast<scenegraph::SceneGraph &>(sceneGraph).updateTransforms();
	if (core::getVar(cfg::Voxformat3MFOmitTransparent)->boolVal()) {
		bool hasTransparent = false;
		for (auto iter = sceneGraph.beginModel(); iter != sceneGraph.end(); ++iter) {
			const scenegraph::SceneGraphNode &node = *iter;
			const voxel::RawVolume *volume = node.volume();
			if (volume == nullptr) {
				continue;
			}
			const palette::Palette &palette = node.palette();
			voxelutil::visitVolume(*volume, [&](int, int, int, const voxel::Voxel &voxel) {
				if (hasTransparent) {
					return;
				}
				if (voxel::isTransparent(voxel.getMaterial()) || palette.color(voxel.getColor()).a < 255) {
					hasTransparent = true;
				}
			});
			if (hasTransparent) {
				break;
			}
		}
		if (hasTransparent) {
			scenegraph::SceneGraph filtered;
			scenegraph::copySceneGraph(filtered, sceneGraph, 0, true);
			for (auto iter = filtered.beginModel(); iter != filtered.end(); ++iter) {
				scenegraph::SceneGraphNode &node = *iter;
				voxel::RawVolume *volume = node.volume();
				if (volume == nullptr) {
					continue;
				}
				const palette::Palette &palette = node.palette();
				voxelutil::visitVolume(*volume, [volume, &palette](int x, int y, int z, const voxel::Voxel &voxel) {
					if (voxel::isTransparent(voxel.getMaterial()) || palette.color(voxel.getColor()).a < 255) {
						volume->setVoxel(x, y, z, voxel::Voxel());
					}
				});
			}
			filtered.updateTransforms();
			return MeshFormat::save(filtered, filename, archive, ctx);
		}
	}
	return MeshFormat::save(sceneGraph, filename, archive, ctx);
}

bool ThreeMFFormat::saveGroups(const scenegraph::SceneGraph &sceneGraph, const core::String &filename,
							   const io::ArchivePtr &archive, const SaveContext &ctx) {
	const bool volumetric = core::getVar(cfg::Voxformat3MFVolumetric)->boolVal();
	const bool splitByColor = !volumetric && core::getVar(cfg::Voxformat3MFSplitByColor)->boolVal() &&
							  core::getVar(cfg::VoxformatWithColor)->boolVal();
	if (!splitByColor) {
		return MeshFormat::saveGroups(sceneGraph, filename, archive, ctx);
	}

	bool needsSplit = false;
	for (auto iter = sceneGraph.beginModel(); iter != sceneGraph.end(); ++iter) {
		const scenegraph::SceneGraphNode &node = *iter;
		const voxel::RawVolume *volume = node.volume();
		if (volume == nullptr) {
			continue;
		}
		const palette::Palette &palette = node.palette();
		bool seenFirst = false;
		uint32_t firstRgba = 0;
		voxelutil::visitVolume(*volume, [&](int, int, int, const voxel::Voxel &voxel) {
			if (needsSplit) {
				return;
			}
			const uint32_t rgba = palette.color(voxel.getColor()).rgba;
			if (!seenFirst) {
				firstRgba = rgba;
				seenFirst = true;
			} else if (rgba != firstRgba) {
				needsSplit = true;
			}
		});
		if (needsSplit) {
			break;
		}
	}
	if (!needsSplit) {
		return MeshFormat::saveGroups(sceneGraph, filename, archive, ctx);
	}

	scenegraph::SceneGraph splitGraph;
	scenegraph::copySceneGraph(splitGraph, sceneGraph, 0, true);
	core::DynamicArray<int> modelIds;
	for (auto iter = splitGraph.beginModel(); iter != splitGraph.end(); ++iter) {
		modelIds.push_back((*iter).id());
	}

	struct ColorGroupEntry {
		uint32_t rgba;
		int firstIdx;
	};
	for (int origId : modelIds) {
		scenegraph::SceneGraphNode &origNode = splitGraph.node(origId);
		voxel::RawVolume *origVol = origNode.volume();
		if (origVol == nullptr) {
			continue;
		}
		const palette::Palette origPalette = origNode.palette();
		bool usedIdx[palette::PaletteMaxColors] = {};
		voxelutil::visitVolume(*origVol, [&usedIdx](int, int, int, const voxel::Voxel &voxel) {
			usedIdx[voxel.getColor()] = true;
		});
		core::DynamicArray<ColorGroupEntry> distinctColors;
		for (int i = 0; i < origPalette.colorCount() && i < palette::PaletteMaxColors; ++i) {
			if (!usedIdx[i]) {
				continue;
			}
			const uint32_t rgba = origPalette.color((uint8_t)i).rgba;
			bool exists = false;
			for (const ColorGroupEntry &e : distinctColors) {
				if (e.rgba == rgba) {
					exists = true;
					break;
				}
			}
			if (!exists) {
				distinctColors.push_back(ColorGroupEntry{rgba, i});
			}
		}
		if (distinctColors.size() <= 1u) {
			continue;
		}

		const int resolvedParent = splitGraph.parentId(origNode);
		const int origParent = resolvedParent != InvalidNodeId ? resolvedParent : splitGraph.root().id();
		const core::String baseName = origNode.name();
		const core::String groupKey = core::String::format("%i", origId);
		const voxel::Region origRegion = origVol->region();
		for (const ColorGroupEntry &entry : distinctColors) {
			voxel::RawVolume *subVol = new voxel::RawVolume(origRegion);
			voxelutil::visitVolume(*origVol, [&](int x, int y, int z, const voxel::Voxel &voxel) {
				if (origPalette.color(voxel.getColor()).rgba == entry.rgba) {
					subVol->setVoxel(x, y, z, voxel);
				}
			});
			scenegraph::SceneGraphNode subNode(scenegraph::SceneGraphNodeType::Model);
			scenegraph::copyNode(origNode, subNode, false, true);
			subNode.setVolume(subVol);
			const core::String &cname = origPalette.colorName(entry.firstIdx);
			const core::String suffix = !cname.empty() ? cname : color::toHex(color::RGBA(entry.rgba), false);
			subNode.setName(baseName.empty() ? suffix : core::String::format("%s_%s", baseName.c_str(), suffix.c_str()));
			subNode.setProperty("_3mf_component_group", groupKey);
			subNode.setProperty("_3mf_component_name", baseName);
			splitGraph.emplace(core::move(subNode), origParent);
		}
		origVol->clear();
	}
	splitGraph.updateTransforms();
	return MeshFormat::saveGroups(splitGraph, filename, archive, ctx);
}

bool ThreeMFFormat::saveMeshes(const core::Map<int, int> &, const scenegraph::SceneGraph &sceneGraph,
							   const ChunkMeshes &meshes, const core::String &filename, const io::ArchivePtr &archive,
							   const math::Vec3f &scale, bool quad, bool withColor, bool withTexCoords) {
	(void)quad;
	(void)withTexCoords;
	if (meshes.empty()) {
		Log::error("No meshes to write as 3MF");
		return false;
	}
	const_cast<scenegraph::SceneGraph &>(sceneGraph).updateTransforms();
	const bool volumetric = core::getVar(cfg::Voxformat3MFVolumetric)->boolVal();
	const auto stop = []() { return stopExecution(); };
	io::BufferedReadWriteStream blob;
	{
		io::ZipArchive zip;
		if (!zip.init(&blob)) {
			return false;
		}
		if (!writePackage(zip, sceneGraph, meshes, scale, withColor, volumetric, stop)) {
			zip.shutdown();
			return false;
		}
		zip.shutdown();
	}
	core::ScopedPtr<io::SeekableWriteStream> stream(archive->writeStream(filename));
	if (!stream) {
		Log::error("Could not open %s", filename.c_str());
		return false;
	}
	return stream->write(blob.getBuffer(), blob.size()) == blob.size();
}

bool ThreeMFFormat::voxelizeGroups(const core::String &filename, const io::ArchivePtr &archive,
								   scenegraph::SceneGraph &sceneGraph, const LoadContext &ctx) {
	core::IProgress &progress = ctx.progressRef();
	progress.setText(filename.c_str());
	progress.setProgress(0.0f);
	core::ScopedPtr<io::SeekableReadStream> stream(archive->readStream(filename));
	if (!stream) {
		Log::error("Could not load %s", filename.c_str());
		return false;
	}
	const io::ArchivePtr zip = io::openZipArchive(stream);
	if (!zip) {
		Log::error("%s is not a 3MF package", filename.c_str());
		return false;
	}
	const core::String part = threemf::modelPartPath(zip);
	if (part.empty()) {
		Log::error("3MF package has no model part");
		return false;
	}
	threemf::ModelCache cache(zip);
	const threemf::Model3MF *rootModel = cache.load(part, &progress);
	if (rootModel == nullptr) {
		return false;
	}
	if (rootModel->items.empty()) {
		Log::error("3MF model has no build items");
		return false;
	}
	threemf::SlicerMetadata slicerMeta;
	threemf::parseSlicerMetadata(zip, slicerMeta);
	const auto stop = []() { return stopExecution(); };
	bool any = false;
	core::StepProgress itemSteps(progress, (int)rootModel->items.size());
	for (int i = 0; i < (int)rootModel->items.size(); ++i) {
		if (stopExecution()) {
			return false;
		}
		const threemf::BuildItem &item = rootModel->items[i];
		core::ProgressRange itemRange = itemSteps.range(i);
		core::DynamicArray<threemf::ObjectRefKey> stack;
		const core::String itemPart = threemf::resolvePartPath(zip, part, item.path);
		if (!importObject(*this, cache, slicerMeta, itemPart, item.objectId, item.transform, sceneGraph, stack, 0, -1,
						  core::String(), color::RGBA(255, 255, 255, 255), &itemRange, stop)) {
			return false;
		}
		itemRange.setProgress(1.0f);
		any = true;
	}
	progress.setProgress(1.0f);
	return any;
}

} // namespace voxelformat
