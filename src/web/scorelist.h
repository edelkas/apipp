#pragma once

// The scores function (docs/web.md): the official campaign's runs of one
// type, newest first (by replay id: the server's order), filtered by mode,
// tab, rank range and player, with or without obsolete runs and blacklisted
// players' runs. A list can hold millions of runs, so it is read in blocks
// with the replay id as the cursor (`id < the last one seen`: the same cost
// at any depth); a block with no cursor is read by OFFSET, only near the top
// (kScoreMaxOffset). The total is counted apart, up to kScoreCountCap.

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "scores/runs.h"
#include "web/boards.h"

namespace db {
class Connection;
}

namespace web {

const unsigned kScoreBlock = 100;          // runs per block (the largest page)
const uint64_t kScoreCountCap = 10000;     // counted up to: beyond, "10,000+"
const uint64_t kScoreMaxOffset = 10000;    // a block without a cursor starts at most here
const unsigned kScoreCountMs = 3000;       // the count's time limit (MAX_EXECUTION_TIME)

struct ScoreQuery {
	scores::Board board = scores::Board::Level; // level, episode or story
	int mode = -1;                // 0 solo, 1 coop; -1 any
	int tab = -1;                 // the game's tab number (search.h: tabs()); -1 any
	int64_t rankMin = -1, rankMax = -1; // a range of ranks (0th = 0), either end open (-1)
	int64_t player = -1;          // a player's id; -1 any
	bool obsolete = true;         // runs a player has bettered (on by default)
	bool blacklisted = false;     // blacklisted players' runs (off by default)
	bool ranked() const { return rankMin >= 0 || rankMax >= 0; }
};

// The request's parameters (type, mode, tab, rank_min, rank_max, player,
// obsolete, blacklisted; each its last value) as a query; false with
// `error` set for a bad one. obsolete=0 leaves obsolete runs out,
// blacklisted=1 lets blacklisted players' in.
bool parseScoreQuery(const std::multimap<std::string, std::string>& params, ScoreQuery& query, std::string& error);
// The query as parameters, its defaults left out ("" for none):
// "type=episode&mode=solo&obsolete=0".
std::string scoreQueryString(const ScoreQuery& query);

// Where a block starts: position `from` (0 the newest run), and the run
// just newer than it (before: the block's runs have smaller ids) or just
// older than its end (after); neither: by OFFSET.
struct ScoreCursor {
	uint64_t from = 0;
	std::optional<uint64_t> before, after;
};

struct ScoreBlock {
	uint64_t from = 0;            // the first run's position
	std::vector<BoardRun> runs;   // newest first
	bool more = false;            // there are older runs past these
};

// A block of at most `count` runs; false with `error` set when the query
// matches no boards (episodes in a secret tab, stories in co-op) or a block
// would start past kScoreMaxOffset without a cursor. Throws db::Error.
bool readScoreBlock(db::Connection& c, const ScoreQuery& q, const ScoreCursor& at, unsigned count, ScoreBlock& out,
	std::string& error);
// The runs matching, counted up to kScoreCountCap + 1; -1 when the count
// took longer than kScoreCountMs or the query matches no boards.
int64_t countScores(db::Connection& c, const ScoreQuery& q);

} // namespace web
