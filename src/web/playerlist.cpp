#include "playerlist.h"

#include "db/connection.h"

namespace web {

namespace {

const char* const kSortNames[5] = {"id", "name", "scores", "first", "last"};
// The columns; ties by id, the same way.
const char* const kSortColumns[5] = {"id", "name", "vanilla_scores", "first_seen", "last_seen"};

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
		for (int i = 0; i < 5; i++) {
			if (sort == kSortNames[i]) {
				q.sort = static_cast<PlayerSort>(i);
				known = true;
			}
		}
		if (!known) {
			error = "The players sort by id, name, scores, first or last (seen).";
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
	const std::string order = q.sort == PlayerSort::Id ? "id" + dir
		: std::string(kSortColumns[static_cast<int>(q.sort)]) + dir + ", id" + dir;
	for (const db::Row& r : c.query("SELECT id, name, vanilla_scores, DATE_FORMAT(first_seen, '%Y-%m-%d %H:%i'), "
			 "DATE_FORMAT(last_seen, '%Y-%m-%d %H:%i') FROM players ORDER BY " + order + " LIMIT " + std::to_string(count) +
			 " OFFSET " + std::to_string(from))) {
		PlayerRow p;
		p.id = static_cast<uint32_t>(std::stoul(*r[0]));
		p.name = r[1];
		p.scores = r[2] ? std::stoull(*r[2]) : 0;
		p.first = r[3].value_or("");
		p.last = r[4].value_or("");
		out.push_back(std::move(p));
	}
	return out;
}

} // namespace web
