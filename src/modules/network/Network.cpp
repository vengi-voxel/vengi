/**
 * @file
 */

#include "Network.h"

namespace network {

bool isNetworkSupported() {
#ifdef __EMSCRIPTEN__
	return false;
#else
	return true;
#endif
}

} // namespace network
