#include "utf8.h"

namespace util {

namespace {

const char* const kReplacement = "\xEF\xBF\xBD";

// The length of the valid sequence at s[i] (1 to 4), 0 if it is not valid,
// -1 if it is valid as far as it goes but the text ends first.
int sequenceLength(const std::string& s, size_t i)
{
	const unsigned char c = static_cast<unsigned char>(s[i]);
	int length;
	unsigned char low = 0x80, high = 0xBF; // the second byte's range
	if (c < 0x80) {
		return 1;
	} else if (c >= 0xC2 && c <= 0xDF) {
		length = 2;
	} else if (c >= 0xE0 && c <= 0xEF) {
		length = 3;
		if (c == 0xE0) {
			low = 0xA0; // no overlong forms
		} else if (c == 0xED) {
			high = 0x9F; // no surrogates
		}
	} else if (c >= 0xF0 && c <= 0xF4) {
		length = 4;
		if (c == 0xF0) {
			low = 0x90;
		} else if (c == 0xF4) {
			high = 0x8F; // up to U+10FFFF
		}
	} else {
		return 0;
	}
	for (int k = 1; k < length; k++) {
		if (i + k >= s.size()) {
			return -1;
		}
		const unsigned char next = static_cast<unsigned char>(s[i + k]);
		if (k == 1 ? next < low || next > high : next < 0x80 || next > 0xBF) {
			return 0;
		}
	}
	return length;
}

} // namespace

std::string cleanUtf8(const std::string& bytes, bool cutAtEnd)
{
	std::string out;
	out.reserve(bytes.size());
	for (size_t i = 0; i < bytes.size();) {
		if (bytes[i] == '\0') {
			i++;
			continue;
		}
		const int n = sequenceLength(bytes, i);
		if (n > 0) {
			out.append(bytes, i, static_cast<size_t>(n));
			i += static_cast<size_t>(n);
		} else if (n < 0 && cutAtEnd) {
			break;
		} else {
			out += kReplacement;
			i++;
		}
	}
	return out;
}

} // namespace util
