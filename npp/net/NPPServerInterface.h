#pragma once

#include "../NppVersion.h"

#include "../game/LevelSource.h"

#include <map>

#include "../game/Replay.h"
#include "../rsblsb/HtmlRequest.h"
#include "../rsblsb/Mutex.h"
#include "../rsblsb/String.h"

// The game's client of the N++ server: each call builds one HTTP request
// (url from a server_url_* svar, port from server_port, the parameters as
// form variables) and sends it through the platform's HtmlInterface; the
// answer goes to a per-request callback (login_callback, ...), which hands
// the caller's ServerCallback the outcome. Layout from the constructor,
// init and the request builders (0x0498f720..0x04992e80). RECON: field and
// enum names; the per-request callbacks are not reconstructed yet.

// What a request's ServerCallback is told. RECON: names, from the
// callbacks: 0 when the answer is usable, 1 when it is wrong (too short,
// not a number, not JSON, an Error document), 2 when there is none, 3 when
// JSON lacks a member the callback needs (login also for JSON that does not
// parse).
enum HtmlReturnStatus_Enum {
	HTML_RETURN_OK = 0,
	HTML_RETURN_BAD_ANSWER = 1,
	HTML_RETURN_NO_ANSWER = 2,
	HTML_RETURN_INCOMPLETE = 3,
};


// Which scores getHighScores asks for (sent as `qt`). RECON: values.
enum HighScoreQuery_Enum {
	HIGH_SCORE_QUERY_0 = 0,
};

// The records trackfollownpp batches ("type,id"). RECON: names, from the
// public wrappers (plusplus, trackLevel, followPlayer, ...).
enum TrackFollowNPP_Enum {
	TRACK_FOLLOW_PLUSPLUS_LEVEL = 0,
	TRACK_FOLLOW_PLUSPLUS_EPISODE = 1,
	TRACK_FOLLOW_UNPLUSPLUS_LEVEL = 2,
	TRACK_FOLLOW_UNPLUSPLUS_EPISODE = 3,
	TRACK_FOLLOW_TRACK_LEVEL = 4,
	TRACK_FOLLOW_TRACK_EPISODE = 5,
	TRACK_FOLLOW_UNTRACK_LEVEL = 6,
	TRACK_FOLLOW_UNTRACK_EPISODE = 7,
	TRACK_FOLLOW_FOLLOW_PLAYER = 8,
	TRACK_FOLLOW_UNFOLLOW_PLAYER = 9,
};

// The outcome of a request: status, the answer text, its request id, the
// caller's data. RECON: names of the last three arguments.
typedef void (*ServerCallback)(HtmlReturnStatus_Enum status, const rsblsb::String& answer, int requestId,
	void* user, void* extra, unsigned int size);

class NPPServerInterface;
class SteamHTMLInterface;

// One request in flight (0xd0 bytes, allocated by getNewRequest).
struct HtmlReturnUserData {
	int id;                       // +0x00
	rsblsb::HtmlRequest request;  // +0x08
	NPPServerInterface* server;   // +0xb8
	ServerCallback callback;      // +0xc0 the caller's
	void* user;                   // +0xc8
};

class NPPServerInterface {
public:
	NPPServerInterface();  // 0x0498f720
	~NPPServerInterface(); // 0x0498f7a0

	// Creates the platform's HTTP client. 0x0498f7e0
	void init();
	// Drops every request and destroys the client. 0x0498f860
	void shutdown();

	// A new numbered request, recorded in the table. Returns its id.
	// 0x0498f960
	int getNewRequest(HtmlReturnUserData** data);
	// The request numbered `id`, or null. 0x0498fa60
	HtmlReturnUserData* getExistingRequestData(int id);
	// Whether `id` is in the table and is `data`. 0x0498fb20
	bool verifyRequestIDWithUserData(int id, const HtmlReturnUserData* data);
	// Forgets and frees the request numbered `id`. 0x0498fbd0
	void freeRequest(int id);

