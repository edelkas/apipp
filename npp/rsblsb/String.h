#pragma once

#include "../NppVersion.h"
#include "SystemTime.h"
#include <cstdarg>
#include <cstddef>

// rsblsb::String, libRsblsbShared's string (statically linked into
// libnpp.so): UTF-8 bytes with a cached character count, kept in the object
// up to 43 bytes and on the heap beyond.
//
// Indices taken by the methods are character indices unless a name says
// "data" (byte) index; negative indices count from the end (see
// correctIndexForString).

namespace rsblsb {

template <typename T> class List;

// libnpp.so is LP64: its `long` is 64 bits. RECON: these stand in for
// `long` / `unsigned long` so other ABIs keep the same values.
#if defined(_WIN32)
typedef long long lp64_long;
typedef unsigned long long lp64_ulong;
#else
typedef long lp64_long;
typedef unsigned long lp64_ulong;
#endif

// The binary's Vec2, Vec3, Vec4 and Colour are not trivial for calls: the
// Itanium ABI then passes them by hidden reference and returns them through
// a hidden pointer (libnpp.so's allocDynamicVertsAndWriteString calling
// Font::writeText, 0x04833bec; journal, 30w). The original modules' calls
// to the engine bind to the executable's exported copies, so ours must
// match on Linux (the module swap). RECON: the member that makes them so
// is unknown (a copy constructor or a destructor); a user-provided
// destructor keeps them aggregates. Off on Windows (NPP_NONTRIVIAL_VECTORS
// 0): npp.dll's MSVC convention for them is not checked, and the
// harnesses and the Windows swap rely on the current one.
#ifndef NPP_NONTRIVIAL_VECTORS
#ifdef _WIN32
#define NPP_NONTRIVIAL_VECTORS 0
#else
#define NPP_NONTRIVIAL_VECTORS 1
#endif
#endif
#if NPP_NONTRIVIAL_VECTORS
#define NPP_NONTRIVIAL_FOR_CALLS(T) \
	~T() {}
#else
#define NPP_NONTRIVIAL_FOR_CALLS(T)
#endif

// RECON: layouts from their uses in String's formatting.
// The constructor is attested by the baked palette header
// ("rsblsb::Colour(185, 230, 239, 255)"); inlined everywhere in the binary.
struct Colour {
	Colour() = default;
	constexpr Colour(unsigned char red, unsigned char green, unsigned char blue, unsigned char alpha)
		: r(red), g(green), b(blue), a(alpha)
	{
	}
	NPP_NONTRIVIAL_FOR_CALLS(Colour)
	unsigned char r, g, b, a;
};
struct Vec2 {
	NPP_NONTRIVIAL_FOR_CALLS(Vec2)
	float x, y;
};
struct Vec3 {
	NPP_NONTRIVIAL_FOR_CALLS(Vec3)
	float x, y, z;
};
struct Vec4 {
	NPP_NONTRIVIAL_FOR_CALLS(Vec4)
	float x, y, z, w;
};
// SystemTime is in SystemTime.h.

// RECON: four octets, the first in the low byte (passed in one register).
struct IPAddress {
	unsigned char octet[4];
};

class String {
public:
	// Bytes stored in the object, terminator included: what is left of the
	// 0x40-byte object after the pointer and the three counts. 0x2c in
	// libnpp.so (x86-64), 0x30 in the x86 Windows modules (npp.dll's
	// String(const char*), 0x10531760, starts `allocated` at 0x30). Strings
	// cross the module boundary (e.g. TextureResource, given to the
	// renderer), so the x86 build must keep the 0x40 size.
	static const int kLocalSize = 0x40 - static_cast<int>(sizeof(char*)) - 3 * static_cast<int>(sizeof(int));

