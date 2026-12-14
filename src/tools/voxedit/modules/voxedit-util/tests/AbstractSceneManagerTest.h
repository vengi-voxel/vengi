/**
 * @file
 */

#pragma once

#include "../Config.h"
#include "../SceneManager.h"
#include "app/tests/AbstractTest.h"
#include "core/TimeProvider.h"
#include "scenegraph/SceneGraph.h"
#include "voxedit-util/ISceneRenderer.h"
#include "voxedit-util/modifier/IModifierRenderer.h"
#include "voxelutil/Picking.h"
#include "math/Mat4f.h"
#include <SDL3/SDL_hints.h>

namespace voxedit {

class SceneManagerEx : public SceneManager {
public:
	SceneManagerEx(const core::TimeProviderPtr &timeProvider, const io::FilesystemPtr &filesystem,
				   const SceneRendererPtr &sceneRenderer, const ModifierRendererPtr &modifierRenderer)
		: SceneManager(timeProvider, filesystem, sceneRenderer, modifierRenderer) {
	}
	bool loadForTest(scenegraph::SceneGraph &&sceneGraph) {
		return loadSceneGraph(core::move(sceneGraph));
	}

	int nodeColorToNewNode(const core::UUID &nodeUUID, const voxel::Voxel voxelColor) {
		return SceneManager::nodeColorToNewNode(nodeUUID, voxelColor);
	}

	int nodeColorToNewNode(const core::UUID &nodeUUID, const core::Buffer<uint8_t> &paletteIndices) {
		return SceneManager::nodeColorToNewNode(nodeUUID, paletteIndices);
	}

	void setSceneFilename(const core::String &name, const io::FormatDescription *desc = nullptr) {
		_sceneFile.set(name, desc);
	}

	bool finishFileLoad() {
		_loadingFuture.wait();
		return update(_timeProvider->tickSeconds());
	}

	core::String runAutosave() {
		_timeProvider->setTickTime((uint64_t)(_lastAutoSave + _autoSaveSecondsDelay->intVal() + 1) * 1000);
		autosave();
		return autosaveFilename();
	}

	const voxelutil::PickResult &getPickResult() const {
		return *_result;
	}

	bool testMouseRayTrace(bool force, const math::Mat4f &invModel) {
		return mouseRayTrace(force, invModel);
	}

	int testLastRaytraceX() const {
		return _lastRaytraceX;
	}

	int testLastRaytraceY() const {
		return _lastRaytraceY;
	}

	void testSetLastRaytrace(int x, int y) {
		_lastRaytraceX = x;
		_lastRaytraceY = y;
	}

	void testFillHollow() {
		nodeGroupFillHollow();
	}

	void testHollow() {
		nodeGroupHollow();
	}

	void testFill() {
		nodeGroupFill();
	}

	void testClear() {
		nodeGroupClear();
	}

	void testDeleteSelected() {
		nodeGroupDeleteSelected();
	}

	void testColorSelected(uint8_t colorIndex) {
		nodeGroupColorSelected(colorIndex);
	}

	void testDeselectColor(uint8_t colorIndex) {
		nodeGroupDeselectColor(colorIndex);
	}

	void testDeselectColors(const core::Buffer<uint8_t> &colorIndices) {
		nodeGroupDeselectColors(colorIndices);
	}

	void testSelectOnlyColor(uint8_t colorIndex) {
		nodeGroupSelectOnlyColor(colorIndex);
	}

	void testSelectOnlyColors(const core::Buffer<uint8_t> &colorIndices) {
		nodeGroupSelectOnlyColors(colorIndices);
	}

	void testSelectColors(const core::Buffer<uint8_t> &colorIndices) {
		nodeGroupSelectColors(colorIndices);
	}

	void testDeleteColors(const core::Buffer<uint8_t> &colorIndices) {
		nodeGroupDeleteColors(colorIndices);
	}

	void testSelectOnlyEdges() {
		nodeGroupSelectOnlyEdges();
	}

	void testSelectOnlyCorners() {
		nodeGroupSelectOnlyCorners();
	}

	void testSelectOnlyWallEdges() {
		nodeGroupSelectOnlyWallEdges();
	}

	void testSelectionGrow() {
		nodeGroupSelectionGrow();
	}

	void testFlip(math::Axis axis) {
		nodeGroupFlip(axis);
	}

	bool testSaveNode(int nodeId, const core::String &file) {
		return nodeSave(nodeId, file);
	}

	bool testSaveModels(const core::String &dir) {
		return saveModels(dir);
	}

	bool testStartSceneJob(SceneJobType type, int nodeId) {
		return startSceneJob(type, nodeId);
	}

	void testSplitObjects(int nodeId) {
		nodeSplitObjects(nodeId);
	}

	void testNodeCrop(int nodeId) {
		nodeCrop(nodeId);
	}

	void testNodeScaleUp(int nodeId) {
		nodeScaleUp(nodeId);
	}

	void testNodeRotateAll(math::Axis axis) {
		nodeRotateAll(axis);
	}
};

class AbstractSceneManagerTest : public app::AbstractTest {
private:
	using Super = app::AbstractTest;

protected:
	SceneManagerPtr _sceneMgr;
	SceneManagerEx *sceneMgr() {
		return ((SceneManagerEx *)_sceneMgr.get());
	}

	void TearDown() override {
		_sceneMgr->shutdown();
		_sceneMgr.release();
		Super::TearDown();
	}

	bool onInitApp() override {
		if (!Super::onInitApp()) {
			return false;
		}
		_testApp->filesystem()->registerPath("brushes/");
		return _testApp->filesystem()->registerPath("selectionmodes/");
	}

	void SetUp() override {
		Super::SetUp();
		const auto timeProvider = core::make_shared<core::TimeProvider>();
		const auto sceneRenderer = core::make_shared<ISceneRenderer>();
		const auto modifierRenderer = core::make_shared<IModifierRenderer>();
		_sceneMgr =
			core::make_shared<SceneManagerEx>(timeProvider, _testApp->filesystem(), sceneRenderer, modifierRenderer);
		const core::VarDef uILastDirectory(cfg::UILastDirectory, "", "Last Directory",
										   "The last directory used in the UI", core::CV_NOPERSIST);
		core::Var::registerVar(uILastDirectory);
		core::Var::registerVar(core::VarDef(cfg::UIFileDialogLastFile, core::Path(), "Last file", "Last scene file",
										   core::CV_NOPERSIST));
		const core::VarDef clientMouseRotationSpeed(cfg::ClientMouseRotationSpeed, 0.01f, "Mouse Rotation Speed",
													"The speed at which the camera rotates with the mouse",
													core::CV_NONE);
		core::Var::registerVar(clientMouseRotationSpeed);
		const core::VarDef clientCameraZoomSpeed(cfg::ClientCameraZoomSpeed, 0.1f, "Camera Zoom Speed",
												 "The speed at which the camera zooms", core::CV_NONE);
		core::Var::registerVar(clientCameraZoomSpeed);
		SDL_SetHintWithPriority(SDL_HINT_AUDIO_DRIVER, "dummy", SDL_HINT_OVERRIDE);
		_sceneMgr->construct();
		ASSERT_TRUE(_sceneMgr->init());

		const voxel::Region region{0, 1};
		ASSERT_TRUE(_sceneMgr->newScene(true, "newscene", region));
	}
};

} // namespace voxedit
