/**
 * @file
 */

#pragma once

#include "core/ArrayLength.h"
#include "core/Assert.h"
#include <stdint.h>

namespace palette {

enum class MaterialType {
	Diffuse = 0, // diffuse is default
	Metal = 1,
	Glass = 2,
	Emit = 3,
	Blend = 4,
	Media = 5,
};

static constexpr const char *MaterialTypeNames[] = {"Diffuse", "Metal", "Glass", "Emit", "Blend", "Media"};
static_assert(lengthof(MaterialTypeNames) == (int)MaterialType::Media + 1, "MaterialTypeNames size mismatch");

inline const char *MaterialTypeName(MaterialType type) {
	const int i = (int)type;
	if (i < 0 || i >= lengthof(MaterialTypeNames)) {
		return MaterialTypeNames[0];
	}
	return MaterialTypeNames[i];
}

bool materialTypeFromName(const char *name, MaterialType &out);

// just a few of these values are used for rendering in vengi - but all are used for import/export if the format
// supports it
enum MaterialProperty : uint32_t {
	MaterialNone = 0,

	MaterialMetal = 1,
	MaterialRoughness = 2,
	MaterialSpecular = 3,
	MaterialIndexOfRefraction = 4,
	MaterialAttenuation = 5,
	MaterialFlux = 6,
	MaterialEmit = 7,
	MaterialLowDynamicRange = 8,
	MaterialDensity = 9,
	MaterialSp = 10,
	MaterialPhase = 11, // asymmetry parameter, g = 0: isotropic scattering, g > 0: forward scattering, g < 0: backward scattering
	MaterialMedia = 12,

	MaterialMax
};

/**
 * @brief Each palette color can have a material assigned to it.
 */
struct Material {
	Material() = default;
	uint32_t mask = (1u << MaterialRoughness) | (1u << MaterialIndexOfRefraction);
	MaterialType type = MaterialType::Diffuse;
	// make sure to keep the order of the properties and keep metal
	// as first - see the name string array
	float metal = 0.0f;
	float roughness = 0.1f;
	float specular = 0.0f;
	float indexOfRefraction = 1.3f;
	float attenuation = 0.0f;
	float flux = 0.0f;
	float emit = 0.0f;
	float lowDynamicRange = 0.0f;
	float density = 0.0f;
	float sp = 0.0f;
	float phase = 0.0f; // Henyey-Greenstein - scattering asymmetry g: 0 isotropic, > 0 forward, < 0 backward
	float media = 0.0f;

	bool operator==(const Material &rhs) const;
	bool operator!=(const Material &rhs) const;
	constexpr inline bool has(MaterialProperty n) const {
		return (mask & (1 << n)) != 0;
	}
	float value(MaterialProperty n) const;
	void setValue(MaterialProperty n, float value);
};

void applyMaterialTypeDefaults(Material &mat);

// make sure to keep the order of the properties - see Material struct float values
// none is not included in this array - beware of the -1 offset
static constexpr const char *MaterialPropertyNames[] = {"metal",	   "roughness", "specular", "indexOfRefraction",
														"attenuation", "flux",		"emit",		"lowDynamicRange",
														"density",	   "sp",		"phase",	"media"};
static_assert(lengthof(MaterialPropertyNames) == MaterialMax - 1, "MaterialPropertyNames size mismatch");

inline const char *MaterialPropertyName(MaterialProperty prop) {
	core_assert(prop > MaterialNone && prop < MaterialMax);
	return MaterialPropertyNames[(int)prop - 1];
}

// make sure to keep the order of the properties - see Material struct float values
struct MaterialMinMax {
	float minVal;
	float maxVal;
};
static constexpr const MaterialMinMax MaterialPropertyMinsMaxs[] = {
	{0.0f, 1.0f}, // metal
	{0.0f, 1.0f}, // roughness
	{0.0f, 1.0f}, // specular
	{0.0f, 3.0f}, // indexOfRefraction
	{0.0f, 1.0f}, // attenuation
	{0.0f, 1.0f}, // flux
	{0.0f, 1.0f}, // emit
	{0.0f, 1.0f}, // lowDynamicRange
	{0.0f, 1.0f}, // density
	{0.0f, 1.0f}, // sp
	{0.0f, 1.0f}, // glossiness
	{0.0f, 1.0f}  // media
};
static_assert(lengthof(MaterialPropertyNames) == MaterialMax - 1, "MaterialPropertyNames size mismatch");
inline MaterialMinMax MaterialPropertyMinMax(MaterialProperty prop) {
	core_assert(prop > MaterialNone && prop < MaterialMax);
	return MaterialPropertyMinsMaxs[(int)prop - 1];
}

} // namespace palette
