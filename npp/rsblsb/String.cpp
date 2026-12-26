// rsblsb::String: storage, construction, assignment, appending, UTF-8,
// conversions and comparison.

#include "String.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace rsblsb {

namespace {
const unsigned int UNICODE_CODE_POINT_BYTE0_MASK[4] = { 0x7f, 0x1f, 0x0f, 0x07 }; // 0x04a607e0

// UTF-8 sequence length from its lead byte: 1 for ASCII and anything that is
// not a lead byte.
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

// "%lu" for the build's lp64_ulong.
#if defined(_WIN32)
const char* const kULongFormat = "%llu";
#else
const char* const kULongFormat = "%lu";
#endif

unsigned char foldCase(unsigned char c)
{
	return c > '@' && c < 0x5b ? static_cast<unsigned char>(c + 0x20) : c;
}
} // namespace

// -- storage -------------------------------------------------------------------
void String::setEmpty()
{
	length = 0;
	charLength = 0;
	allocated = kLocalSize;
	data = localData;
	localData[0] = '\0';
}

String::String() { setEmpty(); }

void String::init()
{
	if (data != localData) {
		std::free(data);
	}
	setEmpty();
}

bool String::isUsingAllocator() const { return data != localData; }

// Also inlined wherever the text grows.
void String::ensureAlloced(int bytes)
{
	if (allocated < bytes) {
		if (data == localData) {
			data = static_cast<char*>(std::malloc(bytes));
			std::memcpy(data, localData, kLocalSize);
		}
		else {
			bytes += kLocalSize;
			char* grown = static_cast<char*>(std::malloc(bytes));
			std::memcpy(grown, data, allocated);
			std::free(data);
			data = grown;
		}
		allocated = bytes;
	}
}

void String::realloc(int bytes)
{
	if (data == localData) {
		data = static_cast<char*>(std::malloc(bytes));
		std::memcpy(data, localData, kLocalSize);
	}
	else {
		bytes += kLocalSize;
		char* grown = static_cast<char*>(std::malloc(bytes));
		std::memcpy(grown, data, allocated);
		std::free(data);
		data = grown;
	}
	allocated = bytes;
}

int String::getAllocedAmount() const { return data != localData ? allocated : 0; }

void String::allocExact(int bytes)
{
	if (bytes > kLocalSize) {
		data = static_cast<char*>(std::malloc(bytes));
		std::memcpy(data, localData, kLocalSize);
		allocated = bytes;
	}
}

#if NPP_2026
void String::reserve(int bytes)
{
	if (allocated >= bytes) {
		return;
	}
	char* grown = static_cast<char*>(std::malloc(static_cast<size_t>(bytes)));
	if (isLocal()) {
		std::memcpy(grown, localData, kLocalSize);
	} else {
		std::memcpy(grown, data, static_cast<size_t>(allocated));
		std::free(data);
	}
	data = grown;
	allocated = bytes;
}
#endif

String::~String()
{
	if (data != nullptr && data != localData) {
		std::free(data);
		data = localData;
	}
	allocated = kLocalSize;
	length = 0;
	charLength = 0;
}

void String::dealloc()
{
	if (data != nullptr && data != localData) {
		std::free(data);
		data = localData;
	}
	allocated = kLocalSize;
	length = 0;
	charLength = 0;
}

void String::clear()
{
	if (data != nullptr && data != localData) {
		std::free(data);
		data = localData;
	}
	allocated = kLocalSize;
	length = 0;
	charLength = 0;
}

void String::reset()
{
	data[0] = '\0';
	length = 0;
	charLength = 0;
}

// -- construction ------------------------------------------------------------------
String::String(const String& other)
{
	setEmpty();
	allocExact(other.length + 1);
	std::memcpy(data, other.data, other.length);
	data[other.length] = '\0';
	length = other.length;
	charLength = other.charLength;
}

String::String(const String& other, int start, int end)
{
	setEmpty();
	int from = other.getCorrectedDataIndexFromCharIndex(start);
	int to = other.getCorrectedDataIndexFromCharIndex(end);
	int count = to - from;
	if (count < 0) {
		count = 0;
	}
	allocExact(count + 1);
	std::memcpy(data, other.data + from, count);
	data[count] = '\0';
	length = count;
	calculateCharLength();
}

String::String(const char* text)
{
	setEmpty();
	if (text != nullptr) {
		int count = strlen(text);
		allocExact(count + 1);
		std::memcpy(data, text, count);
		data[count] = '\0';
		length = count;
		calculateCharLength();
	}
}

