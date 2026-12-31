#pragma once

// Replays as the server sends them (after get_replay's header) and the
// database keeps them: zlib-compressed. Inflated (ngine's README, the
// reconstruction's TempReplayData.h and Replay.cpp):
//   - a level: a serialized Replay: u8 type, u32 size (the whole), u32
//     version (1), u32 frames, u32, u32 game mode, u32, u8 the players
//     recorded (a bit each), then a u32 id per player, then per player one
//     input byte per frame;
//   - an episode: u32 0xffc0038e, five u32 sizes, the five level replays;
//   - a story: u32 0xff3800ce, u32 the level replays' bytes, 25 u32 sizes
//     (episode by episode), the 25 level replays.
// An input byte's bits (Ninja::think): 1 jump, 2 right, 4 left (left wins
// when both are held).

#include <cstdint>
#include <string>
#include <vector>

namespace levels {

const unsigned char kInputJump = 1;
const unsigned char kInputRight = 2;
const unsigned char kInputLeft = 4;

// A replay (zlib) inflated; false with `error` set when it does not inflate
// or is over 16 MB.
bool inflateReplay(const std::string& zlib, std::string& raw, std::string& error);

// An inflated replay's level replays (one, 5 or 25, each still serialized);
// false with `error` set when the sizes do not add up.
bool splitReplay(const std::string& raw, std::vector<std::string>& levelReplays, std::string& error);

struct LevelReplay {
	unsigned type = 0;           // the header's type byte
	uint32_t frames = 0;         // frames recorded per player
	uint32_t gameMode = 0;       // 0 solo, 1 co-op, 2 race
	std::vector<int32_t> playerIds;        // per player recorded (-1 none)
	std::vector<std::string> inputs;       // per player: one byte per frame
};

// A serialized level replay read; false with `error` set when its size,
// type or frames do not add up (Replay::deserialize's checks).
bool readLevelReplay(const std::string& serialized, LevelReplay& out, std::string& error);

// The runs of equal inputs: frames from 1, the last inclusive.
struct InputRun {
	uint32_t start = 0, end = 0;
	unsigned char input = 0;
	uint32_t length() const { return end - start + 1; }
};
std::vector<InputRun> inputRuns(const std::string& inputs);

// The keys held, as the community writes them: "L", "R", "J", "LJ", "RJ",
// "LR", "LRJ"; "-" for none. (Bits above the three are ignored.)
std::string inputName(unsigned char input);

// An attract file (the main menu's background replays, the profile's
// "attract" folder, named by the level's id & 0x7fff): u32 the level
// block's size, u32 the replay's size, the level block (inflated
// map_data), the serialized level replay. src/game/AttractMode.h.
std::string attractFile(const std::string& levelBlock, const std::string& levelReplay);

} // namespace levels
