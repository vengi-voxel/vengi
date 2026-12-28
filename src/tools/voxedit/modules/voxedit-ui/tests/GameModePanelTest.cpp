/**
 * @file
 */

#include "../GameModePanel.h"
#include "TestUtil.h"
#include "voxedit-ui/MainWindow.h"
#include "voxedit-ui/Viewport.h"
#include "voxedit-ui/WindowTitles.h"
#include "voxedit-util/SceneManager.h"
#include "voxel/RawVolume.h"

namespace voxedit {

void GameModePanel::registerUITests(ImGuiTestEngine *engine, const char *id) {
	IM_REGISTER_TEST(engine, testCategory(), "togglegamemode")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));
		const Viewport *viewport = _mainWindow->activeViewport();
		IM_CHECK(viewport != nullptr);
		const video::CameraRotationType rotation = viewport->camera().rotationType();
		const bool initialState = _firstPersonEnabled;
		const bool initialClipping = _clipping->boolVal();
		const bool initialGravity = _applyGravity->boolVal();
		scenegraph::SceneGraph &graph = _sceneMgr->sceneGraph();
		scenegraph::SceneGraphNode &model = graph.node(graph.activeNode());
		model.setPhysicsBodyType(scenegraph::PhysicsBodyType::Kinematic);
		const float height = graph.transformForFrame(model, 0).worldTranslation().y;
		IM_CHECK(!graph.hasScript());
		IM_CHECK(!graph.physics().enabled());
		ctx->ItemClick("//###gamemodepanel/Physics simulation");
		ctx->Yield(8);
		IM_CHECK(graph.physics().enabled());
		IM_CHECK(graph.transformForFrame(model, 0).worldTranslation().y < height);
		IM_CHECK_EQ(_firstPersonEnabled, initialState);
		IM_CHECK_EQ(_clipping->boolVal(), initialClipping);
		IM_CHECK_EQ(_applyGravity->boolVal(), initialGravity);
		IM_CHECK(viewport->camera().rotationType() == rotation);
		ctx->ItemClick("//###gamemodepanel/###First-person controls");
		IM_CHECK(_firstPersonEnabled != initialState);
		IM_CHECK(graph.physics().enabled());
		ctx->ItemClick("//###gamemodepanel/###First-person controls");
		IM_CHECK_EQ(_firstPersonEnabled, initialState);
		IM_CHECK(graph.physics().enabled());
		ctx->ItemClick("//###gamemodepanel/Physics simulation");
		IM_CHECK(!graph.physics().enabled());
		IM_CHECK_EQ(graph.transformForFrame(model, 0).worldTranslation().y, height);
		IM_CHECK_EQ(_clipping->boolVal(), initialClipping);
		IM_CHECK_EQ(_applyGravity->boolVal(), initialGravity);
	};
	IM_REGISTER_TEST(engine, testCategory(), "fallingparts")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));
		scenegraph::SceneGraph &graph = _sceneMgr->sceneGraph();
		scenegraph::SceneGraphNode &model = graph.node(graph.activeNode());
		model.setPhysicsBodyType(scenegraph::PhysicsBodyType::Static);
		model.volume()->setVoxel(12, 16, 12, voxel::Voxel(voxel::VoxelType::Generic, 1));
		IM_CHECK(!graph.hasScript());
		ctx->ItemClick("//###gamemodepanel/Physics simulation");
		IM_CHECK(!_sceneMgr->fallingPartsEnabled());
		ctx->ItemClick("//###gamemodepanel/Falling parts");
		ctx->Yield(8);
		IM_CHECK(_sceneMgr->fallingPartsEnabled());
		const scenegraph::SceneGraph &preview = _sceneMgr->previewScene();
		IM_CHECK_EQ(preview.node(model.id()).children().size(), 1u);
		IM_CHECK(model.children().empty());
		ctx->ItemClick("//###gamemodepanel/Physics simulation");
		ctx->Yield();
		IM_CHECK(!_sceneMgr->fallingPartsEnabled());
		IM_CHECK(&_sceneMgr->previewScene() == &graph);
		IM_CHECK_EQ(model.volume()->voxel(12, 16, 12).getColor(), 1u);
	};

	IM_REGISTER_TEST(engine, testCategory(), "preset minecraft")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));
		// Enable first-person controls to edit the preset.
		if (!_firstPersonEnabled) {
			ctx->ItemClick("//###gamemodepanel/###First-person controls");
		}
		IM_CHECK(_firstPersonEnabled);
		ctx->ItemClick("Minecraft");
		ctx->Yield();
		IM_CHECK_EQ(_bodyHeight->floatVal(), 1.8f);
		// Turn off first-person controls.
		ctx->ItemClick("//###gamemodepanel/###First-person controls");
	};

	IM_REGISTER_TEST(engine, testCategory(), "preset ace of spades")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));
		if (!_firstPersonEnabled) {
			ctx->ItemClick("//###gamemodepanel/###First-person controls");
		}
		IM_CHECK(_firstPersonEnabled);
		ctx->ItemClick("Ace Of Spades");
		ctx->Yield();
		IM_CHECK_EQ(_bodyHeight->floatVal(), 2.8f);
		ctx->ItemClick("//###gamemodepanel/###First-person controls");
	};

	IM_REGISTER_TEST(engine, testCategory(), "preset teardown")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));
		if (!_firstPersonEnabled) {
			ctx->ItemClick("//###gamemodepanel/###First-person controls");
		}
		IM_CHECK(_firstPersonEnabled);
		ctx->ItemClick("Teardown");
		ctx->Yield();
		IM_CHECK_EQ(_bodyHeight->floatVal(), 18.8f);
		ctx->ItemClick("//###gamemodepanel/###First-person controls");
	};

	IM_REGISTER_TEST(engine, testCategory(), "float inputs")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));
		if (!_firstPersonEnabled) {
			ctx->ItemClick("//###gamemodepanel/###First-person controls");
		}
		IM_CHECK(_firstPersonEnabled);

		ctx->ItemInputValue("Movement speed", 42.0f);
		IM_CHECK_EQ(_movementSpeed->floatVal(), 42.0f);

		ctx->ItemInputValue("Sprint multiplier", 5.0f);
		IM_CHECK_EQ(_sprintMultiplier->floatVal(), 5.0f);

		ctx->ItemInputValue("Jump velocity", 12.0f);
		IM_CHECK_EQ(_jumpVelocity->floatVal(), 12.0f);

		ctx->ItemClick("//###gamemodepanel/###First-person controls");
	};
}

} // namespace voxedit
