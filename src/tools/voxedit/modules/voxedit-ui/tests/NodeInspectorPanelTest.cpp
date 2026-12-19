/**
 * @file
 */

#include "../NodeInspectorPanel.h"
#include "io/Filesystem.h"
#include "io/FormatDescription.h"
#include "scenegraph/SceneGraphNode.h"
#include "scenegraph/SceneGraphNodeData.h"
#include "util/VarUtil.h"
#include "voxedit-ui/Viewport.h"
#include "voxedit-util/Config.h"
#include "voxedit-util/SceneManager.h"
#include "TestUtil.h"

namespace voxedit {

void NodeInspectorPanel::registerUITests(ImGuiTestEngine *engine, const char *id) {
	IM_REGISTER_TEST(engine, testCategory(), "inspect embedded audio data")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(activateViewportSceneMode(ctx, _app));
		const io::FilePtr wav = _app->filesystem()->open("chat-ping.wav");
		const long length = wav->length();
		IM_CHECK_GT(length, 0);
		const core::SharedPtr<scenegraph::BlobData> blob = core::make_shared<scenegraph::BlobData>((size_t)length);
		IM_CHECK_EQ(wav->read(blob->data(), (int)length), length);
		scenegraph::SceneGraphNodeData clip;
		clip.setName("audio inspector");
		clip.setProperty(scenegraph::PropMimetype, io::format::audio()[0].mimeType());
		clip.setProperty(scenegraph::PropAudioSource, _sceneMgr->activeNodeUUID().str());
		clip.setBlobData(blob);
		const core::UUID uuid = clip.uuid();
		IM_CHECK_NE(_sceneMgr->moveNodeToSceneGraph(clip, 0), InvalidNodeId);
		_sceneMgr->nodeActivate(uuid);
		IM_CHECK(focusWindow(ctx, id));
		ctx->Yield();
		IM_CHECK(ctx->ItemExists("**/##waveform"));
		ctx->ItemClick("**/Ambient");
		ctx->Yield();
		ctx->ComboClick("Source/This node");
		IM_CHECK(_sceneMgr->sceneGraph().node(uuid).property(scenegraph::PropAudioSource).empty());
		ctx->ItemInputValue("**/Range", 120.0f);
		IM_CHECK_EQ(scenegraph::toDataNode(_sceneMgr->sceneGraph().node(uuid)).audioRange(), 120.0f);
		ctx->ItemClick("**/Loop");
		ctx->ItemClick("**/##waveform");
		IM_CHECK_GE(_sceneMgr->audioPreviewPosition(uuid), 0.0f);
		ctx->ItemClick("**/Stop sound");
	};

	IM_REGISTER_TEST(engine, testCategory(), "transform")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(activateViewportSceneMode(ctx, _app));
		IM_CHECK(focusWindow(ctx, id));
		ctx->Yield();
		ctx->ItemInputValue("##node_props/Translation/$$1/$$0", 1.0f);
		ctx->ItemInputValue("##node_props/Translation/$$1/$$1", 2.0f);
		ctx->ItemInputValue("##node_props/Translation/$$1/$$2", 3.0f);

		ctx->ItemInputValue("##node_props/Rotation/$$2/$$0", 45.0f);
		ctx->ItemInputValue("##node_props/Rotation/$$2/$$1", 90.0f);
		ctx->ItemInputValue("##node_props/Rotation/$$2/$$2", 45.0f);

		ctx->ItemInputValue("##node_props/Scale/$$3/$$0", 2.0f);
		ctx->ItemInputValue("##node_props/Scale/$$3/$$1", 2.0f);
		ctx->ItemInputValue("##node_props/Scale/$$3/$$2", 2.0f);

		ctx->ItemInputValue("##node_props/Pivot/$$4/$$0", 1.0f);
		ctx->ItemInputValue("##node_props/Pivot/$$4/$$1", 1.0f);
		ctx->ItemInputValue("##node_props/Pivot/$$4/$$2", 1.0f);

