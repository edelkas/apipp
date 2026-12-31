#pragma once

// The spreads function (docs/web.md, "The spreads"): the boards of one type
// (levels, episodes or stories; a mode, a tab) by the spread of their
// scores between two ranks: the best score ranked there minus the worst
// (MAX - MIN over the runs ranked from the one rank to the other, as inne
// does it), by rank or by tied rank. A board with fewer runs than the
// range asks for gives the spread to its last one; a board with fewer than
// two runs in the range has none. Computed by streaming the runs off an
// index (ranking_rank; ranking_tied_score with ties); kept like the
// rankings.

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "scores/runs.h"

namespace db {
class Connection;
}

namespace web {

struct SpreadQuery {
	scores::Board board = scores::Board::Level; // level, episode or story
	int mode = 0;                               // 0 solo, 1 coop, 2 race; -1 any
	int tab = -1;                               // the game's tab number; -1 any
	int64_t rankMin = 0, rankMax = 1;           // the ranks, the first below the second
	bool ties = false;                          // by tied rank
	bool smallest = false;                      // smallest first (else largest)
};

// From /spreads's parameters (the last value of each); none of the query's:
// the defaults (levels, solo, any tab, 0th to 1st, without ties, largest).
// Empty mode or tab: any. False with `error` for a value that is none.
bool parseSpreadQuery(const std::multimap<std::string, std::string>& params, SpreadQuery& q, std::string& error);
// The query as parameters, canonical (the cache's key, the block's link).
std::string spreadQueryString(const SpreadQuery& q);

struct Spread {
	uint32_t board = 0;
	int mode = 0, tab = 0;
	std::string code, name;       // name: levels only
	int high = 0, low = 0;        // the best and worst scores in the range (60ths)
	uint32_t highRank = 0, lowRank = 0; // ... their ranks (tied ranks with ties)
	uint32_t runs = 0;            // the runs in the range
	int spread() const { return high - low; }
};

struct SpreadList {
	SpreadQuery query;
	std::vector<Spread> spreads;  // in order
	uint64_t boards = 0;          // the boards selected (those with a spread or not)
	int64_t computedAt = 0;       // unix time
	double seconds = 0;
};

// Orders spreads: largest (or smallest) first, equal ones by board id.
void sortSpreads(std::vector<Spread>& spreads, bool smallest);

SpreadList computeSpreads(db::Connection& c, const SpreadQuery& q);

} // namespace web
