/**
 * @file
 */

#include "StringUtil.h"
#include "core/ArrayLength.h"
#include "core/Common.h"
#include "core/Path.h"
#include "core/StandardLib.h"
#include "core/Unicode.h"
#include "core/collection/Buffer.h"
#include "math/Scalar.h"
#if 0
#include "core/collection/Map.h"
#endif
#include <SDL3/SDL_stdinc.h>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

namespace core {
namespace string {

core::String escape(const core::String &str) {
	core::String out;
	out.reserve(str.size());
	for (unsigned char c : str) {
		switch (c) {
		case '"': out += "\\\""; break;
		case '\\': out += "\\\\"; break;
		case '\b': out += "\\b"; break;
		case '\f': out += "\\f"; break;
		case '\n': out += "\\n"; break;
		case '\r': out += "\\r"; break;
		case '\t': out += "\\t"; break;
		default:
			if (c < 0x20) {
				out += core::String::format("\\u%04x", (unsigned int)c);
			} else {
				out += (char)c;
			}
		}
	}
	return out;
}

static bool parseUnicodeEscape(const char *&input, int digits, uint32_t &value) {
	value = 0;
	for (int i = 0; i < digits; ++i) {
		const char c = *input;
		int digit;
		if (c >= '0' && c <= '9')
			digit = c - '0';
		else if (c >= 'a' && c <= 'f')
			digit = c - 'a' + 10;
		else if (c >= 'A' && c <= 'F')
			digit = c - 'A' + 10;
		else
			return false;
		value = (value << 4) | digit;
		++input;
	}
	return true;
}

bool parseQuotedString(const char *&input, core::String &out) {
	if (*input != '"')
		return false;
	++input;
	out.clear();
	while (*input && *input != '"') {
		char c = *input++;
		if (c != '\\') {
			out += c;
			continue;
		}
		c = *input;
		if (!c)
			return false;
		++input;
		switch (c) {
		case '"': case '\\': case '/': out += c; break;
		case 'b': out += '\b'; break;
		case 'f': out += '\f'; break;
		case 'n': out += '\n'; break;
		case 'r': out += '\r'; break;
		case 't': out += '\t'; break;
		case 'u': case 'U': {
			uint32_t value;
			if (!parseUnicodeEscape(input, c == 'u' ? 4 : 6, value))
				return false;
			if (value >= 0xd800 && value <= 0xdbff) {
				if (*input != '\\' || input[1] != 'u')
					return false;
				input += 2;
				uint32_t low;
				if (!parseUnicodeEscape(input, 4, low) || low < 0xdc00 || low > 0xdfff)
					return false;
				value = 0x10000 + ((value - 0xd800) << 10) + low - 0xdc00;
			}
			if (value > 0x10ffff || (value >= 0xd800 && value <= 0xdfff))
				return false;
			char utf8[4];
			const int size = core::unicode::toUtf8(value, utf8, sizeof(utf8));
			if (size <= 0)
				return false;
			out.append(utf8, size);
			break;
		}
		default: return false;
		}
	}
	if (*input != '"')
		return false;
	++input;
	return true;
}

size_t len(const char *string) {
	return SDL_strlen(string);
}

int64_t toLong(const char *str) {
	return ::strtoll(str, nullptr, 10);
}

int toInt(const char *str) {
	return SDL_atoi(str);
}

float toFloat(const core::String &str) {
	return (float)SDL_atof(str.c_str());
}

double toDouble(const core::String &str) {
	return SDL_strtod(str.c_str(), nullptr);
}

double toDouble(const char *str) {
	return SDL_strtod(str, nullptr);
}

bool startsWith(const char *string, const char *token) {
	return !SDL_strncmp(string, token, SDL_strlen(token));
}

bool startsWith(const core::String &string, const char *token) {
	const size_t tokensize = SDL_strlen(token);
	if (string.size() < tokensize) {
		return false;
	}
	return !string.compare(0, tokensize, token);
}

bool contains(const char *haystack, const char *needle) {
	const char *pos = (const char *)SDL_strstr(haystack, needle);
	return pos != nullptr;
}

char toUpper(char in) {
	return (char)SDL_toupper((int)in);
}

char toLower(char in) {
	return (char)SDL_tolower((int)in);
}

bool iequals(const core::String &a, const core::String &b) {
	const size_t sz = a.size();
	if (b.size() != sz) {
		return false;
	}
	for (size_t i = 0u; i < sz; ++i) {
		if (toLower(a[i]) != toLower(b[i])) {
			return false;
		}
	}
	return true;
}

const char *after(const char *input, int character) {
	const char *s = SDL_strrchr(input, character);
	if (s != nullptr) {
		++s;
	}
	return s;
}

bool endsWith(const core::String& string, char end, bool ignoreCase) {
	if (string.empty()) {
		return false;
	}
	const size_t strLength = string.size();
	if (ignoreCase) {
		return toLower(string[strLength - 1]) == toLower(end);
	}
	return string[strLength - 1] == end;
}

bool endsWith(const core::String &string, const core::String &end, bool ignoreCase) {
	const size_t strLength = string.size();
	const size_t endLength = end.size();
	if (strLength >= endLength) {
		const size_t index = strLength - endLength;
		if (ignoreCase) {
			for (size_t i = 0; i < endLength; ++i) {
				if (toLower(string[index + i]) != toLower(end[i])) {
					return false;
				}
			}
			return true;
		} else {
			return string.compare(index, endLength, end) == 0;
		}
	}
	return false;
}

core::String toHex(int32_t number) {
	constexpr size_t hexChars = sizeof(int32_t) << 1;
	static const char *digits = "0123456789abcdef";
	core::String rc(8, '0');
	for (size_t i = 0, j = (hexChars - 1) * 4; i < hexChars; ++i, j -= 4) {
		rc[i] = digits[(number >> j) & 0x0f];
	}
	return rc;
}

core::String eraseAllChars(const core::String &str, char chr) {
	if (str.empty()) {
		return str;
	}
	core::String tmp;
	tmp.reserve(str.size() + 1);
	for (auto c : str) {
		if (c == chr) {
			continue;
		}
		tmp += c;
	}
	return tmp;
}

core::String removeAnsiColors(const char* message) {
	core::String out(SDL_strlen(message) + 1, '\0');
	int i = 0;
	for (const char *c = message; *c != '\0'; ++c) {
		// https://en.wikipedia.org/wiki/ANSI_escape_code
		if (*c >= 030 && *c < 037 && *(c + 1) == '[') {
			c += 2;
			while (*c != 'm' && *c != '\0') {
				++c;
			}
			continue;
		}
		out[i++] = *c;
	}
	return out;
}

char *getBeforeToken(char **buffer, const char *token, size_t bufferSize) {
	if (bufferSize <= 0) {
		return nullptr;
	}
	char *begin = *buffer;
	const size_t length = SDL_strlen(token);
	while (**buffer) {
		if (bufferSize <= 0) {
			return nullptr;
		}
		if (SDL_strncmp(*buffer, token, length) == 0) {
			**buffer = '\0';
			*buffer += length;
			return begin;
		}
		++(*buffer);
		--bufferSize;
	}
	*buffer = begin;
	return nullptr;
}

// TODO: take NAME_MAX into account
core::String sanitizeFilename(const core::String &input) {
	static const char unsafeChars[] = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b,
									   0x0c, 0x0d, 0x0e, 0x0f, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16,
									   0x17, 0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f, 0x22, 0x2a,
									   0x2f, 0x3a, 0x3c, 0x3e, 0x3f, 0x5c, 0x7c, 0x7f, 0x00};

