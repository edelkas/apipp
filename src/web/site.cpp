#include "site.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <ctime>

#include "app/network_report.h"
#include "web/palettes.h"

namespace web {

namespace {

std::string number(uint64_t n) { return app::thousandsOf(n); }

std::string utcTime(int64_t t)
{
	const std::time_t tt = static_cast<std::time_t>(t);
	std::tm tm{};
#ifdef _WIN32
	gmtime_s(&tm, &tt);
#else
	gmtime_r(&tt, &tm);
#endif
	char text[32];
	std::strftime(text, sizeof text, "%Y-%m-%d %H:%M UTC", &tm);
	return text;
}

Box makeBox(const std::string& title, const std::string& rows, int columns)
{
	Box b;
	b.title = title;
	b.rows = rows;
	b.columns = columns;
	return b;
}

std::string cell(const std::string& html, const char* cls = nullptr)
{
	return cls == nullptr ? "<td>" + html + "</td>" : std::string("<td class=\"") + cls + "\">" + html + "</td>";
}

std::string row(const std::string& cells, const char* cls = nullptr)
{
	return cls == nullptr ? "<tr>" + cells + "</tr>\n" : std::string("<tr class=\"") + cls + "\">" + cells + "</tr>\n";
}

// A player's name, or their id while the name is unknown, linking to
// their page.
std::string playerLink(uint32_t id, const std::optional<std::string>& name)
{
	const std::string text = name && !name->empty() ? escape(*name) : "<span class=\"dim\">player " + std::to_string(id) + "</span>";
	return "<a href=\"/player/" + std::to_string(id) + "\">" + text + "</a>";
}

// A date cell: the day shown, the time (UTC) on hover.
std::string dateCell(const std::string& time)
{
	return "<td class=\"nowrap\" title=\"" + escape(time) + " UTC\">" + escape(time.substr(0, 10)) + "</td>";
}

// A row that says the list is not there (yet).
std::string emptyRow(const char* text, int columns)
{
	return "<tr><td class=\"dim\" colspan=\"" + std::to_string(columns) + "\">" + text + "</td></tr>\n";
}

const char* const kBoardPaths[3] = {"/level/", "/episode/", "/story/"};

// One type's latest highscores, newest first.
Box latestScoresBox(const SideData& data, int type)
{
	static const char* const kTitles[3] = {"Latest level highscores", "Latest episode highscores", "Latest story highscores"};
	Box b = makeBox(kTitles[type], "", 4);
	if (!data.listsReady) {
		b.rows = emptyRow("reading...", 4);
	} else if (data.scores[type].empty()) {
		b.rows = emptyRow("none yet", 4);
	}
	for (const LatestScore& s : data.scores[type]) {
		const char* path = kBoardPaths[type];
		b.rows += row(cell(playerLink(s.playerId, s.player)) +
			cell("<a href=\"" + std::string(path) + std::to_string(s.boardId) + "\">" + escape(s.board) + "</a>", "nowrap") +
			cell(ordinal(s.rank), "n") + dateCell(s.time));
	}
	return b;
}

Box latestUserlevelsBox(const SideData& data)
{
	Box b = makeBox("Latest userlevels", "", 3);
	if (!data.listsReady) {
		b.rows = emptyRow("reading...", 3);
	} else if (data.userlevels.empty()) {
		b.rows = emptyRow("none yet", 3);
	}
	for (const LatestUserlevel& u : data.userlevels) {
		b.rows += row(cell("<a href=\"/userlevel/" + std::to_string(u.id) + "\">" + escape(u.name) + "</a>") +
			cell(playerLink(u.authorId, u.author)) + dateCell(u.time));
	}
	return b;
}

// The visitor's settings, kept in a cookie (/config): the palette.
Box configBox(const Site& site)
{
	std::string palettes = "<select name=\"palette\" id=\"config-palette\" title=\"the pages' colours\">" +
		std::string("<option value=\"\"") + (site.palette.empty() ? " selected" : "") + ">default (" +
		escape(site.defaultPalette) + ")</option>";
	// By name, case aside (the game's own order is its index's).
	std::vector<std::string> names;
	for (int p = 0; p < paletteCount(); p++) {
		names.push_back(paletteName(p));
	}
	std::sort(names.begin(), names.end(), [](const std::string& a, const std::string& b) {
		return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end(), [](char x, char y) {
			return std::tolower(static_cast<unsigned char>(x)) < std::tolower(static_cast<unsigned char>(y));
		});
	});
	for (const std::string& name : names) {
		palettes += "<option value=\"" + escape(name) + "\"" + (name == site.palette ? " selected" : "") + ">" +
			escape(name) + "</option>";
	}
	palettes += "</select>";
	// The decor: the game's entities on the pages, moving or not, or none.
	std::string decor = "<span class=\"decor-choice\" title=\"the game's floor guard, drone and deathball on the pages\">decor";
	for (Decor d : {Decor::None, Decor::Static, Decor::Dynamic}) {
		decor += std::string(" <label><input type=\"radio\" name=\"decor\" value=\"") + decorName(d) + "\"" +
			(d == site.decor ? " checked" : "") + "> " + decorName(d) + "</label>";
	}
	decor += "</span>";
	return makeBox("Config",
		row(cell("<form class=\"config\" action=\"/config\" method=\"get\"><label>palette " + palettes + "</label>" + decor +
				 "<input type=\"hidden\" name=\"back\" value=\"" + escape(site.self.empty() ? "/" : site.self) + "\">"
				 "<button type=\"submit\" id=\"config-set\">set</button></form>")),
		1);
}

Box searchBox()
{
	return makeBox("Search",
		row(cell("<form class=\"search\" action=\"/search\" method=\"get\">"
				 "<input type=\"search\" name=\"q\" maxlength=\"64\" placeholder=\"a level or a player\" required>"
				 "<select name=\"in\"><option value=\"levels\">levels</option>"
				 "<option value=\"userlevels\">userlevels</option>"
				 "<option value=\"players\">players</option></select>"
				 "<button type=\"submit\">go</button>"
				 "<button type=\"submit\" formaction=\"/random\" formnovalidate title=\"a random one\">random</button></form>")),
		1);
}

Box statsBox(const Stats& s)
{
	Box b = makeBox("Stats", "", 2);
	if (!s.ready) {
		b.rows = row(cell("counting...", "dim") + cell(""));
		return b;
	}
	auto line = [&b](const char* name, uint64_t n, const char* cls = nullptr, const char* title = nullptr) {
		const std::string label = title == nullptr ? std::string(name)
			: "<span title=\"" + std::string(title) + "\">" + name + "</span>";
		b.rows += row(cell(label) + cell(number(n), "n"), cls);
	};
	line("levels", s.levels);
	line("episodes", s.episodes);
	line("stories", s.stories);
	line("userlevels", s.userlevels);
	line("players", s.playersTotal, nullptr, "the highest player id seen");
	line("archived", s.playersArchived, "sub");
	line("scores", s.scoresTotal, nullptr, "submitted to the server: the highest replay id of each type, summed");
	line("archived", s.scoresArchived, "sub");
	line("with replay", s.scoresWithReplay, "sub");
	line("simulated", s.scoresSimulated, "sub");
	b.rows += row("<td colspan=\"2\" class=\"dim\">counted " + utcTime(s.countedAt) + "</td>");
	return b;
}

// Between two links (the top bar's, the Links box's): a piece of gold
// with the decor, else a space.
std::string linkGap(const Site& site)
{
	return site.decor == Decor::None ? std::string(" ") : " " + spriteSvg("gold", "-11 -11 22 22", "class=\"sprite gold\"") + " ";
}

Box linksBox(const Site& site)
{
	std::string links;
	for (const app::Config::Web::Link& l : site.links) {
		links += (links.empty() ? "" : linkGap(site)) + "<a href=\"" + escape(l.url) + "\">" + escape(l.name) + "</a>";
	}
	return makeBox("Links", row(cell(links, "bar links")), 1);
}

std::string renderBox(const Box& b)
{
	std::string open = "<table class=\"box" + (b.cls.empty() ? std::string() : " " + b.cls) + "\"" +
		(b.id.empty() ? std::string() : " id=\"" + b.id + "\"") + ">\n";
	if (b.own) {
		return open + b.rows + "</table>\n";
	}
	std::string html = open + "<tr><th";
	if (b.columns > 1) {
		html += " colspan=\"" + std::to_string(b.columns) + "\"";
	}
	html += ">" + (b.nav.empty() ? std::string() : "<span class=\"nav\">" + b.nav + "</span>") + escape(b.title) + "</th></tr>\n" +
		b.rows + "</table>\n";
	return html;
}

std::string renderColumn(const char* id, const std::vector<Box>& boxes)
{
	std::string html = std::string("<div class=\"column\" id=\"") + id + "\">\n";
	for (const Box& b : boxes) {
		html += renderBox(b);
	}
	return html + "</div>\n";
}

} // namespace

const std::vector<Function>& functions()
{
	static const std::vector<Function> list = {
		{"/scores", "scores"},
		{"/rankings", "rankings"},
		{"/spreads", "spreads"},
		{"/maxes", "maxes"},
		{"/levels", "levels"},
		{"/episodes", "episodes"},
		{"/stories", "stories"},
		{"/userlevels", "userlevels"},
		{"/players", "players"},
	};
	return list;
}

std::string escape(const std::string& text)
{
	std::string out;
	out.reserve(text.size());
	for (char ch : text) {
		switch (ch) {
		case '&': out += "&amp;"; break;
		case '<': out += "&lt;"; break;
		case '>': out += "&gt;"; break;
		case '"': out += "&quot;"; break;
		case '\'': out += "&#39;"; break;
		default: out += ch;
		}
	}
	return out;
}

std::string ordinal(uint64_t n)
{
	const uint64_t tens = n % 100;
	const char* suffix = "th";
	if (tens < 11 || tens > 13) {
		switch (n % 10) {
		case 1: suffix = "st"; break;
		case 2: suffix = "nd"; break;
		case 3: suffix = "rd"; break;
		default: break;
		}
	}
	return std::to_string(n) + suffix;
}

void addSideBoxes(Page& page, const Site& site, const SideData& data)
{
	for (int type = 0; type < 3; type++) {
		if (data.scoreLists[type]) {
			page.left.push_back(latestScoresBox(data, type));
		}
	}
	page.left.push_back(latestUserlevelsBox(data));
	page.right.push_back(searchBox());
	page.right.push_back(configBox(site));
	page.right.push_back(statsBox(data.stats));
	if (!site.links.empty()) {
		page.right.push_back(linksBox(site));
	}
}

Page homePage(const Site& site, const SideData& data)
{
	Page page;
	page.middle.push_back(makeBox("Welcome to API++",
		row(cell("An archive of N++'s leaderboards: every run the official server has, with its replay, "
				 "checked by simulating it.")) +
			row(cell("Pick a function from the bar above.")),
		1));
	addSideBoxes(page, site, data);
	return page;
}

Page messagePage(const Site& site, const SideData& data, int status, const std::string& title,
	const std::string& current, const std::string& message)
{
	Page page;
	page.status = status;
	page.title = title;
	page.current = current;
	page.middle.push_back(makeBox(title, row(cell(escape(message))), 1));
	addSideBoxes(page, site, data);
	return page;
}

std::string renderPage(const Site& site, const Page& page)
{
	std::string html =
		"<!DOCTYPE html>\n<html lang=\"en\">\n<head>\n<meta charset=\"utf-8\">\n"
		"<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n<title>";
	html += page.title.empty() ? std::string("API++") : "API++ :: " + escape(page.title);
	html += "</title>\n<link rel=\"stylesheet\" href=\"" + escape(site.styleUrl) + "\">\n"
		"<link rel=\"stylesheet\" href=\"" + escape(site.themeUrl) + "\">\n";
	if (site.favicon) {
		html += "<link rel=\"icon\" href=\"/favicon.ico\">\n";
	}
	if (!site.scriptUrl.empty()) {
		html += "<script src=\"" + escape(site.scriptUrl) + "\" defer></script>\n";
	}
	// The body's classes: the frame, the decor (site.js moves it when dynamic).
	std::string classes = site.frame ? "framed" : "";
	if (site.decor != Decor::None) {
		classes += std::string(classes.empty() ? "" : " ") + "decor decor-" + decorName(site.decor);
	}
	html += "</head>\n<body" + (classes.empty() ? std::string() : " class=\"" + classes + "\"") +
		">\n<div id=\"logo\"><a href=\"/\">API++</a></div>\n<nav id=\"menu\">";
	bool first = true;
	for (const Function& f : functions()) {
		html += (first ? "" : linkGap(site)) + std::string("<a href=\"") + f.path + "\"" +
			(page.current == f.path ? " class=\"current\"" : "") + ">" + f.name + "</a>";
		first = false;
	}
	// The decor's entities: a floor guard on the bar, a zap drone inside the
	// frame (none without it), a deathball after the pointer; one tile
	// each, as in a level (site.js places them).
	if (site.decor != Decor::None) {
		html += spriteSvg("floorguard", "-22 -22 44 44", "id=\"floorguard\" class=\"sprite entity\"");
	}
	html += "</nav>\n";
	if (site.decor != Decor::None) {
		if (site.frame) {
			html += spriteSvg("zap-drone", "-22 -22 44 44", "id=\"zap-drone\" class=\"sprite entity\"") + "\n";
		}
		html += spriteSvg("deathball", "-22 -22 44 44", "id=\"deathball\" class=\"sprite entity\"") + "\n";
	}
	html += "<div id=\"columns\">\n";
	html += renderColumn("left", page.left);
	html += renderColumn("middle", page.middle);
	html += renderColumn("right", page.right);
	html += "</div>\n<footer>API++ " + escape(site.version) + "</footer>\n</body>\n</html>\n";
	return html;
}

