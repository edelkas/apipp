#pragma once

// The players fixture and the scores fixture (docs/fixtures.md): what a
// leaderboard archive holds, for `seed players` and `seed scores`.
// `apipp fixture players` / `fixture scores` make them from a database
// holding the raw_players / raw_scores / raw_demos tables (an inne dump).

#include <cstdint>
#include <string>
#include <vector>

namespace fixtures {

// -- players ---------------------------------------------------------------------------

struct FixturePlayer {
	uint32_t id = 0;
	bool named = false; // false: the archive has no name (NULL)
	std::string name;   // UTF-8, whole (as get_scores shows it); may be ""
};

std::string writePlayers(const std::vector<FixturePlayer>& players);
bool readPlayers(const std::string& bytes, std::vector<FixturePlayer>& players, std::string& error);

// -- scores and replays ----------------------------------------------------------------

// The boards, as API++'s scores tables: 0 level, 1 episode, 2 story,
// 3 userlevel.
struct FixtureScore {
	uint8_t board = 0;
	uint32_t id = 0;        // the server's replay id
	uint32_t playerId = 0;
	uint32_t boardId = 0;
	bool hasOgScore = false;
	int32_t ogScore = 0;    // the server's score, in 60ths
	bool hasReplay = false;
	std::string replay;     // zlib, as the replays tables hold it
};

struct ScoresSummary {
	uint32_t scores[4] = {0, 0, 0, 0};  // per board type
	uint32_t replays[4] = {0, 0, 0, 0};
};

// Sorts the scores (board type, board, score best first, id) and writes them.
std::string writeScores(std::vector<FixtureScore>& scores);
bool readScores(const std::string& bytes, std::vector<FixtureScore>& scores, std::string& error);
ScoresSummary summarize(const std::vector<FixtureScore>& scores);

// The CRC-32 a fixture file ends with, as 8 hex digits.
std::string checksum(const std::string& bytes);

} // namespace fixtures
