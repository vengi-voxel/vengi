/**
 * @file
 */

#pragma once

#include "app/I18NMarkers.h"
#include <stdint.h>

namespace voxedit {

enum class ShadingMode : uint8_t {
	Unlit,
	Lit,
	Shadows,
	Max
};

inline constexpr const char *ShadingModeLabels[] = {N_("Unlit"), N_("Lit"), N_("Shadows")};
inline constexpr const char *SceneShadingModeProperty = "shading_mode";

inline constexpr int LegacyShadowsAndLightsMode = 3;

constexpr ShadingMode shadingModeFromValue(int value) {
	return value == LegacyShadowsAndLightsMode ? ShadingMode::Shadows : (ShadingMode)value;
}

constexpr bool usesSunShadows(ShadingMode mode) {
	return mode == ShadingMode::Shadows;
}

constexpr bool usesSceneLights(ShadingMode mode) {
	return mode != ShadingMode::Unlit;
}

} // namespace voxedit
