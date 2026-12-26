#pragma once

#include "../NppVersion.h"

#include <cstddef>
#include <cstring>

#include "LevelSource.h"

// The built-in episodes per game mode (4) and level source (7), from a header
// of the game (each unit that includes it has its own copy; libnpp.so's
// UserProfile ones are at 0x04a68e60). A source holds 600 level ids, 120
// episode slots of 5 levels and 24 story slots of 5 episodes.
// RECON: names. `stories` is read as the story count (didGetAllGold's
// type 2); it is not always episodes / 5.
struct BuiltInEpisodeData {
	unsigned short episodes;
	unsigned short stories;
};

// The tables in the binary's order. The [mode][source] lookups are
// unchecked, and "all modes" (4) and "all sources" (0x25) are looked up too
// before the callers move on, so they read into the next table: the order is
// part of the behaviour (builtInEpisodes / ultimateEpisodes).
//
// 2026 (npp.dll): one column per built-in source, 0..6 then 0x25..0x27
// (builtInSourceSlot, LevelSource.h): [4][10]. The 2018 entries are
// unchanged; the TEN++ lists are entered in the ultimate table only. The
// readers' copies are at dll 0x10586eb8 / 0x10586f58 (0x1051f070 /
// 0x1051f9a0); the colour order is the same (dll 0x10587308). RECON: the
// layout past the tables (what out-of-range reads find) is the compiler's
// and differs per unit in npp.dll.
struct ProfileTables {
	// The regular episodes (BUILT_IN_EPISODE_DATA, 0x04a68e60).
	BuiltInEpisodeData builtIn[4][kBuiltInSourceSlots];
	// The ultimate ones, after the regular ones in the same slots
	// (ULTIMATE_EPISODE_DATA, 0x04a68ed0). Most readers take it as a count;
	// isLevelUltimate and the ultimate counters as the end slot.
	BuiltInEpisodeData ultimate[4][kBuiltInSourceSlots];
	// The order colours unlock in (COLOUR_UNLOCK_ORDER, 0x04a68f40).
	// RECON: what the negative entries mean.
	int colourUnlockOrder[123];
};
NPP_LAYOUT_ASSERT(offsetof(ProfileTables, ultimate) == 0x10 * kBuiltInSourceSlots, "ProfileTables layout");
NPP_LAYOUT_ASSERT(offsetof(ProfileTables, colourUnlockOrder) == 0x20 * kBuiltInSourceSlots, "ProfileTables layout");

