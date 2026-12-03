/**
 * @file
 */

#include "app/tests/AbstractTest.h"
#include "io/FormatDescription.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNodeParticleEmitter.h"
#include "scenegraph/SceneGraphUtil.h"

namespace scenegraph {

class SceneGraphNodeParticleEmitterTest : public app::AbstractTest {};

TEST_F(SceneGraphNodeParticleEmitterTest, testTypedGettersAndSetters) {
	SceneGraphNodeParticleEmitter emitter;
	EXPECT_TRUE(emitter.isParticleEmitterNode());
	EXPECT_EQ(math::Vec3f(0.0f, 1.0f, 0.0f), emitter.direction());
	EXPECT_EQ(1, emitter.seed());
	EXPECT_FALSE(emitter.hasSeed());
	EXPECT_FALSE(emitter.hasParameter(SceneGraphNodeParticleEmitter::Parameter::Count));

	emitter.setSprite("sprites/smoke.png");
	emitter.setSeed(42);
	emitter.setDirection(math::Vec3f(1.0f, 0.0f, 0.0f));
	emitter.setCount(15.0f);
	emitter.setLife(2.5f);
	emitter.setShape(4);
	emitter.setLayers(true);
	emitter.setAutoEmit(true);
	emitter.setRate(8.0f);

	EXPECT_EQ("sprites/smoke.png", emitter.sprite());
	EXPECT_TRUE(emitter.hasSeed());
	EXPECT_EQ(42, emitter.seed());
	EXPECT_EQ(math::Vec3f(1.0f, 0.0f, 0.0f), emitter.direction());
	EXPECT_TRUE(emitter.hasParameter(SceneGraphNodeParticleEmitter::Parameter::Count));
	EXPECT_FLOAT_EQ(15.0f, emitter.count());
	EXPECT_FLOAT_EQ(2.5f, emitter.life());
	EXPECT_EQ(4, emitter.shape());
	EXPECT_TRUE(emitter.layers());
	EXPECT_TRUE(emitter.autoEmit());
	EXPECT_FLOAT_EQ(8.0f, emitter.rate());
}

TEST_F(SceneGraphNodeParticleEmitterTest, testSettingsAccessorsAndPresets) {
	using Emitter = SceneGraphNodeParticleEmitter;
	using Param = Emitter::Parameter;

	Emitter::Settings settings;
	settings.setValue(Param::Count, 12.0f);
	settings.setColor(Param::Red, math::Vec4f(0.25f, 0.5f, 0.75f, 0.9f));
	EXPECT_FLOAT_EQ(12.0f, settings.value(Param::Count));
	EXPECT_EQ(math::Vec4f(0.25f, 0.5f, 0.75f, 0.9f), settings.color(Param::Red));
	EXPECT_FLOAT_EQ(0.0f, settings.value(Param::Max));
	EXPECT_EQ(math::Vec4f(0.0f), settings.color(Param::Max));

	const core::DynamicArray<core::String> builtins = Emitter::builtinPresets();
	EXPECT_FALSE(builtins.empty());
	Emitter::Settings explosion;
	EXPECT_TRUE(Emitter::builtinPresetSettings("explosion", explosion));
	EXPECT_FALSE(Emitter::builtinPresetSettings("does_not_exist", explosion));

	Emitter emitter;
	emitter.applySettings(settings);
	emitter.setCount(33.0f);
	const Emitter::Settings resolved = emitter.settings();
	EXPECT_FLOAT_EQ(33.0f, resolved.value(Param::Count));
	EXPECT_EQ(math::Vec4f(0.25f, 0.5f, 0.75f, 0.9f), resolved.color(Param::Red));
}

TEST_F(SceneGraphNodeParticleEmitterTest, testBlobDataAndCopy) {
	SceneGraph scene;
	SceneGraphNodeParticleEmitter emitter;
	emitter.setSprite("smoke.png");
	EXPECT_FALSE(emitter.hasBlobData());

	const uint8_t bytes[] = {0, 1, 255, 42};
	EXPECT_FALSE(emitter.setBlobData(nullptr, sizeof(bytes)));
	EXPECT_FALSE(emitter.setBlobData(bytes, SceneGraphNode::MaxBlobBytes + 1));
	ASSERT_TRUE(emitter.setBlobData(bytes, sizeof(bytes)));
	ASSERT_TRUE(emitter.hasBlobData());
	ASSERT_NE(nullptr, emitter.blobData().get());
	EXPECT_EQ(sizeof(bytes), emitter.blobData()->size());
	EXPECT_EQ(0, core_memcmp(bytes, emitter.blobData()->data(), sizeof(bytes)));

	const int id = scene.emplace(core::move(emitter));
	ASSERT_NE(InvalidNodeId, id);
	EXPECT_TRUE(scene.node(id).hasBlobData());

	SceneGraph copy;
	copySceneGraph(copy, scene);
	const SceneGraphNode *copied = copy.findNodeByUUID(scene.node(id).uuid());
	ASSERT_EQ(nullptr, copied);
	SceneGraph::iterator it = copy.begin(SceneGraphNodeType::ParticleEmitter);
	ASSERT_TRUE(it != copy.end());
	ASSERT_TRUE((*it).hasBlobData());
	EXPECT_EQ(sizeof(bytes), (*it).blobData()->size());
	EXPECT_EQ(0, core_memcmp(bytes, (*it).blobData()->data(), sizeof(bytes)));

	scene.node(id).clearBlobData();
	EXPECT_FALSE(scene.node(id).hasBlobData());
}

TEST_F(SceneGraphNodeParticleEmitterTest, testSpriteReferencesFollowSceneCopies) {
	SceneGraph source;
	SceneGraphNode data(SceneGraphNodeType::Data);
	data.setName("sprite");
	data.setProperty("mimetype", io::format::png().mimeType());
	ASSERT_TRUE(data.setBlobData("abc", 3));
	const int dataId = source.emplace(core::move(data));
	ASSERT_NE(InvalidNodeId, dataId);
	const core::UUID dataUUID = source.uuid(dataId);
	SceneGraphNodeParticleEmitter emitter;
	emitter.setName("emitter");
	emitter.setSpriteUUID(dataUUID);
	const int emitterId = source.emplace(core::move(emitter));
	ASSERT_NE(InvalidNodeId, emitterId);

	const int duplicate = copyNodeToSceneGraph(source, source.node(emitterId), 0);
	ASSERT_NE(InvalidNodeId, duplicate);
	EXPECT_EQ(dataUUID, toParticleEmitterNode(source.node(duplicate)).spriteUUID());
	SceneGraph copy;
	copySceneGraph(copy, source);
	const auto *copied = copy.findNodeByName("emitter");
	ASSERT_NE(nullptr, copied);
	EXPECT_NE(dataUUID, toParticleEmitterNode(*copied).spriteUUID());
	EXPECT_EQ(copy.findNodeByName("sprite"), toParticleEmitterNode(*copied).spriteSource(copy));

	SceneGraph imported;
	SceneGraphNode other(SceneGraphNodeType::Data, dataUUID);
	other.setName("existing node");
	ASSERT_NE(InvalidNodeId, imported.emplace(core::move(other)));
	addSceneGraphNodes(imported, source, 0, [&](int id) {
		const auto &node = imported.node(id);
		if (node.isParticleEmitterNode()) {
			EXPECT_EQ(imported.findNodeByName("sprite"), toParticleEmitterNode(node).spriteSource(imported));
		}
	});
}

} // namespace scenegraph