	// The requests; each returns the request id. 0x0498fcc0 ..
	int login(const char* username, const char* password, unsigned char* data, unsigned int size,
		unsigned char* stats, unsigned int statsSize, ServerCallback callback, void* user);
	int logout(); // 0x04990150 (does nothing: -1)
	int submitScore(unsigned int id, PlayingLevelType_Enum levelType, GameMode_Enum mode, unsigned int score,
		const unsigned char* ninjaCheck, const unsigned char* replay, unsigned int replaySize,
		ServerCallback callback, void* user); // 0x04990160
	int submitLevel(GameMode_Enum mode, const rsblsb::String& name, const unsigned char* data, int size,
		const rsblsb::String& ninjaCheck, ServerCallback callback, void* user); // 0x04990830
	int submitBuiltInLevel(GameMode_Enum mode, int levelId, const char* name, unsigned char* data, int size,
		ServerCallback callback, void* user); // 0x04990bb0
	int queryUserLevels(GameMode_Enum mode, LevelSource_Enum source, PlayingLevelType_Enum levelType,
		unsigned int playerId, int page, ServerCallback callback, void* user); // 0x04990fa0
	int searchUserLevels(GameMode_Enum mode, PlayingLevelType_Enum levelType, const char* search, int page,
		ServerCallback callback, void* user); // 0x04991400
	int getHighScores(unsigned int id, HighScoreQuery_Enum query, PlayingLevelType_Enum levelType,
		ServerCallback callback, void* user); // 0x049917c0
	// The replay of `userId` on level / episode / story `id`. 0x04991b90
	int getReplayData(unsigned int id, unsigned int userId, PlayingLevelType_Enum levelType,
		ServerCallback callback, void* user);
	// The replay numbered `replayId`. 0x049920f0
	int getReplayData(unsigned int replayId, PlayingLevelType_Enum levelType, ServerCallback callback, void* user);
	int restoreProgress(ServerCallback callback, void* user); // 0x04992e80
	void flag(unsigned int id, PlayingLevelType_Enum levelType); // 0x04992c00

	// Track / follow / ++ records: batched as "type,id;type,id;..." and
	// sent one request at a time (the callback sends what built up).
	int trackfollownpp(TrackFollowNPP_Enum type, unsigned int id); // 0x04992820
	void appendAndExecuteTrackfollownpp(const char* values, bool send); // 0x04992520
	int plusplus(unsigned int id, PlayingLevelType_Enum levelType);     // 0x04992b20
	int unplusplus(unsigned int id, PlayingLevelType_Enum levelType);   // 0x04992b50
	int trackLevel(unsigned int id, PlayingLevelType_Enum levelType);   // 0x04992b80
	int untrackLevel(unsigned int id, PlayingLevelType_Enum levelType); // 0x04992bb0
	void followPlayer(unsigned int id);   // 0x04992be0
	void unfollowPlayer(unsigned int id); // 0x04992bf0

	// Offsets are the binary's (MSVC's std::map and std::mutex differ in size).
	bool initialized;                            // +0x00
	bool loggedIn;                               // +0x01 set by login_callback
	rsblsb::String unknown08;                    // +0x08
	rsblsb::Mutex requestsLock;                  // +0x48
	int lastRequestId;                           // +0x78
	std::map<int, HtmlReturnUserData*> requests; // +0x80
	rsblsb::Mutex trackLock;                     // +0xb0
	bool trackRequestInFlight;                   // +0xe0 cleared by follow_track_npp_callback
	char trackValues[0x4003];                    // +0xe1
	unsigned int trackValuesLength;              // +0x40e4
	int trackRetries;                            // +0x40e8 failed batch sends in a row (resent up to 10)
	SteamHTMLInterface* html;                    // +0x40f0

private:
	// The shared start of every request: a new numbered request for
	// `callback`, its url and port. RECON: inlined in the binary (each
	// builder repeats it).
	HtmlReturnUserData* beginRequest(ServerCallback callback, void* user);
	// Only while the request is not running, as every builder checks.
	static void setURL(rsblsb::HtmlRequest& request, const rsblsb::String& url);
	static void setPort(rsblsb::HtmlRequest& request, int port, rsblsb::HtmlRequestType_Enum type);
	void addIntVar(rsblsb::HtmlRequest& request, const char* name, int value);
	void addUIntVar(rsblsb::HtmlRequest& request, const char* name, unsigned int value);
	void addTextVar(rsblsb::HtmlRequest& request, const char* name, const char* value);
	// The `xxx_id` and `qt` variables of a level / episode / story.
	void addLevelTypeVars(rsblsb::HtmlRequest& request, unsigned int id, PlayingLevelType_Enum levelType, bool signedId);
	HtmlReturnUserData* buildTrackRequest(); // the "values" request of the batch
};

