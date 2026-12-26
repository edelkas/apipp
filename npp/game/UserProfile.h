#pragma once

#include "../NppVersion.h"
#include "../rsblsb/File.h"
#include "../rsblsb/HashIndex.h"
#include "../rsblsb/List.h"
#include "../rsblsb/String.h"
#include "../physics/HeadbandType.h"
#include "../physics/LevelData.h"
#include "CheaterState.h"
#include "LLRB.h"
#include "PlayerStat.h"
#include "LevelSource.h"
#include "Replay.h"

#include <cstddef>
#include <cstring>
#include <cstdint>

// The player's profile (npp_cache->stats points at its head, see NPPStats in
// src/physics/external.h) and its save file, "nprofile" in the profile
// folder (docs/profile.md). Laid out so far: the fields the save file holds.
// RECON: names, except the sections' (ProfileSaveSectionNames).

// The save file's sections, in file order. Each one starts where the one
// before it ends in its version's PROFILE_SECTION_BYTE_SIZES row; a section
// with no bytes in a version is not in its files.
enum ProfileSaveSection_Enum {
	ProfileSaveSection_Header,                 // the version (int), in 0x200 bytes
	ProfileSaveSection_Options,                // npp_cache's options (0x804)
	ProfileSaveSection_UserInfo,               // id, name, palette, per-player looks
	ProfileSaveSection_Score,                  // UserProfile::score
	ProfileSaveSection_Stats,                  // UserProfile::stats
	ProfileSaveSection_FavLevels,              // count + ids
	ProfileSaveSection_FavEpisodes,
	ProfileSaveSection_TrackedLevels,
	ProfileSaveSection_TrackedEpisodes,
	ProfileSaveSection_FollowingPlayers,
	ProfileSaveSection_BuiltInLevelProgress,   // LevelProgress[20000]
	ProfileSaveSection_BuiltInEpisodeProgress, // LevelProgress[4000]
	ProfileSaveSection_BuiltInStoryProgress,   // LevelProgress[800] (version 6)
	ProfileSaveSection_ColourUnlocking,        // reserved; nothing writes or reads it
	ProfileSaveSection_UserLevelProgress,      // count + LevelProgress[count]
	ProfileSaveSection_UserEpisodeProgress,    // the same; before version 6 only
	ProfileSaveSection_LoginStatsLevels,       // count + LevelPlayStat[count]
	ProfileSaveSection_LoginStatsEpisodes,
	ProfileSaveSection_PendingReplays,         // the pending replays' LLRB
	ProfileSaveSection_FollowTrackNPP,         // the server's unsent follow/track batch
#if NPP_2026
	// Swapped in npp.dll (its names and sizes tables too). A version-6 file
	// is laid out the same: unpublished levels have no bytes there.
	ProfileSaveSection_UnpublishedLevels,      // reserved (versions 0 and 2)
	ProfileSaveSection_CurrentStoryProgress,   // version 6
#else
	ProfileSaveSection_CurrentStoryProgress,   // version 6
	ProfileSaveSection_UnpublishedLevels,      // reserved (versions 0 to 2)
#endif
	ProfileSaveSection_Count
};

const unsigned int kProfileSaveVersion = 6;
const int kProfileSaveVersions = 7;
// Byte sizes per version and section (0x04a68990).
extern const unsigned long long PROFILE_SECTION_BYTE_SIZES[kProfileSaveVersions][ProfileSaveSection_Count];
extern const char* const ProfileSaveSectionNames[ProfileSaveSection_Count]; // 0x04ac7140

// A level's, episode's or story's progress (0x30 bytes). RECON: only the id
// is named (initNew sets it, and -1 in the last three ints).
struct LevelProgress {
	unsigned int id;           // +0x00
	unsigned char data[0x2c];  // +0x04

	// +0x14: 2 once won (markLevel); 3 in the not-found default. RECON: name
	// and the other values.
	unsigned char state() const { return data[0x14 - 4]; }
	// +0x1c: bit n set once the level's n-th secret is found; +0x1e: the
	// secret masks wins have brought (handleSecrets).
	unsigned char foundSecrets() const { return data[0x1c - 4]; }
	unsigned short foundMasks() const { return static_cast<unsigned short>(data[0x1e - 4] | data[0x1f - 4] << 8); }
	// The best run: +0x24 its score (-1: none), +0x28 its rank, +0x2c its
	// replay (the leaderboard panel's own row). RECON: names.
	unsigned int bestScore() const { return word(0x24); }
	int bestRank() const { return static_cast<int>(word(0x28)); }
	int bestReplayId() const { return static_cast<int>(word(0x2c)); }
	unsigned int word(int at) const
	{
		return static_cast<unsigned int>(data[at - 4]) | static_cast<unsigned int>(data[at - 3]) << 8 |
			static_cast<unsigned int>(data[at - 2]) << 16 | static_cast<unsigned int>(data[at - 1]) << 24;
	}
};
NPP_LAYOUT_ASSERT(sizeof(LevelProgress) == 0x30, "LevelProgress size");

