// Builds the levels fixture from the game's NPP/Levels text files, with the
// game's own code (npp/): the episode tables and level ids
// (BuiltInEpisodes.h), the text decoder (TextLevels.cpp) and the level
// block (setupLevelBlockData). Each level is made as
// LevelQueryCache::loadBuiltInLevelsFromTextFile makes it.
//
// The codes follow the game's serials (getEpisodeIdString, 2026) with the
// community's tab names, as inne names them: SI, S, SL, ?, SU, !, ?! / !?
// (the TEN++ solo lists), CI, C, CL, CT, RI, R, RL, RT.

#include "fixture.h"

#include <cstdio>
#include <cstring>
#include <vector>

#include <zlib.h>

#include "game/BuiltInEpisodes.h"
#include "game/LevelBlock.h"
#include "game/LevelSource.h"
#include "net/TextLevels.h"
#include "physics/LevelData.h"
#include "util/files.h"

namespace levels {

namespace {

enum Kind {
	kNormal,   // episodes of 5 levels; rows A-E (stories in solo), then X
	kSecret,   // ? and !: levels named like episodes, no episodes
	kLettered, // ?! and !?: 25 levels lettered A-Z without N
};

struct TabList {
	const char* code;
	uint8_t mode;
	uint8_t tab;
	unsigned int source; // LevelSource_Enum
	Kind kind;
	const char* files[2]; // the regular episodes' file, the ultimate ones' (either may be absent)
};

// In the order the game loads them (NPPGame::init), grouped by tab.
const TabList kTabs[] = {
	{"SI", 0, 0, 0, kNormal, {"SI", nullptr}},
	{"S", 0, 1, 1, kNormal, {"S", nullptr}},
	{"SL", 0, 2, 2, kNormal, {"SL", nullptr}},
	{"?", 0, 3, 3, kSecret, {"SS", nullptr}},
	{"SU", 0, 4, 4, kNormal, {nullptr, "S2"}},
	{"!", 0, 5, 5, kSecret, {nullptr, "SS2"}},
	{"?!", 0, 6, LEVEL_SOURCE_SSS, kLettered, {nullptr, "SSS"}},
	{"!?", 0, 6, LEVEL_SOURCE_SSS2, kLettered, {nullptr, "SSS2"}},
	{"CI", 1, 0, 0, kNormal, {"CI", nullptr}},
	{"C", 1, 1, 1, kNormal, {"C", "C2"}},
	{"CL", 1, 2, 2, kNormal, {"CL", "CL2"}},
	{"CT", 1, 6, LEVEL_SOURCE_TEN, kNormal, {nullptr, "CT"}},
	{"RI", 2, 0, 0, kNormal, {"RI", nullptr}},
	{"R", 2, 1, 1, kNormal, {"R", "R2"}},
	{"RL", 2, 2, 2, kNormal, {"RL", "RL2"}},
	{"RT", 2, 6, LEVEL_SOURCE_TEN, kNormal, {nullptr, "RT"}},
};

struct Serial {
	char letter;
	int number;
};

// A level's letter and number within its tab, as getEpisodeIdString (2026)
// gives them: n is the level's episode within the source; the regular
// episodes come first (stories * 5 in rows A-E, then the X row), then the
// ultimate ones, numbered after the regular stories. The ? and ! lists
// name each level by its place in an episode instead.
Serial serialOf(const TabList& t, unsigned int levelId)
{
	const unsigned int first = firstLevelOf(t.mode, t.source);
	const BuiltInEpisodeData regular = builtInEpisodes(t.mode, t.source);
	const BuiltInEpisodeData ultimate = ultimateEpisodes(t.mode, t.source);
	const int n = static_cast<int>((levelId - first) / 5);
	if (t.kind == kLettered) {
		const int k = static_cast<int>(levelId - first);
		const char letter = static_cast<char>('A' + k);
		return {letter > 'M' ? static_cast<char>('A' + k + 1) : letter, 0};
	}
	if (t.kind == kSecret) {
		const int stories = n < regular.episodes ? regular.stories : ultimate.stories;
		const int level = static_cast<int>(levelId - first);
		if (level < stories * 25) {
			return {static_cast<char>('A' + level % 5), n};
		}
		return {'X', level - stories * 25};
	}
	if (n < regular.episodes) {
		if (n >= regular.stories * 5) {
			return {'X', n - regular.stories * 5};
		}
		return {static_cast<char>('A' + n % 5), n / 5};
	}
	const int c = n - regular.episodes;
	if (c >= ultimate.stories * 5) {
		return {'X', regular.stories + c - ultimate.stories * 5};
	}
	return {static_cast<char>('A' + c % 5), regular.stories + c / 5};
}

std::string format(const char* pattern, const char* code, char letter, int number, int level = 0)
{
	char text[32];
	std::snprintf(text, sizeof(text), pattern, code, letter, number, level);
	return text;
}

// Whether an episode (by its index within the source) belongs to a story:
// solo's A-E rows (the game makes stories for mode 0, sources 0, 1, 2, 4).
bool inStory(const TabList& t, int n)
{
	if (t.mode != 0 || t.kind != kNormal) {
		return false;
	}
	const BuiltInEpisodeData regular = builtInEpisodes(t.mode, t.source);
	const BuiltInEpisodeData ultimate = ultimateEpisodes(t.mode, t.source);
	if (n < regular.episodes) {
		return n < regular.stories * 5;
	}
	return n - regular.episodes < ultimate.stories * 5;
}

// The level as the game loads it, as a level block, zlib-compressed.
bool levelData(const text_levels::TextLevel& at, unsigned int id, uint8_t mode, std::string& out)
{
	std::vector<unsigned char> decoded(0x8000);
	text_levels::decodeLevel(at, decoded.data());
	std::vector<LevelDataEntity> records(text_levels::countRecords(decoded.data()) + 1);

	RawLevelData entry;
	entry.reset();
	entry.id = static_cast<int>(id);
	entry.mode = mode;
	entry.source = 1; // as the game sets it for every built-in level
	entry.authorId = 0;
	entry.unknown10 = 0;
	entry.date = rsblsb::SystemTime();
	const size_t titleLength = static_cast<size_t>(at.titleEnd - at.title);
	if (titleLength >= sizeof(entry.title)) {
		return false;
	}
	std::memcpy(entry.title, at.title, titleLength);
	entry.title[titleLength] = 0;
	std::memcpy(entry.authorName, "Metanet Software", 0x10); // 16 bytes; reset() zeroed the 17th
	std::memcpy(entry.tiles, decoded.data(), sizeof(entry.tiles));
	entry.entities = records.data();
	const unsigned int written = text_levels::readEntities(decoded.data(), entry, records.data());
	// The built-in lists count a locked or trap door's switch under its own
	// type (7, 9) too; a level block (the editor's, the server's) counts the
	// door as two records and the switch types as none (countLevelRecords).
	entry.entityCounts[text_levels::kLockedDoorSwitch] = 0;
	entry.entityCounts[text_levels::kTrapDoorSwitch] = 0;
	if (countLevelRecords(entry) != written) {
		return false;
	}

	std::vector<unsigned char> block(kLevelBlockRecords + written * sizeof(LevelDataEntity));
	const int size = setupLevelBlockData(&entry, block.data(), nullptr);
	if (size != static_cast<int>(block.size())) {
		return false;
	}
	uLongf length = compressBound(static_cast<uLong>(size));
	out.assign(length, '\0');
	if (compress2(reinterpret_cast<Bytef*>(&out[0]), &length, block.data(), static_cast<uLong>(size), 9) != Z_OK) {
		return false;
	}
	out.resize(length);
	return true;
}

} // namespace

bool buildFixture(const std::string& levelsDir, Fixture& f, std::string& error)
{
	f = Fixture();
	for (const TabList& t : kTabs) {
		const unsigned int first = firstLevelOf(t.mode, t.source);
		const BuiltInEpisodeData parts[2] = {builtInEpisodes(t.mode, t.source), ultimateEpisodes(t.mode, t.source)};
		unsigned int id = first;
		for (int part = 0; part < 2; part++) {
			const int expected = parts[part].episodes * 5;
			if (t.files[part] == nullptr) {
				if (expected != 0) {
					error = std::string("tab ") + t.code + " expects levels from a file it has none for";
					return false;
				}
				continue;
			}
			const std::string path = levelsDir + "/" + t.files[part] + ".txt";
			std::string text;
			if (!util::readFile(path, text)) {
				error = "cannot read " + path;
				return false;
			}
			int count = 0;
			for (const char* dollar = text_levels::nextLevel(text.c_str()); dollar != nullptr; count++) {
				const text_levels::TextLevel at = text_levels::textLevelAt(dollar);
				FixtureLevel level;
				level.id = id;
				level.mode = t.mode;
				level.tab = t.tab;
				level.name.assign(at.title, at.titleEnd);
				const Serial s = serialOf(t, id);
				if (t.kind == kLettered) {
					level.code = std::string(t.code) + "-" + s.letter;
				} else if (t.kind == kSecret) {
					level.code = format("%s-%c-%02d", t.code, s.letter, s.number);
				} else {
					level.code = format("%s-%c-%02d-%02d", t.code, s.letter, s.number, static_cast<int>(id % 5));
					level.episodeId = id / 5;
				}
				if (!levelData(at, id, t.mode, level.mapData)) {
					error = "cannot convert level " + std::to_string(id) + " of " + path;
					return false;
				}
				f.levels.push_back(std::move(level));
				id++;
				dollar = text_levels::nextLevel(at.end);
			}
			if (count != expected) {
				error = path + " holds " + std::to_string(count) + " levels; the game's tables expect " +
					std::to_string(expected);
				return false;
			}
		}
		if (t.kind != kNormal) {
			continue;
		}
		// The episodes (and solo's stories) of the tab's levels.
		for (unsigned int e = first / 5; e < id / 5; e++) {
			const int n = static_cast<int>(e - first / 5);
			FixtureEpisode episode;
			episode.id = e;
			episode.mode = t.mode;
			episode.tab = t.tab;
			const Serial s = serialOf(t, e * 5);
			episode.code = format("%s-%c-%02d", t.code, s.letter, s.number);
			if (inStory(t, n)) {
				episode.storyId = e / 5;
				if (e % 5 == 0) {
					FixtureStory story;
					story.id = e / 5;
					story.mode = t.mode;
					story.tab = t.tab;
					char code[16];
					std::snprintf(code, sizeof(code), "%s-%02d", t.code, static_cast<int>(e / 5 - first / 25));
					story.code = code;
					f.stories.push_back(std::move(story));
				}
			}
			f.episodes.push_back(std::move(episode));
		}
	}
	return true;
}

} // namespace levels