// What download_replay_callback hands its caller (the data, 0x28 bytes).
// RECON: names.
struct DownloadedReplay {
	PlayingLevelType_Enum levelType; // +0x00 from the request's qt; NONE without one
	unsigned int replayId;           // +0x04 0xffffffff when unknown
	int levelId;                     // +0x08 -1 when unknown
	int playerId;                    // +0x0c -1 when unknown
	bool unknown10;                  // +0x10 never set here
	bool unknown11;                  // +0x11 never set here
	const unsigned char* data;       // +0x18 the replay, null unless the answer matched
	int size;                        // +0x20 -1 unless the answer matched
};
NPP_LAYOUT_ASSERT(sizeof(DownloadedReplay) == 0x28, "DownloadedReplay size");

// What submit_score_callback hands its caller (the data, 0x30 bytes).
// RECON: names.
struct SubmittedScore {
	int score;                       // +0x00 -1 without an answer
	int rank;                        // +0x04 -1 without an answer
	int replayId;                    // +0x08 -1 without an answer
	int userId;                      // +0x0c -1 without an answer
	char name[0x10];                 // +0x10 zero. RECON: name (the post-game menu clears it with strncpy)
	unsigned char unknown20[4];      // +0x20 zero
	int id;                          // +0x24 the level, episode or story id
	PlayingLevelType_Enum levelType; // +0x28 from qt (an unknown qt reads as a level)
	bool better;                     // +0x2c a new personal best, presumably
};
NPP_LAYOUT_ASSERT(sizeof(SubmittedScore) == 0x30, "SubmittedScore size");

// One leaderboard row (0x24 bytes; the name from HighScoreCache::cacheScores,
// which takes one by value). RECON: field names.
struct HighScore {
	int score = -1;    // +0x00
	int rank = -1;     // +0x04
	int replayId = -1; // +0x08
	int userId = -1;   // +0x0c
	char name[0x14];   // +0x10 left unset by the constructor

	HighScore() = default;
	HighScore(const HighScore&) = default; // trivial: passed by value in memory
	// Assignment copies the name up to 16 bytes (inlined everywhere: the
	// cache pages, cacheScores' own row).
	HighScore& operator=(const HighScore& other)
	{
		score = other.score;
		rank = other.rank;
		replayId = other.replayId;
		userId = other.userId;
		rsblsb::String::strncpy(name, other.name, 0x10);
		return *this;
	}
};
NPP_LAYOUT_ASSERT(sizeof(HighScore) == 0x24, "HighScore size");

// What get_highscore_callback hands its caller (the data; the size passed
// is 0). RECON: names.
struct HighScoreResult {
	PlayingLevelType_Enum levelType; // +0x000 NONE when unknown
	int id;                          // +0x004 the level / episode / story id, -1 when unknown
	int queryType;                   // +0x008 HighScoreQuery_Enum, 9 when unknown
	int count;                       // +0x00c the answer's rows (they can be more than 20)
	HighScore entries[20];           // +0x010
	HighScore mine;                  // +0x2e0 the player's own (userInfo)
};
NPP_LAYOUT_ASSERT(sizeof(HighScoreResult) == 0x304, "HighScoreResult size");

extern NPPServerInterface* server_interface; // RECON: the game's one instance

// The per-request callbacks (src/net/ServerCallbacks.cpp).
void login_callback(rsblsb::HtmlRequest* request, void* data, void* unused);            // 0x0498b510
void submit_score_callback(rsblsb::HtmlRequest* request, void* data, void* unused);     // 0x0498b9f0
void submit_level_callback(rsblsb::HtmlRequest* request, void* data, void* unused);     // 0x0498c800
void query_level_callback(rsblsb::HtmlRequest* request, void* data, void* unused);      // 0x0498c970
void get_highscore_callback(rsblsb::HtmlRequest* request, void* data, void* unused);    // 0x0498c9e0
void download_replay_callback(rsblsb::HtmlRequest* request, void* data, void* unused);  // 0x0498f270
void follow_track_npp_callback(rsblsb::HtmlRequest* request, void* data, void* unused); // 0x0498f510
void restore_progress_callback(rsblsb::HtmlRequest* request, void* data, void* unused); // 0x0498f680
// Appends one "type,id" record to a batch. 0x049924a0
int appendFollowTrackCode(TrackFollowNPP_Enum type, unsigned int id, char* buffer, int length, int size);
void upload_replay_callback(rsblsb::HtmlRequest* request, void* data, void* unused);    // 0x0498c720
void upload_level_callback(rsblsb::HtmlRequest* request, void* data, void* unused);     // 0x0498c900
void get_episode_callback(rsblsb::HtmlRequest* request, void* data, void* unused);      // 0x0498c960
// HtmlInterface's cancel hook: frees the request. 0x0498f850
void cancelRequest(void* server, rsblsb::HtmlRequest* request);
