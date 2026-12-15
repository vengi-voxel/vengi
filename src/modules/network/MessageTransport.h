/**
 * @file
 */
#pragma once
#include "core/NonCopyable.h"
#include "core/ScopedPtr.h"
#include "core/collection/DynamicArray.h"
#include "network/MessageChannel.h"

namespace network {

/** Bounded framed messages: native TCP. Peers are transport-owned. */
class MessageTransport : public MessageChannel, public core::NonCopyable {
	struct State;
	core::ScopedPtr<State> _state;

public:
	static constexpr size_t MaxQueuedBytes = 262144;
	MessageTransport();
	~MessageTransport() override;

	bool host(uint16_t port, const core::String &interface = "127.0.0.1");
	bool connect(const core::String &hostname, uint16_t port);
	void close();
	void update() override;
	/** Host: peer=-1 broadcasts. Client: only peer=0 (the host) is valid. */
	bool send(int peer, const core::String &payload) override;
	bool receive(MessageEvent &event) override;
	Mode mode() const override;
	const core::DynamicArray<MessageEvent> &events() const;
	void clearEvents();
	bool server() const;
	bool active() const;
	int localPeer() const override;
	uint16_t port() const;
	const core::String &error() const;
};
} // namespace network
