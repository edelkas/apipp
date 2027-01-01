#include "board.h"

#include <climits>

#include <nlohmann/json.hpp>

namespace gameside {

namespace {

using nlohmann::json;

// An int member as the game reads one (its JSON integers are ints).
bool integer(const json& o, const char* key, int& out)
{
	const auto it = o.find(key);
	if (it == o.end() || !it->is_number_integer()) {
		return false;
	}
	const long long v = it->get<long long>();
	if (v < INT_MIN || v > INT_MAX) {
		return false;
	}
	out = static_cast<int>(v);
	return true;
}

} // namespace

bool readScoresBody(const std::string& body, const std::string& myName, Scores& out)
{
	const json j = json::parse(body, nullptr, false);
	if (!j.is_object()) {
		return false;
	}
	Scores s;
	static const char* const kIds[3] = {"level_id", "episode_id", "story_id"};
	s.levelType = -1;
	for (int t = 0; t < 3 && s.levelType < 0; t++) {
		if (j.contains(kIds[t])) {
			if (!integer(j, kIds[t], s.id)) {
				return false;
			}
			s.levelType = t;
		}
	}
	if (s.levelType < 0 || !integer(j, "query_type", s.queryType) || s.queryType < 0 || s.queryType > 8) {
		return false;
	}
	const auto info = j.find("userInfo");
	if (info != j.end() && info->is_object() && integer(*info, "my_score", s.mine.score) &&
		integer(*info, "my_rank", s.mine.rank) && integer(*info, "my_replay_id", s.mine.replayId)) {
		s.mine.name = myName.substr(0, 16);
	} else {
		s.mine = Score();
	}
	const auto rows = j.find("scores");
	if (rows == j.end() || !rows->is_array()) {
		return false;
	}
	for (const json& row : *rows) {
		Score r;
		if (!row.is_object() || !integer(row, "score", r.score) || !integer(row, "rank", r.rank) ||
			!integer(row, "replay_id", r.replayId) || !integer(row, "user_id", r.userId) || !row.contains("user_name")) {
			return false;
		}
		// (The callback: a name that is not a string is empty.)
		const json& name = row["user_name"];
		r.name = name.is_string() ? name.get<std::string>().substr(0, 16) : std::string();
		if (s.rows.size() < 20) {
			s.rows.push_back(std::move(r));
		}
	}
	s.count = static_cast<int>(rows->size());
	out = std::move(s);
	return true;
}

} // namespace gameside
