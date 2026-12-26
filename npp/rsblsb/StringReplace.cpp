// rsblsb::String: replaceFirst/Last/All, the case-folding ireplace forms, split.

#include <cstring>

#include "List.h"
#include "String.h"
#include "StringInternal.h"

namespace rsblsb {

using string_internal::EncodedChar;

int String::charStrLen(const char* text)
{
	int count = 0;
	for (; *text != '\0'; text += getCharByteLength(*text)) {
		count++;
	}
	return count;
}

// -- first --------------------------------------------------------------------------------
String& String::replaceFirst(const String& find, const String& with)
{
	int at = findNext(find, 0);
	if (at != -1) {
		replaceCharsAtIndex(at, find.charLength, with);
	}
	return *this;
}

String& String::replaceFirst(const char* find, const String& with)
{
	int at = findNext(find, 0);
	if (at != -1) {
		replaceCharsAtIndex(at, charStrLen(find), with);
	}
	return *this;
}

String& String::replaceFirst(const char* find, const char* with)
{
	int at = findNext(find, 0);
	if (at != -1) {
		replaceCharsAtIndex(at, charStrLen(find), with);
	}
	return *this;
}

String& String::replaceFirst(const String& find, const char* with)
{
	int at = findNext(find, 0);
	if (at != -1) {
		replaceCharsAtIndex(at, find.charLength, with);
	}
	return *this;
}

String& String::replaceFirst(unsigned int c, const String& with) { return replaceFirst(EncodedChar(c).text(), with); }
String& String::replaceFirst(unsigned int c, const char* with) { return replaceFirst(EncodedChar(c).text(), with); }

// -- last -----------------------------------------------------------------------------------
String& String::replaceLast(const String& find, const String& with)
{
	int at = findPrev(find, -1);
	if (at != -1) {
		replaceCharsAtIndex(at, find.charLength, with);
	}
	return *this;
}

String& String::replaceLast(const String& find, const char* with)
{
	int at = findPrev(find, -1);
	if (at != -1) {
		replaceCharsAtIndex(at, find.charLength, with);
	}
	return *this;
}

String& String::replaceLast(const char* find, const char* with)
{
	int at = findPrev(find, -1);
	if (at != -1) {
		replaceCharsAtIndex(at, charStrLen(find), with);
	}
	return *this;
}

String& String::replaceLast(const char* find, const String& with)
{
	int at = findPrev(find, -1);
	if (at != -1) {
		replaceCharsAtIndex(at, charStrLen(find), with);
	}
	return *this;
}

String& String::replaceLast(unsigned int c, const String& with) { return replaceLast(EncodedChar(c).text(), with); }
String& String::replaceLast(unsigned int c, const char* with) { return replaceLast(EncodedChar(c).text(), with); }

// -- all --------------------------------------------------------------------------------------
String& String::replaceAll(const String& find, const String& with)
{
	for (int at = 0; (at = findNext(find, at)) != -1; at += with.charLength) {
		replaceCharsAtIndex(at, find.charLength, with);
	}
	return *this;
}

// RECON: resumes strlen(with) characters on (bytes, not characters).
String& String::replaceAll(const char* find, const char* with)
{
	int skip = static_cast<int>(std::strlen(with));
	for (int at = findNext(find, 0); at != -1; at = findNext(find, at + skip)) {
		replaceCharsAtIndex(at, charStrLen(find), with);
	}
	return *this;
}

String& String::replaceAll(const char* find, const String& with)
{
	for (int at = 0; (at = findNext(find, at)) != -1; at += with.charLength) {
		replaceCharsAtIndex(at, charStrLen(find), with);
	}
	return *this;
}

String& String::replaceAll(const String& find, const char* with)
{
	int skip = charStrLen(with);
	for (int at = findNext(find, 0); at != -1; at = findNext(find, at + skip)) {
		replaceCharsAtIndex(at, find.charLength, with);
	}
	return *this;
}

String& String::replaceAll(unsigned int find, unsigned int with)
{
	for (int i = 0; i < charLength; i++) {
		if ((*this)[i] == find) {
			setChar(i, with);
		}
	}
	return *this;
}

String& String::replaceAll(unsigned int c, const String& with) { return replaceAll(EncodedChar(c).text(), with); }
String& String::replaceAll(unsigned int c, const char* with) { return replaceAll(EncodedChar(c).text(), with); }

// -- first, folding case ----------------------------------------------------------------------
String& String::ireplaceFirst(const String& find, const String& with)
{
	int at = ifindNext(find, 0);
	if (at != -1) {
		replaceCharsAtIndex(at, find.charLength, with);
	}
	return *this;
}

String& String::ireplaceFirst(const char* find, const String& with)
{
	int at = ifindNext(find, 0);
	if (at != -1) {
		replaceCharsAtIndex(at, charStrLen(find), with);
	}
	return *this;
}

String& String::ireplaceFirst(const char* find, const char* with)
{
	int at = ifindNext(find, 0);
	if (at != -1) {
		replaceCharsAtIndex(at, charStrLen(find), with);
	}
	return *this;
}

String& String::ireplaceFirst(const String& find, const char* with)
{
	int at = ifindNext(find, 0);
	if (at != -1) {
		replaceCharsAtIndex(at, find.charLength, with);
	}
	return *this;
}

String& String::ireplaceFirst(unsigned int c, const String& with) { return ireplaceFirst(EncodedChar(c).text(), with); }
String& String::ireplaceFirst(unsigned int c, const char* with) { return ireplaceFirst(EncodedChar(c).text(), with); }

// -- last, folding case -----------------------------------------------------------------------
// RECON: ifindPrev(const String&) gives a byte offset, used here as a
// character index.
String& String::ireplaceLast(const String& find, const String& with)
{
	int at = ifindPrev(find, -1);
	if (at != -1) {
		replaceCharsAtIndex(at, find.charLength, with);
	}
	return *this;
}

String& String::ireplaceLast(const char* find, const char* with)
{
	int at = ifindPrev(find, -1);
	if (at != -1) {
		replaceCharsAtIndex(at, charStrLen(find), with);
	}
	return *this;
}

String& String::ireplaceLast(const char* find, const String& with)
{
	int at = ifindPrev(find, -1);
	if (at != -1) {
		replaceCharsAtIndex(at, charStrLen(find), with);
	}
	return *this;
}

String& String::ireplaceLast(const String& find, const char* with)
{
	int at = ifindPrev(find, -1);
	if (at != -1) {
		replaceCharsAtIndex(at, find.charLength, with);
	}
	return *this;
}

String& String::ireplaceLast(unsigned int c, const String& with) { return ireplaceLast(EncodedChar(c).text(), with); }
String& String::ireplaceLast(unsigned int c, const char* with) { return ireplaceLast(EncodedChar(c).text(), with); }

// -- all, folding case ------------------------------------------------------------------------
String& String::ireplaceAll(const String& find, const String& with)
{
	for (int at = 0; (at = ifindNext(find, at)) != -1; at += with.charLength) {
		replaceCharsAtIndex(at, find.charLength, with);
	}
	return *this;
}

// RECON: resumes strlen(with) characters on, as replaceAll does.
String& String::ireplaceAll(const char* find, const char* with)
{
	int skip = static_cast<int>(std::strlen(with));
	for (int at = ifindNext(find, 0); at != -1; at = ifindNext(find, at + skip)) {
		replaceCharsAtIndex(at, charStrLen(find), with);
	}
	return *this;
}

String& String::ireplaceAll(const char* find, const String& with)
{
	for (int at = 0; (at = ifindNext(find, at)) != -1; at += with.charLength) {
		replaceCharsAtIndex(at, charStrLen(find), with);
	}
	return *this;
}

String& String::ireplaceAll(const String& find, const char* with)
{
	int skip = charStrLen(with);
	for (int at = ifindNext(find, 0); at != -1; at = ifindNext(find, at + skip)) {
		replaceCharsAtIndex(at, find.charLength, with);
	}
	return *this;
}

// RECON: areCharsEqual(unsigned int, unsigned int) never matches ASCII.
String& String::ireplaceAll(unsigned int find, unsigned int with)
{
	for (int i = 0; i < charLength; i++) {
		if (areCharsEqual((*this)[i], find)) {
			setChar(i, with);
		}
	}
	return *this;
}

// RECON: only the last match is replaced (the body is ireplaceLast's).
String& String::ireplaceAll(unsigned int c, const String& with) { return ireplaceLast(EncodedChar(c).text(), with); }
String& String::ireplaceAll(unsigned int c, const char* with) { return ireplaceLast(EncodedChar(c).text(), with); }

// -- splitting ------------------------------------------------------------------------------
int String::split(char separator, List<String>& pieces) const
{
	int count = 0;
	int start = 0;
	int found;
	while ((found = findNext_byDataPos(separator, start)) != -1) {
		if (start != found) {
			pieces.append(getSubString(start, found));
		}
		count++;
		start = found + 1;
	}
	if (pieces.size() != 0) {
		pieces.append(getSubString(start));
	} else {
		pieces.append(String(data));
	}
	return count + 1;
}

int String::split(unsigned int separator, List<String>& pieces) const
{
	int count = 1;
	int start = 0;
	int found;
	while ((found = findNext_byDataPos(separator, start)) != -1) {
		if (start != found) {
			pieces.append(getSubString(start, found));
		}
		start = found + getCharByteLength(separator);
		count++;
	}
	pieces.append(String(data));
	return count;
}

int String::split(const String& separator, List<String>& pieces) const
{
	int count = 1;
	int start = 0;
	int found;
	while ((found = findNext_byDataPos(separator, start)) != -1) {
		if (start != found) {
			pieces.append(getSubString(start, found));
		}
		start = found + separator.length;
		count++;
	}
	pieces.append(getSubString(start));
	return count;
}

String String::getLongestSubString() const
{
	String longest;
	int start = 0;
	int found;
	while ((found = findNextWhitespaceByDataPos(start)) != -1) {
		if (start != found) {
			String piece = getSubString(start, found);
			if (piece.charLength > longest.charLength) {
				piece = longest;
			}
		}
		start = found + 1;
	}
	String piece = getSubString(start);
	if (piece.charLength > longest.charLength) {
		piece = longest;
	}
	return longest;
}

// RECON: the binary also walks the list once to no effect (a loop whose
// result the compiler dropped, perhaps a shortest-length search).
void getCommonStartString(const List<String>& strings, String& out)
{
	out = "";
	if (strings.size() == 0) {
		return;
	}
	int length = strings[0].getLength();
	for (int i = 0; i < length; i++) {
		unsigned int c = strings[0][i];
		for (int k = 0; k < strings.size(); k++) {
			if (strings[k][i] != c) {
				return;
			}
		}
		out.appendUnicode(c);
	}
}

} // namespace rsblsb
