#include "campaign.h"

#include "db/connection.h"

namespace web {

namespace {

uint64_t number(const std::optional<std::string>& v) { return v ? std::stoull(*v) : 0; }

} // namespace

int levelsPer(scores::Board board) { return board == scores::Board::Story ? 25 : 5; }

int cleanliness(scores::Board board, int levelSum, int zeroth)
{
	return levelSum - (levelsPer(board) - 1) * 90 * 60 - zeroth;
}

bool parseCampaignQuery(const std::map<std::string, std::string>& params, scores::Board board, CampaignQuery& q,
	std::string& error)
{
	q = CampaignQuery();
	q.board = board;
	error.clear();
	if (params.count("mode") == 0 && params.count("tab") == 0 && board != scores::Board::Story) {
		q.mode = 0;
		q.tab = 0;
		return true;
	}
	const auto mode = params.find("mode");
	if (mode != params.end() && !mode->second.empty()) {
		const char* const names[3] = {"solo", "coop", "race"};
		for (int m = 0; m < 3; m++) {
			if (mode->second == names[m]) {
				q.mode = m;
			}
		}
		if (q.mode < 0) {
			error = "A mode is solo, coop or race.";
			return false;
		}
	}
	const auto tab = params.find("tab");
	if (tab != params.end() && !tab->second.empty()) {
		if (tab->second.size() != 1 || tab->second[0] < '0' || tab->second[0] > '6') {
			error = "A tab is a number from 0 to 6.";
			return false;
		}
		q.tab = tab->second[0] - '0';
	}
	return true;
}

std::vector<std::pair<int, int>> campaignTabs(db::Connection& c, scores::Board board)
{
	std::vector<std::pair<int, int>> out;
	for (const db::Row& r : c.query(std::string("SELECT DISTINCT mode, tab FROM ") + scores::boardInfo(board).boards +
			 " ORDER BY mode, tab")) {
		out.push_back({static_cast<int>(number(r[0])), static_cast<int>(number(r[1]))});
	}
	return out;
}

std::vector<CampaignBoard> readCampaign(db::Connection& c, const CampaignQuery& q)
{
	const scores::BoardInfo& b = scores::boardInfo(q.board);
	std::string where;
	if (q.mode >= 0) {
		where = "b.mode = " + std::to_string(q.mode);
	}
	if (q.tab >= 0) {
		where += (where.empty() ? "" : " AND ") + std::string("b.tab = ") + std::to_string(q.tab);
	}
	// Each board's 0th: board_rank (board, rank) finds it, the run by its
	// primary key (the ranking's own order: rank 0 is the first of a tie).
	const bool level = q.board == scores::Board::Level;
	const std::string sql = std::string("SELECT b.id, b.mode, b.tab, b.code, ") + (level ? "b.name" : "''") +
		", b.scores, b.gold, s.id, s.score, s.player_id, p.name, " + (q.board == scores::Board::Story ? "s.deaths" : "NULL") + " FROM " + b.boards + " b LEFT JOIN " + b.scores +
		" s ON s." + b.column + " = b.id AND s.`rank` = 0 LEFT JOIN players p ON p.id = s.player_id" +
		(where.empty() ? "" : " WHERE " + where) + " ORDER BY b.id";
	std::vector<CampaignBoard> out;
	for (const db::Row& r : c.query(sql)) {
		CampaignBoard board;
		board.id = static_cast<uint32_t>(number(r[0]));
		board.mode = static_cast<int>(number(r[1]));
		board.tab = static_cast<int>(number(r[2]));
		board.code = r[3].value_or("");
		board.name = r[4].value_or("");
		board.scores = number(r[5]);
		if (r[6]) {
			board.gold = static_cast<uint32_t>(number(r[6]));
		}
		if (r[7] && r[8]) {
			CampaignZeroth z;
			z.runId = number(r[7]);
			z.score = std::stoi(*r[8]);
			z.playerId = static_cast<uint32_t>(number(r[9]));
			z.player = r[10];
			if (r[11]) {
				z.deaths = static_cast<unsigned>(number(r[11]));
			}
			board.zeroth = z;
		}
		out.push_back(std::move(board));
	}
	// Episodes and stories: the level 0ths by id / 5 (or 25), off
	// ranking_rank (rank, level_id, ..., score) for the boards listed.
	if (!level && !out.empty()) {
		const int per = levelsPer(q.board);
		const uint64_t lo = uint64_t(out.front().id) * per, hi = uint64_t(out.back().id) * per + per - 1;
		std::map<uint32_t, std::pair<int64_t, int>> sums; // by board: the sum, the levels
		for (const db::Row& r : c.query("SELECT level_id DIV " + std::to_string(per) + ", SUM(score), COUNT(score) FROM "
				 "level_scores WHERE `rank` = 0 AND level_id BETWEEN " + std::to_string(lo) + " AND " + std::to_string(hi) +
				 " GROUP BY 1")) {
			sums[static_cast<uint32_t>(number(r[0]))] = {std::stoll(r[1].value_or("0")), static_cast<int>(number(r[2]))};
		}
		for (CampaignBoard& board : out) {
			const auto it = sums.find(board.id);
			if (board.zeroth && it != sums.end() && it->second.second == per) {
				board.cleanliness = cleanliness(q.board, static_cast<int>(it->second.first), board.zeroth->score);
			}
		}
	}
	return out;
}

} // namespace web
