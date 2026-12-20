/**
 * @file
 */

#include "../ModelAssetPanel.h"
#include "TestUtil.h"
#include "../Viewport.h"
#include "core/ScopedValue.h"
#include "util/VarUtil.h"
#include "voxedit-util/Config.h"
#include "image/Image.h"
#include "io/FileStream.h"
#include "io/ScopedTempFile.h"
#include "ui/IMGUIApp.h"

namespace voxedit {

void ModelAssetPanel::registerUITests(ImGuiTestEngine *engine, const char *id) {
	registerImageUITests(engine, id);
	// Leave room for the results below the browser controls on small displays.
	const auto openBrowser = [id](ImGuiTestContext *ctx) {
		ctx->SetRef("");
		ctx->DockClear(id, nullptr);
		ctx->WindowResize(id, ImVec2(480, 440));
		ctx->WindowMove(id, ImVec2(20, 40));
		return focusWindow(ctx, id);
	};
	IM_REGISTER_TEST(engine, testCategory(), "local browser and explicit online access")->TestFunc =
		[=](ImGuiTestContext *ctx) {
			IM_CHECK(prepareUITest(ctx));
			IM_CHECK(openBrowser(ctx));
			IM_CHECK(!_state.online());
			IM_CHECK(!_collectionMgr->loadingCatalog());
			IM_CHECK_EQ(_collectionMgr->sources().size(), 1u);
			ctx->ItemClick("###Online collections");
			IM_CHECK(ctx->ItemExists("**/Load catalog"));
			IM_CHECK(!_collectionMgr->loadingCatalog());
			IM_CHECK_EQ(_collectionMgr->sources().size(), 1u);
			ctx->ItemClick("###On this device");
			ctx->ItemInputValue("##search", "aquarium");
			ctx->ItemClick("###view");
			IM_CHECK(_state.list);
			ctx->ItemClick("**/##Aquarium");
			IM_CHECK(_state.selected.name == "Aquarium");
			const size_t before = _sceneMgr->sceneGraph().size();
			ctx->ItemClick("###Ok");
			IM_CHECK(_sceneMgr->sceneGraph().size() > before);
			_state = {};
		};
	IM_REGISTER_TEST(engine, testCategory(), "browse local subfolders")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));
		const core::String original = _collectionMgr->localDir();
		const core::String root = _app->filesystem()->homeWritePath("browser-folders");
		const core::String birds = root + "/Animals/Birds";
		const core::String owls = birds + "/Owls";
		IM_CHECK(io::Filesystem::sysIsReadableDir(owls) || io::Filesystem::sysCreateDir(owls));
		const core::String sibling = root + "/Plants";
		IM_CHECK(io::Filesystem::sysIsReadableDir(sibling) || io::Filesystem::sysCreateDir(sibling));
		_collectionMgr->setLocalDir(root);
		_state = {};
		ctx->Yield(2);
		IM_CHECK(!ctx->ItemExists("###Up"));
		IM_CHECK(_state.baseDir == root);
		IM_CHECK(ctx->ItemExists("**/###Plants"));
		ctx->ItemClick("**/###Animals");
		IM_CHECK(_state.subdir == "Animals");
		IM_CHECK(!_state.hasSelection());
		ctx->ItemClick("###view");
		ctx->ItemClick("**/###Birds");
		IM_CHECK(_state.subdir == "Animals/Birds");
		IM_CHECK(_collectionMgr->localDir() == root);
		ctx->ItemClick("**/###Owls");
		IM_CHECK(_state.subdir == "Animals/Birds/Owls");
		IM_CHECK(!ctx->ItemExists("**/browser-folders"));
		ctx->ItemClick("**/Animals");
		IM_CHECK(_state.subdir == "Animals");
		ctx->ItemClick("###Up");
		IM_CHECK(_state.subdir.empty());
		ctx->Yield(2);
		IM_CHECK(!ctx->ItemExists("###Up"));
		IM_CHECK(_state.baseDir == root);
		ctx->ItemClick("**/###Plants");
		IM_CHECK(_state.subdir == "Plants");
		ctx->ItemClick("###assetRoot");
		ctx->Yield(2);
		IM_CHECK(_state.subdir.empty());
		IM_CHECK(!ctx->ItemExists("###assetRoot"));
		ctx->ItemClick("**/###Plants");
		_collectionMgr->setLocalDir(birds);
		ctx->Yield(2);
		IM_CHECK(_state.subdir.empty());
		IM_CHECK(!ctx->ItemExists("###Up"));
		_collectionMgr->setLocalDir(original);
		_state = {};
	};
	IM_REGISTER_TEST(engine, testCategory(), "automatic visible thumbnails")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));
		const auto &fs = _app->filesystem();
		io::FileStream data(fs->open("test.kvx"));
		IM_CHECK(data.size() > 0);
		const core::String original = _collectionMgr->localDir();
		const core::String root = "browser thumbnails";
		const core::String first = root + "/first.KVX";
		const core::String second = root + "/second.KVX";
		io::ScopedTempFile firstFile(fs->homeWritePath(first));
		io::ScopedTempFile secondFile(fs->homeWritePath(second));
		IM_CHECK(firstFile.valid() && secondFile.valid());
		IM_CHECK(fs->homeWrite(first, data) == data.size());
		data.seek(0);
		IM_CHECK(fs->homeWrite(second, data) == data.size());
		_collectionMgr->setLocalDir(fs->homeWritePath(root));
		IM_CHECK(_collectionMgr->local());
		const auto &folder = _collectionMgr->localFolder("");
		IM_CHECK_EQ(folder.files.size(), 2u);
		const File &visible = folder.files[0];
		const File &hidden = folder.files[1];
		io::ScopedTempFile cache(fs->homeWritePath(visible.thumbnailFile()));
		io::ScopedTempFile otherCache(fs->homeWritePath(hidden.thumbnailFile()));
		IM_CHECK(cache.valid() && otherCache.valid());
		_state = {};
		_state.baseDir = _collectionMgr->localDir();
		_state.query = visible.name;
		for (int i = 0; i < 300 && !_texturePool->has(visible.id()); ++i) {
			ctx->Yield();
		}
		IM_CHECK(_texturePool->has(visible.id()));
		IM_CHECK(!_texturePool->has(hidden.id()));
		IM_CHECK(!fs->exists(otherCache.path()));
		IM_CHECK(!fs->exists(visible.fullPath + ".png"));
		const image::ImagePtr preview = image::loadImage(cache.path());
		IM_CHECK(preview && preview->isLoaded());
		IM_CHECK(preview->width() > 0 && preview->height() > 0);
		_state.list = true;
		_state.query = hidden.name;
		for (int i = 0; i < 300 && !_texturePool->has(hidden.id()); ++i) {
			ctx->Yield();
		}
		IM_CHECK(_texturePool->has(hidden.id()));
		IM_CHECK(fs->exists(otherCache.path()));
		_collectionMgr->setLocalDir(original);
		_state = {};
	};
	IM_REGISTER_TEST(engine, testCategory(), "local model creates untitled copy")->TestFunc =
		[=](ImGuiTestContext *ctx) {
			IM_CHECK(prepareUITest(ctx));
			IM_CHECK(activate(_templates.front(), false));
			const size_t expected = _sceneMgr->sceneGraph().size();
			File model;
			model.source = LOCAL_SOURCE;
			model.name = "browser-copy.vengi";
			model.fullPath = _app->filesystem()->homeWritePath(model.name);
			model.downloaded = true;
			io::ScopedTempFile cleanup(model.fullPath);
			IM_CHECK(cleanup.valid());
			io::FileDescription desc;
			desc.set(model.fullPath);
			IM_CHECK(_sceneMgr->save(desc));
			IM_CHECK(!_sceneMgr->filename().empty());
			IM_CHECK(activate(model, false));
			IM_CHECK(_sceneMgr->filename().empty());
			IM_CHECK_EQ(_sceneMgr->sceneGraph().size(), expected);
		};
	IM_REGISTER_TEST(engine, testCategory(), "drag model preview")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		util::ScopedVarChange showAssets(cfg::VoxEditShowAssets, "true");
		core::ScopedValue<ModelBrowserState> state(_state, ModelBrowserState{});
		IM_CHECK(newFilledScene(ctx, _sceneMgr, "drop"));
		const scenegraph::SceneGraph &graph = _sceneMgr->sceneGraph();
		const size_t before = graph.nodes().size();
		const int parent = graph.activeNode();
		IM_CHECK(openBrowser(ctx));
		_state.localSource = ModelBrowserState::Templates;
		_state.query = "hawk";
		_state.list = true;
		ctx->Yield(3);
		IM_CHECK_EQ(_state.matches, 1);
		for (int i = 0; i < 3; ++i) {
			const int viewport = i == 2 ? viewportEditMode(ctx, _app) : viewportSceneMode(ctx, _app);
			const ImVec2 pos = ctx->ItemInfo("**/##Hawk").RectClipped.GetCenter();
			ctx->MouseMoveToPos(pos);
			ctx->MouseDown(0);
			ctx->Yield();
			ctx->MouseLiftDragThreshold();
			IM_CHECK(centerOnViewport(ctx, _sceneMgr, viewport));
			ctx->Yield(3);
			IM_CHECK(!_dragModel.empty());
			IM_CHECK_EQ(graph.nodes().size(), before);
			if (i == 0) {
				ctx->MouseMoveToPos(pos);
			}
			ctx->MouseUp(0);
			ctx->Yield(3);
			IM_CHECK(_dragModel.empty());
			if (i != 0) {
				IM_CHECK_EQ(graph.node(parent).children().size(), 1u);
				const scenegraph::SceneGraphNode &group = graph.node(graph.node(parent).children().front());
				IM_CHECK(group.isGroupNode());
				IM_CHECK(!group.children().empty());
				IM_CHECK(_sceneMgr->undo());
			}
			IM_CHECK_EQ(graph.nodes().size(), before);
		}
	};
}

} // namespace voxedit
