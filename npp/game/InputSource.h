#pragma once

#include "../NppVersion.h"

#include "SingleInputSource.h"

// The player-button groups mappings are cleared by (InputSource::clear*ForKey).
// RECON: names.
const int NPP_BUTTON_EDITOR_FIRST = NPP_PLAYER_BUTTON_COUNT; // 15..0x64: editor keys
const int NPP_BUTTON_EDITOR_END = NPP_BUTTON_NAV_FIRST;
const int kNavigationButtons = NPP_BUTTON_NAV_LAST - NPP_BUTTON_NAV_FIRST + 1; // 15
const int kInputSources = 8;

// Bits of a player's frame of game input (generateInputFrames).
// RECON: names but jump / left / right.
enum InputFrameBit {
	INPUT_FRAME_JUMP = 1,
	INPUT_FRAME_RIGHT = 2,
	INPUT_FRAME_LEFT = 4,
	INPUT_FRAME_8 = 8, // alt2, or up while NPPCache::upOption is 0
};

// All the game's input: one SingleInputSource per input slot (keyboard
// layout + joystick slot), the player -> input map, and the menus'
// navigation keys (read straight from the keyboard through input 0's
// navigation mappings). "ForMenu" / "ForEditor" read the input of player
// nvars active_input_id. RECON: member names; size from the last member.
class InputSource {
public:
	// Loads keys.vars (game folder, then profile) and the mappings from the
	// svars, repairing missing menu / editor keys. 0x049992d0
	void init();
	// The profile's mapping file's input_ svars. 0x04999420
	void loadMappingsFromFile(const rsblsb::String& path);
	// Every mapping from the svars (input_p<n>_*_key / _joy / _axis, the menu
	// and editor keys), the inputs reset first. 0x04999490
	void refreshMappingsFromSvars();
	// Missing menu page / editor modifier keys: the defaults reloaded (but the
	// preferences / social keys kept), saved. 0x0499d770
	void repairBrokenMappings();
	// One keyboard mapping from its svar, when it exists: keys 1..0x71 map,
	// anything else unmaps (and sets the svar to -1). 0x0499d990
	void refreshKeyboardMapping(SingleInputSource& input, NPPButton_Enum button, const rsblsb::String& svar);
	// Writes the mappings file. 0x0499dd70
	void saveMappingsToFile(const rsblsb::String& path) const;
	void reset();                  // 0x04997120
	void clearForThisFrame();      // 0x04997370
	// The next update() reads the frame, then drops it. 0x049974e0
	void clearForNextFrame();
	void update(const rsblsb::InputData& data); // 0x049a3af0
	// Which kinds of device pressed anything this frame. 0x04999050
	void checkForAnyButton(const rsblsb::InputData& data);
	bool getAnyButtonEventDown() const; // 0x049a3940

	// Null (with an error) for player >= 8.
	const SingleInputSource* getInputForPlayer(unsigned int player) const; // 0x049974f0
	bool isInputActive(unsigned int input) const;        // 0x04997530
	void activateInput(unsigned int input);              // 0x04997560
	void deactivateInput(unsigned int input);            // 0x04997580
	unsigned int getInputIDFromPlayerID(unsigned int player) const;      // 0x049975a0
	void setPlayerIDToInputIDMap(unsigned int player, unsigned int input); // 0x049975d0

	// Player `player`'s input's mapping; for player buttons, also notes
	// whether the navigation button it doubles as now shares its key.
	void setKeyboardMappingForPlayer(NPPButton_Enum button, rsblsb::Keyboard_Enum key, unsigned int player); // 0x04997610
	// Marks the navigation button `button` doubles as as conflicting when
	// another navigation button (of input 0) uses `key`. 0x049976d0
	void checkForNavButtonConflict(NPPButton_Enum button, rsblsb::Keyboard_Enum key);
	void setJoystickMappingForPlayer(NPPButton_Enum button, int joystickButton, unsigned int player); // 0x04997750
	// Unmap `key` from every player's buttons: all, the player buttons, the
	// navigation buttons, the editor keys.
	void clearAnyKeyboardMappingsForKey(rsblsb::Keyboard_Enum key);     // 0x04997790
	void clearIngameKeyboardMappingsForKey(rsblsb::Keyboard_Enum key);  // 0x04997810
	void clearMenuKeyboardMappingsForKey(rsblsb::Keyboard_Enum key);    // 0x04997890
	void clearEditorKeyboardMappingsForKey(rsblsb::Keyboard_Enum key);  // 0x04997910

