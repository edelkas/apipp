#pragma once

#include "../NppVersion.h"
#if NPP_2026
#include "../rsblsb/String.h"
#endif

// A text transition: the menus' labels scramble from their old text
// through a fill character into the new one, character by character. The
// first half of `progress` turns `from` into the fill character, the
// second half the fill character into `to`; `display` is what is drawn.
// RECON: field names; the layout is the binary's (0x308 bytes, embedded in
// every menu).
#if NPP_2026
// 2026 (npp.dll): the texts are Strings (no 255-byte limit) and the fill
// is a code point; the transition steps through characters, and with the
// system font through its glyphs (update). 0xcc bytes in npp.dll; the
// x64 size is not known (no 2026 x64 build).
class TextTrans {
public:
	// Starts a transition from `from` to `to` (an empty `from` starts at
	// the halfway point). 0x103f0010
	void init(const rsblsb::String& from, const rsblsb::String& to, unsigned int fill, bool reverseIn,
		bool reverseOut);
	void clear();                                   // 0x103effc0 everything empty
	// Every 2018 setNull call site calls clear's code in npp.dll (the source
	// may name either: identical functions are folded): no fade any more.
	void setNull() { clear(); }
	void preSetString();                            // 0x103f0080 restarts from what is shown
	void setString(const rsblsb::String& text);     // 0x103f00f0 transition to `text`
	void setStringNow(const rsblsb::String& text);  // 0x103f0180 no transition
	void setStringIfNew(const rsblsb::String& text); // 0x103f0130 setString unless already the target
	// The three texts copied from `other` (the rest kept) / emptied: what
	// MainMenu's handOver uses. RECON: names. 0x103f00b0 / 0x103efff0
	void copyTexts(const TextTrans& other);
	void clearTexts();
	// Advances by `frames` 60ths of the transition. `keep` is no longer
	// read. 0x103f01b0
	void update(float frames, bool keep);

	const rsblsb::String& getDisplay() const { return display; } // RECON: inlined accessor

	rsblsb::String from;    // npp.dll +0x00 the old text
	rsblsb::String to;      // +0x40 the new text
	rsblsb::String display; // +0x80 what is shown
	float progress;         // +0xc0 0..1 (0.5: the fill character everywhere)
	unsigned int fill;      // +0xc4 a code point
	bool halfway;           // +0xc8 set when the second half starts (no longer read)
	bool reverseIn;         // +0xc9
	bool reverseOut;        // +0xca
};
#else
class TextTrans {
public:
	// Starts a transition from `from` to `to` (a null `from` starts at
	// the halfway point). 0x04936c90
	void init(const char* from, const char* to, char fill, bool reverseIn, bool reverseOut);
	void clear();                           // 0x04936d20 everything empty
	void setNull();                         // 0x04936d50 fades what is shown to nothing
	void preSetString();                    // 0x04936e50 restarts from what is shown
	void setString(const char* text);       // 0x04936e80 transition to `text`
	void setStringNow(const char* text);    // 0x04936ed0 no transition
	void setStringIfNew(const char* text);  // 0x04936f20 setString unless already the target
	// Advances by `frames` 60ths of the transition. With `keep` the
	// display is not filled at the halfway point nor cleared when the
	// target is empty. RECON: the parameter names. 0x04936f90
	void update(float frames, bool keep);

	const char* getDisplay() const { return display; } // RECON: inlined accessor

	char from[0x100];    // +0x000 the old text
	char to[0x100];      // +0x100 the new text
	char display[0x100]; // +0x200 what is shown
	float progress;      // +0x300 0..1 (0.5: the fill character everywhere)
	char fill;           // +0x304
	bool halfway;        // +0x305 the display was filled at the halfway point
	// By default the old text goes from the right, the new one comes in
	// from the left; each flag reverses its half.
	bool reverseIn;      // +0x306
	bool reverseOut;     // +0x307
};

NPP_LAYOUT_ASSERT(sizeof(TextTrans) == 0x308, "TextTrans is embedded in the menus");
#endif

// Fades `text` (at most `size` bytes) to spaces, its end first, as `t`
// goes from 1 to 0; terminates text[size - 1]. 0x049374b0
void lerpString(char* text, float t, int size);

// -- the callers' access to the texts, in either version ------------------------------
// The callers were reconstructed for 2018's char buffers. In a 2026 build
// these bridge to the Strings. RECON: the 2026 call sites that use them
// were adapted, not compared with npp.dll one by one (TextTrans itself
// was); npp.dll builds those texts as Strings.
const int kTextTransSize = 0x100; // 2018's buffers

inline const char* textChars(const char* text) { return text; }
#if NPP_2026
inline const char* textChars(const rsblsb::String& text) { return text.c_str(); }
#endif

// A text written as a C string of at most kTextTransSize bytes: in place in
// 2018; in 2026 into a copy (starting as the text) assigned back when this
// goes away (the end of the full expression for a temporary).
class TextTransWriter {
public:
#if NPP_2026
	explicit TextTransWriter(rsblsb::String& text) : target(text)
	{
		rsblsb::String::strncpy(buffer, text.c_str(), kTextTransSize - 1);
	}
	~TextTransWriter() { target = buffer; }
	TextTransWriter(const TextTransWriter&) = delete;
	TextTransWriter& operator=(const TextTransWriter&) = delete;
	operator char*() { return buffer; }

private:
	rsblsb::String& target;
	char buffer[kTextTransSize];
#else
	explicit TextTransWriter(char* text) : target(text) {}
	operator char*() { return target; }

private:
	char* target;
#endif
};
