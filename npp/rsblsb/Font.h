#pragma once

#include "../NppVersion.h"

// rsblsb's bitmap fonts: one Font per font resource, one FontData per point
// size, each read whole from a .fnt file (Fonts/<name>.fnt, docs/fonts.md).
// Layouts from libnpp.so's accessors (Font.cpp cites the addresses).
// RECON: field and enum names unless noted.
#include <cstddef>
#include <cstring>

#include "HashIndex.h"
#include "OpSys.h"
#include "RenderNode.h"
#include "Renderer.h"
#include "String.h"
#include "VertexFormats.h"

namespace rsblsb {

// How getFontData picks a size that is not loaded. The const and non-const
// versions differ (Font.cpp).
enum FontTextureLookup_Enum {
	FONT_TEXTURE_LOOKUP_SMALLER = 0, // the next smaller size
	FONT_TEXTURE_LOOKUP_CLOSEST = 1, // the nearest size
	FONT_TEXTURE_LOOKUP_LARGER = 2,  // the next larger size
	FONT_TEXTURE_LOOKUP_EXACT = 3,   // only the size asked for (ResourceManager's)
};

// Horizontal placement of the text against its position.
enum FontAlignment_Enum {
	FONT_ALIGN_LEFT = 0,
	FONT_ALIGN_RIGHT = 1,  // the position is the text's right edge
	FONT_ALIGN_CENTRE = 2, // the position is the text's middle
};

// FontRenderOptions::flags.
enum FontRenderFlags_Enum {
	FONT_RENDER_WRITE_INDICES = 1, // write two triangles' indices per glyph
	FONT_RENDER_GROW_UPWARDS = 2,  // move multi-line text up by its extra lines
};

// How text is laid out; passed by value (0x24 bytes).
struct FontRenderOptions {
	int alignment;        // +0x00 FontAlignment_Enum
	int unknown04;        // +0x04 RECON: not read by Font
	float letterSpacing;  // +0x08 subtracted from every advance, added to tabs
	float lineSpacing;    // +0x0c added to the line height
	int unknown10;        // +0x10 RECON: not read by Font
	int wrapWidth;        // +0x14 -1: no wrapping; > 0: wrap words past it
	int maxHeight;        // +0x18 > 0: glyphs this far below the start are not drawn
	FontTextureLookup_Enum lookup; // +0x1c
	unsigned int flags;   // +0x20 FontRenderFlags_Enum
};
NPP_LAYOUT_ASSERT(sizeof(FontRenderOptions) == 0x24, "FontRenderOptions size");

// The header's presets (a copy in every file that includes it, e.g.
// 0x04a69ce8 in Font.cpp's): left aligned, no wrapping or height limit,
// lookup SMALLER.
static const FontRenderOptions DEFAULT_FONT_RENDER_OPTIONS = {
	FONT_ALIGN_LEFT, 0, 0.0f, 0.0f, 0, -1, -1, FONT_TEXTURE_LOOKUP_SMALLER, 0};
static const FontRenderOptions DEFAULT_FONT_RENDER_OPTIONS_CENTRE = {
	FONT_ALIGN_CENTRE, 0, 0.0f, 0.0f, 0, -1, -1, FONT_TEXTURE_LOOKUP_SMALLER, 0};
static const FontRenderOptions DEFAULT_FONT_RENDER_OPTIONS_SET_INDICES = {
	FONT_ALIGN_LEFT, 0, 0.0f, 0.0f, 0, -1, -1, FONT_TEXTURE_LOOKUP_SMALLER, FONT_RENDER_WRITE_INDICES};
static const FontRenderOptions DEFAULT_FONT_RENDER_OPTIONS_SET_INDICES_RIGHT = {
	FONT_ALIGN_RIGHT, 0, 0.0f, 0.0f, 0, -1, -1, FONT_TEXTURE_LOOKUP_SMALLER, FONT_RENDER_WRITE_INDICES};
static const FontRenderOptions DEFAULT_FONT_RENDER_OPTIONS_SET_INDICES_CENTRE = {
	FONT_ALIGN_CENTRE, 0, 0.0f, 0.0f, 0, -1, -1, FONT_TEXTURE_LOOKUP_SMALLER, FONT_RENDER_WRITE_INDICES};

// A .fnt file's first 0x40 bytes, kept as read. The loader reads the tables
// in order and uses only the counts and the fields marked used. The offsets
// are the writer's (observed values; the last two are off: each adds the
// header size to a size instead of to the previous offset).
struct FontHeader {
	unsigned int version;        // +0x00 1 (segoeui24.fnt is an older layout)
	unsigned int headerBytes;    // +0x04 0x40
	unsigned int charMapBytes;   // +0x08 numGlyphs * 8
	unsigned int glyphsOffset;   // +0x0c 0x40 + charMapBytes
	unsigned int glyphBytes;     // +0x10 numGlyphs * 0x24
	unsigned int kerningsOffset; // +0x14 0x40 + glyphBytes
	unsigned int kerningBytes;   // +0x18 numKernings * 0xc; used: kerning is on when nonzero
	unsigned int pixelsOffset;   // +0x1c kerningsOffset + kerningBytes
	unsigned int pixelBytes;     // +0x20 width * height * 4 (RGBA)
	unsigned int textureWidth;   // +0x24 used (texture coordinates)
	unsigned int textureHeight;  // +0x28 used
	unsigned int textureStride;  // +0x2c the width again in every shipped file
	int lineHeight;              // +0x30 used; the point size in every shipped file
	unsigned int unknown34;      // +0x34 2 in every shipped file
	int numGlyphs;               // +0x38 used
	int numKernings;             // +0x3c used
};
NPP_LAYOUT_ASSERT(sizeof(FontHeader) == 0x40, "FontHeader size");

// One character's box in the texture and its metrics (0x24 bytes in the
// file and in memory). 2026 (npp.dll / N++.exe Font::load 0x0042f5e0):
// 0x28 bytes, with the texture channel(s) holding the glyph after the
// offsets (files of version 2 store it; older ones get all four).
struct Glyph {
	int advance;          // +0x00 pen advance
	int xOffset;          // +0x04 box left from the pen
	int yOffset;          // +0x08 box top above the pen
#if NPP_2026
	unsigned char channel[4]; // +0x0c RGBA mask (0xff = the glyph is in that channel)
#endif
	int unknown0c;        // +0x0c (2026 +0x10) 0 in every shipped file
	unsigned int code;    // +0x10 the code point (UTF-8 decoded)
	unsigned int texY;    // +0x14 box top in the texture, pixels
	unsigned int texX;    // +0x18 box left in the texture
	unsigned int width;   // +0x1c box size
	unsigned int height;  // +0x20
};
NPP_LAYOUT_ASSERT(sizeof(Glyph) == (NPP_2026 ? 0x28 : 0x24), "Glyph size");

// A glyph quad's vertex. 2026: with a colour, the glyph's channel mask
// (the 2026 font shaders take alpha = dot(texel, colour)).
#if NPP_2026
using FontVertex = Position2TexCoordColour;
#else
using FontVertex = Position2TexCoord;
#endif

// The all-zero glyph lookups answer for a missing code (0x04a69d0c).
static const Glyph INVALID_GLYPH = {};

// A pen adjustment between two characters (0xc bytes).
struct Kerning {
	unsigned int first;
	unsigned int second;
	int amount;
};
NPP_LAYOUT_ASSERT(sizeof(Kerning) == 0xc, "Kerning size");

// One loaded point size (0xc8 bytes).
struct FontData {
	FontHeader header;         // +0x00
	unsigned int size;         // +0x40 the point size it was loaded as
	bool unknown44;            // +0x44 RECON: only resetData touches it (false)
	HashIndex glyphHash;       // +0x48 code -> glyph index
	TextureLookup texture;     // +0x70 the renderer's texture (set when uploaded)
	Glyph* glyphs;             // +0x80 numGlyphs
	Kerning* kernings;         // +0x88 numKernings
	HashIndex kerningHash;     // +0x90 first + second -> kerning index
	char* fileData;            // +0xb8 the whole file
	const unsigned char* pixels; // +0xc0 into fileData, after the kernings
};
NPP_LAYOUT_ASSERT(offsetof(FontData, glyphHash) == 0x48, "FontData layout");
NPP_LAYOUT_ASSERT(offsetof(FontData, texture) == 0x70, "FontData layout");
NPP_LAYOUT_ASSERT(offsetof(FontData, kerningHash) == 0x90, "FontData layout");
NPP_LAYOUT_ASSERT(offsetof(FontData, pixels) == 0xc0, "FontData layout");
NPP_LAYOUT_ASSERT(sizeof(FontData) == 0xc8, "FontData size");

// The code point's glyph, or INVALID_GLYPH. 0x04afdb60
Glyph getGlyph(unsigned int code, const FontData* data);
#if NPP_2026
// The code point's glyph index, or -1. Out of line in 2026 (npp.dll
// 0x105417d0; inlined in 2018's getGlyph). RECON: name.
int findGlyphIndex(unsigned int code, const FontData* data);
#endif
// One character's advance: wraps the pen first when wrapping is on and the
// word starting at `index` would not fit, else applies the kerning against
// `previous`. Adds the advance to `lineWidth` (or sets it on a wrap) and
// returns it. Inline in the binary's header (a weak 0x04afe010).
float movePen(Vec2& pen, float& lineWidth, Vec2 start, Glyph glyph, int index, const String& text,
	unsigned int code, unsigned int previous, const FontData* data, FontRenderOptions options);

class Font {
public:
	Font();  // 0x04afa6f0
	~Font(); // 0x04afa750
	// Room for `numSizes` sizes (the slots are not freed first). 0x04afa860
	void init(unsigned int numSizes);
	// Loads Fonts/<file> into the first free slot as size `size`. 0x04afa8b0
	bool load(const String& file, unsigned int size);
	// Empty in this build. 0x04afadf0
	void freeLoadMemory(unsigned int size);
	// The data for `size` (exact first, then by `lookup`), and its size in
	// `foundSize` (-1 when none). 0x04afae00 / 0x04afb330
	const FontData* getFontData(unsigned int size, unsigned int* foundSize, FontTextureLookup_Enum lookup) const;
	FontData* getFontData(unsigned int size, unsigned int* foundSize, FontTextureLookup_Enum lookup);
	// Clears a loaded size's header and tables (the buffers stay). No callers.
	// 0x04afdeb0
	void resetData(unsigned int size);

