#pragma once

// The pages of the boards (docs/web.md): a level's, an episode's, a
// story's, a userlevel's. A summary, then the leaderboard: the ranked runs
// by rank, read in blocks of ranks (`rank` from R to R + 100, through the
// (board, rank) index: the same cost at any depth), so that a board of any
// size is paged without sending it whole.

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "scores/runs.h"

namespace db {
class Connection;
}

namespace web {

// Runs per block: what the page carries at first, and each later request
// of the browser's (the largest page, so a page needs one or two).
const unsigned kBoardBlock = 100;

struct BoardLink {
	uint32_t id = 0;
	std::string code;
	std::string name; // (levels)
};

struct BoardSummary {
	scores::Board board = scores::Board::Level;
	uint32_t id = 0;
	int mode = 0;
	std::string code;                 // "" for userlevels
	std::string name;                 // levels and userlevels
	std::optional<BoardLink> parent;  // a level's episode, an episode's story
	std::vector<BoardLink> children;  // an episode's levels, a story's episodes
	uint32_t authorId = 0;            // userlevels
	std::optional<std::string> author;
	std::string time;                 // userlevels: published, "2021-05-06 07:08" (UTC)
	uint32_t favs = 0;
	uint64_t scores = 0;              // the board's scores column: non-obsolete runs, not blacklisted
	uint64_t ranked = 0;              // runs on the leaderboard (the highest rank + 1)
	bool hasMap = false;              // levels and userlevels
	std::string entities;             // "1 ninja, 3 mines, ..." ("" none, or no map)
	std::string mapError;             // the map is there and does not read
	std::optional<uint32_t> prev, next; // levels, episodes, stories: the boards before and after, by id
	// Episodes and stories: the 0th's score, its levels' 0ths (summed, and
	// how many have one), and the cleanliness (campaign.h; none without a
	// 0th or with a level without one).
	std::optional<int> zeroth;
	int64_t levelSum = 0;
	int levelsWithZeroth = 0;
	std::optional<int> cleanliness;
};

struct BoardRun {
	unsigned rank = 0;
	unsigned tiedRank = 0;
	uint64_t id = 0;                  // the replay id (an unfolded run's is made)
	int parentType = 0;               // an unfolded level run's: 1 episode, 2 story (0: none)
	uint32_t parentId = 0;            // ... that run's replay id
	uint32_t playerId = 0;
	std::optional<std::string> player;
	std::optional<int> score;         // ngine's, in 60ths
	std::optional<int> ogScore;       // the server's, in 60ths
	std::optional<unsigned> frames, gold;
	std::optional<unsigned> deaths;   // stories: the attempts retried (none until simulated with them)
	std::optional<std::string> engine; // "ngine 0.6.0 2026-x86"
	std::string time;                 // archived, "2026-12-30 14:05" (UTC)
	// The scores function's (scorelist.h): the board, and why a run has no rank.
	uint32_t boardId = 0;
	std::string code;
	bool ranked = true;
	bool obsolete = false;            // the player has a better run on the board
	bool blacklisted = false;         // the player is blacklisted
};

// The board's summary; false when there is no such board.
bool readBoardSummary(db::Connection& c, scores::Board board, uint32_t id, BoardSummary& out);
// The ranked runs from rank `from`, at most `count`; `ranked` gets the
// board's count of ranked runs.
std::vector<BoardRun> readBoardRuns(db::Connection& c, scores::Board board, uint32_t id, uint64_t from, unsigned count,
	uint64_t& ranked);
// A level's or userlevel's map (map_data, zlib); false when there is none.
bool readMap(db::Connection& c, uint32_t id, std::string& zlib);
// The title a map's download is named after: the level's or userlevel's
// name; false when there is no such level.
bool readMapTitle(db::Connection& c, scores::Board board, uint32_t id, std::string& title);

} // namespace web