// What the copying getters return for progress there is none of (0x04a69184):
// id -1, 3 at +0x14, -1 in the last 16 bytes.
extern const LevelProgress kNewLevelProgress;

// A replay waiting to be submitted: the data of a pendingReplayLog record,
// followed by the replay itself. RECON: names.
struct PendingReplay {
	int type;                  // +0x00 PlayingLevelType_Enum
	unsigned int score;        // +0x04
	unsigned int id;           // +0x08
	int cheaterState;          // +0x0c CheaterState::Enum
	unsigned int index;        // +0x10 the profile's count when added
	unsigned int size;         // +0x14 of the replay
	unsigned char* replay;     // +0x18 points just past this header
	// RECON: unknown. The header is 0x30 bytes in libnpp.so and 0x28 in the
	// x86 npp.dll (its replay at +0x28), so one of these is pointer-sized.
	void* unknown20;
	unsigned char unknown28[8];
};
NPP_LAYOUT_ASSERT(sizeof(PendingReplay) == 0x30, "PendingReplay size");

// A play count kept for the login data (8 bytes). RECON: field names.
struct LevelPlayStat {
	unsigned int id;
	unsigned int count;
};


// A count followed by up to N ids (the favourite / tracked / followed lists).
template <int N>
struct ProfileIdList {
	int count;
	unsigned int ids[N];
};

struct Episode;
struct Story;
class Ninja;

// The story being played, kept so it can be resumed (and its replay
// submitted). RECON: names.
#pragma pack(push, 4)
struct CurrentStory {
	// None, everything zero but the padding (as UserProfile's constructor
	// inlines it).
	CurrentStory() : storyId(-1), episode(0), level(0), flag(false)
	{
		std::memset(static_cast<void*>(scores), 0, sizeof(*this) - offsetof(CurrentStory, scores));
	}

	int storyId;                   // +0x00 -1 for none
	unsigned int episode;          // +0x04 the next to play (0..4)
	unsigned int level;            // +0x08
	bool flag;                     // +0x0c ORed in by updateCurrentStory. RECON: meaning
	unsigned char pad0d[3];        // clearCurrentStory copies stale stack bytes here
	unsigned int scores[5][5];     // +0x10 by episode and level
	double times[5][5];            // +0x74
	double replayTime;             // +0x13c
	int replaySize;                // +0x144 compressed
	unsigned char replay[0x8000];  // +0x148
	unsigned char extra[20];       // +0x8148 RECON: what saveCurrentStoryReplay keeps here
};
#pragma pack(pop)
NPP_LAYOUT_ASSERT(sizeof(CurrentStory) == 0x815c, "CurrentStory size");
NPP_LAYOUT_ASSERT(offsetof(CurrentStory, times) == 0x74, "CurrentStory layout");

class UserProfile {
public:
	// Every member default-constructed. Implicit in the binary (0x0490baf0,
	// emitted out of line): initNPPCache's `new UserProfile()` zeroes the
	// profile before it runs.
	UserProfile() = default;

	// Hands the save thread a write of the sections in `sections` (bits by
	// ProfileSaveSection_Enum), or with an unpublished level's id, a write of
	// that level. False when the thread stayed busy. RECON: names;
	// follow_track_npp_callback passes (0x80000, -1).
	bool saveToFile(unsigned int sections, int unpublishedLevelId); // 0x04ac85c0
	// A new, empty profile: no progress (the built-in lists cleaned up as
	// for a load), fresh indexes and logs, the default looks, and the save
	// thread started once. 0x04ac87c0
	void initNew();
	// The current story: none, a level's result, the replay so far.
	void clearCurrentStory();                                          // 0x04acdf50
	void updateCurrentStory(const Story& story, unsigned int episode, unsigned int level, double time,
		unsigned int score, bool flag);                                // 0x04acb9c0
	// Keeps the story's replay (compressed into 0x8000 bytes) and 20
	// bytes with it, when `size` is not 0 and it is the current story.
	void saveCurrentStoryReplay(const Story& story, double time, unsigned int size, unsigned char* replay,
		unsigned char* extra);                                         // 0x04acba10
	// Stops the save thread and frees the logs. 0x04ac90a0
	void cleanUp();
	// Empty in this build. 0x04ac9210, 0x04ac9220
	void addRecentlyPlayedLevel(const RawLevelData* level);
	void addRecentlyPlayedEpisode(const Episode* episode);
	// The unpublished levels' count, and whether `index` is one of them.
	// RECON: `index` equal to the count counts as existing.
	int getUnpublishedLevelCount() const;         // 0x04ac9230
	bool unpublishedLevelExists(int index) const; // 0x04ac9240
	// An unpublished level by index: read from its file when it is not the
	// one loaded; null if that fails. RECON: the entities only read for
	// index > 0.
	RawLevelData* getUnpublishedLevelData(int index);         // 0x04ac9260
	LevelDataEntity* getUnpublishedLevelEntities(int index);  // 0x04ac92b0
	// Takes `level` as unpublished level `index` (a new one, named after its
	// title, when out of range) and hands the save thread its write;
	// returns the index.
	int saveUnpublishedLevel(const RawLevelData* level, int index); // 0x04acf520
	// Deletes its file and lists the folder again.
	void deleteUnpublishedLevel(int index);                   // 0x04acf6b0
	// Resets the profile, then hands the save thread a read.
	void readFromFile();   // 0x04ac8720
	static void deleteSaveFile(); // 0x04ac8df0

