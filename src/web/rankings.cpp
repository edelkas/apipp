#include "rankings.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>

#include "app/network_report.h"
#include "db/connection.h"
#include "web/search.h"

namespace web {

namespace {

const char* const kKindNames[5] = {"count", "gold", "points", "average_rank", "score"};
const char* const kModeKeys[4] = {"solo", "coop", "race", "hardcore"};
const int64_t kMostRank = 999999999;

uint64_t number(const std::optional<std::string>& v) { return v ? std::stoull(*v) : 0; }

bool digits(const std::string& s)
{
	return !s.empty() && s.size() <= 9 && s.find_first_not_of("0123456789") == std::string::npos;
}

// A parameter's last value ("" for none), and whether it was there.
std::string last(const std::multimap<std::string, std::string>& params, const char* key, bool* there = nullptr)
{
	auto range = params.equal_range(key);
	if (there != nullptr) {
		*there = range.first != range.second;
	}
	std::string v;
	for (auto it = range.first; it != range.second; ++it) {
		v = it->second;
	}
	return v;
}

bool usesTies(RankingKind k) { return k == RankingKind::Count || k == RankingKind::Points || k == RankingKind::AverageRank; }

// The boards of one type a query selects: a condition on the scores'
// board column ("" all of them), their count and gold.
struct Selection {
	bool any = false;
	std::string condition;
	uint64_t boards = 0, gold = 0, withoutGold = 0;
};

// A group of boards (a mode and tab of the campaign's; a mode of the
// userlevels') and whether the query takes it.
bool takes(const RankingQuery& q, scores::Board type, int mode, int tab)
{
	if (!q.types.empty() && q.types.count(type) == 0) {
		return false;
	}
	const bool story = type == scores::Board::Story;
	if (!q.modes.empty() && q.modes.count(story ? kModeHardcore : mode) == 0) {
		return false;
	}
	if (!q.tabs.empty()) {
		// (Userlevels have no tab; a story's tab is its solo tab's.)
		return type != scores::Board::Userlevel && q.tabs.count({mode, tab}) > 0;
	}
	return true;
}

Selection select(db::Connection& c, const RankingQuery& q, scores::Board type)
{
	Selection s;
	const scores::BoardInfo& b = scores::boardInfo(type);
	const std::string column = std::string("s.") + b.column;
	const bool userlevel = type == scores::Board::Userlevel;
	// Each group of the campaign's (mode, tab) is a run of ids with no other
	// boards between (checked: its count spans its range): a range each.
	// The userlevels' modes are not: a subquery when not all are taken.
	const std::vector<db::Row> groups = c.query(std::string("SELECT mode, ") + (userlevel ? "0" : "tab") +
		", MIN(id), MAX(id), COUNT(*), COALESCE(SUM(gold), 0), COUNT(*) - COUNT(gold) FROM " + b.boards + " GROUP BY mode" +
		(userlevel ? "" : ", tab") + " ORDER BY MIN(id)");
	std::string ranges, pairs;
	bool contiguous = true;
	size_t taken = 0;
	for (const db::Row& r : groups) {
		const int mode = static_cast<int>(number(r[0])), tab = static_cast<int>(number(r[1]));
		if (!takes(q, type, mode, tab)) {
			continue;
		}
		taken++;
		const uint64_t lo = number(r[2]), hi = number(r[3]), n = number(r[4]);
		s.boards += n;
		s.gold += number(r[5]);
		s.withoutGold += number(r[6]);
		contiguous = contiguous && hi - lo + 1 == n;
		ranges += std::string(ranges.empty() ? "" : " OR ") + column + " BETWEEN " + std::to_string(lo) + " AND " +
			std::to_string(hi);
		pairs += std::string(pairs.empty() ? "" : ",") + (userlevel ? std::to_string(mode)
			: "(" + std::to_string(mode) + "," + std::to_string(tab) + ")");
	}
	s.any = taken > 0;
	if (!s.any || taken == groups.size()) {
		return s;
	}
	if (contiguous && !userlevel) {
		s.condition = "(" + ranges + ")";
	} else {
		s.condition = column + " IN (SELECT id FROM " + b.boards + " WHERE " + (userlevel ? "mode IN (" + pairs + ")"
			: "(mode, tab) IN (" + pairs + ")") + ")";
	}
	return s;
}

// inne's minimum for the average rank (the community's): per type, the
// boards selected up to 100 levels, 50 episodes, 10 stories (100
// userlevels), summed, at most 100.
uint64_t defaultMinRuns(const std::vector<std::pair<scores::Board, uint64_t>>& boards)
{
	uint64_t total = 0;
	for (const auto& [type, n] : boards) {
		const uint64_t most = type == scores::Board::Episode ? 50 : type == scores::Board::Story ? 10 : 100;
		total += std::min(n, most);
	}
	return std::min<uint64_t>(total, 100);
}

std::string thousandsSigned(int64_t v)
{
	return (v < 0 ? "-" : "") + app::thousandsOf(static_cast<uint64_t>(v < 0 ? -v : v));
}

} // namespace

const char* rankingKindName(RankingKind kind) { return kKindNames[static_cast<int>(kind)]; }

std::string tabKey(int mode, int tab)
{
	for (const Tab& t : tabs()) {
		if (t.mode == mode && t.tab == tab) {
			const std::string p = t.prefixes;
			return p.substr(0, p.find(' '));
		}
	}
	return "";
}

bool parseRankingQuery(const std::multimap<std::string, std::string>& params, RankingQuery& q, std::string& error)
{
	q = RankingQuery();
	error.clear();
	static const char* const keys[] = {"ranking", "rank_min", "rank_max", "ties", "mode", "type", "tab", "min_runs"};
	bool asked = false;
	for (const char* k : keys) {
		asked = asked || params.count(k) > 0;
	}
	if (!asked) {
		return true; // (the defaults)
	}
	q.modes.clear();
	q.types.clear();
	const std::string kind = last(params, "ranking");
	bool known = kind.empty();
	for (int i = 0; i < 5; i++) {
		if (kind == kKindNames[i]) {
			q.kind = static_cast<RankingKind>(i);
			known = true;
		}
	}
	if (!known) {
		error = "Rank by count, gold, points, average rank or total score.";
		return false;
	}
	auto bound = [&](const char* key, int64_t& v) {
		const std::string s = last(params, key);
		v = -1;
		if (s.empty()) {
			return true;
		}
		if (!digits(s)) {
			error = "A rank is a whole number from 0 to 999,999,999.";
			return false;
		}
		v = std::stoll(s);
		return true;
	};
	if (!bound("rank_min", q.rankMin) || !bound("rank_max", q.rankMax)) {
		return false;
	}
	if (q.rankMin >= 0 && q.rankMax >= 0 && q.rankMin > q.rankMax) {
		error = "The ranks go from the lower to the higher.";
		return false;
	}
	q.ties = last(params, "ties") == "1";
	auto range = params.equal_range("mode");
	for (auto it = range.first; it != range.second; ++it) {
		int mode = -1;
		for (int i = 0; i < 4; i++) {
			if (it->second == kModeKeys[i]) {
				mode = i;
			}
		}
		if (mode < 0) {
			error = "A mode is solo, coop, race or hardcore.";
			return false;
		}
		q.modes.insert(mode);
	}
	range = params.equal_range("type");
	for (auto it = range.first; it != range.second; ++it) {
		scores::Board b;
		if (!scores::parseBoard(it->second, b)) {
			error = "A type is level, episode, story or userlevel.";
			return false;
		}
		q.types.insert(b);
	}
	range = params.equal_range("tab");
	for (auto it = range.first; it != range.second; ++it) {
		bool found = false;
		for (const Tab& t : tabs()) {
			if (tabKey(t.mode, t.tab) == it->second) {
				q.tabs.insert({t.mode, t.tab});
				found = true;
			}
		}
		if (!found) {
			error = "There is no tab " + it->second + ".";
			return false;
		}
	}
	const std::string least = last(params, "min_runs");
	if (!least.empty() && !digits(least)) {
		error = "The runs a player needs is a whole number.";
		return false;
	}
	q.minRuns = least.empty() ? -1 : std::stoll(least);
	// What does not apply to the kind is left out.
	if (q.kind != RankingKind::Count) {
		q.rankMin = q.rankMax = -1;
	}
	if (!usesTies(q.kind)) {
		q.ties = false;
	}
	if (q.kind != RankingKind::AverageRank) {
		q.minRuns = -1;
	}
	return true;
}

std::string rankingQueryString(const RankingQuery& q)
{
	std::string s = std::string("ranking=") + rankingKindName(q.kind);
	if (q.kind == RankingKind::Count) {
		s += "&rank_min=" + (q.rankMin >= 0 ? std::to_string(q.rankMin) : std::string()) + "&rank_max=" +
			(q.rankMax >= 0 ? std::to_string(q.rankMax) : std::string());
	}
	if (q.ties && usesTies(q.kind)) {
		s += "&ties=1";
	}
	if (q.kind == RankingKind::AverageRank && q.minRuns >= 0) {
		s += "&min_runs=" + std::to_string(q.minRuns);
	}
	for (int m : q.modes) {
		s += std::string("&mode=") + kModeKeys[m];
	}
	for (scores::Board b : q.types) {
		s += std::string("&type=") + scores::boardInfo(b).name;
	}
	for (const auto& [mode, tab] : q.tabs) {
		s += "&tab=";
		for (char ch : tabKey(mode, tab)) {
			// (Percent-encoded: ? and ! start some tabs' codes.)
			s += ch == '?' ? std::string("%3F") : ch == '!' ? std::string("%21") : std::string(1, ch);
		}
	}
	return s;
}

bool sameValue(const RankedPlayer& a, const RankedPlayer& b, RankingKind kind)
{
	switch (kind) {
	case RankingKind::Count: return a.runs == b.runs;
	case RankingKind::AverageRank:
		// sum / runs compared exactly (sums of ranks stay far below 2^63 / runs).
		return static_cast<uint64_t>(a.sum) * b.runs == static_cast<uint64_t>(b.sum) * a.runs;
	default: return a.sum == b.sum;
	}
}

void rankPlayers(std::vector<RankedPlayer>& players, RankingKind kind, uint64_t minRuns, std::vector<uint32_t>& tied)
{
	if (kind == RankingKind::AverageRank) {
		players.erase(std::remove_if(players.begin(), players.end(), [minRuns](const RankedPlayer& p) {
			return p.runs == 0 || p.runs < minRuns;
		}), players.end());
	}
	std::sort(players.begin(), players.end(), [kind](const RankedPlayer& a, const RankedPlayer& b) {
		if (!sameValue(a, b, kind)) {
			switch (kind) {
			case RankingKind::Count: return a.runs > b.runs;
			case RankingKind::AverageRank:
				return static_cast<uint64_t>(a.sum) * b.runs < static_cast<uint64_t>(b.sum) * a.runs; // (lower first)
			default: return a.sum > b.sum;
			}
		}
		return a.player < b.player;
	});
	tied.assign(players.size(), 0);
	for (size_t i = 1; i < players.size(); i++) {
		tied[i] = sameValue(players[i], players[i - 1], kind) ? tied[i - 1] : static_cast<uint32_t>(i);
	}
}

std::string rankingValueText(const RankedPlayer& p, RankingKind kind)
{
	char text[64];
	switch (kind) {
	case RankingKind::Count: return app::thousandsOf(p.runs);
	case RankingKind::AverageRank:
		std::snprintf(text, sizeof text, "%.2f", p.runs == 0 ? 0.0 : static_cast<double>(p.sum) / static_cast<double>(p.runs));
		return text;
	case RankingKind::Score: {
		// 60ths as seconds, three decimals (as N++ shows times), thousands marked.
		std::snprintf(text, sizeof text, "%.3f", static_cast<double>(p.sum) / 60.0);
		std::string s = text;
		const size_t point = s.find('.');
		const size_t start = s[0] == '-' ? 1 : 0;
		for (size_t at = point; at > start + 3; at -= 3) {
			s.insert(at - 3, ",");
		}
		return s;
	}
	default: return thousandsSigned(p.sum);
	}
}

Ranking computeRanking(db::Connection& c, const RankingQuery& q)
{
	const auto started = std::chrono::steady_clock::now();
	Ranking out;
	out.query = q;
	const bool tiedRank = q.ties && usesTies(q.kind);
	const std::string rank = tiedRank ? "s.tied_rank" : "s.`rank`";
	std::string range;
	switch (q.kind) {
	case RankingKind::Count:
		range = q.rankMax >= 0 ? rank + " BETWEEN " + std::to_string(std::max<int64_t>(q.rankMin, 0)) + " AND " +
			std::to_string(q.rankMax) : rank + " >= " + std::to_string(std::max<int64_t>(q.rankMin, 0));
		break;
	case RankingKind::Points: range = rank + " BETWEEN 0 AND 19"; break; // (points only below 20th)
	default: range = rank + " >= 0"; // (ranked: rank is NULL otherwise)
	}
	const char* value = q.kind == RankingKind::Gold ? "s.gold_count" : q.kind == RankingKind::Score ? "s.score" : nullptr;
	const std::string points = "20 - " + rank;
	std::unordered_map<uint32_t, RankedPlayer> sums;
	std::vector<std::pair<scores::Board, uint64_t>> selected;
	for (scores::Board type : {scores::Board::Level, scores::Board::Episode, scores::Board::Story, scores::Board::Userlevel}) {
		const Selection s = select(c, q, type);
		if (!s.any) {
			continue;
		}
		selected.push_back({type, s.boards});
		out.boards += s.boards;
		out.gold += s.gold;
		out.boardsWithoutGold += s.withoutGold;
		const scores::BoardInfo& b = scores::boardInfo(type);
		const std::string where = range + (s.condition.empty() ? "" : " AND " + s.condition);
		const std::string what = q.kind == RankingKind::Count ? "" : ", " + (value != nullptr ? std::string(value)
			: q.kind == RankingKind::Points ? points : rank);
		c.each(std::string("SELECT s.player_id") + what + " FROM " + b.scores + " s WHERE " + where,
			[&sums, &what](const char* const* v) {
				const uint32_t player = static_cast<uint32_t>(std::strtoul(v[0], nullptr, 10));
				RankedPlayer& p = sums[player];
				p.player = player;
				p.runs++;
				if (!what.empty() && v[1] != nullptr) {
					p.sum += std::strtoll(v[1], nullptr, 10);
				}
			});
		if (q.kind == RankingKind::Score) {
			out.communityTotal += std::strtoll(c.scalar(std::string("SELECT COALESCE(SUM(s.score), 0) FROM ") + b.scores +
				" s WHERE s.`rank` = 0" + (s.condition.empty() ? "" : " AND " + s.condition)).c_str(), nullptr, 10);
		}
	}
	out.minRuns = q.kind != RankingKind::AverageRank ? 0 : q.minRuns >= 0 ? static_cast<uint64_t>(q.minRuns)
		: defaultMinRuns(selected);
	out.players.reserve(sums.size());
	for (const auto& [player, p] : sums) {
		out.players.push_back(p);
	}
	rankPlayers(out.players, q.kind, out.minRuns, out.tied);
	out.computedAt = static_cast<int64_t>(std::time(nullptr));
	out.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
	return out;
}

std::shared_ptr<const Ranking> RankingCache::find(const std::string& key, double seconds, int64_t now)
{
	std::lock_guard<std::mutex> hold(lock_);
	auto it = rankings_.find(key);
	if (it == rankings_.end()) {
		return nullptr;
	}
	if (static_cast<double>(now - it->second->computedAt) >= seconds) {
		rankings_.erase(it);
		return nullptr;
	}
	return it->second;
}

void RankingCache::keep(const std::string& key, std::shared_ptr<const Ranking> r)
{
	std::lock_guard<std::mutex> hold(lock_);
	rankings_[key] = std::move(r);
	while (rankings_.size() > kCached) {
		auto oldest = std::min_element(rankings_.begin(), rankings_.end(), [](const auto& a, const auto& b) {
			return a.second->computedAt < b.second->computedAt;
		});
		rankings_.erase(oldest);
	}
}

void RankingCache::clear()
{
	std::lock_guard<std::mutex> hold(lock_);
	rankings_.clear();
}

} // namespace web
