#pragma once

// The maxes function (docs/web.md, "The maxes"): the boards of one type
// (levels, episodes, stories or userlevels; a mode, a tab) whose 0th is
// tied by at least two runs, the most ties first. The community calls them
// maxes: so many runs at one score suggest it is the most there is. With a
// player, only those they have not tied (no run of theirs at the 0th's
// score). Ties are tied ranks (tied_rank 0: the runs at the board's best
// score, ranked), counted off ranking_tied_score; kept like the rankings.

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "scores/runs.h"

namespace db {
class Connection;
}

namespace web {

struct MaxQuery {
	scores::Board board = scores::Board::Level; // any of the four
	int mode = 0;                               // 0 solo, 1 coop, 2 race; -1 any
	int tab = -1;                               // the game's tab number; -1 any (userlevels: none)
	std::optional<uint32_t> player;             // the maxes they miss
	int minTies = 2;                            // the ties a max has at least ([web] maxes_min_ties; not a parameter)
};

// From /maxes's parameters (the last value of each); none of the query's:
// the defaults (levels, solo, any tab, no player). Empty mode or tab: any;
// a userlevels' tab is left out. The player an id, signed as the server's
// (-1 is 4294967295). False with `error` for a value that is none.
bool parseMaxQuery(const std::multimap<std::string, std::string>& params, MaxQuery& q, std::string& error);
// The query as parameters, canonical (the block's link; the cache's key
// with the minimum, maxQueryKey).
std::string maxQueryString(const MaxQuery& q);
std::string maxQueryKey(const MaxQuery& q);

struct Max {
	uint32_t board = 0;
	int mode = 0, tab = 0;        // (userlevels: no tab)
	std::string code, name;       // code: the campaign's; name: levels' and userlevels'
	uint32_t ties = 0;            // the runs tied for 0th (the query's minTies or more)
	int score = 0;                // the 0th's (60ths)
};

struct MaxList {
	MaxQuery query;
	std::vector<Max> maxes;               // the most ties first, equal by board id
	std::optional<std::string> player;    // the player's name (none: not seen yet)
	bool playerKnown = false;             // the player is in the database
	uint64_t boards = 0;                  // the boards selected
	int64_t computedAt = 0;               // unix time
	double seconds = 0;
};

// Orders maxes: the most ties first, equal ones by board id.
void sortMaxes(std::vector<Max>& maxes);

MaxList computeMaxes(db::Connection& c, const MaxQuery& q);

} // namespace web