std::string themeCss(const app::Config::Web& web, const Fonts& fonts, int palette)
{
	if (palette < 0 || palette >= paletteCount()) {
		palette = paletteIndex(web.palette);
	}
	auto colour = [palette](const app::Config::Web::Colour& c) {
		Rgb rgb;
		paletteColour(palette, c.swatch, c.index, rgb);
		return cssColour(rgb);
	};
	const app::Config::Web::Colours& c = web.colors;
	std::string css = "/* The " + paletteName(palette) + " palette ([web] palette, [web.colors]). */\n:root {\n";
	css += "\t--background: " + colour(c.background) + ";\n";
	css += "\t--solid: " + colour(c.solid) + ";\n";
	css += "\t--border: " + colour(c.border) + ";\n";
	css += "\t--text: " + colour(c.text) + ";\n";
	css += "\t--link: " + colour(c.link) + ";\n";
	css += "\t--solid-text: " + colour(c.solidText) + ";\n";
	css += "\t--solid-link: " + colour(c.solidLink) + ";\n}\n";
	auto face = [&css](bool present, const char* file, const char* weight, const char* style) {
		if (present) {
			css += std::string("@font-face { font-family: Sys; src: url(\"/fonts/") + file +
				"\") format(\"opentype\"); font-weight: " + weight + "; font-style: " + style + "; }\n";
		}
	};
	face(fonts.regular, "Sys.otf", "normal", "normal");
	face(fonts.bold, "Sys-Bold.otf", "bold", "normal");
	face(fonts.italic, "Sys-Italic.otf", "normal", "italic");
	face(fonts.boldItalic, "Sys-BoldItalic.otf", "bold", "italic");
	return css + decorCss(palette);
}

namespace {

const char* const kModeTitles[3] = {"Solo", "Coop", "Race"};

std::string option(const std::string& value, const std::string& label, bool selected)
{
	return "<option value=\"" + escape(value) + "\"" + (selected ? " selected" : "") + ">" + escape(label) + "</option>";
}

std::string modeSelect(const char* id, int mode, bool on)
{
	std::string html = std::string("<select form=\"search\" name=\"mode\" id=\"") + id + "\"" + (on ? "" : " disabled") +
		">" + option("", "any", mode < 0);
	for (int m = 0; m < 3; m++) {
		html += option(modeName(m), modeName(m), m == mode);
	}
	return html + "</select>";
}

// The tabs of a mode (-1: every mode's), as [value, label] pairs.
std::vector<std::pair<int, std::string>> tabOptions(int mode)
{
	std::vector<std::pair<int, std::string>> out;
	for (int tab = 0; tab <= 6; tab++) {
		const std::string label = tabLabel(mode, tab);
		if (!label.empty()) {
			out.push_back({tab, label});
		}
	}
	return out;
}

// One filter row, shown for one kind of search (site.js hides the others'
// and disables their fields, so that they are not sent).
std::string filterRow(SearchKind kind, SearchKind shown, const char* label, const std::string& field)
{
	return std::string("<tr data-for=\"") + kindName(kind) + "\"" + (kind == shown ? "" : " hidden") +
		"><td class=\"label\">" + label + "</td><td>" + field + "</td></tr>\n";
}

std::string disabledUnless(bool on) { return on ? "" : " disabled"; }

Box searchFormBox(const SearchQuery& q)
{
	const bool levels = q.kind == SearchKind::Levels, userlevels = q.kind == SearchKind::Userlevels;
	std::string rows;
	rows += "<tr><td class=\"label\">name</td><td><input form=\"search\" type=\"search\" name=\"q\" maxlength=\"64\" value=\"" +
		escape(q.text) + "\" placeholder=\"any part of it\"></td></tr>\n";
	std::string kinds = "<select form=\"search\" name=\"in\" id=\"search-in\">";
	for (SearchKind k : {SearchKind::Levels, SearchKind::Userlevels, SearchKind::Players}) {
		kinds += option(kindName(k), kindName(k), k == q.kind);
	}
	rows += "<tr><td class=\"label\">in</td><td>" + kinds + "</select></td></tr>\n";

	// Levels: mode and tab (the tab list follows the mode: data-tabs).
	std::string table = "{";
	for (int m = -1; m < 3; m++) {
		table += std::string(m < 0 ? "" : ",") + "\"" + (m < 0 ? "any" : modeName(m)) + "\":[";
		bool first = true;
		for (const auto& [tab, label] : tabOptions(m)) {
			table += std::string(first ? "" : ",") + "[\"" + std::to_string(tab) + "\",\"" + label + "\"]";
			first = false;
		}
		table += "]";
	}
	table += "}";
	std::string tabs = "<select form=\"search\" name=\"tab\" id=\"search-tab\" data-tabs=\"" + escape(table) + "\"" +
		disabledUnless(levels) + ">" + option("", "any", q.tab < 0);
	for (const auto& [tab, label] : tabOptions(levels ? q.mode : -1)) {
		tabs += option(std::to_string(tab), label, levels && tab == q.tab);
	}
	tabs += "</select>";
	rows += filterRow(SearchKind::Levels, q.kind, "mode", modeSelect("search-level-mode", levels ? q.mode : -1, levels));
	rows += filterRow(SearchKind::Levels, q.kind, "tab", tabs);

	// Userlevels: mode, author, dates.
	rows += filterRow(SearchKind::Userlevels, q.kind, "mode", modeSelect("search-userlevel-mode", userlevels ? q.mode : -1, userlevels));
	rows += filterRow(SearchKind::Userlevels, q.kind, "author",
		"<input form=\"search\" type=\"number\" name=\"author\" min=\"0\" placeholder=\"player id\" value=\"" +
			(userlevels && q.author >= 0 ? std::to_string(q.author) : std::string()) + "\"" + disabledUnless(userlevels) + ">");
	rows += filterRow(SearchKind::Userlevels, q.kind, "published",
		"<input form=\"search\" type=\"date\" name=\"from\" min=\"2000-01-01\" max=\"2099-12-31\" value=\"" +
			escape(userlevels ? q.from : "") + "\"" + disabledUnless(userlevels) +
			"> to <input form=\"search\" type=\"date\" name=\"to\" min=\"2000-01-01\" max=\"2099-12-31\" value=\"" +
			escape(userlevels ? q.to : "") + "\"" + disabledUnless(userlevels) + ">");
	rows += "<tr><td></td><td><form id=\"search\" action=\"/search\" method=\"get\"></form>"
		"<button form=\"search\" type=\"submit\">search</button></td></tr>\n";
	Box b = makeBox("Search", rows, 2);
	b.cls = "form";
	return b;
}

std::string head(const char* name, bool numeric, const char* cls = nullptr)
{
	return std::string("<th") + (cls != nullptr ? std::string(" class=\"") + cls + "\"" : std::string()) +
		(numeric ? " data-sort=\"num\"" : "") + ">" + name + "</th>";
}

std::string numberCell(uint64_t n) { return "<td class=\"n\" data-v=\"" + std::to_string(n) + "\">" + std::to_string(n) + "</td>"; }

Box resultsBox(const SearchQuery& q, const SearchResult& r, size_t max, int pageSize)
{
	int columns = 0;
	std::string heads, body;
	if (q.kind == SearchKind::Levels) {
		columns = 5;
		heads = head("ID", true) + head("mode", true) + head("tab", true) + head("code", false) + head("name", false);
		for (const LevelHit& h : r.levels) {
			const std::string prefix = h.code.substr(0, h.code.find('-'));
			body += "<tr>" + numberCell(h.id) + "<td data-v=\"" + std::to_string(h.mode) + "\">" +
				(h.mode >= 0 && h.mode < 3 ? kModeTitles[h.mode] : "?") + "</td><td data-v=\"" +
				std::to_string(h.mode * 10 + h.tab) + "\">" + escape(prefix) + "</td><td class=\"nowrap\">" +
				escape(h.code) + "</td><td><a href=\"/level/" + std::to_string(h.id) + "\">" + escape(h.name) +
				"</a></td></tr>\n";
		}
	} else if (q.kind == SearchKind::Userlevels) {
		columns = 5;
		heads = head("ID", true) + head("mode", true) + head("name", false) + head("author", false) + head("date", false);
		for (const UserlevelHit& h : r.userlevels) {
			const std::string author = h.author && !h.author->empty() ? escape(*h.author)
				: "player " + std::to_string(h.authorId);
			body += "<tr>" + numberCell(h.id) + "<td data-v=\"" + std::to_string(h.mode) + "\">" +
				(h.mode >= 0 && h.mode < 3 ? kModeTitles[h.mode] : "?") + "</td><td><a href=\"/userlevel/" +
				std::to_string(h.id) + "\">" + escape(h.name) + "</a></td><td><a href=\"/player/" +
				std::to_string(h.authorId) + "\">" + author + "</a></td><td class=\"nowrap\">" + escape(h.date) +
				"</td></tr>\n";
		}
	} else {
		columns = 2;
		heads = head("ID", true) + head("name", false);
		for (const PlayerHit& h : r.players) {
			body += "<tr>" + numberCell(h.id) + "<td><a href=\"/player/" + std::to_string(h.id) + "\">" +
				escape(h.name) + "</a></td></tr>\n";
		}
	}
	const std::string what = kindName(q.kind);
	std::string title;
	if (r.total == 0) {
		title = std::string("No ") + what + " match.";
	} else if (r.total > r.shown()) {
		title = app::thousandsOf(r.total) + " " + what + " match: the first " + app::thousandsOf(max) +
			" (by id) are here. Refine the search for the rest.";
	} else {
		title = app::thousandsOf(r.total) + " " + (r.total == 1 ? what.substr(0, what.size() - 1) : what);
	}
	const std::string span = std::to_string(columns);
	Box b;
	b.own = true;
	b.id = "results";
	b.cls = "results paged";
	b.rows = "<thead>\n<tr><th colspan=\"" + span + "\">" + escape(title) + "</th></tr>\n<tr class=\"columns\" data-page=\"" +
		std::to_string(pageSize) + "\">" + heads + "</tr>\n</thead>\n<tbody>\n" + body + "</tbody>\n";
	return b;
}

} // namespace

Page searchPage(const Site& site, const SideData& data, const SearchQuery& query, const std::string& error,
	const SearchResult* result, size_t max, int pageSize)
{
	Page page;
	page.title = "search";
	page.middle.push_back(searchFormBox(query));
	if (!error.empty()) {
		page.status = 400;
		page.middle.push_back(makeBox("Search", row(cell(escape(error))), 1));
	} else if (result != nullptr) {
		page.middle.push_back(resultsBox(query, *result, max, pageSize));
	}
	addSideBoxes(page, site, data);
	return page;
}

const char* boardPath(scores::Board board)
{
	switch (board) {
	case scores::Board::Level: return "/level/";
	case scores::Board::Episode: return "/episode/";
	case scores::Board::Story: return "/story/";
	case scores::Board::Userlevel: return "/userlevel/";
	}
	return "/";
}

std::string scorePath(scores::Board board, uint64_t id)
{
	return std::string("/score/") + scores::boardInfo(board).name + "/" + std::to_string(id);
}

std::string attractFileName(uint32_t levelId) { return std::to_string(levelId & 0x7fff); }

std::string scoreText(int sixtieths)
{
	char text[32];
	std::snprintf(text, sizeof text, "%.3f", sixtieths / 60.0);
	return text;
}

