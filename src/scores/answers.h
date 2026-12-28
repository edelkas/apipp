#pragma once

// What get_scores answers hold beyond the game's reading of them.

#include <cstdint>
#include <map>
#include <string>

namespace scores {

// The whole names in a get_scores answer, by replay id (the game's rows keep
// 16 bytes of each). Empty when the body is not the JSON expected.
std::map<int, std::string> fullNames(const std::string& body);

// Whether the body is the global board (qt 0) of `id` (a level_id,
// episode_id or story_id by levelType 0 / 1 / 2) with no scores at all:
// {"scores": [], "query_type": 0, "level_id": N}.
bool emptyBoard(const std::string& body, int levelType, uint32_t id);

} // namespace scores
