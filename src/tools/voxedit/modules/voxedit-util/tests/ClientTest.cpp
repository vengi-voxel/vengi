/**
 * @file
 */

#include "AbstractSceneManagerTest.h"
#include "scenegraph/SceneGraphNodeData.h"
#include "core/String.h"
#include "io/FormatDescription.h"
#include "network/ProtocolHandler.h"
#include "palette/Palette.h"
#include "scenegraph/SceneGraphNodeParticleEmitter.h"
#include "voxedit-util/network/Client.h"
#include "voxedit-util/network/ClientNetwork.h"
#include "voxedit-util/network/ProtocolIds.h"
#include "voxedit-util/network/protocol/PingMessage.h"
#include "voxel/RawVolume.h"

namespace voxedit {

class ClientTest : public AbstractSceneManagerTest {
private:
	using Super = AbstractSceneManagerTest;

protected:
	static constexpr uint16_t TestPort = 19099;

	class PingTestHandler : public network::ProtocolTypeHandler<PingMessage> {
	public:
		int _cnt = 0;
		void execute(const network::ClientId & /*clientId*/, PingMessage *message) override {
			++_cnt;
		}
	};
	PingTestHandler _pingHandler;

	bool onInitApp() override {
		app::AbstractTest::onInitApp();
		_testApp->filesystem()->registerPath("brushes/");
		return _testApp->filesystem()->registerPath("selectionmodes/");
	}

	void SetUp() override {
		Super::SetUp();
		_sceneMgr->startLocalServer(TestPort, "127.0.0.1");
		ASSERT_TRUE(_sceneMgr->client().isConnected());
		_sceneMgr->client().network().protocolRegistry().registerHandler(PROTO_PING, &_pingHandler);
	}

	void TearDown() override {
		_sceneMgr->stopLocalServer();
		Super::TearDown();
	}

	struct Peer : SceneManagerEx {
		using SceneManagerEx::SceneManagerEx;
		~Peer() {
			shutdown();
		}
	};

	template <class Predicate>
	bool waitFor(Peer &peer, Predicate predicate) {
		for (int i = 0; i < 500; ++i) {
			_testApp->timeProvider()->updateTickTime();
			const double now = _testApp->timeProvider()->tickSeconds();
			_sceneMgr->update(now);
			peer.update(now);
			if (predicate()) {
				return true;
			}
			wait(1);
		}
		return false;
	}

	void pumpNetwork(double maxSeconds = 2.0) {
		const double startSeconds = _testApp->timeProvider()->tickSeconds();
		while (_testApp->timeProvider()->tickSeconds() - startSeconds < maxSeconds) {
			_testApp->timeProvider()->updateTickTime();
			_sceneMgr->update(_testApp->timeProvider()->tickSeconds());
		}
	}
};

TEST_F(ClientTest, testSendMessageWhenDisconnected) {
	_sceneMgr->client().disconnect();
	EXPECT_FALSE(_sceneMgr->client().isConnected());
	PingMessage ping;
	EXPECT_FALSE(_sceneMgr->client().network().sendMessage(ping));
	EXPECT_EQ(0, _sceneMgr->client().network().pendingOutgoingBytes());
}

TEST_F(ClientTest, testSendMessageDoesNotBlock) {
	ClientNetwork &network = _sceneMgr->client().network();
	ASSERT_TRUE(_sceneMgr->client().isConnected());

	// Flood the outbound path with small messages. Previously a blocking send()
	// could hang forever if the peer stopped draining; queued non-blocking sends
	// must return promptly even if some bytes remain pending.
	for (int i = 0; i < 256; ++i) {
		PingMessage ping;
		ASSERT_TRUE(network.sendMessage(ping)) << "send failed at iteration " << i;
	}

	const double startSeconds = _testApp->timeProvider()->tickSeconds();
	while (network.pendingOutgoingBytes() > 0) {
		_testApp->timeProvider()->updateTickTime();
		const double nowSeconds = _testApp->timeProvider()->tickSeconds();
		_sceneMgr->update(nowSeconds);
		ASSERT_LT(nowSeconds - startSeconds, 6.0) << "outgoing queue did not drain";
	}
}

TEST_F(ClientTest, testLocalServerReceivesClientTraffic) {
	ClientNetwork &network = _sceneMgr->client().network();
	ASSERT_TRUE(_sceneMgr->client().isConnected());

	PingMessage ping;
	ASSERT_TRUE(network.sendMessage(ping));
	pumpNetwork();
	EXPECT_EQ(0, network.pendingOutgoingBytes());
}

TEST_F(ClientTest, testSceneScriptSyncsHostEditsAndUndo) {
	Peer peer(_testApp->timeProvider(), _testApp->filesystem(), core::make_shared<ISceneRenderer>(),
			  core::make_shared<IModifierRenderer>());
	peer.construct();
	ASSERT_TRUE(peer.init());
	scenegraph::SceneGraphNodeData module;
	module.setName("colors");
	module.setProperty(scenegraph::PropMimetype, io::format::lua()->mimeType());
	module.setProperty(scenegraph::PropRole, "scene-module");
	const core::String moduleSource = "return { 23, 45, 67 }";
	ASSERT_TRUE(module.setBlobData(moduleSource.c_str(), moduleSource.size()));
	ASSERT_NE(InvalidNodeId, _sceneMgr->moveNodeToSceneGraph(module));
	const core::String source = R"(
		local colors = g_scenegraph.module("colors")
		function init()
			local node = g_scenegraph.get()
			node:palette():setColor(1, colors[1], colors[2], colors[3], 255)
			node:volume():setVoxel(0, 0, 0, 1)
			node:setProperty("host", "ran")
		end
	)";
	ASSERT_TRUE(_sceneMgr->setSceneScript(source));
	ASSERT_TRUE(peer.connectToServer("127.0.0.1", TestPort));