	String();                                      // 0x04aed8a0
	String(const String& other);                   // 0x04aed8d0
	// Characters [start, end) of `other` (indices corrected).
	String(const String& other, int start, int end); // 0x04aed970
	String(const char* text);                      // 0x04aedbc0 (null gives "")
	String(const char* text, int start, int end);  // 0x04aedd80
	explicit String(int value);                    // 0x04aedfc0 "%d"
	explicit String(unsigned int value);           // 0x04aee0e0 "%u"
	explicit String(lp64_long value);              // 0x04aee200 "%d" (low 32 bits)
	explicit String(lp64_ulong value);             // 0x04aee320 "%lu"
	explicit String(float value);                  // 0x04aee440 "%f"
	explicit String(bool value);                   // 0x04aee560 "true" / "false"
	explicit String(char c);                       // 0x04aee5c0
	explicit String(Colour colour);                // 0x04af8650 "[r, g, b, a]"
	explicit String(Vec2 v);                       // 0x04af86c0
	explicit String(Vec3 v);                       // 0x04af8700
	explicit String(Vec4 v);                       // 0x04af8760
	// RECON: frees a heap text first, as if resetting a live String.
	explicit String(SystemTime time);              // 0x04af87a0
	~String();                                     // 0x04aee740

	String& operator=(const String& other); // 0x04aedee0
	String& operator=(const char* text);    // 0x04af03c0

	// -- storage ------------------------------------------------------------
	void init();                      // 0x04aecef0 frees and empties
	bool isUsingAllocator() const;    // 0x04aecf30 the text is on the heap
	void ensureAlloced(int bytes);    // 0x04aecf40 room for `bytes` (heap growth adds 0x2c)
	void realloc(int bytes);          // 0x04aecfc0 moves to a heap block of `bytes` (+0x2c from the heap)
	int getAllocedAmount() const;     // 0x04aed040 heap bytes, 0 when local
	void dealloc();                   // 0x04aee780
	void clear();                     // 0x04aee7f0 frees and empties (the character count is left)
#if NPP_2026
	// Empties the text, keeping its buffer. New in 2026 (npp.dll 0x10534c90).
	// RECON: name.
	void emptyKeepingBuffer()
	{
		data[0] = '\0';
		length = 0;
		charLength = 0;
	}
#endif
	void reset();                     // 0x04aee830 empties, keeping the storage
	const char* c_str() const { return data; } // 0x04aedbb0
	int getLength() const { return charLength; }              // 0x04aee7c0 characters
	unsigned int getUnsignedLength() const { return static_cast<unsigned int>(charLength); } // 0x04aee7d0
	int getDataLength() const { return length; }              // 0x04aee7e0 bytes
	bool isEmpty() const { return data[0] == '\0'; }         // 0x04aee840

	// -- UTF-8 ---------------------------------------------------------------
	static void decodeUTF(const unsigned char* bytes, unsigned int& codePoint); // 0x04aed050
	static unsigned int decodeUTF(const unsigned char* bytes);                  // 0x04aed2c0
	static int getUnsignedCharByteLength(unsigned char lead);                   // 0x04aed0f0
	static int getCharByteLength(char lead);                                    // 0x04aed5a0
	// Bytes encodeUTF would take for `codePoint`. RECON: off by one at each
	// boundary (0x7f counts 2, 0x7ff 3, 0xffff 4), unlike encodeUTF.
	static int getCharByteLength(unsigned int codePoint);                       // 0x04af2110
	// Writes `codePoint` as UTF-8 (up to the old 6-byte forms); returns the
	// bytes written.
	static int encodeUTF(unsigned int codePoint, unsigned char* out);           // 0x04aed140
#if NPP_2026
	// 2026's encoder (setChar, appendUnicode): up to 4 bytes; nothing
	// written (0) past 0x1fffff. npp.dll 0x105335a0. RECON: name.
	static int encodeUTF8(unsigned int codePoint, unsigned char* out);
	// 2026's checking decoder: 0xfffd for a continuation or 5-6-byte lead,
	// a NUL in the sequence (a NUL character included) or a missing
	// continuation byte. N++.exe 0x00414710 (Lexer::readString); inlined in
	// npp.dll's operator[]. RECON: name.
	static unsigned int decodeUTF8(const unsigned char* bytes);
#endif
	static void advanceCharPtr(char** p);                                       // 0x04aed540
	static void retreatCharPtr(char** p);                                       // 0x04aed5f0
	void calculateCharLength();                                                 // 0x04aed620
	int getDataIndexFromCharIndex(int index) const;                             // 0x04aed6b0
	int getCharIndexFromDataIndex(int dataIndex) const;                         // 0x04aed740
	int getCorrectedDataIndexFromCharIndex(int index) const;                    // 0x04aed7c0
	// Negative indices count from the end; the result is at most the length.
	int correctIndexForString(int index) const;                                 // 0x04aed860
	int getLastCharIndex() const;                                               // 0x04aed880
	// The code point at character `index` (corrected).
	unsigned int operator[](int index) const;                                   // 0x04aee850
	// Replaces character `index` with `codePoint`. RECON: when the old and new
	// sizes match it stores the code point's own bytes, low first (not UTF-8),
	// and the character count is never updated.
	void setChar(int index, unsigned int codePoint);                            // 0x04af1ec0

