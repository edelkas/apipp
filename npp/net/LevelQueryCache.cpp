#include "../NppVersion.h"
#include "LevelQueryCache.h"
#include "TextLevels.h"

#include "../game/AgeRestrict.h"
#include "../game/BuiltInEpisodes.h"
#include "../physics/external.h"
#include "../rsblsb/Compress.h"
#include "../rsblsb/File.h"
#include "../rsblsb/Log.h"
#include "../rsblsb/OpSys.h"
#include "../rsblsb/Timer.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new> // placement new
#include "../game/NPPCache.h"

unsigned char working_uncompress_buffer[0x200000];

namespace {
const int kMinServerLifetime = 300; // seconds

// The answer to a level query: this header, `count` records, then `count`
// level blocks. RECON: names.
struct QueryAnswerHeader {
	char date[0x10];       // +0x00 parseDate's format
	unsigned int count;    // +0x10 at most 500
	int page;              // +0x14
	int type;              // +0x18 PlayingLevelType_Enum, levels or episodes
	unsigned int source;   // +0x1c 7..36
	unsigned int mode;     // +0x20 0..3
	int lifetime;          // +0x24 seconds
	int unknown28;         // +0x28
	int unknown2c;         // +0x2c
};
NPP_LAYOUT_ASSERT(sizeof(QueryAnswerHeader) == 0x30, "records start at +0x30");

struct QueryAnswerRecord {
	unsigned int id;        // +0x00
	unsigned int authorId;  // +0x04
	char authorName[0x10];  // +0x08 not terminated
	int unknown18;          // +0x18
	char date[0x10];        // +0x1c
};
NPP_LAYOUT_ASSERT(sizeof(QueryAnswerRecord) == 0x2c, "record stride");

// A level block: a compressed level (setupLevelBlockData's layout) and the
// number of its entity records. `size` counts from the block's start, but
// the whole of it is handed to the inflater from +6. RECON: names.
struct QueryAnswerBlockHead {
	unsigned int size;           // +0x00
	unsigned short entities;     // +0x04
};
const int kBlockData = 6;

rsblsb::SystemTime now()
{
	rsblsb::SystemTime time = {};
	rsblsb::shared::global_opsys->getSystemTime(time);
	return time;
}

bool isZero(const rsblsb::SystemTime& t)
{
	return t.year == 0 && t.month == 0 && t.day == 0 && t.hour == 0 && t.minute == 0 && t.second == 0 &&
		t.hundredths == 0;
}

// RECON: the binary value-initializes a temporary LevelQuery (zeroes, then
// the member defaults) and copies it over; done in place here, as the
// temporary would take 0xc1688 bytes of stack.
void clearQuery(LevelQuery& query)
{
	std::memset(static_cast<void*>(&query), 0, sizeof(query));
	new (&query) LevelQuery();
}

// Two digits at text[0..1] as a number, or -1.
int twoDigits(const char* text)
{
	if (!rsblsb::String::isCharValidDigit(text[0]) || !rsblsb::String::isCharValidDigit(text[1])) {
		return -1;
	}
	char digits[3] = {text[0], text[1], 0};
	return std::atoi(digits);
}

// Fills the level list of `slot` from the records and blocks; false when
// the answer is malformed.
bool readLevels(LevelQuery* slot, LevelQueryCache* cache, const unsigned char* data, unsigned int size)
{
	const QueryAnswerHeader* header = reinterpret_cast<const QueryAnswerHeader*>(data);
	const unsigned int count = header->count;
	long long length = static_cast<int>(size);

	slot->numLevels = 0;
	const unsigned char* at = data + sizeof(QueryAnswerHeader);
	for (unsigned int i = 0; i < count; i++, at += sizeof(QueryAnswerRecord)) {
		if (slot->numLevels >= kQueryMaxLevels) {
			return false;
		}
		// RECON: the binary checks each field it reads; together the checks
		// require the record to end before the answer does.
		if ((at - data) + static_cast<long long>(sizeof(QueryAnswerRecord)) >= length) {
			return false;
		}
		const QueryAnswerRecord* record = reinterpret_cast<const QueryAnswerRecord*>(at);
		char authorName[0x11];
		std::memcpy(authorName, record->authorName, 0x10);
		authorName[0x10] = 0;

		RawLevelData& level = slot->levels[slot->numLevels++];
		level.id = static_cast<int>(record->id);
		level.authorId = static_cast<int>(record->authorId);
		rsblsb::String::strncpy(level.authorName, authorName, 0x10);
		level.source = slot->source;
		level.unknown10 = record->unknown18;
		level.date = parseDate(record->date);
		if (isZero(level.date)) {
			return false;
		}
	}

	// The blocks: first their entity records in all, ...
	const unsigned char* blocks = at;
	unsigned int records = 0;
	at = blocks;
	for (unsigned int i = 0; i < count; i++) {
		const QueryAnswerBlockHead* block = reinterpret_cast<const QueryAnswerBlockHead*>(at);
		if (at - data > length - 2 || block->size < 2 ||
			(at - data) + kBlockData > static_cast<int>(size + kBlockData - block->size)) {
			return false;
		}
		records += block->entities;
		at += block->size;
	}
	if (records >= count * 0xffffu) {
		return false;
	}
	getEntityMemForQuery(slot, records, cache->queries, cache->created, cache->lastUsed);
	if (slot->entityMemory == nullptr) {
		return false;
	}

	// ... then each level.
	unsigned char* level0 = working_uncompress_buffer;
	unsigned int used = 0;
	at = blocks;
	for (unsigned int i = 0; i < count; i++) {
		const QueryAnswerBlockHead* block = reinterpret_cast<const QueryAnswerBlockHead*>(at);
		unsigned int entities = block->entities;
		if (at - data > length - kBlockData || block->size < 2 ||
			(at - data) + kBlockData > static_cast<int>(size + kBlockData - block->size)) {
			return false;
		}
		int n = rsblsb::uncompressBytesNoMalloc(at + kBlockData, static_cast<int>(block->size), level0,
			sizeof(working_uncompress_buffer));
		if (n < 0 || n < 0xb0) {
			return false;
		}
		RawLevelData& level = slot->levels[i];
		std::memcpy(&level.mode, level0 + 4, sizeof(level.mode));
		std::strncpy(level.title, reinterpret_cast<const char*>(level0 + 0x1e), 0x20);
		if (n < 0x476) {
			return false;
		}
		std::memcpy(level.tiles, level0 + 0xb0, sizeof(level.tiles));
		if (n < 0x4c6) {
			return false;
		}
		std::memcpy(level.entityCounts, level0 + 0x476, sizeof(level.entityCounts));
		if (entities + used > records || static_cast<long long>(entities) * 5 + 0x4c6 > n) {
			return false;
		}
		at += block->size;
		LevelDataEntity* entityRecords = slot->entityMemory + used;
		level.entities = entityRecords;
		std::memcpy(entityRecords, level0 + 0x4c6, entities * sizeof(LevelDataEntity));
		used += entities;
	}
	return true;
}

// The list an answer fills, or null when it is unusable.
LevelQuery* readAnswer(LevelQueryCache* cache, int requestId, const unsigned char* data, unsigned int size,
	rsblsb::SystemTime time)
{
	const QueryAnswerHeader* header = reinterpret_cast<const QueryAnswerHeader*>(data);
	rsblsb::SystemTime date = parseDate(header->date);
	if (isZero(date)) {
		return nullptr;
	}
	unsigned int count = header->count;
	if (count > 500 || header->source - kBuiltInLevelSources > 0x1d || header->mode > 3) {
		return nullptr;
	}
	if (header->type != PLAYING_LEVEL_TYPE_LEVEL && header->type != PLAYING_LEVEL_TYPE_EPISODE) {
		return nullptr;
	}
	if (count == 0) {
		return nullptr;
	}
	// One player's levels: the slot is told whose (the first record's
	// author).
	unsigned int playerId = 0xffffffffu;
	if ((header->source & ~1u) == 0x20 && header->type == PLAYING_LEVEL_TYPE_LEVEL) {
		if (static_cast<int>(size + 4) < 0x30) {
			return nullptr;
		}
		playerId = reinterpret_cast<const QueryAnswerRecord*>(data + sizeof(QueryAnswerHeader))->authorId;
	}

	LevelQuery* slot = getLevelQuerySlot(cache, static_cast<LevelSource_Enum>(header->source),
		static_cast<GameMode_Enum>(header->mode), playerId, static_cast<PlayingLevelType_Enum>(header->type),
		header->page, time);
	std::memcpy(slot->serverDate, &date, sizeof(slot->serverDate));
	slot->lifetime = header->lifetime < kMinServerLifetime ? kMinServerLifetime : header->lifetime;
	slot->unknown20 = header->unknown28;
	slot->unknown24 = header->unknown2c;
	// RECON: only level lists are read; an episode list keeps the slot's old
	// entries and counts.
	bool ok = slot->type != PLAYING_LEVEL_TYPE_LEVEL || readLevels(slot, cache, data, size);
	slot->requestId = requestId;
	if (!ok) {
		std::free(slot->entityMemory);
		slot->entityMemory = nullptr;
		cache->created[slot->index] = rsblsb::SystemTime();
		cache->lastUsed[slot->index] = rsblsb::SystemTime();
		return nullptr;
	}
	return slot;
}

QueryCacheStatus_Enum statusOf(HtmlReturnStatus_Enum status, const LevelQuery* query)
{
	if (status != HTML_RETURN_OK) {
		return QUERY_CACHE_FAILED;
	}
	if (query == nullptr) {
		return QUERY_CACHE_EMPTY;
	}
	if (query->type == PLAYING_LEVEL_TYPE_EPISODE) {
		return query->numEpisodes > 0 ? QUERY_CACHE_READY : QUERY_CACHE_EMPTY;
	}
	if (query->type == PLAYING_LEVEL_TYPE_LEVEL) {
		return query->numLevels > 0 ? QUERY_CACHE_READY : QUERY_CACHE_EMPTY;
	}
	return QUERY_CACHE_EMPTY;
}

void invalidateAll(LevelQueryCache* cache, LevelSource_Enum source)
{
	for (int mode = 0; mode < kQueryGameModes; mode++) {
		for (int type = PLAYING_LEVEL_TYPE_LEVEL; type <= PLAYING_LEVEL_TYPE_STORY; type++) {
			cache->invalidateQuery(source, static_cast<GameMode_Enum>(mode), static_cast<PlayingLevelType_Enum>(type));
		}
	}
}

// The text levels (N's format) are decoded by TextLevels.cpp.
using namespace text_levels;
// Episodes and stories of each mode and built-in source: {episodes,
// stories}. Only the story counts are used; the ULTIMATE table is used for
// the second files (S2, SS2, appended files). 0x04b500d0, 0x04b50060
struct EpisodeCounts {
	unsigned short episodes;
	unsigned short stories;
};
const EpisodeCounts BUILT_IN_EPISODE_DATA[kQueryGameModes][kBuiltInLevelSources] = {
	{{25, 5}, {120, 20}, {120, 20}, {24, 4}, {0, 0}, {0, 0}, {0, 0}},
	{{10, 2}, {60, 10}, {24, 4}, {0, 0}, {0, 0}, {0, 0}, {0, 0}},
	{{5, 1}, {60, 10}, {24, 4}, {0, 0}, {0, 0}, {0, 0}, {0, 0}},
	{{0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}},
};
const EpisodeCounts ULTIMATE_EPISODE_DATA[kQueryGameModes][kBuiltInLevelSources] = {
	{{0, 0}, {0, 0}, {0, 0}, {0, 0}, {120, 20}, {24, 4}, {0, 0}},
	{{0, 0}, {60, 10}, {42, 7}, {0, 0}, {0, 0}, {0, 0}, {0, 0}},
	{{0, 0}, {60, 10}, {90, 15}, {0, 0}, {0, 0}, {0, 0}, {0, 0}},
	{{0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}},
};
const char* const kMetanetSoftware = "Metanet Software";

void invalidateRange(LevelQueryCache* cache, int first, int last)
{
	// RECON: the binary unrolls this, sources inside modes; the order does
	// not matter.
	for (int source = first; source <= last; source++) {
		invalidateAll(cache, static_cast<LevelSource_Enum>(source));
	}
}
} // namespace