	ASSERT_TRUE(waitFor(peer, [&] { return peer.sceneScript() == source; }));
	ASSERT_NE(nullptr, peer.sceneGraph().rootDataNode("colors"));
	EXPECT_FALSE(_sceneMgr->sceneScriptEnabled());
	peer.setSceneScriptEnabled(true);
	EXPECT_FALSE(peer.sceneScriptEnabled());
	const auto &model = *peer.sceneGraph().firstModelNode();
	EXPECT_TRUE(voxel::isAir(model.volume()->voxel(0, 0, 0).getMaterial()));

	_sceneMgr->setSceneScriptEnabled(true);
	ASSERT_TRUE(waitFor(peer, [&] { return model.property("host") == "ran"; }));
	EXPECT_EQ(color::RGBA(23, 45, 67, 255), model.palette().color(1));
	EXPECT_EQ(1, model.volume()->voxel(0, 0, 0).getColor());
	ASSERT_TRUE(_sceneMgr->undo(1));
	ASSERT_TRUE(waitFor(peer, [&] { return voxel::isAir(model.volume()->voxel(0, 0, 0).getMaterial()); }));
	EXPECT_FALSE(_sceneMgr->sceneScriptEnabled());

	ASSERT_TRUE(peer.setSceneScript("-- remote"));
	ASSERT_TRUE(waitFor(peer, [&] { return _sceneMgr->sceneScript() == "-- remote"; }));
	EXPECT_FALSE(_sceneMgr->sceneScriptEnabled());
	ASSERT_TRUE(_sceneMgr->setSceneScript(""));
	ASSERT_TRUE(waitFor(peer, [&] { return !peer.hasSceneScript(); }));

	scenegraph::SceneGraphNode extra(scenegraph::SceneGraphNodeType::Model);
	extra.createVolume(voxel::Region(0, 1));
	extra.volume()->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 2));
	const core::UUID extraUUID = extra.uuid();
	ASSERT_NE(InvalidNodeId, _sceneMgr->moveNodeToSceneGraph(extra, 0));
	ASSERT_TRUE(waitFor(peer, [&] { return peer.sceneGraph().findNodeByUUID(extraUUID) != nullptr; }));
	EXPECT_EQ(2, peer.sceneGraph().findNodeByUUID(extraUUID)->volume()->voxel(0, 0, 0).getColor());
}

TEST_F(ClientTest, testSharedParticleSpriteSyncsWithUndo) {
	Peer peer(_testApp->timeProvider(), _testApp->filesystem(), core::make_shared<ISceneRenderer>(),
			  core::make_shared<IModifierRenderer>());
	peer.construct();
	ASSERT_TRUE(peer.init());
	ASSERT_TRUE(peer.connectToServer("127.0.0.1", TestPort));
	ASSERT_TRUE(waitFor(peer, [&] { return peer.sceneGraph().root().uuid() == _sceneMgr->sceneGraph().root().uuid(); }));

	scenegraph::SceneGraphNodeData image;
	image.setProperty(scenegraph::PropMimetype, io::format::png().mimeType());
	ASSERT_TRUE(image.setBlobData("old", 3));
	const core::UUID imageUUID = image.uuid();
	ASSERT_NE(InvalidNodeId, _sceneMgr->moveNodeToSceneGraph(image, 0));
	scenegraph::SceneGraphNodeParticleEmitter emitter;
	const core::UUID emitterUUID = emitter.uuid();
	ASSERT_NE(InvalidNodeId, _sceneMgr->moveNodeToSceneGraph(emitter, 0));
	ASSERT_TRUE(_sceneMgr->nodeSetParticleSprite(emitterUUID, imageUUID));
	const auto hasSprite = [&](const char *bytes) {
		const auto *node = peer.sceneGraphNodeByUUID(emitterUUID);
		if (!node || !node->isParticleEmitterNode()) {
			return false;
		}
		const scenegraph::SceneGraphNodeData *sprite =
			scenegraph::toParticleEmitterNode(*node).spriteSource(peer.sceneGraph());
		if (!sprite || sprite->uuid() != imageUUID) {
			return false;
		}
		const auto &blob = sprite->blobData();
		return blob->size() == 3 && core_memcmp(blob->data(), bytes, 3) == 0;
	};
	ASSERT_TRUE(waitFor(peer, [&] { return hasSprite("old"); }));
	const scenegraph::BlobData updated = {'n', 'e', 'w'};
	ASSERT_TRUE(_sceneMgr->nodeSetImageData(imageUUID, io::format::png(),
										 core::make_shared<scenegraph::BlobData>(updated)));
	ASSERT_TRUE(waitFor(peer, [&] { return hasSprite("new"); }));
	ASSERT_TRUE(_sceneMgr->undo(1));
	ASSERT_TRUE(waitFor(peer, [&] { return hasSprite("old"); }));
}

} // namespace voxedit
