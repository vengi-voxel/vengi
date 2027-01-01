/**
 * @file
 */
#include "MessageTransport.h"
#include "Network.h"
#include "NetworkImpl.h"
#include "app/Async.h"
#include "app/I18NMarkers.h"
#include "core/TimeProvider.h"
#include "core/collection/Buffer.h"
#include "core/collection/DynamicArray.h"
#include <errno.h>
#include <limits.h>
#include <string.h>

namespace network {
namespace {
constexpr uint8_t Welcome = 1, Data = 2, Roster = 6;
constexpr size_t HeaderBytes = 5;
constexpr size_t ChunkBytes = 16384;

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
	if (setsockopt(socket, SOL_SOCKET, SO_NOSIGPIPE, &enabled, sizeof(enabled)) != 0) {
		return false;
	}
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
	const char *ended = nullptr;
	core::Buffer<uint8_t> incoming, outgoing;
	size_t sent = 0;
	size_t consumed = 0;

	bool fits(size_t bytes) const {
		return outgoing.size() - sent + HeaderBytes + bytes <= MessageTransport::MaxQueuedBytes;
	}

	void queue(uint8_t type, const void *payload, size_t bytes) {
		if (sent && outgoing.size() + HeaderBytes + bytes > MessageTransport::MaxQueuedBytes) {
			outgoing.erase((size_t)0, sent);
			sent = 0;
		}
		uint8_t header[HeaderBytes];
		write32(header, (uint32_t)bytes);
		header[4] = type;
		outgoing.append(header, sizeof(header));
		outgoing.append((const uint8_t *)payload, bytes);
	}
};

sockaddr_in resolve(const core::String &hostname) {
	sockaddr_in result{};
#ifdef _WIN32
	// A pending lookup can outlive its transport.
	WSADATA data;
	if (WSAStartup(MAKEWORD(2, 2), &data) != 0) {
		return result;
	}
#endif
	addrinfo hints{}, *addresses = nullptr;
	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_STREAM;
	if (getaddrinfo(hostname.c_str(), nullptr, &hints, &addresses) == 0) {
		result = *(const sockaddr_in *)addresses->ai_addr;
		freeaddrinfo(addresses);
	}
#ifdef _WIN32
	WSACleanup();
#endif
	return result;
}

void pollConnect(Peer &peer) {
	fd_set writable, exceptions;
	FD_ZERO(&writable);
	FD_ZERO(&exceptions);
	FD_SET(peer.socket, &writable);
	FD_SET(peer.socket, &exceptions);
	timeval zero{};
	const int ready = select((int)peer.socket + 1, nullptr, &writable, &exceptions, &zero);
	if (ready == 0 || (ready < 0 && pending())) {
		return;
	}
	int code = 0;
#ifdef _WIN32
	int length = sizeof(code);
#else
	socklen_t length = sizeof(code);
#endif
	if (ready < 0 || getsockopt(peer.socket, SOL_SOCKET, SO_ERROR, (char *)&code, &length) != 0 || code != 0 ||
		FD_ISSET(peer.socket, &exceptions)) {
		peer.ended = "connect_failed";
	}
	peer.connecting = false;
}

void flush(Peer &peer) {
#ifdef MSG_NOSIGNAL
	constexpr int flags = MSG_NOSIGNAL;
#else
	constexpr int flags = 0;
#endif
	for (int attempt = 0; attempt < 16 && peer.sent < peer.outgoing.size(); ++attempt) {
		const size_t bytes = core_min(peer.outgoing.size() - peer.sent, ChunkBytes);
		const network_return count =
			::send(peer.socket, (const char *)peer.outgoing.data() + peer.sent, (int)bytes, flags);
		if (count <= 0) {
			if (count == 0 || !pending()) {
				peer.ended = "send_failed";
			}
			return;
		}
		peer.sent += (size_t)count;
	}
	if (peer.sent == peer.outgoing.size()) {
		peer.outgoing.clear();
		peer.sent = 0;
	}
}

// Read only when the decoder needs more bytes. A slow consumer applies TCP backpressure.
bool readChunk(Peer &peer) {
	uint8_t buffer[ChunkBytes];
	const network_return count = recv(peer.socket, (char *)buffer, sizeof(buffer), 0);
	if (count <= 0) {
		if (count == 0) {
			peer.ended = peer.incoming.size() == peer.consumed ? "closed" : "truncated_frame";
		} else if (!pending()) {
			peer.ended = "receive_failed";
		}
		return false;
	}
	if (peer.consumed) {
		peer.incoming.erase((size_t)0, peer.consumed);
		peer.consumed = 0;
	}
	peer.incoming.append(buffer, (size_t)count);
	return true;
}
} // namespace

