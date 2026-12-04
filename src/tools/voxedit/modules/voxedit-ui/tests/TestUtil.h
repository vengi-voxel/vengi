/**
 * @file
 */

#pragma once

#include "core/String.h"
#include "palette/Palette.h"
#include "scenegraph/SceneGraphNode.h" // InvalidNodeId
#include "ui/IMGUIApp.h"
#include "voxedit-ui/ViewMode.h"
#include "voxel/Region.h"
#include "voxel/Voxel.h"
#include "math/Vec3i.h"

namespace voxedit {

class SceneManager;
typedef core::SharedPtr<SceneManager> SceneManagerPtr;
class Viewport;

int voxelCount(const SceneManagerPtr &sceneMgr, int node = InvalidNodeId);
void executeViewportClick();
bool executeViewportClickArea(ImGuiTestContext *ctx, const SceneManagerPtr &sceneMgr, int viewportId, const ImVec2 &offset);

/**
 * @brief Restore a known UI baseline before a test runs.
 *
 * Closes floating dialogs/popups, resets the dock layout and view mode, reloads default
 * keybindings, yields until the main panels exist again, and optionally creates a fresh scene.
 * Locates MainWindow via the panel registry.
 */
bool prepareUITest(ImGuiTestContext *ctx, bool withNewScene = true);

bool resetScene(ImGuiTestContext *ctx, const SceneManagerPtr &sceneMgr);
bool waitForSceneJob(ImGuiTestContext *ctx, const SceneManagerPtr &sceneMgr, int maxYields = 2000);
bool newTemplateScene(ImGuiTestContext *ctx, const core::String &templateName);
bool changeViewMode(ImGuiTestContext *ctx, ViewMode viewMode);
bool centerOnViewport(ImGuiTestContext *ctx, const SceneManagerPtr &sceneMgr, int viewportId, ImVec2 offset = {0.0f, 0.0f});
int viewportEditMode(ImGuiTestContext *ctx, ui::IMGUIApp *app);
int viewportSceneMode(ImGuiTestContext *ctx, ui::IMGUIApp *app);
bool activateViewportSceneMode(ImGuiTestContext *ctx, ui::IMGUIApp *app);
bool activateViewportEditMode(ImGuiTestContext *ctx, ui::IMGUIApp *app);
bool setVoxel(const SceneManagerPtr &sceneMgr, scenegraph::SceneGraphNode *node, const math::Vec3i &pos, const voxel::Voxel &voxel);

/**
 * Switches view mode for a UI test, then restores ViewMode::Default on destruction so later
 * tests are not left in RedAlert2/All/etc. Inter-test warmup frames apply panel cvars.
 */
class ScopedViewMode {
public:
	ScopedViewMode(ImGuiTestContext *ctx, ViewMode mode);
	~ScopedViewMode();

	ScopedViewMode(const ScopedViewMode &) = delete;
	ScopedViewMode &operator=(const ScopedViewMode &) = delete;
};

/**
 * Saves the active palette (and ve_lastpalette) for a UI test, then restores both on
 * destruction so later tests are not left with a swapped/loaded palette.
 */
class ScopedPalette {
public:
	explicit ScopedPalette(const SceneManagerPtr &sceneMgr);
	~ScopedPalette();

	ScopedPalette(const ScopedPalette &) = delete;
	ScopedPalette &operator=(const ScopedPalette &) = delete;

private:
	SceneManagerPtr _sceneMgr;
	palette::Palette _palette;
	core::String _lastPalette;
};

/**
 * @brief Sets up a scene with a filled volume and returns the edit-mode viewport ID.
 *
 * Creates a new scene, fills it with voxels, activates edit mode, and centers
 * the mouse on the viewport. After this call the viewport is ready for brush
 * interaction via executeViewportClick() or executeViewportClickArea().
 *
 * @return The viewport ID (>= 0) on success, -1 on failure.
 */
int prepareBrushViewport(ImGuiTestContext *ctx, const SceneManagerPtr &sceneMgr, ui::IMGUIApp *app,
						 const char *sceneName, const voxel::Region &region = voxel::Region(0, 7));

/**
 * @brief Creates a new scene and fills it with voxels.
 */
bool newFilledScene(ImGuiTestContext *ctx, const SceneManagerPtr &sceneMgr, const char *sceneName,
					const voxel::Region &region = voxel::Region(0, 31));

/**
 * @brief Convenience to get the Viewport pointer for a given viewport ID.
 */
Viewport *viewportById(ui::IMGUIApp *app, int viewportId);

} // namespace voxedit
