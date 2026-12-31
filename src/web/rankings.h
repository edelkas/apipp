#pragma once

// The rankings function (docs/web.md, "The rankings"): players ranked by
// their ranked runs (a player's best on each board, not blacklisted) on the
// boards a selection names: by count (in a range of ranks), gold, points,
// average rank or total score. Computed by streaming the runs off an index
// (ranking_rank, or ranking_tied_score with ties) and adding them up here; kept
// for [web] rankings_refresh seconds.

#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "scores/runs.h"

namespace db {
class Connection;
}

namespace web {

enum class RankingKind { Count, Gold, Points, AverageRank, Score };

const int kModeHardcore = 3; // the stories' (the mode filter's fourth)

struct RankingQuery {
	RankingKind kind = RankingKind::Count;
	int64_t rankMin = 0, rankMax = 0;     // count: the ranks counted (-1: no bound)
	bool ties = false;                    // count, points, average rank: by tied rank
	std::set<int> modes = {0};            // 0 solo, 1 coop, 2 race, 3 hardcore; empty: any
	std::set<scores::Board> types = {scores::Board::Level, scores::Board::Episode}; // empty: any
	std::set<std::pair<int, int>> tabs;   // (mode, tab) of search.h's tabs(); empty: any
	int64_t minRuns = -1;                 // average rank: the runs a player needs (-1: the default)
};

// "count", "gold", "points", "average_rank", "score".
const char* rankingKindName(RankingKind kind);
// A tab's key in the parameters: its first prefix ("SI", "?!").
std::string tabKey(int mode, int tab);

// From /rankings's parameters (the last value wins, but mode, type and tab
// take every value). None of the query's: the defaults (0th count, solo
// levels and episodes). False with `error` for a value that is none.
bool parseRankingQuery(const std::multimap<std::string, std::string>& params, RankingQuery& q, std::string& error);
// The query as parameters, canonical (the cache's key, the block's link):
// only what applies to its kind.
std::string rankingQueryString(const RankingQuery& q);

// A player's sums over their runs in the selection.
struct RankedPlayer {
	uint32_t player = 0;
	int64_t sum = 0;    // gold, points, ranks or score (60ths) added up
	uint64_t runs = 0;  // the runs counted
};

struct Ranking {
	RankingQuery query;
	std::vector<RankedPlayer> players; // best first
	std::vector<uint32_t> tied;        // per player: the first place with the same value
	uint64_t boards = 0;               // the boards selected
	uint64_t gold = 0;                 // their gold
	uint64_t boardsWithoutGold = 0;    // ... boards with no gold known (no map)
	int64_t communityTotal = 0;        // score: the 0ths' scores added up
	uint64_t minRuns = 0;              // average rank: the runs needed
	int64_t computedAt = 0;            // unix time
	double seconds = 0;                // how long it took
};

// Orders `players` as `kind` ranks them (best first; equal values by id)
// and finds the ties; average rank leaves out those under `minRuns` runs.
void rankPlayers(std::vector<RankedPlayer>& players, RankingKind kind, uint64_t minRuns, std::vector<uint32_t>& tied);
// Whether a and b have the same value (for ties).
bool sameValue(const RankedPlayer& a, const RankedPlayer& b, RankingKind kind);
// The value as shown: "1,234", "4.25" (average rank), "12,345.678" (score).
std::string rankingValueText(const RankedPlayer& p, RankingKind kind);

// The ranking of `q`, from the database.
Ranking computeRanking(db::Connection& c, const RankingQuery& q);

// The boards of one type `q` selects (its modes, types, tabs): a condition
// on the scores' board column, s.<column> ("" every board of the type),
// their count and gold; none when `any` is false. Each of the campaign's
// (mode, tab) groups is a run of ids (checked: else a subquery).
struct BoardSelection {
	bool any = false;
	std::string condition;
	uint64_t boards = 0, gold = 0, withoutGold = 0;
};
BoardSelection selectBoards(db::Connection& c, const RankingQuery& q, scores::Board type);

// Computed results (a ranking, a list of spreads: a T with computedAt) by
// their canonical query, each kept `seconds` (0: none kept), at most
// kCached of them (the oldest goes).
template <typename T>
class KeptResults {
public:
	static const size_t kCached = 32;
	std::shared_ptr<const T> find(const std::string& key, double seconds, int64_t now)
	{
		std::lock_guard<std::mutex> hold(lock_);
		auto it = kept_.find(key);
		if (it == kept_.end()) {
			return nullptr;
		}
		if (static_cast<double>(now - it->second->computedAt) >= seconds) {
			kept_.erase(it);
			return nullptr;
		}
		return it->second;
	}
	void keep(const std::string& key, std::shared_ptr<const T> r)
	{
		std::lock_guard<std::mutex> hold(lock_);
		kept_[key] = std::move(r);
		while (kept_.size() > kCached) {
			auto oldest = kept_.begin();
			for (auto it = kept_.begin(); it != kept_.end(); ++it) {
				if (it->second->computedAt < oldest->second->computedAt) {
					oldest = it;
				}
			}
			kept_.erase(oldest);
		}
	}
	void clear()
	{
		std::lock_guard<std::mutex> hold(lock_);
		kept_.clear();
	}

private:
	std::mutex lock_;
	std::map<std::string, std::shared_ptr<const T>> kept_;
};
using RankingCache = KeptResults<Ranking>;

} // namespace web
