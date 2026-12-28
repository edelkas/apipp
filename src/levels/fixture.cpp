#include "fixture.h"

#include <cstring>

#include <zlib.h>

#include "util/bytes.h"

// The built-in fixture (cmake/embed.cmake from data/levels.bin; empty when
// the build had none).
extern const unsigned char apipp_levels_fixture[];
extern const unsigned long apipp_levels_fixture_size;

namespace levels {

namespace {

const char kMagic[8] = {'A', 'P', 'I', 'P', 'P', 'L', 'V', 'L'};
const uint32_t kVersion = 1;

} // namespace

std::string writeFixture(const Fixture& f)
{
	util::ByteWriter w;
	w.raw(kMagic, sizeof(kMagic));
	w.u32(kVersion);
	w.u32(static_cast<uint32_t>(f.stories.size()));
	w.u32(static_cast<uint32_t>(f.episodes.size()));
	w.u32(static_cast<uint32_t>(f.levels.size()));
	for (const FixtureStory& s : f.stories) {
		w.u32(s.id);
		w.u8(s.mode);
		w.u8(s.tab);
		w.str8(s.code);
	}
	for (const FixtureEpisode& e : f.episodes) {
		w.u32(e.id);
		w.u8(e.mode);
		w.u8(e.tab);
		w.u32(e.storyId);
		w.str8(e.code);
	}
	for (const FixtureLevel& l : f.levels) {
		w.u32(l.id);
		w.u8(l.mode);
		w.u8(l.tab);
		w.u32(l.episodeId);
		w.str8(l.code);
		w.str8(l.name);
		w.bytes(l.mapData);
	}
	util::appendChecksum(w.out());
	return w.out();
}

std::string fixtureChecksum(const std::string& bytes) { return util::checksumText(bytes); }

bool readFixture(const std::string& bytes, Fixture& f, std::string& error)
{
	f = Fixture();
	if (bytes.size() < sizeof(kMagic) + 20 || std::memcmp(bytes.data(), kMagic, sizeof(kMagic)) != 0) {
		error = "not an API++ levels fixture";
		return false;
	}
	const size_t body = bytes.size() - 4;
	if (!util::checksumMatches(bytes)) {
		error = "the levels fixture is damaged (its CRC-32 does not match)";
		return false;
	}
	util::ByteReader r(bytes, body);
	r.take(sizeof(kMagic));
	const uint32_t version = r.u32();
	if (version != kVersion) {
		error = "a levels fixture of version " + std::to_string(version) + " (this build reads version " +
			std::to_string(kVersion) + ")";
		return false;
	}
	const uint32_t stories = r.u32(), episodes = r.u32(), levels = r.u32();
	for (uint32_t i = 0; i < stories && r.ok(); i++) {
		FixtureStory s;
		s.id = r.u32();
		s.mode = r.u8();
		s.tab = r.u8();
		s.code = r.str8();
		f.stories.push_back(std::move(s));
	}
	for (uint32_t i = 0; i < episodes && r.ok(); i++) {
		FixtureEpisode e;
		e.id = r.u32();
		e.mode = r.u8();
		e.tab = r.u8();
		e.storyId = r.u32();
		e.code = r.str8();
		f.episodes.push_back(std::move(e));
	}
	for (uint32_t i = 0; i < levels && r.ok(); i++) {
		FixtureLevel l;
		l.id = r.u32();
		l.mode = r.u8();
		l.tab = r.u8();
		l.episodeId = r.u32();
		l.code = r.str8();
		l.name = r.str8();
		l.mapData = r.bytes();
		f.levels.push_back(std::move(l));
	}
	if (!r.ok() || r.at() != body) {
		error = "the levels fixture is malformed";
		return false;
	}
	return true;
}

const std::string& builtInFixture()
{
	static const std::string bytes(reinterpret_cast<const char*>(apipp_levels_fixture), apipp_levels_fixture_size);
	return bytes;
}

} // namespace levels
