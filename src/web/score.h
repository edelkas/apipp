#pragma once

// A run's page (docs/web.md, "A score's page"): its fields, its replay
// (downloads: the replay as the server sends it; for a level or
// userlevel, an attract file for the main menu) and the replay's analysis,
// its inputs as runs of equal keys.

#include <cstdint>
#include <string>
#include <vector>

#include "levels/replay.h"
#include "scores/runs.h"
#include "web/boards.h"

namespace db {
class Connection;
}

namespace web {

// One level's replay in the run's: an episode's has 5, a story's 25.
struct ScorePart {
	uint32_t levelId = 0;      // the level (0 with `code` "" when unknown: a userlevel's own, or no such level)
	std::string code;          // "SI-A-00-00"
	uint32_t frames = 0;
	std::vector<std::vector<levels::InputRun>> players; // per player recorded (co-op: 2)
};

struct ScoreDetail {
	scores::Board board = scores::Board::Level;
	BoardRun run;              // the fields; its boardId and code, the board's
	std::string name;          // a level's or userlevel's name
	int mode = 0;              // the board's
	bool hasReplay = false;    // the run's own replay (an unfolded run: its parent's)
	std::string replayError;   // it is there and does not read
	std::vector<ScorePart> parts;
	// Episodes and stories (schema 11, scores/runs.h): simulated with them
	// (hasSplits), the clock at each level's end and each level's score as a
	// level run (kNoPartScore: not won), a level each played. The deaths:
	// run.deaths.
	bool hasSplits = false;
	std::vector<int32_t> splits, partScores;
	// The level replay an attract file is made of (serialized; "" none): a
	// level or userlevel run's, or an unfolded run's from an episode.
	std::string attractReplay;
	uint32_t attractLevel = 0; // its level (the map's id)
	bool hasMap = false;       // ... whose map is in the database (the attract file needs it)
};

// The run `id` on a board type; false when there is none. Its replay is
// read and analysed; a replay that does not read is no error (replayError).
bool readScoreDetail(db::Connection& c, scores::Board board, uint64_t id, ScoreDetail& out);

// The run's replay as stored (zlib, as the server sends it); false for none
// (an unfolded run has none of its own).
bool readReplay(db::Connection& c, scores::Board board, uint64_t id, std::string& zlib);

// Splits a made id (scores::kUnfolded...): the parent's type (1, 2), its
// replay id and the level's place in it; false for a replay id.
bool unfoldedParts(uint64_t id, int& parentType, uint32_t& parentId, unsigned& index);

} // namespace web
