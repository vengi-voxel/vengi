/**
 * @file
 */

#include "voxedit-util/SceneManager.h"
#include "memento/MementoHandler.h"
#include "voxedit-util/modifier/Modifier.h"
#include "voxedit-util/modifier/brush/SelectBrush.h"
#include "voxedit-util/modifier/brush/ShapeBrush.h"
#include "voxedit-util/modifier/brush/StampBrush.h"
#include "voxedit-util/modifier/brush/PaintBrush.h"
#include "voxedit-util/modifier/brush/ExtrudeBrush.h"
#include "voxedit-util/modifier/brush/TransformBrush.h"
#include "voxedit-util/modifier/ModifierButton.h"
#include "voxedit-util/network/ProtocolMessageFactory.h"
#include "voxedit-util/network/handler/client/NodePropertiesHandler.h"
#include "core/BindingContext.h"
#include "voxedit-util/Config.h"
#include "AbstractSceneManagerTest.h"
#include "command/CommandHandler.h"
#include "color/RGBA.h"
#include "image/Image.h"
#include "io/FilesystemArchive.h"
#include "math/tests/TestMathHelper.h"
#include "palette/Palette.h"
#include "palette/tests/TestHelper.h"
#include "math/OBB.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNode.h"
#include "scenegraph/SceneGraphNodeData.h"
#include "scenegraph/SceneGraphNodeLight.h"
#include "scenegraph/SceneGraphNodeParticleEmitter.h"
#include "scenegraph/SceneGraphTransform.h"
#include "scenegraph/SceneGraphUtil.h"
#include "scenegraph/SceneUtil.h"
#include "scenegraph/tests/TestHelper.h"
#include "sound/SoundManager.h"
#include "util/VarUtil.h"
#include "video/Camera.h"
#include "voxel/RawVolume.h"
#include "voxel/Region.h"
#include "voxel/Voxel.h"
#include "voxelformat/Format.h"
#include "voxelformat/VolumeFormat.h"
#include <float.h>
#include "voxelformat/private/magicavoxel/VoxFormat.h"
#include "voxelformat/private/vengi/VENGIFormat.h"
#include "voxelgenerator/LSystem.h"
#include "voxelutil/VolumeVisitor.h"
#include "math/Quatf.h"
#include "math/Mat4f.h"
#include "math/Mat3f.h"
#include "math/Vec4f.h"
#include "math/Vec3i.h"
#include "math/Vec3f.h"
#include "math/Vec2i.h"
#include "math/Scalar.h"
#include <string.h>

namespace voxedit {

class SceneManagerTest : public AbstractSceneManagerTest {
private:
	using Super = AbstractSceneManagerTest;

protected:
	bool onInitApp() override {
		app::AbstractTest::onInitApp();
		_testApp->filesystem()->registerPath("brushes/");
		return _testApp->filesystem()->registerPath("selectionmodes/");
	}

	void SetUp() override {
		Super::SetUp();

		Modifier &modifier = _sceneMgr->modifier();
		modifier.setCursorVoxel(voxel::createVoxel(voxel::VoxelType::Generic, 1));
		modifier.setBrushType(BrushType::Shape);
		modifier.setModifierType(ModifierType::Place);
		memento::MementoHandler &mementoHandler = _sceneMgr->mementoHandler();
		EXPECT_FALSE(mementoHandler.canUndo());
		EXPECT_FALSE(mementoHandler.canRedo());
	}

	void loadVengiFile(const core::String &filename) {
		voxelformat::VENGIFormat format;
		const io::ArchivePtr &archive = io::openFilesystemArchive(_testApp->filesystem());
		io::FileDescription fileDesc;
		fileDesc.set(filename);
		scenegraph::SceneGraph newSceneGraph;
		voxelformat::LoadContext testLoadCtx;
		ASSERT_TRUE(loadFormat(fileDesc, archive, newSceneGraph, testLoadCtx)) << "Failed to load " << filename;
		ASSERT_TRUE(_sceneMgr->loadSceneGraph(core::move(newSceneGraph)));
	}

	bool testSetVoxel(const math::Vec3i &pos, int paletteColorIndex = 1) {
		Modifier &modifier = _sceneMgr->modifier();
		modifier.setBrushType(BrushType::Shape);
		modifier.shapeBrush().setStrokeMode();
		modifier.setModifierType(ModifierType::Override);
		modifier.setCursorPosition(pos, voxel::FaceNames::NegativeX);
		modifier.setCursorVoxel(voxel::createVoxel(voxel::VoxelType::Generic, paletteColorIndex));
		if (!modifier.beginBrush()) {
			return false;
		}
		const int nodeId = _sceneMgr->sceneGraph().activeNode();
		voxel::RawVolume *v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
		if (v == nullptr) {
			return false;
		}
		scenegraph::SceneGraph sceneGraph;
		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		node.setUnownedVolume(v);
		int executed = 0;
		auto callback = [&](const voxel::Region &region, ModifierType, SceneModifiedFlags) {
			executed++;
			_sceneMgr->modified(_sceneMgr->sceneGraph().uuid(nodeId), region);
		};
		if (!modifier.execute(sceneGraph, node, callback)) {
			return false;
		}
		return executed == 1;
	}

	/**
	 * @brief Like testSetVoxel, but uses the real SceneGraphNode from the scene graph
	 * so that selection state (hasSelection/FlagOutline) is properly consulted by
	 * the ModifierVolumeWrapper during editing.
	 */
	bool testSetVoxelOnRealNode(const math::Vec3i &pos, int paletteColorIndex = 1) {
		Modifier &modifier = _sceneMgr->modifier();
		modifier.setBrushType(BrushType::Shape);
		modifier.shapeBrush().setStrokeMode();
		modifier.setModifierType(ModifierType::Override);
		modifier.setCursorPosition(pos, voxel::FaceNames::NegativeX);
		modifier.setCursorVoxel(voxel::createVoxel(voxel::VoxelType::Generic, paletteColorIndex));
		if (!modifier.beginBrush()) {
			return false;
		}
		scenegraph::SceneGraph &sceneGraph = _sceneMgr->sceneGraph();
		const int nodeId = sceneGraph.activeNode();
		scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraphModelNode(nodeId);
		if (node == nullptr) {
			return false;
		}
		int executed = 0;
		auto callback = [&](const voxel::Region &region, ModifierType, SceneModifiedFlags) {
			executed++;
			_sceneMgr->modified(_sceneMgr->sceneGraph().uuid(nodeId), region);
		};
		if (!modifier.execute(sceneGraph, *node, callback)) {
			return false;
		}
		return executed == 1;
	}

	void testSelect(const math::Vec3i &mins, const math::Vec3i &maxs) {
		Modifier &modifier = _sceneMgr->modifier();
		modifier.endBrush();
		modifier.setBrushType(BrushType::Select);
		modifier.setCursorPosition(mins, voxel::FaceNames::NegativeX);
		EXPECT_TRUE(modifier.beginBrush());
		modifier.setCursorPosition(maxs, voxel::FaceNames::NegativeX);
		modifier.executeAdditionalAction();
		scenegraph::SceneGraph &sceneGraph = _sceneMgr->sceneGraph();
		scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraphModelNodeByUUID(sceneGraph.activeNodeUUID());
		ASSERT_NE(nullptr, node);
		EXPECT_TRUE(
			modifier.execute(sceneGraph, *node, [&](const voxel::Region &, ModifierType, SceneModifiedFlags) {}));
		modifier.setBrushType(BrushType::Shape);
	}

	voxel::RawVolume *testVolume() {
		const int nodeId = _sceneMgr->sceneGraph().activeNode();
		voxel::RawVolume *v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
		return v;
	}

	void waitForSceneJob() {
		for (int i = 0; i < 1000 && _sceneMgr->isSceneJobRunning(); ++i) {
			_sceneMgr->update((double)i * 0.016);
			wait(1);
		}
		ASSERT_FALSE(_sceneMgr->isSceneJobRunning());
	}

	math::Vec3i testMins() {
		return testVolume()->region().getLowerCorner();
	}