	// -- appending -----------------------------------------------------------
	String& append(const String& other); // 0x04af07b0
	String& append(const char* text);    // 0x04af09d0 (null: nothing)
	String& append(int value);           // 0x04aee060
	String& append(unsigned int value);  // 0x04aee180
	String& append(lp64_long value);     // 0x04aee2a0
	String& append(lp64_ulong value);    // 0x04aee3c0
	String& append(float value);         // 0x04aee4e0
	String& append(bool value);          // 0x04aee5a0
	// RECON: a NUL is not appended (the character count is still recounted).
	String& append(char c);              // 0x04aee5f0
	String& append(Colour colour);       // 0x04af11e0 "[r, g, b, a]"
	String& append(Vec2 v);              // 0x04af1300 "<x, y>"
	String& append(Vec3 v);              // 0x04af1520
	String& append(Vec4 v);              // 0x04af1730
	String& append(SystemTime time);     // 0x04af1940
	String& appendUnicode(unsigned int codePoint);                      // 0x04af2230
	String& appendUnicodeString(const unsigned int* codePoints, int count); // 0x04af23a0
	String& operator+=(const String& other) { return append(other); } // 0x04af1c70
	String& operator+=(const char* text) { return append(text); }     // 0x04af1c80
	String& operator+=(int value);       // 0x04af1c90
	String& operator+=(float value);     // 0x04af1d10
	String& operator+=(bool value) { return append(value); }          // 0x04af1d90
	String& operator+=(char c) { return append(c); }                  // 0x04af1db0
	String& operator+=(Colour colour);   // 0x04af1dc0
	String& operator+=(Vec2 v) { return append(v); }                  // 0x04af1e10
	String& operator+=(Vec3 v) { return append(v); }                  // 0x04af1e40
	String& operator+=(Vec4 v) { return append(v); }                  // 0x04af1e80
	String& operator+=(SystemTime time) { return append(time); }      // 0x04af1eb0

	// -- conversions ---------------------------------------------------------
	int asInt() const;           // 0x04af02c0 atoi
	lp64_long asi64() const;     // 0x04af02d0 atol
	float asReal() const;        // 0x04af02e0 atof
	double asDouble() const;     // 0x04af02f0 atof
	// Anything but "false" (ASCII case folded) is true, the empty string too.
	bool asBoolean() const;      // 0x04af0300

	// -- comparison (bytes; the i- forms fold ASCII case) ---------------------
	int compare(const String& other) const;  // 0x04af0550
	int compare(const char* text) const;     // 0x04af05b0
	int icompare(const String& other) const; // 0x04af3390
	int icompare(const char* text) const;    // 0x04af0360
	bool operator<(const String& other) const;  // 0x04af0520
	bool operator<(const char* text) const;     // 0x04af0580
	bool operator<=(const String& other) const; // 0x04af05e0
	bool operator<=(const char* text) const;    // 0x04af0610
	bool operator>(const String& other) const;  // 0x04af0640
	bool operator>(const char* text) const;     // 0x04af0670
	bool operator>=(const String& other) const; // 0x04af06a0
	bool operator>=(const char* text) const;    // 0x04af06d0