	// Player `player`'s input (unchecked).
	bool getKeyboardEventDownForPlayer(NPPButton_Enum button, unsigned int player) const;       // 0x04997980
	bool getKeyboardEventUpForPlayer(NPPButton_Enum button, unsigned int player) const;         // 0x049979a0
	bool getKeyboardStateForPlayer(NPPButton_Enum button, unsigned int player) const;           // 0x049979c0
	bool getJoystickButtonEventDownForPlayer(NPPButton_Enum button, unsigned int player) const; // 0x049979e0
	bool getJoystickEventUpForPlayer(NPPButton_Enum button, unsigned int player) const;         // 0x04997a80
	bool getJoystickStateForPlayer(NPPButton_Enum button, unsigned int player) const;           // 0x04997b20
	bool getButtonEventDownForPlayer(NPPButton_Enum button, unsigned int player) const;         // 0x04997bc0
	bool getButtonEventUpForPlayer(NPPButton_Enum button, unsigned int player) const;           // 0x04997c70
	bool getButtonStateForPlayer(NPPButton_Enum button, unsigned int player) const;             // 0x04997d20
	bool getJoystickAxisMoveEventForPlayer(int axis, unsigned int player) const;                // 0x04997dd0
	rsblsb::Vec2 getJoystickAxisForPlayer(int axis, unsigned int player) const;                 // 0x04997e20
	rsblsb::Vec2 getPreviousJoystickAxisForPlayer(int axis, unsigned int player) const;         // 0x04997e90
	bool getJoystickAnalogButtonChangeEventForPlayer(NPPAnalogButton_Enum button, unsigned int player) const; // 0x04997f00
	float getJoystickAnalogButtonForPlayer(NPPAnalogButton_Enum button, unsigned int player) const;           // 0x04997f40
	bool getJoystickHatEventDownForPlayer(int hat, unsigned int player) const;                  // 0x04997f80
	bool getJoystickHatEventUpForPlayer(int hat, unsigned int player) const;                    // 0x04997fd0
	bool getJoystickHatStateForPlayer(int hat, unsigned int player) const;                      // 0x04998020
	LastActiveInput_Enum getLastActiveInputForPlayer(unsigned int player) const;                 // 0x04998070

	// Any of players 0..count-1.
	bool getKeyboardEventDownForNumPlayers(NPPButton_Enum button, unsigned int count) const;       // 0x04998090
	bool getKeyboardEventUpForNumPlayers(NPPButton_Enum button, unsigned int count) const;         // 0x049980d0
	bool getKeyboardStateForNumPlayers(NPPButton_Enum button, unsigned int count) const;           // 0x04998110
	bool getJoystickButtonEventDownForNumPlayers(NPPButton_Enum button, unsigned int count) const; // 0x04998150
	bool getJoystickEventUpForNumPlayers(NPPButton_Enum button, unsigned int count) const;         // 0x049982a0
	bool getJoystickStateForNumPlayers(NPPButton_Enum button, unsigned int count) const;           // 0x04998370
	bool getButtonEventDownForNumPlayers(NPPButton_Enum button, unsigned int count) const;         // 0x04998440
	bool getButtonEventUpForNumPlayers(NPPButton_Enum button, unsigned int count) const;           // 0x04998510
	bool getButtonStateForNumPlayers(NPPButton_Enum button, unsigned int count) const;             // 0x049985e0

	// Any of the 8 players.
	bool getKeyboardEventDownAnyPlayer(NPPButton_Enum button) const;       // 0x049986b0
	bool getKeyboardEventUpAnyPlayer(NPPButton_Enum button) const;         // 0x049986f0
	bool getKeyboardStateAnyPlayer(NPPButton_Enum button) const;           // 0x04998730
	bool getJoystickButtonEventDownAnyPlayer(NPPButton_Enum button) const; // 0x04998770
	bool getJoystickEventUpAnyPlayer(NPPButton_Enum button) const;         // 0x04998840
	bool getJoystickStateAnyPlayer(NPPButton_Enum button) const;           // 0x04998910
	bool getButtonEventDownAnyPlayer(NPPButton_Enum button) const;         // 0x049989e0
	bool getButtonEventUpAnyPlayer(NPPButton_Enum button) const;           // 0x04998ab0
	bool getButtonStateAnyPlayer(NPPButton_Enum button) const;             // 0x04998b80
	bool getJoystickHatEventDownAnyPlayer(int hat) const;                  // 0x04998c50
	bool getJoystickHatEventUpAnyPlayer(int hat) const;                    // 0x04998cc0
	bool getJoystickHatStateAnyPlayer(int hat) const;                      // 0x04998d30