LevelQueryCache::LevelQueryCache()
{
	for (int i = 0; i < kQuerySlots; i++) {
		clearQuery(queries[i]);
		queries[i].index = i;
	}
	std::memset(created, 0, sizeof(created));
	std::memset(lastUsed, 0, sizeof(lastUsed));
	std::memset(levelGold, 0, sizeof(levelGold));
	std::memset(episodeGold, 0, sizeof(episodeGold));
	std::memset(secretFlags, 0, sizeof(secretFlags));
	std::memset(numSecretFlags, 0, sizeof(numSecretFlags));
	for (int source = 0; source < kLevelSourceCount; source++) {
		std::memset(static_cast<void*>(builtIn[source]), 0, sizeof(builtIn[source]));
		for (int mode = 0; mode < kQueryGameModes; mode++) {
			LevelQuery& query = builtIn[source][mode];
			query.source = kLevelSourceCount;
			query.mode = 4;
			query.type = 3;
			query.requestId = 0;
		}
	}
}

LevelQueryCache::~LevelQueryCache()
{
	for (int source = 0; source < kLevelSourceCount; source++) {
		for (int mode = 0; mode < kQueryGameModes; mode++) {
			delete[] builtIn[source][mode].entityMemory;
		}
	}
}

QueryCacheStatus_Enum LevelQueryCache::queryLevels(LevelSource_Enum source, GameMode_Enum mode,
	PlayingLevelType_Enum type, unsigned int page, const LevelQuery** out, unsigned int playerId,
	LevelQueryCallback callback, void* user)
{
	if (isBuiltInSource(static_cast<unsigned int>(source))) { // 2026: and TEN++ (dll 0x103ca480)
		if (out != nullptr) {
			*out = &builtIn[source][mode];
		}
		return QUERY_CACHE_READY;
	}
	if (static_cast<int>(source) == kLevelSourceRefused || isAgeRestricted(AGE_RESTRICT_USER_LEVELS)) {
		return QUERY_CACHE_FAILED;
	}

	rsblsb::SystemTime time = now();
	lock.lock();
	for (int i = 0; i < kQuerySlots; i++) {
		LevelQuery& query = queries[i];
		if (isZero(created[i]) || query.source != source || query.mode != mode || query.type != type ||
			query.page != static_cast<int>(page)) {
			continue;
		}
		// One player's levels (sources 32..35) must be that player's.
		if ((source & ~3) == 0x20) {
			if (type == PLAYING_LEVEL_TYPE_EPISODE &&
				(query.numEpisodes <= 0 || static_cast<unsigned int>(query.episodes[0].authorId) != playerId)) {
				continue;
			}
			if (type == PLAYING_LEVEL_TYPE_LEVEL &&
				(query.numLevels <= 0 || static_cast<unsigned int>(query.levels[0].authorId) != playerId)) {
				continue;
			}
		}
		if (rsblsb::getTotalSecondDelta(time, created[i]) < query.lifetime) {
			lastUsed[i] = time;
			if (out != nullptr) {
				*out = &query;
			}
			if (callback != nullptr) {
				callback(out != nullptr ? *out : nullptr, user, QUERY_CACHE_READY);
			}
			lock.unlock();
			return QUERY_CACHE_READY;
		}
	}

	pendingCallback = callback;
	pendingUser = user;
	pendingSource = source;
	pendingMode = mode;
	pendingType = type;
	pendingPage = static_cast<int>(page);
	pendingPlayerId = playerId;
	pendingSearch[0] = 0;
	lock.unlock();
	// RECON: asked after unlocking (searchLevels asks before).
	pendingRequestId = server_interface->queryUserLevels(mode, source, type, playerId, static_cast<int>(page),
		userLevelQueryCallback, this);
	return QUERY_CACHE_REQUESTED;
}

