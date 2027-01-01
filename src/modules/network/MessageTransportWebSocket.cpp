/**
 * @file
 */
#include "MessageTransport.h"
#include "app/I18NMarkers.h"
#include "core/TimeProvider.h"
#include "core/collection/Buffer.h"
#include "core/collection/DynamicArray.h"
#include <emscripten/emscripten.h>
#include <emscripten/websocket.h>
#include <limits.h>
#include <stdlib.h>

namespace network {
namespace {

enum WireType : uint8_t { Welcome = 1, Data, Joined, Left, Routed, Roster };
constexpr size_t HeaderBytes = 5;
constexpr uint64_t RetryInterval = 500;
constexpr uint64_t ReconnectWindow = 12000;

// clang-format off
EM_JS(char *, roomURL, (int code, bool hosting, const char *activityPath), {
	try {
		const page = new URL(globalThis.location.href);
		const endpoint = activityPath ? new URL(page.origin + UTF8ToString(activityPath))
			: new URL(page.searchParams.get("relay") || "/network", page);
		if (endpoint.protocol === "https:") endpoint.protocol = "wss:";
		if (endpoint.protocol === "http:") endpoint.protocol = "ws:";
		if (!["ws:", "wss:"].includes(endpoint.protocol) ||
			(page.protocol === "https:" && endpoint.protocol === "ws:")) return 0;
		const token = Array.from(crypto.getRandomValues(new Uint8Array(16)),
			byte => byte.toString(16).padStart(2, "0")).join("");
		if (!activityPath) {
			const path = endpoint.pathname;
			endpoint.pathname = (path.endsWith("/") ? path.slice(0, -1) : path) + "/rooms/" + code;
			endpoint.searchParams.set("host", hosting ? "1" : "0");
		}
		endpoint.searchParams.set("token", token);
		endpoint.searchParams.set("roster", "1");
		const value = endpoint.href;
		const result = _malloc(lengthBytesUTF8(value) + 1);
		if (result) stringToUTF8(value, result, lengthBytesUTF8(value) + 1);
		return result;
	} catch (error) {
		return 0;
	}
});
// clang-format on

uint32_t read32(const uint8_t *p) {
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

void write32(uint8_t *p, uint32_t value) {
	for (int i = 0; i < 4; ++i) {
		p[i] = (uint8_t)(value >> (8 * i));
	}
}

} // namespace

struct MessageTransport::State {
	explicit State(uint32_t timeoutMillis) : timeoutMillis(timeoutMillis) {
	}

	EMSCRIPTEN_WEBSOCKET_T socket = 0;
	Events events;
	Players players;
	core::DynamicArray<int> peers;
	core::Buffer<uint8_t> incoming;
	core::Buffer<uint8_t> outgoing;
	bool batching = false;
	core::String url;
	core::String error;
	const char *sendError = "send_failed";
	const uint32_t timeoutMillis;
	uint64_t deadline = 0;
	uint64_t retryUntil = 0;
	uint64_t nextRetry = 0;
	int identity = -1;
	uint16_t port = 0;
	uint16_t closeCode = 0;
	bool hosting = false;
	bool welcomed = false;

	bool event(MessageEventType type, int peer, core::String payload = {}, const char *reason = nullptr) {
		if (events.size() == events.capacity()) {
			return false;
		}
		events.emplace_back(type, peer, core::move(payload), reason);
		return true;
	}

	bool hasPeer(int peer) const {
		for (int remote : peers) {
			if (remote == peer) {
				return true;
			}
		}
		return false;
	}

	bool flush() {
		if (outgoing.empty()) {
			return true;
		}
		const bool sent = emscripten_websocket_send_binary(socket, outgoing.data(), outgoing.size()) == EMSCRIPTEN_RESULT_SUCCESS;
		outgoing.clear();
		return sent;
	}

	void drop() {
		outgoing.clear();
		batching = false;
		if (socket > 0) {
			emscripten_websocket_set_onmessage_callback(socket, nullptr, nullptr);
			emscripten_websocket_set_onclose_callback(socket, nullptr, nullptr);
			emscripten_websocket_close(socket, 1000, "");
			emscripten_websocket_delete(socket);
		}
		socket = 0;
		incoming.clear();
		welcomed = false;
		players.clear();
		closeCode = 0;
	}

	static bool onMessage(int, const EmscriptenWebSocketMessageEvent *message, void *data) {
		State &state = *(State *)data;
		if (message->socket == state.socket && state.closeCode == 0) {
			if (message->isText || message->numBytes > MaxQueuedBytes - state.incoming.size()) {
				state.closeCode = 1002;
				state.error = "Invalid or oversized WebSocket message";
			} else {
				state.incoming.append(message->data, message->numBytes);
			}
		}
		return true;
	}

