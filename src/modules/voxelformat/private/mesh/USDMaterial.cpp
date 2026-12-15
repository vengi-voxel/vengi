/**
 * @file
 */

#include "USDMaterial.h"
#include "color/ColorUtil.h"
#include "core/Log.h"
#include "core/StringUtil.h"
#include "io/MemoryReadStream.h"
#include "math/Scalar.h"
#include <limits.h>
#include <pxr/usd/ar/asset.h>
#include <pxr/usd/ar/resolver.h>
#include <pxr/usd/ar/resolverContextBinder.h>
#include <pxr/usd/usdGeom/primvarsAPI.h>
#include <pxr/usd/usdShade/materialBindingAPI.h>
#include <pxr/usd/usdShade/shader.h>

namespace voxelformat {
namespace {

pxr::UsdShadeShader inputSource(const pxr::UsdShadeInput &input) {
	if (!input) {
		return pxr::UsdShadeShader();
	}
	const pxr::UsdShadeAttributeVector attrs = input.GetValueProducingAttributes(true);
	return attrs.empty() ? pxr::UsdShadeShader() : pxr::UsdShadeShader(attrs.front().GetPrim());
}

template<typename T>
bool readInput(const pxr::UsdShadeShader &shader, const char *name, const pxr::UsdTimeCode &time, T &value) {
	const pxr::UsdShadeInput input = shader.GetInput(pxr::TfToken(name));
	if (!input) {
		return false;
	}
	for (const pxr::UsdAttribute &attr : input.GetValueProducingAttributes()) {
		if (attr.Get(&value, time)) {
			return true;
		}
	}
	return input.Get(&value, time);
}

uint8_t channelByte(float value) {
	return math::isfinite(value) ? (uint8_t)(math::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f) : 0;
}

color::RGBA fromLinear(const pxr::GfVec3f &rgb) {
	return color::RGBA(channelByte(color::linearToSrgb(rgb[0])), channelByte(color::linearToSrgb(rgb[1])),
					   channelByte(color::linearToSrgb(rgb[2])));
}

pxr::GfVec3f toLinear(color::RGBA color) {
	return pxr::GfVec3f(color::srgbToLinear(color.r), color::srgbToLinear(color.g), color::srgbToLinear(color.b));
}

image::TextureWrap textureWrap(const pxr::TfToken &wrap) {
	if (wrap == pxr::TfToken("clamp") || wrap == pxr::TfToken("clampToEdge")) {
		return image::ClampToEdge;
	}
	return wrap
	== pxr::TfToken("mirror") ? image::MirroredRepeat : image::Repeat;
}

void readTexture(const pxr::UsdGeomMesh &mesh, const pxr::UsdShadeShader &shader, const pxr::UsdTimeCode &time,
				 MeshMaterial &material, USDMaterialUV &uv) {
	pxr::TfToken id;
	shader.GetIdAttr().Get(&id);
	const bool materialX =
		core::string::startsWith(id.GetText(), "ND_image_") || core::string::startsWith(id.GetText(), "ND_tiledimage_");
	if (id != pxr::TfToken("UsdUVTexture") && !materialX) {
		return;
	}
	pxr::SdfAssetPath file;
	if (!readInput(shader, "file", time, file)) {
		return;
	}
	const pxr::ArResolverContextBinder context(mesh.GetPrim().GetStage()->GetPathResolverContext());
	pxr::ArResolver &resolver = pxr::ArGetResolver();
	const pxr::ArResolvedPath path(file.GetResolvedPath());
	const auto asset = path.empty() ? nullptr : resolver.OpenAsset(path);
	if (!asset || asset->GetSize() == 0 || asset->GetSize() > INT_MAX) {
		Log::warn("Could not read USD texture '%s'", file.GetAssetPath().c_str());
		return;
	}
	const auto buffer = asset->GetBuffer();
	if (!buffer) {
		return;
	}
	io::MemoryReadStream stream(buffer.get(), asset->GetSize());
	const image::ImagePtr texture = image::loadImage(file.GetAssetPath().c_str(), stream, (int)asset->GetSize());
	if (!texture || !texture->isLoaded()) {
		return;
	}

	pxr::UsdShadeShader coordinate = inputSource(shader.GetInput(pxr::TfToken(materialX ? "texcoord" : "st")));
	if (coordinate) {
		pxr::TfToken coordinateId;
		coordinate.GetIdAttr().Get(&coordinateId);
		if (coordinateId == pxr::TfToken("UsdTransform2d")) {
			readInput(coordinate, "scale", time, uv.scale);
			readInput(coordinate, "translation", time, uv.translation);
			readInput(coordinate, "rotation", time, uv.rotation);
			coordinate = inputSource(coordinate.GetInput(pxr::TfToken("in")));
		}
	}
	pxr::TfToken name("st");
	if (coordinate && !readInput(coordinate, "varname", time, name)) {
		std::string varname;
		if (readInput(coordinate, "varname", time, varname)) {
			name = pxr::TfToken(varname);
		}
	}
	const pxr::UsdGeomPrimvar primvar = pxr::UsdGeomPrimvarsAPI(mesh).FindPrimvarWithInheritance(name);
	if (!primvar || !primvar.ComputeFlattened(&uv.values, time)) {
		return;
	}
	uv.interpolation = primvar.GetInterpolation();
	pxr::TfToken wrapS, wrapT, sourceColorSpace;
	readInput(shader, materialX ? "uaddressmode" : "wrapS", time, wrapS);
	readInput(shader, materialX ? "vaddressmode" : "wrapT", time, wrapT);
	readInput(shader, "sourceColorSpace", time, sourceColorSpace);
	material.wrapS = textureWrap(wrapS);
	material.wrapT = textureWrap(wrapT);

	pxr::GfVec4f scale(1.0f), bias(0.0f);
	readInput(shader, "scale", time, scale);
	readInput(shader, "bias", time, bias);
	const bool raw = sourceColorSpace == pxr::TfToken("raw");
	if (raw || scale != pxr::GfVec4f(1.0f) || bias != pxr::GfVec4f(0.0f)) {
		for (int y = 0; y < texture->height(); ++y) {
			for (int x = 0; x < texture->width(); ++x) {
				const color::RGBA color = texture->colorAt(x, y);
				pxr::GfVec3f rgb;
				for (int channel = 0; channel < 3; ++channel) {
					const float value = raw ? color[channel] / 255.0f : color::srgbToLinear(color[channel]);
					rgb[channel] = value * scale[channel] + bias[channel];
				}
				color::RGBA out = fromLinear(rgb);
				out.a = channelByte(color.a / 255.0f * scale[3] + bias[3]);
				texture->setColor(out, x, y);
			}
		}
	}
	material.texture = texture;
}

MeshMaterialIndex readMaterial(const pxr::UsdGeomMesh &mesh, const pxr::UsdShadeMaterial &binding,
							   const pxr::UsdTimeCode &time, MeshMaterialMap &indices, MeshMaterialArray &materials,
							   core::DynamicArray<USDMaterialUV> &uvs) {
	if (!binding || materials.size() >= INT16_MAX) {
		return -1;
	}
	const core::String path(binding.GetPath().GetText());
	MeshMaterialIndex index;
	if (indices.get(path, index)) {
		return index;
	}
	pxr::UsdShadeShader shader = binding.ComputeSurfaceSource();
	if (!shader) {
		shader = binding.ComputeSurfaceSource(pxr::TfTokenVector{pxr::TfToken("mtlx")});
	}
	if (!shader) {
		return -1;
	}

	const MeshMaterialPtr material = createMaterial(binding.GetPrim().GetName().GetText());
	USDMaterialUV uv;
	pxr::TfToken id;
	shader.GetIdAttr().Get(&id);
	const bool openPBR = id == pxr::TfToken("ND_open_pbr_surface_surfaceshader");
	const bool materialX = openPBR || id == pxr::TfToken("ND_standard_surface_surfaceshader");
	const char *diffuse = materialX ? "base_color" : "diffuseColor";
	const pxr::UsdShadeShader texture = inputSource(shader.GetInput(pxr::TfToken(diffuse)));
	if (texture) {
		readTexture(mesh, texture, time, *material.get(), uv);
	}
	pxr::GfVec3f rgb;
	if (!material->texture && readInput(shader, diffuse, time, rgb)) {
		material->baseColor = fromLinear(rgb);
		material->baseColorFactor = 1.0f;
	}
	float opacity;
	const char *opacityInput = openPBR ? "geometry_opacity" : "opacity";
	if (readInput(shader, opacityInput, time, opacity) && math::isfinite(opacity)) {
		material->transparency = 1.0f - math::clamp(opacity, 0.0f, 1.0f);
	} else if (materialX && readInput(shader, opacityInput, time, rgb)) {
		material->transparency = 1.0f - math::clamp((rgb[0] + rgb[1] + rgb[2]) / 3.0f, 0.0f, 1.0f);
	}
	const struct {
		const char *preview;
		const char *standard;
		const char *openPBR;
		palette::MaterialProperty property;
	} properties[] = {{"metallic", "metalness", "base_metalness", palette::MaterialMetal},
					  {"roughness", "specular_roughness", "specular_roughness", palette::MaterialRoughness},
					  {"ior", "specular_IOR", "specular_ior", palette::MaterialIndexOfRefraction}};
	for (const auto &property : properties) {
		float value;
		const char *input = openPBR ? property.openPBR : materialX ? property.standard : property.preview;
		if (readInput(shader, input, time, value) && math::isfinite(value)) {
			material->material.setValue(property.property, value);
		}
	}
	if (readInput(shader, materialX ? "emission_color" : "emissiveColor", time, rgb)) {
		float strength = 1.0f;
		if (materialX) {
			readInput(shader, openPBR ? "emission_luminance" : "emission", time, strength);
		}
		material->material.setValue(palette::MaterialEmit, math::max(rgb[0], math::max(rgb[1], rgb[2])) * strength);
		material->emitColor = fromLinear(rgb);
	}
	if (materialX) {
		float specular;
		if (readInput(shader, openPBR ? "specular_weight" : "specular", time, specular)) {
			material->material.setValue(palette::MaterialSpecular, specular);
		}
	} else if (readInput(shader, "specularColor", time, rgb)) {
		material->material.setValue(palette::MaterialSpecular, math::max(rgb[0], math::max(rgb[1], rgb[2])));
	}
	index = (MeshMaterialIndex)materials.size();
	materials.push_back(material);
	uvs.push_back(core::move(uv));
	indices.put(path, index);
	return index;
}

bool connectUSDTexture(const pxr::UsdShadeMaterial &material, const pxr::UsdShadeShader &surface,
					   const core::String &filename) {
	const pxr::UsdStageWeakPtr stage = material.GetPrim().GetStage();
	const pxr::SdfPath path = material.GetPath();
	pxr::UsdShadeShader reader = pxr::UsdShadeShader::Define(stage, path.AppendChild(pxr::TfToken("UV")));
	pxr::UsdShadeShader texture = pxr::UsdShadeShader::Define(stage, path.AppendChild(pxr::TfToken("Texture")));
	const pxr::UsdShadeOutput uv = reader.CreateOutput(pxr::TfToken("result"), pxr::SdfValueTypeNames->Float2);
	const pxr::UsdShadeOutput rgb = texture.CreateOutput(pxr::TfToken("rgb"), pxr::SdfValueTypeNames->Float3);
	const pxr::UsdShadeOutput alpha = texture.CreateOutput(pxr::TfToken("a"), pxr::SdfValueTypeNames->Float);
	return reader.CreateIdAttr().Set(pxr::TfToken("UsdPrimvarReader_float2")) &&
		   reader.CreateInput(pxr::TfToken("varname"), pxr::SdfValueTypeNames->String).Set(std::string("st")) &&
		   texture.CreateIdAttr().Set(pxr::TfToken("UsdUVTexture")) &&
		   texture.CreateInput(pxr::TfToken("file"), pxr::SdfValueTypeNames->Asset)
			   .Set(pxr::SdfAssetPath(filename.c_str())) &&
		   texture.CreateInput(pxr::TfToken("sourceColorSpace"), pxr::SdfValueTypeNames->Token)
			   .Set(pxr::TfToken("sRGB")) &&
		   texture.CreateInput(pxr::TfToken("st"), pxr::SdfValueTypeNames->Float2).ConnectToSource(uv) &&
		   surface.GetInput(pxr::TfToken("diffuseColor")).ConnectToSource(rgb) &&
		   surface.GetInput(pxr::TfToken("opacity")).ConnectToSource(alpha);
}

} // namespace

int usdPrimvarIndex(const pxr::TfToken &interpolation, int face, int point, int corner) {
	if (interpolation == pxr::UsdGeomTokens->faceVarying) {
		return corner;
	}
	if (interpolation == pxr::UsdGeomTokens->vertex || interpolation == pxr::UsdGeomTokens->varying) {
		return point;
	}
	return interpolation == pxr::UsdGeomTokens->uniform ? face : 0;
}

math::Vec2f USDMaterialUV::at(int face, int point, int corner) const {
	const int index = usdPrimvarIndex(interpolation, face, point, corner);
	if ((size_t)index >= values.size()) {
		return math::Vec2f(0.0f);
	}
	const float angle = math::radians(rotation);
	const float c = math::cos(angle), s = math::sin(angle);
	const pxr::GfVec2f value = pxr::GfCompMult(values[index], scale);
	return {value[0] * c - value[1] * s + translation[0], value[0] * s + value[1] * c + translation[1]};
}

bool readUSDMaterials(const pxr::UsdGeomMesh &mesh, const pxr::UsdTimeCode &time,
					  core::DynamicArray<MeshMaterialIndex> &faceMaterials, MeshMaterialArray &materials,
					  core::DynamicArray<USDMaterialUV> &uvs) {
	MeshMaterialMap indices;
	pxr::UsdShadeMaterialBindingAPI binding(mesh);
	const MeshMaterialIndex defaultMaterial =
		readMaterial(mesh, binding.ComputeBoundMaterial(), time, indices, materials, uvs);
	for (MeshMaterialIndex &index : faceMaterials) {
		index = defaultMaterial;
	}
	for (const pxr::UsdGeomSubset &subset : binding.GetMaterialBindSubsets()) {
		const pxr::UsdShadeMaterial material = pxr::UsdShadeMaterialBindingAPI(subset).ComputeBoundMaterial();
		const MeshMaterialIndex materialIndex = readMaterial(mesh, material, time, indices, materials, uvs);
		pxr::VtIntArray faces;
		subset.GetIndicesAttr().Get(&faces, time);
		for (int face : faces) {
			if (face < 0 || (size_t)face >= faceMaterials.size()) {
				return false;
			}
			faceMaterials[face] = materialIndex;
		}
	}
	return true;
}

bool writeUSDMaterials(const pxr::UsdGeomMesh &mesh, const palette::Palette &palette, const USDMaterialFaces &faces,
					   const core::String &texture, bool withColor) {
	const pxr::UsdStageWeakPtr stage = mesh.GetPrim().GetStage();
	pxr::UsdShadeMaterialBindingAPI meshBinding = pxr::UsdShadeMaterialBindingAPI::Apply(mesh.GetPrim());
	const pxr::SdfPath looks = mesh.GetPath().AppendChild(pxr::TfToken("Looks"));
	for (int i = 0; i < palette::PaletteMaxColors; ++i) {
		if (faces[i].empty()) {
			continue;
		}
		const pxr::TfToken name(core::String::format("Material%d", i).c_str());
		const pxr::UsdShadeMaterial material = pxr::UsdShadeMaterial::Define(stage, looks.AppendChild(name));
		pxr::UsdShadeShader shader =
			pxr::UsdShadeShader::Define(stage, material.GetPath().AppendChild(pxr::TfToken("Surface")));
		const color::RGBA color = palette.color(i);
		const palette::Material &properties = palette.material(i);
		const pxr::GfVec3f rgb = withColor ? toLinear(color) : pxr::GfVec3f(0.18f);
		const pxr::UsdShadeOutput surface = shader.CreateOutput(pxr::TfToken("surface"), pxr::SdfValueTypeNames->Token);
		if (!shader.CreateIdAttr().Set(pxr::TfToken("UsdPreviewSurface")) ||
			!shader.CreateInput(pxr::TfToken("diffuseColor"), pxr::SdfValueTypeNames->Color3f).Set(rgb) ||
			!shader.CreateInput(pxr::TfToken("opacity"), pxr::SdfValueTypeNames->Float)
				 .Set(withColor ? color.a / 255.0f : 1.0f) ||
			!shader.CreateInput(pxr::TfToken("metallic"), pxr::SdfValueTypeNames->Float).Set(properties.metal) ||
			!shader.CreateInput(pxr::TfToken("roughness"), pxr::SdfValueTypeNames->Float).Set(properties.roughness) ||
			!shader.CreateInput(pxr::TfToken("ior"), pxr::SdfValueTypeNames->Float).Set(properties.indexOfRefraction) ||
			!shader.CreateInput(pxr::TfToken("emissiveColor"), pxr::SdfValueTypeNames->Color3f)
				 .Set(rgb * properties.emit) ||
			!material.CreateSurfaceOutput().ConnectToSource(surface) ||
			(!texture.empty() && !connectUSDTexture(material, shader, texture))) {
			return false;
		}
		const pxr::UsdGeomSubset subset = meshBinding.CreateMaterialBindSubset(name, faces[i]);
		if (!subset || !pxr::UsdShadeMaterialBindingAPI::Apply(subset.GetPrim()).Bind(material)) {
			return false;
		}
	}
	return true;
}

} // namespace voxelformat