	// -- characters (ASCII tests; the unsigned forms are false above 0xff) ---
	static bool isCharUpper(char c);            // 0x04aeec30
	static bool isCharLower(char c);            // 0x04aeed10
	static bool isCharAlpha(char c);            // 0x04aeee00
	static bool isCharNumeric(char c);          // 0x04aeeef0
	static bool isCharSpace(char c);            // 0x04aeefd0 ' ' only
	static bool isCharWhitespace(char c);       // 0x04aef0c0 tab, LF, CR, space
	static bool isCharValidHexDigit(char c);    // 0x04aef0e0
	static bool isCharValidOctDigit(char c);    // 0x04aef110
	static bool isCharValidDigit(char c);       // 0x04aef120
	static bool isCharNewLine(char c);          // 0x04aef200 CR or LF
	static bool isCharTab(char c);              // 0x04aef2f0
	static bool isCharAscii(char c);            // 0x04af7a80
	static bool isCharAlphaNumeric(char c);     // 0x04af7a90
	static bool isQuote(char c);                // 0x04af7ac0 " or '
	static bool isCharUTF8SubChar(char c);      // 0x04af4090 a continuation byte
	static int getCharAsInt(char c);            // 0x04af7a70 c - '0'
	static char charToUpper(char c);            // 0x04aef630
	static char charToLower(char c);            // 0x04aef810
	static bool areCharsEqual(char a, char b);  // 0x04af4e00 ASCII case folded
	static bool isCharUpper(unsigned int c);        // 0x04af7ae0
	static bool isCharLower(unsigned int c);        // 0x04af7b00
	static bool isCharAlpha(unsigned int c);        // 0x04af7b20
	static bool isCharNumeric(unsigned int c);      // 0x04af7b50
	static bool isCharAlphaNumeric(unsigned int c); // 0x04af7b70
	static bool isCharSpace(unsigned int c);        // 0x04af7bb0
	static bool isCharWhitespace(unsigned int c);   // 0x04af7bd0
	static bool isQuote(unsigned int c);            // 0x04af7c00
	static bool isCharNewLine(unsigned int c);      // 0x04af7c20
	static bool isCharTab(unsigned int c);          // 0x04af7c40
	// RECON: false unless both have bit 7 set (so never for ASCII); then the
	// low bytes compared with ASCII case folded.
	static bool areCharsEqual(unsigned int a, unsigned int b); // 0x04af69d0
	// The test at character `index` (corrected); false past the end.
	bool isCharUpperAt(int index) const;        // 0x04aeeb60
	bool isCharLowerAt(int index) const;        // 0x04aeec40
	bool isCharAlphaAt(int index) const;        // 0x04aeed20
	bool isCharNumericAt(int index) const;      // 0x04aeee20
	bool isCharSpaceAt(int index) const;        // 0x04aeef00
	bool isCharWhitespaceAt(int index) const;   // 0x04aeefe0
	bool isCharNewLineAt(int index) const;      // 0x04aef130
	bool isCharTabAt(int index) const;          // 0x04aef220
	bool isCharAlphaNumericAt(int index) const; // 0x04aef300

	// -- case, trimming, substrings -------------------------------------------
	// ASCII letters only; multi-byte characters are skipped whole.
	String getUpper() const;     // 0x04aef470
	void toUpper();              // 0x04aef5a0
	String getLower() const;     // 0x04aef650
	void toLower();              // 0x04aef780
	// Whitespace: tab, LF, CR, space.
	String getTrimmed() const;          // 0x04aef830
	void trim();                        // 0x04aef8e0
	String getTrimmedLeading() const;   // 0x04aef9d0
	void trimLeading();                 // 0x04aefa80
	String getTrimmedTrailing() const;  // 0x04aefbe0
	void trimTrailing();                // 0x04aefd50
	// Characters [start, end), indices corrected; the character count
	// becomes end - start (not recounted).
	String getSubString(int start, int end) const; // 0x04aefe40
	String& subString(int start, int end);         // 0x04aeffc0
	String getSubString(int start) const;          // 0x04af0150
	String& subString(int start);                  // 0x04af8940