	// The mouse: the first active input's (input 0's when none is).
	rsblsb::Vec2 getLastMousePos() const;          // 0x04998da0
	rsblsb::Vec2 getMousePos() const;              // 0x04998e00
	bool getMouseMovedRecently() const;            // 0x04998e90
	bool getMouseButtonState(int button) const;    // 0x04998ee0
	bool getMouseButtonEventDown(int button) const; // 0x04998f30
	bool getMouseButtonEventUp(int button) const;  // 0x04998f80
	bool getMouseWheelMoved() const;               // 0x04998fd0
	int getMouseWheelVerticalMovement() const;     // 0x04999010

	// The menus: the active player's input, with the navigation keys. A
	// navigation button (or the player button doubling as one) counts its
	// navigation key first; while that key is in conflict only the joystick
	// counts for it.
	bool getNavigationKeyState(NPPButton_Enum button) const;                  // 0x04994be0
	bool getNavigationKeyDown(NPPButton_Enum button) const;                   // 0x04995970
	bool getJoystickStateForMenu(NPPButton_Enum button) const;                // 0x04994c20
	bool getButtonStateForMenu(NPPButton_Enum button) const;                  // 0x04994cf0
	rsblsb::Vec2 getJoystickAxisForMenu(int axis) const;                      // 0x049950d0
	rsblsb::Vec2 getPreviousJoystickAxisForMenu(int axis) const;              // 0x04995760
	bool getJoystickButtonEventDownForMenu(NPPButton_Enum button) const;      // 0x049959c0
	bool getButtonEventDownForMenu(NPPButton_Enum button) const;              // 0x04995a90
	bool getKeyboardEventDownForMenu(NPPButton_Enum button) const;            // 0x049a2f60
	bool getKeyboardEventDownForEditor(NPPButton_Enum button) const;          // 0x049a2ff0
	bool getKeyboardEventUpForMenu(NPPButton_Enum button) const;              // 0x049a3030
	bool getKeyboardStateForMenu(NPPButton_Enum button) const;                // 0x049a3070
	bool getKeyboardStateForEditor(NPPButton_Enum button) const;              // 0x049a3100
	bool getJoystickEventUpForMenu(NPPButton_Enum button) const;              // 0x049a3140
	bool getButtonEventDownForEditor(NPPButton_Enum button) const;            // 0x049a3210
	bool getButtonEventUpForMenu(NPPButton_Enum button) const;                // 0x049a32e0
	bool getJoystickAxisMoveEventForMenu(int axis) const;                     // 0x049a33f0
	bool getJoystickAnalogButtonChangeEventForMenu(NPPAnalogButton_Enum button) const; // 0x049a3470
	float getJoystickAnalogButtonForMenu(NPPAnalogButton_Enum button) const;  // 0x049a34e0
	bool getJoystickHatEventDownForMenu(int hat) const;                       // 0x049a3550
	bool getJoystickHatEventUpForMenu(int hat) const;                         // 0x049a35c0 (reads presses: binary slip)
	bool getJoystickHatStateForMenu(int hat) const;                           // 0x049a3630
	LastActiveInput_Enum getLastActiveInputForMenu() const;                   // 0x049a36a0
	// The active player's editor modifier buttons (left or right) held.
	bool isCtrlDown() const;  // 0x049a3970
	bool isShiftDown() const; // 0x049a39e0
	bool isAltDown() const;   // 0x049a3a50

	// The game's input bits (InputFrameBit) of each playing player, ORed
	// into frames[]. 0x049a36e0
	void generateInputFrames(const bool* playing, unsigned char* frames) const;
	// Input `input`'s button reads as not held / pressed (unchecked). 0x049a3ac0
	void clearButtonEventDown(NPPButton_Enum button, int input);

private:
	const SingleInputSource& forPlayer(unsigned int player) const { return inputs[playerToInput[player]]; }
	// Player nvars active_input_id's input. RECON: inlined (rsblsb's getInt each time).
	const SingleInputSource& forMenu() const;
	// The first active input, or input 0. RECON: inlined in the mouse getters.
	const SingleInputSource& forMouse() const;
	// The navigation button `button` reads, or -1.
	static int navigationSlot(NPPButton_Enum button);

