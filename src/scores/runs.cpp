#include "runs.h"

#include <map>

#include <zlib.h>

#include "app/log.h"
#include "db/player_stats.h"

namespace scores {

namespace {

const BoardInfo kBoards[] = {
	{Board::Level, "level", "level_scores", "level_id", "level_replays", "levels", 0, 1},
	{Board::Episode, "episode", "episode_scores", "episode_id", "episode_replays", "episodes", 1, 5},
	{Board::Story, "story", "story_scores", "story_id", "story_replays", "stories", 2, 25},
	{Board::Userlevel, "userlevel", "userlevel_scores", "userlevel_id", "level_replays", "userlevels", 0, 1},
};

// A run's score for picking a player's best: ngine's once simulated (NULL if
// it did not win), else the server's (an archived run without a replay).
const char* const kEffectiveScore = "CASE WHEN engine IS NULL THEN og_score ELSE score END";

const size_t kRunsPerNgine = 100;   // replays per ngine call (the command line stays short)
const size_t kReplaysPerInsert = 50; // blobs per INSERT

template <typename T>
std::string idList(const T& ids)
{
	std::string out;
	for (const auto& id : ids) {
		out += (out.empty() ? "" : ",") + std::to_string(id);
	}
	return out;
}

std::string orNull(const std::optional<int64_t>& v) { return v ? std::to_string(*v) : std::string("NULL"); }

bool inflate(const std::string& z, std::string& out)
{
	out.assign(1 << 20, '\0'); // a level block is at most 0x4c6 + 5 * 0xffff bytes
	uLongf length = static_cast<uLongf>(out.size());
	if (uncompress(reinterpret_cast<Bytef*>(&out[0]), &length, reinterpret_cast<const Bytef*>(z.data()),
			static_cast<uLong>(z.size())) != Z_OK) {
		return false;
	}
	out.resize(length);
	return true;
}

} // namespace

void Stats::add(const Stats& o)
{
	archived += o.archived;
	players += o.players;
	replays += o.replays;
	simulated += o.simulated;
	scored += o.scored;
	failed += o.failed;
	mismatches += o.mismatches;
	unfolded += o.unfolded;
	boardsRanked += o.boardsRanked;
}

const BoardInfo& boardInfo(Board board) { return kBoards[static_cast<int>(board)]; }

bool parseBoard(const std::string& name, Board& board)
{
	for (const BoardInfo& b : kBoards) {
		if (name == b.name) {
			board = b.board;
			return true;
		}
	}
	return false;
}

int64_t levelScore(uint32_t frames, uint32_t gold)
{
	// 90 s, 1/60 s a tick but the winning one, 2 s a gold piece.
	return 5400 - (static_cast<int64_t>(frames) - 1) + 120 * static_cast<int64_t>(gold);
}

std::string packInts(const std::vector<int32_t>& values)
{
	std::string out;
	for (int32_t v : values) {
		const uint32_t u = static_cast<uint32_t>(v);
		for (int i = 0; i < 4; i++) {
			out.push_back(static_cast<char>((u >> (8 * i)) & 0xff));
		}
	}
	return out;
}

std::vector<int32_t> unpackInts(const std::string& bytes)
{
	std::vector<int32_t> out;
	for (size_t i = 0; i + 4 <= bytes.size(); i += 4) {
		uint32_t u = 0;
		for (int k = 0; k < 4; k++) {
			u |= static_cast<uint32_t>(static_cast<unsigned char>(bytes[i + k])) << (8 * k);
		}
		out.push_back(static_cast<int32_t>(u));
	}
	return out;
}

void runParts(Board board, const SimRun& run, std::vector<int32_t>& splits, std::vector<int32_t>& partScores)
{
	splits.clear();
	partScores.clear();
	for (const Split& s : run.splits) {
		if (s.status == "Unplayed") {
			break;
		}
		splits.push_back(static_cast<int32_t>(toSixtieths(s.score)));
		// As unfolding scores it: a story's level from its winning attempt.
		partScores.push_back(s.status == "Win" ? static_cast<int32_t>(levelScore(board == Board::Story ? s.attemptFrames
			: s.frames, s.gold)) : kNoPartScore);
	}
}

std::string pendingCondition(Board board)
{
	return board == Board::Episode || board == Board::Story ? "(s.engine IS NULL OR s.splits IS NULL)" : "s.engine IS NULL";
}

uint64_t unfoldedId(int parentType, uint32_t parentId, int levelIndex)
{
	return static_cast<uint64_t>(parentType) * 1000000000000ULL + static_cast<uint64_t>(parentId) * 100ULL +
		static_cast<uint64_t>(levelIndex);
}

// -- archiving -------------------------------------------------------------------------

std::vector<uint32_t> Keeper::archive(Board board, const std::vector<NewRun>& runs, Stats& stats)
{
	const BoardInfo& b = boardInfo(board);
	std::vector<uint32_t> added;
	if (runs.empty()) {
		return added;
	}
	std::vector<uint32_t> ids;
	for (const NewRun& r : runs) {
		ids.push_back(r.replayId);
	}
	std::set<uint32_t> known;
	for (const db::Row& row : c_.query(std::string("SELECT id FROM ") + b.scores + " WHERE id IN (" + idList(ids) + ")")) {
		known.insert(static_cast<uint32_t>(std::stoul(*row[0])));
	}
	db::Transaction t(c_);
	// One time for the batch: its runs' and their players' last seen.
	const std::string now = db::utcNow(c_);
	std::set<uint32_t> players;
	std::string scoreRows;
	std::vector<std::string> replayRows;
	for (const NewRun& r : runs) {
		if (!known.insert(r.replayId).second) {
			continue; // known (or twice in the list)
		}
		players.insert(r.playerId);
		scoreRows += std::string(scoreRows.empty() ? "" : ",") + "(" + std::to_string(r.replayId) + "," +
			std::to_string(r.playerId) + "," + std::to_string(r.boardId) + "," + orNull(r.ogScore) + "," + c_.quote(now) + ")";
		if (!r.replay.empty()) {
			replayRows.push_back("(" + std::to_string(r.replayId) + "," + db::Connection::blob(r.replay) + ")");
		}
		added.push_back(r.replayId);
	}
	if (added.empty()) {
		return added;
	}
	std::string playerRows;
	for (uint32_t p : players) {
		playerRows += std::string(playerRows.empty() ? "" : ",") + "(" + std::to_string(p) + ")";
	}
	stats.players += static_cast<int>(c_.exec("INSERT IGNORE INTO players (id) VALUES " + playerRows));
	c_.exec(std::string("INSERT INTO ") + b.scores + " (id, player_id, " + b.column + ", og_score, `timestamp`) VALUES " +
		scoreRows);
	for (size_t i = 0; i < replayRows.size(); i += kReplaysPerInsert) {
		std::string sql = std::string("INSERT IGNORE INTO ") + b.replays + " (id, data) VALUES ";
		for (size_t k = i; k < replayRows.size() && k < i + kReplaysPerInsert; k++) {
			sql += (k == i ? "" : ",") + replayRows[k];
		}
		stats.replays += static_cast<int>(c_.exec(sql));
	}
	db::notePlayerRuns(c_, players, now, board == Board::Userlevel);
	t.commit();
	stats.archived += static_cast<int>(added.size());
	return added;
}

// -- simulating ------------------------------------------------------------------------

bool Keeper::loadMap(Board board, uint32_t boardId, std::vector<std::string>& blocks, std::string& error)
{
	const BoardInfo& b = boardInfo(board);
	const uint32_t first = boardId * static_cast<uint32_t>(b.levels);
	std::vector<uint32_t> levels;
	for (int k = 0; k < b.levels; k++) {
		levels.push_back(first + static_cast<uint32_t>(k));
	}
	std::map<uint32_t, std::string> found;
	for (const db::Row& row : c_.query("SELECT id, data FROM map_data WHERE id IN (" + idList(levels) + ")")) {
		found[static_cast<uint32_t>(std::stoul(*row[0]))] = row[1].value_or(std::string());
	}
	blocks.clear();
	for (uint32_t id : levels) {
		auto it = found.find(id);
		std::string block;
		if (it == found.end()) {
			error = "no map data for level " + std::to_string(id);
			return false;
		}
		if (!inflate(it->second, block)) {
			error = "the map data of level " + std::to_string(id) + " does not inflate";
			return false;
		}
		blocks.push_back(std::move(block));
	}
	return true;
}

bool Keeper::simulateBoard(Board board, uint32_t boardId, const std::vector<uint64_t>& ids, Stats& stats,
	std::string& error)
{
	const BoardInfo& b = boardInfo(board);
	if (ids.empty()) {
		return true;
	}
	std::vector<std::string> blocks;
	if (!loadMap(board, boardId, blocks, error)) {
		return false;
	}
	// The runs with a replay (unfolded level runs have none: their parents
	// are simulated instead).
	struct Run {
		uint64_t id;
		uint32_t playerId;
		std::optional<int64_t> ogScore;
		std::string timestamp;
		std::string replay;
		SimRun result;
	};
	std::vector<Run> runs;
	for (const db::Row& row : c_.query(std::string("SELECT s.id, s.player_id, s.og_score, s.`timestamp`, r.data FROM ") +
			b.scores + " s JOIN " + b.replays + " r ON r.id = s.id WHERE s.id IN (" + idList(ids) + ") AND s." +
			b.column + " = " + std::to_string(boardId) + " ORDER BY s.id")) {
		Run r;
		r.id = std::stoull(*row[0]);
		r.playerId = static_cast<uint32_t>(std::stoul(*row[1]));
		if (row[2]) {
			r.ogScore = std::stoll(*row[2]);
		}
		r.timestamp = row[3].value_or(std::string());
		r.replay = row[4].value_or(std::string());
		runs.push_back(std::move(r));
	}
	if (runs.empty()) {
		return true;
	}
	std::string engine;
	for (size_t i = 0; i < runs.size(); i += kRunsPerNgine) {
		std::vector<std::string> replays;
		for (size_t k = i; k < runs.size() && k < i + kRunsPerNgine; k++) {
			replays.push_back(runs[k].replay);
		}
		std::vector<SimRun> results;
		if (!ngine_.simulate(blocks, replays, results, engine, error)) {
			error = std::string(b.name) + " " + std::to_string(boardId) + ": " + error;
			return false;
		}
		for (size_t k = 0; k < results.size(); k++) {
			runs[i + k].result = std::move(results[k]);
		}
	}

	db::Transaction t(c_);
	std::set<uint32_t> unfoldedLevels, unfoldedPlayers;
	for (Run& r : runs) {
		const SimRun& s = r.result;
		const bool win = s.simulated && s.status == "Win" && s.hasScore;
		const std::optional<int64_t> score = win ? std::optional<int64_t>(toSixtieths(s.score)) : std::nullopt;
		// Episodes and stories: the levels' splits and scores (and a story's
		// deaths); "" when not simulated, so that the run is not pending.
		std::string parts;
		if (board == Board::Episode || board == Board::Story) {
			std::vector<int32_t> splits, partScores;
			if (s.simulated) {
				runParts(board, s, splits, partScores);
			}
			parts = ", splits = " + db::Connection::blob(packInts(splits)) + ", part_scores = " + db::Connection::blob(packInts(partScores));
			if (board == Board::Story) {
				parts += ", deaths = " + (s.simulated && s.deaths >= 0 ? std::to_string(s.deaths) : std::string("NULL"));
			}
		}
		c_.exec(std::string("UPDATE ") + b.scores + " SET score = " + orNull(score) + ", frame_count = " +
			(s.simulated ? std::to_string(s.frames) : "NULL") + ", gold_count = " +
			(s.simulated ? std::to_string(s.gold) : "NULL") + ", engine = " + c_.quote(engine) + parts + " WHERE id = " +
			std::to_string(r.id));
		stats.simulated++;
		if (win) {
			stats.scored++;
			if (r.ogScore && *r.ogScore != *score) {
				stats.mismatches++;
				APIPP_LOG_DEBUG("%s %u run %llu: ngine %lld, the server %lld (60ths)", b.name, boardId,
					static_cast<unsigned long long>(r.id), static_cast<long long>(*score),
					static_cast<long long>(*r.ogScore));
			}
		} else {
			stats.failed++;
			APIPP_LOG_INFO("%s %u run %llu: no score (%s)", b.name, boardId, static_cast<unsigned long long>(r.id),
				s.simulated ? s.status.c_str() : s.error.c_str());
		}
		if (win && (board == Board::Episode || board == Board::Story)) {
			const int before = stats.unfolded;
			unfold(board, boardId, r.id, r.playerId, r.timestamp, engine, s, unfoldedLevels, stats);
			if (stats.unfolded != before) {
				unfoldedPlayers.insert(r.playerId); // (a level run: perhaps a level new to them)
			}
		}
	}
	db::notePlayerRuns(c_, unfoldedPlayers, "");
	refreshBoard(board, boardId);
	stats.boardsRanked++;
	for (uint32_t level : unfoldedLevels) {
		refreshBoard(Board::Level, level);
		stats.boardsRanked++;
	}
	t.commit();
	return true;
}

// An episode or story run's levels as level runs: each level it won, with
// the score a level run with the same play would get (90 s, plus 2 s a
// gold, less the level's ticks but the winning one). Kept when it beats the
// player's best on the level, or they have none there.
void Keeper::unfold(Board board, uint32_t boardId, uint64_t runId, uint32_t playerId, const std::string& timestamp,
	const std::string& engine, const SimRun& run, std::set<uint32_t>& levels, Stats& stats)
{
	const BoardInfo& b = boardInfo(board);
	const int parentType = board == Board::Episode ? 1 : 2;
	for (size_t k = 0; k < run.splits.size() && k < static_cast<size_t>(b.levels); k++) {
		const Split& s = run.splits[k];
		if (s.status != "Win") {
			continue;
		}
		// A story's clock runs over retries: its level run is the winning
		// (last) attempt alone. An episode level has one attempt.
		const uint32_t frames = board == Board::Story ? s.attemptFrames : s.frames;
		const int64_t score = levelScore(frames, s.gold);
		if (board == Board::Episode) {
			// The episode's clock is carried from level to level, the gold
			// added at once: what the level added to it must agree.
			const double before = k == 0 ? 90.0 : run.splits[k - 1].score;
			const int64_t fromClock = 5400 + toSixtieths(s.score) - toSixtieths(before);
			if (fromClock != score) {
				APIPP_LOG_WARNING("episode run %llu level %zu: %lld from the clock, %lld from ticks and gold",
					static_cast<unsigned long long>(runId), k, static_cast<long long>(fromClock),
					static_cast<long long>(score));
			}
		}
		if (score <= 0) {
			continue; // over a level's time: not a level run
		}
		const uint32_t level = boardId * static_cast<uint32_t>(b.levels) + static_cast<uint32_t>(k);
		const uint64_t id = unfoldedId(parentType, static_cast<uint32_t>(runId), static_cast<int>(k));
		const bool exists = !c_.query("SELECT 1 FROM level_scores WHERE id = " + std::to_string(id)).empty();
		// The player's best there (effective score), and their best scored run:
		// a tie with a run ngine never scored still verifies that play.
		const db::Row best = c_.query(std::string("SELECT MAX(") + kEffectiveScore + "), MAX(score) FROM level_scores " +
			"WHERE level_id = " + std::to_string(level) + " AND player_id = " + std::to_string(playerId) + " AND id <> " +
			std::to_string(id)).at(0);
		const bool beats = !best[0] || score > std::stoll(*best[0]) ||
			(score == std::stoll(*best[0]) && (!best[1] || std::stoll(*best[1]) < score));
		const std::string fields = "score = " + std::to_string(score) + ", frame_count = " + std::to_string(frames) +
			", gold_count = " + std::to_string(s.gold) + ", engine = " + c_.quote(engine);
		if (exists) {
			c_.exec("UPDATE level_scores SET " + fields + " WHERE id = " + std::to_string(id));
		} else if (beats) {
			c_.exec("INSERT INTO level_scores (id, player_id, level_id, score, og_score, frame_count, gold_count, engine, "
				"`timestamp`, parent_type, parent_id) VALUES (" + std::to_string(id) + "," + std::to_string(playerId) + "," +
				std::to_string(level) + "," + std::to_string(score) + ",NULL," + std::to_string(frames) + "," +
				std::to_string(s.gold) + "," + c_.quote(engine) + "," + c_.quote(timestamp) + "," +
				std::to_string(parentType) + "," + std::to_string(runId) + ")");
		} else {
			continue;
		}
		levels.insert(level);
		stats.unfolded++;
	}
}

// -- the derived state -----------------------------------------------------------------

void Keeper::refreshBoard(Board board, uint32_t boardId)
{
	const BoardInfo& b = boardInfo(board);
	const std::string t = b.scores;
	const std::string where = std::string(b.column) + " = " + std::to_string(boardId);
	// One run per player is not obsolete: their best by the effective score
	// (runs with none come last). A run not simulated, such as an archived one
	// without a replay, counts with the server's score: when it is the best,
	// the player is not ranked there. Among equal ones, a scored run comes
	// first (the same play, verified, as an unfolded run often is), then the
	// lowest id.
	const std::string e = std::string("(") + kEffectiveScore + ")";
	// (Only the rows that change are written: about half the time of
	// rewriting a board, 100 ms for the largest, 6,174 runs.)
	c_.exec("UPDATE " + t + " s JOIN (SELECT id, ROW_NUMBER() OVER (PARTITION BY player_id ORDER BY " + e +
		" IS NULL, " + e + " DESC, score IS NULL, id) AS n FROM " + t + " WHERE " + where +
		") w ON w.id = s.id SET s.obsolete = (w.n > 1) WHERE s.obsolete <> (w.n > 1)");
	// The ranks: the bests of players not blacklisted, by score, ties by id
	// (rank) or sharing one (tied_rank); NULL for the rest.
	c_.exec("UPDATE " + t + " s LEFT JOIN (SELECT id, ROW_NUMBER() OVER (ORDER BY score DESC, id) - 1 AS r, "
		"RANK() OVER (ORDER BY score DESC) - 1 AS tr FROM " + t + " WHERE " + where +
		" AND NOT obsolete AND score IS NOT NULL AND player_id NOT IN (SELECT player_id FROM blacklist)) k "
		"ON k.id = s.id SET s.`rank` = k.r, s.tied_rank = k.tr WHERE s." + where +
		" AND NOT (s.`rank` <=> k.r AND s.tied_rank <=> k.tr)");
	c_.exec(std::string("UPDATE ") + b.boards + " SET scores = (SELECT COUNT(*) FROM " + t + " WHERE " + where +
		" AND `rank` IS NOT NULL) WHERE id = " + std::to_string(boardId));
}

std::vector<uint64_t> Keeper::pendingRuns(Board board, uint32_t boardId)
{
	const BoardInfo& b = boardInfo(board);
	std::vector<uint64_t> ids;
	for (const db::Row& row : c_.query(std::string("SELECT s.id FROM ") + b.scores + " s JOIN " + b.replays +
			" r ON r.id = s.id WHERE s." + b.column + " = " + std::to_string(boardId) + " AND " + pendingCondition(board))) {
		ids.push_back(std::stoull(*row[0]));
	}
	return ids;
}

int Keeper::refreshPlayer(uint32_t playerId)
{
	int boards = 0;
	for (const BoardInfo& b : kBoards) {
		for (const db::Row& row : c_.query(std::string("SELECT DISTINCT ") + b.column + " FROM " + b.scores +
				" WHERE player_id = " + std::to_string(playerId))) {
			refreshBoard(b.board, static_cast<uint32_t>(std::stoul(*row[0])));
			boards++;
		}
	}
	return boards;
}

} // namespace scores
