#pragma once

// The pages' decor (docs/web.md, "The decor"): the game's entities drawn
// from web/sprites.svg (a community sprite sheet, built in), coloured by
// the visitor's palette. The sheet's sprites are <g id="..."> groups in its
// <defs>, their colours CSS variables (set in its :root, vasquez's); here
// each sprite becomes inline markup with classes instead of the sheet's
// style attributes (the pages allow no inline styles), and the variables
// are set per palette in the theme (themeCss).

#include <string>
#include <utility>
#include <vector>

namespace web {

// The decor a visitor chose (the "decor" cookie): none, drawn still, or
// moving as in the game (the default).
enum class Decor { None, Static, Dynamic };
const char* decorName(Decor d); // "none", "static", "dynamic"
// From a name; false for none of those.
bool parseDecor(const std::string& name, Decor& out);

// The sprite `id`'s markup (its group's children, styles as classes), ""
// when the sheet has none by that id.
std::string spriteMarkup(const std::string& id);
// A sprite as an inline <svg>: viewBox `box` ("-22 -22 44 44": one tile
// around the sprite's centre), with `attributes` (id, class).
std::string spriteSvg(const std::string& id, const std::string& box, const std::string& attributes);

// The theme's part: the sheet's colour variables, those the game has as
// palette colours (decorColours) from `palette`, the others as the sheet
// sets them; then a rule for each class the sprites' markup uses.
std::string decorCss(int palette);

// The sheet's variables taken from the game's palettes: variable, swatch,
// index (matched to vasquez, the sheet's own colours).
struct DecorColour {
	const char* variable;
	const char* swatch;
	int index;
};
const std::vector<DecorColour>& decorColours();

} // namespace web
