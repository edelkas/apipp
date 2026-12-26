#pragma once

#include "../NppVersion.h"

#include <cstddef>

#include "../physics/LevelData.h"
#include "../rsblsb/SystemTime.h"
#include "LevelSource.h"
#include "Replay.h"

// A list of levels, episodes or stories, as the menus show it: one of the
// built-in lists, or a page of a server query (LevelQueryCache). Layout from
// the LevelQueryCache constructor, userLevelQueryCallback and the accessors
// of LevelQuery.cc (0x049a42d0..). RECON: names.

// An episode or story of a list (0xd8 / 0xe0 bytes). The first 0xb0 bytes are
// a RawLevelData's header, with the same defaults; the rest points at the
// entries it is made of, in the same list (loadBuiltInLevelsFromTextFile
// fills it; server lists leave it alone).
// The original name (UserProfile::addRecentlyPlayedEpisode(Episode const*)).
struct Episode {
	int id = -1;                     // +0x00
	int mode = 4;                    // +0x04
	int source = LEVEL_SOURCE_NONE;  // +0x08
	int authorId = -1;               // +0x0c
	int unknown10 = 0;               // +0x10
	rsblsb::SystemTime date = {};    // +0x14
	char title[0x81] = {};           // +0x1e
	char authorName[0x11] = {};      // +0x9f
	const RawLevelData* levels[5];   // +0xb0 not initialized
};
NPP_LAYOUT_ASSERT(sizeof(Episode) == 0xd8, "episode stride");

// The original name (UserProfile::updateCurrentStory(Story const&, ...)).
struct Story {
	int id = -1;                     // +0x00
	int mode = 4;                    // +0x04
	int source = LEVEL_SOURCE_NONE;  // +0x08
	int authorId = -1;               // +0x0c
	int unknown10 = 0;               // +0x10
	rsblsb::SystemTime date = {};    // +0x14
	char title[0x81] = {};           // +0x1e
	char authorName[0x11] = {};      // +0x9f
	const Episode* episodes[5];  // +0xb0 not initialized
	int numEpisodes;                 // +0xd8 5 for the built-in stories
};
NPP_LAYOUT_ASSERT(sizeof(Story) == 0xe0, "story stride");

// A built-in episode's name within its list: a letter and a number (the
// letter ' ' and number -1 when the id is none of them). RECON: names; the
// pair comes back in one register. getEpisodeIdString(unsigned int) 0x04ac0410
struct EpisodeId {
	char letter;
	int number;
};
// 2026 (dll 0x1051f0b0): takes a level id (the letter can name a level of
// the ? / ! / SSS lists); getEpisodeIdStringOfEpisode takes an episode's,
// as 2018's did (dll 0x1051f090 passes id * 5).
EpisodeId getEpisodeIdString(unsigned int id);
inline EpisodeId getEpisodeIdStringOfEpisode(unsigned int episode)
{
#if NPP_2026
	return getEpisodeIdString(episode * 5);
#else
	return getEpisodeIdString(episode);
#endif
}
// The argument getEpisodeIdString wants for a level.
inline unsigned int episodeIdStringArgument(unsigned int levelId)
{
#if NPP_2026
	return levelId;
#else
	return levelId / 5;
#endif
}

const int kQueryMaxStories = 120;
const int kQueryMaxEpisodes = 120;
const int kQueryMaxLevels = 600;

struct LevelQuery {
	int source = LEVEL_SOURCE_NONE;  // +0x00 LevelSource_Enum (2018: 0x25, 2026: 0x28)
	int mode = 4;                    // +0x04 GameMode_Enum, 4: none
	int type = 3;                    // +0x08 PlayingLevelType_Enum, 3: none
	int numLevels = 0;               // +0x0c
	int numEpisodes = 0;             // +0x10
	int numStories = 0;              // +0x14
	int page = 0;                    // +0x18
	int lifetime = 0;                // +0x1c seconds the list stays fresh (server lists: at least 300)
	int unknown20 = 0;               // +0x20 from the server's answer; a full page has numLevels == this (getLevel)
	int unknown24 = 0;               // +0x24 from the server's answer
	Story stories[kQueryMaxStories];       // +0x28
	Episode episodes[kQueryMaxEpisodes];   // +0x6928
	RawLevelData levels[kQueryMaxLevels];      // +0xce68
	// The levels' entity records, end to end (malloc'd for a server list,
	// new[] for a built-in one); each level's `entities` points into it.
	LevelDataEntity* entityMemory = nullptr;   // +0xc15e8
	// A search list's text. RECON: nothing writes it (see searchLevels).
	char search[0x81];                         // +0xc15f0 not initialized
	// The answer's date (a SystemTime, unaligned in the binary: kept as its
	// 10 bytes). RECON: name.
	unsigned char serverDate[10] = {};         // +0xc1671
	int index = 0;                             // +0xc167c the server slot's index (0 for built-in lists)
	int requestId = -1;                        // +0xc1680 the request that filled it

