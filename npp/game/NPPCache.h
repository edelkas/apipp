#pragma once

#include "../NppVersion.h"

// The game's shared caches (the binary's NPPCache.cc): the level lists, the
// replays and high scores fetched, the profile, the options, the template
// entities drawn outside a level, the run's players. npp_cache (external.h)
// points at the one NPPGame::init makes.
#include <cstddef>

#include "../physics/external.h"
#include "../physics/Ninja.h"
#include "../rsblsb/Mutex.h"
#include "../ui/PreferencesSideMenu.h"
#include "../ui/SocialSideMenu.h"

// The binary's constructor (0x04aa0100, implicit: emitted in NPPGame.cc,
// its one user) writes exactly the default member initializers below and
// constructs the members with constructors; the rest is left for
// initNPPCache. RECON: so it is built with `new NPPCache` (default-
// initialization; `NPPCache()` would zero the rest first).
struct NPPCache {
	// The entity storage every Simulator shares (16 MB, allocated by the first).
	static unsigned char* simulator_entity_bytes; // 0x05b59cb0 (Ghidra 0x05c59cb0)

	// The level lists and the built-in levels' tables (gold, secrets): what
	// LevelQueryCache's methods run on. RECON: name.
	LevelQueryCache* levelQueries = nullptr; // +0x00
	// The replays fetched from the server (GameManager's replay playback).
	ReplayCache* replayCache = nullptr; // +0x08
	HighScoreCache* highScoreCache = nullptr; // +0x10 RECON: name (the post-game menu invalidates its pages)
	// The options (OptionsMenu; game/NPPOption.h). setDefaultOptions resets
	// them; the profile saves and loads them.
	NPPOptions options; // +0x18 (0x804 bytes)
	NPPStats* stats = nullptr; // +0x820
	// "artist - title" of the track playing (NPPSoundManager). RECON: name.
	char nowPlaying[0x80]; // +0x828
	// Seconds the now-playing line stays up: 5 after a skip (the
	// preferences menu). NPPGame::update holds it at 5 while a track
	// plays and counts it down after, starting the next track at 0: the
	// gap between tracks. RECON: name.
	float nowPlayingTime;         // +0x8a8
	// The entry being played or shown (setGlobalCurrentInfo; nothing:
	// invalidateGlobalCurrentInfo), what the social side menu acts on.
	// RECON: names.
	unsigned int currentId;        // +0x8ac -1: none
	unsigned int currentAuthorId;  // +0x8b0 -1: none
	char currentTitle[0x81];       // +0x8b4
	char currentAuthorName[0x11];  // +0x935
	unsigned char pad946[2];
	int currentType;               // +0x948 PlayingLevelType_Enum, 3: none
	int currentSource;             // +0x94c LevelSource_Enum, 37: none
	// Its timer bar (an index into TIMERBAR_SIZES), read by the overlay's
	// time bar.
	unsigned int currentTimerBar; // +0x950
	// The random-colour picker's deck (resetUnlockColours shuffles the
	// unlocked ones to the front; getNextRandomColour deals from it).
	ColourUnlock colourUnlocks[256]; // +0x954
	// The headbands' deck, as colourUnlocks: {headband, unlocked} for the
	// 15 headbands, refreshed from the profile by GameManager::startGame.
	ColourUnlock headbandUnlocks[15]; // +0x1154
	// The entity sprites drawn outside a level (editor palette, menus):
	// the buffer setupSpriteEntities draws them into, the renderer that
	// draws them, and the template entities it draws, one per type and
	// direction (src/game/NPPCacheEntities.cpp). RECON: names.
	rsblsb::RenderBufferLookup spriteBuffer; // +0x11cc
	EntityRenderer* entityRenderer = nullptr; // +0x11e0
	unsigned char* templateStorage = nullptr; // +0x11e8 0x2798 bytes from operator new
	unsigned short templateCounts[40];       // +0x11f0 per type
	unsigned char* templateEntities[40];     // +0x1240 each type's array in templateStorage
	// The template ninjas: eight, as the constructor and destructor show;
	// initNPPCacheEntities sets up the first.
	Ninja templateNinjas[8]; // +0x1380
	// Each player's colour (updateAllPlayerColours). RECON: name.
	rsblsb::Colour playerColours[8]; // +0x7d80
	// The run's players and clocks (src/game/PlayerData.h). active[] says
	// which of the 8 players are in the game (checkLevelTrophies); the level
	// time's `time` is what markEpisode keeps (in ms) as a no-death record.
	PlayerData playerData; // +0x7da0
	// RECON: names. The buffer readAttractModeReplay reads files into (up
	// to 16 MB), and its lock.
	unsigned char* attractReplayBuffer = nullptr; // +0x82b0
	// The binary's Mutex at its size (a pthread_mutex_t and the flag).
	rsblsb::InPlaceMutex attractReplayMutex; // +0x82b8
	// Copied from NPPGame each update (its +0xd330a30); non-zero hides the
	// bottom tool tips. RECON: name.
	int toolTipsHidden; // +0x82e8
	// The episode grid's leaderboard board (a HighScoreQuery_Enum), kept
	// across openings; 9 (none) opens at 2. RECON: name.
	int gridHighScoreQuery; // +0x82ec
	// The in-game side menus.
	SocialSideMenu socialSideMenu;           // +0x82f0
	PreferencesSideMenu preferencesSideMenu; // +0x83e8
	// The level list on screen: LevelQueryCache keeps its entities. RECON:
	// name.
	const LevelQuery* viewedQuery = nullptr; // +0x15928

