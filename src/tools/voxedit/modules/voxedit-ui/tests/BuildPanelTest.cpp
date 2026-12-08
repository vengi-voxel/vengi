/**
 * @file
 */

#include "../BuildPanel.h"
#include "../WindowTitles.h"
#include "TestUtil.h"
#include "voxedit-util/Config.h"
#include "voxedit-util/SceneManager.h"

namespace voxedit {

void BuildPanel::registerUITests(ImGuiTestEngine *engine, const char *id) {
	IM_REGISTER_TEST(engine, testCategory(), "open and playback controls")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(ensurePanelVisible(ctx, "View/Build", cfg::VoxEditShowBuild));
		IM_CHECK(focusWindow(ctx, TITLE_BUILD));

		ctx->MenuClick("Playback/Pause");
		IM_CHECK(!_playing);
		ctx->MenuClick("Playback/Play");
		IM_CHECK(_playing);
		ctx->MenuClick("Playback/Restart");
		IM_CHECK(_playing);
		IM_CHECK(_progress < 0.05f);

		ctx->MenuAction(ImGuiTestAction_Open, "Playback");
		ctx->ItemClick("//$FOCUSED/Loop");
		IM_CHECK(!_loop);
		ctx->ItemClick("//$FOCUSED/Loop");
		IM_CHECK(_loop);

		IM_CHECK(_mode == voxelrender::buildview::DefaultMode);
		_mode = voxelrender::buildview::BuildMode::Spiral;
		IM_CHECK(_mode == voxelrender::buildview::BuildMode::Spiral);

		ctx->MenuClick("Camera/Fit to model");
		IM_CHECK(_cameraInitialized);
	};

	IM_REGISTER_TEST(engine, testCategory(), "export video dialog")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(ensurePanelVisible(ctx, "View/Build", cfg::VoxEditShowBuild));
		IM_CHECK(focusWindow(ctx, TITLE_BUILD));

		ctx->MenuClick("Export video...");
		ctx->Yield();
		IM_CHECK(cancelSaveFile(ctx));
	};
}

} // namespace voxedit
