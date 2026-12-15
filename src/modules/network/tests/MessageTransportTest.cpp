/**
 * @file
 */

#include "network/MessageTransport.h"
#include "app/tests/AbstractTest.h"

namespace network {

class MessageTransportTest : public app::AbstractTest {
protected:
	template<class Predicate>
	bool pump(MessageTransport &host, MessageTransport &first, MessageTransport &second, Predicate done) {
		for (int i = 0; i < 2000; ++i) {
			host.update();
			first.update();
			second.update();
			if (done()) {
				return true;
			}
			wait(1);
		}
		return false;
	}
};

TEST_F(MessageTransportTest, testRealLoopbackPeersHaveSocketOwnedIdentitiesAndFramedMessages) {
	MessageTransport host, first, second;
	ASSERT_TRUE(host.host(0));
	ASSERT_GT(host.port(), 0);
	ASSERT_TRUE(first.connect("127.0.0.1", host.port()));
	ASSERT_TRUE(second.connect("127.0.0.1", host.port()));
	ASSERT_TRUE(pump(host, first, second, [&] { return first.localPeer() > 0 && second.localPeer() > 0; }));
	ASSERT_NE(first.localPeer(), second.localPeer());
	host.clearEvents();
	first.clearEvents();
	second.clearEvents();
	const core::String payload(60000, 'x');
	ASSERT_TRUE(first.send(0, payload));
	ASSERT_TRUE(second.send(0, "another peer"));
	ASSERT_TRUE(pump(host, first, second, [&] { return host.events().size() == 2; }));
	bool fromFirst = false, fromSecond = false;
	for (const auto &event : host.events()) {
		EXPECT_EQ(MessageEventType::Message, event.type);
		if (event.peer == first.localPeer()) {
			fromFirst = true;
			EXPECT_EQ(payload, event.payload);
		}
		if (event.peer == second.localPeer()) {
			fromSecond = true;
			EXPECT_EQ("another peer", event.payload);
		}
	}
	EXPECT_TRUE(fromFirst);
	EXPECT_TRUE(fromSecond);
	EXPECT_FALSE(first.send(second.localPeer(), "cannot impersonate another route"));
	ASSERT_TRUE(host.send(-1, "state for everyone"));
	ASSERT_TRUE(pump(host, first, second, [&] { return first.events().size() == 1 && second.events().size() == 1; }));
	EXPECT_EQ(0, first.events()[0].peer);
	EXPECT_EQ(0, second.events()[0].peer);
	EXPECT_EQ("state for everyone", first.events()[0].payload);
	EXPECT_EQ("state for everyone", second.events()[0].payload);
}

TEST_F(MessageTransportTest, testLimitsRejectWholeFramesAndDisconnectsDoNotReuseIdentities) {
	MessageTransport host, first, second;
	ASSERT_TRUE(host.host(0));
	ASSERT_TRUE(first.connect("127.0.0.1", host.port()));
	ASSERT_TRUE(pump(host, first, second, [&] { return first.localPeer() > 0; }));
	const int identity = first.localPeer();
	host.clearEvents();
	first.clearEvents();
	EXPECT_FALSE(first.send(0, core::String(MessageTransport::MaxFrameBytes + 1, 'x')));
	const core::String payload(60000, 'q');
	for (int i = 0; i < 4; ++i) {
		ASSERT_TRUE(first.send(0, payload));
	}
	EXPECT_FALSE(first.send(0, payload));
	ASSERT_TRUE(pump(host, first, second, [&] { return host.events().size() == 4; }));
	first.close();
	ASSERT_TRUE(pump(host, first, second, [&] { return host.events().size() == 5; }));
	EXPECT_EQ(MessageEventType::Disconnected, host.events().back().type);
	EXPECT_EQ(identity, host.events().back().peer);
	ASSERT_TRUE(second.connect("127.0.0.1", host.port()));
	ASSERT_TRUE(pump(host, first, second, [&] { return second.localPeer() > 0; }));
	EXPECT_GT(second.localPeer(), identity);
}

TEST_F(MessageTransportTest, testsDisconnectDrainsAllCompleteFramesAcrossBoundedUpdates) {
	for (int round = 0; round < 3; ++round) {
		MessageTransport host, client, spare;
		ASSERT_TRUE(host.host(0));
		ASSERT_TRUE(client.connect("127.0.0.1", host.port()));
		ASSERT_TRUE(pump(host, client, spare, [&] { return client.localPeer() > 0; }));
		const int peer = client.localPeer();
		host.clearEvents();
		for (int i = 0; i < 65; ++i) {
			ASSERT_TRUE(client.send(0, core::String::format("frame-%i", i)));
		}
		client.update();
		client.close();
		int messages = 0;
		bool disconnected = false;
		for (int update = 0; update < 100 && !disconnected; ++update) {
			host.update();
			int batch = 0;
			for (const MessageEvent &event : host.events()) {
				EXPECT_EQ(peer, event.peer);
				if (event.type == MessageEventType::Message) {
					EXPECT_FALSE(disconnected);
					EXPECT_EQ(core::String::format("frame-%i", messages), event.payload);
					++messages;
					++batch;
				} else if (event.type == MessageEventType::Disconnected) {
					EXPECT_EQ(65, messages);
					disconnected = true;
				}
			}
			EXPECT_LE(batch, 32);
			host.clearEvents();
			wait(1);
		}
		EXPECT_TRUE(disconnected);
		EXPECT_EQ(65, messages);
	}
}

} // namespace network
