/**
 * @file
 */

#include "ThreeMFFormat.h"
#include "color/ColorUtil.h"
#include "core/ConfigVar.h"
#include "core/Log.h"
#include "core/ScopedPtr.h"
#include "core/StringUtil.h"
#include "util/XMLUtil.h"
#include "core/Var.h"
#include "core/collection/DynamicArray.h"
#include "core/collection/Map.h"
#include "image/Image.h"
#include "io/BufferedReadWriteStream.h"
#include "io/ZipArchive.h"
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
#include "math/Quatf.h"
#include "math/Scalar.h"
#include <stdio.h>

namespace voxelformat {

namespace {

constexpr const char *CoreNs = "http://schemas.microsoft.com/3dmanufacturing/core/2015/02";
constexpr const char *MaterialNs = "http://schemas.microsoft.com/3dmanufacturing/material/2015/02";
constexpr const char *VolumetricNs = "http://schemas.3mf.io/3dmanufacturing/volumetric/2022/01";
constexpr const char *RelNs = "http://schemas.openxmlformats.org/package/2006/relationships";
constexpr const char *TypesNs = "http://schemas.openxmlformats.org/package/2006/content-types";
constexpr const char *ModelRel = "http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel";
constexpr const char *TextureRel = "http://schemas.microsoft.com/3dmanufacturing/2013/01/3dtexture";
constexpr const char *ModelPart = "3D/3dmodel.model";

const char *localName(const char *name) {
	if (name == nullptr) {
		return "";
	}
	const char *colon = strrchr(name, ':');
	return colon != nullptr ? colon + 1 : name;
}

core::String partPath(const char *target) {
	core::String path(target != nullptr ? target : "");
	if (!path.empty() && path[0] == '/') {
		path = path.substr(1);
	}
	core::string::replaceAllChars(path, '\\', '/');
	return path;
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

math::Vec3f convertPoint(math::CoordinateSystem from, math::CoordinateSystem to, const math::Vec3f &pos) {
	const math::Mat4f converted = math::convertCoordinateSystem(from, to, math::translate(pos));
	return math::Vec3f(converted[3][0], converted[3][1], converted[3][2]);
}

math::Vec3f to3mf(const math::Vec3f &pos, const math::Vec3f &scale) {
	return convertPoint(math::CoordinateSystem::Vengi, math::CoordinateSystem::ThreeMF, pos * scale);
}

math::Vec3f from3mf(const math::Vec3f &pos) {
	return convertPoint(math::CoordinateSystem::ThreeMF, math::CoordinateSystem::Vengi, pos);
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

const tinyxml2::XMLElement *findChild(const tinyxml2::XMLElement *parent, const char *name) {
	if (parent == nullptr) {
		return nullptr;
	}
	for (const tinyxml2::XMLElement *child = parent->FirstChildElement(); child != nullptr;
		 child = child->NextSiblingElement()) {
		if (!strcmp(localName(child->Name()), name)) {
			return child;
		}
	}
	return nullptr;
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
	math::Mat3x4f transform = math::Mat3x4f::identity();
};

struct Model3MF {
	core::DynamicArray<ColorGroup> colors;
	core::DynamicArray<ImageStack> images;
	core::DynamicArray<VolumeColor> volumes;
	core::DynamicArray<Object3MF> objects;
	core::DynamicArray<BuildItem> items;
	bool sawLevelSet = false;
	core::Map<int, int> functionImage;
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
	for (const Object3MF &object : model.objects) {
		if (object.id == id) {
			return &object;
		}
	}
	return nullptr;
}

color::RGBA propertyColor(const Model3MF &model, int pid, int pindex) {
	const ColorGroup *group = findColors(model, pid);
	if (group == nullptr || pindex < 0 || pindex >= (int)group->colors.size()) {
		return color::RGBA(255, 255, 255, 255);
	}
	return group->colors[pindex];
}

bool parseColorGroup(const tinyxml2::XMLElement *element, ColorGroup &group) {
	group.id = element->IntAttribute("id");
	const bool base = !strcmp(localName(element->Name()), "basematerials");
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
	const tinyxml2::XMLElement *stack = findChild(element, "imagestack");
	if (stack == nullptr) {
		return false;
	}
	image.columns = stack->IntAttribute("columncount");
	image.rows = stack->IntAttribute("rowcount");
	image.sheets = stack->IntAttribute("sheetcount");
	for (const tinyxml2::XMLElement *sheet = stack->FirstChildElement(); sheet != nullptr;
		 sheet = sheet->NextSiblingElement()) {
		if (strcmp(localName(sheet->Name()), "imagesheet") != 0) {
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
	if (const tinyxml2::XMLElement *mesh = findChild(element, "mesh")) {
		object.hasMesh = true;
		object.volumeId = mesh->IntAttribute("volumeid");
		if (const tinyxml2::XMLElement *vertices = findChild(mesh, "vertices")) {
			for (const tinyxml2::XMLElement *vertex = vertices->FirstChildElement(); vertex != nullptr;
				 vertex = vertex->NextSiblingElement()) {
				if (strcmp(localName(vertex->Name()), "vertex") != 0) {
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
		if (const tinyxml2::XMLElement *tris = findChild(mesh, "triangles")) {
			for (const tinyxml2::XMLElement *triElem = tris->FirstChildElement(); triElem != nullptr;
				 triElem = triElem->NextSiblingElement()) {
				if (strcmp(localName(triElem->Name()), "triangle") != 0) {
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
	if (const tinyxml2::XMLElement *components = findChild(element, "components")) {
		for (const tinyxml2::XMLElement *comp = components->FirstChildElement(); comp != nullptr;
			 comp = comp->NextSiblingElement()) {
			if (strcmp(localName(comp->Name()), "component") != 0) {
				continue;
			}
			if (comp->Attribute("path") != nullptr || comp->Attribute("p:path") != nullptr) {
				// shortcut: production-extension component paths are ignored, only objects in this model part are loaded
				Log::warn("3MF component path is not supported");
			}
			ComponentRef ref;
			ref.objectId = comp->IntAttribute("objectid");
			if (const char *transform = comp->Attribute("transform")) {
				if (!parseMatrix(transform, ref.transform)) {
					return false;
				}
			}
			object.components.push_back(ref);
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
	if (root == nullptr || strcmp(localName(root->Name()), "model") != 0) {
		Log::error("3MF model part has no model root");
		return false;
	}
	const tinyxml2::XMLElement *resources = findChild(root, "resources");
	if (resources == nullptr) {
		Log::error("3MF model has no resources");
		return false;
	}
	for (const tinyxml2::XMLElement *child = resources->FirstChildElement(); child != nullptr;
		 child = child->NextSiblingElement()) {
		const char *name = localName(child->Name());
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
			if (const tinyxml2::XMLElement *color = findChild(child, "color")) {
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
			model.objects.push_back(core::move(object));
		} else if (!strcmp(name, "levelset")) {
			model.sawLevelSet = true;
		}
	}
	if (model.sawLevelSet) {
		// shortcut: levelset shapes are not evaluated, the mesh (or image stack) is the imported geometry
		Log::warn("3MF levelset is not evaluated");
	}
	if (const tinyxml2::XMLElement *build = findChild(root, "build")) {
		for (const tinyxml2::XMLElement *item = build->FirstChildElement(); item != nullptr;
			 item = item->NextSiblingElement()) {
			if (strcmp(localName(item->Name()), "item") != 0) {
				continue;
			}
			BuildItem buildItem;
			buildItem.objectId = item->IntAttribute("objectid");
			if (const char *transform = item->Attribute("transform")) {
				if (!parseMatrix(transform, buildItem.transform)) {
					return false;
				}
			}
			if (buildItem.objectId > 0) {
				model.items.push_back(buildItem);
			}
		}
	}
	return !model.objects.empty();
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
				scenegraph::SceneGraph &sceneGraph, const core::String &name, const math::Mat3x4f &itemTransform) {
	auto fn = model.functionImage.find(volumeColor.functionId);
	if (fn == model.functionImage.end()) {
		return false;
	}
	const ImageStack *image = findImage(model, fn->value);
	if (image == nullptr) {
		return false;
	}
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
	return sceneGraph.emplace(core::move(node)) != InvalidNodeId;
}

bool appendMesh(const Model3MF &model, const Object3MF &object, const math::Mat3x4f &transform, Mesh &mesh) {
	const int n = (int)object.vertices.size();
	const bool flipWinding = math::determinant(toMat4(transform)) < 0.0f;
	const int order[3] = {0, flipWinding ? 2 : 1, flipWinding ? 1 : 2};
	for (const Tri &tri : object.tris) {
		if (tri.v[0] < 0 || tri.v[1] < 0 || tri.v[2] < 0 || tri.v[0] >= n || tri.v[1] >= n || tri.v[2] >= n) {
			Log::error("3MF triangle index out of range");
			return false;
		}
		const int pid = tri.pid != 0 ? tri.pid : object.pid;
		const int pindex = tri.hasP1 ? tri.p1 : object.pindex;
		const color::RGBA color = propertyColor(model, pid, pindex);
		const int base = (int)mesh.vertices.size();
		for (int i = 0; i < 3; ++i) {
			MeshVertex vertex;
			vertex.pos = from3mf(math::transform(transform, object.vertices[tri.v[order[i]]]));
			vertex.color = color;
			mesh.vertices.push_back(vertex);
			mesh.indices.push_back(base + i);
		}
	}
	return true;
}

bool importObject(const ThreeMFFormat &format, const io::ArchivePtr &zip, const Model3MF &model, int objectId,
				  const math::Mat3x4f &transform, scenegraph::SceneGraph &sceneGraph, core::DynamicArray<int> &stack) {
	for (int seen : stack) {
		if (seen == objectId) {
			Log::error("3MF component cycle");
			return false;
		}
	}
	const Object3MF *object = findObject(model, objectId);
	if (object == nullptr) {
		Log::error("3MF build item references missing object %i", objectId);
		return false;
	}
	stack.push_back(objectId);
	bool ok = true;
	if (object->volumeId != 0 && !format.collectingBounds()) {
		if (const VolumeColor *volume = findVolume(model, object->volumeId)) {
			if (loadVolume(zip, model, *volume, sceneGraph, object->name, transform)) {
				stack.pop();
				return true;
			}
			Log::warn("3MF volume %i could not be read, using the mesh", object->volumeId);
		}
	}
	if (object->hasMesh && !object->tris.empty()) {
		Mesh mesh;
		if (format.collectingBounds() && object->volumeId != 0) {
			if (const VolumeColor *volume = findVolume(model, object->volumeId)) {
				auto fn = model.functionImage.find(volume->functionId);
				const ImageStack *image = fn != model.functionImage.end() ? findImage(model, fn->value) : nullptr;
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
		if (mesh.vertices.empty()) {
			ok = appendMesh(model, *object, transform, mesh);
		}
		if (ok && !mesh.vertices.empty()) {
			const core::String name = object->name.empty() ? "3mf" : object->name;
			ok = format.importLoadedMesh(name, sceneGraph, core::move(mesh)) != InvalidNodeId;
		}
	} else if (!object->components.empty()) {
		for (const ComponentRef &comp : object->components) {
			const math::Mat3x4f combined = transform * comp.transform;
			if (!importObject(format, zip, model, comp.objectId, combined, sceneGraph, stack)) {
				ok = false;
				break;
			}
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
							  math::Vec3f &outDir, float &outEdgeLen, math::Vec3f &outB1,
							  core::DynamicArray<AngleEntry> &ordered) {
	const math::Vec3f diff = verts[hi] - verts[lo];
	const float lenSq = math::dot(diff, diff);
	if (lenSq <= 1e-12f) {
		return false;
	}
	outEdgeLen = math::sqrt(lenSq);
	outDir = diff / outEdgeLen;
	const math::Vec3f ref =
		math::abs(outDir.x) < 0.9f ? math::Vec3f(1.0f, 0.0f, 0.0f) : math::Vec3f(0.0f, 1.0f, 0.0f);
	outB1 = math::normalize(math::cross(outDir, ref));
	const math::Vec3f b2 = math::cross(outDir, outB1);

	ordered.clear();
	ordered.reserve(inc.size());
	for (int heIdx : inc) {
		const math::Vec3f vOpp = verts[halfEdges[heIdx].opp] - verts[lo];
		const math::Vec3f perp = vOpp - outDir * math::dot(vOpp, outDir);
		const math::Vec3f w = math::dot(perp, perp) > 1e-12f ? math::normalize(perp) : outB1;
		const double ang = math::atan((double)math::dot(w, b2), (double)math::dot(w, outB1));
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
			math::Vec3f dir(0.0f);
			math::Vec3f b1(0.0f);
			float edgeLen = 0.0f;
			if (!sortEdgeHalfEdges(verts, edgeMap.halfEdges, inc, lo, hi, dir, edgeLen, b1, ordered)) {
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

// Genus-1 diagonal pinch edges belong to a single connected fan at both endpoints, so vertex splitting
// alone cannot detach them. Bevel secondary half-edge pairs slightly inward at the edge midpoint.
static void splitRemainingNonManifoldEdges(core::DynamicArray<math::Vec3f> &verts,
										   core::DynamicArray<ExportTriangle> &triangles) {
	if (triangles.empty() || verts.empty()) {
		return;
	}
	core::DynamicArray<int> inc;
	core::DynamicArray<AngleEntry> ordered;
	core::DynamicArray<uint8_t> triTouched;
	for (int pass = 0; pass < 4; ++pass) {
		EdgeMap edgeMap(triangles.size());
		buildHalfEdges(triangles, edgeMap);

		triTouched.resize(triangles.size());
		triTouched.fill(0);
		bool anySplit = false;

		for (const uint64_t key : edgeMap.undirKeys) {
			auto it = edgeMap.undirHead.find(key);
			if (it == edgeMap.undirHead.end()) {
				continue;
			}
			inc.clear();
			for (int heIdx = it->value; heIdx >= 0; heIdx = edgeMap.halfEdges[heIdx].next) {
				inc.push_back(heIdx);
			}
			if (inc.size() < 4u || (inc.size() % 2u) != 0u) {
				continue;
			}
			const int lo = (int)(uint32_t)(key >> 32);
			const int hi = (int)(uint32_t)(key & 0xffffffffull);
			math::Vec3f dir(0.0f);
			math::Vec3f b1(0.0f);
			float edgeLen = 0.0f;
			if (!sortEdgeHalfEdges(verts, edgeMap.halfEdges, inc, lo, hi, dir, edgeLen, b1, ordered)) {
				continue;
			}
			const size_t n = ordered.size();
			int pairIdx = 0;
			for (size_t idx = 0; idx < n; ++idx) {
				const HalfEdgeEntry &cur = edgeMap.halfEdges[ordered[idx].heIdx];
				if (cur.fwd) {
					continue;
				}
				const HalfEdgeEntry &nxt = edgeMap.halfEdges[ordered[(idx + 1u) % n].heIdx];
				if (!nxt.fwd) {
					continue;
				}
				if (pairIdx == 0) {
					++pairIdx;
					continue;
				}
				++pairIdx;
				if (cur.tri == nxt.tri || triTouched[cur.tri] != 0 || triTouched[nxt.tri] != 0) {
					continue;
				}
				const math::Vec3f vF = verts[nxt.opp] - verts[lo];
				const math::Vec3f pF = vF - dir * math::dot(vF, dir);
				const math::Vec3f uF = math::dot(pF, pF) > 1e-12f ? math::normalize(pF) : b1;
				const math::Vec3f vR = verts[cur.opp] - verts[lo];
				const math::Vec3f pR = vR - dir * math::dot(vR, dir);
				const math::Vec3f uR = math::dot(pR, pR) > 1e-12f ? math::normalize(pR) : b1;
				const math::Vec3f bisector = uF + uR;
				const math::Vec3f offsetDir = math::dot(bisector, bisector) > 1e-12f
												  ? math::normalize(bisector)
												  : math::normalize(math::cross(dir, uF));
				const float bevel = math::clamp(edgeLen * 1e-3f, 1e-4f, 1e-3f);
				const math::Vec3f midPos = (verts[lo] + verts[hi]) * 0.5f + offsetDir * bevel;
				const int midIdx = (int)verts.size();
				verts.push_back(midPos);

				const int fwdP1 = triangles[nxt.tri].p1;
				const int revP1 = triangles[cur.tri].p1;
				triangles[nxt.tri] = ExportTriangle{lo, midIdx, nxt.opp, fwdP1};
				triangles.push_back(ExportTriangle{midIdx, hi, nxt.opp, fwdP1});
				triangles[cur.tri] = ExportTriangle{hi, midIdx, cur.opp, revP1};
				triangles.push_back(ExportTriangle{midIdx, lo, cur.opp, revP1});

				triTouched[nxt.tri] = 1;
				triTouched[cur.tri] = 1;
				anySplit = true;
			}
		}
		if (!anySplit) {
			break;
		}
	}
}

} // namespace

bool ThreeMFFormat::writePackage(io::ZipArchive &zip, const scenegraph::SceneGraph &sceneGraph,
								 const ChunkMeshes &meshes, const math::Vec3f &scale, bool withColor, bool volumetric,
								 bool (*stop)()) {
	core::DynamicArray<ExportedObject> objects;
	objects.reserve(meshes.size());
	core::DynamicArray<color::RGBA> globalColors;
	core::Map<uint32_t, int, 1031> globalColorMap(4096);

	auto registerColors = [&](ExportedObject &object, const palette::Palette &palette, const uint8_t *used) {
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
			ExportedObject object;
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
					if (!writeSlice(zip, path, *volume, palette, object.lower, object.dim.x, object.dim.z, y)) {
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
				ExportedObject object;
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
	core::DynamicArray<AssemblyObject> assemblies;
	for (ExportedObject &object : objects) {
		if (object.volumetric) {
			object.imageId = nextId++;
			object.functionId = nextId++;
			object.volumeId = nextId++;
		}
		object.objectId = nextId++;
		if (!object.componentGroup.empty()) {
			AssemblyObject *target = nullptr;
			for (AssemblyObject &assembly : assemblies) {
				if (assembly.groupKey == object.componentGroup) {
					target = &assembly;
					break;
				}
			}
			if (target == nullptr) {
				AssemblyObject created;
				created.groupKey = object.componentGroup;
				created.name = object.componentName;
				assemblies.push_back(core::move(created));
				target = &assemblies.back();
			}
			target->childObjectIds.push_back(object.objectId);
		}
	}
	for (AssemblyObject &assembly : assemblies) {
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
									  TypesNs)) {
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
											  RelNs, ModelRel)) {
			return false;
		}
	}

	bool anyVolume = false;
	bool anyColor = false;
	int textureRels = 0;
	for (const ExportedObject &object : objects) {
		anyVolume = anyVolume || object.volumetric;
		anyColor = anyColor || object.useColor;
		if (object.volumetric) {
			textureRels += object.dim.y;
		}
	}
	if (textureRels > 0) {
		core::ScopedPtr<io::SeekableWriteStream> rels(zip.writeStream("3D/_rels/3dmodel.model.rels"));
		if (!rels || !writeAll(*rels, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n")) {
			return false;
		}
		if (!rels->writeStringFormat(false, "<Relationships xmlns=\"%s\">\n", RelNs)) {
			return false;
		}
		int rel = 0;
		for (const ExportedObject &object : objects) {
			if (!object.volumetric) {
				continue;
			}
			for (int y = 0; y < object.dim.y; ++y) {
				if (!rels->writeStringFormat(false, "<Relationship Target=\"/%s/sheet%04i.png\" Id=\"tex%i\" Type=\"%s\"/>\n",
											 object.folder.c_str(), y, rel++, TextureRel)) {
					return false;
				}
			}
		}
		if (!writeAll(*rels, "</Relationships>\n")) {
			return false;
		}
	}

	core::ScopedPtr<io::SeekableWriteStream> model(zip.writeStream(ModelPart));
	if (!model || !writeAll(*model, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n")) {
		return false;
	}
	if (!model->writeStringFormat(false, "<model unit=\"millimeter\" xml:lang=\"en-US\" xmlns=\"%s\"", CoreNs)) {
		return false;
	}
	if (anyColor && !model->writeStringFormat(false, " xmlns:m=\"%s\"", MaterialNs)) {
		return false;
	}
	if (anyVolume && !model->writeStringFormat(false, " xmlns:v=\"%s\"", VolumetricNs)) {
		return false;
	}
	if (!writeAll(*model, ">\n<metadata name=\"Application\">vengi</metadata>\n<resources>\n")) {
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
		if (!writeAll(*model, "</m:colorgroup>\n")) {
			return false;
		}
	}

	for (const ExportedObject &object : objects) {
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
		if (!writeAll(*model, ">\n<mesh")) {
			return false;
		}
		if (object.volumetric && !model->writeStringFormat(false, " volumeid=\"%i\"", object.volumeId)) {
			return false;
		}
		if (!writeAll(*model, ">\n<vertices>\n")) {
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
		core::DynamicArray<ExportTriangle> triangles;
		localVerts.reserve(totalRawVerts);
		triangles.reserve(totalTris);
		core::Map<QuantizedVertexKey, int, 1031, QuantizedVertexHash> vertexMap(core_max(4096, (int)totalRawVerts));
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
				const QuantizedVertexKey key{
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
				triangles.push_back(ExportTriangle{i0, i1, i2, p1});
			}
		}

		core::DynamicArray<math::Vec3f> verts3mf;
		verts3mf.reserve(localVerts.size());
		for (const math::Vec3f &localPos : localVerts) {
			math::Vec3f pos = localPos;
			if (!object.volumetric && meshExt.applyTransform) {
				pos = math::Vec3f(worldMat * math::Vec4f(pos, 1.0f));
			}
			verts3mf.push_back(to3mf(pos, scale));
		}

		if (!object.volumetric) {
			splitNonManifoldFans(verts3mf, triangles);
			splitRemainingNonManifoldEdges(verts3mf, triangles);
		}

		for (const math::Vec3f &pos : verts3mf) {
			if (!model->writeStringFormat(false, "<vertex x=\"%.6f\" y=\"%.6f\" z=\"%.6f\"/>\n", pos.x, pos.y, pos.z)) {
				return false;
			}
		}
		if (!writeAll(*model, "</vertices>\n<triangles>\n")) {
			return false;
		}
		for (const ExportTriangle &tri : triangles) {
			if (!model->writeStringFormat(false, "<triangle v1=\"%i\" v2=\"%i\" v3=\"%i\"", tri.v0, tri.v1, tri.v2)) {
				return false;
			}
			if (object.useColor && globalColorGroupId > 0 && object.singleColorIndex < 0 &&
				!model->writeStringFormat(false, " pid=\"%i\" p1=\"%i\"", globalColorGroupId, tri.p1)) {
				return false;
			}
			if (!writeAll(*model, "/>\n")) {
				return false;
			}
		}
		if (!writeAll(*model, "</triangles>\n</mesh>\n</object>\n")) {
			return false;
		}
	}
	for (const AssemblyObject &assembly : assemblies) {
		const core::String name = util::xmlEscape(assembly.name.c_str());
		if (!model->writeStringFormat(false, "<object id=\"%i\" type=\"model\"", assembly.objectId)) {
			return false;
		}
		if (!name.empty() && !model->writeStringFormat(false, " name=\"%s\"", name.c_str())) {
			return false;
		}
		if (!writeAll(*model, ">\n<components>\n")) {
			return false;
		}
		for (int childId : assembly.childObjectIds) {
			if (!model->writeStringFormat(false, "<component objectid=\"%i\"/>\n", childId)) {
				return false;
			}
		}
		if (!writeAll(*model, "</components>\n</object>\n")) {
			return false;
		}
	}
	if (!writeAll(*model, "</resources>\n<build>\n")) {
		return false;
	}
	for (const ExportedObject &object : objects) {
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
			if (!isIdentityMat4(itemMat3mf)) {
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
	for (const AssemblyObject &assembly : assemblies) {
		if (!model->writeStringFormat(false, "<item objectid=\"%i\"/>\n", assembly.objectId)) {
			return false;
		}
	}
	return writeAll(*model, "</build>\n</model>\n");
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
	(void)ctx;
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
	const core::String part = modelPartPath(zip);
	if (part.empty()) {
		Log::error("3MF package has no model part");
		return false;
	}
	core::ScopedPtr<io::SeekableReadStream> modelStream(zip->readStream(part));
	if (!modelStream) {
		Log::error("Could not read 3MF model %s", part.c_str());
		return false;
	}
	core::String xml;
	if (!readText(*modelStream, xml)) {
		return false;
	}
	Model3MF model;
	if (!parseModel(xml, model)) {
		return false;
	}
	if (model.items.empty()) {
		Log::error("3MF model has no build items");
		return false;
	}
	bool any = false;
	for (const BuildItem &item : model.items) {
		if (stopExecution()) {
			return false;
		}
		core::DynamicArray<int> stack;
		if (!importObject(*this, zip, model, item.objectId, item.transform, sceneGraph, stack)) {
			return false;
		}
		any = true;
	}
	return any;
}

} // namespace voxelformat