namespace {

const char* const kBoardTitles[4] = {"Level", "Episode", "Story", "Userlevel"};
const char* const kParentNames[3] = {"", "episode", "story"};

std::string link(const char* path, uint32_t id, const std::string& html)
{
	return std::string("<a href=\"") + path + std::to_string(id) + "\">" + html + "</a>";
}

std::string field(const char* label, const std::string& html)
{
	return "<tr><td class=\"label\">" + std::string(label) + "</td><td>" + html + "</td></tr>\n";
}

// "ngine 0.6.0 2026-x86" as "ngine 0.6.0, model 2026-x86".
std::string engineText(const std::string& engine)
{
	const size_t last = engine.rfind(' ');
	if (engine.compare(0, 6, "ngine ") != 0 || last == std::string::npos || last < 6) {
		return engine;
	}
	return engine.substr(0, last) + ", model " + engine.substr(last + 1);
}

std::string rankCell(const BoardRun& r)
{
	return r.tiedRank != r.rank
		? "<td class=\"n\" title=\"tied: the same score as the " + ordinal(r.tiedRank) + "\">" + ordinal(r.rank) + "</td>"
		: "<td class=\"n\">" + ordinal(r.rank) + "</td>";
}

// A run's cells after its rank: replay, the board's code (`withCode`),
// player, score (a link to the run's page), frames, gold, date.
std::string runCells(const BoardRun& r, scores::Board board, bool withCode, bool deaths = false)
{
	std::string html;
	if (r.parentType == 1 || r.parentType == 2) {
		const std::string what = kParentNames[r.parentType];
		html += "<td class=\"n\" title=\"" + escape("part of " + what + " run " + std::to_string(r.parentId) +
			": this level's part of that run, unfolded from its replay") + "\">" + std::to_string(r.parentId) + "*</td>";
	} else {
		html += "<td class=\"n\">" + std::to_string(r.id) + "</td>";
	}
	if (withCode) {
		html += "<td class=\"nowrap\">" + link(boardPath(board), r.boardId, escape(r.code)) + "</td>";
	}
	html += "<td>" + playerLink(r.playerId, r.player) + "</td>";
	// The score: ngine's, else the server's; its sources on hover.
	std::string tip, shown;
	bool differs = false;
	if (r.score) {
		shown = scoreText(*r.score);
		tip = r.engine ? "by " + engineText(*r.engine) : std::string("by ngine");
		differs = r.ogScore && *r.ogScore != *r.score;
	} else if (r.ogScore) {
		shown = scoreText(*r.ogScore);
		tip = "the server's: not simulated (no replay)";
	}
	if (r.score) {
		tip += r.ogScore ? "; the server's: " + scoreText(*r.ogScore) : std::string("; the server's: none (an unfolded run)");
	}
	if (differs) {
		tip += " (they differ)";
	}
	html += "<td class=\"n\" title=\"" + escape(tip) + "\"><a href=\"" + scorePath(board, r.id) + "\">" + shown +
		(differs ? "*" : "") + "</a></td>";
	html += "<td class=\"n\">" + (r.frames ? std::to_string(*r.frames) : std::string()) + "</td>";
	html += "<td class=\"n\">" + (r.gold ? std::to_string(*r.gold) : std::string()) + "</td>";
	if (deaths) {
		html += "<td class=\"n\">" + (r.deaths ? std::to_string(*r.deaths) : std::string()) + "</td>";
	}
	html += dateCell(r.time);
	return html;
}

// One run of a leaderboard: rank, replay, player, score, frames, gold, date.
std::string boardRow(const BoardRun& r, scores::Board board)
{
	// (Stories: their deaths too.)
	return "<tr data-rank=\"" + std::to_string(r.rank) + "\">" + rankCell(r) +
		runCells(r, board, false, board == scores::Board::Story) + "</tr>\n";
}

// Why a run has no rank ("" when it has one).
std::string unrankedWhy(const BoardRun& r)
{
	if (r.blacklisted) {
		return "blacklisted: the player is off the leaderboards";
	}
	if (r.obsolete) {
		return "obsolete: the player has a better run on this board";
	}
	if (!r.ranked) {
		return r.engine ? "not ranked: the simulation failed" : "not ranked: not simulated (no replay)";
	}
	return "";
}

// One run of the scores function: as a leaderboard's, with the board's code;
// an obsolete run faded, a blacklisted player's struck through, and the
// rank of a run without one a dash.
std::string scoreRow(const BoardRun& r, scores::Board board)
{
	std::string cls;
	if (r.obsolete) {
		cls = "obsolete";
	}
	if (r.blacklisted) {
		cls += cls.empty() ? "blacklisted" : " blacklisted";
	}
	const std::string why = unrankedWhy(r);
	std::string html = "<tr data-id=\"" + std::to_string(r.id) + "\"" + (cls.empty() ? "" : " class=\"" + cls + "\"") + ">";
	html += why.empty() ? rankCell(r) : "<td class=\"n\" title=\"" + escape(why) + "\">-</td>";
	return html + runCells(r, board, true) + "</tr>\n";
}

Box summaryBox(const BoardSummary& s)
{
	const bool userlevel = s.board == scores::Board::Userlevel;
	const int kind = static_cast<int>(s.board);
	const std::string mode = s.mode >= 0 && s.mode < 3 ? kModeTitles[s.mode] : "?";
	std::string rows = field("ID", std::to_string(s.id)) + field("mode", mode);
	if (!userlevel) {
		rows += field("code", escape(s.code));
	}
	if (s.board == scores::Board::Level || userlevel) {
		rows += field("name", escape(s.name));
	}
	if (s.board == scores::Board::Level && s.parent) {
		rows += field("episode", link("/episode/", s.parent->id, escape(s.parent->code)));
	}
	if (!s.children.empty()) {
		std::string list;
		for (const BoardLink& c : s.children) {
			list += (list.empty() ? "" : s.board == scores::Board::Episode ? "<br>" : ", ") +
				link(s.board == scores::Board::Episode ? "/level/" : "/episode/", c.id, escape(c.code)) +
				(c.name.empty() ? std::string() : " " + escape(c.name));
		}
		rows += field(s.board == scores::Board::Episode ? "levels" : "episodes", list);
	}
	if (s.board == scores::Board::Episode && s.parent) {
		rows += field("story", link("/story/", s.parent->id, escape(s.parent->code)));
	}
	if (userlevel) {
		rows += field("author", playerLink(s.authorId, s.author));
		rows += field("published", escape(s.time) + " UTC");
		rows += field("favs", app::thousandsOf(s.favs));
	}
	rows += field("scores", app::thousandsOf(s.scores));
	if (s.board == scores::Board::Episode || s.board == scores::Board::Story) {
		const int per = levelsPer(s.board);
		const std::string why = !s.zeroth ? "none (no 0th)" : "unknown (" + std::to_string(per - s.levelsWithZeroth) + " of its " +
			std::to_string(per) + " levels without a 0th)";
		rows += field("cleanliness", s.cleanliness ? scoreText(*s.cleanliness) + " <span class=\"dim\">(its levels' 0ths, " +
			scoreText(static_cast<int>(s.levelSum)) + ", less " + std::to_string((per - 1) * 90) + " for their starts, against the "
			"0th's " + scoreText(*s.zeroth) + ")</span>" : "<span class=\"dim\">" + why + "</span>");
	}
	if (s.board == scores::Board::Level || userlevel) {
		if (!s.hasMap) {
			rows += field("entities", "<span class=\"dim\">no map in the database</span>");
		} else if (!s.mapError.empty()) {
			rows += field("entities", "<span class=\"dim\">" + escape(s.mapError) + "</span>");
		} else {
			rows += field("entities", s.entities.empty() ? std::string("none") : escape(s.entities));
			rows += field("map", std::string("<a class=\"button\" href=\"") + boardPath(s.board) + std::to_string(s.id) +
				"/map\" download>download</a> <span class=\"dim\">for the editor: its levels folder</span>");
		}
	}
	const std::string title = std::string(kBoardTitles[kind]) + " " +
		(userlevel ? std::to_string(s.id) : s.code) + (s.name.empty() ? std::string() : ": " + s.name);
	Box b = makeBox(title, rows, 2);
	b.cls = "form summary";
	if (!userlevel) {
		// The previous and next boards of the type, by id (at the right, so
		// that they stay put whatever the title's length).
		auto to = [&s](const std::optional<uint32_t>& id, const char* label) {
			return id ? link(boardPath(s.board), *id, label) : std::string("<a class=\"off\">") + label + "</a>";
		};
		b.nav = to(s.prev, "prev") + " " + to(s.next, "next");
	}
	return b;
}

Box leaderboardBox(const BoardSummary& s, const std::vector<BoardRun>& runs, uint64_t from, uint64_t start, int pageSize)
{
	std::string body;
	for (const BoardRun& r : runs) {
		body += boardRow(r, s.board);
	}
	const uint64_t n = s.ranked;
	const std::string title = n == 0 ? std::string("Leaderboard: no runs ranked yet")
		: "Leaderboard: " + app::thousandsOf(n) + (n == 1 ? " run" : " runs");
	// Without the script: a block per page, links to the others.
	const std::string self = std::string(boardPath(s.board)) + std::to_string(s.id);
	auto at = [&self](uint64_t r, const char* label, bool on) {
		return on ? "<a href=\"" + self + "?from=" + std::to_string(r) + "\">" + label + "</a> "
				  : std::string("<a class=\"off\">") + label + "</a> ";
	};
	const uint64_t last = n == 0 ? 0 : (n - 1) / kBoardBlock * kBoardBlock;
	std::string pager = at(0, "first", from > 0) + at(from >= kBoardBlock ? from - kBoardBlock : 0, "prev", from > 0) +
		"<span>" + (runs.empty() ? std::string("none") : app::thousandsOf(from + 1) + "-" + app::thousandsOf(from + runs.size()) +
			" of " + app::thousandsOf(n)) + "</span> " +
		at(from + kBoardBlock, "next", from + kBoardBlock < n) + at(last, "last", from < last);
	const bool story = s.board == scores::Board::Story;
	const std::string columns = story ? "8" : "7";
	Box b;
	b.own = true;
	b.id = "board";
	b.cls = "results board";
	b.rows = "<thead>\n<tr><th colspan=\"" + columns + "\">" + escape(title) + "</th></tr>\n<tr class=\"columns\" data-src=\"" +
		self + "/scores\" data-total=\"" + std::to_string(n) + "\" data-from=\"" + std::to_string(from) + "\" data-start=\"" +
		std::to_string(start) + "\" data-block=\"" + std::to_string(kBoardBlock) + "\" data-page=\"" +
		std::to_string(pageSize) + "\"><th>rank</th><th>replay</th><th>player</th><th>score</th><th>frames</th><th>gold</th>" +
		(story ? "<th>deaths</th>" : "") + "<th>date</th></tr>\n</thead>\n<tbody>\n" + body +
		"</tbody>\n<tfoot><tr><td colspan=\"" + columns + "\" class=\"bar pager\">" +
		pager + "</td></tr></tfoot>\n";
	return b;
}

} // namespace

Page boardPage(const Site& site, const SideData& data, const BoardSummary& summary, const std::vector<BoardRun>& runs,
	uint64_t from, uint64_t start, int pageSize)
{
	Page page;
	page.title = summary.board == scores::Board::Userlevel ? "userlevel " + std::to_string(summary.id) : summary.code;
	page.middle.push_back(summaryBox(summary));
	page.middle.push_back(leaderboardBox(summary, runs, from, start, pageSize));
	addSideBoxes(page, site, data);
	return page;
}

std::string boardBlock(const std::vector<BoardRun>& runs, scores::Board board, uint64_t ranked, uint64_t from)
{
	std::string html = "<table data-total=\"" + std::to_string(ranked) + "\" data-from=\"" + std::to_string(from) +
		"\"><tbody>\n";
	for (const BoardRun& r : runs) {
		html += boardRow(r, board);
	}
	return html + "</tbody></table>\n";
}

namespace {

std::string fraction(uint64_t sum, uint64_t count)
{
	if (count == 0) {
		return "<span class=\"dim\">none</span>";
	}
	char text[32];
	std::snprintf(text, sizeof text, "%.2f", static_cast<double>(sum) / static_cast<double>(count));
	return text;
}

std::string mapCell(const std::optional<MapRef>& m, bool favs)
{
	if (!m) {
		return "<span class=\"dim\">none</span>";
	}
	return link("/userlevel/", m->id, escape(m->name)) + " <span class=\"dim\">" +
		(favs ? app::thousandsOf(m->favs) + (m->favs == 1 ? " fav" : " favs") : escape(m->time.substr(0, 10))) + "</span>";
}

} // namespace

