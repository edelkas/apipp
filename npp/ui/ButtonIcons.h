#pragma once

// The button prompts' drawing: button shapes as vector capsules and arcs,
// text with button tokens drawn as the input's buttons, and the level
// serials. src/ui/VectorButtons.cpp (the original VectorButtons.cc).
#include "../game/SingleInputSource.h"
#include "../game/Replay.h"
#include "../rsblsb/Font.h"
#include "../rsblsb/InputData.h"
#include "../rsblsb/RenderNode.h"
#include "../rsblsb/String.h"

class InputSource;

// Which button renderVectorButton draws. RECON: the names, from the shapes,
// the controllers' labels translateVectorButton gives them and the text
// tokens getStringDimensionsWithVectorButtons reads ("%X%" and so on).
enum VectorButtonType_Enum {
	VECTOR_BUTTON_DPAD = 0x00,        // four arrow heads (12 capsules)
	VECTOR_BUTTON_UP_DOWN = 0x01,     // "^v": two arrow heads
	VECTOR_BUTTON_LEFT_RIGHT = 0x02,  // "<>": two arrow heads (the move keys)
	VECTOR_BUTTON_LEFT = 0x03,        // "<"; also the Left key
	VECTOR_BUTTON_RIGHT = 0x04,       // ">"; also the Right key
	VECTOR_BUTTON_UP = 0x05,          // the Up key (drawn without indices: invisible)
	VECTOR_BUTTON_DOWN = 0x06,        // the Down key
	VECTOR_BUTTON_CROSS = 0x07,       // "X": a cross in a ring (jump); A on a type-2 pad
	VECTOR_BUTTON_SQUARE = 0x08,      // "[]": a square in a ring; X on a type-2 pad
	VECTOR_BUTTON_CIRCLE = 0x09,      // "O": a circle in a ring; B on a type-2 pad
	VECTOR_BUTTON_TRIANGLE = 0x0a,    // "^": a triangle in a ring; Y on a type-2 pad
	VECTOR_BUTTON_L1 = 0x0b,          // "L1" (LB); text only
	VECTOR_BUTTON_L2 = 0x0c,          // "L2" (LT)
	VECTOR_BUTTON_L3 = 0x0d,          // "L3" (LS)
	VECTOR_BUTTON_R1 = 0x0e,          // "R1" (RB)
	VECTOR_BUTTON_R2 = 0x0f,          // "R2" (RT)
	VECTOR_BUTTON_R3 = 0x10,          // "R3" (RS)
	VECTOR_BUTTON_START = 0x11,       // "ST"
	VECTOR_BUTTON_KEY = 0x12,         // a key cap with its name
	VECTOR_BUTTON_ENTER_KEY = 0x13,   // the Return / NumEnter key's outline
	VECTOR_BUTTON_KEY_PAIR = 0x14,    // two keys' names ("A|D") between arrow heads
	VECTOR_BUTTON_GUIDE = 0x15,       // "TP"; "GUIDE" on a type-2 pad
	VECTOR_BUTTON_SHIFT = 0x16,       // "SHFT"
	VECTOR_BUTTON_CTRL = 0x17,        // "CTRL"
	VECTOR_BUTTON_ALT = 0x18,         // "ALT"
	VECTOR_BUTTON_ROUNDED_BOX = 0x19, // a box with round corners (no token)
	VECTOR_BUTTON_PAD_A = 0x1a,       // an A in a ring
	VECTOR_BUTTON_PAD_X = 0x1b,       // an X in a ring
	VECTOR_BUTTON_PAD_B = 0x1c,       // a B in a ring
	VECTOR_BUTTON_PAD_Y = 0x1d,       // a Y in a ring
	VECTOR_BUTTON_LMB = 0x1e,         // "LMB" (room for 8 arcs, none drawn)
	VECTOR_BUTTON_RMB = 0x1f,         // "RMB"
	VECTOR_BUTTON_TEXT_ONLY = 0x20,   // the tool tips' hints without a shape
	VECTOR_BUTTON_NONE = 0x21,        // no button (renderStringWithIcons: use the tokens)
	VECTOR_BUTTON_COUNT = 0x21,
};

