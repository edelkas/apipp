#pragma once

// The bar's levels, episodes and stories (docs/web.md, "The campaign's
// lists"): every board of the type, by a mode and a tab, with its 0th (its
// score, its player), its scores count and its gold (both denormalized on
// the boards' tables). Sorted and paged in the browser.

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "scores/runs.h"

namespace db {
class Connection;
}

namespace web {

struct CampaignQuery {
	scores::Board board = scores::Board::Level; // level, episode or story
	int mode = -1;                              // 0 solo, 1 coop, 2 race; -1 any
	int tab = -1;                               // the game's tab number; -1 any
};

// From the page's parameters (mode=solo|coop|race, tab=N; the first value
// of each; empty: any); false with `error` for a value that is none. With
// neither parameter, levels and episodes default to solo's SI tab (a light
// first page), stories to every one.
bool parseCampaignQuery(const std::map<std::string, std::string>& params, scores::Board board, CampaignQuery& q,
	std::string& error);

struct CampaignZeroth {
	uint64_t runId = 0;                 // its id (an unfolded level run's made one)
	int score = 0;                      // ngine's, in 60ths
	uint32_t playerId = 0;
	std::optional<std::string> player;  // the name (none while unknown)
	std::optional<unsigned> deaths;     // stories: its deaths (none until simulated with them)
};

struct CampaignBoard {
	uint32_t id = 0;
	int mode = 0, tab = 0;
	std::string code, name;             // name: levels only
	uint64_t scores = 0;                // the board's scores column
	std::optional<uint32_t> gold;       // the board's gold column (none: unknown)
	std::optional<CampaignZeroth> zeroth;
	// Episodes and stories: how close the 0th comes to its levels' 0ths
	// (cleanliness(); none without a 0th, or a level without one).
	std::optional<int> cleanliness;
};

// An episode's or story's cleanliness, inne's: its levels' 0ths summed,
// less the 90 s each level after the first starts with (4 * 90 s for an
// episode, 24 * 90 s for a story), minus the board's 0th; in 60ths. 0: as
// good as the levels' best; more: that much lost.
int cleanliness(scores::Board board, int levelSum, int zeroth);
// The levels of an episode (5) or story (25): ids from id * that.
int levelsPer(scores::Board board);

// The (mode, tab) pairs the type's boards have, in order.
std::vector<std::pair<int, int>> campaignTabs(db::Connection& c, scores::Board board);

// The boards `q` selects, by id.
std::vector<CampaignBoard> readCampaign(db::Connection& c, const CampaignQuery& q);

} // namespace web
