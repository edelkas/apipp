// Helpers shared by the rsblsb::String sources (not part of the class).
#pragma once

#include "String.h"

namespace rsblsb {
namespace string_internal {

// Length of a multi-byte lead (2-4), or 0 for ASCII and non-lead bytes: the
// character-at-a-time loops step over multi-byte characters whole.
inline int multiByteLength(unsigned char c)
{
	if ((c & 0x80) == 0) {
		return 0;
	}
	if ((c & 0xe0) == 0xc0) {
		return 2;
	}
	if ((c & 0xf0) == 0xe0) {
		return 3;
	}
	return (c & 0xf8) == 0xf0 ? 4 : 0;
}

// Tab, LF, CR, space.
inline bool isWhitespaceByte(unsigned char c)
{
	unsigned char k = static_cast<unsigned char>(c - 9);
	return k < 0x18 && ((0x800013u >> k) & 1) != 0;
}

// encodeUTF's bytes, terminated after them.
struct EncodedChar {
	unsigned char bytes[8];
	explicit EncodedChar(unsigned int c) { bytes[String::encodeUTF(c, bytes)] = 0; }
	const char* text() const { return reinterpret_cast<const char*>(bytes); }
};

// encodeUTF's bytes, terminated where getCharByteLength says (one byte late at
// each boundary, e.g. 0x7f, leaving an unwritten byte inside the text).
struct EstimatedChar {
	unsigned char bytes[8];
	explicit EstimatedChar(unsigned int c)
	{
		String::encodeUTF(c, bytes);
		bytes[String::getCharByteLength(c)] = 0;
	}
	const char* text() const { return reinterpret_cast<const char*>(bytes); }
};

} // namespace string_internal
} // namespace rsblsb
