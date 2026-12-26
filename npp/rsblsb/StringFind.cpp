// rsblsb::String: searching (find/ifind, contains, startsWith, endsWith).

#include <cstring>

#include "String.h"
#include "StringInternal.h"

namespace rsblsb {

using string_internal::EncodedChar;
using string_internal::EstimatedChar;
using string_internal::isWhitespaceByte;
using string_internal::multiByteLength;

namespace {
// Bytes to step over a character; non-lead bytes count one.
int stepOf(char c) { return String::getCharByteLength(c); }
} // namespace

// -- forward ----------------------------------------------------------------------
// RECON: the needle is compared without checking the end of the text; the
// terminator stops it.
int String::findNext(const String& text, int start) const
{
	for (int at = getCorrectedDataIndexFromCharIndex(start); at < length; at += stepOf(data[at])) {
		int i = 0;
		while (i < text.length && data[at + i] == text.data[i]) {
			i++;
		}
		if (i >= text.length) {
			return getCharIndexFromDataIndex(at);
		}
	}
	return -1;
}

int String::findNext(const char* text, int start) const
{
	int size = static_cast<int>(std::strlen(text));
	for (int at = getCorrectedDataIndexFromCharIndex(start); at < length; at += stepOf(data[at])) {
		int i = 0;
		while (i < size && data[at + i] == text[i]) {
			i++;
		}
		if (i >= size) {
			return getCharIndexFromDataIndex(at);
		}
	}
	return -1;
}

int String::findNext(char c, int start) const
{
	for (int at = getCorrectedDataIndexFromCharIndex(start); at < length;) {
		int step = multiByteLength(static_cast<unsigned char>(data[at]));
		if (step == 0) {
			if (data[at] == c) {
				return getCharIndexFromDataIndex(at);
			}
			step = 1;
		}
		at += step;
	}
	return -1;
}

int String::findNext(unsigned int c, int start) const { return findNext(EncodedChar(c).text(), start); }
int String::findFirst(const String& text) const { return findNext(text, 0); }
int String::findFirst(const char* text) const { return findNext(text, 0); }
int String::findFirst(char c) const { return findNext(c, 0); }
int String::findFirst(unsigned int c) const { return findNext(EncodedChar(c).text(), 0); }

int String::ifindNext(const String& text, int start) const
{
	for (int at = getCorrectedDataIndexFromCharIndex(start); at < length; at += stepOf(data[at])) {
		int i = 0;
		while (i < text.length && charToLower(data[at + i]) == charToLower(text.data[i])) {
			i++;
		}
		if (i >= text.length) {
			return getCharIndexFromDataIndex(at);
		}
	}
	return -1;
}

int String::ifindNext(const char* text, int start) const
{
	int size = static_cast<int>(std::strlen(text));
	for (int at = getCorrectedDataIndexFromCharIndex(start); at < length; at += stepOf(data[at])) {
		int i = 0;
		while (i < size && charToLower(data[at + i]) == charToLower(text[i])) {
			i++;
		}
		if (i >= size) {
			return getCharIndexFromDataIndex(at);
		}
	}
	return -1;
}

int String::ifindNext(char c, int start) const
{
	char wanted = charToLower(c);
	for (int at = getCorrectedDataIndexFromCharIndex(start); at < length;) {
		int step = multiByteLength(static_cast<unsigned char>(data[at]));
		if (step == 0) {
			if (charToLower(data[at]) == wanted) {
				return getCharIndexFromDataIndex(at);
			}
			step = 1;
		}
		at += step;
	}
	return -1;
}

int String::ifindNext(unsigned int c, int start) const { return ifindNext(EncodedChar(c).text(), start); }
int String::ifindFirst(const String& text) const { return ifindNext(text, 0); }
int String::ifindFirst(const char* text) const { return ifindNext(text, 0); }
int String::ifindFirst(char c) const { return ifindNext(c, 0); }
int String::ifindFirst(unsigned int c) const { return ifindNext(EncodedChar(c).text(), 0); }

// -- backward --------------------------------------------------------------------------
// RECON: starts at the character `start` (so a needle longer than the bytes
// before it is never found) and steps back by the length of the character it
// is leaving, not the one before it.
int String::findPrev(const String& text, int start) const
{
	int at = getCorrectedDataIndexFromCharIndex(start);
	if (text.length > at) {
		return -1;
	}
	for (; at >= 0; at -= stepOf(data[at])) {
		int i = 0;
		while (i < text.length && at + i < length && data[at + i] == text.data[i]) {
			i++;
		}
		if (i >= text.length) {
			return getCharIndexFromDataIndex(at);
		}
	}
	return -1;
}

// RECON: unlike the String form this one steps back to the previous lead byte.
int String::findPrev(const char* text, int start) const
{
	int size = static_cast<int>(std::strlen(text));
	int at = getCorrectedDataIndexFromCharIndex(start);
	if (size > at || at < 0) {
		return -1;
	}
	int from;
	do {
		int i = 0;
		while (i < size && at + i < length && data[at + i] == text[i]) {
			i++;
		}
		if (i >= size) {
			return getCharIndexFromDataIndex(at);
		}
		do {
			from = at--;
		} while (from > 0 && (data[at] & 0xc0) == 0x80);
	} while (from > 0);
	return -1;
}

// RECON: steps back a byte at a time, and returns the match position run
// through getDataIndexFromCharIndex (a byte index used as a character index).
int String::findPrev(char c, int start) const
{
	int at = getCorrectedDataIndexFromCharIndex(start);
	for (;; at--) {
		if (data[at] == c) {
			return getDataIndexFromCharIndex(at);
		}
		if (at <= 0) {
			return -1;
		}
	}
}

int String::findPrev(unsigned int c, int start) const { return findPrev(EncodedChar(c).text(), start); }
int String::findLast(const String& text) const { return findPrev(text, -1); }
int String::findLast(const char* text) const { return findPrev(text, -1); }
int String::findLast(char c) const { return findPrev(c, -1); }
int String::findLast(unsigned int c) const { return findPrev(EncodedChar(c).text(), -1); }

// RECON: the first candidate is the one that would end at `start`; the match
// is returned through getDataIndexFromCharIndex.
int String::ifindPrev(const String& text, int start) const
{
	int at = getCorrectedDataIndexFromCharIndex(start);
	if (at < text.length) {
		return -1;
	}
	for (at = at + 1 - text.length; at >= 0; at -= stepOf(data[at])) {
		int i = 0;
		while (i < text.length && at + i < length && charToLower(data[at + i]) == charToLower(text.data[i])) {
			i++;
		}
		if (i >= text.length) {
			return getDataIndexFromCharIndex(at);
		}
	}
	return -1;
}

// RECON: case-sensitive, the same as findPrev(const char*, int).
int String::ifindPrev(const char* text, int start) const { return findPrev(text, start); }

int String::ifindPrev(char c, int start) const
{
	char wanted = charToLower(c);
	int at = getCorrectedDataIndexFromCharIndex(start);
	for (;; at--) {
		if (charToLower(data[at]) == wanted) {
			return getDataIndexFromCharIndex(at);
		}
		if (at <= 0) {
			return -1;
		}
	}
}

int String::ifindPrev(unsigned int c, int start) const { return ifindPrev(EncodedChar(c).text(), start); }
int String::ifindLast(const String& text) const { return ifindPrev(text, -1); }
int String::ifindLast(const char* text) const { return ifindPrev(text, -1); }
int String::ifindLast(char c) const { return ifindPrev(c, -1); }
int String::ifindLast(unsigned int c) const { return ifindPrev(EncodedChar(c).text(), -1); }

// -- by byte position ---------------------------------------------------------------------
// RECON: the needle is stepped through by the length of its byte at
// (start - position), i.e. bytes before its text, as the binary does.
int String::findNext_byDataPos(const String& text, int start) const
{
	int last = text.length - 1 < 0 ? 0 : text.length - 1;
	for (int at = correctIndexForString(start); at < length - last; at += stepOf(data[at])) {
		bool found = true;
		for (int i = at; i < text.length + at; i += stepOf(text.data[at - i])) {
			if (data[i] != text.data[i - at]) {
				found = false;
				break;
			}
		}
		if (found) {
			return getCharIndexFromDataIndex(at);
		}
	}
	return -1;
}

int String::findNext_byDataPos(char c, int start) const
{
	for (int at = correctIndexForString(start); at < length;) {
		int step = multiByteLength(static_cast<unsigned char>(data[at]));
		if (step == 0) {
			if (data[at] == c) {
				return getCharIndexFromDataIndex(at);
			}
			step = 1;
		}
		at += step;
	}
	return -1;
}

// RECON: returns the match through getDataIndexFromCharIndex.
int String::findNext_byDataPos(unsigned int c, int start) const
{
	unsigned char encoded[8];
	int size = encodeUTF(c, encoded);
	for (int at = correctIndexForString(start); at < length;) {
		int step = stepOf(data[at]);
		if (step == size) {
			int i = 0;
			while (i < size && static_cast<unsigned char>(data[at + i]) == encoded[i]) {
				i++;
			}
			if (i >= size) {
				return getDataIndexFromCharIndex(at);
			}
		}
		at += step;
	}
	return -1;
}

// RECON: tests the character at index `at` (corrected) while stepping `at`
// through bytes.
int String::findNextWhitespaceByDataPos(int start) const
{
	for (int at = correctIndexForString(start); at < length; at += stepOf(data[at])) {
		if (at < charLength && isWhitespaceByte(static_cast<unsigned char>(data[getCorrectedDataIndexFromCharIndex(at)]))) {
			return getCharIndexFromDataIndex(at);
		}
	}
	return -1;
}

// -- contains ------------------------------------------------------------------------------
bool String::contains(const String& text) const { return findNext(text, 0) != -1; }
bool String::contains(const char* text) const { return findNext(text, 0) != -1; }
bool String::contains(char c) const { return findNext(c, 0) != -1; }
bool String::contains(unsigned int c) const { return findNext(EncodedChar(c).text(), 0) != -1; }
bool String::icontains(const String& text) const { return ifindNext(text, 0) != -1; }
bool String::icontains(const char* text) const { return ifindNext(text, 0) != -1; }
bool String::icontains(char c) const { return ifindNext(c, 0) != -1; }
bool String::icontains(unsigned int c) const { return ifindNext(EncodedChar(c).text(), 0) != -1; }

// -- prefixes and suffixes --------------------------------------------------------------------
bool String::startsWith(const String& text) const
{
	if (length < text.length || charLength < text.charLength) {
		return false;
	}
	return std::memcmp(data, text.data, text.length) == 0;
}

bool String::startsWith(const char* text) const
{
	int size = static_cast<int>(std::strlen(text));
	return size <= length && std::memcmp(data, text, size) == 0;
}

bool String::startsWith(unsigned int c) const { return startsWith(EstimatedChar(c).text()); }

// RECON: compares characters (operator[]) up to the other text's byte length,
// with areCharsEqual(unsigned int, unsigned int), which is false for ASCII.
bool String::istartsWith(const String& text) const
{
	if (length < text.length || charLength < text.charLength) {
		return false;
	}
	for (int i = 0; i < text.length; i++) {
		if (!areCharsEqual((*this)[i], text[i])) {
			return false;
		}
	}
	return true;
}

bool String::istartsWith(const char* text) const
{
	int size = static_cast<int>(std::strlen(text));
	if (size > length) {
		return false;
	}
	for (int i = 0; i < size; i++) {
		if (charToLower(data[i]) != charToLower(text[i])) {
			return false;
		}
	}
	return true;
}

bool String::istartsWith(unsigned int c) const { return istartsWith(EstimatedChar(c).text()); }

bool String::endsWith(const String& text) const
{
	if (length < text.length || charLength < text.charLength) {
		return false;
	}
	return std::memcmp(data + length - text.length, text.data, text.length) == 0;
}

bool String::endsWith(const char* text) const { return endsWith(String(text)); }
bool String::endsWith(unsigned int c) const { return endsWith(String(EstimatedChar(c).text())); }

// RECON: the suffix is located with character counts but compared as bytes.
bool String::iendsWith(const String& text) const
{
	if (length < text.length || charLength < text.charLength) {
		return false;
	}
	for (int i = charLength - text.charLength, j = 0; i < charLength; i++, j++) {
		if (charToLower(data[i]) != charToLower(text.data[j])) {
			return false;
		}
	}
	return true;
}

bool String::iendsWith(const char* text) const { return iendsWith(String(text)); }
bool String::iendsWith(unsigned int c) const { return iendsWith(String(EstimatedChar(c).text())); }

} // namespace rsblsb
