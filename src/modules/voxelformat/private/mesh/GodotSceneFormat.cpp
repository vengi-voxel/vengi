/**
 * @file
 */

#include "GodotSceneFormat.h"
#include "color/ColorUtil.h"
#include "core/ConfigVar.h"
#include "core/Log.h"
#include "core/ScopedPtr.h"
#include "core/StringUtil.h"
#include "core/Var.h"
#include "core/collection/StringMap.h"
#include "image/Image.h"
#include "io/Base64.h"
#include "io/BufferedReadWriteStream.h"
#include "io/MemoryReadStream.h"
#include "io/Stream.h"
#include "palette/Material.h"
#include "palette/Palette.h"
#include "scenegraph/FrameTransform.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphKeyFrame.h"
#include "scenegraph/SceneGraphNode.h"
#include "scenegraph/SceneGraphNodeCamera.h"
#include "scenegraph/SceneGraphNodeData.h"
#include "scenegraph/SceneGraphNodeParticleEmitter.h"
#include "scenegraph/SceneGraphNodeProperties.h"
#include "scenegraph/SceneGraphTransform.h"
#include "scenegraph/SceneGraphUtil.h"
#include "voxel/VoxelVertex.h"
#include "math/U8Vec4.h"
#include "math/Quatf.h"
#include "math/Mat4f.h"
#include "math/Vec4f.h"
#include "math/Vec3f.h"
#include "math/Vec2f.h"
#include "math/Conversions.h"
#include "math/Mat4Ops.h"
#include "math/Scalar.h"

namespace voxelformat {

#define wrapBool(read)                                                                                                 \
	if (!(read)) {                                                                                                     \
		Log::error("Could not save escn file");                                                                        \
		return false;                                                                                                  \
	}

namespace {

// The text resource syntax is a Variant syntax, not JSON. Keep constructor names
// so resource references, packed arrays and numeric values remain distinguishable.
struct GodotValue {
	core::String text;
	core::DynamicArray<uint8_t> bytes;
	core::DynamicArray<core::String> keys;
	core::DynamicArray<GodotValue> values;

	const GodotValue &get(const core::String &key) const {
		for (size_t i = 0; i < keys.size(); ++i) {
			if (keys[i] == key) {
				return values[i];
			}
		}
		static const GodotValue empty;
		return empty;
	}
	bool has(const core::String &key) const {
		for (const core::String &k : keys) {
			if (k == key) {
				return true;
			}
		}
		return false;
	}
	double number(double fallback = 0.0) const {
		double n;
		return core::string::parseDouble(text, n) ? n : fallback;
	}
};

struct GodotSection {
	core::String tag;
	GodotValue attributes;
	GodotValue properties;
};

struct GodotDocument {
	core::String filename;
	core::DynamicArray<GodotSection> sections;
};

class GodotParser {
private:
	const char *_p;
	bool _valid = true;

	void whitespace() {
		if (!_valid)
			return;
		for (;;) {
			while (*_p && core::string::isspace(*_p)) {
				++_p;
			}
			if (*_p != ';' && *_p != '#') {
				return;
			}
			while (*_p && *_p != '\n') {
				++_p;
			}
		}
	}
	bool take(char c) {
		if (!_valid)
			return false;
		whitespace();
		if (*_p != c) {
			return false;
		}
		++_p;
		return true;
	}
	core::String token() {
		whitespace();
		core::String result;
		if (*_p == '&' || *_p == '^') {
			++_p; // StringName and NodePath literals
		}
		if (*_p == '"') {
			_valid = core::string::parseQuotedString(_p, result);
			return result;
		}
		while (*_p && !core::string::isspace(*_p) && !strchr("[]{}(),:=;#", *_p)) {
			result += *_p++;
		}
		if (result.empty()) {
			_valid = false;
		}
		return result;
	}
	GodotValue value(int depth = 0) {
		GodotValue v;
		if (!_valid || depth > 64) {
			_valid = false;
			return v;
		}
		whitespace();
		char close = '\0';
		bool dictionary = false;
		if (take('{')) {
			v.text = "Dictionary";
			close = '}';
			dictionary = true;
		} else if (take('[')) {
			v.text = "Array";
			close = ']';
		} else {
			const bool quoted = *_p == '"' || *_p == '&' || *_p == '^';
			v.text = token();
			if (!quoted && (v.text == "Array" || v.text == "Dictionary") && take('[')) {
				// Typed container annotations do not affect mesh data.
				while (_valid && !take(']')) {
					value(depth + 1);
					take(',');
				}
			}
			if (!quoted && take('(')) {
				whitespace();
				if (v.text == "PackedByteArray") {
					if (*_p == '"') {
						io::BufferedReadWriteStream decoded;
						_valid = io::Base64::decode(decoded, token()) && take(')');
						if (_valid)
							v.bytes.append(decoded.getBuffer(), decoded.size());
					} else {
						while (_valid && !take(')')) {
							double n;
							if (!core::string::parseDouble(token(), n) || n < 0 || n > 255 || math::floor(n) != n) {
								_valid = false;
								break;
							}
							if (v.bytes.size() == v.bytes.capacity())
								v.bytes.reserve(math::max((size_t)32, v.bytes.size() * 2));
							v.bytes.push_back((uint8_t)n);
							if (take(')'))
								break;
							if (!take(','))
								_valid = false;
						}
					}
					return v;
				}
				close = ')';
			}
		}
		if (close) {
			if (take(close))
				return v;
			while (_valid) {
				if (dictionary) {
					v.keys.push_back(token());
					if (!take(':'))
						_valid = false;
				}
				if (v.values.size() == v.values.capacity())
					v.values.reserve(math::max((size_t)32, v.values.size() * 2));
				v.values.push_back(value(depth + 1));
				if (take(close))
					break;
				if (!take(','))
					_valid = false;
				if (take(close))
					break;
			}
		}
		return v;
	}
	void assignment(GodotValue &v) {
		v.keys.push_back(token());
		if (!take('='))
			_valid = false;
		v.values.push_back(value());
	}

public:
	explicit GodotParser(const char *text) : _p(text) {
	}
	bool parse(GodotDocument &doc) {
		whitespace();
		while (*_p && _valid) {
			if (!take('['))
				return false;
			GodotSection section;
			section.tag = token();
			while (_valid && !take(']'))
				assignment(section.attributes);
			whitespace();
			while (*_p && *_p != '[' && _valid) {
				assignment(section.properties);
				whitespace();
			}
			doc.sections.push_back(core::move(section));
		}
		return _valid && !doc.sections.empty();
	}
};

static bool readDocument(const core::String &filename, const io::ArchivePtr &archive, GodotDocument &doc) {
	core::ScopedPtr<io::SeekableReadStream> stream(archive->readStream(filename));
	if (!stream || stream->size() < 0 || stream->size() > math::MaxInteger)
		return false;
	core::String text;
	if (!stream->readString((int)stream->size(), text))
		return false;
	doc.filename = filename;
	GodotParser parser(text.c_str());
	return parser.parse(doc);
}

// Resource ids are local to each file. Keep the owning document with every
// resolved resource, including references inside external .tres materials/meshes.
struct GodotResource {
	const GodotDocument *document = nullptr;
	const GodotSection *section = nullptr;

	explicit operator bool() const {
		return section != nullptr;
	}
};

static core::String findGodotProject(core::String directory, const io::ArchivePtr &archive) {
	for (;;) {
		core::String filename = core::string::path(directory, "project.godot");
		if (archive->exists(filename)) {
			return filename;
		}
		if (directory.empty() || core::string::isRootPath(directory)) {
			return "";
		}
		directory = core::string::extractDir(directory.substr(0, directory.size() - 1));
	}
}

class GodotResources {
private:
	const io::ArchivePtr &_archive;
	core::StringMap<core::SharedPtr<GodotDocument>> _documents;

public:
	explicit GodotResources(const io::ArchivePtr &archive) : _archive(archive) {
	}
	core::String path(const GodotDocument &doc, const core::String &name) const {
		if (core::string::startsWith(name, "res://")) {
			const core::String project = findGodotProject(core::string::extractDir(doc.filename), _archive);
			if (!project.empty()) {
				return core::string::extractDir(project) + name.substr(6);
			}
			return name.substr(6);
		}
		if (core::string::isAbsolutePath(name)) {
			return name;
		}
		return core::string::extractDir(doc.filename) + name;
	}
	const GodotDocument *externalDocument(const GodotDocument &doc, const GodotValue &ref) {
		if (ref.text != "ExtResource" || ref.values.size() != 1) {
			return nullptr;
		}
		for (const GodotSection &s : doc.sections) {
			if (s.tag != "ext_resource" || s.attributes.get("id").text != ref.values[0].text) {
				continue;
			}
			const core::String filename = path(doc, s.attributes.get("path").text);
			auto entry = _documents.find(filename);
			if (entry == _documents.end()) {
				auto external = core::make_shared<GodotDocument>();
				if (!readDocument(filename, _archive, *external.get())) {
					return nullptr;
				}
				_documents.put(filename, external);
				entry = _documents.find(filename);
			}
			return entry->value.get();
		}
		return nullptr;
	}

	GodotResource resolve(const GodotDocument &doc, const GodotValue &ref) {
		if (ref.values.size() != 1) {
			return {};
		}
		if (ref.text == "SubResource") {
			for (const GodotSection &s : doc.sections) {
				if (s.tag == "sub_resource" && s.attributes.get("id").text == ref.values[0].text) {
					return {&doc, &s};
				}
			}
		} else if (const GodotDocument *external = externalDocument(doc, ref)) {
			for (const GodotSection &resource : external->sections) {
				if (resource.tag == "resource") {
					return {external, &resource};
				}
			}
		}
		return {};
	}

	core::String type(const GodotResource &resource) const {
		if (resource.section->tag == "sub_resource") {
			return resource.section->attributes.get("type").text;
		}
		return resource.document->sections[0].attributes.get("type").text;
	}
	image::ImagePtr loadEmbeddedImage(const GodotResource &resource) const {
		if (!resource || type(resource) != "Image") {
			return {};
		}
		const GodotValue &dataDict = resource.section->properties.get("data");
		if (dataDict.text != "Dictionary") {
			return {};
		}
		const GodotValue &pixelData = dataDict.get("data");
		if (pixelData.text != "PackedByteArray" || pixelData.bytes.empty()) {
			return {};
		}
		const int width = (int)dataDict.get("width").number();
		const int height = (int)dataDict.get("height").number();
		if (width <= 0 || height <= 0) {
			return {};
		}
		const core::String format = dataDict.get("format").text;
		// Godot 4 serializes Image.FORMAT_RGBA8 as "RGBA8" (or legacy numeric 5).
		if (!format.empty() && format != "RGBA8" && format != "5") {
			Log::warn("Unsupported embedded Godot Image format '%s'", format.c_str());
			return {};
		}
		const int expected = width * height * 4;
		if ((int)pixelData.bytes.size() < expected) {
			Log::error("Embedded Godot Image is truncated (%i < %i)", (int)pixelData.bytes.size(), expected);
			return {};
		}
		image::ImagePtr image = image::createEmptyImage(resource.section->attributes.get("id").text);
		if (!image->loadRGBA(pixelData.bytes.data(), width, height)) {
			return {};
		}
		return image;
	}

