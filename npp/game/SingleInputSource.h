#pragma once

#include "../rsblsb/InputData.h"

// A game button. The first 15 are a player's buttons (ButtonSvarNames: the
// input_p<n>_<name>_key / _joy svars), then the editor's keys (input_ed_*)
// and the menus' navigation buttons (input_menu_*), which keyboard
// mappings of input 0 hold. RECON: identifiers from the svar names.
enum NPPButton_Enum {
	NPP_BUTTON_UP = 0,                              // 0x00 input_p1_up_key
	NPP_BUTTON_DOWN = 1,                            // 0x01 input_p1_down_key
	NPP_BUTTON_LEFT = 2,                            // 0x02 input_p1_left_key
	NPP_BUTTON_RIGHT = 3,                           // 0x03 input_p1_right_key
	NPP_BUTTON_JUMP = 4,                            // 0x04 input_p1_jump_key
	NPP_BUTTON_BACK = 5,                            // 0x05 input_p1_back_key
	NPP_BUTTON_ALT = 6,                             // 0x06 input_p1_alt_key
	NPP_BUTTON_ALT2 = 7,                            // 0x07 input_p1_alt2_key
	NPP_BUTTON_START = 8,                           // 0x08 input_p1_start_key
	NPP_BUTTON_SELECT = 9,                          // 0x09 input_p1_select_key
	NPP_BUTTON_GUIDE = 10,                          // 0x0a input_ed_test_level
	NPP_BUTTON_NEXT_PAGE = 11,                      // 0x0b input_p1_next_page_key
	NPP_BUTTON_PREV_PAGE = 12,                      // 0x0c input_p1_prev_page_key
	NPP_BUTTON_RIGHTSTICK = 13,                     // 0x0d
	NPP_BUTTON_LEFTSTICK = 14,                      // 0x0e
	NPP_BUTTON_ED_OPEN_TILE_MENU = 15,              // 0x0f input_ed_open_tile_menu
	NPP_BUTTON_ED_OPEN_ENTITY_MENU = 16,            // 0x10 input_ed_open_entity_menu
	NPP_BUTTON_ED_CYCLE_TILE_GRID = 17,             // 0x11 input_ed_cycle_tile_grid
	NPP_BUTTON_ED_TOGGLE_SNAP_GRID = 18,            // 0x12 input_ed_toggle_snap_grid
	NPP_BUTTON_ED_CYCLE_SNAP_SIZE = 19,             // 0x13 input_ed_cycle_snap_size
	NPP_BUTTON_ED_TEMP_CHANGE_SNAP_SIZE = 20,       // 0x14 input_ed_temp_change_snap_size
	NPP_BUTTON_ED_TEMP_SHIFT_TILES = 21,            // 0x15 input_ed_temp_shift_tiles
	NPP_BUTTON_ED_MENU_SAVE = 22,                   // 0x16 input_ed_menu_save
	NPP_BUTTON_ED_MENU_PUBLISH = 23,                // 0x17 input_ed_menu_publish
	NPP_BUTTON_ED_MENU_QUIT = 24,                   // 0x18 input_ed_menu_quit
	NPP_BUTTON_ED_TOG_SEL_OBJS_BORDER = 25,         // 0x19 input_ed_tog_sel_objs_border
	NPP_BUTTON_ED_EDIT_OBJECTS = 26,                // 0x1a input_ed_edit_objects
	NPP_BUTTON_ED_SEL_TILE_GROUP_1 = 27,            // 0x1b input_ed_sel_tile_group_1
	NPP_BUTTON_ED_SEL_TILE_GROUP_2 = 28,            // 0x1c input_ed_sel_tile_group_2
	NPP_BUTTON_ED_SEL_TILE_GROUP_3 = 29,            // 0x1d input_ed_sel_tile_group_3
	NPP_BUTTON_ED_SEL_TILE_GROUP_4 = 30,            // 0x1e input_ed_sel_tile_group_4
	NPP_BUTTON_ED_SEL_TILE_GROUP_5 = 31,            // 0x1f input_ed_sel_tile_group_5
	NPP_BUTTON_ED_SEL_TILE_GROUP_6 = 32,            // 0x20 input_ed_sel_tile_group_6
	NPP_BUTTON_ED_SEL_TILE_GROUP_7 = 33,            // 0x21 input_ed_sel_tile_group_7
	NPP_BUTTON_ED_SEL_TILE_GROUP_8 = 34,            // 0x22 input_ed_sel_tile_group_8
	NPP_BUTTON_ED_SEL_PLAYER_OBJ = 35,              // 0x23 input_ed_sel_player_obj
	NPP_BUTTON_ED_SEL_GOLD_OBJ = 36,                // 0x24 input_ed_sel_gold_obj
	NPP_BUTTON_ED_SEL_BBLOCK_OBJ = 37,              // 0x25 input_ed_sel_bblock_obj
	NPP_BUTTON_ED_SEL_LPAD_OBJ = 38,                // 0x26 input_ed_sel_lpad_obj
	NPP_BUTTON_ED_SEL_TURRET_OBJ = 39,              // 0x27 input_ed_sel_turret_obj
	NPP_BUTTON_ED_SEL_ROCKET_OBJ = 40,              // 0x28 input_ed_sel_rocket_obj
	NPP_BUTTON_ED_SEL_DOOR_REG_OBJ = 41,            // 0x29 input_ed_sel_door_reg_obj
	NPP_BUTTON_ED_SEL_DOOR_LOCK_OBJ = 42,           // 0x2a input_ed_sel_door_lock_obj
	NPP_BUTTON_ED_SEL_DOOR_TRAP_OBJ = 43,           // 0x2b input_ed_sel_door_trap_obj
	NPP_BUTTON_ED_SEL_OW_PLAT_OBJ = 44,             // 0x2c input_ed_sel_ow_plat_obj
	NPP_BUTTON_ED_SEL_EXIT_DOOR_OBJ = 45,           // 0x2d input_ed_sel_exit_door_obj
	NPP_BUTTON_ED_SEL_DRONE_ZAP_OBJ = 46,           // 0x2e input_ed_sel_drone_zap_obj
	NPP_BUTTON_ED_SEL_DRONE_CHASER_OBJ = 47,        // 0x2f input_ed_sel_drone_chaser_obj
	NPP_BUTTON_ED_SEL_DRONE_LASER_OBJ = 48,         // 0x30 input_ed_sel_drone_laser_obj
	NPP_BUTTON_ED_SEL_DRONE_CGUN_OBJ = 49,          // 0x31 input_ed_sel_drone_cgun_obj
	NPP_BUTTON_ED_SEL_FLOOR_GUARD_OBJ = 50,         // 0x32 input_ed_sel_floor_guard_obj
	NPP_BUTTON_ED_SEL_MINE_OBJ = 51,                // 0x33 input_ed_sel_mine_obj
	NPP_BUTTON_ED_SEL_THWOMP_OBJ = 52,              // 0x34 input_ed_sel_thwomp_obj
	NPP_BUTTON_ED_SEL_TOGGLE_MINE_OBJ = 53,         // 0x35 input_ed_sel_toggle_mine_obj
	NPP_BUTTON_ED_SEL_EVIL_NINJA_OBJ = 54,          // 0x36 input_ed_sel_evil_ninja_obj
	NPP_BUTTON_ED_SEL_LTURRET_OBJ = 55,             // 0x37 input_ed_sel_lturret_obj
	NPP_BUTTON_ED_SEL_BOOST_PAD_OBJ = 56,           // 0x38 input_ed_sel_boost_pad_obj
	NPP_BUTTON_ED_SEL_BAT_OBJ = 57,                 // 0x39 input_ed_sel_bat_obj
	NPP_BUTTON_ED_SEL_MICRO_DRONE_OBJ = 58,         // 0x3a input_ed_sel_micro_drone_obj
	NPP_BUTTON_ED_SEL_EYE_BAT_OBJ = 59,             // 0x3b input_ed_sel_eye_bat_obj
	NPP_BUTTON_ED_SEL_SHOVE_THWOMP_OBJ = 60,        // 0x3c input_ed_sel_shove_thwomp_obj
	NPP_BUTTON_ED_SEL_NPP_TEST_8_OBJ = 61,          // 0x3d input_ed_sel_npp_test_8_obj
	NPP_BUTTON_ED_SEL_NPP_TEST_9_OBJ = 62,          // 0x3e input_ed_sel_npp_test_9_obj
	NPP_BUTTON_ED_SWAP_PLACING_ENTITY = 63,         // 0x3f input_ed_swap_placing_entity
	NPP_BUTTON_ED_DELETE_ENTITY = 64,               // 0x40 input_ed_delete_entity
	NPP_BUTTON_ED_PAINT_TILE0 = 65,                 // 0x41 input_ed_paint_tile0
	NPP_BUTTON_ED_PAINT_TILE1 = 66,                 // 0x42 input_ed_paint_tile1
	NPP_BUTTON_ED_PAINT_TILE2 = 67,                 // 0x43 input_ed_paint_tile2
	NPP_BUTTON_ED_PAINT_TILE3 = 68,                 // 0x44 input_ed_paint_tile3
	NPP_BUTTON_ED_PAINT_TILE4 = 69,                 // 0x45 input_ed_paint_tile4
	NPP_BUTTON_ED_PAINT_TILE5 = 70,                 // 0x46 input_ed_paint_tile5
	NPP_BUTTON_ED_PTILE_DIR_UP = 71,                // 0x47 input_ed_ptile_dir_up
	NPP_BUTTON_ED_PTILE_DIR_DOWN = 72,              // 0x48 input_ed_ptile_dir_down
	NPP_BUTTON_ED_PTILE_DIR_LEFT = 73,              // 0x49 input_ed_ptile_dir_left
	NPP_BUTTON_ED_PTILE_DIR_RIGHT = 74,             // 0x4a input_ed_ptile_dir_right
	NPP_BUTTON_ED_PTILE_DIR_LEFT_UP = 75,           // 0x4b input_ed_ptile_dir_left_up
	NPP_BUTTON_ED_PTILE_DIR_RIGHT_UP = 76,          // 0x4c input_ed_ptile_dir_right_up
	NPP_BUTTON_ED_PTILE_DIR_LEFT_DOWN = 77,         // 0x4d input_ed_ptile_dir_left_down
	NPP_BUTTON_ED_PTILE_DIR_RIGHT_DOWN = 78,        // 0x4e input_ed_ptile_dir_right_down
	NPP_BUTTON_ED_REG_CUT_ROTATE_CCW = 79,          // 0x4f input_ed_reg_cut_rotate_ccw
	NPP_BUTTON_ED_REG_CUT_ROTATE_CW = 80,           // 0x50 input_ed_reg_cut_rotate_cw
	NPP_BUTTON_ED_REG_MIRROR_HORIZ = 81,            // 0x51 input_ed_reg_mirror_horiz
	NPP_BUTTON_ED_REG_MIRROR_VERT = 82,             // 0x52 input_ed_reg_mirror_vert
	NPP_BUTTON_ED_REG_FILL_ALL_TILES = 83,          // 0x53 input_ed_reg_fill_all_tiles
	NPP_BUTTON_ED_REG_CLEAR_ALL_TILES = 84,         // 0x54 input_ed_reg_clear_all_tiles
	NPP_BUTTON_ED_REG_INVERT_TILES = 85,            // 0x55 input_ed_reg_invert_tiles
	NPP_BUTTON_ED_REG_USE_TILES = 86,               // 0x56 input_ed_reg_use_tiles
	NPP_BUTTON_ED_REG_USE_ENTITIES = 87,            // 0x57 input_ed_reg_use_entities
	NPP_BUTTON_ED_REG_CUT_REGION = 88,              // 0x58 input_ed_reg_cut_region
	NPP_BUTTON_ED_REG_COPY_REGION = 89,             // 0x59 input_ed_reg_copy_region
	NPP_BUTTON_ED_REG_PASTE_REGION = 90,            // 0x5a input_ed_reg_paste_region
	NPP_BUTTON_ED_REG_MOVE_REGION = 91,             // 0x5b input_ed_reg_move_region
	NPP_BUTTON_ED_REG_PLACE_TILES = 92,             // 0x5c input_ed_reg_place_tiles
	NPP_BUTTON_ED_MOD_CONTROL_LEFT = 93,            // 0x5d input_ed_mod_control_left
	NPP_BUTTON_ED_MOD_CONTROL_RIGHT = 94,           // 0x5e input_ed_mod_control_right
	NPP_BUTTON_ED_MOD_SHIFT_LEFT = 95,              // 0x5f input_ed_mod_shift_left
	NPP_BUTTON_ED_MOD_SHIFT_RIGHT = 96,             // 0x60 input_ed_mod_shift_right
	NPP_BUTTON_ED_UNDO = 97,                        // 0x61 input_ed_undo
	NPP_BUTTON_ED_REDO = 98,                        // 0x62 input_ed_redo
	NPP_BUTTON_ED_MOD_ALT_LEFT = 99,                // 0x63 input_ed_mod_alt_left
	NPP_BUTTON_ED_MOD_ALT_RIGHT = 100,              // 0x64 input_ed_mod_alt_right
	NPP_BUTTON_MENU_UP = 101,                       // 0x65 input_menu_up
	NPP_BUTTON_MENU_DOWN = 102,                     // 0x66 input_menu_down
	NPP_BUTTON_MENU_LEFT = 103,                     // 0x67 input_menu_left
	NPP_BUTTON_MENU_RIGHT = 104,                    // 0x68 input_menu_right
	NPP_BUTTON_MENU_SELECT = 105,                   // 0x69 input_menu_select
	NPP_BUTTON_MENU_BACK = 106,                     // 0x6a input_menu_back
	NPP_BUTTON_MENU_VIEW_HIGH_SCORES = 107,         // 0x6b input_menu_view_high_scores
	NPP_BUTTON_MENU_TOGGLE_GRID_VIEW = 108,         // 0x6c input_menu_toggle_grid_view
	NPP_BUTTON_MENU_PREFERENCES = 109,              // 0x6d input_menu_preferences
	NPP_BUTTON_MENU_SOCIAL = 110,                   // 0x6e input_menu_social
	NPP_BUTTON_MENU_REPORT = 111,                   // 0x6f input_menu_report
	NPP_BUTTON_MENU_SEARCH = 112,                   // 0x70 input_menu_search
	NPP_BUTTON_MENU_GOTOTOP = 113,                  // 0x71 input_menu_gototop
	NPP_BUTTON_MENU_NEXT_PAGE = 114,                // 0x72 input_menu_next_page
	NPP_BUTTON_MENU_PREV_PAGE = 115,                // 0x73 input_menu_prev_page
	NPP_BUTTON_UNUSED_0x74 = 116,                   // 0x74
	NPP_PLAYER_BUTTON_COUNT = 15,
	NPP_BUTTON_NAV_FIRST = NPP_BUTTON_MENU_UP,       // 15 navigation buttons
	NPP_BUTTON_NAV_LAST = NPP_BUTTON_MENU_PREV_PAGE,
	NPP_BUTTON_COUNT = 0x75,
};

