#include "level_list.h"

#include <cstring>

#include <zlib.h>

namespace levels {

namespace {

const size_t kHeaderSize = 0x30;
const size_t kRecordSize = 0x2c;
const uint32_t kMaxCount = 500;

// The inflated level: a 0xb0-byte header, 966 tiles, 40 counts, then
// 5-byte entities from 0x4c6.
const size_t kBlockRecords = 0x4c6;
const size_t kTitleOffset = 0x1e;
const size_t kTitleSize = 0x81;
const size_t kMaxInflated = kBlockRecords + 5 * 0x10000;

uint32_t u32(const std::string& s, size_t at)
{
	uint32_t v;
	std::memcpy(&v, s.data() + at, 4); // little-endian, as the server sends
	return v;
}

uint16_t u16(const std::string& s, size_t at)
{
	uint16_t v;
	std::memcpy(&v, s.data() + at, 2);
	return v;
}

std::string upToNul(const char* p, size_t size)
{
	size_t n = 0;
	while (n < size && p[n] != '\0') {
		n++;
	}
	return std::string(p, n);
}

} // namespace

bool serverDate(const char* d, std::string& out)
{
	// YYYY-MM-DD-HH:MM
	static const char kPattern[] = "dddd-dd-dd-dd:dd";
	for (int i = 0; i < 16; i++) {
		const bool digit = d[i] >= '0' && d[i] <= '9';
		if (kPattern[i] == 'd' ? !digit : d[i] != kPattern[i]) {
			return false;
		}
	}
	out = std::string(d, 10) + " " + std::string(d + 11, 5) + ":00";
	return true;
}

bool parseLevelList(const std::string& body, LevelList& list, std::string& error)
{
	list = LevelList();
	if (body.size() < kHeaderSize) {
		error = "a level list of " + std::to_string(body.size()) + " bytes (no header)";
		return false;
	}
	list.count = u32(body, 0x10);
	list.page = static_cast<int32_t>(u32(body, 0x14));
	list.type = static_cast<int32_t>(u32(body, 0x18));
	list.source = u32(body, 0x1c);
	list.mode = u32(body, 0x20);
	list.lifetime = static_cast<int32_t>(u32(body, 0x24));
	if (list.count > kMaxCount) {
		error = "a level list of " + std::to_string(list.count) + " levels";
		return false;
	}
	if (!serverDate(body.data(), list.date)) {
		if (list.count != 0) {
			error = "a level list with a bad date";
			return false;
		}
		list.date.clear(); // an unsupported source answers zeros
	}
	const size_t records = kHeaderSize;
	size_t block = records + kRecordSize * list.count;
	if (body.size() < block) {
		error = "a level list cut short in its records";
		return false;
	}
	std::string inflated(kMaxInflated, '\0');
	for (uint32_t i = 0; i < list.count; i++) {
		const size_t r = records + kRecordSize * i;
		ListedLevel level;
		level.id = u32(body, r + 0x00);
		level.authorId = u32(body, r + 0x04);
		level.authorName = upToNul(body.data() + r + 0x08, 16);
		level.favCount = static_cast<int32_t>(u32(body, r + 0x18));
		if (!serverDate(body.data() + r + 0x1c, level.published)) {
			error = "level " + std::to_string(level.id) + " has a bad date";
			return false;
		}
		if (body.size() < block + 6) {
			error = "a level list cut short in level " + std::to_string(level.id);
			return false;
		}
		const uint32_t size = u32(body, block);
		level.entityCount = u16(body, block + 4);
		if (size < 6 || body.size() < block + size) {
			error = "level " + std::to_string(level.id) + " has a block of " + std::to_string(size) + " bytes";
			return false;
		}
		level.mapData = body.substr(block + 6, size - 6);
		block += size;

		uLongf length = static_cast<uLongf>(inflated.size());
		if (uncompress(reinterpret_cast<Bytef*>(&inflated[0]), &length,
				reinterpret_cast<const Bytef*>(level.mapData.data()), static_cast<uLong>(level.mapData.size())) != Z_OK ||
			length < kBlockRecords) {
			error = "level " + std::to_string(level.id) + " does not inflate to a level";
			return false;
		}
		level.inflatedSize = static_cast<uint32_t>(length);
		level.mode = static_cast<int>(u32(inflated, 0x04));
		level.title = upToNul(inflated.data() + kTitleOffset, kTitleSize);
		level.titleFull = level.title.size() == kTitleSize;
		list.levels.push_back(std::move(level));
	}
	if (block != body.size()) {
		error = "a level list with " + std::to_string(body.size() - block) + " bytes past its last level";
		return false;
	}
	return true;
}

} // namespace levels
