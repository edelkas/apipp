#pragma once

#include "../game/InputSource.h"
#include "../game/MusicCredits.h"
#include "ButtonIcons.h"
#include "MenuBorder.h"
#include "TextTrans.h"

class InputSource;
namespace rsblsb {
class RenderNode;
}

// The preferences ("mood") side menu: a panel that slides in from the left
// (the preferences button, the left trigger, or the mouse over its notch)
// with two pages, swapped with the right trigger or the page tabs:
//   - looks: the ninja's colour (the unlocked palettes), the colour shift,
//     the headband and the headband's colour shift;
//   - music: the soundtrack, sorted by artist or by song, to play, skip or
//     mute songs in.
// NPPCache +0x83e8; 0xd540 bytes. Logic in PreferencesSideMenu.cpp,
// drawing in PreferencesSideMenuRender.cpp.
// RECON: field names; the layout is the binary's.
class PreferencesSideMenu {
public:
	static const int kVisibleRows = 12;    // the lists' rows (colours, headbands, songs)
	static const int kNumSongs = kNumMusicCredits - 1;

	// A hint at the bottom of the panel: a button shape and its text.
	struct ToolTip {
		TextTrans text;                    // +0x000
		VectorButtonType_Enum button;      // +0x308
	};

	// A scrolled list: the first row shown and the cursor's row on screen.
	struct ScrollPosition {
		int top;                           // +0x00
		int row;                           // +0x04 0..kVisibleRows - 1
		bool rowChanged;                   // +0x08 the texts need refreshing (update)
		bool topChanged;                   // +0x09
	};

	// The looks page's rows (lookRow).
	enum LookRow {
		LOOK_COLOUR = 0,
		LOOK_COLOUR_SHIFT = 1,
		LOOK_HEADBAND_COLOUR_SHIFT = 2,
		LOOK_HEADBAND = 3,
	};

	PreferencesSideMenu();                      // 0x04a68240
	~PreferencesSideMenu();                     // 0x04a68ab0
	void init(const InputSource* input);        // 0x04a68ba0
	// Rebuilds the lists from the profile (unlocked colours and headbands,
	// the player's choices) and the texts. 0x04a68ca0
	void reset();
	bool isOpen() const;                        // 0x04a698e0
	void update();                              // 0x04a698f0
	void render(bool active);                   // 0x04a6cc60
	// The closed panel's width: its notch and the open button's label.
	float getMinimumWidth();                    // 0x04a6c9d0
	// Scrolls the colour list to palette `index` (if it is listed).
	void setColourCursorToColourIndex(int index); // 0x04a6c8c0
	// RECON: clamps to 0..12, one past the list (reset clamps to 0..11).
	void setHeadbandCursorToIndex(int index);   // 0x04a6c9b0
	// The open button's label: "LT" (a controller of kind 2) or "L2", or
	// with the keyboard last used the short name of the key mapped to
	// preferences (if any). RECON: inlined in getMinimumWidth and render.
	rsblsb::String openButtonLabel() const;

	// Colour list entry `index`: the month's specials first, then the
	// rest (locked ones as "????????"). RECON: inlined.
	const char* colourName(int index) const
	{
		return index < numSpecialColours ? specialColours[index] : colours[index - numSpecialColours];
	}

	// update's parts. RECON: inlined in update.
	// The looks page: rows and choices, the colour list and the profile.
	void updateLooksPage(rsblsb::Vec2 mouse, float spacing);
	// The music page: the list, sorting, playing and muting songs.
	void updateMusicPage(rsblsb::Vec2 mouse, float spacing);
	// The two pages' texts slide out and in with pageSlide.
	void updateTexts();

