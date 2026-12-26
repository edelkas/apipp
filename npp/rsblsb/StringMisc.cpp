// rsblsb::String: C string helpers, hashes, recognisers, formatted values.

#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "String.h"

namespace rsblsb {

// -- C strings --------------------------------------------------------------------------------
int String::strncmp(const char* a, const char* b, int n)
{
	for (int i = 0;; i++) {
		unsigned char ca = static_cast<unsigned char>(a[i]);
		unsigned char cb = static_cast<unsigned char>(b[i]);
		if (ca == 0 || i + 1 > n || ca != cb) {
			return ca - cb;
		}
	}
}

int String::strnicmp(const char* a, const char* b, int n)
{
	for (int i = 0;; i++) {
		unsigned char ca = static_cast<unsigned char>(charToLower(a[i]));
		unsigned char cb = static_cast<unsigned char>(charToLower(b[i]));
		if (ca == 0 || i + 1 > n || ca != cb) {
			return ca - cb;
		}
	}
}

int String::strnlen(const char* text, int n)
{
	int i = 0;
	while (text[i] != '\0' && i + 1 <= n) {
		i++;
	}
	return i;
}

void String::strncpy(char* to, const char* from, int n)
{
	int size = strnlen(from, n);
	std::memcpy(to, from, size);
	to[size] = '\0';
}

void String::strcpy(char* to, const String& from)
{
	std::memcpy(to, from.data, from.length);
	to[from.length] = '\0';
}

int String::vsnprintf(char* buffer, int size, const char* format, va_list args)
{
	int written = std::vsnprintf(buffer, size, format, args);
	buffer[size - 1] = '\0';
	return written < 0 || written >= size ? -1 : written;
}

int String::snprintf(char* buffer, lp64_ulong size, const char* format, ...)
{
	int capacity = static_cast<int>(size);
	va_list args;
	va_start(args, format);
	int written = std::vsnprintf(buffer, capacity, format, args);
	va_end(args);
	buffer[capacity - 1] = '\0';
	return written < 0 || written >= capacity ? -1 : written;
}

void String::strcpy(const char* text)
{
	int size = static_cast<int>(std::strlen(text));
	data[0] = '\0';
	ensureAlloced(size + 1);
	std::memcpy(data, text, size);
	data[size] = '\0';
	length = size;
	calculateCharLength();
}

void String::strncpy(const char* text, lp64_ulong size)
{
	data[0] = '\0';
	ensureAlloced(static_cast<int>(size) + 1);
	std::memcpy(data, text, size);
	data[size + 1] = '\0';
	length = static_cast<int>(size);
	calculateCharLength();
}

// -- hashes -------------------------------------------------------------------------------------
int String::getHash() const { return getHash(data); }

int String::getHash(const char* text)
{
	int hash = 0;
	for (; *text != '\0'; text++) {
		hash = hash * 31 + static_cast<signed char>(*text);
	}
	return hash;
}

int String::igetHash() const { return igetHash(data); }

int String::igetHash(const char* text)
{
	int hash = 0;
	for (; *text != '\0'; text++) {
		hash = hash * 31 + static_cast<signed char>(charToLower(*text));
	}
	return hash;
}

int String::getHash(const char* text, int size)
{
	int hash = 0;
	for (int i = 0; i < size; i++) {
		hash = hash * 31 + static_cast<signed char>(text[i]);
	}
	return hash;
}

int String::igetHash(const char* text, int size)
{
	int hash = 0;
	for (int i = 0; i < size; i++) {
		hash = hash * 31 + static_cast<signed char>(charToLower(text[i]));
	}
	return hash;
}

// -- recognisers --------------------------------------------------------------------------------
bool String::isNumber() const
{
	if (length != charLength) {
		return false;
	}
	for (int i = 0; i < length; i++) {
		if (i != '.' && !isCharAlphaNumericAt(i)) {
			return false;
		}
	}
	return true;
}

bool String::isInteger() const
{
	if (length != charLength) {
		return false;
	}
	for (int i = 0; i < length; i++) {
		if (!isCharAlphaNumericAt(i)) {
			return false;
		}
	}
	return true;
}

bool String::isBoolean() const { return stricmp(data, "true") == 0 || stricmp(data, "false") == 0; }

bool String::isIPAddress() const
{
	if (length > 15 || length != charLength) {
		return false;
	}
	int dots = 0;
	int digits = 0;
	for (int i = 0; i < length; i++) {
		if (data[i] == '.') {
			if (digits < 1 || dots > 2) {
				return false;
			}
			dots++;
			digits = 0;
		} else if (isCharNumeric(data[i])) {
			if (digits > 2) {
				return false;
			}
			digits++;
		}
	}
	return dots == 3 && digits > 0;
}

IPAddress String::getAsIPAddress() const
{
	IPAddress address = {};
	if (!isIPAddress()) {
		return address;
	}
	int value[4] = {};
	int group = 0;
	int digits = 0;
	for (int i = 0; i < length; i++) {
		if (data[i] == '.') {
			if (digits > 0 && group < 3) {
				group++;
				value[group] = 0;
				digits = 0;
			}
		} else if (isCharNumeric(data[i]) && digits < 3) {
			value[group] = value[group] * 10 + (data[i] - '0');
			digits++;
		}
	}
	for (int k = 0; k < 4; k++) {
		address.octet[k] = static_cast<unsigned char>(value[k]);
	}
	return address;
}

// -- formatted values -------------------------------------------------------------------------
String String::createFromTime(int hours, int minutes, int seconds, int hundredths)
{
	String text;
	text.appendFormat(hours < 9 ? "0%d:" : "%d:", hours);
	text.appendFormat(minutes < 9 ? "0%d:" : "%d:", minutes);
	text.appendFormat(seconds < 9 ? "0%d." : "%d.", seconds);
	text.appendFormat(hundredths < 9 ? "0%2d." : "%2d.", hundredths);
	return text;
}

String String::createFromTime(int minutes, int seconds, int hundredths)
{
	// RECON: a variable, not the literal: appendFormat("0%d:", 0) would pick
	// the va_list overload (0 is a null pointer constant).
	int hours = 0;
	String text;
	text.appendFormat("0%d:", hours);
	text.appendFormat(minutes < 9 ? "0%d:" : "%d:", minutes);
	text.appendFormat(seconds < 9 ? "0%d." : "%d.", seconds);
	text.appendFormat(hundredths < 9 ? "0%2d." : "%2d.", hundredths);
	return text;
}

String String::createFromIPAddress(IPAddress address)
{
	String text;
	text.appendFormat("%d.%d.%d.%d", address.octet[0], address.octet[1], address.octet[2], address.octet[3]);
	return text;
}

} // namespace rsblsb
