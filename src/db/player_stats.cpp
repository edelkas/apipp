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
const char* const kAll[4] = {"level_scores", "episode_scores", "story_scores", "userlevel_scores"};

std::string list(const std::set<uint32_t>& ids)
{
	std::string out;
	for (uint32_t id : ids) {
		out += (out.empty() ? "" : ",") + std::to_string(id);
	}
	return out;
}

struct Figures {
	uint64_t vanilla = 0;
	std::string first, last; // "" none
};

// Writes the figures, a batch of players a statement.
void write(Connection& c, const std::map<uint32_t, Figures>& figures, bool times)
{
	const size_t kBatch = 1000;
	auto it = figures.begin();
	while (it != figures.end()) {
		std::string ids, vanilla, first, last;
		for (size_t n = 0; n < kBatch && it != figures.end(); n++, ++it) {
			const std::string id = std::to_string(it->first);
			ids += (ids.empty() ? "" : ",") + id;
			vanilla += " WHEN " + id + " THEN " + std::to_string(it->second.vanilla);
			if (times) {
				first += " WHEN " + id + " THEN " + (it->second.first.empty() ? "NULL" : c.quote(it->second.first));
				last += " WHEN " + id + " THEN " + (it->second.last.empty() ? "NULL" : c.quote(it->second.last));
			}
		}
		c.exec("UPDATE players SET vanilla_scores = CASE id" + vanilla + " END" +
			(times ? ", first_seen = CASE id" + first + " END, last_seen = CASE id" + last + " END" : std::string()) +
			" WHERE id IN (" + ids + ")");
	}
}

} // namespace

std::string utcNow(Connection& c) { return c.scalar("SELECT DATE_FORMAT(UTC_TIMESTAMP(), '%Y-%m-%d %H:%i:%s')"); }

void notePlayerRuns(Connection& c, const std::set<uint32_t>& players, const std::string& time)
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
	for (const auto& t : kCampaign) {
		for (const Row& r : c.query(std::string("SELECT player_id, COUNT(DISTINCT ") + t[1] + ") FROM " + t[0] +
				 " WHERE player_id IN (" + ids + ") GROUP BY player_id")) {
			figures[static_cast<uint32_t>(std::stoul(*r[0]))].vanilla += std::stoull(*r[1]);
		}
	}
	write(c, figures, false);
	if (!time.empty()) {
		const std::string t = c.quote(time);
		c.exec("UPDATE players SET first_seen = LEAST(COALESCE(first_seen, " + t + "), " + t + "), last_seen = GREATEST(" +
			"COALESCE(last_seen, " + t + "), " + t + ") WHERE id IN (" + ids + ")");
	}
}

uint64_t recountPlayers(Connection& c)
{
	std::map<uint32_t, Figures> figures;
	for (const auto& t : kCampaign) {
		for (const Row& r : c.query(std::string("SELECT player_id, COUNT(DISTINCT ") + t[1] + ") FROM " + t[0] +
				 " GROUP BY player_id")) {
			figures[static_cast<uint32_t>(std::stoul(*r[0]))].vanilla += std::stoull(*r[1]);
		}
	}
	// The times: every run streamed ("YYYY-MM-DD HH:MM:SS" compares as text).
	for (const char* table : kAll) {
		c.each(std::string("SELECT player_id, DATE_FORMAT(`timestamp`, '%Y-%m-%d %H:%i:%s') FROM ") + table,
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
	// (The players with no run: none of the figures.)
	c.exec("UPDATE players SET vanilla_scores = 0, first_seen = NULL, last_seen = NULL");
	write(c, figures, true);
	return figures.size();
}

} // namespace db
