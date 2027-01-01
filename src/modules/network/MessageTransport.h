/**
 * @file
 */
#pragma once
#include "core/NonCopyable.h"
#include "core/ScopedPtr.h"
#include "core/collection/DynamicArray.h"
#include "core/collection/RingBuffer.h"
#include "network/MessageChannel.h"

namespace network {

/** Bounded framed messages over native TCP or the browser room relay. Peers are transport-owned. */
class MessageTransport : public MessageChannel, public core::NonCopyable {
	struct State;
	core::ScopedPtr<State> _state;

public:
	static constexpr size_t MaxPeers = 15;
	static constexpr size_t MaxQueuedBytes = 262144;
	struct Player {
		int peer;
		core::String name;
	};
	using Players = core::DynamicArray<Player>;
	const Players &players() const;
	using Events = core::RingBuffer<MessageEvent, 128>;
	explicit MessageTransport(uint32_t timeoutMillis = 10000);
	~MessageTransport() override;

	bool host(uint16_t port, const core::String &bindAddress = "127.0.0.1");
	bool connect(const core::String &hostname, uint16_t port);
	void close();
	void update() override;
#ifdef __EMSCRIPTEN__
	void setBatching(bool enabled) override;
#else
	void sharePlayers();
#endif
	/** Host: peer=-1 broadcasts. Client: only peer=0 (the host) is valid. */
	bool send(int peer, const core::String &payload) override;
	bool receive(MessageEvent &event) override;
	Mode mode() const override;
	const char *connectionState() const override;
	const char *sendError() const override;
	const Events &events() const;
	void clearEvents();
	bool server() const;
	bool active() const;
	int localPeer() const override;
	uint16_t port() const;
	const core::String &error() const;
};
} // namespace network