namespace {

// A key's cell in the analysis: a tick when held, a cross when not.
std::string keyCell(bool held)
{
	return held ? "<td class=\"key on\" data-v=\"1\">&#x2713;</td>" : "<td class=\"key\" data-v=\"0\">&#x2717;</td>";
}

Box scoreSummaryBox(const ScoreDetail& d)
{
	const BoardRun& r = d.run;
	const int kind = static_cast<int>(d.board);
	const bool userlevel = d.board == scores::Board::Userlevel;
	const bool part = r.parentType == 1 || r.parentType == 2;
	const std::string self = scorePath(d.board, r.id);
	std::string rows = field("ID", std::to_string(r.id) + (part ? " <span class=\"dim\">(made: an unfolded run has no replay"
		" id of its own)</span>" : std::string()));
	const std::string boardName = userlevel ? escape(d.name) : escape(r.code) + (d.name.empty() ? std::string()
		: " " + escape(d.name));
	rows += "<tr><td class=\"label\">" + std::string(scores::boardInfo(d.board).name) + "</td><td>" +
		link(boardPath(d.board), r.boardId, boardName) + "</td></tr>\n";
	// Episodes and stories: no mode (the code has it), one score row, and
	// the levels' scores and splits.
	const bool parts = d.board == scores::Board::Episode || d.board == scores::Board::Story;
	if (!parts) {
		rows += field("mode", d.mode >= 0 && d.mode < 3 ? kModeTitles[d.mode] : "?");
	}
	if (part) {
		const scores::Board parent = r.parentType == 1 ? scores::Board::Episode : scores::Board::Story;
		rows += field("part of", "<a href=\"" + scorePath(parent, r.parentId) + "\">" + kParentNames[r.parentType] + " run " +
			std::to_string(r.parentId) + "</a> <span class=\"dim\">(" + (r.parentType == 1
				? std::string("this level's part of its replay")
				: std::string("this level's part of its replay, with the attempts before the one that won")) + ")</span>");
	}
	rows += field("player", playerLink(r.playerId, r.player));
	const std::string why = unrankedWhy(r);
	rows += field("rank", why.empty() ? ordinal(r.rank) + (r.tiedRank != r.rank ? " <span class=\"dim\">(tied: the same score"
		" as the " + ordinal(r.tiedRank) + ")</span>" : std::string()) : "<span class=\"dim\">none: " + escape(why) + "</span>");
	const std::string ngineScore = r.score ? scoreText(*r.score) + " <span class=\"dim\">by " + escape(r.engine ?
		engineText(*r.engine) : std::string("ngine")) + "</span>" : std::string("<span class=\"dim\">none: ") + (r.engine ?
		"the simulation failed" : "not simulated") + "</span>";
	const std::string serverScore = r.ogScore ? scoreText(*r.ogScore) : std::string("<span class=\"dim\">none") +
		(part ? " (an unfolded run)" : "") + "</span>";
	if (parts) {
		rows += field("score", ngineScore + " <span class=\"dim\">&middot; the server's:</span> " + serverScore);
		// A value a level, on one line: its code on hover; "-" for a level
		// not won.
		auto line = [&d](const std::vector<int32_t>& values) {
			std::string html;
			for (size_t i = 0; i < values.size(); i++) {
				const std::string code = i < d.parts.size() ? d.parts[i].code : std::string();
				html += std::string(i == 0 ? "" : " ") + "<span" + (code.empty() ? std::string() : " title=\"" + escape(code) + "\"") +
					">" + (values[i] == scores::kNoPartScore ? std::string("<span class=\"dim\">-</span>") : scoreText(values[i])) +
					"</span>";
			}
			return html;
		};
		const std::string missing = !d.hasSplits ? "<span class=\"dim\">not known yet: the run is simulated again for them</span>"
			: "<span class=\"dim\">none: the simulation failed</span>";
		const bool known = d.hasSplits && !d.splits.empty();
		rows += field("level scores", known ? "<span class=\"splits\">" + line(d.partScores) + "</span>" : missing);
		rows += field("splits", known ? "<span class=\"splits\">" + line(d.splits) + "</span>" : missing);
		if (d.board == scores::Board::Story) {
			rows += field("deaths", r.deaths ? std::to_string(*r.deaths) : missing);
		}
	} else {
		rows += field("score", ngineScore);
		rows += field("server's score", serverScore);
	}
	rows += field("frames", r.frames ? std::to_string(*r.frames) : std::string("<span class=\"dim\">unknown</span>"));
	rows += field("gold", r.gold ? std::to_string(*r.gold) : std::string("<span class=\"dim\">unknown</span>"));
	rows += field("archived", escape(r.time) + " UTC");
	if (part) {
		rows += field("replay", std::string("<span class=\"dim\">in its parent's (above)</span>"));
	} else if (d.hasReplay) {
		rows += field("replay", "<a class=\"button\" href=\"" + self + "/replay\" download>download</a> <span class=\"dim\">"
			"zlib-compressed, as the server sends it (ngine and nclone read it)</span>");
	} else {
		rows += field("replay", "<span class=\"dim\">not archived yet</span>");
	}
	if (!d.attractReplay.empty() && d.hasMap) {
		rows += field("attract", "<a class=\"button\" href=\"" + self + "/attract\" download=\"" +
			attractFileName(d.attractLevel) + "\">download</a> <span class=\"dim\">for the main menu: the profile's attract "
			"folder, as " + attractFileName(d.attractLevel) + "</span>");
	}
	const std::string title = std::string(kBoardTitles[kind]) + " run " + (part ? std::to_string(r.parentId) + "*"
		: std::to_string(r.id)) + ": " + (userlevel ? d.name : r.code);
	Box b = makeBox(title, rows, 2);
	b.cls = "form summary";
	return b;
}

// The replay's analysis: a row per run of equal inputs, by level (an
// episode's or story's) and player (co-op's two).
Box analysisBox(const ScoreDetail& d, int pageSize)
{
	if (!d.hasReplay || !d.replayError.empty() || d.parts.empty()) {
		const std::string text = !d.hasReplay ? "No replay archived yet."
			: !d.replayError.empty() ? "The replay does not read: " + d.replayError + "." : "The replay is empty.";
		Box b = makeBox("Replay analysis", "<tr><td class=\"dim\">" + escape(text) + "</td></tr>\n", 1);
		b.cls = "results";
		return b;
	}
	const bool levels = d.parts.size() > 1;
	bool coop = false;
	uint64_t changes = 0, frames = 0;
	for (const ScorePart& p : d.parts) {
		coop = coop || p.players.size() > 1;
		frames += p.frames;
		for (const auto& runs : p.players) {
			changes += runs.size();
		}
	}
	// (Numbers' headers at the right, as their cells; the keys' centred.)
	auto th = [](const char* cls, const char* name) {
		return std::string("<th class=\"") + cls + "\" data-sort=\"num\">" + name + "</th>";
	};
	std::string heads = std::string(levels ? head("level", true) : "") + (coop ? th("n", "player") : "") +
		th("n", "start") + th("n", "end") + th("n", "length") + head("input", false) + th("key", "L") + th("key", "J") +
		th("key", "R");
	const int columns = 7 + (levels ? 1 : 0) + (coop ? 1 : 0);
	std::string body;
	for (size_t i = 0; i < d.parts.size(); i++) {
		const ScorePart& p = d.parts[i];
		const std::string level = !levels ? std::string() : "<td class=\"nowrap\" data-v=\"" + std::to_string(i) + "\">" +
			(p.code.empty() ? std::to_string(i + 1) : link("/level/", p.levelId, escape(p.code))) + "</td>";
		for (size_t n = 0; n < p.players.size(); n++) {
			const std::string player = coop ? "<td class=\"n\" data-v=\"" + std::to_string(n + 1) + "\">" +
				std::to_string(n + 1) + "</td>" : std::string();
			for (const levels::InputRun& run : p.players[n]) {
				body += "<tr>" + level + player + numberCell(run.start) + numberCell(run.end) + numberCell(run.length()) +
					"<td class=\"input\">" + levels::inputName(run.input) + "</td>" + keyCell(run.input & levels::kInputLeft) +
					keyCell(run.input & levels::kInputJump) + keyCell(run.input & levels::kInputRight) + "</tr>\n";
			}
		}
	}
	const std::string title = "Replay analysis: " + app::thousandsOf(changes) + " runs of inputs over " +
		app::thousandsOf(frames) + " frames" + (levels ? " (" + std::to_string(d.parts.size()) + " levels; frames count from 1 "
		"in each)" : std::string());
	Box b;
	b.own = true;
	b.id = "analysis";
	b.cls = "results paged analysis";
	b.rows = "<thead>\n<tr><th colspan=\"" + std::to_string(columns) + "\">" + escape(title) +
		"</th></tr>\n<tr class=\"columns\" data-page=\"" + std::to_string(pageSize) + "\">" + heads +
		"</tr>\n</thead>\n<tbody>\n" + body + "</tbody>\n";
	return b;
}

} // namespace

Page scorePage(const Site& site, const SideData& data, const ScoreDetail& score, int pageSize)
{
	Page page;
	const BoardRun& r = score.run;
	page.title = std::string(scores::boardInfo(score.board).name) + " run " + std::to_string(r.parentType != 0 ? r.parentId
		: r.id);
	page.middle.push_back(scoreSummaryBox(score));
	page.middle.push_back(analysisBox(score, pageSize));
	addSideBoxes(page, site, data);
	return page;
}

Page playerPage(const Site& site, const SideData& data, const PlayerSummary& p)
{
	Page page;
	page.title = p.name && !p.name->empty() ? *p.name : "player " + std::to_string(p.id);
	const std::string id = std::to_string(p.id);
	// Who.
	std::string rows = field("ID", signedId(p.id)) + field("name", p.name && !p.name->empty() ? escape(*p.name)
		: std::string("<span class=\"dim\">not seen yet</span>"));
	if (!p.blacklistedSince.empty()) {
		rows += field("blacklisted", "since " + escape(p.blacklistedSince) + " <span class=\"dim\">(off the leaderboards)</span>");
	}
	rows += field("userlevels", "<a href=\"/search?in=userlevels&amp;author=" + id + "\">" + app::thousandsOf(p.maps) + "</a>");
	// Their best runs (not obsolete), and by type in the scores function (a
	// blacklisted player's are left out there unless let in). The scores
	// function lists the runs sent to the server: a level best unfolded from
	// an episode or story run is counted beside.
	auto runsOf = [&](const char* type, uint64_t n) {
		return "<a href=\"/scores?type=" + std::string(type) + "&amp;player=" + id + "&amp;obsolete=0" +
			(p.blacklistedSince.empty() ? "" : "&amp;blacklisted=1") + "\">" + app::thousandsOf(n) + "</a>";
	};
	const uint64_t levelRuns = p.levels[0].best + p.levels[1].best, episodeRuns = p.episodes[0].best + p.episodes[1].best;
	const uint64_t unfolded = std::min(p.unfoldedBest, levelRuns);
	rows += field("vanilla scores", app::thousandsOf(p.campaign.best) + " <span class=\"dim\">(best runs: levels</span> " +
		runsOf("level", levelRuns - unfolded) + (unfolded == 0 ? std::string() : " <span class=\"dim\" title=\"level runs "
			"unfolded from their episode and story runs\">+ " + app::thousandsOf(unfolded) + " unfolded</span>") +
		"<span class=\"dim\">, episodes</span> " + runsOf("episode", episodeRuns) + "<span class=\"dim\">, stories</span> " +
		runsOf("story", p.stories.best) + "<span class=\"dim\">)</span>");
	rows += field("userlevel scores", app::thousandsOf(p.userlevelScores));
	Box who = makeBox("Player " + (p.name && !p.name->empty() ? *p.name : id), rows, 2);
	who.cls = "form summary";
	page.middle.push_back(who);

	// The campaign's highscores by mode: solo and co-op (levels, episodes,
	// both), hardcore (stories).
	HighscoreStats all[2] = {p.levels[0], p.levels[1]};
	for (int mode = 0; mode < 2; mode++) {
		all[mode] += p.episodes[mode];
	}
	const HighscoreStats* kinds[7] = {&p.levels[0], &p.episodes[0], &all[0], &p.levels[1], &p.episodes[1], &all[1], &p.stories};
	std::string table = "<tr class=\"columns\"><th rowspan=\"2\"></th><th class=\"group\" colspan=\"3\">solo</th>"
		"<th class=\"group\" colspan=\"3\">coop</th><th class=\"group\">hardcore</th></tr>\n"
		"<tr class=\"columns\"><th class=\"n\">levels</th><th class=\"n\">episodes</th><th class=\"n\">all</th>"
		"<th class=\"n\">levels</th><th class=\"n\">episodes</th><th class=\"n\">all</th><th class=\"n\">stories</th></tr>\n";
	auto line = [&table, &kinds](const std::string& label, auto value) {
		table += "<tr><td class=\"label\">" + label + "</td>";
		for (const HighscoreStats* s : kinds) {
			table += "<td class=\"n\">" + value(*s) + "</td>";
		}
		table += "</tr>\n";
	};
	for (int i = 0; i < kTopCount; i++) {
		line(i == 0 ? std::string("0th") : "top " + std::to_string(kTops[i]),
			[i](const HighscoreStats& s) { return app::thousandsOf(s.tops[i]); });
	}
	// (Every ranked run: the tops' whole.)
	line("all", [](const HighscoreStats& s) { return app::thousandsOf(s.ranked); });
	line("points", [](const HighscoreStats& s) { return app::thousandsOf(s.points); });
	line("average rank", [](const HighscoreStats& s) { return fraction(s.rankSum, s.ranked); });
	Box scores = makeBox("Highscoring", table, 8);
	scores.cls = "form summary stats";
	page.middle.push_back(scores);

	// The maps.
	// (Their maps in the search, as the Player box's userlevels.)
	std::string maps = field("maps", p.maps == 0 ? std::string("0")
		: "<a href=\"/search?in=userlevels&amp;author=" + id + "\">" + app::thousandsOf(p.maps) + "</a>");
	maps += field("first", mapCell(p.first, false));
	maps += field("last", mapCell(p.last, false));
	maps += field("most favved", mapCell(p.mostFavved, true));
	maps += field("favs", app::thousandsOf(p.favs));
	maps += field("average favs", fraction(p.favs, p.maps));
	Box mapping = makeBox("Mapping", maps, 2);
	mapping.cls = "form summary";
	page.middle.push_back(mapping);
	addSideBoxes(page, site, data);
	return page;
}

// -- the scores function -------------------------------------------------------

