/**
 * @file
 */

#include "voxedit-util/SceneRenderer.h"
#include "scenegraph/SceneGraph.h"
#include "util/VarUtil.h"
#include "video/Camera.h"
#include "video/Renderer.h"
#include "video/tests/AbstractGLTest.h"
#include "voxedit-util/Config.h"
#include "voxedit-util/modifier/ModifierRenderer.h"
#include "voxel/Region.h"
#include "voxelrender/RenderContext.h"
#include "math/Vec3f.h"
#include "math/Vec2i.h"

namespace voxedit {

class SceneRendererTest : public video::AbstractGLTest {
private:
	using Super = video::AbstractGLTest;

protected:
	SceneRenderer _sceneRenderer;

	SceneRendererTest() : _sceneRenderer(core::make_shared<core::TimeProvider>()) {
	}

	void SetUp() override {
		Super::SetUp();
		if (IsSkipped()) {
			return;
		}
		video::ShaderVarState state;
		setShaderVars(state);
		const core::VarDef voxEditShowgrid(cfg::VoxEditShowgrid, true, "", "");
		core::Var::registerVar(voxEditShowgrid);
		const core::VarDef voxEditShowlockedaxis(cfg::VoxEditShowlockedaxis, true, "", "");
		core::Var::registerVar(voxEditShowlockedaxis);
		const core::VarDef voxEditRendershadow(cfg::VoxEditRendershadow, true, "", "");
		core::Var::registerVar(voxEditRendershadow);
		const core::VarDef voxEditGridsize(cfg::VoxEditGridsize, "1", "", "");
		core::Var::registerVar(voxEditGridsize);
		const core::VarDef voxEditPlaneSize(cfg::VoxEditPlaneSize, 0, "", "");
		core::Var::registerVar(voxEditPlaneSize);
		const core::VarDef voxEditShowPlane(cfg::VoxEditShowPlane, false, "", "");
		core::Var::registerVar(voxEditShowPlane);
		const core::VarDef voxRenderMeshMode(cfg::VoxelMeshMode, (int)voxel::SurfaceExtractionType::Binary, "", "");
		core::Var::registerVar(voxRenderMeshMode);
		const core::VarDef voxEditShowaabb(cfg::VoxEditShowaabb, "", "", "");
		core::Var::registerVar(voxEditShowaabb);
		core::Var::registerVar(core::VarDef(cfg::VoxEditShowColliders, false, "", ""));
		const core::VarDef voxEditShowBones(cfg::VoxEditShowBones, "", "", "");
		core::Var::registerVar(voxEditShowBones);
		const core::VarDef voxEditGrayInactive(cfg::VoxEditGrayInactive, "", "", "");
		core::Var::registerVar(voxEditGrayInactive);
		const core::VarDef voxEditHideInactive(cfg::VoxEditHideInactive, "", "", "");
		core::Var::registerVar(voxEditHideInactive);
		_sceneRenderer.construct();
		ASSERT_TRUE(_sceneRenderer.init());
	};

