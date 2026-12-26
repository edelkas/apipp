#pragma once

#include "../NppVersion.h"

#include "String.h"

namespace rsblsb {

// The kinds of input a mapping or event names. RECON: names beyond
// INPUT_TYPE_NAMES' strings.
enum InputType_Enum {
	INPUT_TYPE_KEYBOARD = 0,
	INPUT_TYPE_JOYSTICK_BUTTON,
	INPUT_TYPE_JOYSTICK_AXIS,
	INPUT_TYPE_CONTROLLER_BUTTON,
	INPUT_TYPE_CONTROLLER_AXIS,
	INPUT_TYPE_MOUSE_BUTTON,
	INPUT_TYPE_MOUSE_WHEEL,
	INPUT_TYPE_MOUSE_MOVE,
};

// A key (KEY_NAMES order; getNameOfKey / getShortNameOfKey / getKeyFromName).
// RECON: identifiers from the KEY_ names.
enum Keyboard_Enum {
	KEYBOARD_BACKSPACE,        // 0x00 "Backspace"
	KEYBOARD_TAB,              // 0x01 "Tab"
	KEYBOARD_RETURN,           // 0x02 "Return"
	KEYBOARD_PAUSE,            // 0x03 "Pause"
	KEYBOARD_ESCAPE,           // 0x04 "Escape"
	KEYBOARD_F1,               // 0x05 "F1"
	KEYBOARD_F2,               // 0x06 "F2"
	KEYBOARD_F3,               // 0x07 "F3"
	KEYBOARD_F4,               // 0x08 "F4"
	KEYBOARD_F5,               // 0x09 "F5"
	KEYBOARD_F6,               // 0x0a "F6"
	KEYBOARD_F7,               // 0x0b "F7"
	KEYBOARD_F8,               // 0x0c "F8"
	KEYBOARD_F9,               // 0x0d "F9"
	KEYBOARD_F10,              // 0x0e "F10"
	KEYBOARD_F11,              // 0x0f "F11"
	KEYBOARD_F12,              // 0x10 "F12"
	KEYBOARD_F13,              // 0x11 "F13"
	KEYBOARD_F14,              // 0x12 "F14"
	KEYBOARD_F15,              // 0x13 "F15"
	KEYBOARD_DELETE,           // 0x14 "Delete"
	KEYBOARD_NUM0,             // 0x15 "Num0"
	KEYBOARD_NUM1,             // 0x16 "Num1"
	KEYBOARD_NUM2,             // 0x17 "Num2"
	KEYBOARD_NUM3,             // 0x18 "Num3"
	KEYBOARD_NUM4,             // 0x19 "Num4"
	KEYBOARD_NUM5,             // 0x1a "Num5"
	KEYBOARD_NUM6,             // 0x1b "Num6"
	KEYBOARD_NUM7,             // 0x1c "Num7"
	KEYBOARD_NUM8,             // 0x1d "Num8"
	KEYBOARD_NUM9,             // 0x1e "Num9"
	KEYBOARD_NUMLOCK,          // 0x1f "Numlock"
	KEYBOARD_SPACE,            // 0x20 "Space"
	KEYBOARD_NUM_PERIOD,       // 0x21 "NumPeriod"
	KEYBOARD_NUM_DIVIDE,       // 0x22 "NumDivide"
	KEYBOARD_NUM_MULTIPLY,     // 0x23 "NumMultiply"
	KEYBOARD_NUM_MINUS,        // 0x24 "NumMinus"
	KEYBOARD_NUM_PLUS,         // 0x25 "NumPlus"
	KEYBOARD_NUM_EQUALS,       // 0x26 "NumEquals"
	KEYBOARD_QUOTE,            // 0x27 "Quote"
	KEYBOARD_CAPSLOCK,         // 0x28 "Capslock"
	KEYBOARD_SCROLLLOCK,       // 0x29 "Scrolllock"
	KEYBOARD_NUM_ENTER,        // 0x2a "NumEnter"
	KEYBOARD_EQUALS,           // 0x2b "Equals"
	KEYBOARD_COMMA,            // 0x2c "Comma"
	KEYBOARD_MINUS,            // 0x2d "Minus"
	KEYBOARD_PERIOD,           // 0x2e "Period"
	KEYBOARD_SLASH,            // 0x2f "Slash"
	KEYBOARD_0,                // 0x30 "0"
	KEYBOARD_1,                // 0x31 "1"
	KEYBOARD_2,                // 0x32 "2"
	KEYBOARD_3,                // 0x33 "3"
	KEYBOARD_4,                // 0x34 "4"
	KEYBOARD_5,                // 0x35 "5"
	KEYBOARD_6,                // 0x36 "6"
	KEYBOARD_7,                // 0x37 "7"
	KEYBOARD_8,                // 0x38 "8"
	KEYBOARD_9,                // 0x39 "9"
	KEYBOARD_COLON,            // 0x3a "Colon"
	KEYBOARD_SEMI_COLON,       // 0x3b "SemiColon"
	KEYBOARD_AT,               // 0x3c "At"
	KEYBOARD_PAGE_UP,          // 0x3d "PageUp"
	KEYBOARD_PAGE_DOWN,        // 0x3e "PageDown"
	KEYBOARD_HOME,             // 0x3f "Home"
	KEYBOARD_END,              // 0x40 "End"
	KEYBOARD_A,                // 0x41 "A"
	KEYBOARD_B,                // 0x42 "B"
	KEYBOARD_C,                // 0x43 "C"
	KEYBOARD_D,                // 0x44 "D"
	KEYBOARD_E,                // 0x45 "E"
	KEYBOARD_F,                // 0x46 "F"
	KEYBOARD_G,                // 0x47 "G"
	KEYBOARD_H,                // 0x48 "H"
	KEYBOARD_I,                // 0x49 "I"
	KEYBOARD_J,                // 0x4a "J"
	KEYBOARD_K,                // 0x4b "K"
	KEYBOARD_L,                // 0x4c "L"
	KEYBOARD_M,                // 0x4d "M"
	KEYBOARD_N,                // 0x4e "N"
	KEYBOARD_O,                // 0x4f "O"
	KEYBOARD_P,                // 0x50 "P"
	KEYBOARD_Q,                // 0x51 "Q"
	KEYBOARD_R,                // 0x52 "R"
	KEYBOARD_S,                // 0x53 "S"
	KEYBOARD_T,                // 0x54 "T"
	KEYBOARD_U,                // 0x55 "U"
	KEYBOARD_V,                // 0x56 "V"
	KEYBOARD_W,                // 0x57 "W"
	KEYBOARD_X,                // 0x58 "X"
	KEYBOARD_Y,                // 0x59 "Y"
	KEYBOARD_Z,                // 0x5a "Z"
	KEYBOARD_LEFT_BRACKET,     // 0x5b "LeftBracket"
	KEYBOARD_BACKSLASH,        // 0x5c "Backslash"
	KEYBOARD_RIGHT_BRACKET,    // 0x5d "RightBracket"
	KEYBOARD_RIGHT_SHIFT,      // 0x5e "RightShift"
	KEYBOARD_LEFT_SHIFT,       // 0x5f "LeftShift"
	KEYBOARD_BACKQUOTE,        // 0x60 "Backquote"
	KEYBOARD_UP,               // 0x61 "Up"
	KEYBOARD_DOWN,             // 0x62 "Down"
	KEYBOARD_RIGHT,            // 0x63 "Right"
	KEYBOARD_LEFT,             // 0x64 "Left"
	KEYBOARD_INSERT,           // 0x65 "Insert"
	KEYBOARD_RIGHT_CONTROL,    // 0x66 "RightControl"
	KEYBOARD_LEFT_CONTROL,     // 0x67 "LeftControl"
	KEYBOARD_RIGHT_ALT,        // 0x68 "RightAlt"
	KEYBOARD_LEFT_ALT,         // 0x69 "LeftAlt"
	KEYBOARD_WINDOWS,          // 0x6a "Windows"
	KEYBOARD_CONTEXT,          // 0x6b "ContextMenu"
	KEYBOARD_MODE,             // 0x6c "Mode"
	KEYBOARD_HELP,             // 0x6d "Help"
	KEYBOARD_PRINT,            // 0x6e "Print"
	KEYBOARD_SYS_REQ,          // 0x6f "SysReq"
	KEYBOARD_BREAK,            // 0x70 "Break"
	KEYBOARD_UNKNOWN,          // 0x71 "Unknown"
	KEYBOARD_COUNT, // 0x72: no key
};

// A joystick hat's direction (hat mappings are indexed by it). RECON: names
// past the four the code names (the mappings' up / down / left / right).
enum JoystickHatDirection_Enum {
	JOYSTICK_HAT_UP = 0,
	JOYSTICK_HAT_DOWN,
	JOYSTICK_HAT_LEFT,
	JOYSTICK_HAT_RIGHT,
	JOYSTICK_HAT_COUNT = 8,
};

// A mouse wheel direction (getNameOfMouseWheel). RECON: names but the
// MOUSEWHEEL_* of the binary's statics.
enum MouseWheel_Enum {
	MOUSEWHEEL_UP = 0,
	MOUSEWHEEL_DOWN,
	MOUSEWHEEL_UNKNOWN_WHEEL,
};

const int kInputKeys = KEYBOARD_COUNT;
const int kInputJoysticks = 8;
const int kJoystickButtons = 32;
const int kJoystickAxes = 4;           // each a Vec2
const int kJoystickAnalogButtons = 8;
const int kJoystickHats = 8;           // hat directions
const int kControllerButtons = 15;
const int kControllerAxes = 6;         // two sticks (x, y), two triggers
const int kMouseButtons = 32;

// One frame of raw input, filled by the platform layer
// (gamelib/Input/InputData.cc; 0x12ac bytes). Joystick and controller data
// are per joystick slot. RECON: names; regions no reconstructed code reads
// are kept as bytes by offset.
#pragma pack(push, 4)
struct InputData {
	// RECON: the binary's Vec2 zeroes itself, so the implicit constructor
	// (inlined into NPPGame's) zeroes the Vec2 members and nothing else.
	InputData() : joystickAxis{}, mousePosition{} {}

