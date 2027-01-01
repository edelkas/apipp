#pragma once

// A get_scores answer read as the game's get_highscore_callback reads it
// (npp/net/ServerCallbacks.cpp), by a JSON parser of ours: for the answers
// the game's JSON reader rejects. Its lexer takes a backslash before a
// quote as an escaped quote and skips the character after it, so a string
// ending in \\ or \" (a player name ending in a backslash or a quote, as a
// JSON server writes it) swallows its closing quote and the answer does not
// parse (status 3; docs/protocol.md).

#include <string>

#include "gameside/gameside.h"

namespace gameside {

// `body` as the callback would have read it were its JSON read right: the
// type and id (level_id, then episode_id, then story_id), query_type (0 to
// 8), userInfo (my_score, my_rank, my_replay_id; the name: `myName`), the
// rows (at most 20; names cut at 16 bytes). False (out untouched) unless
// every member the callback needs is there and of its type: the callback
// would report the answer incomplete too.
bool readScoresBody(const std::string& body, const std::string& myName, Scores& out);

} // namespace gameside
