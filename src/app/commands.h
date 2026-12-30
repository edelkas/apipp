#pragma once

// The CLI's commands (src/main.cpp parses the arguments).

#include <cstdint>
#include <string>

#include "app/config.h"

namespace db {
class Connection;
}

namespace app {

// init: creates the database and its tables.
int initDatabase(const Config& config);

// upgrade: takes the database's schema to this build's version.
int upgradeDatabase(const Config& config);

// seed levels: the official campaign from the levels fixture (the built-in
// one, or `fixtureFile`).
int seedLevels(const Config& config, const std::string& fixtureFile);

// seed userlevels: every userlevel of each mode through query_levels' newest
// list, page after page until an empty one; resumable (the next page is
// kept in metadata). restart: from page 0 again. mode -1: all three.
int seedUserlevels(const Config& config, bool restart, int mode);

// blacklist: adds a player to the blacklist (or updates the reason), or
// takes them off it (remove); then re-ranks the boards they have runs on.
int blacklistPlayer(const Config& config, uint32_t playerId, const std::string& reason, bool remove);

// scores fetch: each board from firstId to lastId: its global top 20 from
// the server, the new runs archived with their replays and players, then
// (simulate) the board's unsimulated runs simulated and the board brought
// up to date (docs/scores.md).
int fetchScores(const Config& config, const std::string& board, uint32_t firstId, uint32_t lastId, bool simulate);

// scores simulate: the runs with a replay and no engine yet (redo: every
// run with a replay), board by board; board "" for all, id -1 for all.
int simulateScores(const Config& config, const std::string& board, int64_t id, bool redo);

// scores refresh: the bests, ranks and counts of the boards with runs.
int refreshScores(const Config& config, const std::string& board, int64_t id);

// Re-ranks every board the player has runs on (one transaction); returns
// how many.
int refreshPlayerBoards(db::Connection& c, uint32_t playerId);

// seed players: the players of a players fixture (docs/fixtures.md): new
// ones added, missing names set, cut names completed; a name that differs
// from the current one is kept as an alias.
int seedPlayers(const Config& config, const std::string& fixtureFile);

// seed scores: the runs of a scores fixture not in the database yet (and
// replays missing for known runs); nothing is replaced or simulated.
int seedScores(const Config& config, const std::string& fixtureFile);

// scores status: a summary of the scores and replays tables.
int printScoresStatus(const Config& config);

// fixture players / fixture scores: the fixtures from an archive database
// (raw_players; raw_scores and raw_demos).
int buildPlayersFixture(const Config& config, const std::string& sourceDb, const std::string& out);
int buildScoresFixture(const Config& config, const std::string& sourceDb, const std::string& out);

// start: keeps the database up to date from the server (docs/pipeline.md)
// until quit or Ctrl+C at its prompt; background: the process started by
// --daemon (no prompt; a signal stops it). `configPath`: the file, for the
// prompt's config command.
int startPipeline(const Config& config, const std::string& configPath, bool background);

// export: the whole database to a dump file (docs/dump.md); an existing
// file only with force.
int exportDatabase(const Config& config, const std::string& path, bool force);

// import: a dump into the database: what it lacks is added, what it has is
// kept (a stored name prevails; a missing server score is filled in); the
// changed boards re-ranked. Refused while `start` runs on the database.
int importDatabase(const Config& config, const std::string& path);

// version: the version, build and libraries.
int printVersion();

// fixture build: makes the levels fixture from the game's NPP/Levels.
int buildLevelsFixture(const std::string& levelsDir, const std::string& out);

} // namespace app
