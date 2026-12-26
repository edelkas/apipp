#pragma once

#include "../NppVersion.h"
#include "../rsblsb/DVector2.h"
#include "../rsblsb/SystemTime.h"

// The level format the simulator loads (RawLevelData) and the options of a
// run (SimulatorOptions). Layouts from Simulator::load (0x04aba0e0),
// RawLevelData::reset (0x04aa7c60) and the Simulator constructor, which
// default-constructs the copy it keeps. RECON: member names.

// The eight compass directions, counter-clockwise from +x in screen space
// (y points down): (1, 0), (s, s), (0, 1), (-s, s), (-1, 0), (-s, -s),
// (0, -1), (s, -s) with s = sqrt(0.5). Level records give an entity's
// orientation as an index into it. 0x05b717a0 (Ghidra 0x05c717a0), filled by
// a static initializer.
extern const rsblsb::DVector2 MAP_DIR_TO_VEC[8];

// One entity of a level: 5 bytes. Positions are in units of a quarter cell
// (6 pixels).
struct LevelDataEntity {
	// An empty record (type 40, no entity). Observed in every array of them:
	// the static initializer of unpublished_level_entityData (0x04604550),
	// the new[] in LevelQueryCache's level parsing (0x04905db0) and
	// Editor's constructor and init.
	LevelDataEntity() : type(40), x(0), y(0), orientation(0), param(0) {}

	unsigned char type;        // EntityType_Enum
	unsigned char x;
	unsigned char y;
	unsigned char orientation; // MAP_DIR_TO_VEC index
	unsigned char param;       // drones: move type; dual laser: move type
};
NPP_LAYOUT_ASSERT(sizeof(LevelDataEntity) == 5, "record stride in Simulator::load");

const int kLevelInnerColumns = 42;
const int kLevelInnerRows = 23;
const int kNumLevelEntityTypes = 40; // size of the per-type count table

struct RawLevelData {
	// RECON: inlined in the Simulator constructor; the tiles, entities and
	// counts are left to reset() or a copy.
	RawLevelData() : id(-1), mode(4), source(NPP_2026 ? 0x28 : 0x25), authorId(-1), unknown10(0), date(), title(), authorName()
	{
	}

	// Back to an empty level: these defaults, no tiles, no entities (the
	// record pointer is kept). 0x04aa7c60 (src/game/LevelData.cpp)
	void reset();
	// Always true. 0x04aa7d00
	bool verify() const;

	// What a level list says about the level (LevelQueryCache fills these
	// from the server's records; the simulator does not read them). The
	// defaults are reset's. RECON: names; the episode and story entries of a
	// LevelQuery start with the same 0xb0 bytes.
	int id;                                                // +0x00 -1: none
	int mode;                                              // +0x04 GameMode_Enum, 4: none
	int source;                                            // +0x08 LevelSource_Enum of the list, none: 0x25 (2026: 0x28)
	int authorId;                                          // +0x0c -1: none
	int unknown10;                                         // +0x10 0; from the server's record
	rsblsb::SystemTime date;                               // +0x14 from the server's record
	char title[0x81];                                      // +0x1e RECON: size (up to authorName)
	char authorName[0x11];                                 // +0x9f
	unsigned char tiles[kLevelInnerColumns * kLevelInnerRows]; // +0xb0 TileType_Enum, row-major
	unsigned char pad476[0x478 - 0x476];
	// The entity records, grouped by type in EntityType_Enum order; doors
	// with a switch take two records (the door, then its switch).
	const LevelDataEntity* entities;                      // +0x478
	unsigned short entityCounts[kNumLevelEntityTypes];     // +0x480 records (not entities) per type
};
NPP_LAYOUT_ASSERT(sizeof(RawLevelData) == 0x4d0, "Simulator::load copies 0x4d0 bytes");

// How gold appears (SimulatorOptions::goldMode). RECON: names.
enum GoldMode_Enum {
	GOLD_MODE_ALL = 0,       // every gold piece from the start, never respawned
	GOLD_MODE_TIMED = 1,     // goldCount more every goldInterval seconds
	GOLD_MODE_KEEP_UP = 2,   // respawned to keep goldCount available
};

struct SimulatorOptions {
	int players[8];          // +0x00 nonzero: the player takes part
	int stomping;            // +0x20 a ninja landing on another kills it (deathmatch)
	int evilContactKills;    // +0x24 an evil ninja touching a good one kills it
	int goldMode;            // +0x28 GoldMode_Enum
	unsigned char pad2c[0x30 - 0x2c];
	double goldCount;        // +0x30
	double goldInterval;     // +0x38 seconds (GOLD_MODE_TIMED)
	int goldStartsDue;       // +0x40 the first timed spawn happens at once
	int unknown44;           // +0x44 GameManager::loadSimulator: 1 in a race or deathmatch. RECON: no reader found (load copies it with the rest)
};
NPP_LAYOUT_ASSERT(sizeof(SimulatorOptions) == 0x48, "Simulator::load copies 0x48 bytes");
