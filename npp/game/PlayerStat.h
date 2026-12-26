#pragma once

#include "../NppVersion.h"
#include "../rsblsb/SystemTime.h"
#include "Replay.h"

#include <cstddef>

// The entity types the profile counts deaths by (entityTypeCounts' order).
// A header table: each file has its copy (GameManager.cc's 0x04a562b8,
// UserProfileMenu.cc's 0x04a648dc, the profile queries' 0x04a6912c).
static const unsigned char ENEMY_TYPES[14] = {1, 12, 13, 14, 15, 16, 18, 19, 20, 22, 23, 25, 26, 28};

// The profile's play statistics (UserProfile +0x40): counters and play
// times. A time is a SystemTime used as a duration (day, hour, minute,
// second; `hundredths` holds milliseconds here), grown a second at a time
// by the ticks: each counts frames and adds a second every 60.
// RECON: names; most counters are only known by offset.
#pragma pack(push, 2)
struct PlayerStat {
	unsigned long long counter000;             // +0x000 RECON: getUnlockedColours compares it with 1500..7500
	unsigned long long entityTypeCounts[14];   // +0x008 by ENEMY_TYPES (isHeadbandUnlocked reads type 1's)
	unsigned long long goldCollected;          // +0x078 gold picked up in play (GameManager::update)
	// Deaths by cause (GameManager::setPlayingState). RECON: never counted:
	// the death type that selects them (40) is not in ENEMY_TYPES.
	unsigned long long fallDeaths;             // +0x080
	unsigned long long crushDeaths;            // +0x088
	unsigned long long suicideDeaths;          // +0x090
	// Presses while recording (GameManager::update): a bit set this frame
	// and not the last.
	unsigned long long jumpPresses;            // +0x098 INPUT_FRAME_JUMP
	unsigned long long leftPresses;            // +0x0a0 INPUT_FRAME_LEFT
	unsigned long long rightPresses;           // +0x0a8 INPUT_FRAME_RIGHT
	unsigned long long bit8Presses;            // +0x0b0 INPUT_FRAME_8
	// cleanupStats wipes the statistics when these pairs are out of order.
	// GameManager::setPlayingState counts them: levels played / won,
	// episodes started / won.
	unsigned long long checkA;                 // +0x0b8 must not be below checkB
	unsigned long long checkB;                 // +0x0c0 (-1 also wipes)
	unsigned long long checkC;                 // +0x0c8 must not be below checkD
	unsigned long long checkD;                 // +0x0d0
	// Accepted better scores (on_submit_score) ranked in the top 20, and
	// first, by kind: built-in (below 20000 levels, 4000 episodes) or user
	// made. RECON: names (ints, unlike the counters around them).
	int levelTop20s;                           // +0x0d8
	int userLevelTop20s;                       // +0x0dc
	int levelFirsts;                           // +0x0e0
	int userLevelFirsts;                       // +0x0e4
	int episodeTop20s;                         // +0x0e8
	int userEpisodeTop20s;                     // +0x0ec
	int episodeFirsts;                         // +0x0f0
	int userEpisodeFirsts;                     // +0x0f4
	unsigned char unknown0f8[0x128 - 0xf8];
	unsigned long long replaysWatched;         // +0x128 GameManager::loadSimulator, playing a replay from its start. RECON: name
	rsblsb::SystemTime totalTime;              // +0x130 every tick
	rsblsb::SystemTime activeTime;             // +0x13a in game and in the editor
	rsblsb::SystemTime menuTime;               // +0x144
	rsblsb::SystemTime editorTime;             // +0x14e
	rsblsb::SystemTime airTime;                // +0x158
	rsblsb::SystemTime groundTime;             // +0x162
	rsblsb::SystemTime wallTime;               // +0x16c
	// Where the last player died in each built-in level: (x / 24) << 8
	// plus the low byte of y / 24 (GameManager::setPlayingState).
	unsigned short deathPositions[20000];      // +0x176
	rsblsb::SystemTime modeTime[4];            // +0x9db6 by game mode
	// The frames counted towards the next second of each time.
	int menuFrames;                            // +0x9dde
	int editorFrames;                          // +0x9de2
	int totalFrames;                           // +0x9de6
	int airFrames;                             // +0x9dea
	int groundFrames;                          // +0x9dee
	int wallFrames;                            // +0x9df2
	int otherFrames;                           // +0x9df6 in game, neither air, ground nor wall
	int modeFrames[4];                         // +0x9dfa
	rsblsb::SystemTime colourTime[256];        // +0x9e0a by the palette played with