	static bool onClose(int, const EmscriptenWebSocketCloseEvent *message, void *data) {
		State &state = *(State *)data;
		if (message->socket == state.socket && state.closeCode == 0) {
			state.closeCode = message->code ? message->code : 1006;
			state.error = message->reason[0] ? message->reason : "WebSocket disconnected";
		}
		return true;
	}

	bool dial(uint64_t now) {
		EmscriptenWebSocketCreateAttributes attributes{};
		attributes.url = url.c_str();
		attributes.createOnMainThread = true;
		socket = emscripten_websocket_new(&attributes);
		if (socket <= 0) {
			socket = 0;
			return false;
		}
		deadline = now + timeoutMillis;
		emscripten_websocket_set_onmessage_callback(socket, this, onMessage);
		emscripten_websocket_set_onclose_callback(socket, this, onClose);
		return true;
	}

	bool open(uint16_t code, bool host, const char *activityPath = nullptr) {
		port = code;
		hosting = host;
		char *address = (code || activityPath) && emscripten_websocket_is_supported() ? roomURL(code, host, activityPath) : nullptr;
		if (address) {
			url = address;
			free(address);
			if (dial(core::TimeProvider::systemMillis())) {
				return true;
			}
		}
		url.clear();
		error = "Could not open a browser room";
		return false;
	}