namespace {

const char* const kTypeTitles[3] = {"Level", "Episode", "Story"};

// The tabs a type has in a mode (0 solo, 1 coop, -1 both; race has no
// scores), labelled by the codes they hold: the levels' every tab;
// episodes not solo's secret ones (?, ! and ?! / !?: levels played one by
// one); stories solo's intro, N++, legacy and ultimate only. (The
// fixture's: docs/database.md.)
std::vector<std::pair<int, std::string>> scoreTabs(scores::Board board, int mode)
{
	auto has = [board](int m, int tab) {
		const bool secret = m == 0 && (tab == 3 || tab == 5 || tab == 6);
		return board == scores::Board::Level || (board == scores::Board::Episode && !secret) ||
			(board == scores::Board::Story && m == 0 && !secret);
	};
	std::vector<std::pair<int, std::string>> out;
	for (int tab = 0; tab <= 6; tab++) {
		std::string label;
		for (const Tab& t : tabs()) {
			if (t.tab == tab && t.mode < 2 && (mode < 0 || t.mode == mode) && has(t.mode, tab)) {
				label += (label.empty() ? "" : " / ") + std::string(t.prefixes);
			}
		}
		if (!label.empty()) {
			out.push_back({tab, label});
		}
	}
	return out;
}

std::string checkbox(const char* name, bool on, const char* label)
{
	// The hidden field first: a ticked box's value comes after it and wins.
	return std::string("<label><input form=\"scores\" type=\"hidden\" name=\"") + name + "\" value=\"0\">"
		"<input form=\"scores\" type=\"checkbox\" name=\"" + name + "\" value=\"1\" id=\"scores-" + name + "\"" +
		(on ? " checked" : "") + "> " + label + "</label>";
}

Box scoresFormBox(const ScoreQuery& q)
{
	std::string rows;
	std::string types = "<select form=\"scores\" name=\"type\" id=\"scores-type\">";
	for (scores::Board b : {scores::Board::Level, scores::Board::Episode, scores::Board::Story}) {
		types += option(scores::boardInfo(b).name, scores::boardInfo(b).name, b == q.board);
	}
	rows += field("type", types + "</select>");
	std::string modes = "<select form=\"scores\" name=\"mode\" id=\"scores-mode\">" + option("", "any", q.mode < 0) +
		option("solo", "solo", q.mode == 0) + option("coop", "coop", q.mode == 1) + "</select>";
	rows += field("mode", modes);
	// The tab list follows the type and the mode (site.js: data-tabs).
	std::string table = "{";
	bool firstType = true;
	for (scores::Board b : {scores::Board::Level, scores::Board::Episode, scores::Board::Story}) {
		table += std::string(firstType ? "" : ",") + "\"" + scores::boardInfo(b).name + "\":{";
		firstType = false;
		for (int m = -1; m < 2; m++) {
			table += std::string(m < 0 ? "" : ",") + "\"" + (m < 0 ? "any" : modeName(m)) + "\":[";
			bool first = true;
			for (const auto& [tab, label] : scoreTabs(b, m)) {
				table += std::string(first ? "" : ",") + "[\"" + std::to_string(tab) + "\",\"" + label + "\"]";
				first = false;
			}
			table += "]";
		}
		table += "}";
	}
	table += "}";
	std::string tabs = "<select form=\"scores\" name=\"tab\" id=\"scores-tab\" data-tabs=\"" + escape(table) + "\">" +
		option("", "any", q.tab < 0);
	bool listed = false;
	for (const auto& [tab, label] : scoreTabs(q.board, q.mode)) {
		tabs += option(std::to_string(tab), label, tab == q.tab);
		listed = listed || tab == q.tab;
	}
	if (q.tab >= 0 && !listed) {
		tabs += option(std::to_string(q.tab), tabLabel(q.mode, q.tab), true); // (asked for, though it has none)
	}
	rows += field("tab", tabs + "</select>");
	auto number = [](const char* name, int64_t v, const char* placeholder, const char* max) {
		return std::string("<input form=\"scores\" type=\"number\" name=\"") + name + "\" min=\"0\" max=\"" + max +
			"\" placeholder=\"" + placeholder + "\" value=\"" + (v >= 0 ? std::to_string(v) : std::string()) + "\">";
	};
	rows += field("ranks", number("rank_min", q.rankMin, "0th", "999999999") + " to " +
		number("rank_max", q.rankMax, "any", "999999999") + " <span class=\"dim\">(ranked runs only)</span>");
	rows += field("player", number("player", q.player, "player id", "4294967295"));
	rows += field("include", checkbox("obsolete", q.obsolete, "obsolete runs") + " " +
		checkbox("blacklisted", q.blacklisted, "blacklisted players"));
	rows += "<tr><td></td><td><form id=\"scores\" action=\"/scores\" method=\"get\"></form>"
		"<button form=\"scores\" type=\"submit\">show</button></td></tr>\n";
	Box b = makeBox("Scores", rows, 2);
	b.cls = "form";
	return b;
}

std::string scoreLink(const std::string& query, const std::string& more)
{
	const std::string all = query + (query.empty() || more.empty() ? "" : "&") + more;
	return "/scores" + (all.empty() ? std::string() : "?" + all);
}

Box scoresListBox(const ScoreQuery& q, const ScoreBlock& block, uint64_t start, int pageSize)
{
	std::string body;
	for (const BoardRun& r : block.runs) {
		body += scoreRow(r, q.board);
	}
	const std::string query = scoreQueryString(q);
	const std::string title = std::string(kTypeTitles[static_cast<int>(q.board)]) + " runs, newest first";
	// Without the script: a block per page, links to the newest, the newer
	// and the older (the replay ids are the cursors).
	auto at = [&query](const std::string& more, const char* label, bool on) {
		return on ? "<a href=\"" + escape(scoreLink(query, more)) + "\">" + label + "</a> "
				  : std::string("<a class=\"off\">") + label + "</a> ";
	};
	const uint64_t from = block.from;
	const bool newer = from > 0 && !block.runs.empty(), older = block.more && !block.runs.empty();
	std::string pager = at("", "first", from > 0) +
		at(newer ? "from=" + std::to_string(from - kScoreBlock) + "&after=" + std::to_string(block.runs.front().id) : "",
			"prev", newer) +
		"<span>" + (block.runs.empty() ? std::string("none") : app::thousandsOf(from + 1) + "-" +
			app::thousandsOf(from + block.runs.size())) + "</span> " +
		at(older ? "from=" + std::to_string(from + kScoreBlock) + "&before=" + std::to_string(block.runs.back().id) : "",
			"next", older);
	Box b;
	b.own = true;
	b.id = "scores-list";
	b.cls = "results board";
	b.rows = "<thead>\n<tr><th colspan=\"8\">" + escape(title) + "</th></tr>\n<tr class=\"columns\" data-src=\"/scores/block\" "
		"data-count=\"/scores/count\" data-query=\"" + escape(query) + "\" data-from=\"" + std::to_string(from) +
		"\" data-start=\"" + std::to_string(start) + "\" data-more=\"" + (block.more ? "1" : "0") + "\" data-block=\"" +
		std::to_string(kScoreBlock) + "\" data-offset=\"" + std::to_string(kScoreMaxOffset) + "\" data-cap=\"" +
		std::to_string(kScoreCountCap) + "\" data-page=\"" + std::to_string(pageSize) +
		"\"><th>rank</th><th>replay</th><th>" + scores::boardInfo(q.board).name + "</th><th>player</th><th>score</th>"
		"<th>frames</th><th>gold</th><th>date</th></tr>\n</thead>\n<tbody>\n" + body +
		"</tbody>\n<tfoot><tr><td colspan=\"8\" class=\"bar pager\">" + pager + "</td></tr></tfoot>\n";
	return b;
}

} // namespace

Page scoresPage(const Site& site, const SideData& data, const ScoreQuery& query, const std::string& error,
	const ScoreBlock* block, uint64_t start, int pageSize)
{
	Page page;
	page.title = "scores";
	page.current = "/scores"; // (the bar's function)
	page.middle.push_back(scoresFormBox(query));
	if (!error.empty()) {
		page.status = 400;
		page.middle.push_back(makeBox("Scores", row(cell(escape(error))), 1));
	} else if (block != nullptr) {
		page.middle.push_back(scoresListBox(query, *block, start, pageSize));
	}
	addSideBoxes(page, site, data);
	return page;
}

std::string scoresBlock(const ScoreBlock& block, scores::Board board)
{
	std::string html = "<table data-from=\"" + std::to_string(block.from) + "\" data-more=\"" + (block.more ? "1" : "0") +
		"\"><tbody>\n";
	for (const BoardRun& r : block.runs) {
		html += scoreRow(r, board);
	}
	return html + "</tbody></table>\n";
}

// -- the campaign's lists ------------------------------------------------------

namespace {

const char* const kCampaignPlurals[3] = {"levels", "episodes", "stories"};

// A (mode, tab)'s prefix ("SI", "?! / !?").
std::string tabPrefix(int mode, int tab)
{
	for (const Tab& t : tabs()) {
		if (t.mode == mode && t.tab == tab) {
			return t.prefixes;
		}
	}
	return std::to_string(tab);
}

// The modes `pairs` (a type's (mode, tab)s) has, in order.
std::vector<int> modesOf(const std::vector<std::pair<int, int>>& pairs)
{
	std::vector<int> modes;
	for (const auto& [mode, tab] : pairs) {
		if (std::find(modes.begin(), modes.end(), mode) == modes.end()) {
			modes.push_back(mode);
		}
	}
	return modes;
}

// A mode's tabs (any mode's: -1) in `pairs`, with their labels ("SI / CI").
std::vector<std::pair<int, std::string>> tabsOf(const std::vector<std::pair<int, int>>& pairs, int mode)
{
	std::vector<std::pair<int, std::string>> out;
	for (int tab = 0; tab <= 6; tab++) {
		std::string label;
		for (const auto& [m, t] : pairs) {
			if (t == tab && (mode < 0 || m == mode)) {
				label += (label.empty() ? "" : " / ") + tabPrefix(m, t);
			}
		}
		if (!label.empty()) {
			out.push_back({tab, label});
		}
	}
	return out;
}

// Per mode (and "any"), its tabs: {"any":[["0","SI / CI"],...],"solo":...}
// (site.js fills the tab list from it as the mode changes).
std::string tabChoicesJson(const std::vector<std::pair<int, int>>& pairs)
{
	std::vector<int> modes = modesOf(pairs);
	modes.insert(modes.begin(), -1);
	std::string table = "{";
	for (int m : modes) {
		table += std::string(table.size() > 1 ? "," : "") + "\"" + (m < 0 ? "any" : modeName(m)) + "\":[";
		bool first = true;
		for (const auto& [tab, label] : tabsOf(pairs, m)) {
			table += std::string(first ? "" : ",") + "[\"" + std::to_string(tab) + "\",\"" + label + "\"]";
			first = false;
		}
		table += "]";
	}
	return table + "}";
}

// The mode select (any, the modes `pairs` has) of form `form`.
std::string modeSelect(const char* form, const std::vector<std::pair<int, int>>& pairs, int mode)
{
	std::string html = std::string("<select form=\"") + form + "\" name=\"mode\" id=\"campaign-mode\">" +
		option("", "any", mode < 0);
	for (int m : modesOf(pairs)) {
		html += option(modeName(m), modeName(m), mode == m);
	}
	return html + "</select>";
}

// The tab select (any, the mode's tabs) of form `form`, with the choices
// for site.js (data-tabs).
std::string tabSelect(const char* form, const std::vector<std::pair<int, int>>& pairs, int mode, int tab,
	const std::string& choices)
{
	std::string html = std::string("<select form=\"") + form + "\" name=\"tab\" id=\"campaign-tab\" data-tabs=\"" +
		escape(choices) + "\">" + option("", "any", tab < 0);
	bool listed = false;
	for (const auto& [t, label] : tabsOf(pairs, mode)) {
		html += option(std::to_string(t), label, t == tab);
		listed = listed || t == tab;
	}
	if (tab >= 0 && !listed) {
		html += option(std::to_string(tab), tabLabel(mode, tab), true); // (asked for, though it has none)
	}
	return html + "</select>";
}

Box campaignFormBox(const CampaignQuery& q, const std::vector<std::pair<int, int>>& pairs)
{
	const std::string kind = kCampaignPlurals[static_cast<int>(q.board)];
	std::string rows = field("mode", modeSelect("campaign", pairs, q.mode)) +
		field("tab", tabSelect("campaign", pairs, q.mode, q.tab, tabChoicesJson(pairs)));
	rows += "<tr><td></td><td><form id=\"campaign\" action=\"/" + kind + "\" method=\"get\"></form>"
		"<button form=\"campaign\" type=\"submit\">show</button></td></tr>\n";
	std::string title = kind;
	title[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(title[0])));
	Box b = makeBox(title, rows, 2);
	b.cls = "form";
	return b;
}

Box campaignListBox(const CampaignQuery& q, const std::vector<CampaignBoard>& boards, int pageSize)
{
	const bool level = q.board == scores::Board::Level;
	const char* path = boardPath(q.board);
	std::string body;
	uint64_t scores = 0, gold = 0, unknown = 0;
	const std::string none = "<span class=\"dim\">none</span>";
	for (const CampaignBoard& b : boards) {
		scores += b.scores;
		gold += b.gold.value_or(0);
		unknown += b.gold ? 0 : 1;
		const std::string code = escape(b.code);
		body += "<tr>" + numberCell(b.id) + "<td data-v=\"" + std::to_string(b.mode) + "\">" +
			(b.mode >= 0 && b.mode < 3 ? kModeTitles[b.mode] : "?") + "</td><td data-v=\"" + std::to_string(b.mode * 10 + b.tab) +
			"\">" + escape(tabPrefix(b.mode, b.tab)) + "</td>";
		// The board's page from its name (a level's) or its code (the others').
		body += level ? "<td class=\"nowrap\">" + code + "</td><td>" + link(path, b.id, escape(b.name)) + "</td>"
			: "<td class=\"nowrap\">" + link(path, b.id, code) + "</td>";
		// (Episodes and stories: the cleanliness between the 0th and its
		// player; unknown ones sort below every value.)
		const std::string clean = level ? std::string() : b.cleanliness ? "<td class=\"n\" data-v=\"" +
			std::to_string(*b.cleanliness) + "\">" + scoreText(*b.cleanliness) + "</td>" : "<td class=\"n\" data-v=\"-999999999\">"
			"<span class=\"dim\">" + std::string(b.zeroth ? "unknown" : "none") + "</span></td>";
		const std::string deaths = q.board != scores::Board::Story ? std::string() : b.zeroth && b.zeroth->deaths ?
			"<td class=\"n\" data-v=\"" + std::to_string(*b.zeroth->deaths) + "\">" + std::to_string(*b.zeroth->deaths) + "</td>" :
			"<td class=\"n\" data-v=\"-1\"><span class=\"dim\">" + std::string(b.zeroth ? "unknown" : "none") + "</span></td>";
		if (b.zeroth) {
			body += "<td class=\"n\" data-v=\"" + std::to_string(b.zeroth->score) + "\"><a href=\"" +
				scorePath(q.board, b.zeroth->runId) + "\">" + scoreText(b.zeroth->score) + "</a></td>" + clean + deaths + "<td>" +
				playerLink(b.zeroth->playerId, b.zeroth->player) + "</td>";
		} else {
			body += "<td class=\"n\" data-v=\"-1\">" + none + "</td>" + clean + deaths + "<td data-v=\"\">" + none + "</td>";
		}
		body += numberCell(b.scores) + (b.gold ? numberCell(*b.gold) : "<td class=\"n\" data-v=\"-1\"><span class=\"dim\">"
			"unknown</span></td>") + "</tr>\n";
	}
	// (Numbers' headers at the right, as their cells.)
	const std::string heads = head("ID", true, "n") + head("mode", true) + head("tab", true) + head("code", false) +
		(level ? head("name", false) : std::string()) + head("0th", true, "n") +
		(level ? std::string() : head("cleanliness", true, "n")) +
		(q.board == scores::Board::Story ? head("deaths", true, "n") : std::string()) + head("player", false) +
		head("scores", true, "n") + head("gold", true, "n");
	const int columns = q.board == scores::Board::Story ? 10 : 9; // (levels: a name; the others: a cleanliness; stories: deaths)
	std::string title = app::thousandsOf(boards.size()) + " " + (boards.size() == 1 ? (level ? std::string("level")
		: q.board == scores::Board::Episode ? std::string("episode") : std::string("story")) :
		std::string(kCampaignPlurals[static_cast<int>(q.board)]));
	if (!boards.empty()) {
		title += ": " + app::thousandsOf(scores) + " scores, " + app::thousandsOf(gold) + " gold" +
			(unknown == 0 ? std::string() : " (" + app::thousandsOf(unknown) + " unknown)");
	}
	Box b;
	b.own = true;
	b.id = "campaign-list";
	b.cls = "results paged";
	b.rows = "<thead>\n<tr><th colspan=\"" + std::to_string(columns) + "\">" + escape(title) +
		"</th></tr>\n<tr class=\"columns\" data-page=\"" + std::to_string(pageSize) + "\">" + heads + "</tr>\n</thead>\n<tbody>\n" +
		(boards.empty() ? "<tr><td colspan=\"" + std::to_string(columns) + "\" class=\"dim\">None there.</td></tr>\n" : body) +
		"</tbody>\n";
	return b;
}

} // namespace

