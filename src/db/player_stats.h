#pragma once

// The players' figures kept on their rows (schema 12; docs/database.md),
// for the players function and its sorting: vanilla_scores, the official
// campaign's boards (levels, episodes, stories) they have a run on, which
// is their runs not obsolete once the boards are up to date (a player has
// one best run a board); first_seen and last_seen, their earliest and
// latest archived run's timestamp, userlevels' included. Counting these
// for every player takes seconds (no index has the timestamps), so they
// are kept as runs are added.

#include <cstdint>
#include <set>
#include <string>

namespace db {

class Connection;

// After runs of `players` were added with the timestamp `time` (UTC,
// "YYYY-MM-DD HH:MM:SS"; "" to leave the times): their vanilla_scores
// counted again (their boards, off player_board), first_seen / last_seen
// widened to `time`.
void notePlayerRuns(Connection& c, const std::set<uint32_t>& players, const std::string& time);

// Every player's figures from their runs (the upgrade, an import, an
// archive command's seeding). Returns the players with a run.
uint64_t recountPlayers(Connection& c);

// The current time as the database writes it, for a batch's runs.
std::string utcNow(Connection& c);

} // namespace db
