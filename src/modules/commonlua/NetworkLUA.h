/**
 * @file
 */

#pragma once

struct lua_State;

namespace network {
class MessageChannel;
}

const char *clua_metanet();
void clua_networkregister(lua_State *s);
void clua_setnetworkchannel(lua_State *s, network::MessageChannel *channel);
