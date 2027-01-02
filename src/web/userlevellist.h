#pragma once

// The bar's userlevels (docs/web.md, "The userlevels"): every published
// userlevel the database has, with its author, favs, scores and gold,
// sorted by any of them on the server and sent a block at a time (site.js
// pages it), as the players are.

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

// The columns, in the order of userlevelListColumns().
enum class UserlevelSort { Id, Mode, Name, Author, Favs, Scores, Gold, Date };
const std::vector<SortColumn>& userlevelListColumns();

struct UserlevelRow {
	uint32_t id = 0;
	int mode = 0;
	std::string name;
	uint32_t authorId = 0;
	std::optional<std::string> author; // none while not seen
	uint64_t favs = 0, scores = 0;
	std::optional<uint64_t> gold;      // none without its map
	std::string date;                  // published: "2026-12-30 14:05" (UTC)
};

// Every userlevel's id in `order` (kept a while by the server: a block is
// then a slice of it, read by primary key; a sort of the 125,000 maps takes
// 0.1-0.5 s).
struct UserlevelOrder {
	std::vector<uint32_t> ids;
	int64_t computedAt = 0; // Unix time
};
UserlevelOrder readUserlevelOrder(db::Connection& c, const ListOrder& order);
// The userlevels `ids`, in that order (those no longer there left out).
std::vector<UserlevelRow> readUserlevelRows(db::Connection& c, const std::vector<uint32_t>& ids);

} // namespace web