// clang-format off
const ProfileTables kProfileTables = {
#if NPP_2026
	{
		{{25, 5}, {120, 20}, {120, 20}, {24, 4}, {0, 0}, {0, 0}, {0, 0}, {0, 0},  {0, 0}, {0, 0}},
		{{10, 2}, {60, 10},  {24, 4},   {0, 0},  {0, 0}, {0, 0}, {0, 0}, {0, 0},  {0, 0}, {0, 0}},
		{{5, 1},  {60, 10},  {24, 4},   {0, 0},  {0, 0}, {0, 0}, {0, 0}, {0, 0},  {0, 0}, {0, 0}},
		{{0, 0},  {0, 0},    {0, 0},    {0, 0},  {0, 0}, {0, 0}, {0, 0}, {0, 0},  {0, 0}, {0, 0}},
	},
	{ //                                                          TEN++     SSS     SSS2
		{{0, 0}, {0, 0},   {0, 0},   {0, 0}, {120, 20}, {24, 4}, {0, 0}, {0, 0},  {5, 1}, {5, 1}},
		{{0, 0}, {60, 10}, {42, 7},  {0, 0}, {0, 0},    {0, 0},  {0, 0}, {30, 5}, {0, 0}, {0, 0}},
		{{0, 0}, {60, 10}, {90, 15}, {0, 0}, {0, 0},    {0, 0},  {0, 0}, {30, 5}, {0, 0}, {0, 0}},
		{{0, 0}, {0, 0},   {0, 0},   {0, 0}, {0, 0},    {0, 0},  {0, 0}, {0, 0},  {0, 0}, {0, 0}},
	},
#else
	{
		{{25, 5}, {120, 20}, {120, 20}, {24, 4}, {0, 0}, {0, 0}, {0, 0}},
		{{10, 2}, {60, 10},  {24, 4},   {0, 0},  {0, 0}, {0, 0}, {0, 0}},
		{{5, 1},  {60, 10},  {24, 4},   {0, 0},  {0, 0}, {0, 0}, {0, 0}},
		{{0, 0},  {0, 0},    {0, 0},    {0, 0},  {0, 0}, {0, 0}, {0, 0}},
	},
	{
		{{0, 0}, {0, 0},   {0, 0},   {0, 0}, {120, 20}, {24, 4}, {0, 0}},
		{{0, 0}, {60, 10}, {42, 7},  {0, 0}, {0, 0},    {0, 0},  {0, 0}},
		{{0, 0}, {60, 10}, {90, 15}, {0, 0}, {0, 0},    {0, 0},  {0, 0}},
		{{0, 0}, {0, 0},   {0, 0},   {0, 0}, {0, 0},    {0, 0},  {0, 0}},
	},
#endif
	{
		33, 16, 12, 21, -2, 41, 8, 42, -2, -1, 1, 49,
		30, -1, 45, 35, -666, 2, 11, 47, 40, 4, 34, 29,
		38, 31, 7, 37, 26, 104, 18, 13, 27, 15, 6, 28,
		10, 23, -666, 48, 19, 22, -1, 25, 32, 17, 20, 3,
		14, 43, 44, 57, 46, 9, 24, 0, 36, 50, 5, 39,
		-10, -10, 51, 96, 88, 98, 55, 99, 97, 60, 89, 109,
		107, 87, 62, 90, 54, 92, 77, 106, 78, 56, 82, 102,
		64, 68, 63, 66, 91, 65, 101, 61, 79, 75, -666, 69,
		53, 84, 110, 105, 70, 67, 83, 81, 80, 52, 86, 59,
		100, 71, 73, 93, 85, 103, 74, -666, 94, 72, 111, 76,
		58, 108, 95,
	},
};
// clang-format on

// The [mode][source] entries as the binary reads them (see ProfileTables).
inline BuiltInEpisodeData profileTableEntry(std::size_t at, unsigned int mode, unsigned int source)
{
	BuiltInEpisodeData entry;
	std::size_t slot = mode * kBuiltInSourceSlots + builtInSourceSlot(source);
#if NPP_2026
	// RECON: past the tables npp.dll's readers find unrelated data (its
	// pointers and strings); the reconstruction reads nothing there.
	if (at + slot * 4 + 4 > offsetof(ProfileTables, colourUnlockOrder)) {
		return BuiltInEpisodeData{0, 0};
	}
#endif
	std::memcpy(&entry, reinterpret_cast<const unsigned char*>(&kProfileTables) + at + slot * 4, 4);
	return entry;
}
inline BuiltInEpisodeData builtInEpisodes(unsigned int mode, unsigned int source)
{
	return profileTableEntry(offsetof(ProfileTables, builtIn), mode, source);
}
inline BuiltInEpisodeData ultimateEpisodes(unsigned int mode, unsigned int source)
{
	return profileTableEntry(offsetof(ProfileTables, ultimate), mode, source);
}

// The first level id of a mode and source (the episode and story ids are
// this / 5 and / 25). 2026 (dll 0x103c8a30): the TEN++ lists take the range
// of their mode's source 6; SSS2 follows SSS's 25 levels.
inline unsigned int firstLevelOf(unsigned int mode, unsigned int source)
{
#if NPP_2026
	if (mode == 0) {
		if (source == LEVEL_SOURCE_SSS) {
			return 3600;
		}
		if (source == LEVEL_SOURCE_SSS2) {
			return 3625;
		}
	}
	else if ((mode == 1 || mode == 2) && source == LEVEL_SOURCE_TEN) {
		return (mode * 7 + 6) * 600; // 7800, 12000
	}
#endif
	return (mode * 7 + source) * 600;
}
