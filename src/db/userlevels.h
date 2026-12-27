#pragma once

// Userlevels from level lists: new ones added with their map data, known
// ones updated only where a field changed (updated_at then set), their
// authors' names followed (players.h).

#include "connection.h"
#include "levels/level_list.h"
#include "players.h"

namespace db {

struct PageStats {
	int added = 0;     // new userlevels
	int changed = 0;   // known ones with a field changed
	int unchanged = 0;
	int skipped = 0;   // ids below the userlevel threshold (official levels)
	int mapsAdded = 0; // map_data rows added
	NameStats names;
};

// Stores one list (the caller holds the transaction). firstId: ids below
// are official levels and are skipped.
void storeLevelList(Connection& c, const levels::LevelList& list, unsigned int firstId, PageStats& stats);

} // namespace db