QueryCacheStatus_Enum LevelQueryCache::searchLevels(const char* text, GameMode_Enum mode, PlayingLevelType_Enum type,
	unsigned int page, const LevelQuery** out, LevelQueryCallback callback, void* user)
{
	if (text == nullptr || rsblsb::String::strnlen(text, 0x80) == 0 || isAgeRestricted(AGE_RESTRICT_USER_LEVELS)) {
		*out = nullptr;
		return QUERY_CACHE_EMPTY;
	}

	rsblsb::SystemTime time = now();
	lock.lock();
	QueryCacheStatus_Enum result = QUERY_CACHE_REQUESTED;
	int i = 0;
	for (; i < kQuerySlots; i++) {
		LevelQuery& query = queries[i];
		// RECON: query.search is never written, so this never matches.
		if (!isZero(created[i]) && query.source == kLevelSourceSearch && query.mode == mode && query.type == type &&
			query.page == static_cast<int>(page) && rsblsb::String::strncmp(query.search, text, 0x80) == 0 &&
			rsblsb::getTotalSecondDelta(time, created[i]) < query.lifetime) {
			lastUsed[i] = time;
			if (out != nullptr) {
				*out = &query;
			}
			result = QUERY_CACHE_READY;
			if (callback != nullptr) {
				callback(out != nullptr ? *out : nullptr, user, QUERY_CACHE_READY);
			}
			break;
		}
	}
	if (i == kQuerySlots) {
		pendingCallback = callback;
		pendingUser = user;
		pendingSource = kLevelSourceSearch;
		pendingMode = mode;
		pendingType = type;
		pendingPage = static_cast<int>(page);
		pendingPlayerId = 0xffffffffu;
		rsblsb::String::strncpy(pendingSearch, text, 0x80);
		pendingRequestId = server_interface->searchUserLevels(mode, type, text, static_cast<int>(page),
			userLevelQueryCallback, this);
	}
	lock.unlock();
	return result;
}

