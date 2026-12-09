/**
 * @file
 */

#include "../BuildPanel.h"
#include "../WindowTitles.h"
#include "TestUtil.h"
#include "math/Vec3i.h"
#include "voxel/Voxel.h"
#include "voxedit-util/Config.h"
#include "voxedit-util/SceneManager.h"

namespace voxedit {

void BuildPanel::registerUITests(ImGuiTestEngine *engine, const char *id) {
	auto prepareBuildPanel = [this](ImGuiTestContext *ctx) -> bool {
		IM_CHECK_RETV(prepareUITest(ctx), false);
		auto *model = _sceneMgr->sceneGraphModelNodeByUUID(_sceneMgr->activeNodeUUID());
		IM_CHECK_RETV(model != nullptr, false);
		IM_CHECK_RETV(setVoxel(_sceneMgr, model, math::Vec3i(1), voxel::createVoxel(voxel::VoxelType::Generic, 1)), false);
		IM_CHECK_RETV(ensurePanelVisible(ctx, "View/Build", cfg::VoxEditShowBuild), false);
		IM_CHECK_RETV(focusWindow(ctx, TITLE_BUILD), false);
		ctx->Yield();
		IM_CHECK_RETV(_renderer.voxelCount() == 1, false);
		return true;
	};

	IM_REGISTER_TEST(engine, testCategory(), "open and playback controls")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareBuildPanel(ctx));

		ctx->MenuClick("Playback/Pause");
		IM_CHECK(!_playing);
		ctx->MenuClick("Playback/Play");
		IM_CHECK(_playing);
		_progress = 0.5f;
		ctx->MenuClick("Playback/Restart");
		IM_CHECK(_playing);
		IM_CHECK_LT(_progress, 0.5f);

		ctx->MenuAction(ImGuiTestAction_Open, "Playback");
		ctx->ItemClick("//$FOCUSED/Loop");
		IM_CHECK(!_loop);
		ctx->ItemClick("//$FOCUSED/Loop");
		IM_CHECK(_loop);

		IM_CHECK(_mode == voxelrender::buildview::DefaultMode);
		_mode = voxelrender::buildview::BuildMode::Spiral;
		IM_CHECK(_mode == voxelrender::buildview::BuildMode::Spiral);

		ctx->PopupCloseAll();
		_distance = 80.0f;
		ctx->MenuClick("Camera/Fit to model");
		IM_CHECK(_cameraInitialized);
		IM_CHECK_LT(_distance, 80.0f);
	};

	IM_REGISTER_TEST(engine, testCategory(), "export video dialog")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareBuildPanel(ctx));

		ctx->MenuClick("Export video...");
		ctx->Yield();
		IM_CHECK(cancelSaveFile(ctx));
	};
}

} // namespace voxedit