	// The favourite / tracked / followed lists (src/game/UserProfileLists.cpp).
	bool isLevelFavourited(unsigned int id, PlayingLevelType_Enum type);    // 0x04acf8c0
	bool isLevelTracked(unsigned int id, PlayingLevelType_Enum type);       // 0x04acf910
	bool isPlayerFollowed(unsigned int id);                                 // 0x04acf970
	bool toggleFavouriteLevel(unsigned int id, PlayingLevelType_Enum type); // 0x04acf9a0
	bool toggleTrackLevel(unsigned int id, PlayingLevelType_Enum type);     // 0x04acfab0
	bool toggleFollowPlayer(unsigned int id);                               // 0x04acfbd0
	void favLevel(unsigned int id, PlayingLevelType_Enum type);             // 0x04acfc90
	void trackLevel(unsigned int id, PlayingLevelType_Enum type);           // 0x04acfd00
	void followPlayer(unsigned int id);                                     // 0x04acfd90

	// Progress (src/game/UserProfileProgress.cpp). The built-in ids index
	// their tables; user levels and episodes (ids from 20000 / 4000) are
	// found through their HashIndex. Null when there is none.
	LevelProgress* getLevelProgress(unsigned int id, PlayingLevelType_Enum type) const; // 0x04ac5530
	// Copies, or kNewLevelProgress when there is none.
	LevelProgress getLevelProgress(unsigned int id) const;   // 0x04acdfc0
	LevelProgress getEpisodeProgress(unsigned int id) const; // 0x04acc3b0
	LevelProgress getStoryProgress(unsigned int id) const;   // 0x04acdf10 (no bounds check)
	// Whether the player found a secret (`secret`: its code mask, as in the
	// level's secret flags): of a level, of all 5 levels of an episode, or of
	// a story (codes 1 and 11).
	bool didGetSecret(unsigned int id, PlayingLevelType_Enum type, unsigned int secret) const; // 0x04ac2db0
	// Marks the all-gold secret of every built-in level whose best score
	// reaches its gold count (when listed, and not yet found), logging
	// each, and sets the best score to the gold count.
	void repairAllGoldSecrets(); // 0x04ac3a50
	// Wipes the statistics when their counters are out of order, then
	// carries the times' overflow.
	void cleanupStats(); // 0x04ac3a00
	// Whether a built-in level / episode lies in its source's ultimate slots.
	bool isLevelUltimate(unsigned int id) const;   // 0x04acf0b0
	bool isEpisodeUltimate(unsigned int id) const; // 0x04acfdf0

