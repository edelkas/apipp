#pragma once

#include "../game/LevelSource.h"
#include "../game/Replay.h"
#include "../rsblsb/String.h"
#include "MenuBorder.h"

class EpisodeGrid;
class InputSource;
namespace rsblsb {
class RenderNode;
}

// The social side menu: a panel that slides in from the right (the social
// button, the right trigger, or the mouse over its notch) with what the
// player can do with the entry being shown (NPPCache::currentId..): ++ it
// (favourite), follow its author, view the author's levels, track it, or
// report it. NPPCache +0x82f0; 0xf8 bytes.
// Logic in SocialSideMenu.cpp, drawing in SocialSideMenuRender.cpp.
class SocialSideMenu {
public:
	SocialSideMenu();                       // 0x04a77330
	~SocialSideMenu();                      // 0x04a77390
	void init(const InputSource* input);    // 0x04a773b0
	bool isOpen() const;                    // 0x04a77470
	// grid: where "view user" opens the author's levels (null in game).
	void update(EpisodeGrid* grid);         // 0x04a77480
	void render(bool active);               // 0x04a77c40
	// The closed panel's width: its notch and the open button's label.
	float getMinimumWidth();                // 0x04a7be20
	// The open button's label: "RT" (a controller of kind 2) or "R2", or
	// with the keyboard last used the short name of the key mapped to
	// social (if any). RECON: inlined in getMinimumWidth and render.
	rsblsb::String openButtonLabel() const;

	rsblsb::RenderNode* node;               // +0x00
	const InputSource* input;               // +0x08
	float slide;                            // +0x10 0 closed .. 1 open (open from 0.99)
	bool reportOpen;                        // +0x14 the report prompt is shown
	// Opened by the mouse: stays open while the mouse was last over it.
	bool openedByMouse;                     // +0x15
	// update had a grid and the entry an author: "view user" works.
	bool canViewUser;                       // +0x16
	unsigned char pad17;
	int unknown18[5];                       // +0x18 -1 from init; RECON: never read
	unsigned int reportedLevel;             // +0x2c the last level flagged (once each)
	unsigned int reportedEpisode;           // +0x30 the last episode flagged
	// Where render drew the panel and its options, for the mouse.
	MenuBorder box;                         // +0x34 the panel (top, bottom, left, right)
	MenuBorder favouriteOption;             // +0x54 ++ (in the prompt: confirm)
	MenuBorder followOption;                // +0x74
	MenuBorder viewUserOption;              // +0x94
	MenuBorder trackOption;                 // +0xb4
	MenuBorder reportOption;                // +0xd4 report (in the prompt: cancel)
};

// Whether the entry can be ++'d or tracked: anything outside the built-in
// sources (0..6); in them, a level or episode whose profile record's state
// (LevelProgress +0x14) is not 0. RECON: what state 0 means. 0x04a77400
// (inlined in update).
bool canFavouriteLevel(unsigned int id, LevelSource_Enum source, PlayingLevelType_Enum type);
