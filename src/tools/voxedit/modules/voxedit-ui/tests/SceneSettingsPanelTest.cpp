/**
 * @file
 */

#include "../SceneSettingsPanel.h"
#include "TestUtil.h"
#include "io/ScopedTempFile.h"
#include "ui/IMGUIApp.h"
#include "voxedit-ui/WindowTitles.h"
#include "voxedit-util/SceneManager.h"

namespace voxedit {

void SceneSettingsPanel::registerUITests(ImGuiTestEngine *engine, const char *id) {
	IM_REGISTER_TEST(engine, testCategory(), "shading")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(newTemplateScene(ctx, "##templates/##River"));
		IM_CHECK(focusWindow(ctx, id));

		ctx->ComboClick("Shading Mode/Unlit (Pure Colors)");
		ctx->ComboClick("Shading Mode/Lit (No Shadows)");
		ctx->ComboClick("Shading Mode/Shadows");

		changeSlider(ctx, "sunangle/Azimuth", true);
		changeSlider(ctx, "sunangle/Azimuth", false);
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
	};

	IM_REGISTER_TEST(engine, testCategory(), "sun presets")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));

		// enable shadows mode for sun presets to work
		ctx->ComboClick("Shading Mode/Shadows");
		ctx->Yield();
		IM_CHECK_EQ(_shadingMode->intVal(), (int)ShadingMode::Shadows);
		IM_CHECK_EQ(_rendershadow->boolVal(), true);

		ctx->ItemClick("sunangle/Preset: Noon");
		ctx->Yield();
		IM_CHECK_STR_EQ(_sunAngle->strVal().c_str(), "60.00 135.00 0.00");

		ctx->ItemClick("sunangle/Preset: Evening");
		ctx->Yield();
		IM_CHECK_STR_EQ(_sunAngle->strVal().c_str(), "15.00 225.00 0.00");

		ctx->ItemClick("sunangle/Preset: Morning");
		ctx->Yield();
		IM_CHECK_STR_EQ(_sunAngle->strVal().c_str(), "15.00 45.00 0.00");
		ctx->ComboClick("Shading Mode/Unlit (Pure Colors)");
		ctx->Yield();
		const core::String previousAngle = _sunAngle->strVal();
		changeSlider(ctx, "sunangle/Azimuth", true);
		ctx->Yield();
		IM_CHECK_STR_EQ(_sunAngle->strVal().c_str(), previousAngle.c_str());

	};

	IM_REGISTER_TEST(engine, testCategory(), "scene script editor")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));

		ctx->ItemClick("Enable scene script");
		ctx->Yield();
		IM_CHECK_EQ(_sceneMgr->sceneScriptEnabled(), false);
		ctx->ItemClick("Enable scene script");
		ctx->Yield();
		IM_CHECK_EQ(_sceneMgr->sceneScriptEnabled(), true);

		IM_CHECK(_sceneMgr->setSceneScript("function tick() end"));
		ctx->ItemClick("Edit scene script");
		ctx->Yield();
		IM_CHECK(focusWindow(ctx, TITLE_SCENE_SCRIPT_EDITOR));
		const auto &filesystem = _app->filesystem();
		IM_CHECK(filesystem->sysCreateDir(filesystem->homeWritePath("scripts")));
		const core::String filename = "scene-script-ui-" + core::UUID::generate().str() + ".lua";
		const core::String path = filesystem->homeWritePath("scripts/" + filename);
		io::ScopedTempFile cleanup(path);
		IM_CHECK(cleanup.valid());
		ctx->MenuClick("File/Save as");
		IM_CHECK(saveFile(ctx, filename.c_str()));
		const core::String saved = filesystem->load(path);
		IM_CHECK_STR_EQ(saved.trim().c_str(), "function tick() end");
		IM_CHECK(cleanup.remove());
		IM_CHECK(focusWindow(ctx, TITLE_SCENE_SCRIPT_EDITOR));
		ctx->MenuClick("File/Close");
		ctx->Yield();
	};
}

} // namespace voxedit