struct MessageTransport::State {
	SocketId listener = InvalidSocketId;
	core::DynamicArray<Peer> peers;
	Events events;
	Players players;
	bool sharePlayers = false;
	core::String error;
	const char *sendError = nullptr;
	int identity = -1, nextPeer = 1;
	uint16_t port = 0;
	size_t first = 0;
	uint64_t deadline = 0;
	uint32_t timeoutMillis;
	core::Future<sockaddr_in> resolution;
	bool initialized = true;

	bool full() const {
		return events.size() == events.capacity();
	}

	bool fail(const char *reason) {
		error = reason;
		return false;
	}

	void disconnected(int id, const char *reason) {
		if (strcmp(reason, "closed") != 0) {
			error = core::String::format("Peer %i: %s", id, reason);
		}
		events.emplace_back(MessageEventType::Disconnected, id, core::String(), reason);
	}

	const char *startConnect(sockaddr_in address) {
		if (address.sin_family != AF_INET) {
			return "resolve_failed";
		}
		address.sin_port = htons(port);
		Peer peer;
		peer.id = HostPeer;
		peer.socket = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
		if (!isValidSocketId(peer.socket) || !nonblocking(peer.socket)) {
			drop(peer.socket);
			return "socket_setup_failed";
		}
		if (::connect(peer.socket, (sockaddr *)&address, sizeof(address)) != 0) {
			if (!pending()) {
				drop(peer.socket);
				return "connect_failed";
			}
			peer.connecting = true;
		}
		peers.push_back(core::move(peer));
		return nullptr;
	}

	void acceptPeers() {
		for (size_t i = 0; i < MaxPeers && !full(); ++i) {
			Peer peer;
			peer.socket = accept(listener, nullptr, nullptr);
			if (peer.socket == InvalidSocketId) {
				if (!pending()) {
					error = "accept_failed";
				}
				return;
			}
			if (peers.size() >= MaxPeers || nextPeer == INT_MAX) {
				error = "peer_limit";
				drop(peer.socket);
				continue;
			}
			if (!isValidSocketId(peer.socket) || !nonblocking(peer.socket)) {
				error = "socket_setup_failed";
				drop(peer.socket);
				continue;
			}
			peer.id = nextPeer++;
			uint8_t bytes[4];
			write32(bytes, (uint32_t)peer.id);
			peer.queue(Welcome, bytes, sizeof(bytes));
			events.emplace_back(MessageEventType::Connected, peer.id, core::String());
			peers.push_back(core::move(peer));
		}
	}

