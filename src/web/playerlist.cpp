#include "playerlist.h"

#include "db/connection.h"

namespace web {

namespace {

PlayerListQuery fromOrder(const ListOrder& o)
{
	PlayerListQuery q;
	q.sort = static_cast<PlayerSort>(o.sort);
	q.descending = o.descending;
	return q;
}

} // namespace

const std::vector<SortColumn>& playerListColumns()
{
	// In PlayerSort's order. The ids as signed (the server's -1 last, not
	// first); equal values by id, the same way.
	static const std::vector<SortColumn> columns = {
		{"id", "-(p.id >= 2147483648), p.id", false},
		{"name", "p.name", true},
		{"scores", "p.vanilla_scores", false},
		{"userlevel_scores", "p.userlevel_scores", false},
		{"maps", "p.maps", false},
		{"first", "p.first_seen", false},
		{"last", "p.last_seen", false},
	};
	return columns;
}

const char* playerSortName(PlayerSort sort) { return playerListColumns()[static_cast<size_t>(sort)].name; }

ListOrder playerListOrder(const PlayerListQuery& q) { return ListOrder{static_cast<int>(q.sort), q.descending}; }

bool parsePlayerListQuery(const std::multimap<std::string, std::string>& params, PlayerListQuery& q, std::string& error)
{
	ListOrder o;
	const bool ok = parseListOrder(params, playerListColumns(), o, error);
	q = fromOrder(o);
	return ok;
}

std::string playerListQueryString(const PlayerListQuery& q) { return listOrderString(playerListColumns(), playerListOrder(q)); }

std::vector<PlayerRow> readPlayerList(db::Connection& c, const PlayerListQuery& q, uint64_t from, unsigned count,
	uint64_t& total)
{
	total = std::stoull(c.scalar("SELECT COUNT(*) FROM players"));
	std::vector<PlayerRow> out;
	if (count == 0 || from >= total) {
		return out;
	}
	const std::string order = listOrderSql(playerListColumns(), playerListOrder(q), "p.id");
	// (The block's players, then whether they are blacklisted: the scores
	// function's links let those in.)
	for (const db::Row& r : c.query("SELECT p.id, p.name, p.vanilla_scores, p.userlevel_scores, p.maps, "
			 "DATE_FORMAT(p.first_seen, '%Y-%m-%d %H:%i'), DATE_FORMAT(p.last_seen, '%Y-%m-%d %H:%i'), "
			 "p.id IN (SELECT player_id FROM blacklist) FROM players p ORDER BY " + order + " LIMIT " + std::to_string(count) +
			 " OFFSET " + std::to_string(from))) {
		PlayerRow p;
		p.id = static_cast<uint32_t>(std::stoul(*r[0]));
		p.name = r[1];
		p.scores = std::stoull(r[2].value_or("0"));
		p.userlevelScores = std::stoull(r[3].value_or("0"));
		p.maps = std::stoull(r[4].value_or("0"));
		p.first = r[5].value_or("");
		p.last = r[6].value_or("");
		p.blacklisted = r[7].value_or("0") == "1";
		out.push_back(std::move(p));
	}
	return out;
}

} // namespace web
