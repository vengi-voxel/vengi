/**
 * @file
 */

#include "../ImageAssetPanel.h"
#include "voxedit-ui/Viewport.h"
#include "voxedit-util/SceneManager.h"
#include "TestUtil.h"
#include "../WindowTitles.h"
#include "image/Image.h"
#include "io/BufferedReadWriteStream.h"
#include "io/FormatDescription.h"
#include "util/VarUtil.h"
#include "voxedit-util/Config.h"
#include "io/MemoryReadStream.h"
#include "voxelutil/VolumeVisitor.h"

namespace voxedit {

void ImageAssetPanel::registerUITests(ImGuiTestEngine *engine, const char *id) {
	IM_REGISTER_TEST(engine, testCategory(), "drop image onto data node")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		util::ScopedVarChange showAssets(cfg::VoxEditShowAssets, "true");
		scenegraph::SceneGraphNode target(scenegraph::SceneGraphNodeType::Data);
		target.setName("image drop target");
		target.setProperty("mimetype", io::format::png().mimeType());
		const uint8_t originalPixel[] = {200, 21, 33, 255};
		io::BufferedReadWriteStream original;
		IM_CHECK(image::Image::writePNG(original, originalPixel, 1, 1, 4));
		IM_CHECK(target.setBlobData(original.getBuffer(), original.size()));
		const int nodeId = _sceneMgr->moveNodeToSceneGraph(target, 0);
		IM_CHECK_NE(nodeId, InvalidNodeId);
		const core::UUID uuid = _sceneMgr->sceneGraph().uuid(nodeId);
		const uint8_t rgba[] = {40, 100, 220, 255};
		io::MemoryReadStream input(rgba, sizeof(rgba));
		if (_texturePool->cache().empty()) {
			_images.emplace(image::loadRGBAImageFromStream("data-drop-test.png", input, 1, 1));
			ctx->Yield(2);
		}
		IM_CHECK(focusWindow(ctx, TITLE_SCENEGRAPH));
		IM_CHECK(focusWindow(ctx, id));
		core::String source;
		for (const auto *entry : _texturePool->cache()) {
			if (entry->value && entry->value->isLoaded()) {
				source = "##image-" + entry->key;
				break;
			}
		}
		IM_CHECK(!source.empty());
		ImGuiWindow *window = ImGui::FindWindowByName(id);
		const core::String row = "//" TITLE_SCENEGRAPH "/##nodelist/image drop target##" + uuid.str();
		ctx->ItemDragAndDrop(window->GetID(source.c_str()), row.c_str());
		ctx->Yield();
		IM_CHECK(_dragImage);
		const auto &node = _sceneMgr->sceneGraph().node(uuid);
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

	IM_REGISTER_TEST(engine, testCategory(), "drag drop image")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		if (_texturePool->cache().empty()) {
			ctx->LogInfo("No images found in asset panel");
			return;
		}
		const voxel::RawVolume *volume = _sceneMgr->volume(_sceneMgr->activeNodeUUID());
		IM_CHECK(volume != nullptr);

		const int viewportId = viewportEditMode(ctx, _app);
		IM_CHECK_SILENT(viewportId != -1);
		IM_CHECK(centerOnViewport(ctx, _sceneMgr, viewportId, ImVec2(0, -50)));
		const core::String viewPortId = core::String::format("//%s", Viewport::viewportId(viewportId).c_str());

		int tested = 0;
		for (const auto *entry : _texturePool->cache()) {
			if (!entry->value || !entry->value->isLoaded()) {
				continue;
			}
			IM_CHECK(focusWindow(ctx, id));
			ImGuiWindow *window = ImGui::FindWindowByName(id);
			const core::String source = "##image-" + entry->key;
			ctx->ItemDragAndDrop(window->GetID(source.c_str()), viewPortId.c_str());
			if (++tested == 3) {
				break;
			}
		}
		IM_CHECK(voxelutil::countVoxels(*volume) > 0);
	};
}

} // namespace voxedit
