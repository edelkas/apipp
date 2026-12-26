#pragma once

#include <cstddef>

#include "../NppVersion.h"

#include "NPPServerInterface.h"
#include "../game/LevelQuery.h"
#include "../rsblsb/Mutex.h"
#include "../rsblsb/SystemTime.h"

// The level lists the menus show (NPP/Cache/LevelQueryCache.cc): the
// built-in lists, loaded from text files at start, and up to 16 pages of
// server queries, kept for their lifetime and reused least recently used
// first. Layout from the constructor (0x049055b0) and the functions below.
// RECON: names.

// What a query reports (queryLevels and searchLevels return it, and their
// callbacks get it). RECON: names. EMPTY: the list came back without
// entries (or the search had no text); FAILED: no list (an unusable answer,
// or a source the game does not ask the server for).
enum QueryCacheStatus_Enum {
	QUERY_CACHE_REQUESTED = 0,
	QUERY_CACHE_READY = 1,
	QUERY_CACHE_EMPTY = 2,
	QUERY_CACHE_FAILED = 3,
};

typedef void (*LevelQueryCallback)(const LevelQuery* query, void* user, QueryCacheStatus_Enum status);

// The LevelSource_Enum values this file treats specially. RECON: names (the
// invalidate* functions name some groups: "my" lists 10, 12 and 13,
// favourites 14 and 15, friends 18..25, tracked 26..29, following 30 and
// 31; 32..35 are lists of one player's levels).
const int kBuiltInLevelSources = 7;   // sources below are the built-in lists
const int kLevelSourceRefused = 0x11; // never asked for
const int kLevelSourceSearch = 0x24;
// Also "none". 2026: 0x28 (the TEN++ lists are 0x25..0x27; builtIn holds 40
// sources, dll 0x103c9220), so the members after builtIn move.
#if NPP_2026
const int kLevelSourceCount = 0x28;
#else
const int kLevelSourceCount = 0x25;
#endif
const int kQueryGameModes = 4;
const int kQuerySlots = 16;
const int kBuiltInLevelIds = 20000;

class LevelQueryCache {
public:
	LevelQueryCache();  // 0x049055b0
	~LevelQueryCache(); // 0x04905d30

	// Adds the levels of Levels/<name>.txt to builtIn[source][mode] (a second
	// file extends the list), with the episodes they make and, for mode 0,
	// the stories and secrets. False when the file does not open or the list
	// holds another source or mode. 0x04905db0
	bool loadBuiltInLevelsFromTextFile(const char* name, GameMode_Enum mode, LevelSource_Enum source);
	// The secrets of a list, one line of codes per level, from
	// Levels/<fileName>; returns how many. 0x04907270
	int readSecretFlags(const char* fileName, GameMode_Enum mode, LevelSource_Enum source);

	// A list: a built-in one at once (READY, no callback); a fresh cached
	// page (READY, the callback called before returning); else the server is
	// asked (REQUESTED, the callback called from userLevelQueryCallback).
	// `out` gets the list when there is one. 0x04908610
	QueryCacheStatus_Enum queryLevels(LevelSource_Enum source, GameMode_Enum mode, PlayingLevelType_Enum type,
		unsigned int page, const LevelQuery** out, unsigned int playerId, LevelQueryCallback callback, void* user);
	// The same for a text search; EMPTY (and *out null) for no text.
	// 0x04908930
	QueryCacheStatus_Enum searchLevels(const char* text, GameMode_Enum mode, PlayingLevelType_Enum type,
		unsigned int page, const LevelQuery** out, LevelQueryCallback callback, void* user);
	// Marks matching server pages stale (they are asked for again).
	// 0x04908c00
	void invalidateQuery(LevelSource_Enum source, GameMode_Enum mode, PlayingLevelType_Enum type);

	LevelQuery builtIn[kLevelSourceCount][kQueryGameModes]; // +0x0 only the built-in sources are used
	LevelQuery queries[kQuerySlots];                         // +0x6fd06a0 server pages
	rsblsb::SystemTime created[kQuerySlots];                 // +0x7be6f20 when a page was asked for; zero: free
	rsblsb::SystemTime lastUsed[kQuerySlots];                // +0x7be6fc0

	// The request waiting for an answer (only the latest one is answered).
	LevelQueryCallback pendingCallback = nullptr;            // +0x7be7060
	void* pendingUser = nullptr;                             // +0x7be7068
	int pendingSource;                                       // +0x7be7070 not initialized
	int pendingMode;                                         // +0x7be7074
	int pendingType;                                         // +0x7be7078
	int pendingPage;                                         // +0x7be707c
	unsigned int pendingPlayerId = 0xffffffffu;              // +0x7be7080
	int pendingRequestId = -1;                               // +0x7be7084
	char pendingSearch[0x81];                                // +0x7be7088 RECON: size
	// The binary's Mutex (0x30 bytes) is here. RECON: MSVC's std::mutex is
	// larger, so the real lock is the last member and this keeps the
	// tables below at the binary's offsets.
	alignas(8) unsigned char lockSpace[0x30];               // +0x7be7110