	math::Vec3i testMaxs() {
		return testVolume()->region().getUpperCorner();
	}
};

TEST_F(SceneManagerTest, testNewSceneHasOneDirectionalSun) {
	const scenegraph::SceneGraph &graph = _sceneMgr->sceneGraph();
	ASSERT_EQ(1u, graph.size(scenegraph::SceneGraphNodeType::Light));
	const scenegraph::SceneGraphNodeLight &sun = scenegraph::toLightNode(*graph.begin(scenegraph::SceneGraphNodeType::Light));
	EXPECT_EQ(scenegraph::LightType::Directional, sun.lightType());
	EXPECT_EQ(graph.root().id(), graph.parentId(sun));
}

TEST_F(SceneManagerTest, testColorPaletteRemapPreservesNormals) {
	ASSERT_TRUE(_sceneMgr->newScene(true, "normals", voxel::Region(0, 0, 0, 1, 0, 0)));
	const int nodeId = _sceneMgr->activeNode();
	palette::NormalPalette normals;
	normals.redAlert2();
	_sceneMgr->sceneGraph().node(nodeId).setNormalPalette(normals);
	ASSERT_TRUE(testVolume()->setVoxel(0, 0, 0, voxel::Voxel(voxel::VoxelType::Generic, 3, 1)));
	ASSERT_TRUE(testVolume()->setVoxel(1, 0, 0, voxel::Voxel(voxel::VoxelType::Generic, 4, normals.size())));
	palette::Palette colors;
	colors.setColor(0, color::RGBA(255, 0, 0));
	colors.setColor(1, color::RGBA(0, 0, 255));
	ASSERT_TRUE(_sceneMgr->setActivePalette(colors, true));
	EXPECT_EQ(1, testVolume()->voxel(0, 0, 0).getNormal());
	EXPECT_EQ(normals.size(), testVolume()->voxel(1, 0, 0).getNormal());
	EXPECT_EQ(normals.hash(), _sceneMgr->sceneGraph().node(nodeId).normalPalette().hash());
}

TEST_F(SceneManagerTest, testRemoteNodePropertiesBecomeUndoBaseline) {
	const auto *node = _sceneMgr->sceneGraph().firstModelNode();
	ASSERT_NE(nullptr, node);
	const core::UUID uuid = node->uuid();
	ASSERT_TRUE(_sceneMgr->nodeSetProperty(uuid, "test", "original"));
	_sceneMgr->clearDirty();

	memento::MementoState state;
	state.nodeType = node->type();
	state.nodeUUID = uuid;
	state.properties.put("test", "remote");
	const NodePropertiesMessage sent(state);
	network::MessageStream stream;
	ASSERT_EQ(sent.size(), stream.write(sent.getBuffer(), sent.size()));
	core::ScopedPtr<network::ProtocolMessage> decoded(ProtocolMessageFactory::create(stream));
	ASSERT_TRUE(decoded);
	NodePropertiesHandler handler(_sceneMgr.get());
	handler.execute(0, (NodePropertiesMessage *)&*decoded);
	EXPECT_TRUE(_sceneMgr->dirty());
	EXPECT_EQ("remote", node->property("test"));

	ASSERT_TRUE(_sceneMgr->nodeSetProperty(uuid, "test", "local"));
	ASSERT_TRUE(_sceneMgr->undo(1));
	EXPECT_EQ("remote", node->property("test"));
}

TEST_F(SceneManagerTest, testSceneSetScriptCommand) {
	const io::FilesystemPtr &filesystem = _testApp->filesystem();
	const core::String filename = "scene script " + core::UUID::generate().str() + ".lua";
	const core::String path = filesystem->homeWritePath(filename);
	const core::String commandLine = core::String::format("scenesetscript \"%s\"", path.c_str());
	const core::String original = "function tick() end";
	const core::String source = "function tick()\n\tlocal n = 1; n = n + 1\nend\n";

	ASSERT_TRUE(_sceneMgr->setSceneScript(original));
	_sceneMgr->setSceneScriptEnabled(true);
	ASSERT_TRUE(_sceneMgr->sceneScriptEnabled());
	command::executeCommands(commandLine);
	EXPECT_EQ(original, _sceneMgr->sceneScript());
	ASSERT_TRUE(filesystem->homeWrite(filename, core::String::Empty));
	command::executeCommands(commandLine);
	EXPECT_EQ(original, _sceneMgr->sceneScript());
	const uint8_t binary[] = {'-', '-', '\0', 'x'};
	ASSERT_TRUE(filesystem->homeWrite(filename, binary, sizeof(binary)));
	command::executeCommands(commandLine);
	EXPECT_EQ(original, _sceneMgr->sceneScript());
	const core::Buffer<uint8_t> oversized(scenegraph::SceneGraphNodeData::MaxBlobBytes + 1, 'a');
	ASSERT_TRUE(filesystem->homeWrite(filename, oversized.data(), oversized.size()));
	command::executeCommands(commandLine);
	EXPECT_EQ(original, _sceneMgr->sceneScript());
	EXPECT_TRUE(_sceneMgr->sceneScriptEnabled());

	ASSERT_TRUE(filesystem->homeWrite(filename, source));
	EXPECT_EQ(1, command::executeCommands(commandLine));
	EXPECT_TRUE(filesystem->sysRemoveFile(path));
	EXPECT_EQ(source, _sceneMgr->sceneScript());
	EXPECT_FALSE(_sceneMgr->sceneScriptEnabled());
	ASSERT_TRUE(_sceneMgr->undo(1));
	EXPECT_EQ(original, _sceneMgr->sceneScript());
}

TEST_F(SceneManagerTest, testSceneScriptUndoRedoAndRemoteBaseline) {
	ASSERT_TRUE(_sceneMgr->setSceneScript("-- original"));
	const scenegraph::SceneGraphNodeData *script = _sceneMgr->sceneGraph().scriptNode();
	ASSERT_NE(nullptr, script);
	const core::UUID uuid = script->uuid();
	_sceneMgr->setSceneScriptEnabled(true);
	ASSERT_TRUE(_sceneMgr->sceneScriptEnabled());
	_sceneMgr->clearDirty();

	memento::MementoState state;
	state.nodeType = scenegraph::SceneGraphNodeType::Data;
	state.nodeUUID = uuid;
	state.properties = script->properties();
	const scenegraph::BlobData remote = {'-', '-', ' ', 'b'};
	state.blobData = core::make_shared<scenegraph::BlobData>(remote);
	NodePropertiesMessage msg(state);
	NodePropertiesHandler handler(_sceneMgr.get());
	handler.execute(0, &msg);
	EXPECT_TRUE(_sceneMgr->dirty());
	EXPECT_FALSE(_sceneMgr->sceneScriptEnabled());
	EXPECT_EQ("-- b", _sceneMgr->sceneScript());

	ASSERT_TRUE(_sceneMgr->setSceneScript("-- c"));
	ASSERT_TRUE(_sceneMgr->undo(1));
	EXPECT_EQ("-- b", _sceneMgr->sceneScript());
	ASSERT_TRUE(_sceneMgr->redo(1));
	EXPECT_EQ("-- c", _sceneMgr->sceneScript());
	ASSERT_TRUE(_sceneMgr->setSceneScript(""));
	EXPECT_FALSE(_sceneMgr->hasSceneScript());
	ASSERT_TRUE(_sceneMgr->undo(1));
	ASSERT_NE(nullptr, _sceneMgr->sceneGraph().scriptNode());
	EXPECT_EQ(uuid, _sceneMgr->sceneGraph().scriptNode()->uuid());
	EXPECT_EQ("-- c", _sceneMgr->sceneScript());
	EXPECT_FALSE(_sceneMgr->sceneScriptEnabled());
}

TEST_F(SceneManagerTest, testInjectedSceneRuntime) {
	class MockRuntime final : public scenegraph::SceneRuntime {
	public:
		const core::String &error() const override {
			static const core::String message = "test script error";
			return message;
		}
	};
	auto runtime = core::make_shared<MockRuntime>();
	SceneManager manager(core::make_shared<core::TimeProvider>(), _testApp->filesystem(),
						 core::make_shared<ISceneRenderer>(), core::make_shared<IModifierRenderer>(), runtime);
	EXPECT_EQ(runtime.get(), &manager.sceneRuntime());
	EXPECT_EQ("test script error", manager.sceneScriptError());
}

TEST_F(SceneManagerTest, testFallingPartsPreviewRestartsAfterEdit) {
	ASSERT_TRUE(_sceneMgr->newScene(true, "wall", voxel::Region(0, 0, 0, 0, 4, 0)));
	scenegraph::SceneGraph &editor = _sceneMgr->sceneGraph();
	const int id = editor.activeNode();
	scenegraph::SceneGraphNode &wall = editor.node(id);
	wall.setPhysicsBodyType(scenegraph::PhysicsBodyType::Static);
	wall.volume()->fill(voxel::Voxel(voxel::VoxelType::Generic, 1));
	_sceneMgr->clearDirty();
	editor.physics().setEnabled(true);
	_sceneMgr->setFallingPartsEnabled(true);
	_sceneMgr->update(0.016);
	EXPECT_TRUE(_sceneMgr->previewScene().node(id).children().empty());
	EXPECT_FALSE(_sceneMgr->dirty());

	ASSERT_TRUE(wall.volume()->setVoxel(0, 1, 0, voxel::Voxel()));
	_sceneMgr->modified(wall.uuid(), voxel::Region(0, 1, 0, 0, 1, 0));
	const int undoPosition = _sceneMgr->mementoHandler().statePosition();
	_sceneMgr->clearDirty();
	_sceneMgr->update(0.032);
	_sceneMgr->update(0.048);
	const scenegraph::SceneGraph &preview = _sceneMgr->previewScene();
	ASSERT_EQ(1u, preview.node(id).children().size());
	const int part = preview.node(preview.node(id).children().front()).id();
	ASSERT_NE(nullptr, preview.physics().body(part));
	EXPECT_LT(preview.physics().body(part)->position.y, 2.0f);
	EXPECT_TRUE(voxel::isAir(preview.node(id).volume()->voxel(0, 2, 0).getMaterial()));
	EXPECT_TRUE(wall.children().empty());
	EXPECT_EQ(1u, wall.volume()->voxel(0, 2, 0).getColor());
	EXPECT_FALSE(_sceneMgr->dirty());
	EXPECT_EQ(undoPosition, _sceneMgr->mementoHandler().statePosition());

	_sceneMgr->setFallingPartsEnabled(false);
	EXPECT_EQ(&editor, &_sceneMgr->previewScene());
	EXPECT_TRUE(editor.physics().enabled());
	EXPECT_TRUE(voxel::isAir(wall.volume()->voxel(0, 1, 0).getMaterial()));
}

TEST_F(SceneManagerTest, testFallingPartsPreviewIsSeparateFromPlayAndScripts) {
	scenegraph::SceneGraph &graph = _sceneMgr->sceneGraph();
	scenegraph::SceneGraphNode &model = graph.node(graph.activeNode());
	model.setPhysicsBodyType(scenegraph::PhysicsBodyType::Static);
	model.setLocked(true);
	model.volume()->setVoxel(0, 1, 0, voxel::Voxel(voxel::VoxelType::Generic, 1));
	ASSERT_TRUE(_sceneMgr->setSceneScript("function tick() g_scenegraph.get():setProperty('ran', 'yes') end"));
	graph.physics().setEnabled(true);
	_sceneMgr->setFallingPartsEnabled(true);
	_sceneMgr->update(0.02);
	EXPECT_TRUE(_sceneMgr->fallingPartsSkipped());
	EXPECT_TRUE(_sceneMgr->previewScene().node(model.id()).children().empty());
	EXPECT_TRUE(_sceneMgr->previewScene().node(model.id()).property("ran").empty());

	ASSERT_TRUE(_sceneMgr->startPlay(true));
	EXPECT_EQ(&graph, &_sceneMgr->previewScene());
	_sceneMgr->updatePlay(0.04);
	EXPECT_EQ("yes", _sceneMgr->playScene()->node(model.id()).property("ran"));
	_sceneMgr->stopPlay();
	_sceneMgr->update(0.06);
	EXPECT_NE(&graph, &_sceneMgr->previewScene());
	EXPECT_TRUE(_sceneMgr->previewScene().node(model.id()).property("ran").empty());
	_sceneMgr->setSceneScriptEnabled(true);
	_sceneMgr->update(0.08);
	EXPECT_FALSE(_sceneMgr->fallingPartsEnabled());
	EXPECT_EQ(&graph, &_sceneMgr->previewScene());
	EXPECT_EQ("yes", model.property("ran"));
}

TEST_F(SceneManagerTest, testPlaySessionDiscardsSceneChanges) {
	scenegraph::SceneGraph &editor = _sceneMgr->sceneGraph();
	const int id = _sceneMgr->activeNode();
	const core::UUID uuid = editor.node(id).uuid();
	ASSERT_TRUE(_sceneMgr->setSceneScript(R"(
		function init()
			local node = g_scenegraph.get()
			node:volume():setVoxel(0, 0, 0, 1)
			node:setProperty("played", "yes")
		end
	)"));
	_sceneMgr->clearDirty();
	ASSERT_FALSE(_sceneMgr->startPlay());
	auto &editorRuntime = _sceneMgr->sceneRuntime();
	ASSERT_TRUE(_sceneMgr->startPlay(true));
	EXPECT_NE(&editorRuntime, &_sceneMgr->sceneRuntime());
	_sceneMgr->sceneRuntime().input().mouseButtons = 1;
	const scenegraph::SceneGraph *game = _sceneMgr->playScene();
	ASSERT_NE(nullptr, game);
	EXPECT_EQ(uuid, game->node(id).uuid());
	EXPECT_EQ(editor.root().uuid(), game->root().uuid());
	_sceneMgr->updatePlay(1.0 / 60.0);
	EXPECT_TRUE(_sceneMgr->sceneRuntime().error().empty()) << _sceneMgr->sceneRuntime().error().c_str();
	EXPECT_EQ("yes", game->node(id).property("played"));
	EXPECT_EQ(1u, game->node(id).volume()->voxel(0, 0, 0).getColor());
	EXPECT_TRUE(voxel::isAir(editor.node(id).volume()->voxel(0, 0, 0).getMaterial()));
	EXPECT_FALSE(_sceneMgr->sceneScriptEnabled());
	EXPECT_FALSE(editor.physics().enabled());

	_sceneMgr->stopPlay();
	EXPECT_EQ(nullptr, _sceneMgr->playScene());
	EXPECT_EQ(&editorRuntime, &_sceneMgr->sceneRuntime());
	ASSERT_TRUE(_sceneMgr->startPlay(true));
	EXPECT_EQ(0u, _sceneMgr->sceneRuntime().input().mouseButtons);
	_sceneMgr->updatePlay(2.0 / 60.0);
	EXPECT_EQ("yes", _sceneMgr->playScene()->node(id).property("played"));
	_sceneMgr->stopPlay();
	EXPECT_EQ(uuid, editor.node(id).uuid());
	EXPECT_TRUE(editor.node(id).property("played").empty());
	EXPECT_FALSE(_sceneMgr->dirty());
}

TEST_F(SceneManagerTest, testSceneScriptGroupsEditsAndStopsOnUndo) {
	const int id = _sceneMgr->activeNode();
	scenegraph::SceneGraphNode &node = _sceneMgr->sceneGraph().node(id);
	const color::RGBA oldColor = node.palette().color(1);
	ASSERT_TRUE(_sceneMgr->setSceneScript(R"(
		function init()
			local node = g_scenegraph.get()
			node:palette():setColor(1, 23, 45, 67, 255)
			node:volume():setVoxel(0, 0, 0, 1)
			node:setProperty("init", "ran")
			g_scenegraph.new("script point", "Point", true, node:id())
			error("stop after edits")
		end
	)"));
	_sceneMgr->clearDirty();
	_sceneMgr->update(0.016);
	EXPECT_FALSE(_sceneMgr->dirty());
	EXPECT_TRUE(voxel::isAir(node.volume()->voxel(0, 0, 0).getMaterial()));

	_sceneMgr->setSceneScriptEnabled(true);
	_sceneMgr->update(0.032);
	EXPECT_TRUE(_sceneMgr->dirty());
	EXPECT_EQ("ran", node.property("init"));
	EXPECT_EQ(color::RGBA(23, 45, 67, 255), node.palette().color(1));
	EXPECT_EQ(1u, node.volume()->voxel(0, 0, 0).getColor());
	ASSERT_NE(nullptr, _sceneMgr->sceneGraph().findNodeByName("script point"));
	EXPECT_FALSE(_sceneMgr->sceneScriptError().empty());
	ASSERT_TRUE(_sceneMgr->undo(1));
	_sceneMgr->update(0.048);
	EXPECT_FALSE(_sceneMgr->sceneScriptEnabled());
	EXPECT_TRUE(node.property("init").empty());
	EXPECT_EQ(oldColor, node.palette().color(1));
	EXPECT_TRUE(voxel::isAir(node.volume()->voxel(0, 0, 0).getMaterial()));
	EXPECT_EQ(nullptr, _sceneMgr->sceneGraph().findNodeByName("script point"));
	ASSERT_TRUE(_sceneMgr->redo(1));
	EXPECT_EQ("ran", node.property("init"));
	EXPECT_EQ(color::RGBA(23, 45, 67, 255), node.palette().color(1));
	EXPECT_EQ(1u, node.volume()->voxel(0, 0, 0).getColor());
	EXPECT_NE(nullptr, _sceneMgr->sceneGraph().findNodeByName("script point"));
}

TEST_F(SceneManagerTest, bakeIK) {
	scenegraph::SceneGraph &graph = _sceneMgr->sceneGraph();
	const core::UUID anchor = graph.activeNodeUUID();
	scenegraph::SceneGraphNode end(scenegraph::SceneGraphNodeType::Point);
	end.transform(0).setLocalTranslation({5, 0, 0});
	const int id = _sceneMgr->moveNodeToSceneGraph(end, graph.activeNode());
	const core::UUID tip = graph.uuid(id);
	ASSERT_TRUE(_sceneMgr->createIKChain(tip, anchor));
	const core::UUID target = graph.activeNodeUUID();
	ASSERT_TRUE(_sceneMgr->nodeUpdateTransform(target, math::Vec3f(0), math::Vec3f(1), math::Vec3f(0,5,0), 0, true));
	ASSERT_TRUE(_sceneMgr->setIKInfluence(tip, 2, 0.5f));
	ASSERT_TRUE(_sceneMgr->bakeIK(tip, 0, 2));
	EXPECT_EQ(3u, graph.findNodeByUUID(anchor)->keyFrames()->size());
	EXPECT_FLOAT_EQ(0, graph.node(id).keyFrame(0).ikInfluence);
	EXPECT_LT(math::distance(graph.transformForFrame(graph.node(id), 0).worldTranslation(), math::Vec3f(0,5,0)), 0.01f);
	ASSERT_TRUE(_sceneMgr->undo(1));
	EXPECT_EQ(1u, graph.findNodeByUUID(anchor)->keyFrames()->size());
	EXPECT_FLOAT_EQ(1, graph.node(id).keyFrame(0).ikInfluence);
}

TEST_F(SceneManagerTest, createIKChain) {
	scenegraph::SceneGraph &graph = _sceneMgr->sceneGraph();
	const core::UUID anchor = graph.activeNodeUUID();
	scenegraph::SceneGraphNode end(scenegraph::SceneGraphNodeType::Point);
	end.transform(0).setLocalTranslation({5, 0, 0});
	const int id = _sceneMgr->moveNodeToSceneGraph(end, graph.activeNode());
	const core::UUID tip = graph.uuid(id);
	ASSERT_FALSE(_sceneMgr->createIKChain(tip, graph.root().uuid()));
	ASSERT_TRUE(_sceneMgr->createIKChain(tip, anchor));
	const core::UUID target = graph.activeNodeUUID();
	EXPECT_TRUE(graph.isEffector(target));
	EXPECT_TRUE(graph.findNodeByUUID(anchor)->isIKAnchor());
	EXPECT_EQ(graph.root().uuid(), graph.findNodeByUUID(target)->parentUUID());
	ASSERT_TRUE(_sceneMgr->undo(1));
	EXPECT_FALSE(graph.findNodeByUUID(anchor)->hasIKConstraint());
	EXPECT_FALSE(graph.findNodeByUUID(tip)->hasIKConstraint());
	EXPECT_EQ(nullptr, graph.findNodeByUUID(target));
	ASSERT_TRUE(_sceneMgr->redo(1));
	EXPECT_TRUE(graph.isEffector(target));
}

TEST_F(SceneManagerTest, testGeneratorIKTargetTransform) {
	ASSERT_TRUE(_sceneMgr->runScriptSync(R"(
		function main()
			local anchor = g_scenegraph.new("IK anchor", "Group", true, 0)
			anchor:setIKConstraint({anchor=true,rollMin=0,rollMax=0,swingLimits={{radius=1}}})
			local joint = g_scenegraph.new("IK joint", "Group", true, anchor:id())
			joint:keyFrame(0):setLocalTranslation(0,-5,0)
			joint:setIKConstraint({rollMin=0,rollMax=0,swingLimits={{radius=1}}})
			local tip = g_scenegraph.new("IK tip", "Point", true, joint:id())
			tip:keyFrame(0):setLocalTranslation(0,-5,0)
			local target = g_scenegraph.new("IK target", "Point", true, 0)
			target:keyFrame(0):setLocalTranslation(0,-10,0)
			tip:setIKConstraint({effector=target:id()})
			g_scenegraph.updateTransforms()
		end
	)", {}));
	ASSERT_TRUE(_sceneMgr->undo(1));
	ASSERT_TRUE(_sceneMgr->redo(1));
	scenegraph::SceneGraph &graph = _sceneMgr->sceneGraph();
	const scenegraph::SceneGraphNode *tip = graph.findNodeByName("IK tip");
	const scenegraph::SceneGraphNode *target = graph.findNodeByName("IK target");
	ASSERT_NE(nullptr, tip);
	ASSERT_NE(nullptr, target);
	ASSERT_TRUE(tip->hasIKConstraint());
	EXPECT_EQ(target->uuid(), tip->ikConstraint()->effectorUUID);
	const math::Vec3f position(0.0f,-8.0f,-4.0f);
	ASSERT_TRUE(_sceneMgr->nodeUpdateTransform(target->uuid(), math::Vec3f(0.0f), math::Vec3f(1.0f), position, 0, true));
	_sceneMgr->update(0.016);
	const math::Vec3f actual = graph.transformForFrame(*tip, 0).worldTranslation();
	EXPECT_LT(math::distance(actual, position), 0.3f);
}

TEST_F(SceneManagerTest, testSceneScriptTransformAtCurrentFrame) {
	scenegraph::SceneGraph &graph = _sceneMgr->sceneGraph();
	scenegraph::SceneGraphNode group(scenegraph::SceneGraphNodeType::Group);
	group.transform().setLocalTranslation(math::Vec3f(10.0f, 0.0f, 0.0f));
	const math::Quatf parentOrientation(math::Vec3f(math::radians(90.0f), 0.0f, 0.0f));
	group.transform().setLocalOrientation(parentOrientation);
	const int groupId = _sceneMgr->moveNodeToSceneGraph(group, graph.root().id());
	ASSERT_NE(InvalidNodeId, groupId);
	scenegraph::SceneGraphNode point(scenegraph::SceneGraphNodeType::Point);
	point.setName("Switch");
	const int pointId = _sceneMgr->moveNodeToSceneGraph(point, groupId);
	ASSERT_NE(InvalidNodeId, pointId);
	scenegraph::SceneGraphNode &node = graph.node(pointId);
	const core::UUID pointUUID = node.uuid();
	ASSERT_TRUE(_sceneMgr->nodeAddKeyFrame(pointUUID, 10));
	ASSERT_TRUE(_sceneMgr->nodeUpdateTransform(pointUUID, math::Vec3f(0.0f), math::Vec3f(3.0f),
											  math::Vec3f(10.0f, 0.0f, 0.0f), node.keyFrameForFrame(10), true));

	ASSERT_TRUE(_sceneMgr->setSceneScript(R"(
		local function sameOrientation(a, b)
			return math.abs(a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w) > 0.99999
		end

		function tick()
			local node = g_scenegraph.getByName("Switch")
			local localPos = node:localPosition()
			assert(localPos == g_vec3.new(5, 0, 0))
			assert(node:worldPosition() - localPos == g_vec3.new(10, 0, 0))
			local parentOrientation = g_quat.rotateX(math.pi / 2)
			assert(sameOrientation(node:localOrientation(), g_quat.new()))
			assert(sameOrientation(node:worldOrientation(), parentOrientation))
			local orientation = g_quat.rotateY(math.pi / 4)
			node:setLocalOrientation(orientation)
			assert(sameOrientation(node:localOrientation(), orientation))
			assert(sameOrientation(node:worldOrientation(), parentOrientation * orientation))
			node:setLocalPosition(7, 2, 1)
			assert(node:localPosition() == g_vec3.new(7, 2, 1))
			assert(node:worldPosition() == g_vec3.new(17, -1, 2))
		end
	)"));
	_sceneMgr->setCurrentFrame(5);
	_sceneMgr->setSceneScriptEnabled(true);
	_sceneMgr->update(0.016);
	ASSERT_TRUE(_sceneMgr->sceneScriptError().empty()) << _sceneMgr->sceneScriptError().c_str();
	scenegraph::KeyFrameIndex key;
	ASSERT_TRUE(node.hasKeyFrameForFrame(5, &key));
	EXPECT_EQ(math::Vec3f(2.0f), node.transform(key).localScale());
	EXPECT_EQ(math::Vec3f(0.0f), node.transform().localTranslation());
	ASSERT_TRUE(_sceneMgr->undo(1));
	EXPECT_FALSE(node.hasKeyFrameForFrame(5));
	EXPECT_EQ(math::Vec3f(15.0f, 0.0f, 0.0f), graph.transformForFrame(node, 5).worldTranslation());
	ASSERT_TRUE(_sceneMgr->redo(1));
	EXPECT_VEC_NEAR(math::Vec3f(17.0f, -1.0f, 2.0f), graph.transformForFrame(node, 5).worldTranslation(), 0.0001f);
	ASSERT_TRUE(node.hasKeyFrameForFrame(5, &key));
	const math::Quatf orientation(math::Vec3f(0.0f, math::radians(45.0f), 0.0f));
	EXPECT_NEAR(1.0f, math::abs(math::dot(orientation, node.transform(key).localOrientation())), 0.0001f);
}

TEST_F(SceneManagerTest, testSceneScriptVisibility) {
	scenegraph::SceneGraph &graph = _sceneMgr->sceneGraph();
	const scenegraph::SceneGraphNode &node = graph.node(_sceneMgr->activeNode());
	ASSERT_TRUE(graph.visibleForFrame(node, 0));
	ASSERT_TRUE(_sceneMgr->setSceneScript(R"(
		function init()
			local node = g_scenegraph.get()
			node:hide()
			assert(not node:isVisible())
			node:show()
			assert(node:isVisible())
		end
		function tick()
			g_scenegraph.get():setVisible(false)
		end
	)"));
	_sceneMgr->setSceneScriptEnabled(true);
	_sceneMgr->clearDirty();
	_sceneMgr->update(0.016);
	ASSERT_TRUE(_sceneMgr->sceneScriptError().empty()) << _sceneMgr->sceneScriptError().c_str();
	EXPECT_FALSE(graph.visibleForFrame(node, 0));
	EXPECT_TRUE(_sceneMgr->dirty());
	_sceneMgr->clearDirty();
	_sceneMgr->update(0.032);
	EXPECT_FALSE(_sceneMgr->dirty());
}

TEST_F(SceneManagerTest, testEditNormalPaletteEntryUndoRedo) {
	ASSERT_TRUE(_sceneMgr->newScene(true, "normals", voxel::Region(0, 0, 0, 1, 0, 0)));
	scenegraph::SceneGraphNode &node = _sceneMgr->sceneGraph().node(_sceneMgr->activeNode());
	palette::NormalPalette before;
	before.setNormal(0, math::Vec3f(1, 0, 0));
	node.setNormalPalette(before);
	const voxel::Voxel painted(voxel::VoxelType::Generic, 3, NORMAL_PALETTE_OFFSET, voxel::FlagOutline);
	ASSERT_TRUE(testVolume()->setVoxel(0, 0, 0, painted));
	ASSERT_TRUE(_sceneMgr->mementoHandler().markModification(_sceneMgr->sceneGraph(), node, testVolume()->region()));
	ASSERT_TRUE(_sceneMgr->mementoHandler().markNormalPaletteChange(_sceneMgr->sceneGraph(), node));
	const color::RGBA direction = palette::NormalPalette::toRGBA(math::Vec3f(0, 1, 0));
	ASSERT_TRUE(_sceneMgr->nodeSetNormal(node.uuid(), 4, direction));
	EXPECT_EQ(5u, node.normalPalette().size());
	EXPECT_EQ(direction, node.normalPalette().normal(4));
	EXPECT_TRUE(node.normalPalette().needsSave());
	EXPECT_EQ(painted, testVolume()->voxel(0, 0, 0));
	ASSERT_TRUE(_sceneMgr->undo());
	EXPECT_EQ(before.hash(), node.normalPalette().hash());
	EXPECT_EQ(1u, node.normalPalette().size());
	ASSERT_TRUE(_sceneMgr->redo());
	EXPECT_EQ(direction, node.normalPalette().normal(4));
	ASSERT_TRUE(_sceneMgr->nodeSetNormal(node.uuid(), 0, direction));
	EXPECT_EQ(direction, node.normalPalette().normal(0));
	EXPECT_EQ(painted, testVolume()->voxel(0, 0, 0));
	ASSERT_TRUE(_sceneMgr->undo());
	EXPECT_EQ(before.normal(0), node.normalPalette().normal(0));
	const size_t states = _sceneMgr->mementoHandler().stateSize();
	EXPECT_TRUE(_sceneMgr->nodeSetNormal(node.uuid(), 0, before.normal(0)));
	EXPECT_EQ(states, _sceneMgr->mementoHandler().stateSize());
	EXPECT_FALSE(_sceneMgr->nodeSetNormal(node.uuid(), palette::NormalPaletteMaxNormals, direction));
	EXPECT_FALSE(_sceneMgr->nodeSetNormal(node.uuid(), 0, color::RGBA(0, 0, 0, 0)));
}

TEST_F(SceneManagerTest, testSwapNormalPaletteEntriesPreservesDirections) {
	ASSERT_TRUE(_sceneMgr->newScene(true, "normals", voxel::Region(0, 0, 0, 3, 0, 0)));
	scenegraph::SceneGraphNode &node = _sceneMgr->sceneGraph().node(_sceneMgr->activeNode());
	palette::NormalPalette before;
	before.setNormal(0, math::Vec3f(1, 0, 0));
	before.setNormal(1, math::Vec3f(0, 1, 0));
	node.setNormalPalette(before);
	const voxel::Voxel first(voxel::VoxelType::Generic, 3, NORMAL_PALETTE_OFFSET, voxel::FlagOutline);
	const voxel::Voxel second(voxel::VoxelType::Transparent, 4, NORMAL_PALETTE_OFFSET + 1);
	const voxel::Voxel noNormal(voxel::VoxelType::Generic, 5, NO_NORMAL);
	ASSERT_TRUE(testVolume()->setVoxel(0, 0, 0, first));
	ASSERT_TRUE(testVolume()->setVoxel(1, 0, 0, second));
	ASSERT_TRUE(testVolume()->setVoxel(2, 0, 0, noNormal));
	ASSERT_TRUE(_sceneMgr->mementoHandler().markModification(_sceneMgr->sceneGraph(), node, testVolume()->region()));
	ASSERT_TRUE(_sceneMgr->mementoHandler().markNormalPaletteChange(_sceneMgr->sceneGraph(), node));
	ASSERT_TRUE(_sceneMgr->nodeSwapNormals(node.uuid(), 0, 1));
	EXPECT_EQ(before.normal(1), node.normalPalette().normal(0));
	EXPECT_EQ(before.normal(0), node.normalPalette().normal(1));
	voxel::Voxel changedFirst = first;
	changedFirst.setNormal(NORMAL_PALETTE_OFFSET + 1);
	voxel::Voxel changedSecond = second;
	changedSecond.setNormal(NORMAL_PALETTE_OFFSET);
	EXPECT_EQ(changedFirst, testVolume()->voxel(0, 0, 0));
	EXPECT_EQ(changedSecond, testVolume()->voxel(1, 0, 0));
	EXPECT_EQ(noNormal, testVolume()->voxel(2, 0, 0));
	EXPECT_TRUE(voxel::isAir(testVolume()->voxel(3, 0, 0).getMaterial()));
	ASSERT_TRUE(_sceneMgr->undo());
	EXPECT_EQ(before.hash(), node.normalPalette().hash());
	EXPECT_EQ(first, testVolume()->voxel(0, 0, 0));
	EXPECT_EQ(second, testVolume()->voxel(1, 0, 0));
	ASSERT_TRUE(_sceneMgr->redo());
	EXPECT_EQ(changedFirst, testVolume()->voxel(0, 0, 0));
	EXPECT_EQ(changedSecond, testVolume()->voxel(1, 0, 0));
	const palette::NormalPalette swapped = node.normalPalette();
	ASSERT_TRUE(_sceneMgr->nodeSwapNormals(node.uuid(), 0, 4));
	EXPECT_EQ(5u, node.normalPalette().size());
	EXPECT_EQ(0, node.normalPalette().normal(0).a);
	EXPECT_EQ(swapped.normal(0), node.normalPalette().normal(4));
	EXPECT_EQ(4 + NORMAL_PALETTE_OFFSET, testVolume()->voxel(1, 0, 0).getNormal());
	ASSERT_TRUE(_sceneMgr->undo());
	EXPECT_EQ(swapped.hash(), node.normalPalette().hash());
	EXPECT_EQ(changedSecond, testVolume()->voxel(1, 0, 0));
	ASSERT_TRUE(_sceneMgr->redo());
	EXPECT_EQ(4 + NORMAL_PALETTE_OFFSET, testVolume()->voxel(1, 0, 0).getNormal());
	EXPECT_FALSE(_sceneMgr->nodeSwapNormals(node.uuid(), 1, 1));
	EXPECT_FALSE(_sceneMgr->nodeSwapNormals(node.uuid(), 1, palette::NormalPaletteMaxNormals));
	EXPECT_FALSE(_sceneMgr->nodeSwapNormals(node.uuid(), 0, 3));
}

TEST_F(SceneManagerTest, testLoadNormalPaletteRemapsAndUndoRedo) {
	ASSERT_TRUE(_sceneMgr->newScene(true, "normals", voxel::Region(0, 0, 0, 2, 0, 0)));
	const int nodeId = _sceneMgr->activeNode();
	palette::NormalPalette source;
	source.slab6();
	_sceneMgr->sceneGraph().node(nodeId).setNormalPalette(source);
	const voxel::Voxel original(voxel::VoxelType::Generic, 3, NORMAL_PALETTE_OFFSET, voxel::FlagOutline);
	ASSERT_TRUE(testVolume()->setVoxel(0, 0, 0, original));
	ASSERT_TRUE(testVolume()->setVoxel(1, 0, 0, voxel::Voxel(voxel::VoxelType::Generic, 4, NO_NORMAL)));
	ASSERT_TRUE(_sceneMgr->mementoHandler().markModification(_sceneMgr->sceneGraph(),
		_sceneMgr->sceneGraph().node(nodeId), testVolume()->region()));

	palette::NormalPalette target;
	target.redAlert2();
	uint8_t remap[palette::NormalPaletteMaxNormals];
	source.createRemap(target, remap);
	ASSERT_NE(0, remap[0]);
	ASSERT_EQ(1, command::executeCommands("loadnormalpalette built-in:redalert2"));
	EXPECT_EQ(target.hash(), _sceneMgr->sceneGraph().node(nodeId).normalPalette().hash());
	const voxel::Voxel changed = testVolume()->voxel(0, 0, 0);
	EXPECT_EQ(remap[0] + NORMAL_PALETTE_OFFSET, changed.getNormal());
	EXPECT_EQ(original.getColor(), changed.getColor());
	EXPECT_EQ(original.getFlags(), changed.getFlags());
	EXPECT_EQ(NO_NORMAL, testVolume()->voxel(1, 0, 0).getNormal());
	EXPECT_TRUE(voxel::isAir(testVolume()->voxel(2, 0, 0).getMaterial()));

	ASSERT_TRUE(_sceneMgr->undo());
	EXPECT_EQ(source.hash(), _sceneMgr->sceneGraph().node(nodeId).normalPalette().hash());
	EXPECT_EQ(original, testVolume()->voxel(0, 0, 0));
	ASSERT_TRUE(_sceneMgr->redo());
	EXPECT_EQ(target.hash(), _sceneMgr->sceneGraph().node(nodeId).normalPalette().hash());
	EXPECT_EQ(changed, testVolume()->voxel(0, 0, 0));
}

TEST_F(SceneManagerTest, testNewScene) {
	_sceneMgr->setCurrentFrame(42);
	EXPECT_TRUE(_sceneMgr->newScene(true, "newscene", voxel::Region{0, 1}));
	EXPECT_EQ(0, (int)_sceneMgr->currentFrame());
}

TEST_F(SceneManagerTest, testNodeCropAsyncMatchesSync) {
	const voxel::Region sourceRegion(0, 0, 0, 4, 4, 4);
	ASSERT_TRUE(_sceneMgr->newScene(true, "sync", sourceRegion));
	int nodeId = _sceneMgr->sceneGraph().activeNode();
	ASSERT_NE(InvalidNodeId, nodeId);
	ASSERT_NE(nullptr, testVolume());
	ASSERT_TRUE(testVolume()->setVoxel(2, 2, 2, voxel::createVoxel(voxel::VoxelType::Generic, 1)));
	sceneMgr()->testNodeCrop(nodeId);
	const voxel::Region syncRegion = testVolume()->region();

	ASSERT_TRUE(_sceneMgr->newScene(true, "async", sourceRegion));
	nodeId = _sceneMgr->sceneGraph().activeNode();
	ASSERT_NE(InvalidNodeId, nodeId);
	ASSERT_NE(nullptr, testVolume());
	ASSERT_TRUE(testVolume()->setVoxel(2, 2, 2, voxel::createVoxel(voxel::VoxelType::Generic, 1)));

	ASSERT_TRUE(sceneMgr()->testStartSceneJob(SceneJobType::CropVolume, nodeId));
	EXPECT_TRUE(_sceneMgr->isSceneJobRunning());
	EXPECT_TRUE(_sceneMgr->isLocked());
	waitForSceneJob();
	ASSERT_NE(nullptr, testVolume());
	EXPECT_EQ(syncRegion, testVolume()->region());
}

TEST_F(SceneManagerTest, testNodeCropAsyncCancelBeforeApply) {
	const voxel::Region sourceRegion(0, 0, 0, 4, 4, 4);
	ASSERT_TRUE(_sceneMgr->newScene(true, "cancel", sourceRegion));
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	ASSERT_NE(InvalidNodeId, nodeId);
	ASSERT_NE(nullptr, testVolume());
	ASSERT_TRUE(testVolume()->setVoxel(2, 2, 2, voxel::createVoxel(voxel::VoxelType::Generic, 1)));

	ASSERT_TRUE(sceneMgr()->testStartSceneJob(SceneJobType::CropVolume, nodeId));
	ASSERT_TRUE(_sceneMgr->cancelSceneJob());
	waitForSceneJob();
	ASSERT_NE(nullptr, testVolume());
	EXPECT_EQ(sourceRegion, testVolume()->region());
}

TEST_F(SceneManagerTest, testNodeCropAsyncUndoRedo) {
	const voxel::Region sourceRegion(0, 0, 0, 4, 4, 4);
	ASSERT_TRUE(_sceneMgr->newScene(true, "undo", sourceRegion));
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	ASSERT_NE(InvalidNodeId, nodeId);
	ASSERT_NE(nullptr, testVolume());
	ASSERT_TRUE(testVolume()->setVoxel(2, 2, 2, voxel::createVoxel(voxel::VoxelType::Generic, 1)));

	ASSERT_TRUE(sceneMgr()->testStartSceneJob(SceneJobType::CropVolume, nodeId));
	waitForSceneJob();
	const voxel::Region croppedRegion = testVolume()->region();
	EXPECT_NE(sourceRegion, croppedRegion);

	ASSERT_TRUE(_sceneMgr->undo());
	ASSERT_NE(nullptr, testVolume());
	EXPECT_EQ(sourceRegion, testVolume()->region());

	ASSERT_TRUE(_sceneMgr->redo());
	ASSERT_NE(nullptr, testVolume());
	EXPECT_EQ(croppedRegion, testVolume()->region());
}

TEST_F(SceneManagerTest, testSceneJobQueueCropThenScaleUp) {
	const voxel::Region sourceRegion(0, 0, 0, 4, 4, 4);
	ASSERT_TRUE(_sceneMgr->newScene(true, "sync", sourceRegion));
	int nodeId = _sceneMgr->sceneGraph().activeNode();
	ASSERT_TRUE(testVolume()->setVoxel(2, 2, 2, voxel::createVoxel(voxel::VoxelType::Generic, 1)));
	ASSERT_TRUE(testVolume()->setVoxel(3, 2, 2, voxel::createVoxel(voxel::VoxelType::Generic, 1)));
	sceneMgr()->testNodeCrop(nodeId);
	sceneMgr()->testNodeScaleUp(nodeId);
	const voxel::Region syncRegion = testVolume()->region();

	ASSERT_TRUE(_sceneMgr->newScene(true, "async", sourceRegion));
	nodeId = _sceneMgr->sceneGraph().activeNode();
	ASSERT_TRUE(testVolume()->setVoxel(2, 2, 2, voxel::createVoxel(voxel::VoxelType::Generic, 1)));
	ASSERT_TRUE(testVolume()->setVoxel(3, 2, 2, voxel::createVoxel(voxel::VoxelType::Generic, 1)));

	ASSERT_TRUE(sceneMgr()->testStartSceneJob(SceneJobType::CropVolume, nodeId));
	ASSERT_TRUE(sceneMgr()->testStartSceneJob(SceneJobType::ScaleUpVolume, nodeId));
	EXPECT_EQ(1, _sceneMgr->pendingSceneJobs());
	waitForSceneJob();
	ASSERT_NE(nullptr, testVolume());
	EXPECT_EQ(syncRegion, testVolume()->region());
	EXPECT_EQ(0, _sceneMgr->pendingSceneJobs());
}

TEST_F(SceneManagerTest, testSceneJobQueueCommandChain) {
	const voxel::Region sourceRegion(0, 0, 0, 4, 4, 4);
	ASSERT_TRUE(_sceneMgr->newScene(true, "commandchain", sourceRegion));
	ASSERT_TRUE(testVolume()->setVoxel(2, 2, 2, voxel::createVoxel(voxel::VoxelType::Generic, 1)));
	ASSERT_TRUE(testVolume()->setVoxel(3, 2, 2, voxel::createVoxel(voxel::VoxelType::Generic, 1)));

	ASSERT_EQ(2, command::executeCommands("crop;scaleup"));
	EXPECT_EQ(1, _sceneMgr->pendingSceneJobs());
	waitForSceneJob();
	ASSERT_NE(nullptr, testVolume());
	EXPECT_EQ((voxel::Region(2, 2, 2, 5, 3, 3)), testVolume()->region());
}

TEST_F(SceneManagerTest, testSceneJobQueueCancelPending) {
	const voxel::Region sourceRegion(0, 0, 0, 4, 4, 4);
	ASSERT_TRUE(_sceneMgr->newScene(true, "cancelpending", sourceRegion));
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	ASSERT_TRUE(testVolume()->setVoxel(2, 2, 2, voxel::createVoxel(voxel::VoxelType::Generic, 1)));
	ASSERT_TRUE(testVolume()->setVoxel(3, 2, 2, voxel::createVoxel(voxel::VoxelType::Generic, 1)));

	ASSERT_TRUE(sceneMgr()->testStartSceneJob(SceneJobType::CropVolume, nodeId));
	ASSERT_TRUE(sceneMgr()->testStartSceneJob(SceneJobType::ScaleUpVolume, nodeId));
	ASSERT_EQ(1, _sceneMgr->pendingSceneJobs());
	ASSERT_TRUE(_sceneMgr->cancelPendingSceneJob(0));
	EXPECT_EQ(0, _sceneMgr->pendingSceneJobs());
	waitForSceneJob();
	ASSERT_NE(nullptr, testVolume());
	EXPECT_EQ((voxel::Region(2, 2, 2, 3, 2, 2)), testVolume()->region());
}

TEST_F(SceneManagerTest, testCutReleasesBoxSelection) {
	const core::UUID nodeUUID = _sceneMgr->activeNodeUUID();
	const math::Vec3i cutPos(1, 1, 1);
	const math::Vec3i editPos(0, 1, 1);
	const voxel::Voxel voxel = voxel::createVoxel(voxel::VoxelType::Generic, 1);
	ASSERT_TRUE(testVolume()->setVoxel(cutPos, voxel));
	ASSERT_TRUE(testVolume()->setVoxel(editPos, voxel));
	Modifier &modifier = _sceneMgr->modifier();
	modifier.selectBrush().setSelectMode(SelectMode::Box3D);
	_sceneMgr->selectionSetBounds(nodeUUID, voxel::Region(cutPos, cutPos));
	ASSERT_TRUE(_sceneMgr->hasSelection(nodeUUID));
	ASSERT_TRUE(_sceneMgr->nodeCut(nodeUUID));
	EXPECT_FALSE(_sceneMgr->hasSelection(nodeUUID));
	EXPECT_TRUE(voxel::isAir(testVolume()->voxel(cutPos).getMaterial()));
	ASSERT_TRUE(testSetVoxelOnRealNode(editPos, 2));
	EXPECT_EQ(2, testVolume()->voxel(editPos).getColor());
	modifier.endBrush();
}

TEST_F(SceneManagerTest, testUndoRedoModification) {
	EXPECT_FALSE(_sceneMgr->dirty());
	ASSERT_TRUE(testSetVoxel(testMins()));
	EXPECT_TRUE(_sceneMgr->dirty());

	memento::MementoHandler &mementoHandler = _sceneMgr->mementoHandler();
	for (int i = 0; i < 3; ++i) {
		ASSERT_TRUE(mementoHandler.canUndo());
		EXPECT_TRUE(voxel::isBlocked(testVolume()->voxel(0, 0, 0).getMaterial()));
		EXPECT_TRUE(_sceneMgr->undo());
		// EXPECT_FALSE(dirty()); see todo at undo() and activate me
		ASSERT_FALSE(mementoHandler.canUndo());
		EXPECT_TRUE(voxel::isAir(testVolume()->voxel(0, 0, 0).getMaterial()));

		ASSERT_TRUE(mementoHandler.canRedo());
		EXPECT_TRUE(_sceneMgr->redo());
		EXPECT_TRUE(_sceneMgr->dirty());
		ASSERT_TRUE(mementoHandler.canUndo());
		ASSERT_FALSE(mementoHandler.canRedo());
		EXPECT_TRUE(voxel::isBlocked(testVolume()->voxel(0, 0, 0).getMaterial()));
	}
}

TEST_F(SceneManagerTest, testUndoRedoVolumeGizmoShiftAfterPartialEdits) {
	const core::UUID nodeUUID = _sceneMgr->activeNodeUUID();
	const voxel::Region originalRegion = testVolume()->region();
	const math::Vec3i first(0);
	const math::Vec3i second(1);
	ASSERT_TRUE(testVolume()->setVoxel(first, voxel::createVoxel(voxel::VoxelType::Generic, 1)));
	_sceneMgr->modified(nodeUUID, voxel::Region(first, first));
	ASSERT_TRUE(testVolume()->setVoxel(second, voxel::createVoxel(voxel::VoxelType::Generic, 2)));
	_sceneMgr->modified(nodeUUID, voxel::Region(second, second));

	// The viewport records only the final volume region when releasing the gizmo.
	memento::MementoHandler &handler = _sceneMgr->mementoHandler();
	const math::Vec3i shift(8, 0, 0);
	handler.lock();
	_sceneMgr->nodeShift(nodeUUID, shift);
	handler.unlock();
	const voxel::Region shiftedRegion = testVolume()->region();
	ASSERT_TRUE(handler.markModification(_sceneMgr->sceneGraph(), _sceneMgr->sceneGraph().node(nodeUUID), shiftedRegion));

	ASSERT_TRUE(_sceneMgr->undo());
	EXPECT_EQ(originalRegion, testVolume()->region());
	EXPECT_EQ(1, testVolume()->voxel(first).getColor());
	EXPECT_EQ(2, testVolume()->voxel(second).getColor());
	ASSERT_TRUE(_sceneMgr->redo());
	EXPECT_EQ(shiftedRegion, testVolume()->region());
	EXPECT_EQ(1, testVolume()->voxel(first + shift).getColor());
	EXPECT_EQ(2, testVolume()->voxel(second + shift).getColor());
}

TEST_F(SceneManagerTest, testNodeAddUndoRedo) {
	EXPECT_NE(InvalidNodeId, _sceneMgr->addModelChild("second node", 1, 1, 1));
	EXPECT_NE(InvalidNodeId, _sceneMgr->addModelChild("third node", 1, 1, 1));
	EXPECT_EQ(3u, _sceneMgr->mementoHandler().stateSize());

	memento::MementoHandler &mementoHandler = _sceneMgr->mementoHandler();
	EXPECT_TRUE(mementoHandler.canUndo());
	EXPECT_FALSE(mementoHandler.canRedo());
	EXPECT_EQ(3u, _sceneMgr->sceneGraph().size()) << _sceneMgr->sceneGraph();

	for (int i = 0; i < 3; ++i) {
		SCOPED_TRACE(i);
		{
			EXPECT_EQ(2u, mementoHandler.statePosition());
			ASSERT_TRUE(mementoHandler.canUndo());
			EXPECT_TRUE(_sceneMgr->undo());
			EXPECT_EQ(1u, mementoHandler.statePosition());
			ASSERT_TRUE(mementoHandler.canUndo());
			ASSERT_TRUE(mementoHandler.canRedo());
			EXPECT_EQ(2u, _sceneMgr->sceneGraph().size()) << _sceneMgr->sceneGraph();
		}
		{
			EXPECT_TRUE(_sceneMgr->undo());
			ASSERT_FALSE(mementoHandler.canUndo());
			ASSERT_TRUE(mementoHandler.canRedo());
			EXPECT_EQ(1u, _sceneMgr->sceneGraph().size()) << _sceneMgr->sceneGraph();
		}
		{
			EXPECT_TRUE(_sceneMgr->redo());
			ASSERT_TRUE(mementoHandler.canUndo());
			ASSERT_TRUE(mementoHandler.canRedo());
			EXPECT_EQ(2u, _sceneMgr->sceneGraph().size()) << _sceneMgr->sceneGraph();
		}
		{
			EXPECT_TRUE(_sceneMgr->redo());
			ASSERT_TRUE(mementoHandler.canUndo());
			ASSERT_FALSE(mementoHandler.canRedo());
			EXPECT_EQ(3u, _sceneMgr->sceneGraph().size()) << _sceneMgr->sceneGraph();
		}
	}
}

TEST_F(SceneManagerTest, testUndoRedoModificationMultipleNodes) {
	memento::MementoHandler &mementoHandler = _sceneMgr->mementoHandler();
	EXPECT_EQ(1u, mementoHandler.stateSize());
	// modification
	ASSERT_TRUE(testSetVoxel(testMins(), 1));
	EXPECT_EQ(2u, mementoHandler.stateSize());

	// new node
	EXPECT_NE(-1, _sceneMgr->addModelChild("second node", 1, 1, 1));
	EXPECT_EQ(3u, mementoHandler.stateSize());

	// modification of the new node
	ASSERT_TRUE(testSetVoxel(testMins(), 2));
	EXPECT_EQ(4u, mementoHandler.stateSize());

	// modification of the new node
	ASSERT_TRUE(testSetVoxel(testMins(), 3));
	EXPECT_EQ(5u, mementoHandler.stateSize());

	// last state is the active state
	EXPECT_EQ(4u, mementoHandler.statePosition());

	for (int i = 0; i < 3; ++i) {
		const int nodeId = _sceneMgr->sceneGraph().activeNode();
		EXPECT_EQ(3, testVolume()->voxel(0, 0, 0).getColor());
		{
			// undo modification in second volume
			ASSERT_TRUE(mementoHandler.canUndo());
			ASSERT_TRUE(_sceneMgr->undo());
			EXPECT_EQ(2, testVolume()->voxel(0, 0, 0).getColor());
			EXPECT_EQ(nodeId, _sceneMgr->sceneGraph().activeNode());
		}
		{
			// undo modification in second volume
			ASSERT_TRUE(mementoHandler.canUndo());
			ASSERT_TRUE(_sceneMgr->undo());
			EXPECT_TRUE(voxel::isAir(testVolume()->voxel(0, 0, 0).getMaterial()))
				<< "color is " << (int)testVolume()->voxel(0, 0, 0).getColor();
			EXPECT_EQ(nodeId, _sceneMgr->sceneGraph().activeNode());
		}
		{
			// undo adding a new node
			EXPECT_EQ(2u, _sceneMgr->sceneGraph().size()) << _sceneMgr->sceneGraph();
			ASSERT_TRUE(mementoHandler.canUndo());
			ASSERT_TRUE(_sceneMgr->undo());
			EXPECT_EQ(1u, _sceneMgr->sceneGraph().size()) << _sceneMgr->sceneGraph();
			EXPECT_NE(nodeId, _sceneMgr->sceneGraph().activeNode());
		}
		{
			// undo modification in first volume
			ASSERT_TRUE(mementoHandler.canUndo());
			EXPECT_EQ(1, testVolume()->voxel(0, 0, 0).getColor());
			ASSERT_TRUE(_sceneMgr->undo());
			EXPECT_TRUE(voxel::isAir(testVolume()->voxel(0, 0, 0).getMaterial()))
				<< "color is " << (int)testVolume()->voxel(0, 0, 0).getColor();
		}
		{
			// redo modification in first volume
			ASSERT_FALSE(mementoHandler.canUndo());
			ASSERT_TRUE(mementoHandler.canRedo());
			ASSERT_TRUE(_sceneMgr->redo());
			EXPECT_EQ(1, testVolume()->voxel(0, 0, 0).getColor());
		}
		{
			// redo add new node
			ASSERT_TRUE(mementoHandler.canUndo());
			ASSERT_TRUE(mementoHandler.canRedo());
			ASSERT_TRUE(_sceneMgr->redo());
			EXPECT_TRUE(voxel::isAir(testVolume()->voxel(0, 0, 0).getMaterial()))
				<< "color is " << (int)testVolume()->voxel(0, 0, 0).getColor();
		}
		{
			// redo modification in second volume
			ASSERT_TRUE(mementoHandler.canUndo());
			ASSERT_TRUE(mementoHandler.canRedo());
			EXPECT_TRUE(_sceneMgr->redo());
			EXPECT_EQ(2, testVolume()->voxel(0, 0, 0).getColor());
		}
		{
			// redo modification in second volume
			ASSERT_TRUE(mementoHandler.canUndo());
			ASSERT_TRUE(mementoHandler.canRedo());
			EXPECT_TRUE(_sceneMgr->redo());
			EXPECT_EQ(3, testVolume()->voxel(0, 0, 0).getColor());
		}
		ASSERT_FALSE(mementoHandler.canRedo());
	}
}

TEST_F(SceneManagerTest, testRenameUndoRedo) {
	memento::MementoHandler &mementoHandler = _sceneMgr->mementoHandler();
	EXPECT_EQ(1u, mementoHandler.stateSize());
	EXPECT_TRUE(_sceneMgr->nodeRename(_sceneMgr->sceneGraph().activeNodeUUID(), "newname"));
	EXPECT_EQ(2u, mementoHandler.stateSize());

	for (int i = 0; i < 3; ++i) {
		EXPECT_TRUE(mementoHandler.canUndo());
		EXPECT_FALSE(mementoHandler.canRedo());
		EXPECT_TRUE(_sceneMgr->undo());
		EXPECT_FALSE(mementoHandler.canUndo());
		EXPECT_TRUE(mementoHandler.canRedo());
		EXPECT_TRUE(_sceneMgr->redo());
	}
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	EXPECT_EQ("newname", _sceneMgr->sceneGraph().node(nodeId).name());
}

TEST_F(SceneManagerTest, testCopyPaste) {
	testSetVoxel(testMins(), 1);
	testSelect(testMins(), testMaxs());
	const scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraphModelNodeByUUID(_sceneMgr->activeNodeUUID());
	ASSERT_NE(nullptr, node);
	EXPECT_TRUE(_sceneMgr->hasSelection(node->uuid()));
	EXPECT_TRUE(_sceneMgr->nodeCopy(node->uuid()));

	EXPECT_NE(-1, _sceneMgr->addModelChild("paste target", 1, 1, 1));
	EXPECT_TRUE(_sceneMgr->paste(testMins()));
	EXPECT_EQ(1, testVolume()->voxel(0, 0, 0).getColor());
}

TEST_F(SceneManagerTest, testSelectionToNewNode) {
	const math::Vec3i pos = testMins();
	ASSERT_TRUE(testSetVoxel(pos, 1));
	testSelect(pos, testMaxs());
	const int sourceNodeId = _sceneMgr->sceneGraph().activeNode();
	const core::UUID sourceUUID = _sceneMgr->sceneGraph().uuid(sourceNodeId);
	ASSERT_TRUE(_sceneMgr->hasSelection(sourceUUID));
	const size_t nodeCountBefore = _sceneMgr->sceneGraph().size();

	ASSERT_EQ(1, command::executeCommands("selectiontonewnode"));

	EXPECT_EQ(nodeCountBefore + 1, _sceneMgr->sceneGraph().size());
	EXPECT_FALSE(_sceneMgr->hasSelection(sourceUUID));
	const int newNodeId = _sceneMgr->sceneGraph().activeNode();
	EXPECT_NE(sourceNodeId, newNodeId);
	const scenegraph::SceneGraphNode *newNode = _sceneMgr->sceneGraphModelNode(newNodeId);
	ASSERT_NE(nullptr, newNode);
	EXPECT_EQ(1, voxelutil::countVoxels(*newNode->volume()));
	EXPECT_EQ(1, newNode->volume()->voxel(pos).getColor());
	// Source voxels stay in place; only the selection is cleared
	EXPECT_EQ(1, _sceneMgr->volume(sourceUUID)->voxel(pos).getColor());
}

TEST_F(SceneManagerTest, testExceedsMaxSuggestedVolumeSize) {
	util::ScopedVarChange scoped(cfg::VoxEditMaxSuggestedVolumeSize, "32");
	const voxel::Region region{0, 33};
	ASSERT_TRUE(_sceneMgr->newScene(true, "newscene", region));
	ASSERT_TRUE(_sceneMgr->exceedsMaxSuggestedVolumeSize());

	const voxel::Region regionSmall{0, 15};
	ASSERT_TRUE(_sceneMgr->newScene(true, "newscene", regionSmall));
	ASSERT_FALSE(_sceneMgr->exceedsMaxSuggestedVolumeSize());
}

TEST_F(SceneManagerTest, testEstimatedVolumeSizeLimit) {
	const util::ScopedVarChange limit(cfg::VoxEditMaxSuggestedVolumeSize, 128);
	EXPECT_FALSE(_sceneMgr->exceedsMaxSuggestedVolumeSize(101.0 * 2.0 * 101.0));
	EXPECT_TRUE(_sceneMgr->exceedsMaxSuggestedVolumeSize(2001.0 * 2.0 * 2001.0));
	EXPECT_FALSE(_sceneMgr->exceedsMaxSuggestedVolumeSize(128.0 * 128.0 * 128.0));
}

TEST_F(SceneManagerTest, testMergeVengiFile) {
	loadVengiFile("test-merge.vengi");
	if (HasFailure()) {
		return;
	}

	ASSERT_EQ(2u, _sceneMgr->sceneGraph().size());
	_sceneMgr->mergeNodes(NodeMergeFlags::All);
	ASSERT_EQ(1u, _sceneMgr->sceneGraph().size());

	const scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraph().firstModelNode();
	ASSERT_NE(nullptr, node);
	const voxel::RawVolume *v = _sceneMgr->volume(node->uuid());
	ASSERT_NE(nullptr, v);
	EXPECT_EQ(16, voxelutil::countVoxels(*v));
	const voxel::Region region(-2, 0, 0, 3, 1, 1);
	EXPECT_EQ(region.getDimensionsInVoxels(), v->region().getDimensionsInVoxels());
	EXPECT_EQ(region.getLowerCorner(), v->region().getLowerCorner());
	const scenegraph::SceneGraphTransform &transform = node->transform(0);
	EXPECT_EQ(transform.localTranslation(), math::Vec3f(0.0f));
	EXPECT_EQ(transform.localScale(), math::Vec3f(1.0f));
}

TEST_F(SceneManagerTest, testMerge2VengiFile) {
	loadVengiFile("test-merge2.vengi");
	if (HasFailure()) {
		return;
	}

	ASSERT_EQ(3u, _sceneMgr->sceneGraph().size());
	_sceneMgr->mergeNodes(NodeMergeFlags::All);
	ASSERT_EQ(1u, _sceneMgr->sceneGraph().size());

	const scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraph().firstModelNode();
	ASSERT_NE(nullptr, node);
	const voxel::RawVolume *v = _sceneMgr->volume(node->uuid());
	ASSERT_NE(nullptr, v);
	EXPECT_EQ(132, voxelutil::countVoxels(*v));
	const voxel::Region region(0, 0, -1, 3, 9, 5);
	EXPECT_EQ(region.getDimensionsInVoxels(), v->region().getDimensionsInVoxels());
	EXPECT_EQ(region.getLowerCorner(), v->region().getLowerCorner());
	const scenegraph::SceneGraphTransform &transform = node->transform(0);
	EXPECT_EQ(transform.localTranslation(), math::Vec3f(0.0f));
	EXPECT_EQ(transform.localScale(), math::Vec3f(1.0f));
}

TEST_F(SceneManagerTest, testMerge2VengiFileBakeTransform) {
	loadVengiFile("test-merge2.vengi");
	if (HasFailure()) {
		return;
	}

	ASSERT_EQ(3u, _sceneMgr->sceneGraph().size());
	{
		SCOPED_TRACE("K_Foot_Right");
		const scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraph().findNodeByName("K_Foot_Right");
		ASSERT_NE(nullptr, node);
		ASSERT_TRUE(node->isModelNode());
		const voxel::Region originalRegion = _sceneMgr->volume(node->uuid())->region();
		ASSERT_EQ(originalRegion, voxel::Region(0, 0, 0, 3, 5, 3));
		_sceneMgr->nodeBakeTransform(node->uuid());
		const voxel::Region newRegion = _sceneMgr->volume(node->uuid())->region();
		ASSERT_EQ(newRegion, voxel::Region(0, 0, -1, 3, 5, 2));
		EXPECT_VEC_NEAR(math::Vec3f(0.0f, 0.0f, 0.0f), node->transform().worldTranslation(), 0.0001f);
	}
	{
		SCOPED_TRACE("K_Toe_Right");
		const scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraph().findNodeByName("K_Toe_Right");
		ASSERT_NE(nullptr, node);
		ASSERT_TRUE(node->isModelNode());
		const voxel::Region originalRegion = _sceneMgr->volume(node->uuid())->region();
		ASSERT_EQ(originalRegion, voxel::Region(0, 0, 0, 3, 2, 2));
		_sceneMgr->nodeBakeTransform(node->uuid());
		const voxel::Region newRegion = _sceneMgr->volume(node->uuid())->region();
		ASSERT_EQ(newRegion, voxel::Region(0, 0, 3, 3, 2, 5));
		EXPECT_VEC_NEAR(math::Vec3f(0.0f, 0.0f, 0.0f), node->transform().worldTranslation(), 0.0001f);
	}
	{
		SCOPED_TRACE("K_Leg_Right_l");
		const scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraph().findNodeByName("K_Leg_Right_l");
		ASSERT_NE(nullptr, node);
		ASSERT_TRUE(node->isModelNode());
		const voxel::Region originalRegion = _sceneMgr->volume(node->uuid())->region();
		ASSERT_EQ(originalRegion, voxel::Region(0, 0, 0, 1, 5, 1));
		_sceneMgr->nodeBakeTransform(node->uuid());
		const voxel::Region newRegion = _sceneMgr->volume(node->uuid())->region();
		ASSERT_EQ(newRegion, voxel::Region(1, 4, 0, 2, 9, 1));
		EXPECT_VEC_NEAR(math::Vec3f(0.0f, 0.0f, 0.0f), node->transform().worldTranslation(), 0.0001f);
	}
}

TEST_F(SceneManagerTest, testChrKnightBakeTransform) {
	loadVengiFile("chr_knight.vengi");
	if (HasFailure()) {
		return;
	}

	{
		SCOPED_TRACE("K_Waist");
		const scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraph().findNodeByName("K_Waist");
		ASSERT_NE(nullptr, node);
		ASSERT_TRUE(node->isModelNode());
		const voxel::Region originalRegion = _sceneMgr->volume(node->uuid())->region();
		ASSERT_EQ(originalRegion, voxel::Region(0, 0, 0, 8, 3, 6));
		_sceneMgr->nodeBakeTransform(node->uuid());
		const voxel::Region newRegion = _sceneMgr->volume(node->uuid())->region();
		ASSERT_EQ(newRegion, voxel::Region(-3, 14, -3, 5, 17, 3));
		EXPECT_VEC_NEAR(math::Vec3f(0.0f, 0.0f, 0.0f), node->transform().worldTranslation(), 0.0001f);
	}
}

TEST_F(SceneManagerTest, testChrKnightMerge) {
	loadVengiFile("chr_knight.vengi");
	if (HasFailure()) {
		return;
	}

	{
		const scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraph().firstModelNode();
		ASSERT_NE(nullptr, node);
		const voxel::RawVolume *v = _sceneMgr->volume(node->uuid());
		ASSERT_NE(nullptr, v);
	}

	_sceneMgr->mergeNodes(NodeMergeFlags::All);
	ASSERT_EQ(1u, _sceneMgr->sceneGraph().size());

	{
		const scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraph().firstModelNode();
		ASSERT_NE(nullptr, node);
		const voxel::RawVolume *v = _sceneMgr->volume(node->uuid());
		ASSERT_NE(nullptr, v);
		EXPECT_EQ(2612, voxelutil::countVoxels(*v));
	}
}

TEST_F(SceneManagerTest, testChrKnightMergeUndo) {
	loadVengiFile("chr_knight.vengi");
	if (HasFailure()) {
		return;
	}
	{
		ASSERT_EQ(19u, _sceneMgr->sceneGraph().size());
		const scenegraph::SceneGraphNode *chestBefore = _sceneMgr->sceneGraph().findNodeByName("K_Chest");
		ASSERT_NE(nullptr, chestBefore);
		const scenegraph::SceneGraphNode *coreBefore = _sceneMgr->sceneGraph().parentNode(*chestBefore);
		ASSERT_NE(nullptr, coreBefore);
		ASSERT_EQ(coreBefore->name(), "K_Core");
	}

	_sceneMgr->mergeNodes(NodeMergeFlags::All);
	ASSERT_EQ(1u, _sceneMgr->sceneGraph().size());
	EXPECT_TRUE(_sceneMgr->undo());

	{
		ASSERT_EQ(19u, _sceneMgr->sceneGraph().size());
		const scenegraph::SceneGraphNode *chestAfter = _sceneMgr->sceneGraph().findNodeByName("K_Chest");
		ASSERT_NE(nullptr, chestAfter) << "Chest node should be back after undo";
		const scenegraph::SceneGraphNode *coreAfter = _sceneMgr->sceneGraph().parentNode(*chestAfter);
		ASSERT_NE(nullptr, coreAfter) << "Parent should not be the root node, but K_Core";
		ASSERT_NE(coreAfter->id(), 0) << "Parent should not be the root node, but K_Core";
		ASSERT_EQ(coreAfter->name(), "K_Core") << "Parent should be K_Core after undo";
	}

	EXPECT_TRUE(_sceneMgr->redo());
	ASSERT_EQ(1u, _sceneMgr->sceneGraph().size());
	EXPECT_TRUE(_sceneMgr->undo());
	ASSERT_EQ(19u, _sceneMgr->sceneGraph().size());
}

TEST_F(SceneManagerTest, testChrKnightMergeCoverAndHead) {
	loadVengiFile("chr_knight.vengi");
	if (HasFailure()) {
		return;
	}

	ASSERT_EQ(19u, _sceneMgr->sceneGraph().size());

	scenegraph::SceneGraphTransform &transform = _sceneMgr->sceneGraph().node(0).transform(0);
	transform.setWorldOrientation(math::Quatf::wxyz(1.0f, 0.0f, 0.0f, 0.0f));
	_sceneMgr->sceneGraph().updateTransforms();

	const scenegraph::SceneGraphNode *head = _sceneMgr->sceneGraph().findNodeByName("K_Head");
	ASSERT_NE(nullptr, head);

	const voxel::RawVolume *headVolume = _sceneMgr->volume(head->uuid());
	ASSERT_NE(nullptr, headVolume);
	const voxel::Region headRegion = headVolume->region();
	EXPECT_EQ(781, voxelutil::countVoxels(*headVolume));

	const scenegraph::SceneGraphNode *cover = _sceneMgr->sceneGraph().findNodeByName("K_Cover");
	ASSERT_NE(nullptr, cover);
	const voxel::RawVolume *coverVolume = _sceneMgr->volume(cover->uuid());
	ASSERT_NE(nullptr, coverVolume);
	const voxel::Region coverRegion = coverVolume->region();
	EXPECT_EQ(95, voxelutil::countVoxels(*coverVolume));

	_sceneMgr->mergeNodes(head->uuid(), cover->uuid());
	ASSERT_EQ(18u, _sceneMgr->sceneGraph().size());

	const scenegraph::SceneGraphNode *mergedHead = _sceneMgr->sceneGraph().findNodeByName("K_Head");
	ASSERT_NE(nullptr, mergedHead);
	const voxel::RawVolume *mergedHeadVolume = _sceneMgr->volume(mergedHead->uuid());
	ASSERT_NE(nullptr, mergedHeadVolume);
	const voxel::Region &mergedRegion = mergedHeadVolume->region();

	math::Vec3i expectedDimensions(9, 14, 14);

	EXPECT_EQ(expectedDimensions, mergedRegion.getDimensionsInVoxels())
		<< "Original head: " << headRegion.toString() << " Original cover: " << coverRegion.toString();
	// TODO: check the mins of the region here - doesn't currently work
	EXPECT_EQ(876, voxelutil::countVoxels(*mergedHeadVolume));
}

// Verify that merging nodes with a rotated root node doesn't double-apply the root rotation
TEST_F(SceneManagerTest, testChrKnightMergeWithRootRotation) {
	loadVengiFile("chr_knight.vengi");
	if (HasFailure()) {
		return;
	}

	ASSERT_EQ(19u, _sceneMgr->sceneGraph().size());

	// The chr_knight model has a 180-degree rotation on the root node.
	// After merge, the merged node should have the same voxel count regardless
	// of whether the root has a rotation or not.
	_sceneMgr->mergeNodes(NodeMergeFlags::All);
	ASSERT_EQ(1u, _sceneMgr->sceneGraph().size());

	const scenegraph::SceneGraphNode *mergedNode = _sceneMgr->sceneGraph().firstModelNode();
	ASSERT_NE(nullptr, mergedNode);
	const voxel::RawVolume *mergedVolume = _sceneMgr->volume(mergedNode->uuid());
	ASSERT_NE(nullptr, mergedVolume);
	const int mergedVoxels = voxelutil::countVoxels(*mergedVolume);
	const voxel::Region mergedRegion = mergedVolume->region();

	// Undo the merge
	EXPECT_TRUE(_sceneMgr->undo());
	ASSERT_EQ(19u, _sceneMgr->sceneGraph().size());

	// Now reset the root rotation to identity and merge again
	scenegraph::SceneGraphTransform &transform = _sceneMgr->sceneGraph().node(0).transform(0);
	transform.setWorldOrientation(math::Quatf::wxyz(1.0f, 0.0f, 0.0f, 0.0f));
	_sceneMgr->sceneGraph().updateTransforms();

	_sceneMgr->mergeNodes(NodeMergeFlags::All);
	ASSERT_EQ(1u, _sceneMgr->sceneGraph().size());

	const scenegraph::SceneGraphNode *mergedNodeNoRot = _sceneMgr->sceneGraph().firstModelNode();
	ASSERT_NE(nullptr, mergedNodeNoRot);
	const voxel::RawVolume *mergedVolumeNoRot = _sceneMgr->volume(mergedNodeNoRot->uuid());
	ASSERT_NE(nullptr, mergedVolumeNoRot);
	const int mergedVoxelsNoRot = voxelutil::countVoxels(*mergedVolumeNoRot);
	const voxel::Region mergedRegionNoRot = mergedVolumeNoRot->region();

	// The voxel count should be the same whether or not the root has a rotation
	EXPECT_EQ(mergedVoxels, mergedVoxelsNoRot)
		<< "Voxel count should be identical with and without root rotation";
	// The dimensions should be the same (rotation is 180 degrees so it's a flip)
	EXPECT_EQ(mergedRegion.getDimensionsInVoxels(), mergedRegionNoRot.getDimensionsInVoxels())
		<< "Dimensions should be identical with and without root rotation";
}

// Verify that merging a subset of visible nodes preserves world-space positions
// even when the root node has a rotation applied
TEST_F(SceneManagerTest, testChrKnightMergeVisibleLeftLeg) {
	loadVengiFile("chr_knight.vengi");
	if (HasFailure()) {
		return;
	}

	ASSERT_EQ(19u, _sceneMgr->sceneGraph().size());

	// Hide all nodes, then show only the left leg subtree
	for (auto iter = _sceneMgr->sceneGraph().beginModel(); iter != _sceneMgr->sceneGraph().end(); ++iter) {
		_sceneMgr->nodeSetVisible((*iter).uuid(), false);
	}

	const char *leftLegNodes[] = {"K_Leg_Left_u", "K_Knee_Left", "K_Leg_Left_l", "K_Foot_Left", "K_Toe_Left"};
	int totalVoxelsBefore = 0;
	for (const char *name : leftLegNodes) {
		const scenegraph::SceneGraphNode *n = _sceneMgr->sceneGraph().findNodeByName(name);
		ASSERT_NE(nullptr, n) << "Node " << name << " not found";
		_sceneMgr->nodeSetVisible(n->uuid(), true);
		const voxel::RawVolume *v = _sceneMgr->volume(n->uuid());
		ASSERT_NE(nullptr, v);
		totalVoxelsBefore += voxelutil::countVoxels(*v);
	}

	// Compute world-space AABB of the visible nodes before merge by transforming
	// each voxel position through the node's world matrix
	math::Vec3f worldMins(FLT_MAX);
	math::Vec3f worldMaxs(-FLT_MAX);
	for (const char *name : leftLegNodes) {
		const scenegraph::SceneGraphNode *n = _sceneMgr->sceneGraph().findNodeByName(name);
		const math::Mat4f wm = _sceneMgr->sceneGraph().worldMatrix(*n);
		const voxel::RawVolume *v = _sceneMgr->volume(n->uuid());
		voxelutil::visitVolume(*v, [&](int x, int y, int z, const voxel::Voxel &voxel) {
			if (voxel::isAir(voxel.getMaterial())) {
				return;
			}
			const math::Vec3f worldPos = math::Vec3f(wm * math::Vec4f((float)x, (float)y, (float)z, 1.0f));
			worldMins = math::min(worldMins, worldPos);
			worldMaxs = math::max(worldMaxs, worldPos);
		});
	}

	// Merge visible nodes
	_sceneMgr->mergeNodes(NodeMergeFlags::Visible);

	// Find the merged node
	const scenegraph::SceneGraphNode *mergedNode = nullptr;
	for (auto iter = _sceneMgr->sceneGraph().beginModel(); iter != _sceneMgr->sceneGraph().end(); ++iter) {
		if ((*iter).visible()) {
			mergedNode = &(*iter);
			break;
		}
	}
	ASSERT_NE(nullptr, mergedNode) << "No visible merged node found";

	const voxel::RawVolume *mergedVolume = _sceneMgr->volume(mergedNode->uuid());
	ASSERT_NE(nullptr, mergedVolume);

	// All voxels should be preserved (no overlaps in the leg)
	EXPECT_EQ(totalVoxelsBefore, voxelutil::countVoxels(*mergedVolume));

	// Compute world-space AABB of the merged node
	const math::Mat4f mergedWm = _sceneMgr->sceneGraph().worldMatrix(*mergedNode);
	math::Vec3f mergedWorldMins(FLT_MAX);
	math::Vec3f mergedWorldMaxs(-FLT_MAX);
	voxelutil::visitVolume(*mergedVolume, [&](int x, int y, int z, const voxel::Voxel &voxel) {
		if (voxel::isAir(voxel.getMaterial())) {
			return;
		}
		const math::Vec3f worldPos = math::Vec3f(mergedWm * math::Vec4f((float)x, (float)y, (float)z, 1.0f));
		mergedWorldMins = math::min(mergedWorldMins, worldPos);
		mergedWorldMaxs = math::max(mergedWorldMaxs, worldPos);
	});

	// The world-space bounding boxes should match closely (within 1 voxel due to rounding)
	const math::Vec3f tolerance(1.5f);
	EXPECT_NEAR(worldMins.x, mergedWorldMins.x, tolerance.x) << "World min X mismatch";
	EXPECT_NEAR(worldMins.y, mergedWorldMins.y, tolerance.y) << "World min Y mismatch";
	EXPECT_NEAR(worldMins.z, mergedWorldMins.z, tolerance.z) << "World min Z mismatch";
	EXPECT_NEAR(worldMaxs.x, mergedWorldMaxs.x, tolerance.x) << "World max X mismatch";
	EXPECT_NEAR(worldMaxs.y, mergedWorldMaxs.y, tolerance.y) << "World max Y mismatch";
	EXPECT_NEAR(worldMaxs.z, mergedWorldMaxs.z, tolerance.z) << "World max Z mismatch";
}

TEST_F(SceneManagerTest, testMergeSimple) {
	Modifier &modifier = _sceneMgr->modifier();
	int secondNodeId = _sceneMgr->addModelChild("second node", 10, 10, 10);
	int thirdNodeId = _sceneMgr->addModelChild("third node", 10, 10, 10);
	ASSERT_NE(-1, secondNodeId);
	ASSERT_NE(-1, thirdNodeId);

	// set voxel into second node
	EXPECT_TRUE(_sceneMgr->nodeActivate(_sceneMgr->sceneGraph().uuid(secondNodeId)));
	testSetVoxel(math::Vec3i(1, 1, 1), modifier.cursorVoxel().getColor());
	EXPECT_EQ(1, voxelutil::countVoxelsByColor(*_sceneMgr->volume(_sceneMgr->sceneGraph().uuid(secondNodeId)), modifier.cursorVoxel()));

	// set voxel into third node
	EXPECT_TRUE(_sceneMgr->nodeActivate(_sceneMgr->sceneGraph().uuid(thirdNodeId)));
	testSetVoxel(math::Vec3i(2, 2, 2), modifier.cursorVoxel().getColor());
	EXPECT_EQ(1, voxelutil::countVoxelsByColor(*_sceneMgr->volume(_sceneMgr->sceneGraph().uuid(thirdNodeId)), modifier.cursorVoxel()));

	// merge and validate
	int newNodeId = _sceneMgr->mergeNodes(_sceneMgr->sceneGraph().uuid(secondNodeId),
										_sceneMgr->sceneGraph().uuid(thirdNodeId));
	const voxel::RawVolume *v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(newNodeId));
	ASSERT_NE(nullptr, v);
	EXPECT_EQ(2, voxelutil::countVoxels(*v));
	EXPECT_FALSE(voxel::isAir(v->voxel(math::Vec3i(1, 1, 1)).getMaterial()));
	EXPECT_FALSE(voxel::isAir(v->voxel(math::Vec3i(2, 2, 2)).getMaterial()));

	// merged nodes are gone
	EXPECT_EQ(nullptr, _sceneMgr->sceneGraphNode(secondNodeId));
	EXPECT_EQ(nullptr, _sceneMgr->sceneGraphNode(thirdNodeId));
}

static void assertRestoredReferencesResolve(scenegraph::SceneGraph &sceneGraph, const core::UUID &modelUUID,
											int expectedRefCount) {
	EXPECT_TRUE(sceneGraph.validate()) << sceneGraph;
	EXPECT_EQ(1u, sceneGraph.size(scenegraph::SceneGraphNodeType::Model));
	EXPECT_EQ((size_t)expectedRefCount, sceneGraph.size(scenegraph::SceneGraphNodeType::ModelReference));

	const scenegraph::SceneGraphNode *model = sceneGraph.findNodeByUUID(modelUUID);
	ASSERT_NE(nullptr, model);
	ASSERT_TRUE(model->isModelNode());
	const voxel::RawVolume *modelVolume = sceneGraph.resolveVolume(*model);
	ASSERT_NE(nullptr, modelVolume);
	EXPECT_EQ(1, voxelutil::countVoxels(*modelVolume));
	EXPECT_FALSE(voxel::isAir(modelVolume->voxel(math::Vec3i(0, 0, 0)).getMaterial()));

	int resolvedRefs = 0;
	for (auto iter = sceneGraph.begin(scenegraph::SceneGraphNodeType::ModelReference); iter != sceneGraph.end();
		 ++iter) {
		const scenegraph::SceneGraphNode &ref = *iter;
		EXPECT_EQ(modelUUID, ref.referenceUUID());
		EXPECT_EQ(model, sceneGraph.findNodeByUUID(ref.referenceUUID()));
		EXPECT_EQ(modelVolume, sceneGraph.resolveVolume(ref));
		++resolvedRefs;
	}
	EXPECT_EQ(expectedRefCount, resolvedRefs);
}

TEST_F(SceneManagerTest, testMergeAllWithModelReferences) {
	Modifier &modifier = _sceneMgr->modifier();
	const int modelId = _sceneMgr->sceneGraph().activeNode();
	ASSERT_NE(InvalidNodeId, modelId);
	EXPECT_TRUE(_sceneMgr->nodeActivate(_sceneMgr->sceneGraph().uuid(modelId)));
	testSetVoxel(math::Vec3i(0, 0, 0), modifier.cursorVoxel().getColor());

	scenegraph::SceneGraphNode &model = _sceneMgr->sceneGraph().node(modelId);
	const core::UUID modelUUID = model.uuid();
	const int refId = scenegraph::createNodeReference(_sceneMgr->sceneGraph(), model);
	ASSERT_NE(InvalidNodeId, refId);
	scenegraph::SceneGraphTransform refTransform;
	refTransform.setWorldTranslation(math::Vec3f(4.0f, 0.0f, 0.0f));
	_sceneMgr->sceneGraph().node(refId).setTransform(0, refTransform);
	_sceneMgr->sceneGraph().updateTransforms();

	ASSERT_EQ(2u, _sceneMgr->sceneGraph().size(scenegraph::SceneGraphNodeType::AllModels));
	ASSERT_TRUE(_sceneMgr->sceneGraph().isReferenced(modelId));

	const int mergedId = _sceneMgr->mergeNodes(NodeMergeFlags::All);
	ASSERT_NE(InvalidNodeId, mergedId);
	EXPECT_EQ(nullptr, _sceneMgr->sceneGraphNode(modelId));
	EXPECT_EQ(nullptr, _sceneMgr->sceneGraphNode(refId));
	EXPECT_EQ(1u, _sceneMgr->sceneGraph().size(scenegraph::SceneGraphNodeType::AllModels));
	EXPECT_TRUE(_sceneMgr->sceneGraph().validate());

	const voxel::RawVolume *v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(mergedId));
	ASSERT_NE(nullptr, v);
	EXPECT_EQ(2, voxelutil::countVoxels(*v));
	EXPECT_FALSE(voxel::isAir(v->voxel(math::Vec3i(0, 0, 0)).getMaterial()));
	EXPECT_FALSE(voxel::isAir(v->voxel(math::Vec3i(4, 0, 0)).getMaterial()));

	ASSERT_TRUE(_sceneMgr->undo());
	assertRestoredReferencesResolve(_sceneMgr->sceneGraph(), modelUUID, 1);

	ASSERT_TRUE(_sceneMgr->redo());
	EXPECT_TRUE(_sceneMgr->sceneGraph().validate()) << _sceneMgr->sceneGraph();
	EXPECT_EQ(1u, _sceneMgr->sceneGraph().size(scenegraph::SceneGraphNodeType::AllModels));
	EXPECT_EQ(0u, _sceneMgr->sceneGraph().size(scenegraph::SceneGraphNodeType::ModelReference));

	// Second undo/redo cycle (catches stale reference remapping / resolve after recreate).
	ASSERT_TRUE(_sceneMgr->undo());
	assertRestoredReferencesResolve(_sceneMgr->sceneGraph(), modelUUID, 1);
	ASSERT_TRUE(_sceneMgr->redo());
	EXPECT_TRUE(_sceneMgr->sceneGraph().validate()) << _sceneMgr->sceneGraph();
	EXPECT_EQ(1u, _sceneMgr->sceneGraph().size(scenegraph::SceneGraphNodeType::AllModels));
}

TEST_F(SceneManagerTest, testMergeAllWithMultipleModelReferences) {
	Modifier &modifier = _sceneMgr->modifier();
	const int modelId = _sceneMgr->sceneGraph().activeNode();
	ASSERT_NE(InvalidNodeId, modelId);
	EXPECT_TRUE(_sceneMgr->nodeActivate(_sceneMgr->sceneGraph().uuid(modelId)));
	testSetVoxel(math::Vec3i(0, 0, 0), modifier.cursorVoxel().getColor());

	scenegraph::SceneGraphNode &model = _sceneMgr->sceneGraph().node(modelId);
	const core::UUID modelUUID = model.uuid();
	constexpr int refCount = 3;
	for (int i = 0; i < refCount; ++i) {
		const int refId = scenegraph::createNodeReference(_sceneMgr->sceneGraph(), model);
		ASSERT_NE(InvalidNodeId, refId);
		scenegraph::SceneGraphTransform refTransform;
		refTransform.setWorldTranslation(math::Vec3f((float)((i + 1) * 4), 0.0f, 0.0f));
		_sceneMgr->sceneGraph().node(refId).setTransform(0, refTransform);
	}
	_sceneMgr->sceneGraph().updateTransforms();

	ASSERT_EQ(1u + (size_t)refCount, _sceneMgr->sceneGraph().size(scenegraph::SceneGraphNodeType::AllModels));
	ASSERT_EQ((size_t)refCount, _sceneMgr->sceneGraph().size(scenegraph::SceneGraphNodeType::ModelReference));
	ASSERT_TRUE(_sceneMgr->sceneGraph().isReferenced(modelId));

	const int mergedId = _sceneMgr->mergeNodes(NodeMergeFlags::All);
	ASSERT_NE(InvalidNodeId, mergedId);
	EXPECT_EQ(1u, _sceneMgr->sceneGraph().size(scenegraph::SceneGraphNodeType::AllModels));
	EXPECT_EQ(0u, _sceneMgr->sceneGraph().size(scenegraph::SceneGraphNodeType::ModelReference));
	EXPECT_TRUE(_sceneMgr->sceneGraph().validate());

	const voxel::RawVolume *v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(mergedId));
	ASSERT_NE(nullptr, v);
	EXPECT_EQ(1 + refCount, voxelutil::countVoxels(*v));

	ASSERT_TRUE(_sceneMgr->undo());
	assertRestoredReferencesResolve(_sceneMgr->sceneGraph(), modelUUID, refCount);

	ASSERT_TRUE(_sceneMgr->redo());
	EXPECT_TRUE(_sceneMgr->sceneGraph().validate()) << _sceneMgr->sceneGraph();
	EXPECT_EQ(1u, _sceneMgr->sceneGraph().size(scenegraph::SceneGraphNodeType::AllModels));
	EXPECT_EQ(0u, _sceneMgr->sceneGraph().size(scenegraph::SceneGraphNodeType::ModelReference));

	ASSERT_TRUE(_sceneMgr->undo());
	assertRestoredReferencesResolve(_sceneMgr->sceneGraph(), modelUUID, refCount);
}

TEST_F(SceneManagerTest, testNodeActivateByUUIDSurvivesRecreate) {
	const int modelId = _sceneMgr->sceneGraph().activeNode();
	ASSERT_NE(InvalidNodeId, modelId);
	const core::UUID modelUUID = _sceneMgr->sceneGraph().node(modelId).uuid();
	ASSERT_TRUE(_sceneMgr->nodeActivate(modelUUID));
	EXPECT_EQ(modelUUID, _sceneMgr->activeNodeUUID());

	ASSERT_TRUE(_sceneMgr->nodeRemove(modelUUID, false));
	EXPECT_EQ(nullptr, _sceneMgr->sceneGraphNodeByUUID(modelUUID));

	const int newModelId = _sceneMgr->addModelChild("recreated", 1, 1, 1, modelUUID);
	ASSERT_NE(InvalidNodeId, newModelId);
	EXPECT_EQ(modelUUID, _sceneMgr->sceneGraph().node(newModelId).uuid());
	ASSERT_TRUE(_sceneMgr->nodeActivate(modelUUID));
	EXPECT_EQ(newModelId, _sceneMgr->activeNode());
	EXPECT_EQ(modelUUID, _sceneMgr->activeNodeUUID());
}

TEST_F(SceneManagerTest, testDuplicateNodeKeyFrame) {
	scenegraph::SceneGraphTransform transform;
	transform.setWorldTranslation(math::Vec3f(100.0f, 0.0, 0.0f));

	EXPECT_TRUE(_sceneMgr->nodeAddKeyFrame(_sceneMgr->sceneGraph().uuid(1), 1));
	EXPECT_TRUE(_sceneMgr->nodeAddKeyFrame(_sceneMgr->sceneGraph().uuid(1), 10));
	EXPECT_TRUE(_sceneMgr->nodeAddKeyFrame(_sceneMgr->sceneGraph().uuid(1), 20));

	scenegraph::SceneGraphNode &node = _sceneMgr->sceneGraph().node(1);
	node.keyFrame(2).setTransform(transform);
	_sceneMgr->sceneGraph().updateTransforms();

	EXPECT_TRUE(_sceneMgr->nodeAddKeyFrame(_sceneMgr->sceneGraph().uuid(1), 15))
		<< "Expected to insert a new key frame at index 3 (sorting by frameIdx)";
	EXPECT_FLOAT_EQ(100.0f, node.keyFrame(3).transform().worldTranslation().x)
		<< "Expected to get the transform of key frame 2";

	EXPECT_TRUE(_sceneMgr->nodeAddKeyFrame(_sceneMgr->sceneGraph().uuid(1), 30));
	EXPECT_FLOAT_EQ(0.0f, node.keyFrame(5).transform().worldTranslation().x);
}

TEST_F(SceneManagerTest, testMoveKeyFrameUndoRedo) {
	const core::UUID nodeUUID = _sceneMgr->sceneGraph().uuid(1);
	ASSERT_TRUE(_sceneMgr->nodeAddKeyFrame(nodeUUID, 10));
	scenegraph::SceneGraphNode &node = _sceneMgr->sceneGraph().node(1);
	ASSERT_TRUE(node.hasKeyFrame(10));
	ASSERT_FALSE(node.hasKeyFrame(50));

	memento::MementoHandler &mementoHandler = _sceneMgr->mementoHandler();
	ASSERT_TRUE(mementoHandler.canUndo());
	const size_t statesBeforeMove = mementoHandler.stateSize();

	ASSERT_TRUE(_sceneMgr->nodeMoveKeyFrame(nodeUUID, 10, 50));
	EXPECT_FALSE(node.hasKeyFrame(10));
	EXPECT_TRUE(node.hasKeyFrame(50));
	EXPECT_GT(mementoHandler.stateSize(), statesBeforeMove);
	ASSERT_TRUE(mementoHandler.canUndo());

	ASSERT_TRUE(_sceneMgr->undo());
	EXPECT_TRUE(node.hasKeyFrame(10)) << "Moving a keyframe must be undoable";
	EXPECT_FALSE(node.hasKeyFrame(50));

	ASSERT_TRUE(mementoHandler.canRedo());
	ASSERT_TRUE(_sceneMgr->redo());
	EXPECT_FALSE(node.hasKeyFrame(10));
	EXPECT_TRUE(node.hasKeyFrame(50));
}

TEST_F(SceneManagerTest, testKeyFrameDragRecordsMemento) {
	const core::UUID nodeUUID = _sceneMgr->sceneGraph().uuid(1);
	ASSERT_TRUE(_sceneMgr->nodeAddKeyFrame(nodeUUID, 10));
	scenegraph::SceneGraphNode &node = _sceneMgr->sceneGraph().node(1);
	scenegraph::SceneGraphKeyFrames *kfs = node.keyFrames();
	ASSERT_NE(nullptr, kfs);

	bool moved = false;
	for (scenegraph::SceneGraphKeyFrame &kf : *kfs) {
		if (kf.frameIdx == 10) {
			kf.frameIdx = 50;
			moved = true;
		}
	}
	ASSERT_TRUE(moved);
	kfs->sort([](const scenegraph::SceneGraphKeyFrame &a, const scenegraph::SceneGraphKeyFrame &b) {
		return a.frameIdx > b.frameIdx;
	});

	ASSERT_TRUE(_sceneMgr->nodeKeyFramesChanged(nodeUUID));
	EXPECT_FALSE(node.hasKeyFrame(10));
	EXPECT_TRUE(node.hasKeyFrame(50));

	ASSERT_TRUE(_sceneMgr->undo());
	EXPECT_TRUE(node.hasKeyFrame(10)) << "In-place keyframe moves must still record memento";
	EXPECT_FALSE(node.hasKeyFrame(50));
}

TEST_F(SceneManagerTest, testRemoveUnusedColors) {
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraphNode(nodeId);
	ASSERT_NE(nullptr, node) << "Failed to get node for id " << nodeId;
	EXPECT_TRUE(testSetVoxel(testMins(), 1));
	const palette::Palette &palette = node->palette();
	EXPECT_EQ(palette::PaletteMaxColors, (int)palette.size());
	_sceneMgr->nodeRemoveUnusedColors(_sceneMgr->sceneGraph().uuid(nodeId), true);
	EXPECT_EQ(1u, palette.size()) << palette;
}

// https://github.com/vengi-voxel/vengi/issues/418
TEST_F(SceneManagerTest, testDuplicateAndRemove) {
	// prepare scenegraph with multiple nodes and a reference
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	ASSERT_EQ(3u, _sceneMgr->sceneGraph().nodeSize());
	const int cnodeId = _sceneMgr->addModelChild("children", 1, 1, 1);
	ASSERT_NE(cnodeId, InvalidNodeId);
	const int crnodeId = _sceneMgr->nodeReference(_sceneMgr->sceneGraph().uuid(cnodeId));
	ASSERT_NE(crnodeId, InvalidNodeId);
	ASSERT_EQ(5u, _sceneMgr->sceneGraph().nodeSize());

	core::UUID newNodeUUID;
	ASSERT_TRUE(_sceneMgr->nodeDuplicate(_sceneMgr->sceneGraph().uuid(nodeId), &newNodeUUID));
	ASSERT_TRUE(newNodeUUID.isValid());
	ASSERT_EQ(8u, _sceneMgr->sceneGraph().nodeSize());
	ASSERT_TRUE(_sceneMgr->nodeRemove(newNodeUUID, true));
	ASSERT_EQ(5u, _sceneMgr->sceneGraph().nodeSize());
}

TEST_F(SceneManagerTest, testDuplicateAndRemoveChild) {
	// prepare scenegraph with multiple nodes and a reference
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	ASSERT_EQ(3u, _sceneMgr->sceneGraph().nodeSize());
	const int cnodeId = _sceneMgr->addModelChild("children", 1, 1, 1);
	ASSERT_NE(cnodeId, InvalidNodeId);
	const int crnodeId = _sceneMgr->nodeReference(_sceneMgr->sceneGraph().uuid(cnodeId));
	ASSERT_NE(crnodeId, InvalidNodeId);
	_sceneMgr->nodeReference(_sceneMgr->sceneGraph().uuid(cnodeId));
	ASSERT_EQ(6u, _sceneMgr->sceneGraph().nodeSize());

	core::UUID newNodeUUID;
	ASSERT_TRUE(_sceneMgr->nodeDuplicate(_sceneMgr->sceneGraph().uuid(nodeId), &newNodeUUID));
	ASSERT_TRUE(newNodeUUID.isValid());
	ASSERT_EQ(10u, _sceneMgr->sceneGraph().nodeSize());
	ASSERT_TRUE(_sceneMgr->nodeRemove(_sceneMgr->sceneGraph().uuid(cnodeId), true));
	ASSERT_EQ(5u, _sceneMgr->sceneGraph().nodeSize());
}

TEST_F(SceneManagerTest, testHideOthersKeepsReferencesInGroup) {
	const voxel::Region region{0, 1};
	ASSERT_TRUE(_sceneMgr->newScene(true, "hideothers_refs", region));

	scenegraph::SceneGraph &sceneGraph = _sceneMgr->sceneGraph();
	const int modelId = sceneGraph.activeNode();
	ASSERT_NE(InvalidNodeId, modelId);

	// Create the group after the model so the group id is higher than the model id; then
	// create the reference last so its id is higher than the group. That was the failing
	// order for nodehideothers (group shown, then later reference re-hidden).
	scenegraph::SceneGraphNode groupNode(scenegraph::SceneGraphNodeType::Group);
	groupNode.setName("group");
	const int groupId = _sceneMgr->moveNodeToSceneGraph(groupNode, sceneGraph.root().id());
	ASSERT_NE(InvalidNodeId, groupId);
	ASSERT_GT(groupId, modelId);

	ASSERT_TRUE(_sceneMgr->nodeMove(sceneGraph.uuid(modelId), sceneGraph.uuid(groupId),
									scenegraph::NodeMoveFlag::None));

	const int refId = _sceneMgr->nodeReference(sceneGraph.uuid(modelId));
	ASSERT_NE(InvalidNodeId, refId);
	ASSERT_GT(refId, groupId);
	EXPECT_EQ(sceneGraph.node(groupId).uuid(), sceneGraph.node(refId).parentUUID());

	// Sibling outside the group must be hidden
	ASSERT_TRUE(_sceneMgr->nodeActivate(sceneGraph.root().uuid()));
	const int outsideId = _sceneMgr->addModelChild("outside", 1, 1, 1);
	ASSERT_NE(InvalidNodeId, outsideId);
	EXPECT_EQ(sceneGraph.root().uuid(), sceneGraph.node(outsideId).parentUUID());

	ASSERT_EQ(1, command::executeCommands(core::String::format("nodehideothers %i", groupId)));

	EXPECT_TRUE(sceneGraph.node(groupId).visible());
	EXPECT_TRUE(sceneGraph.node(modelId).visible());
	EXPECT_TRUE(sceneGraph.node(refId).visible()) << "Reference nodes in the group must stay visible";
	EXPECT_FALSE(sceneGraph.node(outsideId).visible());
}

// https://github.com/vengi-voxel/vengi/issues/425
TEST_F(SceneManagerTest, testUnReferenceAndUndo) {
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	const voxel::RawVolume *v1 = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	const int rnodeId = _sceneMgr->nodeReference(_sceneMgr->sceneGraph().uuid(nodeId));
	ASSERT_NE(rnodeId, InvalidNodeId);
	ASSERT_EQ(4u, _sceneMgr->sceneGraph().nodeSize());
	ASSERT_EQ(1u, _sceneMgr->sceneGraph().size()) << _sceneMgr->sceneGraph();
	EXPECT_TRUE(_sceneMgr->nodeUnreference(_sceneMgr->sceneGraph().uuid(rnodeId)));
	ASSERT_EQ(2u, _sceneMgr->sceneGraph().size()) << _sceneMgr->sceneGraph();
	ASSERT_NE(v1, _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(rnodeId)));
	EXPECT_TRUE(_sceneMgr->undo());
	ASSERT_EQ(4u, _sceneMgr->sceneGraph().nodeSize());
	ASSERT_EQ(1u, _sceneMgr->sceneGraph().size()) << _sceneMgr->sceneGraph();
	ASSERT_EQ(v1, _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(rnodeId)));
	EXPECT_TRUE(_sceneMgr->redo());
}

// https://github.com/vengi-voxel/vengi/issues/425
// the difference here to testUnReferenceAndUndo() is that the previous created different memento states
// while doing all the actions to got to the state the bug was triggered - this one in turn is importing
// a scene with a reference node and the first action is to unref it
TEST_F(SceneManagerTest, testUnReferenceAndUndoForLoadedScene) {
	voxel::RawVolume v(voxel::Region(0, 0));
	int modelNodeId = InvalidNodeId;
	int referenceNodeId = InvalidNodeId;
	{
		scenegraph::SceneGraph sceneGraph;
		{
			scenegraph::SceneGraphNode model(scenegraph::SceneGraphNodeType::Model);
			model.setUnownedVolume(&v);
			modelNodeId = sceneGraph.emplace(core::move(model));
			ASSERT_NE(modelNodeId, InvalidNodeId);
		}
		{
			scenegraph::SceneGraphNode reference(scenegraph::SceneGraphNodeType::ModelReference);
			ASSERT_TRUE(reference.setReference(sceneGraph.node(modelNodeId)));
			referenceNodeId = sceneGraph.emplace(core::move(reference));
			ASSERT_NE(referenceNodeId, InvalidNodeId);
		}
		sceneGraph.updateTransforms();
		ASSERT_TRUE(sceneMgr()->loadForTest(core::move(sceneGraph)));
	}

	ASSERT_EQ(1u, _sceneMgr->sceneGraph().size()) << _sceneMgr->sceneGraph();
	ASSERT_EQ(3u, _sceneMgr->sceneGraph().nodeSize());
	EXPECT_TRUE(_sceneMgr->nodeUnreference(_sceneMgr->sceneGraph().uuid(referenceNodeId)));
	ASSERT_EQ(2u, _sceneMgr->sceneGraph().size()) << _sceneMgr->sceneGraph();
	ASSERT_EQ(3u, _sceneMgr->sceneGraph().nodeSize());
	EXPECT_TRUE(_sceneMgr->undo());
	EXPECT_TRUE(_sceneMgr->redo());
}

TEST_F(SceneManagerTest, testChangePivotOfParentThenUndo) {
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	ASSERT_EQ(3u, _sceneMgr->sceneGraph().nodeSize());
	const int cnodeId = _sceneMgr->addModelChild("children", 1, 1, 1);
	ASSERT_NE(cnodeId, InvalidNodeId);
	const math::Vec3f clocalTranslationVec = math::Vec3f(10.0f);
	const math::Vec3f cworldTranslationFinal = math::Vec3f(12.0f);
	const scenegraph::KeyFrameIndex keyFrameIndex = 0;
	const math::Mat4f ctranslationMat = math::translate(clocalTranslationVec);
	scenegraph::SceneGraphNode *cnode = _sceneMgr->sceneGraphNode(cnodeId);
	ASSERT_NE(cnode, nullptr);
	EXPECT_EQ(cnode->region().getDimensionsInVoxels(), math::Vec3i(1));
	scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraphNode(nodeId);
	ASSERT_NE(node, nullptr);
	{
		const scenegraph::SceneGraphTransform &ctransform = cnode->transform(keyFrameIndex);
		EXPECT_EQ(node->region().getDimensionsInVoxels(), math::Vec3i(2));

		ASSERT_TRUE(_sceneMgr->nodeUpdateTransform(_sceneMgr->sceneGraph().uuid(cnodeId), ctranslationMat, keyFrameIndex, false));
		ASSERT_VEC_NEAR(ctransform.localTranslation(), clocalTranslationVec, 0.0001f);
		ASSERT_VEC_NEAR(ctransform.worldTranslation(), ctransform.localTranslation(), 0.0001f)
			<< "local and world should match at this point";
		ASSERT_TRUE(_sceneMgr->nodeUpdatePivot(_sceneMgr->sceneGraph().uuid(nodeId), math::Vec3f(1.0f, 1.0f, 1.0f)));
		ASSERT_VEC_NEAR(ctransform.localTranslation(), clocalTranslationVec, 0.0001f);
		ASSERT_VEC_NEAR(ctransform.worldTranslation(), cworldTranslationFinal, 0.0001f);
	}
	ASSERT_TRUE(_sceneMgr->undo());
	{
		const math::Vec3f pivot = node->pivot();
		ASSERT_VEC_NEAR(pivot, math::Vec3f(0.0f), 0.0001f);
		const scenegraph::SceneGraphTransform &ctransform = cnode->transform(keyFrameIndex);
		ASSERT_VEC_NEAR(ctransform.worldTranslation(), clocalTranslationVec, 0.0001f);
		ASSERT_VEC_NEAR(node->pivot(), math::Vec3f(0.0f), 0.0001f);
	}
	ASSERT_TRUE(_sceneMgr->redo());
	{
		const scenegraph::SceneGraphTransform &ctransform = cnode->transform(keyFrameIndex);
		ASSERT_VEC_NEAR(ctransform.worldTranslation(), cworldTranslationFinal, 0.0001f);
		ASSERT_VEC_NEAR(node->pivot(), math::Vec3f(1.0f), 0.0001f);
	}
}

// https://github.com/vengi-voxel/vengi/issues/611
TEST_F(SceneManagerTest, testChangePivotOfRotatedNode) {
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraphNode(nodeId);
	ASSERT_NE(node, nullptr);
	// region is 2x2x2, so size = (2,2,2)
	EXPECT_EQ(node->region().getDimensionsInVoxels(), math::Vec3i(2));

	// Apply a 90-degree rotation around Y axis
	const scenegraph::KeyFrameIndex keyFrameIndex = 0;
	const math::Mat4f rotMat = math::rotate(math::halfPi, math::Vec3f(0.0f, 1.0f, 0.0f));
	ASSERT_TRUE(_sceneMgr->nodeUpdateTransform(_sceneMgr->sceneGraph().uuid(nodeId), rotMat, keyFrameIndex, false));

	// Record the world position of voxel (0,0,0) before pivot change
	const scenegraph::SceneGraphTransform &transform = node->transform(keyFrameIndex);
	const math::Vec3f pivotVoxelSpace = node->pivot() * math::Vec3f(node->region().getDimensionsInVoxels());
	const math::Vec3f worldPosBefore = transform.apply(math::Vec3f(0.0f), pivotVoxelSpace);

	// Change pivot to center (0.5, 0.5, 0.5)
	ASSERT_TRUE(_sceneMgr->nodeUpdatePivot(_sceneMgr->sceneGraph().uuid(nodeId), math::Vec3f(0.5f, 0.5f, 0.5f)));

	// The world position of voxel (0,0,0) should remain the same after pivot change
	const scenegraph::SceneGraphTransform &transformAfter = node->transform(keyFrameIndex);
	const math::Vec3f pivotVoxelSpaceAfter = node->pivot() * math::Vec3f(node->region().getDimensionsInVoxels());
	const math::Vec3f worldPosAfter = transformAfter.apply(math::Vec3f(0.0f), pivotVoxelSpaceAfter);

	ASSERT_VEC_NEAR(worldPosBefore, worldPosAfter, 0.001f)
		<< "Voxel world position should not change when pivot is modified on a rotated node";
}

TEST_F(SceneManagerTest, testAddAnimationThenUndo) {
	ASSERT_TRUE(_sceneMgr->addAnimation("foo"));
	EXPECT_EQ(2u, _sceneMgr->mementoHandler().stateSize());
	EXPECT_EQ(2u, _sceneMgr->sceneGraph().animations().size());
	ASSERT_TRUE(_sceneMgr->undo());
	EXPECT_EQ(1u, _sceneMgr->sceneGraph().animations().size());
}

TEST_F(SceneManagerTest, testSetColorTransparencyUndoRedo) {
	ASSERT_TRUE(testSetVoxel(testMins(), 1));
	const core::UUID nodeUUID = _sceneMgr->activeNodeUUID();
	const palette::Palette &palette = _sceneMgr->activePalette();
	for (uint8_t alpha : {128, 255}) {
		const color::RGBA previousColor = palette.color(1);
		const voxel::Voxel previousVoxel = _sceneMgr->volume(nodeUUID)->voxel(testMins());
		const color::RGBA nextColor(23, 45, 67, alpha);
		{
			memento::ScopedMementoGroup group(_sceneMgr->mementoHandler(), "change alpha");
			ASSERT_TRUE(_sceneMgr->nodeSetColor(nodeUUID, 1, nextColor));
		}
		EXPECT_EQ(nextColor, palette.color(1));
		const voxel::VoxelType expectedType = alpha == 255 ? voxel::VoxelType::Generic : voxel::VoxelType::Transparent;
		EXPECT_EQ(expectedType, _sceneMgr->volume(nodeUUID)->voxel(testMins()).getMaterial());
		ASSERT_TRUE(_sceneMgr->undo());
		EXPECT_EQ(previousColor, palette.color(1));
		EXPECT_EQ(previousVoxel, _sceneMgr->volume(nodeUUID)->voxel(testMins()));
		ASSERT_TRUE(_sceneMgr->redo());
		EXPECT_EQ(nextColor, palette.color(1));
		EXPECT_EQ(expectedType, _sceneMgr->volume(nodeUUID)->voxel(testMins()).getMaterial());
	}
}

TEST_F(SceneManagerTest, testGetSuggestedFilename) {
	EXPECT_EQ("scene.vengi", _sceneMgr->getSuggestedFilename());
	EXPECT_TRUE(_sceneMgr->projectFilename().empty());
	sceneMgr()->setSceneFilename("test.vengi", &voxelformat::VENGIFormat::format());
	EXPECT_EQ("test.vengi", _sceneMgr->getSuggestedFilename());
	EXPECT_EQ("test.vengi", _sceneMgr->projectFilename());
	EXPECT_EQ("test.png", _sceneMgr->getSuggestedFilename("png"));
	EXPECT_EQ("test.png", _sceneMgr->getSuggestedFilename(".png"));
	sceneMgr()->setSceneFilename("path.to/test", &voxelformat::VoxFormat::format());
	EXPECT_EQ("path.to/test.vengi", _sceneMgr->getSuggestedFilename());
	sceneMgr()->setSceneFilename("path.to/test.vox", &voxelformat::VoxFormat::format());
	EXPECT_EQ("path.to/test.vengi", _sceneMgr->getSuggestedFilename());
	EXPECT_TRUE(_sceneMgr->projectFilename().empty());
}

TEST_F(SceneManagerTest, testImportedSceneRecoveryAndProjectSave) {
	const io::FilesystemPtr &filesystem = _testApp->filesystem();
	const core::String original = filesystem->load("rgb_small.vox");
	ASSERT_FALSE(original.empty());
	const core::String stem = "scene-save-test-" + core::UUID::generate().str();
	const core::String sourceName = stem + ".vox";
	const core::String sourcePath = filesystem->homeWritePath(sourceName);
	const core::String projectPath = filesystem->homeWritePath(stem + ".vengi");
	const core::String exportPath = filesystem->homeWritePath(stem + "-export.vox");
	ASSERT_TRUE(filesystem->homeWrite(sourceName, original));
	const auto sourceUnchanged = [&]() {
		const core::String bytes = filesystem->load(sourcePath);
		return bytes.size() == original.size() && memcmp(bytes.c_str(), original.c_str(), bytes.size()) == 0;
	};
	io::FileDescription source;
	source.set(sourcePath);
	ASSERT_TRUE(_sceneMgr->load(source));
	ASSERT_TRUE(sceneMgr()->finishFileLoad());
	EXPECT_EQ(sourcePath, _sceneMgr->filename().name);
	EXPECT_EQ(projectPath, _sceneMgr->getSuggestedFilename());
	EXPECT_TRUE(_sceneMgr->projectFilename().empty());

	const math::Vec3i origin = testMins();
	const uint8_t firstColor = testVolume()->voxel(origin).getColor() == 1 ? 2 : 1;
	const uint8_t secondColor = firstColor == 1 ? 2 : 1;
	ASSERT_TRUE(testSetVoxelOnRealNode(origin, firstColor));
	const core::String snapshot = sceneMgr()->runAutosave();
	const io::FormatDescription &nativeFormat = voxelformat::VENGIFormat::format();
	EXPECT_TRUE(io::isA(snapshot, nativeFormat));
	EXPECT_TRUE(_sceneMgr->dirty());
	EXPECT_TRUE(_sceneMgr->projectFilename().empty());
	EXPECT_TRUE(sourceUnchanged());
	_sceneMgr->modifier().endBrush();
	ASSERT_TRUE(testSetVoxelOnRealNode(origin, secondColor));
	EXPECT_EQ(snapshot, sceneMgr()->runAutosave());
	io::FileDescription recovery;
	recovery.set(snapshot, &nativeFormat);
	scenegraph::SceneGraph recovered;
	const io::ArchivePtr archive = io::openFilesystemArchive(filesystem);
	ASSERT_TRUE(voxelformat::loadFormat(recovery, archive, recovered, {}));
	ASSERT_NE(recovered.firstModelNode(), nullptr);
	EXPECT_EQ(secondColor, recovered.firstModelNode()->volume()->voxel(origin).getColor());

	io::FileDescription output;
	output.set(sourcePath);
	EXPECT_FALSE(_sceneMgr->save(output, SceneSaveMode::Project));
	EXPECT_TRUE(sourceUnchanged());
	output.set(exportPath);
	ASSERT_TRUE(_sceneMgr->save(output));
	EXPECT_TRUE(filesystem->exists(exportPath));
	EXPECT_TRUE(_sceneMgr->dirty());
	EXPECT_TRUE(_sceneMgr->projectFilename().empty());

	output.set(projectPath);
	ASSERT_TRUE(_sceneMgr->save(output, SceneSaveMode::Project));
	EXPECT_EQ(projectPath, _sceneMgr->projectFilename());
	EXPECT_FALSE(_sceneMgr->dirty());
	EXPECT_TRUE(sourceUnchanged());
	ASSERT_TRUE(_sceneMgr->load(output));
	ASSERT_TRUE(sceneMgr()->finishFileLoad());
	EXPECT_EQ(projectPath, _sceneMgr->projectFilename());

	_sceneMgr->markDirty();
	io::FileDescription unwritable;
	unwritable.set(projectPath + "/nested.vengi");
	EXPECT_FALSE(_sceneMgr->save(unwritable, SceneSaveMode::Project));
	EXPECT_EQ(projectPath, _sceneMgr->projectFilename());
	EXPECT_TRUE(_sceneMgr->dirty());

	io::FileDescription missing;
	missing.set(filesystem->homeWritePath(stem + "-missing.vengi"));
	ASSERT_TRUE(_sceneMgr->load(missing));
	EXPECT_FALSE(sceneMgr()->finishFileLoad());
	EXPECT_EQ(projectPath, _sceneMgr->projectFilename());
	EXPECT_TRUE(_sceneMgr->dirty());
	EXPECT_EQ(secondColor, testVolume()->voxel(origin).getColor());

	ASSERT_TRUE(filesystem->homeWrite(stem + ".vengi", original));
	ASSERT_TRUE(_sceneMgr->load(output));
	ASSERT_TRUE(sceneMgr()->finishFileLoad());
	EXPECT_TRUE(_sceneMgr->projectFilename().empty());
	EXPECT_EQ(projectPath, _sceneMgr->filename().name);

	EXPECT_TRUE(filesystem->sysRemoveFile(snapshot));
	EXPECT_TRUE(filesystem->sysRemoveFile(sourcePath));
	EXPECT_TRUE(filesystem->sysRemoveFile(projectPath));
	EXPECT_TRUE(filesystem->sysRemoveFile(exportPath));
}

TEST_F(SceneManagerTest, testReduceColors) {
	Modifier &modifier = _sceneMgr->modifier();
	const voxel::Region region{0, 5};
	ASSERT_TRUE(_sceneMgr->newScene(true, "newscene", region));

	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	voxel::RawVolume *v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	core::Buffer<uint8_t> srcBuf;
	voxel::Voxel targetVoxel = modifier.cursorVoxel();
	for (int i = 0; i < 4; ++i) {
		v->setVoxel(math::Vec3i(i, 1, 1), voxel::createVoxel(voxel::VoxelType::Generic, i));
		v->setVoxel(math::Vec3i(i, i, i), voxel::createVoxel(voxel::VoxelType::Generic, i));
		if (i != targetVoxel.getColor()) {
			srcBuf.push_back(i);
		}
	}
	EXPECT_EQ(2, voxelutil::countVoxelsByColor(*v, targetVoxel));
	EXPECT_TRUE(_sceneMgr->nodeReduceColors(_sceneMgr->sceneGraph().node(nodeId).uuid(), srcBuf, targetVoxel.getColor()));
	EXPECT_EQ(7, voxelutil::countVoxelsByColor(*v, targetVoxel));
}

TEST_F(SceneManagerTest, testRemoveColors) {
	Modifier &modifier = _sceneMgr->modifier();
	const voxel::Region region{0, 0};

	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	voxel::RawVolume *v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	voxel::Voxel targetVoxel = modifier.cursorVoxel();
	v->setVoxel(0, 0, 0, targetVoxel);
	EXPECT_EQ(targetVoxel.getColor(), v->voxel(0, 0, 0).getColor());
	EXPECT_TRUE(_sceneMgr->nodeRemoveColor(_sceneMgr->sceneGraph().uuid(nodeId), targetVoxel.getColor()));
	EXPECT_NE(targetVoxel.getColor(), v->voxel(0, 0, 0).getColor());
	EXPECT_TRUE(voxel::isBlocked(v->voxel(0, 0, 0).getMaterial()));
}

TEST_F(SceneManagerTest, testSelectSceneMarkers) {
	video::Camera camera;
	camera.setNearPlane(0.1f);
	camera.setFarPlane(50.0f);
	camera.setSize(math::Vec2i(800, 600));
	camera.setWorldPosition(math::Vec3f(30.0f, 0.0f, 10.0f));
	camera.lookAt(math::Vec3f(30.0f, 0.0f, 0.0f), math::Vec3f(0, 1, 0));
	camera.update(0.0);
	_sceneMgr->setActiveCamera(&camera, false);
	_sceneMgr->setMousePos(400, 300);

	const core::UUID model = _sceneMgr->activeNodeUUID();
	const auto &graph = _sceneMgr->sceneGraph();
	for (const auto type : {scenegraph::SceneGraphNodeType::Light, scenegraph::SceneGraphNodeType::Data,
						   scenegraph::SceneGraphNodeType::Camera}) {
		SCOPED_TRACE((int)type);
		scenegraph::SceneGraphNode node(type);
		scenegraph::SceneGraphTransform transform;
		transform.setLocalTranslation(math::Vec3f(30.0f, 0.0f, 0.0f));
		node.setTransform(0, transform);
		const core::UUID uuid = node.uuid();
		const int id = _sceneMgr->moveNodeToSceneGraph(node, graph.root().id());
		ASSERT_NE(InvalidNodeId, id);
		_sceneMgr->nodeActivate(model);
		ASSERT_EQ(1, command::executeCommands("mouse_scene"));
		EXPECT_EQ(id, _sceneMgr->activeNode());
		ASSERT_TRUE(_sceneMgr->nodeRemove(uuid, false));
	}
	_sceneMgr->setActiveCamera(nullptr, false);
}

TEST_F(SceneManagerTest, testTraceClearsPreviousNormal) {
	ASSERT_TRUE(_sceneMgr->newScene(true, "trace_normal", voxel::Region(-3, 3)));
	voxel::RawVolume *volume = _sceneMgr->volume(_sceneMgr->activeNodeUUID());
	ASSERT_NE(nullptr, volume);
	volume->setVoxel(0, 0, 0, voxel::Voxel(voxel::VoxelType::Generic, 1, 8));
	volume->setVoxel(1, 0, 0, voxel::Voxel(voxel::VoxelType::Generic, 1));
	Modifier &modifier = _sceneMgr->modifier();
	modifier.setBrushType(BrushType::Shape);
	modifier.shapeBrush().setStrokeMode();
	video::Camera camera;
	camera.setNearPlane(0.1f);
	camera.setFarPlane(30.0f);
	camera.setFieldOfView(45.0f);
	camera.setSize(math::Vec2i(800, 600));
	_sceneMgr->setActiveCamera(&camera, false);
	_sceneMgr->setMousePos(400, 300);
	for (int x = 0; x < 2; ++x) {
		camera.setWorldPosition(math::Vec3f(x + 0.5f, 0.5f, 10.0f));
		camera.lookAt(math::Vec3f(x + 0.5f, 0.5f, 0.0f), math::Vec3f(0, 1, 0));
		camera.update(0.0);
		ASSERT_TRUE(_sceneMgr->trace(false, true, math::Mat4f(1.0f)));
		ASSERT_TRUE(sceneMgr()->getPickResult().didHit);
		EXPECT_EQ(math::Vec3i(x, 0, 0), sceneMgr()->getPickResult().hitVoxel);
		EXPECT_EQ(x == 0 ? 8 : NO_NORMAL, _sceneMgr->hitCursorVoxel().getNormal());
	}
}

TEST_F(SceneManagerTest, testStrokeGestureInputAndUndo) {
	ASSERT_TRUE(_sceneMgr->newScene(true, "stroke_gesture", voxel::Region(0, 0, 0, 8, 2, 2)));
	Modifier &modifier = _sceneMgr->modifier();
	modifier.shapeBrush().setStrokeMode();
	modifier.setCursorPosition(math::Vec3i(0), voxel::FaceNames::PositiveY);
	voxel::RawVolume *volume = _sceneMgr->volume(_sceneMgr->activeNodeUUID());
	ASSERT_NE(nullptr, volume);
	core::ScopedBindingContext bindingContext(core::BindingContext::Context2);
	command::executeCommands("+actionexecute 1 0.0");
	EXPECT_FALSE(voxel::isAir(volume->voxel(0, 0, 0).getMaterial())) << "Apply the first dab on press";
	modifier.setCursorPosition(math::Vec3i(4, 0, 0), voxel::FaceNames::PositiveY);
	modifier.update(1.0, nullptr);
	for (int x = 0; x <= 4; ++x) {
		EXPECT_FALSE(voxel::isAir(volume->voxel(x, 0, 0).getMaterial())) << x;
	}
	command::executeCommands("-actionexecute 1 1.0");
	EXPECT_FALSE(modifier.isEditActive());
	ASSERT_TRUE(_sceneMgr->undo());
	volume = _sceneMgr->volume(_sceneMgr->activeNodeUUID());
	ASSERT_NE(nullptr, volume);
	for (int x = 0; x <= 4; ++x) {
		EXPECT_TRUE(voxel::isAir(volume->voxel(x, 0, 0).getMaterial())) << "One undo removes the entire stroke";
	}
}

TEST_F(SceneManagerTest, testStampGestureScheduling) {
	ASSERT_TRUE(_sceneMgr->newScene(true, "stamp_gesture", voxel::Region(0, 0, 0, 8, 2, 2)));
	Modifier &modifier = _sceneMgr->modifier();
	modifier.setBrushType(BrushType::Stamp);
	StampBrush &stamp = modifier.stampBrush();
	palette::Palette palette;
	palette.nippon();
	stamp.setVoxel(voxel::createVoxel(voxel::VoxelType::Generic, 1), palette);
	stamp.setCenterMode(false);
	stamp.setContinuousMode(false);
	modifier.setCursorPosition(math::Vec3i(0), voxel::FaceNames::PositiveY);
	voxel::RawVolume *volume = _sceneMgr->volume(_sceneMgr->activeNodeUUID());
	ASSERT_NE(nullptr, volume);
	core::ScopedBindingContext bindingContext(core::BindingContext::Context2);
	command::executeCommands("+actionexecute 1 0.0");
	modifier.update(1.0, nullptr);
	EXPECT_TRUE(voxel::isAir(volume->voxel(0, 0, 0).getMaterial()));
	command::executeCommands("-actionexecute 1 1.0");
	EXPECT_FALSE(voxel::isAir(volume->voxel(0, 0, 0).getMaterial()));

	stamp.setContinuousMode(true);
	modifier.setCursorPosition(math::Vec3i(3, 0, 0), voxel::FaceNames::PositiveY);
	command::executeCommands("+actionexecute 1 2.0");
	EXPECT_TRUE(voxel::isAir(volume->voxel(3, 0, 0).getMaterial())) << "Stamp still waits for the continuous tick";
	modifier.update(2.0, nullptr);
	EXPECT_FALSE(voxel::isAir(volume->voxel(3, 0, 0).getMaterial()));
	modifier.setCursorPosition(math::Vec3i(6, 0, 0), voxel::FaceNames::PositiveY);
	modifier.update(3.0, nullptr);
	EXPECT_FALSE(voxel::isAir(volume->voxel(6, 0, 0).getMaterial()));
	EXPECT_TRUE(voxel::isAir(volume->voxel(4, 0, 0).getMaterial())) << "Stamp retains its existing spacing behavior";
	command::executeCommands("-actionexecute 1 3.0");
}

TEST_F(SceneManagerTest, testTemporaryEraseUsesViewportTransform) {
	ASSERT_TRUE(_sceneMgr->newScene(true, "erase_transform", voxel::Region(-3, 3)));
	const math::Vec3i target(0, 0, 0);
	const math::Vec3i adjacent(1, 0, 0);
	ASSERT_TRUE(testSetVoxel(target, 1));
	ASSERT_TRUE(testSetVoxel(adjacent, 2));
	voxel::RawVolume *volume = _sceneMgr->volume(_sceneMgr->activeNodeUUID());
	ASSERT_NE(nullptr, volume);
	Modifier &modifier = _sceneMgr->modifier();
	modifier.setModifierType(ModifierType::Place);
	modifier.shapeBrush().setStrokeMode();

	video::Camera camera;
	camera.setNearPlane(0.1f);
	camera.setFarPlane(30.0f);
	camera.setFieldOfView(45.0f);
	camera.setSize(math::Vec2i(800, 600));
	camera.setWorldPosition(math::Vec3f(40.5f, 0.5f, 10.0f));
	camera.lookAt(math::Vec3f(40.5f, 0.5f, 0.0f), math::Vec3f(0, 1, 0));
	camera.update(0.0);
	_sceneMgr->setActiveCamera(&camera, false);
	_sceneMgr->setMousePos(400, 300);
	const math::Mat4f invModel = math::translate(math::Vec3f(-40.0f, 0, 0));
	ASSERT_TRUE(_sceneMgr->trace(false, true, invModel));
	ASSERT_TRUE(sceneMgr()->getPickResult().didHit);
	EXPECT_EQ(target, sceneMgr()->getPickResult().hitVoxel);

	core::ScopedBindingContext bindingContext(core::BindingContext::Context2);
	ModifierButton erase(_sceneMgr.get(), ModifierType::Erase);
	ASSERT_TRUE(erase.handleDown(1, 0.0));
	EXPECT_TRUE(voxel::isAir(volume->voxel(target).getMaterial()));
	EXPECT_TRUE(voxel::isBlocked(volume->voxel(adjacent).getMaterial()));
	EXPECT_EQ(ModifierType::Erase, modifier.modifierType());

	// Every dab while held must keep erasing, even when Place was selected before pressing.
	modifier.setCursorPosition(adjacent, voxel::FaceNames::PositiveZ);
	erase.execute(true);
	EXPECT_TRUE(voxel::isAir(volume->voxel(adjacent).getMaterial()));
	EXPECT_EQ(ModifierType::Erase, modifier.modifierType());
	EXPECT_TRUE(erase.handleUp(1, 0.0));
	EXPECT_EQ(ModifierType::Place, modifier.modifierType());
	_sceneMgr->setActiveCamera(nullptr, false);
}

TEST_F(SceneManagerTest, testMouseRayTrace) {
	const voxel::Region region{-10, 10};
	ASSERT_TRUE(_sceneMgr->newScene(true, "raycast_test", region));

	const math::Vec3i targetPos(0, 0, 0);
	ASSERT_TRUE(testSetVoxel(targetPos, 1));

	// Create and set up a camera for the raycast
	video::Camera camera;
	camera.setNearPlane(0.1f);
	camera.setFarPlane(20.0f);
	camera.setFieldOfView(45.0f);
	camera.setSize(math::Vec2i(800, 600));

	// Position camera to look directly at the origin from positive Z
	const math::Vec3f cameraPos(0.0f, 0.0f, 10.0f);
	const math::Vec3f lookAt(0.0f, 0.0f, 0.0f);
	const math::Vec3f up(0.0f, 1.0f, 0.0f);
	camera.setWorldPosition(cameraPos);
	camera.lookAt(lookAt, up);
	camera.update(0.0);

	// Set this camera as the active camera
	_sceneMgr->setActiveCamera(&camera, false);
	ASSERT_NE(nullptr, _sceneMgr->activeCamera());

	// Set mouse position to center of screen
	_sceneMgr->setMousePos(camera.size().x / 2, camera.size().y / 2);

	// Perform the raycast with identity transformation matrix
	const math::Mat4f invModel(1.0f);
	EXPECT_TRUE(sceneMgr()->testMouseRayTrace(true, invModel));

	// Check the raycast result - we should at least get a result
	const voxelutil::PickResult &result = sceneMgr()->getPickResult();
	EXPECT_TRUE(result.firstValidPosition) << "Should have a valid first position";

	// If we hit something, validate it's reasonable
	if (result.didHit) {
		EXPECT_TRUE(result.validPreviousPosition) << "Should have a valid previous position";
		EXPECT_NE(voxel::FaceNames::Max, result.hitFace) << "Should detect which face was hit";
		// The hit position should be within our volume region
		EXPECT_TRUE(region.containsPoint(result.hitVoxel)) << "Hit voxel should be within volume region";
	}

	// Test raycast against empty space by pointing camera away from any voxels
	const math::Vec3f emptyCameraPos(0.0f, 0.0f, -10.0f); // Point away from voxels
	const math::Vec3f emptyLookAt(0.0f, 0.0f, -20.0f);
	camera.setWorldPosition(emptyCameraPos);
	camera.lookAt(emptyLookAt, up);
	camera.update(0.0);

	SceneManagerEx *sm = sceneMgr();
	EXPECT_TRUE(sm->testMouseRayTrace(true, invModel));

	// Test force parameter by calling twice with same mouse position
	sm->setMousePos(300, 300);
	EXPECT_TRUE(sm->testMouseRayTrace(false, invModel));
	EXPECT_FALSE(sm->testMouseRayTrace(false, invModel))
		<< "Without force, should not re-execute if mouse hasn't moved";
	EXPECT_TRUE(sm->testMouseRayTrace(true, invModel)) << "Force should always re-execute";

	// Test different mouse positions
	_sceneMgr->setMousePos(100, 100); // Top-left corner
	EXPECT_TRUE(sm->testMouseRayTrace(true, invModel));

	_sceneMgr->setMousePos(700, 500); // Bottom-right corner
	EXPECT_TRUE(sm->testMouseRayTrace(true, invModel));

	// Clean up
	_sceneMgr->setActiveCamera(nullptr, false);
}

TEST_F(SceneManagerTest, testColorToNewNode) {
	const voxel::Region region{0, 5};
	ASSERT_TRUE(_sceneMgr->newScene(true, "newscene", region));

	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	voxel::RawVolume *v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	for (int i = 0; i < 4; ++i) {
		v->setVoxel(math::Vec3i(i, 1, 1), voxel::createVoxel(voxel::VoxelType::Generic, i));
	}
	voxel::Voxel targetVoxel(voxel::VoxelType::Generic, 1);
	EXPECT_EQ(1, voxelutil::countVoxelsByColor(*v, targetVoxel));
	const int newNodeId = sceneMgr()->nodeColorToNewNode(sceneMgr()->sceneGraph().uuid(nodeId), targetVoxel);
	EXPECT_NE(InvalidNodeId, newNodeId);
	voxel::RawVolume *newV = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(newNodeId));
	ASSERT_NE(nullptr, newV);
	EXPECT_EQ(1, voxelutil::countVoxelsByColor(*newV, targetVoxel));
	EXPECT_EQ(0, voxelutil::countVoxelsByColor(*v, targetVoxel));
}

