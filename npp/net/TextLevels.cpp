// The built-in levels' text format, as LevelQueryCache::loadBuiltInLevelsFromTextFile
// (0x04b4ffd0's tables, hexDigit 0x04b50140; the rest inlined there) reads
// it. Split out of LevelQueryCache.cpp (where these were file-local) so
// that the headless leaderboard runner (src/headless) decodes the level
// files with the same code. RECON: the helpers' names.
#include "TextLevels.h"

#include <cstdint>

namespace text_levels {
// '0'..'9', 'A'..'F' and 'a'..'f'; anything else is 0. 0x04b50140
int hexDigit(char c)
{
	unsigned int i = static_cast<unsigned int>(c - '0');
	if (i > 0x36) {
		return 0;
	}
	if (i <= 9) {
		return static_cast<int>(i);
	}
	if (i >= 0x11 && i <= 0x16) {
		return static_cast<int>(i - 0x11 + 10);
	}
	if (i >= 0x31) {
		return static_cast<int>(i - 0x31 + 10);
	}
	return 0;
}

// The level whose '$' is at `dollar`.
TextLevel textLevelAt(const char* dollar)
{
	TextLevel level;
	level.title = dollar + 1;
	const char* hash = level.title;
	while (*hash != 0 && *hash != '#') {
		hash++;
	}
	level.titleEnd = hash;
	// RECON: 8 characters after the '#' are skipped.
	level.data = hash + 9;
	level.end = level.data;
	while (*level.end != 0 && *level.end != '#') {
		level.end++;
	}
	return level;
}

// The next '$' from `at`, or null at the end of the text.
const char* nextLevel(const char* at)
{
	for (; *at != 0; at++) {
		if (*at == '$') {
			return at;
		}
	}
	return nullptr;
}

// Hex digit pairs, low nibble first, into `out`.
void decodeLevel(const TextLevel& level, unsigned char* out)
{
	unsigned int digits = static_cast<unsigned int>(static_cast<int>(reinterpret_cast<uintptr_t>(level.end)) -
		static_cast<int>(reinterpret_cast<uintptr_t>(level.data)));
	if (digits == 0) {
		return;
	}
	for (unsigned int i = 1;; i += 2) {
		*out++ = static_cast<unsigned char>(hexDigit(level.data[i - 1]) + (hexDigit(level.data[i]) << 4));
		if (i + 1 >= digits) {
			break;
		}
	}
}

unsigned int bigEndian16(const unsigned char* p)
{
	return static_cast<unsigned int>(p[0]) << 8 | p[1];
}

// The entity records a decoded level makes (doors with switches make two).
unsigned int countRecords(const unsigned char* level)
{
	const unsigned char* at = level + kLevelInnerColumns * kLevelInnerRows;
	unsigned int records = 0;
	for (int type = 0; type < kOldEntityTypes; type++) {
		unsigned int count = bigEndian16(at);
		records += count;
		at += LEVEL_DATA_TYPE_SIZES[type] * count + 2;
		if (type == kOldTrapDoor || type == kOldLockedDoor || type == kOldExitDoor) {
			records += count;
		}
	}
	return records;
}

// The decoded level's entities into `records` (which start empty) and its
// counts into `level`; returns the records written.
unsigned int readEntities(const unsigned char* data, RawLevelData& level, LevelDataEntity* records)
{
	const unsigned char* at = data + kLevelInnerColumns * kLevelInnerRows;
	unsigned int written = 0;
	for (int old = 0; old < kOldEntityTypes; old++) {
		unsigned short count = static_cast<unsigned short>(bigEndian16(at));
		at += 2;
		unsigned char type = MAP_LEVEL_DATA_TO_ENEMY_TYPE[old];
		level.entityCounts[type] = count;
		if (count != 0) {
			if (old == kOldLockedDoor) {
				for (int i = 0; i < count; i++, at += 5) {
					LevelDataEntity& door = records[written];
					door.type = type;
					door.x = at[0];
					door.y = at[1];
					door.orientation = at[2];
					level.entityCounts[kLockedDoorSwitch] = count;
					LevelDataEntity& doorSwitch = records[written + 1];
					doorSwitch.type = kLockedDoorSwitch;
					doorSwitch.x = at[3];
					doorSwitch.y = at[4];
					written += 2;
				}
			}
			else if (old == kOldExitDoor) {
				// The doors first, then their switches.
				for (int i = 0; i < count; i++, at += 4) {
					LevelDataEntity& door = records[written + i];
					door.type = type;
					door.x = at[0];
					door.y = at[1];
					LevelDataEntity& doorSwitch = records[written + count + i];
					doorSwitch.type = kExitSwitch;
					doorSwitch.x = at[2];
					doorSwitch.y = at[3];
				}
				written += count; // and the switches below
			}
			else {
				for (int i = 0; i < count; i++) {
					LevelDataEntity& entity = records[written++];
					entity.type = type;
					entity.x = at[0];
					entity.y = at[1];
					if (old == kOldTrapDoor) {
						entity.orientation = at[2];
						level.entityCounts[kTrapDoorSwitch] = count;
						LevelDataEntity& doorSwitch = records[written++];
						doorSwitch.type = kTrapDoorSwitch;
						doorSwitch.x = at[3];
						doorSwitch.y = at[4];
						at += 5;
						continue;
					}
					if (kOldTypesWithOrientation >> old & 1) {
						entity.orientation = at[2];
						at += 3;
					}
					else {
						at += 2;
					}
					if (kOldTypesWithParam >> old & 1) {
						entity.param = *at++;
					}
				}
			}
		}
		if (old == kOldExitDoor) {
			level.entityCounts[kExitSwitch] = count;
			written += count;
		}
	}
	return written;
}
} // namespace text_levels
