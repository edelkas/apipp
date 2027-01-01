#include "score.h"

#include "db/connection.h"

namespace web {

namespace {

uint64_t number(const std::optional<std::string>& v) { return v ? std::stoull(*v) : 0; }

std::optional<int> integer(const std::optional<std::string>& v)
{
	return v ? std::optional<int>(std::stoi(*v)) : std::nullopt;
}

const uint64_t kParentBase = 1000000000000ULL; // scores::unfoldedId's

// The levels of a run's replay, in its order: a level's own, an episode's
// five, a story's 25 (its episodes by id, their levels by id).
std::vector<std::pair<uint32_t, std::string>> levelsOf(db::Connection& c, scores::Board board, uint32_t id)
{
	std::vector<std::pair<uint32_t, std::string>> out;
	const std::string n = std::to_string(id);
	std::string sql;
	if (board == scores::Board::Episode) {
		sql = "SELECT id, code FROM levels WHERE episode_id = " + n + " ORDER BY id";
	} else if (board == scores::Board::Story) {
		sql = "SELECT l.id, l.code FROM levels l JOIN episodes e ON e.id = l.episode_id WHERE e.story_id = " + n +
			" ORDER BY e.id, l.id";
	} else {
		return out;
	}
	for (const db::Row& r : c.query(sql)) {
		out.push_back({static_cast<uint32_t>(number(r[0])), r[1].value_or("")});
	}
	return out;
}

} // namespace

bool unfoldedParts(uint64_t id, int& parentType, uint32_t& parentId, unsigned& index)
{
	if (id < kParentBase) {
		return false;
	}
	parentType = static_cast<int>(id / kParentBase);
	parentId = static_cast<uint32_t>(id % kParentBase / 100);
	index = static_cast<unsigned>(id % 100);
	return parentType == 1 || parentType == 2;
}

bool readReplay(db::Connection& c, scores::Board board, uint64_t id, std::string& zlib)
{
	const std::vector<db::Row> rows = c.query(std::string("SELECT data FROM ") + scores::boardInfo(board).replays +
		" WHERE id = " + std::to_string(id));
	if (rows.empty() || !rows[0][0]) {
		return false;
	}
	zlib = *rows[0][0];
	return true;
}

bool readScoreDetail(db::Connection& c, scores::Board board, uint64_t id, ScoreDetail& out)
{
	out = ScoreDetail();
	out.board = board;
	const scores::BoardInfo& b = scores::boardInfo(board);
	const bool unfolded = board == scores::Board::Level;
	const bool named = board == scores::Board::Level || board == scores::Board::Userlevel;
	const std::string sql = std::string("SELECT s.`rank`, s.tied_rank, s.id, ") +
		(unfolded ? "s.parent_type, s.parent_id" : "NULL, NULL") +
		", s.player_id, p.name, s.score, s.og_score, s.frame_count, s.gold_count, s.engine,"
		" DATE_FORMAT(s.timestamp, '%Y-%m-%d %H:%i'), s." + b.column + ", s.obsolete, bl.player_id IS NOT NULL, b.mode, " +
		(board == scores::Board::Userlevel ? "''" : "b.code") + ", " + (named ? "b.name" : "''") + ", " +
		(board == scores::Board::Episode || board == scores::Board::Story ? "s.splits, s.part_scores" : "NULL, NULL") + ", " +
		(board == scores::Board::Story ? "s.deaths" : "NULL") + " FROM " + b.scores +
		" s JOIN " + b.boards + " b ON b.id = s." + b.column +
		" LEFT JOIN players p ON p.id = s.player_id LEFT JOIN blacklist bl ON bl.player_id = s.player_id WHERE s.id = " +
		std::to_string(id);
	const std::vector<db::Row> rows = c.query(sql);
	if (rows.empty()) {
		return false;
	}
	const db::Row& r = rows[0];
	BoardRun& run = out.run;
	run.ranked = r[0].has_value();
	run.rank = static_cast<unsigned>(number(r[0]));
	run.tiedRank = r[1] ? static_cast<unsigned>(number(r[1])) : run.rank;
	run.id = number(r[2]);
	run.parentType = static_cast<int>(number(r[3]));
	run.parentId = static_cast<uint32_t>(number(r[4]));
	run.playerId = static_cast<uint32_t>(number(r[5]));
	run.player = r[6];
	run.score = integer(r[7]);
	run.ogScore = integer(r[8]);
	run.frames = r[9] ? std::optional<unsigned>(static_cast<unsigned>(number(r[9]))) : std::nullopt;
	run.gold = r[10] ? std::optional<unsigned>(static_cast<unsigned>(number(r[10]))) : std::nullopt;
	run.engine = r[11];
	run.time = r[12].value_or("");
	run.boardId = static_cast<uint32_t>(number(r[13]));
	run.obsolete = number(r[14]) != 0;
	run.blacklisted = number(r[15]) != 0;
	out.mode = static_cast<int>(number(r[16]));
	run.code = r[17].value_or("");
	out.name = r[18].value_or("");
	out.hasSplits = r[19].has_value() && r[20].has_value();
	if (out.hasSplits) {
		out.splits = scores::unpackInts(*r[19]);
		out.partScores = scores::unpackInts(*r[20]);
	}
	if (r[21]) {
		run.deaths = static_cast<unsigned>(number(r[21]));
	}

	// The replay: the run's, or (an unfolded run) the level's part of its
	// parent's.
	int parentType = 0;
	uint32_t parentId = 0;
	unsigned index = 0;
	const bool part = unfolded && run.parentType != 0 && unfoldedParts(run.id, parentType, parentId, index);
	const scores::Board source = part ? (parentType == 1 ? scores::Board::Episode : scores::Board::Story) : board;
	std::string zlib, raw;
	out.hasReplay = readReplay(c, source, part ? parentId : run.id, zlib);
	if (!out.hasReplay) {
		return true;
	}
	std::vector<std::string> levelReplays;
	if (!levels::inflateReplay(zlib, raw, out.replayError) || !levels::splitReplay(raw, levelReplays, out.replayError)) {
		return true;
	}
	if (levelReplays.size() != static_cast<size_t>(scores::boardInfo(source).levels)) {
		out.replayError = "the replay holds " + std::to_string(levelReplays.size()) + " levels, not " +
			std::to_string(scores::boardInfo(source).levels);
		return true;
	}
	// The levels' codes: an episode's or story's; none for a level's own
	// (the page names the board), the run's level for an unfolded part.
	std::vector<std::pair<uint32_t, std::string>> codes;
	if (part) {
		if (index >= levelReplays.size()) {
			out.replayError = "the run's place in its parent's replay is past its end";
			return true;
		}
		levelReplays = {levelReplays[index]};
	} else {
		codes = levelsOf(c, board, run.boardId);
	}
	for (size_t i = 0; i < levelReplays.size(); i++) {
		levels::LevelReplay level;
		if (!levels::readLevelReplay(levelReplays[i], level, out.replayError)) {
			out.replayError = (levelReplays.size() > 1 ? "level " + std::to_string(i + 1) + ": " : std::string()) +
				out.replayError;
			out.parts.clear();
			return true;
		}
		ScorePart p;
		if (i < codes.size()) {
			p.levelId = codes[i].first;
			p.code = codes[i].second;
		}
		p.frames = level.frames;
		for (const std::string& inputs : level.inputs) {
			p.players.push_back(levels::inputRuns(inputs));
		}
		out.parts.push_back(std::move(p));
	}
	if (board == scores::Board::Level || board == scores::Board::Userlevel) {
		if (!part || parentType == 1) {
			out.attractReplay = levelReplays[0];
			out.attractReplay[0] = 0; // a level's (as the game writes it; deserialize ignores it)
			out.attractLevel = run.boardId;
			std::string map;
			out.hasMap = readMap(c, run.boardId, map);
		}
	}
	return true;
}

} // namespace web
