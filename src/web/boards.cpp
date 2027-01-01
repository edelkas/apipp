#include "boards.h"

#include "db/connection.h"
#include "web/campaign.h"
#include "levels/map.h"

namespace web {

namespace {

uint64_t number(const std::optional<std::string>& v) { return v ? std::stoull(*v) : 0; }

std::optional<int> integer(const std::optional<std::string>& v)
{
	return v ? std::optional<int>(std::stoi(*v)) : std::nullopt;
}

std::optional<unsigned> optionalCount(const std::optional<std::string>& v)
{
	return v ? std::optional<unsigned>(static_cast<unsigned>(std::stoul(*v))) : std::nullopt;
}

const char* const kTime = "'%Y-%m-%d %H:%i'";

} // namespace

bool readMap(db::Connection& c, uint32_t id, std::string& zlib)
{
	const std::vector<db::Row> rows = c.query("SELECT data FROM map_data WHERE id = " + std::to_string(id));
	if (rows.empty() || !rows[0][0]) {
		return false;
	}
	zlib = *rows[0][0];
	return true;
}

bool readMapTitle(db::Connection& c, scores::Board board, uint32_t id, std::string& title)
{
	if (board != scores::Board::Level && board != scores::Board::Userlevel) {
		return false;
	}
	const std::vector<db::Row> rows = c.query(std::string("SELECT name FROM ") +
		(board == scores::Board::Level ? "levels" : "userlevels") + " WHERE id = " + std::to_string(id));
	if (rows.empty()) {
		return false;
	}
	title = rows[0][0].value_or("");
	return true;
}

bool readBoardSummary(db::Connection& c, scores::Board board, uint32_t id, BoardSummary& out)
{
	out = BoardSummary();
	out.board = board;
	out.id = id;
	const std::string n = std::to_string(id);
	switch (board) {
	case scores::Board::Level: {
		const std::vector<db::Row> rows = c.query("SELECT l.mode, l.code, l.name, l.scores, e.id, e.code FROM levels l"
			" LEFT JOIN episodes e ON e.id = l.episode_id WHERE l.id = " + n);
		if (rows.empty()) {
			return false;
		}
		const db::Row& r = rows[0];
		out.mode = static_cast<int>(number(r[0]));
		out.code = r[1].value_or("");
		out.name = r[2].value_or("");
		out.scores = number(r[3]);
		if (r[4]) {
			out.parent = BoardLink{static_cast<uint32_t>(number(r[4])), r[5].value_or(""), ""};
		}
		break;
	}
	case scores::Board::Episode: {
		const std::vector<db::Row> rows = c.query("SELECT e.mode, e.code, e.scores, s.id, s.code FROM episodes e"
			" LEFT JOIN stories s ON s.id = e.story_id WHERE e.id = " + n);
		if (rows.empty()) {
			return false;
		}
		const db::Row& r = rows[0];
		out.mode = static_cast<int>(number(r[0]));
		out.code = r[1].value_or("");
		out.scores = number(r[2]);
		if (r[3]) {
			out.parent = BoardLink{static_cast<uint32_t>(number(r[3])), r[4].value_or(""), ""};
		}
		for (const db::Row& l : c.query("SELECT id, code, name FROM levels WHERE episode_id = " + n + " ORDER BY id")) {
			out.children.push_back({static_cast<uint32_t>(number(l[0])), l[1].value_or(""), l[2].value_or("")});
		}
		break;
	}
	case scores::Board::Story: {
		const std::vector<db::Row> rows = c.query("SELECT mode, code, scores FROM stories WHERE id = " + n);
		if (rows.empty()) {
			return false;
		}
		out.mode = static_cast<int>(number(rows[0][0]));
		out.code = rows[0][1].value_or("");
		out.scores = number(rows[0][2]);
		for (const db::Row& e : c.query("SELECT id, code FROM episodes WHERE story_id = " + n + " ORDER BY id")) {
			out.children.push_back({static_cast<uint32_t>(number(e[0])), e[1].value_or(""), ""});
		}
		break;
	}
	case scores::Board::Userlevel: {
		const std::vector<db::Row> rows = c.query(std::string("SELECT u.mode, u.name, u.player_id, p.name, u.fav_count, "
			"DATE_FORMAT(u.timestamp, ") + kTime + "), u.scores FROM userlevels u LEFT JOIN players p ON p.id = u.player_id"
			" WHERE u.id = " + n);
		if (rows.empty()) {
			return false;
		}
		const db::Row& r = rows[0];
		out.mode = static_cast<int>(number(r[0]));
		out.name = r[1].value_or("");
		out.authorId = static_cast<uint32_t>(number(r[2]));
		out.author = r[3];
		out.favs = static_cast<uint32_t>(number(r[4]));
		out.time = r[5].value_or("");
		out.scores = number(r[6]);
		break;
	}
	}
	const scores::BoardInfo& b = scores::boardInfo(board);
	if (board != scores::Board::Userlevel) {
		const std::vector<db::Row> near = c.query(std::string("SELECT (SELECT MAX(id) FROM ") + b.boards + " WHERE id < " + n +
			"), (SELECT MIN(id) FROM " + b.boards + " WHERE id > " + n + ")");
		if (!near.empty() && near[0][0]) {
			out.prev = static_cast<uint32_t>(number(near[0][0]));
		}
		if (!near.empty() && near[0][1]) {
			out.next = static_cast<uint32_t>(number(near[0][1]));
		}
	}
	if (board == scores::Board::Episode || board == scores::Board::Story) {
		const int per = levelsPer(board);
		const std::vector<db::Row> z = c.query(std::string("SELECT (SELECT score FROM ") + b.scores + " WHERE " + b.column +
			" = " + n + " AND `rank` = 0), SUM(score), COUNT(score) FROM level_scores WHERE `rank` = 0 AND level_id BETWEEN " +
			std::to_string(uint64_t(id) * per) + " AND " + std::to_string(uint64_t(id) * per + per - 1));
		if (!z.empty()) {
			if (z[0][0]) {
				out.zeroth = std::stoi(*z[0][0]);
			}
			out.levelSum = z[0][1] ? std::stoll(*z[0][1]) : 0;
			out.levelsWithZeroth = static_cast<int>(number(z[0][2]));
			if (out.zeroth && out.levelsWithZeroth == per) {
				out.cleanliness = cleanliness(board, static_cast<int>(out.levelSum), *out.zeroth);
			}
		}
	}
	const std::vector<db::Row> top = c.query(std::string("SELECT MAX(`rank`) FROM ") + b.scores + " WHERE " + b.column +
		" = " + n);
	out.ranked = !top.empty() && top[0][0] ? number(top[0][0]) + 1 : 0;
	if (board == scores::Board::Level || board == scores::Board::Userlevel) {
		std::string zlib, block;
		out.hasMap = readMap(c, id, zlib);
		if (out.hasMap) {
			if (levels::inflateMap(zlib, block, out.mapError)) {
				out.entities = levels::describeEntities(levels::entityCounts(block));
			}
		}
	}
	return true;
}

std::vector<BoardRun> readBoardRuns(db::Connection& c, scores::Board board, uint32_t id, uint64_t from, unsigned count,
	uint64_t& ranked)
{
	const scores::BoardInfo& b = scores::boardInfo(board);
	const std::string n = std::to_string(id);
	const std::vector<db::Row> top = c.query(std::string("SELECT MAX(`rank`) FROM ") + b.scores + " WHERE " + b.column +
		" = " + n);
	ranked = !top.empty() && top[0][0] ? number(top[0][0]) + 1 : 0;
	std::vector<BoardRun> out;
	if (count == 0 || from >= ranked) {
		return out;
	}
	const bool unfolded = board == scores::Board::Level;
	const std::string sql = std::string("SELECT s.`rank`, s.tied_rank, s.id, ") +
		(unfolded ? "s.parent_type, s.parent_id" : "NULL, NULL") +
		", s.player_id, p.name, s.score, s.og_score, s.frame_count, s.gold_count, s.engine, DATE_FORMAT(s.timestamp, " +
		kTime + "), " + (board == scores::Board::Story ? "s.deaths" : "NULL") + " FROM " + b.scores +
		" s LEFT JOIN players p ON p.id = s.player_id WHERE s." + b.column + " = " + n +
		" AND s.`rank` >= " + std::to_string(from) + " AND s.`rank` < " + std::to_string(from + count) +
		" ORDER BY s.`rank`";
	for (const db::Row& r : c.query(sql)) {
		BoardRun run;
		run.rank = static_cast<unsigned>(number(r[0]));
		run.tiedRank = r[1] ? static_cast<unsigned>(number(r[1])) : run.rank;
		run.id = number(r[2]);
		run.parentType = static_cast<int>(number(r[3]));
		run.parentId = static_cast<uint32_t>(number(r[4]));
		run.playerId = static_cast<uint32_t>(number(r[5]));
		run.player = r[6];
		run.score = integer(r[7]);
		run.ogScore = integer(r[8]);
		run.frames = optionalCount(r[9]);
		run.gold = optionalCount(r[10]);
		run.engine = r[11];
		run.time = r[12].value_or("");
		run.deaths = optionalCount(r[13]);
		out.push_back(std::move(run));
	}
	return out;
}

} // namespace web
