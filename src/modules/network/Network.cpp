/**
 * @file
 */

#include "Network.h"
#ifdef __EMSCRIPTEN__
#include <emscripten/websocket.h>
#endif

namespace network {

bool isNetworkSupported() {
#ifdef __EMSCRIPTEN__
	return emscripten_websocket_is_supported();
#else
	return true;
#endif
}

} // namespace network