// The analog buttons (a controller's axes from 4: the triggers).
// RECON: names.
enum NPPAnalogButton_Enum {
	NPP_ANALOG_BUTTON_0 = 0, // the left trigger: it slides the preferences side menu in ("LT" / "L2")
	NPP_ANALOG_BUTTON_1 = 1, // the right trigger: it slides the social side menu in ("RT" / "R2")
};

// The navigation button a player button doubles as, or -1: up, down, left,
// right, jump (select) and back, and next / prev page.
// RECON: inlined (SingleInputSource::update, InputSource::getNavigationKeyDown);
// the navigation buttons themselves map to themselves.
inline int getNavigationButton(int button)
{
	if (button >= NPP_BUTTON_NAV_FIRST && button <= NPP_BUTTON_NAV_LAST) {
		return button;
	}
	if (button >= NPP_PLAYER_BUTTON_COUNT) {
		return -1;
	}
	if (button <= NPP_BUTTON_BACK) {
		return button + NPP_BUTTON_NAV_FIRST;
	}
	if (button == NPP_BUTTON_PREV_PAGE) {
		return NPP_BUTTON_MENU_PREV_PAGE;
	}
	if (button == NPP_BUTTON_NEXT_PAGE) {
		return NPP_BUTTON_MENU_NEXT_PAGE;
	}
	return -1;
}