	bool frame(uint8_t type, const uint8_t *payload, size_t bytes) {
		if (type == Welcome && !welcomed && bytes == 4) {
			const uint32_t id = read32(payload);
			// In an activity the relay assigns the host when the first player arrives.
			if (port == 0 && identity < 0) {
				hosting = id == 0;
			}
			if (id > INT_MAX || (hosting ? id != 0 : id == 0) || (identity >= 0 && identity != (int)id)) {
				return false;
			}
			const bool first = identity < 0;
			identity = (int)id;
			welcomed = true;
			retryUntil = 0;
			error.clear();
			return hosting || !first || event(MessageEventType::Connected, HostPeer);
		}
		if (!welcomed) {
			return false;
		}
		if (type == Roster) {
			// Only the relay can send this frame. Game data is never interpreted as a name.
			Players members;
			while (bytes >= 5 && members.size() <= MaxPeers) {
				const uint32_t id = read32(payload);
				const size_t length = payload[4];
				if (id > INT_MAX || (!members.empty() && (int)id <= members.back().peer) ||
					length > bytes - 5 || length > 16 || (length && length < 3)) {
					return false;
				}
				for (size_t i = 0; i < length; ++i) {
					const uint8_t c = payload[5 + i];
					if (!(c >= 'A' && c <= 'Z') && !(c >= 'a' && c <= 'z') && !(c >= '0' && c <= '9')) {
						return false;
					}
				}
				members.push_back({(int)id, core::String((const char *)payload + 5, length)});
				payload += 5 + length;
				bytes -= 5 + length;
			}
			if (bytes || members.empty()) {
				return false;
			}
			players = core::move(members);
			return true;
		}
		if (!hosting) {
			return type == Data && validPayload(payload, bytes) &&
				event(MessageEventType::Message, HostPeer, core::String((const char *)payload, bytes));
		}
		if (bytes < 4) {
			return false;
		}
		const uint32_t id = read32(payload);
		if (id == 0 || id > INT_MAX) {
			return false;
		}
		const int peer = (int)id;
		if (type == Joined && bytes == 4) {
			if (hasPeer(peer)) {
				return true;
			}
			if (peers.size() == MaxPeers) {
				return false;
			}
			peers.push_back(peer);
			return event(MessageEventType::Connected, peer);
		}
		if (type == Left && bytes == 4) {
			for (size_t i = 0; i < peers.size(); ++i) {
				if (peers[i] == peer) {
					peers.erase(i);
					return event(MessageEventType::Disconnected, peer, {}, "disconnected");
				}
			}
			return true;
		}
		return type == Routed && hasPeer(peer) && validPayload(payload + 4, bytes - 4) &&
			event(MessageEventType::Message, peer, core::String((const char *)payload + 4, bytes - 4));
	}
};

MessageTransport::MessageTransport(uint32_t timeoutMillis) : _state(new State(timeoutMillis)) {
}

MessageTransport::~MessageTransport() {
	close();
}

void MessageTransport::close() {
	State &state = *_state;
	state.flush();
	state.drop();
	state.events.clear();
	state.peers.clear();
	state.url.clear();
	state.error.clear();
	state.retryUntil = 0;
	state.identity = -1;
	state.hosting = false;
	state.port = 0;
}

bool MessageTransport::host(uint16_t port, const core::String &) {
	close();
	return _state->open(port, true);
}

bool MessageTransport::connect(const core::String &address, uint16_t port) {
	close();
	const char *activityPath = port == 0 && !address.empty() && address[0] == '/' ? address.c_str() : nullptr;
	return _state->open(port, false, activityPath);
}

void MessageTransport::setBatching(bool enabled) {
	State &state = *_state;
	state.batching = enabled && state.hosting;
	if (!state.batching && !state.flush()) {
		state.error = "WebSocket batch send failed";
		state.closeCode = 1006;
	}
}

bool MessageTransport::send(int peer, const core::String &payload) {
	State &state = *_state;
	state.sendError = "send_failed";
	if (!state.welcomed || !validPayload(payload.c_str(), payload.size()) ||
		(state.hosting ? (peer != Broadcast && !state.hasPeer(peer)) : peer != HostPeer)) {
		return false;
	}
	const size_t route = state.hosting ? 4 : 0;
	const size_t bytes = HeaderBytes + payload.size() + route;
	const size_t offset = state.outgoing.size();
	size_t buffered;
	if (offset > MaxQueuedBytes - bytes ||
		emscripten_websocket_get_buffered_amount(state.socket, &buffered) != EMSCRIPTEN_RESULT_SUCCESS ||
		buffered > MaxQueuedBytes - bytes - offset) {
		state.sendError = "backpressure";
		return false;
	}
	// Each routed frame retains its peer and length so the relay can split the batch.
	state.outgoing.resize(offset + bytes);
	uint8_t *packet = state.outgoing.data() + offset;
	write32(packet, (uint32_t)(payload.size() + route));
	packet[4] = state.hosting ? Routed : Data;
	if (state.hosting) {
		write32(packet + HeaderBytes, (uint32_t)peer);
	}
	memcpy(packet + HeaderBytes + route, payload.c_str(), payload.size());
	return state.batching || state.flush();
}

void MessageTransport::update() {
	State &state = *_state;
	if (!active()) {
		return;
	}
	const uint64_t now = core::TimeProvider::systemMillis();
	if (state.socket == 0) {
		if (now < state.nextRetry) {
			return;
		}
		if (now < state.retryUntil && state.dial(now)) {
			return;
		}
		state.closeCode = 1006;
	} else if (!state.welcomed && now >= state.deadline && state.closeCode == 0) {
		state.error = "WebSocket handshake timed out";
		state.closeCode = 1006;
	}
	size_t consumed = 0;
	while (state.closeCode == 0 && state.events.size() < state.events.capacity() && state.incoming.size() - consumed >= HeaderBytes) {
		const uint8_t *data = state.incoming.data() + consumed;
		const uint32_t bytes = read32(data);
		if (bytes > MaxFrameBytes + (data[4] == Routed ? 4 : 0)) {
			state.closeCode = 1002;
		} else if (state.incoming.size() - consumed < bytes + HeaderBytes) {
			break;
		} else if (!state.frame(data[4], data + HeaderBytes, bytes)) {
			state.closeCode = 1002;
		} else {
			consumed += bytes + HeaderBytes;
		}
	}
	if (state.closeCode == 0) {
		if (consumed) {
			state.incoming.erase((size_t)0, consumed);
		}
		return;
	}
	const bool recoverable = state.closeCode == 1006 || state.closeCode == 1013;
	if (recoverable && state.identity >= 0) {
		if (!state.retryUntil) {
			state.retryUntil = now + ReconnectWindow;
		}
		if (now < state.retryUntil) {
			state.drop();
			state.nextRetry = now + RetryInterval;
			return;
		}
	}
	const core::String error = state.error.empty() ? core::String("Invalid WebSocket frame or disconnected room") : state.error;
	const bool wasHost = state.hosting;
	close();
	state.error = error;
	if (!wasHost) {
		state.event(MessageEventType::Disconnected, HostPeer, {}, "disconnected");
	}
}

const MessageTransport::Players &MessageTransport::players() const {
	return _state->players;
}

const MessageTransport::Events &MessageTransport::events() const {
	return _state->events;
}

void MessageTransport::clearEvents() {
	_state->events.clear();
}

bool MessageTransport::receive(MessageEvent &event) {
	if (_state->events.empty()) {
		return false;
	}
	event = core::move(_state->events[0]);
	_state->events.pop();
	return true;
}

MessageChannel::Mode MessageTransport::mode() const {
	return server() ? Mode::Host : (active() ? Mode::Client : Mode::Offline);
}

const char *MessageTransport::connectionState() const {
	if (!active()) {
		return N_("offline");
	}
	if (_state->retryUntil) {
		return N_("reconnecting");
	}
	return _state->welcomed ? (server() ? N_("listening") : N_("connected")) : N_("connecting");
}

const char *MessageTransport::sendError() const {
	return _state->sendError;
}

bool MessageTransport::server() const {
	return active() && _state->hosting;
}

bool MessageTransport::active() const {
	return !_state->url.empty();
}

int MessageTransport::localPeer() const {
	return _state->identity;
}

uint16_t MessageTransport::port() const {
	return _state->port;
}

const core::String &MessageTransport::error() const {
	return _state->error;
}

} // namespace network
