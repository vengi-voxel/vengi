/**
 * @file
 */

#include "GLTFFormat.h"
#include "color/ColorUtil.h"
#include "core/ArrayLength.h"
#include "core/Common.h"
#include "core/ConfigVar.h"
#include "core/IProgress.h"
#include "core/Log.h"
#include "core/ScopedPtr.h"
#include "core/StandardLib.h"
#include "core/String.h"
#include "core/StringUtil.h"
#include "core/Var.h"
#include "core/collection/Buffer.h"
#include "core/collection/DynamicArray.h"
#include "core/collection/DynamicMap.h"
#include "core/collection/Map.h"
#include "engine-config.h"
#include "image/Image.h"
#include "image/ImageType.h"
#include "io/Archive.h"
#include "io/Base64.h"
#include "io/Base64ReadStream.h"
#include "io/BufferedReadWriteStream.h"
#include "io/MemoryReadStream.h"
#include "io/Stream.h"
#include "palette/Palette.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphKeyFrame.h"
#include "scenegraph/SceneGraphNode.h"
#include "scenegraph/SceneGraphNodeCamera.h"
#include "scenegraph/SceneGraphNodeLight.h"
#include "scenegraph/SceneGraphNodeProperties.h"
#include "scenegraph/SceneGraphTransform.h"
#include "voxel/Mesh.h"
#include "voxel/VoxelVertex.h"
#include "voxelformat/private/mesh/MeshMaterial.h"
#include "voxelformat/private/mesh/TextureLookup.h"
#include "json/JSON.h"
#include <cmath>
#include <float.h>

#define CGLTF_MALLOC(size) core_malloc(size)
#define CGLTF_FREE(ptr) core_free(ptr)
#define CGLTF_IMPLEMENTATION
#define CGLTF_WRITE_IMPLEMENTATION
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-truncation"
#endif
#include "../../external/cgltf_write.h"
#include "math/Quatf.h"
#include "math/QuatOps.h"
#include "math/Mat4f.h"
#include "math/Mat3f.h"
#include "math/Vec4f.h"
#include "math/Vec3f.h"
#include "math/Vec2f.h"
#include "math/Mat4Ops.h"
#include "math/Scalar.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

// Note on `(char *)` casts in this file:
// The cgltf API expects `char*` for string fields (like names, URIs, etc.) because it is originally
// designed to parse and potentially modify data in-place when reading. However, when writing
// (cgltf_write_file / cgltf_write), these strings are only read. We cast C string literals and
// `std::string::c_str()` to `(char *)` to satisfy the C struct types. This is safe as cgltf_write
// doesn't attempt to modify them. It would technically be Undefined Behavior if actually written through.