void LevelQueryCache::invalidateQuery(LevelSource_Enum source, GameMode_Enum mode, PlayingLevelType_Enum type)
{
	lock.lock();
	for (int i = 0; i < kQuerySlots; i++) {
		LevelQuery& query = queries[i];
		if (isZero(created[i]) || query.source != source || query.mode != mode || query.type != type) {
			continue;
		}
		created[i] = rsblsb::SystemTime();
		// The list on screen keeps its entities.
		if (&query != npp_cache->viewedQuery) {
			std::free(queries[query.index].entityMemory);
			queries[query.index].entityMemory = nullptr;
		}
	}
	lock.unlock();
}

void userLevelQueryCallback(HtmlReturnStatus_Enum status, const rsblsb::String&, int requestId, void* user,
	void* data, unsigned int size)
{
	LevelQueryCache* cache = static_cast<LevelQueryCache*>(user);
	rsblsb::SystemTime time = now();
	cache->lock.lock();
	LevelQuery* result = nullptr;
	if (status == HTML_RETURN_OK && size >= 0x24) {
		result = readAnswer(cache, requestId, static_cast<const unsigned char*>(data), size, time);
	}
	if (cache->pendingCallback != nullptr && cache->pendingRequestId == requestId) {
		LevelQueryCallback callback = cache->pendingCallback;
		void* callbackUser = cache->pendingUser;
		cache->pendingRequestId = -1;
		cache->pendingCallback = nullptr;
		cache->pendingUser = nullptr;
		cache->pendingSource = kLevelSourceCount;
		cache->pendingMode = 4;
		cache->pendingType = 3;
		cache->pendingPage = -1;
		cache->pendingPlayerId = 0xffffffffu;
		callback(result, callbackUser, statusOf(status, result));
	}
	cache->lock.unlock();
}