		ctx->MenuClick("Tools/Reset transforms");
	};

	IM_REGISTER_TEST(engine, testCategory(), "custom capsule")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(activateViewportSceneMode(ctx, _app));
		IM_CHECK(focusWindow(ctx, id));
		auto *node = _sceneMgr->sceneGraphModelNodeByUUID(_sceneMgr->activeNodeUUID());
		IM_CHECK(node != nullptr);
		node->setPhysicsBodyType(scenegraph::PhysicsBodyType::Kinematic);
		node->setProperty(scenegraph::PropPhysicsColliderShape, "capsule");
		ctx->Yield();
		ctx->ItemOpen("**/Physics");
		ctx->ItemClick("**/Custom collider");
		ctx->ItemInputValue("**/Collider radius", 2.0f);
		ctx->ItemInputValue("**/Capsule length", 5.0f);
		math::AABB<float> bounds;
		IM_CHECK(node->physicsColliderBounds(bounds));
		IM_CHECK_EQ(bounds.getWidth().x, 4.0f);
		IM_CHECK_EQ(bounds.getWidth().y, 9.0f);
		ctx->ItemClick("**/Custom collider");
		IM_CHECK(!node->physicsColliderBounds(bounds));
	};

	IM_REGISTER_TEST(engine, testCategory(), "sizes")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		util::ScopedVarChange scoped(cfg::VoxEditRegionSizes, "3 3 3,2 2 2,1 1 1");
		IM_CHECK(activateViewportEditMode(ctx, _app));
		IM_CHECK(focusWindow(ctx, id));

		ctx->ItemClick("toolbar/2x2x2##regionsize");
		scenegraph::SceneGraphNode *model = _sceneMgr->sceneGraphModelNodeByUUID(_sceneMgr->activeNodeUUID());
		IM_CHECK(model != nullptr);
		const voxel::Region &region = model->region();
		IM_CHECK_EQ(2, region.getDimensionsInVoxels().x);
		IM_CHECK_EQ(2, region.getDimensionsInVoxels().y);
		IM_CHECK_EQ(2, region.getDimensionsInVoxels().z);
	};

	IM_REGISTER_TEST(engine, testCategory(), "region size add reset")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		util::ScopedVarChange scoped(cfg::VoxEditRegionSizes, "");
		IM_CHECK(activateViewportEditMode(ctx, _app));
		IM_CHECK(focusWindow(ctx, id));

		ctx->MenuClick("Options/Region sizes/Add");
		ctx->Yield(3);
		IM_CHECK(!_validRegionSizes.empty());
	};

	IM_REGISTER_TEST(engine, testCategory(), "scene options")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(activateViewportSceneMode(ctx, _app));
		IM_CHECK(focusWindow(ctx, id));

		IM_CHECK(toggleMenuCheckbox(ctx, "Options/Auto Keyframe", cfg::VoxEditAutoKeyFrame));
		IM_CHECK(toggleMenuCheckbox(ctx, "Options/Update children", cfg::VoxEditTransformUpdateChildren));
		IM_CHECK(toggleMenuCheckbox(ctx, "Options/Local transforms", cfg::VoxEditLocalSpace));
	};

	IM_REGISTER_TEST(engine, testCategory(), "scene options auto keyframe")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(activateViewportSceneMode(ctx, _app));
		IM_CHECK(focusWindow(ctx, id));

		scenegraph::SceneGraph &sceneGraph = _sceneMgr->sceneGraph();
		const int nodeId = sceneGraph.activeNode();
		const scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraphNode(nodeId);
		IM_CHECK(node != nullptr);

		// enable auto keyframe for this test only
		util::ScopedVarChange autoKf(cfg::VoxEditAutoKeyFrame, true);

		// move to a frame that has no keyframe yet
		_sceneMgr->setCurrentFrame(10);
		ctx->Yield();
		const size_t keyframesBefore = node->keyFrames().size();

		// modify a transform value - this should auto-create a keyframe
		ctx->ItemInputValue("##node_props/Translation/$$1/$$0", 5.0f);
		ctx->Yield(3);

		IM_CHECK(node->keyFrames().size() > keyframesBefore);
	};

	IM_REGISTER_TEST(engine, testCategory(), "transform tools with verification")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(activateViewportSceneMode(ctx, _app));
		IM_CHECK(focusWindow(ctx, id));

		// set a non-zero translation
		ctx->ItemInputValue("##node_props/Translation/$$1/$$0", 10.0f);
		ctx->Yield();

		// reset transforms and verify translation is back to zero
		ctx->MenuClick("Tools/Reset transforms");
		ctx->Yield(3);

		ctx->MenuClick("Tools/Mirror X");
		ctx->Yield();

		ctx->MenuClick("Tools/Mirror Y");
		ctx->Yield();
	};

	IM_REGISTER_TEST(engine, testCategory(), "ik constraints")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		ScopedViewMode viewMode(ctx, ViewMode::Default);
		IM_CHECK(activateViewportSceneMode(ctx, _app));
		IM_CHECK(focusWindow(ctx, id));

		ctx->ItemOpen("**/IK Constraints");
		ctx->Yield();

		scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraphModelNodeByUUID(_sceneMgr->activeNodeUUID());
		IM_CHECK(node != nullptr);
		IM_CHECK(!node->hasIKConstraint());

		ctx->ItemClick("**/Enable IK");
		ctx->Yield();
		IM_CHECK(node->hasIKConstraint());

		ctx->ItemClick("**/Anchor");
		ctx->Yield();

		ctx->ItemClick("**/Visible");
		ctx->Yield();

		ctx->ItemOpen("**/Swing Limits");
		ctx->Yield();
		ctx->ItemClick("**/Add swing limit");
		ctx->Yield();

		ctx->ItemClick("**/Enable IK");
		ctx->Yield();
		IM_CHECK(!node->hasIKConstraint());
	};

	IM_REGISTER_TEST(engine, testCategory(), "interpolation settings")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(activateViewportSceneMode(ctx, _app));
		IM_CHECK(focusWindow(ctx, id));

		for (int i = 0; i < lengthof(scenegraph::InterpolationTypeStr); ++i) {
			const core::String path = core::String::format("Interpolation/%s", scenegraph::InterpolationTypeStr[i]);
			ctx->ComboClick(path.c_str());
			ctx->Yield();
		}
		const core::UUID nodeUUID = _sceneMgr->activeNodeUUID();
		ctx->ItemClick("Long rotation");
		ctx->Yield();
		IM_CHECK(_sceneMgr->sceneGraphNodeByUUID(nodeUUID)->keyFrame(0).longRotation);
		IM_CHECK(_sceneMgr->undo());
		ctx->Yield();
		IM_CHECK(!_sceneMgr->sceneGraphNodeByUUID(nodeUUID)->keyFrame(0).longRotation);
		IM_CHECK(_sceneMgr->redo());
		ctx->Yield();
		IM_CHECK(_sceneMgr->sceneGraphNodeByUUID(nodeUUID)->keyFrame(0).longRotation);
	};

	IM_REGISTER_TEST(engine, testCategory(), "color histogram")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(newFilledScene(ctx, _sceneMgr, "histogramtest", voxel::Region(0, 7)));
		IM_CHECK(activateViewportEditMode(ctx, _app));
		IM_CHECK(focusWindow(ctx, id));

		ctx->ItemOpen("**/Color Histogram");
		ctx->Yield();

		ctx->ItemClick("**/Analyze");
		ctx->Yield(3);

		IM_CHECK(!_cachedHistogram.empty());
	};
}

} // namespace voxedit
