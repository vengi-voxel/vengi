/**
 * @file
 */

#include "UUID.h"
#include <random>

namespace core {

static constexpr int8_t HexLookup[256] = {
	-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
	-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
	-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
	 0, 1, 2, 3, 4, 5, 6, 7, 8, 9,-1,-1,-1,-1,-1,-1,
	-1,10,11,12,13,14,15,-1,-1,-1,-1,-1,-1,-1,-1,-1,
	-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
	-1,10,11,12,13,14,15,-1,-1,-1,-1,-1,-1,-1,-1,-1,
	-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
	-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
	-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
	-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
	-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
	-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
	-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
	-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
	-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1
};

UUID::UUID(const String &uuid) {
	parse(uuid.c_str(), uuid.size());
}

UUID::UUID(const char *uuid, size_t len) {
	parse(uuid, len);
}

CORE_NO_SANITIZE_ADDRESS bool UUID::parse(const char *uuid, size_t len) {
	// parse a UUID string of form xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx
	_data[0] = 0;
	_data[1] = 0;
	if (uuid == nullptr || len != 36) {
		return false;
	}
	if (uuid[8] != '-' || uuid[13] != '-' || uuid[18] != '-' || uuid[23] != '-') {
		return false;
	}
	uint64_t high = 0;
	uint64_t low = 0;
	for (int i = 0; i < 18; ++i) {
		if (i == 8 || i == 13) {
			continue;
		}
		const int8_t nibble = HexLookup[(uint8_t)uuid[i]];
		if (nibble < 0) {
			return false;
		}
		high = (high << 4) | (uint64_t)nibble;
	}
	for (int i = 19; i < 36; ++i) {
		if (i == 23) {
			continue;
		}
		const int8_t nibble = HexLookup[(uint8_t)uuid[i]];
		if (nibble < 0) {
			return false;
		}
		low = (low << 4) | (uint64_t)nibble;
	}
	_data[0] = high;
	_data[1] = low;
	return true;
}

UUID &UUID::operator=(const String &uuid) {
	parse(uuid.c_str(), uuid.size());
	return *this;
}

CORE_NO_SANITIZE_ADDRESS String UUID::str() const {
	if (!isValid()) {
		return "";
	}
	static const char hex[17] = "0123456789ABCDEF";
	char buf[37];
	const uint64_t high = _data[0];
	const uint64_t low = _data[1];
	int p = 0;
	for (int shift = 60; shift >= 0; shift -= 4) {
		if (p == 8 || p == 13) {
			buf[p++] = '-';
		}
		buf[p++] = hex[(high >> shift) & 0xFU];
	}
	buf[p++] = '-';
	for (int shift = 60; shift >= 0; shift -= 4) {
		if (p == 23) {
			buf[p++] = '-';
		}
		buf[p++] = hex[(low >> shift) & 0xFU];
	}
	buf[36] = '\0';
	return String(buf, 36);
}

// https://www.ietf.org/rfc/rfc4122.txt
UUID UUID::generate() {
	UUID u;
	// Reuse a per-thread generator; constructing mt19937_64 from random_device
	// on every call dominated SceneGraphNode / SceneGraph construction.
	static thread_local std::mt19937_64 gen{std::random_device{}()};
	static thread_local std::uniform_int_distribution<uint64_t> dis;
	uint64_t a = dis(gen);
	uint64_t b = dis(gen);
	// set version to 4 (bits 12-15 of time_hi_and_version)
	a &= 0xFFFFFFFFFFFF0FFFULL;
	a |= (uint64_t)0x4 << 12;
	// set variant to 10xx (most significant two bits of clock_seq_hi_and_reserved)
	b &= 0x3FFFFFFFFFFFFFFFULL;
	b |= 0x8000000000000000ULL;
	u._data[0] = a;
	u._data[1] = b;
	return u;
}

} // namespace core