	// -- the player colours (src/game/NPPCache.cpp) ---------------------------
	// Player `player`'s colours in palette `palette` (a palette_index: the
	// baked ones, then the loaded ones), from the profile's player looks.
	// `player` is clamped to 0..7. The NINJA swatch. 0x0490b0c0
	rsblsb::Colour getPlayerColour(int player, int palette);
	// The HEADBANDS swatch (halved with colourMode 2). 0x0490b250
	rsblsb::Colour getHeadbandColour(int player, int palette);
	// The TIME_BAR_RACE swatch: the single-player timer bar, then the race
	// timer bar, escrow and text colours. 0x0490b4d0, 0x0490b5f0,
	// 0x0490b710, 0x0490b830
	rsblsb::Colour getTimerbarColour(int player, int palette);
	rsblsb::Colour getRaceTimerbarColour(int player, int palette);
	rsblsb::Colour getRaceEscrowColour(int player, int palette);
	rsblsb::Colour getRaceTextColour(int player, int palette);
	// playerColours[k] = getPlayerColour(k, palette). 0x0490b950
	void updateAllPlayerColours(int palette);
	const rsblsb::Colour* getAllPlayerColours() const { return playerColours; } // 0x0490ae50
	// Deals the next unlocked colour from the deck, reshuffling it when it
	// is empty. 0x0490b040
	int getNextRandomColour();
};
NPP_LAYOUT_ASSERT(offsetof(NPPCache, options) == 0x18, "NPPCache layout");
NPP_LAYOUT_ASSERT(offsetof(NPPCache, options.sfxVolume) == 0x20, "NPPCache layout");
NPP_LAYOUT_ASSERT(offsetof(NPPCache, options.colourMode) == 0x90, "NPPCache layout");
NPP_LAYOUT_ASSERT(offsetof(NPPCache, options.screenScale) == 0xa8, "NPPCache layout");
NPP_LAYOUT_ASSERT(offsetof(NPPCache, options.optionUnlocked) == 0x220, "NPPCache layout");
NPP_LAYOUT_ASSERT(offsetof(NPPCache, options.isItArt) == 0x80, "NPPCache layout");
NPP_LAYOUT_ASSERT(offsetof(NPPCache, options.songEnabled) == 0x418, "NPPCache layout");
NPP_LAYOUT_ASSERT(offsetof(NPPCache, nowPlaying) == 0x828, "NPPCache layout");
NPP_LAYOUT_ASSERT(offsetof(NPPCache, colourUnlocks) == 0x954, "NPPCache layout");
NPP_LAYOUT_ASSERT(offsetof(NPPCache, spriteBuffer) == 0x11cc, "NPPCache layout");
NPP_LAYOUT_ASSERT(offsetof(NPPCache, templateEntities) == 0x1240, "NPPCache layout");
NPP_LAYOUT_ASSERT(offsetof(NPPCache, templateNinjas) == 0x1380, "NPPCache layout");
NPP_LAYOUT_ASSERT(offsetof(NPPCache, playerColours) == 0x7d80 + 8 * kNinjaGrowth, "NPPCache layout");
NPP_LAYOUT_ASSERT(offsetof(NPPCache, headbandUnlocks) == 0x1154, "NPPCache layout");
NPP_LAYOUT_ASSERT(offsetof(NPPCache, playerData) == 0x7da0 + 8 * kNinjaGrowth, "NPPCache layout");
NPP_LAYOUT_ASSERT(offsetof(NPPCache, currentId) == 0x8ac, "NPPCache layout");
NPP_LAYOUT_ASSERT(offsetof(NPPCache, currentAuthorName) == 0x935, "NPPCache layout");
NPP_LAYOUT_ASSERT(offsetof(NPPCache, currentType) == 0x948, "NPPCache layout");
NPP_LAYOUT_ASSERT(offsetof(NPPCache, currentTimerBar) == 0x950, "NPPCache layout");
NPP_LAYOUT_ASSERT(offsetof(NPPCache, attractReplayBuffer) == 0x82b0 + 8 * kNinjaGrowth, "NPPCache layout");
NPP_LAYOUT_ASSERT(offsetof(NPPCache, attractReplayMutex) == 0x82b8 + 8 * kNinjaGrowth, "NPPCache layout");
NPP_LAYOUT_ASSERT(offsetof(NPPCache, toolTipsHidden) == 0x82e8 + 8 * kNinjaGrowth, "NPPCache layout");
NPP_LAYOUT_ASSERT(offsetof(NPPCache, gridHighScoreQuery) == 0x82ec + 8 * kNinjaGrowth, "NPPCache layout");
NPP_LAYOUT_ASSERT(offsetof(NPPCache, socialSideMenu) == 0x82f0 + 8 * kNinjaGrowth, "NPPCache layout");
NPP_LAYOUT_ASSERT(offsetof(NPPCache, preferencesSideMenu) == 0x83e8 + 8 * kNinjaGrowth, "NPPCache layout");
NPP_LAYOUT_ASSERT_2018(offsetof(NPPCache, viewedQuery) == 0x15928 + 8 * kNinjaGrowth, "NPPCache layout");
NPP_LAYOUT_ASSERT_2018(sizeof(NPPCache) == 0x15930 + 8 * kNinjaGrowth, "NPPCache size");

// Refills `deck` with the 256 colours, the unlocked ones (by the profile)
// first in a random order (stb_shuffle seeded from the time-stamp counter).
// 0x04909710
void resetUnlockColours(ColourUnlock* deck);
// qsort order: unlocked first. 0x0490c3d0
int compareColourUnlock(const void* a, const void* b);

// The cache's setup and teardown (NPPGame::init, ~NPPGame;
// src/game/NPPCacheSetup.cpp): the caches, the profile and the replay
// buffer created and the state reset; then all of it freed. 0x04909530,
// 0x0490abb0
void initNPPCache(NPPCache* cache);
void freeNPPCache(NPPCache* cache);

// Either side menu open. 0x049097c0
bool sideMenuOpen(NPPCache* cache);
// What the side menus show of the entry being played (its id, author, type,
// list source, title, author name and the timer bar option). 0x049097f0
void setGlobalCurrentInfo(NPPCache* cache, unsigned int id, unsigned int authorId, PlayingLevelType_Enum type,
	LevelSource_Enum source, const char* title, const char* authorName, unsigned int timerBar);
// Nothing being played. 0x049096c0
void invalidateGlobalCurrentInfo(NPPCache* cache);
