#include "answers.h"

#include <nlohmann/json.hpp>

namespace scores {

std::map<int, std::string> fullNames(const std::string& body)
{
	std::map<int, std::string> names;
	try {
		const nlohmann::json j = nlohmann::json::parse(body);
		for (const nlohmann::json& row : j.at("scores")) {
			if (row.contains("replay_id") && row["replay_id"].is_number_integer() && row.contains("user_name") &&
				row["user_name"].is_string()) {
				names[row["replay_id"].get<int>()] = row["user_name"].get<std::string>();
			}
		}
	} catch (const nlohmann::json::exception&) {
		names.clear(); // the game's rows' names, then
	}
	return names;
}

bool emptyBoard(const std::string& body, int levelType, uint32_t id)
{
	static const char* const kIdNames[] = {"level_id", "episode_id", "story_id"};
	if (levelType < 0 || levelType > 2) {
		return false;
	}
	try {
		const nlohmann::json j = nlohmann::json::parse(body);
		const nlohmann::json& rows = j.at("scores");
		const nlohmann::json& board = j.at(kIdNames[levelType]);
		const nlohmann::json& query = j.at("query_type");
		return rows.is_array() && rows.empty() && board.is_number_integer() && board.get<int64_t>() == id &&
			query.is_number_integer() && query.get<int>() == 0;
	} catch (const nlohmann::json::exception&) {
		return false;
	}
}

} // namespace scores