// What getStringDimensionsWithVectorButtons found in a text, for
// renderStringWithIcons: the text's "%"-separated pieces (as text or as a
// translated button and its label) and their widths. 0x2c0 bytes.
// RECON: the names. The binary writes past `pieces` when a text has more
// than 9 of them (kept: the caller's static is followed by other data).
struct VectorTokenInfo {
	struct Piece {
		rsblsb::String text;        // +0x00 the piece, or the button's label
		VectorButtonType_Enum type; // +0x40 VECTOR_BUTTON_NONE for text
		int pad44;                  // +0x44
	};
	int count;      // +0x00 pieces
	int lastButton; // +0x04 the last piece read as a button (-1: none)
	int textChars;  // +0x08 the text pieces' characters
	int pad0c;      // +0x0c
	Piece pieces[9];    // +0x10
	int pieceWidths[9]; // +0x298 the pieces' widths (buttons' truncated)
	int pad2bc;         // +0x2bc
	~VectorTokenInfo(); // 0x04ad7850
};

// A text size's button size (0.3 of it) and key-label font size (0.1 of it,
// or 0.4 above 48).
float getIconSizeFromTextSize(int textSize);    // 0x04ad0100
float getKeyFontSizeFromTextSize(int textSize); // 0x04ad0110
// The shape a key's name is drawn in: arrows for the arrow keys, the enter
// key's outline for Return / NumEnter, else a key cap.
VectorButtonType_Enum vectorButtonForKey(rsblsb::Keyboard_Enum key); // 0x04ad77e0
// A button as the menus' navigation button (NPP_BUTTON_MENU_*): those
// unchanged, the first six game buttons and the page buttons mapped, else
// NPP_BUTTON_COUNT. No callers.
NPPButton_Enum translateToNavigationButton(NPPButton_Enum button); // 0x04995c50

// Turns `type` into the button the input's device shows (and its label):
// on a controller the pad's names, on the keyboard the mapped key's name
// and shape. `player` is a player (0..3) or, RECON, a context code: the
// menus pass negative ones and the editor 4..8, each picking other
// bindings.
void translateVectorButton(VectorButtonType_Enum& type, rsblsb::String& label, const InputSource* input,
	int player); // 0x04ad5d60
// A button's width at text size `size` (its height into `height` when not
// null): the label's, padded, or the shape's.
float getVectorButtonWidth(VectorButtonType_Enum type, int size, const rsblsb::String& label,
	float* height); // 0x04ad0130
// Draws a button centred on `pos` + half its width; returns pos moved past
// it.
rsblsb::Vec2 renderVectorButton(rsblsb::RenderNode* node, rsblsb::Vec2 pos, VectorButtonType_Enum type,
	rsblsb::Colour colour, int size, const rsblsb::String& label); // 0x04ad0410
// The size of `text` with its "%TOKEN%" pieces as buttons (into `info`
// when not null).
rsblsb::Vec2 getStringDimensionsWithVectorButtons(const rsblsb::Font& font, const rsblsb::String& text, int size,
	const InputSource* input, int player, VectorTokenInfo* info); // 0x04ad54f0
// Writes `text` with its button tokens drawn as the input's buttons. With
// `button` (not NPP_BUTTON_COUNT) or `vector` (not VECTOR_BUTTON_NONE)
// every token is drawn as that one instead (`extra` its label). Aligned by
// `options.alignment`; returns where the pen ends.
rsblsb::Vec2 renderStringWithIcons(rsblsb::RenderNode* node, const InputSource* input, rsblsb::Vec2 pos,
	const rsblsb::String& text, rsblsb::Colour colour, int size, const rsblsb::Font& font,
	rsblsb::FontRenderOptions options, int player, NPPButton_Enum button, VectorButtonType_Enum vector,
	const char* extra); // 0x04ad6d20
// A built-in level's long serial ("SI-A-00-00" style) into `out`.
void getLongSerialNumberForLevel(unsigned int id, PlayingLevelType_Enum type, char* out, int size); // 0x04a2d950
