// rsblsb::String: character classes, case, trimming and substrings.

#include <cstring>

#include "String.h"
#include "StringInternal.h"

namespace rsblsb {

namespace {
int leadLength(unsigned char lead)
{
	if ((lead & 0x80) == 0) {
		return 1;
	}
	if ((lead & 0xe0) == 0xc0) {
		return 2;
	}
	if ((lead & 0xf0) == 0xe0) {
		return 3;
	}
	return (lead & 0xf8) == 0xf0 ? 4 : 1;
}
} // namespace

using string_internal::isWhitespaceByte;
using string_internal::multiByteLength;

// -- single characters -----------------------------------------------------------
bool String::isCharUpper(char c) { return c > '@' && static_cast<unsigned char>(c) < 0x5b; }
bool String::isCharLower(char c) { return c > '`' && static_cast<unsigned char>(c) < 0x7b; }
bool String::isCharAlpha(char c) { return isCharLower(c) || isCharUpper(c); }
bool String::isCharNumeric(char c) { return static_cast<unsigned char>(c - '0') < 10; }
bool String::isCharSpace(char c) { return c == ' '; }
bool String::isCharWhitespace(char c) { return isWhitespaceByte(static_cast<unsigned char>(c)); }

bool String::isCharValidHexDigit(char c)
{
	if (static_cast<unsigned char>(c - '0') <= 9) {
		return true;
	}
	unsigned char k = static_cast<unsigned char>(c - 'A');
	return k < 0x26 && ((0x3f0000003full >> k) & 1) != 0;
}

bool String::isCharValidOctDigit(char c) { return (c & 0xf8) == 0x30; }
bool String::isCharValidDigit(char c) { return static_cast<unsigned char>(c - '0') < 10; }
bool String::isCharNewLine(char c) { return c == '\r' || c == '\n'; }
bool String::isCharTab(char c) { return c == '\t'; }
bool String::isCharAscii(char c) { return c >= 0; }

bool String::isCharAlphaNumeric(char c)
{
	unsigned char u = static_cast<unsigned char>(c);
	if ((u <= 'z' && c >= 'a') || (u <= 'Z' && c >= 'A')) {
		return true;
	}
	return static_cast<unsigned char>(c - '0') < 10;
}

bool String::isQuote(char c) { return c == '"' || c == '\''; }
bool String::isCharUTF8SubChar(char c) { return (c & 0xc0) == 0x80; }
int String::getCharAsInt(char c) { return c - '0'; }

char String::charToUpper(char c) { return isCharLower(c) ? static_cast<char>(c - 0x20) : c; }
char String::charToLower(char c) { return isCharUpper(c) ? static_cast<char>(c + 0x20) : c; }
bool String::areCharsEqual(char a, char b) { return charToLower(a) == charToLower(b); }

bool String::isCharUpper(unsigned int c) { return c <= 0xff && isCharUpper(static_cast<char>(c)); }
bool String::isCharLower(unsigned int c) { return c <= 0xff && isCharLower(static_cast<char>(c)); }
bool String::isCharAlpha(unsigned int c) { return c <= 0xff && isCharAlpha(static_cast<char>(c)); }
bool String::isCharNumeric(unsigned int c) { return c <= 0xff && isCharNumeric(static_cast<char>(c)); }
bool String::isCharAlphaNumeric(unsigned int c) { return c <= 0xff && isCharAlphaNumeric(static_cast<char>(c)); }
bool String::isCharSpace(unsigned int c) { return c <= 0xff && isCharSpace(static_cast<char>(c)); }
bool String::isCharWhitespace(unsigned int c) { return c <= 0xff && isCharWhitespace(static_cast<char>(c)); }
bool String::isQuote(unsigned int c) { return c <= 0xff && isQuote(static_cast<char>(c)); }
bool String::isCharNewLine(unsigned int c) { return c <= 0xff && isCharNewLine(static_cast<char>(c)); }
bool String::isCharTab(unsigned int c) { return c <= 0xff && isCharTab(static_cast<char>(c)); }

bool String::areCharsEqual(unsigned int a, unsigned int b)
{
	if (((a & b) & 0x80) == 0) {
		return false;
	}
	return charToLower(static_cast<char>(a)) == charToLower(static_cast<char>(b));
}

// -- characters in the text ----------------------------------------------------------
bool String::isCharUpperAt(int index) const
{
	return index < charLength && isCharUpper(data[getCorrectedDataIndexFromCharIndex(index)]);
}

bool String::isCharLowerAt(int index) const
{
	return index < charLength && isCharLower(data[getCorrectedDataIndexFromCharIndex(index)]);
}

bool String::isCharAlphaAt(int index) const
{
	return index < charLength && isCharAlpha(data[getCorrectedDataIndexFromCharIndex(index)]);
}

bool String::isCharNumericAt(int index) const
{
	return index < charLength && isCharNumeric(data[getCorrectedDataIndexFromCharIndex(index)]);
}

bool String::isCharSpaceAt(int index) const
{
	return index < charLength && isCharSpace(data[getCorrectedDataIndexFromCharIndex(index)]);
}

bool String::isCharWhitespaceAt(int index) const
{
	return index < charLength && isCharWhitespace(data[getCorrectedDataIndexFromCharIndex(index)]);
}

bool String::isCharNewLineAt(int index) const
{
	return index < charLength && isCharNewLine(data[getCorrectedDataIndexFromCharIndex(index)]);
}

bool String::isCharTabAt(int index) const
{
	return index < charLength && isCharTab(data[getCorrectedDataIndexFromCharIndex(index)]);
}

bool String::isCharAlphaNumericAt(int index) const
{
	return index < charLength && isCharAlphaNumeric(data[getCorrectedDataIndexFromCharIndex(index)]);
}

// -- case ----------------------------------------------------------------------------
void String::toUpper()
{
	for (int i = 0; i < length;) {
		int step = multiByteLength(static_cast<unsigned char>(data[i]));
		if (step == 0) {
			data[i] = charToUpper(data[i]);
			step = 1;
		}
		i += step;
	}
}

void String::toLower()
{
	for (int i = 0; i < length;) {
		int step = multiByteLength(static_cast<unsigned char>(data[i]));
		if (step == 0) {
			data[i] = charToLower(data[i]);
			step = 1;
		}
		i += step;
	}
}

String String::getUpper() const
{
	String result(*this);
	result.toUpper();
	return result;
}

String String::getLower() const
{
	String result(*this);
	result.toLower();
	return result;
}

// -- trimming --------------------------------------------------------------------------
void String::trimTrailing()
{
	const unsigned char* p = reinterpret_cast<const unsigned char*>(data) + length - 1;
	unsigned char c = *p;
	while (static_cast<unsigned char>(c - 9) < 0x18) {
		if (c == 0 || !isWhitespaceByte(c) || length < 1) {
			break;
		}
		length--;
		do {
			c = *--p;
		} while ((c & 0xc0) == 0x80);
	}
	data[length] = '\0';
	calculateCharLength();
}

void String::trimLeading()
{
	const unsigned char* p = reinterpret_cast<const unsigned char*>(data);
	unsigned char c = *p;
	int skipped = 0;
	while (isWhitespaceByte(c) && c != 0 && skipped < length) {
		p += leadLength(c);
		c = *p;
		skipped++;
	}
	std::memmove(data, data + skipped, length - skipped);
	length -= skipped;
	data[length] = '\0';
	calculateCharLength();
}

void String::trim()
{
	trimTrailing();
	trimLeading();
}

String String::getTrimmed() const
{
	String result(*this);
	result.trim();
	return result;
}

String String::getTrimmedLeading() const
{
	String result(*this);
	result.trimLeading();
	return result;
}

String String::getTrimmedTrailing() const
{
	String result(*this);
	result.trimTrailing();
	return result;
}

// -- substrings --------------------------------------------------------------------------
String& String::subString(int start, int end)
{
	int first = correctIndexForString(start);
	int last = correctIndexForString(end);
	int from = getDataIndexFromCharIndex(first);
	int chars = last - first;
	int to = getDataIndexFromCharIndex(last);
	if (chars < 0) {
		chars = 0;
	}
	int bytes = to - from;
	if (bytes < 0) {
		bytes = 0;
	}
	std::memmove(data, data + from, bytes);
	data[bytes] = '\0';
	charLength = chars;
	length = bytes;
	return *this;
}

String& String::subString(int start) { return subString(start, charLength); }

String String::getSubString(int start, int end) const
{
	String copy(*this);
	return String(copy.subString(start, end));
}

String String::getSubString(int start) const
{
	String copy(*this);
	return String(copy.subString(start, copy.charLength));
}

} // namespace rsblsb

