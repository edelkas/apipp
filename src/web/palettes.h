#pragma once

// The game's palettes, as baked into it (npp/rsblsb/BakedPalettes.h, synced
// from the reconstruction): 123 palettes, each 35 swatches of colours. A
// colour in the game is a swatch and an index ("BACKGROUND" 2: the play
// area's background), the same in every palette; the web pages take theirs
// the same way ([web.colors], docs/web.md).

#include <cstdint>
#include <string>
#include <vector>

namespace web {

struct Rgb {
	uint8_t r = 0, g = 0, b = 0;
};

int paletteCount();
// The palette's name ("vasquez"), "" when out of range.
std::string paletteName(int palette);
// The palette's index by name (exact, then ignoring case), -1 if none.
int paletteIndex(const std::string& name);
// The swatches' names, in the game's order.
std::vector<std::string> swatchNames();
// How many colours a swatch has, -1 for an unknown swatch.
int swatchSize(const std::string& swatch);
// A colour; false for an unknown palette or swatch, or an index out of range.
bool paletteColour(int palette, const std::string& swatch, int index, Rgb& out);
// "#8c9487"
std::string cssColour(const Rgb& c);

} // namespace web