	// What has been won (src/game/UserProfileQueries.cpp). The "all" values
	// (GAME_MODE_NONE, LEVEL_SOURCE_NONE, PLAYING_LEVEL_TYPE_NONE) ask each
	// one first; see the file for how they then go on.
	int getLevelBeatCount() const;                                                    // 0x04ac95e0
	int getAllGoldEpisodeCount() const;                                               // 0x04accfd0
	int getAllGoldLevelCount() const;                                                 // 0x04acd7c0
	int countBeatenUltimateLevels(GameMode_Enum mode, LevelSource_Enum source) const; // 0x04ace0a0
	bool didGetAllGold(GameMode_Enum mode, LevelSource_Enum source, PlayingLevelType_Enum type) const; // 0x04acc490
	bool didBeatAllLevels(GameMode_Enum mode, LevelSource_Enum source) const;         // 0x04acc6a0
	bool didBeatAllUltimateLevels(GameMode_Enum mode, LevelSource_Enum source) const; // 0x04acc960
	bool didBeatAllStories(GameMode_Enum mode, LevelSource_Enum source) const;        // 0x04accc20
	bool didGetAllSecrets(GameMode_Enum mode, LevelSource_Enum source, PlayingLevelType_Enum type) const; // 0x04accd20
	bool didBeatEpisodeNoDeath() const;                                               // 0x04ace610
	bool didWinAnyBuiltInEpisode(GameMode_Enum mode) const;                           // 0x04ace760
	bool didWinAnyUltimateEpisode(LevelSource_Enum source, GameMode_Enum mode) const; // 0x04ace800
	bool didWinAnyUltimateEpisode(GameMode_Enum mode) const;                          // 0x04ac2d10
	bool didWinAnyHardcoreStory() const;                                              // 0x04ace890
	// Whether a list's extra row is open (source 3 always).
	bool isExtraRowUnlocked(GameMode_Enum mode, LevelSource_Enum source) const; // 0x04acad20
	// Whether the secrets show: mode 0 source 1 won (and gold enough), or
	// for an ultimate level its ultimate list. RECON: these read the active
	// profile (npp_cache->stats), not this one.
	bool areSecretsRevealed() const;                       // 0x04acebc0
	bool areUltimateSecretsRevealed() const;               // 0x04acecd0
#if NPP_2026
	// The TEN++ solo tabs (?! = SSS, !? = SSS2): every level of the ? list
	// (solo source 3) or of the ! list (solo source 5) won. RECON: names;
	// like the two above they read the active profile. dll 0x10522b60 /
	// 0x10522bc0
	bool isSSSRevealed() const;
	bool isSSS2Revealed() const;
#endif
	bool shouldShowSecretsForLevel(unsigned int id) const; // 0x04acede0
	// The hint for each secret of a built-in level but the last (all gold):
	// "[" a mark per code (! for the first secret, ? for the others) "] "
	// and the codes' names, or ??? for those not found yet. Only for levels
	// whose secrets show, in mode 0, sources 1, 3, 4 and 5. `found[i]` gets
	// whether the i-th was found; the strings hold 0x40 bytes.
	void getSecretString(unsigned int id, char** strings, int count, int* found) const; // 0x04ace2e0
	// How many secrets the active profile has found in mode 0 sources 1
	// and 3, by their hints. RECON: reads npp_cache->stats.
	int getLevelSecretCount() const; // 0x04acda70
	// The short secret badge of a level or episode into `badge` (5 bytes,
	// cleared first): "[" then "!" (all gold) and "?" (the other secrets)
	// then "]"; a complete episode (also a no-death time) shows "!?" bare.
	// Only for mode 0 sources 1, 3, 4 and 5; stories never get one. RECON:
	// mostly reads the active profile (npp_cache->stats); a level needs this
	// one's all-gold found. Not const in the binary.
	void getSecretBadgeString(unsigned int id, PlayingLevelType_Enum type, char* badge); // 0x04acf180
	// Whether a headband can be worn (1..11; others never): built-in lists
	// won, gold or secret counts, or 100 deaths to mines (see the file).
	bool isHeadbandUnlocked(HeadbandType::Enum type) const; // 0x04acd150
	// Of types 0..14.
	int countHeadbandsUnlocked() const; // 0x04acddf0
	// Which palettes can be chosen: `colours` gets 256 flags. Listed colours
	// (COLOUR_UNLOCK_ORDER) open with won episodes, a few with special
	// conditions, and play time (the u64 at +0x40). RECON: not const in
	// the binary; reads the profile only.
	void getUnlockedColours(int* colours); // 0x04ac9be0
	// Opens (state 0 to 1) the secret levels of mode 0 sources 3 and 5 whose
	// episode of source 1 / 4 has 2 or more levels with their first secret
	// found.
	void updateSecretLevelUnlockStatus(); // 0x04aca1a0
	// Opens (state 0 to 1) the stories of mode 0 sources 0, 1, 4 and 2 whose
	// 5 episodes are won.
	void updateHardcoreUnlockStatus(); // 0x04acae90
	// Records a run of a level. `flags`: 1 and 2 count two kinds of attempt
	// (RECON: which), 4 a win. A win sets the state to won (not for the
	// secret levels 1800..1919 unless `secretRun`), records `found` secrets
	// when `secretRun`, counts the win and keeps the best `score`.
	// RECON: `secretRun` is markEpisode's `counted` too, probably.
	// `forLogin` counts the play for the login data. Unknown user levels
	// get a progress (none past 0x100000: returns 0 at once). Returns
	// bonus flags of the win: 0x200 every level of mode 0 source 0 with a
	// secret found, 0x20000 / 0x40000 / 0x80000 an all-gold episode of
	// source 1 at column 0 / 2 / 4. RECON: names and meanings.
	unsigned long long markLevel(unsigned int id, unsigned int flags, bool secretRun, int score, unsigned int found,
		bool forLogin); // 0x04ac9740
	// The trophy bits an episode run earns (`flags` as markEpisode's, 4: a
	// win; `found`: the secret masks of the run). See UserProfileTrophies.cpp.
	// Records a run of level `level` (0..4) of an episode. `flags` as
	// markLevel's; 8: the level part counts without a win. Only a `counted`
	// win marks the episode won, opens the next episodes (the story rows,
	// extra rows and stories), lists new colours and earns trophies; the
	// result is the bonus flags (0x40: a first clear of a level tried 25+
	// times) with the trophy bits. `p5` is unused. `score` is the level's,
	// `found` its secret masks. Returns 0 at once when a new user episode
	// does not fit (0x20000 of them). RECON: names.
	unsigned long long markEpisode(unsigned int episode, int level, unsigned int flags, bool counted, int p5,
		int score, unsigned int found, bool forLogin); // 0x04aca280
	// Records a run of level `level` of episode `episode` (0..4) of a story.
	// `flags` as markEpisode's, plus 0x10 (counts as a clear without a
	// win). A `counted` win marks the story won, records its secrets
	// (`found`: 1 gold, 0xb all of 1/2/8, 0x800 no death, with the run's
	// time) and returns the story trophies. `p6` and `p7` are unused.
	// Returns 0 for ids past the tables (a story under 800 and an episode or
	// level just past the end still go through, as in the binary). RECON:
	// names.
	unsigned long long markStory(unsigned int story, int episode, int level, unsigned int flags, bool counted, int p6,
		int p7, unsigned int found); // 0x04acbb30
	// The story trophy bits: 0x8000000 a story of mode 0 sources 1 or 2's
	// lists won (stories 24..43 and 48..67), 0x10000000 10 of them,
	// 0x20000000 all 40.
	unsigned long long checkStoryTrophies(); // 0x04acbf60
	// The trophy bits a level run earns: 0x100 a player killed by death
	// type 1 moving up, 0x2 a run under 600 frames without a suicide, 0x80
	// `flag`, and 0x4 / 0x8 / 0x10 the active profile's first counter
	// passing 100 / 1000 / 5000. `ninjas` are the 8 players'. RECON: names.
	unsigned long long checkLevelTrophies(Ninja* ninjas, unsigned int frames, bool flag); // 0x04acc160
	// Queues a replay (under 0x8000 bytes) for submission and notes its
	// index in the progress when its score reaches the kept local best.
	// Returns the index, or -1 when it does not fit. RECON: a record is
	// pushed even when the 0x20000 indices are used up (it stays unfilled).
	unsigned int addPendingReplayToSubmit(unsigned int id, PlayingLevelType_Enum type, unsigned int score,
		unsigned int size, const unsigned char* replay, CheaterState::Enum cheater); // 0x04ac9130
	// Keeps a local best: `score` with two values beside it (RECON: what
	// they are; `b` -1 means none, and nothing is kept) in the progress's
	// last three ints, when it is at least the kept one (unsigned) or none
	// is kept yet. With no progress for the id, a played-through run is
	// recorded first (markLevel / markEpisode / markStory, counted only at
	// the end). False for other types, or when nothing is kept.
	bool setLocalScore(unsigned int id, PlayingLevelType_Enum type, unsigned int score, int a, unsigned int b); // 0x04ace910
	unsigned long long checkEpisodeTrophies(unsigned long long flags, unsigned int episode,
		unsigned int found); // 0x04acaf70 (not const in the binary)