	bool decode(Peer &peer) {
		const size_t available = peer.incoming.size() - peer.consumed;
		if (available < HeaderBytes) {
			return false;
		}
		const uint8_t *header = peer.incoming.data() + peer.consumed;
		const size_t bytes = read32(header);
		const bool welcome = identity < 0;
		const bool roster = !welcome && identity > 0 && header[4] == Roster;
		if (roster ? (!bytes || bytes % 4 || bytes > MaxPeers * 4)
				   : welcome ? (header[4] != Welcome || bytes != 4)
							 : (header[4] != Data || !bytes || bytes > MaxFrameBytes)) {
			peer.ended = "invalid_frame";
			return false;
		}
		if (available < HeaderBytes + bytes) {
			return false;
		}
		const uint8_t *payload = header + HeaderBytes;
		if (roster) {
			players.resize(1);
			for (size_t offset = 0; offset < bytes; offset += 4) {
				const uint32_t id = read32(payload + offset);
				if (id > INT_MAX || (int)id <= players.back().peer) {
					peer.ended = "invalid_roster";
					return false;
				}
				players.push_back({(int)id, {}});
			}
		} else if (welcome) {
			const uint32_t id = read32(payload);
			if (!id || id > INT_MAX) {
				peer.ended = "invalid_identity";
				return false;
			}
			identity = (int)id;
			players.push_back({HostPeer, {}});
			players.push_back({identity, {}});
			events.emplace_back(MessageEventType::Connected, HostPeer, core::String());
		} else {
			if (!validPayload(payload, bytes)) {
				peer.ended = "invalid_payload";
				return false;
			}
			events.emplace_back(MessageEventType::Message, peer.id, core::String((const char *)payload, bytes));
		}
		peer.consumed += HeaderBytes + bytes;
		return true;
	}

	void service(Peer &peer) {
		if (identity < 0 && core::TimeProvider::systemMillis() >= deadline) {
			peer.ended = peer.connecting ? "connect_timeout" : "handshake_timeout";
			return;
		}
		if (peer.connecting) {
			pollConnect(peer);
			if (peer.connecting || peer.ended) {
				return;
			}
		}
		flush(peer);
		int reads = 0;
		for (int frames = 0; !peer.ended && !full() && frames < 32;) {
			if (decode(peer)) {
				++frames;
			} else if (peer.ended || reads++ >= 16 || !readChunk(peer)) {
				break;
			}
		}
	}
};

MessageTransport::MessageTransport(uint32_t timeoutMillis) : _state(new State) {
	_state->timeoutMillis = timeoutMillis;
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
	_state->players.clear();
	_state->events.clear();
	_state->identity = -1;
	_state->port = 0;
	_state->resolution = {};
	_state->first = 0;
	_state->error.clear();
	_state->sendError = nullptr;
	_state->nextPeer = 1;
}

void MessageTransport::sharePlayers() {
	_state->sharePlayers = true;
}

bool MessageTransport::host(uint16_t port, const core::String &bindAddress) {
	close();
	if (!isNetworkSupported()) {
		return _state->fail("unsupported");
	}
	if (!_state->initialized) {
		return _state->fail("socket_init_failed");
	}
	SocketId socket = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (!isValidSocketId(socket)) {
		drop(socket);
		_state->error = "Could not create listening socket";
		return false;
	}
	int enabled = 1;
	if (setsockopt(socket, SOL_SOCKET, SO_REUSEADDR, (const char *)&enabled, sizeof(enabled)) != 0) {
		drop(socket);
		return _state->fail("socket_setup_failed");
	}
	sockaddr_in address{};
	address.sin_family = AF_INET;
	address.sin_port = htons(port);
	if (inet_pton(AF_INET, bindAddress.c_str(), &address.sin_addr) != 1 || !nonblocking(socket) ||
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
		return _state->fail("getsockname_failed");
	}
	_state->listener = socket;
	_state->identity = 0;
	_state->players.push_back({HostPeer, {}});
	_state->port = ntohs(address.sin_port);
	return true;
}

bool MessageTransport::connect(const core::String &hostname, uint16_t port) {
	close();
	if (!isNetworkSupported()) {
		return _state->fail("unsupported");
	}
	if (!_state->initialized) {
		return _state->fail("socket_init_failed");
	}
	if (!port || hostname.empty()) {
		return _state->fail("invalid_endpoint");
	}
	_state->port = port;
	_state->deadline = core::TimeProvider::systemMillis() + _state->timeoutMillis;
	sockaddr_in address{};
	if (inet_pton(AF_INET, hostname.c_str(), &address.sin_addr) == 1) {
		address.sin_family = AF_INET;
		const char *failure = _state->startConnect(address);
		return !failure || _state->fail(failure);
	}
	// The worker owns its input and result, so close/reconnect can abandon a pending lookup.
	_state->resolution = app::async([hostname]() { return resolve(hostname); });
	return _state->resolution.valid() || _state->fail("resolve_failed");
}