TEST_F(SceneManagerTest, testColorToNewNodeMultipleIndices) {
	const voxel::Region region{0, 5};
	ASSERT_TRUE(_sceneMgr->newScene(true, "newscene", region));

	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	voxel::RawVolume *v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	for (int i = 0; i < 4; ++i) {
		v->setVoxel(math::Vec3i(i, 1, 1), voxel::createVoxel(voxel::VoxelType::Generic, i));
	}
	const voxel::Voxel voxel1(voxel::VoxelType::Generic, 1);
	const voxel::Voxel voxel2(voxel::VoxelType::Generic, 2);
	const voxel::Voxel voxel3(voxel::VoxelType::Generic, 3);
	EXPECT_EQ(1, voxelutil::countVoxelsByColor(*v, voxel1));
	EXPECT_EQ(1, voxelutil::countVoxelsByColor(*v, voxel2));
	EXPECT_EQ(1, voxelutil::countVoxelsByColor(*v, voxel3));

	core::Buffer<uint8_t> indices;
	indices.push_back(1);
	indices.push_back(3);
	const int newNodeId = sceneMgr()->nodeColorToNewNode(sceneMgr()->sceneGraph().uuid(nodeId), indices);
	EXPECT_NE(InvalidNodeId, newNodeId);
	voxel::RawVolume *newV = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(newNodeId));
	ASSERT_NE(nullptr, newV);
	// indices 1 and 3 moved to new node
	EXPECT_EQ(1, voxelutil::countVoxelsByColor(*newV, voxel1));
	EXPECT_EQ(0, voxelutil::countVoxelsByColor(*newV, voxel2));
	EXPECT_EQ(1, voxelutil::countVoxelsByColor(*newV, voxel3));
	// removed from source, index 2 untouched
	EXPECT_EQ(0, voxelutil::countVoxelsByColor(*v, voxel1));
	EXPECT_EQ(1, voxelutil::countVoxelsByColor(*v, voxel2));
	EXPECT_EQ(0, voxelutil::countVoxelsByColor(*v, voxel3));
}

