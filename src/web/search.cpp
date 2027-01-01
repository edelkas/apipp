#include "search.h"

#include <cctype>
#include <cstdlib>

#include "db/connection.h"

namespace web {

namespace {

const size_t kMaxText = 64; // bytes

std::string param(const std::map<std::string, std::string>& params, const char* key)
{
	auto it = params.find(key);
	return it == params.end() ? std::string() : it->second;
}

std::string trimmed(const std::string& s)
{
	size_t a = 0, b = s.size();
	while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) {
		a++;
	}
	while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) {
		b--;
	}
	return s.substr(a, b - a);
}

bool digitsOnly(const std::string& s)
{
	if (s.empty() || s.size() > 10) {
		return false;
	}
	for (char ch : s) {
		if (ch < '0' || ch > '9') {
			return false;
		}
	}
	return true;
}

int daysIn(int year, int month)
{
	static const int kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
	const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
	return month == 2 && leap ? 29 : kDays[month - 1];
}

// YYYY-MM-DD, a real day (years 2000 to 2099).
bool validDate(const std::string& s)
{
	if (s.size() != 10 || s[4] != '-' || s[7] != '-') {
		return false;
	}
	for (size_t i : {0, 1, 2, 3, 5, 6, 8, 9}) {
		if (s[i] < '0' || s[i] > '9') {
			return false;
		}
	}
	const int y = std::atoi(s.substr(0, 4).c_str()), m = std::atoi(s.substr(5, 2).c_str()),
			  d = std::atoi(s.substr(8, 2).c_str());
	return y >= 2000 && y <= 2099 && m >= 1 && m <= 12 && d >= 1 && d <= daysIn(y, m);
}

uint64_t number(const std::optional<std::string>& v) { return v ? std::stoull(*v) : 0; }

} // namespace

const char* kindName(SearchKind kind)
{
	switch (kind) {
	case SearchKind::Userlevels: return "userlevels";
	case SearchKind::Players: return "players";
	default: return "levels";
	}
}

const char* modeName(int mode)
{
	switch (mode) {
	case 0: return "solo";
	case 1: return "coop";
	case 2: return "race";
	default: return "";
	}
}

const std::vector<Tab>& tabs()
{
	// The levels fixture's campaign (docs/database.md: levels.tab), checked
	// against the database: SUBSTRING_INDEX(code, '-', 1) by mode and tab.
	static const std::vector<Tab> list = {
		{0, 0, "SI"}, {0, 1, "S"}, {0, 2, "SL"}, {0, 3, "?"}, {0, 4, "SU"}, {0, 5, "!"}, {0, 6, "?! / !?"},
		{1, 0, "CI"}, {1, 1, "C"}, {1, 2, "CL"}, {1, 6, "CT"},
		{2, 0, "RI"}, {2, 1, "R"}, {2, 2, "RL"}, {2, 6, "RT"},
	};
	return list;
}

std::string tabLabel(int mode, int tab)
{
	std::string label;
	for (const Tab& t : tabs()) {
		if (t.tab == tab && (mode < 0 || t.mode == mode)) {
			label += (label.empty() ? "" : " / ") + std::string(t.prefixes);
		}
	}
	return label;
}

bool parseSearch(const std::map<std::string, std::string>& params, SearchQuery& q, std::string& error)
{
	error.clear();
	const std::string in = param(params, "in");
	if (in == "userlevels") {
		q.kind = SearchKind::Userlevels;
	} else if (in == "players") {
		q.kind = SearchKind::Players;
	} else if (in.empty() || in == "levels") {
		q.kind = SearchKind::Levels;
	} else {
		error = "Search levels, userlevels or players.";
	}
	q.text = trimmed(param(params, "q"));
	if (q.text.size() > kMaxText) {
		error = "The text can be at most " + std::to_string(kMaxText) + " bytes long.";
		q.text.clear();
	}
	if (q.kind == SearchKind::Players) {
		return error.empty();
	}
	const std::string mode = param(params, "mode");
	for (int m = 0; m < 3; m++) {
		if (mode == modeName(m)) {
			q.mode = m;
		}
	}
	if (!mode.empty() && q.mode < 0 && error.empty()) {
		error = "The mode is solo, coop or race.";
	}
	if (q.kind == SearchKind::Levels) {
		const std::string tab = param(params, "tab");
		if (!tab.empty()) {
			if (digitsOnly(tab) && !tabLabel(q.mode, std::atoi(tab.c_str())).empty()) {
				q.tab = std::atoi(tab.c_str());
			} else if (error.empty()) {
				error = q.mode < 0 ? "No such tab." : std::string("No such tab in ") + modeName(q.mode) + ".";
			}
		}
		return error.empty();
	}
	const std::string author = trimmed(param(params, "author"));
	if (!author.empty()) {
		if (digitsOnly(author) && std::stoull(author) < 4294967295ULL) {
			q.author = static_cast<int64_t>(std::stoull(author));
		} else if (error.empty()) {
			error = "The author is a player id (a number).";
		}
	}
	q.from = param(params, "from");
	q.to = param(params, "to");
	if ((!q.from.empty() && !validDate(q.from)) || (!q.to.empty() && !validDate(q.to))) {
		if (error.empty()) {
			error = "Dates are YYYY-MM-DD (2000 to 2099).";
		}
		q.from.clear();
		q.to.clear();
	} else if (!q.from.empty() && !q.to.empty() && q.from > q.to && error.empty()) {
		error = "The range ends before it starts.";
	}
	return error.empty();
}

