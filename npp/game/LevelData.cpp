#include <cstring>

#include "../NppVersion.h"

#include "LevelBlock.h"

void RawLevelData::reset()
{
	std::memset(tiles, 0, sizeof(tiles));
	std::memset(entityCounts, 0, sizeof(entityCounts));
	id = -1;
	mode = 4;
	source = NPP_2026 ? 0x28 : 0x25; // none (RawLevelData::reset, dll 0x1050a330)
	authorId = -1;
	unknown10 = 0;
	date = rsblsb::SystemTime();
	std::memset(title, 0, sizeof(title));
	std::memset(authorName, 0, sizeof(authorName));
}

bool RawLevelData::verify() const
{
	return true;
}

int setupLevelBlockData(const RawLevelData* level, unsigned char* out, const char* prefix)
{
	unsigned char* block = out;
	if (prefix != nullptr) {
		int length = static_cast<int>(std::strlen(prefix));
		std::memcpy(block, prefix, static_cast<size_t>(length));
		block += length;
	}
	unsigned int records = countLevelRecords(*level);
	std::memcpy(block + kLevelBlockHeader, level, kLevelBlockTiles);
	std::memcpy(block + kLevelBlockTiles, level->tiles, sizeof(level->tiles));
	std::memcpy(block + kLevelBlockCounts, level->entityCounts, sizeof(level->entityCounts));
	size_t recordBytes = static_cast<size_t>(records) * sizeof(LevelDataEntity);
	std::memcpy(block + kLevelBlockRecords, level->entities, recordBytes);
	return static_cast<int>(block + kLevelBlockRecords + recordBytes - out);
}
