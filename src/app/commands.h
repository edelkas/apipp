#pragma once

// The CLI's commands (src/main.cpp parses the arguments).

#include <cstdint>
#include <string>

#include "app/config.h"

namespace app {

// init: creates the database and its tables.
int initDatabase(const Config& config);

// seed levels: the official campaign from the levels fixture (the built-in
// one, or `fixtureFile`).
int seedLevels(const Config& config, const std::string& fixtureFile);

// seed userlevels: every userlevel of each mode through query_levels' newest
// list, page after page until an empty one; resumable (the next page is
// kept in metadata). restart: from page 0 again. mode -1: all three.
int seedUserlevels(const Config& config, bool restart, int mode);

// blacklist: adds a player to the blacklist (or updates the reason).
int blacklistPlayer(const Config& config, uint32_t playerId, const std::string& reason);

// version: the version, build and libraries.
int printVersion();

// fixture build: makes the levels fixture from the game's NPP/Levels.
int buildLevelsFixture(const std::string& levelsDir, const std::string& out);

} // namespace app
