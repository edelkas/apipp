#pragma once

// Runs on the leaderboards (docs/scores.md): archiving them with their
// replays, simulating them with ngine, and keeping each board's derived
// state right: one non-obsolete run per player (their best), the ranks, the
// board's score count, and for episode and story runs the level runs they
// hold (unfolded into level_scores when they beat the player's level best).

#include <climits>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "db/connection.h"
#include "scores/ngine.h"

namespace scores {

enum class Board { Level = 0, Episode = 1, Story = 2, Userlevel = 3 };

struct BoardInfo {
	Board board;
	const char* name;        // level, episode, story, userlevel
	const char* scores;      // its scores table
	const char* column;      // the board's id column there
	const char* replays;     // its replays table
	const char* boards;      // the table of the boards (with the scores count)
	int levelType;           // the server's type: 0 level (and userlevel), 1 episode, 2 story
	int levels;              // levels in one run: 1, 5, 25
};
const BoardInfo& boardInfo(Board board);
// "level", "episode", "story", "userlevel"; false if `name` is none of them.
bool parseBoard(const std::string& name, Board& board);

// The order boards are simulated in: levels before the episodes and
// stories that hold them, so an unfolded level run is only kept when it
// beats a level run already simulated.
inline constexpr Board kSimulationOrder[] = {Board::Level, Board::Userlevel, Board::Episode, Board::Story};

// The server's integer score (the time × 1000) in 60ths, rounded.
inline int64_t serverScore(int score) { return (static_cast<int64_t>(score) * 60 + 500) / 1000; }

// A won level's score (60ths) from its ticks (the winning one included)
// and gold, as the game's level clock counts: what an unfolded level run
// scores.
int64_t levelScore(uint32_t frames, uint32_t gold);

// Episode and story runs' per-level fields (schema 11, docs/scores.md):
// `splits`, the clock when each level ended, and `part_scores`, each level's
// score as a level run with the same play would get it (unfolding's: a
// story's from its winning attempt), kNoPartScore for a level not won. Both
// in 60ths, a little-endian int32 per level played (the levels after the
// one a run ended on have none). "" for a run ngine could not simulate;
// NULL until simulated with them.
const int32_t kNoPartScore = INT32_MIN;
std::string packInts(const std::vector<int32_t>& values);
// (A trailing part of fewer than 4 bytes is left out.)
std::vector<int32_t> unpackInts(const std::string& bytes);
// The splits and part scores of a simulated run.
void runParts(Board board, const SimRun& run, std::vector<int32_t>& splits, std::vector<int32_t>& partScores);
// The condition (on alias s) under which a board's runs with a replay are
// simulated: no engine yet, or (episodes and stories) no splits yet.
std::string pendingCondition(Board board);

// The id of a level run unfolded from an episode (parentType 1) or story
// (2) run: above every replay id (docs/scores.md).
uint64_t unfoldedId(int parentType, uint32_t parentId, int levelIndex);

// A run as the server lists it.
struct NewRun {
	uint32_t replayId = 0;
	uint32_t playerId = 0;
	uint32_t boardId = 0;
	std::optional<int64_t> ogScore; // 60ths (the server's score × 60 / 1000, rounded)
	std::string replay;             // zlib, as get_replay sends it after its header ("" if none)
};

struct Stats {
	int archived = 0;     // new runs
	int players = 0;      // new players (archive: the runs' players not seen before)
	int replays = 0;      // new replays
	int simulated = 0;    // runs given to ngine
	int scored = 0;       // ... that ended in a win (a score)
	int failed = 0;       // ... that did not (score NULL)
	int mismatches = 0;   // scored runs whose score differs from og_score
	int unfolded = 0;     // level runs unfolded (new or updated)
	int boardsRanked = 0;
	void add(const Stats& o);
};

class Keeper {
public:
	Keeper(db::Connection& c, const Ngine& ngine) : c_(c), ngine_(ngine) {}

	// Archives the runs not seen yet (scores, replays, players), in one
	// transaction; returns their ids. Known runs are left as they are.
	std::vector<uint32_t> archive(Board board, const std::vector<NewRun>& runs, Stats& stats);

	// Simulates runs of one board (`ids`: those with a replay; others are
	// skipped), then brings the board up to date:
	// the runs' results, the players' bests, the ranks and count, and for
	// episodes and stories the unfolded level runs and their levels' ranks.
	// False with `error` set when the board cannot be simulated (no map,
	// ngine failed): the runs stay unsimulated.
	bool simulateBoard(Board board, uint32_t boardId, const std::vector<uint64_t>& ids, Stats& stats,
		std::string& error);

	// The board's derived state from its runs: the bests (obsolete), the
	// ranks, the count.
	void refreshBoard(Board board, uint32_t boardId);

	// Every board the player has runs on (after a blacklisting).
	int refreshPlayer(uint32_t playerId);

	// The board's runs with a replay and no engine yet.
	std::vector<uint64_t> pendingRuns(Board board, uint32_t boardId);

private:
	bool loadMap(Board board, uint32_t boardId, std::vector<std::string>& blocks, std::string& error);
	void unfold(Board board, uint32_t boardId, uint64_t runId, uint32_t playerId, const std::string& timestamp,
		const std::string& engine, const SimRun& run, std::set<uint32_t>& levels, Stats& stats);

	db::Connection& c_;
	const Ngine& ngine_;
};

} // namespace scores
