#pragma once

// The database's tables (docs/database.md). The schema version is kept in
// the metadata table (key schema_version); a later version will bring the
// steps from each older one.

#include <string>
#include <vector>

#include "connection.h"

namespace db {

// 1: the campaign, userlevels, players (0.2.0). 2: scores and replays (0.3.0).
// 3: aliases.replaced_at may be NULL (0.4.0). 4: orphan_replays (0.5.0).
// 5: failed_replays (0.5.1). 6: the indexes of the player's page (0.11.0).
// 7: the index of the scores function's rank ranges (0.12.0). 8: a player's
// best runs indexed by board (0.14.0). 9: the boards' gold, the rankings'
// indexes (0.15.0). 10: the tied rank's index with the score, for the
// spreads (0.17.0). 11: episode and story runs' splits and level scores, a
// story run's deaths (0.19.0). 12: the players' vanilla scores, first and
// last seen (0.20.0). 13: their userlevel scores and maps (0.21.0).
const int kSchemaVersion = 13;

// Metadata keys.
extern const char* const kKeySchemaVersion;   // the schema's version
extern const char* const kKeyCreatedAt;       // when init made the tables (UTC)
extern const char* const kKeyLevelsSeededAt;  // when seed levels last ran
extern const char* const kKeyLevelsFixture;   // the fixture's checksum then
extern const char* const kKeyUpgradedAt;      // upgraded_at_<version>: when upgrade reached it
extern const char* const kKeyPlayersSeededAt; // when seed players last ran
extern const char* const kKeyPlayersFixture;  // that fixture's checksum
extern const char* const kKeyScoresSeededAt;  // when seed scores last ran
extern const char* const kKeyScoresFixture;   // that fixture's checksum

// The tables of the current schema, in creation order (a table after those
// its foreign keys name).
std::vector<std::string> tableNames();
// The MySQL lock (GET_LOCK) a `start` holds on the database, and an import.
std::string pipelineLockName(const std::string& database);

// Creates the database `name` (utf8mb4) if it does not exist.
void createDatabase(Connection& c, const std::string& name);
// Creates the tables that do not exist and records the schema version.
// Returns false (and changes nothing) when the database holds another
// schema version (an older one: run upgradeSchema).
bool createTables(Connection& c, std::string& message);
// Takes the database from its version to kSchemaVersion, step by step.
// False when it has no schema or a newer one.
bool upgradeSchema(Connection& c, std::string& message);
// The schema version recorded, 0 if none (no metadata table or no key).
int schemaVersion(Connection& c);
// Throws unless the database is at kSchemaVersion (init or upgrade first).
void requireSchema(Connection& c);

std::string metadata(Connection& c, const std::string& key);
void setMetadata(Connection& c, const std::string& key, const std::string& value);
void deleteMetadata(Connection& c, const std::string& key);

} // namespace db
