#pragma once

// N++'s own request code (npp/net: NPPServerInterface, SteamHTMLInterface,
// the callbacks) set up outside the game, and driven one request at a time.
// Each call below builds its request exactly as the game does, sends it the
// game's way (libcurl, the query string with app_id, steam_id, user_id and
// steam_auth) and waits for the game's callback. docs/protocol.md describes
// the requests and their answers.

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "gameside/game_log.h"

namespace gameside {

// Makes a session auth ticket (the bytes ISteamUser::GetAuthSessionTicket
// would give); false when it cannot. Called again when the server answers
// -1337 (the game then asks for a new ticket).
typedef std::function<bool(std::string& ticket)> TicketSource;

// The account the requests are made as, and where its tickets come from.
void setSteamAccount(uint64_t steamId, TicketSource source);

struct Settings {
	std::string serverName = "https://dojo.nplusplus.ninja"; // svar server_name (the game's baked value)
	std::string endpoint = "prod/steam";                       // server_endpoint
	int timeoutSeconds = 5;                                    // net_http_timeout_time (the game's default)
	bool debugCurl = false;                                    // sys_debug_curl: the game's request log
	// Request paths in place of the game's, by svar name without
	// "server_url_" (requestPathNames lists them).
	std::map<std::string, std::string> paths;
};

// The names Settings::paths takes: login, query_levels, search_levels, ...
const std::vector<std::string>& requestPathNames();

// Sets the svars the requests read, the caches' stand-ins, and starts the
// game's HTTP worker.
void init(const Settings& settings);
void shutdown();

// The server's user id and name for the account, as the login answer set
// them (-1 and "" before).
int userId();
std::string userName();
// The user id the requests carry (as after a login); -1 for none.
void setUserId(int id);

// A high score row as get_highscore_callback reads it (-1: not given).
struct Score {
	int score = -1; // the server's integer, the score ×1000 (see docs/protocol.md)
	int rank = -1;
	int replayId = -1;
	int userId = -1;
	std::string name; // up to 16 bytes kept
};

// What get_highscore_callback made of an answer (HighScoreResult).
struct Scores {
	int levelType = 3;  // 0 level, 1 episode, 2 story, 3 unknown
	int id = -1;
	int queryType = 9;  // 9: unknown
	int count = 0;      // rows read (0 unless all were complete)
	std::vector<Score> rows;
	Score mine;         // userInfo (score -1 when absent); the name is the logged-in player's
};

// What download_replay_callback made of an answer (DownloadedReplay).
struct Replay {
	int levelType = 3;
	unsigned int replayId = 0xffffffffu;
	int levelId = -1;
	int playerId = -1;
	bool matched = false; // the header matched the request: `data` is the replay (after the 16 bytes)
	std::string data;
};

struct Answer {
	bool completed = false;  // the game's callback ran (false: no answer within the wait)
	int status = -1;         // HtmlReturnStatus_Enum: 0 OK, 1 wrong answer, 2 none, 3 incomplete
	int transport = -1;      // HtmlRequestStatus_Enum: 3 curl completed, 2 failed
	std::string url;         // the request's address (without the query)
	std::string body;        // the answer's bytes, as received
	std::string parsed;      // the bytes the callback handed on, when they are plain data
	Scores scores;           // getHighScores
	// getHighScores: the game's JSON reader rejected the body (status 3) and
	// apipp read it as the game would have (board.h): status is then 0,
	// gameStatus the game's own.
	bool readByApipp = false;
	int gameStatus = -1;
	// getHighScores, a body the game rejected: the game's log lines of the
	// answer, held until apipp has read it (printed then, its JSON errors
	// as warnings when apipp read it: game_log.h).
	std::vector<GameLogLine> gameLog;
	Replay replay;           // getReplay, getReplayByPlayer
};

// The requests (NPPServerInterface's names). levelType: 0 level, 1
// episode, 2 story.
Answer login(int waitMs = 30000);
Answer getHighScores(unsigned int id, int levelType, int query, int waitMs = 30000);
Answer getReplay(unsigned int replayId, int levelType, int waitMs = 30000);
Answer getReplayByPlayer(unsigned int id, unsigned int userId, int levelType, int waitMs = 30000);
Answer queryUserLevels(int mode, int source, int levelType, unsigned int playerId, int page, int waitMs = 30000);
Answer searchUserLevels(int mode, int levelType, const std::string& text, int page, int waitMs = 30000);
Answer restoreProgress(int waitMs = 30000);

// Requests that change the server's data (scores, levels, flags, ++ /
// track / follow). Only for a mock server: they refuse to run (an empty
// Answer) unless Settings::serverName is http://127.0.0.1 or
// http://localhost. flag and the ftnpp batch have no caller callback in the
// game, so they report no answer after waitMs; the mock's log shows them.
bool mockServer();
Answer submitScore(unsigned int id, int levelType, unsigned int score, const std::string& ninjaCheck,
	const std::string& replay, int waitMs = 10000);
Answer submitLevel(int mode, const std::string& name, const std::string& data, const std::string& ninjaCheck,
	int waitMs = 10000);
Answer submitBuiltInLevel(int mode, int levelId, const std::string& name, const std::string& data,
	int waitMs = 10000);
Answer flag(unsigned int id, int levelType, int waitMs = 3000);
// type: 0 ++, 1 un-++, 2 track, 3 untrack (with levelType), 4 follow,
// 5 unfollow (id is a player).
Answer followTrackPlusPlus(int type, unsigned int id, int levelType, int waitMs = 3000);

} // namespace gameside