TEST_F(SceneManagerTest, testColorToNewNodeEmptyIndices) {
	const voxel::Region region{0, 5};
	ASSERT_TRUE(_sceneMgr->newScene(true, "newscene", region));
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	const core::Buffer<uint8_t> indices;
	EXPECT_EQ(InvalidNodeId, sceneMgr()->nodeColorToNewNode(sceneMgr()->sceneGraph().uuid(nodeId), indices));
}

TEST_F(SceneManagerTest, testNodeShiftAllKeyframes) {
	scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
	node.createVolume(voxel::Region(0, 1));
	const int nodeId = _sceneMgr->sceneGraph().emplace(core::move(node));
	scenegraph::SceneGraphNode &n = _sceneMgr->sceneGraph().node(nodeId);

	// validate initial state
	const scenegraph::FrameTransform &ft0 = _sceneMgr->sceneGraph().transformForFrame(n, 0);
	EXPECT_VEC_NEAR(ft0.worldTranslation(), math::Vec3f(0.0f, 0.0f, 0.0f), 0.001f);

	// perform action
	const math::Vec3f shift(5.0f, 5.0f, 5.0f);
	EXPECT_TRUE(_sceneMgr->nodeShiftAllKeyframes(_sceneMgr->sceneGraph().uuid(nodeId), shift));

	// validate shifted state
	const scenegraph::FrameTransform &ft1 = _sceneMgr->sceneGraph().transformForFrame(n, 0);
	EXPECT_VEC_NEAR(ft1.worldTranslation(), math::Vec3f(5.0f, 5.0f, 5.0f), 0.001f);

	const scenegraph::FrameTransform &ft2 = _sceneMgr->sceneGraph().transformForFrame(n, 10);
	EXPECT_VEC_NEAR(ft2.worldTranslation(), math::Vec3f(5.0f, 5.0f, 5.0f), 0.001f);
}