	void TearDown() override {
		if (!IsSkipped()) {
			_sceneRenderer.shutdown();
		}
		Super::TearDown();
	}
};

TEST_F(SceneRendererTest, testInit) {
	// empty to test init and shutdown
}

TEST_F(SceneRendererTest, testColliderOverlay) {
	util::ScopedVarChange boxes(cfg::VoxEditShowaabb, 0);
	util::ScopedVarChange colliders(cfg::VoxEditShowColliders, 0);
	scenegraph::SceneGraph scene;
	scenegraph::SceneGraphNode model(scenegraph::SceneGraphNodeType::Model);
	model.createVolume(voxel::Region(0, 7));
	model.setPhysicsBodyType(scenegraph::PhysicsBodyType::Kinematic);
	model.setProperty(scenegraph::PropPhysicsColliderShape, "capsule");
	model.setProperty(scenegraph::PropPhysicsColliderBounds, "1 0 1 5 8 5");
	const int id = scene.emplace(core::move(model));
	scene.updateTransforms();
	voxelrender::RenderContext context;
	ASSERT_TRUE(context.init(math::Vec2i(64)));
	context.sceneGraph = &scene;
	context.renderMode = voxelrender::RenderMode::Scene;
	video::Camera camera;
	camera.setSize(math::Vec2i(64));
	camera.setWorldPosition(math::Vec3f(16));
	camera.lookAt(math::Vec3f(4));
	camera.update(0);
	const auto draw = [&]() {
		_sceneRenderer.update();
		context.beginFrame();
		const int before = video::drawCalls();
		_sceneRenderer.renderUI(context, camera);
		const int calls = video::drawCalls() - before;
		context.endFrame();
		return calls;
	};
	const int baseline = draw();
	core::getVar(cfg::VoxEditShowColliders)->setVal(true);
	EXPECT_EQ(draw(), baseline + 1);
	scenegraph::SceneGraphNode box(scenegraph::SceneGraphNodeType::Model);
	box.createVolume(voxel::Region(0, 0));
	box.setPhysicsBodyType(scenegraph::PhysicsBodyType::Kinematic);
	const int boxId = scene.emplace(core::move(box));
	scene.updateTransforms();
	scene.physics().setEnabled(true);
	scene.physics().syncBodies(0);
	_sceneRenderer.markDirty();
	const int mixed = draw();
	EXPECT_EQ(mixed, baseline + (video::hasFeature(video::Feature::InstancedArrays) ? 2 : 1));
	ASSERT_TRUE(scene.physics().step(0, 1.0 / 60.0));
	EXPECT_EQ(draw(), mixed);
	scene.node(id).setPhysicsBodyType(scenegraph::PhysicsBodyType::Static);
	_sceneRenderer.markDirty();
	EXPECT_EQ(draw(), baseline + 1);
	scene.node(boxId).setPhysicsBodyType(scenegraph::PhysicsBodyType::None);
	_sceneRenderer.markDirty();
	EXPECT_EQ(draw(), baseline + 1);
	scene.node(id).setPhysicsBodyType(scenegraph::PhysicsBodyType::None);
	_sceneRenderer.markDirty();
	EXPECT_EQ(draw(), baseline);
	context.shutdown();
}

TEST_F(SceneRendererTest, testUnchangedBrushPreviewDoesNotQueueExtractionAgain) {
	const voxel::MeshStatePtr meshState = core::make_shared<voxel::MeshState>();
	ModifierRenderer renderer(core::make_shared<core::TimeProvider>(), meshState);
	ASSERT_TRUE(renderer.init());
	voxel::RawVolume volume(voxel::Region(0, 7));
	volume.setVoxel(1, 1, 1, voxel::Voxel(voxel::VoxelType::Generic, 1));
	palette::Palette palette;
	palette.nippon();
	ModifierRendererContext context;
	context.brushActive = true;
	context.activeRegion = volume.region();
	context.previewVolume = &volume;
	context.palette = &palette;
	renderer.update(context);
	const int pending = meshState->pendingExtractions();
	EXPECT_GT(pending, 0);
	renderer.update(context);
	EXPECT_EQ(pending, meshState->pendingExtractions());
	renderer.waitForPendingExtractions();
	renderer.update(context);
	EXPECT_EQ(0, meshState->pendingExtractions());
	renderer.clearBrushVolumes();
	renderer.shutdown();
}

TEST_F(SceneRendererTest, testClearCancelsPendingRegionExtractions) {
	const voxel::Region region(0, 0, 0, 7, 7, 7);
	_sceneRenderer.updateNodeRegion(core::UUID::generate(), region);
	_sceneRenderer.updateNodeRegion(core::UUID::generate(), region);
	_sceneRenderer.clear();
	EXPECT_EQ(0, _sceneRenderer.rendererStats().pendingExtractions);
	EXPECT_EQ(0, _sceneRenderer.rendererStats().mappedNodes);
	_sceneRenderer.update();
	EXPECT_EQ(0, _sceneRenderer.rendererStats().pendingExtractions);
}

TEST_F(SceneRendererTest, testClearAndRemovalReleaseBorrowedSceneData) {
	scenegraph::SceneGraph scene;
	const core::UUID uuid = core::UUID::generate();
	const voxel::Region region(0, 7);
	const auto addModel = [&]() {
		scenegraph::SceneGraphNode model(scenegraph::SceneGraphNodeType::Model, uuid);
		model.createVolume(region);
		model.palette().nippon();
		const math::Vec3f normal[] = {math::Vec3f(0, 1, 0)};
		model.normalPalette().loadNormalMap(normal, lengthof(normal));
		const int id = scene.emplace(core::move(model));
		scene.setActiveNode(id);
		scene.updateTransforms();
	};
	addModel();
	voxelrender::RenderContext context;
	ASSERT_TRUE(context.init(math::Vec2i(64)));
	context.sceneGraph = &scene;
	video::Camera camera;
	camera.setSize(math::Vec2i(64));
	camera.setNearPlane(0.1f);
	camera.setFarPlane(100);
	camera.setWorldPosition(math::Vec3f(16, 16, 16));
	camera.lookAt(math::Vec3f(4));
	camera.update(0);
	context.beginFrame();
	_sceneRenderer.renderScene(context, camera);
	context.endFrame();
	EXPECT_EQ(1, _sceneRenderer.rendererStats().mappedNodes);

	// UI actions can replace a scene between update() and renderScene().
	_sceneRenderer.updateNodeRegion(uuid, region);
	_sceneRenderer.clear();
	scene.clear();
	addModel();
	context.beginFrame();
	_sceneRenderer.renderScene(context, camera);
	context.endFrame();
	EXPECT_EQ(1, _sceneRenderer.rendererStats().mappedNodes);

	// Undo can queue a region update and then free the volume in the same frame.
	_sceneRenderer.updateNodeRegion(uuid, region);
	ASSERT_TRUE(scene.removeNode(uuid, false));
	_sceneRenderer.removeNode(uuid);
	_sceneRenderer.update();
	EXPECT_EQ(0, _sceneRenderer.rendererStats().mappedNodes);
	EXPECT_EQ(0, _sceneRenderer.rendererStats().pendingExtractions);

	// Recreate the slice when a replacement volume keeps the same node UUID.
	addModel();
	_sceneRenderer.setSliceRegion(voxel::Region(0, 0, 0, 7, 0, 7));
	context.beginFrame();
	_sceneRenderer.renderScene(context, camera);
	context.endFrame();
	ASSERT_TRUE(scene.removeNode(uuid, false));
	_sceneRenderer.removeNode(uuid);
	addModel();
	scenegraph::SceneGraphNode &replacement = scene.node(scene.activeNode());
	const voxel::Voxel marker(voxel::VoxelType::Generic, 1);
	ASSERT_TRUE(replacement.volume()->setVoxel(0, 0, 0, marker));
	context.beginFrame();
	_sceneRenderer.renderScene(context, camera);
	context.endFrame();
	const voxel::RawVolume *slice = _sceneRenderer.volumeForNode(replacement);
	ASSERT_NE(slice, replacement.volume());
	EXPECT_EQ(marker, slice->voxel(0, 0, 0));
	_sceneRenderer.clear();
	_sceneRenderer.update();
	context.shutdown();
}

} // namespace voxedit
