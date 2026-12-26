// rsblsb::String: inserting, prepending, removing and replacing in place.

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "String.h"

namespace rsblsb {

// -- constructors from values ---------------------------------------------------------
String::String(Colour colour)
{
	setEmpty();
	char text[0x30];
	std::sprintf(text, "[%d, %d, %d, %d]", colour.r, colour.g, colour.b, colour.a);
	append(text);
}

String::String(Vec2 v)
{
	setEmpty();
	append(v);
}

String::String(Vec3 v)
{
	setEmpty();
	append(v);
}

String::String(Vec4 v)
{
	setEmpty();
	append(v);
}

String::String(SystemTime time)
{
	// RECON: the binary frees whatever text the object holds, as reset()
	// would; constructing over uninitialised memory relies on luck.
	if (data != localData) {
		std::free(data);
	}
	setEmpty();
	append(time);
}

// -- inserting ------------------------------------------------------------------------------
void String::insert(const String& text, int index)
{
	int at = getCorrectedDataIndexFromCharIndex(index);
	int newLength = length + text.length;
	ensureAlloced(newLength + 1);
	std::memmove(data + at + text.length, data + at, length - at);
	std::memcpy(data + at, text.data, text.length);
	data[newLength] = '\0';
	length = newLength;
	calculateCharLength();
}

void String::insert(const char* text, int index)
{
	int at = getCorrectedDataIndexFromCharIndex(index);
	int size = static_cast<int>(std::strlen(text));
	int newLength = length + size;
	ensureAlloced(newLength + 1);
	std::memmove(data + at + size, data + at, length - at);
	std::memcpy(data + at, text, size);
	data[newLength] = '\0';
	length = newLength;
	calculateCharLength();
}

void String::insert(char c, int index)
{
	ensureAlloced(length + 2);
	int at = getCorrectedDataIndexFromCharIndex(index);
	if (length - at != 0 && at <= length) {
		std::memmove(data + at + 1, data + at, length - at);
	}
	data[at] = c;
	length++;
	data[length] = '\0';
	charLength++;
}

void String::insertUnicode(unsigned int codePoint, int index)
{
	int estimate = getCharByteLength(codePoint);
	ensureAlloced(length + estimate);
	int at = getCorrectedDataIndexFromCharIndex(index);
	if (length - at != 0 && at <= length) {
		std::memmove(data + at + estimate, data + at, length - at);
	}
	length += encodeUTF(codePoint, reinterpret_cast<unsigned char*>(data + at));
	data[length] = '\0';
	charLength++;
}

// -- prepending -----------------------------------------------------------------------------
void String::prepend(const String& text) { insert(text, 0); }
void String::prepend(const char* text) { insert(text, 0); }
void String::prepend(int value) { insert(String(value), 0); }
void String::prepend(unsigned int value) { insert(String(value), 0); }
void String::prepend(float value) { insert(String(value), 0); }
void String::prepend(bool value) { insert(String(value), 0); }
void String::prepend(char c) { insert(String(c), 0); }
void String::prepend(Colour colour) { insert(String(colour), 0); }
void String::prepend(Vec2 v) { insert(String(v), 0); }
void String::prepend(Vec3 v) { insert(String(v), 0); }
void String::prepend(Vec4 v) { insert(String(v), 0); }

void String::prepend(SystemTime time)
{
	String text;
	text.append(time);
	insert(text, 0);
}

void String::prependUnicode(unsigned int codePoint) { insertUnicode(codePoint, 0); }

// -- removing and replacing ---------------------------------------------------------------
bool String::removeAtIndex(int index)
{
	int target = correctIndexForString(index);
	int at = 0;
	while (at < target) {
		at += getCharByteLength(data[at]);
	}
	int rest = length - at;
	if (rest == 0 || length < at) {
		return false;
	}
	int size = getCharByteLength(data[at]);
	std::memmove(data + at, data + at + size, rest);
	length -= size;
	charLength--;
	data[length] = '\0';
	return true;
}

void String::replaceCharsAtIndex(int index, int count, const String& text)
{
	int at = getDataIndexFromCharIndex(index);
	int textChars = 0;
	for (const char* p = text.data; *p != '\0'; p += getCharByteLength(*p)) {
		textChars++;
	}
	int removed = 0;
	for (int i = 0; i < count; i++) {
		removed += getCharByteLength(data[at + removed]);
	}
	ensureAlloced(length + 1 + (text.length - count));
	std::memmove(data + at + text.length, data + at + removed, length - (at + removed));
	std::memcpy(data + at, text.data, text.length);
	length += text.length - removed;
	data[length] = '\0';
	charLength += textChars - count;
}

void String::replaceCharsAtIndex(int index, int count, const char* text)
{
	int size = static_cast<int>(std::strlen(text));
	int at = getDataIndexFromCharIndex(index);
	int textChars = 0;
	for (const char* p = text; *p != '\0'; p += getCharByteLength(*p)) {
		textChars++;
	}
	int removed = 0;
	for (int i = 0; i < count; i++) {
		removed += getCharByteLength(data[at + removed]);
	}
	ensureAlloced(length + 1 + (size - count));
	std::memmove(data + at + size, data + at + removed, length - (at + removed));
	std::memcpy(data + at, text, size);
	length += size - removed;
	data[length] = '\0';
	charLength += textChars - count;
}

void String::replaceAtIndex(int index, const String& text) { replaceCharsAtIndex(index, text.charLength, text); }

void String::replaceAtIndex(int index, const char* text)
{
	String copy(text);
	replaceCharsAtIndex(index, copy.charLength, copy);
}

void String::replaceToEnd(int index, const char* text)
{
	subString(0, index);
	append(text);
}

void String::replaceToEnd(int index, const String& text)
{
	subString(0, index);
	append(text);
}

void String::indent(int tabs)
{
	for (; tabs > 0; tabs--) {
		append('\t');
	}
}

// -- formatting ---------------------------------------------------------------------------------
void String::appendFormat(const char* format, ...)
{
	va_list args;
	va_start(args, format);
	appendFormatList(format, args);
	va_end(args);
}

void String::appendFormatList(const char* format, va_list args)
{
	char text[0x200];
	std::vsnprintf(text, 0x1ff, format, args);
	text[0x1fe] = '\0';
	append(text);
}

void String::prependFormat(const char* format, ...)
{
	char text[0x200];
	va_list args;
	va_start(args, format);
	std::vsnprintf(text, 0x1ff, format, args);
	va_end(args);
	text[0x1fe] = '\0';
	insert(text, 0);
}

} // namespace rsblsb
