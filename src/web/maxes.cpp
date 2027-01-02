#include "maxes.h"

#include <algorithm>
#include <chrono>
#include <ctime>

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

} // namespace

bool parseMaxQuery(const std::multimap<std::string, std::string>& params, MaxQuery& q, std::string& error)
{
	q = MaxQuery();
	error.clear();
	static const char* const keys[] = {"type", "mode", "tab", "player"};
	bool asked = false;
	for (const char* k : keys) {
		asked = asked || params.count(k) > 0;
	}
	if (!asked) {
		return true; // (the defaults)
	}
	const std::string type = last(params, "type");
	bool known = type.empty();
	for (scores::Board b : {scores::Board::Level, scores::Board::Episode, scores::Board::Story, scores::Board::Userlevel}) {
		if (type == scores::boardInfo(b).name) {
			q.board = b;
			known = true;
		}
	}
	if (!known) {
		error = "The maxes are of levels, episodes, stories or userlevels.";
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
	if (!tab.empty() && q.board != scores::Board::Userlevel) {
		if (tab.size() != 1 || tab[0] < '0' || tab[0] > '6') {
			error = "A tab is a number from 0 to 6.";
			return false;
		}
		q.tab = tab[0] - '0';
	}
	const std::string player = last(params, "player");
	if (!player.empty()) {
		const bool minus = player[0] == '-';
		const std::string digits = minus ? player.substr(1) : player;
		if (digits.empty() || digits.size() > 10 || digits.find_first_not_of("0123456789") != std::string::npos) {
			error = "A player is their ID, a whole number.";
			return false;
		}
		const int64_t v = std::stoll(digits) * (minus ? -1 : 1);
		if (v < -2147483648LL || v > 4294967295LL) {
			error = "A player is their ID, a whole number.";
			return false;
		}
		q.player = static_cast<uint32_t>(v < 0 ? v + 4294967296LL : v);
	}
	return true;
}

std::string maxQueryString(const MaxQuery& q)
{
	return std::string("type=") + scores::boardInfo(q.board).name + "&mode=" + (q.mode >= 0 ? kModeKeys[q.mode] : "") +
		"&tab=" + (q.tab >= 0 ? std::to_string(q.tab) : std::string()) + "&player=" +
		(q.player ? std::to_string(static_cast<int32_t>(*q.player)) : std::string());
}

std::string maxQueryKey(const MaxQuery& q) { return maxQueryString(q) + "&min_ties=" + std::to_string(q.minTies); }

void sortMaxes(std::vector<Max>& maxes)
{
	std::sort(maxes.begin(), maxes.end(), [](const Max& a, const Max& b) {
		return a.ties != b.ties ? a.ties > b.ties : a.board < b.board;
	});
}

MaxList computeMaxes(db::Connection& c, const MaxQuery& q)
{
	const auto started = std::chrono::steady_clock::now();
	MaxList out;
	out.query = q;
	out.computedAt = static_cast<int64_t>(std::time(nullptr));
	const scores::BoardInfo& b = scores::boardInfo(q.board);
	const bool userlevel = q.board == scores::Board::Userlevel;
	if (q.player) {
		const std::vector<db::Row> p = c.query("SELECT name FROM players WHERE id = " + std::to_string(*q.player));
		out.playerKnown = !p.empty();
		if (out.playerKnown) {
			out.player = p[0][0];
		}
	}
	// The boards, as the rankings select them (a story's mode is hardcore
	// there: solo here; the userlevels' by mode only).
	RankingQuery rq;
	rq.types = {q.board};
	rq.modes.clear();
	if (q.mode >= 0) {
		rq.modes = {q.board == scores::Board::Story && q.mode == 0 ? kModeHardcore : q.mode};
	}
	if (q.tab >= 0 && !userlevel) {
		for (int m = 0; m < 3; m++) {
			if (q.mode < 0 || q.mode == m) {
				rq.tabs.insert({m, q.tab});
			}
		}
	}
	const BoardSelection s = selectBoards(c, rq, q.board);
	if (!s.any) {
		return out;
	}
	out.boards = s.boards;
	// The runs tied for 0th, by board: a range of ranking_tied_score
	// (tied_rank, board, player_id, score), the index alone.
	const std::string column = std::string("s.") + b.column;
	const std::string player = q.player ? std::to_string(*q.player) : std::string();
	std::vector<Max> maxes;
	for (const db::Row& r : c.query("SELECT " + column + ", COUNT(*), MAX(s.score) FROM " + b.scores +
			 " s WHERE s.tied_rank = 0" + (s.condition.empty() ? "" : " AND " + s.condition) + " GROUP BY " + column +
			 " HAVING COUNT(*) >= " + std::to_string(std::max(q.minTies, 2)) + (player.empty() ? "" : " AND SUM(s.player_id = " + player + ") = 0"))) {
		Max m;
		m.board = static_cast<uint32_t>(number(r[0]));
		m.ties = static_cast<uint32_t>(number(r[1]));
		m.score = static_cast<int>(std::stol(r[2].value_or("0")));
		maxes.push_back(m);
	}
	// Their fields, a thousand boards a query.
	std::map<uint32_t, Max*> byId;
	for (Max& m : maxes) {
		byId[m.board] = &m;
	}
	auto it = byId.begin();
	while (it != byId.end()) {
		std::string ids;
		for (int n = 0; n < 1000 && it != byId.end(); n++, ++it) {
			ids += (ids.empty() ? "" : ",") + std::to_string(it->first);
		}
		for (const db::Row& r : c.query(std::string("SELECT id, mode, ") + (userlevel ? "0, ''" : "tab, code") + ", " +
				 (userlevel || q.board == scores::Board::Level ? "name" : "''") + " FROM " + b.boards + " WHERE id IN (" + ids + ")")) {
			Max& m = *byId[static_cast<uint32_t>(number(r[0]))];
			m.mode = static_cast<int>(number(r[1]));
			m.tab = static_cast<int>(number(r[2]));
			m.code = r[3].value_or("");
			m.name = r[4].value_or("");
		}
	}
	sortMaxes(maxes);
	out.maxes = std::move(maxes);
	out.computedAt = static_cast<int64_t>(std::time(nullptr));
	out.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
	return out;
}

} // namespace web