// Which device last drove a SingleInputSource. RECON: names.
enum LastActiveInput_Enum {
	LAST_ACTIVE_KEYBOARD = 0,
	LAST_ACTIVE_CONTROLLER = 1,
	LAST_ACTIVE_JOYSTICK = 2,
};

// One player's view of the frame's input: its keyboard and joystick
// mappings, and each NPP button's state through them (0x800 bytes).
// The joystick slot is the input ID. Mapping values one past the last valid
// one mean "unmapped". RECON: member names.
class SingleInputSource {
public:
	SingleInputSource();  // 0x04995c90
	~SingleInputSource(); // 0x049960a0

	// The slot's InputData::isController (2 labels the right trigger "RT",
	// otherwise "R2"). RECON: the binary reads +0x7f8 directly (side menus).
	int getControllerKind() const { return isController; }

	// Default (empty) mappings, this frame cleared. 0x04995eb0
	void reset();
	// This frame's states and events cleared. 0x049960b0
	void clearForThisFrame();
	// Reads this frame from `data` through the mappings, and works out which
	// device was used. 0x049961c0
	void update(const rsblsb::InputData& data);

	rsblsb::Vec2 getLastMousePos() const;  // 0x04996700
	// The mouse position, or MOUSE_POS_NO_MOVE once the pointer is hidden. 0x04996720
	rsblsb::Vec2 getMousePos() const;
	bool getMouseMovedRecently() const;    // 0x04996770
	bool getMouseMoved() const;            // 0x04996790
	unsigned int getInputID() const;       // 0x049967a0
	void setInputID(unsigned int id);      // 0x049967b0