	// -- inserting, removing, replacing ----------------------------------------
	// At character `index` (corrected).
	void insert(const String& text, int index);    // 0x04af26f0
	void insert(const char* text, int index);      // 0x04af2920
	void insert(char c, int index);                // 0x04af8b40
	// RECON: makes room for getCharByteLength's estimate (no terminator) but
	// shifts by it and writes encodeUTF's bytes; the count goes up by one.
	void insertUnicode(unsigned int codePoint, int index); // 0x04af31d0
	void prepend(const String& text);  // 0x04af26e0
	void prepend(const char* text);    // 0x04af2910
	void prepend(int value);           // 0x04af2b70
	void prepend(unsigned int value);  // 0x04af2c50
	void prepend(float value);         // 0x04af2d30
	void prepend(bool value);          // 0x04af2e10
	void prepend(char c);              // 0x04af2ea0
	void prepend(Colour colour);       // 0x04af2f10
	void prepend(Vec2 v);              // 0x04af2fb0
	void prepend(Vec3 v);              // 0x04af3030
	void prepend(Vec4 v);              // 0x04af30d0
	void prepend(SystemTime time);     // 0x04af3150
	void prependUnicode(unsigned int codePoint); // 0x04af31c0
	// RECON: `index` is compared with byte offsets (a character index only
	// for ASCII text). False when nothing is there.
	bool removeAtIndex(int index);     // 0x04af8800
	// Replaces `count` characters from character `index` (not corrected) with
	// `text`. RECON: the count is adjusted by text's characters minus
	// `count`, so a negative count removes nothing yet changes it.
	void replaceCharsAtIndex(int index, int count, const String& text); // 0x04af4e80
	void replaceCharsAtIndex(int index, int count, const char* text);   // 0x04af5310
	// As many characters as `text` has.
	void replaceAtIndex(int index, const String& text);  // 0x04af7680
	void replaceAtIndex(int index, const char* text);    // 0x04af76a0
	// Keeps characters [0, index) and appends `text`.
	void replaceToEnd(int index, const char* text);      // 0x04af6bb0
	void replaceToEnd(int index, const String& text);    // 0x04af6be0
	void indent(int tabs);                               // 0x04af8cc0
	// The plain text of a CXR literal (see StringCxr.cpp). Text with an odd
	// character count is returned unchanged (not CXR text); two bytes or
	// fewer give an empty string.
	String decrypt() const;                              // 0x04af9ca0
	// Replace the first, last or every match of `find` (the i- forms fold
	// ASCII case). RECON: replaceAll/ireplaceAll(const char*, const char*)
	// resume after strlen(with) characters; ireplaceAll(unsigned int,
	// String/char*) replace only the last match, like ireplaceLast.
	static int charStrLen(const char* text);  // 0x04af51f0 characters, by lead bytes
	// Appends the pieces between separators (empty ones skipped) and returns
	// the separator count plus one. RECON: the search restarts from the match
	// (a character index) plus the separator's byte size, used as a byte
	// position: past multi-byte text it can find the same separator forever.
	// split(char) ends with the rest (or the whole text when `pieces` was
	// empty); split(unsigned int) always ends with the whole text.
	int split(char separator, List<String>& pieces) const;          // 0x04af90f0
	int split(unsigned int separator, List<String>& pieces) const;  // 0x04af9480
	int split(const String& separator, List<String>& pieces) const; // 0x04af9670
	// RECON: meant to return the longest whitespace-separated piece, but the
	// assignment runs the wrong way (piece = longest): always empty.
	String getLongestSubString() const; // 0x04af9830
	String& replaceFirst(const String& find, const String& with);// 0x04af4e40
	String& replaceFirst(const char* find, const String& with);  // 0x04af5140
	String& replaceFirst(const char* find, const char* with);    // 0x04af5260
	String& replaceFirst(const String& find, const char* with);  // 0x04af5600
	String& replaceFirst(unsigned int find, const String& with); // 0x04af5640
	String& replaceFirst(unsigned int find, const char* with);   // 0x04af5700
	String& replaceLast(const String& find, const String& with); // 0x04af57c0
	String& replaceLast(const String& find, const char* with);   // 0x04af5800
	String& replaceLast(const char* find, const char* with);     // 0x04af5840
	String& replaceLast(const char* find, const String& with);   // 0x04af58f0
	String& replaceLast(unsigned int find, const String& with);  // 0x04af59a0
	String& replaceLast(unsigned int find, const char* with);    // 0x04af5a70
	String& replaceAll(const String& find, const String& with);  // 0x04af5b40
	String& replaceAll(const char* find, const char* with);      // 0x04af5ba0
	String& replaceAll(const char* find, const String& with);    // 0x04af5c80
	String& replaceAll(const String& find, const char* with);    // 0x04af5d40
	String& replaceAll(unsigned int find, unsigned int with);    // 0x04af5e10
	String& replaceAll(unsigned int find, const String& with);   // 0x04af5e70
	String& replaceAll(unsigned int find, const char* with);     // 0x04af5f50
	String& ireplaceFirst(const String& find, const String& with);// 0x04af5f90
	String& ireplaceFirst(const char* find, const String& with); // 0x04af5fd0
	String& ireplaceFirst(const char* find, const char* with);   // 0x04af6080
	String& ireplaceFirst(const String& find, const char* with); // 0x04af6130
	String& ireplaceFirst(unsigned int find, const String& with);// 0x04af6170
	String& ireplaceFirst(unsigned int find, const char* with);  // 0x04af6230
	String& ireplaceLast(const String& find, const String& with);// 0x04af62f0
	String& ireplaceLast(const char* find, const char* with);    // 0x04af6330
	String& ireplaceLast(const char* find, const String& with);  // 0x04af63e0
	String& ireplaceLast(const String& find, const char* with);  // 0x04af6490
	String& ireplaceLast(unsigned int find, const String& with); // 0x04af64d0
	String& ireplaceLast(unsigned int find, const char* with);   // 0x04af65a0
	String& ireplaceAll(const String& find, const String& with); // 0x04af6670
	String& ireplaceAll(const char* find, const char* with);     // 0x04af66d0
	String& ireplaceAll(const char* find, const String& with);   // 0x04af67b0
	String& ireplaceAll(const String& find, const char* with);   // 0x04af6870
	String& ireplaceAll(unsigned int find, unsigned int with);   // 0x04af6940
	String& ireplaceAll(unsigned int find, const String& with);  // 0x04af6a10
	String& ireplaceAll(unsigned int find, const char* with);    // 0x04af6ae0
	// printf into 0x1ff bytes.
	void appendFormat(const char* format, ...);           // 0x04af8950
	// The original overloads appendFormat (0x04af8a20). RECON: renamed, since
	// MSVC x86's va_list is char*, so appendFormat("%s", someCharPointer)
	// would pick it over the variadic one (and read the text as a va_list).
	void appendFormatList(const char* format, va_list args);
	void prependFormat(const char* format, ...);          // 0x04af8a70

