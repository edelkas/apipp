#pragma once

// Runs ngine (the physics engine as a CLI, an external program: [general]
// ngine) on one map and some replays, and reads its JSON (ngine's README,
// "Output").

#include <cstdint>
#include <string>
#include <vector>

namespace scores {

// One level of an episode or story run.
struct Split {
	std::string status;       // Win, Death, Unfinished, Unplayed
	double score = 0;         // the clock when the level ended (seconds)
	uint32_t frames = 0;      // the level's ticks, every attempt's
	uint32_t attemptFrames = 0; // stories: the last attempt's ticks (else = frames)
	uint32_t gold = 0;
};

struct SimRun {
	bool simulated = false;   // ngine simulated it (map and replay valid)
	std::string status;       // Win, Death, Unfinished
	bool hasScore = false;
	double score = 0;         // seconds, to the millisecond
	uint32_t frames = 0;
	uint32_t gold = 0;
	std::vector<Split> splits; // episodes and stories
	int deaths = -1;          // stories: the attempts retried (-1: not given)
	std::string error;        // why it was not simulated
};

class Ngine {
public:
	explicit Ngine(std::string program) : program_(std::move(program)) {}

	// Simulates each replay (zlib-compressed, as stored) on the map: the
	// level blocks (inflated) in play order, 1, 5 or 25. `runs` gets one
	// entry per replay. `engine` gets "ngine <version> <model>". False with
	// `error` set when ngine could not run or its output is unreadable (a
	// bad map or replay is reported per run instead).
	bool simulate(const std::vector<std::string>& levelBlocks, const std::vector<std::string>& replays,
		std::vector<SimRun>& runs, std::string& engine, std::string& error) const;

	const std::string& program() const { return program_; }

private:
	std::string program_;
};

// A score in seconds as API++ keeps scores: 60ths of a second, rounded.
int64_t toSixtieths(double seconds);

} // namespace scores
