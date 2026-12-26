#pragma once

#include "../physics/LevelData.h"

// A level as stored in files and sent to the server (setupLevelBlockData,
// readAttractModeReplay): RawLevelData's header, tiles and per-type counts
// packed back to back, then the entity records.
const int kLevelBlockHeader = 0x000;  // RawLevelData +0x00, 0xb0 bytes
const int kLevelBlockTiles = 0x0b0;   // 966 tiles
const int kLevelBlockCounts = 0x476;  // 40 unsigned shorts
const int kLevelBlockRecords = 0x4c6; // 5-byte records

// The level's record count, doors with a switch (types 6 and 8) taking two.
// RECON: the binary sums the counts as signed shorts.
inline unsigned int countLevelRecords(const RawLevelData& level)
{
	unsigned int records = 0;
	for (int type = 0; type < kNumLevelEntityTypes; type++) {
		records += static_cast<short>(level.entityCounts[type]);
		if (type == 6 || type == 8) {
			records += static_cast<short>(level.entityCounts[type]);
		}
	}
	return records;
}

// Writes `prefix` (if not null, without its terminator) and the level's
// block to `out`; returns the bytes written. 0x04aa7d10
int setupLevelBlockData(const RawLevelData* level, unsigned char* out, const char* prefix);
