#pragma once

#include "String.h"

namespace rsblsb {
namespace colours {

// Header statics, as in the binary (LOCAL symbols, one copy per translation
// unit, filled in by each unit's static initializer; values read from the
// palette unit's, e.g. black at 0x055941b8 set at 0x01e2ea51 Rizin).
static const Colour black = {0, 0, 0, 255};
static const Colour white = {255, 255, 255, 255};
static const Colour grey = {128, 128, 128, 255};
static const Colour red = {255, 0, 0, 255};
static const Colour dark_red = {119, 0, 0, 255};
static const Colour green = {0, 255, 0, 255};
static const Colour dark_green = {0, 119, 0, 255};
static const Colour blue = {0, 0, 255, 255};
static const Colour pink = {255, 128, 255, 255};
static const Colour orange = {255, 128, 0, 255};
static const Colour cyan = {0, 255, 255, 255};
static const Colour yellow = {255, 255, 0, 255};
static const Colour none = {0, 0, 0, 0};
// RECON: COLOUR_ARRAY (12 colours, 48 bytes) is copied from the colours
// above through registers; its order is still to be read.

} // namespace colours

// What a cleared second target holds (Menu::render). A header static as the
// above: Menu's unit's copy is at 0x058c3b20, zeroed by the instruction at
// file offset 0x032efb11. RECON: which header declares it.
static const Colour NO_CHANNEL = {0, 0, 0, 0};
// The single channels (a channel shader's mask), in the same header: Editor.cc's
// unit's copies at 0x051b3d50 (red, green, blue, alpha, then NO_CHANNEL; the
// stores at 0x004b7b31-0x004b7ba1), then COLOUR_CHANNELS at 0x051b3d70.
static const Colour RED_CHANNEL = {255, 0, 0, 0};
static const Colour GREEN_CHANNEL = {0, 255, 0, 0};
static const Colour BLUE_CHANNEL = {0, 0, 255, 0};
static const Colour ALPHA_CHANNEL = {0, 0, 0, 255};

} // namespace rsblsb
