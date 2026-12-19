/**
 * @file
 */

#include "../SceneGraphPanel.h"
#include "command/CommandHandler.h"
#include "core/Var.h"
#include "image/Image.h"
#include "io/BufferedReadWriteStream.h"
#include "io/Filesystem.h"
#include "io/FormatDescription.h"
#include "scenegraph/SceneGraphNodeProperties.h"
#include "util/VarUtil.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNode.h"
#include "scenegraph/SceneGraphNodeData.h"
#include "scenegraph/SceneGraphNodeType.h"
#include "voxel/RawVolume.h"
#include "voxedit-util/Config.h"
#include "voxedit-util/SceneManager.h"
#include "TestUtil.h"
#include "../WindowTitles.h"
#include "math/Vec3i.h"

namespace voxedit {

static void contextMenuForNode(const SceneManagerPtr &sceneMgr, ImGuiTestContext *ctx, int nodeId, const char *uiId) {
	const scenegraph::SceneGraphNode *node = sceneMgr->sceneGraphNode(nodeId);
	IM_CHECK(node != nullptr);
	const core::String uiNodeId = "##nodelist/" + node->uuid().str() + "/###node";
	// move to the node and open the context menu
	ctx->MouseMove(uiNodeId.c_str());
	ctx->MouseClick(ImGuiMouseButton_Right);
	const core::String clickId = core::String::format("//$FOCUSED/%s", uiId);
	ctx->MenuClick(clickId.c_str());
}

void SceneGraphPanel::registerUITests(ImGuiTestEngine *engine, const char *id) {
	IM_REGISTER_TEST(engine, testCategory(), "preview embedded image data")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));
		const uint8_t pixels[] = {255, 80, 20, 255, 20, 80, 255, 255};
		io::BufferedReadWriteStream png;
		IM_CHECK(image::Image::writePNG(png, pixels, 2, 1, 4));
		IM_CHECK(!image::loadImageLimited("preview.png", png.getBuffer(), (int)png.size(), 1));
		scenegraph::SceneGraphNodeData sprite;
		sprite.setName("test sprite");
		sprite.setProperty(scenegraph::PropMimetype, io::format::png().mimeType());
		IM_CHECK(sprite.setBlobData(png.getBuffer(), png.size()));
		const int nodeId = _sceneMgr->moveNodeToSceneGraph(sprite, 0);
		IM_CHECK_NE(nodeId, InvalidNodeId);
		const core::UUID uuid = _sceneMgr->sceneGraph().uuid(nodeId);
		scenegraph::SceneGraphNodeData copySource;
		copySource.setName("copy source");
		copySource.setProperty(scenegraph::PropMimetype, io::format::png().mimeType());
		io::BufferedReadWriteStream square;
		IM_CHECK(image::Image::writePNG(square, pixels, 1, 1, 4));
		IM_CHECK(copySource.setBlobData(square.getBuffer(), square.size()));
		const int sourceId = _sceneMgr->moveNodeToSceneGraph(copySource, 0);
		IM_CHECK_NE(sourceId, InvalidNodeId);
		const core::UUID sourceUUID = _sceneMgr->sceneGraph().uuid(sourceId);
		ctx->Yield();
		const core::String row = "##nodelist/" + uuid.str() + "/###node";
		ctx->ItemDoubleClick(row.c_str());
		ctx->Yield();
		IM_CHECK_EQ(_sceneMgr->sceneGraph().activeNodeUUID(), uuid);
		IM_CHECK(focusWindow(ctx, "###dataImagePreview"));
		IM_CHECK(_imageTexture);
		IM_CHECK_EQ(_imageTexture->width(), 2);
		IM_CHECK_EQ(_imageTexture->height(), 1);
		IM_CHECK_EQ(_imageTexture->image()->colorAt(1, 0), color::RGBA(20, 80, 255, 255));
		const core::String sourceItem = "Copy image from/copy source##" + sourceUUID.str();
		ctx->ComboClick(sourceItem.c_str());
		ctx->Yield(2);
		IM_CHECK_EQ(_imageTexture->width(), 1);
		IM_CHECK_EQ(_imageTexture->image()->colorAt(0, 0), color::RGBA(255, 80, 20, 255));
		IM_CHECK(_sceneMgr->undo());
		ctx->Yield();
		IM_CHECK_EQ(_imageTexture->width(), 2);
		IM_CHECK(_sceneMgr->undo());
		IM_CHECK(_sceneMgr->undo());
		ctx->Yield();
		IM_CHECK(!_imagePreviewOpen);
		IM_CHECK(!_imageTexture);
	};

	IM_REGISTER_TEST(engine, testCategory(), "edit embedded audio data")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));
		const io::FilePtr wav = _app->filesystem()->open("chat-ping.wav");
		const long length = wav->length();
		IM_CHECK_GT(length, 0);
		auto blob = core::make_shared<scenegraph::BlobData>((size_t)length);
		IM_CHECK_EQ(wav->read(blob->data(), (int)length), length);

		scenegraph::SceneGraphNodeData clip;
		clip.setName("test audio");
		clip.setProperty(scenegraph::PropMimetype, io::format::audio()[0].mimeType());
		clip.setBlobData(blob);
		const core::UUID uuid = clip.uuid();
		IM_CHECK_NE(_sceneMgr->moveNodeToSceneGraph(clip, 0), InvalidNodeId);
		ctx->Yield();
		const core::String row = "##nodelist/" + uuid.str() + "/###node";
		ctx->ItemDoubleClick(row.c_str());
		ctx->Yield();
		IM_CHECK_EQ(_sceneMgr->activeNodeUUID(), uuid);
		IM_CHECK(focusWindow(ctx, "###dataAudioEditor"));
		ctx->ItemClick("Loop");
		IM_CHECK(scenegraph::toDataNode(_sceneMgr->sceneGraph().node(uuid)).audioLoop());
		ctx->ItemClick("Ambient");
		IM_CHECK_EQ(_sceneMgr->sceneGraph().node(uuid).property(scenegraph::PropRole), "ambient");
		ctx->Yield();
		ctx->ComboClick("Falloff/Quadratic");
		IM_CHECK_EQ(_sceneMgr->sceneGraph().node(uuid).property(scenegraph::PropAudioFalloff), "quadratic");
		IM_CHECK(_sceneMgr->undo());
		IM_CHECK(_sceneMgr->sceneGraph().node(uuid).property(scenegraph::PropAudioFalloff).empty());
		const auto &stored = _sceneMgr->sceneGraph().node(uuid).blobData();
		IM_CHECK(stored);
		IM_CHECK_EQ(stored->size(), blob->size());
		IM_CHECK_EQ(core_memcmp(stored->data(), blob->data(), blob->size()), 0);
		ctx->ItemInputValue("Channel", "engine");
		IM_CHECK_EQ(_sceneMgr->sceneGraph().node(uuid).property(scenegraph::PropAudioChannel), "engine");
		IM_CHECK(_sceneMgr->undo());
		IM_CHECK(_sceneMgr->sceneGraph().node(uuid).property(scenegraph::PropAudioChannel).empty());
		ctx->ItemClick("Play sound");
		ctx->ItemClick("Stop sound");
		ctx->WindowClose("");
	};

	IM_REGISTER_TEST(engine, testCategory(), "import embedded data file")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));
		scenegraph::SceneGraph &graph = _sceneMgr->sceneGraph();
		const int model = graph.activeNode();
		contextMenuForNode(_sceneMgr, ctx, model, "Add new Data node");
		ctx->Yield();
		const scenegraph::SceneGraphNode &emptyData = graph.node(graph.activeNode());
		IM_CHECK(emptyData.isDataNode());
		IM_CHECK(!emptyData.hasBlobData());
		IM_CHECK_EQ(emptyData.parentUUID(), graph.root().uuid());
		IM_CHECK(_sceneMgr->undo());
		IM_CHECK_EQ(graph.size(scenegraph::SceneGraphNodeType::Data), (size_t)0);
		IM_CHECK(focusWindow(ctx, id));
		const io::FilesystemPtr &fs = _app->filesystem();
		// Keep the test file visible even when the file dialog clips a long directory listing.
		const core::String directory = "data-import-" + core::UUID::generate().str();
		const core::String name = "rules";
		const core::String fileName = name + ".lua";
		const core::String source = "return { 42 }";
		IM_CHECK(fs->homeWrite(directory + "/" + fileName, source));
		util::ScopedVarChange restoreDir(cfg::UILastDirectory, fs->homeWritePath(directory));
		contextMenuForNode(_sceneMgr, ctx, model, "Import Data from file");
		IM_CHECK(focusWindow(ctx, "Select a file"));
		const core::String row = "**/" + fileName;
		ctx->ItemClick(row.c_str());
		ctx->ItemClick("Open");
		ctx->Yield(2);
		IM_CHECK(io::Filesystem::sysRemoveFile(fs->homeWritePath(directory + "/" + fileName)));
		IM_CHECK(io::Filesystem::sysRemoveDir(fs->homeWritePath(directory)));
		const scenegraph::SceneGraphNodeData *node = graph.rootDataNode(name);
		IM_CHECK(node != nullptr);
		IM_CHECK(node->isSceneScriptModule());
		IM_CHECK_EQ(node->uuid(), graph.activeNodeUUID());
		const auto &blob = node->blobData();
		IM_CHECK_EQ(core::String((const char *)blob->data(), blob->size()), source);
		IM_CHECK(_sceneMgr->undo());
		IM_CHECK(graph.rootDataNode(name) == nullptr);
	};

	IM_REGISTER_TEST(engine, testCategory(), "edit embedded lua data")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));
		IM_CHECK(_sceneMgr->setSceneScript("function tick() end"));
		scenegraph::SceneGraphNodeData module;
		module.setName("test module");
		module.setProperty(scenegraph::PropMimetype, io::format::lua()->mimeType());
		module.setProperty(scenegraph::PropRole, "scene-module");
		const core::String source = "return {}";
		IM_CHECK(module.setBlobData(source.c_str(), source.size()));
		const int nodeId = _sceneMgr->moveNodeToSceneGraph(module, 0);
		IM_CHECK_NE(nodeId, InvalidNodeId);
		const core::UUID uuid = _sceneMgr->sceneGraph().uuid(nodeId);
		_sceneMgr->setSceneScriptEnabled(true);
		IM_CHECK(_sceneMgr->sceneScriptEnabled());
		ctx->Yield();
		const core::String row = "##nodelist/" + uuid.str() + "/###node";
		ctx->ItemDoubleClick(row.c_str());
		ctx->Yield();
		IM_CHECK_EQ(_sceneMgr->sceneGraph().activeNodeUUID(), uuid);
		IM_CHECK(focusWindow(ctx, "###dataLuaEditor"));
		_luaEditor.setText("return { 42 }");
		ctx->MenuClick("File/Save");
		ctx->Yield();
		const auto &blob = _sceneMgr->sceneGraph().node(uuid).blobData();
		IM_CHECK(blob);
		const core::String stored((const char *)blob->data(), blob->size());
		IM_CHECK(stored.contains("42"));
		IM_CHECK(!_sceneMgr->sceneScriptEnabled());
		IM_CHECK(_sceneMgr->undo());
		const auto &restored = _sceneMgr->sceneGraph().node(uuid).blobData();
		IM_CHECK(restored);
		IM_CHECK_EQ(core::String((const char *)restored->data(), restored->size()), source);
		ctx->MenuClick("File/Close");
	};

	IM_REGISTER_TEST(engine, testCategory(), "context menu")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));

		scenegraph::SceneGraph &sceneGraph = _sceneMgr->sceneGraph();

		// duplicate the node
		const int beforeDuplicate = sceneGraph.size(scenegraph::SceneGraphNodeType::Model);
		contextMenuForNode(_sceneMgr, ctx, sceneGraph.activeNode(), "Duplicate");
		const int afterDuplicate = sceneGraph.size(scenegraph::SceneGraphNodeType::Model);
		IM_CHECK(afterDuplicate == beforeDuplicate + 1);

		// rename the node
		contextMenuForNode(_sceneMgr, ctx, sceneGraph.activeNode(), "Rename");
		IM_CHECK(focusWindow(ctx, POPUP_TITLE_RENAME_NODE));
		ctx->ItemInputValue("Name", "automated ui test rename");
		ctx->Yield();
		IM_CHECK(focusWindow(ctx, id)); // back to the scene graph panel

		// create reference
		const int beforeReference = sceneGraph.size(scenegraph::SceneGraphNodeType::ModelReference);
		contextMenuForNode(_sceneMgr, ctx, sceneGraph.activeNode(), "Create reference");
		const int afterReference = sceneGraph.size(scenegraph::SceneGraphNodeType::ModelReference);
		IM_CHECK(afterReference == beforeReference + 1);

		// delete the reference again
		const int beforeDelete = sceneGraph.size(scenegraph::SceneGraphNodeType::ModelReference);
		contextMenuForNode(_sceneMgr, ctx, sceneGraph.activeNode(), "Delete");
		const int afterDelete = sceneGraph.size(scenegraph::SceneGraphNodeType::ModelReference);
		IM_CHECK(afterDelete == beforeDelete - 1);

		// merge all
		contextMenuForNode(_sceneMgr, ctx, sceneGraph.activeNode(), "Merge all");
		const int afterMerge = sceneGraph.size(scenegraph::SceneGraphNodeType::Model);
		IM_CHECK(afterMerge == 1);
	};

	IM_REGISTER_TEST(engine, testCategory(), "context menu bake and stamp")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));

		scenegraph::SceneGraph &sceneGraph = _sceneMgr->sceneGraph();

		// bake transform
		contextMenuForNode(_sceneMgr, ctx, sceneGraph.activeNode(), "Bake transform");
		ctx->Yield();

		// use as stamp
		contextMenuForNode(_sceneMgr, ctx, sceneGraph.activeNode(), "Use as stamp");
		ctx->Yield();

		// save the model node (modelsave saves directly to a file, no dialog)
		contextMenuForNode(_sceneMgr, ctx, sceneGraph.activeNode(), "Save");
		ctx->Yield();
	};

	IM_REGISTER_TEST(engine, testCategory(), "context menu add nodes")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));

		scenegraph::SceneGraph &sceneGraph = _sceneMgr->sceneGraph();

		// add new model via context menu
		const int modelsBefore = sceneGraph.size(scenegraph::SceneGraphNodeType::Model);
		contextMenuForNode(_sceneMgr, ctx, sceneGraph.activeNode(), "Add new model");
		ctx->Yield();
		IM_CHECK(focusWindow(ctx, POPUP_TITLE_MODEL_NODE_SETTINGS));
		ctx->ItemInputValue("##modelsettingsname", "context menu model");
		ctx->ItemClick("###Ok");
		ctx->Yield();
		IM_CHECK(focusWindow(ctx, id));
		const int modelsAfter = sceneGraph.size(scenegraph::SceneGraphNodeType::Model);
		IM_CHECK_EQ(modelsAfter, modelsBefore + 1);

		// add new group via context menu
		const int groupsBefore = sceneGraph.size(scenegraph::SceneGraphNodeType::Group);
		contextMenuForNode(_sceneMgr, ctx, sceneGraph.activeNode(), "Add new group");
		ctx->Yield();
		const int groupsAfter = sceneGraph.size(scenegraph::SceneGraphNodeType::Group);
		IM_CHECK_EQ(groupsAfter, groupsBefore + 1);

		// add new camera via context menu
		const int camerasBefore = sceneGraph.size(scenegraph::SceneGraphNodeType::Camera);
		contextMenuForNode(_sceneMgr, ctx, sceneGraph.activeNode(), "Add new camera");
		ctx->Yield();
		const int camerasAfter = sceneGraph.size(scenegraph::SceneGraphNodeType::Camera);
		IM_CHECK_EQ(camerasAfter, camerasBefore + 1);

		// add new point via context menu
		const int pointsBefore = sceneGraph.size(scenegraph::SceneGraphNodeType::Point);
		contextMenuForNode(_sceneMgr, ctx, sceneGraph.activeNode(), "Add new point");
		ctx->Yield();
		const int pointsAfter = sceneGraph.size(scenegraph::SceneGraphNodeType::Point);
		IM_CHECK_EQ(pointsAfter, pointsBefore + 1);

		const int parentId = sceneGraph.activeNode();
		const size_t emittersBefore = sceneGraph.size(scenegraph::SceneGraphNodeType::ParticleEmitter);
		contextMenuForNode(_sceneMgr, ctx, parentId, "Add new particle emitter node");
		ctx->Yield(2);
		IM_CHECK_EQ(sceneGraph.size(scenegraph::SceneGraphNodeType::ParticleEmitter), emittersBefore + 1);
		const scenegraph::SceneGraphNode &emitter = sceneGraph.node(sceneGraph.activeNode());
		IM_CHECK(emitter.isParticleEmitterNode());
		IM_CHECK(sceneGraph.parentNode(emitter)->id() == parentId);
		_sceneMgr->undo();
		IM_CHECK_EQ(sceneGraph.size(scenegraph::SceneGraphNodeType::ParticleEmitter), emittersBefore);

	};

	IM_REGISTER_TEST(engine, testCategory(), "context menu merge visible locked")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));
		IM_CHECK(newFilledScene(ctx, _sceneMgr, "scenegraphmerge"));

		scenegraph::SceneGraph &sceneGraph = _sceneMgr->sceneGraph();

		// duplicate node to have multiple nodes
		contextMenuForNode(_sceneMgr, ctx, sceneGraph.activeNode(), "Duplicate");
		IM_CHECK_EQ(sceneGraph.size(scenegraph::SceneGraphNodeType::Model), (size_t)2);

		// merge visible
		contextMenuForNode(_sceneMgr, ctx, sceneGraph.activeNode(), "Merge visible");
		ctx->Yield();
		IM_CHECK_EQ(sceneGraph.size(scenegraph::SceneGraphNodeType::Model), (size_t)1);
	};

	IM_REGISTER_TEST(engine, testCategory(), "model node")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));

		scenegraph::SceneGraph &sceneGraph = _sceneMgr->sceneGraph();

		const int before = sceneGraph.size(scenegraph::SceneGraphNodeType::Model);
		ctx->ItemClick("toolbar/###button0");
		ctx->Yield();

		IM_CHECK(focusWindow(ctx, POPUP_TITLE_MODEL_NODE_SETTINGS));
		ctx->ItemInputValue("##modelsettingsname", "automated ui test node");
		ctx->ItemClick("###Ok");
		ctx->Yield();

		const int after = sceneGraph.size(scenegraph::SceneGraphNodeType::Model);
		IM_CHECK(after == before + 1);
	};

	IM_REGISTER_TEST(engine, testCategory(), "group node")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));

		scenegraph::SceneGraph &sceneGraph = _sceneMgr->sceneGraph();

		const int before = sceneGraph.size(scenegraph::SceneGraphNodeType::Group);
		ctx->ItemClick("toolbar/###button2");
		ctx->Yield();
		const int after = sceneGraph.size(scenegraph::SceneGraphNodeType::Group);
		IM_CHECK(after == before + 1);
	};

	IM_REGISTER_TEST(engine, testCategory(), "context menu hide show")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));

		scenegraph::SceneGraph &sceneGraph = _sceneMgr->sceneGraph();

		const int firstNodeId = sceneGraph.activeNode();

		// duplicate node to have multiple nodes
		contextMenuForNode(_sceneMgr, ctx, sceneGraph.activeNode(), "Duplicate");
		IM_CHECK_EQ(sceneGraph.size(scenegraph::SceneGraphNodeType::Model), (size_t)2);
		const int secondNodeId = sceneGraph.activeNode();

		// hide others
		contextMenuForNode(_sceneMgr, ctx, sceneGraph.activeNode(), "Hide others");
		ctx->Yield();
		IM_CHECK(sceneGraph.node(secondNodeId).visible());
		IM_CHECK(!sceneGraph.node(firstNodeId).visible());

		// show all (shows the node itself and its children)
		contextMenuForNode(_sceneMgr, ctx, sceneGraph.activeNode(), "Show all");
		ctx->Yield();
		IM_CHECK(sceneGraph.node(secondNodeId).visible());

		// hide all (hides the node itself and its children)
		contextMenuForNode(_sceneMgr, ctx, sceneGraph.activeNode(), "Hide all");
		ctx->Yield();
		IM_CHECK(!sceneGraph.node(secondNodeId).visible());
	};

	IM_REGISTER_TEST(engine, testCategory(), "context menu lock unlock")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));

		scenegraph::SceneGraph &sceneGraph = _sceneMgr->sceneGraph();

		// lock all
		contextMenuForNode(_sceneMgr, ctx, sceneGraph.activeNode(), "Lock all");
		ctx->Yield();
		IM_CHECK(sceneGraph.node(sceneGraph.activeNodeUUID()).locked());

		// unlock all
		contextMenuForNode(_sceneMgr, ctx, sceneGraph.activeNode(), "Unlock all");
		ctx->Yield();
		IM_CHECK(!sceneGraph.node(sceneGraph.activeNodeUUID()).locked());
	};

	IM_REGISTER_TEST(engine, testCategory(), "context menu center origin")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));

		scenegraph::SceneGraph &sceneGraph = _sceneMgr->sceneGraph();

		// center origin
		contextMenuForNode(_sceneMgr, ctx, sceneGraph.activeNode(), "Center origin");
		ctx->Yield();
		{
			const voxel::RawVolume *v = _sceneMgr->volume(sceneGraph.activeNodeUUID());
			IM_CHECK(v != nullptr);
			const math::Vec3i center = v->region().getCenter();
			IM_CHECK_EQ(center.x, 0);
			IM_CHECK_EQ(center.y, 0);
			IM_CHECK_EQ(center.z, 0);
		}

		// center reference
		contextMenuForNode(_sceneMgr, ctx, sceneGraph.activeNode(), "Center reference");
		ctx->Yield();
		{
			const voxel::RawVolume *v = _sceneMgr->volume(sceneGraph.activeNodeUUID());
			IM_CHECK(v != nullptr);
			const math::Vec3i center = v->region().getCenter();
			IM_CHECK_EQ(center.x, 0);
			IM_CHECK_EQ(center.y, 0);
			IM_CHECK_EQ(center.z, 0);
		}
	};

	IM_REGISTER_TEST(engine, testCategory(), "toolbar show hide all")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));

		scenegraph::SceneGraph &sceneGraph = _sceneMgr->sceneGraph();

		// click show all and hide all toolbar buttons (stable command-based ids)
		ctx->ItemClick("toolbar/###showall");
		ctx->Yield();
		IM_CHECK(sceneGraph.node(sceneGraph.activeNodeUUID()).visible());
		ctx->ItemClick("toolbar/###hideall");
		ctx->Yield();
		IM_CHECK(!sceneGraph.node(sceneGraph.activeNodeUUID()).visible());
	};

	IM_REGISTER_TEST(engine, testCategory(), "per-node visible toggle")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));

		scenegraph::SceneGraph &sceneGraph = _sceneMgr->sceneGraph();
		const int nodeId = sceneGraph.activeNode();

		// ensure hide-inactive is off so the checkbox is enabled
		util::ScopedVarChange hideInactive(cfg::VoxEditHideInactive, false);
		ctx->Yield();

		const bool before = sceneGraph.node(nodeId).visible();
		const core::String checkboxId =
			core::String::format("##nodelist/%s/##visible", sceneGraph.node(nodeId).uuid().str().c_str());
		ctx->ItemClick(checkboxId.c_str());
		ctx->Yield();
		IM_CHECK(sceneGraph.node(nodeId).visible() != before);
		ctx->ItemClick(checkboxId.c_str());
		ctx->Yield();
		IM_CHECK(sceneGraph.node(nodeId).visible() == before);
	};

	IM_REGISTER_TEST(engine, testCategory(), "per-node locked toggle")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));

		scenegraph::SceneGraph &sceneGraph = _sceneMgr->sceneGraph();
		const int nodeId = sceneGraph.activeNode();

		const bool before = sceneGraph.node(nodeId).locked();
		const core::String checkboxId =
			core::String::format("##nodelist/%s/##locked", sceneGraph.node(nodeId).uuid().str().c_str());
		ctx->ItemClick(checkboxId.c_str());
		ctx->Yield();
		IM_CHECK(sceneGraph.node(nodeId).locked() != before);
		ctx->ItemClick(checkboxId.c_str());
		ctx->Yield();
		IM_CHECK(sceneGraph.node(nodeId).locked() == before);
	};

	IM_REGISTER_TEST(engine, testCategory(), "filter by name")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));

		// add >10 nodes so the filter UI appears
		for (int i = 0; i < 11; ++i) {
			const core::String name = core::String::format("filternode%i", i);
			_sceneMgr->addModelChild(name, 8, 8, 8);
		}
		ctx->Yield(3);

		IM_CHECK(focusWindow(ctx, id));
		ctx->ItemInputValue("Filter", "filternode5");
		ctx->Yield(3);
		IM_CHECK(!_filterName.empty());

		// clear filter
		ctx->ItemInputValue("Filter", "");
		ctx->Yield();
	};

	IM_REGISTER_TEST(engine, testCategory(), "filter by type")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));

		// add >10 nodes so the filter UI appears
		for (int i = 0; i < 11; ++i) {
			_sceneMgr->addModelChild(core::String::format("typenode%i", i), 8, 8, 8);
		}
		ctx->Yield(3);

		IM_CHECK(focusWindow(ctx, id));

		scenegraph::SceneGraphNodeType filters[] = {scenegraph::SceneGraphNodeType::Model, scenegraph::SceneGraphNodeType::Group,
													scenegraph::SceneGraphNodeType::All};
		for (scenegraph::SceneGraphNodeType filter : filters) {
			const core::String filterId = core::String::format("##filtertype/%s", scenegraph::SceneGraphNodeTypeStr[(int)filter]);
			ctx->ComboClick(filterId.c_str());
			ctx->Yield();
			IM_CHECK_EQ(_filterType, filter);
		}
	};

	IM_REGISTER_TEST(engine, testCategory(), "drag and drop node reorder")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));

		scenegraph::SceneGraph &sceneGraph = _sceneMgr->sceneGraph();
		const int firstNodeId = sceneGraph.activeNode();

		// add a second model node
		const int secondNodeId = _sceneMgr->addModelChild("second", 8, 8, 8);
		IM_CHECK(secondNodeId != InvalidNodeId);
		ctx->Yield(3);

		IM_CHECK(focusWindow(ctx, id));

		// get the tree node items for both nodes
		scenegraph::SceneGraphNode *firstNode = _sceneMgr->sceneGraphModelNode(firstNodeId);
		scenegraph::SceneGraphNode *secondNode = _sceneMgr->sceneGraphModelNode(secondNodeId);
		IM_CHECK(firstNode != nullptr);
		IM_CHECK(secondNode != nullptr);

		const core::String firstLabel = "##nodelist/" + firstNode->uuid().str() + "/###node";
		const core::String secondLabel = "##nodelist/" + secondNode->uuid().str() + "/###node";

		// use ItemDragAndDrop to drag the second node onto the first
		ctx->ItemDragAndDrop(secondLabel.c_str(), firstLabel.c_str());
		ctx->Yield(3);

		// the drag-and-drop popup should appear
		if (isPopupOpen(POPUP_TITLE_SCENEGRAPHDRAGANDDROP)) {
			ctx->SetRef(POPUP_TITLE_SCENEGRAPHDRAGANDDROP);
			// click "Move below" to complete the reorder
			ctx->ItemClick("Move below###Move below");
			ctx->Yield();
		}
	};

	IM_REGISTER_TEST(engine, testCategory(), "per-node color editor")->TestFunc = [=](ImGuiTestContext *ctx) {
		IM_CHECK(prepareUITest(ctx));
		IM_CHECK(focusWindow(ctx, id));

		scenegraph::SceneGraph &sceneGraph = _sceneMgr->sceneGraph();
		const int nodeId = sceneGraph.activeNode();

		// click the color editor button
		const core::String colorId =
			core::String::format("##nodelist/%s/##color", sceneGraph.node(nodeId).uuid().str().c_str());
		ctx->ItemClick(colorId.c_str());
		ctx->Yield();
		IM_CHECK(ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup));
		ctx->KeyPress(ImGuiKey_Escape);
		ctx->Yield();
	};
}

} // namespace voxedit