	// -- searching -------------------------------------------------------------
	// Character indices in and out, -1 when not found; `start` is corrected.
	// The `i` forms fold ASCII case. RECON: the binary's quirks are kept and
	// noted at each definition (some return a byte index, some step oddly).
	int findFirst(const String& text) const;            // 0x04af3430
	int findNext(const String& text, int start) const;  // 0x04af3440
	int findFirst(const char* text) const;              // 0x04af3640
	int findNext(const char* text, int start) const;    // 0x04af3650
	int findFirst(char c) const;                        // 0x04af3840
	int findNext(char c, int start) const;              // 0x04af3850
	int findFirst(unsigned int c) const;                // 0x04af39f0
	int findNext(unsigned int c, int start) const;      // 0x04af3a20
	int findLast(const String& text) const;             // 0x04af3a60
	int findPrev(const String& text, int start) const;  // 0x04af3a70
	int findLast(const char* text) const;               // 0x04af3c70
	int findPrev(const char* text, int start) const;    // 0x04af3c80
	int findLast(char c) const;                         // 0x04af3ea0
	int findPrev(char c, int start) const;              // 0x04af3eb0
	int findLast(unsigned int c) const;                 // 0x04af4010
	int findPrev(unsigned int c, int start) const;      // 0x04af4050
	int ifindFirst(const String& text) const;           // 0x04af40a0
	int ifindNext(const String& text, int start) const; // 0x04af40b0
	int ifindFirst(const char* text) const;             // 0x04af42e0
	int ifindNext(const char* text, int start) const;   // 0x04af42f0
	int ifindFirst(char c) const;                       // 0x04af4520
	int ifindNext(char c, int start) const;             // 0x04af4530
	int ifindFirst(unsigned int c) const;               // 0x04af4700
	int ifindNext(unsigned int c, int start) const;     // 0x04af4730
	int ifindLast(const String& text) const;            // 0x04af4770
	int ifindPrev(const String& text, int start) const; // 0x04af4780
	int ifindLast(const char* text) const;              // 0x04af49c0
	int ifindPrev(const char* text, int start) const;   // 0x04af49d0
	int ifindLast(char c) const;                        // 0x04af4bf0
	int ifindPrev(char c, int start) const;             // 0x04af4c00
	int ifindLast(unsigned int c) const;                // 0x04af4d80
	int ifindPrev(unsigned int c, int start) const;     // 0x04af4dc0
	// `start` is corrected as a character index but used as a byte index.
	int findNext_byDataPos(const String& text, int start) const; // 0x04af7f20
	int findNext_byDataPos(char c, int start) const;             // 0x04af80f0
	int findNext_byDataPos(unsigned int c, int start) const;     // 0x04af8200
	int findNextWhitespaceByDataPos(int start) const;            // 0x04af8370
	bool contains(const String& text) const;   // 0x04af6c10
	bool contains(const char* text) const;     // 0x04af6c20
	bool contains(char c) const;               // 0x04af6c30
	bool contains(unsigned int c) const;       // 0x04af6c40
	bool icontains(const String& text) const;  // 0x04af6c80
	bool icontains(const char* text) const;    // 0x04af6c90
	bool icontains(char c) const;              // 0x04af6ca0
	bool icontains(unsigned int c) const;      // 0x04af6cb0
	bool startsWith(const String& text) const;  // 0x04af6cf0
	bool startsWith(const char* text) const;    // 0x04af6d30
	bool startsWith(unsigned int c) const;      // 0x04af6d80
	bool istartsWith(const String& text) const; // 0x04af6e20
	bool istartsWith(const char* text) const;   // 0x04af6ed0
	bool istartsWith(unsigned int c) const;     // 0x04af6f50
	bool endsWith(const String& text) const;    // 0x04af7020
	bool endsWith(const char* text) const;      // 0x04af7070
	bool endsWith(unsigned int c) const;        // 0x04af7100
	bool iendsWith(const String& text) const;   // 0x04af7300
	bool iendsWith(const char* text) const;     // 0x04af7380
	bool iendsWith(unsigned int c) const;       // 0x04af7440