	// The colour played the longest (whole seconds; colour 0 unless another
	// beats it). 0x04ac0740
	int getMostPopularColourIndex();
	// Carries every time's overflow up (ms into seconds, ... hours into
	// days). RECON: a negative hour gets 36 added. 0x04ac0820
	void cleanupTimes();
	// A frame of play: the total time and the palette's (the "palette_index"
	// nvar, unchecked). 0x04ac10f0
	void advanceTotalTime();
	void tickInMenu();                         // 0x04ac1200
	void tickInEditor();                       // 0x04ac1280 counts as active time too
	void tickInGameAir(GameMode_Enum mode);    // 0x04ac1360
	void tickInGameGround(GameMode_Enum mode); // 0x04ac1570
	void tickInGameWall(GameMode_Enum mode);   // 0x04ac16e0
	void tickInGameOther(GameMode_Enum mode);  // 0x04ac1850
	// The mode's time only (no total). 0x04ac14d0
	void advanceGameModeTime(GameMode_Enum mode);
};
NPP_LAYOUT_ASSERT(sizeof(PlayerStat) == 0xa80a, "PlayerStat size");
NPP_LAYOUT_ASSERT(offsetof(PlayerStat, totalTime) == 0x130, "PlayerStat layout");
NPP_LAYOUT_ASSERT(offsetof(PlayerStat, episodeFirsts) == 0xf0, "PlayerStat layout");
NPP_LAYOUT_ASSERT(offsetof(PlayerStat, modeTime) == 0x9db6, "PlayerStat layout");
NPP_LAYOUT_ASSERT(offsetof(PlayerStat, colourTime) == 0x9e0a, "PlayerStat layout");

// The version 6 statistics: PlayerStat plus play times by the active
// profile's headband and looks (headbands / playerLooks1 / playerLooks2[0]).
// RECON: names.
struct PlayerStatExtended : PlayerStat {
	unsigned long long storiesStarted;         // +0xa80a GameManager::setPlayingState
	unsigned long long storiesWon;             // +0xa812
	int storyTop20s;                           // +0xa81a built-in stories only (on_submit_score)
	int storyFirsts;                           // +0xa81e
	rsblsb::SystemTime headbandTime[15];       // +0xa822 by HeadbandType
	rsblsb::SystemTime looks1Time[8];          // +0xa8b8
	rsblsb::SystemTime looks2Time[8];          // +0xa908

	PlayerStatExtended(); // 0x04ac1960 all zero
#if NPP_2026
	// The headband, ninja colour and headband colour played the longest,
	// by getMostPopularColourIndex's rule (item 0 unless another has more
	// whole seconds; the first wins ties). New in 2026, for the profile's
	// stats page. RECON: names.
	int getMostPopularHeadbandIndex();       // dll 0x105204d0
	int getMostPopularNinjaColourIndex();    // dll 0x105206d0 (looks1Time)
	int getMostPopularHeadbandColourIndex(); // dll 0x105205d0 (looks2Time)
#endif
	// PlayerStat's, and at each whole second the times of the active
	// profile's looks (1..14: RECON, past the 8 records) and headband
	// (unchecked). 0x04ac1970
	void advanceTotalTime();
};
#pragma pack(pop)
NPP_LAYOUT_ASSERT(sizeof(PlayerStatExtended) == 0xa958, "PlayerStatExtended size");
NPP_LAYOUT_ASSERT(offsetof(PlayerStatExtended, headbandTime) == 0xa822, "PlayerStatExtended layout");
NPP_LAYOUT_ASSERT(offsetof(PlayerStatExtended, looks1Time) == 0xa8b8, "PlayerStatExtended layout");