TEST_F(SceneManagerTest, testNodeTransformMirror) {
	scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
	node.createVolume(voxel::Region(0, 1));
	const int nodeId = _sceneMgr->sceneGraph().emplace(core::move(node));
	scenegraph::SceneGraphNode &n = _sceneMgr->sceneGraph().node(nodeId);

	// set initial transform
	scenegraph::SceneGraphTransform transform;
	transform.setWorldTranslation(math::Vec3f(10.0f, 20.0f, 30.0f));
	n.keyFrame(0).setTransform(transform);
	_sceneMgr->sceneGraph().updateTransforms();

	// validate initial state
	const scenegraph::FrameTransform &ft0 = _sceneMgr->sceneGraph().transformForFrame(n, 0);
	EXPECT_VEC_NEAR(ft0.worldTranslation(), math::Vec3f(10.0f, 20.0f, 30.0f), 0.001f);

	// perform action X
	EXPECT_TRUE(_sceneMgr->nodeTransformMirror(_sceneMgr->sceneGraph().uuid(nodeId), 0, math::Axis::X));

	// validate mirrored state X
	const scenegraph::FrameTransform &ft1 = _sceneMgr->sceneGraph().transformForFrame(n, 0);
	EXPECT_VEC_NEAR(ft1.worldTranslation(), math::Vec3f(-10.0f, 20.0f, 30.0f), 0.001f);

	// perform action XZ (mirror X and Z)
	// Current state: (-10, 20, 30)
	// Mirror XZ: X -> -X, Z -> -Z
	// Expected: (10, 20, -30)
	EXPECT_TRUE(_sceneMgr->nodeTransformMirror(_sceneMgr->sceneGraph().uuid(nodeId), 0, math::Axis::X | math::Axis::Z));

	const scenegraph::FrameTransform &ft2 = _sceneMgr->sceneGraph().transformForFrame(n, 0);
	EXPECT_VEC_NEAR(ft2.worldTranslation(), math::Vec3f(10.0f, 20.0f, -30.0f), 0.001f);
}

TEST_F(SceneManagerTest, testLoadPalette) {
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	const palette::Palette &paletteBefore = _sceneMgr->sceneGraph().node(nodeId).palette();
	const int colorCountBefore = (int)paletteBefore.size();
	EXPECT_GT(colorCountBefore, 0);
	EXPECT_TRUE(_sceneMgr->loadPalette("built-in:nippon", false, false));
	const palette::Palette &paletteAfter = _sceneMgr->sceneGraph().node(nodeId).palette();
	EXPECT_GT((int)paletteAfter.size(), 0);
}

TEST_F(SceneManagerTest, testImportPalette) {
	EXPECT_TRUE(_sceneMgr->importPalette("rgb_small.vox", true, false));
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	const palette::Palette &palette = _sceneMgr->sceneGraph().node(nodeId).palette();
	EXPECT_GT((int)palette.size(), 0);
}

TEST_F(SceneManagerTest, testCalculateNormals) {
	const voxel::Region region{0, 5};
	ASSERT_TRUE(_sceneMgr->newScene(true, "normals_test", region));
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	ASSERT_TRUE(testSetVoxel(math::Vec3i(2, 2, 2), 1));
	ASSERT_TRUE(testSetVoxel(math::Vec3i(3, 2, 2), 1));
	ASSERT_TRUE(testSetVoxel(math::Vec3i(2, 3, 2), 1));
	voxel::RawVolume *v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	ASSERT_NE(nullptr, v);
	// check that no normal is set yet
	for (int x = 0; x <= 5; ++x) {
		for (int y = 0; y <= 5; ++y) {
			for (int z = 0; z <= 5; ++z) {
				EXPECT_EQ(v->voxel(x, y, z).getNormal(), NO_NORMAL)
					<< "Expected no normal for voxel at (" << x << ", " << y << ", " << z << ")";
			}
		}
	}
	EXPECT_TRUE(_sceneMgr->nodeCalculateNormals(_sceneMgr->sceneGraph().uuid(nodeId), voxel::SixConnected));
	// check that normals are set for the voxels we placed
	EXPECT_NE(v->voxel(math::Vec3i(2, 2, 2)).getNormal(), NO_NORMAL);
	EXPECT_NE(v->voxel(math::Vec3i(3, 2, 2)).getNormal(), NO_NORMAL);
	EXPECT_NE(v->voxel(math::Vec3i(2, 3, 2)).getNormal(), NO_NORMAL);
}

TEST_F(SceneManagerTest, testSaveNode) {
	ASSERT_TRUE(testSetVoxel(testMins(), 1));
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	const core::String file = "test-savenode.vengi";
	EXPECT_TRUE(sceneMgr()->testSaveNode(nodeId, file));
}

TEST_F(SceneManagerTest, testFillHollow) {
	const voxel::Region region{0, 5};
	ASSERT_TRUE(_sceneMgr->newScene(true, "fillhollow_test", region));
	const int nodeId = _sceneMgr->sceneGraph().activeNode();

	// create a hollow cube shell
	Modifier &modifier = _sceneMgr->modifier();
	modifier.setCursorVoxel(voxel::createVoxel(voxel::VoxelType::Generic, 1));
	voxel::RawVolume *v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	ASSERT_NE(nullptr, v);
	for (int x = 0; x <= 5; ++x) {
		for (int y = 0; y <= 5; ++y) {
			for (int z = 0; z <= 5; ++z) {
				if (x == 0 || x == 5 || y == 0 || y == 5 || z == 0 || z == 5) {
					v->setVoxel(x, y, z, voxel::createVoxel(voxel::VoxelType::Generic, 1));
				}
			}
		}
	}

	const int voxelsBefore = voxelutil::countVoxels(*v);
	sceneMgr()->testFillHollow();
	const int voxelsAfter = voxelutil::countVoxels(*v);
	EXPECT_GT(voxelsAfter, voxelsBefore) << "fillHollow should have filled the interior";
}

TEST_F(SceneManagerTest, testFill) {
	const voxel::Region region{0, 3};
	ASSERT_TRUE(_sceneMgr->newScene(true, "fill_test", region));
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	voxel::RawVolume *v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	ASSERT_NE(nullptr, v);

	EXPECT_EQ(0, voxelutil::countVoxels(*v));
	Modifier &modifier = _sceneMgr->modifier();
	modifier.setCursorVoxel(voxel::createVoxel(voxel::VoxelType::Generic, 1));
	modifier.setModifierType(ModifierType::Override);
	sceneMgr()->testFill();
	const int voxelsAfter = voxelutil::countVoxels(*v);
	const int expectedVoxels = region.getWidthInVoxels() * region.getHeightInVoxels() * region.getDepthInVoxels();
	EXPECT_EQ(expectedVoxels, voxelsAfter);
}

TEST_F(SceneManagerTest, testClear) {
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	ASSERT_TRUE(testSetVoxel(testMins(), 1));
	voxel::RawVolume *v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	ASSERT_NE(nullptr, v);
	EXPECT_GT(voxelutil::countVoxels(*v), 0);

	sceneMgr()->testClear();
	EXPECT_EQ(0, voxelutil::countVoxels(*v));
}

TEST_F(SceneManagerTest, testDeleteSelected) {
	const voxel::Region region{0, 5};
	ASSERT_TRUE(_sceneMgr->newScene(true, "deleteselected_test", region));
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	voxel::RawVolume *v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	ASSERT_NE(nullptr, v);

	// Fill the entire volume
	for (int x = 0; x <= 5; ++x) {
		for (int y = 0; y <= 5; ++y) {
			for (int z = 0; z <= 5; ++z) {
				v->setVoxel(x, y, z, voxel::createVoxel(voxel::VoxelType::Generic, 1));
			}
		}
	}
	const int totalVoxels = voxelutil::countVoxels(*v);
	ASSERT_EQ(216, totalVoxels);

	// Select only a sub-region
	const voxel::Region selRegion{0, 2};
	scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraphModelNode(nodeId);
	ASSERT_NE(nullptr, node);
	node->select(selRegion);
	ASSERT_TRUE(_sceneMgr->hasSelection(node->uuid()));

	sceneMgr()->testDeleteSelected();

	const int voxelsAfter = voxelutil::countVoxels(*v);
	const int selectedVoxels = selRegion.getWidthInVoxels() * selRegion.getHeightInVoxels() * selRegion.getDepthInVoxels();
	EXPECT_EQ(totalVoxels - selectedVoxels, voxelsAfter)
		<< "Only selected voxels should have been removed";
}

TEST_F(SceneManagerTest, testDeleteSelectedNoSelection) {
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	ASSERT_TRUE(testSetVoxel(testMins(), 1));
	voxel::RawVolume *v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	ASSERT_NE(nullptr, v);
	const int voxelsBefore = voxelutil::countVoxels(*v);
	EXPECT_GT(voxelsBefore, 0);

	// No selection - deleteSelected should be a no-op
	sceneMgr()->testDeleteSelected();
	EXPECT_EQ(voxelsBefore, voxelutil::countVoxels(*v));
}

TEST_F(SceneManagerTest, testSelectOnlyEdges) {
	// Create a 6x6x6 solid cube, select all, then filter to edges only.
	// Edge voxels have air neighbors along 2+ different axes.
	const voxel::Region region{0, 5};
	ASSERT_TRUE(_sceneMgr->newScene(true, "selectonlyedges_test", region));
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	voxel::RawVolume *v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	ASSERT_NE(nullptr, v);

	// Fill the entire volume
	for (int x = 0; x <= 5; ++x) {
		for (int y = 0; y <= 5; ++y) {
			for (int z = 0; z <= 5; ++z) {
				v->setVoxel(x, y, z, voxel::createVoxel(voxel::VoxelType::Generic, 1));
			}
		}
	}

	// Select all
	scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraphModelNode(nodeId);
	ASSERT_NE(nullptr, node);
	node->select(region);
	ASSERT_TRUE(_sceneMgr->hasSelection(node->uuid()));

	sceneMgr()->testSelectOnlyEdges();

	// After filtering, only edge voxels should remain selected.
	// Face-center voxels (interior of a face, e.g. (0,2,2)) have air on only 1 axis -> deselected.
	// Edge voxels (e.g. (0,0,2)) have air on 2 axes -> remain selected.
	// Corner voxels (e.g. (0,0,0)) have air on 3 axes -> remain selected.
	ASSERT_TRUE(_sceneMgr->hasSelection(node->uuid()));

	// A corner voxel should still be selected
	const voxel::Voxel &corner = v->voxel(0, 0, 0);
	EXPECT_NE(0, corner.getFlags() & voxel::FlagOutline) << "Corner voxel should remain selected";

	// An edge voxel (not corner) should still be selected
	const voxel::Voxel &edge = v->voxel(0, 0, 2);
	EXPECT_NE(0, edge.getFlags() & voxel::FlagOutline) << "Edge voxel should remain selected";

	// A face-center voxel should be deselected
	const voxel::Voxel &faceCenter = v->voxel(0, 2, 2);
	EXPECT_EQ(0, faceCenter.getFlags() & voxel::FlagOutline) << "Face-center voxel should be deselected";

	// An interior voxel should be deselected (was selected, has no air neighbors at all)
	const voxel::Voxel &interior = v->voxel(2, 2, 2);
	EXPECT_EQ(0, interior.getFlags() & voxel::FlagOutline) << "Interior voxel should be deselected";
}

TEST_F(SceneManagerTest, testSelectOnlyEdgesNoSelection) {
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	ASSERT_TRUE(testSetVoxel(testMins(), 1));
	voxel::RawVolume *v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	ASSERT_NE(nullptr, v);

	// No selection - should be a no-op
	sceneMgr()->testSelectOnlyEdges();
	// Just verify it doesn't crash - no selection means nothing happens
}

TEST_F(SceneManagerTest, testSelectOnlyCorners) {
	// Create a 6x6x6 solid cube, select all, then filter to corners only.
	// Corner voxels have air neighbors along all 3 axes.
	const voxel::Region region{0, 5};
	ASSERT_TRUE(_sceneMgr->newScene(true, "selectonlycorners_test", region));
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	voxel::RawVolume *v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	ASSERT_NE(nullptr, v);

	for (int x = 0; x <= 5; ++x) {
		for (int y = 0; y <= 5; ++y) {
			for (int z = 0; z <= 5; ++z) {
				v->setVoxel(x, y, z, voxel::createVoxel(voxel::VoxelType::Generic, 1));
			}
		}
	}

	scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraphModelNode(nodeId);
	ASSERT_NE(nullptr, node);
	node->select(region);

	sceneMgr()->testSelectOnlyCorners();

	// Corner voxel (3 axes with air) should remain selected
	const voxel::Voxel &corner = v->voxel(0, 0, 0);
	EXPECT_NE(0, corner.getFlags() & voxel::FlagOutline) << "Corner voxel should remain selected";

	// Edge voxel (2 axes with air) should be deselected
	const voxel::Voxel &edge = v->voxel(0, 0, 2);
	EXPECT_EQ(0, edge.getFlags() & voxel::FlagOutline) << "Edge voxel should be deselected";

	// Face-center voxel (1 axis with air) should be deselected
	const voxel::Voxel &faceCenter = v->voxel(0, 2, 2);
	EXPECT_EQ(0, faceCenter.getFlags() & voxel::FlagOutline) << "Face-center voxel should be deselected";

	// For a 6x6x6 cube, only the 8 corner voxels should remain
	// (each corner has air on all 3 axes)
}

TEST_F(SceneManagerTest, testSelectOnlyCornersNoSelection) {
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	ASSERT_TRUE(testSetVoxel(testMins(), 1));
	voxel::RawVolume *v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	ASSERT_NE(nullptr, v);

	sceneMgr()->testSelectOnlyCorners();
	// No-op when no selection exists
}

TEST_F(SceneManagerTest, testSelectOnlyWallEdgesXZ) {
	// Paper-thin wall in XZ plane (1 voxel thick in Y).
	// After filtering, only the perimeter voxels should remain selected.
	const voxel::Region region{math::Vec3i{0, 0, 0}, math::Vec3i{5, 0, 5}};
	ASSERT_TRUE(_sceneMgr->newScene(true, "walledges_xz_test", region));
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	voxel::RawVolume *v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	ASSERT_NE(nullptr, v);

	for (int x = 0; x <= 5; ++x) {
		for (int z = 0; z <= 5; ++z) {
			v->setVoxel(x, 0, z, voxel::createVoxel(voxel::VoxelType::Generic, 1));
		}
	}

	scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraphModelNode(nodeId);
	ASSERT_NE(nullptr, node);
	node->select(region);

	sceneMgr()->testSelectOnlyWallEdges();

	// Interior voxel should be deselected
	const voxel::Voxel &interior = v->voxel(2, 0, 2);
	EXPECT_EQ(0, interior.getFlags() & voxel::FlagOutline) << "Interior wall voxel should be deselected";

	// Edge voxels should remain selected
	const voxel::Voxel &edgeX0 = v->voxel(0, 0, 2);
	EXPECT_NE(0, edgeX0.getFlags() & voxel::FlagOutline) << "X=0 edge should remain selected";

	const voxel::Voxel &edgeX5 = v->voxel(5, 0, 2);
	EXPECT_NE(0, edgeX5.getFlags() & voxel::FlagOutline) << "X=5 edge should remain selected";

	const voxel::Voxel &edgeZ0 = v->voxel(2, 0, 0);
	EXPECT_NE(0, edgeZ0.getFlags() & voxel::FlagOutline) << "Z=0 edge should remain selected";

	const voxel::Voxel &edgeZ5 = v->voxel(2, 0, 5);
	EXPECT_NE(0, edgeZ5.getFlags() & voxel::FlagOutline) << "Z=5 edge should remain selected";

	// Corner should remain selected
	const voxel::Voxel &corner = v->voxel(0, 0, 0);
	EXPECT_NE(0, corner.getFlags() & voxel::FlagOutline) << "Corner should remain selected";
}

