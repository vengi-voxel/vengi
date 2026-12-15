/**
 * @file
 */

#include "NetworkLUA.h"
#include "commonlua/LUAFunctions.h"
#include "network/MessageChannel.h"
#include <limits.h>

using network::MessageChannel;

static constexpr const char *NetworkChannelRegistryKey = "vengi.networkChannel";

const char *clua_metanet() {
	return "__meta_net";
}

static MessageChannel *clua_networkchannel(lua_State *s) {
	lua_getfield(s, LUA_REGISTRYINDEX, NetworkChannelRegistryKey);
	MessageChannel *channel = (MessageChannel *)lua_touserdata(s, -1);
	lua_pop(s, 1);
	return channel;
}

void clua_setnetworkchannel(lua_State *s, MessageChannel *channel) {
	if (channel) {
		lua_pushlightuserdata(s, channel);
	} else {
		lua_pushnil(s);
	}
	lua_setfield(s, LUA_REGISTRYINDEX, NetworkChannelRegistryKey);
}

static int clua_net_status(lua_State *s) {
	const MessageChannel *channel = clua_networkchannel(s);
	const MessageChannel::Mode mode = channel ? channel->mode() : MessageChannel::Mode::Offline;
	lua_pushstring(s, mode == MessageChannel::Mode::Host	 ? "host"
					  : mode == MessageChannel::Mode::Client ? "client"
															 : "offline");
	lua_pushinteger(s, channel ? channel->localPeer() : -1);
	lua_pushstring(s, channel ? channel->connectionState() : "offline");
	return 3;
}

static int clua_net_status_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "status",
		"summary": "Read the current play session's network role and local peer ID.",
		"returns": [
			{"type": "string", "description": "offline, host or client."},
			{"type": "integer", "description": "Local peer ID, or -1 before the handshake completes."},
			{"type": "string", "description": "offline, listening, resolving, connecting, handshaking or connected."}
		]})");
	return 1;
}

static int clua_net_send(lua_State *s) {
	MessageChannel *channel = clua_networkchannel(s);
	luaL_checktype(s, 1, LUA_TNUMBER);
	luaL_checktype(s, 2, LUA_TSTRING);
	const lua_Integer peer = luaL_checkinteger(s, 1);
	luaL_argcheck(s, peer >= MessageChannel::Broadcast && peer <= INT_MAX, 1, "peer out of range");
	size_t length;
	const char *payload = luaL_checklstring(s, 2, &length);
	const char *error;
	if (!MessageChannel::validPayload(payload, length)) {
		error = "invalid_payload";
	} else if (!channel) {
		error = "offline";
	} else if (!channel->send((int)peer, core::String(payload, length))) {
		error = channel->sendError();
	} else {
		lua_pushboolean(s, true);
		return 1;
	}
	lua_pushboolean(s, false);
	lua_pushstring(s, error);
	return 2;
}

static int clua_net_send_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "send",
		"summary": "Queue a message on the play session's channel.",
		"parameters": [
			{"name": "peer", "type": "integer", "description": "Peer ID. The host can broadcast with g_net.BROADCAST (-1). Clients send to g_net.HOST (0)."},
			{"name": "payload", "type": "string", "description": "Message text, from 1 through 65536 bytes, without NUL characters."}
		],
		"returns": [
			{"type": "boolean", "description": "True if the message was queued."},
			{"type": "string", "description": "On failure only. invalid_payload, offline, not_connected, invalid_peer, unknown_peer, queue_full or send_failed."}
		]})");
	return 1;
}

static int clua_net_receive(lua_State *s) {
	MessageChannel *channel = clua_networkchannel(s);
	network::MessageEvent event;
	if (!channel || !channel->receive(event)) {
		lua_pushnil(s);
		return 1;
	}
	lua_pushstring(s, event.type == network::MessageEventType::Connected	  ? "connected"
					  : event.type == network::MessageEventType::Disconnected ? "disconnected"
																			  : "message");
	lua_pushinteger(s, event.peer);
	lua_pushlstring(s, event.payload.c_str(), event.payload.size());
	if (event.reason) {
		lua_pushstring(s, event.reason);
		return 4;
	}
	return 3;
}

static int clua_net_receive_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "receive",
		"summary": "Consume one play session event. Returns nil when the event queue is empty.",
		"returns": [
			{"type": "string", "description": "connected, disconnected or message."},
			{"type": "integer", "description": "Transport-assigned peer ID."},
			{"type": "string", "description": "Message text, or an empty string for connection events."},
			{"type": "string", "description": "Disconnect reason when available, e.g. closed, handshake_timeout, invalid_frame or receive_failed."}
		]})");
	return 1;
}

void clua_networkregister(lua_State *s) {
	// clang-format off
	static const clua_Reg networkFuncs[] = {
		{"status", clua_net_status, clua_net_status_jsonhelp},
		{"send", clua_net_send, clua_net_send_jsonhelp},
		{"receive", clua_net_receive, clua_net_receive_jsonhelp},
		{nullptr, nullptr, nullptr},
	};
	// clang-format on
	clua_registerfuncsglobal(s, networkFuncs, clua_metanet(), "g_net");
	lua_getglobal(s, "g_net");
	lua_pushinteger(s, MessageChannel::HostPeer);
	lua_setfield(s, -2, "HOST");
	lua_pushinteger(s, MessageChannel::Broadcast);
	lua_setfield(s, -2, "BROADCAST");
	lua_pop(s, 1);
}
