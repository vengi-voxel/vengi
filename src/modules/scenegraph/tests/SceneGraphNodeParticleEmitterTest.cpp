/**
 * @file
 */

#include "app/tests/AbstractTest.h"
#include "io/FormatDescription.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNodeData.h"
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

	const core::UUID spriteUUID = core::UUID::generate();
	emitter.setSpriteUUID(spriteUUID);
	emitter.setSeed(42);
	emitter.setDirection(math::Vec3f(1.0f, 0.0f, 0.0f));
	emitter.setCount(15.0f);
	emitter.setLife(2.5f);
	emitter.setShape(4);
	emitter.setLayers(true);
	emitter.setAutoEmit(true);
	emitter.setRate(8.0f);

	EXPECT_EQ(spriteUUID, emitter.spriteUUID());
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

TEST_F(SceneGraphNodeParticleEmitterTest, testSpriteReferencesFollowSceneCopies) {
	SceneGraph source;
	SceneGraphNodeData data;
	data.setName("sprite");
	data.setProperty(scenegraph::PropMimetype, io::format::png().mimeType());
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
	const SceneGraphNodeData *copiedSprite = toParticleEmitterNode(*copied).spriteSource(copy);
	ASSERT_NE(nullptr, copiedSprite);
	EXPECT_EQ(copy.findNodeByName("sprite"), copiedSprite);
	EXPECT_EQ(source.node(dataUUID).blobData().get(), copiedSprite->blobData().get());

	SceneGraph imported;
	SceneGraphNodeData other(dataUUID);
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