Page campaignPage(const Site& site, const SideData& data, const CampaignQuery& query, const std::string& error,
	const std::vector<std::pair<int, int>>& pairs, const std::vector<CampaignBoard>* boards, int pageSize)
{
	Page page;
	const std::string kind = kCampaignPlurals[static_cast<int>(query.board)];
	page.title = kind;
	page.current = "/" + kind;
	page.middle.push_back(campaignFormBox(query, pairs));
	if (!error.empty()) {
		Box b = makeBox(page.title, "<tr><td>" + escape(error) + "</td></tr>\n", 1);
		b.cls = "results";
		page.middle.push_back(b);
		page.status = 400;
	} else if (boards != nullptr) {
		page.middle.push_back(campaignListBox(query, *boards, pageSize));
	}
	addSideBoxes(page, site, data);
	return page;
}

// -- the server-sorted lists (the players, the userlevels) ----------------------

namespace {

struct ListHead {
	const char* label;
	bool numeric;
};

// A list sorted on the server and paged in blocks (site.js: setUpBoard):
// the title row with the total, the columns' headers (each a link to the
// list sorted by it; the current one's turns the order), the block's
// rows from place `from`, links to the other blocks without the script.
Box sortedListBox(const char* id, const char* cls, const std::string& title, const std::string& path,
	const std::vector<SortColumn>& columns, const std::vector<ListHead>& heads, const ListOrder& order,
	const std::string& body, uint64_t total, uint64_t from, uint64_t start, int pageSize, unsigned block, const char* empty)
{
	const std::string query = listOrderString(columns, order);
	const std::string self = path + "?" + query;
	std::string headers;
	for (size_t i = 0; i < heads.size(); i++) {
		ListOrder to;
		to.sort = static_cast<int>(i);
		to.descending = order.sort == to.sort ? !order.descending : !columns[i].ascendingFirst;
		const std::string mark = order.sort == to.sort ? (order.descending ? "desc" : "asc") : "";
		const std::string headCls = std::string(heads[i].numeric ? "n" : "") + (heads[i].numeric && !mark.empty() ? " " : "") + mark;
		headers += "<th" + (headCls.empty() ? std::string() : " class=\"" + headCls + "\"") + "><a href=\"" +
			escape(path + "?" + listOrderString(columns, to)) + "\">" + heads[i].label + "</a></th>";
	}
	auto at = [&self](uint64_t place, const char* label, bool on) {
		return on ? "<a href=\"" + escape(self + "&from=" + std::to_string(place)) + "\">" + label + "</a> "
				  : std::string("<a class=\"off\">") + label + "</a> ";
	};
	const uint64_t n = total;
	const uint64_t last = n == 0 ? 0 : (n - 1) / block * block;
	const std::string pager = at(0, "first", from > 0) + at(from >= block ? from - block : 0, "prev", from > 0) + "<span>" +
		(n == 0 ? std::string("none") : app::thousandsOf(from + 1) + "-" + app::thousandsOf(std::min<uint64_t>(n, from + block)) +
			" of " + app::thousandsOf(n)) + "</span> " + at(from + block, "next", from + block < n) + at(last, "last", from < last);
	const std::string span = std::to_string(heads.size());
	Box b;
	b.own = true;
	b.id = id;
	b.cls = cls;
	b.rows = "<thead>\n<tr><th colspan=\"" + span + "\">" + escape(title) + ": " + app::thousandsOf(n) + "</th></tr>\n"
		"<tr class=\"columns\" data-src=\"" + escape(path + "/block?" + query) + "\" data-total=\"" + std::to_string(n) +
		"\" data-from=\"" + std::to_string(from) + "\" data-start=\"" + std::to_string(start) + "\" data-block=\"" +
		std::to_string(block) + "\" data-page=\"" + std::to_string(pageSize) + "\">" + headers + "</tr>\n</thead>\n<tbody>\n" +
		(n == 0 ? "<tr><td colspan=\"" + span + "\" class=\"dim\">" + empty + "</td></tr>\n" : body) +
		"</tbody>\n<tfoot><tr><td colspan=\"" + span + "\" class=\"bar pager\">" + pager + "</td></tr></tfoot>\n";
	return b;
}

// Such a list's page without one: the error (400), or none (503).
Page listErrorPage(const Site& site, const SideData& data, const char* title, const char* current, const std::string& error)
{
	Page page;
	page.title = current + 1;
	page.current = current;
	Box b = makeBox(title, "<tr><td>" + escape(error.empty() ? std::string("No list.") : error) + "</td></tr>\n", 1);
	b.cls = "results";
	page.middle.push_back(b);
	page.status = error.empty() ? 503 : 400;
	addSideBoxes(page, site, data);
	return page;
}

template <typename Row, typename Render>
std::string listBlock(const std::vector<Row>& rows, uint64_t total, uint64_t from, Render render)
{
	std::string html = "<table data-total=\"" + std::to_string(total) + "\" data-from=\"" + std::to_string(from) +
		"\"><tbody>\n";
	for (size_t i = 0; i < rows.size(); i++) {
		html += render(rows[i], from + i);
	}
	return html + "</tbody></table>\n";
}

} // namespace

// -- the players ---------------------------------------------------------------

namespace {

std::string playerListRow(const PlayerRow& p, uint64_t place)
{
	auto when = [](const std::string& t) {
		return t.empty() ? std::string("<td class=\"dim\">never</td>") : dateCell(t);
	};
	// The counts link as the player's page does: their best runs in the
	// scores function, their maps in the search (none: no link).
	const std::string id = std::to_string(p.id);
	auto link = [](const std::string& href, uint64_t n, const char* title) {
		return n == 0 ? std::string("0") : "<a href=\"" + href + "\" title=\"" + title + "\">" + app::thousandsOf(n) + "</a>";
	};
	return "<tr data-rank=\"" + std::to_string(place) + "\"><td class=\"n\">" + signedId(p.id) + "</td><td>" +
		playerLink(p.id, p.name) + "</td><td class=\"n\">" +
		link("/scores?player=" + id + "&amp;obsolete=0" + (p.blacklisted ? "&amp;blacklisted=1" : ""), p.scores,
			"their best runs, by type in the scores function") + "</td><td class=\"n\">" +
		app::thousandsOf(p.userlevelScores) + "</td><td class=\"n\">" +
		link("/search?in=userlevels&amp;author=" + id, p.maps, "their maps") + "</td>" + when(p.first) + when(p.last) + "</tr>\n";
}

} // namespace

Page playersListPage(const Site& site, const SideData& data, const PlayerListQuery& q, const std::string& error,
	const std::vector<PlayerRow>* rows, uint64_t total, uint64_t from, uint64_t start, int pageSize)
{
	if (!error.empty() || rows == nullptr) {
		return listErrorPage(site, data, "Players", "/players", error);
	}
	Page page;
	page.title = "players";
	page.current = "/players";
	std::string body;
	for (size_t i = 0; i < rows->size(); i++) {
		body += playerListRow((*rows)[i], from + i);
	}
	page.middle.push_back(sortedListBox("players-list", "results board players", "Players", "/players", playerListColumns(),
		{{"ID", true}, {"name", false}, {"scores", true}, {"userlevel scores", true}, {"maps", true}, {"first seen", false},
			{"last seen", false}},
		playerListOrder(q), body, total, from, start, pageSize, kPlayerBlock, "No player archived yet."));
	addSideBoxes(page, site, data);
	return page;
}

std::string playersBlock(const std::vector<PlayerRow>& rows, uint64_t total, uint64_t from)
{
	return listBlock(rows, total, from, playerListRow);
}

// -- the userlevels ------------------------------------------------------------

namespace {

std::string userlevelListRow(const UserlevelRow& u, uint64_t place)
{
	const std::string author = u.author && !u.author->empty() ? escape(*u.author)
		: "<span class=\"dim\">player " + signedId(u.authorId) + "</span>";
	return "<tr data-rank=\"" + std::to_string(place) + "\"><td class=\"n\">" + std::to_string(u.id) + "</td><td>" +
		modeName(u.mode) + "</td><td><a href=\"/userlevel/" + std::to_string(u.id) + "\">" + escape(u.name) +
		"</a></td><td><a href=\"/search?in=userlevels&amp;author=" + std::to_string(u.authorId) + "\" title=\"their maps\">" +
		author + "</a></td><td class=\"n\">" + app::thousandsOf(u.favs) + "</td><td class=\"n\">" + app::thousandsOf(u.scores) +
		"</td><td class=\"n\">" + (u.gold ? app::thousandsOf(*u.gold) : std::string("<span class=\"dim\" title=\"no map\">-</span>")) +
		"</td>" + dateCell(u.date) + "</tr>\n";
}

} // namespace

Page userlevelsListPage(const Site& site, const SideData& data, const ListOrder& order, const std::string& error,
	const std::vector<UserlevelRow>* rows, uint64_t total, uint64_t from, uint64_t start, int pageSize)
{
	if (!error.empty() || rows == nullptr) {
		return listErrorPage(site, data, "Userlevels", "/userlevels", error);
	}
	Page page;
	page.title = "userlevels";
	page.current = "/userlevels";
	std::string body;
	for (size_t i = 0; i < rows->size(); i++) {
		body += userlevelListRow((*rows)[i], from + i);
	}
	page.middle.push_back(sortedListBox("userlevels-list", "results board userlevels", "Userlevels", "/userlevels",
		userlevelListColumns(),
		{{"ID", true}, {"mode", false}, {"name", false}, {"author", false}, {"favs", true}, {"scores", true}, {"gold", true},
			{"date", false}},
		order, body, total, from, start, pageSize, kUserlevelBlock, "No userlevel in the database yet."));
	addSideBoxes(page, site, data);
	return page;
}

std::string userlevelsBlock(const std::vector<UserlevelRow>& rows, uint64_t total, uint64_t from)
{
	return listBlock(rows, total, from, userlevelListRow);
}

// -- the spreads ---------------------------------------------------------------

