#include "spreads.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <optional>
#include <unordered_map>

#include "db/connection.h"
#include "web/rankings.h"

namespace web {

namespace {

const char* const kModeKeys[3] = {"solo", "coop", "race"};

uint64_t number(const std::optional<std::string>& v) { return v ? std::stoull(*v) : 0; }

std::string last(const std::multimap<std::string, std::string>& params, const char* key)
{
	std::string v;
	auto range = params.equal_range(key);
	for (auto it = range.first; it != range.second; ++it) {
		v = it->second;
	}
	return v;
}

bool digits(const std::string& s)
{
	return !s.empty() && s.size() <= 9 && s.find_first_not_of("0123456789") == std::string::npos;
}

} // namespace

bool parseSpreadQuery(const std::multimap<std::string, std::string>& params, SpreadQuery& q, std::string& error)
{
	q = SpreadQuery();
	error.clear();
	static const char* const keys[] = {"type", "mode", "tab", "rank_min", "rank_max", "ties", "order"};
	bool asked = false;
	for (const char* k : keys) {
		asked = asked || params.count(k) > 0;
	}
	if (!asked) {
		return true; // (the defaults)
	}
	const std::string type = last(params, "type");
	if (type == "episode") {
		q.board = scores::Board::Episode;
	} else if (type == "story") {
		q.board = scores::Board::Story;
	} else if (!type.empty() && type != "level") {
		error = "The spreads are of levels, episodes or stories.";
		return false;
	}
	const std::string mode = last(params, "mode");
	q.mode = -1;
	for (int m = 0; m < 3; m++) {
		if (mode == kModeKeys[m]) {
			q.mode = m;
		}
	}
	if (!mode.empty() && q.mode < 0) {
		error = "A mode is solo, coop or race.";
		return false;
	}
	const std::string tab = last(params, "tab");
	if (!tab.empty()) {
		if (tab.size() != 1 || tab[0] < '0' || tab[0] > '6') {
			error = "A tab is a number from 0 to 6.";
			return false;
		}
		q.tab = tab[0] - '0';
	}
	const std::string lo = last(params, "rank_min"), hi = last(params, "rank_max");
	if ((!lo.empty() && !digits(lo)) || (!hi.empty() && !digits(hi))) {
		error = "A rank is a whole number from 0 to 999,999,999.";
		return false;
	}
	q.rankMin = lo.empty() ? 0 : std::stoll(lo);
	q.rankMax = hi.empty() ? q.rankMin + 1 : std::stoll(hi);
	if (q.rankMin >= q.rankMax) {
		error = "The spread goes from a rank to a lower one: the first below the second (0th to 1st, say).";
		return false;
	}
	q.ties = last(params, "ties") == "1";
	const std::string order = last(params, "order");
	if (!order.empty() && order != "largest" && order != "smallest") {
		error = "The order is largest or smallest.";
		return false;
	}
	q.smallest = order == "smallest";
	return true;
}

std::string spreadQueryString(const SpreadQuery& q)
{
	return std::string("type=") + scores::boardInfo(q.board).name + "&mode=" + (q.mode >= 0 ? kModeKeys[q.mode] : "") +
		"&tab=" + (q.tab >= 0 ? std::to_string(q.tab) : std::string()) + "&rank_min=" + std::to_string(q.rankMin) +
		"&rank_max=" + std::to_string(q.rankMax) + (q.ties ? "&ties=1" : "") + "&order=" +
		(q.smallest ? "smallest" : "largest");
}

void sortSpreads(std::vector<Spread>& spreads, bool smallest)
{
	std::sort(spreads.begin(), spreads.end(), [smallest](const Spread& a, const Spread& b) {
		if (a.spread() != b.spread()) {
			return smallest ? a.spread() < b.spread() : a.spread() > b.spread();
		}
		return a.board < b.board;
	});
}

SpreadList computeSpreads(db::Connection& c, const SpreadQuery& q)
{
	const auto started = std::chrono::steady_clock::now();
	SpreadList out;
	out.query = q;
	const scores::BoardInfo& b = scores::boardInfo(q.board);
	const bool story = q.board == scores::Board::Story;
	// The boards, as the rankings select them (a story's mode is
	// hardcore there: solo here).
	RankingQuery rq;
	rq.types = {q.board};
	rq.modes.clear();
	if (q.mode >= 0) {
		rq.modes = {story && q.mode == 0 ? kModeHardcore : q.mode};
	}
	if (q.tab >= 0) {
		for (int m = 0; m < 3; m++) {
			if (q.mode < 0 || q.mode == m) {
				rq.tabs.insert({m, q.tab});
			}
		}
	}
	const BoardSelection s = selectBoards(c, rq, q.board);
	out.computedAt = static_cast<int64_t>(std::time(nullptr));
	if (!s.any) {
		return out;
	}
	out.boards = s.boards;
	// The runs in the range, a board at a time as they come.
	const std::string rank = q.ties ? "s.tied_rank" : "s.`rank`";
	std::unordered_map<uint32_t, Spread> spreads;
	c.each(std::string("SELECT s.") + b.column + ", " + rank + ", s.score FROM " + b.scores + " s WHERE " + rank +
		" BETWEEN " + std::to_string(q.rankMin) + " AND " + std::to_string(q.rankMax) + " AND s.score IS NOT NULL" +
		(s.condition.empty() ? "" : " AND " + s.condition), [&spreads](const char* const* v) {
			const uint32_t board = static_cast<uint32_t>(std::strtoul(v[0], nullptr, 10));
			const uint32_t r = static_cast<uint32_t>(std::strtoul(v[1], nullptr, 10));
			const int score = static_cast<int>(std::strtol(v[2], nullptr, 10));
			auto [it, added] = spreads.try_emplace(board);
			Spread& sp = it->second;
			if (added) {
				sp.board = board;
				sp.high = sp.low = score;
				sp.highRank = sp.lowRank = r;
			}
			sp.runs++;
			// (Scores fall as ranks rise; ties share a tied rank.)
			if (score > sp.high || (score == sp.high && r < sp.highRank)) {
				sp.high = score;
				sp.highRank = r;
			}
			if (score < sp.low || (score == sp.low && r > sp.lowRank)) {
				sp.low = score;
				sp.lowRank = r;
			}
		});
	// The boards' fields (all the type's: at most a few thousand rows; those
	// with a spread kept).
	for (const db::Row& r : c.query(std::string("SELECT id, mode, tab, code, ") +
			 (q.board == scores::Board::Level ? "name" : "''") + " FROM " + b.boards)) {
		auto it = spreads.find(static_cast<uint32_t>(number(r[0])));
		if (it == spreads.end() || it->second.runs < 2) {
			continue;
		}
		Spread sp = it->second;
		sp.mode = static_cast<int>(number(r[1]));
		sp.tab = static_cast<int>(number(r[2]));
		sp.code = r[3].value_or("");
		sp.name = r[4].value_or("");
		out.spreads.push_back(std::move(sp));
	}
	sortSpreads(out.spreads, q.smallest);
	out.computedAt = static_cast<int64_t>(std::time(nullptr));
	out.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
	return out;
}

} // namespace web
