#pragma once

// The official campaign as one file (data/levels.bin, built into the
// executable): every story, episode and level with its metadata, and each
// level's map data (the level block, zlib-compressed). docs/fixtures.md
// describes the format; `apipp fixture build` makes it from the game's
// NPP/Levels text files.

#include <cstdint>
#include <string>
#include <vector>

namespace levels {

const uint32_t kNone = 0xffffffffu; // no episode / story

struct FixtureStory {
	uint32_t id = 0;
	uint8_t mode = 0;
	uint8_t tab = 0;
	std::string code;
};

struct FixtureEpisode {
	uint32_t id = 0;
	uint8_t mode = 0;
	uint8_t tab = 0;
	uint32_t storyId = kNone;
	std::string code;
};

struct FixtureLevel {
	uint32_t id = 0;
	uint8_t mode = 0;
	uint8_t tab = 0;
	uint32_t episodeId = kNone;
	std::string code;
	std::string name;
	std::string mapData; // zlib
};

struct Fixture {
	std::vector<FixtureStory> stories;
	std::vector<FixtureEpisode> episodes;
	std::vector<FixtureLevel> levels;
};

// The file's bytes; its CRC-32 is the last 4.
std::string writeFixture(const Fixture& fixture);
// False with `error` set if the bytes are not a fixture of a known version.
bool readFixture(const std::string& bytes, Fixture& fixture, std::string& error);
// The CRC-32 the file ends with (as 8 hex digits), "" if too short.
std::string fixtureChecksum(const std::string& bytes);

// Builds the fixture from the game's level files (`levelsDir`: its
// NPP/Levels folder, 2026 version: with the TEN++ files). False with
// `error` set when a file is missing or holds an unexpected level count.
bool buildFixture(const std::string& levelsDir, Fixture& fixture, std::string& error);

// The fixture built into the executable (empty if none was).
const std::string& builtInFixture();

} // namespace levels
