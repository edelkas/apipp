// rsblsb::String: the free operators (+, -, ==, !=).

#include <cstring>

#include "String.h"

namespace rsblsb {

namespace {
// strcmp, stopping at the left text's terminator.
int compareTexts(const char* a, const char* b)
{
	const unsigned char* p = reinterpret_cast<const unsigned char*>(a);
	const unsigned char* q = reinterpret_cast<const unsigned char*>(b);
	while (*p != 0 && *p == *q) {
		p++;
		q++;
	}
	return *p - *q;
}
} // namespace

String operator+(const String& a, const String& b)
{
	String result(a);
	result.append(b);
	return result;
}

String operator+(const String& a, const char* b)
{
	String result(a);
	result.append(b);
	return result;
}

String operator+(const char* a, const String& b)
{
	String result(a);
	result.append(b);
	return result;
}

String operator+(const String& a, int b)
{
	String result(a);
	result.append(b);
	return result;
}

String operator+(const String& a, unsigned int b)
{
	String result(a);
	result.append(b);
	return result;
}

String operator+(const String& a, float b)
{
	String result(a);
	result.append(b);
	return result;
}

String operator+(const String& a, bool b)
{
	String result(a);
	result.append(b);
	return result;
}

String operator+(const String& a, char b)
{
	String text(a);
	text.append(b);
	return String(text);
}

String operator+(const String& a, Colour b)
{
	String result(a);
	result.append(b);
	return result;
}

String operator+(const String& a, Vec2 b)
{
	String result(a);
	result.append(b);
	return result;
}

String operator+(const String& a, Vec3 b)
{
	String result(a);
	result.append(b);
	return result;
}

String operator+(const String& a, Vec4 b)
{
	String result(a);
	result.append(b);
	return result;
}

String operator+(const String& a, SystemTime b)
{
	String result(a);
	result.append(b);
	return result;
}

int operator-(const String& a, const String& b) { return compareTexts(a.c_str(), b.c_str()); }
int operator-(const String& a, const char* b) { return compareTexts(a.c_str(), b); }

bool operator==(const String& a, const String& b)
{
	return a.getDataLength() == b.getDataLength() && compareTexts(a.c_str(), b.c_str()) == 0;
}

bool operator==(const String& a, const char* b)
{
	return a.getDataLength() == static_cast<int>(std::strlen(b)) && compareTexts(a.c_str(), b) == 0;
}

bool operator==(const char* a, const String& b) { return b == a; }
bool operator!=(const String& a, const String& b) { return !(a == b); }
bool operator!=(const String& a, const char* b) { return !(a == b); }
bool operator!=(const char* a, const String& b) { return !(b == a); }

} // namespace rsblsb
