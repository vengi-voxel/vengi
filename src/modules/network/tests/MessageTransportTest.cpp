/**
 * @file
 */

#include "network/MessageTransport.h"
#include "app/tests/AbstractTest.h"
#include "network/Network.h"
#include "network/NetworkImpl.h"

namespace network {

class MessageTransportTest : public app::AbstractTest {
protected:
	void SetUp() override {
		app::AbstractTest::SetUp();
		if (!isNetworkSupported()) {
			GTEST_SKIP() << "Native TCP is unavailable";
		}
	}

	bool waitForDisconnect(MessageTransport &client) {
		for (int elapsed = 0; elapsed < 10000; elapsed += 5) {
			client.update();
			if (!client.active()) {
				return true;
			}
			wait(5);
		}
		return false;
	}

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

TEST_F(MessageTransportTest, testRoomPlayers) {
	MessageTransport host, first, second;
	host.sharePlayers();
	ASSERT_TRUE(host.host(0));
	ASSERT_TRUE(first.connect("127.0.0.1", host.port()));
	ASSERT_TRUE(second.connect("127.0.0.1", host.port()));
	ASSERT_TRUE(pump(host, first, second, [&] { return first.players().size() == 3 && second.players().size() == 3; }));
	ASSERT_EQ(3u, host.players().size());
	for (int i = 0; i < 3; ++i) {
		EXPECT_EQ(i, host.players()[i].peer);
		EXPECT_EQ(i, first.players()[i].peer);
		EXPECT_EQ(i, second.players()[i].peer);
	}
	EXPECT_EQ(1u, second.events().size());
	first.close();
	EXPECT_TRUE(first.players().empty());
	ASSERT_TRUE(pump(host, first, second, [&] { return second.players().size() == 2; }));
	EXPECT_EQ(second.localPeer(), second.players()[1].peer);
	EXPECT_EQ(1u, second.events().size());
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
	EXPECT_STREQ("invalid_payload", first.sendError());
	const core::String payload(60000, 'q');
	for (int i = 0; i < 4; ++i) {
		ASSERT_TRUE(first.send(0, payload));
	}
	EXPECT_FALSE(first.send(0, payload));
	EXPECT_STREQ("queue_full", first.sendError());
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

TEST_F(MessageTransportTest, testSlowConsumerPreservesEveryPeerAndFrame) {
	MessageTransport host, first, second;
	ASSERT_TRUE(host.host(0));
	ASSERT_TRUE(first.connect("localhost", host.port()));
	EXPECT_STREQ("resolving", first.connectionState());
	ASSERT_TRUE(second.connect("127.0.0.1", host.port()));
	ASSERT_TRUE(pump(host, first, second, [&] { return first.localPeer() > 0 && second.localPeer() > 0; }));
	host.clearEvents();
	for (int i = 0; i < 160; ++i) {
		const core::String payload = core::String::format("%i", i);
		ASSERT_TRUE(first.send(0, payload));
		ASSERT_TRUE(second.send(0, payload));
	}
	ASSERT_TRUE(pump(host, first, second, [&] { return host.events().size() == host.events().capacity(); }));
	int counts[2] = {};
	for (int i = 0; i < 320; ++i) {
		host.update();
		host.update();
		MessageEvent event;
		ASSERT_TRUE(host.receive(event));
		ASSERT_EQ(MessageEventType::Message, event.type);
		ASSERT_TRUE(event.peer == first.localPeer() || event.peer == second.localPeer());
		int &count = counts[event.peer == first.localPeer() ? 0 : 1];
		EXPECT_EQ(core::String::format("%i", count++), event.payload);
		if (i == 255) {
			EXPECT_EQ(128, counts[0]);
			EXPECT_EQ(128, counts[1]);
		}
	}
	EXPECT_EQ(160, counts[0]);
	EXPECT_EQ(160, counts[1]);
	EXPECT_TRUE(host.error().empty());
}

TEST_F(MessageTransportTest, testInvalidFramesDisconnectOnlyTheSender) {
	MessageTransport host, client, spare;
	ASSERT_TRUE(host.host(0));
	ASSERT_TRUE(client.connect("127.0.0.1", host.port()));
	ASSERT_TRUE(pump(host, client, spare, [&] { return client.localPeer() > 0; }));
	host.clearEvents();
	const struct {
		uint8_t bytes[7];
		int size;
		const char *reason;
	} cases[] = {
		{{0, 0, 0, 0, 2}, 5, "invalid_frame"},		  {{1, 0, 1, 0, 2}, 5, "invalid_frame"},
		{{1, 0, 0, 0, 1}, 5, "invalid_frame"},		  {{2, 0, 0, 0, 2, 'a', 0}, 7, "invalid_payload"},
		{{2, 0, 0, 0, 2, 'a'}, 6, "truncated_frame"}, {{1, 0}, 2, "truncated_frame"},
	};
	for (const auto &frame : cases) {
		SocketId socket = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
		ASSERT_NE(InvalidSocketId, socket);
		sockaddr_in address{};
		address.sin_family = AF_INET;
		address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		address.sin_port = htons(host.port());
		ASSERT_EQ(0, ::connect(socket, (sockaddr *)&address, sizeof(address)));
		ASSERT_TRUE(pump(host, client, spare, [&] { return !host.events().empty(); }));
		ASSERT_EQ(1, ::send(socket, (const char *)frame.bytes, 1, 0));
		host.update();
		ASSERT_EQ(1u, host.events().size());
		EXPECT_EQ(frame.size - 1, ::send(socket, (const char *)frame.bytes + 1, frame.size - 1, 0));
		::shutdown(socket, 1);
		const bool received = pump(host, client, spare, [&] { return host.events().size() == 2; });
		::closesocket(socket);
		ASSERT_TRUE(received);
		EXPECT_EQ(MessageEventType::Disconnected, host.events()[1].type);
		EXPECT_EQ(host.events()[0].peer, host.events()[1].peer);
		EXPECT_STREQ(frame.reason, host.events()[1].reason);
		host.clearEvents();
	}
	EXPECT_TRUE(host.send(client.localPeer(), "still here"));
}

TEST_F(MessageTransportTest, testHandshakeDeadline) {
	MessageTransport host, client(100);
	ASSERT_TRUE(host.host(0));
	const uint16_t port = host.port();
	ASSERT_TRUE(client.connect("localhost", port));
	client.close();
	EXPECT_STREQ("offline", client.connectionState());
	ASSERT_TRUE(client.connect("127.0.0.1", port));
	// Leave the listener idle so the TCP connection never receives a welcome.
	ASSERT_TRUE(waitForDisconnect(client));
	ASSERT_EQ(1u, client.events().size());
	EXPECT_STREQ("handshake_timeout", client.events()[0].reason);
}

TEST_F(MessageTransportTest, testConnectRefusal) {
	// Winsock can take several seconds to report a refused loopback connection.
	MessageTransport host, client;
	ASSERT_TRUE(host.host(0));
	const uint16_t port = host.port();
	host.close();
	if (client.connect("127.0.0.1", port)) {
		ASSERT_TRUE(waitForDisconnect(client));
		ASSERT_EQ(1u, client.events().size());
		EXPECT_STREQ("connect_failed", client.events()[0].reason);
	} else {
		EXPECT_EQ("connect_failed", client.error());
	}
}

} // namespace network
