#include "decor.h"

#include <map>

#include "web/palettes.h"

// web/sprites.svg, built in (cmake/embed.cmake).
extern const unsigned char apipp_web_sprites[];
extern const unsigned long apipp_web_sprites_size;

namespace web {

namespace {

struct Sheet {
	std::map<std::string, std::string> sprites;               // id: markup
	std::vector<std::pair<std::string, std::string>> colours; // the :root variables, in order: name, value
	std::vector<std::string> styles;                          // class dN: styles[N]
};

// `style="..."` attributes as classes (dN, the same for the same style).
std::string classesForStyles(const std::string& markup, std::vector<std::string>& styles)
{
	std::string out;
	size_t at = 0;
	const std::string open = "style=\"";
	while (true) {
		const size_t s = markup.find(open, at);
		const size_t e = s == std::string::npos ? s : markup.find('"', s + open.size());
		if (e == std::string::npos) {
			return out + markup.substr(at);
		}
		const std::string style = markup.substr(s + open.size(), e - s - open.size());
		size_t n = 0;
		while (n < styles.size() && styles[n] != style) {
			n++;
		}
		if (n == styles.size()) {
			styles.push_back(style);
		}
		out += markup.substr(at, s - at) + "class=\"d" + std::to_string(n) + "\"";
		at = e + 1;
	}
}

// Reads the sheet: its variables (":root { --name: #rrggbb; ... }") and the
// groups in its <defs> (<g id="name">...</g>; the sheet nests none).
Sheet readSheet()
{
	Sheet sheet;
	const std::string svg(reinterpret_cast<const char*>(apipp_web_sprites), apipp_web_sprites_size);
	const size_t root = svg.find(":root"), rootEnd = root == std::string::npos ? root : svg.find('}', root);
	if (rootEnd != std::string::npos) {
		const std::string block = svg.substr(root, rootEnd - root);
		size_t at = 0;
		while ((at = block.find("--", at)) != std::string::npos) {
			const size_t colon = block.find(':', at), semi = colon == std::string::npos ? colon : block.find(';', colon);
			if (semi == std::string::npos) {
				break;
			}
			const std::string name = block.substr(at, colon - at);
			const size_t v = block.find_first_not_of(" \t", colon + 1);
			sheet.colours.push_back({name, block.substr(v, semi - v)});
			at = semi + 1;
		}
	}
	const size_t defs = svg.find("<defs>"), defsEnd = svg.find("</defs>");
	if (defs == std::string::npos || defsEnd == std::string::npos) {
		return sheet;
	}
	size_t at = defs;
	const std::string open = "<g id=\"";
	while ((at = svg.find(open, at)) != std::string::npos && at < defsEnd) {
		const size_t idEnd = svg.find('"', at + open.size());
		const size_t inside = svg.find('>', idEnd) + 1;
		const size_t close = svg.find("</g>", inside);
		if (close == std::string::npos) {
			break;
		}
		sheet.sprites[svg.substr(at + open.size(), idEnd - at - open.size())] =
			classesForStyles(svg.substr(inside, close - inside), sheet.styles);
		at = close;
	}
	return sheet;
}

const Sheet& sheet()
{
	static const Sheet s = readSheet();
	return s;
}

} // namespace

const char* decorName(Decor d) { return d == Decor::None ? "none" : d == Decor::Static ? "static" : "dynamic"; }

bool parseDecor(const std::string& name, Decor& out)
{
	for (Decor d : {Decor::None, Decor::Static, Decor::Dynamic}) {
		if (name == decorName(d)) {
			out = d;
			return true;
		}
	}
	return false;
}

const std::vector<DecorColour>& decorColours()
{
	// Each the sheet's vasquez colour, found in the same place in the
	// game's vasquez (ENTITY_BAT is the deathball's).
	static const std::vector<DecorColour> colours = {
		{"--tiles-interior", "BACKGROUND", 0},
		{"--tiles-exterior", "BACKGROUND", 1},
		{"--tiles-background", "BACKGROUND", 2},
		{"--mine-exterior", "ENTITY_MINE", 0},
		{"--mine-interior", "ENTITY_MINE", 1},
		{"--gold-interior", "ENTITY_GOLD", 0},
		{"--gold-exterior", "ENTITY_GOLD", 1},
		{"--gold-shine", "ENTITY_GOLD", 2},
		{"--zap-drone-interior", "ENTITY_DRONE_ZAP", 0},
		{"--zap-drone-exterior", "ENTITY_DRONE_ZAP", 1},
		{"--chaser-drone-interior", "ENTITY_DRONE_CHASER", 0},
		{"--chaser-drone-exterior", "ENTITY_DRONE_CHASER", 1},
		{"--floorguard-interior", "ENTITY_FLOOR_GUARD", 0},
		{"--floorguard-eye", "ENTITY_FLOOR_GUARD", 1},
		{"--deathball-inner", "ENTITY_BAT", 0},
		{"--deathball-middle", "ENTITY_BAT", 1},
		{"--deathball-outer", "ENTITY_BAT", 2},
	};
	return colours;
}

std::string spriteMarkup(const std::string& id)
{
	auto it = sheet().sprites.find(id);
	return it == sheet().sprites.end() ? std::string() : it->second;
}

std::string spriteSvg(const std::string& id, const std::string& box, const std::string& attributes)
{
	const std::string markup = spriteMarkup(id);
	if (markup.empty()) {
		return "";
	}
	return "<svg " + attributes + " viewBox=\"" + box + "\" aria-hidden=\"true\" focusable=\"false\">" + markup + "</svg>";
}

std::string decorCss(int palette)
{
	std::string css = "/* The decor's colours (web/sprites.svg's variables; the game's palette where it has them). */\n:root {\n";
	for (const auto& [name, value] : sheet().colours) {
		std::string v = value;
		for (const DecorColour& d : decorColours()) {
			Rgb rgb;
			if (name == d.variable && paletteColour(palette, d.swatch, d.index, rgb)) {
				v = cssColour(rgb);
			}
		}
		css += "\t" + name + ": " + v + ";\n";
	}
	css += "}\n";
	for (size_t n = 0; n < sheet().styles.size(); n++) {
		css += "svg.sprite .d" + std::to_string(n) + " { " + sheet().styles[n] + " }\n";
	}
	return css;
}

} // namespace web
