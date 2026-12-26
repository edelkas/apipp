#pragma once

// The built-in level files' text format (NPP/Levels/*.txt), as
// LevelQueryCache::loadBuiltInLevelsFromTextFile reads it (TextLevels.cpp).
#include "../physics/LevelData.h"

namespace text_levels {
// The level files are N's text format: "$title#" and 8 characters, then the
// level as hex digit pairs (low nibble first) up to the next '#' or the end:
// 966 tiles, then for each of the 28 old entity types a big-endian count and
// that many records of LEVEL_DATA_TYPE_SIZES[type] bytes. Tables from the
// binary (static in each file that includes them).
const int kOldEntityTypes = 28;
const int LEVEL_DATA_TYPE_SIZES[kOldEntityTypes] = { // 0x04b4ffd0
	2, 2, 2, 4, 3, 5, 5, 3, 3, 4, 4, 4, 4, 2, 2, 2, 2, 3, 2, 2, 4, 2, 2, 4, 2, 2, 2, 2,
};
const unsigned char MAP_LEVEL_DATA_TO_ENEMY_TYPE[kOldEntityTypes] = { // 0x04b50040
	0, 1, 2, 3, 5, 6, 8, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30,
};
// The old types whose records carry an orientation byte, and those that
// also carry a parameter byte (the record sizes again, as the second pass
// reads them). Types 3, 5 and 6 are doors and switches, read on their own.
const unsigned int kOldTypesWithOrientation = 0x921ff8;
const unsigned int kOldTypesWithParam = 0x901e68;
const int kOldExitDoor = 3;   // an exit door and its switch: 4 bytes
const int kOldLockedDoor = 5; // a locked door and its switch: 5 bytes
const int kOldTrapDoor = 6;   // a trap door and its switch: 5 bytes
// The new types of the switches the doors get.
const unsigned char kExitSwitch = 4;
const unsigned char kLockedDoorSwitch = 7;
const unsigned char kTrapDoorSwitch = 9;

// '0'..'9', 'A'..'F' and 'a'..'f'; anything else is 0. 0x04b50140
int hexDigit(char c);

// One level of the text: its title, and its data (to the next '#' or end).
struct TextLevel {
	const char* title;
	const char* titleEnd;
	const char* data;
	const char* end;
};

// The level whose '$' is at `dollar`.
TextLevel textLevelAt(const char* dollar);
// The next '$' from `at`, or null at the end of the text.
const char* nextLevel(const char* at);
// Hex digit pairs, low nibble first, into `out`.
void decodeLevel(const TextLevel& level, unsigned char* out);
unsigned int bigEndian16(const unsigned char* p);
// The entity records a decoded level makes (doors with switches make two).
unsigned int countRecords(const unsigned char* level);
// The decoded level's entities into `records` (which start empty) and its
// counts into `level`; returns the records written.
unsigned int readEntities(const unsigned char* data, RawLevelData& level, LevelDataEntity* records);
} // namespace text_levels
