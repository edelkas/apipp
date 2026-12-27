#pragma once

// The database's tables (docs/database.md). The schema version is kept in
// the metadata table (key schema_version); a later version will bring the
// steps from each older one.

#include <string>

#include "connection.h"

namespace db {

const int kSchemaVersion = 1;

// Metadata keys.
extern const char* const kKeySchemaVersion;   // the schema's version
extern const char* const kKeyCreatedAt;       // when init made the tables (UTC)
extern const char* const kKeyLevelsSeededAt;  // when seed levels last ran
extern const char* const kKeyLevelsFixture;   // the fixture's checksum then

// Creates the database `name` (utf8mb4) if it does not exist.
void createDatabase(Connection& c, const std::string& name);
// Creates the tables that do not exist and records the schema version.
// Returns false (and changes nothing) when the database holds another
// schema version.
bool createTables(Connection& c, std::string& message);
// The schema version recorded, 0 if none (no metadata table or no key).
int schemaVersion(Connection& c);
// Throws unless the database is at kSchemaVersion (run init first).
void requireSchema(Connection& c);

std::string metadata(Connection& c, const std::string& key);
void setMetadata(Connection& c, const std::string& key, const std::string& value);
void deleteMetadata(Connection& c, const std::string& key);

} // namespace db
