#pragma once

// The bar's players (docs/web.md, "The players"): every archived player
// (a row in `players`) with their vanilla scores and when they were first
// and last seen (kept on their rows: db/player_stats.h), sorted by any of
// them on the server and sent a block at a time (site.js pages it).

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "web/lists.h"

namespace db {
class Connection;
}

namespace web {

enum class PlayerSort { Id, Name, Scores, UserlevelScores, Maps, First, Last };

struct PlayerListQuery {
	PlayerSort sort = PlayerSort::Id;
	bool descending = true;   // (the default: the newest ids first)
};

// From ?sort=id|name|scores|userlevel_scores|maps|first|last&order=asc|desc (the last value of
// each; none: by id, descending; a sort alone: its own default order, by
// name ascending, the others descending). False with `error` for a bad one.
bool parsePlayerListQuery(const std::multimap<std::string, std::string>& params, PlayerListQuery& q, std::string& error);
// "sort=name&order=asc" (canonical; the block's source, the links).
std::string playerListQueryString(const PlayerListQuery& q);
const char* playerSortName(PlayerSort sort); // "id", "name", ...
// The list's columns (web/lists.h), in PlayerSort's order; a query as their order.
const std::vector<SortColumn>& playerListColumns();
ListOrder playerListOrder(const PlayerListQuery& q);

struct PlayerRow {
	uint32_t id = 0;
	std::optional<std::string> name;  // none while not seen
	bool blacklisted = false;
	uint64_t scores = 0;              // vanilla_scores
	uint64_t userlevelScores = 0, maps = 0;
	std::string first, last;          // "2026-12-28 02:05" (UTC), "" none
};

// The players from place `from` (0 the first in the order), at most
// `count`; `total` gets every player's count.
std::vector<PlayerRow> readPlayerList(db::Connection& c, const PlayerListQuery& q, uint64_t from, unsigned count,
	uint64_t& total);

} // namespace web
