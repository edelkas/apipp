#include "scorelist.h"

#include "db/connection.h"
#include "web/search.h"

namespace web {

namespace {

// Level runs unfolded from an episode or story run have made ids, from
// 10^12 (scores/runs.cpp: unfoldedId), not in the order of the server's
// replay ids: the list leaves them out (their parent runs are in their
// own types' lists; the levels' leaderboards show them).
const char* const kSubmitted = "4294967296";

uint64_t number(const std::optional<std::string>& v) { return v ? std::stoull(*v) : 0; }

std::optional<int> integer(const std::optional<std::string>& v)
{
	return v ? std::optional<int>(std::stoi(*v)) : std::nullopt;
}

std::optional<unsigned> optionalCount(const std::optional<std::string>& v)
{
	return v ? std::optional<unsigned>(static_cast<unsigned>(std::stoul(*v))) : std::nullopt;
}

// A parameter's last value ("" none): a form's checkbox follows a hidden
// field of the same name, so that unticked it still says so.
std::string last(const std::multimap<std::string, std::string>& params, const char* name)
{
	std::string v;
	const auto range = params.equal_range(name);
	for (auto it = range.first; it != range.second; ++it) {
		v = it->second;
	}
	return v;
}

bool digits(const std::string& s, size_t most)
{
	return !s.empty() && s.size() <= most && s.find_first_not_of("0123456789") == std::string::npos;
}

const char* plural(scores::Board board)
{
	return board == scores::Board::Episode ? "episodes" : board == scores::Board::Story ? "stories" : "levels";
}

// The boards the mode and tab name, as a condition on the scores' board
// column: each (mode, tab) of the boards' table is a run of ids with no
// other boards between (the fixture's; checked here: its count spans its
// range), so a range each; else a subquery. "" when every board matches;
// false when none does.
bool boardCondition(db::Connection& c, const ScoreQuery& q, std::string& condition)
{
	condition.clear();
	if (q.mode < 0 && q.tab < 0) {
		return true;
	}
	const scores::BoardInfo& b = scores::boardInfo(q.board);
	const std::string column = std::string("s.") + b.column;
	std::string ranges;
	int groups = 0, matching = 0;
	bool contiguous = true;
	for (const db::Row& r : c.query(std::string("SELECT mode, tab, MIN(id), MAX(id), COUNT(*) FROM ") + b.boards +
			 " GROUP BY mode, tab ORDER BY MIN(id)")) {
		groups++;
		const int mode = static_cast<int>(number(r[0])), tab = static_cast<int>(number(r[1]));
		if ((q.mode >= 0 && mode != q.mode) || (q.tab >= 0 && tab != q.tab)) {
			continue;
		}
		matching++;
		const uint64_t lo = number(r[2]), hi = number(r[3]);
		contiguous = contiguous && hi - lo + 1 == number(r[4]);
		ranges += std::string(ranges.empty() ? "" : " OR ") + column + " BETWEEN " + std::to_string(lo) + " AND " +
			std::to_string(hi);
	}
	if (matching == 0) {
		return false;
	}
	if (!contiguous) {
		std::string where;
		if (q.mode >= 0) {
			where = "mode = " + std::to_string(q.mode);
		}
		if (q.tab >= 0) {
			where += (where.empty() ? "" : " AND ") + std::string("tab = ") + std::to_string(q.tab);
		}
		condition = column + " IN (SELECT id FROM " + b.boards + " WHERE " + where + ")";
	} else if (matching < groups) {
		condition = "(" + ranges + ")";
	}
	return true;
}

// The query's conditions on `s`, the scores table, joined by AND.
bool conditions(db::Connection& c, const ScoreQuery& q, std::string& where)
{
	std::string boards;
	if (!boardCondition(c, q, boards)) {
		return false;
	}
	std::vector<std::string> parts;
	if (q.board == scores::Board::Level) {
		parts.push_back(std::string("s.id < ") + kSubmitted);
	}
	if (!boards.empty()) {
		parts.push_back(boards);
	}
	if (q.rankMin >= 0) {
		parts.push_back("s.`rank` >= " + std::to_string(q.rankMin));
	}
	if (q.rankMax >= 0) {
		parts.push_back("s.`rank` <= " + std::to_string(q.rankMax));
	}
	if (q.player >= 0) {
		parts.push_back("s.player_id = " + std::to_string(q.player));
	}
	// A ranked run is a best one of a player not blacklisted
	// (scores/runs.cpp: refreshBoard): with a rank range, both conditions
	// go without saying, and left out they leave the (rank, board) index
	// covering the query.
	if (!q.obsolete && !q.ranked()) {
		parts.push_back("NOT s.obsolete");
	}
	if (!q.blacklisted && !q.ranked()) {
		parts.push_back("s.player_id NOT IN (SELECT player_id FROM blacklist)");
	}
	where.clear();
	for (const std::string& p : parts) {
		where += (where.empty() ? "" : " AND ") + p;
	}
	if (where.empty()) {
		where = "TRUE";
	}
	return true;
}

std::string noBoards(const ScoreQuery& q)
{
	std::string where;
	if (q.tab >= 0) {
		const std::string label = tabLabel(q.mode, q.tab);
		where = label.empty() ? "that tab" : "the " + label + " tab";
	}
	if (q.mode >= 0) {
		where += (where.empty() ? "" : " of ") + std::string(q.mode == 1 ? "co-op" : "solo");
	}
	return std::string("There are no ") + plural(q.board) + " in " + where + ".";
}

} // namespace

bool parseScoreQuery(const std::multimap<std::string, std::string>& params, ScoreQuery& q, std::string& error)
{
	error.clear();
	q = ScoreQuery();
	const std::string type = last(params, "type");
	if (type == "episode") {
		q.board = scores::Board::Episode;
	} else if (type == "story") {
		q.board = scores::Board::Story;
	} else if (!type.empty() && type != "level") {
		error = "The type is level, episode or story.";
	}
	const std::string mode = last(params, "mode");
	if (mode == "solo") {
		q.mode = 0;
	} else if (mode == "coop") {
		q.mode = 1;
	} else if (!mode.empty() && error.empty()) {
		error = "The mode is solo or coop (race has no scores).";
	}
	const std::string tab = last(params, "tab");
	if (!tab.empty()) {
		if (digits(tab, 1) && !tabLabel(q.mode, std::atoi(tab.c_str())).empty()) {
			q.tab = std::atoi(tab.c_str());
		} else if (error.empty()) {
			error = q.mode < 0 ? "No such tab." : std::string("No such tab in ") + modeName(q.mode) + ".";
		}
	}
	auto bound = [&](const char* name, int64_t& out) {
		const std::string v = last(params, name);
		if (v.empty()) {
			return;
		}
		if (digits(v, 9)) {
			out = std::stoll(v);
		} else if (error.empty()) {
			error = "Ranks are numbers from 0 (0th).";
		}
	};
	bound("rank_min", q.rankMin);
	bound("rank_max", q.rankMax);
	if (q.rankMin >= 0 && q.rankMax >= 0 && q.rankMin > q.rankMax && error.empty()) {
		error = "The ranks' range ends before it starts.";
	}
	const std::string player = last(params, "player");
	if (!player.empty()) {
		if (digits(player, 10) && std::stoull(player) <= 0xffffffffULL) {
			q.player = static_cast<int64_t>(std::stoull(player));
		} else if (error.empty()) {
			error = "The player is a player id (a number).";
		}
	}
	const std::string obsolete = last(params, "obsolete"), blacklisted = last(params, "blacklisted");
	q.obsolete = obsolete != "0";
	q.blacklisted = blacklisted == "1";
	return error.empty();
}

std::string scoreQueryString(const ScoreQuery& q)
{
	std::string s;
	auto add = [&s](const std::string& kv) { s += (s.empty() ? "" : "&") + kv; };
	if (q.board != scores::Board::Level) {
		add(std::string("type=") + scores::boardInfo(q.board).name);
	}
	if (q.mode >= 0) {
		add(std::string("mode=") + (q.mode == 1 ? "coop" : "solo"));
	}
	if (q.tab >= 0) {
		add("tab=" + std::to_string(q.tab));
	}
	if (q.rankMin >= 0) {
		add("rank_min=" + std::to_string(q.rankMin));
	}
	if (q.rankMax >= 0) {
		add("rank_max=" + std::to_string(q.rankMax));
	}
	if (q.player >= 0) {
		add("player=" + std::to_string(q.player));
	}
	if (!q.obsolete) {
		add("obsolete=0");
	}
	if (q.blacklisted) {
		add("blacklisted=1");
	}
	return s;
}

bool readScoreBlock(db::Connection& c, const ScoreQuery& q, const ScoreCursor& at, unsigned count, ScoreBlock& out,
	std::string& error)
{
	out = ScoreBlock();
	error.clear();
	std::string where;
	if (!conditions(c, q, where)) {
		error = noBoards(q);
		return false;
	}
	const bool up = at.after.has_value() && !at.before.has_value();
	if (!at.before && !at.after && at.from > kScoreMaxOffset) {
		error = "That far down the list, the runs are reached page by page.";
		return false;
	}
	if (at.before) {
		where += " AND s.id < " + std::to_string(*at.before);
	} else if (at.after) {
		where += " AND s.id > " + std::to_string(*at.after);
	}
	const scores::BoardInfo& b = scores::boardInfo(q.board);
	// The ids first, from the scores table alone (the planner picks the
	// primary key backwards, or a filter's index then a sort of its ids),
	// then those runs' columns and names. One run more than asked for says
	// whether there are others past the block.
	const std::string ids = std::string("SELECT s.id FROM ") + b.scores + " s WHERE " + where + " ORDER BY s.id " +
		(up ? "ASC" : "DESC") + " LIMIT " + std::to_string(count + 1) +
		(!at.before && !at.after && at.from > 0 ? " OFFSET " + std::to_string(at.from) : std::string());
	const std::string sql = std::string("SELECT s.id, s.") + b.column + ", d.code, s.player_id, p.name, s.score, s.og_score, "
		"s.frame_count, s.gold_count, s.`rank`, s.tied_rank, s.obsolete, s.engine, "
		"DATE_FORMAT(s.timestamp, '%Y-%m-%d %H:%i'), bl.player_id IS NOT NULL FROM (" + ids + ") k JOIN " + b.scores +
		" s ON s.id = k.id JOIN " + b.boards + " d ON d.id = s." + b.column +
		" LEFT JOIN players p ON p.id = s.player_id LEFT JOIN blacklist bl ON bl.player_id = s.player_id ORDER BY s.id " +
		(up ? "ASC" : "DESC");
	std::vector<BoardRun> runs;
	for (const db::Row& r : c.query(sql)) {
		BoardRun run;
		run.id = number(r[0]);
		run.boardId = static_cast<uint32_t>(number(r[1]));
		run.code = r[2].value_or("");
		run.playerId = static_cast<uint32_t>(number(r[3]));
		run.player = r[4];
		run.score = integer(r[5]);
		run.ogScore = integer(r[6]);
		run.frames = optionalCount(r[7]);
		run.gold = optionalCount(r[8]);
		run.ranked = r[9].has_value();
		run.rank = static_cast<unsigned>(number(r[9]));
		run.tiedRank = r[10] ? static_cast<unsigned>(number(r[10])) : run.rank;
		run.obsolete = number(r[11]) != 0;
		run.engine = r[12];
		run.time = r[13].value_or("");
		run.blacklisted = number(r[14]) != 0;
		runs.push_back(std::move(run));
	}
	const bool extra = runs.size() > count;
	if (extra) {
		runs.pop_back(); // (the farthest from the cursor)
	}
	if (up) {
		// The runs newer than `after`, nearest first: the block ending
		// before it. Fewer than asked for: the newest are reached.
		std::vector<BoardRun> newestFirst(runs.rbegin(), runs.rend());
		out.runs = std::move(newestFirst);
		out.from = extra ? at.from : 0;
		out.more = true;
	} else {
		out.runs = std::move(runs);
		out.from = at.from;
		out.more = extra;
	}
	return true;
}

int64_t countScores(db::Connection& c, const ScoreQuery& q)
{
	std::string where;
	if (!conditions(c, q, where)) {
		return -1;
	}
	const scores::BoardInfo& b = scores::boardInfo(q.board);
	try {
		return static_cast<int64_t>(std::stoull(c.scalar("SELECT /*+ MAX_EXECUTION_TIME(" + std::to_string(kScoreCountMs) +
			") */ COUNT(*) FROM (SELECT 1 FROM " + std::string(b.scores) + " s WHERE " + where + " LIMIT " +
			std::to_string(kScoreCountCap + 1) + ") x")));
	} catch (const db::Error& e) {
		if (e.code() == 3024) { // ER_QUERY_TIMEOUT: the limit reached
			return -1;
		}
		throw;
	}
}

} // namespace web
