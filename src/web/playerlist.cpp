#include "playerlist.h"

#include "db/connection.h"

namespace web {

namespace {

const int kSorts = 7;
const char* const kSortNames[kSorts] = {"id", "name", "scores", "userlevel_scores", "maps", "first", "last"};
// The columns; ties by id, the same way.
const char* const kSortColumns[kSorts] = {"p.id", "p.name", "p.vanilla_scores", "p.userlevel_scores", "p.maps", "p.first_seen",
	"p.last_seen"};

std::string last(const std::multimap<std::string, std::string>& params, const char* key)
{
	std::string v;
	auto range = params.equal_range(key);
	for (auto it = range.first; it != range.second; ++it) {
		v = it->second;
	}
	return v;
}

} // namespace

const char* playerSortName(PlayerSort sort) { return kSortNames[static_cast<int>(sort)]; }

bool parsePlayerListQuery(const std::multimap<std::string, std::string>& params, PlayerListQuery& q, std::string& error)
{
	q = PlayerListQuery();
	error.clear();
	const std::string sort = last(params, "sort"), order = last(params, "order");
	if (!sort.empty()) {
		bool known = false;
		for (int i = 0; i < kSorts; i++) {
			if (sort == kSortNames[i]) {
				q.sort = static_cast<PlayerSort>(i);
				known = true;
			}
		}
		if (!known) {
			error = "The players sort by id, name, scores, userlevel_scores, maps, first or last (seen).";
			return false;
		}
		q.descending = q.sort != PlayerSort::Name;
	}
	if (!order.empty()) {
		if (order != "asc" && order != "desc") {
			error = "The order is asc or desc.";
			return false;
		}
		q.descending = order == "desc";
	}
	return true;
}

std::string playerListQueryString(const PlayerListQuery& q)
{
	return std::string("sort=") + playerSortName(q.sort) + "&order=" + (q.descending ? "desc" : "asc");
}

std::vector<PlayerRow> readPlayerList(db::Connection& c, const PlayerListQuery& q, uint64_t from, unsigned count,
	uint64_t& total)
{
	total = std::stoull(c.scalar("SELECT COUNT(*) FROM players"));
	std::vector<PlayerRow> out;
	if (count == 0 || from >= total) {
		return out;
	}
	const std::string dir = q.descending ? " DESC" : " ASC";
	const std::string order = q.sort == PlayerSort::Id ? "p.id" + dir
		: std::string(kSortColumns[static_cast<int>(q.sort)]) + dir + ", p.id" + dir;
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
