#pragma once

#include "../NppVersion.h"

#include "SharedApi.h"

#include <cstddef>

#include "List.h"
#include "String.h"
#include "SystemTime.h"

namespace rsblsb {
// A text entry being edited: the platform layer (SDLOpSys::beginTextInput,
// updateTextInputState) edits it, Font::writeTextInputState lays it out.
// RECON: names. Offsets are 2018's (x86-64); 2026's from N++.exe (x86).
struct TextInputState {
	String text;               // +0x00
	int maxLength;             // +0x40 characters; -1: no limit
	bool active;               // +0x44 between beginTextInput and endTextInput (keyboard events then do not count as keyboard use)
	// +0x45 2026: an IME composition is in progress (endFrame); left /
	// right and the editor menus' back / select wait for it.
	bool composing;
	// This frame's edit, for the sound EditorMenu plays: 1 a move, 2 a
	// selection or copy, 3 typed, 4 deleted, 5 too long (2018) / replaced
	// a selection (2026), 6 too long (2026), 7 rejected (2026). RECON: the
	// meanings.
	int lastEvent;             // +0x48
	int cursor;                // +0x4c in characters
	int selection;             // +0x50 characters selected from the cursor (negative: before it)
	// The IME's composition (SDL_TEXTEDITING): its text, start and length.
#if NPP_2026
	String composition;        // +0x54 (x86)
#else
	char composition[32];      // +0x54
#endif
	int compositionStart;      // +0x74 / +0x94
	int compositionLength;     // +0x78 / +0x98
	bool dragging;             // +0x7c / +0x9c a mouse selection in progress
#if NPP_2026
	int scroll;                // +0xa0 (x86) the first character shown (RECON: name)
#endif
	// Written by Font::writeTextInputState: each glyph's box, and their bounds.
	List<Vec4> glyphBoxes;     // +0x80 / +0xa4 (minX, minY, maxX, maxY)
	Vec4 bounds;               // +0x98 / +0xb4 the same, of the whole text and its position
#if NPP_2026
	Vec4 caretBox;             // +0xc4 (x86) the IME's candidate window goes under it
	Vec4 selectionBox;         // +0xd4 (x86) the highlight
#endif
};
NPP_LAYOUT_ASSERT(offsetof(TextInputState, cursor) == 0x4c, "TextInputState layout");
NPP_LAYOUT_ASSERT_2018(offsetof(TextInputState, glyphBoxes) == 0x80, "TextInputState layout");
NPP_LAYOUT_ASSERT_2018(offsetof(TextInputState, bounds) == 0x98, "TextInputState layout");

// A display mode's size and its refresh rates, as the platform layer lists
// them (GraphicsMenu reads them). RECON: names; +0x08 and +0x0c are printed
// as "(%d:%d)" after the size, so taken as the aspect ratio. The copy
// assignment is its own function in the binary. 0x04a01100
struct DisplayResolution {
	int width;               // +0x00
	int height;              // +0x04
	int aspectX;             // +0x08
	int aspectY;             // +0x0c
	List<int> refreshRates;  // +0x10
};
NPP_LAYOUT_ASSERT(sizeof(DisplayResolution) == 0x28, "DisplayResolution size");

// A display: its name and modes. RECON: names. +0x40 and +0x44 pick the
// mode GraphicsMenu switches to with the display, counted from the end of
// the lists (count - value); negative: the last ones.
struct Display {
	String name;                          // +0x00
	int desktopResolutionFromEnd;         // +0x40
	int desktopRefreshRateFromEnd;        // +0x44
	List<DisplayResolution> resolutions;  // +0x48
};
NPP_LAYOUT_ASSERT(sizeof(Display) == 0x60, "Display size");

// The platform layer the engine is initialised with (Engine::init,
// 0x04b2fed0): implemented by the executable (N++.bin.x86_64's SDLOpSys),
// not by libnpp.so. Slot names and order from the executable's vtables
// (rsblsb::OpSys 0x007da810, SDLOpSys 0x007da8f0): the pure ones are pure
// in the binary, the rest are the base class's defaults. RECON: return
// types the callers do not use, and parameter names.
class FileSystem;
class SystemEventQueue;
struct UDPPort;

// OpSys::flags: how the platform enters text. RECON: names (EditorMenu::setState).
enum OpSysFlags_Enum {
	OPSYS_TEXT_INPUT = 1,          // beginTextInput / getTextInputState
	OPSYS_ON_SCREEN_KEYBOARD = 2,  // openOSK / getOSKState
};

// An on-screen keyboard request (OpSys::openOSK), as EditorMenu::setState
// fills it. RECON: names; the platform layer reads it.
struct OnScreenKeyboardParams {
	int type;                 // +0x00 0
	const char* title;        // +0x08
	const char* placeholder;  // +0x10
	char* text;               // +0x18 edited in place
	int maxLength;            // +0x20
	bool flag24;              // +0x24 false
	int unknown28;            // +0x28 0
	float x;                  // +0x2c the screen's centre
	float y;                  // +0x30
	int unknown34;            // +0x34 2
	int unknown38;            // +0x38 2
};
NPP_LAYOUT_ASSERT(sizeof(OnScreenKeyboardParams) == 0x40, "the request's stack block");

// The keyboard's progress (OpSys::getOSKState). RECON: names; only the
// status is read: 0 done (the text is in the request's buffer), 2
// cancelled, anything else still open.
struct OnScreenKeyboardState {
	int status;                       // +0x00
	int accepted;                     // +0x04 1: the text was accepted (the grid's search)
	unsigned char unknown08[0x24];    // +0x08
};
NPP_LAYOUT_ASSERT(sizeof(OnScreenKeyboardState) == 0x2c, "EditorMenu's constructor zeroes 0x2c bytes at +0x5688");

class OpSys {
public:
	virtual ~OpSys() = default;
	virtual bool init() = 0;                                  // +0x10 false: the engine gives up
	virtual void startup() = 0;                               // +0x18 after the config is read
	virtual void shutdown() = 0;                              // +0x20
	virtual void endFrame() = 0;                              // +0x28
	virtual void sleep(float seconds) = 0;                    // +0x30 (ThreadBody::sleep)
	virtual void usleep(unsigned int microseconds) = 0;       // +0x38
	// A message box; the engine's errors are localized formats.
	virtual void openDialogBox(const char* format, ...) = 0;  // +0x40
	virtual void openDialogBoxWithErrorCode(int code) = 0;    // +0x48
	// Adds this frame's input to `events`; false: quit.
	virtual bool pollEvents(SystemEventQueue& events) = 0;    // +0x50
	virtual void setMouseCursorVisibility(bool visible) = 0;  // +0x58
	virtual void setWindowCaption(const String& caption, const String& iconCaption) = 0; // +0x60
	virtual void setWindowIcon(const String& file) = 0;       // +0x68
	// Timer's clock: the factor that makes getTimerTime seconds, and the time.
	virtual double getTimerFactor() const = 0;                // +0x70
	virtual double getTimerTime() const = 0;                  // +0x78
	virtual void getSystemTime(SystemTime& time) const = 0;   // +0x80
	virtual void* getWindowHandle() { return nullptr; }       // +0x88
	virtual bool openOSK(OnScreenKeyboardParams*, OnScreenKeyboardState*) { return false; } // +0x90
	virtual void getOSKState(OnScreenKeyboardState*) {}        // +0x98
	virtual void beginTextInput(const char* /*text*/, int /*maxLength*/) {} // +0xa0
	virtual void endTextInput() {}                             // +0xa8
	// The text entry in progress, or null (callers read the byte at +0x44).
	virtual TextInputState* getTextInputState() { return nullptr; } // +0xb0
	virtual bool createUDPPort(IPAddress address, int port, UDPPort* out) = 0; // +0xb8
	virtual void freeUDPPort(UDPPort* port) = 0;              // +0xc0
	virtual int sendUDPPacket(UDPPort& port, IPAddress address, int remotePort, const void* data, int size) = 0; // +0xc8

	FileSystem* fileSystem = nullptr; // +0x08 Engine::init sets it before init()
	unsigned char flags = 0;          // +0x10 / x86 +0x08 OpSysFlags_Enum bits: how text is entered
	// (2018's unknown11[7] was the LP64 alignment before the list; on x86 the
	// list follows at +0x0c: npp.dll's GraphicsMenu::updateSettingsIndices,
	// 0x10497470, reads its data at +0x0c and count at +0x10.)
	List<Display> displays;           // +0x18 / x86 +0x0c the platform fills it (GraphicsMenu's choices)
};
NPP_LAYOUT_ASSERT(offsetof(OpSys, displays) == 0x18, "OpSys layout");
NPP_LAYOUT_ASSERT_X86(offsetof(OpSys, flags) == 0x08 && offsetof(OpSys, displays) == 0x0c, "OpSys x86 layout");
NPP_LAYOUT_ASSERT_X86(sizeof(Display) == 0x58, "Display x86 size");

namespace shared {
extern RSBLSB_SHARED_API OpSys* global_opsys; // _ZN6rsblsb6shared12global_opsysE
} // namespace shared
} // namespace rsblsb
