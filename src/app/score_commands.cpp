// upgrade, scores fetch / simulate / refresh, and the blacklist's effect on
// the boards (docs/scores.md).

#include "commands.h"

#include <chrono>
#include <cstdio>
#include <map>
#include <thread>

#include "scores/answers.h"

#include "app/log.h"
#include "app/network_report.h"
#include "app/steam_account.h"
#include "db/connection.h"
#include "db/traffic.h"
#include "db/players.h"
#include "db/schema.h"
#include "gameside/gameside.h"
#include "scores/ngine.h"
#include "scores/runs.h"
#include "util/progress.h"

namespace app {

using scores::Board;
using scores::BoardInfo;

namespace {

db::ConnectOptions options(const Config& config)
{
	db::ConnectOptions o;
	o.host = config.database.host;
	o.port = config.database.port;
	o.socket = config.database.socket;
	o.user = config.database.user;
	o.password = config.database.password;
	o.database = config.database.database;
	return o;
}

void openCurrent(const Config& config, db::Connection& c)
{
	c.connect(options(config));
	db::requireSchema(c);
}

using scores::fullNames;
using scores::kSimulationOrder;
using scores::serverScore;

std::string boardLabel(Board board, uint32_t id) { return std::string(scores::boardInfo(board).name) + " " + std::to_string(id); }

void printStats(const scores::Stats& s)
{
	std::printf("%d new runs (%d replays); %d simulated: %d scored, %d without a score, %d differing from the server's; "
		"%d level runs unfolded; %d boards ranked\n", s.archived, s.replays, s.simulated, s.scored, s.failed,
		s.mismatches, s.unfolded, s.boardsRanked);
}

// A request, tried as [server] says. `check` says whether the answer is
// good (else why not); the body itself is never logged.
template <typename Request, typename Check>
bool retrying(const Config& config, const std::string& what, Request request, Check check, gameside::Answer& answer)
{
	for (int attempt = 0; attempt <= config.server.retries; attempt++) {
		if (attempt > 0) {
			std::this_thread::sleep_for(std::chrono::seconds(config.server.retryDelay));
		}
		answer = request((config.server.timeout + 10) * 1000);
		std::string error;
		if (!answer.completed) {
			error = "no answer";
		} else if (answer.transport != 3) {
			error = "the request failed";
		} else if (answer.body == "-1337") {
			error = "not authenticated (-1337)";
		} else if (check(answer, error)) {
			return true;
		}
		APIPP_LOG_WARNING("%s (try %d of %d): %s (%zu bytes)", what.c_str(), attempt + 1, config.server.retries + 1,
			error.c_str(), answer.body.size());
	}
	return false;
}

} // namespace

// -- upgrade ---------------------------------------------------------------------------

int upgradeDatabase(const Config& config)
{
	try {
		db::Connection c;
		c.connect(options(config));
		std::string message;
		const bool ok = db::upgradeSchema(c, message);
		if (!ok) {
			APIPP_LOG_ERROR("upgrade: %s", message.c_str());
			return 1;
		}
		APIPP_LOG_INFO("upgrade: database %s: %s", config.database.database.c_str(), message.c_str());
		std::printf("Database %s: %s.\n", config.database.database.c_str(), message.c_str());
		return 0;
	} catch (const db::Error& e) {
		APIPP_LOG_ERROR("upgrade: %s", e.what());
		return 1;
	}
}

// -- scores fetch ----------------------------------------------------------------------

int fetchScores(const Config& config, const std::string& boardName, uint32_t firstId, uint32_t lastId, bool simulate)
{
	Board board;
	if (!scores::parseBoard(boardName, board)) {
		std::fprintf(stderr, "apipp: --board is level, episode, story or userlevel\n");
		return 2;
	}
	const BoardInfo& b = scores::boardInfo(board);
	db::Connection c;
	try {
		openCurrent(config, c);
	} catch (const db::Error& e) {
		APIPP_LOG_ERROR("scores fetch: %s", e.what());
		return 1;
	}
	SteamAccount account;
	std::string error;
	if (!account.start(config.steam, error)) {
		APIPP_LOG_ERROR("scores fetch: %s", error.c_str());
		return 1;
	}
	startGameside(config, account);
	const scores::Ngine ngine(config.general.ngine);
	scores::Keeper keeper(c, ngine);
	scores::Stats total;
	int rc = 0;
	try {
		for (uint32_t id = firstId; id <= lastId && rc == 0; id++) {
			const std::string label = boardLabel(board, id);
			if (c.query(std::string("SELECT 1 FROM ") + b.boards + " WHERE id = " + std::to_string(id)).empty()) {
				APIPP_LOG_WARNING("scores fetch: there is no %s", label.c_str());
				continue;
			}
			gameside::Answer answer;
			const bool got = retrying(config, "get_scores " + label,
				[&](int waitMs) { return gameside::getHighScores(id, b.levelType, 0, waitMs); },
				[&](const gameside::Answer& a, std::string& why) {
					if (a.status != 0) {
						why = "the game did not read it (status " + std::to_string(a.status) + ")";
					} else if (a.scores.levelType != b.levelType || a.scores.id != static_cast<int>(id) ||
						a.scores.queryType != 0) {
						why = "the board is another one";
					}
					return why.empty();
				}, answer);
			if (!got) {
				rc = 1;
				break;
			}
			if (answer.readByApipp) {
				APIPP_LOG_INFO("get_scores %s: the game's JSON reader rejected it (a name ending in a backslash or a quote?): "
					"read by apipp", label.c_str());
			}
			const std::map<int, std::string> names = fullNames(answer.body);

			// The players and names first (a row's name, whole if the
			// answer's JSON has it).
			std::vector<db::SeenName> seen;
			for (const gameside::Score& row : answer.scores.rows) {
				db::SeenName s;
				s.playerId = static_cast<uint32_t>(row.userId);
				auto it = names.find(row.replayId);
				s.raw = it != names.end() ? it->second : row.name;
				s.fromLevelList = it == names.end(); // the game's 16 bytes: possibly cut
				seen.push_back(s);
			}
			db::NameStats nameStats;
			{
				db::Transaction t(c);
				db::recordNames(c, seen, nameStats);
				t.commit();
			}

			// The new runs (and known ones still without a replay), with
			// their replays.
			std::vector<uint32_t> ids;
			for (const gameside::Score& row : answer.scores.rows) {
				ids.push_back(static_cast<uint32_t>(row.replayId));
			}
			std::map<uint32_t, bool> known; // id -> has a replay
			if (!ids.empty()) {
				std::string list;
				for (uint32_t r : ids) {
					list += (list.empty() ? "" : ",") + std::to_string(r);
				}
				for (const db::Row& row : c.query(std::string("SELECT s.id, r.id IS NOT NULL FROM ") + b.scores + " s LEFT JOIN " +
						b.replays + " r ON r.id = s.id WHERE s.id IN (" + list + ")")) {
					known[static_cast<uint32_t>(std::stoul(*row[0]))] = *row[1] == "1";
				}
			}
			std::vector<scores::NewRun> runs;
			std::vector<std::pair<uint32_t, std::string>> lateReplays;
			for (const gameside::Score& row : answer.scores.rows) {
				const uint32_t replayId = static_cast<uint32_t>(row.replayId);
				auto k = known.find(replayId);
				if (k != known.end() && k->second) {
					continue;
				}
				gameside::Answer replay;
				const bool fetched = retrying(config, "get_replay " + std::to_string(replayId) + " (" + label + ")",
					[&](int waitMs) { return gameside::getReplay(replayId, b.levelType, waitMs); },
					[&](const gameside::Answer& a, std::string& why) {
						if (!a.replay.matched || a.replay.data.empty()) {
							why = "not the replay asked for";
						} else if (a.replay.levelId != static_cast<int>(id) || a.replay.playerId != row.userId) {
							why = "the replay is of another board or player";
						}
						return why.empty();
					}, replay);
				if (!fetched) {
					APIPP_LOG_WARNING("scores fetch: %s run %u kept without its replay", label.c_str(), replayId);
				}
				if (k != known.end()) {
					if (fetched) {
						lateReplays.emplace_back(replayId, replay.replay.data);
					}
					continue;
				}
				scores::NewRun run;
				run.replayId = replayId;
				run.playerId = static_cast<uint32_t>(row.userId);
				run.boardId = id;
				run.ogScore = serverScore(row.score);
				if (fetched) {
					run.replay = replay.replay.data;
				}
				runs.push_back(std::move(run));
			}
			scores::Stats stats;
			keeper.archive(board, runs, stats);
			for (const auto& late : lateReplays) {
				stats.replays += static_cast<int>(c.exec(std::string("INSERT IGNORE INTO ") + b.replays + " (id, data) VALUES (" +
					std::to_string(late.first) + "," + db::Connection::blob(late.second) + ")"));
			}
			if (simulate) {
				if (!keeper.simulateBoard(board, id, keeper.pendingRuns(board, id), stats, error)) {
					APIPP_LOG_ERROR("scores fetch: %s", error.c_str());
					rc = 1;
				}
			}
			APIPP_LOG_INFO("scores fetch: %s: %zu rows, %d new (%d replays), %d new players, %d simulated, %d unfolded",
				label.c_str(), answer.scores.rows.size(), stats.archived, stats.replays, nameStats.added, stats.simulated,
				stats.unfolded);
			total.add(stats);
		}
	} catch (const db::Error& e) {
		APIPP_LOG_ERROR("scores fetch: %s", e.what());
		rc = 1;
	}
	stopGameside();
	try {
		db::saveTraffic(c);
	} catch (const db::Error& e) {
		APIPP_LOG_WARNING("scores fetch: the server figures were not saved: %s", e.what());
	}
	printStats(total);
	return rc;
}

// -- scores simulate -------------------------------------------------------------------

int simulateScores(const Config& config, const std::string& boardName, int64_t onlyId, bool redo)
{
	Board only = Board::Level;
	if (!boardName.empty() && !scores::parseBoard(boardName, only)) {
		std::fprintf(stderr, "apipp: --board is level, episode, story or userlevel\n");
		return 2;
	}
	db::Connection c;
	try {
		openCurrent(config, c);
		const scores::Ngine ngine(config.general.ngine);
		scores::Keeper keeper(c, ngine);
		// The boards with runs to simulate, in kSimulationOrder.
		std::vector<std::pair<Board, uint32_t>> boards;
		for (Board board : kSimulationOrder) {
			if (!boardName.empty() && board != only) {
				continue;
			}
			const BoardInfo& b = scores::boardInfo(board);
			std::string sql = std::string("SELECT DISTINCT s.") + b.column + " FROM " + b.scores + " s JOIN " + b.replays +
				" r ON r.id = s.id WHERE " + (redo ? std::string("TRUE") : scores::pendingCondition(board));
			if (onlyId >= 0) {
				sql += " AND s." + std::string(b.column) + " = " + std::to_string(onlyId);
			}
			for (const db::Row& row : c.query(sql + " ORDER BY 1")) {
				boards.emplace_back(board, static_cast<uint32_t>(std::stoul(*row[0])));
			}
		}
		util::Progress progress("simulate");
		scores::Stats total;
		int failedBoards = 0;
		for (size_t i = 0; i < boards.size(); i++) {
			const BoardInfo& b = scores::boardInfo(boards[i].first);
			std::vector<uint64_t> ids;
			if (redo) {
				for (const db::Row& row : c.query(std::string("SELECT s.id FROM ") + b.scores + " s JOIN " + b.replays +
						" r ON r.id = s.id WHERE s." + b.column + " = " + std::to_string(boards[i].second))) {
					ids.push_back(std::stoull(*row[0]));
				}
			} else {
				ids = keeper.pendingRuns(boards[i].first, boards[i].second);
			}
			std::string error;
			if (!keeper.simulateBoard(boards[i].first, boards[i].second, ids, total, error)) {
				APIPP_LOG_ERROR("scores simulate: %s", error.c_str());
				failedBoards++;
			}
			progress.update(static_cast<double>(i + 1) / static_cast<double>(boards.size()),
				boardLabel(boards[i].first, boards[i].second));
		}
		progress.finish(std::to_string(boards.size()) + " boards");
		printStats(total);
		if (failedBoards > 0) {
			std::printf("%d boards could not be simulated (the log says why)\n", failedBoards);
		}
		return failedBoards == 0 ? 0 : 1;
	} catch (const db::Error& e) {
		APIPP_LOG_ERROR("scores simulate: %s", e.what());
		return 1;
	}
}

// -- scores refresh --------------------------------------------------------------------

int refreshScores(const Config& config, const std::string& boardName, int64_t onlyId)
{
	Board only = Board::Level;
	if (!boardName.empty() && !scores::parseBoard(boardName, only)) {
		std::fprintf(stderr, "apipp: --board is level, episode, story or userlevel\n");
		return 2;
	}
	try {
		db::Connection c;
		openCurrent(config, c);
		const scores::Ngine ngine(config.general.ngine);
		scores::Keeper keeper(c, ngine);
		int boards = 0;
		for (Board board : kSimulationOrder) {
			if (!boardName.empty() && board != only) {
				continue;
			}
			const BoardInfo& b = scores::boardInfo(board);
			std::string sql = std::string("SELECT DISTINCT ") + b.column + " FROM " + b.scores;
			if (onlyId >= 0) {
				sql += std::string(" WHERE ") + b.column + " = " + std::to_string(onlyId);
			}
			const std::vector<db::Row> rows = c.query(sql);
			db::Transaction t(c);
			for (const db::Row& row : rows) {
				keeper.refreshBoard(board, static_cast<uint32_t>(std::stoul(*row[0])));
				boards++;
			}
			t.commit();
		}
		std::printf("%d boards refreshed\n", boards);
		APIPP_LOG_INFO("scores refresh: %d boards", boards);
		return 0;
	} catch (const db::Error& e) {
		APIPP_LOG_ERROR("scores refresh: %s", e.what());
		return 1;
	}
}

// -- blacklist's effect ----------------------------------------------------------------

int refreshPlayerBoards(db::Connection& c, uint32_t playerId)
{
	const scores::Ngine none("");
	scores::Keeper keeper(c, none);
	db::Transaction t(c);
	const int boards = keeper.refreshPlayer(playerId);
	t.commit();
	return boards;
}

} // namespace app

