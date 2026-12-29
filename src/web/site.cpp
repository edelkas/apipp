#include "site.h"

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

std::string cell(const std::string& html, const char* cls = nullptr)
{
	return cls == nullptr ? "<td>" + html + "</td>" : std::string("<td class=\"") + cls + "\">" + html + "</td>";
}

std::string row(const std::string& cells, const char* cls = nullptr)
{
	return cls == nullptr ? "<tr>" + cells + "</tr>\n" : std::string("<tr class=\"") + cls + "\">" + cells + "</tr>\n";
}

// A player's name, or their id while the name is unknown.
std::string playerName(uint32_t id, const std::optional<std::string>& name)
{
	return name && !name->empty() ? escape(*name) : "<span class=\"dim\">player " + std::to_string(id) + "</span>";
}

Box latestScoresBox(const SideData& data)
{
	Box b{"Latest highscores", "", 3};
	if (!data.listsReady) {
		b.rows = row(cell("reading...", "dim") + cell("") + cell(""));
	} else if (data.scores.empty()) {
		b.rows = row(cell("none yet", "dim") + cell("") + cell(""));
	}
	for (const LatestScore& s : data.scores) {
		b.rows += row(cell(playerName(s.playerId, s.player)) + cell(escape(s.board), "nowrap") +
			cell(ordinal(s.rank), "n"));
	}
	return b;
}

Box latestUserlevelsBox(const SideData& data)
{
	Box b{"Latest userlevels", "", 2};
	if (!data.listsReady) {
		b.rows = row(cell("reading...", "dim") + cell(""));
	} else if (data.userlevels.empty()) {
		b.rows = row(cell("none yet", "dim") + cell(""));
	}
	for (const LatestUserlevel& u : data.userlevels) {
		b.rows += row(cell(escape(u.name)) + cell(playerName(u.authorId, u.author)));
	}
	return b;
}

Box searchBox()
{
	return Box{"Search",
		row(cell("<form class=\"search\" action=\"/search\" method=\"get\">"
				 "<input type=\"search\" name=\"q\" maxlength=\"64\" placeholder=\"a level or a player\" required>"
				 "<select name=\"in\"><option value=\"levels\">levels</option>"
				 "<option value=\"players\">players</option></select>"
				 "<button type=\"submit\">go</button></form>")),
		1};
}

Box statsBox(const Stats& s)
{
	Box b{"Stats", "", 2};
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

Box linksBox(const Site& site)
{
	std::string links;
	for (const app::Config::Web::Link& l : site.links) {
		links += "<a href=\"" + escape(l.url) + "\">" + escape(l.name) + "</a> ";
	}
	return Box{"Links", row(cell(links, "bar")), 1};
}

std::string renderBox(const Box& b)
{
	std::string html = "<table class=\"box\">\n<tr><th";
	if (b.columns > 1) {
		html += " colspan=\"" + std::to_string(b.columns) + "\"";
	}
	html += ">" + escape(b.title) + "</th></tr>\n" + b.rows + "</table>\n";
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
		{"/levels", "levels"},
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
	page.left.push_back(latestScoresBox(data));
	page.left.push_back(latestUserlevelsBox(data));
	page.right.push_back(searchBox());
	page.right.push_back(statsBox(data.stats));
	if (!site.links.empty()) {
		page.right.push_back(linksBox(site));
	}
}

Page homePage(const Site& site, const SideData& data)
{
	Page page;
	page.middle.push_back(Box{"Welcome to API++",
		row(cell("An archive of N++'s leaderboards: every run the official server has, with its replay, "
				 "checked by simulating it.")) +
			row(cell("Pick a function from the bar above.")),
		1});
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
	page.middle.push_back(Box{title, row(cell(escape(message))), 1});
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
	html += "</head>\n<body>\n<div id=\"logo\"><a href=\"/\">API++</a></div>\n<nav id=\"menu\">";
	for (const Function& f : functions()) {
		html += std::string("<a href=\"") + f.path + "\"" + (page.current == f.path ? " class=\"current\"" : "") +
			">" + f.name + "</a> ";
	}
	html += "</nav>\n<div id=\"columns\">\n";
	html += renderColumn("left", page.left);
	html += renderColumn("middle", page.middle);
	html += renderColumn("right", page.right);
	html += "</div>\n<footer>API++ " + escape(site.version) + "</footer>\n</body>\n</html>\n";
	return html;
}

std::string themeCss(const app::Config::Web& web, const Fonts& fonts)
{
	const int palette = paletteIndex(web.palette);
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
	return css;
}

} // namespace web