namespace {

const char* const kSpreadTypes[3] = {"levels", "episodes", "stories"};

// "Largest 0th to 1st spreads, with ties: solo levels in SI".
std::string spreadTitle(const SpreadQuery& q)
{
	std::string s = std::string(q.smallest ? "Smallest " : "Largest ") + ordinal(static_cast<uint64_t>(q.rankMin)) + " to " +
		ordinal(static_cast<uint64_t>(q.rankMax)) + " spreads" + (q.ties ? ", with ties" : "") + ": " +
		(q.mode >= 0 ? std::string(modeName(q.mode)) + " " : std::string("every mode's ")) + kSpreadTypes[static_cast<int>(q.board)];
	if (q.tab >= 0) {
		s += " in " + tabLabel(q.mode, q.tab);
	}
	return s;
}

std::string spreadRow(const SpreadList& list, size_t i)
{
	const Spread& s = list.spreads[i];
	const bool level = list.query.board == scores::Board::Level;
	const char* path = boardPath(list.query.board);
	// (The ranks: tied ranks with ties.)
	const std::string tip = scoreText(s.high) + " (" + ordinal(s.highRank) + ") to " + scoreText(s.low) + " (" +
		ordinal(s.lowRank) + "), " + std::to_string(s.runs) + " runs";
	return "<tr data-rank=\"" + std::to_string(i) + "\"><td class=\"n\">" + std::to_string(i) + "</td><td>" +
		(s.mode >= 0 && s.mode < 3 ? kModeTitles[s.mode] : "?") + "</td><td>" + escape(tabPrefix(s.mode, s.tab)) + "</td>" +
		(level ? "<td class=\"nowrap\">" + escape(s.code) + "</td><td>" + link(path, s.board, escape(s.name)) + "</td>"
			: "<td class=\"nowrap\">" + link(path, s.board, escape(s.code)) + "</td>") +
		"<td class=\"n\" title=\"" + escape(tip) + "\">" + scoreText(s.spread()) + "</td></tr>\n";
}

Box spreadsFormBox(const SpreadQuery& q, const std::map<scores::Board, std::vector<std::pair<int, int>>>& pairs)
{
	auto radio = [](const char* name, const char* value, bool on, const char* label) {
		return std::string("<label><input form=\"spreads\" type=\"radio\" name=\"") + name + "\" value=\"" + value + "\"" +
			(on ? " checked" : "") + "> " + label + "</label>";
	};
	auto number = [](const char* name, int64_t v) {
		return std::string("<input form=\"spreads\" type=\"number\" name=\"") + name + "\" min=\"0\" max=\"999999999\" value=\"" +
			std::to_string(v) + "\">";
	};
	// Per type, per mode (and any), the tabs (site.js refills the mode and
	// tab lists as the type and mode change: data-tabs).
	std::string table = "{";
	std::string typeSelect = "<select form=\"spreads\" name=\"type\" id=\"campaign-type\">";
	const std::vector<std::pair<int, int>> none;
	for (scores::Board b : {scores::Board::Level, scores::Board::Episode, scores::Board::Story}) {
		const auto it = pairs.find(b);
		table += std::string(table.size() > 1 ? "," : "") + "\"" + scores::boardInfo(b).name + "\":" +
			tabChoicesJson(it == pairs.end() ? none : it->second);
		typeSelect += option(scores::boardInfo(b).name, kSpreadTypes[static_cast<int>(b)], q.board == b);
	}
	table += "}";
	const auto it = pairs.find(q.board);
	const std::vector<std::pair<int, int>>& own = it == pairs.end() ? none : it->second;
	std::string rows = field("type", typeSelect + "</select>");
	rows += field("mode", modeSelect("spreads", own, q.mode));
	rows += field("tab", tabSelect("spreads", own, q.mode, q.tab, table));
	rows += field("ranks", number("rank_min", q.rankMin) + " to " + number("rank_max", q.rankMax) +
		" <span class=\"dim\">(fewer runs: to the last)</span>");
	rows += field("ties", radio("ties", "0", !q.ties, "without") + " " + radio("ties", "1", q.ties, "with") +
		" <span class=\"dim\">(with: by tied rank)</span>");
	rows += field("order", radio("order", "largest", !q.smallest, "largest") + " " +
		radio("order", "smallest", q.smallest, "smallest"));
	rows += "<tr><td></td><td><form id=\"spreads\" action=\"/spreads\" method=\"get\"></form>"
		"<button form=\"spreads\" type=\"submit\">show</button></td></tr>\n";
	Box b = makeBox("Spreads", rows, 2);
	b.cls = "form";
	return b;
}

Box spreadsListBox(const SpreadList& list, uint64_t from, uint64_t start, int pageSize)
{
	const bool level = list.query.board == scores::Board::Level;
	const int columns = level ? 6 : 5;
	const uint64_t n = list.spreads.size();
	std::string body;
	for (uint64_t i = from; i < n && i < from + kRankingBlock; i++) {
		body += spreadRow(list, static_cast<size_t>(i));
	}
	const std::string query = spreadQueryString(list.query);
	const std::string self = "/spreads?" + query;
	// Without the script: a block per page, links to the others.
	auto at = [&self](uint64_t place, const char* label, bool on) {
		return on ? "<a href=\"" + escape(self + "&from=" + std::to_string(place)) + "\">" + label + "</a> "
				  : std::string("<a class=\"off\">") + label + "</a> ";
	};
	const uint64_t last = n == 0 ? 0 : (n - 1) / kRankingBlock * kRankingBlock;
	const uint64_t shown = std::min<uint64_t>(n, from + kRankingBlock);
	const std::string pager = at(0, "first", from > 0) + at(from >= kRankingBlock ? from - kRankingBlock : 0, "prev", from > 0) +
		"<span>" + (n == 0 ? std::string("none") : app::thousandsOf(from + 1) + "-" + app::thousandsOf(shown) + " of " +
			app::thousandsOf(n)) + "</span> " + at(from + kRankingBlock, "next", from + kRankingBlock < n) +
		at(last, "last", from < last);
	const char* one = level ? "level" : list.query.board == scores::Board::Episode ? "episode" : "story";
	std::string title = spreadTitle(list.query) + ": " + app::thousandsOf(n) + " " + (n == 1 ? one :
		kSpreadTypes[static_cast<int>(list.query.board)]);
	if (list.boards > n) {
		title += " (" + app::thousandsOf(list.boards - n) + " with fewer than two runs in the range left out)";
	}
	Box b;
	b.own = true;
	b.id = "spreads-list";
	b.cls = "results board spreads";
	b.rows = "<thead>\n<tr><th colspan=\"" + std::to_string(columns) + "\">" + escape(title) + " <span class=\"dim\">(as of " +
		utcTime(list.computedAt).substr(11) + ")</span></th></tr>\n<tr class=\"columns\" data-src=\"/spreads/block?" +
		escape(query) + "\" data-total=\"" + std::to_string(n) + "\" data-from=\"" + std::to_string(from) + "\" data-start=\"" +
		std::to_string(start) + "\" data-block=\"" + std::to_string(kRankingBlock) + "\" data-page=\"" + std::to_string(pageSize) +
		"\"><th class=\"n\">#</th><th>mode</th><th>tab</th><th>code</th>" + (level ? "<th>name</th>" : "") +
		"<th class=\"n\">spread</th></tr>\n</thead>\n<tbody>\n" +
		(n == 0 ? "<tr><td colspan=\"" + std::to_string(columns) + "\" class=\"dim\">No board has two runs there.</td></tr>\n"
			: body) +
		"</tbody>\n<tfoot><tr><td colspan=\"" + std::to_string(columns) + "\" class=\"bar pager\">" + pager + "</td></tr></tfoot>\n";
	return b;
}

} // namespace

Page spreadsPage(const Site& site, const SideData& data, const SpreadQuery& query, const std::string& error,
	const std::map<scores::Board, std::vector<std::pair<int, int>>>& pairs, const SpreadList* list, uint64_t from,
	uint64_t start, int pageSize)
{
	Page page;
	page.title = "spreads";
	page.current = "/spreads";
	page.middle.push_back(spreadsFormBox(query, pairs));
	if (!error.empty()) {
		Box b = makeBox("Spreads", "<tr><td>" + escape(error) + "</td></tr>\n", 1);
		b.cls = "results";
		page.middle.push_back(b);
		page.status = 400;
	} else if (list != nullptr) {
		page.middle.push_back(spreadsListBox(*list, from, start, pageSize));
	}
	addSideBoxes(page, site, data);
	return page;
}

std::string spreadsBlock(const SpreadList& list, uint64_t from, unsigned count)
{
	std::string html = "<table data-total=\"" + std::to_string(list.spreads.size()) + "\" data-from=\"" + std::to_string(from) +
		"\"><tbody>\n";
	for (uint64_t i = from; i < list.spreads.size() && i < from + count; i++) {
		html += spreadRow(list, static_cast<size_t>(i));
	}
	return html + "</tbody></table>\n";
}

// -- the maxes -----------------------------------------------------------------

namespace {

const char* const kMaxTypes[4] = {"levels", "episodes", "stories", "userlevels"};

// "solo levels in SI", "every mode's userlevels".
std::string maxBoards(const MaxQuery& q)
{
	std::string s = (q.mode >= 0 ? std::string(modeName(q.mode)) + " " : std::string("every mode's ")) +
		kMaxTypes[static_cast<int>(q.board)];
	if (q.tab >= 0) {
		s += " in " + tabLabel(q.mode, q.tab);
	}
	return s;
}

std::string maxRow(const MaxList& list, size_t i)
{
	const Max& m = list.maxes[i];
	const scores::Board board = list.query.board;
	const char* path = boardPath(board);
	std::string row = "<tr data-rank=\"" + std::to_string(i) + "\"><td class=\"n\">" + std::to_string(i) + "</td><td class=\"n\">" +
		std::to_string(m.board) + "</td><td>" + (m.mode >= 0 && m.mode < 3 ? kModeTitles[m.mode] : "?") + "</td>";
	if (board == scores::Board::Userlevel) {
		row += "<td>" + link(path, m.board, escape(m.name)) + "</td>";
	} else if (board == scores::Board::Level) {
		row += "<td>" + escape(tabPrefix(m.mode, m.tab)) + "</td><td class=\"nowrap\">" + escape(m.code) + "</td><td>" +
			link(path, m.board, escape(m.name)) + "</td>";
	} else {
		row += "<td>" + escape(tabPrefix(m.mode, m.tab)) + "</td><td class=\"nowrap\">" + link(path, m.board, escape(m.code)) + "</td>";
	}
	return row + "<td class=\"n\" title=\"" + std::to_string(m.ties) + " runs at " + scoreText(m.score) + "\">" +
		app::thousandsOf(m.ties) + "</td></tr>\n";
}

int maxColumns(scores::Board board)
{
	return board == scores::Board::Level ? 7 : board == scores::Board::Userlevel ? 5 : 6;
}

Box maxesFormBox(const MaxQuery& q, const std::map<scores::Board, std::vector<std::pair<int, int>>>& pairs)
{
	// Per type, per mode (and any), the tabs (site.js refills the mode and
	// tab lists as the type and mode change: data-tabs; the userlevels have
	// modes, no tabs).
	std::string table = "{";
	std::string typeSelect = "<select form=\"maxes\" name=\"type\" id=\"campaign-type\">";
	const std::vector<std::pair<int, int>> none;
	for (scores::Board b : {scores::Board::Level, scores::Board::Episode, scores::Board::Story, scores::Board::Userlevel}) {
		const auto it = pairs.find(b);
		table += std::string(table.size() > 1 ? "," : "") + "\"" + scores::boardInfo(b).name + "\":" +
			tabChoicesJson(it == pairs.end() ? none : it->second);
		typeSelect += option(scores::boardInfo(b).name, kMaxTypes[static_cast<int>(b)], q.board == b);
	}
	table += "}";
	const auto it = pairs.find(q.board);
	const std::vector<std::pair<int, int>>& own = it == pairs.end() ? none : it->second;
	std::string rows = field("type", typeSelect + "</select>");
	rows += field("mode", modeSelect("maxes", own, q.mode));
	rows += field("tab", tabSelect("maxes", own, q.mode, q.tab, table));
	rows += field("player", "<input form=\"maxes\" type=\"text\" name=\"player\" inputmode=\"numeric\" pattern=\"-?[0-9]{1,10}\" "
		"maxlength=\"11\" placeholder=\"an ID\" value=\"" + (q.player ? signedId(*q.player) : std::string()) +
		"\"> <span class=\"dim\">(only the maxes they have not tied)</span>");
	rows += "<tr><td></td><td><form id=\"maxes\" action=\"/maxes\" method=\"get\"></form>"
		"<button form=\"maxes\" type=\"submit\">show</button></td></tr>\n";
	Box b = makeBox("Maxes", rows, 2);
	b.cls = "form";
	return b;
}

Box maxesListBox(const MaxList& list, uint64_t from, uint64_t start, int pageSize)
{
	const scores::Board board = list.query.board;
	const int columns = maxColumns(board);
	const uint64_t n = list.maxes.size();
	std::string body;
	for (uint64_t i = from; i < n && i < from + kRankingBlock; i++) {
		body += maxRow(list, static_cast<size_t>(i));
	}
	const std::string query = maxQueryString(list.query);
	const std::string self = "/maxes?" + query;
	// Without the script: a block per page, links to the others.
	auto at = [&self](uint64_t place, const char* label, bool on) {
		return on ? "<a href=\"" + escape(self + "&from=" + std::to_string(place)) + "\">" + label + "</a> "
				  : std::string("<a class=\"off\">") + label + "</a> ";
	};
	const uint64_t last = n == 0 ? 0 : (n - 1) / kRankingBlock * kRankingBlock;
	const uint64_t shown = std::min<uint64_t>(n, from + kRankingBlock);
	const std::string pager = at(0, "first", from > 0) + at(from >= kRankingBlock ? from - kRankingBlock : 0, "prev", from > 0) +
		"<span>" + (n == 0 ? std::string("none") : app::thousandsOf(from + 1) + "-" + app::thousandsOf(shown) + " of " +
			app::thousandsOf(n)) + "</span> " + at(from + kRankingBlock, "next", from + kRankingBlock < n) +
		at(last, "last", from < last);
	// "Maxes of solo levels in SI that <player> has not tied: 180 levels".
	std::string who;
	if (list.query.player) {
		const uint32_t id = *list.query.player;
		who = " that " + playerLink(id, list.player) + " has not tied";
	}
	const char* one = board == scores::Board::Level ? "level" : board == scores::Board::Episode ? "episode"
		: board == scores::Board::Story ? "story" : "userlevel";
	const std::string title = "Maxes of " + escape(maxBoards(list.query)) + who + ": " + app::thousandsOf(n) + " " +
		(n == 1 ? one : kMaxTypes[static_cast<int>(board)]) + " with " + std::to_string(list.query.minTies) + " or more ties";
	const std::string span = std::to_string(columns);
	std::string heads = "<th class=\"n\">#</th><th class=\"n\">ID</th><th>mode</th>";
	heads += board == scores::Board::Userlevel ? "<th>name</th>"
		: board == scores::Board::Level ? "<th>tab</th><th>code</th><th>name</th>" : "<th>tab</th><th>code</th>";
	heads += "<th class=\"n\" title=\"the runs tied for 0th\">ties</th>";
	Box b;
	b.own = true;
	b.id = "maxes-list";
	b.cls = "results board maxes";
	b.rows = "<thead>\n<tr><th colspan=\"" + span + "\">" + title + " <span class=\"dim\">(as of " +
		utcTime(list.computedAt).substr(11) + ")</span></th></tr>\n<tr class=\"columns\" data-src=\"/maxes/block?" +
		escape(query) + "\" data-total=\"" + std::to_string(n) + "\" data-from=\"" + std::to_string(from) + "\" data-start=\"" +
		std::to_string(start) + "\" data-block=\"" + std::to_string(kRankingBlock) + "\" data-page=\"" + std::to_string(pageSize) +
		"\">" + heads + "</tr>\n</thead>\n<tbody>\n" +
		(n == 0 ? "<tr><td colspan=\"" + span + "\" class=\"dim\">" + (list.query.player ? "None they have not tied."
			: "No 0th tied that many times there.") + "</td></tr>\n" : body) +
		"</tbody>\n<tfoot><tr><td colspan=\"" + span + "\" class=\"bar pager\">" + pager + "</td></tr></tfoot>\n";
	return b;
}

} // namespace

