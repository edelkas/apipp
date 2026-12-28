#pragma once

// Players and their names. A player gets a row when first seen; the name
// follows what the server shows, the old one archived in aliases when it
// changes. Level lists show only the first 16 bytes of a name: such a name
// is kept flagged as truncated, a longer one that starts with it is not a
// change, and the whole name replaces the cut one (without an alias) when
// it turns up (docs/database.md).

#include <cstdint>
#include <string>
#include <vector>

#include "connection.h"

namespace db {

// A name as a server answer shows it.
struct SeenName {
	uint32_t playerId = 0;
	std::string raw;        // the bytes (up to a NUL)
	bool fromLevelList = false; // the 16-byte field of a level list (possibly cut)
};

struct NameStats {
	int added = 0;     // new players
	int named = 0;     // players whose first name this was
	int renamed = 0;   // names that changed (the old one archived)
	int completed = 0; // cut names replaced by the whole name
};

// Records the players and names (one transaction is the caller's).
void recordNames(Connection& c, const std::vector<SeenName>& seen, NameStats& stats);

// Makes sure the player has a row (with no name if it is new).
void ensurePlayer(Connection& c, uint32_t playerId);

// The decision for one name, given what the row holds (exposed for tests).
struct NameDecision {
	bool change = false;     // write `name` / `truncated`
	bool archive = false;    // archive the old name as an alias first
	std::string name;
	bool truncated = false;
};
NameDecision decideName(bool hasName, const std::string& current, bool currentTruncated, const SeenName& seen);

// -- seed players: names from an archive (a players fixture) --------------------------

// What a fixture's name does to a player (docs/fixtures.md): the current
// name prevails; a different fixture name becomes an alias unless it is
// one already. A cut current name that the fixture name starts with is
// completed; no name (or "") in the fixture only makes sure the row exists.
enum class SeedAction {
	None,      // nothing to do
	Insert,    // a new player, with the name (or none)
	SetName,   // the player had no name
	Complete,  // the whole name in place of the cut one (no alias)
	Confirm,   // the cut name is the whole name: clear the flag
	Alias,     // keep the name; archive the fixture's as an alias
};
SeedAction decideSeedName(bool exists, bool hasName, const std::string& current, bool currentTruncated,
	bool fixtureNamed, const std::string& fixtureName, bool aliasKnown);

struct SeedPlayer {
	uint32_t id = 0;
	bool named = false;
	std::string name;
};

struct SeedStats {
	int added = 0;      // new players (named or not)
	int named = 0;      // players who had no name
	int completed = 0;  // cut names completed
	int confirmed = 0;  // cut names that were whole
	int aliases = 0;    // fixture names archived as aliases
	int unchanged = 0;
};

// Applies a batch of fixture players (one transaction is the caller's).
void seedNames(Connection& c, const std::vector<SeedPlayer>& players, SeedStats& stats);

} // namespace db
