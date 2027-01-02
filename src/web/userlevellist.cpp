#include "userlevellist.h"

#include <cstdlib>
#include <ctime>

#include "db/connection.h"

namespace web {

const std::vector<SortColumn>& userlevelListColumns()
{
	// In UserlevelSort's order; equal values by id, the same way. The
	// author by name (players seen by id only after those with one).
	static const std::vector<SortColumn> columns = {
		{"id", "u.id", false},
		{"mode", "u.mode", true},
		{"name", "u.name", true},
		{"author", "p.name IS NULL, p.name", true},
		{"favs", "u.fav_count", false},
		{"scores", "u.scores", false},
		{"gold", "u.gold", false},
		{"date", "u.`timestamp`", false},
	};
	return columns;
}

UserlevelOrder readUserlevelOrder(db::Connection& c, const ListOrder& order)
{
	UserlevelOrder out;
	out.computedAt = static_cast<int64_t>(std::time(nullptr));
	// (The authors' names joined only to sort by them.)
	const bool byAuthor = order.sort == static_cast<int>(UserlevelSort::Author);
	c.each(std::string("SELECT u.id FROM userlevels u") + (byAuthor ? " LEFT JOIN players p ON p.id = u.player_id" : "") +
			" ORDER BY " + listOrderSql(userlevelListColumns(), order, "u.id"),
		[&out](const char* const* v) { out.ids.push_back(static_cast<uint32_t>(std::strtoul(v[0], nullptr, 10))); });
	return out;
}

std::vector<UserlevelRow> readUserlevelRows(db::Connection& c, const std::vector<uint32_t>& ids)
{
	std::vector<UserlevelRow> out;
	if (ids.empty()) {
		return out;
	}
	std::string list;
	for (uint32_t id : ids) {
		list += (list.empty() ? "" : ",") + std::to_string(id);
	}
	std::map<uint32_t, UserlevelRow> byId;
	for (const db::Row& r : c.query("SELECT u.id, u.mode, u.name, u.player_id, p.name, u.fav_count, u.scores, u.gold, "
			 "DATE_FORMAT(u.`timestamp`, '%Y-%m-%d %H:%i') FROM userlevels u LEFT JOIN players p ON p.id = u.player_id "
			 "WHERE u.id IN (" + list + ")")) {
		UserlevelRow u;
		u.id = static_cast<uint32_t>(std::stoul(*r[0]));
		u.mode = std::stoi(r[1].value_or("0"));
		u.name = r[2].value_or("");
		u.authorId = static_cast<uint32_t>(std::stoul(r[3].value_or("0")));
		u.author = r[4];
		u.favs = std::stoull(r[5].value_or("0"));
		u.scores = std::stoull(r[6].value_or("0"));
		if (r[7]) {
			u.gold = std::stoull(*r[7]);
		}
		u.date = r[8].value_or("");
		byId[u.id] = std::move(u);
	}
	for (uint32_t id : ids) {
		auto it = byId.find(id);
		if (it != byId.end()) {
			out.push_back(std::move(it->second));
		}
	}
	return out;
}

} // namespace web
