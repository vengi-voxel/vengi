/**
 * @file
 */

#include "sceneruntime/AmbientSounds.h"
#include "sceneruntime/SceneRuntime.h"
#include "app/App.h"
#include "app/tests/AbstractTest.h"
#include "core/MD5.h"
#include "core/StringUtil.h"
#include "http/Client.h"
#include "io/BufferedReadWriteStream.h"
#include "io/FormatDescription.h"
#include "io/ScopedTempFile.h"
#include "json/JSON.h"
#include "math/QuatOps.h"
#include "network/MessageChannel.h"
#include "network/MessageTransport.h"
#include "network/Network.h"
#include "palette/Palette.h"
#include "scenegraph/SceneGraph.h"
#include "sceneruntime/SceneGraphLUA.h"
#include "scenegraph/SceneGraphNode.h"
#include "scenegraph/SceneGraphNodeData.h"
#include "sceneruntime/SceneScriptInput.h"
#include "util/VarUtil.h"
#include "voxel/RawVolume.h"
#include "voxel/Voxel.h"
#include <SDL3/SDL_keycode.h>
#include <SDL3/SDL_mouse.h>

namespace scenegraph {

class SceneGraphScriptTest : public app::AbstractTest {
protected:
	int addModelNode(SceneGraph &sceneGraph, const char *name = "model") {
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.setName(name);
		node.createVolume(voxel::Region(0, 0, 0, 3, 3, 3));
		palette::Palette pal;
		pal.setSize(8);
		pal.setColor(1, color::RGBA(255, 0, 0, 255));
		pal.setColor(2, color::RGBA(0, 255, 0, 255));
		pal.setColor(3, color::RGBA(0, 0, 255, 255));
		pal.setColor(4, color::RGBA(255, 255, 0, 255));
		node.setPalette(pal);
		return sceneGraph.emplace(core::move(node));
	}
	int addData(SceneGraph &graph, const char *name, const core::String &mime, const core::String &bytes,
				const char *role) {
		SceneGraphNodeData node;
		node.setName(name);
		node.setProperty(scenegraph::PropMimetype, mime);
		node.setProperty(scenegraph::PropRole, role);
		if (!node.setBlobData(bytes.c_str(), bytes.size())) {
			return InvalidNodeId;
		}
		return graph.emplace(core::move(node));
	}
};

TEST_F(SceneGraphScriptTest, testSceneStateSurvivesSceneRestart) {
	const core::String source = "-- " + core::UUID::generate().str() + R"(
		function tick()
			local root = g_scenegraph.get(0)
			local state = g_scenegraph.loadState()
			if state == nil then
				assert(g_scenegraph.setSetting("volume", 42))
				assert(g_scenegraph.setSetting("name", "a/b"))
				assert(g_scenegraph.setSetting("volume", 17))
				assert(g_scenegraph.saveState("round\0save"))
				root:setProperty("test_state", "written")
			else
				assert(g_scenegraph.getSetting("name") == "a/b")
				assert(g_scenegraph.getSetting("volume") == "17")
				assert(g_scenegraph.getSetting("other") == nil)
				assert(state == "round\0save")
				root:setProperty("test_state", "read")
			end
		end
	)";
	const core::String signature = core::md5sum((const uint8_t *)source.c_str(), (uint32_t)source.size());
	const core::String key = core::md5sum((const uint8_t *)signature.c_str(), (uint32_t)signature.size());
	const io::ScopedTempFile cleanup(io::filesystem()->homeWritePath("scene-state/" + key + ".dat"));
	ASSERT_TRUE(cleanup.valid());
	const io::ScopedTempFile settings(cleanup.path() + ".settings");
	ASSERT_TRUE(settings.valid());