rsblsb::SystemTime parseDate(const char* text)
{
	rsblsb::SystemTime none = {};
	char year[5] = {text[0], text[1], text[2], text[3], 0};
	for (int i = 0; i < 4; i++) {
		if (!rsblsb::String::isCharValidDigit(year[i])) {
			return none;
		}
	}
	rsblsb::SystemTime date = {};
	date.year = static_cast<short>(std::atoi(year));
	if (date.year < 2014) {
		return none;
	}
	// Each field as a byte, checked unsigned.
	int month = twoDigits(text + 5);
	if (month < 0 || static_cast<unsigned char>(month) > 12) {
		return none;
	}
	int day = twoDigits(text + 8);
	if (day < 0 || static_cast<unsigned char>(day) > 31) {
		return none;
	}
	int hour = twoDigits(text + 11);
	if (hour < 0 || static_cast<unsigned char>(hour) > 24) {
		return none;
	}
	int minute = twoDigits(text + 14);
	if (minute < 0 || static_cast<unsigned char>(minute) > 60) {
		return none;
	}
	date.month = static_cast<signed char>(month);
	date.day = static_cast<signed char>(day);
	date.hour = static_cast<signed char>(hour);
	date.minute = static_cast<signed char>(minute);
	return date;
}

LevelQuery* getLevelQuerySlot(LevelQueryCache* cache, LevelSource_Enum source, GameMode_Enum mode,
	unsigned int playerId, PlayingLevelType_Enum type, int page, rsblsb::SystemTime time)
{
	LevelQuery* slot = nullptr;
	// The page already held, unless it holds another player's levels.
	for (int i = 0; i < kQuerySlots && slot == nullptr; i++) {
		LevelQuery& query = cache->queries[i];
		if (query.source != source || query.mode != mode || query.type != type || query.page != page) {
			continue;
		}
		if (playerId != 0xffffffffu) {
			if (type == PLAYING_LEVEL_TYPE_EPISODE) {
				if (query.numEpisodes > 0 && static_cast<unsigned int>(query.episodes[0].authorId) != playerId) {
					continue;
				}
			}
			else if (type == PLAYING_LEVEL_TYPE_LEVEL && query.numLevels > 0 &&
				static_cast<unsigned int>(query.levels[0].authorId) != playerId) {
				continue;
			}
		}
		slot = &query;
	}
	// The first free page, unless it is the one on screen ...
	for (int i = 0; i < kQuerySlots && slot == nullptr; i++) {
		LevelQuery& query = cache->queries[i];
		if (isZero(cache->created[i]) && &query != npp_cache->viewedQuery) {
			if (query.entityMemory != nullptr) {
				std::free(cache->queries[query.index].entityMemory);
				cache->queries[query.index].entityMemory = nullptr;
			}
			slot = &query;
		}
	}
	if (slot == nullptr) {
		// ... else the first expired one ...
		for (int i = 0; i < kQuerySlots && slot == nullptr; i++) {
			if (rsblsb::getTotalSecondDelta(time, cache->created[i]) > cache->queries[i].lifetime) {
				slot = &cache->queries[i];
			}
		}
	}
	if (slot == nullptr) {
		// ... else the least recently used.
		int oldest = 0;
		int oldestAge = rsblsb::getTotalMinuteDelta(time, cache->lastUsed[0]);
		for (int i = 1; i < kQuerySlots; i++) {
			int age = rsblsb::getTotalMinuteDelta(time, cache->lastUsed[i]);
			if (age > oldestAge) {
				oldest = i;
				oldestAge = age;
			}
		}
		slot = &cache->queries[oldest];
	}

	LevelQuery& held = cache->queries[slot->index];
	std::free(held.entityMemory);
	held.entityMemory = nullptr;
	slot->source = source;
	slot->mode = mode;
	slot->type = type;
	slot->page = page;
	cache->created[slot->index] = time;
	cache->lastUsed[slot->index] = time;
	return slot;
}

void getEntityMemForQuery(LevelQuery* query, unsigned int records, LevelQuery* queries, rsblsb::SystemTime* created,
	rsblsb::SystemTime* lastUsed)
{
	rsblsb::SystemTime time = now();
	for (int attempt = 0; attempt < 17; attempt++) {
		if (query->entityMemory != nullptr) {
			return;
		}
		query->entityMemory = static_cast<LevelDataEntity*>(std::malloc(static_cast<size_t>(records) * 5));
		if (query->entityMemory != nullptr) {
			continue;
		}
		// Out of memory: drop the page used longest ago and try again.
		int victim = -1;
		int victimAge = -1;
		for (int i = 0; i < kQuerySlots; i++) {
			if (isZero(lastUsed[i])) {
				continue;
			}
			int age = rsblsb::getTotalMinuteDelta(time, lastUsed[i]);
			if (victimAge < age || victimAge == -1) {
				victim = i;
				victimAge = age;
			}
		}
		if (victim == -1) {
			return;
		}
		std::free(queries[victim].entityMemory);
		// RECON: this also sets the page's index to 0.
		clearQuery(queries[victim]);
		created[victim] = rsblsb::SystemTime();
		lastUsed[victim] = rsblsb::SystemTime();
	}
}

void* levelCacheMalloc(size_t size)
{
	return std::malloc(size);
}

void levelCacheFree(void* p)
{
	std::free(p);
}