// -- scores status ---------------------------------------------------------------------

namespace app {

namespace {

long long asNumber(const std::optional<std::string>& v) { return v ? std::stoll(*v) : 0; }

std::string withCommas(long long n)
{
	std::string digits = std::to_string(n < 0 ? -n : n);
	for (int i = static_cast<int>(digits.size()) - 3; i > 0; i -= 3) {
		digits.insert(static_cast<size_t>(i), ",");
	}
	return (n < 0 ? "-" : "") + digits;
}

std::string percent(long long part, long long whole)
{
	if (whole == 0) {
		return "-";
	}
	char text[16];
	std::snprintf(text, sizeof(text), "%.1f%%", 100.0 * static_cast<double>(part) / static_cast<double>(whole));
	return text;
}

} // namespace

int printScoresStatus(const Config& config)
{
	try {
		db::Connection c;
		openCurrent(config, c);
		std::printf("Scores in %s (schema %d)\n\n", config.database.database.c_str(), db::kSchemaVersion);

		// One row per board type (level runs unfolded from episodes and
		// stories apart: they have no replay of their own).
		struct Line {
			std::string label;
			long long v[13] = {};
		};
		std::vector<Line> lines;
		for (const BoardInfo& b : {scores::boardInfo(Board::Level), scores::boardInfo(Board::Episode),
				 scores::boardInfo(Board::Story), scores::boardInfo(Board::Userlevel)}) {
			for (int unfolded = 0; unfolded < (b.board == Board::Level ? 2 : 1); unfolded++) {
				const std::string where = b.board != Board::Level ? "TRUE"
					: unfolded ? "s.parent_type IS NOT NULL" : "s.parent_type IS NULL";
				const std::vector<db::Row> rows = c.query(std::string("SELECT COUNT(*), SUM(r.id IS NOT NULL), "
					"SUM(s.engine IS NOT NULL), SUM(s.score IS NOT NULL), SUM(s.engine IS NOT NULL AND s.score IS NULL), "
					"SUM(r.id IS NOT NULL AND s.engine IS NULL), SUM(s.og_score IS NOT NULL), SUM(s.score = s.og_score), "
					"SUM(s.score > s.og_score), SUM(s.score < s.og_score), SUM(s.obsolete), SUM(s.`rank` IS NOT NULL), "
					"COUNT(DISTINCT s.") + b.column + ") FROM " + b.scores + " s LEFT JOIN " + b.replays +
					" r ON r.id = s.id WHERE " + where);
				Line l;
				l.label = std::string(b.name) + (unfolded ? " (unfolded)" : "");
				for (int k = 0; k < 13; k++) {
					l.v[k] = asNumber(rows[0][static_cast<size_t>(k)]);
				}
				lines.push_back(l);
			}
		}
		const char* const heads[] = {"runs", "replays", "simulated", "scored", "failed", "pending", "og_score",
			"agree", "ngine >", "ngine <", "obsolete", "ranked", "boards"};
		std::printf("%-19s", "");
		for (const char* h : heads) {
			std::printf(" %10s", h);
		}
		std::printf("\n");
		Line total;
		total.label = "total";
		for (const Line& l : lines) {
			std::printf("%-19s", l.label.c_str());
			for (int k = 0; k < 13; k++) {
				std::printf(" %10s", withCommas(l.v[k]).c_str());
				total.v[k] += l.v[k];
			}
			std::printf("\n");
		}
		std::printf("%-19s", total.label.c_str());
		for (int k = 0; k < 12; k++) {
			std::printf(" %10s", withCommas(total.v[k]).c_str());
		}
		std::printf("\n\n");
		std::printf("  simulated: has an engine; scored: won in ngine; failed: simulated, no win; pending: has a replay,\n"
			"  not simulated yet; agree / ngine > / ngine <: ngine's score against the server's (og_score).\n\n");

		// Simulation coverage and agreement.
		const long long withReplay = total.v[1], simulatedWithReplay = total.v[1] - total.v[5];
		const long long compared = total.v[7] + total.v[8] + total.v[9];
		std::printf("Runs with a replay simulated: %s of %s (%s). Runs without a replay (never simulated): %s.\n",
			withCommas(simulatedWithReplay).c_str(), withCommas(withReplay).c_str(),
			percent(simulatedWithReplay, withReplay).c_str(),
			withCommas(total.v[0] - total.v[1] - lines[1].v[0]).c_str());
		std::printf("Scored runs with a server score: %s; ngine agrees on %s (%s).\n", withCommas(compared).c_str(),
			withCommas(total.v[7]).c_str(), percent(total.v[7], compared).c_str());
		const std::vector<db::Row> far = c.query("SELECT "
			"(SELECT COUNT(*) FROM level_scores WHERE ABS(score - og_score) > 60) + "
			"(SELECT COUNT(*) FROM episode_scores WHERE ABS(score - og_score) > 60) + "
			"(SELECT COUNT(*) FROM story_scores WHERE ABS(score - og_score) > 60) + "
			"(SELECT COUNT(*) FROM userlevel_scores WHERE ABS(score - og_score) > 60), "
			"(SELECT COUNT(*) FROM level_scores WHERE engine IS NOT NULL AND score IS NULL AND og_score IS NOT NULL) + "
			"(SELECT COUNT(*) FROM episode_scores WHERE engine IS NOT NULL AND score IS NULL AND og_score IS NOT NULL) + "
			"(SELECT COUNT(*) FROM story_scores WHERE engine IS NOT NULL AND score IS NULL AND og_score IS NOT NULL) + "
			"(SELECT COUNT(*) FROM userlevel_scores WHERE engine IS NOT NULL AND score IS NULL AND og_score IS NOT NULL)");
		std::printf("Off by more than 1 s: %s; on the server's boards but no win in ngine: %s.\n\n",
			withCommas(asNumber(far[0][0])).c_str(), withCommas(asNumber(far[0][1])).c_str());

		// The unfolded runs, by parent.
		for (const db::Row& r : c.query("SELECT parent_type, COUNT(*), SUM(NOT obsolete), SUM(`rank` IS NOT NULL), "
				"COUNT(DISTINCT parent_id), SUM(`rank` = 0) FROM level_scores WHERE parent_type IS NOT NULL GROUP BY 1")) {
			std::printf("Unfolded from %s runs: %s level runs from %s parents; %s are a player's best, %s ranked, %s "
				"first on their level.\n", asNumber(r[0]) == 1 ? "episode" : "story", withCommas(asNumber(r[1])).c_str(),
				withCommas(asNumber(r[4])).c_str(), withCommas(asNumber(r[2])).c_str(), withCommas(asNumber(r[3])).c_str(),
				withCommas(asNumber(r[5])).c_str());
		}

		// Engines.
		std::map<std::string, long long> engines;
		for (const BoardInfo& b : {scores::boardInfo(Board::Level), scores::boardInfo(Board::Episode),
				 scores::boardInfo(Board::Story), scores::boardInfo(Board::Userlevel)}) {
			for (const db::Row& r : c.query(std::string("SELECT engine, COUNT(*) FROM ") + b.scores +
					" WHERE engine IS NOT NULL GROUP BY engine")) {
				engines[r[0].value_or("?")] += asNumber(r[1]);
			}
		}
		std::printf("Engines:%s", engines.empty() ? " none yet\n" : "\n");
		for (const auto& e : engines) {
			std::printf("  %-28s %s runs\n", e.first.c_str(), withCommas(e.second).c_str());
		}

		// Replays.
		std::printf("Replays:\n");
		for (const char* t : {"level_replays", "episode_replays", "story_replays"}) {
			const std::vector<db::Row> r = c.query(std::string("SELECT COUNT(*), COALESCE(SUM(LENGTH(data)), 0), "
				"COALESCE(MAX(LENGTH(data)), 0) FROM ") + t);
			std::printf("  %-16s %9s, %8.1f MB (largest %s bytes)\n", t, withCommas(asNumber(r[0][0])).c_str(),
				static_cast<double>(asNumber(r[0][1])) / 1e6, withCommas(asNumber(r[0][2])).c_str());
		}

		// Boards.
		std::printf("Boards with runs (with ranked runs) of all:\n");
		for (const BoardInfo& b : {scores::boardInfo(Board::Level), scores::boardInfo(Board::Episode),
				 scores::boardInfo(Board::Story), scores::boardInfo(Board::Userlevel)}) {
			const std::vector<db::Row> r = c.query(std::string("SELECT COUNT(*), SUM(scores > 0), MAX(scores), "
				"(SELECT COUNT(DISTINCT ") + b.column + ") FROM " + b.scores + ") FROM " + b.boards);
			std::printf("  %-10s %9s (%s) of %s; the longest board ranks %s\n", b.name,
				withCommas(asNumber(r[0][3])).c_str(), withCommas(asNumber(r[0][1])).c_str(),
				withCommas(asNumber(r[0][0])).c_str(), withCommas(asNumber(r[0][2])).c_str());
		}

		// Players.
		const std::vector<db::Row> p = c.query("SELECT COUNT(*), SUM(name IS NOT NULL), SUM(name_truncated), "
			"(SELECT COUNT(*) FROM aliases), (SELECT COUNT(*) FROM blacklist) FROM players");
		const std::vector<db::Row> active = c.query("SELECT COUNT(*) FROM (SELECT player_id FROM level_scores UNION "
			"SELECT player_id FROM episode_scores UNION SELECT player_id FROM story_scores UNION "
			"SELECT player_id FROM userlevel_scores) x");
		const std::vector<db::Row> ranked = c.query("SELECT COUNT(*) FROM (SELECT player_id FROM level_scores WHERE `rank` "
			"IS NOT NULL UNION SELECT player_id FROM episode_scores WHERE `rank` IS NOT NULL UNION SELECT player_id FROM "
			"story_scores WHERE `rank` IS NOT NULL UNION SELECT player_id FROM userlevel_scores WHERE `rank` IS NOT NULL) x");
		std::printf("Players: %s (%s named, %s by a cut name only), %s aliases; %s with runs, %s ranked somewhere; %s "
			"blacklisted\n", withCommas(asNumber(p[0][0])).c_str(), withCommas(asNumber(p[0][1])).c_str(),
			withCommas(asNumber(p[0][2])).c_str(), withCommas(asNumber(p[0][3])).c_str(),
			withCommas(asNumber(active[0][0])).c_str(), withCommas(asNumber(ranked[0][0])).c_str(),
			withCommas(asNumber(p[0][4])).c_str());

		// Seeds and the newest run.
		std::string newest;
		for (const char* t : {"level_scores", "episode_scores", "story_scores", "userlevel_scores"}) {
			const std::string m = c.scalar(std::string("SELECT MAX(`timestamp`) FROM ") + t);
			newest = m > newest ? m : newest;
		}
		const std::string seededPlayers = db::metadata(c, db::kKeyPlayersSeededAt);
		const std::string seededScores = db::metadata(c, db::kKeyScoresSeededAt);
		std::printf("Seeded: players %s, scores %s; the newest run was added %s (UTC)\n",
			seededPlayers.empty() ? "never" : (seededPlayers + " (fixture " + db::metadata(c, db::kKeyPlayersFixture) + ")").c_str(),
			seededScores.empty() ? "never" : (seededScores + " (fixture " + db::metadata(c, db::kKeyScoresFixture) + ")").c_str(),
			newest.empty() ? "never" : newest.c_str());

		// `apipp start`'s cursors (docs/pipeline.md) and the orphan replays.
		const std::string started = db::metadata(c, "pipeline_started_at");
		if (!started.empty()) {
			auto value = [&c](const std::string& key, const char* fallback) {
				const std::string v = db::metadata(c, key);
				return v.empty() ? std::string(fallback) : v;
			};
			std::printf("Pipeline: last started %s (UTC, process %s); next: campaign board %s, userlevel board %s, "
				"sweep pages solo %s, coop %s, race %s; replays level %s, episode %s, story %s\n",
				started.c_str(), value("pipeline_pid", "?").c_str(), value("pipeline_campaign_next", "the first").c_str(),
				value("pipeline_userlevel_next", "the first").c_str(), value("pipeline_sweep_solo_page", "1").c_str(),
				value("pipeline_sweep_coop_page", "1").c_str(), value("pipeline_sweep_race_page", "1").c_str(),
				value("pipeline_replays_level_next", "0").c_str(), value("pipeline_replays_episode_next", "0").c_str(),
				value("pipeline_replays_story_next", "0").c_str());
		}
		const std::vector<db::Row> orphans = c.query("SELECT type, COUNT(*) FROM orphan_replays GROUP BY type ORDER BY type");
		if (!orphans.empty()) {
			std::string text;
			for (const db::Row& row : orphans) {
				const int type = std::atoi(row[0]->c_str());
				text += std::string(text.empty() ? "" : ", ") + *row[1] + " " +
					(type == 0 ? "level" : type == 1 ? "episode" : "story");
			}
			std::printf("Orphan replays (their board is not in the database): %s\n", text.c_str());
		}
		const std::vector<db::Row> failed = c.query("SELECT type, COUNT(*), SUM(next_retry_at <= UTC_TIMESTAMP()), "
			"MIN(next_retry_at) FROM failed_replays GROUP BY type ORDER BY type");
		if (!failed.empty()) {
			std::string text;
			for (const db::Row& row : failed) {
				const int type = std::atoi(row[0]->c_str());
				text += std::string(text.empty() ? "" : ", ") + *row[1] + " " +
					(type == 0 ? "level" : type == 1 ? "episode" : "story") + " (" + (row[2] ? *row[2] : "0") + " due" +
					(row[3] ? ", the first at " + *row[3] : std::string(", none to retry")) + ")";
			}
			std::printf("Failed replays (every try failed; retried by start): %s\n", text.c_str());
		}
		std::string since;
		const gameside::TrafficTotals t = db::savedTraffic(c, since);
		if (t.total() > 0) {
			std::printf("Server: %s requests since %s UTC (get_scores %s, get_replay %s, query_levels %s, login %s, "
				"other %s; %s failed), %s received, %s sent, %.0f s waited\n", thousandsOf(t.total()).c_str(), since.c_str(),
				thousandsOf(t.requests[static_cast<int>(gameside::RequestKind::GetScores)]).c_str(),
				thousandsOf(t.requests[static_cast<int>(gameside::RequestKind::GetReplay)]).c_str(),
				thousandsOf(t.requests[static_cast<int>(gameside::RequestKind::QueryLevels)]).c_str(),
				thousandsOf(t.requests[static_cast<int>(gameside::RequestKind::Login)]).c_str(),
				thousandsOf(t.requests[static_cast<int>(gameside::RequestKind::Other)]).c_str(), thousandsOf(t.failed).c_str(),
				bytesText(static_cast<double>(t.bytesIn)).c_str(), bytesText(static_cast<double>(t.bytesOut)).c_str(),
				t.seconds);
		}
		return 0;
	} catch (const db::Error& e) {
		APIPP_LOG_ERROR("scores status: %s", e.what());
		return 1;
	}
}

} // namespace app