String::String(const char* text, int start, int end)
{
	data = localData;
	String whole(text);
	String part(whole, start, end);
	// RECON: an assignment, inlined.
	if (data != localData) {
		std::free(data);
	}
	setEmpty();
	const char* from = part.length == 0 ? "" : part.data;
	allocExact(part.length >= kLocalSize ? part.length + 1 : 0);
	int count = strlen(from);
	std::memcpy(data, from, count);
	data[count] = '\0';
	length = part.length;
	charLength = part.charLength;
}

String::String(int value)
{
	setEmpty();
	String text;
	sprintf(text, "%d", value);
	append(text);
}

String::String(unsigned int value)
{
	setEmpty();
	String text;
	sprintf(text, "%u", value);
	append(text);
}

// RECON: "%d" with a long: only the low 32 bits print.
String::String(lp64_long value)
{
	setEmpty();
	String text;
	sprintf(text, "%d", static_cast<int>(value));
	append(text);
}

String::String(lp64_ulong value)
{
	setEmpty();
	String text;
	sprintf(text, kULongFormat, value);
	append(text);
}

String::String(float value)
{
	setEmpty();
	String text;
	sprintf(text, "%f", static_cast<double>(value));
	append(text);
}

String::String(bool value)
{
	setEmpty();
	append(value ? "true" : "false");
}

String::String(char c)
{
	setEmpty();
	append(c);
}

// -- assignment ------------------------------------------------------------------------
String& String::operator=(const String& other)
{
#if NPP_2026
	// 2026 (npp.dll 0x10531de0): the buffer is kept and grown as needed
	// (only one with no size is reset first), so a String assigned to
	// itself keeps its text; 2018 emptied it (a TextTrans's setString with
	// its own `to`, as GridNavigationBar's move does, blanked the label).
	if (allocated == 0) {
		if (!isLocal()) {
			std::free(data);
		}
		setEmpty();
	}
	reserve(other.length + 1);
	const char* from = other.length == 0 ? "" : other.data;
	const size_t count = std::strlen(from);
	std::memmove(data, from, count);
	data[count] = '\0';
	length = other.length;
	charLength = other.charLength;
	return *this;
#else
	if (data != localData) {
		std::free(data);
	}
	setEmpty();
	const char* from = "";
	if (other.length >= kLocalSize) {
		allocExact(other.length + 1);
		from = other.data;
	}
	else if (other.length != 0) {
		from = other.data;
	}
	int count = strlen(from);
	std::memcpy(data, from, count);
	data[count] = '\0';
	length = other.length;
	charLength = other.charLength;
	return *this;
#endif
}

String& String::operator=(const char* text)
{
	if (data != localData) {
		std::free(data);
	}
	setEmpty();
	if (text != nullptr) {
		int count = strlen(text);
		if (count + 1 > kLocalSize) {
			data = static_cast<char*>(std::malloc(count + 1));
			allocated = count + 1;
		}
		std::memcpy(data, text, count);
		data[count] = '\0';
		length = count;
		calculateCharLength();
	}
	return *this;
}

// -- UTF-8 ----------------------------------------------------------------------------
void String::decodeUTF(const unsigned char* bytes, unsigned int& codePoint)
{
	int count = leadLength(bytes[0]);
	codePoint = (bytes[0] & UNICODE_CODE_POINT_BYTE0_MASK[count - 1]) << ((count - 1) * 6);
	for (int i = 1; i < count; i++) {
		codePoint |= (bytes[i] & 0x3f) << ((count - 1 - i) * 6);
	}
}

unsigned int String::decodeUTF(const unsigned char* bytes)
{
	unsigned int codePoint;
	decodeUTF(bytes, codePoint);
	return codePoint;
}

int String::getUnsignedCharByteLength(unsigned char lead) { return leadLength(lead); }

int String::getCharByteLength(char lead) { return leadLength(static_cast<unsigned char>(lead)); }

int String::getCharByteLength(unsigned int codePoint)
{
	if (codePoint <= 0x7e) {
		return 1;
	}
	if (codePoint <= 0x7fe) {
		return 2;
	}
	return codePoint > 0xfffe ? 4 : 3;
}