std::string likePattern(const std::string& text)
{
	std::string out = "%";
	for (char ch : text) {
		if (ch == '%' || ch == '_' || ch == '\\') {
			out += '\\';
		}
		out += ch;
	}
	return out + "%";
}

SearchResult runSearch(db::Connection& c, const SearchQuery& q, size_t max)
{
	SearchResult r;
	const std::string like = c.quote(likePattern(q.text));
	std::string from, where;
	if (q.kind == SearchKind::Levels) {
		from = " FROM levels";
		where = " WHERE name LIKE " + like;
		if (q.mode >= 0) {
			where += " AND mode = " + std::to_string(q.mode);
		}
		if (q.tab >= 0) {
			where += " AND tab = " + std::to_string(q.tab);
		}
	} else if (q.kind == SearchKind::Userlevels) {
		from = " FROM userlevels u LEFT JOIN players p ON p.id = u.player_id";
		where = " WHERE u.name LIKE " + like;
		if (q.mode >= 0) {
			where += " AND u.mode = " + std::to_string(q.mode);
		}
		if (q.author >= 0) {
			where += " AND u.player_id = " + std::to_string(q.author);
		}
		if (!q.from.empty()) {
			where += " AND u.timestamp >= " + c.quote(q.from);
		}
		if (!q.to.empty()) {
			where += " AND u.timestamp < " + c.quote(q.to) + " + INTERVAL 1 DAY";
		}
	} else {
		// Not the server's -1 (4294967295), no player.
		from = " FROM players";
		where = " WHERE name LIKE " + like + " AND id < 4294967295";
	}
	const std::string limit = " LIMIT " + std::to_string(max + 1);
	std::vector<db::Row> rows;
	if (q.kind == SearchKind::Levels) {
		rows = c.query("SELECT id, mode, tab, code, name" + from + where + " ORDER BY id" + limit);
		for (const db::Row& row : rows) {
			if (r.levels.size() < max) {
				r.levels.push_back({static_cast<uint32_t>(number(row[0])), static_cast<int>(number(row[1])),
					static_cast<int>(number(row[2])), row[3].value_or(""), row[4].value_or("")});
			}
		}
	} else if (q.kind == SearchKind::Userlevels) {
		rows = c.query("SELECT u.id, u.mode, u.name, u.player_id, p.name, DATE(u.timestamp)" + from + where +
			" ORDER BY u.id" + limit);
		for (const db::Row& row : rows) {
			if (r.userlevels.size() < max) {
				UserlevelHit h;
				h.id = static_cast<uint32_t>(number(row[0]));
				h.mode = static_cast<int>(number(row[1]));
				h.name = row[2].value_or("");
				h.authorId = static_cast<uint32_t>(number(row[3]));
				h.author = row[4];
				h.date = row[5].value_or("");
				r.userlevels.push_back(std::move(h));
			}
		}
	} else {
		rows = c.query("SELECT id, name" + from + where + " ORDER BY id" + limit);
		for (const db::Row& row : rows) {
			if (r.players.size() < max) {
				r.players.push_back({static_cast<uint32_t>(number(row[0])), row[1].value_or("")});
			}
		}
	}
	r.total = rows.size();
	if (rows.size() > max) {
		r.total = std::stoull(c.scalar("SELECT COUNT(*)" + from + where));
	}
	return r;
}

std::vector<uint32_t> randomIds(db::Connection& c, SearchKind kind)
{
	const char* sql = kind == SearchKind::Levels ? "SELECT id FROM levels" : kind == SearchKind::Userlevels ?
		"SELECT id FROM userlevels" : "SELECT id FROM players WHERE name IS NOT NULL";
	std::vector<uint32_t> ids;
	c.each(sql, [&ids](const char* const* v) { ids.push_back(static_cast<uint32_t>(std::strtoul(v[0], nullptr, 10))); });
	return ids;
}

std::string randomPath(SearchKind kind, uint32_t id)
{
	return std::string(kind == SearchKind::Levels ? "/level/" : kind == SearchKind::Userlevels ? "/userlevel/" : "/player/") +
		std::to_string(id);
}

} // namespace web