#if NPP_2026
// -- UTF-8 (2026) ----------------------------------------------------------------------

bool rsblsb::isValidUtf8(const char* text)
{
	const unsigned char* p = reinterpret_cast<const unsigned char*>(text);
	auto continuation = [](unsigned char c) { return (c & 0xc0) == 0x80; };
	while (*p != 0) {
		const unsigned char lead = *p;
		if ((lead & 0xf8) == 0xf0) {
			if (!continuation(p[1]) || !continuation(p[2]) || !continuation(p[3]) || continuation(p[4])) {
				return false;
			}
			if ((lead & 0x07) == 0 && (p[1] & 0x30) == 0) {
				return false; // overlong
			}
			p += 4;
		}
		else if ((lead & 0xf0) == 0xe0) {
			if (!continuation(p[1]) || !continuation(p[2]) || continuation(p[3])) {
				return false;
			}
			if ((lead & 0x0f) == 0 && (p[1] & 0x20) == 0) {
				return false; // overlong
			}
			p += 3;
		}
		else if ((lead & 0xe0) == 0xc0) {
			if (!continuation(p[1]) || continuation(p[2])) {
				return false;
			}
			if ((lead & 0x1e) == 0) {
				return false; // overlong (C0, C1)
			}
			p += 2;
		}
		else {
			if ((lead & 0x80) != 0) {
				return false; // a continuation byte, or F8..FF
			}
			p += 1;
		}
	}
	return true;
}

int rsblsb::utf8Length(const char* text)
{
	const unsigned char* p = reinterpret_cast<const unsigned char*>(text);
	int count = 0;
	while (*p != 0) {
		int step = 1;
		if ((*p & 0x80) != 0) {
			if ((*p & 0xe0) == 0xc0) {
				step = 2;
			}
			else if ((*p & 0xf0) == 0xe0) {
				step = 3;
			}
			else if ((*p & 0xf8) == 0xf0) {
				step = 4;
			}
		}
		p += step;
		count++;
	}
	return count;
}
#endif
