/**
 * @file
 */

#include "../SceneSettingsPanel.h"
#include "TestUtil.h"
#include "voxedit-ui/WindowTitles.h"
#include "voxedit-util/SceneManager.h"

namespace voxedit {

void SceneSettingsPanel::registerUITests(ImGuiTestEngine *engine, const char *id) {
	IM_REGISTER_TEST(engine, testCategory(), "shading")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(newTemplateScene(ctx, "River"));
		IM_CHECK(focusWindow(ctx, id));

		ctx->ComboClick("Shading Mode/Unlit (Pure Colors)");
		ctx->ComboClick("Shading Mode/Lit (No Shadows)");
		ctx->ComboClick("Shading Mode/Shadows");
	};

	IM_REGISTER_TEST(engine, testCategory(), "shading modes toggle")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));

		// switch to unlit
		ctx->ComboClick("Shading Mode/Unlit (Pure Colors)");
		ctx->Yield();
		IM_CHECK_EQ(_shadingMode->intVal(), (int)ShadingMode::Unlit);
		IM_CHECK_EQ(_rendershadow->boolVal(), false);

		// switch to lit
		ctx->ComboClick("Shading Mode/Lit (No Shadows)");
		ctx->Yield();
		IM_CHECK_EQ(_shadingMode->intVal(), (int)ShadingMode::Lit);
		IM_CHECK_EQ(_rendershadow->boolVal(), false);

		// switch to shadows
		ctx->ComboClick("Shading Mode/Shadows");
		ctx->Yield();
		IM_CHECK_EQ(_shadingMode->intVal(), (int)ShadingMode::Shadows);
		IM_CHECK_EQ(_rendershadow->boolVal(), true);
		IM_CHECK(usesSceneLights((ShadingMode)_shadingMode->intVal()));
	};

	IM_REGISTER_TEST(engine, testCategory(), "scene script editor")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));

		IM_CHECK(_sceneMgr->setSceneScript("function tick() end"));
		IM_CHECK_EQ(_sceneMgr->sceneScriptEnabled(), false);
		ctx->Yield();
		ctx->ItemClick("Enable scene script");
		ctx->Yield();
		IM_CHECK_EQ(_sceneMgr->sceneScriptEnabled(), true);
		ctx->ItemClick("Enable scene script");
		ctx->Yield();
		IM_CHECK_EQ(_sceneMgr->sceneScriptEnabled(), false);

		IM_CHECK(_sceneMgr->setSceneScript(""));
		ctx->ItemClick("Edit scene script");
		ctx->Yield();
		IM_CHECK(focusWindow(ctx, TITLE_SCENE_SCRIPT_EDITOR));
		ctx->MenuClick("File/Save");
		ctx->Yield();
		const core::String script = _sceneMgr->sceneScript();
		IM_CHECK(script.contains("function tick("));
		IM_CHECK(script.contains("function fixedTick(dt)"));
		ctx->MenuClick("File/Close");
		ctx->Yield();
	};
}

} // namespace voxedit
