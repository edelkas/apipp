// The players of the run in progress and its clocks (NPPCache +0x7da0,
// 0x510 bytes): who plays, the level time, the race and deathmatch
// tallies. Functions at 0x04aa77b0..0x04aa7c54 (PlayerData.cc in the
// binary, by its neighbours). RECON: names, apart from the functions'.
#pragma once

#include "../NppVersion.h"

#include "../rsblsb/DVector2.h"

// The level clock (0x30 bytes). resetLevelTime sets both times to
// episode_start_time and clears the rest.
struct LevelTime {
	double time;      // +0x00 counts down while playing (inference); kept as the run time
	double start;     // +0x08 what it was reset to (restartGame copies it back)
	double unknown10; // +0x10
	double unknown18; // +0x18 restartGame copies it to unknown10
	int unknown20;    // +0x20 restartGame clears it
	int unknown24;
	int unknown28;
};
NPP_LAYOUT_ASSERT(sizeof(LevelTime) == 0x30, "LevelTime size");

struct PlayerData {
	int active[8];              // +0x000 1: player k is in the game
	// Each ninja's position, copied after every tick (GameManager::update).
	// Cleared by setupPlayerData.
	rsblsb::DVector2 ninjaPos[8]; // +0x020
	int slot[8];                // +0x0a0 resetPlayerData: k
	LevelTime levelTime;        // +0x0c0
	double unknown0f0[5];       // +0x0f0
	double raceStart[8];        // +0x118 race_start_time per player
	// The race (GameManager::updatePlayingRace). A player is done when
	// finished, or out of time and not waiting to respawn (isGameOver).
	int respawnPending[8];      // +0x158 dead, respawning after respawnDelay
	double respawnDelay[8];     // +0x178 race_time_death_respawn_delay, counted down
	int diedLastTick[8];        // +0x1b8 dead on the last update
	int outOfTime[8];           // +0x1d8 timeLeft ran out (killed)
	int finished[8];            // +0x1f8 reached the exit
	double handicap[8];         // +0x218 a race's head start (loadSimulator), added to timeLeft at the start
	double timeLeft[8];         // +0x258 the race clock
	int rank[8];                // +0x298 how many players are ahead; setupPlayerData: -1
	int lives[8];               // +0x2b8 race_death_march_starting_lives
	int raceWins[8];            // +0x2d8 episodes won (most time left); setupPlayerData leaves it
	int unknown2f8[8];          // +0x2f8
	double storyTime;           // +0x318 episode_start_time for a story; a saved story's (capped)
	double unknown320;          // +0x320 restartGame clears it for a story restart
	double episodeLevelTimes[5][5]; // +0x328 a story's per-level times (startGameFromSavedStory restores them)
	// The deathmatch (GameManager::updatePlayingDeathMatch); cleared by
	// setupPlayerData. RECON: names.
	int dmScore[8];             // +0x3f0
	int dmGold[8];              // +0x410 gold towards dm_evil_ninja_gold_threshold
	double dmEvilTimer[8];      // +0x430 dm_evil_timer, counted down while evil
	int dmKills[8];             // +0x470 players killed while evil
	int dmRocketSpawned[8];     // +0x490 the player's rocket is out
	int dmRespawnPending[8];    // +0x4b0
	double dmRespawnDelay[8];   // +0x4d0 dm_time_death_respawn_delay, counted down
};
NPP_LAYOUT_ASSERT(sizeof(PlayerData) == 0x510, "PlayerData size");

// Player 0 alone, slots in order, the story clocks cleared. 0x04aa77b0
void resetPlayerData(PlayerData* data);
// LevelTime: both times to episode_start_time, the rest cleared. 0x04aa78b0
void resetLevelTime(LevelTime* time);
// active[k] = bit k of `bits`. 0x04aa78f0
void setActivePlayersFromBitField(PlayerData* data, unsigned char bits);
// A new level's player state: the tallies cleared, race start times and
// deathmatch lives from the svars; `keepTimes` keeps the level and story
// clocks, the race starts and the +0x218 / +0x258 tallies (restarting
// within a run). 0x04aa7950
void setupPlayerData(PlayerData* data, bool keepTimes);