	// The i-th entry, or null outside [0, count). 0x049a42d0, 0x049a42f0,
	// 0x049a4310
	const RawLevelData* getLevel(int i) const;
	const Episode* getEpisode(int i) const;
	const Story* getStory(int i) const;
	// The unlocked level before / after level `index`, wrapping round
	// (null when there is none); its index into `*result` when `result` is
	// not null. A level is unlocked when it has progress (a non-zero state)
	// or its id is 20000 or more; the wrapped part of the search asks the
	// progress only. LevelQueryUnlocked.cpp.
	const RawLevelData* getPrevUnlockedLevel(int index, int* result) const; // 0x049a40e0
	const RawLevelData* getNextUnlockedLevel(int index, int* result) const; // 0x049a41d0
	// A random unlocked level (its index into `*result`); null unless at
	// least two are unlocked. LevelQueryUnlocked.cpp.
	const RawLevelData* getRandomUnlockedLevel(int* result) const;          // 0x049a3ff0
};
NPP_LAYOUT_ASSERT(sizeof(LevelQuery) == 0xc1688, "slot stride");
NPP_LAYOUT_ASSERT(offsetof(LevelQuery, episodes) == 0x6928, "episodes");
NPP_LAYOUT_ASSERT(offsetof(LevelQuery, levels) == 0xce68, "levels");
NPP_LAYOUT_ASSERT(offsetof(LevelQuery, entityMemory) == 0xc15e8, "entity memory");
NPP_LAYOUT_ASSERT(offsetof(LevelQuery, serverDate) == 0xc1671, "server date");
NPP_LAYOUT_ASSERT(offsetof(LevelQuery, requestId) == 0xc1680, "request id");

// Where the episode grid's cursor is in a list: a column, a row on screen
// and the rows scrolled past (levels: 5 per row). Passed by value (12
// bytes). RECON: names.
struct QueryViewData {
	int column; // +0x0
	int row;    // +0x4
	int scroll; // +0x8
};
NPP_LAYOUT_ASSERT(sizeof(QueryViewData) == 12, "QueryViewData size");

// The episode grid's geometry (LevelQuery.cc; LevelQueryGrid.cpp). The
// built-in sources (< 7) lay their episodes out in columns (the stories:
// the `stories` field of the episode tables, regular then ultimate) and
// rows (episodes / columns); a source with 6 rows or more has its last
// row apart (the X row). Sources 7..36 are user lists (5 levels a row).
// RECON: reads past the episode tables (mode 4, or sources past them)
// read the unit's next data in the original; not reproduced.
int getEpisodeGridWidth(LevelSource_Enum source, GameMode_Enum mode);              // 0x049a4330
int getEpisodeGridHeight(LevelSource_Enum source, GameMode_Enum mode, bool whole); // 0x049a4380
int getLevelGridHeight(const LevelQuery* query, bool whole);                       // 0x049a4440
int getLevelGridWidth(const LevelQuery* query, int row, bool whole);               // 0x049a4620
int getGridWidth(const LevelQuery* query, PlayingLevelType_Enum type, QueryViewData view, bool whole); // 0x049a46a0
int getGridHeight(const LevelQuery* query, PlayingLevelType_Enum type, bool whole); // 0x049a4780
// The index of the level / episode / story at `view` (-1 when outside).
int getLevelOrEpisodeIDInQuery(const LevelQuery* query, PlayingLevelType_Enum type, QueryViewData view); // 0x049a4880
const Story* getStory(const LevelQuery* query, QueryViewData view);        // 0x049a4a00
const Episode* getEpisode(const LevelQuery* query, QueryViewData view);    // 0x049a4a40
const RawLevelData* getLevel(const LevelQuery* query, QueryViewData view); // 0x049a4a90
// A level of `query`, or of the page before (index < 0) or after (past
// the end of a full page: numLevels == unknown20).
const RawLevelData* getLevel(const LevelQuery* prev, const LevelQuery* query, const LevelQuery* next,
	QueryViewData view);                                                          // 0x049a4ad0
const RawLevelData* getLevel(const LevelQuery* prev, const LevelQuery* query, const LevelQuery* next,
	int index);                                                                   // 0x049a4b50
// The view of the index-th entry: its column and row, and the scroll that
// shows it (lists scroll by 5 rows).
QueryViewData getQVD(const LevelQuery* query, PlayingLevelType_Enum type, int index, bool whole); // 0x049a4bc0
