/**
 * @file
 */

#include "Base64.h"
#include "core/ArrayLength.h"
#include "core/Common.h"
#include "io/MemoryReadStream.h"
#include "io/Stream.h"
#include <ctype.h>

namespace io {
namespace Base64 {
namespace _priv {
/**
 * This array is a LUT specified in RFC 4648
 */
static const char LUT[] = {'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H', 'I', 'J', 'K', 'L', 'M', 'N', 'O', 'P',
						   'Q', 'R', 'S', 'T', 'U', 'V', 'W', 'X', 'Y', 'Z', 'a', 'b', 'c', 'd', 'e', 'f',
						   'g', 'h', 'i', 'j', 'k', 'l', 'm', 'n', 'o', 'p', 'q', 'r', 's', 't', 'u', 'v',
						   'w', 'x', 'y', 'z', '0', '1', '2', '3', '4', '5', '6', '7', '8', '9', '+', '/'};

static CORE_FORCE_INLINE void encode0(const uint8_t src[3], uint8_t dst[4], core::String &out, int bytes) {
	dst[0] = (src[0] & 0xfc) >> 2;
	dst[1] = ((src[0] & 0x03) << 4) + ((src[1] & 0xf0) >> 4);
	dst[2] = ((src[1] & 0x0f) << 2) + ((src[2] & 0xc0) >> 6);
	dst[3] = src[2] & 0x3f;

	for (int i = 0; i < bytes; ++i) {
		out += _priv::LUT[dst[i]];
	}
}

static constexpr int8_t REV_LUT[256] = {
	-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
	-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
	-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,62,-1,-1,-1,63,
	52,53,54,55,56,57,58,59,60,61,-1,-1,-1,-1,-1,-1,
	-1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9,10,11,12,13,14,
	15,16,17,18,19,20,21,22,23,24,25,-1,-1,-1,-1,-1,
	-1,26,27,28,29,30,31,32,33,34,35,36,37,38,39,40,
	41,42,43,44,45,46,47,48,49,50,51,-1,-1,-1,-1,-1,
	-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
	-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
	-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
	-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
	-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
	-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
	-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
	-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1
};

CORE_NO_SANITIZE_ADDRESS static bool decodeBytes(io::WriteStream &stream, const uint8_t *data, size_t len) {
	uint8_t outBuf[4096];
	size_t outPos = 0;
	uint8_t src[4];
	int bytes = 0;
	stream.reserve((int)((len / 4u) * 3u));

	size_t i = 0;
	// Fast path: full 4-byte groups
	while (i + 4u <= len) {
		const int8_t a = REV_LUT[data[i]];
		const int8_t b = REV_LUT[data[i + 1]];
		const int8_t c = REV_LUT[data[i + 2]];
		const int8_t d = REV_LUT[data[i + 3]];
		if ((a | b | c | d) < 0) {
			break;
		}
		if (outPos + 3u > sizeof(outBuf)) {
			if (stream.write(outBuf, outPos) != (int)outPos) {
				return false;
			}
			outPos = 0;
		}
		outBuf[outPos++] = (uint8_t)((a << 2) | (b >> 4));
		outBuf[outPos++] = (uint8_t)(((b & 0x0f) << 4) | (c >> 2));
		outBuf[outPos++] = (uint8_t)(((c & 0x03) << 6) | d);
		i += 4u;
	}

	// Tail / padding / early terminator
	for (; i < len; ++i) {
		const uint8_t val = data[i];
		if (val == '=') {
			break;
		}
		const int8_t v = REV_LUT[val];
		if (v < 0) {
			break;
		}
		src[bytes++] = (uint8_t)v;
		if (bytes == 4) {
			if (outPos + 3u > sizeof(outBuf)) {
				if (stream.write(outBuf, outPos) != (int)outPos) {
					return false;
				}
				outPos = 0;
			}
			outBuf[outPos++] = (uint8_t)((src[0] << 2) | (src[1] >> 4));
			outBuf[outPos++] = (uint8_t)(((src[1] & 0x0f) << 4) | (src[2] >> 2));
			outBuf[outPos++] = (uint8_t)(((src[2] & 0x03) << 6) | src[3]);
			bytes = 0;
		}
	}

	if (bytes > 1) {
		for (int j = bytes; j < 4; ++j) {
			src[j] = 0;
		}
		if (outPos + 3u > sizeof(outBuf)) {
			if (stream.write(outBuf, outPos) != (int)outPos) {
				return false;
			}
			outPos = 0;
		}
		const int emit = bytes - 1;
		if (emit >= 1) {
			outBuf[outPos++] = (uint8_t)((src[0] << 2) | (src[1] >> 4));
		}
		if (emit >= 2) {
			outBuf[outPos++] = (uint8_t)(((src[1] & 0x0f) << 4) | (src[2] >> 2));
		}
		if (emit >= 3) {
			outBuf[outPos++] = (uint8_t)(((src[2] & 0x03) << 6) | src[3]);
		}
	}

	if (outPos > 0) {
		if (stream.write(outBuf, outPos) != (int)outPos) {
			return false;
		}
	}
	return true;
}

} // namespace _priv

core::String encode(io::ReadStream &stream) {
	core::String str;
	uint8_t source[3];
	uint8_t dest[4];

	int bytes = 0;
	while (!stream.eos()) {
		uint8_t val = 0;
		if (stream.readUInt8(val) != 0) {
			return core::String::Empty;
		}
		source[bytes++] = val;
		if (bytes == 3) {
			_priv::encode0(source, dest, str, lengthof(dest));
			bytes = 0;
		}
	}

	// handle remaining bytes
	if (bytes) {
		for (int i = bytes; i < 3; ++i) {
			source[i] = '\0';
		}
		_priv::encode0(source, dest, str, bytes + 1);
		while (bytes++ < 3) {
			str += '=';
		}
	}

	return str;
}

bool decode(io::WriteStream &stream, io::ReadStream &input) {
	uint8_t inBuf[4096];
	uint8_t outBuf[3072];
	size_t outPos = 0;
	uint8_t src[4];
	int bytes = 0;
	bool done = false;

	while (!done && !input.eos()) {
		const int n = input.read(inBuf, sizeof(inBuf));
		if (n < 0) {
			return false;
		}
		if (n == 0) {
			break;
		}
		for (int i = 0; i < n; ++i) {
			const uint8_t val = inBuf[i];
			if (val == '=') {
				done = true;
				break;
			}
			const int8_t v = _priv::REV_LUT[val];
			if (v < 0) {
				done = true;
				break;
			}
			src[bytes++] = (uint8_t)v;
			if (bytes == 4) {
				if (outPos + 3u > sizeof(outBuf)) {
					if (stream.write(outBuf, outPos) != (int)outPos) {
						return false;
					}
					outPos = 0;
				}
				outBuf[outPos++] = (uint8_t)((src[0] << 2) | (src[1] >> 4));
				outBuf[outPos++] = (uint8_t)(((src[1] & 0x0f) << 4) | (src[2] >> 2));
				outBuf[outPos++] = (uint8_t)(((src[2] & 0x03) << 6) | src[3]);
				bytes = 0;
			}
		}
	}

	if (bytes > 1) {
		for (int i = bytes; i < 4; ++i) {
			src[i] = 0;
		}
		if (outPos + 3u > sizeof(outBuf)) {
			if (stream.write(outBuf, outPos) != (int)outPos) {
				return false;
			}
			outPos = 0;
		}
		const int emit = bytes - 1;
		if (emit >= 1) {
			outBuf[outPos++] = (uint8_t)((src[0] << 2) | (src[1] >> 4));
		}
		if (emit >= 2) {
			outBuf[outPos++] = (uint8_t)(((src[1] & 0x0f) << 4) | (src[2] >> 2));
		}
		if (emit >= 3) {
			outBuf[outPos++] = (uint8_t)(((src[2] & 0x03) << 6) | src[3]);
		}
	}

	if (outPos > 0) {
		if (stream.write(outBuf, outPos) != (int)outPos) {
			return false;
		}
	}
	return true;
}

bool decode(io::WriteStream &stream, const core::String &input) {
	return _priv::decodeBytes(stream, (const uint8_t *)input.c_str(), input.size());
}

core::String base64urlToBase64(const core::String &input) {
	core::String output;
	output.reserve(input.size() + 4);
	for (size_t i = 0; i < input.size(); ++i) {
		char c = input[i];
		if (c == '-') {
			output += '+';
		} else if (c == '_') {
			output += '/';
		} else {
			output += c;
		}
	}
	// add padding
	while (output.size() % 4 != 0) {
		output += '=';
	}
	return output;
}

CORE_NO_SANITIZE_ADDRESS bool isValid(const core::String &text) {
	const size_t len = text.size();
	if (len % 4 != 0) {
		return false;
	}
	const uint8_t *s = (const uint8_t *)text.c_str();
	size_t checkLen = len;
	if (checkLen >= 1 && s[checkLen - 1] == '=') {
		--checkLen;
		if (checkLen >= 1 && s[checkLen - 1] == '=') {
			--checkLen;
		}
	}
	for (size_t i = 0; i < checkLen; ++i) {
		if (_priv::REV_LUT[s[i]] < 0) {
			return false;
		}
	}
	return true;
}

} // namespace Base64
} // namespace util
