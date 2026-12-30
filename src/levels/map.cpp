#include "map.h"

#include <cstring>

#include <zlib.h>

namespace levels {

namespace {

const size_t kCounts = 0x476;  // 40 u16, after the 0xb0-byte header and 966 tiles
const size_t kRecords = 0x4c6; // then 5-byte records
const uint32_t kEditorVersion = 6;

// The game's names (localization.txt, English), lower case, and their
// plurals; types 7 and 9 (the switches of locked and trap doors) are
// counted with their doors.
const char* const kNames[29][2] = {
	{"ninja", "ninjas"}, {"mine", "mines"}, {"gold", "gold"}, {"exit door", "exit doors"},
	{"exit switch", "exit switches"}, {"regular door", "regular doors"}, {"locked door", "locked doors"},
	{"locked switch", "locked switches"}, {"trap door", "trap doors"}, {"trap switch", "trap switches"},
	{"launch pad", "launch pads"}, {"one-way platform", "one-way platforms"}, {"chaingun drone", "chaingun drones"},
	{"laser drone", "laser drones"}, {"zap drone", "zap drones"}, {"chaser drone", "chaser drones"},
	{"floor guard", "floor guards"}, {"bounce block", "bounce blocks"}, {"rocket", "rockets"}, {"turret", "turrets"},
	{"thwomp", "thwomps"}, {"toggle mine", "toggle mines"}, {"evil ninja", "evil ninjas"},
	{"laser turret", "laser turrets"}, {"boost pad", "boost pads"}, {"death ball", "death balls"},
	{"micro drone", "micro drones"}, {"mini death ball", "mini death balls"}, {"shove thwomp", "shove thwomps"},
};

size_t records(const std::array<uint16_t, kEntityTypes>& counts)
{
	size_t n = 0;
	for (int type = 0; type < kEntityTypes; type++) {
		n += counts[static_cast<size_t>(type)] * ((type == 6 || type == 8) ? 2u : 1u);
	}
	return n;
}

} // namespace

bool inflateMap(const std::string& zlib, std::string& block, std::string& error)
{
	block.assign(kRecords + 5 * 2 * 0x10000, '\0'); // (records are counted in 16 bits, doors twice)
	uLongf length = static_cast<uLongf>(block.size());
	if (uncompress(reinterpret_cast<Bytef*>(&block[0]), &length, reinterpret_cast<const Bytef*>(zlib.data()),
			static_cast<uLong>(zlib.size())) != Z_OK || length < kRecords) {
		error = "the map does not inflate to a level";
		block.clear();
		return false;
	}
	block.resize(length);
	if (block.size() < kRecords + 5 * records(entityCounts(block))) {
		error = "the map is shorter than its entity counts";
		return false;
	}
	return true;
}

std::array<uint16_t, kEntityTypes> entityCounts(const std::string& block)
{
	std::array<uint16_t, kEntityTypes> counts{};
	if (block.size() >= kRecords) {
		std::memcpy(counts.data(), block.data() + kCounts, sizeof(uint16_t) * kEntityTypes); // little-endian
	}
	return counts;
}

std::string describeEntities(const std::array<uint16_t, kEntityTypes>& counts)
{
	std::string out;
	int others = 0;
	for (int type = 0; type < kEntityTypes; type++) {
		const unsigned n = counts[static_cast<size_t>(type)];
		if (n == 0) {
			continue;
		}
		if (type >= 29) {
			others += static_cast<int>(n);
			continue;
		}
		out += (out.empty() ? "" : ", ") + std::to_string(n) + " " + kNames[type][n == 1 ? 0 : 1];
	}
	if (others > 0) {
		out += (out.empty() ? "" : ", ") + std::to_string(others) + (others == 1 ? " other entity" : " other entities");
	}
	return out;
}

std::string editorFile(const std::string& block)
{
	const uint32_t size = static_cast<uint32_t>(block.size() + 8);
	std::string file(8, '\0');
	std::memcpy(&file[0], &kEditorVersion, 4);
	std::memcpy(&file[4], &size, 4);
	return file + block;
}

std::string editorFileName(const std::string& title)
{
	std::string out;
	for (char ch : title) {
		const unsigned char u = static_cast<unsigned char>(ch);
		out += std::strchr("<>:\"/\\|?*", ch) != nullptr || u < 0x20 || u == 0x7f ? '_' : ch;
	}
	return out.empty() ? std::string("Untitled") : out;
}

} // namespace levels
