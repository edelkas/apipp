#pragma once

#include "../NppVersion.h"

// Which list a level or episode belongs to, or a query reads (sent as
// `qt`). The built-in ids come in 7 sources per game mode
// (getGameModeAndLevelSourceOfLevelID). RECON: values.
//
// 2026 (TEN++, npp.dll): three more built-in sources after the search lists,
// so "none" moves from 0x25 to 0x28 (RawLevelData::reset, dll 0x1050a330).
// Their level ids take each mode's "source 6" range (firstLevelOf). RECON:
// the names of the new values (the lists' files are CT / RT, SSS, SSS2).
enum LevelSource_Enum {
	LEVEL_SOURCE_0 = 0,
	LEVEL_SOURCE_SEARCH = 0x24, // searchLevels' lists
#if NPP_2026
	LEVEL_SOURCE_TEN = 0x25,  // CT (co-op) and RT (race), the TEN++ tab
	LEVEL_SOURCE_SSS = 0x26,  // SSS (solo), the ?! tab
	LEVEL_SOURCE_SSS2 = 0x27, // SSS2 (solo), the !? tab
	LEVEL_SOURCE_NONE = 0x28, // the count; LevelQuery's default
#else
	LEVEL_SOURCE_NONE = 0x25, // the count; LevelQuery's default
#endif
};

// The built-in sources: 0..6 (2018), then 0x25..0x27 (2026). The loops over
// them step with nextBuiltInSource from 0 until kBuiltInSourceEnd.
const unsigned int kFirstExtraSource = 0x25; // 2026: the first after 0..6
#if NPP_2026
const unsigned int kBuiltInSourceEnd = LEVEL_SOURCE_NONE;
const unsigned int kBuiltInSourceSlots = 10; // the episode tables' columns
#else
const unsigned int kBuiltInSourceEnd = 7;
const unsigned int kBuiltInSourceSlots = 7;
#endif

// Whether a source is one of the built-in lists (the menus' "< 7" tests;
// 2026: also 0x25..0x27, e.g. getLevelGridHeight, dll 0x10450950).
inline bool isBuiltInSource(unsigned int source)
{
#if NPP_2026
	return source < 7 || source - kFirstExtraSource < 3;
#else
	return source < 7;
#endif
}

inline unsigned int nextBuiltInSource(unsigned int source)
{
	source++;
#if NPP_2026
	if (source > 6 && source < kFirstExtraSource) {
		source = kFirstExtraSource;
	}
#endif
	return source;
}

// The column of a built-in source in the episode tables (BuiltInEpisodes.h):
// the source itself, 2026's three extra sources after it (dll 0x1051f070).
inline unsigned int builtInSourceSlot(unsigned int source)
{
#if NPP_2026
	return source > 6 ? source - (kFirstExtraSource - 7) : source;
#else
	return source;
#endif
}