namespace voxelformat {

static bool writeGltfBuffer(const core::String &filename, const io::ArchivePtr &archive, bool isGlb,
							const char *jsonBuf, size_t jsonSize, const void *binBuf, size_t binSize) {
	bool success = false;
	if (isGlb) {
		core::ScopedPtr<io::SeekableWriteStream> stream(archive->writeStream(filename));
		if (stream) {
			const uint32_t glbMagic = 0x46546C67;
			const uint32_t glbVersion = 2;
			// JSON chunk (padded to 4 bytes with spaces)
			uint32_t jsonLen = (uint32_t)(jsonSize - 1); // exclude null terminator
			uint32_t jsonPadded = (jsonLen + 3) & ~3u;
			// BIN chunk (padded to 4 bytes with zeros)
			uint32_t binLen = (uint32_t)binSize;
			uint32_t binPadded = (binLen + 3) & ~3u;
			uint32_t totalLen = 12 + 8 + jsonPadded + (binLen > 0 ? 8 + binPadded : 0);

			stream->writeUInt32(glbMagic);
			stream->writeUInt32(glbVersion);
			stream->writeUInt32(totalLen);
			// JSON chunk
			stream->writeUInt32(jsonPadded);
			stream->writeUInt32(0x4E4F534A); // "JSON"
			stream->write(jsonBuf, jsonLen);
			for (uint32_t p = jsonLen; p < jsonPadded; ++p) {
				stream->writeUInt8(' ');
			}
			if (binLen > 0) {
				stream->writeUInt32(binPadded);
				stream->writeUInt32(0x004E4942); // "BIN\0"
				stream->write(binBuf, binLen);
				for (uint32_t p = binLen; p < binPadded; ++p) {
					stream->writeUInt8(0);
				}
			}
			success = true;
		}
	} else {
		core::ScopedPtr<io::SeekableWriteStream> stream(archive->writeStream(filename));
		if (stream) {
			stream->write(jsonBuf, jsonSize - 1);
			success = true;
		}
		if (binSize > 0) {
			const core::String binPath = core::string::replaceExtension(filename, "bin");
			core::ScopedPtr<io::SeekableWriteStream> binStream(archive->writeStream(binPath));
			if (binStream) {
				binStream->write(binBuf, binSize);
			}
		}
	}
	return success;
}

static const float GLTF_FPS = 24.0f;

static void applyCgltfNodeTransform(const cgltf_node *node, scenegraph::SceneGraphNode &sgNode, const math::Vec3f &inputScale) {
	scenegraph::SceneGraphTransform transform;
	if (node->has_matrix) {
		transform.setLocalMatrix(math::make_mat4(node->matrix));
	} else {
		if (node->has_translation) {
			transform.setLocalTranslation(
				math::Vec3f(node->translation[0], node->translation[1], node->translation[2]));
		}
		if (node->has_rotation) {
			transform.setLocalOrientation(
				math::Quatf(node->rotation[3], node->rotation[0], node->rotation[1], node->rotation[2]));
		}
		if (node->has_scale) {
			transform.setLocalScale(math::Vec3f(node->scale[0], node->scale[1], node->scale[2]));
		}
	}
	transform.setLocalTranslation(transform.localTranslation() * inputScale);
	sgNode.setTransform(0, transform);
}

// Prefer TRS over matrix so animation channels remain valid per the glTF 2.0 spec:
// animated nodes must not use the matrix property.
static void setGltfNodeTRS(cgltf_node &node, const scenegraph::SceneGraphTransform &transform) {
	const math::Vec3f &t = transform.localTranslation();
	const math::Quatf &r = transform.localOrientation();
	const math::Vec3f &s = transform.localScale();
	if (t != math::Vec3f(0.0f)) {
		node.has_translation = true;
		node.translation[0] = t.x;
		node.translation[1] = t.y;
		node.translation[2] = t.z;
	}
	if (r.x != 0.0f || r.y != 0.0f || r.z != 0.0f || r.w != 1.0f) {
		node.has_rotation = true;
		node.rotation[0] = r.x;
		node.rotation[1] = r.y;
		node.rotation[2] = r.z;
		node.rotation[3] = r.w;
	}
	if (s != math::Vec3f(1.0f)) {
		node.has_scale = true;
		node.scale[0] = s.x;
		node.scale[1] = s.y;
		node.scale[2] = s.z;
	}
}

static scenegraph::InterpolationType gltfInterpolationToSceneGraph(cgltf_interpolation_type type) {
	if (type == cgltf_interpolation_type_step) {
		return scenegraph::InterpolationType::Instant;
	}
	if (type == cgltf_interpolation_type_cubic_spline) {
		return scenegraph::InterpolationType::CatmullRom;
	}
	return scenegraph::InterpolationType::Linear;
}

static const char *EXT_VENGI_MATERIALS = "VENGI_materials";
static const char *EXT_VENGI_PROPERTIES = "VENGI_properties";

// These properties retain the meaning of otherwise untyped glTF nodes across a round trip.
static const char *PropGltfPoint = "gltf_point";
static const char *PropGltfDirectionalLight = "gltf_directional_light";
static const char *PropGltfSceneSun = "gltf_scene_sun";
static const char *PropGltfLightHidden = "gltf_light_hidden";

static bool hasSceneSun(const scenegraph::SceneGraphNode &root) {
	const auto &props = root.properties();
	return props.hasKey(scenegraph::PropSunIntensity) || props.hasKey(scenegraph::PropSunColor) ||
		   props.hasKey(scenegraph::PropSunElevation) || props.hasKey(scenegraph::PropSunAzimuth) ||
		   props.hasKey(scenegraph::PropSunArea) || props.hasKey(scenegraph::PropSunDisk) ||
		   props.hasKey(scenegraph::PropSunShadows);
}

static math::Vec3f sunDirection(const scenegraph::SceneGraphNode &node) {
	const float elevation = math::radians(node.propertyf(scenegraph::PropSunElevation));
	const float azimuth = math::radians(node.propertyf(scenegraph::PropSunAzimuth));
	return math::Vec3f(math::cos(elevation) * math::cos(azimuth), math::sin(elevation),
					 math::cos(elevation) * math::sin(azimuth));
}

static void setSunLight(cgltf_light &light, const scenegraph::SceneGraphNode &node) {
	light.type = cgltf_light_type_directional;
	light.intensity = node.property(scenegraph::PropSunIntensity).empty() ? 1.0f :
					  node.propertyf(scenegraph::PropSunIntensity);
	if (!std::isfinite(light.intensity) || light.intensity < 0.0f) {
		light.intensity = 1.0f;
	}
	const core::String &hex = node.property(scenegraph::PropSunColor);
	const math::Vec3f srgb = hex.empty() ? math::Vec3f(1.0f) : math::Vec3f(color::fromRGBA(color::fromHex(hex.c_str())));
	const math::Vec3f linear = color::srgbToLinear(srgb);
	for (int i = 0; i < 3; ++i) {
		light.color[i] = linear[i];
	}
}

static scenegraph::LightType gltfLightType(const cgltf_light *light) {
	if (light == nullptr) {
		return scenegraph::LightType::Max;
	}
	switch (light->type) {
	case cgltf_light_type_point:
		return scenegraph::LightType::Point;
	case cgltf_light_type_spot:
		return scenegraph::LightType::Spot;
	case cgltf_light_type_directional:
		return scenegraph::LightType::Directional;
	default:
		return scenegraph::LightType::Max;
	}
}

static void loadGltfLight(const cgltf_light &source, scenegraph::LightType type, scenegraph::SceneGraphNode &node,
						  float distanceScale) {
	scenegraph::SceneGraphNodeLight light;
	light.setLightType(type);
	const math::Vec3f linear(source.color[0], source.color[1], source.color[2]);
	if (math::all(math::isfinite(linear))) {
		light.setLightColor(color::getRGBA(math::Vec4f(color::linearToSrgb(math::clamp(linear, 0.0f, 1.0f)), 1.0f)));
	}
	const bool hidden = node.property(PropGltfLightHidden) == "true";
	if (!hidden) {
		light.setIntensity(source.intensity);
	}
	if (type != scenegraph::LightType::Directional) {
		light.setRange(source.range * distanceScale);
	}
	if (type == scenegraph::LightType::Spot) {
		light.setConeAngle(math::degrees(source.spot_outer_cone_angle) * 2.0f);
		light.setInnerConeAngle(math::degrees(source.spot_inner_cone_angle) * 2.0f);
	}
	node.setVisible(!hidden);
	node.properties().remove(PropGltfLightHidden);
	node.addProperties(light.properties());
}

static void saveGltfLight(const scenegraph::SceneGraphNodeLight &source, cgltf_light &light) {
	const scenegraph::LightType type = source.lightType();
	light.type = cgltf_light_type_point;
	if (type == scenegraph::LightType::Directional) {
		light.type = cgltf_light_type_directional;
	} else if (type == scenegraph::LightType::Spot) {
		light.type = cgltf_light_type_spot;
		const float outer = math::min(math::radians(source.coneAngle() * 0.5f), math::halfPi - 1e-6f);
		light.spot_outer_cone_angle = outer;
		// glTF requires strictly different cone angles, including for a hard-edged spot.
		light.spot_inner_cone_angle = math::min(math::radians(source.innerConeAngle() * 0.5f), outer - 1e-6f);
	}
	light.range = type == scenegraph::LightType::Directional ? 0.0f : source.range();
	light.intensity = source.intensity();
	light.name = const_cast<char *>(source.name().c_str());
	const math::Vec3f linear = color::srgbToLinear(math::Vec3f(color::fromRGBA(source.lightColor())));
	for (int i = 0; i < 3; ++i) {
		light.color[i] = linear[i];
	}
}

static void loadCamera(const cgltf_camera &camera, scenegraph::SceneGraphNodeCamera &node) {
	if (camera.type == cgltf_camera_type_orthographic) {
		node.setOrthographic();
		node.setWidth((int)math::round(camera.data.orthographic.xmag * 2.0f));
		node.setHeight((int)math::round(camera.data.orthographic.ymag * 2.0f));
		node.setNearPlane(camera.data.orthographic.znear);
		node.setFarPlane(camera.data.orthographic.zfar);
	} else {
		node.setPerspective();
		node.setFieldOfView((int)math::round(math::degrees(camera.data.perspective.yfov)));
		node.setAspectRatio(camera.data.perspective.has_aspect_ratio ? camera.data.perspective.aspect_ratio : 0.0f);
		node.setNearPlane(camera.data.perspective.znear);
		node.setFarPlane(camera.data.perspective.has_zfar ? camera.data.perspective.zfar : 0.0f);
	}
}

static void saveCamera(const scenegraph::SceneGraphNodeCamera &node, cgltf_camera &camera) {
	camera.name = (char *)node.name().c_str();
	if (node.isOrthographic()) {
		camera.type = cgltf_camera_type_orthographic;
		camera.data.orthographic.xmag = core_max(1, node.width()) * 0.5f;
		camera.data.orthographic.ymag = core_max(1, node.height()) * 0.5f;
		camera.data.orthographic.znear = core_max(0.0f, node.nearPlane());
		camera.data.orthographic.zfar = node.farPlane() > camera.data.orthographic.znear ? node.farPlane() : 1000.0f;
	} else {
		camera.type = cgltf_camera_type_perspective;
		const int fov = node.fieldOfView();
		camera.data.perspective.yfov = math::radians((float)(fov > 0 && fov < 180 ? fov : 60));
		camera.data.perspective.has_aspect_ratio = node.aspectRatio() > 0.0f;
		camera.data.perspective.aspect_ratio = node.aspectRatio();
		camera.data.perspective.znear = node.nearPlane() > 0.0f ? node.nearPlane() : 0.1f;
		camera.data.perspective.has_zfar = node.farPlane() > camera.data.perspective.znear;
		camera.data.perspective.zfar = node.farPlane();
	}
}

static const char *findExtensionData(const cgltf_extension *exts, cgltf_size count, const char *name) {
	if (exts == nullptr || name == nullptr) {
		return nullptr;
	}
	for (cgltf_size i = 0; i < count; ++i) {
		if (exts[i].name != nullptr && core::String(exts[i].name) == name) {
			return exts[i].data;
		}
	}
	return nullptr;
}

// Stock glTF cannot represent MaterialType or flux/ldr/density/sp/phase/media.
// Persist them in VENGI_materials so a glTF round-trip can restore the full material.
static core::String materialToVengiExtensionJson(const palette::Material &palMat) {
	json::Json vengi = json::Json::object();
	vengi.set("type", palette::MaterialTypeName(palMat.type));
	for (int i = (int)palette::MaterialProperty::MaterialMetal; i < (int)palette::MaterialProperty::MaterialMax; ++i) {
		const palette::MaterialProperty prop = (palette::MaterialProperty)i;
		if (palMat.has(prop)) {
			vengi.set(palette::MaterialPropertyName(prop), palMat.value(prop));
		}
	}
	return vengi.dump();
}

static bool applyVengiMaterialObject(const json::Json &vengi, palette::Material &palMat) {
	if (!vengi.isObject()) {
		return false;
	}

	// Extension payload is the authoritative snapshot: drop constructor/PBR defaults first
	palMat = palette::Material();
	palMat.mask = 0;
	palMat.roughness = 0.0f;
	palMat.indexOfRefraction = 0.0f;
	palMat.type = palette::MaterialType::Diffuse;

	const core::String typeName = vengi.strVal("type", "");
	palette::MaterialType type = palette::MaterialType::Diffuse;
	if (!typeName.empty() && palette::materialTypeFromName(typeName.c_str(), type)) {
		palMat.type = type;
	}
	for (int i = (int)palette::MaterialProperty::MaterialMetal; i < (int)palette::MaterialProperty::MaterialMax; ++i) {
		const palette::MaterialProperty prop = (palette::MaterialProperty)i;
		const char *name = palette::MaterialPropertyName(prop);
		if (vengi.contains(name)) {
			palMat.setValue(prop, vengi.floatVal(name, 0.0f));
		}
	}
	return true;
}

static bool applyVengiMaterialExtension(const cgltf_material *mat, palette::Material &palMat) {
	if (mat == nullptr) {
		return false;
	}
	const char *extData = findExtensionData(mat->extensions, mat->extensions_count, EXT_VENGI_MATERIALS);
	if (extData != nullptr && extData[0] != '\0') {
		const json::Json vengi = json::Json::parse(extData);
		if (applyVengiMaterialObject(vengi, palMat)) {
			return true;
		}
	}
	// Older vengi exports stored the same snapshot in extras.vengi
	if (mat->extras.data != nullptr && mat->extras.data[0] != '\0') {
		const json::Json extras = json::Json::parse(mat->extras.data);
		if (extras.isValid() && extras.contains("vengi")) {
			return applyVengiMaterialObject(extras.get("vengi"), palMat);
		}
	}
	return false;
}

static core::String propertiesToVengiExtensionJson(const scenegraph::SceneGraphNodeProperties &properties) {
	json::Json obj = json::Json::object();
	for (const auto &entry : properties) {
		obj.set(entry->key.c_str(), entry->value);
	}
	return obj.dump();
}

static void applyVengiPropertiesJson(const json::Json &obj, scenegraph::SceneGraphNode &sgNode) {
	if (!obj.isObject()) {
		return;
	}
	for (auto it = obj.begin(); it != obj.end(); ++it) {
		const core::String key = it.key();
		if (key.empty()) {
			continue;
		}
		const json::Json val = *it;
		if (val.isString()) {
			sgNode.setProperty(key, val.str());
		} else {
			sgNode.setProperty(key, val.dump());
		}
	}
}

static void applyVengiNodeProperties(const cgltf_extension *exts, cgltf_size count, scenegraph::SceneGraphNode &sgNode) {
	const char *extData = findExtensionData(exts, count, EXT_VENGI_PROPERTIES);
	if (extData == nullptr || extData[0] == '\0') {
		return;
	}
	applyVengiPropertiesJson(json::Json::parse(extData), sgNode);
}

// cgltf_write does not emit unknown extensions, so we inject VENGI_* after writing.
static void addExtensionUsed(json::Json &root, const char *name) {
	if (root.contains("extensionsUsed")) {
		json::Json used = root.get("extensionsUsed");
		for (int i = 0; i < used.size(); ++i) {
			if (used.get(i).str() == name) {
				return;
			}
		}
		used.push(name);
		return;
	}
	json::Json used = json::Json::array();
	used.push(name);
	root.set("extensionsUsed", used);
}

static void setObjectExtension(json::Json &obj, const char *extName, const json::Json &payload) {
	if (obj.contains("extensions") && obj.get("extensions").isObject()) {
		json::Json exts = obj.get("extensions");
		exts.set(extName, payload);
		return;
	}
	json::Json exts = json::Json::object();
	exts.set(extName, payload);
	obj.set("extensions", exts);
}

static void injectArrayExtensions(json::Json &root, const char *arrayKey, const char *extName,
								  const core::DynamicArray<core::String> &extJson, bool &used) {
	if (!root.contains(arrayKey) || extJson.empty()) {
		return;
	}
	json::Json arr = root.get(arrayKey);
	if (!arr.isArray()) {
		return;
	}
	const int n = core_min(arr.size(), (int)extJson.size());
	for (int i = 0; i < n; ++i) {
		if (extJson[i].empty()) {
			continue;
		}
		json::Json payload = json::Json::parse(extJson[i].c_str());
		if (!payload.isValid() || !payload.isObject()) {
			continue;
		}
		json::Json item = arr.get(i);
		setObjectExtension(item, extName, payload);
		used = true;
	}
}

static core::String injectVengiExtensions(const char *jsonBuf, const core::DynamicArray<core::String> &materialExtJson,
										 const core::DynamicArray<core::String> &nodeExtJson,
										 const core::String &sceneExtJson) {
	if (jsonBuf == nullptr) {
		return "";
	}
	json::Json root = json::Json::parse(jsonBuf);
	if (!root.isValid() || !root.isObject()) {
		return core::String(jsonBuf);
	}
	bool usedMats = false;
	bool usedProps = false;
	injectArrayExtensions(root, "materials", EXT_VENGI_MATERIALS, materialExtJson, usedMats);
	injectArrayExtensions(root, "nodes", EXT_VENGI_PROPERTIES, nodeExtJson, usedProps);
	if (!sceneExtJson.empty() && root.contains("scenes")) {
		json::Json scenes = root.get("scenes");
		if (scenes.isArray() && scenes.size() > 0) {
			json::Json payload = json::Json::parse(sceneExtJson.c_str());
			if (payload.isValid() && payload.isObject()) {
				json::Json scene = scenes.get(0);
				setObjectExtension(scene, EXT_VENGI_PROPERTIES, payload);
				usedProps = true;
			}
		}
	}
	if (usedMats) {
		addExtensionUsed(root, EXT_VENGI_MATERIALS);
	}
	if (usedProps) {
		addExtensionUsed(root, EXT_VENGI_PROPERTIES);
	}
	return root.dump();
}

static cgltf_interpolation_type sceneGraphInterpolationToGltf(const scenegraph::SceneGraphKeyFrames &kfs) {
	if (kfs.empty()) {
		return cgltf_interpolation_type_linear;
	}
	for (const scenegraph::SceneGraphKeyFrame &kf : kfs) {
		if (kf.interpolation != scenegraph::InterpolationType::Instant) {
			return cgltf_interpolation_type_linear;
		}
	}
	return cgltf_interpolation_type_step;
}

MeshMaterialPtr GLTFFormat::loadMaterial(const cgltf_data *data, const cgltf_material *mat,
										 const core::String &filename, const io::ArchivePtr &archive) const {
	core::String name = mat->name ? mat->name : "default";
	MeshMaterialPtr meshMat = createMaterial(name);
	palette::Material &palMat = meshMat->material;

	if (mat->has_pbr_metallic_roughness) {
		const cgltf_pbr_metallic_roughness &pbr = mat->pbr_metallic_roughness;
		// metallicFactor/roughnessFactor multiply metallicRoughnessTexture samples (B/G).
		// Without per-texel sampling, only apply the factors when no MR texture is bound -
		// otherwise assets with factor 1.0 + a dark metal channel mark every color as metal.
		const bool hasMRTexture =
			pbr.metallic_roughness_texture.texture && pbr.metallic_roughness_texture.texture->image;
		if (!hasMRTexture) {
			palMat.setValue(palette::MaterialProperty::MaterialMetal, pbr.metallic_factor);
			palMat.setValue(palette::MaterialProperty::MaterialRoughness, pbr.roughness_factor);
		}
		meshMat->baseColor =
			color::RGBA((uint8_t)(pbr.base_color_factor[0] * 255.0f), (uint8_t)(pbr.base_color_factor[1] * 255.0f),
						(uint8_t)(pbr.base_color_factor[2] * 255.0f), (uint8_t)(pbr.base_color_factor[3] * 255.0f));

		if (pbr.base_color_texture.texture && pbr.base_color_texture.texture->image) {
			const cgltf_image *img = pbr.base_color_texture.texture->image;
			if (img->buffer_view) {
				const uint8_t *bufData = (const uint8_t *)cgltf_buffer_view_data(img->buffer_view);
				if (bufData) {
					image::ImagePtr tex = image::createEmptyImage(name);
					io::MemoryReadStream stream(bufData, img->buffer_view->size);
					const char *mimeType = img->mime_type ? img->mime_type : "";
					image::ImageType imgType = image::ImageType::PNG;
					if (core::string::contains(mimeType, "jpeg") || core::string::contains(mimeType, "jpg")) {
						imgType = image::ImageType::JPEG;
					}
					if (tex->load(imgType, stream, (int)img->buffer_view->size)) {
						meshMat->texture = tex;
					}
				}
			} else if (img->uri) {
				if (core::string::startsWith(img->uri, "data:")) {
					// data URI - decode base64 image
					const core::String source = img->uri;
					const size_t commaPos = source.find(",");
					if (commaPos != core::String::npos) {
						const core::String &dataStr = source.substr(commaPos + 1);
						if (dataStr.size() >= 16) {
							io::MemoryReadStream dataStream(dataStr.c_str(), dataStr.size());
							io::Base64ReadStream base64Stream(dataStream);
							io::BufferedReadWriteStream bufferedStream(base64Stream, dataStr.size());
							image::ImagePtr tex = image::loadImage(name, bufferedStream);
							if (tex->isLoaded()) {
								meshMat->texture = tex;
							}
						}
					}
				} else {
					const core::String &texName = lookupTexture(filename, img->uri, archive);
					if (!texName.empty()) {
						image::ImagePtr tex = image::loadImage(texName);
						if (tex->isLoaded()) {
							meshMat->texture = tex;
						}
					}
				}
			}
		}
		// Without a usable base color texture, use the factor as a solid color
		if (!meshMat->texture || !meshMat->texture->isLoaded()) {
			meshMat->baseColorFactor = 1.0f;
		}
	}

	if (mat->has_ior) {
		palMat.setValue(palette::MaterialProperty::MaterialIndexOfRefraction, mat->ior.ior);
	}

	// Prefer KHR_materials_specular; fall back to deprecated pbrSpecularGlossiness specularFactor only.
	if (mat->has_specular) {
		palMat.setValue(palette::MaterialProperty::MaterialSpecular, mat->specular.specular_factor);
	} else if (mat->has_pbr_specular_glossiness) {
		const cgltf_pbr_specular_glossiness &sg = mat->pbr_specular_glossiness;
		const float spec =
			(sg.specular_factor[0] + sg.specular_factor[1] + sg.specular_factor[2]) / 3.0f;
		if (spec > 0.0f) {
			palMat.setValue(palette::MaterialProperty::MaterialSpecular, spec);
		}
	}

	if (mat->has_volume && mat->volume.attenuation_distance > 0.0f &&
		mat->volume.attenuation_distance < FLT_MAX) {
		palMat.setValue(palette::MaterialProperty::MaterialAttenuation,
						1.0f / mat->volume.attenuation_distance);
	}

	// emissiveFactor multiplies emissiveTexture samples. Only treat it as a uniform
	// MaterialEmit when there is no emissive texture - otherwise assets with
	// emissiveFactor [1,1,1] and a near-black emissive map would mark every color as emit
	const bool hasEmissiveTexture = mat->emissive_texture.texture && mat->emissive_texture.texture->image;
	if (!hasEmissiveTexture) {
		float emit = 0.0f;
		if (mat->emissive_factor[0] > 0.0f || mat->emissive_factor[1] > 0.0f || mat->emissive_factor[2] > 0.0f) {
			emit = (mat->emissive_factor[0] + mat->emissive_factor[1] + mat->emissive_factor[2]) / 3.0f;
		}
		if (mat->has_emissive_strength) {
			emit *= mat->emissive_strength.emissive_strength;
		}
		if (emit > 0.0f) {
			palMat.setValue(palette::MaterialProperty::MaterialEmit, core_min(emit, 1.0f));
		}
		meshMat->emitColor =
			color::RGBA((uint8_t)(mat->emissive_factor[0] * 255.0f), (uint8_t)(mat->emissive_factor[1] * 255.0f),
						(uint8_t)(mat->emissive_factor[2] * 255.0f), 255);
	}

	if (mat->alpha_mode == cgltf_alpha_mode_blend) {
		meshMat->transparency = 1.0f - mat->pbr_metallic_roughness.base_color_factor[3];
	}

	applyVengiMaterialExtension(mat, palMat);

	return meshMat;
}

int GLTFFormat::addNode_r(const cgltf_data *data, const cgltf_node *node, const core::String &filename,
						  const io::ArchivePtr &archive, scenegraph::SceneGraph &sceneGraph, int parent,
						  core::Map<const cgltf_node *, int> &nodeMap, core::IProgress *progress, int meshCount,
						  int &meshIdx) const {
	int nodeId = parent;

	// Skins are partitioned after all joints have native hierarchy nodes.
	if (node->mesh && !node->skin) {
		const cgltf_mesh *gltfMesh = node->mesh;

		// Check for point cloud primitives first
		for (cgltf_size pi = 0; pi < gltfMesh->primitives_count; ++pi) {
			const cgltf_primitive &prim = gltfMesh->primitives[pi];
			if (prim.type == cgltf_primitive_type_points) {
				const cgltf_accessor *posAccessor = cgltf_find_accessor(&prim, cgltf_attribute_type_position, 0);
				const cgltf_accessor *colAccessor = cgltf_find_accessor(&prim, cgltf_attribute_type_color, 0);
				if (!posAccessor) {
					continue;
				}
				PointCloud pointCloud;
				pointCloud.reserve((int)posAccessor->count);
				for (cgltf_size vi = 0; vi < posAccessor->count; ++vi) {
					float pos[3] = {0};
					if (!cgltf_accessor_read_float(posAccessor, vi, pos, 3)) {
						continue;
					}
					PointCloudVertex v;
					v.position = math::Vec3f(pos[0], pos[1], pos[2]);
					if (colAccessor) {
						float col[4] = {1, 1, 1, 1};
						cgltf_accessor_read_float(colAccessor, vi, col, 4);
						v.color = color::RGBA((uint8_t)(col[0] * 255.0f), (uint8_t)(col[1] * 255.0f),
											  (uint8_t)(col[2] * 255.0f), (uint8_t)(col[3] * 255.0f));
					} else {
						v.color = color::RGBA(255, 255, 255, 255);
					}
					pointCloud.push_back(v);
				}
				nodeId = voxelizePointCloud(filename, sceneGraph, core::move(pointCloud));
			}
		}

		// Combine all triangle primitives into a single mesh
		Mesh mesh;

		for (cgltf_size pi = 0; pi < gltfMesh->primitives_count; ++pi) {
			const cgltf_primitive &prim = gltfMesh->primitives[pi];
			if (prim.type != cgltf_primitive_type_triangles) {
				continue;
			}

			const cgltf_accessor *posAccessor = cgltf_find_accessor(&prim, cgltf_attribute_type_position, 0);
			if (!posAccessor) {
				continue;
			}
			const cgltf_accessor *normalAccessor = cgltf_find_accessor(&prim, cgltf_attribute_type_normal, 0);
			const cgltf_accessor *uvAccessor = cgltf_find_accessor(&prim, cgltf_attribute_type_texcoord, 0);
			const cgltf_accessor *colAccessor = cgltf_find_accessor(&prim, cgltf_attribute_type_color, 0);

			MeshMaterialPtr mat = createMaterial("default");
			if (prim.material) {
				mat = loadMaterial(data, prim.material, filename, archive);
			}
			mesh.materials.push_back(mat);
			const MeshMaterialIndex materialIndex = (MeshMaterialIndex)(mesh.materials.size() - 1);

			// Only emit vertices referenced by this primitive (shared accessors across many
			// prims must not duplicate the full accessor into mesh.vertices). Unpack via
			// public cgltf helpers - no per-index read_float/read_index call overhead.
			core::Buffer<uint32_t> srcIndices;
			if (prim.indices) {
				srcIndices.resize((size_t)prim.indices->count);
				const cgltf_size unpacked = cgltf_accessor_unpack_indices(prim.indices, srcIndices.data(),
																		  sizeof(uint32_t), srcIndices.size());
				if (unpacked != srcIndices.size()) {
					// Sparse / odd strides: public unpack can fail - fall back per element.
					for (cgltf_size ii = 0; ii < prim.indices->count; ++ii) {
						srcIndices[(size_t)ii] = (uint32_t)cgltf_accessor_read_index(prim.indices, ii);
					}
				}
			} else {
				srcIndices.resize((size_t)posAccessor->count);
				for (cgltf_size ii = 0; ii < posAccessor->count; ++ii) {
					srcIndices[(size_t)ii] = (uint32_t)ii;
				}
			}

			core::Buffer<cgltf_float> positions((size_t)posAccessor->count * 3u);
			if (cgltf_accessor_unpack_floats(posAccessor, positions.data(), positions.size()) != positions.size()) {
				continue;
			}
			core::Buffer<cgltf_float> normals;
			if (normalAccessor) {
				normals.resize((size_t)normalAccessor->count * 3u);
				if (cgltf_accessor_unpack_floats(normalAccessor, normals.data(), normals.size()) != normals.size()) {
					normals.release();
				}
			}
			core::Buffer<cgltf_float> uvs;
			if (uvAccessor) {
				uvs.resize((size_t)uvAccessor->count * 2u);
				if (cgltf_accessor_unpack_floats(uvAccessor, uvs.data(), uvs.size()) != uvs.size()) {
					uvs.release();
				}
			}
			core::Buffer<cgltf_float> colors;
			cgltf_size colorComps = 0;
			if (colAccessor) {
				colorComps = cgltf_num_components(colAccessor->type);
				if (colorComps >= 3) {
					colors.resize((size_t)colAccessor->count * colorComps);
					if (cgltf_accessor_unpack_floats(colAccessor, colors.data(), colors.size()) != colors.size()) {
						colors.release();
						colorComps = 0;
					}
				}
			}

			const voxel::IndexType unmapped = ~voxel::IndexType(0);
			core::Buffer<voxel::IndexType> remap((size_t)posAccessor->count, 0xFF);
			mesh.vertices.reserve(mesh.vertices.size() + (size_t)posAccessor->count);
			mesh.indices.reserve(mesh.indices.size() + srcIndices.size());
			for (uint32_t srcIdx : srcIndices) {
				if ((cgltf_size)srcIdx >= posAccessor->count) {
					continue;
				}
				voxel::IndexType &dstIdx = remap[(size_t)srcIdx];
				if (dstIdx == unmapped) {
					MeshVertex v;
					const cgltf_float *pos = &positions[(size_t)srcIdx * 3u];
					v.pos = math::Vec3f(pos[0], pos[1], pos[2]);

					if (!normals.empty() && (cgltf_size)srcIdx < normalAccessor->count) {
						const cgltf_float *n = &normals[(size_t)srcIdx * 3u];
						v.normal = math::Vec3f(n[0], n[1], n[2]);
					}
					if (!uvs.empty() && (cgltf_size)srcIdx < uvAccessor->count) {
						const cgltf_float *uv = &uvs[(size_t)srcIdx * 2u];
						v.uv = math::Vec2f(uv[0], 1.0f - uv[1]);
					}
					if (!colors.empty() && (cgltf_size)srcIdx < colAccessor->count) {
						const cgltf_float *col = &colors[(size_t)srcIdx * colorComps];
						const float a = colorComps >= 4 ? col[3] : 1.0f;
						v.color = color::RGBA((uint8_t)(col[0] * 255.0f), (uint8_t)(col[1] * 255.0f),
											  (uint8_t)(col[2] * 255.0f), (uint8_t)(a * 255.0f));
					} else {
						v.color = mat->baseColor;
					}
					v.materialIdx = materialIndex;
					dstIdx = (voxel::IndexType)mesh.vertices.size();
					mesh.vertices.push_back(v);
				}
				mesh.indices.push_back(dstIdx);
			}
		}

		if (!mesh.vertices.empty()) {
			core::String meshName = node->name ? node->name : "";
			if (meshName.empty() && gltfMesh->name) {
				meshName = gltfMesh->name;
			}
			if (meshName.empty()) {
				meshName = "mesh";
			}
			if (progress != nullptr && meshCount > 0) {
				core::ProgressRange meshRange(*progress, (float)meshIdx / (float)meshCount,
											  (float)(meshIdx + 1) / (float)meshCount);
				const core::String progressName =
					core::String::format("%s (%i/%i)", meshName.c_str(), meshIdx + 1, meshCount);
				++meshIdx;
				nodeId = importMesh(progressName, sceneGraph, core::move(mesh), parent, false, &meshRange);
				if (nodeId != InvalidNodeId && sceneGraph.hasNode(nodeId)) {
					sceneGraph.node(nodeId).setName(meshName);
				}
			} else {
				nodeId = importMesh(meshName, sceneGraph, core::move(mesh), parent, false, progress);
			}
			if (nodeId != InvalidNodeId && sceneGraph.hasNode(nodeId)) {
				applyCgltfNodeTransform(node, sceneGraph.node(nodeId), sceneInputScale());
				applyVengiNodeProperties(node->extensions, node->extensions_count, sceneGraph.node(nodeId));
			} else {
				nodeId = parent;
			}
		}
	}

	const scenegraph::LightType lightType = gltfLightType(node->light);
	// Keep transform-only nodes, including leaf joints, for hierarchy and animations.
	if (nodeId == parent) {
		const char *properties = findExtensionData(node->extensions, node->extensions_count, EXT_VENGI_PROPERTIES);
		const json::Json props = properties ? json::Json::parse(properties) : json::Json::object();
		const bool point = !node->light && props.contains(PropGltfPoint) && props.get(PropGltfPoint).str() == "true";
		using NodeType = scenegraph::SceneGraphNodeType;
		NodeType type = point ? NodeType::Point : NodeType::Group;
		if (node->camera) {
			type = NodeType::Camera;
		} else if (lightType != scenegraph::LightType::Max) {
			type = NodeType::Light;
		}
		scenegraph::SceneGraphNode groupNode(type);
		if (node->name) {
			groupNode.setName(node->name);
		} else if (node->light && node->light->name) {
			groupNode.setName(node->light->name);
		}
		nodeId = sceneGraph.emplace(core::move(groupNode), parent);
		if (nodeId == InvalidNodeId) {
			nodeId = parent;
		} else {
			applyCgltfNodeTransform(node, sceneGraph.node(nodeId), sceneInputScale());
			applyVengiNodeProperties(node->extensions, node->extensions_count, sceneGraph.node(nodeId));
		}
	}

	if (nodeId != parent) {
		scenegraph::SceneGraphNode &sgNode = sceneGraph.node(nodeId);
		if (node->camera && sgNode.isCameraNode()) {
			loadCamera(*node->camera, scenegraph::toCameraNode(sgNode));
		}
		if (lightType != scenegraph::LightType::Max) {
			const math::Vec3f scale = math::abs(sceneInputScale());
			const float distanceScale = math::max(scale.x, math::max(scale.y, scale.z));
			if (sgNode.isLightNode()) {
				loadGltfLight(*node->light, lightType, sgNode, distanceScale);
			} else {
				// A glTF node may have a light as well as a mesh or camera.
				scenegraph::SceneGraphNodeLight light;
				light.setName(node->light->name ? node->light->name : sgNode.name());
				loadGltfLight(*node->light, lightType, light, distanceScale);
				sceneGraph.emplace(core::move(light), nodeId);
			}
		}
	}

	for (cgltf_size ci = 0; ci < node->children_count; ++ci) {
		addNode_r(data, node->children[ci], filename, archive, sceneGraph, nodeId, nodeMap, progress, meshCount,
				  meshIdx);
	}

	nodeMap.put(node, nodeId);
	return nodeId;
}

bool GLTFFormat::importSkins(const cgltf_data *data, const core::String &filename, const io::ArchivePtr &archive,
							 scenegraph::SceneGraph &sceneGraph, const core::Map<const cgltf_node *, int> &nodeMap,
							 core::IProgress *progress) const {
	for (cgltf_size ni = 0; ni < data->nodes_count; ++ni) {
		const cgltf_node &source = data->nodes[ni];
		int sourceId;
		if (!source.skin || !source.mesh || !nodeMap.get(&source, sourceId)) {
			continue;
		}
		const cgltf_skin &skin = *source.skin;
		if (!skin.joints_count || skin.joints_count > 1024 ||
			(skin.inverse_bind_matrices && (skin.inverse_bind_matrices->count != skin.joints_count ||
											skin.inverse_bind_matrices->type != cgltf_type_mat4))) {
			Log::error("Invalid glTF skin joint count or inverse bind matrices");
			return false;
		}
		core::Buffer<math::Mat4f> inverseBind(skin.joints_count);
		for (cgltf_size ji = 0; ji < skin.joints_count; ++ji) {
			float components[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
			if (skin.inverse_bind_matrices &&
				!cgltf_accessor_read_float(skin.inverse_bind_matrices, ji, components, lengthof(components))) {
				return false;
			}
			for (int i = 0; i < lengthof(components); ++i) {
				if (math::isinf(components[i])) {
					return false;
				}
			}
			inverseBind[ji] = math::make_mat4(components);
			const math::Mat4f &matrix = inverseBind[ji];
			if (math::abs(math::determinant(math::Mat3f(matrix))) < 1e-12f ||
				math::abs(matrix[0][3]) + math::abs(matrix[1][3]) + math::abs(matrix[2][3]) > .00001f ||
				math::abs(matrix[3][3] - 1) > .00001f) {
				return false;
			}
		}
		for (cgltf_size pi = 0; pi < source.mesh->primitives_count; ++pi) {
			const cgltf_primitive &primitive = source.mesh->primitives[pi];
			const cgltf_accessor *positions = cgltf_find_accessor(&primitive, cgltf_attribute_type_position, 0);
			if (primitive.type != cgltf_primitive_type_triangles || !positions || positions->type != cgltf_type_vec3 ||
				positions->count == 0 || positions->count > UINT32_MAX) {
				return false;
			}
			const cgltf_size count = primitive.indices ? primitive.indices->count : positions->count;
			if (count % 3 || (primitive.indices && primitive.indices->type != cgltf_type_scalar)) {
				return false;
			}
			core::DynamicArray<core::DynamicArray<uint32_t>> triangles;
			triangles.resize(skin.joints_count);
			core::Buffer<float> scores(skin.joints_count), vertexScores(skin.joints_count);
			for (cgltf_size ti = 0; ti < count; ti += 3) {
				core_memset(scores.data(), 0, scores.size() * sizeof(float));
				uint32_t indices[3];
				for (int corner = 0; corner < lengthof(indices); ++corner) {
					cgltf_uint index = (cgltf_uint)(ti + corner);
					if (primitive.indices && !cgltf_accessor_read_uint(primitive.indices, ti + corner, &index, 1)) {
						return false;
					}
					if (index >= positions->count) {
						return false;
					}
					indices[corner] = index;
					core_memset(vertexScores.data(), 0, vertexScores.size() * sizeof(float));
					float total = 0;
					for (cgltf_size ai = 0; ai < primitive.attributes_count; ++ai) {
						const cgltf_attribute &attribute = primitive.attributes[ai];
						if (attribute.type != cgltf_attribute_type_joints) {
							continue;
						}
						const cgltf_accessor *weights =
							cgltf_find_accessor(&primitive, cgltf_attribute_type_weights, attribute.index);
						if (!weights || weights->count != positions->count || weights->type != cgltf_type_vec4 ||
							!attribute.data || attribute.data->count != positions->count ||
							attribute.data->type != cgltf_type_vec4) {
							return false;
						}
						cgltf_uint joints[4];
						float values[4];
						if (!cgltf_accessor_read_uint(attribute.data, index, joints, lengthof(joints)) ||
							!cgltf_accessor_read_float(weights, index, values, lengthof(values))) {
							return false;
						}
						for (int influence = 0; influence < lengthof(joints); ++influence) {
							if (math::isinf(values[influence]) || values[influence] < 0 ||
								joints[influence] >= skin.joints_count) {
								return false;
							}
							vertexScores[joints[influence]] += values[influence];
							total += values[influence];
						}
					}
					if (math::isinf(total) || total <= 0) {
						return false;
					}
					for (cgltf_size ji = 0; ji < skin.joints_count; ++ji) {
						scores[ji] += vertexScores[ji] / total;
					}
				}
				cgltf_size joint = 0;
				for (cgltf_size ji = 1; ji < skin.joints_count; ++ji) {
					if (scores[ji] > scores[joint]) {
						joint = ji;
					}
				}
				for (uint32_t index : indices) {
					triangles[joint].push_back(index);
				}
			}
			for (cgltf_size ji = 0; ji < skin.joints_count; ++ji) {
				if (triangles[ji].empty()) {
					continue;
				}
				int parent;
				if (!nodeMap.get(skin.joints[ji], parent)) {
					Log::error("Skin joint is outside the imported scene hierarchy");
					return false;
				}
				// Bake bind-pose joint units into the volume, then compensate on its
				// model node. A cm skeleton with root scale .01 must not allocate a
				// 100-times larger volume or display 100-times coarser voxels.
				math::Mat4f jointWorld;
				cgltf_node_transform_world(skin.joints[ji], math::value_ptr(jointWorld));
				const float units[] = {math::length(math::Vec3f(jointWorld[0])), math::length(math::Vec3f(jointWorld[1])),
									   math::length(math::Vec3f(jointWorld[2]))};
				for (const float unit : units) {
					if (math::isinf(unit) || unit < 1e-12f || math::isinf(1.0f / unit)) {
						return false;
					}
				}
				math::Mat4f voxelBind = inverseBind[ji];
				for (int column = 0; column < 4; ++column) {
					for (int row = 0; row < 3; ++row) {
						voxelBind[column][row] *= units[row];
					}
				}
				core::Buffer<math::Vec3f> localPositions(positions->count), localNormals;
				const cgltf_accessor *normals = cgltf_find_accessor(&primitive, cgltf_attribute_type_normal, 0);
				if (normals) {
					if (normals->count != positions->count || normals->type != cgltf_type_vec3) {
						return false;
					}
					localNormals.resize(positions->count);
				}
				const math::Mat3f normalMatrix = math::transpose(math::inverse(math::Mat3f(voxelBind)));
				for (cgltf_size vi = 0; vi < positions->count; ++vi) {
					float position[3];
					if (!cgltf_accessor_read_float(positions, vi, position, lengthof(position))) {
						return false;
					}
					for (float value : position) {
						if (math::isinf(value)) {
							return false;
						}
					}
					localPositions[vi] = math::Vec3f(voxelBind * math::Vec4f(position[0], position[1], position[2], 1));
					if (math::any(math::isinf(localPositions[vi]))) {
						return false;
					}
					if (normals) {
						float normal[3];
						if (!cgltf_accessor_read_float(normals, vi, normal, lengthof(normal))) {
							return false;
						}
						const math::Vec3f transformed = normalMatrix * math::Vec3f(normal[0], normal[1], normal[2]);
						localNormals[vi] = math::length(transformed) > 0 ? math::normalize(transformed) : math::Vec3f(0);
					}
				}
				// Reuse the ordinary material/UV/voxelization path with joint-local geometry.
				cgltf_buffer buffers[3] = {};
				cgltf_buffer_view views[3] = {};
				cgltf_accessor accessors[3] = {};
				void *bytes[] = {localPositions.data(), localNormals.data(), triangles[ji].data()};
				const size_t sizes[] = {localPositions.size() * sizeof(math::Vec3f),
										localNormals.size() * sizeof(math::Vec3f),
										triangles[ji].size() * sizeof(uint32_t)};
				for (int i = 0; i < lengthof(buffers); ++i) {
					buffers[i].data = bytes[i];
					buffers[i].size = sizes[i];
					views[i].buffer = &buffers[i];
					views[i].size = sizes[i];
					accessors[i].buffer_view = &views[i];
					accessors[i].type = i == 2 ? cgltf_type_scalar : cgltf_type_vec3;
					accessors[i].component_type = i == 2 ? cgltf_component_type_r_32u : cgltf_component_type_r_32f;
					accessors[i].count = i == 2 ? triangles[ji].size() : positions->count;
					accessors[i].stride = i == 2 ? sizeof(uint32_t) : sizeof(math::Vec3f);
				}
				core::Buffer<cgltf_attribute> attributes(primitive.attributes_count);
				for (cgltf_size ai = 0; ai < primitive.attributes_count; ++ai) {
					attributes[ai] = primitive.attributes[ai];
					if (attributes[ai].type == cgltf_attribute_type_position) {
						attributes[ai].data = &accessors[0];
					} else if (attributes[ai].type == cgltf_attribute_type_normal) {
						attributes[ai].data = &accessors[1];
					}
				}
				cgltf_primitive part = primitive;
				part.attributes = attributes.data();
				part.indices = &accessors[2];
				cgltf_mesh mesh = {};
				mesh.primitives = &part;
				mesh.primitives_count = 1;
				const core::String name = core::String::format("%s/%s", source.name ? source.name : "skin",
															   skin.joints[ji]->name ? skin.joints[ji]->name : "joint");
				cgltf_node node = {};
				node.mesh = &mesh;
				node.name = (char *)name.c_str();
				node.has_scale = true;
				for (int axis = 0; axis < 3; ++axis) {
					node.scale[axis] = 1.0f / units[axis];
				}
				core::Map<const cgltf_node *, int> temporaryMap(2);
				int meshIndex = 0;
				const int id =
					addNode_r(data, &node, filename, archive, sceneGraph, parent, temporaryMap, progress, 1, meshIndex);
				if (id == parent || id == InvalidNodeId) {
					return false;
				}
				scenegraph::SceneGraphNode &vnode = sceneGraph.node(id);
				vnode.setProperty(scenegraph::PropRole, "skin-part");
				vnode.setProperty("skin.mode", "rigid");
				vnode.setProperty("skin.joint", skin.joints[ji]->name ? skin.joints[ji]->name : "joint");
				applyVengiNodeProperties(source.extensions, source.extensions_count, sceneGraph.node(id));
			}
		}
	}
	return true;
}

void GLTFFormat::importAnimations(const cgltf_data *data, scenegraph::SceneGraph &sceneGraph,
								  const core::Map<const cgltf_node *, int> &nodeMap) const {
	for (cgltf_size ai = 0; ai < data->animations_count; ++ai) {
		const cgltf_animation &anim = data->animations[ai];
		core::String animName = anim.name ? anim.name : core::String::format("animation %i", (int)ai);
		sceneGraph.addAnimation(animName);
		// A channel replaces only its targeted TRS component. Static ancestors and
		// untargeted components retain the authored bind/rest transform.
		for (auto it = sceneGraph.begin(scenegraph::SceneGraphNodeType::All); it != sceneGraph.end(); ++it)
			(*it).duplicateKeyFrames(DEFAULT_ANIMATION, animName);

		for (cgltf_size ci = 0; ci < anim.channels_count; ++ci) {
			const cgltf_animation_channel &channel = anim.channels[ci];
			if (!channel.target_node || !channel.sampler) {
				continue;
			}

			int sgNodeId = InvalidNodeId;
			if (!nodeMap.get(channel.target_node, sgNodeId)) {
				continue;
			}
			if (!sceneGraph.hasNode(sgNodeId)) {
				continue;
			}
			scenegraph::SceneGraphNode &sgNode = sceneGraph.node(sgNodeId);
			if (!sgNode.setAnimation(animName)) {
				continue;
			}

			const cgltf_animation_sampler *sampler = channel.sampler;
			const cgltf_accessor *input = sampler->input;
			const cgltf_accessor *output = sampler->output;
			if (!input || !output) {
				continue;
			}

			const scenegraph::InterpolationType interpType =
				gltfInterpolationToSceneGraph(sampler->interpolation);
			const bool cubicSpline = sampler->interpolation == cgltf_interpolation_type_cubic_spline;

			for (cgltf_size ki = 0; ki < input->count; ++ki) {
				float time = 0.0f;
				if (!cgltf_accessor_read_float(input, ki, &time, 1)) {
					continue;
				}
				scenegraph::FrameIndex frameIdx = (scenegraph::FrameIndex)(time * GLTF_FPS + 0.5f);
				scenegraph::KeyFrameIndex kfIdx = sgNode.addKeyFrame(frameIdx);
				if (kfIdx != InvalidKeyFrame) {
					sgNode.keyFrame(kfIdx).setTransform(sgNode.keyFrames(DEFAULT_ANIMATION).front().transform());
				}
				if (kfIdx == InvalidKeyFrame) {
					kfIdx = sgNode.keyFrameForFrame(frameIdx);
					if (kfIdx == InvalidKeyFrame) {
						continue;
					}
				}
				scenegraph::SceneGraphKeyFrame &kf = sgNode.keyFrame(kfIdx);
				kf.interpolation = interpType;
				scenegraph::SceneGraphTransform &transform = kf.transform();

				// CUBICSPLINE stores in-tangent, value, out-tangent per keyframe
				const cgltf_size valueIndex = cubicSpline ? (ki * 3 + 1) : ki;

				switch (channel.target_path) {
				case cgltf_animation_path_type_translation: {
					float v[3] = {0};
					cgltf_accessor_read_float(output, valueIndex, v, 3);
					transform.setLocalTranslation(math::Vec3f(v[0], v[1], v[2]) * sceneInputScale());
					break;
				}
				case cgltf_animation_path_type_rotation: {
					float v[4] = {0, 0, 0, 1};
					cgltf_accessor_read_float(output, valueIndex, v, 4);
					transform.setLocalOrientation(math::Quatf(v[3], v[0], v[1], v[2]));
					break;
				}
				case cgltf_animation_path_type_scale: {
					float v[3] = {1, 1, 1};
					cgltf_accessor_read_float(output, valueIndex, v, 3);
					transform.setLocalScale(math::Vec3f(v[0], v[1], v[2]));
					break;
				}
				default:
					break;
				}
			}
		}
	}
}

namespace {
int countGltfMeshNodes_r(const cgltf_node *node) {
	int count = node->mesh != nullptr ? 1 : 0;
	for (cgltf_size ci = 0; ci < node->children_count; ++ci) {
		count += countGltfMeshNodes_r(node->children[ci]);
	}
	return count;
}
} // namespace

bool GLTFFormat::voxelizeGroups(const core::String &filename, const io::ArchivePtr &archive,
								scenegraph::SceneGraph &sceneGraph, const LoadContext &ctx) {
	core::ScopedPtr<io::SeekableReadStream> stream(archive->readStream(filename));
	if (!stream) {
		Log::error("Could not load file %s", filename.c_str());
		return false;
	}

	const int64_t size = stream->size();
	uint8_t *buf = (uint8_t *)core_malloc(size);
	if (stream->read(buf, size) != size) {
		core_free(buf);
		Log::error("Failed to read %s", filename.c_str());
		return false;
	}

	cgltf_options options;
	core_memset(&options, 0, sizeof(options));
	cgltf_data *data = nullptr;
	cgltf_result result = cgltf_parse(&options, buf, size, &data);
	if (result != cgltf_result_success) {
		core_free(buf);
		Log::error("Failed to parse gltf file %s: %i", filename.c_str(), (int)result);
		return false;
	}

	// Load buffer data - for GLB the data is already in the parsed file,
	// for .gltf we need to load external .bin files through the archive
	if (data->file_type == cgltf_file_type_glb) {
		// For GLB, buffer data is embedded - cgltf_parse already handles this
		// but we still need to call cgltf_load_buffers for data URI handling
		result = cgltf_load_buffers(&options, data, ".");
		if (result != cgltf_result_success) {
			// Try without path for embedded buffers
			for (cgltf_size bi = 0; bi < data->buffers_count; ++bi) {
				if (data->buffers[bi].data == nullptr && data->buffers[bi].uri == nullptr) {
					// embedded GLB buffer - data should come from the bin chunk
					data->buffers[bi].data = (void *)((uint8_t *)data->file_data + (size_t)data->bin);
				}
			}
		}
	} else {
		// For .gltf, load external buffer files through the archive
		const core::String dir = core::string::extractDir(filename);
		for (cgltf_size bi = 0; bi < data->buffers_count; ++bi) {
			cgltf_buffer *buffer = &data->buffers[bi];
			if (buffer->data != nullptr) {
				continue;
			}
			if (buffer->uri == nullptr) {
				continue;
			}
			// Skip data URIs - let cgltf handle those
			if (core::string::startsWith(buffer->uri, "data:")) {
				continue;
			}
			core::String bufferPath = dir + buffer->uri;
			core::ScopedPtr<io::SeekableReadStream> bufStream(archive->readStream(bufferPath));
			if (!bufStream) {
				cgltf_free(data);
				core_free(buf);
				Log::error("Failed to load buffer %s", bufferPath.c_str());
				return false;
			}
			const int64_t bufSize = bufStream->size();
			void *bufData = core_malloc(bufSize);
			if (bufStream->read(bufData, bufSize) != bufSize) {
				core_free(bufData);
				cgltf_free(data);
				core_free(buf);
				Log::error("Failed to read buffer %s", bufferPath.c_str());
				return false;
			}
			buffer->data = bufData;
			buffer->data_free_method = cgltf_data_free_method_memory_free;
		}
		// Handle data URIs via cgltf's built-in base64 decoder
		for (cgltf_size bi = 0; bi < data->buffers_count; ++bi) {
			cgltf_buffer *buffer = &data->buffers[bi];
			if (buffer->data != nullptr || buffer->uri == nullptr) {
				continue;
			}
			if (core::string::startsWith(buffer->uri, "data:")) {
				const char *uri = buffer->uri;
				while (*uri && *uri != ',') {
					++uri;
				}
				if (*uri == ',') {
					cgltf_load_buffer_base64(&options, buffer->size, uri + 1, &buffer->data);
					if (buffer->data) {
						buffer->data_free_method = cgltf_data_free_method_memory_free;
					}
				}
			}
		}
	}

	// One slot per glTF node - animation import looks up by cgltf_node*.
	const int nodeMapCapacity = core_max(2, (int)data->nodes_count);
	core::Map<const cgltf_node *, int> nodeMap(nodeMapCapacity);

	const cgltf_scene *scene = data->scene;
	if (!scene) {
		if (data->scenes_count == 0) {
			Log::error("No scenes found in gltf file %s", filename.c_str());
			cgltf_free(data);
			core_free(buf);
			return false;
		}
		scene = &data->scenes[0];
	}
	// Skip identity scene wrappers, preserving cameras, lights and transformed parents.
	int meshCount = 0;
	for (cgltf_size ni = 0; ni < scene->nodes_count; ++ni) {
		meshCount += countGltfMeshNodes_r(scene->nodes[ni]);
	}
	int meshIdx = 0;
	core::IProgress *progress = ctx.progress;

	applyVengiNodeProperties(scene->extensions, scene->extensions_count, sceneGraph.node(0));
	if (scene->name) {
		sceneGraph.node(0).setName(scene->name);
	}

	if (scene->nodes_count == 1 && scene->nodes[0]->mesh == nullptr && scene->nodes[0]->camera == nullptr &&
		scene->nodes[0]->light == nullptr && scene->nodes[0]->children_count > 0 &&
		!scene->nodes[0]->has_matrix && !scene->nodes[0]->has_translation &&
		!scene->nodes[0]->has_rotation && !scene->nodes[0]->has_scale) {
		const cgltf_node *wrapper = scene->nodes[0];
		nodeMap.put(wrapper, 0);
		applyVengiNodeProperties(wrapper->extensions, wrapper->extensions_count, sceneGraph.node(0));
		for (cgltf_size ci = 0; ci < wrapper->children_count; ++ci) {
			addNode_r(data, wrapper->children[ci], filename, archive, sceneGraph, 0, nodeMap, progress, meshCount,
					  meshIdx);
		}
	} else {
		for (cgltf_size ni = 0; ni < scene->nodes_count; ++ni) {
			const cgltf_node *node = scene->nodes[ni];
			addNode_r(data, node, filename, archive, sceneGraph, 0, nodeMap, progress, meshCount, meshIdx);
		}
	}

	if (!importSkins(data, filename, archive, sceneGraph, nodeMap, progress)) {
		cgltf_free(data);
		core_free(buf);
		return false;
	}
	if (data->animations_count > 0) {
		importAnimations(data, sceneGraph, nodeMap);
	}

	cgltf_free(data);
	core_free(buf);
	return !sceneGraph.empty() || !sceneGraph.empty(scenegraph::SceneGraphNodeType::Light);
}

bool GLTFFormat::saveMeshes(const core::Map<int, int> &meshIdxNodeMap, const scenegraph::SceneGraph &sceneGraph,
							const ChunkMeshes &meshes, const core::String &filename, const io::ArchivePtr &archive,
							const math::Vec3f &scale, bool quad, bool withColor, bool withTexCoords) {

	if (quad) {
		Log::warn("glTF format does not support quads - exporting as triangles");
	}
	(void)quad; // glTF only supports triangles

	const bool withNormals = core::getVar(cfg::VoxformatWithNormals)->boolVal();
	const bool withMaterials = core::getVar(cfg::VoxformatWithMaterials)->boolVal();

	// Count total meshes
	int totalMeshes = 0;
	int totalAccessors = 0;
	int totalBufferViews = 0;
	for (const ChunkMeshExt &meshExt : meshes) {
		for (int i = 0; i < voxel::ChunkMesh::Meshes; ++i) {
			if (!meshExt.mesh->mesh[i].isEmpty()) {
				++totalMeshes;
			}
		}
	}
	if (totalMeshes == 0 && sceneGraph.empty(scenegraph::SceneGraphNodeType::Light)) {
		Log::error("No meshes to export");
		return false;
	}

	// Calculate buffer size needed
	size_t bufferSize = 0;
	struct MeshInfo {
		int meshExtIdx;
		int subMeshIdx;
		size_t vertexOffset;
		size_t vertexSize;
		size_t indexOffset;
		size_t indexSize;
		int vertexCount;
		int indexCount;
		bool hasTexture;
		bool useGreedyTexture; // true = use meshExt.texture + UVs, false = palette texture + paletteUV
		int floatsPerVertex;
		bool perColorMaterials; // true = split into per-color primitives with per-color materials
	};
	core::DynamicArray<MeshInfo> meshInfos;
	meshInfos.reserve(totalMeshes);

	for (int mi = 0; mi < (int)meshes.size(); ++mi) {
		const ChunkMeshExt &meshExt = meshes[mi];
		for (int i = 0; i < voxel::ChunkMesh::Meshes; ++i) {
			const voxel::Mesh *mesh = &meshExt.mesh->mesh[i];
			if (mesh->isEmpty()) {
				continue;
			}
			MeshInfo info;
			info.meshExtIdx = mi;
			info.subMeshIdx = i;
			info.vertexCount = (int)mesh->getNoOfVertices();
			info.indexCount = (int)mesh->getNoOfIndices();
			info.useGreedyTexture =
				withTexCoords && meshExt.texture && meshExt.texture->isLoaded() && !mesh->getUVVector().empty();
			info.hasTexture = info.useGreedyTexture || withTexCoords;
			info.floatsPerVertex = 3 + (withColor ? 4 : 0) + (info.hasTexture ? 2 : 0) + (withNormals ? 3 : 0); // pos(3) [+ color(4)] [+ uv(2)]
			info.perColorMaterials = withMaterials && !info.useGreedyTexture && info.hasTexture;
			info.vertexOffset = bufferSize;
			info.vertexSize = info.vertexCount * info.floatsPerVertex * sizeof(float);
			bufferSize += info.vertexSize;
			// index data
			info.indexOffset = bufferSize;
			info.indexSize = info.indexCount * sizeof(uint32_t);
			bufferSize += info.indexSize;
			meshInfos.push_back(info);
		}
	}

	const bool scaleScene = scale != math::Vec3f(1.0f) && !sceneGraph.empty(scenegraph::SceneGraphNodeType::Light);
	const math::Vec3f vertexScale = scaleScene ? math::Vec3f(1.0f) : scale;
	const math::Vec3f absScale = math::abs(scale);
	const float lightDistanceScale = math::max(absScale.x, math::max(absScale.y, absScale.z));

	// Pre-scan: for meshes with perColorMaterials, determine used colors and per-color index counts
	// We store indices grouped by color in the buffer (after the original indices)
	struct PerColorIndexInfo {
		uint8_t colorIdx;
		int indexCount;
		size_t bufferOffset; // offset in the main buffer
	};
	// Per mesh: array of per-color index infos
	core::DynamicArray<core::DynamicArray<PerColorIndexInfo>> perColorIndices;
	perColorIndices.resize(totalMeshes);

	size_t perColorBufferSize = 0;
	for (int mi = 0; mi < (int)meshInfos.size(); ++mi) {
		const MeshInfo &info = meshInfos[mi];
		if (!info.perColorMaterials) {
			continue;
		}
		const ChunkMeshExt &meshExt = meshes[info.meshExtIdx];
		const voxel::Mesh *mesh = &meshExt.mesh->mesh[info.subMeshIdx];
		const voxel::VoxelVertex *vertices = mesh->getRawVertexData();
		const voxel::IndexType *indices = mesh->getRawIndexData();

		// Count indices per color (a triangle belongs to a color if its first vertex has that color)
		int colorCounts[palette::PaletteMaxColors];
		core_memset(colorCounts, 0, sizeof(colorCounts));
		for (int t = 0; t < info.indexCount; t += 3) {
			uint8_t ci = vertices[indices[t]].colorIndex;
			colorCounts[ci] += 3;
		}
		for (int c = 0; c < palette::PaletteMaxColors; ++c) {
			if (colorCounts[c] > 0) {
				PerColorIndexInfo pci;
				pci.colorIdx = (uint8_t)c;
				pci.indexCount = colorCounts[c];
				pci.bufferOffset = bufferSize + perColorBufferSize;
				perColorBufferSize += colorCounts[c] * sizeof(uint32_t);
				perColorIndices[mi].push_back(pci);
			}
		}
	}
	bufferSize += perColorBufferSize;

	// Allocate and fill buffer
	uint8_t *buffer = (uint8_t *)core_malloc(bufferSize);
	for (const MeshInfo &info : meshInfos) {
		const ChunkMeshExt &meshExt = meshes[info.meshExtIdx];
		const voxel::Mesh *mesh = &meshExt.mesh->mesh[info.subMeshIdx];
		const voxel::VoxelVertex *vertices = mesh->getRawVertexData();
		const voxel::IndexType *indices = mesh->getRawIndexData();
		const scenegraph::SceneGraphNode &graphNode = sceneGraph.node(meshExt.nodeId);
		const palette::Palette &palette = graphNode.palette();

		float *vBuf = (float *)(buffer + info.vertexOffset);
		const int stride = info.floatsPerVertex;
		const voxel::UVArray &uvs = mesh->getUVVector();
		const math::Vec3f pivotOffset = math::Vec3f(mesh->getOffset()) - meshExt.pivot * meshExt.size;
		for (int j = 0; j < info.vertexCount; ++j) {
			math::Vec3f pos = vertices[j].position;
			if (meshExt.applyTransform) {
				pos += pivotOffset;
			}
			pos *= vertexScale;
			int off = 0;
			vBuf[j * stride + off++] = pos.x;
			vBuf[j * stride + off++] = pos.y;
			vBuf[j * stride + off++] = pos.z;
			if (withNormals) {
				const math::Vec3f normal = math::normalize(mesh->getNormalVector()[j] / vertexScale);
				const int normalOffset = j * stride + stride - 3;
				vBuf[normalOffset] = normal.x;
				vBuf[normalOffset + 1] = normal.y;
				vBuf[normalOffset + 2] = normal.z;
			}
			if (withColor) {
				const color::RGBA rgba = palette.color(vertices[j].colorIndex);
				vBuf[j * stride + off++] = (float)rgba.r / 255.0f;
				vBuf[j * stride + off++] = (float)rgba.g / 255.0f;
				vBuf[j * stride + off++] = (float)rgba.b / 255.0f;
				vBuf[j * stride + off++] = (float)rgba.a / 255.0f;
			}
			if (info.hasTexture) {
				if (info.useGreedyTexture) {
					vBuf[j * stride + off++] = uvs[j].x;
					vBuf[j * stride + off++] = uvs[j].y;
				} else {
					const math::Vec2f uv = paletteUV(vertices[j].colorIndex);
					vBuf[j * stride + off++] = uv.x;
					vBuf[j * stride + off++] = uv.y;
				}
			}
		}

		uint32_t *iBuf = (uint32_t *)(buffer + info.indexOffset);
		for (int j = 0; j < info.indexCount; ++j) {
			iBuf[j] = (uint32_t)indices[j];
		}
	}

	// Fill per-color index buffers
	for (int mi = 0; mi < (int)meshInfos.size(); ++mi) {
		const MeshInfo &info = meshInfos[mi];
		if (!info.perColorMaterials) {
			continue;
		}
		const ChunkMeshExt &meshExt = meshes[info.meshExtIdx];
		const voxel::Mesh *mesh = &meshExt.mesh->mesh[info.subMeshIdx];
		const voxel::VoxelVertex *vertices = mesh->getRawVertexData();
		const voxel::IndexType *indices = mesh->getRawIndexData();

		// Write per-color index arrays
		// First set up write pointers for each color
		core::DynamicArray<uint32_t *> colorWritePtrs;
		colorWritePtrs.resize(perColorIndices[mi].size());
		for (int ci = 0; ci < (int)perColorIndices[mi].size(); ++ci) {
			colorWritePtrs[ci] = (uint32_t *)(buffer + perColorIndices[mi][ci].bufferOffset);
		}
		// Build a lookup from colorIdx -> index in perColorIndices[mi]
		int colorToSlot[palette::PaletteMaxColors];
		core_memset(colorToSlot, -1, sizeof(colorToSlot));
		for (int ci = 0; ci < (int)perColorIndices[mi].size(); ++ci) {
			colorToSlot[perColorIndices[mi][ci].colorIdx] = ci;
		}
		// Distribute triangles
		for (int t = 0; t < info.indexCount; t += 3) {
			uint8_t c = vertices[indices[t]].colorIndex;
			int slot = colorToSlot[c];
			uint32_t *ptr = colorWritePtrs[slot];
			ptr[0] = (uint32_t)indices[t];
			ptr[1] = (uint32_t)indices[t + 1];
			ptr[2] = (uint32_t)indices[t + 2];
			colorWritePtrs[slot] += 3;
		}
	}

	// Count total primitives (for perColorMaterials meshes, one per used color; otherwise 1)
	int totalPrimitives = 0;
	for (int mi = 0; mi < (int)meshInfos.size(); ++mi) {
		if (meshInfos[mi].perColorMaterials) {
			totalPrimitives += (int)perColorIndices[mi].size();
		} else {
			totalPrimitives += 1;
		}
	}

	// Build cgltf_data
	int texturedMeshCount = 0;
	for (const MeshInfo &info : meshInfos) {
		if (info.hasTexture)
			++texturedMeshCount;
	}

	// Count unique palettes for per-color material allocation
	// Each unique palette gets up to 256 materials
	struct PaletteMaterialInfo {
		int baseMaterialIdx; // index into gltfMaterials array
		int colorCount;
	};
	core::DynamicMap<uint64_t, PaletteMaterialInfo> paletteMaterialMap;
	int totalPerColorMaterials = 0;
	for (int mi = 0; mi < (int)meshInfos.size(); ++mi) {
		if (!meshInfos[mi].perColorMaterials) {
			continue;
		}
		const ChunkMeshExt &meshExt = meshes[meshInfos[mi].meshExtIdx];
		const scenegraph::SceneGraphNode &graphNode = sceneGraph.node(meshExt.nodeId);
		const palette::Palette &pal = graphNode.palette();
		uint64_t palHash = pal.hash();
		if (!paletteMaterialMap.hasKey(palHash)) {
			PaletteMaterialInfo pmi;
			pmi.baseMaterialIdx = totalPerColorMaterials;
			pmi.colorCount = pal.colorCount();
			paletteMaterialMap.put(palHash, pmi);
			totalPerColorMaterials += palette::PaletteMaxColors; // reserve slots for all 256 colors
		}
	}

	// Materials: per-color materials + one per non-perColorMaterials textured mesh
	int nonPerColorTexturedCount = 0;
	for (const MeshInfo &info : meshInfos) {
		if (info.hasTexture && !info.perColorMaterials) {
			++nonPerColorTexturedCount;
		}
	}
	int totalMaterialCount = totalPerColorMaterials + nonPerColorTexturedCount;

	// Base: each mesh gets position BV+acc, [color BV+acc], [texcoord BV+acc], index BV+acc
	// For perColorMaterials meshes, we still need the vertex BVs but replace the single index BV+acc
	// with N per-color index BV+accs. The original index BV is not needed for those meshes.
	// So: vertex BVs/accs stay the same, but index BVs/accs change.
	int vertexBVCount = (withNormals ? 2 : 1) * totalMeshes + (withColor ? totalMeshes : 0) + texturedMeshCount;
	int indexBVCount = 0;
	for (int mi = 0; mi < (int)meshInfos.size(); ++mi) {
		if (meshInfos[mi].perColorMaterials) {
			indexBVCount += (int)perColorIndices[mi].size();
		} else {
			indexBVCount += 1;
		}
	}
	totalBufferViews = vertexBVCount + indexBVCount;
	totalAccessors = vertexBVCount + indexBVCount;

	cgltf_buffer gltfBuffer;
	core_memset(&gltfBuffer, 0, sizeof(gltfBuffer));
	gltfBuffer.size = bufferSize;
	gltfBuffer.data = buffer;

	// Allocate arrays
	cgltf_buffer_view *bufferViews = (cgltf_buffer_view *)core_malloc(totalBufferViews * sizeof(cgltf_buffer_view));
	core_memset(bufferViews, 0, totalBufferViews * sizeof(cgltf_buffer_view));
	cgltf_accessor *accessors = (cgltf_accessor *)core_malloc(totalAccessors * sizeof(cgltf_accessor));
	core_memset(accessors, 0, totalAccessors * sizeof(cgltf_accessor));
	cgltf_mesh *gltfMeshes = (cgltf_mesh *)core_malloc(totalMeshes * sizeof(cgltf_mesh));
	core_memset(gltfMeshes, 0, totalMeshes * sizeof(cgltf_mesh));
	cgltf_primitive *primitives = (cgltf_primitive *)core_malloc(totalPrimitives * sizeof(cgltf_primitive));
	core_memset(primitives, 0, totalPrimitives * sizeof(cgltf_primitive));
	int maxAttrsPerPrimitive = 4; // POSITION, COLOR_0, TEXCOORD_0, NORMAL
	cgltf_attribute *attributes =
		(cgltf_attribute *)core_malloc(totalPrimitives * maxAttrsPerPrimitive * sizeof(cgltf_attribute));
	core_memset(attributes, 0, totalPrimitives * maxAttrsPerPrimitive * sizeof(cgltf_attribute));

	// Build hierarchy: find group nodes that need to be created as GLTF nodes
	// Map scene graph node ID -> GLTF node index for mesh nodes
	core::DynamicMap<int, int> sgNodeToGltfIdx;
	for (int mi = 0; mi < (int)meshInfos.size(); ++mi) {
		sgNodeToGltfIdx.put(meshes[meshInfos[mi].meshExtIdx].nodeId, mi);
	}

	// Include cameras, points and empty groups as well as mesh ancestors.
	core::DynamicArray<int> groupNodeIds;
	core::DynamicMap<int, int> groupSgNodeToGltfIdx;
	for (auto iter = sceneGraph.beginAll(); iter != sceneGraph.end(); ++iter) {
		const scenegraph::SceneGraphNode &node = *iter;
		if (node.isRootNode() || sgNodeToGltfIdx.hasKey(node.id())) {
			continue;
		}
		groupNodeIds.push_back(node.id());
		groupSgNodeToGltfIdx.put(node.id(), totalMeshes + (int)groupNodeIds.size() - 1);
	}

	const int totalNodes = totalMeshes + (int)groupNodeIds.size();
	// Reserve extra nodes for a legacy scene sun and an optional export scale parent.
	const size_t maxNodes = totalNodes + 1 + (scaleScene ? 1 : 0);
	cgltf_node *nodes = (cgltf_node *)core_malloc(maxNodes * sizeof(cgltf_node));
	core_memset(nodes, 0, maxNodes * sizeof(cgltf_node));
	// Allocate children pointer arrays - worst case each node could have totalNodes children
	cgltf_node ***childrenArrays = (cgltf_node ***)core_malloc(totalNodes * sizeof(cgltf_node **));
	core_memset(childrenArrays, 0, totalNodes * sizeof(cgltf_node **));

	// Texture/material/image arrays for textured meshes
	cgltf_image *gltfImages = nullptr;
	cgltf_texture *gltfTextures = nullptr;
	cgltf_material *gltfMaterials = nullptr;
	cgltf_sampler *gltfTextureSampler = nullptr;
	// Up to 3 textures per non-perColor mesh: base color, metallic-roughness, emissive
	// Plus 1 palette texture per unique palette for perColor meshes
	const int maxTexturesPerMesh = withMaterials ? 3 : 1;
	const int maxImageCount = nonPerColorTexturedCount * maxTexturesPerMesh + (int)paletteMaterialMap.size();
	if (totalMaterialCount > 0 || nonPerColorTexturedCount > 0) {
		gltfImages = (cgltf_image *)core_malloc(maxImageCount * sizeof(cgltf_image));
		core_memset(gltfImages, 0, maxImageCount * sizeof(cgltf_image));
		gltfTextures = (cgltf_texture *)core_malloc(maxImageCount * sizeof(cgltf_texture));
		core_memset(gltfTextures, 0, maxImageCount * sizeof(cgltf_texture));
		gltfMaterials = (cgltf_material *)core_malloc(totalMaterialCount * sizeof(cgltf_material));
		core_memset(gltfMaterials, 0, totalMaterialCount * sizeof(cgltf_material));
		gltfTextureSampler = (cgltf_sampler *)core_malloc(sizeof(cgltf_sampler));
		core_memset(gltfTextureSampler, 0, sizeof(cgltf_sampler));
		gltfTextureSampler->mag_filter = cgltf_filter_type_nearest;
		gltfTextureSampler->min_filter = cgltf_filter_type_nearest;
		gltfTextureSampler->wrap_s = cgltf_wrap_mode_repeat;
		gltfTextureSampler->wrap_t = cgltf_wrap_mode_repeat;
	}

	// Extension payloads are injected into the JSON after cgltf_write (cgltf does not emit unknown extensions)
	core::DynamicArray<core::String> materialExtJson;
	if (totalMaterialCount > 0) {
		materialExtJson.resize(totalMaterialCount);
	}
	core::DynamicArray<core::String> nodeExtJson;
	if (totalNodes > 0) {
		nodeExtJson.resize(totalNodes);
	}
	core::String sceneExtJson;

	// Set up per-color materials for each unique palette
	int imgIdx = 0;
	core::DynamicMap<uint64_t, int> paletteTextureIdx; // palHash -> texture index in gltfTextures
	for (auto iter = paletteMaterialMap.begin(); iter != paletteMaterialMap.end(); ++iter) {
		uint64_t palHash = iter->key;
		const PaletteMaterialInfo &pmi = iter->value;

		// Find the palette for this hash
		const palette::Palette *pal = nullptr;
		for (int mi = 0; mi < (int)meshInfos.size(); ++mi) {
			if (!meshInfos[mi].perColorMaterials)
				continue;
			const ChunkMeshExt &meshExt = meshes[meshInfos[mi].meshExtIdx];
			const scenegraph::SceneGraphNode &graphNode = sceneGraph.node(meshExt.nodeId);
			const palette::Palette &p = graphNode.palette();
			if (p.hash() == palHash) {
				pal = &p;
				break;
			}
		}
		if (!pal)
			continue;

		// Create palette texture for this palette (shared by all its materials)
		color::RGBA colors[palette::PaletteMaxColors];
		for (int i = 0; i < palette::PaletteMaxColors; i++) {
			colors[i] = pal->color(i);
		}
		image::Image palImage("palette");
		palImage.loadRGBA((const uint8_t *)colors, palette::PaletteMaxColors, 1);
		const core::String dataUri = "data:image/png;base64," + palImage.pngBase64();
		gltfImages[imgIdx].uri = (char *)core_malloc(dataUri.size() + 1);
		core_memcpy(gltfImages[imgIdx].uri, dataUri.c_str(), dataUri.size() + 1);
		gltfTextures[imgIdx].image = &gltfImages[imgIdx];
		gltfTextures[imgIdx].sampler = gltfTextureSampler;
		paletteTextureIdx.put(palHash, imgIdx);
		int palTexIdx = imgIdx;
		++imgIdx;

		// Create one material per palette color
		const bool usePbrSG = core::getVar(cfg::VoxformatGLTF_KHR_materials_pbrSpecularGlossiness)->boolVal();
		const bool useKhrSpec = core::getVar(cfg::VoxformatGLTF_KHR_materials_specular)->boolVal();
		for (int c = 0; c < palette::PaletteMaxColors; ++c) {
			int matIdx = totalPerColorMaterials - palette::PaletteMaxColors * (int)paletteMaterialMap.size() +
						 pmi.baseMaterialIdx + c;
			// Simpler: baseMaterialIdx is already the offset
			matIdx = pmi.baseMaterialIdx + c;
			cgltf_material &mat = gltfMaterials[matIdx];
			const palette::Material &palMat = pal->material(c);
			const color::RGBA rgba = pal->color(c);
			const math::Vec4f fcolor = color::fromRGBA(rgba);

			mat.has_pbr_metallic_roughness = true;
			mat.pbr_metallic_roughness.base_color_texture.texture = &gltfTextures[palTexIdx];
			mat.pbr_metallic_roughness.base_color_factor[0] = 1.0f;
			mat.pbr_metallic_roughness.base_color_factor[1] = 1.0f;
			mat.pbr_metallic_roughness.base_color_factor[2] = 1.0f;
			mat.pbr_metallic_roughness.base_color_factor[3] = 1.0f;
			mat.pbr_metallic_roughness.metallic_factor = palMat.has(palette::MaterialProperty::MaterialMetal)
															 ? palMat.value(palette::MaterialProperty::MaterialMetal)
															 : 0.0f;
			mat.pbr_metallic_roughness.roughness_factor =
				palMat.has(palette::MaterialProperty::MaterialRoughness)
					? palMat.value(palette::MaterialProperty::MaterialRoughness)
					: 1.0f;

			mat.alpha_mode = (rgba.a < 255) ? cgltf_alpha_mode_blend : cgltf_alpha_mode_opaque;

			// Core emissiveFactor only (0..1). Do not also write emissive_strength - that would
			// multiply on reload and break round-trips for emit < 1.
			if (palMat.has(palette::MaterialProperty::MaterialEmit)) {
				const float emit = palMat.value(palette::MaterialProperty::MaterialEmit);
				mat.emissive_factor[0] = emit;
				mat.emissive_factor[1] = emit;
				mat.emissive_factor[2] = emit;
			}

			// KHR_materials_ior
			if (palMat.has(palette::MaterialProperty::MaterialIndexOfRefraction)) {
				mat.has_ior = true;
				mat.ior.ior = palMat.value(palette::MaterialProperty::MaterialIndexOfRefraction);
			}

			// KHR_materials_specular (preferred over deprecated pbrSpecularGlossiness)
			if (palMat.has(palette::MaterialProperty::MaterialSpecular) && useKhrSpec) {
				const float spec = palMat.value(palette::MaterialProperty::MaterialSpecular);
				mat.has_specular = true;
				mat.specular.specular_factor = spec;
				mat.specular.specular_color_factor[0] = 1.0f;
				mat.specular.specular_color_factor[1] = 1.0f;
				mat.specular.specular_color_factor[2] = 1.0f;
			} else if (palMat.has(palette::MaterialProperty::MaterialSpecular) && usePbrSG) {
				const float spec = palMat.value(palette::MaterialProperty::MaterialSpecular);
				mat.has_pbr_specular_glossiness = true;
				mat.pbr_specular_glossiness.diffuse_factor[0] = 1.0f;
				mat.pbr_specular_glossiness.diffuse_factor[1] = 1.0f;
				mat.pbr_specular_glossiness.diffuse_factor[2] = 1.0f;
				mat.pbr_specular_glossiness.diffuse_factor[3] = 1.0f;
				mat.pbr_specular_glossiness.specular_factor[0] = spec;
				mat.pbr_specular_glossiness.specular_factor[1] = spec;
				mat.pbr_specular_glossiness.specular_factor[2] = spec;
				const float roughness = palMat.has(palette::MaterialProperty::MaterialRoughness)
											? palMat.value(palette::MaterialProperty::MaterialRoughness)
											: 1.0f;
				mat.pbr_specular_glossiness.glossiness_factor = 1.0f - roughness;
			}

			// KHR_materials_volume: attenuationDistance = 1 / attenuation
			if (palMat.has(palette::MaterialProperty::MaterialAttenuation)) {
				const float atten = palMat.value(palette::MaterialProperty::MaterialAttenuation);
				mat.has_volume = true;
				mat.volume.thickness_factor = 1.0f;
				mat.volume.attenuation_distance = 1.0f / atten;
				mat.volume.attenuation_color[0] = fcolor.r;
				mat.volume.attenuation_color[1] = fcolor.g;
				mat.volume.attenuation_color[2] = fcolor.b;
			}

			materialExtJson[matIdx] = materialToVengiExtensionJson(palMat);
		}
	}

	int bvIdx = 0, accIdx = 0, primIdx = 0;
	int texIdx = totalPerColorMaterials; // non-perColor materials start after per-color ones
	for (int mi = 0; mi < (int)meshInfos.size(); ++mi) {
		const MeshInfo &info = meshInfos[mi];
		const int stride = info.floatsPerVertex;
		const int strideBytes = stride * (int)sizeof(float);

		// Position buffer view (interleaved, stride = floatsPerVertex * 4)
		bufferViews[bvIdx].buffer = &gltfBuffer;
		bufferViews[bvIdx].offset = info.vertexOffset;
		bufferViews[bvIdx].size = info.vertexSize;
		bufferViews[bvIdx].stride = strideBytes;
		bufferViews[bvIdx].type = cgltf_buffer_view_type_vertices;

		// Position accessor
		accessors[accIdx].buffer_view = &bufferViews[bvIdx];
		accessors[accIdx].component_type = cgltf_component_type_r_32f;
		accessors[accIdx].type = cgltf_type_vec3;
		accessors[accIdx].count = info.vertexCount;
		accessors[accIdx].has_min = true;
		accessors[accIdx].has_max = true;
		float *vBuf = (float *)(buffer + info.vertexOffset);
		accessors[accIdx].min[0] = accessors[accIdx].min[1] = accessors[accIdx].min[2] = FLT_MAX;
		accessors[accIdx].max[0] = accessors[accIdx].max[1] = accessors[accIdx].max[2] = -FLT_MAX;
		for (int j = 0; j < info.vertexCount; ++j) {
			for (int k = 0; k < 3; ++k) {
				float v = vBuf[j * stride + k];
				if (v < accessors[accIdx].min[k])
					accessors[accIdx].min[k] = v;
				if (v > accessors[accIdx].max[k])
					accessors[accIdx].max[k] = v;
			}
		}
		int posAccIdx = accIdx;
		++bvIdx;
		++accIdx;

		// Color buffer view + accessor (if withColor)
		int colAccIdx = -1;
		if (withColor) {
			bufferViews[bvIdx].buffer = &gltfBuffer;
			bufferViews[bvIdx].offset = info.vertexOffset;
			bufferViews[bvIdx].size = info.vertexSize;
			bufferViews[bvIdx].stride = strideBytes;
			bufferViews[bvIdx].type = cgltf_buffer_view_type_vertices;

			// Color accessor
			accessors[accIdx].buffer_view = &bufferViews[bvIdx];
			accessors[accIdx].component_type = cgltf_component_type_r_32f;
			accessors[accIdx].type = cgltf_type_vec4;
			accessors[accIdx].count = info.vertexCount;
			accessors[accIdx].offset = 3 * sizeof(float);
			/* stride is defined on buffer view */
			colAccIdx = accIdx;
			++bvIdx;
			++accIdx;
		}

		// Texcoord buffer view + accessor (if textured)
		int uvAccIdx = -1;
		if (info.hasTexture) {
			bufferViews[bvIdx].buffer = &gltfBuffer;
			bufferViews[bvIdx].offset = info.vertexOffset;
			bufferViews[bvIdx].size = info.vertexSize;
			bufferViews[bvIdx].stride = strideBytes;
			bufferViews[bvIdx].type = cgltf_buffer_view_type_vertices;

			accessors[accIdx].buffer_view = &bufferViews[bvIdx];
			accessors[accIdx].component_type = cgltf_component_type_r_32f;
			accessors[accIdx].type = cgltf_type_vec2;
			accessors[accIdx].count = info.vertexCount;
			accessors[accIdx].offset = (3 + (withColor ? 4 : 0)) * sizeof(float);
			/* stride is defined on buffer view */
			uvAccIdx = accIdx;
			++bvIdx;
			++accIdx;
		}

		int normalAccIdx = -1;
		if (withNormals) {
			bufferViews[bvIdx].buffer = &gltfBuffer;
			bufferViews[bvIdx].offset = info.vertexOffset;
			bufferViews[bvIdx].size = info.vertexSize;
			bufferViews[bvIdx].stride = strideBytes;
			bufferViews[bvIdx].type = cgltf_buffer_view_type_vertices;
			accessors[accIdx].buffer_view = &bufferViews[bvIdx];
			accessors[accIdx].component_type = cgltf_component_type_r_32f;
			accessors[accIdx].type = cgltf_type_vec3;
			accessors[accIdx].count = info.vertexCount;
			accessors[accIdx].offset = (stride - 3) * sizeof(float);
			normalAccIdx = accIdx++;
			++bvIdx;
		}

		// Index buffer view(s) and accessor(s)
		int firstPrimIdx = primIdx;
		if (info.perColorMaterials) {
			// Per-color index buffers - one primitive per used color
			const ChunkMeshExt &meshExt = meshes[info.meshExtIdx];
			const scenegraph::SceneGraphNode &graphNode = sceneGraph.node(meshExt.nodeId);
			const palette::Palette &pal = graphNode.palette();
			uint64_t palHash = pal.hash();
			PaletteMaterialInfo pmi;
			if (!paletteMaterialMap.get(palHash, pmi)) {
				Log::error("Missing palette material info for hash %llu", (unsigned long long)palHash);
				return false;
			}

			for (int ci = 0; ci < (int)perColorIndices[mi].size(); ++ci) {
				const PerColorIndexInfo &pci = perColorIndices[mi][ci];
				bufferViews[bvIdx].buffer = &gltfBuffer;
				bufferViews[bvIdx].offset = pci.bufferOffset;
				bufferViews[bvIdx].size = pci.indexCount * sizeof(uint32_t);
				bufferViews[bvIdx].type = cgltf_buffer_view_type_indices;

				accessors[accIdx].buffer_view = &bufferViews[bvIdx];
				accessors[accIdx].component_type = cgltf_component_type_r_32u;
				accessors[accIdx].type = cgltf_type_scalar;
				accessors[accIdx].count = pci.indexCount;

				int attrBase = primIdx * maxAttrsPerPrimitive;
				attributes[attrBase + 0].name = (char *)"POSITION";
				attributes[attrBase + 0].type = cgltf_attribute_type_position;
				attributes[attrBase + 0].data = &accessors[posAccIdx];
				int attrCount = 1;
				if (normalAccIdx >= 0) {
					attributes[attrBase + attrCount].name = (char *)"NORMAL";
					attributes[attrBase + attrCount].type = cgltf_attribute_type_normal;
					attributes[attrBase + attrCount].data = &accessors[normalAccIdx];
					++attrCount;
				}
				if (withColor && colAccIdx >= 0) {
					attributes[attrBase + attrCount].name = (char *)"COLOR_0";
					attributes[attrBase + attrCount].type = cgltf_attribute_type_color;
					attributes[attrBase + attrCount].data = &accessors[colAccIdx];
					++attrCount;
				}
				if (uvAccIdx >= 0) {
					attributes[attrBase + attrCount].name = (char *)"TEXCOORD_0";
					attributes[attrBase + attrCount].type = cgltf_attribute_type_texcoord;
					attributes[attrBase + attrCount].data = &accessors[uvAccIdx];
					++attrCount;
				}

				primitives[primIdx].type = cgltf_primitive_type_triangles;
				primitives[primIdx].indices = &accessors[accIdx];
				primitives[primIdx].attributes = &attributes[attrBase];
				primitives[primIdx].attributes_count = attrCount;
				primitives[primIdx].material = &gltfMaterials[pmi.baseMaterialIdx + pci.colorIdx];
				++primIdx;
				++bvIdx;
				++accIdx;
			}
		} else {
			// Single index buffer for the whole mesh
			bufferViews[bvIdx].buffer = &gltfBuffer;
			bufferViews[bvIdx].offset = info.indexOffset;
			bufferViews[bvIdx].size = info.indexSize;
			bufferViews[bvIdx].type = cgltf_buffer_view_type_indices;

			accessors[accIdx].buffer_view = &bufferViews[bvIdx];
			accessors[accIdx].component_type = cgltf_component_type_r_32u;
			accessors[accIdx].type = cgltf_type_scalar;
			accessors[accIdx].count = info.indexCount;
			int idxAccIdx = accIdx;
			++bvIdx;
			++accIdx;

			int attrBase = primIdx * maxAttrsPerPrimitive;
			attributes[attrBase + 0].name = (char *)"POSITION";
			attributes[attrBase + 0].type = cgltf_attribute_type_position;
			attributes[attrBase + 0].data = &accessors[posAccIdx];
			int attrCount = 1;
			if (normalAccIdx >= 0) {
				attributes[attrBase + attrCount].name = (char *)"NORMAL";
				attributes[attrBase + attrCount].type = cgltf_attribute_type_normal;
				attributes[attrBase + attrCount].data = &accessors[normalAccIdx];
				++attrCount;
			}
			if (withColor && colAccIdx >= 0) {
				attributes[attrBase + attrCount].name = (char *)"COLOR_0";
				attributes[attrBase + attrCount].type = cgltf_attribute_type_color;
				attributes[attrBase + attrCount].data = &accessors[colAccIdx];
				++attrCount;
			}
			if (info.hasTexture && uvAccIdx >= 0) {
				attributes[attrBase + attrCount].name = (char *)"TEXCOORD_0";
				attributes[attrBase + attrCount].type = cgltf_attribute_type_texcoord;
				attributes[attrBase + attrCount].data = &accessors[uvAccIdx];
				++attrCount;
			}

			primitives[primIdx].type = cgltf_primitive_type_triangles;
			primitives[primIdx].indices = &accessors[idxAccIdx];
			primitives[primIdx].attributes = &attributes[attrBase];
			primitives[primIdx].attributes_count = attrCount;

			// Set up image/texture/material for non-perColor meshes
			if (info.hasTexture) {
				const ChunkMeshExt &meshExt = meshes[info.meshExtIdx];
				if (info.useGreedyTexture && meshExt.texture) {
					io::BufferedReadWriteStream pngStream;
					image::writePNG(meshExt.texture, pngStream);
					pngStream.seek(0);
					const core::String b64 = io::Base64::encode(pngStream);
					const core::String dataUri = "data:image/png;base64," + b64;
					gltfImages[imgIdx].uri = (char *)core_malloc(dataUri.size() + 1);
					core_memcpy(gltfImages[imgIdx].uri, dataUri.c_str(), dataUri.size() + 1);
				} else {
					const scenegraph::SceneGraphNode &graphNode = sceneGraph.node(meshExt.nodeId);
					const palette::Palette &pal = graphNode.palette();
					color::RGBA colors[palette::PaletteMaxColors];
					for (int i = 0; i < palette::PaletteMaxColors; i++) {
						colors[i] = pal.color(i);
					}
					image::Image palImage("palette");
					palImage.loadRGBA((const uint8_t *)colors, palette::PaletteMaxColors, 1);
					const core::String dataUri = "data:image/png;base64," + palImage.pngBase64();
					gltfImages[imgIdx].uri = (char *)core_malloc(dataUri.size() + 1);
					core_memcpy(gltfImages[imgIdx].uri, dataUri.c_str(), dataUri.size() + 1);
				}
				gltfTextures[imgIdx].image = &gltfImages[imgIdx];
				gltfTextures[imgIdx].sampler = gltfTextureSampler;
				int baseColorTexIdx = imgIdx;
				++imgIdx;

				gltfMaterials[texIdx].has_pbr_metallic_roughness = true;
				gltfMaterials[texIdx].pbr_metallic_roughness.base_color_texture.texture =
					&gltfTextures[baseColorTexIdx];
				gltfMaterials[texIdx].pbr_metallic_roughness.base_color_factor[0] = 1.0f;
				gltfMaterials[texIdx].pbr_metallic_roughness.base_color_factor[1] = 1.0f;
				gltfMaterials[texIdx].pbr_metallic_roughness.base_color_factor[2] = 1.0f;
				gltfMaterials[texIdx].pbr_metallic_roughness.base_color_factor[3] = 1.0f;
				gltfMaterials[texIdx].pbr_metallic_roughness.roughness_factor = 1.0f;
				gltfMaterials[texIdx].pbr_metallic_roughness.metallic_factor = 1.0f;

				if (withMaterials && !info.useGreedyTexture) {
					const scenegraph::SceneGraphNode &gn = sceneGraph.node(meshExt.nodeId);
					const palette::Palette &pal = gn.palette();
					// MR texture
					uint8_t mrPixels[palette::PaletteMaxColors * 4];
					bool hasMR = false;
					for (int i = 0; i < palette::PaletteMaxColors; i++) {
						const palette::Material &m = pal.material(i);
						float r = m.has(palette::MaterialProperty::MaterialRoughness)
									  ? m.value(palette::MaterialProperty::MaterialRoughness)
									  : 1.0f;
						float met = m.has(palette::MaterialProperty::MaterialMetal)
										? m.value(palette::MaterialProperty::MaterialMetal)
										: 0.0f;
						if (r < 1.0f || met > 0.0f)
							hasMR = true;
						mrPixels[i * 4 + 0] = 0;
						mrPixels[i * 4 + 1] = (uint8_t)(r * 255.0f);
						mrPixels[i * 4 + 2] = (uint8_t)(met * 255.0f);
						mrPixels[i * 4 + 3] = 255;
					}
					if (hasMR) {
						image::Image mrImage("metallic_roughness");
						mrImage.loadRGBA(mrPixels, palette::PaletteMaxColors, 1);
						const core::String mrUri = "data:image/png;base64," + mrImage.pngBase64();
						gltfImages[imgIdx].uri = (char *)core_malloc(mrUri.size() + 1);
						core_memcpy(gltfImages[imgIdx].uri, mrUri.c_str(), mrUri.size() + 1);
						gltfTextures[imgIdx].image = &gltfImages[imgIdx];
						gltfTextures[imgIdx].sampler = gltfTextureSampler;
						gltfMaterials[texIdx].pbr_metallic_roughness.metallic_roughness_texture.texture =
							&gltfTextures[imgIdx];
						++imgIdx;
					}
					// Emissive texture
					uint8_t emPixels[palette::PaletteMaxColors * 4];
					bool hasEmit = false;
					for (int i = 0; i < palette::PaletteMaxColors; i++) {
						const palette::Material &m = pal.material(i);
						float emit = m.has(palette::MaterialProperty::MaterialEmit)
										 ? m.value(palette::MaterialProperty::MaterialEmit)
										 : 0.0f;
						if (emit > 0.0f)
							hasEmit = true;
						const color::RGBA c = pal.color(i);
						emPixels[i * 4 + 0] = (uint8_t)((float)c.r * emit);
						emPixels[i * 4 + 1] = (uint8_t)((float)c.g * emit);
						emPixels[i * 4 + 2] = (uint8_t)((float)c.b * emit);
						emPixels[i * 4 + 3] = 255;
					}
					if (hasEmit) {
						image::Image emImage("emissive");
						emImage.loadRGBA(emPixels, palette::PaletteMaxColors, 1);
						const core::String emUri = "data:image/png;base64," + emImage.pngBase64();
						gltfImages[imgIdx].uri = (char *)core_malloc(emUri.size() + 1);
						core_memcpy(gltfImages[imgIdx].uri, emUri.c_str(), emUri.size() + 1);
						gltfTextures[imgIdx].image = &gltfImages[imgIdx];
						gltfTextures[imgIdx].sampler = gltfTextureSampler;
						gltfMaterials[texIdx].emissive_texture.texture = &gltfTextures[imgIdx];
						gltfMaterials[texIdx].emissive_factor[0] = 1.0f;
						gltfMaterials[texIdx].emissive_factor[1] = 1.0f;
						gltfMaterials[texIdx].emissive_factor[2] = 1.0f;
						++imgIdx;
					}
				}
				primitives[primIdx].material = &gltfMaterials[texIdx];
				++texIdx;
			}
			++primIdx;
		}

		// Mesh
		gltfMeshes[mi].primitives = &primitives[firstPrimIdx];
		gltfMeshes[mi].primitives_count = primIdx - firstPrimIdx;

		// Node
		nodes[mi].mesh = &gltfMeshes[mi];
		nodes[mi].name = (char *)meshes[info.meshExtIdx].name.c_str();
		{
			const scenegraph::SceneGraphNode &graphNode = sceneGraph.node(meshes[info.meshExtIdx].nodeId);
			setGltfNodeTRS(nodes[mi], graphNode.transform(0));
			if (!graphNode.properties().empty()) {
				nodeExtJson[mi] = propertiesToVengiExtensionJson(graphNode.properties());
			}
		}
	}

	core::Buffer<cgltf_camera> cameras(totalNodes);
	core::Buffer<cgltf_light> lights(totalNodes + 1);
	int cameraCount = 0;
	int lightCount = 0;
	bool exportedSceneSun = false;

	// Set up group nodes
	for (int gi = 0; gi < (int)groupNodeIds.size(); ++gi) {
		int gltfIdx = totalMeshes + gi;
		const scenegraph::SceneGraphNode &sgNode = sceneGraph.node(groupNodeIds[gi]);
		nodes[gltfIdx].name = (char *)sgNode.name().c_str();
		setGltfNodeTRS(nodes[gltfIdx], sgNode.transform(0));
		if (!sgNode.properties().empty()) {
			nodeExtJson[gltfIdx] = propertiesToVengiExtensionJson(sgNode.properties());
		}
		if (sgNode.type() == scenegraph::SceneGraphNodeType::Point) {
			json::Json props = sgNode.properties().empty() ? json::Json::object() :
															 json::Json::parse(nodeExtJson[gltfIdx]);
			props.set(PropGltfPoint, "true");
			nodeExtJson[gltfIdx] = props.dump();
		} else if (sgNode.type() == scenegraph::SceneGraphNodeType::Camera) {
			saveCamera(scenegraph::toCameraNode(sgNode), cameras[cameraCount]);
			nodes[gltfIdx].camera = &cameras[cameraCount++];
		}
		if (sgNode.isLightNode()) {
			const auto &light = scenegraph::toLightNode(sgNode);
			cgltf_light &gltfLight = lights[lightCount++];
			saveGltfLight(light, gltfLight);
			gltfLight.range *= lightDistanceScale;
			if (!sceneGraph.visibleForFrame(light, 0)) {
				json::Json props = nodeExtJson[gltfIdx].empty() ? json::Json::object() : json::Json::parse(nodeExtJson[gltfIdx]);
				props.set(PropGltfLightHidden, "true");
				props.set(scenegraph::SceneGraphNodeLight::IntensityProperty, core::string::toString(light.intensity()));
				nodeExtJson[gltfIdx] = props.dump();
				gltfLight.intensity = 0.0f;
			}
			nodes[gltfIdx].light = &gltfLight;
			exportedSceneSun |= light.lightType() == scenegraph::LightType::Directional;
		} else if (sgNode.property(PropGltfDirectionalLight) == "true") {
			const bool mainSun = sgNode.property(PropGltfSceneSun) == "true";
			setSunLight(lights[lightCount], mainSun && hasSceneSun(sceneGraph.root()) ? sceneGraph.root() : sgNode);
			nodes[gltfIdx].light = &lights[lightCount++];
			if (mainSun && hasSceneSun(sceneGraph.root())) {
				exportedSceneSun = true;
				// Root sun angles are world directions. Undo the exported parent transform,
				// including nonuniform scale, before constructing the light's local rotation.
				math::Mat4f parentMatrix(1.0f);
				int parent = sceneGraph.parentId(sgNode);
				while (parent > 0) {
					parentMatrix = sceneGraph.node(parent).transform(0).localMatrix() * parentMatrix;
					parent = sceneGraph.parentId(sceneGraph.node(parent));
				}
				if (math::abs(math::determinant(math::Mat3f(parentMatrix))) > 0.000001f) {
					math::Vec3f localDirection = math::inverse(math::Mat3f(parentMatrix)) * sunDirection(sceneGraph.root());
					if (sgNode.transform(0).localScale().z < 0.0f) {
						localDirection = -localDirection;
					}
					const math::Vec3f currentDirection = math::normalize(
						math::Mat3f(parentMatrix) * math::Vec3f(sgNode.transform(0).localMatrix()[2]));
					const bool directionChanged = math::dot(currentDirection, sunDirection(sceneGraph.root())) < 0.999999f;
					const float directionLength = math::length(localDirection);
					if (directionChanged && std::isfinite(directionLength) && directionLength > 0.000001f) {
						const math::Quatf rotation = math::rotation(math::Vec3f(0.0f, 0.0f, 1.0f), localDirection / directionLength);
						nodes[gltfIdx].has_rotation = true;
						core_memcpy(nodes[gltfIdx].rotation, math::value_ptr(rotation), sizeof(nodes[gltfIdx].rotation));
					}
				}
			}
		}
	}

	// Build children arrays
	// Count children per GLTF node by walking the scene graph's child lists
	core::DynamicArray<int> childCounts;
	childCounts.resize(totalNodes);

	// Helper to get the GLTF index for a scene graph node ID (-1 if not mapped)
	auto getGltfIdx = [&sgNodeToGltfIdx, &groupSgNodeToGltfIdx](int sgId) -> int {
		auto iter = sgNodeToGltfIdx.find(sgId);
		if (iter != sgNodeToGltfIdx.end()) {
			return iter->second;
		}
		auto giter = groupSgNodeToGltfIdx.find(sgId);
		if (giter != groupSgNodeToGltfIdx.end()) {
			return giter->second;
		}
		return -1;
	};

	// Count root-level nodes and children per parent
	int rootChildCount = 0;
	for (int ni = 0; ni < totalNodes; ++ni) {
		int sgNodeId;
		if (ni < totalMeshes) {
			sgNodeId = meshes[meshInfos[ni].meshExtIdx].nodeId;
		} else {
			sgNodeId = groupNodeIds[ni - totalMeshes];
		}
		int parentSgId = sceneGraph.parentId(sceneGraph.node(sgNodeId));
		int parentGltfIdx = (parentSgId == 0) ? -1 : getGltfIdx(parentSgId);
		if (parentGltfIdx >= 0) {
			++childCounts[parentGltfIdx];
		} else {
			++rootChildCount;
		}
	}

	// Allocate children arrays
	for (int ni = 0; ni < totalNodes; ++ni) {
		if (childCounts[ni] > 0) {
			childrenArrays[ni] = (cgltf_node **)core_malloc(childCounts[ni] * sizeof(cgltf_node *));
			nodes[ni].children = childrenArrays[ni];
		}
	}
	cgltf_node **sceneNodes = (cgltf_node **)core_malloc((rootChildCount + 1) * sizeof(cgltf_node *));

	// Assign children in scene graph order by walking each parent's children list
	// First, handle root's children
	int rootIdx = 0;
	const scenegraph::SceneGraphNode &rootNode = sceneGraph.node(0);
	for (const core::UUID &childUUID : rootNode.children()) {
		const scenegraph::SceneGraphNode *child = sceneGraph.findNodeByUUID(childUUID);
		if (child == nullptr) {
			continue;
		}
		int gltfIdx = getGltfIdx(child->id());
		if (gltfIdx >= 0) {
			sceneNodes[rootIdx++] = &nodes[gltfIdx];
		}
	}

	// Then handle each GLTF node's children
	for (int ni = 0; ni < totalNodes; ++ni) {
		int sgNodeId;
		if (ni < totalMeshes) {
			sgNodeId = meshes[meshInfos[ni].meshExtIdx].nodeId;
		} else {
			sgNodeId = groupNodeIds[ni - totalMeshes];
		}
		if (childCounts[ni] == 0) {
			continue;
		}
		const scenegraph::SceneGraphNode &sgNode = sceneGraph.node(sgNodeId);
		for (const core::UUID &childUUID : sgNode.children()) {
			const scenegraph::SceneGraphNode *child = sceneGraph.findNodeByUUID(childUUID);
			if (child == nullptr) {
				continue;
			}
			int childGltfIdx = getGltfIdx(child->id());
			if (childGltfIdx >= 0) {
				nodes[ni].children[nodes[ni].children_count++] = &nodes[childGltfIdx];
			}
		}
	}

	const bool createSceneSun = !exportedSceneSun && hasSceneSun(sceneGraph.root());
	if (createSceneSun) {
		cgltf_node &sun = nodes[totalNodes];
		sun.name = (char *)"Sun";
		math::Vec3f direction = sunDirection(sceneGraph.root());
		if (!std::isfinite(direction.x) || !std::isfinite(direction.y) || !std::isfinite(direction.z)) {
			direction = math::Vec3f(0.0f, 1.0f, 0.0f);
		}
		const math::Quatf orientation = math::rotation(math::Vec3f(0.0f, 0.0f, 1.0f), direction);
		sun.has_rotation = true;
		core_memcpy(sun.rotation, math::value_ptr(orientation), sizeof(sun.rotation));
		setSunLight(lights[lightCount], sceneGraph.root());
		sun.light = &lights[lightCount++];
		sceneNodes[rootIdx++] = &sun;
	}

	// Scene
	cgltf_scene gltfScene;
	core_memset(&gltfScene, 0, sizeof(gltfScene));
	gltfScene.nodes = sceneNodes;
	gltfScene.nodes_count = rootIdx;
	const int unscaledNodeCount = totalNodes + (createSceneSun ? 1 : 0);
	cgltf_node *scaledRoot = &nodes[unscaledNodeCount];
	if (scaleScene) {
		scaledRoot->name = (char *)"Scene Scale";
		scaledRoot->has_scale = true;
		core_memcpy(scaledRoot->scale, math::value_ptr(scale), sizeof(scaledRoot->scale));
		scaledRoot->children = sceneNodes;
		scaledRoot->children_count = rootIdx;
		gltfScene.nodes = &scaledRoot;
		gltfScene.nodes_count = 1;
	}
	gltfScene.name = (char *)sceneGraph.root().name().c_str();
	if (!sceneGraph.node(0).properties().empty()) {
		sceneExtJson = propertiesToVengiExtensionJson(sceneGraph.node(0).properties());
	}

	// Data
	cgltf_data gltfData;
	core_memset(&gltfData, 0, sizeof(gltfData));
	gltfData.asset.version = (char *)"2.0";
	gltfData.asset.generator = (char *)"vengi " PROJECT_VERSION;
	gltfData.meshes = gltfMeshes;
	gltfData.meshes_count = totalMeshes;
	gltfData.accessors = accessors;
	gltfData.accessors_count = totalAccessors;
	gltfData.buffer_views = bufferViews;
	gltfData.buffer_views_count = totalBufferViews;
	gltfData.buffers = &gltfBuffer;
	gltfData.buffers_count = 1;
	gltfData.cameras = cameras.data();
	gltfData.cameras_count = cameraCount;
	gltfData.lights = lights.data();
	gltfData.lights_count = lightCount;
	gltfData.nodes = nodes;
	gltfData.nodes_count = unscaledNodeCount + (scaleScene ? 1 : 0);
	gltfData.scenes = &gltfScene;
	gltfData.scenes_count = 1;
	gltfData.scene = &gltfScene;
	if (totalMaterialCount > 0 || nonPerColorTexturedCount > 0) {
		gltfData.images = gltfImages;
		gltfData.images_count = imgIdx;
		gltfData.textures = gltfTextures;
		gltfData.textures_count = imgIdx;
		gltfData.materials = gltfMaterials;
		gltfData.materials_count = totalMaterialCount;
		gltfData.samplers = gltfTextureSampler;
		gltfData.samplers_count = 1;
	}

	// Export animations
	const scenegraph::SceneGraphAnimationIds &animIds = sceneGraph.animations();
	// Count total keyframes across all animations and nodes (mesh + group)
	size_t totalAnimKeyframes = 0;
	for (const core::String &animName : animIds) {
		for (int ni = 0; ni < totalNodes; ++ni) {
			int sgNodeId;
			if (ni < totalMeshes) {
				sgNodeId = meshes[meshInfos[ni].meshExtIdx].nodeId;
			} else {
				sgNodeId = groupNodeIds[ni - totalMeshes];
			}
			if (!sceneGraph.hasNode(sgNodeId))
				continue;
			const scenegraph::SceneGraphNode &sgNode = sceneGraph.node(sgNodeId);
			if (!sgNode.allKeyFrames().hasKey(animName))
				continue;
			const scenegraph::SceneGraphKeyFrames &kfs = sgNode.keyFrames(animName);
			if (kfs.size() <= 1)
				continue;
			totalAnimKeyframes += kfs.size();
		}
	}

	// Animation data structures
	cgltf_animation *gltfAnimations = nullptr;
	cgltf_animation_sampler *gltfSamplers = nullptr;
	cgltf_animation_channel *gltfChannels = nullptr;
	cgltf_accessor *animAccessors = nullptr;
	cgltf_buffer_view *animBufferViews = nullptr;
	uint8_t *animBuffer = nullptr;
	size_t animBufferSize = 0;
	int animCount = 0;
	core::DynamicArray<core::String> uniqueAnims;

	if (totalAnimKeyframes > 0) {
		// Calculate animation buffer size: for each keyframe we need time(1f) + translation(3f) + rotation(4f) +
		// scale(3f) Per node per animation: N times + N translations + N rotations + N scales Buffer views: 4 per
		// animated node (time, T, R, S) Accessors: 4 per animated node Channels: 3 per animated node (T, R, S)
		// Samplers: 3 per animated node

		struct AnimNodeInfo {
			int gltfNodeIdx;
			int sgNodeId;
			core::String animName;
			int keyframeCount;
		};
		core::DynamicArray<AnimNodeInfo> animNodes;

		for (const core::String &animName : animIds) {
			for (int ni = 0; ni < totalNodes; ++ni) {
				int sgNodeId;
				if (ni < totalMeshes) {
					sgNodeId = meshes[meshInfos[ni].meshExtIdx].nodeId;
				} else {
					sgNodeId = groupNodeIds[ni - totalMeshes];
				}
				if (!sceneGraph.hasNode(sgNodeId))
					continue;
				const scenegraph::SceneGraphNode &sgNode = sceneGraph.node(sgNodeId);
				if (!sgNode.allKeyFrames().hasKey(animName))
					continue;
				const scenegraph::SceneGraphKeyFrames &kfs = sgNode.keyFrames(animName);
				if (kfs.size() <= 1)
					continue;
				AnimNodeInfo info;
				info.gltfNodeIdx = ni;
				info.sgNodeId = sgNodeId;
				info.animName = animName;
				info.keyframeCount = (int)kfs.size();
				animNodes.push_back(info);
			}
		}

		if (!animNodes.empty()) {
			// Calculate buffer size
			for (const AnimNodeInfo &ani : animNodes) {
				int n = ani.keyframeCount;
				animBufferSize += n * sizeof(float);	 // times
				animBufferSize += n * 3 * sizeof(float); // translations
				animBufferSize += n * 4 * sizeof(float); // rotations
				animBufferSize += n * 3 * sizeof(float); // scales
			}

			animBuffer = (uint8_t *)core_malloc(animBufferSize);
			int totalAnimBVs = (int)animNodes.size() * 4;
			int totalAnimAccs = (int)animNodes.size() * 4;
			int totalSamplers = (int)animNodes.size() * 3;
			int totalChannels = (int)animNodes.size() * 3;

			animBufferViews = (cgltf_buffer_view *)core_malloc(totalAnimBVs * sizeof(cgltf_buffer_view));
			core_memset(animBufferViews, 0, totalAnimBVs * sizeof(cgltf_buffer_view));
			animAccessors = (cgltf_accessor *)core_malloc(totalAnimAccs * sizeof(cgltf_accessor));
			core_memset(animAccessors, 0, totalAnimAccs * sizeof(cgltf_accessor));
			gltfSamplers = (cgltf_animation_sampler *)core_malloc(totalSamplers * sizeof(cgltf_animation_sampler));
			core_memset(gltfSamplers, 0, totalSamplers * sizeof(cgltf_animation_sampler));
			gltfChannels = (cgltf_animation_channel *)core_malloc(totalChannels * sizeof(cgltf_animation_channel));
			core_memset(gltfChannels, 0, totalChannels * sizeof(cgltf_animation_channel));

			// Count unique animations
			for (const AnimNodeInfo &ani : animNodes) {
				bool found = false;
				for (const core::String &s : uniqueAnims) {
					if (s == ani.animName) {
						found = true;
						break;
					}
				}
				if (!found)
					uniqueAnims.push_back(ani.animName);
			}
			animCount = (int)uniqueAnims.size();
			gltfAnimations = (cgltf_animation *)core_malloc(animCount * sizeof(cgltf_animation));
			core_memset(gltfAnimations, 0, animCount * sizeof(cgltf_animation));

			// We need a separate buffer for animation data
			cgltf_buffer animGltfBuffer;
			core_memset(&animGltfBuffer, 0, sizeof(animGltfBuffer));
			animGltfBuffer.size = animBufferSize;
			animGltfBuffer.data = animBuffer;

			size_t bufOffset = 0;
			int bvI = 0, accI = 0, sampI = 0, chanI = 0;

			for (int ai = 0; ai < animCount; ++ai) {
				const core::String &animName = uniqueAnims[ai];
				int firstSampler = sampI;
				int firstChannel = chanI;

				for (const AnimNodeInfo &ani : animNodes) {
					if (ani.animName != animName)
						continue;
					const scenegraph::SceneGraphNode &sgNode = sceneGraph.node(ani.sgNodeId);
					const scenegraph::SceneGraphKeyFrames &kfs = sgNode.keyFrames(animName);
					int n = (int)kfs.size();
					const cgltf_interpolation_type sampInterp = sceneGraphInterpolationToGltf(kfs);

					// Write time values
					size_t timeOffset = bufOffset;
					float *timePtr = (float *)(animBuffer + bufOffset);
					for (int k = 0; k < n; ++k) {
						timePtr[k] = (float)kfs[k].frameIdx / GLTF_FPS;
					}
					bufOffset += n * sizeof(float);

					// Write translations
					size_t transOffset = bufOffset;
					float *transPtr = (float *)(animBuffer + bufOffset);
					for (int k = 0; k < n; ++k) {
						const math::Vec3f &t = kfs[k].transform().localTranslation();
						transPtr[k * 3 + 0] = t.x;
						transPtr[k * 3 + 1] = t.y;
						transPtr[k * 3 + 2] = t.z;
					}
					bufOffset += n * 3 * sizeof(float);

					// Write rotations (xyzw)
					size_t rotOffset = bufOffset;
					float *rotPtr = (float *)(animBuffer + bufOffset);
					for (int k = 0; k < n; ++k) {
						const math::Quatf &r = kfs[k].transform().localOrientation();
						rotPtr[k * 4 + 0] = r.x;
						rotPtr[k * 4 + 1] = r.y;
						rotPtr[k * 4 + 2] = r.z;
						rotPtr[k * 4 + 3] = r.w;
					}
					bufOffset += n * 4 * sizeof(float);

					// Write scales
					size_t scaleOffset = bufOffset;
					float *scalePtr = (float *)(animBuffer + bufOffset);
					for (int k = 0; k < n; ++k) {
						const math::Vec3f &s = kfs[k].transform().localScale();
						scalePtr[k * 3 + 0] = s.x;
						scalePtr[k * 3 + 1] = s.y;
						scalePtr[k * 3 + 2] = s.z;
					}
					bufOffset += n * 3 * sizeof(float);

					// Buffer views: time, trans, rot, scale
					int timeBV = bvI;
					animBufferViews[bvI].buffer = &gltfBuffer; // will be fixed below
					animBufferViews[bvI].offset = timeOffset;
					animBufferViews[bvI].size = n * sizeof(float);
					++bvI;
					int transBV = bvI;
					animBufferViews[bvI].buffer = &gltfBuffer;
					animBufferViews[bvI].offset = transOffset;
					animBufferViews[bvI].size = n * 3 * sizeof(float);
					++bvI;
					int rotBV = bvI;
					animBufferViews[bvI].buffer = &gltfBuffer;
					animBufferViews[bvI].offset = rotOffset;
					animBufferViews[bvI].size = n * 4 * sizeof(float);
					++bvI;
					int scaleBV = bvI;
					animBufferViews[bvI].buffer = &gltfBuffer;
					animBufferViews[bvI].offset = scaleOffset;
					animBufferViews[bvI].size = n * 3 * sizeof(float);
					++bvI;

					// Accessors
					int timeAcc = accI;
					animAccessors[accI].buffer_view = &animBufferViews[timeBV];
					animAccessors[accI].component_type = cgltf_component_type_r_32f;
					animAccessors[accI].type = cgltf_type_scalar;
					animAccessors[accI].count = n;
					animAccessors[accI].has_min = true;
					animAccessors[accI].has_max = true;
					animAccessors[accI].min[0] = timePtr[0];
					animAccessors[accI].max[0] = timePtr[n - 1];
					++accI;
					int transAcc = accI;
					animAccessors[accI].buffer_view = &animBufferViews[transBV];
					animAccessors[accI].component_type = cgltf_component_type_r_32f;
					animAccessors[accI].type = cgltf_type_vec3;
					animAccessors[accI].count = n;
					++accI;
					int rotAcc = accI;
					animAccessors[accI].buffer_view = &animBufferViews[rotBV];
					animAccessors[accI].component_type = cgltf_component_type_r_32f;
					animAccessors[accI].type = cgltf_type_vec4;
					animAccessors[accI].count = n;
					++accI;
					int scaleAcc = accI;
					animAccessors[accI].buffer_view = &animBufferViews[scaleBV];
					animAccessors[accI].component_type = cgltf_component_type_r_32f;
					animAccessors[accI].type = cgltf_type_vec3;
					animAccessors[accI].count = n;
					++accI;

					// Samplers (T, R, S)
					gltfSamplers[sampI].input = &animAccessors[timeAcc];
					gltfSamplers[sampI].output = &animAccessors[transAcc];
					gltfSamplers[sampI].interpolation = sampInterp;
					int transSamp = sampI;
					++sampI;
					gltfSamplers[sampI].input = &animAccessors[timeAcc];
					gltfSamplers[sampI].output = &animAccessors[rotAcc];
					gltfSamplers[sampI].interpolation = sampInterp;
					int rotSamp = sampI;
					++sampI;
					gltfSamplers[sampI].input = &animAccessors[timeAcc];
					gltfSamplers[sampI].output = &animAccessors[scaleAcc];
					gltfSamplers[sampI].interpolation = sampInterp;
					int scaleSamp = sampI;
					++sampI;

					// Channels
					gltfChannels[chanI].sampler = &gltfSamplers[transSamp];
					gltfChannels[chanI].target_node = &nodes[ani.gltfNodeIdx];
					gltfChannels[chanI].target_path = cgltf_animation_path_type_translation;
					++chanI;
					gltfChannels[chanI].sampler = &gltfSamplers[rotSamp];
					gltfChannels[chanI].target_node = &nodes[ani.gltfNodeIdx];
					gltfChannels[chanI].target_path = cgltf_animation_path_type_rotation;
					++chanI;
					gltfChannels[chanI].sampler = &gltfSamplers[scaleSamp];
					gltfChannels[chanI].target_node = &nodes[ani.gltfNodeIdx];
					gltfChannels[chanI].target_path = cgltf_animation_path_type_scale;
					++chanI;
				}

				gltfAnimations[ai].name = (char *)animName.c_str();
				gltfAnimations[ai].samplers = &gltfSamplers[firstSampler];
				gltfAnimations[ai].samplers_count = sampI - firstSampler;
				gltfAnimations[ai].channels = &gltfChannels[firstChannel];
				gltfAnimations[ai].channels_count = chanI - firstChannel;
			}

			// Merge animation buffer into main buffer
			size_t newBufferSize = bufferSize + animBufferSize;
			uint8_t *newBuffer = (uint8_t *)core_malloc(newBufferSize);
			core_memcpy(newBuffer, buffer, bufferSize);
			core_memcpy(newBuffer + bufferSize, animBuffer, animBufferSize);
			core_free(buffer);
			core_free(animBuffer);
			buffer = newBuffer;
			animBuffer = nullptr;

			// Fix animation buffer view offsets (they're relative to animBuffer, need to add bufferSize)
			for (int i = 0; i < totalAnimBVs; ++i) {
				animBufferViews[i].offset += bufferSize;
				animBufferViews[i].buffer = &gltfBuffer;
			}
			bufferSize = newBufferSize;
			gltfBuffer.size = bufferSize;
			gltfBuffer.data = buffer;

			// Merge accessors and buffer views into gltfData
			int newTotalAccessors = totalAccessors + totalAnimAccs;
			int newTotalBVs = totalBufferViews + totalAnimBVs;
			cgltf_accessor *mergedAccessors = (cgltf_accessor *)core_malloc(newTotalAccessors * sizeof(cgltf_accessor));
			core_memcpy(mergedAccessors, accessors, totalAccessors * sizeof(cgltf_accessor));
			core_memcpy(mergedAccessors + totalAccessors, animAccessors, totalAnimAccs * sizeof(cgltf_accessor));
			cgltf_buffer_view *mergedBVs = (cgltf_buffer_view *)core_malloc(newTotalBVs * sizeof(cgltf_buffer_view));
			core_memcpy(mergedBVs, bufferViews, totalBufferViews * sizeof(cgltf_buffer_view));
			core_memcpy(mergedBVs + totalBufferViews, animBufferViews, totalAnimBVs * sizeof(cgltf_buffer_view));

			// Fix pointers: accessors point to buffer_views, need to update
			for (int i = 0; i < totalAccessors; ++i) {
				ptrdiff_t idx = mergedAccessors[i].buffer_view - bufferViews;
				mergedAccessors[i].buffer_view = &mergedBVs[idx];
			}
			for (int i = 0; i < totalAnimAccs; ++i) {
				ptrdiff_t idx = mergedAccessors[totalAccessors + i].buffer_view - animBufferViews;
				mergedAccessors[totalAccessors + i].buffer_view = &mergedBVs[totalBufferViews + idx];
			}
			// Fix primitive index accessor pointers
			for (int i = 0; i < totalPrimitives; ++i) {
				ptrdiff_t idx = primitives[i].indices - accessors;
				primitives[i].indices = &mergedAccessors[idx];
			}
			// Fix attribute accessor pointers
			for (int i = 0; i < totalPrimitives * maxAttrsPerPrimitive; ++i) {
				if (attributes[i].data == nullptr)
					continue;
				ptrdiff_t idx = attributes[i].data - accessors;
				attributes[i].data = &mergedAccessors[idx];
			}
			// Fix sampler input/output pointers
			for (int i = 0; i < totalSamplers; ++i) {
				ptrdiff_t inIdx = gltfSamplers[i].input - animAccessors;
				gltfSamplers[i].input = &mergedAccessors[totalAccessors + inIdx];
				ptrdiff_t outIdx = gltfSamplers[i].output - animAccessors;
				gltfSamplers[i].output = &mergedAccessors[totalAccessors + outIdx];
			}

			core_free(accessors);
			core_free(bufferViews);
			core_free(animAccessors);
			core_free(animBufferViews);
			accessors = mergedAccessors;
			bufferViews = mergedBVs;
			totalAccessors = newTotalAccessors;
			totalBufferViews = newTotalBVs;

			gltfData.accessors = accessors;
			gltfData.accessors_count = totalAccessors;
			gltfData.buffer_views = bufferViews;
			gltfData.buffer_views_count = totalBufferViews;
			gltfData.animations = gltfAnimations;
			gltfData.animations_count = animCount;
		}
	}

	// Determine file type
	const bool isGlb = core::string::extractExtension(filename) == "glb";
	cgltf_options writeOptions;
	core_memset(&writeOptions, 0, sizeof(writeOptions));

	const core::String binFilename =
		core::string::extractFilenameWithExtension(core::string::replaceExtension(filename, "bin"));

	if (isGlb) {
		writeOptions.type = cgltf_file_type_glb;
	} else {
		writeOptions.type = cgltf_file_type_gltf;
		gltfBuffer.uri = (char *)binFilename.c_str();
	}

	if (bufferSize == 0) {
		gltfData.buffers = nullptr;
		gltfData.buffers_count = 0;
	}

	// Get JSON size
	cgltf_size jsonSize = cgltf_write(&writeOptions, nullptr, 0, &gltfData);
	if (jsonSize == 0) {
		core_free(buffer);
		core_free(bufferViews);
		core_free(accessors);
		core_free(gltfMeshes);
		core_free(primitives);
		core_free(attributes);
		for (int i = 0; i < totalNodes; ++i) {
			core_free(childrenArrays[i]);
		}
		core_free(childrenArrays);
		core_free(nodes);
		core_free(sceneNodes);
		core_free(gltfAnimations);
		core_free(gltfSamplers);
		core_free(gltfChannels);
		core_free(gltfTextureSampler);
		Log::error("Failed to calculate gltf json size");
		return false;
	}

	char *jsonBuf = (char *)core_malloc(jsonSize);
	cgltf_write(&writeOptions, jsonBuf, jsonSize, &gltfData);
	const core::String jsonOut = injectVengiExtensions(jsonBuf, materialExtJson, nodeExtJson, sceneExtJson);
	core_free(jsonBuf);

	bool success = writeGltfBuffer(filename, archive, isGlb, jsonOut.c_str(), jsonOut.size() + 1, buffer, bufferSize);

	core_free(buffer);
	core_free(bufferViews);
	core_free(accessors);
	core_free(gltfMeshes);
	core_free(primitives);
	core_free(attributes);
	for (int i = 0; i < totalNodes; ++i) {
		core_free(childrenArrays[i]);
	}
	core_free(childrenArrays);
	core_free(nodes);
	core_free(sceneNodes);
	core_free(gltfAnimations);
	core_free(gltfSamplers);
	core_free(gltfChannels);
	if (gltfImages) {
		for (cgltf_size i = 0; i < gltfData.images_count; ++i) {
			core_free(gltfImages[i].uri);
		}
		core_free(gltfImages);
	}
	core_free(gltfTextures);
	core_free(gltfMaterials);
	core_free(gltfTextureSampler);

	if (!success) {
		Log::error("Failed to write gltf file %s", filename.c_str());
	}
	return success;
}

bool GLTFFormat::savePointCloud(const scenegraph::SceneGraph &sceneGraph, const PointCloud &pointCloud,
								const core::String &filename, const io::ArchivePtr &archive, const math::Vec3f &scale,
								bool withColor) const {
	if (pointCloud.empty()) {
		Log::error("Empty point cloud");
		return false;
	}

	const int vertexCount = (int)pointCloud.size();
	// position(3f) + color(4f) = 7 floats per vertex
	const size_t bufferSize = vertexCount * 7 * sizeof(float);
	uint8_t *buffer = (uint8_t *)core_malloc(bufferSize);
	float *vBuf = (float *)buffer;

	for (int i = 0; i < vertexCount; ++i) {
		const math::Vec3f pos = pointCloud[i].position * scale;
		vBuf[i * 7 + 0] = pos.x;
		vBuf[i * 7 + 1] = pos.y;
		vBuf[i * 7 + 2] = pos.z;
		if (withColor) {
			vBuf[i * 7 + 3] = (float)pointCloud[i].color.r / 255.0f;
			vBuf[i * 7 + 4] = (float)pointCloud[i].color.g / 255.0f;
			vBuf[i * 7 + 5] = (float)pointCloud[i].color.b / 255.0f;
			vBuf[i * 7 + 6] = (float)pointCloud[i].color.a / 255.0f;
		} else {
			vBuf[i * 7 + 3] = 1.0f;
			vBuf[i * 7 + 4] = 1.0f;
			vBuf[i * 7 + 5] = 1.0f;
			vBuf[i * 7 + 6] = 1.0f;
		}
	}

	cgltf_buffer gltfBuffer;
	core_memset(&gltfBuffer, 0, sizeof(gltfBuffer));
	gltfBuffer.size = bufferSize;
	gltfBuffer.data = buffer;

	cgltf_buffer_view bufferViews[2];
	core_memset(bufferViews, 0, sizeof(bufferViews));

	// Position buffer view
	bufferViews[0].buffer = &gltfBuffer;
	bufferViews[0].offset = 0;
	bufferViews[0].size = bufferSize;
	bufferViews[0].stride = 7 * sizeof(float);
	bufferViews[0].type = cgltf_buffer_view_type_vertices;

	// Color buffer view
	bufferViews[1].buffer = &gltfBuffer;
	bufferViews[1].offset = 0;
	bufferViews[1].size = bufferSize;
	bufferViews[1].stride = 7 * sizeof(float);
	bufferViews[1].type = cgltf_buffer_view_type_vertices;

	cgltf_accessor accessors[2];
	core_memset(accessors, 0, sizeof(accessors));

	// Position accessor
	accessors[0].buffer_view = &bufferViews[0];
	accessors[0].component_type = cgltf_component_type_r_32f;
	accessors[0].type = cgltf_type_vec3;
	accessors[0].count = vertexCount;
	accessors[0].has_min = true;
	accessors[0].has_max = true;
	accessors[0].min[0] = accessors[0].min[1] = accessors[0].min[2] = FLT_MAX;
	accessors[0].max[0] = accessors[0].max[1] = accessors[0].max[2] = -FLT_MAX;
	for (int i = 0; i < vertexCount; ++i) {
		for (int k = 0; k < 3; ++k) {
			float v = vBuf[i * 7 + k];
			if (v < accessors[0].min[k])
				accessors[0].min[k] = v;
			if (v > accessors[0].max[k])
				accessors[0].max[k] = v;
		}
	}

	// Color accessor
	accessors[1].buffer_view = &bufferViews[1];
	accessors[1].component_type = cgltf_component_type_r_32f;
	accessors[1].type = cgltf_type_vec4;
	accessors[1].count = vertexCount;
	accessors[1].offset = 3 * sizeof(float);

	cgltf_attribute attrs[2];
	core_memset(attrs, 0, sizeof(attrs));
	attrs[0].name = (char *)"POSITION";
	attrs[0].type = cgltf_attribute_type_position;
	attrs[0].data = &accessors[0];
	attrs[1].name = (char *)"COLOR_0";
	attrs[1].type = cgltf_attribute_type_color;
	attrs[1].data = &accessors[1];

	cgltf_primitive primitive;
	core_memset(&primitive, 0, sizeof(primitive));
	primitive.type = cgltf_primitive_type_points;
	primitive.attributes = attrs;
	primitive.attributes_count = 2;

	cgltf_mesh gltfMesh;
	core_memset(&gltfMesh, 0, sizeof(gltfMesh));
	gltfMesh.primitives = &primitive;
	gltfMesh.primitives_count = 1;

	cgltf_node node;
	core_memset(&node, 0, sizeof(node));
	node.mesh = &gltfMesh;
	node.name = (char *)"PointCloud";

	cgltf_node *sceneNodes[1] = {&node};
	cgltf_scene gltfScene;
	core_memset(&gltfScene, 0, sizeof(gltfScene));
	gltfScene.nodes = sceneNodes;
	gltfScene.nodes_count = 1;

	cgltf_data gltfData;
	core_memset(&gltfData, 0, sizeof(gltfData));
	gltfData.asset.version = (char *)"2.0";
	gltfData.asset.generator = (char *)"vengi " PROJECT_VERSION;
	gltfData.meshes = &gltfMesh;
	gltfData.meshes_count = 1;
	gltfData.accessors = accessors;
	gltfData.accessors_count = 2;
	gltfData.buffer_views = bufferViews;
	gltfData.buffer_views_count = 2;
	gltfData.buffers = &gltfBuffer;
	gltfData.buffers_count = 1;
	gltfData.nodes = &node;
	gltfData.nodes_count = 1;
	gltfData.scenes = &gltfScene;
	gltfData.scenes_count = 1;
	gltfData.scene = &gltfScene;

	const bool isGlb = core::string::extractExtension(filename) == "glb";
	cgltf_options writeOptions;
	core_memset(&writeOptions, 0, sizeof(writeOptions));

	const core::String binFilename =
		core::string::extractFilenameWithExtension(core::string::replaceExtension(filename, "bin"));

	if (isGlb) {
		writeOptions.type = cgltf_file_type_glb;
	} else {
		writeOptions.type = cgltf_file_type_gltf;
		gltfBuffer.uri = (char *)binFilename.c_str();
	}

	cgltf_size jsonSize = cgltf_write(&writeOptions, nullptr, 0, &gltfData);
	if (jsonSize == 0) {
		core_free(buffer);
		Log::error("Failed to calculate gltf json size for point cloud");
		return false;
	}

	char *jsonBuf = (char *)core_malloc(jsonSize);
	cgltf_write(&writeOptions, jsonBuf, jsonSize, &gltfData);

	bool success = writeGltfBuffer(filename, archive, isGlb, jsonBuf, jsonSize, buffer, bufferSize);

	core_free(jsonBuf);
	core_free(buffer);

	if (!success) {
		Log::error("Failed to write gltf point cloud file %s", filename.c_str());
	}
	return success;
}

} // namespace voxelformat
