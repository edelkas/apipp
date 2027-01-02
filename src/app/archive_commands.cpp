// fixture players / fixture scores (from an archive database: an inne dump's
// raw_players, raw_scores, raw_demos), and seed players / seed scores
// (docs/fixtures.md).

#include "commands.h"

#include <cstdio>
#include <map>
#include <optional>
#include <set>
#include <utility>

#include "app/log.h"
#include "db/player_stats.h"
#include "db/connection.h"
#include "db/players.h"
#include "db/schema.h"
#include "fixtures/fixtures.h"
#include "scores/ngine.h"
#include "scores/runs.h"
#include "util/files.h"
#include "util/progress.h"

namespace app {

namespace {

const uint32_t kChunk = 1000;            // rows per statement and transaction
const uint32_t kArchivePage = 100000;    // archive rows read per query
const size_t kReplaysPerInsert = 50;

db::ConnectOptions connectTo(const Config& config, const std::string& database)
{
	db::ConnectOptions o;
	o.host = config.database.host;
	o.port = config.database.port;
	o.socket = config.database.socket;
	o.user = config.database.user;
	o.password = config.database.password;
	o.database = database;
	return o;
}

bool hasTable(db::Connection& c, const char* name)
{
	return !c.query(std::string("SELECT 1 FROM information_schema.tables WHERE table_schema = DATABASE() AND "
		"table_name = '") + name + "'").empty();
}

bool parseU32(const std::optional<std::string>& v, uint32_t& out)
{
	if (!v || v->empty() || (*v)[0] == '-') {
		return false;
	}
	const unsigned long long n = std::stoull(*v);
	if (n > 0xffffffffULL) {
		return false;
	}
	out = static_cast<uint32_t>(n);
	return true;
}

std::string megabytes(size_t bytes)
{
	char text[32];
	std::snprintf(text, sizeof(text), "%.1f MB", static_cast<double>(bytes) / 1e6);
	return text;
}

bool readFixtureFile(const std::string& path, std::string& bytes, const char* command)
{
	if (!util::readFile(path, bytes)) {
		APIPP_LOG_ERROR("%s: cannot read %s", command, path.c_str());
		return false;
	}
	return true;
}

const char* const kBoardNames[] = {"level", "episode", "story", "userlevel"};

} // namespace

// -- fixture players -------------------------------------------------------------------

int buildPlayersFixture(const Config& config, const std::string& sourceDb, const std::string& out)
{
	try {
		db::Connection c;
		c.connect(connectTo(config, sourceDb));
		if (!hasTable(c, "raw_players")) {
			APIPP_LOG_ERROR("fixture players: %s has no raw_players table", sourceDb.c_str());
			return 1;
		}
		std::vector<fixtures::FixturePlayer> players;
		int skipped = 0, unnamed = 0, empty = 0;
		for (const db::Row& r : c.query("SELECT id, CAST(name AS BINARY) FROM raw_players ORDER BY id")) {
			fixtures::FixturePlayer p;
			if (!parseU32(r[0], p.id)) {
				skipped++;
				continue;
			}
			p.named = r[1].has_value();
			p.name = r[1].value_or(std::string());
			unnamed += p.named ? 0 : 1;
			empty += p.named && p.name.empty() ? 1 : 0;
			if (p.name.size() > 255) {
				skipped++; // a str8 field; no such name has been seen (at most 61 bytes)
				continue;
			}
			players.push_back(std::move(p));
		}
		const std::string bytes = fixtures::writePlayers(players);
		if (!util::writePrivateFile(out, bytes)) {
			APIPP_LOG_ERROR("fixture players: cannot write %s", out.c_str());
			return 1;
		}
		std::printf("%s: %zu players (%d without a name, %d with an empty one; %d rows skipped), %zu bytes, CRC-32 %s\n",
			out.c_str(), players.size(), unnamed, empty, skipped, bytes.size(), fixtures::checksum(bytes).c_str());
		APIPP_LOG_INFO("fixture players: %zu players from %s", players.size(), sourceDb.c_str());
		return 0;
	} catch (const db::Error& e) {
		APIPP_LOG_ERROR("fixture players: %s", e.what());
		return 1;
	}
}

// -- fixture scores --------------------------------------------------------------------

int buildScoresFixture(const Config& config, const std::string& sourceDb, const std::string& out)
{
	try {
		db::Connection c;
		c.connect(connectTo(config, sourceDb));
		if (!hasTable(c, "raw_scores") || !hasTable(c, "raw_demos")) {
			APIPP_LOG_ERROR("fixture scores: %s needs raw_scores and raw_demos tables", sourceDb.c_str());
			return 1;
		}
		const uint32_t firstUserlevel = config.userlevels.firstId;
		std::vector<fixtures::FixtureScore> scores;
		std::set<std::pair<uint8_t, uint32_t>> seen;
		int incomplete = 0, duplicates = 0, notZlib = 0;
		const double total = std::stod(c.scalar("SELECT COUNT(*) FROM raw_scores"));
		util::Progress progress("read");
		uint32_t last = 0;
		for (;;) {
			// The archive's own id pairs a score with its demo (raw_demos.id).
			const std::vector<db::Row> rows = c.query("SELECT s.id, s.replay_id, s.player_id, s.highscoreable_type, "
				"s.highscoreable_id, s.score, d.demo FROM raw_scores s LEFT JOIN raw_demos d ON d.id = s.id WHERE s.id > " +
				std::to_string(last) + " ORDER BY s.id LIMIT " + std::to_string(kArchivePage));
			if (rows.empty()) {
				break;
			}
			for (const db::Row& r : rows) {
				uint32_t type = 0;
				fixtures::FixtureScore s;
				parseU32(r[0], last);
				if (!parseU32(r[1], s.id) || !parseU32(r[2], s.playerId) || !parseU32(r[3], type) || type > 2 ||
					!parseU32(r[4], s.boardId)) {
					incomplete++;
					continue;
				}
				s.board = static_cast<uint8_t>(type == 0 && s.boardId >= firstUserlevel ? 3 : type);
				if (!seen.emplace(s.board, s.id).second) {
					duplicates++;
					continue;
				}
				s.hasOgScore = r[5].has_value();
				s.ogScore = s.hasOgScore ? static_cast<int32_t>(std::stol(*r[5])) : 0;
				s.hasReplay = r[6].has_value() && !r[6]->empty();
				if (s.hasReplay) {
					s.replay = *r[6];
					if (static_cast<uint8_t>(s.replay[0]) != 0x78) {
						notZlib++;
					}
				}
				scores.push_back(std::move(s));
			}
			progress.update(static_cast<double>(scores.size() + static_cast<size_t>(incomplete + duplicates)) / total,
				std::to_string(scores.size()) + " scores");
		}
		progress.finish(std::to_string(scores.size()) + " scores");
		const std::string bytes = fixtures::writeScores(scores);
		if (!util::writePrivateFile(out, bytes)) {
			APIPP_LOG_ERROR("fixture scores: cannot write %s", out.c_str());
			return 1;
		}
		const fixtures::ScoresSummary sum = fixtures::summarize(scores);
		std::printf("%s: %zu scores, %s, CRC-32 %s\n", out.c_str(), scores.size(), megabytes(bytes.size()).c_str(),
			fixtures::checksum(bytes).c_str());
		for (int t = 0; t < 4; t++) {
			std::printf("  %-9s %9u scores, %6u with a replay\n", kBoardNames[t], sum.scores[t], sum.replays[t]);
		}
		std::printf("  skipped: %d incomplete rows, %d repeated replay ids; %d replays not zlib\n", incomplete, duplicates,
			notZlib);
		APIPP_LOG_INFO("fixture scores: %zu scores from %s", scores.size(), sourceDb.c_str());
		return notZlib == 0 ? 0 : 1;
	} catch (const db::Error& e) {
		APIPP_LOG_ERROR("fixture scores: %s", e.what());
		return 1;
	}
}

// -- seed players ----------------------------------------------------------------------

int seedPlayers(const Config& config, const std::string& fixtureFile)
{
	std::string bytes, error;
	if (!readFixtureFile(fixtureFile, bytes, "seed players")) {
		return 1;
	}
	std::vector<fixtures::FixturePlayer> players;
	if (!fixtures::readPlayers(bytes, players, error)) {
		APIPP_LOG_ERROR("seed players: %s: %s", fixtureFile.c_str(), error.c_str());
		return 1;
	}
	try {
		db::Connection c;
		c.connect(connectTo(config, config.database.database));
		db::requireSchema(c);
		db::SeedStats stats;
		util::Progress progress("players");
		for (size_t i = 0; i < players.size(); i += kChunk) {
			std::vector<db::SeedPlayer> batch;
			for (size_t k = i; k < players.size() && k < i + kChunk; k++) {
				batch.push_back({players[k].id, players[k].named, players[k].name});
			}
			db::Transaction t(c);
			db::seedNames(c, batch, stats);
			t.commit();
			progress.update(static_cast<double>(i + batch.size()) / static_cast<double>(players.size()),
				std::to_string(i + batch.size()) + " of " + std::to_string(players.size()));
		}
		progress.finish(std::to_string(players.size()) + " players");
		db::setMetadata(c, db::kKeyPlayersSeededAt, c.scalar("SELECT UTC_TIMESTAMP()"));
		db::setMetadata(c, db::kKeyPlayersFixture, fixtures::checksum(bytes));
		std::printf("players: %d new, %d named, %d cut names completed, %d cut names confirmed whole, %d fixture names "
			"kept as aliases, %d unchanged\n", stats.added, stats.named, stats.completed, stats.confirmed, stats.aliases,
			stats.unchanged);
		APIPP_LOG_INFO("seed players: %zu from %s (CRC-32 %s): %d new, %d named, %d completed, %d confirmed, %d aliases",
			players.size(), fixtureFile.c_str(), fixtures::checksum(bytes).c_str(), stats.added, stats.named,
			stats.completed, stats.confirmed, stats.aliases);
		return 0;
	} catch (const db::Error& e) {
		APIPP_LOG_ERROR("seed players: %s", e.what());
		return 1;
	}
}

// -- seed scores -----------------------------------------------------------------------

int seedScores(const Config& config, const std::string& fixtureFile)
{
	std::string bytes, error;
	if (!readFixtureFile(fixtureFile, bytes, "seed scores")) {
		return 1;
	}
	std::vector<fixtures::FixtureScore> scores;
	if (!fixtures::readScores(bytes, scores, error)) {
		APIPP_LOG_ERROR("seed scores: %s: %s", fixtureFile.c_str(), error.c_str());
		return 1;
	}
	const std::string fixtureCrc = fixtures::checksum(bytes);
	bytes.clear();
	bytes.shrink_to_fit();
	try {
		db::Connection c;
		c.connect(connectTo(config, config.database.database));
		db::requireSchema(c);

		// The boards there are; runs on others are skipped.
		std::set<uint32_t> boards[4];
		for (int t = 0; t < 4; t++) {
			const scores::BoardInfo& b = scores::boardInfo(static_cast<scores::Board>(t));
			for (const db::Row& r : c.query(std::string("SELECT id FROM ") + b.boards)) {
				boards[t].insert(static_cast<uint32_t>(std::stoul(*r[0])));
			}
		}
		// The players, as rows (named by seed players, or later).
		std::set<uint32_t> players;
		for (const fixtures::FixtureScore& s : scores) {
			players.insert(s.playerId);
		}
		int newPlayers = 0;
		{
			std::vector<uint32_t> ids(players.begin(), players.end());
			for (size_t i = 0; i < ids.size(); i += kChunk) {
				std::string rows;
				for (size_t k = i; k < ids.size() && k < i + kChunk; k++) {
					rows += (rows.empty() ? "(" : ",(") + std::to_string(ids[k]) + ")";
				}
				newPlayers += static_cast<int>(c.exec("INSERT IGNORE INTO players (id) VALUES " + rows));
			}
		}

		int added[4] = {0, 0, 0, 0}, known[4] = {0, 0, 0, 0}, replays[4] = {0, 0, 0, 0}, noBoard[4] = {0, 0, 0, 0};
		std::set<std::pair<int, uint32_t>> touched;
		util::Progress progress("scores");
		size_t done = 0;
		for (size_t i = 0; i < scores.size();) {
			// A chunk of one board type (the fixture is sorted by type).
			const int t = scores[i].board;
			const scores::BoardInfo& b = scores::boardInfo(static_cast<scores::Board>(t));
			size_t end = i;
			while (end < scores.size() && end < i + kChunk && scores[end].board == t) {
				end++;
			}
			std::string ids;
			for (size_t k = i; k < end; k++) {
				ids += (ids.empty() ? "" : ",") + std::to_string(scores[k].id);
			}
			std::map<uint32_t, bool> have; // id -> has a replay
			for (const db::Row& r : c.query(std::string("SELECT s.id, r.id IS NOT NULL FROM ") + b.scores + " s LEFT JOIN " +
					b.replays + " r ON r.id = s.id WHERE s.id IN (" + ids + ")")) {
				have[static_cast<uint32_t>(std::stoul(*r[0]))] = *r[1] == "1";
			}
			std::string rows;
			std::vector<std::string> replayRows;
			for (size_t k = i; k < end; k++) {
				const fixtures::FixtureScore& s = scores[k];
				auto h = have.find(s.id);
				if (h == have.end()) {
					if (boards[t].count(s.boardId) == 0) {
						noBoard[t]++;
						continue;
					}
					rows += (rows.empty() ? "(" : ",(") + std::to_string(s.id) + "," + std::to_string(s.playerId) + "," +
						std::to_string(s.boardId) + "," + (s.hasOgScore ? std::to_string(s.ogScore) : "NULL") +
						",UTC_TIMESTAMP())";
					added[t]++;
					touched.emplace(t, s.boardId);
				} else {
					known[t]++;
					if (h->second || !s.hasReplay) {
						continue; // a replay we have stays
					}
				}
				if (s.hasReplay) {
					replayRows.push_back("(" + std::to_string(s.id) + "," + db::Connection::blob(s.replay) + ")");
				}
			}
			db::Transaction tx(c);
			if (!rows.empty()) {
				c.exec(std::string("INSERT INTO ") + b.scores + " (id, player_id, " + b.column + ", og_score, `timestamp`) "
					"VALUES " + rows);
			}
			for (size_t k = 0; k < replayRows.size(); k += kReplaysPerInsert) {
				std::string sql = std::string("INSERT IGNORE INTO ") + b.replays + " (id, data) VALUES ";
				for (size_t m = k; m < replayRows.size() && m < k + kReplaysPerInsert; m++) {
					sql += (m == k ? "" : ",") + replayRows[m];
				}
				replays[t] += static_cast<int>(c.exec(sql));
			}
			tx.commit();
			done += end - i;
			i = end;
			progress.update(static_cast<double>(done) / static_cast<double>(scores.size()),
				std::to_string(done) + " of " + std::to_string(scores.size()));
		}
		progress.finish(std::to_string(scores.size()) + " scores");

		// The boards' bests and counts (nothing ranks before a simulation,
		// but each player keeps one run that is not obsolete).
		const scores::Ngine none("");
		scores::Keeper keeper(c, none);
		util::Progress boardsProgress("boards");
		size_t n = 0;
		for (auto it = touched.begin(); it != touched.end();) {
			db::Transaction tx(c);
			for (size_t k = 0; k < 200 && it != touched.end(); k++, it++, n++) {
				keeper.refreshBoard(static_cast<scores::Board>(it->first), it->second);
			}
			tx.commit();
			boardsProgress.update(static_cast<double>(n) / static_cast<double>(touched.size()),
				std::to_string(n) + " of " + std::to_string(touched.size()));
		}
		boardsProgress.finish(std::to_string(touched.size()) + " boards");
		db::recountPlayers(c); // (their vanilla scores, first and last seen)

		db::setMetadata(c, db::kKeyScoresSeededAt, c.scalar("SELECT UTC_TIMESTAMP()"));
		db::setMetadata(c, db::kKeyScoresFixture, fixtureCrc);
		std::printf("%-9s %9s %9s %9s %9s\n", "", "new", "known", "replays", "no board");
		for (int t = 0; t < 4; t++) {
			std::printf("%-9s %9d %9d %9d %9d\n", kBoardNames[t], added[t], known[t], replays[t], noBoard[t]);
		}
		std::printf("%d new players (unnamed until seed players or a server answer names them); "
			"the new runs are not simulated: apipp scores simulate\n", newPlayers);
		APIPP_LOG_INFO("seed scores: %zu from %s (CRC-32 %s): %d/%d/%d/%d new, %d/%d/%d/%d replays, %d boards refreshed",
			scores.size(), fixtureFile.c_str(), fixtureCrc.c_str(), added[0], added[1], added[2], added[3], replays[0], replays[1], replays[2],
			replays[3], static_cast<int>(touched.size()));
		return 0;
	} catch (const db::Error& e) {
		APIPP_LOG_ERROR("seed scores: %s", e.what());
		return 1;
	}
}

} // namespace app
