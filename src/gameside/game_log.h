#pragma once

// The game's log lines (rsblsb's __RSBLSB_LOG_NORMAL, _WARNING, _ERROR),
// printed to stdout as the game prints them (npp/rsblsb/Log.cpp, renamed
// in the build: its functions are the npp_game_log_* ones, these take
// their place). A thread can hold its lines back: the game's HTTP worker
// does from each request it sends (the curl wrapper, traffic.cpp) until
// its answer's callback (platform.cpp), so that the errors the game's
// JSON reader prints for a get_scores body apipp reads itself
// (readScoresBody) are printed as warnings instead.

#include <string>
#include <vector>

namespace gameside {

struct GameLogLine {
	enum Level { Normal, Warning, Error } level = Normal;
	std::string text; // formatted, no newline
};

// This thread's lines held from now on (those held before are printed).
void holdGameLog();
// This thread's lines held, taken; no longer held.
std::vector<GameLogLine> takeGameLog();
// Prints lines as the game does; with `errorsAsWarnings`, errors as
// warnings (the error solved: apipp read what the game could not).
void printGameLog(const std::vector<GameLogLine>& lines, bool errorsAsWarnings = false);
// A line as it is printed ("ERROR: ...", "WARNING: ...", "...").
std::string gameLogText(const GameLogLine& line, bool errorsAsWarnings = false);

} // namespace gameside
