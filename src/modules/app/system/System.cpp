/**
 * @file
 */

#include "System.h"

namespace app {

bool isDA1ResponseComplete(const char *response, size_t len) {
	if (response == nullptr || len < 4) {
		return false;
	}
	for (size_t i = 0; i + 3 < len; ++i) {
		if (response[i] == '\033' && response[i + 1] == '[' && response[i + 2] == '?') {
			for (size_t j = i + 3; j < len; ++j) {
				const char ch = response[j];
				if (ch == 'c') {
					return true;
				}
				if ((ch < '0' || ch > '9') && ch != ';') {
					break;
				}
			}
		}
	}
	return false;
}

bool parseDA1SixelResponse(const char *response, size_t len) {
	if (response == nullptr || len < 4) {
		return false;
	}
	for (size_t i = 0; i + 3 < len; ++i) {
		if (response[i] == '\033' && response[i + 1] == '[' && response[i + 2] == '?') {
			size_t j = i + 3;
			int paramIndex = 0;
			int val = 0;
			bool hasDigits = false;
			bool hasSixel = false;
			bool valid = true;
			while (j < len) {
				const char ch = response[j];
				if (ch >= '0' && ch <= '9') {
					val = val * 10 + (ch - '0');
					hasDigits = true;
				} else if (ch == ';') {
					if (paramIndex >= 1 && hasDigits && val == 4) {
						hasSixel = true;
					}
					++paramIndex;
					val = 0;
					hasDigits = false;
				} else if (ch == 'c') {
					if (paramIndex >= 1 && hasDigits && val == 4) {
						hasSixel = true;
					}
					if (hasSixel) {
						return true;
					}
					break;
				} else {
					valid = false;
					break;
				}
				++j;
			}
			if (!valid) {
				continue;
			}
		}
	}
	return false;
}

} // namespace app