void invalidateFavouriteQueries(LevelQueryCache* cache)
{
	invalidateRange(cache, 14, 15);
}

void invalidateTrackQueries(LevelQueryCache* cache)
{
	invalidateRange(cache, 26, 29);
}

void invalidateFollowingQueries(LevelQueryCache* cache)
{
	invalidateRange(cache, 30, 31);
}

void invalidateFriendQueries(LevelQueryCache* cache)
{
	invalidateRange(cache, 18, 25);
}

void invalidateMyQueries(LevelQueryCache* cache)
{
	invalidateAll(cache, static_cast<LevelSource_Enum>(10));
	invalidateAll(cache, static_cast<LevelSource_Enum>(12));
	invalidateAll(cache, static_cast<LevelSource_Enum>(13));
}

int LevelQueryCache::readSecretFlags(const char* fileName, GameMode_Enum mode, LevelSource_Enum source)
{
	rsblsb::File file;
	rsblsb::FileSystem* files = rsblsb::shared::global_filesystem;
	files->openFile(file, files->combinePaths(rsblsb::String("Levels"), rsblsb::String(fileName)),
		rsblsb::FILE_ACCESS_READ);
	int secrets = 0;
	if (!file.isOpen()) {
		return secrets;
	}
	unsigned int length = file.getLength();
	const char* text = file.readEntireFileIntoBuffer();
	int line = -1;
	int levelIndex = 0;
	const char* at = text;
	bool more = true;
	while (more && at - text < static_cast<long long>(length)) {
		const char* end = nullptr;
		more = false;
		if (at != nullptr) {
			more = true;
			end = at;
			while (*end != 0 && !rsblsb::String::isCharNewLine(*end)) {
				end++;
			}
		}
		int size = static_cast<int>(reinterpret_cast<uintptr_t>(end)) - static_cast<int>(reinterpret_cast<uintptr_t>(at));
		if (size > 0) {
			char codes[0xc8]; // RECON: the binary does not check a longer line either
			rsblsb::String::strncpy(codes, at, size);
			line++;
			// source * 600 + mode * 4200, or 2026's ranges for SSS, SSS2 and
			// TEN++ (npp.dll 0x103ca780 inlines firstLevelOf).
			int level = static_cast<int>(firstLevelOf(mode, source)) + levelIndex++;
			// Each code is N (no) or A (all) and what: G gold, T, O, C, E;
			// spaces separate the secrets.
			char state = 0;
			for (int i = 0; i < size; i++) {
				char c = codes[i];
				if (rsblsb::String::isCharSpace(c)) {
					numSecretFlags[level]++;
					secrets++;
					continue; // RECON: the state survives a space
				}
				if (state == 0) {
					if (c == 'A' || c == 'a') {
						state = 'a';
					}
					else if (c == 'N' || c == 'n') {
						state = 'n';
					}
					else {
						std::printf("SECRET FLAG(%d): %c\n", line, c);
					}
					continue;
				}
				unsigned int no = 0;
				unsigned int all = 0;
				switch (c) {
				case 'G': case 'g': no = 0x4; all = 0x2; break;
				case 'T': case 't': no = 0x10; all = 0x8; break;
				case 'O': case 'o': no = 0x40; all = 0x20; break;
				case 'C': case 'c': no = 0x100; all = 0x80; break;
				case 'E': case 'e': no = 0x400; all = 0x200; break;
				default: break;
				}
				if (no != 0) {
					secretFlag(level, static_cast<int>(numSecretFlags[level])) |= state == 'n' ? no : all;
				}
				state = 0;
			}
			// Every level also has the all-gold secret, after the listed ones.
			unsigned int listed = numSecretFlags[level];
			secrets++;
			numSecretFlags[level] = listed + 2;
			secretFlag(level, static_cast<int>(listed) + 1) = 2;
		}
		at = end + 1;
	}
	return secrets;
}