int String::encodeUTF(unsigned int codePoint, unsigned char* out)
{
	unsigned char low = static_cast<unsigned char>(codePoint);
	if (codePoint < 0x80) {
		out[0] = low;
		return 1;
	}
	if (codePoint < 0x800) {
		out[0] = static_cast<unsigned char>((codePoint >> 6) | 0xc0);
		out[1] = static_cast<unsigned char>((low & 0x3f) | 0x80);
		return 2;
	}
	if (codePoint < 0x10000) {
		out[0] = static_cast<unsigned char>((codePoint >> 12) | 0xe0);
		out[1] = static_cast<unsigned char>(((codePoint >> 6) & 0x3f) | 0x80);
		out[2] = static_cast<unsigned char>((low & 0x3f) | 0x80);
		return 3;
	}
	if (codePoint < 0x200000) {
		out[0] = static_cast<unsigned char>((codePoint >> 18) | 0xf0);
		out[1] = static_cast<unsigned char>(((codePoint >> 12) & 0x3f) | 0x80);
		out[2] = static_cast<unsigned char>(((codePoint >> 6) & 0x3f) | 0x80);
		out[3] = static_cast<unsigned char>((low & 0x3f) | 0x80);
		return 4;
	}
	unsigned char top = static_cast<unsigned char>(codePoint >> 24);
	if (codePoint < 0x4000000) {
		out[0] = static_cast<unsigned char>(top | 0xf0); // RECON: 0xf0, not 0xf8
		out[1] = static_cast<unsigned char>(((codePoint >> 18) & 0x3f) | 0x80);
		out[2] = static_cast<unsigned char>(((codePoint >> 12) & 0x3f) | 0x80);
		out[3] = static_cast<unsigned char>(((codePoint >> 6) & 0x3f) | 0x80);
		out[4] = static_cast<unsigned char>((low & 0x3f) | 0x80);
		return 5;
	}
	if (static_cast<int>(codePoint) < 0) {
		return 1; // RECON: nothing written
	}
	out[0] = static_cast<unsigned char>((top >> 6) | 0xfc);
	out[1] = static_cast<unsigned char>((top & 0x3f) | 0x80);
	out[2] = static_cast<unsigned char>(((codePoint >> 18) & 0x3f) | 0x80);
	out[3] = static_cast<unsigned char>(((codePoint >> 12) & 0x3f) | 0x80);
	out[4] = static_cast<unsigned char>(((codePoint >> 6) & 0x3f) | 0x80);
	out[5] = static_cast<unsigned char>((low & 0x3f) | 0x80);
	return 6;
}

void String::advanceCharPtr(char** p) { *p += leadLength(static_cast<unsigned char>(**p)); }

void String::retreatCharPtr(char** p)
{
	do {
		--*p;
	} while ((static_cast<unsigned char>(**p) & 0xc0) == 0x80);
}

// RECON: inlined after nearly every change. A lead byte near the end can
// step over the terminator.
// 2026 (npp.dll 0x10532d90, out of line; called by the constructors,
// append, prepend, operator=, operator+, split, ...: not matched one by
// one to this file's callers): a sequence that runs past `length` is cut
// off, the text ending (terminated) before its lead byte.
void String::calculateCharLength()
{
#if NPP_2026
	charLength = 0;
	unsigned char* p = reinterpret_cast<unsigned char*>(data);
	unsigned int bytes = 0;
	while (*p != 0) {
		const int step = leadLength(*p);
		if (static_cast<unsigned int>(length) < bytes + static_cast<unsigned int>(step)) {
			length = static_cast<int>(bytes);
			*p = 0;
			return;
		}
		p += step;
		bytes += static_cast<unsigned int>(step);
		charLength++;
	}
#else
	charLength = 0;
	const unsigned char* p = reinterpret_cast<const unsigned char*>(data);
	if (*p != 0) {
		int count = 1;
		unsigned char c;
		do {
			int step = leadLength(*p);
			charLength = count;
			c = p[step];
			p += step;
			count++;
		} while (c != 0);
	}
#endif
}

int String::getDataIndexFromCharIndex(int index) const
{
	int at = 0;
	const unsigned char* p = reinterpret_cast<const unsigned char*>(data);
	for (int i = 0; i < index && at < length; i++) {
		int step = leadLength(*p);
		at += step;
		p += step;
	}
	return at;
}

int String::getCharIndexFromDataIndex(int dataIndex) const
{
	int chars = 0;
	for (int at = 0; at < dataIndex; chars++) {
		at += leadLength(static_cast<unsigned char>(data[at]));
	}
	return chars;
}

int String::getCorrectedDataIndexFromCharIndex(int index) const
{
	return getDataIndexFromCharIndex(correctIndexForString(index));
}

