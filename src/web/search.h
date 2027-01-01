#pragma once

// The search (docs/web.md): levels, userlevels or players whose name holds
// the text (any case; the columns' collation also ignores accents), with
// filters: levels by mode and tab, userlevels by mode, author and date.
// At most `max` results, by id; the browser sorts and pages them.

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace db {
class Connection;
}

namespace web {

enum class SearchKind { Levels, Userlevels, Players };

struct SearchQuery {
	SearchKind kind = SearchKind::Levels;
	std::string text;
	int mode = -1;               // 0 solo, 1 coop, 2 race; -1 any
	int tab = -1;                // levels: the game's tab number (kTabs); -1 any
	int64_t author = -1;         // userlevels: the author's id; -1 any
	std::string from, to;        // userlevels: published on or after / on or before (YYYY-MM-DD; "" open)
};

// The request's parameters (in, q, mode, tab, author, from, to) as a query;
// false with `error` set for a bad one (the query keeps what was read, for
// the form).
bool parseSearch(const std::map<std::string, std::string>& params, SearchQuery& query, std::string& error);

const char* kindName(SearchKind kind);   // "levels", "userlevels", "players"
const char* modeName(int mode);          // "solo", "coop", "race" ("" otherwise)

// The campaign's tabs: by mode, the tab numbers there are and how their
// codes start (solo's tab 6 has two: ?! and !?).
struct Tab {
	int mode;
	int tab;
	const char* prefixes;
};
const std::vector<Tab>& tabs();
// The tab's label for a mode (-1: every mode's prefixes, "SI / CI / RI").
std::string tabLabel(int mode, int tab);

struct LevelHit {
	uint32_t id = 0;
	int mode = 0, tab = 0;
	std::string code, name;
};
struct UserlevelHit {
	uint32_t id = 0;
	int mode = 0;
	std::string name;
	uint32_t authorId = 0;
	std::optional<std::string> author;
	std::string date;            // YYYY-MM-DD (UTC)
};
struct PlayerHit {
	uint32_t id = 0;
	std::string name;
};

struct SearchResult {
	std::vector<LevelHit> levels;
	std::vector<UserlevelHit> userlevels;
	std::vector<PlayerHit> players;
	uint64_t total = 0;          // every match (more than shown when over the maximum)
	size_t shown() const { return levels.size() + userlevels.size() + players.size(); }
};

// `text` for LIKE, between %s (its %, _ and \ escaped).
std::string likePattern(const std::string& text);
SearchResult runSearch(db::Connection& c, const SearchQuery& query, size_t max);

// The search box's random button (/random?in=KIND): the ids to pick from,
// each as likely (levels, userlevels; players with a name), and an id's
// page ("/level/12").
std::vector<uint32_t> randomIds(db::Connection& c, SearchKind kind);
std::string randomPath(SearchKind kind, uint32_t id);

} // namespace web
