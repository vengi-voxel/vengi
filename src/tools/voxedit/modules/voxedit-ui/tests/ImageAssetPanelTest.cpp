/**
 * @file
 */

#include "../ModelAssetPanel.h"
#include "scenegraph/SceneGraphNodeData.h"
#include "../WindowTitles.h"
#include "TestUtil.h"
#include "core/ScopedValue.h"
#include "image/Image.h"
#include "io/BufferedReadWriteStream.h"
#include "io/FormatDescription.h"
#include "io/ScopedTempFile.h"
#include "ui/IMGUIApp.h"
#include "util/VarUtil.h"
#include "voxedit-ui/Viewport.h"
#include "voxedit-util/Config.h"
#include "voxedit-util/SceneManager.h"
#include "voxelutil/VolumeVisitor.h"

namespace voxedit {

static bool writeImage(const io::FilesystemPtr &fs) {
	uint8_t pixels[256 * 4];
	core_memset(pixels, 255, sizeof(pixels));
	io::BufferedReadWriteStream png;
	return image::Image::writePNG(png, pixels, 256, 1, 4) &&
		   fs->homeWrite("browser-images/drag.png", (const uint8_t *)png.getBuffer(), png.size());
}

void ModelAssetPanel::registerImageUITests(ImGuiTestEngine *engine, const char *id) {
	IM_REGISTER_TEST(engine, "imageasset", "drop image onto data node")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		util::ScopedVarChange showAssets(cfg::VoxEditShowAssets, "true");
		scenegraph::SceneGraphNodeData target;
		target.setName("image drop target");
		target.setProperty(scenegraph::PropMimetype, io::format::png().mimeType());
		const uint8_t originalPixel[] = {200, 21, 33, 255};
		io::BufferedReadWriteStream original;
		IM_CHECK(image::Image::writePNG(original, originalPixel, 1, 1, 4));
		IM_CHECK(target.setBlobData(original.getBuffer(), original.size()));
		const int nodeId = _sceneMgr->moveNodeToSceneGraph(target, 0);
		IM_CHECK_NE(nodeId, InvalidNodeId);
		const core::UUID uuid = _sceneMgr->sceneGraph().uuid(nodeId);
		IM_CHECK(focusWindow(ctx, TITLE_SCENEGRAPH));
		const auto &fs = _app->filesystem();
		io::ScopedTempFile cleanup(fs->homeWritePath("browser-images/drag.png"));
		IM_CHECK(cleanup.valid() && writeImage(fs));
		core::ScopedValue<core::String> folder(_imageDir, fs->homeWritePath("browser-images"));
		core::ScopedValue<ModelBrowserState> state(_state, ModelBrowserState{});
		IM_CHECK(focusWindow(ctx, id));
		ctx->ItemClick("###Images");
		ctx->Yield(2);
		IM_CHECK(_state.images());
		IM_CHECK_EQ(_state.matches, 1);
		const core::String row = "//" TITLE_SCENEGRAPH "/##nodelist/image drop target##" + uuid.str();
		ctx->ItemDragAndDrop("**/##image-drag.png", row.c_str());
		ctx->Yield();
		IM_CHECK(_dragImage);
		IM_CHECK_EQ(_dragImage->width(), 256);
		const scenegraph::SceneGraphNodeData &node = scenegraph::toDataNode(_sceneMgr->sceneGraph().node(uuid));
		IM_CHECK(node.imageDataFormat());
		const auto &blob = node.blobData();
		IM_CHECK(blob);
		const image::ImagePtr stored = image::loadImageLimited("test.png", blob->data(), (int)blob->size(),
															 image::MaxEmbeddedImageDimension);
		IM_CHECK(stored);
		IM_CHECK_EQ(stored->width(), _dragImage->width());
		IM_CHECK_EQ(stored->height(), _dragImage->height());
		IM_CHECK_EQ(stored->colorAt(0, 0), _dragImage->colorAt(0, 0));
		IM_CHECK(_sceneMgr->undo());
		const auto &restored = _sceneMgr->sceneGraph().node(uuid).blobData();
		IM_CHECK(restored);
		IM_CHECK_EQ(restored->size(), (size_t)original.size());
		IM_CHECK_EQ(core_memcmp(restored->data(), original.getBuffer(), restored->size()), 0);
	};

	IM_REGISTER_TEST(engine, "imageasset", "image preview and plane")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		util::ScopedVarChange showAssets(cfg::VoxEditShowAssets, "true");
		const auto &fs = _app->filesystem();
		io::ScopedTempFile cleanup(fs->homeWritePath("browser-images/drag.png"));
		IM_CHECK(cleanup.valid() && writeImage(fs));
		core::ScopedValue<core::String> folder(_imageDir, fs->homeWritePath("browser-images"));
		core::ScopedValue<ModelBrowserState> state(_state, ModelBrowserState{});
		IM_CHECK(focusWindow(ctx, id));
		ctx->ItemClick("###Images");
		ctx->Yield(2);
		IM_CHECK(_state.images());
		IM_CHECK_EQ(_state.matches, 1);
		ctx->ItemClick("**/##image-drag.png");
		IM_CHECK(_state.selected.image);
		const core::String key = _state.selected.id();
		for (int i = 0; i < 300 && !_texturePool->has(key); ++i) {
			ctx->Yield();
		}
		IM_CHECK(_texturePool->has(key));
		IM_CHECK_LE(_texturePool->get(key)->width(), 128);
		const size_t before = _sceneMgr->sceneGraph().size();
		ctx->ItemClick("###Ok");
		IM_CHECK(_sceneMgr->sceneGraph().size() > before);
		IM_CHECK(activate(_state.selected, false));
		IM_CHECK_EQ(_sceneMgr->sceneGraph().sceneRegion().getWidthInVoxels(), 256);
		ctx->ItemClick("###On this device");
		IM_CHECK(!_state.hasSelection());
	};

	IM_REGISTER_TEST(engine, "imageasset", "drag drop image")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		util::ScopedVarChange showAssets(cfg::VoxEditShowAssets, "true");
		const voxel::RawVolume *volume = _sceneMgr->volume(_sceneMgr->activeNodeUUID());
		IM_CHECK(volume != nullptr);

		const int viewportId = viewportEditMode(ctx, _app);
		IM_CHECK_SILENT(viewportId != -1);
		IM_CHECK(centerOnViewport(ctx, _sceneMgr, viewportId, ImVec2(0, -50)));
		const core::String viewPortId = core::String::format("//%s", Viewport::viewportId(viewportId).c_str());

		const auto &fs = _app->filesystem();
		io::ScopedTempFile cleanup(fs->homeWritePath("browser-images/drag.png"));
		IM_CHECK(cleanup.valid() && writeImage(fs));
		core::ScopedValue<core::String> folder(_imageDir, fs->homeWritePath("browser-images"));
		core::ScopedValue<ModelBrowserState> state(_state, ModelBrowserState{});
		IM_CHECK(focusWindow(ctx, id));
		ctx->ItemClick("###Images");
		ctx->Yield(2);
		IM_CHECK(_state.images());
		IM_CHECK_EQ(_state.matches, 1);
		ctx->ItemDragAndDrop("**/##image-drag.png", viewPortId.c_str());
		IM_CHECK(voxelutil::countVoxels(*volume) > 0);
	};
}

} // namespace voxedit