int String::correctIndexForString(int index) const
{
	if (index < 0) {
		index += charLength;
	}
	return index > charLength ? charLength : index;
}

int String::getLastCharIndex() const
{
	int index = charLength;
	const unsigned char* p = reinterpret_cast<const unsigned char*>(data) + length - 1;
	unsigned char c;
	do {
		index--;
		c = *p--;
	} while ((c & 0xc0) == 0x80);
	return index;
}

#if NPP_2026
// 2026: a negative index counts from the end, one past the end reads the
// terminator, and the character is decoded by length tables (lengths by
// the lead byte's top five bits): 0xfffd when the lead is a continuation
// or 5-6-byte form, the sequence holds a NUL (a NUL character included)
// or a continuation byte is missing. Overlong forms and surrogates are let
// through. npp.dll 0x10532020 (its tables at 0x10588470..0x105884b8).
unsigned int String::operator[](int index) const
{
	if (index < 0) {
		index += charLength;
	}
	const int at = getDataIndexFromCharIndex(index < charLength ? index : charLength);
	return decodeUTF8(reinterpret_cast<const unsigned char*>(data) + at);
}

// The tables are N++.exe's 0x0043d0f8.. too.
unsigned int String::decodeUTF8(const unsigned char* p)
{
	static const signed char kLengths[32] = {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
		0, 0, 0, 0, 0, 0, 0, 0, 2, 2, 2, 2, 3, 3, 4, 0};
	static const unsigned int kMasks[5] = {0x00, 0x7f, 0x1f, 0x0f, 0x07};
	static const unsigned int kShifts[5] = {0, 18, 12, 6, 0};
	const int count = kLengths[p[0] >> 3];
	if (count == 0 || count > 4 || p[count - 1] == 0) {
		return 0xfffd;
	}
	for (int k = 1; k < count; k++) {
		if ((p[k] & 0xc0) != 0x80) {
			return 0xfffd;
		}
	}
	unsigned int code = (kMasks[count] & p[0]) << 18;
	if (count > 1) {
		code |= (p[1] & 0x3fu) << 12;
	}
	if (count > 2) {
		code |= (p[2] & 0x3fu) << 6;
	}
	if (count > 3) {
		code |= p[3] & 0x3fu;
	}
	return code >> kShifts[count];
}
#else
unsigned int String::operator[](int index) const
{
	int at = getCorrectedDataIndexFromCharIndex(index);
	return decodeUTF(reinterpret_cast<const unsigned char*>(data) + at);
}
#endif

#if NPP_2026
int String::encodeUTF8(unsigned int codePoint, unsigned char* out)
{
	const unsigned char low = static_cast<unsigned char>(codePoint);
	if (codePoint < 0x80) {
		out[0] = low;
		return 1;
	}
	if (codePoint < 0x800) {
		out[0] = static_cast<unsigned char>((codePoint >> 6) | 0xc0);
		out[1] = static_cast<unsigned char>((low & 0x3f) | 0x80);
		return 2;
	}
	if (codePoint < 0x10000) {
		out[0] = static_cast<unsigned char>((codePoint >> 12) | 0xe0);
		out[1] = static_cast<unsigned char>(((codePoint >> 6) & 0x3f) | 0x80);
		out[2] = static_cast<unsigned char>((low & 0x3f) | 0x80);
		return 3;
	}
	if (codePoint < 0x200000) {
		out[0] = static_cast<unsigned char>((codePoint >> 18) | 0xf0);
		out[1] = static_cast<unsigned char>(((codePoint >> 12) & 0x3f) | 0x80);
		out[2] = static_cast<unsigned char>(((codePoint >> 6) & 0x3f) | 0x80);
		out[3] = static_cast<unsigned char>((low & 0x3f) | 0x80);
		return 4;
	}
	return 0;
}

namespace {
// The bytes encodeUTF8 takes (4 also past 0x1fffff, where it writes none).
int utf8Size(unsigned int codePoint)
{
	if (codePoint < 0x80) {
		return 1;
	}
	if (codePoint < 0x800) {
		return 2;
	}
	return codePoint < 0x10000 ? 3 : 4;
}
} // namespace

