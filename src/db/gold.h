#pragma once

// The boards' gold (schema 9): the gold pieces on a level's or userlevel's
// map (entity type 2 in its counts), an episode's levels' summed, a story's
// episodes'. NULL for a board without a readable map (none, or one shorter
// than its entity counts), or with a level so.
// The rankings' most possible gold adds these up (docs/web.md).

#include <cstdint>
#include <optional>
#include <string>

namespace db {

class Connection;

// The gold on a map as stored (zlib); none when it does not read.
std::optional<uint32_t> goldOfMap(const std::string& zlib);

// Fills the levels' (and with `userlevels`, the userlevels') gold from
// their maps (`all`: every one; else those still NULL), then the episodes'
// and stories' sums. Returns how many maps were read.
uint64_t fillGold(Connection& c, bool all, bool userlevels);

// The userlevels' gold, from their maps (the ids given, comma-separated).
void fillUserlevelGold(Connection& c, const std::string& ids);

} // namespace db