	const core::String location = "/games/" + core::UUID::generate().str() + ".vengi";
	const core::String stableKey = core::md5sum((const uint8_t *)location.c_str(), (uint32_t)location.size());
	const io::ScopedTempFile state(io::filesystem()->homeWritePath("scene-state/" + stableKey + ".dat"));
	const io::ScopedTempFile preferences(state.path() + ".settings");
	ASSERT_TRUE(state.valid() && preferences.valid());
	for (int version = 0; version < 4; ++version) {
		SceneGraph graph;
		SceneRuntime runtime;
		ASSERT_TRUE(graph.setScript(version == 3 ? source + "\n-- update" : source));
		if (version == 3) {
			ASSERT_NE(InvalidNodeId, addData(graph, "logic", io::format::lua()->mimeType(), "return {}", "scene-module"));
		}
		runtime.setScriptEnabled(graph, true, version < 2 ? core::String() : location);
		ASSERT_TRUE(runtime.tick(graph, 0.016)) << runtime.error().c_str();
		EXPECT_EQ(version == 0 ? "written" : "read", graph.root().property("test_state")) << version;
	}
	SceneGraph graph;
	SceneRuntime runtime;
	ASSERT_TRUE(graph.setScript(R"(
		function tick()
			assert(not g_scenegraph.loadState() and not g_scenegraph.getSetting("volume"))
		end
	)"));
	runtime.setScriptEnabled(graph, true, location + ".other");
	ASSERT_TRUE(runtime.tick(graph, 0.016)) << runtime.error().c_str();
}

TEST_F(SceneGraphScriptTest, testAmbientSoundFollowsSourceAndListener) {
	SceneGraph graph;
	const int source = addModelNode(graph);
	const int id = addData(graph, "clip", "audio/wav", "sound", "ambient");
	ASSERT_NE(InvalidNodeId, id);
	SceneGraphNodeData &audio = toDataNode(graph.node(id));
	audio.setProperty(PropAudioRange, "20");
	audio.setProperty(PropAudioVolume, "0.8");
	audio.setProperty(PropAudioSource, graph.node(source).uuid().str());
	graph.node(source).setTranslation(math::Vec3f(10, 0, 0));
	graph.updateTransforms();
	EXPECT_FLOAT_EQ(0.8f, AmbientSounds::volumeAt(graph, audio, 0, math::Vec3f(10, 0, 0)));
	EXPECT_FLOAT_EQ(0.4f, AmbientSounds::volumeAt(graph, audio, 0, math::Vec3f(0)));
	audio.setProperty(PropAudioFalloff, "quadratic");
	EXPECT_FLOAT_EQ(0.2f, AmbientSounds::volumeAt(graph, audio, 0, math::Vec3f(0)));
	graph.node(source).setTranslation(math::Vec3f(35, 0, 0));
	graph.updateTransforms();
	EXPECT_FLOAT_EQ(0.0f, AmbientSounds::volumeAt(graph, audio, 0, math::Vec3f(0)));
	audio.setProperty(PropAudioRange, "0");
	EXPECT_FLOAT_EQ(0.8f, AmbientSounds::volumeAt(graph, audio, 0, math::Vec3f(0)));
	audio.setProperty(PropAudioSource, core::UUID::generate().str());
	EXPECT_FLOAT_EQ(0.0f, AmbientSounds::volumeAt(graph, audio, 0, math::Vec3f(0)));
}

TEST_F(SceneGraphScriptTest, testAmbientChannelSelectsLoudestSource) {
	SceneGraph graph;
	const int left = addData(graph, "left", "audio/wav", "clip", "ambient");
	const int right = addData(graph, "right", "audio/wav", "clip", "ambient");
	const int bird = addData(graph, "bird", "audio/wav", "clip", "ambient");
	graph.node(left).setProperty(PropAudioChannel, "engine");
	graph.node(right).setProperty(PropAudioChannel, "engine");
	graph.node(right).setTranslation(math::Vec3f(10, 0, 0));
	graph.node(bird).setProperty(PropAudioChannel, "birds");
	graph.updateTransforms();
	const auto selected = [&](float x) {
		const AmbientSounds::Sources sources = AmbientSounds::selectSources(graph, 0, math::Vec3f(x, 0, 0));
		EXPECT_EQ(2u, sources.size());
		for (const AmbientSounds::Source &source : sources) {
			if (source.node->id() != bird) {
				return source.node->id();
			}
		}
		return InvalidNodeId;
	};
	EXPECT_EQ(left, selected(1.0f));
	EXPECT_EQ(right, selected(9.0f));
	graph.node(right).setProperty(PropAudioVolume, "0.1");
	EXPECT_EQ(left, selected(9.0f));
	graph.node(left).setProperty(PropAudioChannel, "");
	graph.node(right).setProperty(PropAudioChannel, "");
	EXPECT_EQ(3u, AmbientSounds::selectSources(graph, 0, math::Vec3f(0)).size());
	EXPECT_TRUE(AmbientSounds::selectSources(graph, 0, math::Vec3f(100)).empty());
}

TEST_F(SceneGraphScriptTest, testNodeMetric) {
	SceneGraph graph;
	SceneRuntime runtime;
	ASSERT_TRUE(graph.setScript(R"(
		function tick()
			local node = g_scenegraph.get(0)
			assert(node:metricGauge("distance", 42))
			assert(node:metricCount("visits"))
			assert(node:metricCount("items", -2))
		end
	)"));
	runtime.setScriptEnabled(graph, true);
	ASSERT_TRUE(runtime.tick(graph, 0.016)) << runtime.error().c_str();
	ASSERT_EQ(3u, runtime.events().size());
	EXPECT_EQ(SceneScriptEvent::Type::MetricGauge, runtime.events()[0].type);
	EXPECT_EQ(0, runtime.events()[0].nodeId);
	EXPECT_EQ(42, runtime.events()[0].value);
	EXPECT_EQ("distance", runtime.events()[0].key);
	EXPECT_EQ(SceneScriptEvent::Type::MetricCount, runtime.events()[1].type);
	EXPECT_EQ("visits", runtime.events()[1].key);
	EXPECT_EQ(1, runtime.events()[1].value);
	EXPECT_EQ(SceneScriptEvent::Type::MetricCount, runtime.events()[2].type);
	EXPECT_EQ("items", runtime.events()[2].key);
	EXPECT_EQ(-2, runtime.events()[2].value);
	for (const char *script : {"function tick() g_scenegraph.get(0):metricGauge('distance', -1) end",
							   "function tick() g_scenegraph.get(0):metricCount('visits', 2147483648) end",
							   "function tick() g_scenegraph.get(0):metricCount('invalid key') end"}) {
		ASSERT_TRUE(graph.setScript(script));
		runtime.setScriptEnabled(graph, true);
		EXPECT_FALSE(runtime.tick(graph, 0.016)) << script;
		EXPECT_TRUE(runtime.events().empty());
	}
}

TEST_F(SceneGraphScriptTest, testAnimationEvents) {
	SceneGraph graph;
	SceneGraphNode emitter(SceneGraphNodeType::ParticleEmitter);
	emitter.keyFrame(emitter.addKeyFrame(2)).triggerEvent = true;
	emitter.keyFrame(emitter.addKeyFrame(6)).triggerEvent = true;
	const int emitterId = graph.emplace(core::move(emitter));
	const int audioId = addData(graph, "sound", "audio/wav", "sound", "");
	ASSERT_NE(InvalidNodeId, audioId);
	SceneGraphNode &audio = graph.node(audioId);
	audio.keyFrame(audio.addKeyFrame(4)).triggerEvent = true;
	SceneRuntime runtime;
	runtime.tick(graph, 0.016, 0.0, 0);
	EXPECT_TRUE(runtime.events().empty());
	runtime.tick(graph, 0.016, 0.016, 6);
	const SceneScriptEvents &events = runtime.events();
	ASSERT_EQ(3u, events.size());
	EXPECT_EQ(emitterId, events[0].nodeId);
	EXPECT_EQ(2, events[0].frame);
	EXPECT_EQ(audioId, events[1].nodeId);
	EXPECT_EQ(SceneScriptEvent::Type::PlaySound, events[1].type);
	EXPECT_EQ(4, events[1].frame);
	EXPECT_EQ(6, events[2].frame);
	runtime.tick(graph, 0.016, 0.032, 6);
	EXPECT_TRUE(runtime.events().empty());
	runtime.tick(graph, 0.016, 0.048, 0);
	runtime.tick(graph, 0.016, 0.064, 2);
	ASSERT_EQ(1u, runtime.events().size());
	EXPECT_EQ(2, runtime.events().front().frame);
}

TEST_F(SceneGraphScriptTest, testSceneScriptApiDocumentation) {
	io::BufferedReadWriteStream stream;
	ASSERT_TRUE(sceneScriptApiJsonToStream(stream));
	ASSERT_EQ(0, stream.seek(0));
	core::String contents;
	ASSERT_TRUE(stream.readString((int)stream.size(), contents));
	const json::Json api = json::Json::parse(contents.c_str());
	ASSERT_TRUE(api.isValid());
	EXPECT_GT(api.get("scene-script-ui").get("methods").size(), 0);
	bool localPosition = false;
	for (const json::Json &method : api.get("scene-script-node").get("methods")) {
		if (method.strVal("name", "") == "localPosition") {
			EXPECT_EQ("g_vec3", method.get("returns").get((int)0).strVal("type", ""));
			localPosition = true;
		}
	}
	EXPECT_TRUE(localPosition);
	EXPECT_FALSE(api.get("g_scenegraph").isValid());
}

TEST_F(SceneGraphScriptTest, testScriptLocalScale) {
	SceneGraph graph;
	const int id = addModelNode(graph);
	SceneRuntime runtime;
	ASSERT_TRUE(graph.setScript(R"(
		function tick()
			local node = g_scenegraph.get(g_scenegraph.modelIds()[1])
			node:setLocalScale(0.125, 3, 0.125)
			local scale = node:localScale()
			assert(scale.x == 0.125 and scale.y == 3 and scale.z == 0.125)
		end
	)"));
	runtime.setScriptEnabled(graph, true);
	ASSERT_TRUE(runtime.tick(graph, 0.016, 0.016, 4)) << runtime.error().c_str();
	EXPECT_EQ(math::Vec3f(1.0f), graph.transformForFrame(graph.node(id), 0).worldScale());
	EXPECT_EQ(math::Vec3f(0.125f, 3.0f, 0.125f), graph.transformForFrame(graph.node(id), 4).worldScale());
	SceneScriptNodeChanges changes;
	ASSERT_TRUE(runtime.changes().get(id, changes));
	EXPECT_TRUE(changes.transform);
	ASSERT_TRUE(runtime.tick(graph, 0.016, 0.032, 4));
	EXPECT_TRUE(runtime.changes().empty());
}

TEST_F(SceneGraphScriptTest, testScriptRejectsInvalidScale) {
	for (const char *scale : {"0", "-1", "1/0", "0/0"}) {
		SceneGraph graph;
		const int id = addModelNode(graph);
		SceneRuntime runtime;
		ASSERT_TRUE(graph.setScript(core::String::format(
			"function tick() g_scenegraph.get(%d):setLocalScale(1, %s, 1) end", id, scale)));
		runtime.setScriptEnabled(graph, true);
		EXPECT_FALSE(runtime.tick(graph, 0.016)) << scale;
		EXPECT_TRUE(runtime.changes().empty());
	}
}

TEST_F(SceneGraphScriptTest, testPlaySessionRejectsInvalidArguments) {
	for (const char *arguments : {"'0', 'text'", "0, 123", "-2, 'text'", "1.5, 'text'"}) {
		SceneGraph graph;
		SceneRuntime runtime;
		ASSERT_TRUE(graph.setScript(core::String::format("function tick() g_net.send(%s) end", arguments)));
		runtime.setScriptEnabled(graph, true);
		EXPECT_FALSE(runtime.tick(graph, 0.016)) << arguments;
		EXPECT_FALSE(runtime.error().empty());
	}
}

TEST_F(SceneGraphScriptTest, testPlaySessionMessages) {
	scenegraph::SceneRuntime runtime;
	class Channel final : public network::MessageChannel {
	public:
		bool pending = true;
		int updates = 0;
		bool batching = false;
		void setBatching(bool enabled) override {
			EXPECT_NE(batching, enabled);
			batching = enabled;
		}
		core::String reply;
		void update() override {
			++updates;
		}
		Mode mode() const override {
			return Mode::Host;
		}
		int localPeer() const override {
			return 0;
		}
		bool send(int peer, const core::String &payload) override {
			EXPECT_TRUE(batching);
			EXPECT_EQ(4, peer);
			reply = payload;
			return true;
		}
		bool receive(network::MessageEvent &event) override {
			if (!pending) {
				return false;
			}
			pending = false;
			event = {network::MessageEventType::Message, 4, "test"};
			return true;
		}
	};
	auto channel = core::make_shared<Channel>();
	SceneGraph graph;
	ASSERT_TRUE(graph.setScript(R"(
		function tick()
			local mode, localPeer, state = g_net.status()
			assert(g_net.HOST == 0 and g_net.BROADCAST == -1)
			if mode == "offline" then
				assert(localPeer == -1 and g_net.receive() == nil)
				assert(state == "offline" and select("#", g_net.receive()) == 1)
				local ok, reason = g_net.send(g_net.HOST, "offline")
				assert(not ok and reason == "offline")
				return
			end
			assert(mode == "host" and localPeer == 0)
			local event, sender, payload = g_net.receive()
			assert(event == "message" and sender == 4 and payload == "test")
			local ok, reason = g_net.send(sender, "a" .. string.char(0) .. "b")
			assert(not ok and reason == "invalid_payload")
			assert(select(2, g_net.send(sender, "")) == "invalid_payload")
			assert(g_net.send(sender, payload))
			assert(g_net.receive() == nil)
		end
	)"));
	runtime.setScriptEnabled(graph, true);
	ASSERT_TRUE(runtime.tick(graph, 0.016)) << runtime.error().c_str();
	runtime.setChannel(channel);
	ASSERT_TRUE(runtime.tick(graph, 0.016)) << runtime.error().c_str();
	EXPECT_FALSE(channel->batching);
	EXPECT_EQ("test", channel->reply);
	EXPECT_EQ(1, channel->updates);
	runtime.setScriptEnabled(graph, false);
	graph.physics().setEnabled(true);
	ASSERT_TRUE(runtime.tick(graph, 4.0 / 60.0));
	runtime.setChannel(nullptr);
	ASSERT_TRUE(runtime.tick(graph, 0.016));
	EXPECT_EQ(2, channel->updates);
}

TEST_F(SceneGraphScriptTest, testPlaySessionLoopback) {
	if (!network::isNetworkSupported()) {
		GTEST_SKIP() << "Native TCP is unavailable";
	}
	auto host = core::make_shared<network::MessageTransport>();
	auto client = core::make_shared<network::MessageTransport>();
	SceneRuntime serverRuntime(host);
	SceneRuntime clientRuntime(client);
	ASSERT_TRUE(host->host(0));
	ASSERT_TRUE(client->connect("127.0.0.1", host->port()));

	SceneGraph serverScene, clientScene;
	ASSERT_TRUE(serverScene.setScript(R"(
		function tick()
			local mode, id, state = g_net.status()
			assert(mode == "host" and id == 0 and state == "listening")
			local event, peer, data = g_net.receive()
			if event == "message" then
				assert(data == "ping")
				assert(g_net.send(peer, "pong"))
			end
		end
	)"));
	ASSERT_TRUE(clientScene.setScript(R"(
		function tick()
			local event, peer, data = g_net.receive()
			if event == "connected" then
				local mode, id, state = g_net.status()
				assert(mode == "client" and id > 0 and peer == g_net.HOST and state == "connected")
				assert(g_net.send(0, "ping"))
			elseif event == "message" then
				assert(peer == 0 and data == "pong")
				g_scenegraph.get(0):setProperty("reply", data)
			end
		end
	)"));
	serverRuntime.setScriptEnabled(serverScene, true);
	clientRuntime.setScriptEnabled(clientScene, true);
	for (int i = 0; i < 2000; ++i) {
		if (clientScene.root().property("reply") == "pong") {
			return;
		}
		ASSERT_TRUE(serverRuntime.tick(serverScene, 0.016, 0.0, 0)) << serverRuntime.error().c_str();
		ASSERT_TRUE(clientRuntime.tick(clientScene, 0.016, 0.0, 0)) << clientRuntime.error().c_str();
		wait(1);
	}
	FAIL() << "Timed out waiting for the Lua round trip";
}

TEST_F(SceneGraphScriptTest, testSetGetAndClearScript) {
	SceneGraph sceneGraph;
	EXPECT_FALSE(sceneGraph.hasScript());
	EXPECT_TRUE(sceneGraph.script().empty());

	const core::String src = "function tick(dt, now, frame)\nend\n";
	ASSERT_TRUE(sceneGraph.setScript(src));
	EXPECT_TRUE(sceneGraph.hasScript());
	EXPECT_EQ(src, sceneGraph.script());
	ASSERT_NE(nullptr, sceneGraph.scriptNode());
	EXPECT_TRUE(sceneGraph.scriptNode()->isDataNode());
	EXPECT_EQ(io::format::lua()->mimeType(), sceneGraph.scriptNode()->property(scenegraph::PropMimetype));
	EXPECT_FALSE(sceneGraph.root().hasBlobData());

	sceneGraph.clearScript();
	EXPECT_FALSE(sceneGraph.hasScript());
	EXPECT_TRUE(sceneGraph.script().empty());
}

TEST_F(SceneGraphScriptTest, testColorBounds) {
	scenegraph::SceneRuntime runtime;
	SceneGraph graph;
	addModelNode(graph);
	ASSERT_TRUE(graph.setScript("function tick() g_scenegraph.get():palette():setColor(256,0,0,0) end"));
	runtime.setScriptEnabled(graph, true);
	EXPECT_FALSE(runtime.tick(graph, 0.016, 0.016, 0));
	EXPECT_TRUE(runtime.error().contains("out of range"));
}

TEST_F(SceneGraphScriptTest, testTickPaletteColorCycling) {
	scenegraph::SceneRuntime runtime;
	SceneGraph sceneGraph;
	const int nodeId = addModelNode(sceneGraph);
	ASSERT_NE(InvalidNodeId, nodeId);

	const core::String script = R"(
		local step = 0
		function init()
			step = 0
		end
		function tick(dt, now, frame)
			step = step + 1
			local node = g_scenegraph.get(g_scenegraph.modelIds()[1])
			local pal = node:palette()
			local r0, g0, b0, a0 = pal:rgba(1)
			for i = 1, 3 do
				local r, g, b, a = pal:rgba(i + 1)
				pal:setColor(i, r, g, b, a)
			end
			pal:setColor(4, r0, g0, b0, a0)
		end
	)";
	ASSERT_TRUE(sceneGraph.setScript(script));
	runtime.setScriptEnabled(sceneGraph, true);

	ASSERT_TRUE(runtime.tick(sceneGraph, 0.016, 0.016, 0));
	EXPECT_TRUE(runtime.error().empty());
	const palette::Palette &pal1 = sceneGraph.node(nodeId).palette();
	EXPECT_EQ(color::RGBA(0, 255, 0, 255), pal1.color(1));
	EXPECT_EQ(color::RGBA(0, 0, 255, 255), pal1.color(2));
	EXPECT_EQ(color::RGBA(255, 255, 0, 255), pal1.color(3));
	EXPECT_EQ(color::RGBA(255, 0, 0, 255), pal1.color(4));

	ASSERT_TRUE(runtime.tick(sceneGraph, 0.016, 0.032, 1));
	EXPECT_EQ(color::RGBA(0, 0, 255, 255), pal1.color(1));
	EXPECT_EQ(color::RGBA(255, 255, 0, 255), pal1.color(2));
	EXPECT_EQ(color::RGBA(255, 0, 0, 255), pal1.color(3));
	EXPECT_EQ(color::RGBA(0, 255, 0, 255), pal1.color(4));
}

TEST_F(SceneGraphScriptTest, testTickModifiesVolumeAndReportsDirtyRegions) {
	scenegraph::SceneRuntime runtime;
	SceneGraph sceneGraph;
	const int nodeId = addModelNode(sceneGraph);
	ASSERT_NE(InvalidNodeId, nodeId);

	const core::String script = R"(
		function tick(dt, now, frame)
			local node = g_scenegraph.get(g_scenegraph.modelIds()[1])
			local vol = node:volume()
			assert(vol:setVoxel(1, 2, 1, 3) == (frame == 0))
			assert(not vol:setVoxel(1, 2, 1, 3))
		end
	)";
	ASSERT_TRUE(sceneGraph.setScript(script));
	runtime.setScriptEnabled(sceneGraph, true);
	ASSERT_TRUE(runtime.tick(sceneGraph, 0.016, 0.016, 0));

	EXPECT_EQ(3u, sceneGraph.node(nodeId).volume()->voxel(1, 2, 1).getColor());
	SceneScriptNodeChanges changes;
	ASSERT_TRUE(runtime.changes().get(nodeId, changes));
	EXPECT_EQ(voxel::Region(1, 2, 1, 1, 2, 1), changes.volume);
	ASSERT_TRUE(runtime.tick(sceneGraph, 0.016, 0.032, 1));
	EXPECT_TRUE(runtime.changes().empty());
}

TEST_F(SceneGraphScriptTest, testDistantVoxelWritesPreserveSeparateTiles) {
	SceneRuntime runtime;
	SceneGraph graph;
	SceneGraphNode node(SceneGraphNodeType::Model);
	node.createVolume(voxel::Region(-17, 0, 0, 17, 1, 1));
	const int id = graph.emplace(core::move(node));
	ASSERT_TRUE(graph.setScript(R"(
		function tick(dt, now, frame)
			local v = g_scenegraph.get(g_scenegraph.modelIds()[1]):volume()
			assert(v:setVoxel(-17, 0, 0, 1))
			assert(v:setVoxel(-10, 0, 0, 1))
			assert(v:setVoxel(17, 0, 0, 1))
			assert(v:setVoxel(-15, 0, 0, 1))
		end
	)"));
	runtime.setScriptEnabled(graph, true);
	ASSERT_TRUE(runtime.tick(graph, 0.016, 0.016, 0));
	SceneScriptNodeChanges changes;
	ASSERT_TRUE(runtime.changes().get(id, changes));
	EXPECT_EQ(voxel::Region(-17, 0, 0, 17, 0, 0), changes.volume);
	ASSERT_EQ(2u, changes.editedTiles.size());
	EXPECT_EQ(math::Vec3i(-17, 0, 0), changes.editedTiles[0]);
	EXPECT_EQ(math::Vec3i(15, 0, 0), changes.editedTiles[1]);
}

TEST_F(SceneGraphScriptTest, testTickDisabledDoesNotRun) {
	scenegraph::SceneRuntime runtime;
	SceneGraph sceneGraph;
	const int nodeId = addModelNode(sceneGraph);
	ASSERT_NE(InvalidNodeId, nodeId);

	const core::String script = R"(
		function tick(dt, now, frame)
			local node = g_scenegraph.get(g_scenegraph.modelIds()[1])
			assert(node:palette():setColor(1, 10, 20, 30, 255))
			assert(not node:palette():setColor(1, 10, 20, 30))
		end
	)";
	ASSERT_TRUE(sceneGraph.setScript(script));
	EXPECT_FALSE(runtime.scriptEnabled(sceneGraph));
	EXPECT_FALSE(runtime.tick(sceneGraph, 0.016, 0.016, 0));
	EXPECT_EQ(color::RGBA(255, 0, 0, 255), sceneGraph.node(nodeId).palette().color(1));

	runtime.setScriptEnabled(sceneGraph, true);
	ASSERT_TRUE(runtime.tick(sceneGraph, 0.016, 0.032, 1));
	EXPECT_EQ(color::RGBA(10, 20, 30, 255), sceneGraph.node(nodeId).palette().color(1));
}

TEST_F(SceneGraphScriptTest, testCallbackDiagnostics) {
	scenegraph::SceneRuntime runtime;
	SceneGraph graph;
	addModelNode(graph);
	ASSERT_TRUE(graph.setScript("tick = 42"));
	runtime.setScriptEnabled(graph, true);
	EXPECT_FALSE(runtime.tick(graph, 0.016, 0.016, 0));
	EXPECT_TRUE(runtime.error().contains("tick"));
	ASSERT_TRUE(graph.setScript("local function inner() error('boom') end function init() inner() end"));
	runtime.setScriptEnabled(graph, true);
	EXPECT_FALSE(runtime.tick(graph, 0.016, 0.016, 0));
	EXPECT_TRUE(runtime.error().contains("boom"));
	EXPECT_TRUE(runtime.error().contains("stack traceback"));
}

TEST_F(SceneGraphScriptTest, testTickErrorAndReload) {
	scenegraph::SceneRuntime runtime;
	SceneGraph sceneGraph;
	addModelNode(sceneGraph);

	ASSERT_TRUE(sceneGraph.setScript("function tick(dt, now, frame)\n\terror('boom')\nend\n"));
	runtime.setScriptEnabled(sceneGraph, true);
	EXPECT_FALSE(runtime.tick(sceneGraph, 0.016, 0.016, 0));
	EXPECT_FALSE(runtime.error().empty());
	// Remains stopped until reloaded or replaced
	EXPECT_FALSE(runtime.tick(sceneGraph, 0.016, 0.032, 1));

	ASSERT_TRUE(sceneGraph.setScript("function tick(dt, now, frame)\nend\n"));
	EXPECT_FALSE(runtime.scriptEnabled(sceneGraph));
	EXPECT_FALSE(runtime.tick(sceneGraph, 0.016, 0.048, 2));
	runtime.setScriptEnabled(sceneGraph, true);
	EXPECT_TRUE(runtime.tick(sceneGraph, 0.016, 0.064, 3));
	EXPECT_TRUE(runtime.error().empty());
}

TEST_F(SceneGraphScriptTest, testTickInstructionLimit) {
	scenegraph::SceneRuntime runtime;
	SceneGraph sceneGraph;
	addModelNode(sceneGraph);

	ASSERT_TRUE(sceneGraph.setScript("function tick(dt, now, frame)\n\twhile true do end\nend\n"));
	runtime.setScriptEnabled(sceneGraph, true);
	EXPECT_FALSE(runtime.tick(sceneGraph, 0.016, 0.016, 0));
	EXPECT_FALSE(runtime.error().empty());
}

TEST_F(SceneGraphScriptTest, testSimulationSubstepsShareVoxelEditBudget) {
	scenegraph::SceneRuntime runtime;
	SceneGraph sceneGraph;
	for (int i = 0; i < 2; ++i) {
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.createVolume(voxel::Region(0, 0, 0, 767, 1023, 0));
		ASSERT_NE(InvalidNodeId, sceneGraph.emplace(core::move(node)));
	}
	ASSERT_TRUE(sceneGraph.setScript(R"(
		local step = 0
		function fixedTick(dt)
			step = step + 1
			local volume = g_scenegraph.get(g_scenegraph.modelIds()[step]):volume()
			assert(volume:setVoxel(0, 0, 0, 1))
			assert(volume:setVoxel(767, 1023, 0, 1))
		end
	)"));
	runtime.setScriptEnabled(sceneGraph, true);
	sceneGraph.physics().setEnabled(true);
	EXPECT_FALSE(runtime.tick(sceneGraph, 2.0 / 60.0));
	EXPECT_TRUE(runtime.error().contains("voxel edits span too large a region"));
}

TEST_F(SceneGraphScriptTest, testDetachUnsupportedAfterDamage) {
	SceneGraph graph;
	SceneRuntime runtime;
	const int id = addModelNode(graph);
	ASSERT_TRUE(graph.setScript(R"(
		function tick()
			local wall = g_scenegraph.getByName("model")
			assert(wall:detachUnsupported() == nil)
			wall:physicsBodyType("static")
			local volume = wall:volume()
			for y = 0, 3 do
				volume:setVoxel(1, y, 1, 3)
			end
			assert(#wall:detachUnsupported() == 0)
			volume:setVoxel(1, 1, 1, -1)
			local pieces = wall:detachUnsupported()
			assert(#pieces == 1 and volume:voxel(1, 2, 1) == -1)
			local piece = g_scenegraph.get(pieces[1])
			assert(piece:physicsBodyType() == "kinematic")
			assert(piece:volume():voxel(0, 1, 0) == 3)
		end
	)"));
	runtime.setScriptEnabled(graph, true);
	graph.physics().setEnabled(true);
	ASSERT_TRUE(runtime.tick(graph, 1.0 / 60.0)) << runtime.error().c_str();
	SceneScriptNodeChanges changes;
	ASSERT_TRUE(runtime.changes().get(id, changes));
	EXPECT_TRUE(changes.wholeVolume);
	EXPECT_EQ(graph.node(id).region(), changes.volume);
	ASSERT_EQ(2u, runtime.changes().size());
	for (const auto *entry : runtime.changes()) {
		if (entry->key != id) {
			EXPECT_TRUE(entry->value.added);
			const KinematicBody *body = graph.physics().body(entry->key);
			ASSERT_NE(nullptr, body);
			EXPECT_LT(body->position.y, 2.0f);
			EXPECT_EQ(graph.node(id).palette().color(3), graph.node(entry->key).palette().color(3));
		}
	}
}

TEST_F(SceneGraphScriptTest, testDetachRespectsChangedNodeLimit) {
	SceneGraph graph;
	SceneRuntime runtime;
	util::ScopedVarChange limit(cfg::SceneScriptMaxChangedNodes, 1);
	const int id = addModelNode(graph);
	graph.node(id).setPhysicsBodyType(PhysicsBodyType::Static);
	ASSERT_TRUE(graph.setScript(R"(
		function tick()
			local wall = g_scenegraph.getByName("model")
			wall:volume():setVoxel(0, 2, 0, 1)
			assert(wall:detachUnsupported() == nil)
			assert(wall:volume():voxel(0, 2, 0) == 1)
		end
	)"));
	runtime.setScriptEnabled(graph, true);
	ASSERT_TRUE(runtime.tick(graph, 0.016)) << runtime.error().c_str();
	EXPECT_TRUE(graph.node(id).children().empty());
	EXPECT_EQ(1u, runtime.changes().size());
}

TEST_F(SceneGraphScriptTest, testSimulationTicksImpulsesAndDiscardsRuntimeTransforms) {
	scenegraph::SceneRuntime runtime;
	SceneGraph sceneGraph;
	const int bodyId = addModelNode(sceneGraph);
	ASSERT_NE(InvalidNodeId, bodyId);
	sceneGraph.node(bodyId).setPhysicsBodyType(PhysicsBodyType::Kinematic);
	sceneGraph.node(bodyId).transform().setLocalTranslation(math::Vec3f(2.0f, 4.0f, 1.0f));
	sceneGraph.node(bodyId).volume()->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	SceneGraphNode child(SceneGraphNodeType::Model);
	child.createVolume(voxel::Region(0, 0));
	child.volume()->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	child.transform().setLocalTranslation(math::Vec3f(0.15f, 0.0f, 0.0f));
	const int childId = sceneGraph.emplace(core::move(child), bodyId);
	ASSERT_NE(InvalidNodeId, childId);
	sceneGraph.updateTransforms();

	ASSERT_TRUE(sceneGraph.setScript(R"(
		function init()
			if not g_scenegraph.simulationEnabled() then return end
			local body = g_scenegraph.get()
			assert(body:physicsBodyType() == "kinematic")
			assert(body:physicsMass(2) == 2)
			assert(body:physicsMass() == 2)
			assert(body:physicsStepUp(true) and not body:physicsStepUp(false) and not body:physicsStepUp())
			assert(body:physicsColliderShape() == "box")
			assert(body:physicsColliderShape("sphere") == "sphere")
			assert(body:physicsColliderShape("capsule") == "capsule")
			assert(body:physicsColliderBounds() == nil)
			body:physicsColliderBounds(-0.25, 0, -0.25, 0.25, 2, 0.25)
			local x, y, z, X, Y, Z = body:physicsColliderBounds()
			assert(x == -0.25 and y == 0 and z == -0.25 and X == 0.25 and Y == 2 and Z == 0.25)
			assert(body:physicsColliderBounds(nil) == nil)
			assert(body:physicsColliderShape("box") == "box")
			assert(body:physicsCollisionGroup(65535) == 65535)
			assert(body:physicsCollisionGroup() == 65535)
			assert(body:physicsCollisionLayers(3) == 3 and body:physicsCollisionLayers() == 3)
			assert(body:physicsCollisionMask(1) == 1 and body:physicsCollisionMask() == 1)
			body:applyImpulse(24, 0, 0)
		end
		local elapsed = 0
		function tick()
		end
		function fixedTick(dt)
			assert(g_scenegraph.simulationEnabled())
			assert(math.abs(dt - 1/60) < 0.000001)
			local x, y, z, vx, vy = g_scenegraph.get():physicsState()
			assert(math.abs(x - (2 + 12 * elapsed)) < 0.00001)
			elapsed = elapsed + dt
			assert(vx == 12 and z == 1 and y <= 4 and vy <= 0)
			local id, _, hitX = g_scenegraph.raycast(0, 4.5, 1.5, 6, 4.5, 1.5)
			assert(id == g_scenegraph.get():id() and math.abs(hitX - x) < 0.00001)
		end
	)"));
	runtime.setScriptEnabled(sceneGraph, true);
	const scenegraph::SceneGraphNode &body = sceneGraph.node(bodyId);
	EXPECT_TRUE(body.physicsStepUp());
	const auto x = [&]() { return sceneGraph.transformForFrame(body, 0).worldTranslation().x; };
	ASSERT_TRUE(runtime.tick(sceneGraph, 1.0, 1.0, 0)) << runtime.error().c_str();
	EXPECT_FLOAT_EQ(2.0f, x());

	sceneGraph.physics().setEnabled(true);
	ASSERT_TRUE(runtime.tick(sceneGraph, 1.0 / 120, 1.01, 0)) << runtime.error().c_str();
	EXPECT_FLOAT_EQ(2.0f, x());
	ASSERT_TRUE(runtime.tick(sceneGraph, 1.0 / 120, 1.02, 0)) << runtime.error().c_str();
	sceneGraph.buildFrameTransforms(0);
	EXPECT_NEAR(2.2f, x(), 0.00001f);
	EXPECT_NEAR(2.35f, sceneGraph.transformForFrame(sceneGraph.node(childId), 0).worldTranslation().x, 0.00001f);
	EXPECT_FLOAT_EQ(2.0f, body.transform().localTranslation().x);
	ASSERT_TRUE(runtime.tick(sceneGraph, 2.0 / 60, 1.05, 0)) << runtime.error().c_str();
	EXPECT_NEAR(2.6f, x(), 0.00001f);

	sceneGraph.physics().setEnabled(false);
	EXPECT_FLOAT_EQ(2.0f, x());
	EXPECT_TRUE(runtime.scriptEnabled(sceneGraph));
	sceneGraph.physics().setEnabled(true);
	ASSERT_TRUE(runtime.tick(sceneGraph, 1.0 / 60, 1.07, 0)) << runtime.error().c_str();
	EXPECT_NEAR(2.2f, x(), 0.00001f);
}

TEST_F(SceneGraphScriptTest, testResetPhysicsBodyIsLocalToSimulation) {
	scenegraph::SceneRuntime runtime;
	SceneGraph graph;
	const voxel::Voxel solid = voxel::createVoxel(voxel::VoxelType::Generic, 1);
	SceneGraphNode floor(SceneGraphNodeType::Model);
	floor.setName("floor");
	floor.createVolume(voxel::Region(0, 0));
	floor.volume()->setVoxel(0, 0, 0, solid);
	floor.setPhysicsBodyType(PhysicsBodyType::Static);
	ASSERT_NE(InvalidNodeId, graph.emplace(core::move(floor)));

	SceneGraphNode ball(SceneGraphNodeType::Model);
	ball.setName("ball");
	ball.createVolume(voxel::Region(0, 0));
	ball.volume()->setVoxel(0, 0, 0, solid);
	ball.setPivot(math::Vec3f(0.25f, 0.0f, 0.5f));
	const math::Vec3f spawn(0.25f, 1.02f, 0.5f);
	ball.setTranslation(spawn);
	ball.setPhysicsBodyType(PhysicsBodyType::Kinematic);
	const int ballId = graph.emplace(core::move(ball));
	ASSERT_NE(InvalidNodeId, ballId);

	SceneGraphNode marker(SceneGraphNodeType::Point);
	marker.setName("marker");
	marker.setTranslation(math::Vec3f(0.0f, 2.0f, 0.0f));
	ASSERT_NE(InvalidNodeId, graph.emplace(core::move(marker), ballId));

	const int otherId = addModelNode(graph, "other");
	ASSERT_NE(InvalidNodeId, otherId);
	SceneGraphNode &other = graph.node(otherId);
	other.setTranslation(math::Vec3f(30.0f, 20.0f, 0.0f));
	other.setPhysicsBodyType(PhysicsBodyType::Kinematic);
	graph.updateTransforms();

	ASSERT_TRUE(graph.setScript(R"(
		function init()
			local ball = g_scenegraph.getByName("ball")
			local marker = g_scenegraph.getByName("marker")
			local destination = g_vec3.new(4, 8, 6)
			assert(not g_scenegraph.getByName("floor"):resetPhysicsBody(destination))
			local original = ball:worldPosition()
			assert(not ball:resetPhysicsBody(g_vec3.new(math.huge, 8, 6)))
			assert(ball:worldPosition() == original)
			assert(ball:resetPhysicsBody(destination))
			assert(ball:worldPosition() == destination)
			assert(marker:worldPosition() == destination + g_vec3.new(0, 2, 0))
			local rotation = g_quat.rotateY(0.7)
			local spin = g_vec3.new(0, 7, 0)
			local originalRotation = ball:physicsRotation()
			assert(not ball:resetPhysicsBody(destination, rotation, nil, g_vec3.new(20, 20, 20)))
			assert(ball:resetPhysicsBody(destination, rotation, g_vec3.new(1, 2, 3), spin))
			local restored, angularVelocity = ball:physicsRotation()
			assert(math.abs(restored.y - rotation.y) < 0.00001 and angularVelocity == spin)
			local _, _, _, motionX, motionY, motionZ = ball:physicsState()
			assert(motionX == 1 and motionY == 2 and motionZ == 3)
			ball:applyImpulse(2, 3, 4)
			assert(ball:resetPhysicsBody(destination))
			local x, y, z, vx, vy, vz, grounded = ball:physicsState()
			assert(x == 4 and y == 8 and z == 6 and vx == 0 and vy == 0 and vz == 0 and not grounded)
			local kept, cleared = ball:physicsRotation()
			assert(math.abs(kept.y - rotation.y) < 0.00001 and cleared == g_vec3.new(0))
			assert(ball:resetPhysicsBody(destination, originalRotation))
			local cx, cy, cz, impact = ball:physicsContacts()
			assert(cx == false and cy == false and cz == false and impact == false)
			assert(g_scenegraph.getByName("floor"):physicsContacts() == nil)
		end
	)"));

	graph.physics().setEnabled(true);
	constexpr double Step = 1.0 / 60.0;
	for (int step = 0; step < 60; ++step) {
		ASSERT_TRUE(runtime.tick(graph, Step));
	}
	const KinematicBody *body = graph.physics().body(ballId);
	ASSERT_NE(nullptr, body);
	ASSERT_TRUE(body->sleeping);
	const math::Quatf orientation = body->rotation;
	const KinematicBody *otherBody = graph.physics().body(otherId);
	ASSERT_NE(nullptr, otherBody);
	const float otherSpeed = otherBody->velocity.y;
	ASSERT_LT(otherSpeed, 0.0f);

	graph.buildFrameTransforms(0);
	runtime.setScriptEnabled(graph, true);
	graph.markClean();
	ASSERT_TRUE(runtime.tick(graph, Step)) << runtime.error().c_str();
	EXPECT_FALSE(body->sleeping);
	EXPECT_EQ(InvalidNodeId, body->supportId);
	EXPECT_EQ(orientation, body->rotation);
	EXPECT_LT(body->modelOrigin().y, 8.0f);
	EXPECT_LT(otherBody->velocity.y, otherSpeed);
	EXPECT_TRUE(runtime.changes().empty());
	EXPECT_FALSE(graph.dirty());
	EXPECT_EQ(spawn, graph.node(ballId).transform().localTranslation());
	graph.physics().setEnabled(false);
	EXPECT_EQ(spawn, graph.transformForFrame(graph.node(ballId), 0).worldTranslation());
}

TEST_F(SceneGraphScriptTest, testPhysicsTrajectoryAccountsForSphereRadius) {
	SceneRuntime runtime;
	SceneGraph graph;
	const voxel::Voxel solid = voxel::createVoxel(voxel::VoxelType::Generic, 1);
	SceneGraphNode course(SceneGraphNodeType::Model);
	course.createVolume(voxel::Region(0, 0, 0, 32, 2, 1));
	for (int x = 0; x <= 32; ++x) {
		for (int z = 0; z <= 1; ++z) {
			course.volume()->setVoxel(x, 0, z, solid);
			if (x == 8) {
				course.volume()->setVoxel(x, 1, z, solid);
				course.volume()->setVoxel(x, 2, z, solid);
			}
		}
	}
	course.setPhysicsBodyType(PhysicsBodyType::Static);
	ASSERT_NE(InvalidNodeId, graph.emplace(core::move(course)));
	SceneGraphNode ball(SceneGraphNodeType::Model);
	ball.setName("ball");
	ball.createVolume(voxel::Region(0, 0));
	ball.volume()->setVoxel(0, 0, 0, solid);
	ball.setPivot(math::Vec3f(0.5f));
	const math::Vec3f start(2.0f, 1.5f, 0.75f);
	ball.setTranslation(start);
	ball.setPhysicsBodyType(PhysicsBodyType::Kinematic);
	ball.setProperty(PropPhysicsColliderShape, "sphere");
	const int ballId = graph.emplace(core::move(ball));
	ASSERT_NE(InvalidNodeId, ballId);
	graph.updateTransforms();
	graph.physics().setEnabled(true);
	ASSERT_TRUE(graph.setScript(R"(
		function tick()
			local ball = assert(g_scenegraph.getByName("ball"))
			local before = ball:worldPosition()
			local low = ball:physicsTrajectory(20, 6.5, 0, 60)
			local high = ball:physicsTrajectory(20, 12, 0, 60)
			assert(#low > 2 and low[#low].x > 7 and low[#low].x < 8)
			assert(low[#low].y > 2.6)
			assert(#high > #low and high[#high].x > 9)
			assert(before == ball:worldPosition())
			local _, _, _, vx, vy, vz = ball:physicsState()
			assert(vx == 0 and vy == 0 and vz == 0)
		end
	)"));
	runtime.setScriptEnabled(graph, true);
	ASSERT_TRUE(runtime.tick(graph, 0.0)) << runtime.error().c_str();
	EXPECT_EQ(start, graph.physics().body(ballId)->modelOrigin());
}

TEST_F(SceneGraphScriptTest, testPhysicsTriggerEvents) {
	SceneRuntime runtime;
	SceneGraph graph;
	const voxel::Voxel solid = voxel::createVoxel(voxel::VoxelType::Generic, 1);
	SceneGraphNode trigger(SceneGraphNodeType::Model);
	trigger.setName("sensor");
	trigger.createVolume(voxel::Region(0, 0));
	trigger.volume()->setVoxel(0, 0, 0, solid);
	trigger.setPhysicsBodyType(PhysicsBodyType::Trigger);
	trigger.transform().setLocalScale(math::Vec3f(0.125f, 1.0f, 1.0f));
	trigger.setTranslation(math::Vec3f(1.5f, 0.0f, 0.0f));
	const int triggerId = graph.emplace(core::move(trigger));
	ASSERT_NE(InvalidNodeId, triggerId);
	graph.updateTransforms();
	CollisionNodes clipping;
	graph.getCollisionNodes(clipping, 0, math::AABB<float>(math::Vec3f(-1.0f), math::Vec3f(4.0f)));
	EXPECT_TRUE(clipping.empty());
	graph.node(triggerId).setVisible(false);

	SceneGraphNode actor(SceneGraphNodeType::Model);
	actor.setName("actor");
	actor.createVolume(voxel::Region(0, 0));
	actor.volume()->setVoxel(0, 0, 0, solid);
	actor.setPivot(math::Vec3f(0.5f));
	actor.setTranslation(math::Vec3f(0.5f));
	actor.setPhysicsBodyType(PhysicsBodyType::Kinematic);
	ASSERT_NE(InvalidNodeId, graph.emplace(core::move(actor)));
	graph.updateTransforms();
	graph.physics().setEnabled(true);

	ASSERT_TRUE(graph.setScript(R"(
		local step, sensor, actor = 0
		function init()
			sensor = g_scenegraph.getByName("sensor")
			actor = g_scenegraph.getByName("actor")
			assert(sensor:physicsBodyType() == "trigger")
			assert(#g_scenegraph.physicsTriggerEvents() == 0)
		end
		function tick()
			assert(#g_scenegraph.physicsTriggerEvents() == 0)
		end
		local function check(event, kind)
			assert(event and event.type == kind)
			assert(event.trigger == sensor:id() and event.body == actor:id())
		end
		function fixedTick()
			step = step + 1
			local events = g_scenegraph.physicsTriggerEvents()
			if step == 1 then
				assert(#events == 0)
				actor:applyImpulse(120, 0, 0)
			elseif step == 2 then
				assert(#events == 2)
				check(events[1], "begin")
				check(events[2], "end")
				assert(actor:worldPosition().x > 2.4)
				assert(actor:resetPhysicsBody(g_vec3.new(1.55, 0.5, 0.5)))
			elseif step == 3 or step == 7 then
				assert(#events == 1)
				check(events[1], "begin")
				if step == 7 then
					sensor:physicsBodyType("none")
				end
			elseif step == 4 or step == 6 then
				assert(#events == 0)
				sensor:physicsCollisionMask(step == 4 and 0 or 65535)
			elseif step == 5 or step == 8 then
				assert(#events == 1)
				check(events[1], "end")
			else
				assert(#events == 0)
			end
		end
	)"));
	runtime.setScriptEnabled(graph, true);
	for (int step = 0; step < 9; ++step) {
		ASSERT_TRUE(runtime.tick(graph, 1.0 / 60.0)) << runtime.error().c_str();
	}
}

TEST_F(SceneGraphScriptTest, testInputWithoutPhysics) {
	SceneRuntime runtime;
	SceneGraph graph;
	ASSERT_FALSE(graph.physics().enabled());
	ASSERT_TRUE(graph.setScript(R"(
		local first = true
		function tick()
			assert(g_input.down(g_input.KEY.SPACE))
			assert(g_input.mouseDown(g_input.MOUSE.LEFT))
			assert(g_input.mousePressed(g_input.MOUSE.LEFT) == first)
			assert(g_input.mouseReleased(g_input.MOUSE.RIGHT) == first)
			first = false
		end
	)"));
	runtime.setScriptEnabled(graph, true);
	SceneScriptInput &input = runtime.input();
	input.keys.insert(SDLK_SPACE);
	input.mouseButtons = input.mousePressed = SDL_BUTTON_LMASK;
	input.mouseReleased = SDL_BUTTON_RMASK;
	ASSERT_TRUE(runtime.tick(graph, 0.01)) << runtime.error().c_str();
	ASSERT_TRUE(runtime.tick(graph, 0.01)) << runtime.error().c_str();
}

TEST_F(SceneGraphScriptTest, testInputDevices) {
	SceneRuntime runtime;
	SceneGraph graph;
	ASSERT_TRUE(graph.setScript(R"(
		local step = 0
		function tick()
			step = step + 1
			assert(g_input.hasTouch() == (step <= 3))
			assert(g_input.hasMouse() == (step >= 2))
			assert(g_input.hasKeyboard() == (step >= 3))
			assert(g_input.touchMode() == (step == 2))
		end
	)"));
	runtime.setScriptEnabled(graph, true);
	SceneScriptInput &input = runtime.input();
	input.hasTouch = true;
	ASSERT_TRUE(runtime.tick(graph, 0.01)) << runtime.error().c_str();
	input.touchMode = true;
	input.hasMouse = true;
	ASSERT_TRUE(runtime.tick(graph, 0.01)) << runtime.error().c_str();
	input.clear();
	input.hasKeyboard = true;
	ASSERT_TRUE(runtime.tick(graph, 0.01)) << runtime.error().c_str();
	input.hasTouch = false;
	ASSERT_TRUE(runtime.tick(graph, 0.01)) << runtime.error().c_str();
}

TEST_F(SceneGraphScriptTest, testTouchMode) {
	SceneRuntime runtime;
	SceneGraph graph;
	ASSERT_TRUE(graph.setScript(R"(
		local step = 0
		function tick()
			step = step + 1
			assert(g_input.touchMode() == (step == 2 or step == 3))
			local pos, origin, down = g_input.touch(1)
			local tap, _, held = g_input.touch(2)
			if step == 2 or step == 3 then
				assert(down and pos.x == 75 and origin.x == 120)
			else
				assert(pos == nil)
			end
			if step == 2 then
				assert(g_input.pan().x == -10 and g_input.pan().y == 20)
				assert(g_input.pinch() == 2)
				assert(math.abs(g_input.rotation() - math.pi / 2) < 0.0001)
				assert(tap.y == 43 and held == false)
				assert(g_input.touch(4).x == 500)
			else
				assert(g_input.pan().x == 0 and g_input.pan().y == 0)
				assert(g_input.pinch() == 1 and g_input.rotation() == 0)
				assert(tap == nil)
			end
		end
	)"));
	runtime.setScriptEnabled(graph, true);
	ASSERT_TRUE(runtime.tick(graph, 0.01)) << runtime.error().c_str();
	runtime.input().touchMode = true;
	runtime.input().gesture.move({20, 0}, {0, 40}, {0, 0}, 1.0f);
	runtime.input().touches[0] = {{75, 56}, {120, 56}, true, false};
	runtime.input().touches[3] = {{500, 60}, {500, 60}, true, false};
	runtime.input().touches[1] = {{300, 43}, {300, 43}, false, true};
	ASSERT_TRUE(runtime.tick(graph, 0.01)) << runtime.error().c_str();
	ASSERT_TRUE(runtime.tick(graph, 0.01)) << runtime.error().c_str();
	runtime.input().clear();
	ASSERT_TRUE(runtime.tick(graph, 0.01)) << runtime.error().c_str();
}

TEST_F(SceneGraphScriptTest, testFixedStepKeyboardInput) {
	scenegraph::SceneRuntime runtime;
	SceneGraph graph;
	const int id = addModelNode(graph);
	ASSERT_NE(InvalidNodeId, id);
	SceneGraphNode &node = graph.node(id);
	node.volume()->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	node.setPhysicsBodyType(PhysicsBodyType::Kinematic);
	graph.updateTransforms();
	ASSERT_TRUE(graph.setScript(R"(
		function fixedTick(dt)
			local input = g_input
			assert(math.type(input.KEY.SPACE) == "integer")
			assert(not input.down(0))
			local shift = (input.modifiers() & input.MOD.SHIFT) ~= 0
			assert(shift == input.down(input.KEY.SPACE))
			if input.down(input.KEY.SPACE) then
				g_scenegraph.get():applyImpulse(2, 0, 0)
			end
		end
	)"));
	runtime.setScriptEnabled(graph, true);
	SceneScriptInput &input = runtime.input();
	input.keys.insert(SDLK_SPACE);
	input.modifiers = SDL_KMOD_RSHIFT;
	constexpr double Step = 1.0 / 60.0;
	EXPECT_FALSE(runtime.tick(graph, Step, Step, 0));
	EXPECT_TRUE(runtime.error().empty());
	ScenePhysics &physics = graph.physics();
	EXPECT_EQ(nullptr, physics.body(id));

	physics.setEnabled(true);
	ASSERT_TRUE(runtime.tick(graph, 2.0 * Step, 3.0 * Step, 0)) << runtime.error().c_str();
	const KinematicBody *body = physics.body(id);
	ASSERT_NE(nullptr, body);
	EXPECT_FLOAT_EQ(4.0f, body->velocity.x);

	input.keys.remove(SDLK_SPACE);
	input.modifiers = SDL_KMOD_NONE;
	ASSERT_TRUE(runtime.tick(graph, Step, 4.0 * Step, 0)) << runtime.error().c_str();
	EXPECT_FLOAT_EQ(4.0f, body->velocity.x);
	ASSERT_TRUE(runtime.tick(graph, Step, 5.0 * Step, 0)) << runtime.error().c_str();
	EXPECT_FLOAT_EQ(4.0f, body->velocity.x);
}

TEST_F(SceneGraphScriptTest, testTickAndFixedTickScheduling) {
	SceneGraph graph;
	SceneRuntime runtime;
	ASSERT_TRUE(graph.setScript(R"(
		local updates, steps = 0, 0
		function tick(dt, now, frame)
			updates = updates + 1
			assert(now == 10 + updates and frame == updates)
			assert(g_input.mousePressed(g_input.MOUSE.LEFT) == (updates == 1))
			if updates == 1 then
				assert(dt == 1/120 and steps == 0)
			elseif updates == 2 then
				assert(dt == 1 and steps == 0)
			else
				assert(dt == 0 and steps == 4)
			end
			g_hud.text(g_vec2.new(0, 0), tostring(updates))
		end
		function fixedTick(dt, ...)
			assert(select("#", ...) == 0 and dt == 1/60)
			assert(updates == 2)
			steps = steps + 1
			assert(g_input.mousePressed(g_input.MOUSE.LEFT) == (steps == 1))
		end
	)"));
	graph.physics().setEnabled(true);
	runtime.setScriptEnabled(graph, true);
	runtime.input().mousePressed = SDL_BUTTON_LMASK;
	ASSERT_TRUE(runtime.tick(graph, 1.0 / 120, 11, 1)) << runtime.error().c_str();
	ASSERT_TRUE(runtime.tick(graph, 1.0, 12, 2)) << runtime.error().c_str();
	ASSERT_TRUE(runtime.tick(graph, 0.0, 13, 3)) << runtime.error().c_str();
	const core::DynamicArray<SceneScriptHud::Text> &texts = runtime.hud().texts;
	ASSERT_GT(texts.size(), 0u);
	EXPECT_EQ("3", texts.front().text);

	ASSERT_TRUE(graph.setScript("fixedTick = 42"));
	runtime.setScriptEnabled(graph, true);
	EXPECT_FALSE(runtime.tick(graph, 1.0 / 60));
	EXPECT_TRUE(runtime.error().contains("fixedTick"));
}

TEST_F(SceneGraphScriptTest, testMouseLook) {
	SceneRuntime runtime;
	SceneGraph graph;
	ASSERT_TRUE(graph.setScript(R"(
		local first = true
		function tick(dt)
			if first then
				local x,y,locked = g_input.mouseLook()
				assert(g_input.mouseWheel() == -0.5)
				assert(locked and x == 3 and y == -7)
				first = false
			end
		end
	)"));
	runtime.setScriptEnabled(graph, true);
	runtime.input().mouseLocked = true;
	runtime.input().mouseDelta = {3, -7};
	runtime.input().mouseWheel = -0.5f;
	ASSERT_TRUE(runtime.tick(graph, 0.02)) << runtime.error().c_str();
	EXPECT_TRUE(runtime.hud().mouseLook);
	EXPECT_EQ(0.0f, runtime.input().mouseDelta.x);
	EXPECT_EQ(0.0f, runtime.input().mouseWheel);
	ASSERT_TRUE(runtime.tick(graph, 0.02));
	EXPECT_FALSE(runtime.hud().mouseLook);
}

TEST_F(SceneGraphScriptTest, testFixedStepMouseInput) {
	scenegraph::SceneRuntime runtime;
	SceneGraph graph;
	ASSERT_TRUE(graph.setScript(R"(
		local step = 0
		function fixedTick(dt)
			local input = g_input
			local button = input.MOUSE.LEFT
			assert(math.type(button) == 'integer')
			assert(not input.mouseDown(input.MOUSE.RIGHT))
			assert(not input.mouseDown(0) and not input.mouseDown(33))
			step = step + 1
			local pos = input.mousePosition()
			assert(input.mouseDown(button) == (step >= 2 and step <= 3))
			assert(input.mousePressed(button) == (step == 2))
			assert(input.mouseWheel() == (step == 2 and 1.5 or 0))
			assert(input.mouseReleased(button) == (step == 4))
			if step >= 2 and step <= 3 then
				assert(pos.x == 12.5 and pos.y == 23)
			else
				assert(pos == nil)
			end
		end
	)"));
	runtime.setScriptEnabled(graph, true);
	graph.physics().setEnabled(true);
	SceneScriptInput &input = runtime.input();
	constexpr double Step = 1.0 / 60;
	ASSERT_TRUE(runtime.tick(graph, Step, Step, 0));
	input.mousePosition = {12.5f, 23.0f};
	input.mouseInViewport = true;
	input.mouseButtons = SDL_BUTTON_LMASK;
	input.mousePressed = SDL_BUTTON_LMASK;
	input.mouseWheel = 0.5f;
	ASSERT_TRUE(runtime.tick(graph, Step / 2, 1.5 * Step, 0));
	EXPECT_EQ(0u, input.mousePressed);
	EXPECT_EQ(SDL_BUTTON_LMASK, input.fixedMousePressed);
	input.mouseWheel = 1.0f;
	ASSERT_TRUE(runtime.tick(graph, 1.5 * Step, 3.0 * Step, 0)) << runtime.error().c_str();
	EXPECT_EQ(0u, input.mousePressed);
	input.mouseInViewport = false;
	input.mouseButtons = 0;
	input.mouseReleased = SDL_BUTTON_LMASK;
	ASSERT_TRUE(runtime.tick(graph, Step, 4.0 * Step, 0)) << runtime.error().c_str();
	EXPECT_EQ(0u, input.mouseReleased);
	ASSERT_TRUE(runtime.tick(graph, Step, 5.0 * Step, 0)) << runtime.error().c_str();
}

TEST_F(SceneGraphScriptTest, testViewportRayDrivesSceneRaycast) {
	scenegraph::SceneRuntime runtime;
	SceneGraph graph;
	const int id = addModelNode(graph);
	ASSERT_NE(InvalidNodeId, id);
	graph.node(id).volume()->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	ASSERT_TRUE(graph.setScript(R"(
		local step = 0
		function tick()
			local origin, direction = g_input.viewportRay()
			step = step + 1
			if step == 2 then
				assert(origin.x == 0.5 and origin.y == 10 and origin.z == 0.5)
				assert(direction.x == 0 and direction.y == -1 and direction.z == 0)
				local endpoint = origin + direction * 20
				local hit = g_scenegraph.raycast(origin.x, origin.y, origin.z, endpoint.x, endpoint.y, endpoint.z)
				assert(hit == g_scenegraph.get():id())
			else
				assert(origin == nil and direction == nil)
			end
		end
	)"));
	runtime.setScriptEnabled(graph, true);
	graph.physics().setEnabled(true);
	SceneScriptInput &input = runtime.input();
	constexpr double Step = 1.0 / 60;
	ASSERT_TRUE(runtime.tick(graph, Step, Step, 0)) << runtime.error().c_str();
	input.mouseInViewport = true;
	input.hasViewportRay = true;
	input.viewportRay = math::Ray(math::Vec3f(0.5f, 10.0f, 0.5f), math::Vec3f(0.0f, -1.0f, 0.0f));
	ASSERT_TRUE(runtime.tick(graph, Step, 2.0 * Step, 0)) << runtime.error().c_str();
	input.clearMouse();
	ASSERT_TRUE(runtime.tick(graph, Step, 3.0 * Step, 0)) << runtime.error().c_str();
}

TEST_F(SceneGraphScriptTest, testEmbeddedFonts) {
	SceneGraph graph;
	const int body = addData(graph, "Body", "font/ttf", "font", "");
	const int title = addData(graph, "Title", "font/otf", "font", "");
	ASSERT_NE(InvalidNodeId, body);
	ASSERT_NE(InvalidNodeId, title);
	ASSERT_TRUE(graph.setScript(R"(
		function tick()
			g_ui.beginWindow("Book", 0, 0, 320, 200, 0, 16, "Body")
			g_ui.text("Heading", 22, "Title")
			g_ui.text("Inherited")
			g_ui.text("Override", nil, "Title")
			g_ui.endWindow()
		end
	)"));
	SceneRuntime runtime;
	runtime.setScriptEnabled(graph, true);
	ASSERT_TRUE(runtime.tick(graph, 1.0 / 60)) << runtime.error().c_str();
	const core::DynamicArray<SceneUICommand> &ui = runtime.hud().ui;
	ASSERT_EQ(5u, ui.size());
	EXPECT_EQ(body, ui[0].nodeId);
	EXPECT_EQ(16, ui[0].value);
	EXPECT_EQ(title, ui[1].nodeId);
	EXPECT_EQ(22, ui[1].style);
	EXPECT_EQ(InvalidNodeId, ui[2].nodeId);
	EXPECT_EQ(title, ui[3].nodeId);
	EXPECT_EQ(0, ui[3].style);
}

TEST_F(SceneGraphScriptTest, testInvalidEmbeddedFont) {
	for (const char *name : {"Image", "Empty", "Missing"}) {
		SceneGraph graph;
		addData(graph, "Image", "image/png", "image", "");
		addData(graph, "Empty", "font/ttf", "", "");
		ASSERT_TRUE(graph.setScript(core::String::format(R"(
			function tick()
				g_ui.beginWindow("Book", 0, 0, 320, 200)
				g_ui.text("Heading", 22, "%s")
				g_ui.endWindow()
			end
		)", name)));
		SceneRuntime runtime;
		runtime.setScriptEnabled(graph, true);
		EXPECT_FALSE(runtime.tick(graph, 1.0 / 60));
		EXPECT_TRUE(runtime.error().contains("expected an embedded font")) << runtime.error().c_str();
	}
}

TEST_F(SceneGraphScriptTest, testSceneImages) {
	SceneRuntime runtime;
	SceneGraph graph;
	const int image = addData(graph, "Title", "image/png", "image", "");
	ASSERT_NE(InvalidNodeId, image);
	ASSERT_TRUE(graph.setScript(R"(
		local first = true
		function tick()
			if first then
				first = false
				g_ui.image("Title", 800, 600, "cover", -2, 3)
				g_ui.beginWindow("Images", 0, 0, 320, 200)
				g_ui.image("Title", 80, 60)
				assert(not g_ui.thumbnail("Title", 80, 40, "pick"))
				g_ui.image("Title", 80, 60, "contain", 17, 22, 0.5, true)
				g_ui.endWindow()
			end
		end
	)"));
	runtime.setScriptEnabled(graph, true);
	ASSERT_TRUE(runtime.tick(graph, 1.0 / 60)) << runtime.error().c_str();
	const core::DynamicArray<SceneUICommand> &ui = runtime.hud().ui;
	ASSERT_EQ(6u, ui.size());
	EXPECT_EQ(SceneUICommand::Type::Image, ui[0].type);
	EXPECT_EQ(image, ui[0].nodeId);
	EXPECT_EQ(math::Vec4f(-2, 3, 800, 600), ui[0].args);
	EXPECT_EQ("cover", ui[0].label);
	EXPECT_EQ(1, ui[0].value);
	EXPECT_EQ("contain", ui[2].label);
	EXPECT_EQ(0, ui[2].value);
	EXPECT_EQ(255, ui[2].style);
	EXPECT_EQ(SceneUICommand::Type::Thumbnail, ui[3].type);
	EXPECT_EQ(image, ui[3].nodeId);
	EXPECT_EQ(math::Vec4f(17, 22, 80, 60), ui[4].args);
	EXPECT_EQ(127, ui[4].style);
	EXPECT_EQ(2, ui[4].value);
	ASSERT_TRUE(runtime.tick(graph, 1.0 / 60));
	EXPECT_TRUE(runtime.hud().ui.empty());
}

TEST_F(SceneGraphScriptTest, testSceneUIFeedback) {
	SceneRuntime runtime;
	SceneGraph graph;
	const int model = addModelNode(graph, "Preview");
	ASSERT_NE(InvalidNodeId, model);
	graph.node(model).setVisible(false);
	graph.physics().setEnabled(true);
	ASSERT_TRUE(graph.setScript(R"(
		local step, enabled, volume = 0, false, 0.25
		function tick()
			step = step + 1
			local size = g_ui.size()
			assert(size.x == 800 and size.y == 600)
			local x, y, pressed, down, released = g_ui.pointer(g_input.MOUSE.LEFT)
			if step == 2 then
				assert(x == 17 and y == 22 and pressed and down and not released)
				assert(select(5, g_ui.pointer(g_input.MOUSE.RIGHT)))
			else
				assert(x == nil)
			end
			if step < 3 then
				g_ui.useGameMenu(step == 1)
				g_ui.setViewport(280, 50, 520, 550)
				local preview = g_scenegraph.getByName("Preview")
				g_ui.frameCamera(step == 1 and preview or nil, preview, 0.3, -0.25, step == 1 or nil, 0.8)
			end
			g_ui.pushStyleVar("WindowPadding", 8, 6)
			g_ui.beginWindow("Audio", 10, 20, 200, 150, 21, 14)
			g_ui.pushStyleColor("Button", 1, 0, 0)
			assert(g_ui.button("play", "Play", 100, 30) == (step == 2))
			g_ui.popStyleColor()
			g_ui.sameLine()
			enabled = g_ui.checkbox("enabled", "Enabled", enabled)
			g_ui.separator()
			local preview = g_scenegraph.getByName("Preview")
			assert(select("#", g_ui.thumbnail(preview, 80, 80, nil, false, "Preview")) == 0)
			assert(g_ui.thumbnail(preview, 80, 80, "pick", step == 2, "Pick\n100%") == (step == 2))
			g_ui.networkSetup(step == 1 and "join" or step == 2 and "create" or nil)
			g_ui.metricsSettings(step == 1 and "Action counts" or nil)
			if step == 1 then g_ui.leaderboard("test_1", 2147483647)
			elseif step == 2 then g_ui.leaderboard("test_1", nil, 1000000)
			else g_ui.leaderboard("test_1") end
			volume = g_ui.slider("volume", "Volume", volume, 0, 1)
			assert(enabled == (step >= 2))
			assert(volume == (step == 1 and 0.25 or 0.75))
			g_ui.progressBar(volume, 120, 12, "Volume")
			g_ui.text(tostring(step), 17)
			g_ui.endWindow()
			g_ui.popStyleVar()
			if step == 2 then
				g_ui.closeNetwork()
				g_ui.leaveGame()
			end
		end
	)"));
	runtime.setScriptEnabled(graph, true);
	constexpr double Step = 1.0 / 60;
	runtime.input().uiSize = {800.0f, 600.0f};
	const auto checkUI = [&](const char *step) {
		const core::DynamicArray<SceneUICommand> &commands = runtime.hud().ui;
		ASSERT_GT(commands.size(), 0u) << runtime.error().c_str();
		bool color = false;
		bool text = false;
		bool progress = false;
		bool thumbnail = false;
		bool network = false;
		bool metrics = false;
		bool leaderboard = false;
		for (const SceneUICommand &cmd : commands) {
			if (cmd.type == SceneUICommand::Type::BeginWindow) {
				EXPECT_EQ(21, cmd.style);
				EXPECT_EQ(14, cmd.value);
			} else if (cmd.type == SceneUICommand::Type::Button) {
				EXPECT_EQ(100.0f, cmd.args.y);
				EXPECT_EQ(30.0f, cmd.args.z);
			} else if (cmd.type == SceneUICommand::Type::ProgressBar) {
				EXPECT_EQ(math::Vec4f(step[0] == '1' ? 0.25f : 0.75f, 120, 12, 0), cmd.args);
				EXPECT_EQ("Volume", cmd.label);
				progress = true;
			} else if (cmd.type == SceneUICommand::Type::Thumbnail) {
				EXPECT_EQ(model, cmd.nodeId);
				EXPECT_EQ(cmd.id.empty() ? "Preview" : "Pick\n100%", cmd.label);
				const bool selected = !cmd.id.empty() && step[0] == '2';
				EXPECT_EQ(math::Vec4f(80.0f, 80.0f, selected ? 1.0f : 0.0f, 0.0f), cmd.args);
				thumbnail = thumbnail || cmd.id == "pick";
			} else if (cmd.type == SceneUICommand::Type::NetworkSetup) {
				EXPECT_EQ(step[0] == '1' ? "join" : step[0] == '2' ? "create" : "", cmd.label);
				network = true;
			} else if (cmd.type == SceneUICommand::Type::MetricsSettings) {
				EXPECT_EQ(step[0] == '1' ? "Action counts" : "", cmd.label);
				metrics = true;
			} else if (cmd.type == SceneUICommand::Type::Leaderboard) {
				EXPECT_EQ("test_1", cmd.id);
				EXPECT_EQ(step[0] == '2' ? 1000000 : 0, cmd.value);
				leaderboard = true;
			} else if (cmd.type == SceneUICommand::Type::PushStyleColor) {
				EXPECT_EQ(1.0f, cmd.args.w);
				color = true;
			} else if (cmd.type == SceneUICommand::Type::Text) {
				EXPECT_EQ(17, cmd.style);
				EXPECT_EQ(step, cmd.label);
				text = true;
			}
		}
		EXPECT_TRUE(color);
		EXPECT_TRUE(text);
		EXPECT_TRUE(progress);
		EXPECT_TRUE(thumbnail);
		EXPECT_TRUE(network);
		EXPECT_TRUE(metrics);
		EXPECT_TRUE(leaderboard);
	};
	ASSERT_TRUE(runtime.tick(graph, Step));
	checkUI("1");
	EXPECT_EQ(math::Vec4f(280.0f, 50.0f, 520.0f, 550.0f), runtime.hud().viewport);
	EXPECT_EQ(model, runtime.hud().cameraTarget);
	EXPECT_EQ(model, runtime.hud().cameraFollow);
	EXPECT_FLOAT_EQ(0.3f, runtime.hud().cameraYaw);
	EXPECT_FLOAT_EQ(-0.25f, runtime.hud().cameraPitch);
	EXPECT_FLOAT_EQ(0.8f, runtime.hud().cameraOrbitSeconds);
	EXPECT_TRUE(runtime.hud().cameraKeyboardPan);
	EXPECT_TRUE(runtime.hud().customGameMenu);
	EXPECT_TRUE(runtime.hud().playing);
	core::DynamicStringMap<float> &uiValues = runtime.input().uiValues;
	uiValues.put("play", 1.0f);
	uiValues.put("pick", 1.0f);
	uiValues.put("enabled", 1.0f);
	uiValues.put("volume", 0.75f);
	runtime.input().uiPointer = {{17, 22}, SDL_BUTTON_LMASK, SDL_BUTTON_LMASK, SDL_BUTTON_RMASK, true};
	ASSERT_TRUE(runtime.tick(graph, Step / 2));
	checkUI("2");
	EXPECT_FALSE(runtime.hud().playing);
	EXPECT_FALSE(runtime.hud().cameraKeyboardPan);
	EXPECT_EQ(InvalidNodeId, runtime.hud().cameraTarget);
	EXPECT_EQ(model, runtime.hud().cameraFollow);
	EXPECT_TRUE(runtime.hud().closeNetwork);
	EXPECT_TRUE(runtime.hud().leaveGame);
	EXPECT_TRUE(uiValues.empty());
	ASSERT_TRUE(runtime.tick(graph, 1.5 * Step));
	checkUI("3");
	EXPECT_EQ(math::Vec4f(0.0f), runtime.hud().viewport);
	EXPECT_EQ(InvalidNodeId, runtime.hud().cameraTarget);
	EXPECT_EQ(InvalidNodeId, runtime.hud().cameraFollow);
	EXPECT_FLOAT_EQ(0.65f, runtime.hud().cameraYaw);
	EXPECT_FLOAT_EQ(0.87f, runtime.hud().cameraPitch);
	EXPECT_FLOAT_EQ(0.0f, runtime.hud().cameraOrbitSeconds);
	EXPECT_FALSE(runtime.hud().customGameMenu);
	EXPECT_FALSE(runtime.hud().closeNetwork);
	EXPECT_FALSE(runtime.hud().leaveGame);
	EXPECT_TRUE(uiValues.empty());
	runtime.reset();
	EXPECT_TRUE(runtime.hud().ui.empty());
}

TEST_F(SceneGraphScriptTest, testSceneUIPauseSkipsFixedTicks) {
	SceneRuntime runtime;
	SceneGraph graph;
	graph.physics().setEnabled(true);
	ASSERT_TRUE(graph.setScript(R"(
		local frames, steps = 0, 0
		function tick()
			frames = frames + 1
			if frames <= 2 then
				g_ui.pauseSimulation()
			end
		end
		function fixedTick()
			steps = steps + 1
			g_scenegraph.get(0):setProperty("steps", tostring(steps))
		end
	)"));
	runtime.setScriptEnabled(graph, true);
	ASSERT_TRUE(runtime.tick(graph, 0.1)) << runtime.error().c_str();
	ASSERT_TRUE(runtime.tick(graph, 0.1)) << runtime.error().c_str();
	EXPECT_TRUE(graph.root().property("steps").empty());
	ASSERT_TRUE(runtime.tick(graph, 1.0 / 60.0)) << runtime.error().c_str();
	EXPECT_EQ("1", graph.root().property("steps"));
}

TEST_F(SceneGraphScriptTest, testAllSceneUIStyles) {
	SceneGraph graph;
	SceneRuntime runtime;
	core::String script = "function tick()\n";
	for (const SceneStyleVar &var : SceneStyleVars) {
		script += core::String::format("g_ui.pushStyleVar('%s',0.5%s) g_ui.popStyleVar()\n", var.name,
									   var.components == 2 ? ",0.25" : "");
	}
	for (const char *name : SceneStyleColors) {
		if (name) {
			script += core::String::format("g_ui.pushStyleColor('%s',0,1,0,0.5) g_ui.popStyleColor()\n", name);
		}
	}
	ASSERT_TRUE(graph.setScript(script + "end"));
	runtime.setScriptEnabled(graph, true);
	ASSERT_TRUE(runtime.tick(graph, 0.01)) << runtime.error().c_str();
	EXPECT_GT(runtime.hud().ui.size(), 0u);
}

TEST_F(SceneGraphScriptTest, testPublishScoreWithoutWindow) {
	SceneRuntime runtime;
	SceneGraph graph;
	ASSERT_TRUE(graph.setScript("local first=true function tick() if first then "
								"g_ui.levelResult(1,true) g_ui.publishScore('test_1', 42) first=false end end"));
	runtime.setScriptEnabled(graph, true);
	ASSERT_TRUE(runtime.tick(graph, 0.016)) << runtime.error().c_str();
	ASSERT_EQ(1u, runtime.hud().ui.size());
	const SceneUICommand &cmd = runtime.hud().ui.front();
	EXPECT_EQ(SceneUICommand::Type::PublishScore, cmd.type);
	EXPECT_EQ("test_1", cmd.id);
	EXPECT_EQ(42, cmd.value);
	ASSERT_TRUE(runtime.tick(graph, 0.016));
	EXPECT_TRUE(runtime.hud().ui.empty());
}

TEST_F(SceneGraphScriptTest, testSceneUIHiddenTitle) {
	SceneRuntime runtime;
	SceneGraph graph;
	ASSERT_TRUE(graph.setScript(R"(
		function tick()
			g_ui.beginWindow("Default", 0, 0, 80, 40)
			g_ui.endWindow()
			g_ui.beginWindow("Overlay", 0, 40, 80, 40, 0)
			g_ui.endWindow()
		end
	)"));
	runtime.setScriptEnabled(graph, true);
	ASSERT_TRUE(runtime.tick(graph, 0.016));
	const core::DynamicArray<SceneUICommand> &ui = runtime.hud().ui;
	ASSERT_EQ(4u, ui.size());
	EXPECT_EQ(0, ui[0].style);
	EXPECT_EQ(-1, ui[2].style);
	EXPECT_EQ("Overlay", ui[2].id);
}

TEST_F(SceneGraphScriptTest, testSceneUIRejectsInvalidCommands) {
	for (const char *code :
		 {"g_ui.pointer(0)", "g_ui.image('missing',80,60,'cover',0,0)",
		  "g_ui.image('Title',80,60,'cover',0,0,1,0)", "g_ui.image('Title',80,60,'cover',0,0,1.1)",
		  "g_ui.beginWindow('b',0,0,1,1) g_ui.networkSetup('invalid') g_ui.endWindow()",
		  "g_ui.text('outside')", "g_ui.endWindow()", "g_ui.beginWindow('open',0,0,1,1)",
		  "g_ui.frameCamera(nil,nil,0/0)", "g_ui.frameCamera(nil,nil,0,math.pi/2)", "g_ui.frameCamera(nil,nil,0,-2)",
		  "g_ui.frameCamera(nil,nil,0,0,false,-1)", "g_ui.frameCamera(nil,nil,0,0,false,math.huge)",
		  "g_ui.pushStyleVar('WindowPadding',1)", "g_ui.pushStyleVar('Alpha',0.5)", "g_ui.popStyleColor()",
		  "g_ui.pushStyleColor('Text',1,0,math.huge)", "g_ui.pushStyleColor('Missing',1,0,0)",
		  "g_ui.leaderboard('a',1)", "g_ui.beginWindow('b',0,0,1,1) g_ui.leaderboard('a&b',1) g_ui.endWindow()",
		  "g_ui.levelResult(0,true)", "g_ui.levelResult(1,2)", "g_ui.publishScore('a',0)", "g_ui.publishScore('a&b',1)", "g_ui.publishScore('a',2147483648)",
		  "g_ui.publishScore('a',1) g_ui.publishScore('b',2)",
		  "g_ui.beginWindow('test',0,0,1,1,16,65) g_ui.endWindow()",
		  "g_ui.beginWindow('test',0,0,1,1,7) g_ui.endWindow()",
		  "g_ui.beginWindow('b',0,0,1,1) g_ui.leaderboard('a') g_ui.endWindow() g_ui.publishScore('a',1)",
		  "g_ui.beginWindow('b',0,0,1,1) g_ui.leaderboard('a',-1) g_ui.endWindow()",
		  "g_ui.beginWindow('b',0,0,1,1) g_ui.leaderboard('a',nil,-1) g_ui.endWindow()",
		  "g_ui.beginWindow('b',0,0,1,1) g_ui.leaderboard('a',1) g_ui.leaderboard('b',1) g_ui.endWindow()",
		  "g_ui.pushStyleVar('Alpha',0/0)", "g_ui.beginWindow('a',0,0,1,1) g_ui.button('a','x') g_ui.endWindow()"}) {
		SceneRuntime runtime;
		SceneGraph graph;
		ASSERT_NE(InvalidNodeId, addData(graph, "Title", "image/png", "image", ""));
		ASSERT_TRUE(graph.setScript(core::String::format("function tick() %s end", code)));
		runtime.setScriptEnabled(graph, true);
		EXPECT_FALSE(runtime.tick(graph, 0.016)) << code;
		EXPECT_FALSE(runtime.error().empty()) << code;
		EXPECT_TRUE(runtime.hud().ui.empty());
	}
}

TEST_F(SceneGraphScriptTest, testSceneScriptHudPublishesOncePerUpdate) {
	scenegraph::SceneRuntime runtime;
	SceneGraph graph;
	ASSERT_TRUE(graph.setScript(R"(
		local step = 0
		function tick()
			step = step + 1
			local position = g_vec2.new(12, 24)
			local from = g_vec3.new(0, 1, 0)
			local to = g_vec3.new(step, 1, 0)
			local color = g_vec4.new(1, 0.5, 0, 1)
			local a, b, c = g_vec2.new(0, 0), g_vec2.new(1, 0), g_vec2.new(1, 2)
			if step == 1 then
				assert(g_hud.text(position, 'first step'))
				g_hud.fogOfWar(from, g_vec3.new(2,7,2), 2, 1, 2, string.char(0, 128, 255, 0))
				assert(g_hud.worldLine(from, to, color))
				assert(g_hud.worldPolygon(from, to, color, a, b, c))
			elseif step == 2 then
				assert(g_hud.text(position, 'second step'))
				assert(g_hud.worldLine(from, to))
				assert(g_hud.worldPolygon(from, to, color, a, b, c, g_vec2.new(0, 2)))
				for i = 1, 254 do assert(g_hud.worldLine(from, to)) end
				assert(not g_hud.worldPolygon(from, to, color, a, b, c))
				assert(not g_hud.worldLine(from, to))
			elseif step == 4 then
				assert(g_hud.text(position, 'discarded'))
				g_hud.worldLine(from, g_vec3.new(math.huge, 1, 0))
			end
		end
	)"));
	runtime.setScriptEnabled(graph, true);
	graph.physics().setEnabled(true);
	graph.markClean();

	constexpr double Step = 1.0 / 60.0;
	ASSERT_TRUE(runtime.tick(graph, 2 * Step)) << runtime.error().c_str();
	const SceneScriptHud &hud = runtime.hud();
	ASSERT_GT(hud.texts.size(), 0u);
	EXPECT_EQ("first step", hud.texts.front().text);
	ASSERT_EQ(4u, hud.fog.visibility.size());
	EXPECT_EQ(255, hud.fog.visibility[2]);
	ASSERT_GT(hud.worldLines.size(), 0u);
	EXPECT_EQ(math::Vec3f(1.0f, 1.0f, 0.0f), hud.worldLines.front().to);
	EXPECT_EQ(math::Vec4f(1, 0.5f, 0, 1), hud.worldLines.front().color);
	ASSERT_EQ(1u, hud.worldPolygons.size());
	EXPECT_EQ(3, hud.worldPolygons.front().count);
	EXPECT_EQ(math::Vec4f(1, 0.5f, 0, 1), hud.worldPolygons.front().color);
	ASSERT_TRUE(runtime.tick(graph, 0.5 * Step));
	ASSERT_GT(hud.texts.size(), 0u);
	EXPECT_EQ("second step", hud.texts.front().text);
	EXPECT_TRUE(hud.fog.visibility.empty());
	EXPECT_EQ(math::Vec2f(12.0f, 24.0f), hud.texts.front().position);
	ASSERT_GT(hud.worldLines.size(), 0u);
	EXPECT_EQ(math::Vec3f(2.0f, 1.0f, 0.0f), hud.worldLines.front().to);
	ASSERT_EQ(1u, hud.worldPolygons.size());
	EXPECT_EQ(4, hud.worldPolygons.front().count);
	EXPECT_EQ(math::Vec3f(2, 1, 0), hud.worldPolygons.front().toward);
	EXPECT_EQ(math::Vec2f(0, 2), hud.worldPolygons.front().points[3]);
	EXPECT_FALSE(graph.dirty());
	EXPECT_TRUE(runtime.changes().empty());

	ASSERT_TRUE(runtime.tick(graph, 0.5 * Step));
	EXPECT_TRUE(hud.texts.empty());
	EXPECT_TRUE(hud.worldLines.empty());
	EXPECT_TRUE(hud.worldPolygons.empty());
	EXPECT_FALSE(runtime.tick(graph, Step));
	EXPECT_TRUE(hud.texts.empty());
	EXPECT_NE(core::String::npos, runtime.error().find("line endpoint is out of range"));

	ASSERT_TRUE(graph.setScript("function init() g_hud.text(g_vec2.new(0, 0), 'ready') end"));
	runtime.setScriptEnabled(graph, true);
	ASSERT_TRUE(runtime.tick(graph, Step));
	ASSERT_TRUE(runtime.tick(graph, Step));
	ASSERT_GT(hud.texts.size(), 0u);
	EXPECT_EQ("ready", hud.texts.front().text);
	runtime.setScriptEnabled(graph, false);
	EXPECT_TRUE(hud.texts.empty());
}

TEST_F(SceneGraphScriptTest, testPhysicsRejectsInvalidImpulses) {
	scenegraph::SceneRuntime runtime;
	SceneGraph sceneGraph;
	const int id = addModelNode(sceneGraph);
	ASSERT_NE(InvalidNodeId, id);
	ASSERT_TRUE(sceneGraph.setScript(R"(
		function init()
			local node = g_scenegraph.get()
			assert(node:physicsBodyType() == "none")
			assert(node:physicsBodyType("static") == "static")
			node:applyImpulse(1, 0, 0)
		end
	)"));
	runtime.setScriptEnabled(sceneGraph, true);
	sceneGraph.physics().setEnabled(true);
	EXPECT_FALSE(runtime.tick(sceneGraph, 1.0 / 60, 0, 0));
	EXPECT_EQ(nullptr, sceneGraph.physics().body(id));

	sceneGraph.node(id).setPhysicsBodyType(PhysicsBodyType::Kinematic);
	ASSERT_TRUE(sceneGraph.setScript("function init() g_scenegraph.get():applyImpulse(0/0, 0, 0) end"));
	runtime.setScriptEnabled(sceneGraph, true);
	EXPECT_FALSE(runtime.tick(sceneGraph, 1.0 / 60, 0, 0));
	ASSERT_NE(nullptr, sceneGraph.physics().body(id));
	EXPECT_FLOAT_EQ(0.0f, sceneGraph.physics().body(id)->velocity.x);
}

TEST_F(SceneGraphScriptTest, testRaycastUsesCurrentWorldTransformsAndModelReferences) {
	scenegraph::SceneRuntime runtime;
	SceneGraph sceneGraph;
	const int sourceId = addModelNode(sceneGraph);
	ASSERT_NE(InvalidNodeId, sourceId);
	SceneGraphNode &source = sceneGraph.node(sourceId);
	source.volume()->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	source.setVisible(false);

	SceneGraphNode far(SceneGraphNodeType::ModelReference);
	ASSERT_TRUE(far.setReference(source));
	far.transform().setLocalTranslation(math::Vec3f(16.0f, 0.0f, 1.0f));
	ASSERT_NE(InvalidNodeId, sceneGraph.emplace(core::move(far)));

	SceneGraphNode group(SceneGraphNodeType::Group);
	group.transform().setLocalTranslation(math::Vec3f(10.0f, 0.0f, 0.0f));
	SceneGraphTransform later;
	later.setLocalTranslation(math::Vec3f(12.0f, 0.0f, 0.0f));
	const KeyFrameIndex key = group.addKeyFrame(10);
	ASSERT_NE(InvalidKeyFrame, key);
	group.setTransform(key, later);
	const int groupId = sceneGraph.emplace(core::move(group));
	ASSERT_NE(InvalidNodeId, groupId);

	SceneGraphNode near(SceneGraphNodeType::ModelReference);
	ASSERT_TRUE(near.setReference(sceneGraph.node(sourceId)));
	near.setPivot(math::Vec3f(0.25f, 0.0f, 0.0f));
	near.transform().setLocalOrientation(math::angleAxis(math::radians(90.0f), math::Vec3f(0.0f, 1.0f, 0.0f)));
	near.transform().setLocalScale(math::Vec3f(2.0f, 1.0f, 1.0f));
	const int nearId = sceneGraph.emplace(core::move(near), groupId);
	ASSERT_NE(InvalidNodeId, nearId);
	sceneGraph.updateTransforms();

	ASSERT_TRUE(sceneGraph.setScript(R"(
		function tick(dt, now, frame)
			local id, fraction, x, y, z, nx, ny, nz = g_scenegraph.raycast(0, 0.5, 1.5, 20, 0.5, 1.5)
			local expected = frame == 0 and 10 or 12
			assert(id and math.abs(fraction - expected / 20) < 0.001)
			assert(math.abs(x - expected) < 0.001 and y == 0.5 and z == 1.5)
			assert(math.abs(nx + 1) < 0.001 and math.abs(ny) < 0.001 and math.abs(nz) < 0.001)
			local other, _, farX = g_scenegraph.raycast(0, 0.5, 1.5, 20, 0.5, 1.5, id)
			assert(other and other ~= id and math.abs(farX - 16) < 0.001)
			local box = g_scenegraph.queryAABB(15, 0, 0, 21, 4, 6)
			assert(#box == (frame == 0 and 1 or 2))
			assert(box[1] == other or box[2] == other)
			assert(#g_scenegraph.queryAABB(15, 10, 0, 21, 12, 6) == 0)
			assert(#g_scenegraph.querySphere(21, -1, 1, 1) == 0)
			assert(g_scenegraph.querySphere(21, 0, 1, 1)[1] == other)
			assert(g_scenegraph.raycast(0, 4, 1.5, 20, 4, 1.5) == nil)
			g_scenegraph.get(g_scenegraph.modelIds()[1]):setProperty('hit', tostring(id))
		end
	)"));
	runtime.setScriptEnabled(sceneGraph, true);
	ASSERT_TRUE(runtime.tick(sceneGraph, 0.016, 0.016, 0)) << runtime.error().c_str();
	EXPECT_EQ(core::string::toString(nearId), sceneGraph.node(sourceId).property("hit"));
	ASSERT_TRUE(runtime.tick(sceneGraph, 0.016, 0.032, 10)) << runtime.error().c_str();

	sceneGraph.node(nearId).setProperty("collision", "false");
	ASSERT_TRUE(sceneGraph.setScript(R"(
		function tick()
			local id, _, x = g_scenegraph.raycast(0, 0.5, 1.5, 20, 0.5, 1.5)
			assert(id and math.abs(x - 16) < 0.001)
			local _, fraction, _, _, _, nx = g_scenegraph.raycast(16.5, 0.5, 1.5, 20, 0.5, 1.5)
			assert(fraction == 0 and nx == 0)

			local volume = g_scenegraph.getByName("model"):volume()
			volume:setVoxel(2, 0, 0, 1)
			local hit = assert(volume:trace(5, 0.5, 0.5, -1, 0.5, 0.5))
			assert(hit.x == 2 and hit.y == 0 and hit.z == 0)
			assert(volume:trace(5, 1.5, 0.5, -1, 1.5, 0.5) == nil)
			assert(volume:visibilityMask(5, 0.5, 0.5, 4, 0.5, 0.5, -1, 0.5, 0.5, 5, 2, 0.5) == 5)
			assert(volume:visibilityMask(2.5, 0.5, 0.5, 5, 0.5, 0.5) == 0)
			local targets = {}
			for i = 1, 63 * 3 do targets[i] = 5 end
			assert(volume:visibilityMask(5, 5, 5, table.unpack(targets)) == math.maxinteger)
		end
	)"));
	runtime.setScriptEnabled(sceneGraph, true);
	EXPECT_TRUE(runtime.tick(sceneGraph, 0.016, 0.048, 10)) << runtime.error().c_str();
}

TEST_F(SceneGraphScriptTest, testChangedNodeLimit) {
	SceneRuntime runtime;
	SceneGraph graph;
	for (int i = 0; i < 33; ++i) {
		ASSERT_NE(InvalidNodeId, addModelNode(graph));
	}
	ASSERT_TRUE(graph.setScript(R"(
		function tick(_, now)
			for i = 1, 33 do
				g_scenegraph.get(i):setLocalPosition(i, now, 0)
			end
		end
	)"));
	runtime.setScriptEnabled(graph, true);
	util::ScopedVarChange limit(cfg::SceneScriptMaxChangedNodes, 33);
	ASSERT_TRUE(runtime.tick(graph, 0.016, 1.0)) << runtime.error().c_str();
	EXPECT_EQ(33u, runtime.changes().size());
	core::getVar(cfg::SceneScriptMaxChangedNodes)->setVal(32);
	EXPECT_FALSE(runtime.tick(graph, 0.016, 2.0));
	EXPECT_TRUE(runtime.error().contains("g_scriptmaxchangednodes=32"));

	core::getVar(cfg::SceneScriptMaxChangedNodes)->setVal(1);
	ASSERT_TRUE(graph.setScript(R"(
		function tick()
			g_scenegraph.get(1):setLocalPosition(0, 0, 0)
			g_scenegraph.new("extra", "Point", true, 0)
		end
	)"));
	runtime.setScriptEnabled(graph, true);
	EXPECT_FALSE(runtime.tick(graph, 0.016, 3.0));
	EXPECT_TRUE(runtime.error().contains("beyond the update limit"));
	EXPECT_EQ(nullptr, graph.findNodeByName("extra"));
}

TEST_F(SceneGraphScriptTest, testWalkPath) {
	SceneRuntime runtime;
	SceneGraph graph;
	ASSERT_NE(InvalidNodeId, addModelNode(graph));
	ASSERT_TRUE(graph.setScript(R"(
		function tick()
			local v = g_scenegraph.getByName("model"):volume()
			for x = 0, 3 do
				for z = 0, 3 do v:setVoxel(x, 0, z, 1) end
			end
			local a, b = {x=1,y=1,z=1}, {x=2,y=1,z=2}
			assert(not v:walkPath(a, b, 2, 0, {}, 3, 2, 1))
			assert(#v:walkPath(a, b, 2, 0, {}, 3, 2) == 2)
			local blocked = {{x=2,y=1,z=1}}
			assert(not v:walkPath(a, b, 2, 0, blocked, 3, 2))
			local path = assert(v:walkPath(a, b, 2, 0, blocked, 4, 2))
			assert(#path == 3 and path[2].x == 1 and path[2].z == 2)
			assert(#v:walkPath(a, b, 2, 1, {}) == 2)
			assert(not v:walkPath(a, b, 2, 1, blocked))

			v:setVoxel(2, 1, 1, 1)
			assert(not v:walkPath(a, b, 2, 1, {}))
			local step = {x=2,y=2,z=1}
			assert(#v:walkPath(a, step, 2, 0, {}) == 2)
			v:setVoxel(1, 3, 1, 1)
			assert(not v:walkPath(a, step, 2, 0, {}, 2, 2))
		end
	)"));
	runtime.setScriptEnabled(graph, true);
	ASSERT_TRUE(runtime.tick(graph, 0.016, 0.016, 0)) << runtime.error().c_str();
}

TEST_F(SceneGraphScriptTest, testRaycastBoundsInputAndWork) {
	scenegraph::SceneRuntime runtime;
	SceneGraph sceneGraph;
	ASSERT_NE(InvalidNodeId, addModelNode(sceneGraph));
	ASSERT_TRUE(sceneGraph.setScript("function tick() g_scenegraph.raycast(0/0, 0, 0, 1, 0, 0) end"));
	runtime.setScriptEnabled(sceneGraph, true);
	EXPECT_FALSE(runtime.tick(sceneGraph, 0.016, 0.016, 0));
	EXPECT_TRUE(runtime.error().contains("ray coordinate is out of range"));

	ASSERT_TRUE(sceneGraph.setScript(R"(
		function tick()
			local targets = {}
			for i = 1, 64 * 3 do targets[i] = 0 end
			g_scenegraph.getByName("model"):volume():visibilityMask(0, 0, 0, table.unpack(targets))
		end
	)"));
	runtime.setScriptEnabled(sceneGraph, true);
	EXPECT_FALSE(runtime.tick(sceneGraph, 0.016, 0.016, 0));
	EXPECT_TRUE(runtime.error().contains("mask capacity"));

	ASSERT_TRUE(sceneGraph.setScript(R"(
		function tick()
			for i = 1, 20000 do
				assert(g_scenegraph.raycast(-1, 0.5, 0.5, 5, 0.5, 0.5) == nil)
			end
		end
	)"));
	runtime.setScriptEnabled(sceneGraph, true);
	EXPECT_FALSE(runtime.tick(sceneGraph, 0.016, 0.032, 0));
	EXPECT_TRUE(runtime.error().contains("Scene script query budget exceeded"));
}

TEST_F(SceneGraphScriptTest, testPhysicsBindingsForModelReference) {
	scenegraph::SceneRuntime runtime;
	SceneGraph graph;
	const int sourceId = addModelNode(graph);
	ASSERT_NE(InvalidNodeId, sourceId);
	SceneGraphNode &source = graph.node(sourceId);
	source.volume()->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	SceneGraphNode reference(SceneGraphNodeType::ModelReference);
	ASSERT_TRUE(reference.setReference(source));
	reference.setPhysicsBodyType(PhysicsBodyType::Kinematic);
	reference.transform().setLocalTranslation(math::Vec3f(5.0f, 4.0f, 0.0f));
	const int referenceId = graph.emplace(core::move(reference));
	ASSERT_NE(InvalidNodeId, referenceId);
	graph.updateTransforms();

	ASSERT_TRUE(graph.setScript(R"(
		function init()
			local models = g_scenegraph.modelIds()
			assert(#g_scenegraph.nodeIds() == 2)
			local instances = g_scenegraph.modelIds(true)
			assert(#models == 1 and #instances == 2 and models[1] == instances[1])
			local body = g_scenegraph.get(instances[2])
			assert(body:id() == instances[2] and body:physicsBodyType() == "kinematic")
			assert(body:volume() == nil and body:palette() == nil)
			assert(body:isReference() and body:referenceId() == models[1])
			assert(body:physicsState() == 5)
			assert(body:physicsMass(2) == 2)
			assert(body:physicsBounciness(0.5) == 0.5)
			body:applyImpulse(12, 0, 0)
		end
	)"));
	runtime.setScriptEnabled(graph, true);
	graph.physics().setEnabled(true);
	ASSERT_TRUE(runtime.tick(graph, 1.0 / 60.0)) << runtime.error().c_str();
	const KinematicBody *body = graph.physics().body(referenceId);
	ASSERT_NE(nullptr, body);
	EXPECT_FLOAT_EQ(6.0f, body->velocity.x);
	EXPECT_EQ(nullptr, graph.physics().body(sourceId));
	EXPECT_FLOAT_EQ(1.0f, graph.node(sourceId).physicsMass());
}

TEST_F(SceneGraphScriptTest, testPropertiesOnAllNodeTypes) {
	SceneGraph graph;
	SceneRuntime runtime;
	const int model = addModelNode(graph);
	ASSERT_NE(InvalidNodeId, model);
	SceneGraphNode reference(SceneGraphNodeType::ModelReference);
	ASSERT_TRUE(reference.setReference(graph.node(model)));
	ASSERT_NE(InvalidNodeId, graph.emplace(core::move(reference)));
	for (SceneGraphNodeType type : {SceneGraphNodeType::Group, SceneGraphNodeType::Camera, SceneGraphNodeType::Point,
								   SceneGraphNodeType::ParticleEmitter, SceneGraphNodeType::Light}) {
		ASSERT_NE(InvalidNodeId, graph.emplace(SceneGraphNode(type)));
	}
	ASSERT_TRUE(graph.setScript(R"(
		function tick()
			local id = 0
			while g_scenegraph.get(id) do
				local node = g_scenegraph.get(id)
				assert(node:setProperty("test", "value"))
				assert(not node:setProperty("test", "value"))
				assert(node:property("test") == "value")
				id = id + 1
			end
		end
	)"));
	runtime.setScriptEnabled(graph, true);
	ASSERT_TRUE(runtime.tick(graph, 0.016)) << runtime.error().c_str();
	for (const auto *entry : graph.nodes()) {
		EXPECT_EQ("value", entry->value.property("test"));
		const auto change = runtime.changes().find(entry->key);
		ASSERT_NE(runtime.changes().end(), change);
		EXPECT_TRUE(change->value.properties);
	}
}

TEST_F(SceneGraphScriptTest, testPropertyChangeCannotApproveModule) {
	SceneGraph graph;
	SceneRuntime runtime;
	ASSERT_NE(InvalidNodeId, addData(graph, "payload", io::format::lua()->mimeType(), "return {}", "data"));
	ASSERT_TRUE(graph.setScript(R"(
		g_scenegraph.getByName("payload"):setProperty("role", "scene-module")
		g_scenegraph.module("payload")
	)"));
	runtime.setScriptEnabled(graph, true);
	EXPECT_FALSE(runtime.tick(graph, 0.016));
	EXPECT_TRUE(runtime.error().contains("requires approval")) << runtime.error().c_str();
	EXPECT_FALSE(runtime.scriptEnabled(graph));
}

TEST_F(SceneGraphScriptTest, testSceneNodeLookup) {
	scenegraph::SceneRuntime runtime;
	SceneGraph graph;
	SceneGraphNode group(SceneGraphNodeType::Group);
	group.setName("Actors");
	const int groupId = graph.emplace(core::move(group));
	ASSERT_NE(InvalidNodeId, groupId);
	SceneGraphNode subgroup(SceneGraphNodeType::Group);
	subgroup.setName("Route");
	const int subgroupId = graph.emplace(core::move(subgroup), groupId);
	ASSERT_NE(InvalidNodeId, subgroupId);
	SceneGraphNode point(SceneGraphNodeType::Point);
	point.setName("Start");
	point.setProperty(PropRole, "waypoint");
	ASSERT_NE(InvalidNodeId, graph.emplace(core::move(point), subgroupId));
	ASSERT_TRUE(graph.setScript(R"(
		function tick()
			local group = assert(g_scenegraph.getByName("Actors"))
			assert(g_scenegraph.removeAnimation == nil)
			assert(group.removeProperty == nil and group:isGroup() and group:referenceId() == nil)
			assert(g_scenegraph.get(group:id()):name() == "Actors")
			assert(g_scenegraph.getByUUID(group:uuid()):id() == group:id())
			assert(g_scenegraph.getByName("missing") == nil)
			assert(g_scenegraph.get(99999) == nil and g_scenegraph.get(-1) == nil)
			assert(group:property("missing") == nil)
			assert(g_scenegraph.getByUUID("invalid") == nil)
			local direct = group:childIds()
			assert(#direct == 1 and g_scenegraph.get(direct[1]):name() == "Route")
			assert(g_scenegraph.get(direct[1]):parentId() == group:id())
			assert(#group:childIds("waypoint") == 0)
			local descendants = group:childIds(nil, true)
			assert(#descendants == 2 and descendants[1] == direct[1])
			local waypoints = group:childIds("waypoint", true)
			assert(#waypoints == 1 and waypoints[1] == descendants[2])
			assert(g_scenegraph.get(waypoints[1]):name() == "Start")
		end
	)"));
	runtime.setScriptEnabled(graph, true);
	ASSERT_TRUE(runtime.tick(graph, 0.016)) << runtime.error().c_str();
}

TEST_F(SceneGraphScriptTest, testPhysicsCollidesWithThinTransformedReference) {
	scenegraph::SceneRuntime runtime;
	SceneGraph sceneGraph;
	const int modelId = addModelNode(sceneGraph);
	ASSERT_NE(InvalidNodeId, modelId);
	SceneGraphNode &model = sceneGraph.node(modelId);
	model.setPhysicsBodyType(PhysicsBodyType::Kinematic);
	model.volume()->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	model.transform().setLocalTranslation(math::Vec3f(10.5f, 0.1f, 1.5f));
	model.transform().setLocalScale(math::Vec3f(2.0f, 1.0f, 1.0f));
	const int sourceId = addModelNode(sceneGraph, "wall source");
	ASSERT_NE(InvalidNodeId, sourceId);
	SceneGraphNode &source = sceneGraph.node(sourceId);
	source.volume()->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	source.setVisible(false);

	SceneGraphNode wall(SceneGraphNodeType::ModelReference);
	ASSERT_TRUE(wall.setReference(source));
	wall.setPhysicsBodyType(PhysicsBodyType::Static);
	wall.transform().setLocalTranslation(math::Vec3f(13.22f, 0.0f, 2.0f));
	wall.transform().setLocalOrientation(math::angleAxis(math::radians(90.0f), math::Vec3f(0.0f, 1.0f, 0.0f)));
	wall.transform().setLocalScale(math::Vec3f(1.0f, 1.0f, 0.02f));
	ASSERT_NE(InvalidNodeId, sceneGraph.emplace(core::move(wall)));
	sceneGraph.updateTransforms();

	ASSERT_TRUE(sceneGraph.setScript(R"(
		function init()
			local model = g_scenegraph.get(g_scenegraph.modelIds()[1])
			assert(model:physicsBounciness(0.5) == 0.5)
			assert(model:physicsBounciness() == 0.5)
			model:applyImpulse(48, 0, 0)
		end
	)"));
	runtime.setScriptEnabled(sceneGraph, true);
	sceneGraph.physics().setEnabled(true);
	for (int step = 0; step < 6; ++step) {
		ASSERT_TRUE(runtime.tick(sceneGraph, 1.0 / 60, 0, 0)) << runtime.error().c_str();
	}
	const float x = sceneGraph.transformForFrame(sceneGraph.node(modelId), 0).worldTranslation().x;
	EXPECT_LT(x, 10.5f);
	const KinematicBody *body = sceneGraph.physics().body(modelId);
	ASSERT_NE(nullptr, body);
	EXPECT_FLOAT_EQ(-24.0f, body->velocity.x);
}

TEST_F(SceneGraphScriptTest, testMapSlot) {
	SceneRuntime runtime;
	SceneGraph scene, staged;
	const int id = addModelNode(scene);
	SceneGraphNode &model = staged.node(addModelNode(staged));
	model.setProperty("layout", "abc");
	model.volume()->setVoxel(1, 1, 1, voxel::createVoxel(model.palette(), 1));
	SceneScriptMap map;
	ASSERT_TRUE(scene.setScript(R"(
		function tick()
			assert(g_http.getAsync and g_http.postAsync)
			for _,key in ipairs({"", "../x", "https://x", "x%00", "x"..string.char(0), string.rep("a",65)}) do
				assert(select(2,g_http.getMap(key)) == "invalid")
			end
			local data,status = g_http.getMap("test-1")
			assert(select(2,g_http.getMap("other")) == "busy")
			local target = g_scenegraph.getByName("model")
			if status == "pending" then assert(not g_http.applyMap(target))
			elseif status == "failed" then g_http.cancelMap()
			else
				assert(data == "abc" and g_http.applyMap(target))
				assert(not g_http.applyMap(target))
			end
		end
	)"));
	runtime.setScriptEnabled(scene, true);
	runtime.input().allowHttp = true;
	runtime.input().map = &map;
	ASSERT_TRUE(runtime.tick(scene, 0.016, 0.016, 0)) << runtime.error();
	ASSERT_EQ("test-1", map.key);
	map.state = SceneScriptMap::State::Failed;
	ASSERT_TRUE(runtime.tick(scene, 0.016, 0.032, 0));
	ASSERT_EQ(SceneScriptMap::State::Idle, map.state);
	map.key = "test-1";
	map.model = &model;
	map.state = SceneScriptMap::State::Ready;
	ASSERT_TRUE(runtime.tick(scene, 0.016, 0.048, 0)) << runtime.error();
	EXPECT_EQ(SceneScriptMap::State::Idle, map.state);
	EXPECT_EQ(1, scene.node(id).volume()->voxel(1, 1, 1).getColor());
}

TEST_F(SceneGraphScriptTest, testSceneHttp) {
	SceneRuntime runtime;
	SceneGraph scene;
	addModelNode(scene);
	ASSERT_TRUE(scene.setScript(R"(
		local request
		function init()
			assert(g_http.get and g_http.post and g_http.patch)
			assert(g_http.postAsync and g_http.patchAsync and g_http.applyMap and g_http.cancelMap)
			assert(select(2, g_http.getMap("test")) == "unavailable")
			assert(not g_io and not g_sys and not g_cmd)
			request = g_http.getAsync("http://127.0.0.1:1/")
		end
		function tick()
			if request:ready() then
				local stream, headers, status, ok = request:response()
				assert(not ok and status == 0 and type(headers) == "table")
				assert(stream:size() == 0 and stream:readString() == "")
				g_scenegraph.addData("done", "text/plain", "done")
			end
		end
	)"));
	runtime.setScriptEnabled(scene, true);
	runtime.input().allowHttp = true;
	for (int i = 0; i < 1000 && !scene.rootDataNode("done"); ++i) {
		http::update();
		ASSERT_TRUE(runtime.tick(scene, 0.016)) << runtime.error();
		wait(5);
	}
	ASSERT_NE(nullptr, scene.rootDataNode("done"));
}

TEST_F(SceneGraphScriptTest, testTickSandboxed) {
	scenegraph::SceneRuntime runtime;
	SceneGraph sceneGraph;
	const int nodeId = addModelNode(sceneGraph);
	ASSERT_NE(InvalidNodeId, nodeId);

	const core::String script = R"(
		function tick(dt, now, frame)
			local blocked = (io == nil) and (os == nil) and (debug == nil) and (package == nil)
				and (g_cmd == nil) and (g_io == nil) and (g_sys == nil)
				and not (g_http.get or g_http.post or g_http.patch or g_http.getAsync or g_http.postAsync or g_http.patchAsync)
				and select(2, g_http.getMap("test")) == "unavailable"
				and (require == nil) and (ioloader == nil) and (load == nil)
				and (dofile == nil) and (loadfile == nil) and (coroutine == nil)
				and (pcall == nil)
				and (g_scenegraph.get():palette().save == nil)
			local node = g_scenegraph.get(g_scenegraph.modelIds()[1])
			local child = g_scenegraph.new("child", "Point", true, node:id())
			assert(g_scenegraph.getByName("child"):id() == child:id())
			node:setProperty("sandboxed", blocked and "true" or "false")
			assert(not node:setProperty("sandboxed", node:property("sandboxed")))
		end
	)";
	ASSERT_TRUE(sceneGraph.setScript(script));
	runtime.setScriptEnabled(sceneGraph, true);
	ASSERT_TRUE(runtime.tick(sceneGraph, 0.016, 0.016, 0));
	EXPECT_EQ("true", sceneGraph.node(nodeId).property("sandboxed"));
}

TEST_F(SceneGraphScriptTest, testMoveSceneGraphPreservesScript) {
	scenegraph::SceneRuntime runtime;
	SceneGraph src;
	addModelNode(src);
	ASSERT_TRUE(src.setScript("function tick(dt, now, frame)\nend\n"));
	runtime.setScriptEnabled(src, true);
	ASSERT_TRUE(runtime.tick(src, 0.016, 0.016, 0));

	SceneGraph dst(core::move(src));
	EXPECT_TRUE(dst.hasScript());
	EXPECT_FALSE(runtime.scriptEnabled(dst));
	EXPECT_FALSE(runtime.tick(dst, 0.016, 0.032, 1));
	runtime.setScriptEnabled(dst, true);
	EXPECT_TRUE(runtime.tick(dst, 0.016, 0.048, 2));
	EXPECT_TRUE(runtime.error().empty());

	dst = dst.snapshot();
	EXPECT_FALSE(runtime.scriptEnabled(dst));
	EXPECT_FALSE(runtime.tick(dst, 0.016));
}

TEST_F(SceneGraphScriptTest, testScriptApprovalRequiresUniqueScriptAfterRoleChange) {
	scenegraph::SceneRuntime runtime;
	SceneGraph graph;
	const core::String source = "function tick() end";
	ASSERT_TRUE(graph.setScript(source));
	const int extra = addData(graph, "extra", io::format::lua()->mimeType(), source, "data");
	ASSERT_NE(InvalidNodeId, extra);
	runtime.setScriptEnabled(graph, true);
	ASSERT_TRUE(runtime.scriptEnabled(graph));
	graph.node(extra).setProperty(PropRole, "scene-script");
	EXPECT_FALSE(runtime.scriptEnabled(graph));
	EXPECT_FALSE(runtime.tick(graph, 0.016));
}

TEST_F(SceneGraphScriptTest, testBehaviourTreeLifecycle) {
	SceneRuntime runtime;
	SceneGraph graph;
	ASSERT_TRUE(graph.setScript(R"(
		local bt = g_scenegraph.module("ai.tree")
		local aborted, finished = 0, 0
		local task = bt.action("task", function(_, dt, memory)
			memory.t = (memory.t or 0) + dt
			return memory.t >= 1 and bt.SUCCESS or bt.RUNNING
		end, {
			onEnter = function(b) b.started = (b.started or 0) + 1 end,
			onAbort = function(b, memory)
				assert(memory.t == 0.5)
				b.pose, aborted = nil, aborted + 1
			end,
			onExit = function(_, _, status) assert(status == bt.SUCCESS) finished = finished + 1 end
		})
		local yes = bt.condition("yes", function() return true end)
		local no = bt.fail(yes)
		local flee = bt.action("flee", function(b) b.pose = "flee" return bt.SUCCESS end)
		local function danger(b) return b.danger end
		local root = bt.reactiveSelector {
			bt.guard(function() return true end, bt.guard(danger, flee)),
			bt.probabilitySelector({0, 1}, {no, task})
		}
		local a, b = bt.agent("a", root), bt.agent("b", root)
		function tick()
			assert(a:tick(0.5) == bt.RUNNING and b:tick(0.5) == bt.RUNNING)
			a.board.danger = true
			assert(a:tick(0.5) == bt.SUCCESS and aborted == 1 and a.board.pose == "flee")
			assert(b:tick(0.5) == bt.SUCCESS and b.board.started == 1 and finished == 1)
			a:setTree(bt.selector {bt.condition("danger", danger), task})
			a.board.danger = false
			assert(a:tick(0.5) == bt.RUNNING)
			a.board.danger = true
			assert(a:tick(0.5) == bt.SUCCESS and a.board.started == 2 and finished == 2)
			a:setTree(bt.sequence {bt.invert(no), bt.succeed(no)})
			assert(a:tick(0) == bt.SUCCESS)
			a:setTree(bt.parallel({task, yes}, 1))
			assert(a:tick(0.5) == bt.SUCCESS and aborted == 2)
			a:setTree(bt.parallel({task, no}, 2))
			assert(a:tick(0.5) == bt.FAILURE and aborted == 3)
			a:setTree(bt.parallel {task, no})
			assert(a:tick(0.5) == bt.RUNNING and a:tick(0.5) == bt.SUCCESS)
			a:setTree(bt.randomSelector {yes, no, task})
			assert(a:tick(0.5) == bt.RUNNING)
			a:reset()
			assert(aborted == 4)
			a:setTree(bt.limit(1, no))
			assert(a:tick(0) == bt.FAILURE and a:tick(0) == bt.SUCCESS)
			a:reset()
			assert(a:tick(0) == bt.FAILURE)
			a:setTree(bt.cooldown(1, yes))
			assert(a:tick(0) == bt.SUCCESS and a:tick(0.5) == bt.BLOCKED and a:tick(0.5) == bt.SUCCESS)
		end
	)"));
	runtime.setScriptEnabled(graph, true);
	ASSERT_TRUE(runtime.tick(graph, 0.1)) << runtime.error().c_str();

	ASSERT_TRUE(graph.setScript(R"(
		local bt = g_scenegraph.module("ai.tree")
		local a = bt.agent("bad", bt.action("missing result", function() end))
		function tick(dt) a:tick(dt) end
	)"));
	runtime.setScriptEnabled(graph, true);
	EXPECT_FALSE(runtime.tick(graph, 0.5));
	EXPECT_TRUE(runtime.error().contains("invalid action result for missing result"));
}

TEST_F(SceneGraphScriptTest, testBehaviourTreeResources) {
	SceneRuntime runtime;
	SceneGraph graph;
	ASSERT_TRUE(graph.setScript(R"lua(
		local bt = g_scenegraph.module("ai.tree")
		local shoot = bt.action("shoot", function(b, _, memory)
			memory.frames = (memory.frames or 0) + 1
			b.shots = memory.frames
			return bt.RUNNING
		end, {
			resources = {"arms", "weapon"}, priority = 5,
			onEnter = function(b) b.starts = (b.starts or 0) + 1 end,
			onAbort = function(b) b.aborts = (b.aborts or 0) + 1 end
		})
		local reload = bt.guard(function(b) return b.reload end, bt.action("reload", function(b)
			b.reload = false
			return bt.SUCCESS
		end, {
			resources = {"weapon"}, priority = 10,
			onEnter = function(b) assert(b.aborts == 1) end
		}))
		local wave = bt.action("wave", function(b)
			b.waves = (b.waves or 0) + 1
			return bt.SUCCESS
		end, {resources = {"arms"}})
		local root = bt.parallel {shoot, wave, bt.sequence {reload}}
		local a, b = bt.agent("guard", root), bt.agent("scout", root)
		function tick()
			if a.ticks > 0 then return end
			assert(a:tick(1) == bt.RUNNING and a.board.starts == 1 and not a.board.waves)
			assert(a:tick(1) == bt.RUNNING and a.board.shots == 2)
			a.board.reload = true
			assert(a:tick(1) == bt.SUCCESS and a.board.starts == 1 and a.board.aborts == 1)
			assert(a.nodes[2].status == bt.BLOCKED and a.board.waves == 1)
			assert(b:tick(1) == bt.RUNNING and b.board.shots == 1)
			assert(a:tick(1) == bt.RUNNING and a.board.starts == 2 and a.board.shots == 1)
			a:reset()
			assert(a.board.aborts == 2 and a:tick(1) == bt.RUNNING)
			local pay = bt.action("pay", function(board)
				assert(not board.paid)
				board.paid = true
				return bt.SUCCESS
			end)
			a:setTree(bt.parallel({wave, bt.sequence {pay, bt.succeed(wave), wave}}, 2))
			assert(a.board.aborts == 3 and a:tick(1) == bt.RUNNING and a.board.waves == 2)
			assert(a:tick(1) == bt.SUCCESS and a.board.waves == 4)
			local busy = bt.guard(function(board) return board.busy end, bt.action("use arms", function()
				return bt.FAILURE
			end, {resources = {"arms"}, priority = 1}))
			a:setTree(bt.parallel {wave, busy})
			a.board.busy = true
			assert(a:tick(1) == bt.SUCCESS and a.board.waves == 4)
			a.board.busy = false
			assert(a:tick(1) == bt.SUCCESS and a.board.waves == 5)
			a:setTree(bt.parallel {bt.parallel({shoot, bt.wait(0)}, 1), wave})
			assert(a:tick(1) == bt.SUCCESS and a.board.waves == 5 and a.board.aborts == 4)
			a:setTree(bt.randomSelector {wave, shoot})
			assert(a:tick(1) == bt.RUNNING and a.board.waves == 5)
			assert(a.nodes[2].status == bt.BLOCKED)
		end
	)lua"));
	runtime.setScriptEnabled(graph, true);
	ASSERT_TRUE(runtime.tick(graph, 0.1)) << runtime.error().c_str();
	runtime.aiDebugger().request = "snapshot 1";
	ASSERT_TRUE(runtime.tick(graph, 0.1)) << runtime.error().c_str();
	EXPECT_TRUE(runtime.aiDebugger().response.contains("arms held by #"));
}

TEST_F(SceneGraphScriptTest, testBehaviourTreeZone) {
	SceneRuntime runtime;
	SceneGraph graph;
	ASSERT_TRUE(graph.setScript(R"(
		local bt = g_scenegraph.module("ai.tree")
		local f = g_scenegraph.module("ai.filter")
		local c = g_scenegraph.module("ai.condition")
		local z = g_scenegraph.module("ai.zone").new("test")
		local function add(x)
			local agent = bt.agent("member", bt.wait(1), {position = g_vec3.new(x, 0, 0)})
			assert(z:add(agent) and not z:add(agent))
			return agent
		end
		function tick()
			local a, b, d = add(0), add(4), add(12)
			assert(z:join(1, a) and z:join(1, b) and not z:join(1, b))
			assert(z:join(2, b) and z:join(2, d))
			assert(z:center(1).x == 2 and z:leader(1) == a)
			assert(c.inGroup()(nil, b) and c.closeToGroup(1, 2)(nil, b))
			assert(c.isLeader(2)(nil, b) and not c.isLeader(2)(nil, a))
			assert(c.all {c.always, c.negate(c.never)}() and c.any {c.never, c.always}())
			local one, two = f.members(1), f.members(2)
			assert(#f.union {one, two}(a) == 3 and f.intersection {one, two}(a)[1] == b.id)
			assert(f.difference {one, two}(a)[1] == a.id and f.complement(one)(a)[1] == d.id)
			assert(f.first(two)(a)[1] == b.id and f.last(one)(a)[1] == b.id and #f.first(f.empty)(a) == 0)
			assert(#f.random(20, one)(a) == 2 and f.nearby(5)(a)[1] == b.id)
			a.aggro:decay("value", 2)
			a.aggro:add(b.id, 4)
			a.aggro:add(b.id, 2)
			a.aggro:add(d.id, 5)
			a.aggro:decay("ratio", 0.5, 1, d.id)
			assert(c.hasEnemies(2)(nil, a) and a.aggro:highest() == b.id)
			assert(c.filter(f.highestAggro)(nil, a) and a.selection[1] == b.id)
			z:tick(1)
			assert(a.aggro:entries()[1].value == 4 and a.aggro:entries()[2].value == 2.5)
			z:tick(2)
			assert(not c.hasEnemies()(nil, a))
			assert(z:remove(a) and not z:remove(a) and z:leader(1) == b)
			b.aggro:add(d.id, 1)
			b.selection = {d.id}
			z:each(function(member) assert(member == b and z:remove(d) and z:add(d)) end)
			assert(z:destroy(d.id))
			assert(not z:get(d.id) and not b.aggro:highest() and #b.selection == 0)
			z:leaveAll(b)
			assert(not z:center(2) and not z:contains(nil, b))
		end
	)"));
	runtime.setScriptEnabled(graph, true);
	ASSERT_TRUE(runtime.tick(graph, 0.1)) << runtime.error().c_str();
}

TEST_F(SceneGraphScriptTest, testBehaviourTreeSteeringAndFactories) {
	SceneRuntime runtime;
	SceneGraph graph;
	addModelNode(graph, "actor");
	ASSERT_TRUE(graph.setScript(R"lua(
		local bt = g_scenegraph.module("ai.tree")
		local m = g_scenegraph.module("ai.movement")
		local z = g_scenegraph.module("ai.zone").new("arena")
		local l = g_scenegraph.module("ai.loader")
		local actor = g_scenegraph.getByName("actor")
		local a = bt.agent("a", bt.wait(1), {actor = actor, speed = 4})
		local b = bt.agent("b", bt.wait(1), {position = g_vec3.new(10, 0, 0)})
		z:add(a)
		z:add(b)
		z:join(1, b)
		function tick()
			local f = g_scenegraph.module("ai.filter")
			local c = g_scenegraph.module("ai.condition")
			assert(not c.filter(f.chain {f.zone, f.empty, f.all})(a.board, a))
			l.register("node", "Check", function()
				return bt.condition("check", c.filter(f.intersection {f.last(f.zone), f.members(1)}))
			end)
			l.add("move", m.steer(m.weighted({m.group(1), m.selection(true)}, {3, 1})))
			assert(l.names()[1] == "move" and l.load("move"))
			a:setTree(bt.sequence {l.node("Check"), l.node("Subtree{move}", "SelectGroupLeader{1}")})
			assert(a:tick(1) == bt.SUCCESS and actor:localPosition().x == 2)
			a:setTree(m.steer(m.target(g_vec3.new(3, 0, 0))))
			assert(a:tick(1) == bt.SUCCESS and actor:localPosition().x == 3)
			a:setTree(m.steer(m.target(g_vec3.new(4, 0, 0), true)))
			assert(a:tick(1) == bt.SUCCESS and actor:localPosition().x == -1)
			assert(m.selection()(a, 2, 1).x == 2 and m.group(1, true)(a, 2, 1).x == -2)
			assert(not m.selection()(b, 1, 1) and not m.group(99)(b, 1, 1))
			assert(m.wander(0)(b, 2, 1).z == 2)
			l.register("steering", "Forward", function() return m.wander(0) end)
			l.register("filter", "None", function() return function() return {} end end)
			l.register("condition", "OK", function() return function() return true end end)
			assert(not l.condition("None")(b.board, b))
			b:setTree(l.node("Forward", "OK"))
			assert(b:tick(1) == bt.SUCCESS and b.board.position.z == 1)
		end
	)lua"));
	runtime.setScriptEnabled(graph, true);
	ASSERT_TRUE(runtime.tick(graph, 0.1)) << runtime.error().c_str();
}

TEST_F(SceneGraphScriptTest, testBehaviourTreeSceneActions) {
	SceneRuntime runtime;
	SceneGraph graph;
	addModelNode(graph, "actor");
	addModelNode(graph, "target");
	graph.physics().setEnabled(true);
	ASSERT_TRUE(graph.setScript(R"lua(
		local scene = g_scenegraph.module("ai.scene")
		local bt = g_scenegraph.module("ai.tree")
		local actor = g_scenegraph.getByName("actor")
		local target = g_scenegraph.getByName("target")
		local c = g_scenegraph.module("ai.condition")
		local m = g_scenegraph.module("ai.movement")
		local ready = c.property("ready", true)
		local weak = g_scenegraph.module("ai.loader").condition("Property{hp,15,target}")
		local agent = bt.agent("guard", bt.reactiveSequence {
			bt.condition("ready", ready), scene.within(2),
			bt.guard(weak, bt.parallel({scene.moveTo(60, 1), m.steer(m.target(g_vec3.new(-5, 0, 0)))}, 1))
		}, {actor = actor, target = target})
		function fixedTick(dt)
			target:setLocalPosition(1.5, 0, 0)
			assert(not ready({}) and agent:tick(dt) == bt.FAILURE)
			actor:setProperty("ready", "true")
			assert(agent:tick(dt) == bt.BLOCKED)
			target:setProperty("hp", "15")
			assert(agent:tick(dt) == bt.RUNNING and actor:localPosition().x == 1)
			assert(agent:tick(dt) == bt.SUCCESS and actor:localPosition().x == 1.5)
			target:setLocalPosition(4, 0, 0)
			assert(agent:tick(dt) == bt.FAILURE and actor:localPosition().x == 1.5)
		end
	)lua"));
	runtime.setScriptEnabled(graph, true);
	ASSERT_TRUE(runtime.tick(graph, 1.0 / 60.0)) << runtime.error().c_str();
	EXPECT_TRUE(runtime.changes().find(graph.findNodeByName("actor")->id()) != runtime.changes().end());
}

TEST_F(SceneGraphScriptTest, testBehaviourTreeDebuggerLoopback) {
	if (!network::isNetworkSupported()) {
		GTEST_SKIP() << "Native TCP is unavailable";
	}
	const core::SharedPtr<network::MessageTransport> host = core::make_shared<network::MessageTransport>();
	network::MessageTransport client;
	ASSERT_TRUE(host->host(0));
	ASSERT_TRUE(client.connect("127.0.0.1", host->port()));
	SceneRuntime runtime;
	runtime.setAIDebugger(host);
	SceneGraph graph;
	ASSERT_TRUE(graph.setScript(R"(
		local bt = g_scenegraph.module("ai.tree")
		local count = bt.action("count", function(board, dt, memory)
			memory.n = (memory.n or 0) + 1
			board.n = memory.n
			return bt.RUNNING
		end)
		local root = bt.sequence {count, count}
		local loader = g_scenegraph.module("ai.loader")
		loader.add("other", bt.sequence {bt.wait(1), bt.wait(2)})
		loader.add("rest", bt.guard(function() return false end, bt.wait(0.5), "off duty"))
		local a = bt.agent("guard", root)
		local b = bt.agent("scout", root)
		local z = g_scenegraph.module("ai.zone").new("test")
		z:add(a)
		z:add(b)
		a.board.speed, a.board.flag, a.board.title = 4, false, "test"
		a:expose("speed", 0, 10)
		a:expose("flag")
		a:expose("title")
		function tick(dt)
			assert(g_net.status() == "offline" and g_net.receive() == nil)
			a:tick(dt)
			b:tick(dt)
			g_scenegraph.get(0):setProperty("guard", tostring(a.board.n))
			g_scenegraph.get(0):setProperty("scout", tostring(b.board.n))
		end
	)"));
	runtime.setScriptEnabled(graph, true);
	bool sent = false;
	core::String response;
	for (int i = 0; i < 1000 && response.empty(); ++i) {
		ASSERT_TRUE(runtime.tick(graph, 0.016)) << runtime.error().c_str();
		client.update();
		if (!sent && client.localPeer() > 0) {
			sent = client.send(0, "pause 1");
		}
		network::MessageEvent event;
		while (client.receive(event)) {
			if (event.type == network::MessageEventType::Message) {
				response = event.payload;
			}
		}
		wait(1);
	}
	ASSERT_TRUE(response.contains("1 guard paused"));
	const auto request = [&](const core::String &command) {
		runtime.aiDebugger().request = command;
		EXPECT_TRUE(runtime.tick(graph, 0.016)) << runtime.error().c_str();
		return runtime.aiDebugger().response;
	};
	const int paused = graph.root().property("guard").toInt();
	EXPECT_TRUE(request("show 1").contains(core::String::format("n = %i", paused)));
	EXPECT_EQ(paused, graph.root().property("guard").toInt());
	EXPECT_GT(graph.root().property("scout").toInt(), paused);
	EXPECT_TRUE(request("reset 1").contains("ticks=0 idle"));
	EXPECT_EQ("step queued", request("step 1"));
	EXPECT_TRUE(request("show 1").contains("paused ticks=1 running"));
	EXPECT_EQ("1", graph.root().property("guard"));
	EXPECT_TRUE(request("eval 1").contains("unknown command"));
	EXPECT_EQ("agents 2", request("zone test pause"));
	EXPECT_EQ("speed = 7", request("set 1 speed 7"));
	EXPECT_EQ("flag = true", request("set 1 flag true"));
	EXPECT_EQ("title = new name", request("set 1 title new name"));
	EXPECT_TRUE(request("set 1 speed 11").contains("out of range"));
	EXPECT_TRUE(request("set 1 n 5").contains("not editable"));
	EXPECT_TRUE(request("update 1 1 Subtree{other}").contains("error:"));
	EXPECT_TRUE(request("update 1 2 Idle{10} Not(").contains("error:"));
	EXPECT_TRUE(request("delete 1 1").contains("error:"));
	EXPECT_TRUE(request("show 1").contains("count [running]"));

	const core::String snapshot = request("snapshot 1");
	const size_t last = snapshot.rfind("node\t");
	ASSERT_NE(core::String::npos, last);
	const core::String uuid = snapshot.substr(last + 5, 36);
	ASSERT_TRUE(core::UUID(uuid).isValid());
	EXPECT_EQ("breakpoint set", request("break 1 " + uuid));
	EXPECT_EQ("tree updated", request("update 1 3 Subtree{rest}"));
	EXPECT_TRUE(request("show 1").contains("off duty"));
	EXPECT_EQ("tree updated", request("delete 1 2"));
	EXPECT_EQ("tree updated", request("add 1 1 Idle{200} True more"));
	EXPECT_TRUE(request("delete 1 2").contains("unknown node"));
	EXPECT_EQ("tree updated", request("update 1 " + uuid + " Idle{500} Keep changed"));
	EXPECT_EQ("agents 2", request("zone test step 250"));
	const core::String stopped = request("show 1");
	EXPECT_TRUE(stopped.contains("*3 ") && stopped.contains("changed [blocked]") && stopped.contains("more [idle]"));
	EXPECT_TRUE(request("show 2").contains("count [running]"));
	EXPECT_TRUE(request("clear 1").contains("paused"));
	EXPECT_EQ("tree updated", request("update 1 3 Keep -"));
	EXPECT_EQ("step queued", request("step 1 250"));
	EXPECT_TRUE(request("show 1").contains("changed [running]"));
	EXPECT_EQ("step queued", request("step 1 250"));
	EXPECT_TRUE(request("show 1").contains("changed [success]"));
	EXPECT_EQ("breakpoint set", request("break 1 3"));
	EXPECT_TRUE(request("resume 1").contains("active"));
	EXPECT_TRUE(request("show 1").contains("paused"));
	runtime.resetScript();
	EXPECT_TRUE(request("list").contains("1 guard active"));
}

TEST_F(SceneGraphScriptTest, testEmbeddedModulesRunOnlyWithCurrentApproval) {
	scenegraph::SceneRuntime runtime;
	SceneGraph graph;
	const int model = addModelNode(graph);
	ASSERT_NE(InvalidNodeId, model);
	const core::String luaMime = io::format::lua()->mimeType();
	const int module = addData(graph, "rules", luaMime, "return { step = 2 }", "scene-module");
	ASSERT_NE(InvalidNodeId, module);
	ASSERT_NE(InvalidNodeId, addData(graph, "de.po", "text/x-gettext-translation", R"(msgid "Scene orders"
msgstr "Befehle"

msgctxt "rail"
msgid "Train"
msgstr "Zug"
)", ""));
	const char config[] = {'a', '\0', 'b'};
	SceneGraphNodeData settings;
	settings.setName("settings");
	settings.setProperty(scenegraph::PropMimetype, "application/octet-stream");
	ASSERT_TRUE(settings.setBlobData(config, sizeof(config)));
	ASSERT_NE(InvalidNodeId, graph.emplace(core::move(settings)));
	ASSERT_NE(InvalidNodeId, addData(graph, "cooldowns", luaMime, R"(
		return { advance = function(remaining, dt) return math.max(0, remaining - dt) end }
	)", "scene-module"));
	ASSERT_TRUE(graph.setScript(R"(
		assert(g_i18n.translate("Scene orders") == "Scene orders")
		assert(g_i18n.register("de.po") and not g_i18n.register("absent.po"))
		assert(not g_i18n.register("settings"))
		assert(g_i18n.translate("Scene orders") == "Befehle")
		assert(g_i18n.translateCtxt("rail", "Train") == "Zug")
		local rules = g_scenegraph.module("rules")
		assert(g_scenegraph.module("rules") == rules)
		local cooldowns = g_scenegraph.module("cooldowns")
		local remaining = 1
		assert(require == nil and load == nil and io == nil)
		local bytes, mime = g_scenegraph.data("settings")
		assert(#bytes == 3 and bytes:byte(2) == 0 and mime == "application/octet-stream")
		function tick(dt)
			remaining = cooldowns.advance(remaining, dt)
			if remaining == 0 then
				g_scenegraph.get():setProperty("step", tostring(rules.step))
			end
		end
	)"));

	EXPECT_FALSE(runtime.tick(graph, 0.1));
	runtime.setScriptEnabled(graph, true);
	ASSERT_TRUE(runtime.tick(graph, 0.5)) << runtime.error().c_str();
	EXPECT_TRUE(graph.node(model).property("step").empty());
	ASSERT_TRUE(runtime.tick(graph, 0.5)) << runtime.error().c_str();
	EXPECT_EQ("2", graph.node(model).property("step"));

	const core::String replacement = "return { step = 4 }";
	ASSERT_TRUE(toDataNode(graph.node(module)).setBlobData(replacement.c_str(), replacement.size()));
	EXPECT_FALSE(runtime.scriptEnabled(graph));
	EXPECT_FALSE(runtime.tick(graph, 0.1));
	EXPECT_EQ("2", graph.node(model).property("step"));
	runtime.setScriptEnabled(graph, true);
	ASSERT_TRUE(runtime.tick(graph, 1.0)) << runtime.error().c_str();
	EXPECT_EQ("4", graph.node(model).property("step"));
}

TEST_F(SceneGraphScriptTest, testEmbeddedModuleRejectsCyclesAndUntypedData) {
	scenegraph::SceneRuntime runtime;
	SceneGraph graph;
	ASSERT_NE(InvalidNodeId, addData(graph, "cycle", io::format::lua()->mimeType(),
									"return g_scenegraph.module('cycle')", "scene-module"));
	ASSERT_NE(InvalidNodeId, addData(graph, "text", "text/plain", "return {}", "scene-module"));
	ASSERT_TRUE(graph.setScript("g_scenegraph.module('cycle')"));
	runtime.setScriptEnabled(graph, true);
	EXPECT_FALSE(runtime.tick(graph, 0.1));
	EXPECT_TRUE(runtime.error().contains("Cyclic scene module"));

	ASSERT_TRUE(graph.setScript("g_scenegraph.module('text')"));
	runtime.setScriptEnabled(graph, true);
	EXPECT_FALSE(runtime.tick(graph, 0.1));
	EXPECT_TRUE(runtime.error().contains("No unique Lua scene module"));

	const core::String mime = io::format::lua()->mimeType();
	ASSERT_NE(InvalidNodeId, addData(graph, "ai.tree", mime, "return {custom = true}", "scene-module"));
	ASSERT_TRUE(graph.setScript("function tick() assert(g_scenegraph.module('ai.tree').custom) end"));
	runtime.setScriptEnabled(graph, true);
	ASSERT_TRUE(runtime.tick(graph, 0.1)) << runtime.error().c_str();
	ASSERT_NE(InvalidNodeId, addData(graph, "ai.tree", mime, "return {}", "scene-module"));
	runtime.setScriptEnabled(graph, true);
	EXPECT_FALSE(runtime.tick(graph, 0.1));
	EXPECT_TRUE(runtime.error().contains("No unique Lua scene module"));
}

} // namespace scenegraph
