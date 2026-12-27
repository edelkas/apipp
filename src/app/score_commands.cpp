// upgrade, scores fetch / simulate / refresh, and the blacklist's effect on
// the boards (docs/scores.md).

#include "commands.h"

#include <chrono>
#include <cstdio>
#include <map>
#include <thread>

#include <nlohmann/json.hpp>

#include "app/log.h"
#include "app/steam_account.h"
#include "db/connection.h"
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

// The server's integer score (× 1000) in 60ths, rounded.
int64_t serverScore(int score) { return (static_cast<int64_t>(score) * 60 + 500) / 1000; }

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

// The whole names in a get_scores answer, by replay id (the game's rows
// keep 16 bytes of each).
std::map<int, std::string> fullNames(const std::string& body)
{
	std::map<int, std::string> names;
	try {
		const nlohmann::json j = nlohmann::json::parse(body);
		for (const nlohmann::json& row : j.at("scores")) {
			if (row.contains("replay_id") && row["replay_id"].is_number_integer() && row.contains("user_name") &&
				row["user_name"].is_string()) {
				names[row["replay_id"].get<int>()] = row["user_name"].get<std::string>();
			}
		}
	} catch (const nlohmann::json::exception&) {
		names.clear(); // the game's rows' names, then
	}
	return names;
}

// The runs of a board in `ids` that have a replay and no engine yet.
std::vector<uint64_t> pendingRuns(db::Connection& c, const BoardInfo& b, uint32_t boardId)
{
	std::vector<uint64_t> ids;
	for (const db::Row& row : c.query(std::string("SELECT s.id FROM ") + b.scores + " s JOIN " + b.replays +
			" r ON r.id = s.id WHERE s." + b.column + " = " + std::to_string(boardId) + " AND s.engine IS NULL")) {
		ids.push_back(std::stoull(*row[0]));
	}
	return ids;
}

// The order boards are simulated in: levels before the episodes and
// stories that hold them, so an unfolded level run is only kept when it
// beats a level run already scored.
const Board kSimulationOrder[] = {Board::Level, Board::Userlevel, Board::Episode, Board::Story};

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
				if (!keeper.simulateBoard(board, id, pendingRuns(c, b, id), stats, error)) {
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
				" r ON r.id = s.id WHERE " + (redo ? "TRUE" : "s.engine IS NULL");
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
				ids = pendingRuns(c, b, boards[i].second);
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
