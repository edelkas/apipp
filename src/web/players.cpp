#include "players.h"

#include "db/connection.h"

namespace web {

namespace {

uint64_t number(const std::optional<std::string>& v) { return v ? std::stoull(*v) : 0; }

// A mode's boards as a condition on the scores' board column: its ids
// from the first to the last, when no other mode's board is between (the
// fixture's: solo, co-op and race are runs of ids); else a subquery.
std::string modeBoards(db::Connection& c, const char* boards, const char* column, int mode)
{
	const std::string m = std::to_string(mode);
	const std::vector<db::Row> r = c.query(std::string("SELECT MIN(id), MAX(id) FROM ") + boards + " WHERE mode = " + m);
	if (r.empty() || !r[0][0]) {
		return "FALSE";
	}
	const std::string range = std::string("s.") + column + " BETWEEN " + *r[0][0] + " AND " + *r[0][1];
	const std::string others = c.scalar(std::string("SELECT COUNT(*) FROM ") + boards + " WHERE id BETWEEN " + *r[0][0] +
		" AND " + *r[0][1] + " AND mode <> " + m);
	return others == "0" ? range : std::string("s.") + column + " IN (SELECT id FROM " + boards + " WHERE mode = " + m + ")";
}

// One table's figures in one pass over the player's best runs on some
// boards: the range (player_id, obsolete = 0, board) of
// player_best_by_board, which holds the rank too, so no row is read
// (obsolete runs have no rank).
HighscoreStats readStats(db::Connection& c, const char* table, const std::string& player, const std::string& boards)
{
	std::string sql = "SELECT COUNT(*), COUNT(`rank`)";
	for (unsigned top : kTops) {
		sql += ", COALESCE(SUM(`rank` < " + std::to_string(top) + "), 0)";
	}
	sql += std::string(", COALESCE(SUM(IF(`rank` < 20, 20 - `rank`, 0)), 0), COALESCE(SUM(`rank`), 0) FROM ") + table +
		" s WHERE s.player_id = " + player + " AND s.obsolete = 0 AND " + boards;
	const std::vector<db::Row> rows = c.query(sql);
	HighscoreStats s;
	if (rows.empty()) {
		return s;
	}
	const db::Row& r = rows[0];
	s.best = number(r[0]);
	s.ranked = number(r[1]);
	for (int i = 0; i < kTopCount; i++) {
		s.tops[i] = number(r[static_cast<size_t>(2 + i)]);
	}
	s.points = number(r[2 + kTopCount]);
	s.rankSum = number(r[3 + kTopCount]);
	return s;
}

} // namespace

HighscoreStats& HighscoreStats::operator+=(const HighscoreStats& o)
{
	best += o.best;
	ranked += o.ranked;
	for (int i = 0; i < kTopCount; i++) {
		tops[i] += o.tops[i];
	}
	points += o.points;
	rankSum += o.rankSum;
	return *this;
}

bool readPlayerSummary(db::Connection& c, uint32_t id, PlayerSummary& out)
{
	out = PlayerSummary();
	out.id = id;
	const std::string n = std::to_string(id);
	const std::vector<db::Row> player = c.query("SELECT p.name, DATE_FORMAT(b.timestamp, '%Y-%m-%d') FROM players p"
		" LEFT JOIN blacklist b ON b.player_id = p.id WHERE p.id = " + n);
	if (player.empty()) {
		return false;
	}
	out.name = player[0][0];
	out.blacklistedSince = player[0][1].value_or("");
	for (int mode = 0; mode < 2; mode++) {
		out.levels[mode] = readStats(c, "level_scores", n, modeBoards(c, "levels", "level_id", mode));
		out.episodes[mode] = readStats(c, "episode_scores", n, modeBoards(c, "episodes", "episode_id", mode));
	}
	out.stories = readStats(c, "story_scores", n, "TRUE");
	out.campaign = out.stories;
	for (int mode = 0; mode < 2; mode++) {
		out.campaign += out.levels[mode];
		out.campaign += out.episodes[mode];
	}
	// (player_best_by_board holds the id, as every index does.)
	out.unfoldedBest = number(c.query("SELECT COUNT(*) FROM level_scores WHERE player_id = " + n + " AND obsolete = 0 AND id >= "
		"4294967296")[0][0]);
	out.userlevelScores = number(c.query("SELECT COUNT(*) FROM userlevel_scores WHERE player_id = " + n +
		" AND obsolete = 0")[0][0]);
	// The maps: counted, their favs summed, the first and last (by id, the
	// order they were published in) and the most favved (the first of
	// those with the most), all off player_favs (player_id, fav_count; the
	// id follows in the index).
	const std::vector<db::Row> maps = c.query("SELECT COUNT(*), COALESCE(SUM(fav_count), 0), MIN(id), MAX(id), MAX(fav_count)"
		" FROM userlevels WHERE player_id = " + n);
	out.maps = number(maps[0][0]);
	out.favs = number(maps[0][1]);
	if (out.maps == 0) {
		return true;
	}
	const std::string most = c.scalar("SELECT MIN(id) FROM userlevels WHERE player_id = " + n + " AND fav_count = " +
		*maps[0][4]);
	for (const db::Row& r : c.query("SELECT id, name, DATE_FORMAT(timestamp, '%Y-%m-%d %H:%i'), fav_count FROM userlevels"
			 " WHERE id IN (" + *maps[0][2] + ", " + *maps[0][3] + ", " + most + ")")) {
		MapRef m{static_cast<uint32_t>(number(r[0])), r[1].value_or(""), r[2].value_or(""),
			static_cast<uint32_t>(number(r[3]))};
		if (*r[0] == *maps[0][2]) {
			out.first = m;
		}
		if (*r[0] == *maps[0][3]) {
			out.last = m;
		}
		if (*r[0] == most) {
			out.mostFavved = m;
		}
	}
	return true;
}

} // namespace web