	rsblsb::RenderNode* node;                   // +0x0000
	const InputSource* input;                   // +0x0008
	float slide;                                // +0x0010 0 closed .. 1 open (open from 0.99)
	float pageSlide;                            // +0x0014 0 looks .. 1 music
	bool musicTab;                              // +0x0018 the music page chosen with the tabs
	DirRepeatData repeat;                       // +0x001c
	TextTrans title;                            // +0x005c MOOD_MENU_TITLE
	TextTrans colourLabel;                      // +0x0364 OPTIONS_NINJA_COLOUR
	TextTrans headbandLabel;                    // +0x066c OPTIONS_HEADBAND
	TextTrans headbandColourLabel;              // +0x0974 OPTIONS_HEADBAND_COLOUR
	TextTrans musicLabel;                       // +0x0c7c CREDITS_MUSIC
	bool profileChanged;                        // +0x0f84 the profile is saved when the menu closes
	bool looksPageShown;                        // +0x0f85 its hints are set
	// Opened by the mouse: stays open while the mouse was last over it.
	bool openedByMouse;                         // +0x0f86
	ToolTip toolTips[4];                        // +0x0f88
	int lookRow;                                // +0x1bb8 a LookRow
	TextTrans colourNames[kVisibleRows];        // +0x1bbc
	ScrollPosition colourScroll;                // +0x401c
	// The month's colours (October: 60 and 61; February: 4 and 8), listed
	// first. RECON: room for 12, two used.
	const char* specialColours[12];             // +0x4028
	const char* colours[256];                   // +0x4088 the unlocked ones sorted, then the locked
	int numColours;                             // +0x4888 all of them, the specials included
	int numSpecialColours;                      // +0x488c
	TextTrans colourShifts[4];                  // +0x4890 OPTIONS_VAL_STANDARD, _COLOURSHIFT.._COLOURSHIFT3
	int colourShift;                            // +0x54b0 0..3 (the profile's playerLooks1[0])
	TextTrans headbandNames[kVisibleRows];      // +0x54b4
	int headband;                               // +0x7914 the profile's headbands[0]
	int headbandsUnlocked;                      // +0x7918
	TextTrans headbandColourShifts[4];          // +0x791c OPTIONS_VAL_STANDARD, _COLOURSHIFT4.._COLOURSHIFT6
	int headbandColourShift;                    // +0x853c 0..3 (playerLooks2[0])
	bool musicPageShown;                        // +0x8540 its hints are set
	bool sortByArtist;                          // +0x8541 else by song
	TextTrans artistHeading;                    // +0x8544 "Artist"
	TextTrans songHeading;                      // +0x884c "Song Title"
	TextTrans artists[kVisibleRows];            // +0x8b54
	TextTrans songs[kVisibleRows];              // +0xafb4 "//title" when muted
	ScrollPosition musicScroll;                 // +0xd414
	// Where render drew the panel and its parts, for the mouse.
	MenuBorder box;                             // +0xd420 the panel
	MenuBorder colourOption;                    // +0xd440
	MenuBorder musicList;                       // +0xd460
	MenuBorder colourShiftOption;               // +0xd480
	MenuBorder headbandOption;                  // +0xd4a0
	MenuBorder headbandColourShiftOption;       // +0xd4c0
	NavMenuBorder pageTabs;                     // +0xd4e0 looks, music
	NavMenuBorder sortTabs;                     // +0xd510 artist, song
};

// The soundtrack's songs (MUSIC_CREDITS without its headings), in the
// music page's order: sorted by artist or song when the page sorts them.
// RECON: a static of PreferencesSideMenu.cpp's unit in the binary (LOCAL
// `smc`, 0x0595cd90); extern here for the tests.
extern MusicCredit smc[PreferencesSideMenu::kNumSongs];

// The music page's orders (qsort / mg_linearSearch on smc). RECON: statics
// of the unit in the binary (_ZL); extern here for the tests.
int musicSortByArtist(const void* a, const void* b); // 0x04a6c860 then by song
int musicSortBySong(const void* a, const void* b);   // 0x04a6c8a0
// `key` points to a song title.
int musicFindSongName(const void* element, const void* key); // 0x04a6c8b0