	SingleInputSource inputs[kInputSources];     // +0x0000
	bool inputActive[kInputSources];             // +0x4000
	bool anyKeyDown;                             // +0x4008 (checkForAnyButton)
	bool anyJoystickButtonDown;                  // +0x4009
	bool anyControllerButtonDown;                // +0x400a
	bool anyMouseButtonDown;                     // +0x400b
	int playerToInput[kInputSources];            // +0x400c
	bool navigationConflict[kNavigationButtons]; // +0x402c
	bool navigationDown[kNavigationButtons];     // +0x403b
	bool navigationUp[kNavigationButtons];       // +0x404a
	bool navigationState[kNavigationButtons];    // +0x4059
	bool clearNextFrame;                         // +0x4068

	friend struct InputSourceLayout;
};

// A menu's auto-repeat of the four directions (NPP_BUTTON_UP..RIGHT), from
// the buttons and from a joystick axis (0x40 bytes). The check* functions
// run once a frame (1/60 s steps); is*DownOrRepeat then read it. RECON:
// names but the type's.
struct DirRepeatData {
	float initialDelay;      // +0x00 seconds held before the first button repeat
	float repeatDelay;       // +0x04 then between repeats
	float axisInitialDelay;  // +0x08 the same for the axis
	float axisRepeatDelay;   // +0x0c
	float axisThreshold;     // +0x10 how far the axis must be pushed
	// Set: the keyboard counts only through the navigation keys (with the
	// joystick); clear: the menu getters as they are.
	bool navigationKeysOnly; // +0x14
	bool noAxis;             // +0x15 the axis does not count
	bool buttonRepeat[4];    // +0x16 this frame repeats the direction
	float buttonTime[4];     // +0x1c
	bool axisRepeat[4];      // +0x2c
	float axisTime[4];       // +0x30
};
NPP_LAYOUT_ASSERT(sizeof(DirRepeatData) == 0x40, "DirRepeatData size");

// The delays and threshold from the svars (menu_key_repeat_time / _rate
// for the buttons and the axis, in_joystick_dead_zone), the flags and the
// button timers cleared. RECON: the axis timers are left as they were.
// 0x049949e0
void resetDirRepeatData(DirRepeatData* repeat);
// Advances direction `direction`'s button repeat. 0x04994a80
void checkRepeatButton(const InputSource* input, DirRepeatData* repeat, NPPButton_Enum direction);
// Advances direction `direction`'s repeat on axis `axis` of the active
// player's joystick. 0x04994eb0
void checkRepeatAxisDir(const InputSource* input, int axis, DirRepeatData* repeat, NPPButton_Enum direction);
// The same for the four directions. 0x04995170
void checkRepeatAxes(const InputSource* input, DirRepeatData* repeat, int axis);
// The axis was pushed `direction`-wards this frame, or repeats. 0x049953e0
bool isAxisDownOrRepeat(const InputSource* input, DirRepeatData* repeat, int axis, NPPButton_Enum direction);
// The direction was pressed this frame (buttons, then axis 0), or repeats. 0x04995800
bool isButtonDownOrRepeat(const InputSource* input, DirRepeatData* repeat, NPPButton_Enum direction);

namespace rsblsb {
class File;
}
// The mappings file's lines ("name = ...;\r\n"); the joystick ones only when mapped.
void writeKeyMapping(rsblsb::File& file, const SingleInputSource& input, NPPButton_Enum button, const rsblsb::String& svar); // 0x049a2dc0
void writeJoyButtonMapping(rsblsb::File& file, const SingleInputSource& input, NPPButton_Enum button, const rsblsb::String& svar); // 0x049a2e70
void writeJoyHatMapping(rsblsb::File& file, const SingleInputSource& input, rsblsb::JoystickHatDirection_Enum hat, const rsblsb::String& svar); // 0x049a2ec0
void writeJoyAxisMapping(rsblsb::File& file, const SingleInputSource& input, int axis, const rsblsb::String& svar); // 0x049a2f10
// One joystick button mapping from its svar, when it exists (unused). 0x0499daa0
void refreshJoyButtonMapping(SingleInputSource& input, NPPButton_Enum button, const rsblsb::String& svar);
// The axis a "JoystickAxis_<n>" svar names (its number, the text after the
// 13-character prefix, as asInt reads it; 0 with a warning when the svar is
// not a String); 4 when the svar does not exist. Unused. 0x0499dba0
int refreshJoyAxisMapping(const rsblsb::String& svar);

