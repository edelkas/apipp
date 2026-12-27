#include "schema.h"

#include <cstdlib>

namespace db {

const char* const kKeySchemaVersion = "schema_version";
const char* const kKeyCreatedAt = "created_at";
const char* const kKeyLevelsSeededAt = "levels_seeded_at";
const char* const kKeyLevelsFixture = "levels_fixture_crc32";

namespace {

const char* const kTableOptions = " ENGINE=InnoDB DEFAULT CHARSET=utf8mb4";

// Schema 1. Ids are the official server's. Times are UTC (DATETIME, the
// session in +00:00). Names are utf8mb4 (what the server sends is cleaned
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
	" name_truncated BOOLEAN NOT NULL DEFAULT FALSE)",

	// Names players had before, archived when they change.
	"CREATE TABLE IF NOT EXISTS aliases ("
	" id INT UNSIGNED NOT NULL AUTO_INCREMENT PRIMARY KEY,"
	" player_id INT UNSIGNED NOT NULL,"
	" name VARCHAR(64) NOT NULL,"
	" replaced_at DATETIME NOT NULL,"
	" FOREIGN KEY (player_id) REFERENCES players (id))",

	"CREATE TABLE IF NOT EXISTS blacklist ("
	" player_id INT UNSIGNED NOT NULL PRIMARY KEY,"
	" `timestamp` DATETIME NOT NULL,"
	" reason VARCHAR(1024) NOT NULL DEFAULT '',"
	" FOREIGN KEY (player_id) REFERENCES players (id))",

	// The official campaign. mode: 0 solo, 1 co-op, 2 race. tab: the
	// source slot (0 intro, 1 N++, 2 legacy, 3 ?, 4 ultimate, 5 !, 6
	// TEN++). scores: the non-obsolete scores of players not blacklisted
	// (kept up to date).
	"CREATE TABLE IF NOT EXISTS stories ("
	" id INT UNSIGNED NOT NULL PRIMARY KEY,"
	" code VARCHAR(16) NOT NULL UNIQUE,"
	" mode TINYINT UNSIGNED NOT NULL,"
	" tab TINYINT UNSIGNED NOT NULL,"
	" scores INT UNSIGNED NOT NULL DEFAULT 0)",

	// story_id: NULL for the episodes outside a story (the X row, co-op
	// and race).
	"CREATE TABLE IF NOT EXISTS episodes ("
	" id INT UNSIGNED NOT NULL PRIMARY KEY,"
	" code VARCHAR(16) NOT NULL UNIQUE,"
	" mode TINYINT UNSIGNED NOT NULL,"
	" tab TINYINT UNSIGNED NOT NULL,"
	" story_id INT UNSIGNED NULL,"
	" scores INT UNSIGNED NOT NULL DEFAULT 0,"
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
	" FOREIGN KEY (player_id) REFERENCES players (id))",

	// Map data of levels and userlevels (one id space): the level block
	// (docs/protocol.md), zlib-compressed. MEDIUMBLOB: up to 16 MiB.
	"CREATE TABLE IF NOT EXISTS map_data ("
	" id INT UNSIGNED NOT NULL PRIMARY KEY,"
	" data MEDIUMBLOB NOT NULL)",
};

bool tableExists(Connection& c, const std::string& name)
{
	return !c.query("SELECT 1 FROM information_schema.tables WHERE table_schema = DATABASE() AND table_name = " +
		c.quote(name)).empty();
}

} // namespace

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
	if (version != 0 && version != kSchemaVersion) {
		message = "the database holds schema version " + std::to_string(version) + "; this build makes version " +
			std::to_string(kSchemaVersion);
		return false;
	}
	int created = 0;
	for (const char* sql : kTables) {
		// The name follows "CREATE TABLE IF NOT EXISTS ".
		std::string name = sql + 27;
		name = name.substr(0, name.find(' '));
		if (!tableExists(c, name)) {
			c.exec(std::string(sql) + kTableOptions);
			created++;
		}
	}
	if (version == 0) {
		setMetadata(c, kKeySchemaVersion, std::to_string(kSchemaVersion));
		setMetadata(c, kKeyCreatedAt, c.scalar("SELECT UTC_TIMESTAMP()"));
	}
	message = created == 0 ? "the schema (version " + std::to_string(kSchemaVersion) + ") was already there"
		: "created " + std::to_string(created) + " table" + (created == 1 ? "" : "s") + " (schema version " +
			std::to_string(kSchemaVersion) + ")";
	return true;
}

void requireSchema(Connection& c)
{
	const int version = schemaVersion(c);
	if (version == 0) {
		throw Error("the database has no API++ schema: run apipp init first");
	}
	if (version != kSchemaVersion) {
		throw Error("the database holds schema version " + std::to_string(version) + "; this build needs version " +
			std::to_string(kSchemaVersion));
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
