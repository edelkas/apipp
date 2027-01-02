#include "schema.h"

#include <cstdlib>
#include <iterator>
#include <vector>

#include "db/player_stats.h"
#include "db/gold.h"

namespace db {

const char* const kKeySchemaVersion = "schema_version";
const char* const kKeyCreatedAt = "created_at";
const char* const kKeyLevelsSeededAt = "levels_seeded_at";
const char* const kKeyLevelsFixture = "levels_fixture_crc32";
const char* const kKeyUpgradedAt = "upgraded_at";
const char* const kKeyPlayersSeededAt = "players_seeded_at";
const char* const kKeyPlayersFixture = "players_fixture_crc32";
const char* const kKeyScoresSeededAt = "scores_seeded_at";
const char* const kKeyScoresFixture = "scores_fixture_crc32";

namespace {

const char* const kTableOptions = " ENGINE=InnoDB DEFAULT CHARSET=utf8mb4";

// The tables of schema 1 (version 2 adds the scores and replays below).
// Ids are the official server's. Times are UTC (DATETIME, the session in
// +00:00). Names are utf8mb4 (what the server sends is cleaned
// to valid UTF-8 first: a level list cuts author names at 16 bytes, which
// can split a character).
const char* const kTables[] = {
	// Miscellaneous state: the schema version, resumable tasks' progress.
	"CREATE TABLE IF NOT EXISTS metadata ("
	" `key` VARCHAR(191) NOT NULL PRIMARY KEY,"
	" `value` TEXT NULL)",

	// Players, created when first seen (scores, replays, level lists) or
	// blacklisted. name is NULL until a name is seen; name_truncated says
	// it is a level list's 16-byte cut, not yet seen whole.
	"CREATE TABLE IF NOT EXISTS players ("
	" id INT UNSIGNED NOT NULL PRIMARY KEY,"
	" name VARCHAR(64) NULL,"
	" name_truncated BOOLEAN NOT NULL DEFAULT FALSE,"
	// Kept from the runs (schema 12; db/player_stats.h): the campaign boards
	// with a run of theirs, their earliest and latest run's timestamp.
	" vanilla_scores INT UNSIGNED NOT NULL DEFAULT 0,"
	// (schema 13: the userlevels' boards with a run of theirs, their maps;
	// the times count the maps' too.)
	" userlevel_scores INT UNSIGNED NOT NULL DEFAULT 0,"
	" maps INT UNSIGNED NOT NULL DEFAULT 0,"
	" first_seen DATETIME NULL,"
	" last_seen DATETIME NULL)",

	// Names players had before, archived when they change. replaced_at: NULL
	// when unknown (a name from a fixture; schema 3).
	"CREATE TABLE IF NOT EXISTS aliases ("
	" id INT UNSIGNED NOT NULL AUTO_INCREMENT PRIMARY KEY,"
	" player_id INT UNSIGNED NOT NULL,"
	" name VARCHAR(64) NOT NULL,"
	" replaced_at DATETIME NULL,"
	" FOREIGN KEY (player_id) REFERENCES players (id))",

	"CREATE TABLE IF NOT EXISTS blacklist ("
	" player_id INT UNSIGNED NOT NULL PRIMARY KEY,"
	" `timestamp` DATETIME NOT NULL,"
	" reason VARCHAR(1024) NOT NULL DEFAULT '',"
	" FOREIGN KEY (player_id) REFERENCES players (id))",

	// The official campaign. mode: 0 solo, 1 co-op, 2 race. tab: the
	// source slot (0 intro, 1 N++, 2 legacy, 3 ?, 4 ultimate, 5 !, 6
	// TEN++). scores: the non-obsolete scores of players not blacklisted
	// (kept up to date). gold: the gold on the board's maps (a level's from
	// its map, an episode's and a story's summed; NULL without a map), for
	// the rankings' most possible (db/gold.h).
	"CREATE TABLE IF NOT EXISTS stories ("
	" id INT UNSIGNED NOT NULL PRIMARY KEY,"
	" code VARCHAR(16) NOT NULL UNIQUE,"
	" mode TINYINT UNSIGNED NOT NULL,"
	" tab TINYINT UNSIGNED NOT NULL,"
	" scores INT UNSIGNED NOT NULL DEFAULT 0,"
	" gold INT UNSIGNED NULL)",

	// story_id: NULL for the episodes outside a story (the X row, co-op
	// and race).
	"CREATE TABLE IF NOT EXISTS episodes ("
	" id INT UNSIGNED NOT NULL PRIMARY KEY,"
	" code VARCHAR(16) NOT NULL UNIQUE,"
	" mode TINYINT UNSIGNED NOT NULL,"
	" tab TINYINT UNSIGNED NOT NULL,"
	" story_id INT UNSIGNED NULL,"
	" scores INT UNSIGNED NOT NULL DEFAULT 0,"
	" gold INT UNSIGNED NULL,"
	" FOREIGN KEY (story_id) REFERENCES stories (id))",

	// episode_id: NULL for the levels of the secret tabs (?, !, ?! and !?),
	// which have no episodes.
	"CREATE TABLE IF NOT EXISTS levels ("
	" id INT UNSIGNED NOT NULL PRIMARY KEY,"
	" code VARCHAR(16) NOT NULL UNIQUE,"
	" name VARCHAR(255) NOT NULL,"
	" mode TINYINT UNSIGNED NOT NULL,"
	" tab TINYINT UNSIGNED NOT NULL,"
	" episode_id INT UNSIGNED NULL,"
	" scores INT UNSIGNED NOT NULL DEFAULT 0,"
	" gold INT UNSIGNED NULL,"
	" FOREIGN KEY (episode_id) REFERENCES episodes (id))",

	// Levels published by players. timestamp: when it was published;
	// updated_at: when a field of the row last changed (first seen, then
	// mostly fav_count).
	"CREATE TABLE IF NOT EXISTS userlevels ("
	" id INT UNSIGNED NOT NULL PRIMARY KEY,"
	" name VARCHAR(255) NOT NULL,"
	" mode TINYINT UNSIGNED NOT NULL,"
	" player_id INT UNSIGNED NOT NULL,"
	" fav_count INT UNSIGNED NOT NULL DEFAULT 0,"
	" `timestamp` DATETIME NOT NULL,"
	" updated_at DATETIME NOT NULL,"
	" scores INT UNSIGNED NOT NULL DEFAULT 0,"
	" gold INT UNSIGNED NULL,"
	// A player's maps, their favs read off the index (the player's page).
	" INDEX player_favs (player_id, fav_count),"
	" FOREIGN KEY (player_id) REFERENCES players (id))",

	// Map data of levels and userlevels (one id space): the level block
	// (docs/protocol.md), zlib-compressed. MEDIUMBLOB: up to 16 MiB.
	"CREATE TABLE IF NOT EXISTS map_data ("
	" id INT UNSIGNED NOT NULL PRIMARY KEY,"
	" data MEDIUMBLOB NOT NULL)",
};

// A scores table (schema 2). Ids are the server's replay ids, except a
// level run unfolded from an episode or story run, which has none: its id
// is 10^12 * parent_type + 100 * parent_id + the level's place in the
// parent (docs/database.md), above every replay id. Scores are in 60ths of
// a second (the time as the game shows it, × 60, rounded): score from
// ngine, og_score from the server. rank / tied_rank: denormalized (NULL
// for runs not on the board).
// `extra`: the type's own columns (schema 11: episodes' and stories' per-
// level splits and scores, packed: scores/runs.h; a story's deaths).
std::string scoresTable(const char* name, const char* board, const char* boardTable, bool unfolded, const char* extra = "")
{
	std::string sql = std::string("CREATE TABLE IF NOT EXISTS ") + name + " (" +
		(unfolded ? " id BIGINT UNSIGNED NOT NULL PRIMARY KEY," : " id INT UNSIGNED NOT NULL PRIMARY KEY,") +
		" player_id INT UNSIGNED NOT NULL," +
		" " + board + " INT UNSIGNED NOT NULL,"
		" score INT NULL,"
		" og_score INT NULL,"
		" frame_count INT UNSIGNED NULL,"
		" gold_count INT UNSIGNED NULL,"
		" `rank` INT UNSIGNED NULL,"
		" tied_rank INT UNSIGNED NULL,"
		" obsolete BOOLEAN NOT NULL DEFAULT FALSE,"
		" engine VARCHAR(64) NULL,"
		" `timestamp` DATETIME NOT NULL,";
	if (unfolded) {
		sql += " parent_type TINYINT UNSIGNED NULL,"
			" parent_id INT UNSIGNED NULL,";
	}
	sql += extra;
	// The board in rank order; a player's runs on a board; a player's best
	// runs by board with their ranks, read off the index (the player's
	// page, by mode: a range of boards); the runs of a range of ranks, on
	// any board, with what the rankings add up (the scores function, the
	// rankings, the spreads), and the same by tied rank with the score (the
	// rankings and spreads with ties).
	sql += std::string(" INDEX board_rank (") + board + ", `rank`)," +
		" INDEX player_board (player_id, " + board + ")," +
		" INDEX player_best_by_board (player_id, obsolete, " + board + ", `rank`)," +
		" INDEX ranking_rank (`rank`, " + board + ", player_id, gold_count, score)," +
		" INDEX ranking_tied_score (tied_rank, " + board + ", player_id, score)," +
		" FOREIGN KEY (player_id) REFERENCES players (id)," +
		" FOREIGN KEY (" + board + ") REFERENCES " + boardTable + " (id))";
	return sql;
}

// Replays: the zlib-compressed replay as the server sends it (after
// get_replay's 16-byte header). level_replays holds userlevels' too (one
// replay id space). Unfolded runs have none (their parent's holds them).
std::string replaysTable(const char* name)
{
	return std::string("CREATE TABLE IF NOT EXISTS ") + name + " ("
		" id INT UNSIGNED NOT NULL PRIMARY KEY,"
		" data MEDIUMBLOB NOT NULL)";
}

std::vector<std::string> tablesOfVersion2()
{
	return {
		scoresTable("level_scores", "level_id", "levels", true),
		scoresTable("episode_scores", "episode_id", "episodes", false,
			" splits VARBINARY(20) NULL, part_scores VARBINARY(20) NULL,"),
		scoresTable("story_scores", "story_id", "stories", false,
			" splits VARBINARY(100) NULL, part_scores VARBINARY(100) NULL, deaths INT UNSIGNED NULL,"),
		scoresTable("userlevel_scores", "userlevel_id", "userlevels", false),
		replaysTable("level_replays"),
		replaysTable("episode_replays"),
		replaysTable("story_replays"),
	};
}

// Replays whose board the database lacks (schema 4): get_replay named a
// userlevel we never saw (deleted before it was listed), so its run cannot
// go into userlevel_scores. type is the server's (0 level or userlevel, 1
// episode, 2 story). They are attached when the board turns up.
const char* const kOrphanReplays =
	"CREATE TABLE IF NOT EXISTS orphan_replays ("
	" type TINYINT UNSIGNED NOT NULL,"
	" id INT UNSIGNED NOT NULL,"
	" board_id INT UNSIGNED NOT NULL,"
	" player_id INT UNSIGNED NOT NULL,"
	" data MEDIUMBLOB NOT NULL,"
	" `timestamp` DATETIME NOT NULL,"
	" PRIMARY KEY (type, id),"
	" INDEX board (type, board_id))";

// get_replay requests that failed every try (schema 5): the replay sweep
// moves on, and these are asked for again from next_retry_at (NULL: not
// automatically). A retry that gets an answer (the replay, or none by that
// id) removes the row.
const char* const kFailedReplays =
	"CREATE TABLE IF NOT EXISTS failed_replays ("
	" type TINYINT UNSIGNED NOT NULL,"
	" id INT UNSIGNED NOT NULL,"
	" failures INT UNSIGNED NOT NULL,"
	" first_failed_at DATETIME NOT NULL,"
	" last_failed_at DATETIME NOT NULL,"
	" next_retry_at DATETIME NULL,"
	" last_error VARCHAR(255) NOT NULL DEFAULT '',"
	" PRIMARY KEY (type, id),"
	" INDEX next_retry (next_retry_at))";

// Every table of the current schema, in creation order.
std::vector<std::string> allTables()
{
	std::vector<std::string> tables(std::begin(kTables), std::end(kTables));
	for (const std::string& t : tablesOfVersion2()) {
		tables.push_back(t);
	}
	tables.push_back(kOrphanReplays);
	tables.push_back(kFailedReplays);
	return tables;
}

// The steps from each version to the next: steps[v - 1] takes version v to
// v + 1. Each is a list of statements.
std::vector<std::vector<std::string>> upgradeSteps()
{
	return {
		tablesOfVersion2(), // 1 -> 2: the scores and replays
		{"ALTER TABLE aliases MODIFY replaced_at DATETIME NULL"}, // 2 -> 3: an alias's time can be unknown
		{kOrphanReplays},                                         // 3 -> 4: replays of unknown boards
		{kFailedReplays},                                         // 4 -> 5: replays that failed every try
		{
			// 5 -> 6: the indexes of the player's page.
			"+index level_scores player_best (player_id, obsolete, `rank`)",
			"+index episode_scores player_best (player_id, obsolete, `rank`)",
			"+index story_scores player_best (player_id, obsolete, `rank`)",
			"+index userlevel_scores player_best (player_id, obsolete, `rank`)",
			"+index userlevels player_favs (player_id, fav_count)",
			"-index userlevels player_id", // (the foreign key's own: player_favs serves it now)
		},
		{
			// 6 -> 7: the index of the scores function's rank ranges.
			"+index level_scores rank_board (`rank`, level_id)",
			"+index episode_scores rank_board (`rank`, episode_id)",
			"+index story_scores rank_board (`rank`, story_id)",
			"+index userlevel_scores rank_board (`rank`, userlevel_id)",
		},
		{
			// 7 -> 8: a player's best runs by board (the player's page by
			// mode), in place of player_best (a new name: a rerun of the
			// step does not drop what it made).
			"+index level_scores player_best_by_board (player_id, obsolete, level_id, `rank`)",
			"+index episode_scores player_best_by_board (player_id, obsolete, episode_id, `rank`)",
			"+index story_scores player_best_by_board (player_id, obsolete, story_id, `rank`)",
			"+index userlevel_scores player_best_by_board (player_id, obsolete, userlevel_id, `rank`)",
			"-index level_scores player_best",
			"-index episode_scores player_best",
			"-index story_scores player_best",
			"-index userlevel_scores player_best",
		},
		{
			// 8 -> 9: the rankings. The boards' gold, filled from the maps;
			// the scores' rank ranges with what a ranking adds up, and the
			// same by tied rank (ranking_rank leads with rank_board's
			// columns, which it replaces).
			"+column stories gold INT UNSIGNED NULL",
			"+column episodes gold INT UNSIGNED NULL",
			"+column levels gold INT UNSIGNED NULL",
			"+column userlevels gold INT UNSIGNED NULL",
			"!fill-gold",
			"+index level_scores ranking_rank (`rank`, level_id, player_id, gold_count, score)",
			"+index episode_scores ranking_rank (`rank`, episode_id, player_id, gold_count, score)",
			"+index story_scores ranking_rank (`rank`, story_id, player_id, gold_count, score)",
			"+index userlevel_scores ranking_rank (`rank`, userlevel_id, player_id, gold_count, score)",
			"+index level_scores ranking_tied (tied_rank, level_id, player_id)",
			"+index episode_scores ranking_tied (tied_rank, episode_id, player_id)",
			"+index story_scores ranking_tied (tied_rank, story_id, player_id)",
			"+index userlevel_scores ranking_tied (tied_rank, userlevel_id, player_id)",
			"-index level_scores rank_board",
			"-index episode_scores rank_board",
			"-index story_scores rank_board",
			"-index userlevel_scores rank_board",
		},
		{
			// 9 -> 10: the spreads with ties: the tied rank's index with the
			// score, in place of ranking_tied (which it begins with).
			"+index level_scores ranking_tied_score (tied_rank, level_id, player_id, score)",
			"+index episode_scores ranking_tied_score (tied_rank, episode_id, player_id, score)",
			"+index story_scores ranking_tied_score (tied_rank, story_id, player_id, score)",
			"+index userlevel_scores ranking_tied_score (tied_rank, userlevel_id, player_id, score)",
			"-index level_scores ranking_tied",
			"-index episode_scores ranking_tied",
			"-index story_scores ranking_tied",
			"-index userlevel_scores ranking_tied",
		},
		{
			// 10 -> 11: episode and story runs' splits and level scores, a
			// story run's deaths. NULL until simulated again: they count as
			// pending (scores::pendingCondition), so the pipeline and
			// `scores simulate` fill them.
			"+column episode_scores splits VARBINARY(20) NULL",
			"+column episode_scores part_scores VARBINARY(20) NULL",
			"+column story_scores splits VARBINARY(100) NULL",
			"+column story_scores part_scores VARBINARY(100) NULL",
			"+column story_scores deaths INT UNSIGNED NULL",
		},
		{
			// 11 -> 12: the players' figures for the players function.
			"+column players vanilla_scores INT UNSIGNED NOT NULL DEFAULT 0",
			"+column players first_seen DATETIME NULL",
			"+column players last_seen DATETIME NULL",
			"!fill-players",
		},
		{
			// 12 -> 13: their userlevel scores and maps; the maps' times in the
			// first and last seen.
			"+column players userlevel_scores INT UNSIGNED NOT NULL DEFAULT 0",
			"+column players maps INT UNSIGNED NOT NULL DEFAULT 0",
			"!fill-players",
		},
	};
}

bool indexExists(Connection& c, const std::string& table, const std::string& name)
{
	return !c.query("SELECT 1 FROM information_schema.statistics WHERE table_schema = DATABASE() AND table_name = " +
		c.quote(table) + " AND index_name = " + c.quote(name) + " LIMIT 1").empty();
}

bool columnExists(Connection& c, const std::string& table, const std::string& name)
{
	return !c.query("SELECT 1 FROM information_schema.columns WHERE table_schema = DATABASE() AND table_name = " +
		c.quote(table) + " AND column_name = " + c.quote(name) + " LIMIT 1").empty();
}

// An upgrade's statement. "+index TABLE NAME (COLUMNS)" adds an index and
// "-index TABLE NAME" drops one, "+column TABLE NAME DEFINITION" adds a
// column, each only when needed, so that a step that stopped part way can
// run again; "!fill-gold" fills the boards' gold (db/gold.h), "!fill-players"
// the players' figures (db/player_stats.h); CREATE
// TABLE IF NOT EXISTS creates what is missing; anything else runs as it is.
void runUpgradeStatement(Connection& c, const std::string& sql);

std::string tableName(const std::string& sql)
{
	// The name follows "CREATE TABLE IF NOT EXISTS ".
	std::string name = sql.substr(27);
	return name.substr(0, name.find(' '));
}

bool tableExists(Connection& c, const std::string& name)
{
	return !c.query("SELECT 1 FROM information_schema.tables WHERE table_schema = DATABASE() AND table_name = " +
		c.quote(name)).empty();
}

// Creates the tables of `statements` that are missing; returns how many.
int createMissing(Connection& c, const std::vector<std::string>& statements)
{
	int created = 0;
	for (const std::string& sql : statements) {
		if (!tableExists(c, tableName(sql))) {
			c.exec(sql + kTableOptions);
			created++;
		}
	}
	return created;
}

void runUpgradeStatement(Connection& c, const std::string& sql)
{
	const bool add = sql.compare(0, 7, "+index ") == 0, drop = sql.compare(0, 7, "-index ") == 0;
	if (sql == "!fill-gold") {
		fillGold(c, true, true);
		return;
	}
	if (sql == "!fill-players") {
		recountPlayers(c);
		return;
	}
	if (sql.compare(0, 8, "+column ") == 0) {
		const size_t tableEnd = sql.find(' ', 8), nameEnd = sql.find(' ', tableEnd + 1);
		const std::string table = sql.substr(8, tableEnd - 8), name = sql.substr(tableEnd + 1, nameEnd - tableEnd - 1);
		if (!columnExists(c, table, name)) {
			c.exec("ALTER TABLE " + table + " ADD COLUMN " + name + " " + sql.substr(nameEnd + 1));
		}
		return;
	}
	if (add || drop) {
		const size_t tableEnd = sql.find(' ', 7);
		const std::string table = sql.substr(7, tableEnd - 7);
		const size_t nameEnd = sql.find(' ', tableEnd + 1);
		const std::string name = sql.substr(tableEnd + 1, nameEnd == std::string::npos ? std::string::npos : nameEnd - tableEnd - 1);
		if (add && !indexExists(c, table, name)) {
			c.exec("ALTER TABLE " + table + " ADD INDEX " + name + " " + sql.substr(nameEnd + 1));
		} else if (drop && indexExists(c, table, name)) {
			c.exec("ALTER TABLE " + table + " DROP INDEX " + name);
		}
	} else if (sql.compare(0, 27, "CREATE TABLE IF NOT EXISTS ") == 0) {
		createMissing(c, {sql});
	} else {
		c.exec(sql);
	}
}

} // namespace

std::vector<std::string> tableNames()
{
	std::vector<std::string> names;
	for (const std::string& sql : allTables()) {
		names.push_back(tableName(sql));
	}
	return names;
}

std::string pipelineLockName(const std::string& database) { return "apipp_pipeline_" + database; }

void createDatabase(Connection& c, const std::string& name)
{
	c.exec("CREATE DATABASE IF NOT EXISTS " + Connection::identifier(name) +
		" CHARACTER SET utf8mb4 COLLATE utf8mb4_0900_ai_ci");
}

int schemaVersion(Connection& c)
{
	if (!tableExists(c, "metadata")) {
		return 0;
	}
	const std::string v = metadata(c, kKeySchemaVersion);
	return v.empty() ? 0 : std::atoi(v.c_str());
}

bool createTables(Connection& c, std::string& message)
{
	const int version = schemaVersion(c);
	if (version != 0 && version < kSchemaVersion) {
		message = "the database holds schema version " + std::to_string(version) + ": run apipp upgrade";
		return false;
	}
	if (version > kSchemaVersion) {
		message = "the database holds schema version " + std::to_string(version) + ", newer than this build's (" +
			std::to_string(kSchemaVersion) + ")";
		return false;
	}
	const int created = createMissing(c, allTables());
	if (version == 0) {
		setMetadata(c, kKeySchemaVersion, std::to_string(kSchemaVersion));
		setMetadata(c, kKeyCreatedAt, c.scalar("SELECT UTC_TIMESTAMP()"));
	}
	message = created == 0 ? "the schema (version " + std::to_string(kSchemaVersion) + ") was already there"
		: "created " + std::to_string(created) + " table" + (created == 1 ? "" : "s") + " (schema version " +
			std::to_string(kSchemaVersion) + ")";
	return true;
}

bool upgradeSchema(Connection& c, std::string& message)
{
	const int version = schemaVersion(c);
	if (version == 0) {
		message = "the database has no API++ schema: run apipp init";
		return false;
	}
	if (version > kSchemaVersion) {
		message = "the database holds schema version " + std::to_string(version) + ", newer than this build's (" +
			std::to_string(kSchemaVersion) + ")";
		return false;
	}
	if (version == kSchemaVersion) {
		message = "the schema is at version " + std::to_string(version) + " already";
		return true;
	}
	const std::vector<std::vector<std::string>> steps = upgradeSteps();
	for (int v = version; v < kSchemaVersion; v++) {
		// MySQL commits each CREATE / ALTER on its own: a step that fails
		// part way leaves the version as it was, and its statements can
		// run again (CREATE TABLE IF NOT EXISTS, an ALTER to the same end).
		for (const std::string& sql : steps[static_cast<size_t>(v - 1)]) {
			runUpgradeStatement(c, sql);
		}
		setMetadata(c, kKeySchemaVersion, std::to_string(v + 1));
		setMetadata(c, std::string(kKeyUpgradedAt) + "_" + std::to_string(v + 1), c.scalar("SELECT UTC_TIMESTAMP()"));
	}
	message = "upgraded the schema from version " + std::to_string(version) + " to " + std::to_string(kSchemaVersion);
	return true;
}

void requireSchema(Connection& c)
{
	const int version = schemaVersion(c);
	if (version == 0) {
		throw Error("the database has no API++ schema: run apipp init first");
	}
	if (version < kSchemaVersion) {
		throw Error("the database holds schema version " + std::to_string(version) + ": run apipp upgrade");
	}
	if (version > kSchemaVersion) {
		throw Error("the database holds schema version " + std::to_string(version) + ", newer than this build's (" +
			std::to_string(kSchemaVersion) + ")");
	}
}

std::string metadata(Connection& c, const std::string& key)
{
	return c.scalar("SELECT `value` FROM metadata WHERE `key` = " + c.quote(key));
}

void setMetadata(Connection& c, const std::string& key, const std::string& value)
{
	c.exec("INSERT INTO metadata (`key`, `value`) VALUES (" + c.quote(key) + ", " + c.quote(value) +
		") ON DUPLICATE KEY UPDATE `value` = " + c.quote(value));
}

void deleteMetadata(Connection& c, const std::string& key)
{
	c.exec("DELETE FROM metadata WHERE `key` = " + c.quote(key));
}

} // namespace db