	// The login play counts (src/game/UserProfileStats.cpp).
	void decrementPlayCountForLogin(unsigned int id, PlayingLevelType_Enum type); // 0x04ac93b0
	void clearDataSentWithLogin();                                                 // 0x04ac8590

	// The player's replays waiting to be submitted (an 8 MB LLRB filled by
	// addPendingReplayToSubmit, 0x04ac9130).
	LLRB* pendingReplays() { return &pendingReplayLog; }

	int userId;                     // +0x00 the server's id, -1 before a login
	char name[0x10];                // +0x04 the server's name for the player
	char nameEnd;                   // +0x14 a terminator readProfileFromFile writes
	unsigned char pad015[3];
	unsigned long long score[5];    // +0x18 ProfileSaveSection_Score. RECON: meaning
	// ProfileSaveSection_Stats: play statistics (NPPStats' counters from
	// +0x138 lie here). 0xa80a bytes before version 6. initNew clears 4
	// more bytes (+0xa998, favouriteLevels.count).
	PlayerStatExtended stats;       // +0x40 (version 5 and older files hold the PlayerStat part)
	ProfileIdList<0x100000> favouriteLevels;   // +0xa998
	ProfileIdList<0x100000> favouriteEpisodes; // +0x40a99c
	ProfileIdList<500> trackedLevels;          // +0x80a9a0
	ProfileIdList<500> trackedEpisodes;        // +0x80b174
	ProfileIdList<500> followedPlayers;        // +0x80b948
	LevelProgress levelProgress[20000];        // +0x80c11c
	LevelProgress episodeProgress[4000];       // +0x8f671c
	LevelProgress storyProgress[800];          // +0x92551c
	CurrentStory currentStory;                 // +0x92eb1c ProfileSaveSection_CurrentStoryProgress
	int userLevelProgressCount;                // +0x936c78
	LevelProgress userLevelProgress[0x100000]; // +0x936c7c
	int userEpisodeProgressCount;              // +0x3936c7c
	LevelProgress userEpisodeProgress[0x100000]; // +0x3936c80
	rsblsb::HashIndex userLevelIndex;          // +0x6936c80 by id into userLevelProgress
	rsblsb::HashIndex userEpisodeIndex;        // +0x6936ca8
	// The race options (RaceOptionPanel): the time limit (RACE_PREFS_MAX_TIMES),
	// the handicap bonus percent (RACE_PREFS_BONUS_PCNTS) and the give-up
	// time (RACE_PREFS_YOU_SUCK_TIMES). initNew: 300, 70, 120.
	int racePrefs[3];                          // +0x6936cd0
	LevelPlayStat levelPlayStats[0x20000];     // +0x6936cdc
	LevelPlayStat episodePlayStats[0x20000];   // +0x6a36cdc
	int levelPlayStatCount;                    // +0x6b36cdc
	int episodePlayStatCount;                  // +0x6b36ce0
	// (x86-64 aligns the logs to 8, leaving 4 bytes before each of them; the
	// x86 npp.dll has none: its log is at +0x6b36ccc.)
	LLRB pendingReplayLog;                     // +0x6b36ce8
	unsigned int pendingReplayValue;           // +0x6b36d10 saved with the LLRB: the next pending replay's index. RECON: name
	// Eight more record logs (initNew: 4 MB and 16 MB buffers, set up in
	// pairs a0, b0, a1, b1, ...). RECON: what they hold.
	LLRB logsA[4];                             // +0x6b36d18
	LLRB logsB[4];                             // +0x6b36db8
	// Three groups of five levels, each after 0x80 bytes initNew clears.
	// RECON: probably the recently played lists (addRecentlyPlayedLevel /
	// Episode are empty in this build).
	struct RecentlyPlayed {
		unsigned char header[0x80];
		RawLevelData levels[5];
	} recentlyPlayed[3];                       // +0x6b36e58
	// Colours a win has just unlocked, to announce: markEpisode lists up to
	// 4, markLevel sets [0] to 13. RECON: name; who reads and clears it.
	int newColours[4];                         // +0x6b3b808
	int paletteIndex;                          // +0x6b3b818 the "palette_index" nvar, at saves
	// The next "Untitled" level number (initNew: 1; loadUnpublishedLevels
	// raises it past the files found).
	int nextUntitledNumber;                    // +0x6b3b81c
	int headbands[8];                          // +0x6b3b820 per player (kProfileHeadbandsOffset)
	int playerLooks1[8];                       // +0x6b3b840 RECON: saved with the headbands
	int playerLooks2[8];                       // +0x6b3b860
	// The file's modification time at load (0 in 2026). A `long` in the
	// original: 8 bytes in libnpp.so, 4 in the x86 npp.dll (+0x6b3b770, the
	// version at +0x6b3b774); intptr_t has both sizes in our builds.
	intptr_t saveFileTime;                     // +0x6b3b880
	unsigned int saveVersion;                  // +0x6b3b888 of the file loaded (6 after a save)
};