	// -- C string helpers ----------------------------------------------------
	static int strlen(const char* text);                     // 0x04aedd20
	static char* strcpy(char* to, const char* from);         // 0x04aedd40
	static int strcmp(const char* a, const char* b);         // 0x04af3370
	static int stricmp(const char* a, const char* b);        // 0x04af33f0
	// RECON: both compare one character past `n` (the stop test comes late).
	static int strncmp(const char* a, const char* b, int n);   // 0x04af7c60
	static int strnicmp(const char* a, const char* b, int n);  // 0x04af7c90
	static int strnlen(const char* text, int n);               // 0x04af7e70 reads text[n]
	static void strncpy(char* to, const char* from, int n);    // 0x04af7ea0 terminated
	static void strcpy(char* to, const String& from);          // 0x04af7ef0
	// -1 on error or truncation; the buffer is always terminated.
	static int vsnprintf(char* buffer, int size, const char* format, va_list args);      // 0x04af7cf0
	static int snprintf(char* buffer, lp64_ulong size, const char* format, ...);          // 0x04af8d50
	void strcpy(const char* text);                   // 0x04af8e30
	// RECON: copies `size` bytes and terminates at size + 1, leaving the
	// byte at `size` as it was.
	void strncpy(const char* text, lp64_ulong size); // 0x04af8fa0

	// -- hashes (h * 31 + signed byte; the i- forms fold ASCII case) -----------
	int getHash() const;                              // 0x04af7d30
	static int getHash(const char* text);             // 0x04af7d60
	int igetHash() const;                             // 0x04af7d90
	static int igetHash(const char* text);            // 0x04af7dd0
	static int getHash(const char* text, int size);   // 0x04af7e10
	static int igetHash(const char* text, int size);  // 0x04af7e30