	// Text width and height in pixels. 0x04afdaf0
	void getStringDimensions(const String& text, int size, int& width, int& height, FontRenderOptions options) const;
	// 0x04afdbf0 (static in effect: `this` is not used)
	void getStringDimensions(const FontData* data, const String& text, int& width, int& height,
		FontRenderOptions options) const;
	// Appends four Position2TexCoord vertices per drawn glyph to `info` (and
	// indices when FONT_RENDER_WRITE_INDICES); returns where the pen ends.
	// `texture` and `foundSize` get the size used. 0x04afbaa0
	Vec2 writeTextNoRender(VertexInfo<FontVertex>* info, const String& text, unsigned int size, Vec2 position,
		TextureLookup& texture, unsigned int* foundSize, FontRenderOptions options) const;
	// Draws `text` with `shader` in `colour`: reserves room in the graphics
	// body's caches (4 vertices and 6 indices a character), lays it out with
	// indices, then binds the shader, colour and texture and draws (nothing
	// is bound for size 0). Returns where the pen ends. 0x04afb700
	Vec2 writeText(RenderNode* node, unsigned int shader, const String& text, unsigned int size, Vec2 position,
		Colour colour, unsigned int* foundSize, FontRenderOptions options) const;
	// The same into the caller's `info` (its flags as given), drawing only
	// the indices this call adds. 0x04afb950
	Vec2 writeText(RenderNode* node, VertexInfo<FontVertex>* info, unsigned int shader, const String& text,
		unsigned int size, Vec2 position, Colour colour, unsigned int* foundSize, FontRenderOptions options) const;
	// A text entry: the text before, in and after the selection (the
	// selection in `selectedColour` on a quad of `colour`, the rest in
	// `colour`), then a "|" caret at the cursor. Also fills the state's glyph
	// boxes and bounds (for clicks). Returns the furthest pen end. 0x04afc800
#if NPP_2026
	// 2026 (npp.dll 0x10543040): maxChars > 0 shows a window of that many
	// characters following the cursor (the editor's fields: 40 and 32; the
	// grid's search: -1, all).
	Vec2 writeTextInputState(RenderNode* node, unsigned int shader, TextInputState* state, unsigned int size,
		Vec2 position, Colour selectedColour, Colour colour, FontRenderOptions options, int maxChars) const;
#else
	Vec2 writeTextInputState(RenderNode* node, unsigned int shader, TextInputState* state, unsigned int size,
		Vec2 position, Colour selectedColour, Colour colour, FontRenderOptions options) const;
#endif

