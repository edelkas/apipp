#include "fixtures.h"

#include <algorithm>
#include <cstring>

#include <zlib.h>

#include "util/bytes.h"

namespace fixtures {

namespace {

const char kPlayersMagic[8] = {'A', 'P', 'I', 'P', 'P', 'P', 'L', 'R'};
const char kScoresMagic[8] = {'A', 'P', 'I', 'P', 'P', 'S', 'C', 'R'};
const uint32_t kVersion = 1;

const uint8_t kHasOgScore = 1;
const uint8_t kHasReplay = 2;
const uint8_t kNamed = 1;

bool checkHead(const std::string& bytes, const char* magic, size_t minimum, const char* what, util::ByteReader& r,
	std::string& error)
{
	if (bytes.size() < minimum || std::memcmp(bytes.data(), magic, 8) != 0) {
		error = std::string("not an API++ ") + what + " fixture";
		return false;
	}
	if (!util::checksumMatches(bytes)) {
		error = std::string("the ") + what + " fixture is damaged (its CRC-32 does not match)";
		return false;
	}
	r.take(8);
	const uint32_t version = r.u32();
	if (version != kVersion) {
		error = std::string("a ") + what + " fixture of version " + std::to_string(version) +
			" (this build reads version " + std::to_string(kVersion) + ")";
		return false;
	}
	return true;
}

} // namespace

std::string checksum(const std::string& bytes) { return util::checksumText(bytes); }

// -- players ---------------------------------------------------------------------------

std::string writePlayers(const std::vector<FixturePlayer>& players)
{
	util::ByteWriter w;
	w.raw(kPlayersMagic, 8);
	w.u32(kVersion);
	w.u32(static_cast<uint32_t>(players.size()));
	for (const FixturePlayer& p : players) {
		w.u32(p.id);
		w.u8(p.named ? kNamed : 0);
		w.str8(p.named ? p.name : std::string());
	}
	util::appendChecksum(w.out());
	return w.out();
}

bool readPlayers(const std::string& bytes, std::vector<FixturePlayer>& players, std::string& error)
{
	players.clear();
	util::ByteReader r(bytes, bytes.size() < 4 ? 0 : bytes.size() - 4);
	if (!checkHead(bytes, kPlayersMagic, 20, "players", r, error)) {
		return false;
	}
	const uint32_t count = r.u32();
	for (uint32_t i = 0; i < count && r.ok(); i++) {
		FixturePlayer p;
		p.id = r.u32();
		p.named = (r.u8() & kNamed) != 0;
		p.name = r.str8();
		players.push_back(std::move(p));
	}
	if (!r.ok() || r.at() != bytes.size() - 4) {
		error = "the players fixture is malformed";
		players.clear();
		return false;
	}
	return true;
}

// -- scores ----------------------------------------------------------------------------

std::string writeScores(std::vector<FixtureScore>& scores)
{
	// Best first within a board: the order a board reads in (and it packs
	// better).
	std::sort(scores.begin(), scores.end(), [](const FixtureScore& a, const FixtureScore& b) {
		if (a.board != b.board) {
			return a.board < b.board;
		}
		if (a.boardId != b.boardId) {
			return a.boardId < b.boardId;
		}
		const int64_t sa = a.hasOgScore ? a.ogScore : INT64_MIN, sb = b.hasOgScore ? b.ogScore : INT64_MIN;
		if (sa != sb) {
			return sa > sb;
		}
		return a.id < b.id;
	});
	util::ByteWriter body;
	for (const FixtureScore& s : scores) {
		body.u8(s.board);
		body.u32(s.id);
		body.u32(s.playerId);
		body.u32(s.boardId);
		body.u8(static_cast<uint8_t>((s.hasOgScore ? kHasOgScore : 0) | (s.hasReplay ? kHasReplay : 0)));
		body.i32(s.hasOgScore ? s.ogScore : 0);
		if (s.hasReplay) {
			body.bytes(s.replay);
		}
	}
	const std::string& raw = body.out();
	uLongf packedSize = compressBound(static_cast<uLong>(raw.size()));
	std::string packed(packedSize, '\0');
	compress2(reinterpret_cast<Bytef*>(&packed[0]), &packedSize, reinterpret_cast<const Bytef*>(raw.data()),
		static_cast<uLong>(raw.size()), 9);
	packed.resize(packedSize);

	const ScoresSummary sum = summarize(scores);
	util::ByteWriter w;
	w.raw(kScoresMagic, 8);
	w.u32(kVersion);
	for (int t = 0; t < 4; t++) {
		w.u32(sum.scores[t]);
		w.u32(sum.replays[t]);
	}
	w.u64(raw.size());
	w.u64(packed.size());
	w.raw(packed.data(), packed.size());
	util::appendChecksum(w.out());
	return w.out();
}

ScoresSummary summarize(const std::vector<FixtureScore>& scores)
{
	ScoresSummary s;
	for (const FixtureScore& f : scores) {
		if (f.board < 4) {
			s.scores[f.board]++;
			s.replays[f.board] += f.hasReplay ? 1 : 0;
		}
	}
	return s;
}

bool readScores(const std::string& bytes, std::vector<FixtureScore>& scores, std::string& error)
{
	scores.clear();
	const size_t end = bytes.size() < 4 ? 0 : bytes.size() - 4;
	util::ByteReader r(bytes, end);
	if (!checkHead(bytes, kScoresMagic, 72, "scores", r, error)) {
		return false;
	}
	ScoresSummary head;
	for (int t = 0; t < 4; t++) {
		head.scores[t] = r.u32();
		head.replays[t] = r.u32();
	}
	const uint64_t rawSize = r.u64();
	const uint64_t packedSize = r.u64();
	if (!r.ok() || packedSize != end - r.at() || rawSize > (uint64_t(1) << 34)) {
		error = "the scores fixture is malformed";
		return false;
	}
	std::string raw(static_cast<size_t>(rawSize), '\0');
	uLongf got = static_cast<uLongf>(rawSize);
	if (uncompress(reinterpret_cast<Bytef*>(&raw[0]), &got, reinterpret_cast<const Bytef*>(bytes.data() + r.at()),
			static_cast<uLong>(packedSize)) != Z_OK || got != rawSize) {
		error = "the scores fixture's data does not inflate";
		return false;
	}
	util::ByteReader b(raw, raw.size());
	const uint64_t total = uint64_t(head.scores[0]) + head.scores[1] + head.scores[2] + head.scores[3];
	scores.reserve(static_cast<size_t>(total));
	while (b.ok() && b.at() < raw.size()) {
		FixtureScore s;
		s.board = b.u8();
		s.id = b.u32();
		s.playerId = b.u32();
		s.boardId = b.u32();
		const uint8_t flags = b.u8();
		s.hasOgScore = (flags & kHasOgScore) != 0;
		s.ogScore = b.i32();
		s.hasReplay = (flags & kHasReplay) != 0;
		if (s.hasReplay) {
			s.replay = b.bytes();
		}
		if (s.board > 3) {
			error = "the scores fixture has a board type " + std::to_string(s.board);
			scores.clear();
			return false;
		}
		scores.push_back(std::move(s));
	}
	const ScoresSummary sum = summarize(scores);
	if (!b.ok() || std::memcmp(&sum, &head, sizeof(sum)) != 0) {
		error = "the scores fixture is malformed (its counts do not match)";
		scores.clear();
		return false;
	}
	return true;
}

} // namespace fixtures
