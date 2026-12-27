#pragma once

// The answer to query_levels and the searches (docs/protocol.md, "The
// level list"): a 0x30-byte header, a 0x2c-byte record per level, then each
// level's block (size, entity count, the zlib-compressed level).

#include <cstdint>
#include <string>
#include <vector>

namespace levels {

struct ListedLevel {
	uint32_t id = 0;
	uint32_t authorId = 0;
	std::string authorName;  // the record's 16 bytes, up to a NUL (may be cut, not cleaned)
	int32_t favCount = 0;    // record +0x18: the ++ count
	std::string published;   // "YYYY-MM-DD HH:MM:00" (UTC)
	std::string title;       // from the level's header (+0x1e, up to a NUL within 0x81 bytes; not cleaned)
	bool titleFull = false;  // the title fills the 0x81 bytes (no NUL): perhaps cut there
	// (The game shows only a title's first 0x20 bytes: userLevelQueryCallback.)
	int mode = -1;           // from the level's header (+0x04)
	uint16_t entityCount = 0;
	std::string mapData;     // the zlib stream as sent
	uint32_t inflatedSize = 0;
};

struct LevelList {
	std::string date;        // when the server made it, "YYYY-MM-DD HH:MM:00"
	uint32_t count = 0;
	int32_t page = 0;
	int32_t type = 0;
	uint32_t source = 0;
	uint32_t mode = 0;
	int32_t lifetime = 0;
	std::vector<ListedLevel> levels;
};

// Parses and checks a list (every level inflated once to read its header
// and check its size). False with `error` set when it is malformed.
bool parseLevelList(const std::string& body, LevelList& list, std::string& error);

// "YYYY-MM-DD-HH:MM" as "YYYY-MM-DD HH:MM:00"; false if it is not that.
bool serverDate(const char* sixteen, std::string& out);

} // namespace levels
