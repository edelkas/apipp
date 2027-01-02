#pragma once

// A player's page (docs/web.md): who they are, how they stand on the
// official campaign's leaderboards (solo, co-op, hardcore), the userlevels
// they published. Every figure is read off an index (schema 8:
// player_best_by_board on the scores tables, a mode being a range of
// boards; player_favs on userlevels), so the cost follows the player's best
// runs and maps, not the tables' size.

#include <cstdint>
#include <optional>
#include <string>

namespace db {
class Connection;
}

namespace web {

// The tops counted: a run ranked below each (0th; top 5 is ranks 0 to 4).
const int kTopCount = 8;
const unsigned kTops[kTopCount] = {1, 5, 10, 20, 50, 100, 500, 1000};

// A player's runs on one kind of board, the best ones (not obsolete).
struct HighscoreStats {
	uint64_t best = 0;           // runs not obsolete, ranked or not
	uint64_t ranked = 0;
	uint64_t tops[kTopCount]{};  // ranked under kTops[i]
	uint64_t points = 0;         // 20 for a 0th, 19 for a 1st ... 1 for a 19th
	uint64_t rankSum = 0;        // (the average rank: rankSum / ranked)
	HighscoreStats& operator+=(const HighscoreStats& o);
};

struct MapRef {
	uint32_t id = 0;
	std::string name;
	std::string time;            // published, "2021-05-06 07:08" (UTC)
	uint32_t favs = 0;
};

struct PlayerSummary {
	uint32_t id = 0;
	std::optional<std::string> name;
	std::string blacklistedSince;     // "" not blacklisted
	HighscoreStats levels[2], episodes[2]; // by mode: solo, co-op
	HighscoreStats stories;           // hardcore (solo's only)
	HighscoreStats campaign;          // all of them summed
	uint64_t unfoldedBest = 0;        // of the levels' best runs, those unfolded from episodes and stories
	uint64_t userlevelScores = 0;     // runs on userlevels not obsolete
	uint64_t maps = 0;
	uint64_t favs = 0;                // their favs summed
	std::optional<MapRef> first, last, mostFavved;
};

// The player's page's figures; false when there is no such player.
bool readPlayerSummary(db::Connection& c, uint32_t id, PlayerSummary& out);

} // namespace web