	// Setters log an error and change nothing when out of range.
	void setKeyboardMapping(NPPButton_Enum button, rsblsb::Keyboard_Enum key); // 0x049967c0
	void setJoystickButtonMapping(NPPButton_Enum button, int joystickButton);  // 0x049967e0
	void setJoystickAxisMapping(int joystickAxis, int axis);                   // 0x04996810
	void setJoystickHatMapping(int joystickHat, int hat);                      // 0x04996840
	rsblsb::Keyboard_Enum getKeyboardMapping(NPPButton_Enum button) const;     // 0x04996870
	int getJoystickButtonMapping(NPPButton_Enum button) const;                 // 0x04996890
	int getJoystickAxisMapping(int axis) const;                                // 0x049968b0
	int getJoystickHatMapping(int hat) const;                                  // 0x049968d0
	// Unmaps `key` from the buttons in [first, last). 0x049968f0
	void clearKeyboardMapping(rsblsb::Keyboard_Enum key, NPPButton_Enum first, NPPButton_Enum last);
	// Unmaps the button, and sets its svar (input_p<n>_<name>_key) to -1. 0x04996940
	void clearKeyboardMapping(NPPButton_Enum button);
	void clearJoystickButtonMapping(int joystickButton); // 0x049969f0
	void clearJoystickAxisMapping(int joystickAxis);     // 0x04996a20
	void clearJoystickHatMapping(int joystickHat);       // 0x04996a70

