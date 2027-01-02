#pragma once

// The web pages (docs/web.md): plain HTML, one stylesheet for the layout
// (web/style.css, built in) and one for the theme (the palette's colours,
// the game's font), one script (web/site.js). Rendering only: the figures come from
// web/data.h, the requests from web/server.h.

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "app/config.h"
#include "web/boards.h"
#include "web/campaign.h"
#include "web/decor.h"
#include "web/maxes.h"
#include "web/spreads.h"
#include "web/players.h"
#include "web/playerlist.h"
#include "web/userlevellist.h"
#include "web/rankings.h"
#include "web/score.h"
#include "web/scorelist.h"
#include "web/search.h"

namespace web {

// The stats box. Totals by id: the highest id the database knows (players,
// and per replay type, summed), whether archived or not.
struct Stats {
	bool ready = false;              // counted at least once
	int64_t countedAt = 0;           // Unix time
	uint64_t levels = 0, episodes = 0, stories = 0, userlevels = 0;
	uint64_t playersTotal = 0, playersArchived = 0;
	uint64_t scoresTotal = 0, scoresArchived = 0, scoresWithReplay = 0, scoresSimulated = 0;
};

struct LatestScore {
	uint32_t playerId = 0;
	std::optional<std::string> player; // NULL until a name is seen
	int type = 0;                      // the board's: 0 level, 1 episode, 2 story
	uint32_t boardId = 0;
	std::string board;                 // SI-A-00-00, SI-A-00, SI-00
	unsigned int rank = 0;             // from 0
	std::string time;                  // archived: "2026-12-30 14:05" (UTC)
};

struct LatestUserlevel {
	uint32_t id = 0;
	std::string name;
	uint32_t authorId = 0;
	std::optional<std::string> author;
	std::string time;                  // published: "2026-12-30 14:05" (UTC)
};

// What the side columns show.
struct SideData {
	Stats stats;
	bool listsReady = false;
	std::vector<LatestScore> scores[3];          // the latest highscores by type: levels, episodes, stories
	bool scoreLists[3] = {true, true, true};     // ... each shown ([web] latest_*_scores > 0)
	std::vector<LatestUserlevel> userlevels;
};

// The site's parts every page has, as one visit sees them.
struct Site {
	std::string version;          // API++'s
	std::string styleUrl;         // /style.css?v=...
	std::string themeUrl;         // /theme.css?p=...&v=...: the visitor's palette
	std::string scriptUrl;        // /site.js?v=...
	bool favicon = false;
	bool frame = false;           // the tiles around the pages ([web] frame)
	std::vector<app::Config::Web::Link> links;
	std::string defaultPalette;   // [web] palette
	std::string palette;          // the visitor's own choice ("" none: the default)
	Decor decor = Decor::Dynamic; // the visitor's decor (web/decor.h)
	std::string self;             // the page's address (path and query), to come back to from /config
};

// A box: a table with a title row; `rows` is its <tr> elements.
struct Box {
	std::string title;
	std::string rows;
	int columns = 1;
	// A box that writes its own title row (thead, tbody: `rows` is the
	// whole inside of the table), with an id and classes of its own.
	bool own = false;
	std::string id, cls;
	std::string nav; // HTML at the title row's right (links), as it is
};

struct Page {
	int status = 200;
	std::string title;            // "" on the home page
	std::string current;          // the top bar's function shown ("" none)
	std::vector<Box> left, middle, right;
};

// The top bar's functions: path and name.
struct Function {
	const char* path;
	const char* name;
};
const std::vector<Function>& functions();

// Text for HTML (text and attribute values).
std::string escape(const std::string& text);
// 0th, 1st, 2nd, 3rd, 4th, 11th, 21st (N++'s ranks count from 0).
std::string ordinal(uint64_t n);

// The side columns (latest runs and userlevels; search, config, stats and links).
void addSideBoxes(Page& page, const Site& site, const SideData& data);
// The home page: a welcome in the middle.
Page homePage(const Site& site, const SideData& data);
// A page with a message in the middle (a function not there yet, an error).
Page messagePage(const Site& site, const SideData& data, int status, const std::string& title,
	const std::string& current, const std::string& message);
// The search page: the search form with its filters, and the results
// (none when `result` is null: the form alone, or `error`).
Page searchPage(const Site& site, const SideData& data, const SearchQuery& query, const std::string& error,
	const SearchResult* result, size_t max, int pageSize);
// A board's page (a level's, episode's, story's or userlevel's): the
// summary, then the leaderboard with `runs`, the block from rank `from`;
// the browser opens it at rank `start` (site.js pages it, asking for more
// blocks as it needs them).
Page boardPage(const Site& site, const SideData& data, const BoardSummary& summary, const std::vector<BoardRun>& runs,
	uint64_t from, uint64_t start, int pageSize);
// A block of runs for the browser: <table data-total="N" data-from="R">,
// its rows as the page has them.
std::string boardBlock(const std::vector<BoardRun>& runs, scores::Board board, uint64_t ranked, uint64_t from);
// A player's page: who, their highscores on the campaign, their maps.
Page playerPage(const Site& site, const SideData& data, const PlayerSummary& player);
// The scores function: its form, then the block of runs (none: the form
// alone, or the error), the page from run `start`.
Page scoresPage(const Site& site, const SideData& data, const ScoreQuery& query, const std::string& error,
	const ScoreBlock* block, uint64_t start, int pageSize);
// A block of it for site.js: <table data-from data-more><tbody>.
std::string scoresBlock(const ScoreBlock& block, scores::Board board);
// The bar's levels, episodes and stories: the form (a mode, a tab: those
// `pairs` has), then the boards (none: the form alone, or the error),
// sorted and paged in the browser.
Page campaignPage(const Site& site, const SideData& data, const CampaignQuery& query, const std::string& error,
	const std::vector<std::pair<int, int>>& pairs, const std::vector<CampaignBoard>* boards, int pageSize);
// The players function: the list from place `from` (a block; site.js pages
// the rest: start, the place asked for), sorted as `q` says; with none
// (`rows` null), the error.
const unsigned kPlayerBlock = 100;
Page playersListPage(const Site& site, const SideData& data, const PlayerListQuery& q, const std::string& error,
	const std::vector<PlayerRow>* rows, uint64_t total, uint64_t from, uint64_t start, int pageSize);
// A block of the list, for site.js.
std::string playersBlock(const std::vector<PlayerRow>& rows, uint64_t total, uint64_t from);
// The userlevels function, the same way.
const unsigned kUserlevelBlock = 100;
Page userlevelsListPage(const Site& site, const SideData& data, const ListOrder& order, const std::string& error,
	const std::vector<UserlevelRow>* rows, uint64_t total, uint64_t from, uint64_t start, int pageSize);
std::string userlevelsBlock(const std::vector<UserlevelRow>& rows, uint64_t total, uint64_t from);
// The spreads function: the form (the types' (mode, tab) `pairs`), then the
// spreads from place `from` (a block; site.js pages the rest: start, the
// place asked for), or the error.
Page spreadsPage(const Site& site, const SideData& data, const SpreadQuery& query, const std::string& error,
	const std::map<scores::Board, std::vector<std::pair<int, int>>>& pairs, const SpreadList* list, uint64_t from,
	uint64_t start, int pageSize);
// A block of the spreads (from place `from`, `count` of them), for site.js.
std::string spreadsBlock(const SpreadList& list, uint64_t from, unsigned count);
// The maxes function: the form (the types' (mode, tab) `pairs`), then the
// maxes from place `from` (a block; site.js pages the rest), or the error.
Page maxesPage(const Site& site, const SideData& data, const MaxQuery& query, const std::string& error,
	const std::map<scores::Board, std::vector<std::pair<int, int>>>& pairs, const MaxList* list, uint64_t from,
	uint64_t start, int pageSize);
std::string maxesBlock(const MaxList& list, uint64_t from, unsigned count);
// The rankings function: its form, then the ranking (none: the form alone,
// or the error), the block from place `from` (names: the block's players'),
// the browser opening it at place `start`.
Page rankingsPage(const Site& site, const SideData& data, const RankingQuery& query, const std::string& error,
	const Ranking* ranking, const std::map<uint32_t, std::string>& names, uint64_t from, uint64_t start, int pageSize);
// A block of it for site.js: <table data-total data-from><tbody>.
std::string rankingsBlock(const Ranking& ranking, const std::map<uint32_t, std::string>& names, uint64_t from, unsigned count);
// The places the rankings' pages send at once (a block).
const unsigned kRankingBlock = 100;
// A run's page: its fields and downloads, then its replay's analysis
// (paged and sorted in the browser).
Page scorePage(const Site& site, const SideData& data, const ScoreDetail& score, int pageSize);
// A run's page's path: "/score/level/5960000".
std::string scorePath(scores::Board board, uint64_t id);
// The attract file's name: the level's id & 0x7fff, as the game names
// them (writeAttractModeFiles: "attract/<id & 0x7fff>").
std::string attractFileName(uint32_t levelId);
// A score in 60ths as N++ shows times: "91.900".
std::string scoreText(int sixtieths);
// "/level/", "/episode/", "/story/", "/userlevel/".
const char* boardPath(scores::Board board);
std::string renderPage(const Site& site, const Page& page);

// Which of the game's Sys fonts are served (/fonts/...).
struct Fonts {
	bool regular = false, bold = false, italic = false, boldItalic = false;
};
// The theme: the colours as CSS variables, and the fonts' faces. Assumes a
// valid config (loadConfig checks the colours); `palette` is an index
// (paletteIndex), -1 for [web] palette.
std::string themeCss(const app::Config::Web& web, const Fonts& fonts, int palette = -1);

} // namespace web
