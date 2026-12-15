/**
 * @file
 */
#include "MessageTransport.h"
#include "NetworkImpl.h"
#include "core/collection/Buffer.h"
#include <errno.h>
#include <limits.h>

namespace network {
namespace {
constexpr uint8_t Welcome = 1, Data = 2;
constexpr size_t MaxPeers = 8, MaxEvents = 128;

inline uint32_t read32(const uint8_t *p) {
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

inline void write32(uint8_t *p, uint32_t n) {
	for (int i = 0; i < 4; ++i) {
		p[i] = (uint8_t)(n >> (8 * i));
	}
}

bool pending() {
#ifdef _WIN32
	const int code = WSAGetLastError();
	return code == WSAEWOULDBLOCK || code == WSAEINPROGRESS || code == WSAEALREADY;
#else
	return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINPROGRESS || errno == EINTR;
#endif
}

bool nonblocking(SocketId socket) {
#ifdef _WIN32
	unsigned long mode = 1;
	return ioctlsocket(socket, FIONBIO, &mode) == 0;
#else
	const int flags = fcntl(socket, F_GETFL, 0);
#ifdef SO_NOSIGPIPE
	const int enabled = 1;
	setsockopt(socket, SOL_SOCKET, SO_NOSIGPIPE, &enabled, sizeof(enabled));
#endif
	return flags >= 0 && fcntl(socket, F_SETFL, flags | O_NONBLOCK) == 0;
#endif
}

void drop(SocketId &socket) {
	if (socket != InvalidSocketId) {
		closesocket(socket);
	}
	socket = InvalidSocketId;
}

struct Peer {
	SocketId socket = InvalidSocketId;
	int id = -1;
	bool connecting = false;
	bool ended = false;
	core::Buffer<uint8_t> incoming, outgoing;
	size_t sent = 0;
};

bool queue(Peer &peer, uint8_t type, const void *payload, size_t bytes) {
	if (bytes > MessageTransport::MaxFrameBytes ||
		peer.outgoing.size() - peer.sent + bytes + 5 > MessageTransport::MaxQueuedBytes) {
		return false;
	}
	if (peer.sent) {
		peer.outgoing.erase((size_t)0, peer.sent);
		peer.sent = 0;
	}
	uint8_t header[5];
	write32(header, (uint32_t)bytes);
	header[4] = type;
	peer.outgoing.append(header, 5);
	peer.outgoing.append((const uint8_t *)payload, bytes);
	return true;
}
} // namespace

struct MessageTransport::State {
	SocketId listener = InvalidSocketId;
	core::DynamicArray<Peer> peers;
	core::DynamicArray<MessageEvent> events;
	core::String error;
	int identity = -1, nextPeer = 1;
	uint16_t port = 0;
	bool server = false;
#ifdef _WIN32
	bool initialized = false;
#endif
	void event(MessageEventType type, int peer, const core::String &payload = "") {
		if (events.size() >= MaxEvents) {
			if (type == MessageEventType::Message) {
				return;
			}
			events.pop();
		}
		events.push_back({type, peer, payload});
	}
};

MessageTransport::MessageTransport() : _state(new State) {
#ifdef _WIN32
	WSADATA data;
	_state->initialized = WSAStartup(MAKEWORD(2, 2), &data) == 0;
#endif
}

MessageTransport::~MessageTransport() {
	close();
#ifdef _WIN32
	if (_state->initialized) {
		WSACleanup();
	}
#endif
}

void MessageTransport::close() {
	drop(_state->listener);
	for (Peer &peer : _state->peers) {
		drop(peer.socket);
	}
	_state->peers.clear();
	_state->events.clear();
	_state->identity = -1;
	_state->port = 0;
	_state->server = false;
	_state->nextPeer = 1;
}

bool MessageTransport::host(uint16_t port, const core::String &interface) {
	close();
	_state->error.clear();
	SocketId socket = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (!isValidSocketId(socket)) {
		drop(socket);
		_state->error = "Could not create listening socket";
		return false;
	}
	int enabled = 1;
	setsockopt(socket, SOL_SOCKET, SO_REUSEADDR, (const char *)&enabled, sizeof(enabled));
	sockaddr_in address{};
	address.sin_family = AF_INET;
	address.sin_port = htons(port);
	if (inet_pton(AF_INET, interface.c_str(), &address.sin_addr) != 1 || !nonblocking(socket) ||
		::bind(socket, (sockaddr *)&address, sizeof(address)) != 0 || ::listen(socket, (int)MaxPeers) != 0) {
		drop(socket);
		_state->error = "Could not bind/listen on the requested address";
		return false;
	}
#ifdef _WIN32
	int size = sizeof(address);
#else
	socklen_t size = sizeof(address);
#endif
	if (getsockname(socket, (sockaddr *)&address, &size) != 0) {
		drop(socket);
		return false;
	}
	_state->listener = socket;
	_state->server = true;
	_state->identity = 0;
	_state->port = ntohs(address.sin_port);
	return true;
}

bool MessageTransport::connect(const core::String &hostname, uint16_t port) {
	close();
	_state->error.clear();
	addrinfo hints{}, *addresses = nullptr;
	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_STREAM;
	const core::String service = core::String::format("%u", (unsigned)port);
	if (port == 0 || getaddrinfo(hostname.c_str(), service.c_str(), &hints, &addresses) != 0) {
		_state->error = "Could not resolve host";
		return false;
	}
	Peer peer;
	peer.socket = ::socket(addresses->ai_family, addresses->ai_socktype, addresses->ai_protocol);
	peer.id = 0;
	bool ok = isValidSocketId(peer.socket) && nonblocking(peer.socket);
	if (ok && ::connect(peer.socket, addresses->ai_addr, (int)addresses->ai_addrlen) != 0) {
		ok = pending();
		peer.connecting = ok;
	}
	freeaddrinfo(addresses);
	if (!ok) {
		drop(peer.socket);
		_state->error = "Could not connect to host";
		return false;
	}
	_state->identity = -1;
	_state->port = port;
	_state->peers.push_back(core::move(peer));
	return true;
}

bool MessageTransport::send(int id, const core::String &payload) {
	if (payload.empty() || payload.size() > MaxFrameBytes || _state->identity < 0) {
		return false;
	}
	bool found = false;
	// Broadcast preflight: failure must not queue a partial broadcast.
	for (const Peer &peer : _state->peers) {
		if ((_state->server && (id == -1 || id == peer.id)) || (!_state->server && id == 0)) {
			if (peer.outgoing.size() - peer.sent + payload.size() + 5 > MaxQueuedBytes) {
				_state->error = "Outbound queue limit exceeded";
				return false;
			}
		}
	}
	for (Peer &peer : _state->peers) {
		if ((_state->server && (id == -1 || id == peer.id)) || (!_state->server && id == 0)) {
			if (!queue(peer, Data, payload.c_str(), payload.size())) {
				_state->error = "Outbound queue limit exceeded";
				return false;
			}
			found = true;
		}
	}
	return found;
}

void MessageTransport::update() {
	if (_state->listener != InvalidSocketId) {
		for (size_t i = 0; i < MaxPeers; ++i) {
			SocketId socket = accept(_state->listener, nullptr, nullptr);
			if (socket == InvalidSocketId) {
				break;
			}
			if (_state->peers.size() >= MaxPeers || !isValidSocketId(socket) || !nonblocking(socket) ||
				_state->nextPeer == INT_MAX) {
				drop(socket);
				continue;
			}
			Peer peer;
			peer.socket = socket;
			peer.id = _state->nextPeer++;
			uint8_t identity[4];
			write32(identity, (uint32_t)peer.id);
			queue(peer, Welcome, identity, 4);
			_state->event(MessageEventType::Connected, peer.id);
			_state->peers.push_back(core::move(peer));
		}
	}
	for (size_t i = _state->peers.size(); i > 0; --i) {
		Peer &peer = _state->peers[i - 1];
		bool failed = false;
		if (peer.connecting) {
			fd_set writable;
			FD_ZERO(&writable);
			FD_SET(peer.socket, &writable);
			timeval zero{};
			if (select((int)peer.socket + 1, nullptr, &writable, nullptr, &zero) <= 0) {
				continue;
			}
			int code = 0;
#ifdef _WIN32
			int length = sizeof(code);
#else
			socklen_t length = sizeof(code);
#endif
			failed = getsockopt(peer.socket, SOL_SOCKET, SO_ERROR, (char *)&code, &length) != 0 || code != 0;
			peer.connecting = false;
		}
		for (int attempt = 0; !failed && !peer.ended && attempt < 16 && peer.sent < peer.outgoing.size(); ++attempt) {
			const size_t bytes = core_min(peer.outgoing.size() - peer.sent, (size_t)16384);
#ifdef MSG_NOSIGNAL
			constexpr int flags = MSG_NOSIGNAL;
#else
			constexpr int flags = 0;
#endif
			const network_return count =
				::send(peer.socket, (const char *)peer.outgoing.data() + peer.sent, (int)bytes, flags);
			if (count > 0) {
				peer.sent += (size_t)count;
			} else {
				peer.ended = count == 0 || !pending();
				break;
			}
		}
		if (peer.sent == peer.outgoing.size()) {
			peer.outgoing.clear();
			peer.sent = 0;
		}
		for (int attempt = 0; !failed && !peer.ended && attempt < 16; ++attempt) {
			uint8_t buffer[16384];
			const network_return count = recv(peer.socket, (char *)buffer, sizeof(buffer), 0);
			if (count <= 0) {
				peer.ended = count == 0 || !pending();
				break;
			}
			if (peer.incoming.size() + (size_t)count > MaxQueuedBytes) {
				failed = true;
				break;
			}
			peer.incoming.append(buffer, (size_t)count);
		}
		size_t consumed = 0;
		for (int frame = 0; !failed && frame < 32 && peer.incoming.size() - consumed >= 5; ++frame) {
			const uint8_t *header = peer.incoming.data() + consumed;
			const uint32_t bytes = read32(header);
			const uint8_t type = header[4];
			if (bytes > MaxFrameBytes || (type != Welcome && type != Data)) {
				failed = true;
				break;
			}
			if (peer.incoming.size() - consumed < bytes + 5u) {
				break;
			}
			if (type == Welcome) {
				if (_state->server || _state->identity >= 0 || bytes != 4) {
					failed = true;
					break;
				}
				const uint32_t identity = read32(header + 5);
				if (identity == 0 || identity > INT_MAX) {
					failed = true;
					break;
				}
				_state->identity = (int)identity;
				_state->event(MessageEventType::Connected, 0);
			} else {
				if (_state->identity < 0 || _state->events.size() >= MaxEvents) {
					failed = true;
					break;
				}
				_state->event(MessageEventType::Message, peer.id, core::String((const char *)header + 5, bytes));
			}
			consumed += bytes + 5;
		}
		if (consumed) {
			peer.incoming.erase((size_t)0, consumed);
		}
		if (peer.ended) {
			// EOF ends receiving, not decoding. Retain complete frames for the
			// next bounded update; discard only an incomplete trailing frame.
			const size_t remaining = peer.incoming.size();
			failed |= remaining < 5 || (remaining >= 5 && (read32(peer.incoming.data()) > MaxFrameBytes ||
														   remaining < read32(peer.incoming.data()) + 5u));
		}
		if (failed) {
			_state->error = "Peer disconnected or sent an invalid/bounded-out frame";
			_state->event(MessageEventType::Disconnected, peer.id);
			drop(peer.socket);
			_state->peers.erase(i - 1);
			if (!_state->server) {
				_state->identity = -1;
			}
		}
	}
}

const core::DynamicArray<MessageEvent> &MessageTransport::events() const {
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
	_state->events.erase((size_t)0);
	return true;
}

MessageChannel::Mode MessageTransport::mode() const {
	if (server()) {
		return Mode::Host;
	}
	return active() ? Mode::Client : Mode::Offline;
}

bool MessageTransport::server() const {
	return _state->server;
}

bool MessageTransport::active() const {
	return _state->listener != InvalidSocketId || !_state->peers.empty();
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
