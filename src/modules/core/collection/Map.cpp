/**
 * @file
 */

#include "Map.h"
#include "core/StandardLib.h"
#include <SDL3/SDL_stdinc.h>

namespace core {

CORE_NO_SANITIZE_ADDRESS size_t hashCharPtr::operator()(const char *p) const {
	size_t result = 0;
	const size_t prime = 31;
	for (const char *s = p; *s != '\0'; ++s) {
		int c = *s;
		if (c >= 'A' && c <= 'Z') {
			c += 'a' - 'A';
		}
		result = (size_t)c + (result * prime);
	}
	return result;
}

bool hashCharCompare::operator()(const char *lhs, const char *rhs) const {
	return core_strcasecmp(lhs, rhs) == 0;
}

} // namespace core