// 2026: the character is rewritten as UTF-8 whatever its size (2018 stored
// a same-size code point's own bytes); an index past the end does nothing;
// the text is terminated again. The character count is left. npp.dll
// 0x10534fd0
void String::setChar(int index, unsigned int codePoint)
{
	if (index >= charLength) {
		return;
	}
	const int at = getDataIndexFromCharIndex(index);
	const int oldSize = leadLength(static_cast<unsigned char>(data[at]));
	const int newSize = utf8Size(codePoint);
	const int change = newSize - oldSize;
	if (change != 0) {
		if (change > 0) {
			ensureAlloced(length + 1 + change);
		}
		// RECON: the last character's tail is not moved (the terminator is
		// rewritten below).
		if (index < charLength - 1) {
			std::memmove(data + at + newSize, data + at + oldSize, length - oldSize - at);
		}
	}
	encodeUTF8(codePoint, reinterpret_cast<unsigned char*>(data + at));
	length = length + change > 0 ? length + change : 0;
	data[length] = '\0';
}
#else
void String::setChar(int index, unsigned int codePoint)
{
	int at = getDataIndexFromCharIndex(index);
	int oldSize = leadLength(static_cast<unsigned char>(data[at]));
	int newSize = getCharByteLength(codePoint);
	int change = newSize - oldSize;
	if (change == 0) {
		for (int i = 0; i < oldSize; i++) {
			data[at + i] = static_cast<char>(codePoint >> (8 * i));
		}
		return;
	}
	if (newSize < oldSize) {
		encodeUTF(codePoint, reinterpret_cast<unsigned char*>(data + at));
		std::memmove(data + at + newSize, data + at + oldSize, length - at);
	}
	else {
		ensureAlloced(length + change);
		std::memmove(data + at + change, data + at, length - at);
		encodeUTF(codePoint, reinterpret_cast<unsigned char*>(data + at));
	}
	length += change;
}
#endif

// -- appending -------------------------------------------------------------------------
String& String::appendBytes(const char* bytes, int count)
{
	ensureAlloced(length + count + 1);
	std::memcpy(data + length, bytes, count);
	length += count;
	data[length] = '\0';
	calculateCharLength();
	return *this;
}

String& String::append(const String& other) { return appendBytes(other.data, other.length); }

String& String::append(const char* text)
{
	if (text != nullptr) {
		appendBytes(text, strlen(text));
	}
	return *this;
}

String& String::append(int value)
{
	String text;
	sprintf(text, "%d", value);
	return append(text);
}

String& String::append(unsigned int value)
{
	String text;
	sprintf(text, "%u", value);
	return append(text);
}

String& String::append(lp64_long value)
{
	String text;
	sprintf(text, "%d", static_cast<int>(value));
	return append(text);
}

String& String::append(lp64_ulong value)
{
	String text;
	sprintf(text, kULongFormat, value);
	return append(text);
}

String& String::append(float value)
{
	String text;
	sprintf(text, "%f", static_cast<double>(value));
	return append(text);
}

String& String::append(bool value) { return append(value ? "true" : "false"); }

String& String::append(char c)
{
	ensureAlloced(length + 2);
	data[length] = c;
	if (c != '\0') {
		length++;
		data[length] = '\0';
	}
	calculateCharLength();
	return *this;
}

// RECON: the Vec appends sprintf into a 0x80-byte block, which long %f
// output overruns; the whole text is appended all the same.
String& String::appendFormatted(const char* format, ...)
{
	char text[0x200];
	va_list args;
	va_start(args, format);
	std::vsnprintf(text, sizeof(text), format, args);
	va_end(args);
	return append(text);
}

String& String::append(Colour colour) { return appendFormatted("[%d, %d, %d, %d]", colour.r, colour.g, colour.b, colour.a); }

String& String::append(Vec2 v) { return appendFormatted("<%f, %f>", static_cast<double>(v.x), static_cast<double>(v.y)); }

String& String::append(Vec3 v)
{
	return appendFormatted("<%f, %f, %f>", static_cast<double>(v.x), static_cast<double>(v.y), static_cast<double>(v.z));
}

String& String::append(Vec4 v)
{
	return appendFormatted("<%f, %f, %f, %f>", static_cast<double>(v.x), static_cast<double>(v.y),
		static_cast<double>(v.z), static_cast<double>(v.w));
}

String& String::append(SystemTime time)
{
	return appendFormatted("%04d-%02d-%02d %02d:%02d:%02d.%02d", time.year, time.month, time.day, time.hour,
		time.minute, time.second, time.hundredths);
}