	bool keyState[kInputKeys];          // +0x000 held
	bool keyDown[kInputKeys];           // +0x072 this frame's presses
	bool keyUp[kInputKeys];             // +0x0e4 this frame's releases
	bool keyRepeat[kInputKeys];         // +0x156 this frame's repeats (calculateInputRepeats)
	float keyRepeatTime[kInputKeys];    // +0x1c8 seconds held towards the next repeat
	bool joystickButtonState[kInputJoysticks][kJoystickButtons]; // +0x390
	bool joystickButtonDown[kInputJoysticks][kJoystickButtons];  // +0x490
	bool joystickButtonUp[kInputJoysticks][kJoystickButtons];    // +0x590
	Vec2 joystickAxis[kInputJoysticks][kJoystickAxes];           // +0x690
	bool joystickAxisMoved[kInputJoysticks][kJoystickAxes];      // +0x790
	float analogButtonValue[kInputJoysticks][kJoystickAnalogButtons];  // +0x7b0
	bool analogButtonChanged[kInputJoysticks][kJoystickAnalogButtons]; // +0x8b0
	bool joystickHatDown[kInputJoysticks][kJoystickHats];        // +0x8f0
	bool joystickHatUp[kInputJoysticks][kJoystickHats];          // +0x930
	bool joystickHatState[kInputJoysticks][kJoystickHats];       // +0x970
	bool controllerButtonState[kInputJoysticks][kControllerButtons]; // +0x9b0
	bool controllerButtonDown[kInputJoysticks][kControllerButtons];  // +0xa28
	bool controllerButtonUp[kInputJoysticks][kControllerButtons];    // +0xaa0
	float controllerAxis[kInputJoysticks][kControllerAxes];          // +0xb18
	bool controllerAxisChanged[kInputJoysticks][kControllerAxes];    // +0xbd8
	int isController[kInputJoysticks];  // +0xc08 the slot is a game controller (not a raw joystick)
	bool mouseButtonState[kMouseButtons]; // +0xc28
	bool mouseButtonDown[kMouseButtons];  // +0xc48
	bool mouseButtonUp[kMouseButtons];    // +0xc68
	int mouseWheel;                       // +0xc88 vertical
	int mouseWheelC8c;                    // +0xc8c cleared with the events. RECON: horizontal?
	int mouseX, mouseY;                   // +0xc90
	Vec2 mousePosition;                   // +0xc98 mouseX / mouseY as floats (SystemEventQueue)
	bool mouseMoved;                      // +0xca0
	unsigned char unknownCa1[0xea4 - 0xca1];
	float thresholdsEa4[128];  // +0xea4 0.5 after resetInputData. RECON: what they gate
	float thresholds10a4[128]; // +0x10a4 0.5
	float thresholds12a4[2];   // +0x12a4 0.5
};
#pragma pack(pop)
NPP_LAYOUT_ASSERT(sizeof(InputData) == 0x12ac, "InputData size");

// All clear, the thresholds at 0.5. 0x04b05a70
void resetInputData(InputData* data);
// Clears this frame's events (presses, releases, moves and changes). 0x04b05bf0
void resetInputEvents(InputData* data);
// Advances the held keys' repeat timers by `dt` seconds: a key repeats
// once in_key_initial_repeat_time is reached, then every
// in_key_repeat_rate. 0x04b05b20
void calculateInputRepeats(InputData* data, float dt);
// "Keyboard", "JoystickButton", ... (unchecked). 0x04b05a60
const char* getNameOfInputType(InputType_Enum type);
// Always false in this build. 0x04b05a10
bool isInputStringMouseMove(const String& text);
// A key's name ("Backspace", "A", ...), unchecked. 0x04b05a20
const String& getNameOfKey(Keyboard_Enum key);
// Its short label ("BKSP", "A", ...; 0x72 "???"), unchecked. 0x04b05a40
const String& getShortNameOfKey(Keyboard_Enum key);
// The key named `name` (as getNameOfKey, or with the KEY_ preface), or
// KEYBOARD_COUNT. 0x04b05630
Keyboard_Enum getKeyFromName(const String& name);
// The character a key types (0 for none or out of range), unshifted or
// shifted. 0x04b055f0 / 0x04b05610
int getAsciiCharFromKey(Keyboard_Enum key);
int getAsciiCharFromKeyUpper(Keyboard_Enum key);

// The name helpers below have no callers in libnpp.so.
// "MWHEEL_UP", "MWHEEL_DOWN" or "". 0x04b056b0
const String& getNameOfMouseWheel(MouseWheel_Enum wheel);
// "JOY_<n>" -> n (0-31), else -1; see the quirk in InputData.cpp. 0x04b05810
int getJoystickButtonIDFromName(const String& name);
// "JAXIS_<n>" -> n (asInt), else -1. 0x04b058d0
int getJoystickAxisFromName(const String& name);
// "MBUTTON_..." -> asInt of the text from index 6, else -1. 0x04b05950
int getMouseButtonFromName(const String& name);
// MOUSEWHEEL_UP / _DOWN by name, else MOUSEWHEEL_UNKNOWN_WHEEL. 0x04b059d0
MouseWheel_Enum getMouseWheelFromName(const String& name);

} // namespace rsblsb
