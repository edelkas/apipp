#pragma once

// The options screen's options (OptionsMenu, setOptionStringAndX,
// NPPCache's option values and optionUnlocked[]). RECON: names, after the
// options' label keys (OPTIONS_*); values from the switches.
enum NPPOption_Enum {
	NPP_OPTION_MUSIC_VOLUME = 0x00,              // NPPCache +0x18, 0..9
	NPP_OPTION_BGM_TYPE = 0x01,                  // +0x1c shuffle / in order
	NPP_OPTION_ACC = 0x02,                       // +0x98 off / on
	NPP_OPTION_SOUND_VOLUME = 0x03,              // +0x20, 0..9
	NPP_OPTION_BLOOD = 0x04,                     // +0x24 regular / golden / off
	NPP_OPTION_COLOURBLIND = 0x05,               // +0x28 off / red-green / blue-yellow / monochromatism
	NPP_OPTION_SHOW_TIMER_BAR_IN_REPLAY = 0x06,  // +0x38 no / yes
	NPP_OPTION_RETRY_FLOW = 0x07,                // +0x3c classic / plus plus
	NPP_OPTION_EXPLOSIONS = 0x08,                // +0x40 subdued / regular / outlandish
	NPP_OPTION_VECTOR_SILHOUETTE = 0x09,         // +0x44 off / on
	NPP_OPTION_SERIAL_NUMBERS = 0x0a,            // +0x48 off / on
	NPP_OPTION_SHOW_REPLAY_INPUTS = 0x0b,        // +0x4c off / on
	NPP_OPTION_CAS = 0x0c,                       // +0x50 off / on
	NPP_OPTION_NUMBERWANG = 0x0d,                // +0x54 NUMBERWANG_VALUES_STRS
	NPP_OPTION_EP_RESET = 0x0e,                  // +0x58 off / on
	NPP_OPTION_EDITOR_SHOW_HELP = 0x0f,          // +0x5c no / yes
	NPP_OPTION_EDITOR_REVERSE_SWAP = 0x10,       // +0x60 no / yes
	NPP_OPTION_EDITOR_MODAL_PICKUP_ENTITY = 0x11, // +0x64 modal / toggle
	NPP_OPTION_EDITOR_MODAL_MODIFY_ENTITIES = 0x12, // +0x68 modal / toggle
	NPP_OPTION_EDITOR_MODAL_FINE_GRID = 0x13,    // +0x6c modal / toggle
	NPP_OPTION_TIMERBAR_SIZE = 0x14,             // +0x70 TIMERBAR_SIZE_STRS (unlocked one by one)
	NPP_OPTION_ANARCHY = 0x15,                   // +0x74 off / on
	NPP_OPTION_MYSTERIOUSNESS = 0x16,            // +0x78 low / high
	NPP_OPTION_IS_IT_ART = 0x17,                 // +0x80 yes / maybe / no
	NPP_OPTION_GAMIFICATION = 0x18,              // +0x84 off / on
	NPP_OPTION_TRIGGER_FINGER = 0x19,            // +0x8c on / off
	NPP_OPTION_IN_PLAIN_SIGHT = 0x1a,            // +0x90 on / off / invisible
	NPP_OPTION_ENLIGHTENMENT = 0x1b,             // +0x94 on / off
	NPP_OPTION_RETRY_DELAY = 0x1c,               // +0x9c short / long
	NPP_OPTION_TRIGGER_DEADZONE = 0x1d,          // +0xa0, 1..9
	NPP_OPTION_CONTROLS = 0x1e,                  // opens the controls screen
	NPP_OPTION_GRAPHICS = 0x1f,                  // opens the graphics screen
	NPP_OPTION_SUBMIT_LEVEL_SCORES = 0x20,       // +0xa4 off / on
	NPP_OPTION_UNKNOWN_21 = 0x21,                // no case anywhere
	NPP_OPTION_SCREEN_SCALE = 0x22,              // +0xa8, 1..10 (not listed by the options screen)
	NPP_OPTION_COUNT = 0x23,
};