bool MessageTransport::send(int id, const core::String &payload) {
	_state->sendError = nullptr;
	if (!validPayload(payload.c_str(), payload.size())) {
		_state->sendError = "invalid_payload";
	} else if (_state->identity < 0) {
		_state->sendError = active() ? "not_connected" : "offline";
	} else if (!server() && id != HostPeer) {
		_state->sendError = "invalid_peer";
	}
	if (_state->sendError) {
		return false;
	}
	// Preflight every destination before committing a broadcast.
	Peer *targets[MaxPeers];
	size_t count = 0;
	for (Peer &peer : _state->peers) {
		if (peer.ended || (id != Broadcast && id != peer.id)) {
			continue;
		}
		if (!peer.fits(payload.size())) {
			_state->sendError = "queue_full";
			_state->error = core::String::format("Peer %i: queue_full", peer.id);
			return false;
		}
		targets[count++] = &peer;
	}
	if (!count) {
		_state->sendError = "unknown_peer";
		return false;
	}
	for (size_t i = 0; i < count; ++i) {
		targets[i]->queue(Data, payload.c_str(), payload.size());
	}
	return true;
}

void MessageTransport::update() {
	State &state = *_state;
	if (state.resolution.valid()) {
		const bool expired = core::TimeProvider::systemMillis() >= state.deadline;
		if (!expired && !state.resolution.ready()) {
			return;
		}
		const char *failure = expired ? "connect_timeout" : state.startConnect(state.resolution.get());
		if (failure) {
			state.disconnected(HostPeer, failure);
		}
		state.resolution = {};
	}
	if (server()) {
		state.acceptPeers();
	}
	// Rotate only when a consumer has made space for at least one event.
	const size_t count = state.peers.size();
	const size_t first = state.first;
	if (count && !state.full()) {
		state.first = (first + 1) % count;
	}
	for (size_t i = 0; i < count; ++i) {
		Peer &peer = state.peers[(first + i) % count];
		if (!peer.ended) {
			state.service(peer);
		}
		if (peer.ended && !state.full()) {
			state.disconnected(peer.id, peer.ended);
			drop(peer.socket);
			if (!server()) {
				state.identity = -1;
				state.players.clear();
			}
		}
	}
	for (size_t i = count; i > 0; --i) {
		if (state.peers[i - 1].socket == InvalidSocketId) {
			state.peers.erase(i - 1);
		}
	}
	if (server() && (state.players.size() != count + 1 || state.peers.size() != count)) {
		// Native rooms have no accounts. Share stable guest numbers only when the membership changes.
		const bool group = state.players.size() > 2 || state.peers.size() > 1;
		state.players.resize(1);
		uint8_t ids[MaxPeers * 4];
		for (const Peer &peer : state.peers) {
			write32(ids + (state.players.size() - 1) * 4, (uint32_t)peer.id);
			state.players.push_back({peer.id, {}});
		}
		if (group && state.sharePlayers) {
			for (Peer &peer : state.peers) {
				const size_t bytes = state.peers.size() * 4;
				if (peer.fits(bytes)) {
					peer.queue(Roster, ids, bytes);
				} else {
					peer.ended = "queue_full";
				}
			}
		}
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
	if (server()) {
		return Mode::Host;
	}
	return active() ? Mode::Client : Mode::Offline;
}

const char *MessageTransport::connectionState() const {
	if (server()) {
		return N_("listening");
	}
	if (_state->resolution.valid()) {
		return N_("resolving");
	}
	if (_state->peers.empty()) {
		return N_("offline");
	}
	if (_state->peers[0].connecting) {
		return N_("connecting");
	}
	return _state->identity < 0 ? N_("handshaking") : N_("connected");
}

const char *MessageTransport::sendError() const {
	return _state->sendError;
}

bool MessageTransport::server() const {
	return _state->listener != InvalidSocketId;
}

bool MessageTransport::active() const {
	return server() || _state->resolution.valid() || !_state->peers.empty();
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