TEST_F(SceneManagerTest, testSelectOnlyWallEdgesXY) {
	// Paper-thin wall in XY plane (1 voxel thick in Z).
	const voxel::Region region{math::Vec3i{0, 0, 0}, math::Vec3i{5, 5, 0}};
	ASSERT_TRUE(_sceneMgr->newScene(true, "walledges_xy_test", region));
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	voxel::RawVolume *v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	ASSERT_NE(nullptr, v);

	for (int x = 0; x <= 5; ++x) {
		for (int y = 0; y <= 5; ++y) {
			v->setVoxel(x, y, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
		}
	}

	scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraphModelNode(nodeId);
	ASSERT_NE(nullptr, node);
	node->select(region);

	sceneMgr()->testSelectOnlyWallEdges();

	// Interior voxel should be deselected
	const voxel::Voxel &interior = v->voxel(2, 2, 0);
	EXPECT_EQ(0, interior.getFlags() & voxel::FlagOutline) << "Interior wall voxel should be deselected";

	// Edge voxels should remain selected
	const voxel::Voxel &edgeX0 = v->voxel(0, 2, 0);
	EXPECT_NE(0, edgeX0.getFlags() & voxel::FlagOutline) << "X=0 edge should remain selected";

	const voxel::Voxel &edgeY0 = v->voxel(2, 0, 0);
	EXPECT_NE(0, edgeY0.getFlags() & voxel::FlagOutline) << "Y=0 edge should remain selected";

	const voxel::Voxel &edgeX5 = v->voxel(5, 2, 0);
	EXPECT_NE(0, edgeX5.getFlags() & voxel::FlagOutline) << "X=5 edge should remain selected";

	const voxel::Voxel &edgeY5 = v->voxel(2, 5, 0);
	EXPECT_NE(0, edgeY5.getFlags() & voxel::FlagOutline) << "Y=5 edge should remain selected";

	const voxel::Voxel &corner = v->voxel(0, 0, 0);
	EXPECT_NE(0, corner.getFlags() & voxel::FlagOutline) << "Corner should remain selected";
}

TEST_F(SceneManagerTest, testSelectOnlyWallEdgesYZ) {
	// Paper-thin wall in YZ plane (1 voxel thick in X).
	const voxel::Region region{math::Vec3i{0, 0, 0}, math::Vec3i{0, 5, 5}};
	ASSERT_TRUE(_sceneMgr->newScene(true, "walledges_yz_test", region));
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	voxel::RawVolume *v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	ASSERT_NE(nullptr, v);

	for (int y = 0; y <= 5; ++y) {
		for (int z = 0; z <= 5; ++z) {
			v->setVoxel(0, y, z, voxel::createVoxel(voxel::VoxelType::Generic, 1));
		}
	}

	scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraphModelNode(nodeId);
	ASSERT_NE(nullptr, node);
	node->select(region);

	sceneMgr()->testSelectOnlyWallEdges();

	// Interior voxel should be deselected
	const voxel::Voxel &interior = v->voxel(0, 2, 2);
	EXPECT_EQ(0, interior.getFlags() & voxel::FlagOutline) << "Interior wall voxel should be deselected";

	// Edge voxels should remain selected
	const voxel::Voxel &edgeY0 = v->voxel(0, 0, 2);
	EXPECT_NE(0, edgeY0.getFlags() & voxel::FlagOutline) << "Y=0 edge should remain selected";

	const voxel::Voxel &edgeZ0 = v->voxel(0, 2, 0);
	EXPECT_NE(0, edgeZ0.getFlags() & voxel::FlagOutline) << "Z=0 edge should remain selected";

	const voxel::Voxel &edgeY5 = v->voxel(0, 5, 2);
	EXPECT_NE(0, edgeY5.getFlags() & voxel::FlagOutline) << "Y=5 edge should remain selected";

	const voxel::Voxel &edgeZ5 = v->voxel(0, 2, 5);
	EXPECT_NE(0, edgeZ5.getFlags() & voxel::FlagOutline) << "Z=5 edge should remain selected";

	const voxel::Voxel &corner = v->voxel(0, 0, 0);
	EXPECT_NE(0, corner.getFlags() & voxel::FlagOutline) << "Corner should remain selected";
}

TEST_F(SceneManagerTest, testSelectionGrow) {
	// Create a 6x6x6 solid cube, select only the center voxel, then grow.
	// After grow, the center + all 26 solid neighbors should be selected.
	const voxel::Region region{0, 5};
	ASSERT_TRUE(_sceneMgr->newScene(true, "selectiongrow_test", region));
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	voxel::RawVolume *v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	ASSERT_NE(nullptr, v);

	for (int x = 0; x <= 5; ++x) {
		for (int y = 0; y <= 5; ++y) {
			for (int z = 0; z <= 5; ++z) {
				v->setVoxel(x, y, z, voxel::createVoxel(voxel::VoxelType::Generic, 1));
			}
		}
	}

	// Select only the center voxel (2,2,2)
	scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraphModelNode(nodeId);
	ASSERT_NE(nullptr, node);
	const voxel::Region centerRegion(math::Vec3i(2), math::Vec3i(2));
	node->select(centerRegion);

	// Verify only center is selected
	EXPECT_NE(0, v->voxel(2, 2, 2).getFlags() & voxel::FlagOutline);
	EXPECT_EQ(0, v->voxel(1, 2, 2).getFlags() & voxel::FlagOutline);

	sceneMgr()->testSelectionGrow();

	// All 26 neighbors of (2,2,2) should now be selected
	for (int dx = -1; dx <= 1; ++dx) {
		for (int dy = -1; dy <= 1; ++dy) {
			for (int dz = -1; dz <= 1; ++dz) {
				const voxel::Voxel &vox = v->voxel(2 + dx, 2 + dy, 2 + dz);
				EXPECT_NE(0, vox.getFlags() & voxel::FlagOutline)
					<< "Voxel at (" << 2 + dx << "," << 2 + dy << "," << 2 + dz << ") should be selected";
			}
		}
	}

	// A voxel 2 steps away should NOT be selected (no chain growth)
	EXPECT_EQ(0, v->voxel(0, 2, 2).getFlags() & voxel::FlagOutline)
		<< "Voxel 2 steps away should not be selected";
}

TEST_F(SceneManagerTest, testSelectionGrowNoSelection) {
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	ASSERT_TRUE(testSetVoxel(testMins(), 1));
	voxel::RawVolume *v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	ASSERT_NE(nullptr, v);

	sceneMgr()->testSelectionGrow();
	// No-op when no selection exists
}

TEST_F(SceneManagerTest, testHollow) {
	const voxel::Region region{0, 5};
	ASSERT_TRUE(_sceneMgr->newScene(true, "hollow_test", region));
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	voxel::RawVolume *v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	ASSERT_NE(nullptr, v);

	// fill the entire volume with voxels (solid cube)
	for (int x = 0; x <= 5; ++x) {
		for (int y = 0; y <= 5; ++y) {
			for (int z = 0; z <= 5; ++z) {
				v->setVoxel(x, y, z, voxel::createVoxel(voxel::VoxelType::Generic, 1));
			}
		}
	}

	const int voxelsBefore = voxelutil::countVoxels(*v);
	sceneMgr()->testHollow();
	const int voxelsAfter = voxelutil::countVoxels(*v);
	EXPECT_LT(voxelsAfter, voxelsBefore) << "hollow should have removed interior voxels";
}

TEST_F(SceneManagerTest, testFillPlane) {
	const voxel::Region region{0, 5};
	ASSERT_TRUE(_sceneMgr->newScene(true, "fillplane_test", region));
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	voxel::RawVolume *v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	ASSERT_NE(nullptr, v);

	// place a seed voxel that fillPlane will start from
	v->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	EXPECT_EQ(1, voxelutil::countVoxels(*v));

	// create a small image for the fill plane operation
	image::ImagePtr img = image::createEmptyImage("fillplane");
	const uint8_t rgba[] = {255, 0, 0, 255};
	ASSERT_TRUE(img->loadRGBA(rgba, 1, 1));

	// set cursor position and face for the fill plane operation
	Modifier &modifier = _sceneMgr->modifier();
	modifier.setCursorPosition(math::Vec3i(0, 0, 0), voxel::FaceNames::PositiveY);
	_sceneMgr->fillPlane(img);
}

TEST_F(SceneManagerTest, testNodeUpdateVoxelType) {
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	ASSERT_TRUE(testSetVoxel(testMins(), 1));
	voxel::RawVolume *v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	ASSERT_NE(nullptr, v);

	const voxel::Voxel &before = v->voxel(testMins());
	EXPECT_EQ(voxel::VoxelType::Generic, before.getMaterial());

	_sceneMgr->nodeUpdateVoxelType(_sceneMgr->sceneGraph().uuid(nodeId), 1, voxel::VoxelType::Transparent);
	const voxel::Voxel &after = v->voxel(testMins());
	EXPECT_EQ(voxel::VoxelType::Transparent, after.getMaterial());
}

TEST_F(SceneManagerTest, testSaveModels) {
	ASSERT_TRUE(testSetVoxel(testMins(), 1));
	EXPECT_NE(InvalidNodeId, _sceneMgr->addModelChild("second node", 1, 1, 1));
	EXPECT_TRUE(sceneMgr()->testSaveModels("."));
}

TEST_F(SceneManagerTest, testModelPlacement) {
	ASSERT_TRUE(_sceneMgr->newScene(true, "target", voxel::Region(0, 7)));
	scenegraph::SceneGraph &graph = _sceneMgr->sceneGraph();
	const int id = graph.activeNode();
	scenegraph::SceneGraphNode &target = graph.node(id);
	target.setPivot(math::Vec3f(0.5f));
	target.transform().setLocalTranslation({14, 4, 4});
	graph.updateTransforms();
	target.volume()->setVoxel(2, 3, 4, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	const voxel::Region asset(-2, 0, 1, 0, 2, 3);
	const math::Ray ray({12.5f, 3.5f, 20.0f}, {0, 0, -1});
	const ModelPlacement scene = _sceneMgr->modelPlacement(ray, 40, true, true, asset);
	EXPECT_EQ(id, scene.parent);
	EXPECT_EQ(math::Vec3f(-1, -2, 3), scene.translation);
	const ModelPlacement edit = _sceneMgr->modelPlacement(ray, 40, false, true, asset);
	EXPECT_EQ(id, edit.parent);
	EXPECT_EQ(math::Vec3f(-1, -2, 0), edit.translation);
	const math::Ray back({2.5f, 3.5f, -10.0f}, {0, 0, 1});
	const ModelPlacement reverse = _sceneMgr->modelPlacement(back, 40, false, false, asset);
	EXPECT_EQ(math::Vec3f(-1, -2, -4), reverse.translation);
	const ModelPlacement miss = _sceneMgr->modelPlacement(ray, 1, true, true, asset);
	EXPECT_EQ(math::Vec3f(_sceneMgr->referencePosition() - 1), miss.translation);

	scenegraph::SceneGraph source;
	scenegraph::SceneGraphNode model(scenegraph::SceneGraphNodeType::Model);
	model.createVolume(asset);
	const core::UUID uuid = model.uuid();
	ASSERT_GT(source.emplace(core::move(model)), 0);
	ASSERT_TRUE(_sceneMgr->importSceneGraph(source, "asset", edit));
	graph.buildFrameTransforms(0);
	const voxel::Region placed = graph.sceneRegion(graph.node(uuid), 0);
	EXPECT_EQ(math::Vec3i(11, 2, 5), placed.getLowerCorner());
}

TEST_F(SceneManagerTest, testImport) {
	const size_t nodesBefore = _sceneMgr->sceneGraph().size();
	EXPECT_TRUE(_sceneMgr->import("rgb_small.vox"));
	const size_t nodesAfter = _sceneMgr->sceneGraph().size();
	EXPECT_GT(nodesAfter, nodesBefore) << "Import should have added at least one model node";
}

TEST_F(SceneManagerTest, testSplitNodes) {
	const voxel::Region region{0, 9};
	ASSERT_TRUE(_sceneMgr->newScene(true, "split_test", region));
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	voxel::RawVolume *v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	ASSERT_NE(nullptr, v);

	// place two disconnected voxel groups
	v->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	v->setVoxel(9, 9, 9, voxel::createVoxel(voxel::VoxelType::Generic, 1));

	const size_t nodesBefore = _sceneMgr->sceneGraph().size();
	sceneMgr()->testSplitObjects(nodeId);
	const size_t nodesAfter = _sceneMgr->sceneGraph().size();
	EXPECT_GT(nodesAfter, nodesBefore) << "Split should have created additional nodes";
}

TEST_F(SceneManagerTest, testFlip) {
	const voxel::Region region{0, 3};
	ASSERT_TRUE(_sceneMgr->newScene(true, "flip_test", region));
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	voxel::RawVolume *v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	ASSERT_NE(nullptr, v);

	// place a voxel at one corner with a specific color
	v->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	EXPECT_FALSE(voxel::isAir(v->voxel(0, 0, 0).getMaterial()));

	sceneMgr()->testFlip(math::Axis::X);

	// after flip on X axis, get the new volume (flip replaces the volume)
	v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	ASSERT_NE(nullptr, v);
	const int voxelCount = voxelutil::countVoxels(*v);
	EXPECT_EQ(1, voxelCount) << "Flip should preserve the voxel count";
}

TEST_F(SceneManagerTest, testNodeRotateAllNodes) {
	const voxel::Region region{0, 0, 0, 3, 3, 6};
	ASSERT_TRUE(_sceneMgr->newScene(true, "rotate_all_multi_test", region));
	const int firstNodeId = _sceneMgr->sceneGraph().activeNode();
	voxel::RawVolume *v1 = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(firstNodeId));
	ASSERT_NE(nullptr, v1);
	v1->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));

	// Set an asymmetric pivot on the first node to verify X<->Z swap
	const math::Vec3f pivot1(0.25f, 0.0f, 0.75f);
	_sceneMgr->sceneGraph().node(firstNodeId).setPivot(pivot1);

	const int secondNodeId = _sceneMgr->addModelChild("second node", 4, 8, 4);
	ASSERT_NE(InvalidNodeId, secondNodeId);
	voxel::RawVolume *v2 = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(secondNodeId));
	ASSERT_NE(nullptr, v2);
	v2->setVoxel(2, 2, 2, voxel::createVoxel(voxel::VoxelType::Generic, 2));

	// Set an asymmetric pivot on the second node
	const math::Vec3f pivot2(1.0f, 0.5f, 0.0f);
	_sceneMgr->sceneGraph().node(secondNodeId).setPivot(pivot2);

	_sceneMgr->sceneGraph().updateTransforms();

	sceneMgr()->testNodeRotateAll(math::Axis::Y);

	// Y-axis rotation swaps X and Z dimensions in the volumes
	// rotateAxis mapping: (x, y, z) -> (srcMaxs.z - z, y, x)

	// First node: region {0,0,0, 3,3,6} (4x4x7) -> {0,0,0, 6,3,3} (7x4x4)
	v1 = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(firstNodeId));
	ASSERT_NE(nullptr, v1);
	EXPECT_EQ(1, voxelutil::countVoxels(*v1)) << "First node should preserve voxel count after rotation";
	EXPECT_EQ(v1->region(), (voxel::Region{0, 0, 0, 6, 3, 3})) << "First node region should have X and Z swapped";
	// Voxel (0,0,0) -> (6-0, 0, 0) = (6, 0, 0)
	EXPECT_TRUE(voxel::isBlocked(v1->voxel(6, 0, 0).getMaterial()))
		<< "Voxel should be at (6,0,0) after Y rotation";
	EXPECT_TRUE(voxel::isAir(v1->voxel(0, 0, 0).getMaterial()))
		<< "Original position (0,0,0) should be empty after rotation";

	// Second node: region {0,0,0, 3,7,3} (4x8x4) -> {0,0,0, 3,7,3} (4x8x4, same since X==Z)
	v2 = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(secondNodeId));
	ASSERT_NE(nullptr, v2);
	EXPECT_EQ(1, voxelutil::countVoxels(*v2)) << "Second node should preserve voxel count after rotation";
	EXPECT_EQ(v2->region(), (voxel::Region{0, 0, 0, 3, 7, 3}))
		<< "Second node region should be unchanged (X and Z dims are equal)";
	// Voxel (2,2,2) -> (3-2, 2, 2) = (1, 2, 2)
	EXPECT_TRUE(voxel::isBlocked(v2->voxel(1, 2, 2).getMaterial()))
		<< "Voxel should be at (1,2,2) after Y rotation";
	EXPECT_TRUE(voxel::isAir(v2->voxel(2, 2, 2).getMaterial()))
		<< "Original position (2,2,2) should be empty after rotation";

	// Pivots: Y-axis rotation swaps X<->Z pivot components
	// pivot1 (0.25, 0.0, 0.75) -> (0.75, 0.0, 0.25)
	// pivot2 (1.0, 0.5, 0.0) -> (0.0, 0.5, 1.0)
	const scenegraph::SceneGraphNode &n1 = _sceneMgr->sceneGraph().node(firstNodeId);
	EXPECT_VEC_NEAR(n1.pivot(), math::Vec3f(0.75f, 0.0f, 0.25f), 0.0001f)
		<< "First node pivot should have X and Z swapped";
	const scenegraph::SceneGraphNode &n2 = _sceneMgr->sceneGraph().node(secondNodeId);
	EXPECT_VEC_NEAR(n2.pivot(), math::Vec3f(0.0f, 0.5f, 1.0f), 0.0001f)
		<< "Second node pivot should have X and Z swapped";

	// World translations after rotation around the scene pivot
	// The scene region (affected by pivots via OBB) accumulates to (-4,-4,-6) to (2,3,3)
	// Scene center (calcCenterf): (-0.5, 0.0, -1.0)
	// Node 1: worldCenter(2,2,3.5) rotated around scene center -> (-8.5, 0.0, -0.5)
	// Node 2 (child, inherits parent translation): worldCenter(-6.5,4,1.5) rotated -> (-5.0, 0.0, -9.0)
	const scenegraph::FrameTransform &ft1 = _sceneMgr->sceneGraph().transformForFrame(n1, 0);
	EXPECT_VEC_NEAR(ft1.worldTranslation(), math::Vec3f(-8.5f, 0.0f, -0.5f), 0.001f)
		<< "First node world translation after rotation";

	const scenegraph::FrameTransform &ft2 = _sceneMgr->sceneGraph().transformForFrame(n2, 0);
	EXPECT_VEC_NEAR(ft2.worldTranslation(), math::Vec3f(-5.0f, 0.0f, -9.0f), 0.001f)
		<< "Second node world translation after rotation";
}

TEST_F(SceneManagerTest, testNodeResizeEnlargeUndoRedo) {
	const voxel::Region region{0, 3};
	ASSERT_TRUE(_sceneMgr->newScene(true, "resize_enlarge_test", region));
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	voxel::RawVolume *v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	ASSERT_NE(nullptr, v);

	// Place a voxel to have something to verify after undo/redo
	v->setVoxel(1, 1, 1, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	_sceneMgr->modified(_sceneMgr->sceneGraph().uuid(nodeId), v->region());

	const voxel::Region oldRegion = v->region();
	EXPECT_EQ(oldRegion, (voxel::Region{0, 3}));

	// Enlarge the volume
	const voxel::Region newRegion{0, 7};
	_sceneMgr->nodeResize(_sceneMgr->sceneGraph().uuid(nodeId), newRegion);

	v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	ASSERT_NE(nullptr, v);
	EXPECT_EQ(v->region(), newRegion) << "Volume should be resized to new region";
	EXPECT_TRUE(voxel::isBlocked(v->voxel(1, 1, 1).getMaterial())) << "Original voxel should be preserved";

	memento::MementoHandler &mementoHandler = _sceneMgr->mementoHandler();

	for (int i = 0; i < 3; ++i) {
		// Undo the resize
		ASSERT_TRUE(mementoHandler.canUndo());
		EXPECT_TRUE(_sceneMgr->undo());
		v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
		ASSERT_NE(nullptr, v);
		EXPECT_EQ(v->region(), oldRegion) << "Undo should restore original region (cycle " << i << ")";
		EXPECT_TRUE(voxel::isBlocked(v->voxel(1, 1, 1).getMaterial()))
			<< "Original voxel should exist after undo (cycle " << i << ")";

		// Redo the resize
		ASSERT_TRUE(mementoHandler.canRedo());
		EXPECT_TRUE(_sceneMgr->redo());
		v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
		ASSERT_NE(nullptr, v);
		EXPECT_EQ(v->region(), newRegion) << "Redo should restore enlarged region (cycle " << i << ")";
		EXPECT_TRUE(voxel::isBlocked(v->voxel(1, 1, 1).getMaterial()))
			<< "Original voxel should exist after redo (cycle " << i << ")";
	}
}

TEST_F(SceneManagerTest, testNodeResizeShrinkUndoRedo) {
	const voxel::Region region{0, 7};
	ASSERT_TRUE(_sceneMgr->newScene(true, "resize_shrink_test", region));
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	voxel::RawVolume *v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	ASSERT_NE(nullptr, v);

	// Place voxels: one inside the new region, one outside
	v->setVoxel(1, 1, 1, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	v->setVoxel(5, 5, 5, voxel::createVoxel(voxel::VoxelType::Generic, 2));
	_sceneMgr->modified(_sceneMgr->sceneGraph().uuid(nodeId), v->region());

	const voxel::Region oldRegion = v->region();
	EXPECT_EQ(oldRegion, (voxel::Region{0, 7}));

	// Shrink the volume - the voxel at (5,5,5) should be lost
	const voxel::Region newRegion{0, 3};
	_sceneMgr->nodeResize(_sceneMgr->sceneGraph().uuid(nodeId), newRegion);

	v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	ASSERT_NE(nullptr, v);
	EXPECT_EQ(v->region(), newRegion) << "Volume should be resized to new region";
	EXPECT_TRUE(voxel::isBlocked(v->voxel(1, 1, 1).getMaterial())) << "Inner voxel should be preserved after shrink";

	memento::MementoHandler &mementoHandler = _sceneMgr->mementoHandler();

	for (int i = 0; i < 3; ++i) {
		// Undo the shrink - should restore both voxels
		ASSERT_TRUE(mementoHandler.canUndo());
		EXPECT_TRUE(_sceneMgr->undo());
		v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
		ASSERT_NE(nullptr, v);
		EXPECT_EQ(v->region(), oldRegion) << "Undo should restore original region (cycle " << i << ")";
		EXPECT_TRUE(voxel::isBlocked(v->voxel(1, 1, 1).getMaterial()))
			<< "Inner voxel should exist after undo (cycle " << i << ")";
		EXPECT_TRUE(voxel::isBlocked(v->voxel(5, 5, 5).getMaterial()))
			<< "Outer voxel should be restored after undo (cycle " << i << ")";

		// Redo the shrink
		ASSERT_TRUE(mementoHandler.canRedo());
		EXPECT_TRUE(_sceneMgr->redo());
		v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
		ASSERT_NE(nullptr, v);
		EXPECT_EQ(v->region(), newRegion) << "Redo should restore shrunk region (cycle " << i << ")";
		EXPECT_TRUE(voxel::isBlocked(v->voxel(1, 1, 1).getMaterial()))
			<< "Inner voxel should exist after redo (cycle " << i << ")";
	}
}

TEST_F(SceneManagerTest, testNodeQuantizeColors) {
	ASSERT_TRUE(_sceneMgr->newScene(true, "testscene", voxel::Region{0, 3}));
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	scenegraph::SceneGraphNode &node = _sceneMgr->sceneGraph().node(nodeId);
	palette::Palette &palette = node.palette();

	// set up 4 similar red colors in the palette
	palette.setColor(0, color::RGBA(255, 0, 0, 255));   // pure red
	palette.setColor(1, color::RGBA(250, 5, 5, 255));   // near-red
	palette.setColor(2, color::RGBA(0, 0, 255, 255));   // pure blue
	palette.setColor(3, color::RGBA(5, 5, 250, 255));   // near-blue

	// place voxels with each color
	EXPECT_TRUE(testSetVoxel(math::Vec3i(0, 0, 0), 0));
	EXPECT_TRUE(testSetVoxel(math::Vec3i(1, 0, 0), 1));
	EXPECT_TRUE(testSetVoxel(math::Vec3i(2, 0, 0), 2));
	EXPECT_TRUE(testSetVoxel(math::Vec3i(3, 0, 0), 3));

	// quantize all 4 colors down to 2
	core::Buffer<uint8_t> selectedIndices;
	selectedIndices.push_back(0);
	selectedIndices.push_back(1);
	selectedIndices.push_back(2);
	selectedIndices.push_back(3);
	EXPECT_TRUE(_sceneMgr->nodeQuantizeColors(_sceneMgr->sceneGraph().uuid(nodeId), selectedIndices, 2));

	// count how many palette slots are still active (alpha > 0)
	int activeColors = 0;
	for (int i = 0; i < 4; ++i) {
		if (palette.color(i).a > 0) {
			activeColors++;
		}
	}
	EXPECT_EQ(activeColors, 2) << "After quantizing 4 colors to 2, exactly 2 should remain active";

	// verify voxels are still present and use only active colors
	voxel::RawVolume *v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	ASSERT_NE(nullptr, v);
	for (int x = 0; x < 4; ++x) {
		const voxel::Voxel &voxel = v->voxel(x, 0, 0);
		EXPECT_TRUE(voxel::isBlocked(voxel.getMaterial())) << "Voxel at x=" << x << " should still exist";
		const uint8_t colorIdx = voxel.getColor();
		EXPECT_GT(palette.color(colorIdx).a, 0) << "Voxel at x=" << x << " should reference an active color";
	}
}

TEST_F(SceneManagerTest, testUndoInvalidatesTransformBrush) {
	// place a voxel, then activate the transform brush and capture a snapshot
	ASSERT_TRUE(testSetVoxel(testMins()));

	Modifier &modifier = _sceneMgr->modifier();
	modifier.endBrush();
	modifier.setBrushType(BrushType::Transform);
	TransformBrush &tb = modifier.transformBrush();

	// begin + preExecute to capture a snapshot
	EXPECT_TRUE(tb.beginBrush(modifier.brushContext()));
	tb.preExecute(modifier.brushContext(), testVolume());
	EXPECT_TRUE(tb.active());

	// undo the voxel placement - transform brush should be deactivated
	EXPECT_TRUE(_sceneMgr->undo());
	EXPECT_FALSE(tb.active());
}

TEST_F(SceneManagerTest, testUndoInvalidatesAABBBrush) {
	ASSERT_TRUE(testSetVoxel(testMins()));

	Modifier &modifier = _sceneMgr->modifier();
	modifier.endBrush();
	modifier.setBrushType(BrushType::Shape);
	ShapeBrush &sb = modifier.shapeBrush();

	// begin spanning an AABB
	modifier.setCursorPosition(testMins(), voxel::FaceNames::NegativeX);
	EXPECT_TRUE(sb.beginBrush(modifier.brushContext()));

	// undo - AABB mode should be cancelled
	EXPECT_TRUE(_sceneMgr->undo());
	EXPECT_FALSE(sb.boxMode());
}

TEST_F(SceneManagerTest, testSplatMerge) {
	// Create a scene with two sibling model nodes that overlap at region [0,9]
	const voxel::Region region{0, 9};
	ASSERT_TRUE(_sceneMgr->newScene(true, "splatmerge_test", region));

	// Target node (first model node from newScene)
	const int targetNodeId = _sceneMgr->sceneGraph().activeNode();
	voxel::RawVolume *targetVol = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(targetNodeId));
	ASSERT_NE(nullptr, targetVol);
	targetVol->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	_sceneMgr->modified(_sceneMgr->sceneGraph().uuid(targetNodeId), targetVol->region());

	// Create source as sibling (parent = root) so transforms are independent
	const int rootNodeId = _sceneMgr->sceneGraph().root().id();
	scenegraph::SceneGraphNode sourceNode(scenegraph::SceneGraphNodeType::Model);
	sourceNode.createVolume(region);
	sourceNode.setName("source");
	const int sourceNodeId = _sceneMgr->moveNodeToSceneGraph(sourceNode, rootNodeId);
	ASSERT_NE(InvalidNodeId, sourceNodeId);
	voxel::RawVolume *sourceVol = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(sourceNodeId));
	ASSERT_NE(nullptr, sourceVol);
	sourceVol->setVoxel(5, 5, 5, voxel::createVoxel(voxel::VoxelType::Generic, 2));
	sourceVol->setVoxel(6, 6, 6, voxel::createVoxel(voxel::VoxelType::Generic, 2));
	_sceneMgr->modified(_sceneMgr->sceneGraph().uuid(sourceNodeId), sourceVol->region());

	ASSERT_TRUE(_sceneMgr->splatMerge(_sceneMgr->sceneGraph().uuid(sourceNodeId)));

	// Source node should be removed
	EXPECT_EQ(nullptr, _sceneMgr->sceneGraphNode(sourceNodeId));

	// Target should have the original voxel plus the merged ones
	EXPECT_FALSE(voxel::isAir(targetVol->voxel(0, 0, 0).getMaterial()));
	EXPECT_FALSE(voxel::isAir(targetVol->voxel(5, 5, 5).getMaterial()));
	EXPECT_FALSE(voxel::isAir(targetVol->voxel(6, 6, 6).getMaterial()));
	EXPECT_EQ(3, voxelutil::countVoxels(*targetVol));
}

TEST_F(SceneManagerTest, testSplatMergeNoOverlap) {
	const voxel::Region region{0, 4};
	ASSERT_TRUE(_sceneMgr->newScene(true, "splatmerge_nooverlap", region));

	const int targetNodeId = _sceneMgr->sceneGraph().activeNode();
	voxel::RawVolume *targetVol = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(targetNodeId));
	ASSERT_NE(nullptr, targetVol);
	targetVol->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	_sceneMgr->modified(_sceneMgr->sceneGraph().uuid(targetNodeId), targetVol->region());

	// Create source at a non-overlapping region
	const voxel::Region farRegion{100, 104};
	const int rootNodeId = _sceneMgr->sceneGraph().root().id();
	scenegraph::SceneGraphNode sourceNode(scenegraph::SceneGraphNodeType::Model);
	sourceNode.createVolume(farRegion);
	sourceNode.setName("source_far");
	const int sourceNodeId = _sceneMgr->moveNodeToSceneGraph(sourceNode, rootNodeId);
	ASSERT_NE(InvalidNodeId, sourceNodeId);
	voxel::RawVolume *sourceVol = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(sourceNodeId));
	ASSERT_NE(nullptr, sourceVol);
	sourceVol->setVoxel(100, 100, 100, voxel::createVoxel(voxel::VoxelType::Generic, 2));
	_sceneMgr->modified(_sceneMgr->sceneGraph().uuid(sourceNodeId), sourceVol->region());

	// splatMerge should fail - no overlapping nodes
	EXPECT_FALSE(_sceneMgr->splatMerge(_sceneMgr->sceneGraph().uuid(sourceNodeId)));

	// Source node should still exist since merge failed
	EXPECT_NE(nullptr, _sceneMgr->sceneGraphNode(sourceNodeId));
}

TEST_F(SceneManagerTest, testMergeActiveToBackground) {
	const voxel::Region region{0, 9};
	ASSERT_TRUE(_sceneMgr->newScene(true, "mergeactive_test", region));

	// Target node: place a voxel at (0,0,0) and (5,5,5)
	const int targetNodeId = _sceneMgr->sceneGraph().activeNode();
	voxel::RawVolume *targetVol = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(targetNodeId));
	ASSERT_NE(nullptr, targetVol);
	targetVol->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	targetVol->setVoxel(5, 5, 5, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	_sceneMgr->modified(_sceneMgr->sceneGraph().uuid(targetNodeId), targetVol->region());

	// Create source node as sibling with a voxel at (0,0,0) but air at (5,5,5)
	const int rootNodeId = _sceneMgr->sceneGraph().root().id();
	scenegraph::SceneGraphNode sourceNode(scenegraph::SceneGraphNodeType::Model);
	sourceNode.createVolume(region);
	sourceNode.setName("source");
	const int sourceNodeId = _sceneMgr->moveNodeToSceneGraph(sourceNode, rootNodeId);
	ASSERT_NE(InvalidNodeId, sourceNodeId);
	voxel::RawVolume *sourceVol = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(sourceNodeId));
	ASSERT_NE(nullptr, sourceVol);
	sourceVol->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 2));
	// (5,5,5) is intentionally air in source
	_sceneMgr->modified(_sceneMgr->sceneGraph().uuid(sourceNodeId), sourceVol->region());

	// Make source active and run mergeActiveToBackground
	_sceneMgr->nodeActivate(_sceneMgr->sceneGraph().uuid(sourceNodeId));
	ASSERT_TRUE(_sceneMgr->mergeActiveToBackground());

	// Source node should be removed
	EXPECT_EQ(nullptr, _sceneMgr->sceneGraphNode(sourceNodeId));

	// Target: (0,0,0) overwritten by source solid, (5,5,5) overwritten by source air
	EXPECT_FALSE(voxel::isAir(targetVol->voxel(0, 0, 0).getMaterial()));
	EXPECT_TRUE(voxel::isAir(targetVol->voxel(5, 5, 5).getMaterial()));
	EXPECT_EQ(1, voxelutil::countVoxels(*targetVol));
}