	bool loaded;            // +0x00 the last load's result
	FontData** sizes;       // +0x08 numSizes slots
	HashIndex sizeHash;     // +0x10 point size -> slot
	String name;            // +0x38 2018: not set by Font; 2026: the last file load asked for
	unsigned int numSizes;  // +0x78
};
NPP_LAYOUT_ASSERT(offsetof(Font, sizeHash) == 0x10, "Font layout");
NPP_LAYOUT_ASSERT(offsetof(Font, numSizes) == 0x78, "Font layout");
NPP_LAYOUT_ASSERT(sizeof(Font) == 0x80, "Font size");

// The glyphs a C string reserves room for. 2018 counted bytes, so
// multi-byte characters reserved extra room; 2026 counts UTF-8 characters
// when the text is valid UTF-8 (npp.dll's copies, e.g. 0x10459440 and the
// reservation 0x104c7f40). RECON: name.
inline unsigned int textGlyphCount(const char* text)
{
#if NPP_2026
	if (isValidUtf8(text)) {
		return static_cast<unsigned int>(utf8Length(text));
	}
#endif
	return static_cast<unsigned int>(std::strlen(text));
}

// Draws `text` into a fresh reservation of 4 vertices and 6 indices a
// character in the graphics body's caches. Inline in the header (weak
// copies in the menus' files, e.g. 0x04933a20 / 0x04a94420). The C-string
// version counts as textGlyphCount, the String one bytes.
inline void allocDynamicVertsAndWriteString(RenderNode* node, const Font& font, unsigned int shader, const char* text,
	unsigned int size, Vec2 position, Colour colour, FontRenderOptions options)
{
	const unsigned int length = textGlyphCount(text);
	VertexInfo<FontVertex> info;
	shared::global_graphics_body->allocDynamicVerts(info, length * 4, length * 6);
	font.writeText(node, &info, shader, String(text), size, position, colour, nullptr, options);
}
inline void allocDynamicVertsAndWriteString(RenderNode* node, const Font& font, unsigned int shader,
	const String& text, unsigned int size, Vec2 position, Colour colour, FontRenderOptions options)
{
	const unsigned int length = static_cast<unsigned int>(text.getLength());
	VertexInfo<FontVertex> info;
	shared::global_graphics_body->allocDynamicVerts(info, length * 4, length * 6);
	font.writeText(node, &info, shader, text, size, position, colour, nullptr, options);
}
} // namespace rsblsb