// The free string getters of src/game/GameStrings.cpp:
// A game mode's localized name (MAIN_MENU_SINGLE_PLAYER, _CO_OP, _RACE,
// _DEATH_MATCH); null for other modes. 0x04abf8e0
const char* getGameModeString(GameMode_Enum mode);
// A headband's localized name (OPTIONS_HEADBAND_NONE, _CLASSIC, then the
// OPTIONS_VAL_* names of types 2-11); "Unknown" (not localized) for other
// types. 0x04abfcf0
const char* getHeadbandName(HeadbandType::Enum type);
#if NPP_2026
const char* getNinjaColourName(int shift);    // 2026; "Unknown" past 3
const char* getHeadbandColourName(int shift); // 2026; "Unknown" past 3
#endif
// A local player's display name (PLAYER_NAME0-3; PLAYER_NAME_LONG for other
// numbers). 0x04ac0590
const char* getPlayerName(int player);

NPP_LAYOUT_ASSERT(offsetof(UserProfile, stats) == 0x40, "stats");
NPP_LAYOUT_ASSERT(offsetof(UserProfile, favouriteLevels) == 0xa998, "favouriteLevels");
NPP_LAYOUT_ASSERT(offsetof(UserProfile, favouriteEpisodes) == 0x40a99c, "favouriteEpisodes");
NPP_LAYOUT_ASSERT(offsetof(UserProfile, trackedLevels) == 0x80a9a0, "trackedLevels");
NPP_LAYOUT_ASSERT(offsetof(UserProfile, trackedEpisodes) == 0x80b174, "trackedEpisodes");
NPP_LAYOUT_ASSERT(offsetof(UserProfile, followedPlayers) == 0x80b948, "followedPlayers");
NPP_LAYOUT_ASSERT(offsetof(UserProfile, levelProgress) == 0x80c11c, "levelProgress");
NPP_LAYOUT_ASSERT(offsetof(UserProfile, episodeProgress) == 0x8f671c, "episodeProgress");
NPP_LAYOUT_ASSERT(offsetof(UserProfile, storyProgress) == 0x92551c, "storyProgress");
NPP_LAYOUT_ASSERT(offsetof(UserProfile, currentStory) == 0x92eb1c, "currentStory");
NPP_LAYOUT_ASSERT(offsetof(UserProfile, userLevelProgressCount) == 0x936c78, "userLevelProgressCount");
NPP_LAYOUT_ASSERT(offsetof(UserProfile, userEpisodeProgressCount) == 0x3936c7c, "userEpisodeProgressCount");
NPP_LAYOUT_ASSERT(offsetof(UserProfile, userLevelIndex) == 0x6936c80, "userLevelIndex");
NPP_LAYOUT_ASSERT(offsetof(UserProfile, newColours) == 0x6b3b808, "newColours");
NPP_LAYOUT_ASSERT(offsetof(UserProfile, logsB) == 0x6b36db8, "logsB");
NPP_LAYOUT_ASSERT(offsetof(UserProfile, recentlyPlayed) == 0x6b36e58, "recentlyPlayed");
NPP_LAYOUT_ASSERT(sizeof(rsblsb::HashIndex) == 0x28, "HashIndex size");
NPP_LAYOUT_ASSERT(offsetof(UserProfile, levelPlayStats) == 0x6936cdc, "levelPlayStats");
NPP_LAYOUT_ASSERT(offsetof(UserProfile, levelPlayStatCount) == 0x6b36cdc, "levelPlayStatCount");
NPP_LAYOUT_ASSERT(offsetof(UserProfile, pendingReplayLog) == 0x6b36ce8, "pendingReplayLog");
NPP_LAYOUT_ASSERT(offsetof(UserProfile, paletteIndex) == 0x6b3b818, "paletteIndex");
NPP_LAYOUT_ASSERT(offsetof(UserProfile, headbands) == 0x6b3b820, "headbands");
NPP_LAYOUT_ASSERT(offsetof(UserProfile, saveFileTime) == 0x6b3b880, "saveFileTime");
NPP_LAYOUT_ASSERT(offsetof(UserProfile, saveVersion) == 0x6b3b888, "saveVersion");