	if (input.size() == 0) {
		return input;
	}

	core::String output = input;
	char *c = output.c_str();
	for (; *c; ++c) {
		if (SDL_strchr(unsafeChars, *c)) {
			*c = '_';
		}
	}
	while (output.contains("  ")) {
		output = replaceAll(output, "  ", " ");
	}
	return core::string::trim(output);
}

core::String humanSize(uint64_t bytes) {
	static const char *units[] = {"B", "KB", "MB", "GB", "TB"};
	static const char length = lengthof(units);

	int unitIdx = 0;
	double dblBytes = bytes;
	for (; bytes / 1024 > 0 && unitIdx < length - 1; ++unitIdx, bytes /= 1024) {
		dblBytes = bytes / 1024.0;
	}

	return core::String::format("%.02lf%s", dblBytes, units[unitIdx]);
}

core::String urlEncode(const core::String &inBuf) {
	const char *inBufPos = inBuf.c_str();
	const size_t maxSize = inBuf.size() * 3;
	core::String outBuf;
	outBuf.reserve(maxSize);
	while (inBufPos[0] != '\0') {
		const uint8_t inChr = inBufPos[0];
		if (inChr == '-' || inChr == '.' || inChr == '~' || inChr == '_' || isalnum(inChr)) {
			outBuf += inChr;
		} else {
			outBuf += '%';
			outBuf += toHex((char)(inChr >> 4));
			outBuf += toHex((char)(inChr & 15));
		}
		++inBufPos;
	}
	return outBuf;
}

core::String urlPathEncode(const core::String &inBuf) {
	const char *inBufPos = inBuf.c_str();
	const size_t maxSize = inBuf.size() * 3;
	core::String outBuf;
	outBuf.reserve(maxSize);
	while (inBufPos[0] != '\0') {
		const uint8_t inChr = inBufPos[0];
		if (inChr == '/' || inChr == '-' || inChr == '.' || inChr == '~' || inChr == '_' || isalnum(inChr)) {
			outBuf += inChr;
		} else {
			outBuf += '%';
			outBuf += toHex((char)(inChr >> 4));
			outBuf += toHex((char)(inChr & 15));
		}
		++inBufPos;
	}
	return outBuf;
}

void replaceAllChars(core::String &str, char in, char out) {
	replaceAllChars(str.c_str(), in, out);
}

void replaceAllChars(char *str, char in, char out) {
	char *p = str;
	while (*p != '\0') {
		if (*p == in) {
			*p = out;
		}
		++p;
	}
}

void replaceAllChars(core::String &str, const char *in, char out) {
	if (in == nullptr || *in == '\0') {
		return;
	}
	char *p = str.c_str();
	while (*p != '\0') {
		if (SDL_strchr(in, *p) != nullptr) {
			*p = out;
		}
		++p;
	}
}

core::String replaceAll(const core::String &str, const core::String &searchStr, const char *replaceStr) {
	return replaceAll(str, searchStr, replaceStr, SDL_strlen(replaceStr));
}

core::String replaceAll(const core::String &str, const core::String &searchStr, const char *replaceStr,
						size_t replaceStrSize) {
	if (str.empty()) {
		return str;
	}
	if (searchStr.empty()) {
		return str;
	}

	core::String s = str;
	for (size_t pos = s.find(searchStr); pos != core::String::npos; pos = s.find(searchStr, pos + replaceStrSize)) {
		s.replace(pos, searchStr.size(), replaceStr);
	}
	return s;
}

core::String replaceAll(const core::String &str, const core::String &searchStr, const core::String &replaceStr) {
	if (searchStr.size() == 1 && replaceStr.size() == 1) {
		core::String copy = str;
		replaceAllChars(copy, searchStr[0], replaceStr[0]);
		return copy;
	}
	return replaceAll(str, searchStr, replaceStr.c_str(), replaceStr.size());
}

void splitString(const core::String &string, core::DynamicArray<core::String> &tokens, const char *delimiters) {
	// Skip delimiters at beginning.
	size_t lastPos = string.find_first_not_of(delimiters, 0);
	// Find first "non-delimiter".
	size_t pos = string.find_first_of(delimiters, lastPos);

	while (core::String::npos != pos || core::String::npos != lastPos) {
		// Found a token, add it to the vector.
		tokens.push_back(string.substr(lastPos, pos - lastPos));
		// Skip delimiters. Note the "not_of"
		lastPos = string.find_first_not_of(delimiters, pos);
		// Find next "non-delimiter"
		pos = string.find_first_of(delimiters, lastPos);
	}
}

bool isNumber(const core::String &in) {
	char *end = nullptr;
	double val = SDL_strtod(in.c_str(), &end);
	return end != in.c_str() && *end == '\0' && math::isfinite(val);
}

bool isAlphaNum(int c) {
	return ::SDL_isalnum(c);
}

bool isAlpha(int c) {
	return ::SDL_isalpha(c);
}

bool isInteger(const core::String &in) {
	for (size_t i = 0u; i < in.size(); i++) {
		if (!SDL_isdigit(in[i])) {
			if (i == 0 && in[i] == '-') {
				continue;
			}
			return false;
		}
	}
	return true;
}

bool isIntegerWithPostfix(const core::String &in) {
	for (size_t i = 0u; i < in.size(); i++) {
		if (!SDL_isdigit(in[i])) {
			if (i == 0 && in[i] == '-') {
				continue;
			}
			if (in[i] != 'u' && in[i] != 'U') {
				return false;
			}
		}
	}
	return true;
}

bool isAbsolutePath(const core::String &in) {
	if (in.size() >= 3U && isAlpha(in[0]) && in[1] == ':' && (in[2] == '\\' || in[2] == '/')) {
		return true;
	}
	return in.size() > 1U && (in[0] == '/' || in[0] == '\\');
}

bool isRootPath(const core::String &in) {
	if (in.size() == 3U && isAlpha(in[0]) && in[1] == ':' && (in[2] == '\\' || in[2] == '/')) {
		return true;
	}
	return in.size() == 1U && (in[0] == '/' || in[0] == '\\');
}

core::String addPostfixToFile(const core::String &filename, const core::String &postfix) {
	const core::String &ext = core::string::extractExtension(filename);
	core::String path = core::string::stripExtension(filename);
	path.append(postfix);
	if (!ext.empty()) {
		path.append(".");
		path.append(ext);
	}
	return path;
}

// https://en.wikibooks.org/wiki/Algorithm_Implementation/Strings/Levenshtein_distance#C++
// A specific algorithm for measuring the minimum number of single-character edits (insertions, deletions, or
// substitutions) required to change one string into another.
size_t levenshteinDistance(const core::String &source, const core::String &target) {
	if (source.size() > target.size()) {
		return levenshteinDistance(target, source);
	}

	const size_t minSize = source.size();
	const size_t maxSize = target.size();
	core::Buffer<size_t> levDist(minSize + 1);

	for (size_t i = 0; i <= minSize; ++i) {
		levDist[i] = i;
	}

	for (size_t j = 1; j <= maxSize; ++j) {
		size_t previousDiagonal = levDist[0];
		++levDist[0];

		for (size_t i = 1; i <= minSize; ++i) {
			const size_t previousDiagonalSave = levDist[i];
			if (source[i - 1] == target[j - 1]) {
				levDist[i] = previousDiagonal;
			} else {
				levDist[i] = core_min(core_min(levDist[i - 1], levDist[i]), previousDiagonal) + 1;
			}
			previousDiagonal = previousDiagonalSave;
		}
	}

	return levDist[minSize];
}

#if 0
static double jaroWinklerDistance(const core::String &s1, const core::String &s2) {
	if (s1 == s2) {
		return 1.0; // Exact match
	}

	const size_t s1Len = s1.size();
	const size_t s2Len = s2.size();
	if (s1Len == 0 || s2Len == 0) {
		return 0.0; // No similarity with empty strings
	}

	const size_t matchDistance = core_max(s1Len, s2Len) / 2 - 1;

	core::Buffer<bool> s1Matches(s1Len);
	core::Buffer<bool> s2Matches(s2Len);

	size_t matches = 0;

	// Count matches
	for (size_t i = 0; i < s1Len; ++i) {
		const size_t start = i >= matchDistance ? i - matchDistance : 0;
		const size_t end = core_min(i + matchDistance + 1, s2Len);
		for (size_t j = start; j < end; ++j) {
			if (!s2Matches[j] && s1[i] == s2[j]) { // TODO: tolower?
				s1Matches[i] = true;
				s2Matches[j] = true;
				++matches;
				break;
			}
		}
	}

	if (matches == 0) {
		return 0.0; // No similarity
	}

	// Count transpositions
	size_t transpositions = 0;
	size_t k = 0;
	for (size_t i = 0; i < s1Len; ++i) {
		if (s1Matches[i]) {
			while (!s2Matches[k]) {
				++k;
			}
			if (s1[i] != s2[k]) {
				++transpositions;
			}
			++k;
		}
	}
	transpositions /= 2;

	double jaroScore = (matches / (double)(s1Len) + matches / (double)(s2Len) +
						(matches - transpositions) / (double)(matches)) /
					   3.0;

	// Adjust with Winkler prefix scale
	const double prefixScale = 0.1; // Standard weight for the prefix
	size_t prefixLength = 0;
	for (size_t i = 0; i < core_min(s1Len, s2Len) && s1[i] == s2[i]; ++i) {
		++prefixLength;
	}
	prefixLength = core_min(prefixLength, static_cast<size_t>(4)); // Max prefix length considered is 4

	return jaroScore + (prefixLength * prefixScale * (1.0 - jaroScore));
}

static double cosineSimilarity(const core::String &s1, const core::String &s2) {
	if (s1.empty() || s2.empty()) {
		return 0.0; // No similarity for empty strings
	}

	// Frequency maps for each string
	core::Map<char, size_t> freq1;
	core::Map<char, size_t> freq2;

	for (const char c : s1) {
		size_t val;
		if (freq1.get(c, val)) {
			freq1.put(c, val + 1);
		} else {
			freq1.put(c, 1);
		}
	}
	for (const char c : s2) {
		size_t val;
		if (freq2.get(c, val)) {
			freq2.put(c, val + 1);
		} else {
			freq2.put(c, 1);
		}
	}

	// Calculate dot product and magnitudes
	double dotProduct = 0.0;
	double magnitude1 = 0.0;
	double magnitude2 = 0.0;

	for (const auto &e : freq1) {
		size_t val = 0;
		freq2.get(e->key, val);
		dotProduct += e->value * val;
		magnitude1 += e->value * e->value;
	}
	for (const auto &e : freq2) {
		magnitude2 += e->value * e->value;
	}

	// Avoid division by zero
	if (magnitude1 == 0.0 || magnitude2 == 0.0) {
		return 0.0;
	}

	return dotProduct / (sqrt(magnitude1) * sqrt(magnitude2));
}
#endif

static bool patternMatch(const char *text, const char *pattern, bool ignoreCase);

// Match a single character against a '[...]' group pattern.
// 'p' should point to the first character after '['.
// Returns true if 'c' matches one of the characters in the group.
// On success or failure, 'p' is advanced past the closing ']'.
static bool matchGroup(char c, const char *&p, bool ignoreCase) {
	bool matched = false;
	if (ignoreCase) {
		c = toLower(c);
	}
	for (; *p != '\0' && *p != ']'; ++p) {
		char gc = *p;
		if (ignoreCase) {
			gc = toLower(gc);
		}
		if (gc == c) {
			matched = true;
		}
	}
	if (*p == ']') {
		++p; // skip closing bracket
	}
	return matched;
}

static bool patternMatchMulti(const char *text, const char *pattern, bool ignoreCase) {
	const char *p = pattern;
	const char *t = text;
	char c;

	for (;;) {
		c = *p++;
		if (c != '?' && c != '*') {
			break;
		}
		if (*t++ == '\0' && c == '?') {
			return false;
		}
	}

	if (c == '\0') {
		return true;
	}

	const size_t l = SDL_strlen(t);
	if (c == '[') {
		for (size_t i = 0; i < l; ++i) {
			const char *gp = p;
			if (matchGroup(*t, gp, ignoreCase) && patternMatch(gp, t + 1, ignoreCase)) {
				return true;
			}
			if (*t++ == '\0') {
				return false;
			}
		}
	} else {
		for (size_t i = 0; i < l; ++i) {
			if (*t == c && patternMatch(p - 1, t, ignoreCase)) {
				return true;
			}
			if (*t++ == '\0') {
				return false;
			}
		}
	}
	return false;
}

static bool patternMatch(const char *text, const char *pattern, bool ignoreCase) {
	const char *p = pattern;
	const char *t = text;
	char c;

	while ((c = *p++) != '\0') {
		switch (c) {
		case '*':
			return patternMatchMulti(t, p, ignoreCase);
		case '?':
			if (*t == '\0') {
				return false;
			}
			++t;
			break;
		case '[':
			if (*t == '\0') {
				return false;
			}
			if (!matchGroup(*t, p, ignoreCase)) {
				return false;
			}
			++t;
			break;
		default:
			if (ignoreCase) {
				if (toLower(c) != toLower(*t++)) {
					return false;
				}
			} else if (c != *t++) {
				return false;
			}
			break;
		}
	}
	return *t == '\0';
}

bool matches(const char *text, const core::String &pattern, bool ignoreCase) {
	if (pattern.empty()) {
		return true;
	}
	return patternMatch(text, pattern.c_str(), ignoreCase);
}

bool matches(const char *text, const char *pattern, bool ignoreCase) {
	if (pattern == nullptr || pattern[0] == '\0') {
		return true;
	}
	return patternMatch(text, pattern, ignoreCase);
}

bool fileMatchesMultiple(const char *text, const char *patterns, bool ignoreCase) {
	char buf[4096];
	SDL_strlcpy(buf, patterns, sizeof(buf));

	buf[sizeof(buf) - 1] = '\0';

	char *sep = SDL_strstr(buf, ",");
	if (sep == nullptr) {
		return matches(text, buf, ignoreCase);
	}

	char *f = buf;
	while (*sep == ',') {
		*sep = '\0';
		char patternBuf[32];
		SDL_strlcpy(patternBuf, f, sizeof(patternBuf));
		if (matches(text, patternBuf, ignoreCase)) {
			return true;
		}
		f = ++sep;
		sep = SDL_strchr(f, ',');
		if (sep == nullptr) {
			break;
		}
	}
	char patternBuf[32];
	SDL_strlcpy(patternBuf, f, sizeof(patternBuf));
	return matches(text, patternBuf, ignoreCase);
}

static void camelCase(core::String &str, bool upperCamelCase) {
	if (str.empty()) {
		return;
	}

	size_t startIndex = str.find_first_not_of("_", 0);
	if (startIndex == core::String::npos) {
		str = "";
		return;
	}
	if (startIndex > 0) {
		str = str.substr(startIndex);
	}
	size_t pos = str.find_first_of("_", 0);
	while (core::String::npos != pos) {
		core::String sub = str.substr(0, pos);
		core::String second = str.substr(pos + 1, str.size() - (pos + 1));
		if (!second.empty()) {
			second[0] = toUpper(second[0]);
			sub.append(second);
		}
		str = sub;
		if (str.empty()) {
			return;
		}
		pos = str.find_first_of("_", pos);
	}
	if (str.empty()) {
		return;
	}
	if (!upperCamelCase) {
		str[0] = toLower(str[0]);
	} else {
		str[0] = toUpper(str[0]);
	}
}

core::String lowerCamelCase(const core::String &str) {
	core::String copy = str;
	lowerCamelCase(copy);
	return copy;
}

core::String upperCamelCase(const core::String &str) {
	core::String copy = str;
	upperCamelCase(copy);
	return copy;
}

void upperCamelCase(core::String &str) {
	camelCase(str, true);
}

void lowerCamelCase(core::String &str) {
	camelCase(str, false);
}

char *append(char *buf, size_t bufsize, const char *string) {
	const size_t bufl = SDL_strlen(buf);
	if (bufl >= bufsize) {
		return nullptr;
	}
	const size_t remaining = bufsize - bufl;
	if (remaining <= 1u) {
		return nullptr;
	}
	const size_t l = SDL_strlen(string);
	if (remaining <= l) {
		return nullptr;
	}
	char *p = buf + bufl;
	for (size_t i = 0u; i < l; ++i) {
		*p++ = *string++;
	}
	*p = '\0';
	return p;
}

int count(const char *buf, char chr) {
	if (buf == nullptr) {
		return 0;
	}
	int count = 0;
	for (;;) {
		buf = SDL_strchr(buf, chr);
		if (buf == nullptr) {
			break;
		}
		++buf;
		++count;
	}
	return count;
}

#define IS_DIGIT(x) (static_cast<unsigned int>((x) - '0') < static_cast<unsigned int>(10))
#define ISUPPERHEX(X) (((X) >= 'A') && ((X) <= 'F'))
#define ISLOWERHEX(X) (((X) >= 'a') && ((X) <= 'f'))

int parseHex(const char *hex, uint8_t &r, uint8_t &g, uint8_t &b, uint8_t &a) {
	if (hex[0] == '#') {
		++hex;
	} else if (strlen(hex) >= 2 && hex[0] == '0' && (hex[1] == 'x' || hex[1] == 'X')) {
		hex += 2;
	}
	int n = 0;
	r = g = b = 0u;
	a = 255u;
	const size_t l = strlen(hex);
	if (l % 2 != 0) {
		return -1;
	}
	if (l == 0) {
		return 0;
	}

	while (hex[0] != '\0') {
		uint8_t value = 0;
		for (int i = 0; i < 2; ++i) {
			uint8_t v;
			if (IS_DIGIT((unsigned int)*hex)) {
				v = *hex - '0';
			} else if (ISUPPERHEX((int)*hex)) {
				v = 10 + (*hex - 'A');
			} else if (ISLOWERHEX((int)*hex)) {
				v = 10 + (*hex - 'a');
			} else {
				return -1;
			}
			value *= 16;
			value += v;
			++hex;
		}
		switch (n) {
		case 0:
			r = value;
			break;
		case 1:
			g = value;
			break;
		case 2:
			b = value;
			break;
		case 3:
			a = value;
			break;
		}
		++n;
	}

	return n;
}

// Tries to parse a floating point number located at s.
// this code is part of tiny_obj_loader
//
// s_end should be a location in the string where reading should absolutely
// stop. For example at the end of the string, to prevent buffer overflows.
//
// Parses the following EBNF grammar:
//   sign    = "+" | "-" ;
//   END     = ? anything not in digit ?
//   digit   = "0" | "1" | "2" | "3" | "4" | "5" | "6" | "7" | "8" | "9" ;
//   integer = [sign] , digit , {digit} ;
//   decimal = integer , ["." , integer] ;
//   float   = ( decimal , END ) | ( decimal , ("E" | "e") , integer , END ) ;
//
//  Valid strings are for example:
//   -0  +3.1417e+2  -0.0E-3  1.0324  -1.41   11e2
//
// If the parsing is a success, result is set to the parsed value and true
// is returned.
//
// The function is greedy and will parse until any of the following happens:
//  - a non-conforming character is encountered.
//  - s_end is reached.
//
// The following situations triggers a failure:
//  - s >= s_end.
//  - parse failure.
//
static bool tryParseDouble(const char *s, const char *s_end, double *result, bool full = false) {
	if (s >= s_end) {
		return false;
	}

	double mantissa = 0.0;
	// This exponent is base 2 rather than 10.
	// However the exponent we parse is supposed to be one of ten,
	// thus we must take care to convert the exponent/and or the
	// mantissa to a * 2^E, where a is the mantissa and E is the
	// exponent.
	// To get the final double we will use ldexp, it requires the
	// exponent to be in base 2.
	int exponent = 0;

	// NOTE: THESE MUST BE DECLARED HERE SINCE WE ARE NOT ALLOWED
	// TO JUMP OVER DEFINITIONS.
	char sign = '+';
	char exp_sign = '+';
	char const *curr = s;

	// How many characters were read in a loop.
	int read = 0;
	// Tells whether a loop terminated due to reaching s_end.
	bool end_not_reached = false;
	bool leading_decimal_dots = false;
	bool has_digits = false;
	bool nonzero = false;

	/*
			BEGIN PARSING.
	*/

	// Find out what sign we've got.
	if (*curr == '+' || *curr == '-') {
		sign = *curr;
		curr++;
		if (curr == s_end)
			goto fail;
		if ((curr != s_end) && (*curr == '.')) {
			// accept. Somethig like `.7e+2`, `-.5234`
			leading_decimal_dots = true;
		}
	} else if (IS_DIGIT(*curr)) { /* Pass through. */
	} else if (*curr == '.') {
		// accept. Somethig like `.7e+2`, `-.5234`
		leading_decimal_dots = true;
	} else {
		goto fail;
	}

	// Read the integer part.
	end_not_reached = (curr != s_end);
	if (!leading_decimal_dots) {
		while (end_not_reached && IS_DIGIT(*curr)) {
			has_digits = true;
			nonzero |= *curr != '0';
			mantissa *= 10;
			mantissa += static_cast<int>(*curr - 0x30);
			curr++;
			read++;
			end_not_reached = (curr != s_end);
		}

		// We must make sure we actually got something.
		if (read == 0)
			goto fail;
	}

	// We allow numbers of form "#", "###" etc.
	if (!end_not_reached)
		goto assemble;

	// Read the decimal part.
	if (*curr == '.') {
		curr++;
		read = 1;
		end_not_reached = (curr != s_end);
		while (end_not_reached && IS_DIGIT(*curr)) {
			has_digits = true;
			nonzero |= *curr != '0';
			static const double pow_lut[] = {
				1.0, 0.1, 0.01, 0.001, 0.0001, 0.00001, 0.000001, 0.0000001,
			};
			const int lut_entries = lengthof(pow_lut);

			// NOTE: Don't use powf here, it will absolutely murder precision.
			mantissa += (int)(*curr - '0') * (read < lut_entries ? pow_lut[read] : math::pow(10.0, -read));
			read++;
			curr++;
			end_not_reached = (curr != s_end);
		}
	} else if (*curr == 'e' || *curr == 'E') {
	} else {
		goto assemble;
	}

	if (!end_not_reached)
		goto assemble;

	// Read the exponent part.
	if (*curr == 'e' || *curr == 'E') {
		curr++;
		if (curr == s_end)
			goto fail;
		// Figure out if a sign is present and if it is.
		end_not_reached = (curr != s_end);
		if (end_not_reached && (*curr == '+' || *curr == '-')) {
			exp_sign = *curr;
			curr++;
		} else if (IS_DIGIT(*curr)) { /* Pass through. */
		} else {
			// Empty E is not allowed.
			goto fail;
		}

		read = 0;
		end_not_reached = (curr != s_end);
		while (end_not_reached && IS_DIGIT(*curr)) {
			// To avoid annoying MSVC's min/max macro definiton,
			// Use hardcoded int max value
			if (exponent > (2147483647 - (*curr - '0')) / 10) {
				// Integer overflow
				goto fail;
			}
			exponent *= 10;
			exponent += static_cast<int>(*curr - 0x30);
			curr++;
			read++;
			end_not_reached = (curr != s_end);
		}
		exponent *= (exp_sign == '+' ? 1 : -1);
		if (read == 0)
			goto fail;
	}

assemble:
	{
		if (full && (curr != s_end || !has_digits))
			return false;
		const double value = (sign == '+' ? 1 : -1) *
			(mantissa != 0.0 && exponent ? math::ldexp(mantissa * math::pow(5.0, exponent), exponent) : mantissa);
		if (full && (math::isinf(value) || math::isnan(value) || (value == 0.0 && nonzero)))
			return false;
		*result = value;
		return true;
	}
fail:
	return false;
}

#undef IS_DIGIT

static inline float parseReal(const char **token, double default_value = 0.0) {
	(*token) += strspn((*token), " \t");
	const char *end = (*token) + strcspn((*token), " \t\r");
	double val = default_value;
	tryParseDouble((*token), end, &val);
	float f = static_cast<float>(val);
	(*token) = end;
	return f;
}

bool parseDouble(const core::String &in, double &out) {
	const char *begin = in.c_str();
	const char *end = begin + in.size();
	double val;
	bool ret = tryParseDouble(begin, end, &val, true);
	if (ret) {
		out = val;
	}
	return ret;
}

bool parseReal(const char **token, float *out) {
	(*token) += strspn((*token), " \t");
	const char *end = (*token) + strcspn((*token), " \t\r");
	double val;
	bool ret = tryParseDouble((*token), end, &val);
	if (ret) {
		float f = static_cast<float>(val);
		(*out) = f;
	}
	(*token) = end;
	return ret;
}

void parseReal2(float *x, float *y, const char **token, float default_x, float default_y) {
	*x = parseReal(token, default_x);
	*y = parseReal(token, default_y);
}

void parseReal3(float *x, float *y, float *z, const char **token, float default_x, float default_y, float default_z) {
	*x = parseReal(token, default_x);
	*y = parseReal(token, default_y);
	*z = parseReal(token, default_z);
}

void parseIVec3(const core::String &in, int32_t *out, const char *delimiters) {
	core::DynamicArray<core::String> tokens;
	tokens.reserve(3);
	splitString(in, tokens, delimiters);
	if (tokens.size() > 3) {
		tokens.resize(3);
	}
	for (size_t i = 0; i < tokens.size(); ++i) {
		out[(int)i] = tokens[i].toInt();
	}
}

void parseVec3(const core::String &in, float *out, const char *delimiters) {
	core::DynamicArray<core::String> tokens;
	tokens.reserve(3);
	splitString(in, tokens, delimiters);
	if (tokens.size() > 3) {
		tokens.resize(3);
	}
	for (size_t i = 0; i < tokens.size(); ++i) {
		out[(int)i] = tokens[i].toFloat();
	}
}

char *strncpyz(const char *input, size_t inputSize, char *target, size_t targetSize) {
	core_assert(targetSize > 0);
	while (--targetSize > 0 && inputSize > 0 && *input != '\0') {
		*target++ = *input++;
		--inputSize;
	}
	*target = '\0';
	return target;
}

core::String sanitizeDirPath(core::String str) {
	str.replaceAllChars('\\', '/');
	while (endsWith(str, '/')) {
		str.erase(str.size() - 1, 1);
	}
	return str.append("/");
}

core::String sanitizePath(const core::String& path) {
	core::Path p(path);
	return p.lexicallyNormal();
}

core::String extractDir(const core::String &str) {
	const size_t pos = str.rfind("/");
	if (pos == core::String::npos) {
		return core::String::Empty;
	}
	return str.substr(0, pos + 1);
}

bool isSamePath(const core::String &a, const core::String &b) {
	return sanitizeDirPath(a) == sanitizeDirPath(b);
}

core::String cleanPath(const core::String &str) {
	core::String tmp;
	tmp.reserve(str.size() + 1);
	for (auto c : str) {
		if (c == ' ') {
			tmp += '_';
		}
		if (isalnum(c) || c == '.' || c == '_' || c == '-') {
			tmp += toLower(c);
		}
	}
	return tmp;
}

core::String stripExtension(const core::String &str) {
	const size_t pos = str.rfind(".");
	if (pos == core::String::npos) {
		return str;
	}
	return str.substr(0, pos);
}

core::String replaceExtension(const core::String &filename, const core::String &newExtension) {
	if (newExtension.first() == '.') {
		return replaceExtension(filename, newExtension.substr(1));
	}
	const size_t pos = filename.rfind(".");
	if (pos == core::String::npos) {
		return filename + "." + newExtension;
	}
	return filename.substr(0, pos + 1) + newExtension;
}

core::String extractExtension(const core::String &str) {
	const core::String filename = extractFilenameWithExtension(str);
	const size_t pos = filename.rfind(".");
	if (pos == core::String::npos) {
		return core::String::Empty;
	}
	return filename.substr(pos + 1);
}

core::String extractAllExtensions(const core::String &str) {
	const size_t pos = str.find(".");
	if (pos == core::String::npos) {
		return core::String::Empty;
	}
	return str.substr(pos + 1);
}

core::String extractFilenameWithExtension(const core::String &str) {
	const size_t pathPos = str.rfind('/');
	if (pathPos == core::String::npos) {
		return str;
	}
	return str.substr(pathPos + 1);
}

core::String addFilenamePrefix(const core::String &filename, const core::String &prefix) {
	const core::String &path = extractDir(filename);
	const core::String &file = extractFilenameWithExtension(filename);
	return core::string::path(path, prefix + file);
}

bool isUrl(const core::String &in) {
	// check for alphanum followed by ://
	if (in.size() < 5) {
		return false;
	}
	size_t i = 0;
	while (i < in.size() && core::string::isAlphaNum(in[i])) {
		++i;
	}
	if (i + 3 >= in.size()) {
		return false;
	}
	return in[i] == ':' && in[i + 1] == '/' && in[i + 2] == '/';
}

} // namespace string
} // namespace core
