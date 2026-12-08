/**
 * @file
 */

#pragma once

#include <stdint.h>

namespace voxedit {

enum class ViewMode : uint8_t { Default, Simple, All, TiberianSun, RedAlert2, MinecraftSkin, AceOfSpades, Minimal, Compact, Max };

#define VIEWMODE_FLAG_PALFORMAT6BIT       (1 << 0)
#define VIEWMODE_FLAG_ALL_VIEWPORTS       (1 << 1)
#define VIEWMODE_FLAG_NORMALPALETTE       (1 << 2)
#define VIEWMODE_FLAG_MEMENTOPANEL        (1 << 3)
#define VIEWMODE_FLAG_CAMERAPANEL         (1 << 4)
#define VIEWMODE_FLAG_LSYSTEMPANEL        (1 << 6)
#define VIEWMODE_FLAG_SCRIPTPANEL         (1 << 7)
#define VIEWMODE_FLAG_ASSETPANEL          (1 << 8)
#define VIEWMODE_FLAG_RENDERPANEL         (1 << 9)
#define VIEWMODE_FLAG_ANIMATIONS          (1 << 10)
#define VIEWMODE_FLAG_NOSPLIT             (1 << 11)
#define VIEWMODE_FLAG_NETWORKPANEL        (1 << 12)
#define VIEWMODE_FLAG_GAMEMODEPANEL       (1 << 13)
#define VIEWMODE_FLAG_NODEPROPERTIESPANEL (1 << 14)
#define VIEWMODE_FLAG_PALETTEPANEL        (1 << 15)
#define VIEWMODE_FLAG_SCENEPANEL          (1 << 16)
#define VIEWMODE_FLAG_TOOLSPANEL          (1 << 17)
#define VIEWMODE_FLAG_SCENESETTINGSPANEL  (1 << 18)
#define VIEWMODE_FLAG_CONSOLE             (1 << 19)
#define VIEWMODE_FLAG_HELPPANEL           (1 << 20)
#define VIEWMODE_FLAG_NODEINSPECTORPANEL  (1 << 21)
#define VIEWMODE_FLAG_BRUSHES             (1 << 22)
#define VIEWMODE_FLAG_SLICES              (1 << 23)
#define VIEWMODE_FLAG_PIXELARTPANEL       (1 << 24)
#define VIEWMODE_FLAG_PARTICLEEDITORPANEL (1 << 25)
#define VIEWMODE_FLAG_BUILDPANEL          (1 << 26)

uint64_t viewModeFlags(ViewMode viewMode);
ViewMode mobileViewMode(float width, float height, float displayScale);

template<typename T>
inline bool viewModeAllViewports(T viewMode) {
	return (viewModeFlags((ViewMode)viewMode) & VIEWMODE_FLAG_ALL_VIEWPORTS) != 0u;
}

template<typename T>
inline bool viewModePaletteFormat6Bit(T viewMode) {
	return (viewModeFlags((ViewMode)viewMode) & VIEWMODE_FLAG_PALFORMAT6BIT) != 0u;
}

template<typename T>
inline bool viewModeNoSplit(T viewMode) {
	return (viewModeFlags((ViewMode)viewMode) & VIEWMODE_FLAG_NOSPLIT) != 0u;
}

/**
 * @brief Apply the panel visibility preset for the given view mode to the ve_show* cvars.
 * Called when the view mode changes or when the layout is reset.
 */
void applyViewModePanelCvars(ViewMode viewMode);

const char *getViewModeString(ViewMode viewMode);

} // namespace voxedit
