/**
 * @file
 */

#pragma once

#include "core/String.h"

namespace network {

enum class MessageEventType { Connected, Disconnected, Message };

struct MessageEvent {
	MessageEventType type = MessageEventType::Message;
	int peer = -1;
	core::String payload;
};

class MessageChannel {
public:
	enum class Mode { Offline, Host, Client };
	static constexpr size_t MaxFrameBytes = 65536;

	virtual ~MessageChannel() = default;
	virtual void update() {}
	virtual Mode mode() const = 0;
	virtual int localPeer() const = 0;
	virtual bool send(int peer, const core::String &payload) = 0;
	virtual bool receive(MessageEvent &event) = 0;
};

} // namespace network