// Brings a profile's built-in episodes in line with this build's lists (run
// by initNew and after loads): resets episodes past their source's regular
// part (unless an ultimate episode of the mode is won in a version 6+ save),
// opens each story row's first column, and repairs levels whose state is
// out of range. 0x04ac2670
void cleanupBuiltInEpisodes(UserProfile* profile);
// Rebuild the user level / episode hash indexes from the lists (after a
// load). 0x04ac24d0, 0x04ac25a0
void cleanupUserLevelProgress(UserProfile* profile);
void cleanupUserEpisodeProgress(UserProfile* profile);
// After a load: the options' unlock flags back in range, the statistics,
// the built-in episodes, the indexes and the all-gold secrets repaired.
// 0x04ac3750
void cleanupUserProfile(UserProfile* profile);
// The whole profile read (file, Steam cloud, cleanup) / written (file,
// cloud); the save thread's jobs. 0x04ac7ff0, 0x04ac81e0. 2026: read from
// readProfileGz (the save thread inlines the rest), written as nprofile.gz
// (npp.dll 0x1052a620; `sections` unused, the thread's 0x3fdfff serialized).
bool readProfile(UserProfile* profile);
bool writeProfile(UserProfile* profile, unsigned int sections);
#if NPP_2026
namespace rsblsb {
class MemoryStream;
}
// The 2026 save files (docs/npp-dll-differences.md): "nprofile.gz", a gzip
// of the version-6 layout, locally and in the Steam cloud, where the
// previous one is kept as "backup_nprofile.gz". Tries, in order: the cloud
// copy, its backup, the local nprofile.gz, then readProfileFromFile (the
// 2018 files). With cloud_delete_old_files, first deletes the other cloud
// files. npp.dll 0x10528dc0
bool readProfileGz(UserProfile* profile);
// The profile's sections in `sections` into `stream`, at their offsets in a
// `version` file (6). npp.dll 0x10522080
bool writeProfileToStream(rsblsb::MemoryStream& stream, unsigned int version, UserProfile* profile,
	unsigned int sections);
// Off by default (NPP_CLOUD_DELETE_OLD_FILES); npp.dll always deletes.
extern bool cloud_delete_old_files;
// The uncompressed save data both read and write go through (npp.dll
// 0x10e882c0). Between the sections the writer leaves what it held before.
extern rsblsb::MemoryStream save_data;
#endif
// The Steam cloud copy (src/game/ProfileSave.cpp): the write of the
// selected sections, waiting for Steam; true unless there is no remote
// storage. 0x04ac56c0. The read: 0x04ac3bf0 (not reconstructed).
bool writeProfileToSteamcloud(UserProfile* profile, unsigned int sections);
bool readProfileFromSteamCloud(UserProfile* profile);
// The save thread's state: its command, the first read's result (under its
// lock; reset to 0), and whether a save file was found.
int getSaveGameIOStatus();       // 0x04ac1c00
int getInitialSaveLoadStatus();  // 0x04ac1c10
void resetInitialSaveLoadStatus(); // 0x04ac1c50
bool doesSaveFileExist();        // 0x04ac1c90
// The login request's body for `profile`, written to `out`: the pending
// level replays (count, then id, score, size and bytes each; replays
// flagged 999 left out), the pending episode replays the same way, then the
// level and episode play stats (count, then id and count each). Returns its
// size; 0 when it would not fit below `capacity`; 16 (zero bytes) when a
// write would pass the size. RECON: the return type. 0x04ac8210
unsigned int generateLoginData(const UserProfile* profile, unsigned char* out, unsigned int capacity);

