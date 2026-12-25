/**
 * @file
 */

#include "app/tests/AbstractTest.h"
#include "io/FormatDescription.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNodeData.h"
#include "scenegraph/SceneGraphUtil.h"

namespace scenegraph {

class SceneGraphNodeDataTest : public app::AbstractTest {};

TEST_F(SceneGraphNodeDataTest, testTypedAccessAndModuleRole) {
	SceneGraph graph;
	EXPECT_EQ(nullptr, toDataNode(&graph.root()));
	const core::UUID uuid = core::UUID::generate();
	SceneGraphNodeData data(uuid);
	ASSERT_TRUE(data.isDataNode());
	data.setName("rules");
	data.setProperty(PropMimetype, io::format::lua()->mimeType());
	data.setProperty(PropRole, "scene-module");
	EXPECT_FALSE(data.isSceneScriptModule());
	ASSERT_TRUE(data.setBlobData("return 1", 8));
	ASSERT_NE(InvalidNodeId, graph.emplace(core::move(data), 0));
	const SceneGraphNodeData *module = graph.rootDataNode("rules");
	ASSERT_NE(nullptr, module);
	EXPECT_EQ(uuid, module->uuid());
	EXPECT_EQ(module, toDataNode(graph.findNodeByUUID(uuid)));
	EXPECT_TRUE(module->isSceneScriptModule());
	EXPECT_FALSE(module->isSceneScript());
	EXPECT_EQ(nullptr, module->imageDataFormat());
	SceneGraphNodeData &stored = toDataNode(graph.node(uuid));
	stored.setName("other");
	EXPECT_EQ(nullptr, graph.rootDataNode("rules"));
	EXPECT_EQ(module, graph.rootDataNode("other"));
	stored.setName("rules");
	SceneGraphNodeData duplicate;
	duplicate.setName("rules");
	const int second = graph.emplace(core::move(duplicate));
	bool ambiguous = false;
	EXPECT_EQ(nullptr, graph.rootDataNode("rules", &ambiguous));
	EXPECT_TRUE(ambiguous);
	ASSERT_TRUE(graph.removeNode(second, false));
	EXPECT_EQ(module, graph.rootDataNode("rules", &ambiguous));
	EXPECT_FALSE(ambiguous);
	EXPECT_FALSE(stored.setBlobData(nullptr, 1));
	EXPECT_FALSE(stored.setBlobData("x", SceneGraphNodeData::MaxBlobBytes + 1));
	EXPECT_TRUE(stored.isSceneScriptModule());
	SceneGraphNode point(SceneGraphNodeType::Point);
	copyNode(stored, point, false);
	EXPECT_FALSE(point.hasBlobData());
	stored.clearBlobData();
	EXPECT_FALSE(stored.isSceneScriptModule());
}

TEST_F(SceneGraphNodeDataTest, testAudioProperties) {
	SceneGraphNodeData data;
	data.setProperty(PropMimetype, io::format::audio()->mimeType());
	EXPECT_EQ(io::format::audio(), data.audioDataFormat());
	EXPECT_FALSE(data.isLuaDataNode());
	data.setProperty(PropAudioRange, "-2");
	data.setProperty(PropAudioVolume, "0.5x");
	data.setProperty(PropAudioPitch, "9");
	data.setProperty(PropAudioLoop, "true");
	EXPECT_FLOAT_EQ(0.0f, data.audioRange());
	EXPECT_FLOAT_EQ(1.0f, data.audioVolume());
	EXPECT_FLOAT_EQ(8.0f, data.audioPitch());
	EXPECT_TRUE(data.audioLoop());
}

} // namespace scenegraph