Page maxesPage(const Site& site, const SideData& data, const MaxQuery& query, const std::string& error,
	const std::map<scores::Board, std::vector<std::pair<int, int>>>& pairs, const MaxList* list, uint64_t from,
	uint64_t start, int pageSize)
{
	Page page;
	page.title = "maxes";
	page.current = "/maxes";
	page.middle.push_back(maxesFormBox(query, pairs));
	std::string message = error;
	if (message.empty() && list != nullptr && list->query.player && !list->playerKnown) {
		message = "There is no player " + signedId(*list->query.player) + " in the database.";
	}
	if (!message.empty()) {
		Box b = makeBox("Maxes", "<tr><td>" + escape(message) + "</td></tr>\n", 1);
		b.cls = "results";
		page.middle.push_back(b);
		page.status = error.empty() ? 404 : 400;
	} else if (list != nullptr) {
		page.middle.push_back(maxesListBox(*list, from, start, pageSize));
	}
	addSideBoxes(page, site, data);
	return page;
}

std::string maxesBlock(const MaxList& list, uint64_t from, unsigned count)
{
	std::string html = "<table data-total=\"" + std::to_string(list.maxes.size()) + "\" data-from=\"" + std::to_string(from) +
		"\"><tbody>\n";
	for (uint64_t i = from; i < list.maxes.size() && i < from + count; i++) {
		html += maxRow(list, static_cast<size_t>(i));
	}
	return html + "</tbody></table>\n";
}

// -- the rankings --------------------------------------------------------------

namespace {

const char* const kRankingLabels[5] = {"count", "gold", "points", "average rank", "total score"};
const char* const kRankingModes[4] = {"solo", "coop", "race", "hardcore"};

std::string rankingInput(const char* type, const char* name, const std::string& value, bool on, const std::string& label,
	const char* id = nullptr)
{
	return std::string("<label><input form=\"rankings\" type=\"") + type + "\" name=\"" + name + "\" value=\"" +
		escape(value) + "\"" + (id != nullptr ? std::string(" id=\"") + id + "\"" : std::string()) + (on ? " checked" : "") +
		"> " + escape(label) + "</label>";
}

// The ranks counted, in words: "0th", "top 20", "5th to 9th", "20th and
// below"; "" for any.
std::string rankRangeText(int64_t lo, int64_t hi)
{
	const int64_t from = std::max<int64_t>(lo, 0);
	if (hi < 0) {
		return from == 0 ? std::string() : ordinal(static_cast<uint64_t>(from)) + " and below";
	}
	if (from == hi) {
		return ordinal(static_cast<uint64_t>(hi));
	}
	return from == 0 ? "top " + std::to_string(hi + 1) : ordinal(static_cast<uint64_t>(from)) + " to " +
		ordinal(static_cast<uint64_t>(hi));
}

// "0th count, with ties: solo levels and episodes in SI, S".
std::string rankingTitle(const RankingQuery& q)
{
	std::string kind;
	if (q.kind == RankingKind::Count) {
		const std::string range = rankRangeText(q.rankMin, q.rankMax);
		kind = range.empty() ? "Count" : range + " count";
	} else {
		kind = kRankingLabels[static_cast<int>(q.kind)];
	}
	kind[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(kind[0])));
	if (q.ties) {
		kind += ", with ties";
	}
	auto list = [](const std::vector<std::string>& items) {
		std::string s;
		for (size_t i = 0; i < items.size(); i++) {
			s += (i == 0 ? "" : i + 1 == items.size() ? " and " : ", ") + items[i];
		}
		return s;
	};
	std::vector<std::string> modes, types, tabNames;
	for (int m : q.modes) {
		modes.push_back(kRankingModes[m]);
	}
	for (scores::Board b : q.types) {
		types.push_back(b == scores::Board::Level ? "levels" : b == scores::Board::Episode ? "episodes"
			: b == scores::Board::Story ? "stories" : "userlevels");
	}
	for (const auto& [mode, tab] : q.tabs) {
		tabNames.push_back(tabKey(mode, tab));
	}
	std::string what = (modes.empty() ? std::string("every mode") : list(modes)) + " " +
		(types.empty() ? std::string("boards") : list(types));
	if (!tabNames.empty()) {
		what += " in " + list(tabNames);
	}
	return kind + ": " + what;
}

// The header's yardstick: the most a player can have, or the community's.
std::string rankingMost(const Ranking& r)
{
	const RankingQuery& q = r.query;
	switch (q.kind) {
	case RankingKind::Count: return "most possible: " + app::thousandsOf(r.boards) + " (a run per board)";
	case RankingKind::Gold:
		return "most possible: " + app::thousandsOf(r.gold) + (r.boardsWithoutGold == 0 ? std::string()
			: " (" + app::thousandsOf(r.boardsWithoutGold) + " boards whose gold is unknown left out)");
	case RankingKind::Points: return "most possible: " + app::thousandsOf(20 * r.boards) + " (20 per board)";
	case RankingKind::AverageRank:
		return "best possible: 0.00 (players with " + app::thousandsOf(r.minRuns) + (r.minRuns == 1 ? " run" : " runs") +
			" or more)";
	case RankingKind::Score: {
		RankedPlayer total;
		total.sum = r.communityTotal;
		return "community total: " + rankingValueText(total, RankingKind::Score) + " (the boards' 0ths)";
	}
	}
	return "";
}

std::string rankingRow(const Ranking& r, size_t i, const std::map<uint32_t, std::string>& names)
{
	const RankedPlayer& p = r.players[i];
	const auto name = names.find(p.player);
	const std::optional<std::string> shown = name == names.end() ? std::nullopt : std::optional<std::string>(name->second);
	const uint32_t tied = i < r.tied.size() ? r.tied[i] : static_cast<uint32_t>(i);
	std::string rank = tied != i ? "<td class=\"n\" title=\"tied: the same as the " + ordinal(tied) + "\">" + ordinal(i) + "</td>"
		: "<td class=\"n\">" + ordinal(i) + "</td>";
	std::string tip;
	if (r.query.kind == RankingKind::AverageRank || r.query.kind == RankingKind::Points) {
		tip = " title=\"" + app::thousandsOf(p.runs) + (p.runs == 1 ? " run" : " runs") + "\"";
	}
	return "<tr data-rank=\"" + std::to_string(i) + "\">" + rank + "<td>" + playerLink(p.player, shown) + "</td><td class=\"n\"" +
		tip + ">" + rankingValueText(p, r.query.kind) + "</td></tr>\n";
}

Box rankingsFormBox(const RankingQuery& q, const Ranking* r)
{
	std::string rows;
	std::string kinds;
	for (int i = 0; i < 5; i++) {
		kinds += rankingInput("radio", "ranking", rankingKindName(static_cast<RankingKind>(i)), static_cast<int>(q.kind) == i,
			kRankingLabels[i]) + " ";
	}
	rows += field("ranking", kinds);
	// Rows for some kinds only (site.js shows them as the kind changes).
	auto only = [](const char* kinds, const char* label, const std::string& html) {
		return std::string("<tr data-kinds=\"") + kinds + "\"><td class=\"label\">" + label + "</td><td>" + html + "</td></tr>\n";
	};
	auto number = [](const char* name, int64_t v, const std::string& placeholder) {
		return std::string("<input form=\"rankings\" type=\"number\" name=\"") + name + "\" min=\"0\" max=\"999999999\" "
			"placeholder=\"" + escape(placeholder) + "\" value=\"" + (v >= 0 ? std::to_string(v) : std::string()) + "\">";
	};
	const bool count = q.kind == RankingKind::Count;
	rows += only("count", "ranks", number("rank_min", count ? q.rankMin : 0, "0th") + " to " +
		number("rank_max", count ? q.rankMax : 0, "any"));
	rows += only("count points average_rank", "ties", rankingInput("radio", "ties", "0", !q.ties, "without") + " " +
		rankingInput("radio", "ties", "1", q.ties, "with") + " <span class=\"dim\">(with: by tied rank, a tie sharing "
		"the best place)</span>");
	rows += only("average_rank", "at least", number("min_runs", q.minRuns, r != nullptr && r->query.kind ==
		RankingKind::AverageRank ? std::to_string(r->minRuns) : std::string("100")) + " runs <span class=\"dim\">(empty: "
		"the community's minimum for the selection)</span>");
	std::string modes;
	for (int m = 0; m < 4; m++) {
		modes += rankingInput("checkbox", "mode", kRankingModes[m], q.modes.count(m) > 0, kRankingModes[m]) + " ";
	}
	rows += field("mode", modes + "<span class=\"dim\">(none: every mode)</span>");
	std::string types;
	for (scores::Board b : {scores::Board::Level, scores::Board::Episode, scores::Board::Story, scores::Board::Userlevel}) {
		const std::string name = scores::boardInfo(b).name;
		types += rankingInput("checkbox", "type", name, q.types.count(b) > 0, b == scores::Board::Story ? "stories" : name + "s") +
			" ";
	}
	rows += field("type", types + "<span class=\"dim\">(none: every type)</span>");
	std::string tabRows;
	for (int m = 0; m < 3; m++) {
		std::string line = std::string("<span class=\"dim\">") + kRankingModes[m] + ":</span> ";
		for (const Tab& t : tabs()) {
			if (t.mode == m) {
				line += rankingInput("checkbox", "tab", tabKey(t.mode, t.tab), q.tabs.count({t.mode, t.tab}) > 0, t.prefixes) + " ";
			}
		}
		tabRows += (tabRows.empty() ? "" : "<br>") + line;
	}
	rows += field("tab", tabRows + "<br><span class=\"dim\">(none: every tab; a tab leaves userlevels out; stories go "
		"by their solo tab)</span>");
	rows += "<tr><td></td><td><form id=\"rankings\" action=\"/rankings\" method=\"get\"></form>"
		"<button form=\"rankings\" type=\"submit\">rank</button></td></tr>\n";
	Box b = makeBox("Rankings", rows, 2);
	b.cls = "form";
	b.id = "rankings-form";
	return b;
}

Box rankingsListBox(const Ranking& r, const std::map<uint32_t, std::string>& names, uint64_t from, uint64_t start, int pageSize)
{
	const uint64_t n = r.players.size();
	std::string body;
	for (uint64_t i = from; i < n && i < from + kRankingBlock; i++) {
		body += rankingRow(r, static_cast<size_t>(i), names);
	}
	const std::string query = rankingQueryString(r.query);
	const std::string self = "/rankings?" + query;
	// Without the script: a block per page, links to the others.
	auto at = [&self](uint64_t place, const char* label, bool on) {
		return on ? "<a href=\"" + escape(self + "&from=" + std::to_string(place)) + "\">" + label + "</a> "
				  : std::string("<a class=\"off\">") + label + "</a> ";
	};
	const uint64_t last = n == 0 ? 0 : (n - 1) / kRankingBlock * kRankingBlock;
	const uint64_t shown = std::min<uint64_t>(n, from + kRankingBlock);
	std::string pager = at(0, "first", from > 0) + at(from >= kRankingBlock ? from - kRankingBlock : 0, "prev", from > 0) +
		"<span>" + (n == 0 ? std::string("none") : app::thousandsOf(from + 1) + "-" + app::thousandsOf(shown) + " of " +
			app::thousandsOf(n)) + "</span> " + at(from + kRankingBlock, "next", from + kRankingBlock < n) +
		at(last, "last", from < last);
	const std::string title = rankingTitle(r.query) + ": " + app::thousandsOf(n) + (n == 1 ? " player" : " players") + "; " +
		rankingMost(r);
	const char* column = r.query.kind == RankingKind::Count ? "runs" : kRankingLabels[static_cast<int>(r.query.kind)];
	Box b;
	b.own = true;
	b.id = "ranking";
	b.cls = "results board ranking";
	b.rows = "<thead>\n<tr><th colspan=\"3\">" + escape(title) + " <span class=\"dim\">(as of " +
		utcTime(r.computedAt).substr(11) + ")</span></th></tr>\n<tr class=\"columns\" data-src=\"/rankings/block?" +
		escape(query) + "\" data-total=\"" + std::to_string(n) + "\" data-from=\"" + std::to_string(from) +
		"\" data-start=\"" + std::to_string(start) + "\" data-block=\"" + std::to_string(kRankingBlock) + "\" data-page=\"" +
		std::to_string(pageSize) + "\"><th>rank</th><th>player</th><th class=\"n\">" + column + "</th></tr>\n</thead>\n<tbody>\n" +
		(n == 0 ? "<tr><td colspan=\"3\" class=\"dim\">No player has a run there.</td></tr>\n" : body) +
		"</tbody>\n<tfoot><tr><td colspan=\"3\" class=\"bar pager\">" + pager + "</td></tr></tfoot>\n";
	return b;
}

} // namespace

Page rankingsPage(const Site& site, const SideData& data, const RankingQuery& query, const std::string& error,
	const Ranking* ranking, const std::map<uint32_t, std::string>& names, uint64_t from, uint64_t start, int pageSize)
{
	Page page;
	page.title = "rankings";
	page.current = "/rankings";
	page.middle.push_back(rankingsFormBox(query, ranking));
	if (!error.empty()) {
		Box b = makeBox("Rankings", "<tr><td>" + escape(error) + "</td></tr>\n", 1);
		b.cls = "results";
		page.middle.push_back(b);
		page.status = 400;
	} else if (ranking != nullptr) {
		page.middle.push_back(rankingsListBox(*ranking, names, from, start, pageSize));
	}
	addSideBoxes(page, site, data);
	return page;
}

std::string rankingsBlock(const Ranking& ranking, const std::map<uint32_t, std::string>& names, uint64_t from, unsigned count)
{
	std::string html = "<table data-total=\"" + std::to_string(ranking.players.size()) + "\" data-from=\"" +
		std::to_string(from) + "\"><tbody>\n";
	for (uint64_t i = from; i < ranking.players.size() && i < from + count; i++) {
		html += rankingRow(ranking, static_cast<size_t>(i), names);
	}
	return html + "</tbody></table>\n";
}

} // namespace web