// RECON: sized with getCharByteLength(unsigned int), written by encodeUTF.
String& String::appendUnicode(unsigned int codePoint)
{
#if NPP_2026
	// npp.dll 0x10532ac0: 2026's sizes and encoder.
	ensureAlloced(length + 1 + utf8Size(codePoint));
	length += encodeUTF8(codePoint, reinterpret_cast<unsigned char*>(data + length));
#else
	ensureAlloced(length + 1 + getCharByteLength(codePoint));
	length += encodeUTF(codePoint, reinterpret_cast<unsigned char*>(data + length));
#endif
	data[length] = '\0';
	calculateCharLength();
	return *this;
}

// RECON: the character count is bumped by `count` rather than recounted.
String& String::appendUnicodeString(const unsigned int* codePoints, int count)
{
	int bytes = 0;
	for (int i = 0; i < count; i++) {
		bytes += getCharByteLength(codePoints[i]);
	}
	ensureAlloced(length + bytes);
	for (int i = 0; i < count; i++) {
		unsigned char encoded[8];
		int n = encodeUTF(codePoints[i], encoded);
		for (int k = 0; k < n; k++) {
			data[length + k] = static_cast<char>(encoded[k]);
		}
		length += n;
	}
	data[length] = '\0';
	charLength += count;
	return *this;
}

String& String::operator+=(int value) { return append(value); }
String& String::operator+=(float value) { return append(value); }
String& String::operator+=(Colour colour) { return append(colour); }

// -- conversions ------------------------------------------------------------------------
// glibc's atoi and atol are strtol (64 bits, clamped), so atoi keeps the low
// 32 bits of an out-of-range value. RECON: written with strtoll for builds
// whose atoi clamps to int.
int String::asInt() const { return static_cast<int>(std::strtoll(data, nullptr, 10)); }
lp64_long String::asi64() const { return static_cast<lp64_long>(std::strtoll(data, nullptr, 10)); }
float String::asReal() const { return static_cast<float>(std::atof(data)); }
double String::asDouble() const { return std::atof(data); }

bool String::asBoolean() const
{
	const char* f = "false";
	for (int i = 0;; i++) {
		unsigned char a = foldCase(static_cast<unsigned char>(data[i]));
		unsigned char b = foldCase(static_cast<unsigned char>(f[i]));
		if (a == 0) {
			return b != 0;
		}
		if (a != b) {
			return true;
		}
	}
}

// -- comparison --------------------------------------------------------------------------
int String::strcmp(const char* a, const char* b)
{
	unsigned char x, y;
	do {
		x = static_cast<unsigned char>(*a++);
		y = static_cast<unsigned char>(*b++);
	} while (x != 0 && x == y);
	return static_cast<int>(x) - static_cast<int>(y);
}

int String::stricmp(const char* a, const char* b)
{
	unsigned char x, y;
	do {
		x = foldCase(static_cast<unsigned char>(*a++));
		y = foldCase(static_cast<unsigned char>(*b++));
	} while (x != 0 && x == y);
	return static_cast<int>(x) - static_cast<int>(y);
}

int String::compare(const String& other) const { return strcmp(data, other.data); }
int String::compare(const char* text) const { return strcmp(data, text); }
int String::icompare(const String& other) const { return stricmp(data, other.data); }
int String::icompare(const char* text) const { return stricmp(data, text); }
bool String::operator<(const String& other) const { return compare(other) < 0; }
bool String::operator<(const char* text) const { return compare(text) < 0; }
bool String::operator<=(const String& other) const { return compare(other) < 1; }
bool String::operator<=(const char* text) const { return compare(text) < 1; }
bool String::operator>(const String& other) const { return compare(other) > 0; }
bool String::operator>(const char* text) const { return compare(text) > 0; }
bool String::operator>=(const String& other) const { return compare(other) >= 0; }
bool String::operator>=(const char* text) const { return compare(text) >= 0; }

int String::strlen(const char* text) { return static_cast<int>(std::strlen(text)); }

char* String::strcpy(char* to, const char* from)
{
	size_t n = std::strlen(from);
	std::memcpy(to, from, n);
	to[n] = '\0';
	return to;
}

// -- formatting ------------------------------------------------------------------------
int vsprintf(String& out, const char* format, va_list args)
{
	char text[0x1ff];
	int n = std::vsnprintf(text, 0x1ff, format, args);
	text[0x1fe] = '\0';
	out = text;
	return n >= 0 && n < 0x1ff ? n : -1;
}

int sprintf(String& out, const char* format, ...)
{
	va_list args;
	va_start(args, format);
	int n = vsprintf(out, format, args);
	va_end(args);
	return n;
}

} // namespace rsblsb
