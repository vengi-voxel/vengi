/**
 * @file
 */
#pragma once

#include "app/I18N.h"
#include "math/Vec2f.h"
#include "ui/IMGUIEx.h"
#include "ui/ScopedID.h"

namespace voxedit {

inline bool sunAngleSettings(math::Vec2f &angles) {
	ui::ScopedID id("sunangle");
	bool changed = ImGui::SliderFloat(_("Elevation"), &angles.x, -90.0f, 90.0f, "%.1f deg");
	changed |= ImGui::SliderFloat(_("Azimuth"), &angles.y, 0.0f, 360.0f, "%.1f deg");
	if (ImGui::Button(_("Preset: Noon"))) {
		angles = {60.0f, 135.0f};
		changed = true;
	}
	ImGui::SameLine();
	if (ImGui::Button(_("Preset: Evening"))) {
		angles = {15.0f, 225.0f};
		changed = true;
	}
	ImGui::SameLine();
	if (ImGui::Button(_("Preset: Morning"))) {
		angles = {15.0f, 45.0f};
		changed = true;
	}
	return changed;
}

} // namespace voxedit
