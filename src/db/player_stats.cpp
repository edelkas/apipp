#include "player_stats.h"

#include <cstdlib>
#include <cstring>
#include <map>
#include <vector>

#include "db/connection.h"

namespace db {

namespace {

// The campaign's scores tables and their board columns.
const char* const kCampaign[3][2] = {{"level_scores", "level_id"}, {"episode_scores", "episode_id"},
	{"story_scores", "story_id"}};
// Where the times come from: the runs' and the maps' (`timestamp` all).
const char* const kTimed[5] = {"level_scores", "episode_scores", "story_scores", "userlevel_scores", "userlevels"};

std::string list(const std::set<uint32_t>& ids)
{
	std::string out;
	for (uint32_t id : ids) {
		out += (out.empty() ? "" : ",") + std::to_string(id);
	}
	return out;
}

struct Figures {
	uint64_t vanilla = 0, userlevel = 0, maps = 0;
	std::string first, last; // "" none
};

// A column's value for each of the players (a batch a statement); `value`
// gives it as SQL.
template <typename Value>
void writeColumn(Connection& c, const std::map<uint32_t, Figures>& figures, const char* column, Value value)
{
	const size_t kBatch = 1000;
	auto it = figures.begin();
	while (it != figures.end()) {
		std::string ids, cases;
		for (size_t n = 0; n < kBatch && it != figures.end(); n++, ++it) {
			const std::string id = std::to_string(it->first);
			ids += (ids.empty() ? "" : ",") + id;
			cases += " WHEN " + id + " THEN " + value(it->second);
		}
		c.exec(std::string("UPDATE players SET ") + column + " = CASE id" + cases + " END WHERE id IN (" + ids + ")");
	}
}

// COUNT(DISTINCT board) by player over `table` (every player's: `ids`
// empty), added to each one's `count`.
void countBoards(Connection& c, std::map<uint32_t, Figures>& figures, const char* table, const char* board,
	const std::string& ids, uint64_t Figures::*count)
{
	for (const Row& r : c.query(std::string("SELECT player_id, COUNT(DISTINCT ") + board + ") FROM " + table +
			 (ids.empty() ? std::string() : " WHERE player_id IN (" + ids + ")") + " GROUP BY player_id")) {
		figures[static_cast<uint32_t>(std::stoul(*r[0]))].*count += std::stoull(*r[1]);
	}
}

std::string widen(Connection& c, const std::string& first, const std::string& last)
{
	const std::string f = c.quote(first), l = c.quote(last);
	return "first_seen = LEAST(COALESCE(first_seen, " + f + "), " + f + "), last_seen = GREATEST(COALESCE(last_seen, " +
		l + "), " + l + ")";
}

} // namespace

std::string utcNow(Connection& c) { return c.scalar("SELECT DATE_FORMAT(UTC_TIMESTAMP(), '%Y-%m-%d %H:%i:%s')"); }

void notePlayerRuns(Connection& c, const std::set<uint32_t>& players, const std::string& time, bool userlevels)
{
	if (players.empty()) {
		return;
	}
	const std::string ids = list(players);
	std::map<uint32_t, Figures> figures;
	for (uint32_t p : players) {
		figures[p];
	}
	// (player_board: player_id, board, read off the index.)
	if (userlevels) {
		countBoards(c, figures, "userlevel_scores", "userlevel_id", ids, &Figures::userlevel);
		writeColumn(c, figures, "userlevel_scores", [](const Figures& f) { return std::to_string(f.userlevel); });
	} else {
		for (const auto& t : kCampaign) {
			countBoards(c, figures, t[0], t[1], ids, &Figures::vanilla);
		}
		writeColumn(c, figures, "vanilla_scores", [](const Figures& f) { return std::to_string(f.vanilla); });
	}
	if (!time.empty()) {
		c.exec("UPDATE players SET " + widen(c, time, time) + " WHERE id IN (" + ids + ")");
	}
}

void notePlayerMaps(Connection& c, const std::set<uint32_t>& authors)
{
	if (authors.empty()) {
		return;
	}
	std::map<uint32_t, Figures> figures;
	for (uint32_t a : authors) {
		figures[a];
	}
	// (player_favs: player_id first; an author's maps are few.)
	for (const Row& r : c.query("SELECT player_id, COUNT(*), DATE_FORMAT(MIN(`timestamp`), '%Y-%m-%d %H:%i:%s'), "
			 "DATE_FORMAT(MAX(`timestamp`), '%Y-%m-%d %H:%i:%s') FROM userlevels WHERE player_id IN (" + list(authors) +
			 ") GROUP BY player_id")) {
		Figures& f = figures[static_cast<uint32_t>(std::stoul(*r[0]))];
		f.maps = std::stoull(*r[1]);
		f.first = r[2].value_or("");
		f.last = r[3].value_or("");
	}
	writeColumn(c, figures, "maps", [](const Figures& f) { return std::to_string(f.maps); });
	for (const auto& [id, f] : figures) {
		if (!f.first.empty()) {
			c.exec("UPDATE players SET " + widen(c, f.first, f.last) + " WHERE id = " + std::to_string(id));
		}
	}
}

uint64_t recountPlayers(Connection& c)
{
	std::map<uint32_t, Figures> figures;
	for (const auto& t : kCampaign) {
		countBoards(c, figures, t[0], t[1], "", &Figures::vanilla);
	}
	countBoards(c, figures, "userlevel_scores", "userlevel_id", "", &Figures::userlevel);
	for (const Row& r : c.query("SELECT player_id, COUNT(*) FROM userlevels GROUP BY player_id")) {
		figures[static_cast<uint32_t>(std::stoul(*r[0]))].maps = std::stoull(*r[1]);
	}
	// The times: every run and map streamed ("YYYY-MM-DD HH:MM:SS" compares
	// as text).
	for (const char* table : kTimed) {
		c.each(std::string("SELECT player_id, DATE_FORMAT(`timestamp`, '%Y-%m-%d %H:%i:%s') FROM ") + table +
				" WHERE `timestamp` IS NOT NULL",
			[&figures](const char* const* v) {
				Figures& f = figures[static_cast<uint32_t>(std::strtoul(v[0], nullptr, 10))];
				if (f.first.empty() || std::strcmp(v[1], f.first.c_str()) < 0) {
					f.first = v[1];
				}
				if (f.last.empty() || std::strcmp(v[1], f.last.c_str()) > 0) {
					f.last = v[1];
				}
			});
	}
	// (The players with neither: none of the figures.)
	c.exec("UPDATE players SET vanilla_scores = 0, userlevel_scores = 0, maps = 0, first_seen = NULL, last_seen = NULL");
	auto number = [](uint64_t Figures::*field) {
		return [field](const Figures& f) { return std::to_string(f.*field); };
	};
	auto time = [&c](std::string Figures::*field) {
		return [&c, field](const Figures& f) { return (f.*field).empty() ? std::string("NULL") : c.quote(f.*field); };
	};
	writeColumn(c, figures, "vanilla_scores", number(&Figures::vanilla));
	writeColumn(c, figures, "userlevel_scores", number(&Figures::userlevel));
	writeColumn(c, figures, "maps", number(&Figures::maps));
	writeColumn(c, figures, "first_seen", time(&Figures::first));
	writeColumn(c, figures, "last_seen", time(&Figures::last));
	return figures.size();
}

} // namespace db