bool LevelQueryCache::loadBuiltInLevelsFromTextFile(const char* name, GameMode_Enum mode, LevelSource_Enum source)
{
	rsblsb::File file;
	rsblsb::FileSystem* files = rsblsb::shared::global_filesystem;
	files->openFile(file, files->combinePaths(rsblsb::String("Levels"), rsblsb::String(name)) + ".txt",
		rsblsb::FILE_ACCESS_READ);
	now(); // RECON: read and not used

	LevelQuery& query = builtIn[source][mode];
	if (query.source == kLevelSourceCount && query.mode == 4) {
		query.source = source;
		query.mode = mode;
	}
	else if (query.source != static_cast<int>(source)) {
		rsblsb::__RSBLSB_LOG_ERROR("Tried to combine files with different level sources");
		return false;
	}
	else if (query.mode != static_cast<int>(mode)) {
		rsblsb::__RSBLSB_LOG_ERROR("Tried to combine files with different game modes");
		return false;
	}
	// A second file for the list (or one of the second sets, S2 and SS2).
	const bool second = query.numLevels != 0 || source == 4 || source == 5;

	int secrets = 0;
	if (mode == 0) {
		switch (static_cast<int>(source)) {
		case 1: secrets = readSecretFlags("Scodes.txt", GAME_MODE_0, source); break;
		case 3: secrets = readSecretFlags("SScodes.txt", GAME_MODE_0, source); break;
		case 4: secrets = readSecretFlags("S2codes.txt", GAME_MODE_0, source); break;
		case 5: secrets = readSecretFlags("SS2codes.txt", GAME_MODE_0, source); break;
#if NPP_2026
		case LEVEL_SOURCE_SSS: secrets = readSecretFlags("SSScodes.txt", GAME_MODE_0, source); break;
		case LEVEL_SOURCE_SSS2: secrets = readSecretFlags("SSS2codes.txt", GAME_MODE_0, source); break;
#endif
		default: break;
		}
	}

	if (!file.isOpen()) {
		rsblsb::__RSBLSB_LOG_ERROR("Unable to load text levels from file: file: %s", file.getFilename().c_str());
		return false;
	}
	rsblsb::Timer timer;
	timer.start();
	unsigned char* level = static_cast<unsigned char*>(std::malloc(0x8000));
	rsblsb::__RSBLSB_LOG_NORMAL("Loading built-in levels from file: %s", name);
	unsigned int length = file.getLength();
	char* text = new char[length + 1];
	file.readEntireFileIntoBuffer(text);

	// First the entity records of all the levels, ...
	unsigned int records = 0;
	for (const char* dollar = nextLevel(text); dollar != nullptr;) {
		TextLevel at = textLevelAt(dollar);
		decodeLevel(at, level);
		records += countRecords(level);
		dollar = nextLevel(at.end);
	}

	// ... for the list's entity memory (copied over for a second file).
	const int firstId = static_cast<int>(firstLevelOf(mode, source));
	int levelId;
	LevelDataEntity* cursor;
	if (query.entityMemory == nullptr) {
		query.entityMemory = new LevelDataEntity[records]; // empty records (LevelDataEntity())
		cursor = query.entityMemory;
		levelId = firstId;
	}
	else {
		// RECON: the records in use are taken to end at the last level's last
		// one, counted from its entityCounts (doubling 6 and 8, as
		// countLevelRecords does); the binary keeps the count to 16 bits.
		LevelDataEntity* old = query.entityMemory;
		const RawLevelData& last = query.levels[query.numLevels - 1];
		unsigned int lastRecords = 0;
		for (int type = 0; type < kNumLevelEntityTypes; type++) {
			lastRecords += last.entityCounts[type];
			if (type == 6 || type == 8) {
				lastRecords += last.entityCounts[type];
			}
		}
		long long kept = (last.entities + static_cast<unsigned short>(lastRecords)) - 1 - old;
		size_t count = records + static_cast<size_t>(kept);
		LevelDataEntity* memory = new LevelDataEntity[count];
		query.entityMemory = memory;
		for (int i = 0; i < static_cast<int>(kept); i++) {
			memory[i] = old[i];
		}
		for (int i = 0; i < query.numLevels; i++) {
			query.levels[i].entities = memory + (query.levels[i].entities - old);
		}
		for (int e = 0; e < query.numEpisodes; e++) {
			for (int k = 0; k < 5; k++) {
				query.episodes[e].levels[k] = &query.levels[5 * e + k];
			}
		}
		levelId = query.numLevels + firstId;
		cursor = memory + kept;
		delete[] old;
	}

	// Then the levels.
	const int startId = levelId;
	int loaded = 0;
	for (const char* dollar = nextLevel(text); dollar != nullptr;) {
		TextLevel at = textLevelAt(dollar);
		decodeLevel(at, level);
		RawLevelData& entry = query.levels[query.numLevels];
		entry.reset();
		query.numLevels++;
		entry.id = levelId++;
		entry.mode = mode;
		entry.source = 1; // RECON: 1 for every built-in level
		entry.authorId = 0;
		entry.unknown10 = 0;
		entry.date = rsblsb::SystemTime();
		size_t titleLength = static_cast<unsigned int>(at.titleEnd - at.title);
		std::memcpy(entry.title, at.title, titleLength);
		entry.title[titleLength] = 0;
		rsblsb::String::strncpy(entry.authorName, kMetanetSoftware, 0x10);
		loaded++;
		std::memcpy(entry.tiles, level, sizeof(entry.tiles));
		entry.entityCounts[kExitSwitch] = 0;
		entry.entityCounts[kLockedDoorSwitch] = 0;
		entry.entityCounts[kTrapDoorSwitch] = 0;
		for (int type = 30; type < kNumLevelEntityTypes; type++) {
			entry.entityCounts[type] = 0;
		}
		entry.entities = cursor;
		cursor += readEntities(level, entry, cursor);
		dollar = nextLevel(at.end);
	}
	delete[] text;

	// Every 5 levels make an episode.
	const int newEpisodes = loaded / 5;
	if (loaded >= 5) {
		unsigned int episodeId = static_cast<unsigned int>(startId) / 5;
		for (int e = query.numEpisodes; e < query.numEpisodes + newEpisodes; e++, episodeId++) {
			Episode& episode = query.episodes[e];
			episode.id = static_cast<int>(episodeId);
			episode.mode = mode;
			episode.source = 1;
			episode.authorId = 0;
			episode.unknown10 = 0;
			episode.date = rsblsb::SystemTime();
			// RECON: numbered from twice the episodes already there.
			std::snprintf(episode.title, sizeof(episode.title), "Episode %02d", query.numEpisodes + e);
			std::memcpy(episode.authorName, kMetanetSoftware, 0x10);
			episode.authorName[0x10] = 0;
			episodeGold[episode.id] = 0;
			for (int k = 0; k < 5; k++) {
				const RawLevelData& entry = query.levels[5 * e + k];
				episode.levels[k] = &entry;
				levelGold[entry.id] = entry.entityCounts[2];
				episodeGold[episode.id] += entry.entityCounts[2];
			}
		}
	}
	query.numEpisodes += newEpisodes;

	// Mode 0 lists of sources 0, 1, 2 and 4 group their episodes into
	// stories of 5.
	int newStories = 0;
	if (mode == 0 && static_cast<unsigned int>(source) <= 4 && source != 3) {
		const EpisodeCounts& counts = (second ? ULTIMATE_EPISODE_DATA : BUILT_IN_EPISODE_DATA)[mode][source];
		newStories = counts.stories;
		unsigned int storyId = static_cast<unsigned int>(startId) / 25;
		for (int s = 0; s < newStories; s++) {
			Story& story = query.stories[query.numStories + s];
			story.id = static_cast<int>(storyId) + s;
			story.mode = 0;
			story.source = 1;
			story.authorId = 0;
			story.unknown10 = 0;
			story.date = rsblsb::SystemTime();
			// RECON: numbered from twice the stories already there.
			std::snprintf(story.title, sizeof(story.title), "Hardcore Story %02d", 2 * query.numStories + s);
			std::memcpy(story.authorName, kMetanetSoftware, 0x10);
			story.authorName[0x10] = 0;
			// RECON: always from the list's first episodes.
			for (int k = 0; k < 5; k++) {
				story.episodes[k] = &query.episodes[5 * s + k];
			}
			story.numEpisodes = 5;
		}
		query.numStories += newStories;
	}

	unsigned int* totals = builtInTotals[second ? 1 : 0];
	// 2026 (dll 0x103c9220): the co-op TEN++ list is like co-op source 1
	// here; the TEN++ lists add nothing to the totals (so the profile
	// page's completion leaves them out); a story counts 2, not 3.
	bool coopAllGold = source == 1 && mode == 1;
#if NPP_2026
	coopAllGold = coopAllGold || (source == LEVEL_SOURCE_TEN && mode == 1);
	const bool counted = source != LEVEL_SOURCE_TEN && source != LEVEL_SOURCE_SSS && source != LEVEL_SOURCE_SSS2;
	const int kStoryPoints = 2;
#else
	const bool counted = true;
	const int kStoryPoints = 3;
#endif
	if (mode == 0 || mode == 1) {
		// Lists without a codes file: each level has just the all-gold secret.
		if ((source == 0 || source == 2 || coopAllGold) && loaded > 0) {
			for (int i = 0; i < loaded; i++) {
				secretFlag(startId + i, 0) = 2;
				numSecretFlags[startId + i] = 1;
			}
		}
	}
	if (counted && (mode == 0 || mode == 1)) {
		if (mode == 0) {
			totals[1] += loaded;
			totals[0] += loaded;
			if (source == 1 || source == 4) {
				totals[1] += newEpisodes;
				totals[0] += newEpisodes;
			}
			totals[1] += secrets;
		}
		else {
			totals[0] += loaded;
			totals[2] += loaded + secrets;
		}
		totals[0] += secrets;
	}
	// RECON: the levels of modes 0 and 1 are added again here, and the
	// stories three times (2026: twice), always to the second totals.
	if (!counted) {
	}
	else if (mode == 0) {
		totals[1] += loaded;
		totals[0] += loaded;
		for (int i = 0; i < kStoryPoints; i++) {
			builtInTotals[1][4] += newStories;
			builtInTotals[1][0] += newStories;
		}
	}
	else if (mode == 1) {
		totals[2] += loaded;
		totals[0] += loaded;
	}
	else if (mode == 2) {
		totals[3] += loaded;
		totals[0] += loaded;
	}
	else {
		totals[0] += loaded;
	}

	timer.end();
	int minutes = static_cast<int>(timer.elapsed / 60000.0);
	int seconds = static_cast<int>(timer.elapsed / 1000.0) - minutes * 60;
	int milliseconds = static_cast<int>(timer.elapsed - seconds * 1000.0 - minutes * 60000);
	rsblsb::String time = rsblsb::String::createFromTime(minutes, seconds, milliseconds);
	rsblsb::__RSBLSB_LOG_NORMAL("Loaded %d levels (%d episodes, %d stories) from file: %s in: %s (%d total)", loaded,
		newEpisodes, newStories, name, time.c_str(), query.numLevels);
	std::free(level);
	return true;
}

