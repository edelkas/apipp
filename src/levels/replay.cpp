#include "replay.h"

#include <zlib.h>

namespace levels {

namespace {

const uint32_t kEpisodeMagic = 0xffc0038eu;
const uint32_t kStoryMagic = 0xff3800ceu;
const size_t kMostInflated = 16u << 20;
const size_t kHeaderSize = 0x1a;

uint32_t u32(const std::string& s, size_t at)
{
	return static_cast<uint32_t>(static_cast<unsigned char>(s[at])) |
		static_cast<uint32_t>(static_cast<unsigned char>(s[at + 1])) << 8 |
		static_cast<uint32_t>(static_cast<unsigned char>(s[at + 2])) << 16 |
		static_cast<uint32_t>(static_cast<unsigned char>(s[at + 3])) << 24;
}

void put32(std::string& s, uint32_t v)
{
	for (int i = 0; i < 4; i++) {
		s += static_cast<char>((v >> (8 * i)) & 0xff);
	}
}

} // namespace

bool inflateReplay(const std::string& zlib, std::string& raw, std::string& error)
{
	raw.clear();
	z_stream z{};
	if (inflateInit(&z) != Z_OK) {
		error = "zlib would not start";
		return false;
	}
	z.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(zlib.data()));
	z.avail_in = static_cast<uInt>(zlib.size());
	char buffer[16384];
	int status = Z_OK;
	while (status == Z_OK) {
		z.next_out = reinterpret_cast<Bytef*>(buffer);
		z.avail_out = sizeof buffer;
		status = inflate(&z, Z_NO_FLUSH);
		if (status != Z_OK && status != Z_STREAM_END) {
			break;
		}
		raw.append(buffer, sizeof buffer - z.avail_out);
		if (raw.size() > kMostInflated) {
			status = Z_MEM_ERROR;
			break;
		}
		if (status == Z_OK && z.avail_in == 0 && z.avail_out != 0) {
			break; // (the input ended before the stream did)
		}
	}
	inflateEnd(&z);
	if (status != Z_STREAM_END) {
		error = raw.size() > kMostInflated ? "the replay inflates to over 16 MB" : "the replay does not inflate";
		raw.clear();
		return false;
	}
	return true;
}

bool splitReplay(const std::string& raw, std::vector<std::string>& levelReplays, std::string& error)
{
	levelReplays.clear();
	size_t at = 0, count = 1;
	std::vector<uint32_t> sizes;
	const uint32_t magic = raw.size() >= 4 ? u32(raw, 0) : 0;
	if (magic == kEpisodeMagic || magic == kStoryMagic) {
		count = magic == kEpisodeMagic ? 5 : 25;
		const size_t first = magic == kEpisodeMagic ? 4 : 8; // (a story's total comes first)
		if (raw.size() < first + 4 * count) {
			error = "the replay is shorter than its header";
			return false;
		}
		for (size_t i = 0; i < count; i++) {
			sizes.push_back(u32(raw, first + 4 * i));
		}
		at = first + 4 * count;
	} else {
		sizes.push_back(static_cast<uint32_t>(raw.size()));
	}
	for (uint32_t size : sizes) {
		if (size > raw.size() - at) {
			error = "the replay's level sizes run past its end";
			levelReplays.clear();
			return false;
		}
		levelReplays.push_back(raw.substr(at, size));
		at += size;
	}
	return true;
}

bool readLevelReplay(const std::string& s, LevelReplay& out, std::string& error)
{
	out = LevelReplay();
	if (s.size() < kHeaderSize) {
		error = "the level replay is shorter than its header";
		return false;
	}
	out.type = static_cast<unsigned char>(s[0]);
	if (out.type > 2 || u32(s, 1) != s.size()) {
		error = "the level replay's type or size is not right";
		return false;
	}
	out.frames = u32(s, 9);
	out.gameMode = u32(s, 0x11);
	const unsigned players = static_cast<unsigned char>(s[0x19]);
	int count = 0;
	for (int i = 0; i < 8; i++) {
		count += (players >> i) & 1;
	}
	if (static_cast<uint64_t>(kHeaderSize) + 4ull * count + static_cast<uint64_t>(count) * out.frames != s.size()) {
		error = "the level replay's frames do not add up to its size";
		return false;
	}
	size_t at = kHeaderSize;
	for (int i = 0; i < count; i++, at += 4) {
		out.playerIds.push_back(static_cast<int32_t>(u32(s, at)));
	}
	for (int i = 0; i < count; i++, at += out.frames) {
		out.inputs.push_back(s.substr(at, out.frames));
	}
	return true;
}

std::vector<InputRun> inputRuns(const std::string& inputs)
{
	std::vector<InputRun> runs;
	for (size_t f = 0; f < inputs.size(); f++) {
		const unsigned char input = static_cast<unsigned char>(inputs[f]) & 7;
		const uint32_t frame = static_cast<uint32_t>(f + 1);
		if (!runs.empty() && runs.back().input == input) {
			runs.back().end = frame;
		} else {
			runs.push_back({frame, frame, input});
		}
	}
	return runs;
}

std::string inputName(unsigned char input)
{
	std::string name;
	if (input & kInputLeft) {
		name += 'L';
	}
	if (input & kInputRight) {
		name += 'R';
	}
	if (input & kInputJump) {
		name += 'J';
	}
	return name.empty() ? "-" : name;
}

std::string attractFile(const std::string& levelBlock, const std::string& levelReplay)
{
	std::string out;
	put32(out, static_cast<uint32_t>(levelBlock.size()));
	put32(out, static_cast<uint32_t>(levelReplay.size()));
	return out + levelBlock + levelReplay;
}

} // namespace levels