	image::ImagePtr texture(const GodotDocument &doc, const GodotValue &ref) {
		if (ref.values.size() != 1) {
			return {};
		}
		if (ref.text == "ExtResource") {
			for (const GodotSection &s : doc.sections) {
				if (s.tag != "ext_resource" || s.attributes.get("id").text != ref.values[0].text) {
					continue;
				}
				const core::String filename = path(doc, s.attributes.get("path").text);
				core::ScopedPtr<io::SeekableReadStream> stream(_archive->readStream(filename));
				return stream ? image::loadImage(filename, *stream) : image::ImagePtr();
			}
			return {};
		}
		if (ref.text == "SubResource") {
			// Pixelorama (and some Godot exports) embed ImageTexture -> Image with PackedByteArray.
			const GodotResource resource = resolve(doc, ref);
			if (!resource) {
				return {};
			}
			const core::String resourceType = type(resource);
			if (resourceType == "Image") {
				return loadEmbeddedImage(resource);
			}
			if (resourceType == "ImageTexture") {
				return texture(*resource.document, resource.section->properties.get("image"));
			}
		}
		return {};
	}
};

static math::Vec3f godotVec3(const GodotValue &v, const math::Vec3f &fallback = math::Vec3f(0.0f)) {
	if (v.values.size() != 3) {
		return fallback;
	}
	return math::Vec3f(v.values[0].number(), v.values[1].number(), v.values[2].number());
}

static color::RGBA godotColor(const GodotValue &v) {
	if (v.values.size() != 4) {
		return color::RGBA(255, 255, 255, 255);
	}
	math::U8Vec4 rgba;
	for (int i = 0; i < 4; ++i) {
		rgba[i] = (uint8_t)math::round(math::clamp((float)v.values[i].number(), 0.0f, 1.0f) * 255.0f);
	}
	return color::RGBA(rgba.r, rgba.g, rgba.b, rgba.a);
}

static MeshMaterialPtr loadGodotMaterial(GodotResources &resources, const GodotDocument &doc, const GodotValue &ref) {
	const GodotResource resource = resources.resolve(doc, ref);
	if (!resource) {
		return {};
	}
	const core::String type = resources.type(resource);
	if (type != "StandardMaterial3D" && type != "ORMMaterial3D") {
		return {};
	}
	const GodotValue &p = resource.section->properties;
	MeshMaterialPtr result = createMaterial(p.get("resource_name").text);
	result->baseColor = godotColor(p.get("albedo_color"));
	result->baseColorFactor = 1.0f;
	if (p.get("transparency").number() != 0.0) {
		result->transparency = 1.0f - result->baseColor.a / 255.0f;
	}
	if (!p.has("metadata/vengi_type")) {
		result->material.setValue(palette::MaterialRoughness, (float)p.get("roughness").number(1.0));
		result->material.setValue(palette::MaterialSpecular, (float)p.get("metallic_specular").number(0.5));
	}
	result->texture = resources.texture(*resource.document, p.get("albedo_texture"));
	if (p.has("albedo_texture") && p.get("albedo_texture").text != "null" && !result->texture) {
		return {};
	}
	if (result->texture) {
		// MeshMaterial blends base color; Godot multiplies it with the texture.
		// Bake the tint into this import's private image before voxel sampling.
		for (int y = 0; y < result->texture->height(); ++y) {
			for (int x = 0; x < result->texture->width(); ++x) {
				const uint8_t *pixel = result->texture->data() + (y * result->texture->width() + x) * 4;
				result->texture->setColor(color::RGBA((uint8_t)(pixel[0] * result->baseColor.r / 255),
													  (uint8_t)(pixel[1] * result->baseColor.g / 255),
													  (uint8_t)(pixel[2] * result->baseColor.b / 255), pixel[3]),
										  x, y);
			}
		}
		result->baseColorFactor = 0.0f;
	}
	if (p.get("texture_repeat").text == "false") {
		result->wrapS = result->wrapT = image::TextureWrap::ClampToEdge;
	}
	struct Mapping {
		const char *name;
		palette::MaterialProperty property;
	};
	static const Mapping mapping[] = {{"metallic", palette::MaterialMetal},
									  {"roughness", palette::MaterialRoughness},
									  {"metallic_specular", palette::MaterialSpecular}};
	for (const Mapping &m : mapping) {
		if (p.has(m.name)) {
			result->material.setValue(m.property, (float)p.get(m.name).number());
		}
	}
	if (p.get("emission_enabled").text == "true") {
		const color::RGBA emission = godotColor(p.get("emission"));
		result->emitColor = emission;
		const float energy = (float)p.get("emission_energy_multiplier").number(1.0);
		const float brightness = math::max(emission.r, math::max(emission.g, emission.b)) / 255.0f;
		result->material.setValue(palette::MaterialEmit, energy * brightness);
	}
	// Preserve vengi properties which have no direct StandardMaterial3D equivalent.
	for (int i = palette::MaterialMetal; i < (int)palette::MaterialMax; ++i) {
		const auto prop = (palette::MaterialProperty)i;
		const core::String key = core::String("metadata/vengi_") + palette::MaterialPropertyName(prop);
		if (p.has(key)) {
			result->material.setValue(prop, (float)p.get(key).number());
		}
	}
	if (p.has("metadata/vengi_type")) {
		const int typeId = (int)p.get("metadata/vengi_type").number();
		// TODO: FORMAT: use MaterialTypeNames - and not the numbers - as they might change
		if (typeId >= 0 && typeId <= (int)palette::MaterialType::Media) {
			result->material.type = (palette::MaterialType)typeId;
		}
	} else if (result->material.emit > 0.0f) {
		result->material.type = palette::MaterialType::Emit;
	} else if (result->transparency > 0.0f) {
		result->material.type = palette::MaterialType::Glass;
	} else if (result->material.metal > 0.0f) {
		result->material.type = palette::MaterialType::Metal;
	}
	return result;
}

static bool godotBytes(const GodotValue &v, core::DynamicArray<uint8_t> &bytes) {
	if (v.text != "PackedByteArray") {
		return false;
	}
	bytes = v.bytes;
	return true;
}

static bool loadGodotSurface(const GodotValue &surface, Mesh &mesh, MeshMaterialIndex materialIdx, bool vertexColors) {
	const int primitive = (int)surface.get("primitive").number(-1);
	if (primitive != 3 && primitive != 4) {
		Log::error("Unsupported Godot primitive %i (expected triangles or triangle strip)", primitive);
		return false;
	}
	const size_t first = mesh.vertices.size();
	voxel::IndexArray indices;
	const GodotValue &arrays = surface.get("arrays");
	if (!arrays.values.empty()) {
		if (arrays.values.size() != 13) {
			return false;
		}
		const GodotValue &positions = arrays.values[0];
		if (positions.text != "PackedVector3Array" || positions.values.size() % 3) {
			return false;
		}
		const size_t count = positions.values.size() / 3;
		const GodotValue &colors = arrays.values[3];
		const GodotValue &uvs = arrays.values[4];
		if (!colors.values.empty() && colors.values.size() != count * 4) {
			return false;
		}
		if (!uvs.values.empty() && uvs.values.size() != count * 2) {
			return false;
		}
		for (size_t i = 0; i < count; ++i) {
			MeshVertex v;
			for (int j = 0; j < 3; ++j) {
				v.pos[j] = (float)positions.values[i * 3 + j].number(math::NotANumber);
			}
			if (vertexColors && !colors.values.empty()) {
				v.color =
					color::getRGBA(math::Vec4f(colors.values[i * 4].number(), colors.values[i * 4 + 1].number(),
											 colors.values[i * 4 + 2].number(), colors.values[i * 4 + 3].number()));
			}
			if (!uvs.values.empty()) {
				v.uv = math::Vec2f(uvs.values[i * 2].number(), uvs.values[i * 2 + 1].number());
			}
			v.materialIdx = materialIdx;
			mesh.vertices.push_back(v);
		}
		for (const GodotValue &index : arrays.values[12].values) {
			const double n = index.number(-1);
			if (n < 0 || n >= count || math::floor(n) != n) {
				return false;
			}
			indices.push_back((voxel::IndexType)n);
		}
	} else {
		const double countValue = surface.get("vertex_count").number(-1);
		const double formatValue = surface.get("format").number(-1);
		if (countValue <= 0 || countValue > math::MaxInteger || math::floor(countValue) != countValue || formatValue < 0 ||
			formatValue >= (double)(1ULL << 44) || math::floor(formatValue) != formatValue)
			return false;
		const size_t count = (size_t)countValue;
		const uint64_t format = (uint64_t)formatValue;
		// Godot 4: positions precede a separate normal/tangent block. Attributes
		// (RGBA8 colors, UVs and custom channels) are interleaved in another buffer.
		const bool compressed = (format & (1ULL << 29)) != 0;
		if (!(format & 1) || (format & (1ULL << 25))) {
			return false;
		}
		core::DynamicArray<uint8_t> vertices, attributes, indexData;
		if (!godotBytes(surface.get("vertex_data"), vertices)) {
			return false;
		}
		const size_t positionStride = compressed ? 8 : 12;
		const size_t normalStride = ((format & 2) ? 4 : 0) + ((format & 4) && !compressed ? 4 : 0);
		if (vertices.size() < count * (positionStride + normalStride)) {
			return false;
		}
		size_t attributeStride = (format & 8) ? 4 : 0;
		const size_t uvOffset = attributeStride;
		if (format & 16) {
			attributeStride += compressed ? 4 : 8;
		}
		if (format & 32) {
			attributeStride += compressed ? 4 : 8;
		}
		static const size_t customSizes[] = {4, 4, 4, 8, 4, 8, 12, 16};
		for (int c = 0; c < 4; ++c) {
			if (format & (1ULL << (6 + c))) {
				attributeStride += customSizes[(format >> (13 + c * 3)) & 7];
			}
		}
		if (attributeStride &&
			(!godotBytes(surface.get("attribute_data"), attributes) || attributes.size() < count * attributeStride))
			return false;
		const GodotValue &aabb = surface.get("aabb");
		if (compressed && aabb.values.size() != 6)
			return false;
		for (size_t i = 0; i < count; ++i) {
			MeshVertex v;
			io::MemoryReadStream positions(vertices.data() + i * positionStride, positionStride);
			for (int j = 0; j < 3; ++j) {
				if (compressed) {
					uint16_t n;
					positions.readUInt16(n);
					v.pos[j] = (float)(aabb.values[j].number() + n / 65535.0 * aabb.values[j + 3].number());
				} else {
					positions.readFloat(v.pos[j]);
				}
			}
			if (vertexColors && (format & 8)) {
				const uint8_t *c = attributes.data() + i * attributeStride;
				v.color = color::RGBA(c[0], c[1], c[2], c[3]);
			}
			if (format & 16) {
				io::MemoryReadStream uv(attributes.data() + i * attributeStride + uvOffset, compressed ? 4 : 8);
				if (compressed) {
					const GodotValue &uvScale = surface.get("uv_scale");
					for (int j = 0; j < 2; ++j) {
						const float scale = uvScale.values.size() == 4u ? (float)uvScale.values[j].number() : 0.0f;
						uint16_t packed;
						uv.readUInt16(packed);
						const float n = packed / 65535.0f;
						v.uv[j] = scale == 0.0f ? n : (n - 0.5f) * scale;
					}
				} else {
					uv.readFloat(v.uv.x);
					uv.readFloat(v.uv.y);
				}
			}
			v.materialIdx = materialIdx;
			mesh.vertices.push_back(v);
		}
		const double indexCountValue = surface.get("index_count").number();
		if (indexCountValue < 0 || indexCountValue > math::MaxInteger || math::floor(indexCountValue) != indexCountValue)
			return false;
		const size_t indexCount = (size_t)indexCountValue;
		if (indexCount) {
			const size_t stride = count <= 65536 ? 2 : 4;
			if (!godotBytes(surface.get("index_data"), indexData) || indexData.size() != indexCount * stride)
				return false;
			io::MemoryReadStream indexStream(indexData.data(), indexData.size());
			for (size_t i = 0; i < indexCount; ++i) {
				uint32_t index;
				if (stride == 2u) {
					uint16_t n;
					indexStream.readUInt16(n);
					index = n;
				} else {
					indexStream.readUInt32(index);
				}
				if (index >= count)
					return false;
				indices.push_back(index);
			}
		}
	}
	const size_t count = mesh.vertices.size() - first;
	if (count == 0u) {
		return false;
	}
	for (size_t i = first; i < mesh.vertices.size(); ++i) {
		mesh.vertices[i].uv.y = 1.0f - mesh.vertices[i].uv.y;
		const math::Vec3f &p = mesh.vertices[i].pos;
		if (!math::all(math::isfinite(p))) {
			return false;
		}
	}
	if (indices.empty()) {
		for (size_t i = 0; i < count; ++i) {
			indices.push_back((voxel::IndexType)i);
		}
	}
	if (primitive == 3 && indices.size() % 3u)
		return false;
	if (indices.size() < 3u)
		return false;
	for (size_t i = 0; i + 2u < indices.size(); i += primitive == 3 ? 3u : 1u) {
		// Godot front faces use clockwise winding.
		const bool odd = primitive == 4 && (i & 1);
		mesh.indices.push_back((voxel::IndexType)first + indices[i + (odd ? 1 : 2)]);
		mesh.indices.push_back((voxel::IndexType)first + indices[i + (odd ? 2 : 1)]);
		mesh.indices.push_back((voxel::IndexType)first + indices[i]);
	}
	return true;
}

static bool loadGodotPrimitive(GodotResources &resources, const GodotResource &resource, const GodotDocument &doc,
							   const GodotValue &nodeProperties, Mesh &mesh) {
	const core::String type = resources.type(resource);
	const GodotValue &p = resource.section->properties;
	const GodotValue &ref =
		nodeProperties.has("material_override") && nodeProperties.get("material_override").text != "null"
			? nodeProperties.get("material_override")
			: p.get("material");
	const GodotDocument &materialDoc = &ref == &p.get("material") ? *resource.document : doc;
	MeshMaterialPtr material = loadGodotMaterial(resources, materialDoc, ref);
	if (!material && !ref.text.empty() && ref.text != "null")
		return false;
	if (material)
		mesh.materials.push_back(material);
	const MeshMaterialIndex matIdx = material ? 0 : -1;
	if (type == "BoxMesh") {
		// Emit unique verts per face so albedo textures sample correctly (Pixelorama 3D layers).
		const math::Vec3f size = godotVec3(p.get("size"), math::Vec3f(1.0f));
		const float hx = 0.5f * size.x;
		const float hy = 0.5f * size.y;
		const float hz = 0.5f * size.z;
		// Face order matches Godot BoxMesh: +Z, +X, -Z, -X, +Y, -Y. Clockwise winding.
		const math::Vec3f corners[6][4] = {
			{{-hx, -hy, hz}, {hx, -hy, hz}, {-hx, hy, hz}, {hx, hy, hz}},
			{{hx, -hy, hz}, {hx, -hy, -hz}, {hx, hy, hz}, {hx, hy, -hz}},
			{{hx, -hy, -hz}, {-hx, -hy, -hz}, {hx, hy, -hz}, {-hx, hy, -hz}},
			{{-hx, -hy, -hz}, {-hx, -hy, hz}, {-hx, hy, -hz}, {-hx, hy, hz}},
			{{-hx, hy, hz}, {hx, hy, hz}, {-hx, hy, -hz}, {hx, hy, -hz}},
			{{-hx, -hy, -hz}, {hx, -hy, -hz}, {-hx, -hy, hz}, {hx, -hy, hz}},
		};
		const math::Vec2f uvs[4] = {{0.0f, 1.0f}, {1.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}};
		const voxel::IndexType first = (voxel::IndexType)mesh.vertices.size();
		for (int face = 0; face < 6; ++face) {
			for (int i = 0; i < 4; ++i) {
				MeshVertex v;
				v.pos = corners[face][i];
				v.uv = uvs[i];
				v.materialIdx = matIdx;
				mesh.vertices.push_back(v);
			}
			const voxel::IndexType b = first + (voxel::IndexType)(face * 4);
			// Godot front faces use clockwise winding.
			mesh.indices.push_back(b + 0);
			mesh.indices.push_back(b + 2);
			mesh.indices.push_back(b + 1);
			mesh.indices.push_back(b + 1);
			mesh.indices.push_back(b + 2);
			mesh.indices.push_back(b + 3);
		}
		return true;
	}
	if (type == "PlaneMesh" || type == "QuadMesh") {
		const GodotValue &sizeValue = p.get("size");
		const math::Vec2f size = sizeValue.values.size() == 2u
								   ? math::Vec2f(sizeValue.values[0].number(), sizeValue.values[1].number())
								   : math::Vec2f(type == "PlaneMesh" ? 2.0f : 1.0f);
		const int orientation = (int)p.get("orientation").number(type == "PlaneMesh" ? 1 : 2);
		const math::Vec3f offset = godotVec3(p.get("center_offset"));
		for (int i = 0; i < 4; ++i) {
			MeshVertex v;
			v.uv = math::Vec2f(i & 1 ? 1.0f : 0.0f, i & 2 ? 0.0f : 1.0f);
			const float x = (i & 1 ? 0.5f : -0.5f) * size.x;
			const float y = (i & 2 ? 0.5f : -0.5f) * size.y;
			v.pos = (orientation == 0	? math::Vec3f(0, x, y)
					 : orientation == 1 ? math::Vec3f(x, 0, -y)
										: math::Vec3f(x, y, 0)) +
					offset;
			v.materialIdx = matIdx;
			mesh.vertices.push_back(v);
		}
		static const voxel::IndexType indices[] = {0, 1, 2, 1, 3, 2};
		mesh.indices.append(indices, lengthof(indices));
		return true;
	}
	Log::error("Unsupported Godot mesh resource %s", type.c_str());
	return false;
}

static bool loadGodotMesh(GodotResources &resources, const GodotDocument &doc, const GodotValue &ref,
						  const GodotValue &nodeProperties, Mesh &mesh) {
	const GodotResource resource = resources.resolve(doc, ref);
	if (!resource) {
		Log::error("Missing Godot mesh resource");
		return false;
	}
	if (resources.type(resource) != "ArrayMesh")
		return loadGodotPrimitive(resources, resource, doc, nodeProperties, mesh);
	const GodotValue &surfaces = resource.section->properties.get("_surfaces");
	if (surfaces.values.empty())
		return false;
	for (size_t i = 0; i < surfaces.values.size(); ++i) {
		const GodotValue &surface = surfaces.values[i];
		const GodotValue *materialRef = &surface.get("material");
		const GodotDocument *materialDoc = resource.document;
		const core::String overrideKey = core::String::format("surface_material_override/%i", (int)i);
		if (nodeProperties.has(overrideKey) && nodeProperties.get(overrideKey).text != "null") {
			materialRef = &nodeProperties.get(overrideKey);
			materialDoc = &doc;
		}
		if (nodeProperties.has("material_override") && nodeProperties.get("material_override").text != "null") {
			materialRef = &nodeProperties.get("material_override");
			materialDoc = &doc;
		}
		MeshMaterialPtr material = loadGodotMaterial(resources, *materialDoc, *materialRef);
		if (!material && materialRef->text != "null" && !materialRef->text.empty()) {
			Log::error("Unsupported or missing Godot material");
			return false;
		}
		bool vertexColors = false;
		if (material) {
			const GodotResource m = resources.resolve(*materialDoc, *materialRef);
			vertexColors = m.section->properties.get("vertex_color_use_as_albedo").text == "true";
			if (vertexColors)
				material->baseColorFactor = 0.0f;
		}
		const MeshMaterialIndex idx = material ? (MeshMaterialIndex)mesh.materials.size() : -1;
		if (material)
			mesh.materials.push_back(material);
		if (!loadGodotSurface(surface, mesh, idx, vertexColors))
			return false;
	}
	return !mesh.indices.empty();
}

static bool godotTransform(const GodotValue &properties, math::Mat4f &m) {
	if (properties.has("transform")) {
		const GodotValue &v = properties.get("transform");
		if (v.text != "Transform3D" || v.values.size() != 12u) {
			return false;
		}
		for (int i = 0; i < 12; ++i) {
			const float n = (float)v.values[i].number(math::NotANumber);
			if (!math::isfinite(n))
				return false;
			// Transform3D's text form stores basis rows, then translation.
			if (i < 9)
				m[i % 3][i / 3] = n;
			else
				m[3][i - 9] = n;
		}
	} else {
		const math::Vec3f position = godotVec3(properties.get("position"));
		const math::Vec3f rotation = godotVec3(properties.get("rotation"));
		const math::Vec3f scale = godotVec3(properties.get("scale"), math::Vec3f(1.0f));
		// Node3D's default Euler order is YXZ.
		m = math::translate(math::Mat4f(1.0f), position) *
			math::rotate(math::rotate(math::rotate(math::Mat4f(1.0f), rotation.y, math::Vec3f(0, 1, 0)), rotation.x,
									math::Vec3f(1, 0, 0)),
						rotation.z, math::Vec3f(0, 0, 1)) *
			math::scale(math::Mat4f(1.0f), scale);
	}
	return true;
}

static constexpr const char *GodotNodeType = "godot_node_type";
static constexpr const char *GodotTopLevel = "godot_top_level";
static constexpr const char *GodotSceneSun = "godot_scene_sun";

static bool loadGodotSun(const GodotValue &properties, scenegraph::SceneGraphNode &node) {
	const float energy = properties.has("light_energy") ? (float)properties.get("light_energy").number(math::NotANumber) : 1.0f;
	const float area =
		properties.has("light_angular_distance") ? (float)properties.get("light_angular_distance").number(math::NotANumber) : 0.0f;
	if (!math::isfinite(energy) || energy < 0.0f || !math::isfinite(area) || area < 0.0f)
		return false;
	const auto &c = properties.get("light_color");
	if (properties.has("light_color")) {
		if (c.text != "Color" || c.values.size() != 4u) {
			return false;
		}
		for (const auto &component : c.values) {
			if (!math::isfinite(component.number(math::NotANumber))) {
				return false;
			}
		}
	}
	node.setProperty(GodotNodeType, "DirectionalLight3D");
	node.setProperty(GodotSceneSun, false);
	node.setProperty(GodotTopLevel, properties.get("top_level").text == "true");
	node.setProperty(scenegraph::PropSunIntensity, energy);
	node.setProperty(scenegraph::PropSunArea, area);
	node.setProperty(scenegraph::PropSunColor, godotColor(c));
	node.setProperty(scenegraph::PropSunDisk, properties.get("sky_mode").number() != 1.0);
	node.setProperty(scenegraph::PropSunShadows, properties.get("shadow_enabled").text == "true");
	return true;
}

static math::Mat4f godotWorldMatrix(const scenegraph::SceneGraph &graph, const scenegraph::SceneGraphNode &node) {
	// Compose local matrices so nonuniform parent scales retain their full basis.
	math::Mat4f matrix = node.transform(0).calculateLocalMatrix();
	const auto *basisParent = node.property(GodotTopLevel) == "true" ? nullptr : graph.parentNode(node);
	while (basisParent) {
		matrix = basisParent->transform(0).calculateLocalMatrix() * matrix;
		if (basisParent->property(GodotTopLevel) == "true")
			break;
		basisParent = graph.parentNode(*basisParent);
	}
	return matrix;
}

static bool godotSunDirection(const math::Mat4f &matrix, math::Vec3f &direction) {
	// Light3D disables scale and orthonormalizes its global basis. Its Z axis is
	// perpendicular to X and Y, which matters under rotated, nonuniform parents.
	const math::Vec3f normal = math::cross(math::Vec3f(matrix[0]), math::Vec3f(matrix[1]));
	const float length = math::length(normal);
	const float determinant = math::dot(normal, math::Vec3f(matrix[2]));
	if (!math::isfinite(length) || length < 0.000001f || !math::isfinite(determinant) || determinant == 0.0f)
		return false;
	direction = normal / length;
	if (determinant < 0.0f)
		direction = -direction;
	return true;
}

static bool applyGodotSun(scenegraph::SceneGraph &graph, scenegraph::SceneGraphNode &sun) {
	// Godot emits directional light along -Z; +Z points towards the sun.
	const math::Mat4f matrix = godotWorldMatrix(graph, sun);
	math::Vec3f direction;
	if (!godotSunDirection(matrix, direction))
		return false;
	float azimuth = math::degrees(math::atan(direction.z, direction.x));
	if (math::length(math::Vec2f(direction.x, direction.z)) < 0.000001f) {
		// At the zenith/nadir, retain the heading from the horizontal basis axis.
		const math::Vec3f x(matrix[0]);
		azimuth = math::degrees(math::atan(x.x, -x.z));
	}
	if (azimuth < 0.0f)
		azimuth += 360.0f;
	bool visible = sun.visible();
	const scenegraph::SceneGraphNode *parent = graph.parentNode(sun);
	while (parent) {
		visible &= parent->visible();
		parent = graph.parentNode(*parent);
	}
	auto &root = graph.node(graph.root().id());
	root.setProperty(scenegraph::PropSunElevation, math::degrees(math::asin(math::clamp(direction.y, -1.0f, 1.0f))));
	root.setProperty(scenegraph::PropSunAzimuth, azimuth);
	sun.setProperty(GodotSceneSun, true);
	root.setProperty(scenegraph::PropSunIntensity, visible ? sun.propertyf(scenegraph::PropSunIntensity) : 0.0f);
	for (const char *key :
		 {scenegraph::PropSunColor, scenegraph::PropSunArea, scenegraph::PropSunDisk, scenegraph::PropSunShadows}) {
		root.setProperty(key, sun.property(key));
	}
	return true;
}

// Vengi uses frame indices rather than seconds, as does the glTF importer.
static constexpr double GodotAnimationFPS = 24.0;
static constexpr int GodotMaxAnimationSamples = 1000000;
static constexpr const char *GodotAnimationLength = "godot_animation_length/";
static constexpr const char *GodotAnimationLoop = "godot_animation_loop/";

static core::String godotString(const GodotValue &v) {
	return v.values.size() == 1u && (v.text == "NodePath" || v.text == "StringName") ? v.values[0].text : v.text;
}

static core::String godotNodePath(const core::String &base, const core::String &relative) {
	if (!relative.empty() && relative[0] == '/')
		return "";
	core::DynamicArray<core::String> parts, resolved;
	core::string::splitString(base + "/" + relative, parts, "/");
	for (const core::String &part : parts) {
		if (part == "." || part.empty())
			continue;
		if (part == "..") {
			if (resolved.empty())
				return "";
			resolved.pop();
		} else
			resolved.push_back(part);
	}
	const core::String result = core::string::join(resolved, "/");
	return result.empty() ? core::String(".") : result;
}

struct GodotAnimationKey {
	double time = 0.0;
	float transition = 1.0f;
	math::Vec4f value{0.0f};
};

struct GodotAnimationTrack {
	int nodeId = InvalidNodeId;
	int channel = 0; // position, quaternion, scale
	int interpolation = 1;
	bool loopWrap = true;
	core::DynamicArray<GodotAnimationKey> keys;
};

static float godotEase(float t, float curve) {
	if (curve > 0.0f)
		return curve < 1.0f ? 1.0f - math::pow(1.0f - t, 1.0f / curve) : math::pow(t, curve);
	if (curve < 0.0f)
		return t < 0.5f ? math::pow(t * 2.0f, -curve) * 0.5f
						: (1.0f - math::pow(1.0f - (t - 0.5f) * 2.0f, -curve)) * 0.5f + 0.5f;
	return 0.0f;
}

static math::Vec4f sampleGodotTrack(const GodotAnimationTrack &track, double time, double length, bool loop) {
	const auto &keys = track.keys;
	if (keys.size() == 1u)
		return keys[0].value;
	size_t next = 0, upper = keys.size();
	while (next < upper) {
		const size_t middle = next + (upper - next) / 2;
		if (keys[middle].time <= time + 1e-8)
			next = middle + 1;
		else
			upper = middle;
	}
	const GodotAnimationKey *a;
	const GodotAnimationKey *b;
	double start, end;
	if (next == 0 || next == keys.size()) {
		if (!loop || !track.loopWrap)
			return keys[next == 0 ? 0 : keys.size() - 1].value;
		a = &keys.back();
		b = &keys.front();
		start = a->time - (next == 0 ? length : 0.0);
		end = b->time + (next == 0 ? 0.0 : length);
	} else {
		a = &keys[next - 1];
		b = &keys[next];
		start = a->time;
		end = b->time;
	}
	if (end <= start || track.interpolation == 0)
		return a->value;
	const float t = godotEase(math::clamp((float)((time - start) / (end - start)), 0.0f, 1.0f), a->transition);
	if (track.channel == 1) {
		const math::Quatf q = math::normalize(math::slerp(math::Quatf(a->value.w, a->value.x, a->value.y, a->value.z),
													  math::Quatf(b->value.w, b->value.x, b->value.y, b->value.z), t));
		return math::Vec4f(q.x, q.y, q.z, q.w);
	}
	return math::mix(a->value, b->value, t);
}

static bool readGodotTracks(const GodotValue &properties, const core::String &rootPath,
							const core::StringMap<int> &paths, core::DynamicArray<GodotAnimationTrack> &tracks) {
	if (properties.has("_compression")) {
		Log::error("Compressed Godot animation tracks are not supported");
		return false;
	}
	// Properties, rather than a numeric loop, allow disabled and unrelated tracks
	// to be skipped without requiring contiguous supported track indices.
	for (const core::String &key : properties.keys) {
		if (!core::string::startsWith(key, "tracks/") || !core::string::endsWith(key, "/type"))
			continue;
		const core::String prefix = key.substr(0, key.size() - 4);
		if (properties.get(prefix + "enabled").text == "false")
			continue;
		const core::String &type = properties.get(key).text;
		GodotAnimationTrack track;
		if (type == "position_3d")
			track.channel = 0;
		else if (type == "rotation_3d")
			track.channel = 1;
		else if (type == "scale_3d")
			track.channel = 2;
		else {
			Log::warn("Skipping unsupported Godot animation track type %s", type.c_str());
			continue;
		}
		track.interpolation = (int)properties.get(prefix + "interp").number(1);
		if (track.interpolation != 0 && track.interpolation != 1) {
			Log::error("Unsupported Godot transform interpolation %i", track.interpolation);
			return false;
		}
		track.loopWrap = properties.get(prefix + "loop_wrap").text != "false";
		core::String path = godotString(properties.get(prefix + "path"));
		const size_t colon = path.find(":");
		if (colon != core::String::npos)
			path = path.substr(0, colon);
		const core::String resolved = godotNodePath(rootPath, path);
		const auto entry = paths.find(resolved);
		if (entry == paths.end()) {
			Log::error("Missing Godot animation target %s", path.c_str());
			return false;
		}
		track.nodeId = entry->value;
		const GodotValue &data = properties.get(prefix + "keys");
		const size_t stride = track.channel == 1 ? 6 : 5;
		if ((data.text != "PackedFloat32Array" && data.text != "PackedFloat64Array") || data.values.size() % stride)
			return false;
		for (size_t i = 0; i < data.values.size(); i += stride) {
			GodotAnimationKey k;
			k.time = data.values[i].number(math::NotANumber);
			k.transition = (float)data.values[i + 1].number(math::NotANumber);
			if (!math::isfinite(k.time) || k.time < 0 || !math::isfinite(k.transition) ||
				(!track.keys.empty() && k.time <= track.keys.back().time))
				return false;
			for (size_t c = 0; c < stride - 2; ++c) {
				k.value[c] = (float)data.values[i + 2 + c].number(math::NotANumber);
				if (!math::isfinite(k.value[c]))
					return false;
			}
			if (track.channel == 1) {
				const float len = math::length(k.value);
				if (len < 1e-6f)
					return false;
				k.value /= len;
			}
			track.keys.push_back(k);
		}
		if (!track.keys.empty())
			tracks.push_back(core::move(track));
	}
	return true;
}

static bool loadGodotAnimations(GodotResources &resources, const GodotDocument &doc, const core::StringMap<int> &paths,
								scenegraph::SceneGraph &graph, const math::Vec3f &scale) {
	const core::String originalAnimation = graph.activeAnimation();
	core::Map<int, scenegraph::SceneGraphTransform> rest;
	for (const auto &entry : graph.nodes())
		rest.put(entry->value.id(), entry->value.transform(0));
	core::String firstAnimation, autoplay;
	for (const GodotSection &section : doc.sections) {
		if (section.tag != "node" || section.attributes.get("type").text != "AnimationPlayer")
			continue;
		const GodotValue &p = section.properties;
		const core::String parent = section.attributes.has("parent") ? section.attributes.get("parent").text : ".";
		const core::String playerPath =
			parent == "." ? section.attributes.get("name").text : parent + "/" + section.attributes.get("name").text;
		const core::String rootPath =
			godotNodePath(playerPath, p.has("root_node") ? godotString(p.get("root_node")) : core::String(".."));
		GodotValue libraries = p.get("libraries");
		for (size_t i = 0; i < p.keys.size(); ++i) {
			if (core::string::startsWith(p.keys[i], "libraries/")) {
				libraries.keys.push_back(p.keys[i].substr(10));
				libraries.values.push_back(p.values[i]);
			}
		}
		for (size_t lib = 0; lib < libraries.keys.size(); ++lib) {
			const GodotResource library = resources.resolve(doc, libraries.values[lib]);
			if (!library || resources.type(library) != "AnimationLibrary")
				return false;
			const GodotValue &animations = library.section->properties.get("_data");
			for (size_t ai = 0; ai < animations.keys.size(); ++ai) {
				const GodotResource animation = resources.resolve(*library.document, animations.values[ai]);
				if (!animation || resources.type(animation) != "Animation")
					return false;
				const GodotValue &props = animation.section->properties;
				core::String name =
					libraries.keys[lib].empty() ? animations.keys[ai] : libraries.keys[lib] + "/" + animations.keys[ai];
				const core::String playbackName = name;
				if (props.has("metadata/vengi_name"))
					name = props.get("metadata/vengi_name").text;
				if (name.empty())
					return false;
				if (name != "Default") {
					while (graph.hasAnimation(name))
						name += "_2";
				}
				const double length = props.get("length").number(1.0);
				const double loopMode = props.get("loop_mode").number();
				if (length <= 0 || !math::isfinite(length) || length * GodotAnimationFPS > GodotMaxAnimationSamples ||
					loopMode < 0 || loopMode > 2 || math::floor(loopMode) != loopMode)
					return false;
				core::DynamicArray<GodotAnimationTrack> tracks;
				if (!readGodotTracks(props, rootPath, paths, tracks))
					return false;
				if (tracks.empty())
					continue;
				const int frames = (int)math::ceil(length * GodotAnimationFPS - 1e-6);
				if ((int64_t)(frames + 1) * tracks.size() > GodotMaxAnimationSamples) {
					Log::error("Godot animation exceeds the import sample limit");
					return false;
				}
				if (!graph.hasAnimation(name))
					graph.addAnimation(name);
				for (const auto &entry : graph.nodes()) {
					auto &node = entry->value;
					node.setAnimation(name);
					scenegraph::SceneGraphKeyFrames keyframes;
					scenegraph::SceneGraphKeyFrame pose;
					pose.setTransform(rest.find(node.id())->value);
					keyframes.push_back(pose);
					node.setKeyFrames(keyframes);
				}
				core::Map<int, bool> targets;
				for (const GodotAnimationTrack &track : tracks)
					targets.put(track.nodeId, true);
				for (const auto &target : targets) {
					auto &node = graph.node(target->key);
					scenegraph::SceneGraphKeyFrames keyframes;
					keyframes.reserve(frames + 1);
					for (int frame = 0; frame <= frames; ++frame) {
						scenegraph::SceneGraphKeyFrame keyframe;
						keyframe.frameIdx = frame;
						keyframe.setTransform(rest.find(node.id())->value);
						auto &transform = keyframe.transform();
						const double time = math::min(frame / GodotAnimationFPS, length);
						for (const GodotAnimationTrack &track : tracks) {
							if (track.nodeId != node.id())
								continue;
							const math::Vec4f v = sampleGodotTrack(track, time, length, loopMode != 0);
							if (track.channel == 0)
								transform.setLocalTranslation(math::Vec3f(v) * scale);
							else if (track.channel == 1)
								transform.setLocalOrientation(math::Quatf(v.w, v.x, v.y, v.z));
							else
								transform.setLocalScale(math::Vec3f(v));
						}
						keyframes.push_back(keyframe);
					}
					node.setKeyFrames(keyframes);
				}
				graph.node(0).setProperty(core::String(GodotAnimationLength) + name,
										  core::String::format("%.9g", length));
				graph.node(0).setProperty(core::String(GodotAnimationLoop) + name,
										  core::String::format("%i", (int)loopMode));
				if (firstAnimation.empty() && playbackName != "RESET")
					firstAnimation = name;
				if (godotString(p.get("autoplay")) == playbackName)
					autoplay = name;
			}
		}
	}
	if (!autoplay.empty())
		graph.node(0).setProperty("godot_animation_autoplay", autoplay);
	graph.setAnimation(!autoplay.empty() ? autoplay : firstAnimation.empty() ? originalAnimation : firstAnimation);
	graph.updateTransforms();
	return true;
}

} // namespace

bool GodotSceneFormat::voxelizeGroups(const core::String &filename, const io::ArchivePtr &archive,
									  scenegraph::SceneGraph &sceneGraph, const LoadContext &ctx) {
	GodotDocument doc;
	if (!readDocument(filename, archive, doc) || doc.sections[0].tag != "gd_scene" ||
		(doc.sections[0].attributes.has("format") && doc.sections[0].attributes.get("format").number() != 3)) {
		Log::error("Invalid Godot 4 text scene");
		return false;
	}
	GodotResources resources(archive);
	core::StringMap<int> paths;
	core::DynamicArray<int> suns;
	bool root = true;
	for (const GodotSection &section : doc.sections) {
		if (section.tag != "node")
			continue;
		if (stopExecution())
			return false;
		const GodotValue &a = section.attributes;
		const GodotValue &p = section.properties;
		if (a.has("instance")) {
			Log::error("Instanced Godot scenes are not supported; make the scene local before importing");
			return false;
		}
		int parent = 0;
		core::String path = ".";
		if (!root) {
			const core::String &parentPath = a.get("parent").text;
			auto entry = paths.find(parentPath);
			if (entry == paths.end()) {
				Log::error("Missing Godot parent node %s", parentPath.c_str());
				return false;
			}
			parent = entry->value;
			path = parentPath == "." ? a.get("name").text : parentPath + "/" + a.get("name").text;
		} else if (a.has("parent"))
			return false;
		if (paths.hasKey(path))
			return false;
		const core::String &type = a.get("type").text;
		if (type == "AnimationPlayer" || type == "AnimationTree") {
			paths.put(path, parent);
			root = false;
			continue;
		}
		int nodeId;
		if (type == "MeshInstance3D" && p.has("mesh") && p.get("mesh").text != "null") {
			Mesh mesh;
			if (!loadGodotMesh(resources, doc, p.get("mesh"), p, mesh))
				return false;
			nodeId = importMesh(a.get("name").text, sceneGraph, core::move(mesh), parent, false, ctx.progress);
		} else {
			scenegraph::SceneGraphNodeType nodeType = scenegraph::SceneGraphNodeType::Group;
			if (type == "Camera3D")
				nodeType = scenegraph::SceneGraphNodeType::Camera;
			else if (type == "GPUParticles3D" || type == "CPUParticles3D")
				nodeType = scenegraph::SceneGraphNodeType::ParticleEmitter;
			else if (type == "Marker3D")
				nodeType = scenegraph::SceneGraphNodeType::Point;
			if (root && nodeType == scenegraph::SceneGraphNodeType::Group) {
				nodeId = sceneGraph.root().id();
				sceneGraph.node(nodeId).setName(a.get("name").text);
			} else {
				scenegraph::SceneGraphNode node(nodeType);
				node.setName(a.get("name").text);
				nodeId = sceneGraph.emplace(core::move(node), parent);
			}
		}
		if (nodeId == InvalidNodeId)
			return false;
		scenegraph::SceneGraphNode &node = sceneGraph.node(nodeId);
		math::Mat4f matrix(1.0f);
		if (!godotTransform(p, matrix))
			return false;
		if (type == "DirectionalLight3D" && math::length(math::Vec3f(matrix[2])) < 0.000001f)
			return false;
		matrix[3] *= math::Vec4f(sceneInputScale(), 1.0f);
		node.transform(0).setLocalMatrix(matrix);
		node.setVisible(p.get("visible").text != "false");
		if (node.isCameraNode()) {
			auto &camera = scenegraph::toCameraNode(node);
			camera.setNearPlane((float)p.get("near").number(0.05));
			camera.setFarPlane((float)p.get("far").number(4000.0));
			camera.setFieldOfView((int)p.get("fov").number(75));
			if (p.get("projection").number() == 1)
				camera.setOrthographic();
			else
				camera.setPerspective();
		}
		for (size_t i = 0; i < p.keys.size(); ++i) {
			if (core::string::startsWith(p.keys[i], "metadata/vengi_particle_"))
				node.setProperty("particle." + p.keys[i].substr(24), p.values[i].text);
			else if (core::string::startsWith(p.keys[i], "metadata/"))
				node.setProperty(p.keys[i].substr(9), p.values[i].text);
		}
		if (node.isParticleEmitterNode()) {
			scenegraph::SceneGraphNodeParticleEmitter &emitter = scenegraph::toParticleEmitterNode(node);
			if (!emitter.hasParameter(scenegraph::SceneGraphNodeParticleEmitter::Parameter::Count)) {
				if (p.has("amount"))
					emitter.setCount((float)(int)p.get("amount").number(1.0));
				if (p.has("lifetime"))
					emitter.setLife((float)p.get("lifetime").number(1.0));
				if (p.has("one_shot"))
					emitter.setAutoEmit(p.get("one_shot").text != "true");
				if (p.has("seed"))
					emitter.setSeed((int)p.get("seed").number(1.0));
			}
		}
		if (p.has("top_level"))
			node.setProperty(GodotTopLevel, p.get("top_level").text == "true");
		if (type == "DirectionalLight3D") {
			if (!loadGodotSun(p, node))
				return false;
			suns.push_back(nodeId);
		}
		paths.put(path, nodeId);
		root = false;
	}
	sceneGraph.updateTransforms();
	// The scene graph has one scene sun. Keep every native light node for export,
	// and use the first visible directional light for the editor's sun settings.
	if (!suns.empty()) {
		int sunId = suns.front();
		for (int id : suns) {
			const auto &sun = sceneGraph.node(id);
			bool visible = sun.visible();
			const auto *parent = sceneGraph.parentNode(sun);
			while (parent) {
				visible &= parent->visible();
				parent = sceneGraph.parentNode(*parent);
			}
			if (visible) {
				sunId = id;
				break;
			}
		}
		if (!applyGodotSun(sceneGraph, sceneGraph.node(sunId)))
			return false;
	}
	return !root && loadGodotAnimations(resources, doc, paths, sceneGraph, sceneInputScale());
}

// https://docs.godotengine.org/en/stable/classes/class_transform3d.html
static core::String createTransform(const scenegraph::SceneGraph &sceneGraph, const scenegraph::SceneGraphNode &node,
									const math::Vec3f &scale) {
	math::Mat4f m;
	if (node.allKeyFrames().hasKey("Default") && !node.keyFrames("Default").empty()) {
		m = node.keyFrames("Default")[0].transform().calculateLocalMatrix();
	} else {
		m = sceneGraph.transformForFrame(node, 0).worldMatrix();
		if (!node.isRootNode()) {
			const int parent = sceneGraph.parentId(node);
			m = math::inverse(sceneGraph.transformForFrame(sceneGraph.node(parent), 0).worldMatrix()) * m;
		}
	}
	m[3] *= math::Vec4f(scale, 1.0f);
	return core::String::format("Transform3D(%.9g, %.9g, %.9g, %.9g, %.9g, %.9g, %.9g, %.9g, %.9g, %.9g, %.9g, %.9g)",
								m[0][0], m[1][0], m[2][0], m[0][1], m[1][1], m[2][1], m[0][2], m[1][2], m[2][2],
								m[3][0], m[3][1], m[3][2]);
}

// https://docs.godotengine.org/de/4.x/classes/class_color.html
static core::String createColor(const color::RGBA &color) {
	const math::Vec4f &colorf = color::fromRGBA(color);
	return core::String::format("Color(%f, %f, %f, %f)", colorf.r, colorf.g, colorf.b, colorf.a);
}

static bool saveGodotSun(const scenegraph::SceneGraphNode &node, io::SeekableWriteStream &stream) {
	const float energy = node.property(scenegraph::PropSunIntensity).empty() ? 1.0f : node.propertyf(scenegraph::PropSunIntensity);
	const float area = node.propertyf(scenegraph::PropSunArea);
	if (!math::isfinite(energy) || energy < 0.0f || !math::isfinite(area) || area < 0.0f) {
		return false;
	}
	const core::String &hex = node.property(scenegraph::PropSunColor);
	const color::RGBA c = hex.empty() ? color::RGBA(255, 255, 255, 255) : color::fromHex(hex.c_str());
	return stream.writeStringFormat(
		false,
		"light_color = %s\nlight_energy = %.9g\nlight_angular_distance = %.9g\nshadow_enabled = %s\nsky_mode = %i\n",
		createColor(c).c_str(), energy, area, node.property(scenegraph::PropSunShadows) == "false" ? "false" : "true",
		node.property(scenegraph::PropSunDisk) == "false" ? 1 : 0);
}

// https://docs.godotengine.org/de/4.x/classes/class_standardmaterial3d.html
static bool saveMaterial(const scenegraph::SceneGraphNode &node, io::SeekableWriteStream &stream, int &subResourceId, bool textured) {
	const palette::Palette &palette = node.palette();
	for (size_t i = 0; i < palette.size(); ++i) {
		wrapBool(stream.writeStringFormat(false, "[sub_resource type=\"StandardMaterial3D\" id=\"mat_%i\"]\n",
										  subResourceId))
		const color::RGBA &color = palette.color(i);
		const core::String &colorStr = createColor(textured ? color::RGBA(255, 255, 255, 255) : color);
		wrapBool(stream.writeStringFormat(false, "albedo_color = %s\n", colorStr.c_str()))
		if (textured) {
			wrapBool(stream.writeStringFormat(
				false, "albedo_texture = ExtResource(\"texture_%i\")\ntexture_filter = 0\ntexture_repeat = false\n",
				node.id()))
		}
		if (color.a < 255 || textured) {
			wrapBool(stream.writeString("transparency = 1\n", false))
		}
		const palette::Material &material = palette.material(i);
		if (material.has(palette::MaterialMetal)) {
			wrapBool(stream.writeStringFormat(false, "metallic = %f\n", material.value(palette::MaterialMetal)))
		}
		if (material.has(palette::MaterialSpecular)) {
			wrapBool(
				stream.writeStringFormat(false, "metallic_specular = %f\n", material.value(palette::MaterialSpecular)))
		}
		if (material.has(palette::MaterialRoughness)) {
			wrapBool(stream.writeStringFormat(false, "roughness = %f\n", material.value(palette::MaterialRoughness)))
		}
		if (material.has(palette::MaterialEmit)) {
			wrapBool(stream.writeString("emission_enabled = true\nemission = Color(1, 1, 1, 1)\n", false))
			wrapBool(stream.writeStringFormat(false, "emission_energy_multiplier = %f\n",
											  material.value(palette::MaterialEmit)))
		}
		// Refraction strength is not an index of refraction. Store unsupported
		// properties as metadata instead of assigning unrelated Godot parameters.
		wrapBool(stream.writeStringFormat(false, "metadata/vengi_type = %i\n", (int)material.type))
		for (int p = palette::MaterialMetal; p < (int)palette::MaterialMax; ++p) {
			const auto prop = (palette::MaterialProperty)p;
			if (material.has(prop)) {
				wrapBool(stream.writeStringFormat(false, "metadata/vengi_%s = %.9g\n",
												  palette::MaterialPropertyName(prop), material.value(prop)))
			}
		}
		wrapBool(stream.writeString("\n", false))
		++subResourceId;
	}
	return true;
}

static bool writePackedBytes(io::SeekableWriteStream &stream, const char *name, const io::BufferedReadWriteStream &buffer) {
	wrapBool(stream.writeStringFormat(false, "\t\"%s\": PackedByteArray(", name))
	for (int64_t i = 0; i < buffer.size(); ++i) {
		wrapBool(stream.writeStringFormat(false, "%s%u", i ? ", " : "", buffer.getBuffer()[i]))
	}
	return stream.writeString("),\n", false);
}

static bool saveGodotParticleSubResources(const scenegraph::SceneGraphNode &node, io::SeekableWriteStream &stream,
										  const math::Vec3f &scale, bool hasSprite) {
	using Param = scenegraph::SceneGraphNodeParticleEmitter::Parameter;
	const scenegraph::SceneGraphNodeParticleEmitter::Settings settings =
		scenegraph::toParticleEmitterNode(node).settings();
	float uniformScale = (math::abs(scale.x) + math::abs(scale.y) + math::abs(scale.z)) / 3.0f;
	if (uniformScale <= 0.0f) {
		uniformScale = 1.0f;
	}
	const int id = node.id();
	const float midTime = math::clamp(settings.value(Param::MidTime), 0.05f, 0.95f);

	wrapBool(stream.writeStringFormat(false, "[sub_resource type=\"Gradient\" id=\"particle_grad_%i\"]\n", id))
	wrapBool(stream.writeStringFormat(false, "offsets = PackedFloat32Array(0, %.9g, 1)\n", midTime))
	wrapBool(stream.writeStringFormat(
		false, "colors = PackedColorArray(%.9g, %.9g, %.9g, %.9g, %.9g, %.9g, %.9g, %.9g, %.9g, %.9g, %.9g, %.9g)\n\n",
		settings.value(Param::Red), settings.value(Param::Green), settings.value(Param::Blue),
		settings.value(Param::Alpha), settings.value(Param::RedMid), settings.value(Param::GreenMid),
		settings.value(Param::BlueMid), settings.value(Param::AlphaMid), settings.value(Param::RedEnd),
		settings.value(Param::GreenEnd), settings.value(Param::BlueEnd), settings.value(Param::AlphaEnd)))

	wrapBool(stream.writeStringFormat(
		false, "[sub_resource type=\"GradientTexture1D\" id=\"particle_grad_tex_%i\"]\n", id))
	wrapBool(stream.writeStringFormat(false, "gradient = SubResource(\"particle_grad_%i\")\nuse_hdr = true\n\n", id))

	const float s0 = math::max(0.0f, settings.value(Param::SizeStart));
	const float s1 = math::max(0.0f, settings.value(Param::SizeMid));
	const float s2 = math::max(0.0f, settings.value(Param::SizeEnd));
	const float maxCurve = math::max(0.001f, math::max(s0, math::max(s1, s2)));
	wrapBool(stream.writeStringFormat(false, "[sub_resource type=\"Curve\" id=\"particle_curve_%i\"]\n", id))
	wrapBool(stream.writeStringFormat(
		false,
		"_data = [Vector2(0, %.9g), 0.0, 0.0, 0, 1, Vector2(%.9g, %.9g), 0.0, 0.0, 1, 1, Vector2(1, %.9g), 0.0, 0.0, "
		"1, 0]\npoint_count = 3\n\n",
		s0 / maxCurve, midTime, s1 / maxCurve, s2 / maxCurve))

	wrapBool(stream.writeStringFormat(false, "[sub_resource type=\"CurveTexture\" id=\"particle_curve_tex_%i\"]\n", id))
	wrapBool(stream.writeStringFormat(false, "curve = SubResource(\"particle_curve_%i\")\n\n", id))

	wrapBool(stream.writeStringFormat(false, "[sub_resource type=\"ParticleProcessMaterial\" id=\"particle_mat_%i\"]\n", id))
	wrapBool(stream.writeStringFormat(false, "lifetime_randomness = %.9g\n",
									  math::clamp(settings.value(Param::LifeVariation), 0.0f, 1.0f)))

	const int dist = math::clamp((int)settings.value(Param::Distribution), 0, 3);
	const float radius = math::max(0.0f, settings.value(Param::Radius) * uniformScale);
	if (dist == 1) {
		wrapBool(stream.writeStringFormat(false, "emission_shape = 1\nemission_sphere_radius = %.9g\n", radius))
	} else if (dist == 2) {
		wrapBool(stream.writeStringFormat(
			false, "emission_shape = 3\nemission_box_extents = Vector3(%.9g, %.9g, %.9g)\n", radius, radius, radius))
	} else if (dist == 3) {
		wrapBool(stream.writeStringFormat(
			false,
			"emission_shape = 6\nemission_ring_axis = Vector3(0, 1, 0)\nemission_ring_height = 0.0\n"
			"emission_ring_radius = %.9g\nemission_ring_inner_radius = 0.0\n",
			radius))
	} else {
		wrapBool(stream.writeString("emission_shape = 0\n", false))
	}
	math::Vec3f dir = settings.direction;
	const float dirLen = math::length(dir);
	dir = (math::isfinite(dirLen) && dirLen > 0.00001f) ? (dir / dirLen) : math::Vec3f(0.0f, 1.0f, 0.0f);
	const float speed = math::max(0.0f, settings.value(Param::Speed));
	const float speedVar = math::clamp(settings.value(Param::SpeedVariation), 0.0f, 1.0f);
	const float drag = math::max(0.0f, settings.value(Param::Drag));
	const float spinDeg = math::degrees(settings.value(Param::Spin));
	const int shape = math::clamp((int)settings.value(Param::Shape), 0, 4);
	const float baseSize = math::max(0.01f, settings.value(Param::Size));
	wrapBool(stream.writeStringFormat(false, "direction = Vector3(%.9g, %.9g, %.9g)\n", dir.x, dir.y, dir.z))
	wrapBool(stream.writeStringFormat(false, "spread = %.9g\n",
									  math::clamp(settings.value(Param::Spread) * 0.5f, 0.0f, 180.0f)))
	wrapBool(stream.writeStringFormat(false, "initial_velocity_min = %.9g\ninitial_velocity_max = %.9g\n",
									  speed * (1.0f - speedVar) * uniformScale, speed * uniformScale))
	wrapBool(stream.writeStringFormat(false, "gravity = Vector3(0, %.9g, 0)\n",
									  -settings.value(Param::Gravity) * uniformScale))
	wrapBool(stream.writeStringFormat(false, "damping_min = %.9g\ndamping_max = %.9g\n", drag, drag))
	wrapBool(stream.writeStringFormat(false, "angular_velocity_min = %.9g\nangular_velocity_max = %.9g\n", -spinDeg,
									  spinDeg))
	if (shape == 2) {
		wrapBool(stream.writeString("particle_flag_align_y = true\n", false))
	} else {
		wrapBool(stream.writeString("angle_max = 360.0\n", false))
	}
	wrapBool(stream.writeStringFormat(false, "scale_min = %.9g\nscale_max = %.9g\n",
									  baseSize * 0.65f * maxCurve * uniformScale, baseSize * maxCurve * uniformScale))
	wrapBool(stream.writeStringFormat(false, "scale_curve = SubResource(\"particle_curve_tex_%i\")\n", id))
	wrapBool(stream.writeStringFormat(false, "color_ramp = SubResource(\"particle_grad_tex_%i\")\n\n", id))

	static const int GodotBlendModes[] = {0, 1, 0, 3, 2};
	const int blend = math::clamp((int)settings.value(Param::Blend), 0, 4);
	wrapBool(
		stream.writeStringFormat(false, "[sub_resource type=\"StandardMaterial3D\" id=\"particle_draw_mat_%i\"]\n", id))
	wrapBool(stream.writeStringFormat(false, "transparency = %i\nblend_mode = %i\nshading_mode = 0\n",
									  blend == 2 ? 0 : 1, GodotBlendModes[blend]))
	wrapBool(stream.writeString("vertex_color_use_as_albedo = true\n", false))
	if (hasSprite) {
		wrapBool(stream.writeStringFormat(false, "albedo_texture = ExtResource(\"particle_sprite_%i\")\n", id))
	}
	if (shape == 2) {
		wrapBool(stream.writeString("cull_mode = 2\n", false))
	} else {
		wrapBool(stream.writeString("billboard_mode = 3\nbillboard_keep_scale = true\nparticles_anim_h_frames = 1\n"
									"particles_anim_v_frames = 1\nparticles_anim_loop = false\n",
									false))
	}
	if (settings.value(Param::Softness) > 0.0f) {
		wrapBool(stream.writeStringFormat(false, "proximity_fade_enabled = true\nproximity_fade_distance = %.9g\n",
										  settings.value(Param::Softness) * uniformScale))
	}
	if (settings.value(Param::Emission) > 0.0f) {
		wrapBool(stream.writeStringFormat(
			false, "emission_enabled = true\nemission = Color(1, 1, 1, 1)\nemission_energy_multiplier = %.9g\n",
			settings.value(Param::Emission)))
	}
	wrapBool(stream.writeString("\n", false))

	wrapBool(stream.writeStringFormat(false, "[sub_resource type=\"QuadMesh\" id=\"particle_mesh_%i\"]\n", id))
	wrapBool(stream.writeStringFormat(false,
									  "material = SubResource(\"particle_draw_mat_%i\")\nsize = Vector2(%.9g, 1)\n\n",
									  id, math::clamp(settings.value(Param::Aspect), 0.05f, 20.0f)))
	return true;
}

bool GodotSceneFormat::saveNode(const core::Map<int, int> &meshIdxNodeMap, const scenegraph::SceneGraph &sceneGraph,
								const scenegraph::SceneGraphNode &node, io::SeekableWriteStream &stream,
								const ChunkMeshes &meshes, int &subResourceId, WriterStage stage,
								const math::Vec3f &scale, const core::Map<int, core::String> &paths,
								const core::Map<int, bool> &particleSprites) const {
	if (stopExecution()) {
		return false;
	}
	if (stage == WriterStage::SUB_RESOURCE) {
		if (node.isAnyModelNode()) {
			auto iter = meshIdxNodeMap.find(node.id());
			if (iter == meshIdxNodeMap.end()) {
				Log::error("Could not find mesh for node %s", node.name().c_str());
				return false;
			}

			const ChunkMeshExt &meshExt = meshes[iter->value];
			const bool textured = meshExt.texture && meshExt.texture->isLoaded();
			for (const voxel::Mesh &mesh : meshExt.mesh->mesh) {
				if (textured && !mesh.isEmpty() && mesh.getUVVector().size() != mesh.getNoOfVertices())
					return false;
			}
			int paletteStartOffset = subResourceId;
			if (!saveMaterial(node, stream, subResourceId, textured)) {
				Log::error("Could not save material for node %s", node.name().c_str());
				return false;
			}

			Log::debug("Exporting model %s (%i) (%i meshes total)", meshExt.name.c_str(), node.id(), (int)meshIdxNodeMap.size());
			wrapBool(stream.writeStringFormat(false, "[sub_resource type=\"ArrayMesh\" id=\"%i\"]\n", node.id()))
			wrapBool(stream.writeStringFormat(false, "resource_name = \"%s\"\n", core::string::escape(node.name()).c_str()))

			int surfaceIdx = 0;
			const palette::Palette &palette = node.palette();
			wrapBool(stream.writeStringFormat(false, "_surfaces = ["))
			for (size_t c = 0; c < palette.size(); ++c) {
				math::Vec3f mins(math::MaxFloat);
				math::Vec3f maxs(-math::MaxFloat);

				if (stopExecution()) {
					return false;
				}

				int vertexCount = 0;
				io::BufferedReadWriteStream buffer(1024 * 3 * sizeof(float));
				io::BufferedReadWriteStream normals(1024);
				io::BufferedReadWriteStream uvs(1024);
				// Mesh vertices are relative to the volume origin. Bake the origin and pivot
				// into the mesh while keeping the node's transform intact.
				const math::Vec3f offset = sceneGraph.resolveRegion(node).getLowerCornerf() - meshExt.pivot * meshExt.size;
				meshExt.visitByMaterial(c, [&buffer, &normals, &uvs, textured, &mins, &maxs, &vertexCount, &scale,
											&offset](const voxel::Mesh &mesh, voxel::IndexType index0,
													voxel::IndexType index1, voxel::IndexType index2) {
					const math::Vec3f v[] = {(mesh.getVertex(index0).position + offset) * scale,
										   (mesh.getVertex(index1).position + offset) * scale,
										   (mesh.getVertex(index2).position + offset) * scale};
					math::Vec3f n = math::cross(v[1] - v[0], v[2] - v[0]);
					const float len = math::abs(n.x) + math::abs(n.y) + math::abs(n.z);
					if (len > 0.0f)
						n /= len;
					math::Vec2f oct(n);
					if (n.z < 0.0f)
						oct = (1.0f - math::abs(math::Vec2f(n.y, n.x))) * math::Vec2f(n.x >= 0 ? 1 : -1, n.y >= 0 ? 1 : -1);
					const voxel::IndexType indices[] = {index0, index1, index2};
					for (int i = 2; i >= 0; --i) {
						if (textured) {
							const math::Vec2f &uv = mesh.getUVVector()[indices[i]];
							uvs.writeFloat(uv.x);
							// The greedy atlas UVs already use a top-left origin.
							uvs.writeFloat(uv.y);
						}
						mins = math::min(mins, v[i]);
						maxs = math::max(maxs, v[i]);
						buffer.writeFloat(v[i].x);
						buffer.writeFloat(v[i].y);
						buffer.writeFloat(v[i].z);
						normals.writeUInt16((uint16_t)math::clamp((oct.x * 0.5f + 0.5f) * 65535.0f, 0.0f, 65535.0f));
						normals.writeUInt16((uint16_t)math::clamp((oct.y * 0.5f + 0.5f) * 65535.0f, 0.0f, 65535.0f));
					}
					vertexCount += 3;
				});
				buffer.seek(0, SEEK_END);
				buffer.write(normals.getBuffer(), normals.size());
				if (vertexCount <= 0) {
					continue;
				}
				if (surfaceIdx > 0) {
					wrapBool(stream.writeString(",\n", false))
				}
				wrapBool(stream.writeStringFormat(false, "{\n"))
				wrapBool(stream.writeStringFormat(false, "\t\"material\":SubResource(\"mat_%i\"),\n",
												  paletteStartOffset + (int)c))
				wrapBool(stream.writeStringFormat(false, "\t\"primitive\":3,\n")) // triangles
				// ARRAY_FORMAT_VERTEX | ARRAY_FORMAT_NORMAL | ARRAY_FLAG_FORMAT_VERSION_2
				wrapBool(stream.writeStringFormat(false, "\t\"format\":%" PRIu64 ",\n",
												  (uint64_t)(34359738371ULL | (textured ? 16 : 0))))
				if (textured)
					wrapBool(writePackedBytes(stream, "attribute_data", uvs))
				wrapBool(writePackedBytes(stream, "vertex_data", buffer))
				wrapBool(stream.writeStringFormat(false, "\t\"vertex_count\": %i,\n", vertexCount))
				wrapBool(stream.writeStringFormat(false, "\t\"aabb\": AABB(%f, %f, %f, %f, %f, %f)\n", mins.x, mins.y,
												  mins.z, maxs.x - mins.x, maxs.y - mins.y, maxs.z - mins.z))
				wrapBool(stream.writeStringFormat(false, "}"))
				surfaceIdx++;
			}
			wrapBool(stream.writeStringFormat(false, "\n]\n"))

			wrapBool(stream.writeString("\n", false))

			++subResourceId;
		} else if (node.isParticleEmitterNode()) {
			const bool hasSprite = particleSprites.hasKey(node.id());
			if (!saveGodotParticleSubResources(node, stream, scale, hasSprite)) {
				Log::error("Could not save particle emitter %s", node.name().c_str());
				return false;
			}
		}
	} else if (stage == WriterStage::NODES) {
		const auto pathEntry = paths.find(node.id());
		if (pathEntry == paths.end())
			return false;
		const core::String &path = pathEntry->value;
		core::String name = node.isRootNode() ? node.name() : core::string::extractFilenameWithExtension(path);
		core::String parent = ".";
		if (!node.isRootNode())
			parent = paths.find(sceneGraph.parentId(node))->value;
		const char *type = "Node3D";
		if (node.isAnyModelNode())
			type = "MeshInstance3D";
		else if (node.isCameraNode())
			type = "Camera3D";
		else if (node.isParticleEmitterNode())
			type = "GPUParticles3D";
		else if (node.isPointNode())
			type = "Marker3D";
		else if (node.property(GodotNodeType) == "DirectionalLight3D")
			type = "DirectionalLight3D";
		if (node.isRootNode()) {
			wrapBool(stream.writeStringFormat(false, "[node name=\"%s\" type=\"%s\"]\n",
											  core::string::escape(name).c_str(), type))
		} else {
			wrapBool(stream.writeStringFormat(false, "[node name=\"%s\" type=\"%s\" parent=\"%s\"]\n",
											  core::string::escape(name).c_str(), type,
											  core::string::escape(parent).c_str()))
		}
		if (node.isAnyModelNode())
			wrapBool(stream.writeStringFormat(false, "mesh = SubResource(\"%i\")\n", node.id()))
		wrapBool(stream.writeStringFormat(false, "visible = %s\n", node.visible() ? "true" : "false"))
		const auto &sunSettings = node.property(GodotSceneSun) == "true" ? sceneGraph.root() : node;
		bool sunDirectionChanged = false;
		if (node.property(GodotSceneSun) == "true") {
			const float elevation = math::radians(sunSettings.propertyf(scenegraph::PropSunElevation));
			const float azimuth = math::radians(sunSettings.propertyf(scenegraph::PropSunAzimuth));
			math::Vec3f current;
			if (!math::isfinite(elevation) || !math::isfinite(azimuth) || !godotSunDirection(godotWorldMatrix(sceneGraph, node), current))
				return false;
			const math::Vec3f desired(math::cos(elevation) * math::cos(azimuth), math::sin(elevation),
									math::cos(elevation) * math::sin(azimuth));
			sunDirectionChanged = math::length(current - desired) > 0.00001f;
		}
		if (sunDirectionChanged) {
			const auto transform = sceneGraph.transformForFrame(node, 0);
			const auto &rest = node.allKeyFrames().hasKey("Default") && !node.keyFrames("Default").empty()
								   ? node.keyFrames("Default")[0].transform()
								   : node.transform(0);
			const bool topLevel = node.property(GodotTopLevel) == "true";
			const math::Vec3f position = (topLevel ? rest.localTranslation() : transform.worldTranslation()) * scale;
			const math::Vec3f sunScale = topLevel ? rest.localScale() : transform.worldScale();
			wrapBool(stream.writeStringFormat(false,
											  "position = Vector3(%.9g, %.9g, %.9g)\nrotation = Vector3(%.9g, %.9g, "
											  "0)\nscale = Vector3(%.9g, %.9g, %.9g)\n",
											  position.x, position.y, position.z,
											  math::radians(-sunSettings.propertyf(scenegraph::PropSunElevation)),
											  math::radians(90.0f - sunSettings.propertyf(scenegraph::PropSunAzimuth)),
											  sunScale.x, sunScale.y, sunScale.z))
		} else {
			wrapBool(
				stream.writeStringFormat(false, "transform = %s\n", createTransform(sceneGraph, node, scale).c_str()))
		}
		if (node.property(GodotNodeType) == "DirectionalLight3D") {
			wrapBool(stream.writeStringFormat(false, "top_level = %s\n",
											  sunDirectionChanged || node.property(GodotTopLevel) == "true" ? "true"
																											: "false"))
			if (!saveGodotSun(sunSettings, stream))
				return false;
		} else if (node.property(GodotTopLevel) == "true") {
			wrapBool(stream.writeString("top_level = true\n", false))
		}
		if (node.isCameraNode()) {
			const auto &camera = scenegraph::toCameraNode(node);
			wrapBool(stream.writeStringFormat(false, "projection = %i\nfov = %i\nnear = %.9g\nfar = %.9g\n",
											  camera.isOrthographic() ? 1 : 0, camera.fieldOfView(), camera.nearPlane(),
											  camera.farPlane()))
		}
		if (node.isParticleEmitterNode()) {
			using Param = scenegraph::SceneGraphNodeParticleEmitter::Parameter;
			const scenegraph::SceneGraphNodeParticleEmitter::Settings settings =
				scenegraph::toParticleEmitterNode(node).settings();
			const bool autoEmit = settings.value(Param::Auto) == 1.0f;
			const int amount = math::max(1, (int)math::round(settings.value(Param::Count)));
			const float lifetime = math::max(0.01f, settings.value(Param::Life));
			wrapBool(stream.writeStringFormat(
				false,
				"emitting = true\namount = %i\nlifetime = %.9g\none_shot = %s\nexplosiveness = %.9g\n"
				"use_fixed_seed = true\nseed = %i\nprocess_material = SubResource(\"particle_mat_%i\")\n"
				"draw_pass_1 = SubResource(\"particle_mesh_%i\")\n",
				amount, lifetime, autoEmit ? "false" : "true", autoEmit ? 0.0f : 1.0f, math::max(1, settings.seed),
				node.id(), node.id()))
		}
		for (const auto &property : node.properties()) {
			if (core::string::startsWith(property->key, GodotAnimationLength) ||
				core::string::startsWith(property->key, GodotAnimationLoop) ||
				property->key == "godot_animation_autoplay")
				continue;
			core::String metaKey = property->key;
			if (core::string::startsWith(metaKey, "particle.")) {
				metaKey = "vengi_particle_" + metaKey.substr(9);
			}
			wrapBool(stream.writeStringFormat(false, "\"metadata/%s\" = \"%s\"\n",
											  core::string::escape(metaKey).c_str(),
											  core::string::escape(property->value).c_str()))
		}
	}
	wrapBool(stream.writeString("\n", false))

	for (const core::UUID &childUUID : node.children()) {
		const scenegraph::SceneGraphNode *child = sceneGraph.findNodeByUUID(childUUID);
		if (child == nullptr) {
			continue;
		}
		if (child->isRootNode()) {
			return false;
		}
		if (!saveNode(meshIdxNodeMap, sceneGraph, *child, stream, meshes, subResourceId, stage, scale, paths,
					  particleSprites)) {
			Log::error("Failed to save node %s", child->name().c_str());
			return false;
		}
	}
	return true;
}

struct GodotAnimationClip {
	core::String name;
	core::String library;
	core::String playbackName;
	int lastFrame = 0;
	double length = 1.0;
	int loopMode = 0;
};

static core::DynamicArray<GodotAnimationClip> godotAnimationClips(const scenegraph::SceneGraph &graph) {
	core::DynamicArray<GodotAnimationClip> clips;
	core::StringMap<bool> usedNames;
	for (const core::String &name : graph.animations()) {
		GodotAnimationClip clip;
		clip.name = name;
		bool animated = false;
		for (const auto &entry : graph.nodes()) {
			const auto &node = entry->value;
			if (!node.allKeyFrames().hasKey(name))
				continue;
			const auto &keys = node.keyFrames(name);
			animated |= keys.size() > 1;
			if (!keys.empty())
				clip.lastFrame = math::max(clip.lastFrame, keys.back().frameIdx);
		}
		if (name == "Default" && !animated)
			continue;
		const size_t slash = name.find("/");
		clip.library = slash == core::String::npos ? core::String("") : name.substr(0, slash);
		clip.playbackName = slash == core::String::npos ? name : name.substr(slash + 1);
		for (core::String *part : {&clip.library, &clip.playbackName}) {
			core::string::replaceAllChars(*part, "/:,[]", '_');
		}
		if (clip.playbackName.empty())
			clip.playbackName = "Animation";
		while (usedNames.hasKey(clip.library + "/" + clip.playbackName))
			clip.playbackName += "_2";
		usedNames.put(clip.library + "/" + clip.playbackName, true);
		clip.length = clip.lastFrame > 0 ? clip.lastFrame / GodotAnimationFPS : 1.0;
		const core::String length = graph.root().property(core::String(GodotAnimationLength) + name);
		double seconds = 0.0;
		core::string::parseDouble(length, seconds);
		// Imported clips can end between two frames. Preserve that final time until
		// the user edits the timeline beyond the original duration.
		if (math::isfinite(seconds) && seconds > 0 &&
			(clip.lastFrame == 0 || (seconds > (clip.lastFrame - 1) / GodotAnimationFPS && seconds <= clip.length)))
			clip.length = seconds;
		const core::String loop = graph.root().property(core::String(GodotAnimationLoop) + name);
		clip.loopMode = math::clamp(core::string::toInt(loop), 0, 2);
		clips.push_back(core::move(clip));
	}
	return clips;
}

static core::DynamicArray<core::String> godotAnimationLibraries(const core::DynamicArray<GodotAnimationClip> &clips) {
	core::DynamicArray<core::String> libraries;
	for (const auto &clip : clips) {
		bool found = false;
		for (const auto &library : libraries)
			found |= library == clip.library;
		if (!found)
			libraries.push_back(clip.library);
	}
	return libraries;
}

static bool saveGodotAnimations(const scenegraph::SceneGraph &graph, const core::Map<int, core::String> &paths,
								const core::DynamicArray<GodotAnimationClip> &clips, const math::Vec3f &scale,
								io::SeekableWriteStream &stream) {
	for (size_t i = 0; i < clips.size(); ++i) {
		const auto &clip = clips[i];
		if (clip.lastFrame > GodotMaxAnimationSamples ||
			(int64_t)(clip.lastFrame + 1) * paths.size() > GodotMaxAnimationSamples) {
			Log::error("Godot animation exceeds the export sample limit");
			return false;
		}
		wrapBool(stream.writeStringFormat(
			false,
			"[sub_resource type=\"Animation\" id=\"vengi_animation_%i\"]\nresource_name = \"%s\"\nmetadata/vengi_name "
			"= \"%s\"\nlength = %.9g\nloop_mode = %i\nstep = %.9g\n",
			(int)i, core::string::escape(clip.playbackName).c_str(), core::string::escape(clip.name).c_str(),
			clip.length, clip.loopMode, 1.0 / GodotAnimationFPS))
		int track = 0;
		for (const auto &entry : graph.nodes()) {
			const auto &node = entry->value;
			const auto path = paths.find(node.id());
			if (path == paths.end())
				continue;
			const auto &keys = node.allKeyFrames().hasKey(clip.name) ? node.keyFrames(clip.name) : node.keyFrames();
			if (keys.empty())
				return false;
			const int lastFrame = keys.size() > 1 ? clip.lastFrame : 0;
			core::Buffer<scenegraph::SceneGraphTransform> samples(lastFrame + 1);
			core::Buffer<bool> steps(lastFrame + 1);
			for (int frame = 0; frame <= lastFrame; ++frame)
				samples[frame] = scenegraph::sampleLocalTransform(keys, frame, &steps[frame]);
			static const char *types[] = {"position_3d", "rotation_3d", "scale_3d"};
			for (int channel = 0; channel < 3; ++channel, ++track) {
				wrapBool(stream.writeStringFormat(
					false,
					"tracks/%i/type = \"%s\"\ntracks/%i/path = NodePath(\"%s\")\ntracks/%i/interp = "
					"1\ntracks/%i/loop_wrap = false\ntracks/%i/keys = PackedFloat32Array(",
					track, types[channel], track, core::string::escape(path->value).c_str(), track, track, track))
				for (int frame = 0; frame <= lastFrame; ++frame) {
					const auto &transform = samples[frame];
					const double time = frame > 0 && frame == clip.lastFrame ? clip.length : frame / GodotAnimationFPS;
					wrapBool(
						stream.writeStringFormat(false, "%s%.9g, %i, ", frame ? ", " : "", time, steps[frame] ? 0 : 1))
					if (channel == 1) {
						math::Quatf q = transform.localOrientation();
						// Float noise at 180 degrees can make Godot's escn optimizer
						// choose the opposite rotation arc after removing intermediate keys.
						for (int c = 0; c < 4; ++c) {
							if (math::abs(q[c]) < 1e-7f)
								q[c] = 0.0f;
						}
						q = math::normalize(q);
						wrapBool(stream.writeStringFormat(false, "%.9g, %.9g, %.9g, %.9g", q.x, q.y, q.z, q.w))
					} else {
						const math::Vec3f v =
							channel == 0 ? transform.localTranslation() * scale : transform.localScale();
						wrapBool(stream.writeStringFormat(false, "%.9g, %.9g, %.9g", v.x, v.y, v.z))
					}
				}
				wrapBool(stream.writeString(")\n", false))
			}
		}
		wrapBool(stream.writeString("\n", false))
	}
	const auto libraries = godotAnimationLibraries(clips);
	for (size_t lib = 0; lib < libraries.size(); ++lib) {
		wrapBool(stream.writeStringFormat(
			false, "[sub_resource type=\"AnimationLibrary\" id=\"vengi_animation_library_%i\"]\n_data = {", (int)lib))
		bool first = true;
		for (size_t i = 0; i < clips.size(); ++i) {
			if (clips[i].library != libraries[lib])
				continue;
			wrapBool(stream.writeStringFormat(false, "%s\"%s\": SubResource(\"vengi_animation_%i\")",
											  first ? "" : ",\n", core::string::escape(clips[i].playbackName).c_str(),
											  (int)i))
			first = false;
		}
		wrapBool(stream.writeString("}\n\n", false))
	}
	return true;
}

static bool saveGodotProject(const core::String &filename, const io::ArchivePtr &archive) {
	if (!core::getVar(cfg::VoxformatGodotProject)->boolVal()) {
		return true;
	}
	const core::String directory = core::string::extractDir(filename);
	// A scene exported into an existing project must not create a nested project
	// or replace the user's main scene and other project settings.
	if (!findGodotProject(directory, archive).empty())
		return true;
	const core::String projectFilename = directory + "project.godot";
	core::ScopedPtr<io::SeekableWriteStream> stream(archive->writeStream(projectFilename));
	if (!stream) {
		Log::error("Could not open Godot project file %s", projectFilename.c_str());
		return false;
	}
	return stream->writeStringFormat(
		false, "config_version=5\n\n[application]\nconfig/name = \"%s\"\nrun/main_scene = \"res://%s\"\n",
		core::string::escape(core::string::extractFilename(filename)).c_str(),
		core::string::escape(core::string::extractFilenameWithExtension(filename)).c_str());
}

bool GodotSceneFormat::saveMeshes(const core::Map<int, int> &meshIdxNodeMap, const scenegraph::SceneGraph &sceneGraph,
								  const ChunkMeshes &meshes, const core::String &filename,
								  const io::ArchivePtr &archive, const math::Vec3f &scale, bool quad, bool withColor,
								  bool withTexCoords) {
	core::ScopedPtr<io::SeekableWriteStream> stream(archive->writeStream(filename));
	if (!stream) {
		Log::error("Could not open file %s", filename.c_str());
		return false;
	}

	Log::debug("Create godot scene file %s", filename.c_str());
	const auto clips = godotAnimationClips(sceneGraph);
	const auto libraries = godotAnimationLibraries(clips);
	int steps = 1 + (int)clips.size() + (int)libraries.size();
	core::Map<int, core::String> paths;
	core::Map<int, bool> particleSprites;
	core::StringMap<bool> usedPaths;
	// Visit parents before children, assigning valid, unique sibling names.
	core::DynamicArray<int> pending;
	bool nativeSun = false;
	pending.push_back(sceneGraph.root().id());
	paths.put(sceneGraph.root().id(), ".");
	for (size_t i = 0; i < pending.size(); ++i) {
		const scenegraph::SceneGraphNode &n = sceneGraph.node(pending[i]);
		nativeSun |= n.property(GodotNodeType) == "DirectionalLight3D";
		if (n.isAnyModelNode())
			steps += (int)n.palette().size() + 1;
		else if (n.isParticleEmitterNode()) {
			steps += 7;
			if (scenegraph::toParticleEmitterNode(n).spriteSource(sceneGraph)) {
				particleSprites.put(n.id(), true);
				++steps;
			}
		}
		for (const core::UUID &uuid : n.children()) {
			const scenegraph::SceneGraphNode *child = sceneGraph.findNodeByUUID(uuid);
			if (!child)
				return false;
			core::String name = child->name();
			if (name.empty())
				name = "Node";
			for (size_t j = 0; j < name.size(); ++j) {
				if (strchr(".:@/\\\"%", name[j]) || (uint8_t)name[j] < 32)
					name[j] = '_';
			}
			const core::String &parentPath = paths.find(n.id())->value;
			const core::String prefix = parentPath == "." ? core::String("") : parentPath + "/";
			core::String path = prefix + name;
			while (usedPaths.hasKey(path))
				path += core::String::format("_%i", child->id());
			usedPaths.put(path, true);
			paths.put(child->id(), path);
			pending.push_back(child->id());
		}
	}
	for (const ChunkMeshExt &mesh : meshes) {
		if (mesh.texture && mesh.texture->isLoaded())
			++steps;
	}
	wrapBool(stream->writeStringFormat(false, "[gd_scene load_steps=%i format=3]\n\n", steps))
	for (const ChunkMeshExt &mesh : meshes) {
		if (!mesh.texture || !mesh.texture->isLoaded())
			continue;
		const core::String textureName =
			core::string::extractFilename(filename) + core::String::format("-%i.png", mesh.nodeId);
		core::ScopedPtr<io::SeekableWriteStream> textureStream(
			archive->writeStream(core::string::extractDir(filename) + textureName));
		if (!textureStream || !mesh.texture->writePNG(*textureStream))
			return false;
		wrapBool(stream->writeStringFormat(false, "[ext_resource type=\"Texture2D\" path=\"%s\" id=\"texture_%i\"]\n\n",
										   core::string::escape(textureName).c_str(), mesh.nodeId))
	}
	for (const auto &entry : particleSprites) {
		const auto &emitter = scenegraph::toParticleEmitterNode(sceneGraph.node(entry->key));
		const scenegraph::SceneGraphNodeData *source = emitter.spriteSource(sceneGraph);
		if (!source) {
			return false;
		}
		const scenegraph::SceneGraphNodeBlobData &blobData = source->blobData();
		const core::String spriteName =
			core::string::extractFilename(filename) + core::String::format("-particle-%i.png", entry->key);
		core::ScopedPtr<io::SeekableWriteStream> spriteStream(
			archive->writeStream(core::string::extractDir(filename) + spriteName));
		if (!spriteStream)
			return false;
		const io::FormatDescription *format = source->imageDataFormat();
		if (format->mimetype != io::format::png().mimetype) {
			const image::ImagePtr image = image::loadImageLimited(
				"sprite" + format->mainExtension(true), blobData->data(), (int)blobData->size(),
				image::MaxEmbeddedImageDimension);
			if (!image || !image->writePNG(*spriteStream))
				return false;
		} else if (spriteStream->write(blobData->data(), blobData->size()) != (int)blobData->size()) {
			return false;
		}
		wrapBool(stream->writeStringFormat(
			false, "[ext_resource type=\"Texture2D\" path=\"%s\" id=\"particle_sprite_%i\"]\n\n",
			core::string::escape(spriteName).c_str(), entry->key))
	}

	int subResourceId = 0;
	const scenegraph::SceneGraphNode &node = sceneGraph.root();
	if (!saveNode(meshIdxNodeMap, sceneGraph, node, *stream, meshes, subResourceId, WriterStage::SUB_RESOURCE, scale,
				  paths, particleSprites)) {
		Log::error("Failed to save root node");
		return false;
	}
	if (!saveGodotAnimations(sceneGraph, paths, clips, scale, *stream))
		return false;
	if (!saveNode(meshIdxNodeMap, sceneGraph, node, *stream, meshes, subResourceId, WriterStage::NODES, scale, paths,
				  particleSprites)) {
		return false;
	}
	const scenegraph::SceneGraphNodeProperties &props = node.properties();
	if (!nativeSun &&
		(props.hasKey(scenegraph::PropSunElevation) || props.hasKey(scenegraph::PropSunAzimuth) ||
		 props.hasKey(scenegraph::PropSunIntensity) || props.hasKey(scenegraph::PropSunColor))) {
		const float elevation =
			props.hasKey(scenegraph::PropSunElevation) ? node.propertyf(scenegraph::PropSunElevation) : 35.0f;
		const float azimuth =
			props.hasKey(scenegraph::PropSunAzimuth) ? node.propertyf(scenegraph::PropSunAzimuth) : 135.0f;
		if (!math::isfinite(elevation) || !math::isfinite(azimuth))
			return false;
		core::String sunName = "Sun";
		while (usedPaths.hasKey(sunName))
			sunName += "_2";
		wrapBool(stream->writeStringFormat(false,
										   "\n[node name=\"%s\" type=\"DirectionalLight3D\" parent=\".\"]\ntop_level = "
										   "true\nrotation = Vector3(%.9g, %.9g, 0)\n",
										   sunName.c_str(), math::radians(-elevation), math::radians(90.0f - azimuth)))
		if (!saveGodotSun(node, *stream))
			return false;
	}
	if (!clips.empty()) {
		core::String playerName = "AnimationPlayer";
		while (usedPaths.hasKey(playerName)) {
			playerName += "_2";
		}
		wrapBool(stream->writeStringFormat(
			false,
			"[node name=\"%s\" type=\"AnimationPlayer\" parent=\".\"]\nroot_node = NodePath(\"..\")\nlibraries = {",
			playerName.c_str()))
		for (size_t i = 0; i < libraries.size(); ++i) {
			wrapBool(stream->writeStringFormat(false, "%s\"%s\": SubResource(\"vengi_animation_library_%i\")",
											   i ? ", " : "", core::string::escape(libraries[i]).c_str(), (int)i))
		}
		wrapBool(stream->writeString("}\n", false))
		const core::String autoplay = sceneGraph.root().property("godot_animation_autoplay");
		for (const auto &clip : clips) {
			if (clip.name == autoplay)
				wrapBool(stream->writeStringFormat(false, "autoplay = \"%s\"\n",
												   core::string::escape(clip.library.empty()
																			? clip.playbackName
																			: clip.library + "/" + clip.playbackName)
													   .c_str()))
		}
	}
	return saveGodotProject(filename, archive);
}

#undef wrapBool

} // namespace voxelformat