TEST_F(SceneManagerTest, testMergeActiveToBackgroundPaletteTransfer) {
	const voxel::Region region{0, 9};
	ASSERT_TRUE(_sceneMgr->newScene(true, "palette_merge_test", region));

	const int targetNodeId = _sceneMgr->sceneGraph().activeNode();
	scenegraph::SceneGraphNode *targetNode = _sceneMgr->sceneGraphModelNode(targetNodeId);
	ASSERT_NE(nullptr, targetNode);
	voxel::RawVolume *targetVol = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(targetNodeId));
	ASSERT_NE(nullptr, targetVol);
	targetVol->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 0));
	_sceneMgr->modified(_sceneMgr->sceneGraph().uuid(targetNodeId), targetVol->region());

	// Create source node with a unique color not in target palette
	const int rootNodeId = _sceneMgr->sceneGraph().root().id();
	scenegraph::SceneGraphNode sourceNode(scenegraph::SceneGraphNodeType::Model);
	sourceNode.createVolume(region);
	sourceNode.setName("source_palette");
	const color::RGBA uniqueColor(255, 0, 0, 255);
	sourceNode.palette().tryAdd(uniqueColor, false);
	const int sourceNodeId = _sceneMgr->moveNodeToSceneGraph(sourceNode, rootNodeId);
	ASSERT_NE(InvalidNodeId, sourceNodeId);
	voxel::RawVolume *sourceVol = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(sourceNodeId));
	ASSERT_NE(nullptr, sourceVol);
	sourceVol->setVoxel(1, 1, 1, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	_sceneMgr->modified(_sceneMgr->sceneGraph().uuid(sourceNodeId), sourceVol->region());

	// Merge
	_sceneMgr->nodeActivate(_sceneMgr->sceneGraph().uuid(sourceNodeId));
	ASSERT_TRUE(_sceneMgr->mergeActiveToBackground());

	// Target palette should now contain the unique color from source
	palette::Palette &resultPal = targetNode->palette();
	EXPECT_TRUE(resultPal.hasColor(uniqueColor));
}

TEST_F(SceneManagerTest, testMergeActiveToBackgroundExpandsNode) {
	// Target node is cropped smaller than the grid cell. Source overlaps the gap.
	// After merge, target should be expanded to cover the overlap.
	const voxel::Region targetRegion(0, 0, 0, 4, 4, 4);
	ASSERT_TRUE(_sceneMgr->newScene(true, "expand_test", targetRegion));

	const int targetNodeId = _sceneMgr->sceneGraph().activeNode();
	voxel::RawVolume *targetVol = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(targetNodeId));
	ASSERT_NE(nullptr, targetVol);
	targetVol->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	_sceneMgr->modified(_sceneMgr->sceneGraph().uuid(targetNodeId), targetVol->region());

	// Create source that extends beyond the target region
	const voxel::Region sourceRegion(0, 0, 0, 9, 9, 9);
	const int rootNodeId = _sceneMgr->sceneGraph().root().id();
	scenegraph::SceneGraphNode sourceNode(scenegraph::SceneGraphNodeType::Model);
	sourceNode.createVolume(sourceRegion);
	sourceNode.setName("source_expand");
	const int sourceNodeId = _sceneMgr->moveNodeToSceneGraph(sourceNode, rootNodeId);
	ASSERT_NE(InvalidNodeId, sourceNodeId);
	voxel::RawVolume *sourceVol = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(sourceNodeId));
	ASSERT_NE(nullptr, sourceVol);
	sourceVol->setVoxel(8, 8, 8, voxel::createVoxel(voxel::VoxelType::Generic, 2));
	_sceneMgr->modified(_sceneMgr->sceneGraph().uuid(sourceNodeId), sourceVol->region());

	_sceneMgr->nodeActivate(_sceneMgr->sceneGraph().uuid(sourceNodeId));
	ASSERT_TRUE(_sceneMgr->mergeActiveToBackground());

	// The target node should have been expanded to include (8,8,8)
	const scenegraph::SceneGraphNode *resultNode = _sceneMgr->sceneGraphModelNode(targetNodeId);
	ASSERT_NE(nullptr, resultNode);
	const voxel::RawVolume *resultVol = resultNode->volume();
	ASSERT_NE(nullptr, resultVol);
	EXPECT_TRUE(resultVol->region().containsPoint(math::Vec3i(8, 8, 8)));
	EXPECT_FALSE(voxel::isAir(resultVol->voxel(8, 8, 8).getMaterial()));
}

TEST_F(SceneManagerTest, testMergeVisibleToTemp) {
	const voxel::Region region{0, 9};
	ASSERT_TRUE(_sceneMgr->newScene(true, "mergevisible_test", region));

	const int node1Id = _sceneMgr->sceneGraph().activeNode();
	voxel::RawVolume *vol1 = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(node1Id));
	ASSERT_NE(nullptr, vol1);
	vol1->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	_sceneMgr->modified(_sceneMgr->sceneGraph().uuid(node1Id), vol1->region());

	// Create second visible sibling
	const int rootNodeId = _sceneMgr->sceneGraph().root().id();
	scenegraph::SceneGraphNode node2(scenegraph::SceneGraphNodeType::Model);
	node2.createVolume(region);
	node2.setName("node2");
	const int node2Id = _sceneMgr->moveNodeToSceneGraph(node2, rootNodeId);
	ASSERT_NE(InvalidNodeId, node2Id);
	voxel::RawVolume *vol2 = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(node2Id));
	ASSERT_NE(nullptr, vol2);
	vol2->setVoxel(9, 9, 9, voxel::createVoxel(voxel::VoxelType::Generic, 2));
	_sceneMgr->modified(_sceneMgr->sceneGraph().uuid(node2Id), vol2->region());

	const int mergedNodeId = _sceneMgr->mergeVisibleToTemp();
	ASSERT_NE(InvalidNodeId, mergedNodeId);

	// Original nodes should be hidden
	EXPECT_FALSE(_sceneMgr->sceneGraphNode(node1Id)->visible());
	EXPECT_FALSE(_sceneMgr->sceneGraphNode(node2Id)->visible());

	// Merged node should be active and visible
	EXPECT_EQ(mergedNodeId, _sceneMgr->sceneGraph().activeNode());
	EXPECT_TRUE(_sceneMgr->sceneGraphNode(mergedNodeId)->visible());

	// Merged node should contain both voxels
	const voxel::RawVolume *mergedVol = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(mergedNodeId));
	ASSERT_NE(nullptr, mergedVol);
	EXPECT_EQ(2, voxelutil::countVoxels(*mergedVol));
}

TEST_F(SceneManagerTest, testGlobalCopyVisibleAndPasteNode) {
	const voxel::Region region{0, 4};
	ASSERT_TRUE(_sceneMgr->newScene(true, "globalcopyvisible_test", region));

	// Fill first node
	const int node1Id = _sceneMgr->sceneGraph().activeNode();
	voxel::RawVolume *v1 = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(node1Id));
	ASSERT_NE(nullptr, v1);
	v1->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	_sceneMgr->modified(_sceneMgr->sceneGraph().uuid(node1Id), v1->region());

	// Create and fill second visible node
	const int node2Id = _sceneMgr->addModelChild("visible", 5, 5, 5);
	ASSERT_NE(-1, node2Id);
	ASSERT_TRUE(_sceneMgr->nodeActivate(_sceneMgr->sceneGraph().uuid(node2Id)));
	voxel::RawVolume *v2 = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(node2Id));
	ASSERT_NE(nullptr, v2);
	v2->setVoxel(1, 1, 1, voxel::createVoxel(voxel::VoxelType::Generic, 2));
	_sceneMgr->modified(_sceneMgr->sceneGraph().uuid(node2Id), v2->region());

	// Global copy visible should succeed
	ASSERT_TRUE(_sceneMgr->globalCopyVisible());

	// Now paste as new node
	const size_t nodeCountBefore = _sceneMgr->sceneGraph().size();
	ASSERT_TRUE(_sceneMgr->globalPasteNode(math::Vec3i(0)));

	// A new node should have been created
	EXPECT_GT(_sceneMgr->sceneGraph().size(), nodeCountBefore);
}

TEST_F(SceneManagerTest, testAutoSelectOnPaste) {
	const voxel::Region region{0, 4};
	ASSERT_TRUE(_sceneMgr->newScene(true, "autoselect_paste", region));

	// Enable auto-select
	core::getVar(cfg::VoxEditAutoSelect)->setVal("true");

	// Set a voxel and select it for copy
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	voxel::RawVolume *v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	ASSERT_NE(nullptr, v);
	v->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	v->setVoxel(1, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraphModelNode(nodeId);
	ASSERT_NE(nullptr, node);
	node->select(voxel::Region{math::Vec3i(0), math::Vec3i(1, 0, 0)});
	ASSERT_TRUE(_sceneMgr->hasSelection(node->uuid()));

	// Copy and then paste
	ASSERT_TRUE(_sceneMgr->nodeCopy(_sceneMgr->sceneGraph().uuid(nodeId)));
	ASSERT_TRUE(_sceneMgr->paste(math::Vec3i(2, 0, 0)));

	// The pasted voxels should have FlagOutline set
	const voxel::Voxel &pasted1 = v->voxel(2, 0, 0);
	const voxel::Voxel &pasted2 = v->voxel(3, 0, 0);
	EXPECT_FALSE(voxel::isAir(pasted1.getMaterial()));
	EXPECT_FALSE(voxel::isAir(pasted2.getMaterial()));
	EXPECT_TRUE((pasted1.getFlags() & voxel::FlagOutline) != 0) << "Pasted voxel should be auto-selected";
	EXPECT_TRUE((pasted2.getFlags() & voxel::FlagOutline) != 0) << "Pasted voxel should be auto-selected";

	// The original voxels should NOT have FlagOutline (clearSelection was called)
	const voxel::Voxel &orig = v->voxel(0, 0, 0);
	EXPECT_TRUE((orig.getFlags() & voxel::FlagOutline) == 0) << "Original voxels should be deselected";

	// Disable auto-select for cleanup
	core::getVar(cfg::VoxEditAutoSelect)->setVal("false");
}

TEST_F(SceneManagerTest, testRedoInvalidatesBrushState) {
	ASSERT_TRUE(testSetVoxel(testMins()));
	EXPECT_TRUE(_sceneMgr->undo());

	Modifier &modifier = _sceneMgr->modifier();
	modifier.endBrush();
	modifier.setBrushType(BrushType::Transform);
	TransformBrush &tb = modifier.transformBrush();

	EXPECT_TRUE(tb.beginBrush(modifier.brushContext()));
	tb.preExecute(modifier.brushContext(), testVolume());
	EXPECT_TRUE(tb.active());

	// redo should also invalidate the transform brush state
	EXPECT_TRUE(_sceneMgr->redo());
	EXPECT_FALSE(tb.active());
}

TEST_F(SceneManagerTest, testColorSelected) {
	const voxel::Region region{0, 3};
	ASSERT_TRUE(_sceneMgr->newScene(true, "colorselected_test", region));
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	voxel::RawVolume *v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	ASSERT_NE(nullptr, v);

	const uint8_t originalColor = 1;
	const uint8_t newColor = 5;
	for (int x = 0; x <= 3; ++x) {
		for (int y = 0; y <= 3; ++y) {
			for (int z = 0; z <= 3; ++z) {
				v->setVoxel(x, y, z, voxel::createVoxel(voxel::VoxelType::Generic, originalColor));
			}
		}
	}

	// Select a sub-region
	const voxel::Region selRegion{0, 1};
	scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraphModelNode(nodeId);
	ASSERT_NE(nullptr, node);
	node->select(selRegion);

	sceneMgr()->testColorSelected(newColor);

	// Selected voxels should have new color
	EXPECT_EQ(newColor, v->voxel(0, 0, 0).getColor());
	EXPECT_EQ(newColor, v->voxel(1, 1, 1).getColor());
	// Non-selected voxels should keep original color
	EXPECT_EQ(originalColor, v->voxel(2, 2, 2).getColor());
	EXPECT_EQ(originalColor, v->voxel(3, 3, 3).getColor());
}

TEST_F(SceneManagerTest, testColorSelectedNoSelection) {
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	ASSERT_TRUE(testSetVoxel(testMins(), 1));
	voxel::RawVolume *v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	ASSERT_NE(nullptr, v);
	const uint8_t colorBefore = v->voxel(testMins()).getColor();

	sceneMgr()->testColorSelected(5);
	EXPECT_EQ(colorBefore, v->voxel(testMins()).getColor());
}

TEST_F(SceneManagerTest, testDeselectColor) {
	const voxel::Region region{0, 3};
	ASSERT_TRUE(_sceneMgr->newScene(true, "deselectcolor_test", region));
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	voxel::RawVolume *v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	ASSERT_NE(nullptr, v);

	// Place voxels with two different colors
	const uint8_t colorA = 1;
	const uint8_t colorB = 2;
	v->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, colorA));
	v->setVoxel(1, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, colorB));
	v->setVoxel(2, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, colorA));

	// Select all three
	scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraphModelNode(nodeId);
	ASSERT_NE(nullptr, node);
	node->select(voxel::Region{math::Vec3i(0, 0, 0), math::Vec3i(2, 0, 0)});

	// Deselect colorA
	sceneMgr()->testDeselectColor(colorA);

	// colorA voxels should no longer be selected
	EXPECT_FALSE((v->voxel(0, 0, 0).getFlags() & voxel::FlagOutline) != 0);
	EXPECT_FALSE((v->voxel(2, 0, 0).getFlags() & voxel::FlagOutline) != 0);
	// colorB voxel should still be selected
	EXPECT_TRUE((v->voxel(1, 0, 0).getFlags() & voxel::FlagOutline) != 0);
}

TEST_F(SceneManagerTest, testSelectOnlyColor) {
	const voxel::Region region{0, 3};
	ASSERT_TRUE(_sceneMgr->newScene(true, "selectonlycolor_test", region));
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	voxel::RawVolume *v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	ASSERT_NE(nullptr, v);

	const uint8_t colorA = 1;
	const uint8_t colorB = 2;
	v->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, colorA));
	v->setVoxel(1, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, colorB));
	v->setVoxel(2, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, colorA));

	scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraphModelNode(nodeId);
	ASSERT_NE(nullptr, node);
	node->select(voxel::Region{math::Vec3i(0, 0, 0), math::Vec3i(2, 0, 0)});

	// Keep only colorA selected
	sceneMgr()->testSelectOnlyColor(colorA);

	// colorA voxels should still be selected
	EXPECT_TRUE((v->voxel(0, 0, 0).getFlags() & voxel::FlagOutline) != 0);
	EXPECT_TRUE((v->voxel(2, 0, 0).getFlags() & voxel::FlagOutline) != 0);
	// colorB voxel should be deselected
	EXPECT_FALSE((v->voxel(1, 0, 0).getFlags() & voxel::FlagOutline) != 0);
}

TEST_F(SceneManagerTest, testSelectAndDeleteColors) {
	const voxel::Region region{0, 3};
	ASSERT_TRUE(_sceneMgr->newScene(true, "selectdeletecolors_test", region));
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	voxel::RawVolume *v = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	ASSERT_NE(nullptr, v);

	v->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	v->setVoxel(1, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 2));
	v->setVoxel(2, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 3));

	core::Buffer<uint8_t> colors;
	colors.push_back(1);
	colors.push_back(3);
	sceneMgr()->testSelectColors(colors);

	EXPECT_TRUE((v->voxel(0, 0, 0).getFlags() & voxel::FlagOutline) != 0);
	EXPECT_FALSE((v->voxel(1, 0, 0).getFlags() & voxel::FlagOutline) != 0);
	EXPECT_TRUE((v->voxel(2, 0, 0).getFlags() & voxel::FlagOutline) != 0);

	sceneMgr()->testDeleteColors(colors);
	EXPECT_TRUE(voxel::isAir(v->voxel(0, 0, 0).getMaterial()));
	EXPECT_FALSE(voxel::isAir(v->voxel(1, 0, 0).getMaterial()));
	EXPECT_TRUE(voxel::isAir(v->voxel(2, 0, 0).getMaterial()));
}

TEST_F(SceneManagerTest, testPaletteColorSelectionDrivesPaintPool) {
	core::Buffer<uint8_t> single;
	single.push_back(1);
	_sceneMgr->setPaletteColorSelection(single);
	EXPECT_FALSE(_sceneMgr->hasPaletteColorMultiSelection());
	EXPECT_FALSE(_sceneMgr->modifier().paintBrush().hasColorPool());

	core::Buffer<uint8_t> multi;
	multi.push_back(1);
	multi.push_back(4);
	multi.push_back(7);
	_sceneMgr->setPaletteColorSelection(multi);
	EXPECT_TRUE(_sceneMgr->hasPaletteColorMultiSelection());
	ASSERT_TRUE(_sceneMgr->modifier().paintBrush().hasColorPool());
	EXPECT_EQ(3u, _sceneMgr->modifier().paintBrush().colorPool().size());
	EXPECT_EQ(1, _sceneMgr->modifier().paintBrush().colorPool()[0]);
	EXPECT_EQ(4, _sceneMgr->modifier().paintBrush().colorPool()[1]);
	EXPECT_EQ(7, _sceneMgr->modifier().paintBrush().colorPool()[2]);

	_sceneMgr->setPaletteColorSelection(core::Buffer<uint8_t>());
	EXPECT_FALSE(_sceneMgr->modifier().paintBrush().hasColorPool());
}

TEST_F(SceneManagerTest, testNodeGradientAndAdjustColors) {
	ASSERT_TRUE(_sceneMgr->newScene(true, "gradient_adjust_test", voxel::Region{0, 3}));
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	scenegraph::SceneGraphNode &node = _sceneMgr->sceneGraph().node(nodeId);
	palette::Palette &palette = node.palette();
	palette.setColor(0, color::RGBA(0, 0, 0, 255));
	palette.setColor(1, color::RGBA(255, 0, 0, 255));
	palette.setColor(2, color::RGBA(0, 0, 0, 255));
	palette.setColor(3, color::RGBA(0, 0, 255, 255));
	_sceneMgr->mementoHandler().markPaletteChange(_sceneMgr->sceneGraph(), node);

	core::Buffer<uint8_t> indices;
	indices.push_back(0);
	indices.push_back(1);
	indices.push_back(2);
	indices.push_back(3);
	EXPECT_TRUE(_sceneMgr->nodeGradientColors(node.uuid(), indices));
	EXPECT_EQ(color::RGBA(0, 0, 0, 255), palette.color(0));
	EXPECT_EQ(color::RGBA(0, 0, 255, 255), palette.color(3));
	const color::RGBA midAfterGradient = palette.color(1);
	EXPECT_NE(color::RGBA(255, 0, 0, 255), midAfterGradient);

	EXPECT_TRUE(_sceneMgr->undo());
	EXPECT_EQ(color::RGBA(255, 0, 0, 255), palette.color(1));
	EXPECT_TRUE(_sceneMgr->redo());
	EXPECT_EQ(midAfterGradient, palette.color(1));

	core::Buffer<uint8_t> warm;
	warm.push_back(3);
	const color::RGBA before = palette.color(3);
	EXPECT_TRUE(_sceneMgr->nodeAdjustColors(node.uuid(), warm, 0.0f, 0.0f, 10, 0));
	const color::RGBA afterWarm = palette.color(3);
	EXPECT_GE(afterWarm.r, before.r);
	EXPECT_LE(afterWarm.b, before.b);

	EXPECT_TRUE(_sceneMgr->undo());
	EXPECT_EQ(before, palette.color(3));
	EXPECT_TRUE(_sceneMgr->redo());
	EXPECT_EQ(afterWarm, palette.color(3));
}

TEST_F(SceneManagerTest, testNodeToggleLocked) {
	scenegraph::SceneGraphNode &node = _sceneMgr->sceneGraph().node(_sceneMgr->activeNodeUUID());
	EXPECT_FALSE(node.locked());

	_sceneMgr->nodeSetLocked(node.uuid(), true);
	EXPECT_TRUE(node.locked());

	_sceneMgr->nodeSetLocked(node.uuid(), false);
	EXPECT_FALSE(node.locked());
}

TEST_F(SceneManagerTest, testNodeLockAllAndUnlockAll) {
	EXPECT_NE(InvalidNodeId, _sceneMgr->addModelChild("second node", 1, 1, 1));
	EXPECT_NE(InvalidNodeId, _sceneMgr->addModelChild("third node", 1, 1, 1));

	for (auto iter = _sceneMgr->sceneGraph().beginModel(); iter != _sceneMgr->sceneGraph().end(); ++iter) {
		(*iter).setLocked(true);
	}
	for (auto iter = _sceneMgr->sceneGraph().beginModel(); iter != _sceneMgr->sceneGraph().end(); ++iter) {
		EXPECT_TRUE((*iter).locked());
	}

	for (auto iter = _sceneMgr->sceneGraph().beginModel(); iter != _sceneMgr->sceneGraph().end(); ++iter) {
		(*iter).setLocked(false);
	}
	for (auto iter = _sceneMgr->sceneGraph().beginModel(); iter != _sceneMgr->sceneGraph().end(); ++iter) {
		EXPECT_FALSE((*iter).locked());
	}
}

TEST_F(SceneManagerTest, testRescaleContent) {
	ASSERT_TRUE(_sceneMgr->newScene(true, "test", voxel::Region(0, 9)));
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	voxel::RawVolume *vol = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	ASSERT_NE(nullptr, vol);

	// Fill some voxels
	const voxel::Voxel voxel = voxel::createVoxel(voxel::VoxelType::Generic, 1);
	for (int x = 0; x < 10; ++x) {
		for (int z = 0; z < 10; ++z) {
			vol->setVoxel(x, 0, z, voxel);
		}
	}

	const math::Vec3i originalSize = vol->region().getDimensionsInVoxels();
	EXPECT_EQ(originalSize, math::Vec3i(10, 10, 10));

	// Rescale to double size
	_sceneMgr->nodeRescaleContent(_sceneMgr->sceneGraph().uuid(nodeId), math::Vec3i(20, 20, 20));

	voxel::RawVolume *rescaled = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	ASSERT_NE(nullptr, rescaled);
	const math::Vec3i newSize = rescaled->region().getDimensionsInVoxels();
	EXPECT_EQ(newSize, math::Vec3i(20, 20, 20));

	// Check that voxels exist in the rescaled volume
	EXPECT_TRUE(voxel::isBlocked(rescaled->voxel(0, 0, 0).getMaterial()));
}

TEST_F(SceneManagerTest, testRescaleContentInvalidSize) {
	ASSERT_TRUE(_sceneMgr->newScene(true, "test", voxel::Region(0, 9)));
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	voxel::RawVolume *vol = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	ASSERT_NE(nullptr, vol);
	const math::Vec3i originalSize = vol->region().getDimensionsInVoxels();

	// Try rescale with invalid size - should be a no-op
	_sceneMgr->nodeRescaleContent(_sceneMgr->sceneGraph().uuid(nodeId), math::Vec3i(0, 10, 10));

	voxel::RawVolume *after = _sceneMgr->volume(_sceneMgr->sceneGraph().uuid(nodeId));
	ASSERT_NE(nullptr, after);
	EXPECT_EQ(after->region().getDimensionsInVoxels(), originalSize);
}

// Regression: after undo, the selection state cache (hasSelection) was set to true
// by mementoModification even when no voxels had FlagOutline. This caused the
// ModifierVolumeWrapper to skip all voxels, preventing further editing.
TEST_F(SceneManagerTest, testUndoDoesNotBlockEditing) {
	// Place a voxel using the real node (so selection state is consulted)
	ASSERT_TRUE(testSetVoxelOnRealNode(testMins(), 1));
	EXPECT_TRUE(voxel::isBlocked(testVolume()->voxel(0, 0, 0).getMaterial()));

	// Undo the modification
	EXPECT_TRUE(_sceneMgr->undo());
	EXPECT_TRUE(voxel::isAir(testVolume()->voxel(0, 0, 0).getMaterial()));

	// The node should not claim to have a selection after undo of a non-selection operation
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	const scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraphModelNode(nodeId);
	ASSERT_NE(nullptr, node);

	// After undo, editing must still work - this is where the bug manifests:
	// hasSelection is true but no voxels have FlagOutline, so all edits are skipped
	ASSERT_TRUE(testSetVoxelOnRealNode(testMins(), 2))
		<< "Editing should still work after undo - selection state must not block modifications";
	EXPECT_TRUE(voxel::isBlocked(testVolume()->voxel(0, 0, 0).getMaterial()));
	EXPECT_EQ(2, testVolume()->voxel(0, 0, 0).getColor());
}

// Regression: multiple brush operations followed by undo should not leave stale
// selection state that blocks further editing
TEST_F(SceneManagerTest, testMultipleBrushOpsAndUndoDoesNotBlockEditing) {
	// Place several voxels in sequence using the real node
	ASSERT_TRUE(testSetVoxelOnRealNode(testMins(), 1));
	ASSERT_TRUE(testSetVoxelOnRealNode(testMins(), 2));
	ASSERT_TRUE(testSetVoxelOnRealNode(testMins(), 3));

	EXPECT_EQ(3, testVolume()->voxel(0, 0, 0).getColor());

	// Undo twice
	EXPECT_TRUE(_sceneMgr->undo());
	EXPECT_EQ(2, testVolume()->voxel(0, 0, 0).getColor());
	EXPECT_TRUE(_sceneMgr->undo());
	EXPECT_EQ(1, testVolume()->voxel(0, 0, 0).getColor());

	// Must still be able to edit after multiple undos
	ASSERT_TRUE(testSetVoxelOnRealNode(testMins(), 4))
		<< "Editing should still work after multiple undos";
	EXPECT_EQ(4, testVolume()->voxel(0, 0, 0).getColor());
}

// Regression: undo after selecting+editing should not block further non-selection editing
TEST_F(SceneManagerTest, testUndoAfterSelectAndEditDoesNotBlockEditing) {
	// Place a voxel first
	ASSERT_TRUE(testSetVoxelOnRealNode(testMins(), 1));

	// Select a region
	testSelect(testMins(), testMaxs());
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	const scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraphModelNode(nodeId);
	ASSERT_NE(nullptr, node);
	EXPECT_TRUE(_sceneMgr->hasSelection(node->uuid()));

	// Edit within the selection
	ASSERT_TRUE(testSetVoxelOnRealNode(testMins(), 2));

	// Undo the edit (should restore volume but selection state should remain consistent)
	EXPECT_TRUE(_sceneMgr->undo());

	// The volume data is restored; if selection is flagged, voxels should have flags too
	// Either hasSelection should be false (no FlagOutline voxels) or the FlagOutline
	// voxels should be present so editing within selection still works
	ASSERT_TRUE(testSetVoxelOnRealNode(testMins(), 3))
		<< "Editing should work after undoing an edit that was done within a selection";
}

TEST_F(SceneManagerTest, testKeyFrameLongRotationUndoRedo) {
	ASSERT_TRUE(_sceneMgr->newScene(true, "rotation", voxel::Region{0, 1}));
	auto &graph = _sceneMgr->sceneGraph();
	auto &node = graph.node(_sceneMgr->activeNode());
	ASSERT_TRUE(_sceneMgr->nodeAddKeyFrame(node.uuid(), 20));
	ASSERT_TRUE(_sceneMgr->nodeUpdateTransform(node.uuid(),
		math::rotate(math::halfPi, math::Vec3f(0, 1, 0)), 1, true));
	const math::Vec3f point(1, 0, 0);
	const math::Vec3f shortPoint = math::Vec3f(graph.transformForFrame(node, 10).worldMatrix() * math::Vec4f(point, 0));
	EXPECT_GT(shortPoint.x, 0.0f);
	ASSERT_TRUE(_sceneMgr->nodeUpdateKeyFrameLongRotation(node.uuid(), 0, true));
	EXPECT_TRUE(node.keyFrame(0).longRotation);
	const math::Vec3f longPoint = math::Vec3f(graph.transformForFrame(node, 10).worldMatrix() * math::Vec4f(point, 0));
	EXPECT_LT(longPoint.x, 0.0f);
	ASSERT_TRUE(_sceneMgr->undo());
	EXPECT_FALSE(node.keyFrame(0).longRotation);
	ASSERT_VEC_NEAR(shortPoint, math::Vec3f(graph.transformForFrame(node, 10).worldMatrix() * math::Vec4f(point, 0)), 0.0001f);
	ASSERT_TRUE(_sceneMgr->redo());
	EXPECT_TRUE(node.keyFrame(0).longRotation);
	ASSERT_VEC_NEAR(longPoint, math::Vec3f(graph.transformForFrame(node, 10).worldMatrix() * math::Vec4f(point, 0)), 0.0001f);
	EXPECT_FALSE(_sceneMgr->nodeUpdateKeyFrameLongRotation(node.uuid(), -1, true));
	EXPECT_FALSE(_sceneMgr->nodeUpdateKeyFrameLongRotation(node.uuid(), 10, true));
}

TEST_F(SceneManagerTest, testRepeatNodeGridUndoRedo) {
	ASSERT_TRUE(_sceneMgr->newScene(true, "repeat", voxel::Region(2, 4, 6, 3, 6, 9)));
	const int sourceId = _sceneMgr->activeNode();
	ASSERT_TRUE(testSetVoxelOnRealNode(math::Vec3i(2, 4, 6), 7));
	// A selection must not restrict full-node repetition.
	testSelect(math::Vec3i(2, 4, 6), math::Vec3i(2, 4, 6));
	ASSERT_EQ(1, command::executeCommands(core::String::format("noderepeat %i 2 2 2", sourceId)));
	EXPECT_EQ(8u, _sceneMgr->sceneGraph().size());
	EXPECT_EQ(sourceId, _sceneMgr->activeNode());
	bool positions[2][2][2] = {};
	for (const auto &entry : _sceneMgr->sceneGraph().nodes()) {
		const scenegraph::SceneGraphNode &node = entry->second;
		if (!node.isModelNode()) {
			continue;
		}
		EXPECT_EQ(voxel::Region(2, 4, 6, 3, 6, 9), node.region());
		EXPECT_EQ(7, node.volume()->voxel(2, 4, 6).getColor());
		const math::Vec3f translation = node.transform().worldTranslation();
		const math::Vec3i tile = math::Vec3i(translation) / math::Vec3i(2, 3, 4);
		ASSERT_GE(tile.x, 0);
		ASSERT_LE(tile.x, 1);
		ASSERT_GE(tile.y, 0);
		ASSERT_LE(tile.y, 1);
		ASSERT_GE(tile.z, 0);
		ASSERT_LE(tile.z, 1);
		EXPECT_FALSE(positions[tile.x][tile.y][tile.z]);
		positions[tile.x][tile.y][tile.z] = true;
	}
	ASSERT_TRUE(_sceneMgr->undo());
	EXPECT_EQ(1u, _sceneMgr->sceneGraph().size());
	ASSERT_TRUE(_sceneMgr->redo());
	EXPECT_EQ(8u, _sceneMgr->sceneGraph().size());
}

TEST_F(SceneManagerTest, testRepeatNodeTransformedParent) {
	ASSERT_TRUE(_sceneMgr->newScene(true, "repeat", voxel::Region(2, 4, 6, 3, 6, 9)));
	auto &graph = _sceneMgr->sceneGraph();
	const int sourceId = _sceneMgr->activeNode();
	scenegraph::SceneGraphNode parent(scenegraph::SceneGraphNodeType::Group);
	parent.transform().setLocalMatrix(math::translate(math::Vec3f(10, 20, 30)) *
		math::rotate(0.7f, math::Vec3f(0, 1, 0)) * math::scale(math::Vec3f(2, 3, 4)));
	const int parentId = graph.emplace(core::move(parent));
	ASSERT_TRUE(graph.changeParent(sourceId, parentId));
	graph.updateTransforms();
	const auto &source = graph.node(sourceId);
	const math::Mat4f before = source.transform().worldMatrix();
	const math::Vec3f delta = math::Mat3f(before) * math::Vec3f(2, 0, 0);
	ASSERT_EQ(1, command::executeCommands(core::String::format("noderepeat %s 2 1 1", source.uuid().str().c_str())));
	ASSERT_EQ(2u, graph.size());
	for (const auto &entry : graph.nodes()) {
		const auto &node = entry->second;
		if (!node.isModelNode() || node.id() == sourceId) {
			continue;
		}
		EXPECT_EQ(parentId, graph.parentId(node));
		ASSERT_VEC_NEAR(math::Vec3f(before[3]) + delta, node.transform().worldTranslation(), 0.001f);
		ASSERT_VEC_NEAR(math::Vec3f(before[0]), math::Vec3f(node.transform().worldMatrix()[0]), 0.001f);
		EXPECT_EQ(source.pivot(), node.pivot());
		EXPECT_EQ(source.palette().hash(), node.palette().hash());
	}
}