	// -- recognisers and formatted values ---------------------------------------
	// RECON: every character alphanumeric, except that index 46 is let
	// through (the index, not the character, is compared with '.').
	bool isNumber() const;      // 0x04af7700
	bool isInteger() const;     // 0x04af7760 every character alphanumeric
	bool isBoolean() const;     // 0x04af77c0 "true" or "false", case folded
	// Up to 15 bytes, three dots, 1-3 digits per group; other characters are
	// ignored.
	bool isIPAddress() const;            // 0x04af7880
	IPAddress getAsIPAddress() const;    // 0x04af7900 0 when not an address
	// RECON: values below 9 (not 10) get a leading zero; the result ends in '.'.
	static String createFromTime(int hours, int minutes, int seconds, int hundredths); // 0x04af9ac0
	static String createFromTime(int minutes, int seconds, int hundredths);            // 0x04af9be0
	static String createFromIPAddress(IPAddress address);                             // 0x04af9b90

private:
	// The text: localData until it outgrows it. Offsets: x86-64 (x86).
	char* data;                  // +0x00
	int length;                  // +0x08 (+0x04) bytes, not counting the terminator
	int charLength;              // +0x0c (+0x08) characters
	int allocated;               // +0x10 (+0x0c) bytes available at data
	char localData[kLocalSize];  // +0x14 (+0x10)

	void setEmpty();
	bool isLocal() const { return data == localData; }
	// The constructors' and assignments' sizing: a heap block of `bytes`
	// (a fresh object holds 0x2c locally).
	void allocExact(int bytes);
#if NPP_2026
	// At least `bytes` available at data, the text kept (grows only).
	// npp.dll 0x10533650 (the constructors, the assignments, operator+,
	// TextTrans::update...). RECON: name.
	void reserve(int bytes);
#endif
	String& appendBytes(const char* bytes, int count);
	String& appendFormatted(const char* format, ...);

	friend int sprintf(String& out, const char* format, ...);
	friend int vsprintf(String& out, const char* format, va_list args);
};
NPP_LAYOUT_ASSERT(sizeof(String) == 0x40, "layout");
static_assert(sizeof(String) == 0x40, "String is 0x40 bytes on x86 too (the Windows modules)");

// Formats into `out` through a 511-byte buffer; returns the length, or -1 if
// it did not fit (the text is then cut at 510 bytes).
int sprintf(String& out, const char* format, ...);         // 0x04af2140
int vsprintf(String& out, const char* format, va_list args); // 0x04af8cf0

// Concatenation: a copy of the left side with the right appended.
String operator+(const String& a, const String& b);  // 0x04af0700
String operator+(const String& a, const char* b);    // 0x04af0920
String operator+(const char* a, const String& b);    // 0x04af0b60
String operator+(const String& a, int b);           // 0x04af0b90
String operator+(const String& a, unsigned int b);  // 0x04af0ca0
String operator+(const String& a, float b);         // 0x04af0db0
String operator+(const String& a, bool b);          // 0x04af0ed0
// RECON: the result is a copy of the appended temporary (allocated exactly).
String operator+(const String& a, char b);          // 0x04af0f90
String operator+(const String& a, Colour b);        // 0x04af1100
String operator+(const String& a, Vec2 b);          // 0x04af1230
String operator+(const String& a, Vec3 b);          // 0x04af1440
String operator+(const String& a, Vec4 b);          // 0x04af1670
String operator+(const String& a, SystemTime b);    // 0x04af1880
// strcmp of the texts (bytes, up to the left side's terminator).
int operator-(const String& a, const String& b);    // 0x04af1a80
int operator-(const String& a, const char* b);      // 0x04af1ab0
// Byte lengths equal and texts equal up to the first terminator.
bool operator==(const String& a, const String& b);  // 0x04af1ae0
bool operator==(const String& a, const char* b);    // 0x04af1b20
bool operator==(const char* a, const String& b);    // 0x04af1b70
bool operator!=(const String& a, const String& b);  // 0x04af1bc0
bool operator!=(const String& a, const char* b);    // 0x04af1bf0
bool operator!=(const char* a, const String& b);    // 0x04af1c30

// Sets `out` to the code points every string in `strings` starts with.
void getCommonStartString(const List<String>& strings, String& out); // 0x04af8560

#if NPP_2026
// New in 2026 (npp.dll; libnpp.so has neither). RECON: names.
// True when `text` is well-formed UTF-8: every lead byte has its
// continuation bytes and is not followed by another; overlong 2, 3 and
// 4-byte forms fail; any F0..F7 lead and the surrogates pass. 0x10534560
bool isValidUtf8(const char* text);
// The characters (lead bytes) in UTF-8 `text`: a byte under 0x80, or a
// C0, E0 or F0 lead and its 1, 2 or 3 continuation bytes (any other byte
// counts alone). 0x10532e20
int utf8Length(const char* text);
#endif

} // namespace rsblsb
