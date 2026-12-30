#pragma once

// A level's map as stored (map_data: the level block, zlib-compressed;
// docs/protocol.md, "The level list"): inflated, its entities counted, and
// written as the editor's own file (the profile's "levels" folder:
// UnpublishedLevels.cpp in the reconstruction).

#include <array>
#include <cstdint>
#include <string>

namespace levels {

const int kEntityTypes = 40;

// The stored zlib stream inflated to the level block: false (with `error`)
// when it does not inflate, or is shorter than its counts say.
bool inflateMap(const std::string& zlib, std::string& block, std::string& error);

// The block's 40 per-type counts (+0x476). By the block's rule a locked or
// trap door (6, 8) counts its switch with it, and the switch types (7, 9)
// count none.
std::array<uint16_t, kEntityTypes> entityCounts(const std::string& block);

// The counts in words, in the game's type order, with the game's names
// (localization.txt's ENTITY_NAME_*): "1 ninja, 3 mines, 4 gold, 1 exit
// door, 1 exit switch". "" for none.
std::string describeEntities(const std::array<uint16_t, kEntityTypes>& counts);

// The editor's file for a block: u32 the version (6), u32 the file's size,
// then the block (readUnpublishedLevel checks both).
std::string editorFile(const std::string& block);

// The name the editor would give the file: the title, with < > : " / \ | ?
// * (FileSystem::fixPathString) and control characters as _; "Untitled"
// for none.
std::string editorFileName(const std::string& title);

} // namespace levels