	bool getKeyboardEventDown(NPPButton_Enum button) const;       // 0x04996b10
	bool getKeyboardEventUp(NPPButton_Enum button) const;         // 0x04996b20
	bool getKeyboardState(NPPButton_Enum button) const;           // 0x04996b30
	// A raw joystick's buttons 0-3 also follow hat directions 0-3; a
	// controller's go through ControllerButtonMappings.
	bool getJoystickButtonEventDown(NPPButton_Enum button) const; // 0x04996b40
	bool getJoystickHatEventDown(int hat) const;                  // 0x04996bd0
	bool getJoystickEventUp(NPPButton_Enum button) const;         // 0x04996c00
	bool getJoystickHatEventUp(int hat) const;                    // 0x04996c90
	bool getJoystickButtonState(NPPButton_Enum button) const;     // 0x04996cc0
	bool getJoystickHatState(int hat) const;                      // 0x04996d50
	// Keyboard or joystick.
	bool getButtonEventDown(NPPButton_Enum button) const;         // 0x04996d80
	bool getButtonEventUp(NPPButton_Enum button) const;           // 0x04996e10
	bool getButtonState(NPPButton_Enum button) const;             // 0x04996ea0
	LastActiveInput_Enum getLastActiveInput() const;              // 0x04996f30
	// Axis `axis` (a controller's stick `axis`, y up).
	bool getJoystickAxisMoveEvent(unsigned int axis) const;       // 0x04996f40
	rsblsb::Vec2 getJoystickAxisValue(unsigned int axis) const;   // 0x04996f80
	rsblsb::Vec2 getPreviousJoystickAxisValue(unsigned int axis) const; // 0x04996fe0
	bool getJoystickAnalogButtonChangeEvent(NPPAnalogButton_Enum button) const; // 0x04997040
	float getJoystickAnalogButtonValue(NPPAnalogButton_Enum button) const;      // 0x04997070
	// Buttons 0-32 (32 reads past the array, as the binary does).
	bool getMouseButtonState(int button) const;      // 0x049970a0
	bool getMouseButtonEventDown(int button) const;  // 0x049970c0
	bool getMouseButtonEventUp(int button) const;    // 0x049970e0
	bool getMouseWheelMoved() const;                 // 0x04997100
	int getMouseWheelVerticalMovement() const;       // 0x04997110
	// The button reads as neither held nor pressed this frame (keyboard). 0x049a3920
	void clearButtonDown(NPPButton_Enum button);

private:
	unsigned int inputID;                               // +0x000 the joystick slot
	int keyboardMapping[NPP_BUTTON_COUNT];              // +0x004 Keyboard_Enum; KEYBOARD_COUNT for none
	int joystickButtonMapping[NPP_BUTTON_COUNT];        // +0x1d8 32 for none
	int joystickHatMapping[rsblsb::kJoystickHats];      // +0x3ac indexed by hat; 8 for none
	int joystickAxisMapping[rsblsb::kJoystickAxes];     // +0x3cc indexed by axis; 4 for none
	bool keyboardDown[NPP_BUTTON_COUNT];                // +0x3dc
	bool keyboardUp[NPP_BUTTON_COUNT];                  // +0x451
	bool keyboardState[NPP_BUTTON_COUNT];               // +0x4c6
	bool joystickButtonDown[NPP_BUTTON_COUNT];          // +0x53b
	bool joystickButtonUp[NPP_BUTTON_COUNT];            // +0x5b0
	bool joystickButtonState[NPP_BUTTON_COUNT];         // +0x625
	bool joystickAxisMoved[rsblsb::kJoystickAxes];      // +0x69a
	rsblsb::Vec2 previousJoystickAxis[rsblsb::kJoystickAxes]; // +0x6a0
	rsblsb::Vec2 joystickAxis[rsblsb::kJoystickAxes];   // +0x6c0
	bool analogButtonChanged[rsblsb::kJoystickAnalogButtons]; // +0x6e0
	float analogButtonValue[rsblsb::kJoystickAnalogButtons];  // +0x6e8
	bool joystickHatDown[rsblsb::kJoystickHats];        // +0x708
	bool joystickHatUp[rsblsb::kJoystickHats];          // +0x710
	bool joystickHatState[rsblsb::kJoystickHats];       // +0x718
	bool controllerButtonDown[rsblsb::kControllerButtons];   // +0x720
	bool controllerButtonUp[rsblsb::kControllerButtons];     // +0x72f
	bool controllerButtonState[rsblsb::kControllerButtons];  // +0x73e
	bool controllerAxisChanged[rsblsb::kControllerAxes];     // +0x74d
	float previousControllerAxis[rsblsb::kControllerAxes];   // +0x754
	float controllerAxis[rsblsb::kControllerAxes];           // +0x76c
	bool mouseButtonState[rsblsb::kMouseButtons];       // +0x784
	bool mouseButtonDown[rsblsb::kMouseButtons];        // +0x7a4
	bool mouseButtonUp[rsblsb::kMouseButtons];          // +0x7c4
	int mouseWheel;                                     // +0x7e4
	bool mouseMoved;                                    // +0x7e8
	int mouseShowFrames;                                // +0x7ec frames left before the pointer hides
	rsblsb::Vec2 mousePos;                              // +0x7f0
	int isController;                                   // +0x7f8 InputData::isController of the slot
	LastActiveInput_Enum lastActiveInput;               // +0x7fc

	friend struct SingleInputSourceLayout;
};

// The input TU's tables. RECON: static in the binary (local symbols); shared
// here between SingleInputSource.cpp and InputSource.cpp.
// 0x04a5d050: the controller button behind each player button.
extern const unsigned int ControllerButtonMappings[NPP_PLAYER_BUTTON_COUNT];
// 0x04cbd840: "up", "down", ... (the svars' names).
extern const char* const ButtonSvarNames[NPP_PLAYER_BUTTON_COUNT];
// 0x056cbdb0: getMousePos's answer while the pointer is hidden, (-1, -1).
extern const rsblsb::Vec2 MOUSE_POS_NO_MOVE;