// Marks the secrets of built-in level `levelId` that a win with `found` (a
// mask of codes) completes, and ORs `found` into the progress's mask.
void handleSecrets(unsigned int levelId, LevelProgress* progress, unsigned int found); // 0x04ac9570
int markPlayedForLoginData(LevelPlayStat* stats, int count, unsigned int id); // 0x04ac9300
void getGameModeAndLevelSourceOfLevelID(unsigned int id, PlayingLevelType_Enum type, GameMode_Enum* mode,
	LevelSource_Enum* source);                                                // 0x04ac9450
// A section's bytes in the cloud file ("nprofile"): the lists and the user
// progress by their counts, 0 for the sections it leaves out, the others
// PROFILE_SECTION_BYTE_SIZES[version] (the version unchecked). The save
// code inlines it. 0x04ac1b10
unsigned long long getSteamCloudSectionSize(ProfileSaveSection_Enum section, int version, const UserProfile* profile);
// The options read from a save file made sane (NPPOptions: the unlock
// flags 0 or 1, the timer bar's and in plain sight's counts in range, the
// always-unlocked options set), as cleanupUserProfile does. 0x04ac2400
void cleanupOptions();

// The lists' comparators (qsort / mg_binSearch).
int binSearchByLevelID(const void* element, const void* key);         // 0x04ad0070
int LevelPlayStatSort(const void* a, const void* b);                  // 0x04acff30
int LevelPlayStatSearchLevelID(const void* element, const void* key); // 0x04acff40

// The pieces of a save (MemChunkInfo, 0x10 bytes): new[] memory the writer
// frees. RECON: field names.
struct MemChunkInfo {
	void* data;
	unsigned int offset; // in the file
	unsigned int size;
};

// The save file (src/game/ProfileSave.cpp). RECON: parameter names.
unsigned long long getSaveGameFilesize(unsigned int version); // 0x04ac6d00
// 0 good, 1 wrong length, 2 bad options (the unlock check), 3 version
// beyond 6.
int checkSaveFile(rsblsb::File& file); // 0x04ac6b20
// `version` is unused (the sections are laid out as version 6).
void writeProfileToMemoryChunks(UserProfile* profile, MemChunkInfo* chunks, int version,
	unsigned int sections);                                              // 0x04ac1cd0
bool writeProfileToFile(UserProfile* profile, unsigned int sections);   // 0x04ac7c30
// "nprofile" (or its backup). 2026 (npp.dll 0x10528a50): the fallback of
// readProfileGz, parsing through 0x10520ea0.
bool readProfileFromFile(UserProfile* profile);                          // 0x04ac6da0

// The save thread's state (globals in the binary).
extern bool save_file_exists;     // 0x05f0e9e8 (Rizin)
extern int save_game_read_status; // 1 failed, 3 done
extern int sg_status;             // the thread's command: 0 idle, 1 read, 2 write, 3 delete, 4 unpublished level
extern int unpublished_level_id;
// The unpublished (editor) levels: the file names in the profile's
// "levels" folder, and the one loaded (its entities in the buffer).
// RECON: file statics of UserProfile.cc in the binary.
extern rsblsb::List<rsblsb::String> unpublished_level_filenames; // 0x05ebe428
extern RawLevelData unpublished_level;                           // 0x05ebe440
extern LevelDataEntity unpublished_level_entityData[0x10000];    // 0x05ebe910
// Whether initNew has started the save thread, and whether it runs (an
// unnamed byte beside sg_thread: initNew sets it, cleanUp cancels the thread
// by it). RECON: names.
// The unpublished level files (src/game/UnpublishedLevels.cpp).
// Reads "levels/<name>" into unpublished_level (its id: the name's index in
// the list, or -1); false when it is missing, of a later version or of the
// wrong size. 0x04ac33c0
bool readUnpublishedLevel(const rsblsb::String& name);
// Writes unpublished_level as unpublished_level_id's file, renaming the old
// one when the title changed (the save thread's job 4). 0x04ac2f60
bool writeUnpublishedLevel();
// Lists the "levels" folder and raises nextUntitledNumber past "Untitled N"
// files. 0x04ac3650
void loadUnpublishedLevels(UserProfile* profile);
// The active profile's count. RECON: home file unknown. 0x049bb4c0
int getNumUnpublishedLevels();
extern bool sg_thread_created;                                   // 0x05f0ea28
extern bool sg_thread_running;                                       // 0x05f0e948
void* saveFileThreadFunction(void* profile); // 0x04ac8e70