TEST_F(SceneManagerTest, testRepeatSelectionBoundsAndUndo) {
	ASSERT_TRUE(_sceneMgr->newScene(true, "repeat", voxel::Region(-2, 0, 0, 5, 0, 0)));
	ASSERT_TRUE(testSetVoxelOnRealNode(math::Vec3i(-2, 0, 0), 7));
	ASSERT_TRUE(testSetVoxelOnRealNode(math::Vec3i(-1, 0, 0), 9));
	ASSERT_TRUE(testSetVoxelOnRealNode(math::Vec3i(0, 0, 0), 8));
	testSelect(math::Vec3i(-2, 0, 0), math::Vec3i(-2, 0, 0));
	// Select two disconnected voxels without selecting the voxel between them.
	auto &node = _sceneMgr->sceneGraph().node(_sceneMgr->activeNode());
	voxel::Voxel v = node.volume()->voxel(0, 0, 0);
	v.setFlags(voxel::FlagOutline);
	node.volume()->setVoxel(0, 0, 0, v);
	_sceneMgr->modified(node.uuid(), node.region(), SceneModifiedFlags::NoUndo);
	ASSERT_EQ(1, command::executeCommands("selectionrepeat 100 1 1"));
	EXPECT_EQ(1u, _sceneMgr->sceneGraph().size());
	EXPECT_EQ(voxel::Region(-2, 0, 0, 5, 0, 0), testVolume()->region());
	EXPECT_EQ(9, testVolume()->voxel(-1, 0, 0).getColor());
	EXPECT_EQ(7, testVolume()->voxel(1, 0, 0).getColor());
	EXPECT_TRUE(voxel::isAir(testVolume()->voxel(2, 0, 0).getMaterial()));
	EXPECT_EQ(8, testVolume()->voxel(3, 0, 0).getColor());
	EXPECT_EQ(7, testVolume()->voxel(4, 0, 0).getColor());
	EXPECT_EQ(0, testVolume()->voxel(1, 0, 0).getFlags());
	ASSERT_TRUE(_sceneMgr->undo());
	EXPECT_TRUE(voxel::isAir(testVolume()->voxel(1, 0, 0).getMaterial()));
	EXPECT_TRUE(voxel::isAir(testVolume()->voxel(4, 0, 0).getMaterial()));
	ASSERT_TRUE(_sceneMgr->redo());
	EXPECT_EQ(7, testVolume()->voxel(4, 0, 0).getColor());
}

TEST_F(SceneManagerTest, testRepeatInvalidAndNoOp) {
	ASSERT_TRUE(_sceneMgr->newScene(true, "repeat", voxel::Region{0, 1}));
	const int id = _sceneMgr->activeNode();
	const size_t states = _sceneMgr->mementoHandler().stateSize();
	command::executeCommands(core::String::format("noderepeat %i 0 1 1;noderepeat %i -1 1 1;noderepeat %i 2147483647 2 2;noderepeat -1 2 1 1;noderepeat %i 1 1 1;selectionrepeat 2 2 2", id, id, id, id));
	EXPECT_EQ(1u, _sceneMgr->sceneGraph().size());
	EXPECT_EQ(states, _sceneMgr->mementoHandler().stateSize());
}

TEST_F(SceneManagerTest, testRepeatSelectionGrid) {
	ASSERT_TRUE(_sceneMgr->newScene(true, "repeat", voxel::Region{0, 2}));
	ASSERT_TRUE(testSetVoxelOnRealNode(math::Vec3i(0), 7));
	testSelect(math::Vec3i(0), math::Vec3i(0));
	ASSERT_EQ(1, command::executeCommands("selectionrepeat 2 2 2"));
	for (int z = 0; z <= 2; ++z) {
		for (int y = 0; y <= 2; ++y) {
			for (int x = 0; x <= 2; ++x) {
				const voxel::Voxel &v = testVolume()->voxel(x, y, z);
				if (x < 2 && y < 2 && z < 2) {
					EXPECT_EQ(7, v.getColor());
					EXPECT_TRUE(voxel::isBlocked(v.getMaterial()));
				} else {
					EXPECT_TRUE(voxel::isAir(v.getMaterial()));
				}
			}
		}
	}
}

TEST_F(SceneManagerTest, testAddModelAdjacentPositiveX) {
	ASSERT_TRUE(_sceneMgr->newScene(true, "test", voxel::Region(0, 0, 0, 7, 5, 7)));
	const int sourceNodeId = _sceneMgr->sceneGraph().activeNode();
	const scenegraph::SceneGraphNode *source = _sceneMgr->sceneGraphModelNode(sourceNodeId);
	ASSERT_NE(nullptr, source);
	const voxel::Region sourceWorld = _sceneMgr->sceneGraph().sceneRegion(*source, 0);
	const math::Vec3i dims = source->region().getDimensionsInVoxels();
	const int newNodeId = _sceneMgr->addModelAdjacent(_sceneMgr->sceneGraph().uuid(sourceNodeId), voxel::FaceNames::PositiveX);
	ASSERT_NE(InvalidNodeId, newNodeId);
	const scenegraph::SceneGraphNode *newNode = _sceneMgr->sceneGraphModelNode(newNodeId);
	ASSERT_NE(nullptr, newNode);
	EXPECT_EQ(dims, newNode->region().getDimensionsInVoxels());
	EXPECT_EQ(source->region(), newNode->region());
	EXPECT_EQ(scenegraph::calcAdjacentRegion(sourceWorld, voxel::FaceNames::PositiveX, dims),
			  _sceneMgr->sceneGraph().sceneRegion(*newNode, 0));
	const math::AABB<float> sourceAabb = scenegraph::toAABB(sourceWorld);
	const math::AABB<float> newNodeAabb = scenegraph::toAABB(_sceneMgr->sceneGraph().sceneRegion(*newNode, 0));
	EXPECT_EQ(4, scenegraph::countSharedAabbCorners(sourceAabb, newNodeAabb));
}

TEST_F(SceneManagerTest, testAddModelAdjacentAabbSharesFourCornersAllFaces) {
	ASSERT_TRUE(_sceneMgr->newScene(true, "test", voxel::Region(2, 4, 6, 9, 11, 14)));
	const int sourceNodeId = _sceneMgr->sceneGraph().activeNode();
	const scenegraph::SceneGraphNode *source = _sceneMgr->sceneGraphModelNode(sourceNodeId);
	ASSERT_NE(nullptr, source);
	const voxel::Region sourceWorld = _sceneMgr->sceneGraph().sceneRegion(*source, 0);
	const math::AABB<float> sourceAabb = scenegraph::toAABB(sourceWorld);
	const voxel::FaceNames faces[] = {voxel::FaceNames::PositiveX, voxel::FaceNames::NegativeX,
									  voxel::FaceNames::PositiveY, voxel::FaceNames::NegativeY,
									  voxel::FaceNames::PositiveZ, voxel::FaceNames::NegativeZ};
	for (voxel::FaceNames face : faces) {
		const int newNodeId = _sceneMgr->addModelAdjacent(_sceneMgr->sceneGraph().uuid(sourceNodeId), face);
		ASSERT_NE(InvalidNodeId, newNodeId) << "face " << (int)face;
		const scenegraph::SceneGraphNode *newNode = _sceneMgr->sceneGraphModelNode(newNodeId);
		ASSERT_NE(nullptr, newNode);
		const math::AABB<float> newNodeAabb = scenegraph::toAABB(_sceneMgr->sceneGraph().sceneRegion(*newNode, 0));
		EXPECT_EQ(4, scenegraph::countSharedAabbCorners(sourceAabb, newNodeAabb)) << "face " << (int)face;
		_sceneMgr->nodeRemove(_sceneMgr->sceneGraph().uuid(newNodeId), false);
	}
}

TEST_F(SceneManagerTest, testAddModelAdjacentOverlapRejected) {
	ASSERT_TRUE(_sceneMgr->newScene(true, "test", voxel::Region(0, 0, 0, 7, 5, 7)));
	const int sourceNodeId = _sceneMgr->sceneGraph().activeNode();
	ASSERT_NE(InvalidNodeId, _sceneMgr->addModelAdjacent(_sceneMgr->sceneGraph().uuid(sourceNodeId), voxel::FaceNames::PositiveX));
	EXPECT_EQ(InvalidNodeId, _sceneMgr->addModelAdjacent(_sceneMgr->sceneGraph().uuid(sourceNodeId), voxel::FaceNames::PositiveX));
}

TEST_F(SceneManagerTest, testAddModelAdjacentRotatedSource) {
	ASSERT_TRUE(_sceneMgr->newScene(true, "test", voxel::Region(0, 0, 0, 1, 1, 1)));
	const int sourceNodeId = _sceneMgr->sceneGraph().activeNode();
	const math::Mat4f rotMat = math::rotate(math::halfPi, math::Vec3f(0.0f, 1.0f, 0.0f));
	ASSERT_TRUE(_sceneMgr->nodeUpdateTransform(_sceneMgr->sceneGraph().uuid(sourceNodeId), rotMat, 0, false));
	const scenegraph::SceneGraphNode *source = _sceneMgr->sceneGraphModelNode(sourceNodeId);
	ASSERT_NE(nullptr, source);
	const math::Vec3i dims = source->region().getDimensionsInVoxels();
	const math::OBBF sourceObb = _sceneMgr->sceneGraph().sceneOBB(*source, 0);
	const math::OBBF expectedObb =
		scenegraph::calcAdjacentObb(sourceObb, voxel::FaceNames::PositiveX, scenegraph::calculateExtents(math::Vec3f(dims)));
	const int newNodeId = _sceneMgr->addModelAdjacent(_sceneMgr->sceneGraph().uuid(sourceNodeId), voxel::FaceNames::PositiveX);
	ASSERT_NE(InvalidNodeId, newNodeId);
	const scenegraph::SceneGraphNode *newNode = _sceneMgr->sceneGraphModelNode(newNodeId);
	ASSERT_NE(nullptr, newNode);
	EXPECT_EQ(source->region(), newNode->region());
	const math::OBBF newObb = _sceneMgr->sceneGraph().sceneOBB(*newNode, 0);
	ASSERT_VEC_NEAR(expectedObb.origin(), newObb.origin(), 0.001f);
	ASSERT_VEC_NEAR(expectedObb.extents(), newObb.extents(), 0.001f);
	const math::Mat3f expectedRot(expectedObb.rotation());
	const math::Mat3f newRot(newObb.rotation());
	ASSERT_VEC_NEAR(expectedRot[0], newRot[0], 0.001f);
	ASSERT_VEC_NEAR(expectedRot[1], newRot[1], 0.001f);
	ASSERT_VEC_NEAR(expectedRot[2], newRot[2], 0.001f);
}

TEST_F(SceneManagerTest, testAddModelAdjacentEmptyVolume) {
	ASSERT_TRUE(_sceneMgr->newScene(true, "test", voxel::Region(0, 0, 0, 3, 3, 3)));
	const int sourceNodeId = _sceneMgr->sceneGraph().activeNode();
	const math::Vec3i pos(1, 2, 3);
	ASSERT_TRUE(testSetVoxelOnRealNode(pos, 3));
	_sceneMgr->setAddNodeModeActive(true);
	const int newNodeId = _sceneMgr->addModelAdjacent(_sceneMgr->sceneGraph().uuid(sourceNodeId), voxel::FaceNames::PositiveX);
	ASSERT_NE(InvalidNodeId, newNodeId);
	const scenegraph::SceneGraphNode *newNode = _sceneMgr->sceneGraphModelNode(newNodeId);
	ASSERT_NE(nullptr, newNode);
	EXPECT_TRUE(voxel::isAir(newNode->volume()->voxel(pos).getMaterial()));
}

TEST_F(SceneManagerTest, testAddModelAdjacentCloneVoxels) {
	ASSERT_TRUE(_sceneMgr->newScene(true, "test", voxel::Region(0, 0, 0, 3, 3, 3)));
	const int sourceNodeId = _sceneMgr->sceneGraph().activeNode();
	const math::Vec3i pos(1, 2, 3);
	ASSERT_TRUE(testSetVoxelOnRealNode(pos, 3));
	_sceneMgr->setAddNodeModeActive(true);
	core::getVar(cfg::VoxEditAddNodeCloneVoxels)->setVal(true);
	const int newNodeId = _sceneMgr->addModelAdjacent(_sceneMgr->sceneGraph().uuid(sourceNodeId), voxel::FaceNames::PositiveX);
	ASSERT_NE(InvalidNodeId, newNodeId);
	const scenegraph::SceneGraphNode *newNode = _sceneMgr->sceneGraphModelNode(newNodeId);
	ASSERT_NE(nullptr, newNode);
	EXPECT_EQ(3, newNode->volume()->voxel(pos).getColor());
}

TEST_F(SceneManagerTest, testAddModelAdjacentIgnoreOverlap) {
	ASSERT_TRUE(_sceneMgr->newScene(true, "test", voxel::Region(0, 0, 0, 7, 5, 7)));
	const int sourceNodeId = _sceneMgr->sceneGraph().activeNode();
	ASSERT_NE(InvalidNodeId, _sceneMgr->addModelAdjacent(_sceneMgr->sceneGraph().uuid(sourceNodeId), voxel::FaceNames::PositiveX));
	EXPECT_EQ(InvalidNodeId, _sceneMgr->addModelAdjacent(_sceneMgr->sceneGraph().uuid(sourceNodeId), voxel::FaceNames::PositiveX));
	core::getVar(cfg::VoxEditAddNodeIgnoreOverlap)->setVal(true);
	EXPECT_NE(InvalidNodeId, _sceneMgr->addModelAdjacent(_sceneMgr->sceneGraph().uuid(sourceNodeId), voxel::FaceNames::PositiveX));
}

TEST_F(SceneManagerTest, testCalculateHash) {
	ASSERT_TRUE(_sceneMgr->newScene(true, "test", voxel::Region(0, 0, 0, 7, 7, 7)));
	const uint64_t first = _sceneMgr->calculateHash();
	EXPECT_EQ(first, _sceneMgr->calculateHash());

	ASSERT_TRUE(_sceneMgr->newScene(true, "test", voxel::Region(0, 0, 0, 15, 15, 15)));
	const uint64_t resized = _sceneMgr->calculateHash();
	EXPECT_NE(first, resized);

	scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraphModelNode(_sceneMgr->sceneGraph().activeNode());
	ASSERT_NE(nullptr, node);
	node->palette().setColor(1, color::RGBA(1, 2, 3, 255));
	EXPECT_NE(resized, _sceneMgr->calculateHash());

	// The undo ring holds 64 groups. Further in-place voxel edits must still change the hash,
	// otherwise the path tracer keeps the previous GPU volume.
	for (int i = 0; i < 80; ++i) {
		ASSERT_TRUE(_sceneMgr->mementoHandler().markModification(_sceneMgr->sceneGraph(), *node, node->region()));
	}
	const uint64_t full = _sceneMgr->calculateHash();
	voxel::RawVolume *volume = node->volume();
	ASSERT_NE(nullptr, volume);
	const math::Vec3i pos = volume->region().getCenter();
	volume->setVoxel(pos, voxel::createVoxel(node->palette(), 1));
	_sceneMgr->modified(node->uuid(), voxel::Region(pos, pos), SceneModifiedFlags::NoUndo);
	EXPECT_NE(full, _sceneMgr->calculateHash());
}

TEST_F(SceneManagerTest, testLSystemExpandsRegion) {
	const voxel::Region start(0, 7);
	ASSERT_TRUE(_sceneMgr->newScene(true, "lsystem_expand", start));
	voxelgenerator::lsystem::LSystemConfig config;
	config.axiom = "FFFF";
	config.length = 4.0f;
	config.width = 1.0f;
	config.leafRadius = 0.0f;
	config.iterations = 0;
	config.position = math::Vec3i(4, 0, 4);
	_sceneMgr->lsystem(config);
	for (int i = 0; i < 32 && _sceneMgr->lsystemRunning(); ++i) {
		_sceneMgr->update((double)i * 0.016);
	}
	ASSERT_FALSE(_sceneMgr->lsystemRunning());
	const voxel::RawVolume *v = _sceneMgr->volume(_sceneMgr->activeNodeUUID());
	ASSERT_NE(nullptr, v);
	EXPECT_TRUE(v->region().containsRegion(start));
	EXPECT_GT(v->region().getUpperY(), start.getUpperY());
	EXPECT_FALSE(voxel::isAir(v->voxel(4, 16, 4).getMaterial()));
}

TEST_F(SceneManagerTest, testExtrudeGizmoClickDoesNotChangeFace) {
	ASSERT_TRUE(_sceneMgr->newScene(true, "extrude_gizmo", voxel::Region(-3, 3)));
	ASSERT_TRUE(testSetVoxel(math::Vec3i(0), 1));
	voxel::RawVolume *volume = _sceneMgr->volume(_sceneMgr->activeNodeUUID());
	ASSERT_NE(nullptr, volume);
	voxel::Voxel selected = volume->voxel(0, 0, 0);
	selected.setFlags(voxel::FlagOutline);
	volume->setVoxel(0, 0, 0, selected);

	Modifier &modifier = _sceneMgr->modifier();
	modifier.setBrushType(BrushType::Extrude);
	modifier.setModifierType(ModifierType::Place);
	modifier.setCursorPosition(math::Vec3i(0), voxel::FaceNames::PositiveX);

	core::ScopedBindingContext bindingContext(core::BindingContext::Context2);
	command::executeCommands("+actionexecute 1 0.0");
	command::executeCommands("-actionexecute 1 1.0");
	EXPECT_EQ(modifier.extrudeBrush().face(), voxel::FaceNames::PositiveX);

	_sceneMgr->setViewportGizmoActive(true);
	modifier.setCursorPosition(math::Vec3i(0), voxel::FaceNames::PositiveY);
	command::executeCommands("+actionexecute 1 2.0");
	command::executeCommands("-actionexecute 1 3.0");
	EXPECT_EQ(modifier.extrudeBrush().face(), voxel::FaceNames::PositiveX)
		<< "Clicking the extrude gizmo must not pick a new face";
}

TEST_F(SceneManagerTest, testNewPointBecomesActive) {
	ASSERT_TRUE(_sceneMgr->newScene(true, "point", voxel::Region(0, 1)));
	scenegraph::SceneGraphNode point(scenegraph::SceneGraphNodeType::Point);
	point.setName("marker");
	scenegraph::SceneGraphTransform transform;
	transform.setLocalTranslation(math::Vec3f(3.0f, 4.0f, 5.0f));
	point.setTransform(0, transform);
	const int pointId = _sceneMgr->moveNodeToSceneGraph(point, _sceneMgr->sceneGraph().root().id());
	ASSERT_NE(InvalidNodeId, pointId);
	EXPECT_EQ(pointId, _sceneMgr->activeNode());
	const math::Mat4f world = _sceneMgr->sceneGraph().worldMatrix(_sceneMgr->sceneGraph().node(pointId), 0);
	EXPECT_NEAR(world[3][0], 3.0f, 0.001f);
	EXPECT_NEAR(world[3][1], 4.0f, 0.001f);
	EXPECT_NEAR(world[3][2], 5.0f, 0.001f);
}

static bool hasSceneAudio(app::App &app, sound::SoundManager &sound) {
	for (int i = 0; i < 100; ++i) {
		app.wait(10);
		uint8_t pcm[4096];
		const int read = sound.readSceneCapture(pcm, sizeof(pcm));
		for (int j = 0; j < read; ++j) {
			if (pcm[j] != 0) {
				return true;
			}
		}
	}
	return false;
}

TEST_F(SceneManagerTest, testPlayAudioPreview) {
	const core::UUID model = _sceneMgr->activeNodeUUID();
	EXPECT_FALSE(_sceneMgr->playAudioPreview(model));
	const io::FilePtr wav = _testApp->filesystem()->open("chat-ping.wav");
	const long length = wav->length();
	ASSERT_GT(length, 0);
	auto blob = core::make_shared<scenegraph::BlobData>((size_t)length);
	ASSERT_EQ(length, wav->read(blob->data(), (int)length));

	scenegraph::SceneGraphNodeData node;
	node.setProperty(scenegraph::PropMimetype, io::format::audio()[0].mimeType());
	node.setBlobData(blob);
	node.setProperty(scenegraph::PropAudioLoop, true);
	const core::UUID uuid = node.uuid();
	ASSERT_NE(InvalidNodeId, _sceneMgr->moveNodeToSceneGraph(node, 0));
	auto &sound = _sceneMgr->soundManager();
	ASSERT_TRUE(sound.startSceneCapture());
	ASSERT_TRUE(_sceneMgr->playAudioPreview(uuid));
	EXPECT_EQ(model, _sceneMgr->activeNodeUUID());
	EXPECT_GE(_sceneMgr->audioPreviewPosition(uuid), 0.0f);
	EXPECT_LT(_sceneMgr->audioPreviewPosition(model), 0.0f);
	EXPECT_TRUE(_sceneMgr->playAudioPreview(uuid, 0.5f));
	EXPECT_TRUE(_sceneMgr->nodeSetProperty(uuid, scenegraph::PropAudioVolume, "0.5"));
	_sceneMgr->update(0.016);
	EXPECT_TRUE(hasSceneAudio(*_testApp, sound));
	sound.stopSceneCapture();
	_sceneMgr->stopAudioPreview(uuid);
	EXPECT_LT(_sceneMgr->audioPreviewPosition(uuid), 0.0f);
	EXPECT_TRUE(_sceneMgr->playAudioPreview(uuid));
	EXPECT_TRUE(_sceneMgr->nodeRemove(uuid, false));
}

TEST_F(SceneManagerTest, testSceneScriptPlaySound) {
	const io::FilePtr wav = _testApp->filesystem()->open("chat-ping.wav");
	const long length = wav->length();
	ASSERT_GT(length, 0);
	const core::SharedPtr<scenegraph::BlobData> blob = core::make_shared<scenegraph::BlobData>((size_t)length);
	ASSERT_EQ(length, wav->read(blob->data(), (int)length));

	scenegraph::SceneGraphNodeData node;
	node.setProperty(scenegraph::PropMimetype, io::format::audio()[0].mimeType());
	node.setBlobData(blob);
	node.setVisible(false);
	const int id = _sceneMgr->moveNodeToSceneGraph(node, 0);
	ASSERT_NE(InvalidNodeId, id);
	const char *script = R"(
		function init()
			assert(not g_scenegraph.get(0):playSound())
			assert(g_scenegraph.get(%d):playSound())
		end
	)";
	ASSERT_TRUE(_sceneMgr->setSceneScript(core::String::format(script, id)));
	_sceneMgr->setSceneScriptEnabled(true);
	_sceneMgr->clearDirty();
	sound::SoundManager &sound = _sceneMgr->soundManager();
	ASSERT_TRUE(sound.startSceneCapture());
	_sceneMgr->update(0.016);
	EXPECT_TRUE(_sceneMgr->sceneScriptError().empty()) << _sceneMgr->sceneScriptError().c_str();
	EXPECT_TRUE(hasSceneAudio(*_testApp, sound));
	EXPECT_FALSE(_sceneMgr->dirty());
	EXPECT_FALSE(_sceneMgr->sceneGraph().node(id).visible());
	_sceneMgr->update(0.032);
	EXPECT_TRUE(_sceneMgr->sceneRuntime().events().empty());
	sound.stopSceneCapture();
}

TEST_F(SceneManagerTest, testSceneScriptEmitParticles) {
	scenegraph::SceneGraphNode parent(scenegraph::SceneGraphNodeType::Group);
	parent.setTranslation(math::Vec3f(10.0f, 0.0f, 0.0f));
	const int parentId = _sceneMgr->moveNodeToSceneGraph(parent, 0);
	ASSERT_NE(InvalidNodeId, parentId);

	using Parameter = scenegraph::SceneGraphNodeParticleEmitter::Parameter;
	scenegraph::SceneGraphNodeParticleEmitter emitter;
	emitter.setName("burst");
	emitter.setVisible(false);
	emitter.setTranslation(math::Vec3f(3.0f, 4.0f, 5.0f));
	emitter.setCount(3.0f);
	emitter.setLife(0.1f);
	emitter.setLayers(false);
	emitter.setAutoEmit(true);
	emitter.setRate(60.0f);
	emitter.setParameter(Parameter::Speed, 0.0f);
	emitter.setParameter(Parameter::Gravity, 0.0f);
	emitter.setParameter(Parameter::LifeVariation, 0.0f);
	emitter.setParameter(Parameter::Radius, 0.0f);
	ASSERT_NE(InvalidNodeId, _sceneMgr->moveNodeToSceneGraph(emitter, parentId));

	ASSERT_TRUE(_sceneMgr->setSceneScript(R"(
		function init()
			assert(not g_scenegraph.get(0):emitParticles())
			assert(g_scenegraph.getByName("burst"):emitParticles())
		end
	)"));
	_sceneMgr->setSceneScriptEnabled(true);
	_sceneMgr->clearDirty();
	_sceneMgr->update(0.02);
	ASSERT_TRUE(_sceneMgr->sceneScriptError().empty()) << _sceneMgr->sceneScriptError().c_str();
	const core::DynamicArray<particle::Particle> &particles = _sceneMgr->sceneScriptParticles();
	ASSERT_EQ(3u, particles.size());
	EXPECT_VEC_NEAR(math::Vec3f(13.0f, 4.0f, 5.0f), particles.front().position, 0.001f);
	EXPECT_FALSE(_sceneMgr->dirty());
	_sceneMgr->update(0.04);
	EXPECT_EQ(3u, particles.size());
	_sceneMgr->update(0.16);
	EXPECT_TRUE(particles.empty());
}

TEST_F(SceneManagerTest, testAnimationParticleEvents) {
	using Parameter = scenegraph::SceneGraphNodeParticleEmitter::Parameter;
	scenegraph::SceneGraphNodeParticleEmitter emitter;
	emitter.setCount(3.0f);
	emitter.setLife(0.1f);
	emitter.setParameter(Parameter::LifeVariation, 0.0f);
	emitter.setParameter(Parameter::Speed, 0.0f);
	emitter.setParameter(Parameter::Gravity, 0.0f);
	emitter.setParameter(Parameter::Radius, 0.0f);
	const scenegraph::KeyFrameIndex key = emitter.addKeyFrame(6);
	emitter.keyFrame(key).transform().setLocalTranslation(math::Vec3f(3.0f, 4.0f, 5.0f));
	const core::UUID uuid = emitter.uuid();
	ASSERT_NE(InvalidNodeId, _sceneMgr->moveNodeToSceneGraph(emitter, 0));
	ASSERT_TRUE(_sceneMgr->nodeUpdateKeyFrameEvent(uuid, key, true));
	_sceneMgr->setCurrentFrame(0);
	_sceneMgr->updateAnimationEvents(20.0, true);
	EXPECT_TRUE(_sceneMgr->particlePreview().particles().empty());
	_sceneMgr->setCurrentFrame(6);
	_sceneMgr->updateAnimationEvents(20.0, true);
	const core::DynamicArray<particle::Particle> &particles = _sceneMgr->particlePreview().particles();
	ASSERT_EQ(3u, particles.size());
	EXPECT_VEC_NEAR(math::Vec3f(3.0f, 4.0f, 5.0f), particles.front().position, 0.001f);
	_sceneMgr->updateAnimationEvents(20.0, true);
	EXPECT_EQ(3u, particles.size());
	_sceneMgr->setCurrentFrame(10);
	_sceneMgr->updateAnimationEvents(20.0, true);
	EXPECT_TRUE(particles.empty());
	_sceneMgr->setCurrentFrame(6);
	_sceneMgr->updateAnimationEvents(20.0, false);
	EXPECT_EQ(3u, particles.size());
	ASSERT_TRUE(_sceneMgr->nodeSetProperty(uuid, "particle.count", "5"));
	_sceneMgr->updateAnimationEvents(20.0, false);
	EXPECT_EQ(5u, particles.size());
	ASSERT_TRUE(_sceneMgr->nodeUpdateKeyFrameEvent(uuid, key, false));
	_sceneMgr->updateAnimationEvents(20.0, false);
	EXPECT_TRUE(particles.empty());
}

TEST_F(SceneManagerTest, testAnimationAudioEvents) {
	const io::FilePtr wav = _testApp->filesystem()->open("chat-ping.wav");
	const long length = wav->length();
	ASSERT_GT(length, 0);
	const core::SharedPtr<scenegraph::BlobData> blob = core::make_shared<scenegraph::BlobData>((size_t)length);
	ASSERT_EQ(length, wav->read(blob->data(), (int)length));
	scenegraph::SceneGraphNodeData node;
	node.setProperty(scenegraph::PropMimetype, io::format::audio()[0].mimeType());
	node.setBlobData(blob);
	node.keyFrame(node.addKeyFrame(6)).triggerEvent = true;
	ASSERT_NE(InvalidNodeId, _sceneMgr->moveNodeToSceneGraph(node, 0));
	sound::SoundManager &sound = _sceneMgr->soundManager();
	ASSERT_TRUE(sound.startSceneCapture());
	_sceneMgr->setCurrentFrame(0);
	_sceneMgr->updateAnimationEvents(20.0, true);
	_sceneMgr->setCurrentFrame(6);
	_sceneMgr->updateAnimationEvents(20.0, true);
	EXPECT_TRUE(hasSceneAudio(*_testApp, sound));
	sound.stopSceneCapture();
}

TEST_F(SceneManagerTest, testLoadGroupedModelSceneSelectsRoot) {
	scenegraph::SceneGraph scene;
	scenegraph::SceneGraphNode group(scenegraph::SceneGraphNodeType::Group);
	const int groupId = scene.emplace(core::move(group));
	ASSERT_NE(InvalidNodeId, groupId);
	for (int i = 0; i < 2; ++i) {
		scenegraph::SceneGraphNode model(scenegraph::SceneGraphNodeType::Model);
		model.createVolume(voxel::Region(0, 0));
		ASSERT_NE(InvalidNodeId, scene.emplace(core::move(model), groupId));
	}
	ASSERT_TRUE(_sceneMgr->loadSceneGraph(core::move(scene)));
	EXPECT_EQ(_sceneMgr->sceneGraph().root().id(), _sceneMgr->activeNode());
}

TEST_F(SceneManagerTest, testLoadDataOnlySceneGraph) {
	scenegraph::SceneGraph scene;
	scenegraph::SceneGraphNodeData node;
	const core::UUID uuid = node.uuid();
	const uint8_t bytes[] = {42, 0, 17};
	ASSERT_TRUE(node.setBlobData(bytes, sizeof(bytes)));
	ASSERT_NE(InvalidNodeId, scene.emplace(core::move(node)));

	ASSERT_TRUE(_sceneMgr->loadSceneGraph(core::move(scene)));
	const auto *loaded = _sceneMgr->sceneGraph().findNodeByUUID(uuid);
	ASSERT_TRUE(loaded && loaded->isDataNode());
	ASSERT_TRUE(loaded->hasBlobData());
	EXPECT_EQ(sizeof(bytes), loaded->blobData()->size());
	EXPECT_EQ(1u, _sceneMgr->sceneGraph().size());
}

TEST_F(SceneManagerTest, testLoadParticleOnlySceneGraph) {
	scenegraph::SceneGraph scene;
	scenegraph::SceneGraphNodeParticleEmitter emitter;
	emitter.setName("sparks_only");
	emitter.setCount(14.0f);
	const core::UUID emitterUUID = emitter.uuid();
	ASSERT_NE(InvalidNodeId, scene.emplace(core::move(emitter)));

	ASSERT_TRUE(_sceneMgr->loadSceneGraph(core::move(scene)));
	const scenegraph::SceneGraph &loaded = _sceneMgr->sceneGraph();
	EXPECT_EQ(1u, loaded.size(scenegraph::SceneGraphNodeType::ParticleEmitter));
	const scenegraph::SceneGraphNode *loadedNode = loaded.findNodeByUUID(emitterUUID);
	ASSERT_NE(nullptr, loadedNode);
	EXPECT_TRUE(loadedNode->isParticleEmitterNode());
	EXPECT_FLOAT_EQ(14.0f, scenegraph::toParticleEmitterNode(*loadedNode).count());
	EXPECT_EQ(emitterUUID, _sceneMgr->activeNodeUUID());
}

} // namespace voxedit
