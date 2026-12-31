/**
 * @file
 */

#pragma once

#include "core/String.h"
#include <string.h>

namespace network {

enum class MessageEventType { Connected, Disconnected, Message };

struct MessageEvent {
	MessageEventType type = MessageEventType::Message;
	int peer = -1;
	core::String payload;
	const char *reason = nullptr;
};

class MessageChannel {
public:
	enum class Mode { Offline, Host, Client };
	static constexpr int HostPeer = 0;
	static constexpr int Broadcast = -1;
	static constexpr size_t MaxFrameBytes = 65536;

	static bool validPayload(const void *payload, size_t length) {
		return length > 0 && length <= MaxFrameBytes && !memchr(payload, 0, length);
	}

	virtual ~MessageChannel() = default;
	virtual void update() {
	}
	/** Group sends within one scene tick. Disabling batching flushes pending frames. */
	virtual void setBatching(bool) {
	}
	virtual Mode mode() const = 0;
	virtual const char *connectionState() const {
		return mode() == Mode::Offline ? "offline" : "connected";
	}
	virtual int localPeer() const = 0;
	virtual bool send(int peer, const core::String &payload) = 0;
	virtual const char *sendError() const {
		return "send_failed";
	}
	virtual bool receive(MessageEvent &event) = 0;
};

} // namespace network