	// Tables of the built-in levels, by level id (source * 600 + mode * 4200
	// + index in the list) or episode id (level id / 5); zeroed by the
	// constructor. RECON: names.
	unsigned int levelGold[kBuiltInLevelIds];                // +0x7be7140 its entityCounts[2]
	unsigned int episodeGold[kBuiltInLevelIds / 5];          // +0x7bfa9c0 its levels' sum
	// A level's secrets: bit masks of readSecretFlags' codes (2 = AG, all
	// gold, is always among them). RECON: a level with more than 8 writes
	// into the next level's (the binary does not check).
	unsigned int secretFlags[kBuiltInLevelIds][8];           // +0x7bfe840
	unsigned int numSecretFlags[kBuiltInLevelIds];           // +0x7c9ac40
	// What the loaders added up, for the regular files ([0]) and the second
	// ones (S2, SS2 and appended files, [1]): [0] all, [1] mode 0 (with its
	// episodes for S and S2, and the secrets), [2] mode 1, [3] mode 2, [4]
	// stories ([1] only). RECON: names; the binary adds some twice (see
	// loadBuiltInLevelsFromTextFile).
	unsigned int builtInTotals[2][5] = {};                   // +0x7cae4c0
	// (+0x7cae4e8, the binary's size, from here on the reconstruction's only)
	rsblsb::Mutex lock; // RECON: at +0x7be7110 in the binary (lockSpace)

	unsigned int& secretFlag(int levelId, int i) { return secretFlags[0][levelId * 8 + i]; }
};

// The 2018 offsets; 2026 adds the 3 sources' LevelQuery slots.
const size_t kLevelQueryCacheGrowth = (kLevelSourceCount - 0x25) * kQueryGameModes * sizeof(LevelQuery);
NPP_LAYOUT_ASSERT(offsetof(LevelQueryCache, queries) == 0x6fd06a0 + kLevelQueryCacheGrowth, "layout");
NPP_LAYOUT_ASSERT(offsetof(LevelQueryCache, lockSpace) == 0x7be7110 + kLevelQueryCacheGrowth, "layout");
NPP_LAYOUT_ASSERT(offsetof(LevelQueryCache, levelGold) == 0x7be7140 + kLevelQueryCacheGrowth, "layout");
NPP_LAYOUT_ASSERT(offsetof(LevelQueryCache, secretFlags) == 0x7bfe840 + kLevelQueryCacheGrowth, "layout");
NPP_LAYOUT_ASSERT(offsetof(LevelQueryCache, numSecretFlags) == 0x7c9ac40 + kLevelQueryCacheGrowth, "layout");
NPP_LAYOUT_ASSERT(offsetof(LevelQueryCache, builtInTotals) == 0x7cae4c0 + kLevelQueryCacheGrowth, "layout");

// The scratch buffer level blocks are inflated into (2 MB). RECON: its
// home file is unknown. 0x05069cc0
extern unsigned char working_uncompress_buffer[0x200000];

// The server's answer to queryUserLevels / searchUserLevels (`user` is the
// cache). 0x04907ae0
void userLevelQueryCallback(HtmlReturnStatus_Enum status, const rsblsb::String& answer, int requestId, void* user,
	void* data, unsigned int size);
// "YYYY?MM?DD?HH?MM" (separators not checked), or a zero time when a field
// is not two (four) digits, the year is before 2014 or a field is too large.
// Seconds and hundredths are zero. 0x049082a0 (RECON: static in the binary;
// declared here for the tests)
rsblsb::SystemTime parseDate(const char* text);
// The slot for a page: the one holding it, else a free one (not the one on
// screen), else an expired one, else
// the least recently used; its old entity memory is freed and its times
// set to `now`. 0x04907800
LevelQuery* getLevelQuerySlot(LevelQueryCache* cache, LevelSource_Enum source, GameMode_Enum mode,
	unsigned int playerId, PlayingLevelType_Enum type, int page, rsblsb::SystemTime now);
// Allocates `records` entity records for `query`, dropping least recently
// used pages while malloc fails. 0x04905200
void getEntityMemForQuery(LevelQuery* query, unsigned int records, LevelQuery* queries, rsblsb::SystemTime* created,
	rsblsb::SystemTime* lastUsed);
void* levelCacheMalloc(size_t size); // 0x049051e0
void levelCacheFree(void* p);        // 0x049051f0

// invalidateQuery for every mode and level type of a group of sources.
void invalidateFavouriteQueries(LevelQueryCache* cache); // 0x04908d60 sources 14, 15
void invalidateTrackQueries(LevelQueryCache* cache);     // 0x04908f60 26..29
void invalidateFollowingQueries(LevelQueryCache* cache); // 0x04909070 30, 31
void invalidateFriendQueries(LevelQueryCache* cache);    // 0x04909270 18..25
void invalidateMyQueries(LevelQueryCache* cache);        // 0x04909460 10, 12, 13
