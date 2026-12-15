/**
 * @file
 */

#include "NetworkLUA.h"
#include "commonlua/LUAFunctions.h"
#include "network/MessageChannel.h"
#include <limits.h>
#include <string.h>

static constexpr const char *NetworkChannelRegistryKey = "vengi.networkChannel";

const char *clua_metanet() {
	return "__meta_net";
}

static network::MessageChannel *clua_networkchannel(lua_State *s) {
	lua_getfield(s, LUA_REGISTRYINDEX, NetworkChannelRegistryKey);
	network::MessageChannel *channel = (network::MessageChannel *)lua_touserdata(s, -1);
	lua_pop(s, 1);
	return channel;
}

void clua_setnetworkchannel(lua_State *s, network::MessageChannel *channel) {
	if (channel) {
		lua_pushlightuserdata(s, channel);
	} else {
		lua_pushnil(s);
	}
	lua_setfield(s, LUA_REGISTRYINDEX, NetworkChannelRegistryKey);
}

static int clua_net_status(lua_State *s) {
	const network::MessageChannel *channel = clua_networkchannel(s);
	const network::MessageChannel::Mode mode = channel ? channel->mode() : network::MessageChannel::Mode::Offline;
	lua_pushstring(s, mode == network::MessageChannel::Mode::Host	 ? "host"
					  : mode == network::MessageChannel::Mode::Client ? "client"
																		 : "offline");
	lua_pushinteger(s, channel ? channel->localPeer() : -1);
	return 2;
}

static int clua_net_status_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "status",
		"summary": "Read the current play session's network role and local peer ID.",
		"returns": [
			{"type": "string", "description": "offline, host or client."},
			{"type": "integer", "description": "Local peer ID, or -1 while disconnected."}
		]})");
	return 1;
}

static int clua_net_send(lua_State *s) {
	network::MessageChannel *channel = clua_networkchannel(s);
	const lua_Integer peer = luaL_checkinteger(s, 1);
	luaL_argcheck(s, peer >= -1 && peer <= INT_MAX, 1, "peer out of range");
	size_t length;
	const char *payload = luaL_checklstring(s, 2, &length);
	if (!channel || length == 0 || length > network::MessageChannel::MaxFrameBytes || memchr(payload, '\0', length)) {
		lua_pushboolean(s, false);
		return 1;
	}
	lua_pushboolean(s, channel->send((int)peer, core::String(payload, length)));
	return 1;
}

static int clua_net_send_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "send",
		"summary": "Queue a message on the play session's channel.",
		"parameters": [
			{"name": "peer", "type": "integer", "description": "Peer ID. The host can broadcast with -1. Clients send to 0."},
			{"name": "payload", "type": "string", "description": "Message text, from 1 through 65536 bytes, without NUL characters."}
		],
		"returns": [
			{"type": "boolean", "description": "True if the message was queued."}
		]})");
	return 1;
}

static int clua_net_receive(lua_State *s) {
	network::MessageChannel *channel = clua_networkchannel(s);
	network::MessageEvent event;
	if (!channel || !channel->receive(event)) {
		return 0;
	}
	lua_pushstring(s, event.type == network::MessageEventType::Connected	  ? "connected"
					  : event.type == network::MessageEventType::Disconnected ? "disconnected"
																						  : "message");
	lua_pushinteger(s, event.peer);
	lua_pushlstring(s, event.payload.c_str(), event.payload.size());
	return 3;
}

static int clua_net_receive_jsonhelp(lua_State *s) {
	lua_pushstring(s, R"({
		"name": "receive",
		"summary": "Consume one play session event. Returns nil when the event queue is empty.",
		"returns": [
			{"type": "string", "description": "connected, disconnected or message."},
			{"type": "integer", "description": "Transport-assigned peer ID."},
			{"type": "string", "description": "Message text, or an empty string for connection events."}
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
}
