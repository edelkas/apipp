// Unit tests for what the live runs cannot easily reach: the name rules,
// UTF-8 cleaning, the level list parser, the fixture format. No framework:
// each CHECK reports and counts its failure.

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>
#include <thread>
#include <vector>

#include <httplib.h>
#include <zlib.h>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

#include "app/config.h"
#include "app/network_report.h"
#include "app/settings.h"
#include "app/toml_edit.h"
#include "db/gold.h"
#include "db/player_stats.h"
#include "db/players.h"
#include "dump/dump.h"
#include "fixtures/fixtures.h"
#include "gameside/game_log.h"
#include "rsblsb/Log.h"
#include "gameside/board.h"
#include "gameside/traffic.h"
#include "pipeline/fresh.h"
#include "pipeline/scheduler.h"
#include "scores/answers.h"
#include "levels/fixture.h"
#include "levels/level_list.h"
#include "levels/map.h"
#include "levels/replay.h"
#include "scores/ngine.h"
#include "scores/runs.h"
#include "util/files.h"
#include "util/process.h"
#include "util/utf8.h"
#include "web/campaign.h"
#include "web/data.h"
#include "web/palettes.h"
#include "web/pool.h"
#include "web/rankings.h"
#include "web/score.h"
#include "web/search.h"
#include "web/server.h"
#include "web/site.h"

namespace {

int failures = 0;
int checks = 0;

#define CHECK(condition)                                                              \
	do {                                                                              \
		checks++;                                                                     \
		if (!(condition)) {                                                           \
			failures++;                                                               \
			std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);          \
		}                                                                             \
	} while (0)

db::SeenName seen(const std::string& raw, bool fromList)
{
	db::SeenName s;
	s.playerId = 1;
	s.raw = raw;
	s.fromLevelList = fromList;
	return s;
}

void testNames()
{
	using db::decideName;
	const std::string cut16 = "abcdefghijklmnop"; // 16 bytes: a level list's full field
	// New names.
	db::NameDecision d = decideName(false, "", false, seen("short", true));
	CHECK(d.change && !d.archive && d.name == "short" && !d.truncated);
	d = decideName(false, "", false, seen(cut16, true));
	CHECK(d.change && !d.archive && d.name == cut16 && d.truncated);
	d = decideName(false, "", false, seen("whole name", false));
	CHECK(d.change && !d.archive && d.name == "whole name" && !d.truncated);
	// A cut name the stored name starts with: no change (whole or cut).
	d = decideName(true, cut16 + "qrstuv", false, seen(cut16, true));
	CHECK(!d.change);
	d = decideName(true, cut16, true, seen(cut16, true));
	CHECK(!d.change);
	// A cut name that differs: renamed.
	d = decideName(true, "zzzzzzzzzzzzzzzzzz", false, seen(cut16, true));
	CHECK(d.change && d.archive && d.name == cut16 && d.truncated);
	// A short name from a list is whole: a longer stored name is a change.
	d = decideName(true, "short and more", false, seen("short", true));
	CHECK(d.change && d.archive && d.name == "short");
	d = decideName(true, "short", false, seen("short", true));
	CHECK(!d.change);
	// The whole name of a cut one: completed, no alias.
	d = decideName(true, cut16, true, seen(cut16 + "qrs", false));
	CHECK(d.change && !d.archive && d.name == cut16 + "qrs" && !d.truncated);
	// A cut name that was whole after all: the flag cleared.
	d = decideName(true, cut16, true, seen(cut16, false));
	CHECK(d.change && !d.archive && d.name == cut16 && !d.truncated);
	// A whole name that differs: renamed.
	d = decideName(true, "old", false, seen("new", false));
	CHECK(d.change && d.archive && d.name == "new");
	d = decideName(true, cut16, true, seen("different", false));
	CHECK(d.change && d.archive && d.name == "different");
	// Nothing to go by.
	d = decideName(true, "old", false, seen("", true));
	CHECK(!d.change);
	// A cut that splits a character: the partial character dropped, still
	// taken as a cut name (15 bytes left, flagged).
	const std::string split = std::string("abcdefghijklmn") + "\xC3\xA9" ; // 16 bytes, ends whole
	d = decideName(false, "", false, seen(split, true));
	CHECK(d.name == split && d.truncated);
	const std::string broken = std::string("abcdefghijklmno") + "\xC3"; // 16 bytes, ends mid-character
	d = decideName(false, "", false, seen(broken, true));
	CHECK(d.name == "abcdefghijklmno" && d.truncated);
	d = decideName(true, "abcdefghijklmno\xC3\xA9zz", false, seen(broken, true));
	CHECK(!d.change);
}

void testUtf8()
{
	CHECK(util::cleanUtf8("plain") == "plain");
	CHECK(util::cleanUtf8("a\xFF" "b") == "a\xEF\xBF\xBD" "b");
	CHECK(util::cleanUtf8("a\xC3") == "a\xEF\xBF\xBD");
	CHECK(util::cleanUtf8("a\xC3", true) == "a");
	CHECK(util::cleanUtf8("a\xE2\x82", true) == "a");
	CHECK(util::cleanUtf8("\xE2\x82\xAC") == "\xE2\x82\xAC");
	CHECK(util::cleanUtf8("\xC0\xAF") == "\xEF\xBF\xBD\xEF\xBF\xBD"); // overlong
	CHECK(util::cleanUtf8("\xED\xA0\x80") == "\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD"); // a surrogate
	CHECK(util::cleanUtf8(std::string("a\0b", 3)) == "ab");
	CHECK(util::cleanUtf8("\xF0\x9F\x98\x80") == "\xF0\x9F\x98\x80");
}

void put32(std::string& s, size_t at, uint32_t v) { std::memcpy(&s[at], &v, 4); }

// A list of `n` levels as the server lays one out.
std::string makeList(int n, uint32_t mode)
{
	std::string body(0x30 + 0x2c * n, '\0');
	std::memcpy(&body[0], "2026-12-27-04:20", 16);
	put32(body, 0x10, static_cast<uint32_t>(n));
	put32(body, 0x1c, 10);
	put32(body, 0x20, mode);
	put32(body, 0x24, 5);
	for (int i = 0; i < n; i++) {
		const size_t r = 0x30 + 0x2c * i;
		put32(body, r, 30000 - i);
		put32(body, r + 4, 1000 + i);
		std::memcpy(&body[r + 8], "abcdefghijklmnop", 16); // a full author field
		put32(body, r + 0x18, 7);
		std::memcpy(&body[r + 0x1c], "2020-01-02-03:04", 16);
	}
	for (int i = 0; i < n; i++) {
		std::string level(0x4c6 + 5, '\0');
		put32(level, 4, mode);
		std::memcpy(&level[0x1e], "a title", 7);
		level[0x476] = 1; // one entity of type 0
		uLongf length = compressBound(static_cast<uLong>(level.size()));
		std::string z(length, '\0');
		compress(reinterpret_cast<Bytef*>(&z[0]), &length, reinterpret_cast<const Bytef*>(level.data()),
			static_cast<uLong>(level.size()));
		z.resize(length);
		std::string head(6, '\0');
		put32(head, 0, static_cast<uint32_t>(6 + z.size()));
		head[4] = 1;
		body += head + z;
	}
	return body;
}

void testLevelList()
{
	levels::LevelList list;
	std::string error;
	const std::string body = makeList(3, 1);
	CHECK(levels::parseLevelList(body, list, error));
	CHECK(list.count == 3 && list.mode == 1 && list.source == 10 && list.date == "2026-12-27 04:20:00");
	CHECK(list.levels.size() == 3 && list.levels[0].id == 30000 && list.levels[2].authorId == 1002);
	CHECK(list.levels[0].authorName == "abcdefghijklmnop" && list.levels[0].favCount == 7);
	CHECK(list.levels[0].published == "2020-01-02 03:04:00" && list.levels[0].title == "a title");
	CHECK(list.levels[0].mode == 1 && !list.levels[0].titleFull && list.levels[0].inflatedSize == 0x4c6 + 5);
	// An empty page (past the end).
	CHECK(levels::parseLevelList(makeList(0, 0), list, error) && list.count == 0);
	// Damaged: cut short, extra bytes, a bad date, too many levels.
	CHECK(!levels::parseLevelList(body.substr(0, body.size() - 3), list, error));
	CHECK(!levels::parseLevelList(body + "x", list, error));
	std::string bad = body;
	bad[0x30 + 0x1c] = 'x';
	CHECK(!levels::parseLevelList(bad, list, error));
	bad = body;
	put32(bad, 0x10, 501);
	CHECK(!levels::parseLevelList(bad, list, error));
	CHECK(!levels::parseLevelList(std::string(10, '\0'), list, error));
}

void testFixture()
{
	levels::Fixture f;
	levels::FixtureStory s;
	s.id = 0;
	s.code = "SI-00";
	f.stories.push_back(s);
	levels::FixtureEpisode e;
	e.id = 0;
	e.storyId = 0;
	e.code = "SI-A-00";
	f.episodes.push_back(e);
	levels::FixtureLevel l;
	l.id = 1800;
	l.tab = 3;
	l.code = "?-A-00";
	l.name = "a level";
	l.mapData = std::string("\x01\x02\x00\x03", 4);
	f.levels.push_back(l);
	const std::string bytes = levels::writeFixture(f);
	levels::Fixture back;
	std::string error;
	CHECK(levels::readFixture(bytes, back, error));
	CHECK(back.stories.size() == 1 && back.episodes.size() == 1 && back.levels.size() == 1);
	CHECK(back.levels[0].code == "?-A-00" && back.levels[0].mapData == l.mapData && back.levels[0].episodeId == levels::kNone);
	CHECK(back.episodes[0].storyId == 0 && back.stories[0].code == "SI-00");
	std::string damaged = bytes;
	damaged[20] ^= 1;
	CHECK(!levels::readFixture(damaged, back, error));
	CHECK(!levels::readFixture(bytes.substr(0, 12), back, error));
	CHECK(levels::fixtureChecksum(bytes).size() == 8);
}

void testSeedNames()
{
	using db::SeedAction;
	const std::string cut16 = "abcdefghijklmnop";
	// New players, with or without a name.
	CHECK(db::decideSeedName(false, false, "", false, true, "name", false) == SeedAction::Insert);
	CHECK(db::decideSeedName(false, false, "", false, false, "", false) == SeedAction::Insert);
	// A known player without a name gets it; an empty fixture name does nothing.
	CHECK(db::decideSeedName(true, false, "", false, true, "name", false) == SeedAction::SetName);
	CHECK(db::decideSeedName(true, false, "", false, true, "", false) == SeedAction::None);
	// The same name: nothing, or the cut flag cleared.
	CHECK(db::decideSeedName(true, true, "name", false, true, "name", false) == SeedAction::None);
	CHECK(db::decideSeedName(true, true, cut16, true, true, cut16, false) == SeedAction::Confirm);
	// A cut name the fixture's starts with is completed.
	CHECK(db::decideSeedName(true, true, cut16, true, true, cut16 + "qrs", false) == SeedAction::Complete);
	// Otherwise the current name prevails; the fixture's becomes an alias once.
	CHECK(db::decideSeedName(true, true, "current", false, true, "older", false) == SeedAction::Alias);
	CHECK(db::decideSeedName(true, true, "current", false, true, "older", true) == SeedAction::None);
	CHECK(db::decideSeedName(true, true, cut16, false, true, cut16 + "qrs", false) == SeedAction::Alias);
	CHECK(db::decideSeedName(true, true, cut16, true, true, "zzz", false) == SeedAction::Alias);
	// Case counts (the comparison is by bytes).
	CHECK(db::decideSeedName(true, true, "Name", false, true, "name", false) == SeedAction::Alias);
}

void testArchiveFixtures()
{
	std::vector<fixtures::FixturePlayer> players = {{7, true, "seven"}, {9, false, ""}, {12, true, ""}};
	const std::string pb = fixtures::writePlayers(players);
	std::vector<fixtures::FixturePlayer> pback;
	std::string error;
	CHECK(fixtures::readPlayers(pb, pback, error));
	CHECK(pback.size() == 3 && pback[0].name == "seven" && !pback[1].named && pback[2].named && pback[2].name.empty());
	std::string damaged = pb;
	damaged[17] ^= 1;
	CHECK(!fixtures::readPlayers(damaged, pback, error));

	std::vector<fixtures::FixtureScore> scores(4);
	scores[0] = {0, 500, 7, 3, true, 6000, true, std::string("\x78\x9c\x03\x00\x00\x00\x00\x01", 8)};
	scores[1] = {0, 400, 9, 3, true, 6100, false, ""};
	scores[2] = {2, 50, 7, 0, true, 9000, false, ""};
	scores[3] = {0, 300, 12, 1, false, 0, false, ""};
	const std::string sb = fixtures::writeScores(scores);
	std::vector<fixtures::FixtureScore> sback;
	CHECK(fixtures::readScores(sb, sback, error));
	CHECK(sback.size() == 4);
	// Sorted: type, board, best first.
	CHECK(sback[0].id == 300 && !sback[0].hasOgScore);
	CHECK(sback[1].id == 400 && sback[2].id == 500 && sback[2].hasReplay && sback[2].replay.size() == 8);
	CHECK(sback[3].board == 2 && sback[3].ogScore == 9000);
	const fixtures::ScoresSummary sum = fixtures::summarize(sback);
	CHECK(sum.scores[0] == 3 && sum.replays[0] == 1 && sum.scores[2] == 1 && sum.scores[3] == 0);
	damaged = sb;
	damaged[damaged.size() - 10] ^= 1;
	CHECK(!fixtures::readScores(damaged, sback, error));
	CHECK(!fixtures::readScores(pb, sback, error)); // a players fixture is not a scores fixture
}

void testScores()
{
	// A level run's score: 90 s, a tick each but the winning one, 2 s a gold.
	CHECK(scores::levelScore(1, 0) == 5400);
	CHECK(scores::levelScore(469, 15) == 5400 - 468 + 1800);
	CHECK(scores::toSixtieths(112.2) == 6732 && scores::toSixtieths(344.833) == 20690);
	// Unfolded ids: above every replay id, distinct per parent and level.
	CHECK(scores::unfoldedId(1, 0, 0) == 1000000000000ULL);
	CHECK(scores::unfoldedId(2, 4294967295U, 24) == 2000000000000ULL + 429496729500ULL + 24);
	CHECK(scores::unfoldedId(1, 7, 4) + 1 == scores::unfoldedId(1, 8, 0) - 95);
	scores::Board b;
	CHECK(scores::parseBoard("story", b) && b == scores::Board::Story);
	CHECK(!scores::parseBoard("levels", b));
	CHECK(scores::boardInfo(scores::Board::Userlevel).replays == std::string("level_replays"));
	CHECK(scores::boardInfo(scores::Board::Episode).levels == 5 && scores::boardInfo(scores::Board::Story).levels == 25);
}

// runProgram passes arguments through unchanged: this program run again
// with --echo-args writes what it got.
void testProcess(const char* self)
{
	const std::vector<std::string> args{self, "--echo-args", "", "with space", "quote\"inside", "trailing\\",
		"back\\\\\"slash", "tab\there", "ünï"};
	const std::string out = (std::filesystem::temp_directory_path() / "apipp_tests_echo.txt").string();
	std::string error;
	const int status = util::runProgram(args, out, error);
	std::string got;
	CHECK(status == 0 && util::readFile(out, got));
	std::string want;
	for (size_t i = 2; i < args.size(); i++) {
		want += "[" + args[i] + "]\n";
	}
	CHECK(got == want);
	std::filesystem::remove(out);
	CHECK(util::runProgram({"apipp-no-such-program-here"}, "", error) != 0);
}

// The pipeline's scheduler, on a simulated clock: requests of 0.4 s.
// New intervals while it runs (the config command at start's prompt).
void testSchedulerIntervals()
{
	pipeline::Scheduler s;
	s.add("a", 300, 0);
	s.add("b", -1, 0);
	s.add("c", 60, 0);
	s.ran(0, 0, 1);       // a: due at 300
	s.ran(2, 0, 1);       // c: due at 60
	s.setInterval(0, 10, 100);   // shorter: due within 10 s of now
	CHECK(s.interval(0) == 10 && s.due(0) == 110);
	s.setInterval(1, 5, 100);    // off to on: due now
	CHECK(s.interval(1) == 5 && s.due(1) == 100);
	s.setInterval(2, 3600, 20);  // longer: its turn stays
	CHECK(s.interval(2) == 3600 && s.due(2) == 60);
	s.setInterval(2, -1, 20);    // off
	double wait = 0;
	CHECK(s.interval(2) < 0 && s.pick(1000, {false, false, true}, wait) < 0 && wait < 0);
	s.setInterval(0, 0, 100);    // full throttle: due now
	CHECK(s.due(0) == 100);
}

void testScheduler()
{
	struct Run {
		int task;
		double lateness; // how long after it was due it started
	};
	auto simulate = [](pipeline::Scheduler& s, const std::vector<bool>& work, double until, std::vector<Run>& runs) {
		double now = 0;
		while (now < until) {
			double wait = 0;
			const int t = s.pick(now, work, wait);
			if (t < 0) {
				if (wait < 0) {
					break;
				}
				now += wait;
				continue;
			}
			runs.push_back({t, now - s.due(t)});
			now += 0.4;
			s.ran(t, now - 0.4, now);
		}
	};
	auto tally = [](const std::vector<Run>& runs, int task, double& worst) {
		int n = 0;
		worst = 0;
		for (const Run& r : runs) {
			if (r.task == task) {
				n++;
				worst = std::max(worst, r.lateness);
			}
		}
		return n;
	};

	// Periodic tasks keep their cadence beside two at full throttle, which
	// share the rest; a periodic one waits at most for one request of each
	// other task.
	{
		pipeline::Scheduler s;
		const int every20 = s.add("every 20 s", 20, 0);
		const int every5 = s.add("every 5 s", 5, 0);
		const int full1 = s.add("full throttle", 0, 0);
		const int full2 = s.add("full throttle too", 0, 0);
		const int off = s.add("off", -1, 0);
		std::vector<Run> runs;
		simulate(s, {true, true, true, true, true}, 3600, runs);
		double worst20 = 0, worst5 = 0, worstFull = 0;
		CHECK(tally(runs, every20, worst20) >= 179 && tally(runs, every20, worst20) <= 181);
		CHECK(tally(runs, every5, worst5) >= 719 && tally(runs, every5, worst5) <= 721);
		CHECK(worst20 <= 1.2 + 1e-9 && worst5 <= 1.2 + 1e-9);
		const int a = tally(runs, full1, worstFull), b = tally(runs, full2, worstFull);
		CHECK(a + b + 180 + 720 >= static_cast<int>(3600 / 0.4) - 2);
		CHECK(a - b <= 1 && b - a <= 1);
		CHECK(tally(runs, off, worstFull) == 0);
	}
	// Without full-throttle tasks: idle time between requests, no bursts.
	{
		pipeline::Scheduler s;
		const int every10 = s.add("every 10 s", 10, 0);
		std::vector<Run> runs;
		simulate(s, {true}, 100, runs);
		double worst = 0;
		CHECK(tally(runs, every10, worst) == 10 && worst < 1e-9);
	}
	// A task without work is not picked; nothing due: the wait until one is.
	{
		pipeline::Scheduler s;
		s.add("no work", 0, 0);
		const int later = s.add("later", 30, 0);
		double wait = 0;
		CHECK(s.pick(0, {false, true}, wait) == later);
		s.ran(later, 0, 0.4);
		CHECK(s.pick(1, {false, true}, wait) == -1 && wait > 28.9 && wait < 29.1);
		CHECK(s.pick(1, {false, false}, wait) == -1 && wait < 0);
	}
	// A periodic task that starts far behind (after an outage) runs once,
	// then an interval later: no turns made up.
	{
		pipeline::Scheduler s;
		const int t = s.add("every 5 s", 5, 0);
		double wait = 0;
		CHECK(s.pick(100, {true}, wait) == t);
		s.ran(t, 100, 100.4);
		CHECK(s.pick(100.4, {true}, wait) == -1 && wait > 4.5 && wait < 4.7);
		CHECK(s.pick(105, {true}, wait) == t);
		s.ran(t, 105, 105.4);
		CHECK(s.pick(105.4, {true}, wait) == -1 && wait > 4.5 && wait < 4.7);
	}
	// Due at once at the start, several periodic tasks run one after another,
	// then each on its own cadence (no task runs twice in a row).
	{
		pipeline::Scheduler s;
		for (int k = 0; k < 9; k++) {
			s.add("task", 5, 0);
		}
		std::vector<Run> runs;
		simulate(s, std::vector<bool>(9, true), 60, runs);
		bool twice = false;
		for (size_t k = 1; k < runs.size(); k++) {
			twice = twice || runs[k].task == runs[k - 1].task;
		}
		CHECK(!twice && runs.size() >= 9 * 11 && runs.size() <= 9 * 12);
	}
}

// Failed requests: the pause, and when an item is passed over.
// The new runs' replays, queued (each once, at most the limit), taken in
// order, saved and read back; the newest userlevels' turns.
void testFreshReplays()
{
	pipeline::FreshReplays q(4);
	CHECK(q.size() == 0 && q.save().empty());
	const uint64_t c0 = q.changes();
	CHECK(q.add({{0, 5960001}, {1, 700}, {0, 5960001}}) == 2 && q.size() == 2 && q.changes() == c0 + 1);
	CHECK(q.add({{0, 5960001}}) == 0 && q.changes() == c0 + 1); // (nothing new: no change)
	CHECK(q.add({{2, 9}, {0, 1}, {0, 2}}) == 2 && q.size() == 4); // the limit
	pipeline::FreshReplays::Item f;
	CHECK(q.front(f) && f == pipeline::FreshReplays::Item(0, 5960001));
	CHECK(q.save() == "0:5960001,1:700,2:9,0:1");
	q.drop(f);
	q.drop({9, 9}); // (not queued: no change)
	CHECK(q.front(f) && f == pipeline::FreshReplays::Item(1, 700) && q.size() == 3 && q.head(2).size() == 2 &&
		q.head(9).size() == 3);
	CHECK(q.add({{0, 5960001}}) == 1); // queued again once taken out
	pipeline::FreshReplays r;
	r.load(q.save() + ",bad,3:1,0:,0:x,:5,1:42");
	CHECK(r.save() == "1:700,2:9,0:1,0:5960001,1:42");
	r.load("");
	CHECK(r.size() == 0);
	int newest = 0;
	for (uint64_t pick = 1; pick <= 100; pick++) {
		newest += pipeline::newestTurn(pick, 10) ? 1 : 0;
	}
	CHECK(newest == 10 && pipeline::newestTurn(10, 10) && !pipeline::newestTurn(9, 10) && !pipeline::newestTurn(10, 0) &&
		pipeline::newestTurn(3, 1));
}

void testFailurePolicy()
{
	// retries 3 (4 tries), delay 10 s, at most 300 s.
	{
		pipeline::FailurePolicy f(3, 10, 300);
		CHECK(!f.failed(1, 0) && f.pauseUntil() == 10);
		CHECK(!f.failed(1, 10) && f.pauseUntil() == 30);  // 20 s: the second in a row
		CHECK(!f.failed(1, 30) && f.pauseUntil() == 70);  // 40 s
		// An outage: nothing has succeeded since the item first failed, so
		// it is never passed over, however often it fails.
		bool passed = false;
		for (int k = 0; k < 20; k++) {
			passed = passed || f.failed(1, 100 + k * 300);
		}
		CHECK(!passed && f.pauseUntil() == 100 + 19 * 300 + 300); // capped at 300 s
		f.succeeded(2, 7000);
		CHECK(f.pauseUntil() == 0);
	}
	// One item fails while others succeed: passed over at its 4th failure.
	{
		pipeline::FailurePolicy f(3, 10, 300);
		CHECK(!f.failed(5, 0));
		f.succeeded(6, 1);
		CHECK(!f.failed(5, 2));
		f.succeeded(7, 3);
		CHECK(!f.failed(5, 4));
		f.succeeded(6, 5);
		CHECK(f.failed(5, 6));   // the 4th: passed over
		CHECK(!f.failed(5, 7));  // the next item there starts its own count
		// Another item's success does not reset this one's count.
		f.succeeded(6, 8);
		CHECK(!f.failed(5, 9) && !f.failed(5, 10) && f.failed(5, 11));
	}
	// retries 0: passed over at a failure once something succeeded after
	// the item's first failure.
	{
		pipeline::FailurePolicy f(0, 0, 300);
		CHECK(!f.failed(1, 0));  // nothing succeeded yet
		f.succeeded(2, 1);
		CHECK(f.failed(1, 2));   // a success came after its first failure
		CHECK(!f.failed(3, 3));  // a new item: nothing succeeded since it first failed
		f.succeeded(4, 4);
		CHECK(f.failed(3, 5) && f.pauseUntil() > 5);
	}
}

// What the server sends for a board without scores.
void testAnswers()
{
	CHECK(scores::emptyBoard("{\"scores\": [], \"query_type\": 0, \"level_id\": 99999999}", 0, 99999999));
	CHECK(scores::emptyBoard("{\"scores\":[],\"query_type\":0,\"episode_id\":12}", 1, 12));
	CHECK(!scores::emptyBoard("{\"scores\":[],\"query_type\":0,\"episode_id\":12}", 0, 12));
	CHECK(!scores::emptyBoard("{\"scores\":[],\"query_type\":0,\"level_id\":13}", 0, 12));
	CHECK(!scores::emptyBoard("{\"scores\":[],\"query_type\":1,\"level_id\":12}", 0, 12));
	CHECK(!scores::emptyBoard("{\"scores\":[{\"score\":1}],\"query_type\":0,\"level_id\":12}", 0, 12));
	CHECK(!scores::emptyBoard("", 0, 12));
	CHECK(!scores::emptyBoard("-1", 0, 12));
	const std::map<int, std::string> names =
		scores::fullNames("{\"scores\":[{\"replay_id\":5,\"user_name\":\"a long name, longer than 16\"}]}");
	CHECK(names.size() == 1 && names.at(5) == "a long name, longer than 16");
	CHECK(scores::serverScore(179950) == 10797); // 179.950 s
}

// The intervals: 0 (full throttle) and -1 (off) are allowed.
void testConfig()
{
	const std::filesystem::path file = std::filesystem::temp_directory_path() / "apipp_tests_config.toml";
	auto load = [&file](const std::string& text, app::Config& config, std::string& error) {
		FILE* f = std::fopen(file.string().c_str(), "wb");
		std::fwrite(text.data(), 1, text.size(), f);
		std::fclose(f);
		return app::loadConfig(file.string(), config, error);
	};
	app::Config config;
	std::string error;
	CHECK(load("", config, error) && config.scores.campaignInterval == 20 && config.scores.userlevelInterval == 10 &&
		config.scores.replayInterval == 5 && config.userlevels.newestInterval == 300);
	CHECK(config.scores.replayRetryInterval == 86400);
	app::Config c5;
	CHECK(load("[scores]\nreplay_retry_interval = -1\n", c5, error) && c5.scores.replayRetryInterval == -1);
	app::Config c2;
	CHECK(load("[scores]\ncampaign_interval = 0\nreplay_interval = -1\n[userlevels]\nsweep_interval = 0\n", c2, error) &&
		c2.scores.campaignInterval == 0 && c2.scores.replayInterval == -1 && c2.userlevels.sweepInterval == 0);
	app::Config c3;
	CHECK(!load("[scores]\nreplay_interval = -2\n", c3, error));
	app::Config c4;
	CHECK(!load("[scores]\nreplays = 5\n", c4, error));
	CHECK(config.network.rateWindow == 300 && config.network.reportRefresh == 1 && config.network.color);
	app::Config c6;
	CHECK(load("[network]\nrate_window = 60\nreport_refresh = 0.5\ncolor = false\n", c6, error) &&
		c6.network.rateWindow == 60 && c6.network.reportRefresh == 0.5 && !c6.network.color);
	app::Config c7;
	CHECK(!load("[network]\nrate_window = 5\n", c7, error)); // below 10 s
	app::Config c8;
	CHECK(!load("[network]\nreport_refresh = \"fast\"\n", c8, error));
	// [web]
	CHECK(config.web.enabled && config.web.address == "0.0.0.0" && config.web.effectivePort() == 80 &&
		config.web.palette == "vasquez" && config.web.latestLevelScores == 5 && config.web.latestEpisodeScores == 3 &&
		config.web.latestStoryScores == 3 && config.web.latestUserlevels == 5 && config.scores.userlevelNewestEvery == 10 &&
		config.scores.userlevelNewestCount == 100 &&
		config.web.latestTop == 20 && config.web.links.size() == 1 && config.web.links[0].name == "Discord");
	CHECK(config.web.colors.solidText.swatch == "MENU" && config.web.colors.solidText.index == 28);
	// A key an earlier version had: what replaced it.
	app::Config old;
	CHECK(!load("[web]\nlatest_scores = 5\n", old, error) && error.find("[web] latest_scores is now latest_level_scores, "
		"latest_episode_scores and latest_story_scores") != std::string::npos);
	CHECK(!load("[web]\nlatest_scorez = 5\n", old, error) && error.find("has no key \"latest_scorez\"") != std::string::npos);
	CHECK(load("[scores]\nuserlevel_newest_every = 0\nuserlevel_newest_count = 50\n", old, error) &&
		old.scores.userlevelNewestEvery == 0 && old.scores.userlevelNewestCount == 50);
	CHECK(!load("[scores]\nuserlevel_newest_count = 0\n", old, error));
	app::Config w1;
	CHECK(load("[web]\nport = 8080\npalette = \"Classic\"\nlinks = [{ name = \"a\", url = \"https://a.example\" },"
		" { name = \"b\", url = \"/b\" }]\n[web.colors]\nbackground = [\"MENU\", 41]\n", w1, error) &&
		w1.web.effectivePort() == 8080 && w1.web.links.size() == 2 && w1.web.links[1].url == "/b" &&
		w1.web.colors.background.swatch == "MENU" && w1.web.colors.background.index == 41 &&
		w1.web.colors.text.swatch == "NINJA");
	app::Config w2;
	CHECK(load("[web]\ntls_cert = \"c.pem\"\ntls_key = \"k.pem\"\n", w2, error) && w2.web.effectivePort() == 443);
	const char* const bad[] = {
		"[web]\npalette = \"nope\"\n",
		"[web.colors]\ntext = [\"NINJA\", 4]\n",          // NINJA has 0 to 3
		"[web.colors]\ntext = [\"NINJAS\", 0]\n",
		"[web.colors]\ntext = \"NINJA 0\"\n",
		"[web.colors]\nlinks = [\"NINJA\", 0]\n",          // no such colour
		"[web]\nlinks = [{ name = \"x\", url = \"javascript:alert(1)\" }]\n",
		"[web]\ntls_cert = \"c.pem\"\n",
		"[web]\nport = 70000\n",
		"[web]\ncolors = 3\n",
	};
	for (const char* text : bad) {
		app::Config w;
		CHECK(!load(text, w, error));
	}
	std::filesystem::remove(file);
	CHECK(config.web.frame);
	app::Config w3;
	CHECK(app::loadConfigText("[web]\nframe = false\n", "t.toml", w3, error) && !w3.web.frame);

	// The fields: unique names, and each default written as TOML reads back
	// the same (every field, every type).
	std::string document, section;
	std::vector<std::string> names;
	for (const app::Field& f : app::configFields()) {
		names.push_back(f.name());
		CHECK(app::findField(f.name()) == &f);
		if (f.type == app::FieldType::Secret) {
			continue;
		}
		if (section != f.section) {
			section = f.section;
			document += "[" + section + "]\n";
		}
		document += std::string(f.key) + " = " + app::fieldValue(f, config) + "\n";
	}
	std::sort(names.begin(), names.end());
	CHECK(std::adjacent_find(names.begin(), names.end()) == names.end() && names.size() == 68);
	app::Config round;
	round.web.links.clear();
	round.web.palette = "Classic";
	CHECK(app::loadConfigText(document, "all.toml", round, error));
	for (const app::Field& f : app::configFields()) {
		CHECK(app::sameValue(f, round, config));
	}
	CHECK(app::fieldValue(*app::findField("web.colors.solid_text"), config) == "[\"MENU\", 28]");
	CHECK(app::fieldValue(*app::findField("web.links"), config) == "[{ name = \"Discord\", url = \"https://discord.gg/nplusplus\" }]");
	CHECK(app::fieldValue(*app::findField("network.report_refresh"), config) == "1" &&
		app::fieldValue(*app::findField("database.password"), config).empty());
	CHECK(app::tomlString("a\"b\\c\n\x01") == "\"a\\\"b\\\\c\\n\\u0001\"");
	app::Config one;
	CHECK(app::readField(*app::findField("web.port"), "8080", one, error) && one.web.port == 8080);
	CHECK(!app::readField(*app::findField("web.port"), "70000", one, error) && one.web.port == 8080);
	CHECK(!app::readField(*app::findField("web.port"), "\"80\"", one, error));
	CHECK(!app::readField(*app::findField("web.frame"), "yes", one, error) && error.find("not a TOML value") != std::string::npos);
	CHECK(app::readField(*app::findField("network.rate_window"), "60.5", one, error) && one.network.rateWindow == 60.5);
	// A secret from the variable its _env key names.
#ifdef _WIN32
	_putenv_s("APIPP_TEST_SECRET", "s3");
#else
	setenv("APIPP_TEST_SECRET", "s3", 1);
#endif
	app::Config env;
	CHECK(app::loadConfigText("[database]\npassword = \"file\"\npassword_env = \"APIPP_TEST_SECRET\"\n", "e.toml", env, error) &&
		env.database.password == "s3" && env.database.passwordEnv == "APIPP_TEST_SECRET");
}

// The TOML editor: values replaced in place, keys added and taken out, the
// rest of the text as it was.
void testTomlEdit()
{
	std::string error;
	const std::string start = "# top\n[web]\nport = 80 # the port\n\n# colours\n[web.colors]\nsolid = [\n  \"MENU\", 28, # a comment ]\n]\n";
	std::string t = start;
	CHECK(app::setTomlValue(t, {"web", "port"}, "8080", error) &&
		t == "# top\n[web]\nport = 8080 # the port\n\n# colours\n[web.colors]\nsolid = [\n  \"MENU\", 28, # a comment ]\n]\n");
	CHECK(app::setTomlValue(t, {"web", "palette"}, "\"Classic\"", error) &&
		t.find("port = 8080 # the port\npalette = \"Classic\"\n\n# colours\n") != std::string::npos);
	CHECK(app::setTomlValue(t, {"web", "colors", "text"}, "[\"NINJA\", 1]", error) &&
		t.find("]\ntext = [\"NINJA\", 1]\n") != std::string::npos);
	CHECK(app::setTomlValue(t, {"scores", "replay_interval"}, "-1", error) && t.size() > 32 &&
		t.compare(t.size() - 32, 32, "\n\n[scores]\nreplay_interval = -1\n") == 0);
	app::Config c;
	CHECK(app::loadConfigText(t, "t.toml", c, error) && c.web.port == 8080 && c.web.palette == "Classic" &&
		c.web.colors.text.index == 1 && c.web.colors.solid.index == 28 && c.scores.replayInterval == -1);
	bool removed = false;
	CHECK(app::removeTomlValue(t, {"web", "colors", "solid"}, removed, error) && removed &&
		t.find("solid") == std::string::npos && t.find("[web.colors]\ntext") != std::string::npos);
	CHECK(app::removeTomlValue(t, {"web", "threads"}, removed, error) && !removed);
	app::TomlLayout layout;
	CHECK(app::scanToml(start, layout, error) && layout.entries.size() == 2 && layout.headers.size() == 2 &&
		layout.entries[1].path == std::vector<std::string>({"web", "colors", "solid"}));
	// Strings with # and quotes in them, a multi-line one, a dotted key.
	std::string s = "[general]\nngine = \"a # b \\\" c\" # d\n[web]\nlinks = [{ name = \"\"\"x\n]\"\"\", url = '/a' }]\ncolors.solid = [\"MENU\", 1]\n";
	CHECK(app::setTomlValue(s, {"general", "ngine"}, "\"n\"", error) && s.compare(0, 26, "[general]\nngine = \"n\" # d\n") == 0);
	CHECK(app::setTomlValue(s, {"web", "colors", "solid"}, "[\"MENU\", 2]", error) &&
		s.find("colors.solid = [\"MENU\", 2]\n") != std::string::npos);
	CHECK(app::setTomlValue(s, {"web", "links"}, "[]", error) && s.find("links = []\ncolors.solid") != std::string::npos);
	// An inline table: by hand.
	std::string inl = "[server]\npaths = { get_scores = \"a\" }\n";
	CHECK(!app::setTomlValue(inl, {"server", "paths", "get_scores"}, "\"b\"", error) &&
		error.find("inline table") != std::string::npos && inl == "[server]\npaths = { get_scores = \"a\" }\n");
	// Windows line ends kept; a last line without one.
	std::string crlf = "[web]\r\nport = 80\r\n";
	CHECK(app::setTomlValue(crlf, {"web", "palette"}, "\"x\"", error) && crlf == "[web]\r\nport = 80\r\npalette = \"x\"\r\n");
	std::string open = "[web]\nport = 80";
	CHECK(app::setTomlValue(open, {"web", "frame"}, "false", error) && open == "[web]\nport = 80\nframe = false\n");
	std::string empty;
	CHECK(app::setTomlValue(empty, {"web", "frame"}, "false", error) && empty == "[web]\nframe = false\n");
	CHECK(app::tomlKey("solid_text") == "solid_text" && app::tomlKey("a b") == "\"a b\"");
	// A key added then taken out: the text as it was (the table it brought
	// goes with it), but for a table a comment tells of.
	for (const std::string& original : {std::string("[web]\ngame_dir = 'x'\n"), std::string("[web]\r\ngame_dir = 'x'\r\n"),
			 std::string("[web]\ngame_dir = 'x'"), std::string()}) {
		std::string r = original;
		CHECK(app::setTomlValue(r, {"web", "colors", "solid"}, "[\"MENU\", 1]", error) && r != original);
		CHECK(app::removeTomlValue(r, {"web", "colors", "solid"}, removed, error) && removed &&
			(r == original || (!original.empty() && original.back() != '\n' && r == original + "\n")));
	}
	std::string middle = "[web.colors]\nsolid = [\"MENU\", 1]\n\n[scores]\nreplay_interval = 1\n";
	CHECK(app::removeTomlValue(middle, {"web", "colors", "solid"}, removed, error) && middle == "[scores]\nreplay_interval = 1\n");
	std::string told = "[a]\nx = 1\n# the colours\n[web.colors]\nsolid = [\"MENU\", 1]\n";
	CHECK(app::removeTomlValue(told, {"web", "colors", "solid"}, removed, error) && told == "[a]\nx = 1\n# the colours\n[web.colors]\n");
}

// The config command on a file: shown, changed, refused, reset.
void testSettings()
{
	const std::filesystem::path file = std::filesystem::temp_directory_path() / "apipp_tests_settings.toml";
	const std::string path = file.string();
	std::filesystem::remove(file);
	auto read = [&path] {
		std::string text;
		util::readFile(path, text);
		return text;
	};
	std::string out, error;
	CHECK(app::describeSettings(path, "web.palette", nullptr, out, error) && out.find("web.palette = \"vasquez\" (the default: no file") == 0);
	app::SettingChange ch;
	std::string v = "Classic";
	CHECK(app::changeSetting(path, "web.palette", &v, ch, error) && ch.fileChanged && read() == "[web]\npalette = \"Classic\"\n");
	CHECK(ch.message.find("(was \"vasquez\"): saved to") != std::string::npos && ch.fresh.web.palette == "Classic");
	CHECK(app::changeSetting(path, "web.palette", &v, ch, error) && !ch.fileChanged && ch.message.find("already") != std::string::npos);
	v = "MENU, 3";
	CHECK(app::changeSetting(path, "web.colors.solid", &v, ch, error) && read().find("[web.colors]\nsolid = [\"MENU\", 3]\n") != std::string::npos);
	v = "0.5";
	CHECK(app::changeSetting(path, "network.report_refresh", &v, ch, error) && ch.fresh.network.reportRefresh == 0.5);
	v = "/x/get_scores";
	CHECK(app::changeSetting(path, "server.paths.get_scores", &v, ch, error) &&
		ch.fresh.server.paths["get_scores"] == "/x/get_scores" && read().find("[server.paths]\nget_scores = \"/x/get_scores\"") != std::string::npos);
	const std::string before = read();
	v = "x";
	CHECK(!app::changeSetting(path, "server.paths.nope", &v, ch, error) && error.find("no request") != std::string::npos);
	CHECK(!app::changeSetting(path, "web.port", &v, ch, error) && read() == before);
	v = "c.pem"; // tls_key missing: the whole file is checked
	CHECK(!app::changeSetting(path, "web.tls_cert", &v, ch, error) && error.find("not saved") == 0 && read() == before);
	v = "nope";
	CHECK(!app::changeSetting(path, "web.palette", &v, ch, error) && read() == before);
	v = "hunter2";
	CHECK(!app::changeSetting(path, "database.password", &v, ch, error) && error.find("secret") != std::string::npos && read() == before);
	CHECK(!app::changeSetting(path, "web.nope", &v, ch, error) && error.find("no setting") == 0);
	CHECK(app::changeSetting(path, "web.palette", nullptr, ch, error) && ch.after == "\"vasquez\"" &&
		read().find("palette") == std::string::npos && ch.message.find("taken out of") != std::string::npos);
	CHECK(app::changeSetting(path, "web.palette", nullptr, ch, error) && ch.message.find("is not in") != std::string::npos);
	CHECK(app::describeSettings(path, "", nullptr, out, error) && out.find("[web.colors]\n") != std::string::npos &&
		out.find("solid = [\"MENU\", 3]") != std::string::npos && out.find("# default, live") != std::string::npos &&
		out.find("password = (hidden: not set)") != std::string::npos);
	CHECK(app::describeSettings(path, "web.colors", nullptr, out, error) && out.find("[web]") == std::string::npos &&
		out.find("[web.colors]") == 0);
	app::Config running;
	running.web.port = 8080;
	CHECK(app::describeSettings(path, "web.port", &running, out, error) && out.find("This start runs with 8080 until") != std::string::npos &&
		out.find("next start") != std::string::npos);
	CHECK(app::describeSettings(path, "database.password", &running, out, error) && out.find("(hidden: not set)") != std::string::npos);
	// Changed and reset: the file as it was, written in place (no copy left).
	const std::string kept = read();
	v = "MENU 7";
	CHECK(app::changeSetting(path, "web.colors.border", &v, ch, error) && read() != kept);
	CHECK(app::changeSetting(path, "web.colors.border", nullptr, ch, error) && read() == kept);
	CHECK(!std::filesystem::exists(path + ".new"));
	std::filesystem::remove(file);
}

// The pages: palettes, escaping, the theme, and the server itself on a
// loopback port, with figures of its own.
void testWeb()
{
	CHECK(web::paletteCount() == 123 && web::paletteName(web::paletteIndex("vasquez")) == "vasquez");
	CHECK(web::paletteIndex("VASQUEZ") == web::paletteIndex("vasquez") && web::paletteIndex("nope") < 0);
	// The colours the user gave for vasquez.
	const int v = web::paletteIndex("vasquez");
	const std::pair<std::pair<const char*, int>, const char*> expected[] = {{{"BACKGROUND", 2}, "#8c9487"},
		{{"BACKGROUND", 0}, "#4f564d"}, {{"BACKGROUND", 1}, "#4f564d"}, {{"NINJA", 0}, "#000000"},
		{{"NINJA", 1}, "#eddc54"}, {{"MENU", 28}, "#ecffdf"}, {{"TIME_BAR", 0}, "#fecc04"}};
	for (const auto& [ref, hex] : expected) {
		web::Rgb rgb;
		CHECK(web::paletteColour(v, ref.first, ref.second, rgb) && web::cssColour(rgb) == hex);
	}
	web::Rgb rgb;
	CHECK(web::swatchSize("NINJA") == 4 && web::swatchSize("MENU") == 42 && web::swatchSize("X") < 0);
	CHECK(!web::paletteColour(v, "NINJA", 4, rgb) && !web::paletteColour(v, "X", 0, rgb) &&
		!web::paletteColour(123, "NINJA", 0, rgb) && !web::paletteColour(v, "NINJA", -1, rgb));
	CHECK(web::swatchNames().size() == 35);

	CHECK(web::escape("<a href=\"x\">&'</a>") == "&lt;a href=&quot;x&quot;&gt;&amp;&#39;&lt;/a&gt;");
	const std::pair<uint64_t, const char*> ordinals[] = {{0, "0th"}, {1, "1st"}, {2, "2nd"}, {3, "3rd"}, {4, "4th"},
		{11, "11th"}, {12, "12th"}, {13, "13th"}, {21, "21st"}, {22, "22nd"}, {101, "101st"}, {111, "111th"}, {1013, "1013th"}};
	for (const auto& [n, text] : ordinals) {
		CHECK(web::ordinal(n) == text);
	}

	app::Config config;
	web::Fonts fonts;
	fonts.regular = fonts.bold = true;
	const std::string theme = web::themeCss(config.web, fonts);
	CHECK(theme.find("--background: #8c9487;") != std::string::npos && theme.find("--solid-link: #fecc04;") != std::string::npos);
	CHECK(theme.find("Sys-Bold.otf") != std::string::npos && theme.find("Sys-Italic.otf") == std::string::npos);

	// The server, with figures of its own.
	struct Fake : web::SideSource {
		web::SideData data;
		web::SideData side() const override { return data; }
	} fake;
	fake.data.listsReady = true;
	fake.data.stats.ready = true;
	fake.data.stats.levels = 4690;
	fake.data.stats.scoresTotal = 1234567;
	web::LatestScore s;
	s.playerId = 5;
	s.player = "<b>x</b>";
	s.board = "SI-A-00-00";
	s.boardId = 12;
	s.rank = 3;
	s.time = "2026-12-30 14:05";
	fake.data.scores[0].push_back(s);
	s.type = 1;
	s.board = "SI-A-00";
	s.boardId = 77;
	fake.data.scores[1].push_back(s);
	fake.data.scoreLists[2] = false; // ([web] latest_story_scores = 0)
	web::LatestUserlevel u;
	u.id = 30000;
	u.name = "a & b";
	u.authorId = 7;
	u.time = "2021-05-06 07:08";
	fake.data.userlevels.push_back(u);
	config.web.address = "127.0.0.1";
	web::WebServer server(config, fake, nullptr);
	std::string error;
	CHECK(server.bind(error, true) && server.port() > 0);
	server.start();
	httplib::Client client("127.0.0.1", server.port());
	client.set_connection_timeout(5);
	client.set_read_timeout(5);
	auto home = client.Get("/");
	CHECK(home && home->status == 200 && home->get_header_value("Content-Type").find("text/html") == 0);
	if (home) {
		const std::string& b = home->body;
		CHECK(b.find("<div id=\"logo\"><a href=\"/\">API++</a></div>") != std::string::npos);
		CHECK(b.find("&lt;b&gt;x&lt;/b&gt;") != std::string::npos && b.find("<b>x</b>") == std::string::npos);
		CHECK(b.find("SI-A-00-00") != std::string::npos && b.find(">3rd<") != std::string::npos);
		CHECK(b.find("a &amp; b") != std::string::npos && b.find("player 7") != std::string::npos);
		CHECK(b.find("4,690") != std::string::npos && b.find("1,234,567") != std::string::npos);
		CHECK(b.find("href=\"https://discord.gg/nplusplus\"") != std::string::npos);
		CHECK(b.find("Pick a function") != std::string::npos);
		CHECK(home->get_header_value("X-Content-Type-Options") == "nosniff");
		// Links and dates in the side tables.
		CHECK(b.find("<a href=\"/player/5\">&lt;b&gt;x") != std::string::npos);
		CHECK(b.find("<a href=\"/level/12\">SI-A-00-00</a>") != std::string::npos &&
			b.find("<a href=\"/episode/77\">SI-A-00</a>") != std::string::npos);
		// The latest highscores by type, each in its box (none for a list set to 0 rows).
		CHECK(b.find(">Latest level highscores</th>") != std::string::npos &&
			b.find(">Latest episode highscores</th>") != std::string::npos &&
			b.find("Latest story highscores") == std::string::npos &&
			b.find(">Latest level highscores</th>") < b.find("/level/12") && b.find("/level/12") < b.find(">Latest episode"));
		// The built-in icon.
		CHECK(b.find("<link rel=\"icon\" href=\"/favicon.ico\">") != std::string::npos);
		CHECK(b.find("<td class=\"nowrap\" title=\"2026-12-30 14:05 UTC\">2026-12-30</td>") != std::string::npos);
		CHECK(b.find("<a href=\"/userlevel/30000\">a &amp; b</a>") != std::string::npos &&
			b.find("<a href=\"/player/7\"><span class=\"dim\">player 7</span></a>") != std::string::npos &&
			b.find(">2021-05-06<") != std::string::npos);
		// The Config box, the frame, the default palette's theme.
		CHECK(b.find("id=\"config-palette\"") != std::string::npos &&
			b.find("<option value=\"\" selected>default (vasquez)</option>") != std::string::npos &&
			b.find("name=\"back\" value=\"/\"") != std::string::npos);
		CHECK(b.find("<body class=\"framed decor decor-dynamic\">") != std::string::npos);
		// The decor (dynamic, no cookie): gold between the bar's links, the
		// floor guard on it, the drone inside the frame, the deathball.
		CHECK(b.find("<a href=\"/scores\">scores</a> <svg class=\"sprite gold\" viewBox=\"-11 -11 22 22\" aria-hidden=\"true\" "
			"focusable=\"false\">") != std::string::npos);
		CHECK(b.find("<svg id=\"floorguard\" class=\"sprite entity\"") > b.find("<nav id=\"menu\">") &&
			b.find("<svg id=\"floorguard\"") < b.find("</nav>") && b.find("<svg id=\"zap-drone\"") > b.find("</nav>") &&
			b.find("<svg id=\"deathball\"") != std::string::npos && b.find("style=\"") == std::string::npos);
		CHECK(b.find("<input type=\"radio\" name=\"decor\" value=\"dynamic\" checked>") != std::string::npos &&
			b.find("value=\"none\">") != std::string::npos);
		CHECK(b.find("/theme.css?p=" + std::to_string(web::paletteIndex("vasquez")) + "&amp;v=") != std::string::npos);
		CHECK(b.find("Latest level highscores") < b.find("Search") && b.find(">Search<") < b.find(">Config<") &&
			b.find(">Config<") < b.find(">Stats<"));
	}
	// A visitor's palette: /config sets the cookie and goes back.
	const int classic = web::paletteIndex("Classic");
	auto set = client.Get("/config?palette=Classic&back=%2Fsearch%3Fq%3Da");
	CHECK(set && set->status == 303 && set->get_header_value("Location") == "/search?q=a" &&
		set->get_header_value("Set-Cookie").find("palette=classic; Path=/") == 0);
	auto unset = client.Get("/config?palette=&back=/");
	CHECK(unset && unset->status == 303 && unset->get_header_value("Set-Cookie").find("Max-Age=0") != std::string::npos);
	auto away = client.Get("/config?palette=Classic&back=//evil.example/");
	CHECK(away && away->status == 303 && away->get_header_value("Location") == "/");
	auto nope = client.Get("/config?palette=nope");
	CHECK(nope && nope->status == 400 && nope->get_header_value("Set-Cookie").empty());
	// The decor: a cookie (none for the default, dynamic).
	auto still = client.Get("/config?decor=static&back=/");
	CHECK(still && still->status == 303 && still->get_header_value("Set-Cookie").find("decor=static; Path=/") == 0);
	auto moving = client.Get("/config?decor=dynamic&palette=&back=/");
	bool cleared = false;
	if (moving) {
		for (const auto& h : moving->headers) {
			cleared = cleared || (h.first == "Set-Cookie" && h.second.find("decor=; Path=/") == 0 &&
				h.second.find("Max-Age=0") != std::string::npos);
		}
	}
	CHECK(moving && moving->status == 303 && cleared && moving->headers.count("Set-Cookie") == 2);
	auto badDecor = client.Get("/config?decor=loud");
	CHECK(badDecor && badDecor->status == 400 && badDecor->get_header_value("Set-Cookie").empty());
	auto noDecor = client.Get("/", httplib::Headers{{"Cookie", "decor=none"}});
	CHECK(noDecor && noDecor->body.find("<body class=\"framed\">") != std::string::npos &&
		noDecor->body.find("class=\"sprite") == std::string::npos &&
		noDecor->body.find("<a href=\"/scores\">scores</a> <a href=\"/rankings\">") != std::string::npos &&
		noDecor->body.find("value=\"none\" checked>") != std::string::npos);
	auto staticDecor = client.Get("/", httplib::Headers{{"Cookie", "a=b; decor=static"}});
	CHECK(staticDecor && staticDecor->body.find("<body class=\"framed decor decor-static\">") != std::string::npos &&
		staticDecor->body.find("<svg id=\"deathball\"") != std::string::npos);
	CHECK(web::cookieDecor("decor=none") == web::Decor::None && web::cookieDecor("decor=static") == web::Decor::Static &&
		web::cookieDecor("decor=odd") == web::Decor::Dynamic && web::cookieDecor("") == web::Decor::Dynamic &&
		web::cookieValue("a=1; b=x%20y", "b") == "x y" && web::cookieValue("ab=1", "b").empty());
	auto withCookie = client.Get("/", httplib::Headers{{"Cookie", "x=1; palette=Classic"}});
	CHECK(withCookie && withCookie->status == 200 && withCookie->body.find("userlevels") != std::string::npos &&
		withCookie->body.find("/theme.css?p=" + std::to_string(classic) + "&amp;v=") != std::string::npos &&
		withCookie->body.find("<option value=\"classic\" selected>") != std::string::npos &&
		withCookie->body.find("name=\"back\" value=\"/\"") != std::string::npos);
	// The palettes by name (case aside), the default first.
	if (withCookie) {
		std::vector<std::string> names;
		const std::string& b = withCookie->body;
		for (size_t at = b.find("<option value=\"", b.find("id=\"config-palette\"")); at != std::string::npos && at < b.find("</select>", b.find("id=\"config-palette\""));
			 at = b.find("<option value=\"", at + 1)) {
			names.push_back(b.substr(at + 15, b.find('"', at + 15) - at - 15));
		}
		auto lower = [](std::string s) {
			std::transform(s.begin(), s.end(), s.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
			return s;
		};
		CHECK(names.size() == 124 && names[0].empty());
		bool sorted = true;
		for (size_t i = 2; i < names.size(); i++) {
			sorted = sorted && lower(names[i - 1]) <= lower(names[i]);
		}
		CHECK(sorted);
	}
	auto classicTheme = client.Get(("/theme.css?p=" + std::to_string(classic)).c_str());
	auto defaultTheme = client.Get("/theme.css");
	CHECK(classicTheme && defaultTheme && classicTheme->status == 200 && classicTheme->body != defaultTheme->body &&
		classicTheme->body.find("The classic palette") != std::string::npos);
	// The decor's colours: the palette's (vasquez's the sheet's own), the
	// sheet's classes.
	if (defaultTheme && classicTheme) {
		web::Rgb eye;
		web::paletteColour(classic, "ENTITY_FLOOR_GUARD", 1, eye);
		CHECK(defaultTheme->body.find("\t--floorguard-eye: #910a46;\n") != std::string::npos &&
			classicTheme->body.find("\t--floorguard-eye: " + web::cssColour(eye) + ";\n") != std::string::npos &&
			defaultTheme->body.find("\t--eyebat: #FFFFFF;\n") != std::string::npos &&
			defaultTheme->body.find("svg.sprite .d0 { ") != std::string::npos);
	}
	CHECK(web::cookiePalette("a=b; palette=solarized%20dark") == web::paletteIndex("solarized dark") &&
		web::cookiePalette("palette=nope") < 0 && web::cookiePalette("") < 0 && web::cookiePalette("xpalette=Classic") < 0);
	CHECK(web::safeBack("/search?q=a") && !web::safeBack("//x") && !web::safeBack("/\\x") && !web::safeBack("https://x") &&
		!web::safeBack("/config?palette=a") && !web::safeBack("") && !web::safeBack("/a\nb"));
	// The live settings: no frame, another default palette, no links.
	app::Config::Web live = config.web;
	live.frame = false;
	live.palette = "Classic";
	live.links.clear();
	server.setWeb(live);
	auto after = client.Get("/");
	CHECK(after && after->body.find("<body class=\"decor decor-dynamic\">") != std::string::npos &&
		after->body.find("<svg id=\"zap-drone\"") == std::string::npos && after->body.find("default (classic)") != std::string::npos &&
		after->body.find("discord") == std::string::npos &&
		after->body.find("/theme.css?p=" + std::to_string(classic) + "&amp;v=") != std::string::npos);
	server.setWeb(config.web);
	auto style = client.Get("/style.css");
	CHECK(style && style->status == 200 && style->body.find("#columns") != std::string::npos &&
		style->get_header_value("Content-Type").find("text/css") == 0);
	auto themeRes = client.Get("/theme.css");
	CHECK(themeRes && themeRes->status == 200 && themeRes->body.find("--text: #000000;") != std::string::npos);
	auto icon = client.Get("/favicon.ico"); // (web/favicon.ico: no game_dir needed)
	CHECK(icon && icon->status == 200 && icon->get_header_value("Content-Type") == "image/x-icon" && icon->body.size() > 1000 &&
		icon->body.compare(0, 4, std::string("\0\0\1\0", 4)) == 0);
	// A run's page and downloads: no database, 503; a type that is none, no page.
	auto run = client.Get("/score/level/777");
	CHECK(run && run->status == 503 && run->body.find("The database is not available.") != std::string::npos);
	auto runReplay = client.Get("/score/episode/88/replay");
	auto runAttract = client.Get("/score/userlevel/5/attract");
	CHECK(runReplay && runReplay->status == 503 && runAttract && runAttract->status == 503);
	auto notType = client.Get("/score/race/1");
	CHECK(notType && notType->status == 404);
	auto rankings = client.Get("/rankings");
	CHECK(rankings && rankings->status == 503 && rankings->body.find("The database is not available.") != std::string::npos &&
		rankings->body.find("<a href=\"/rankings\" class=\"current\">") != std::string::npos &&
		rankings->body.find("<form id=\"rankings\"") != std::string::npos);
	// The campaign's lists and the spreads: no database, 503 with the form;
	// on the bar.
	auto noPlayers = client.Get("/players");
	CHECK(noPlayers && noPlayers->status == 503 && noPlayers->body.find("The database is not available.") != std::string::npos);
	auto badPlayers = client.Get("/players/block?sort=rank");
	CHECK(badPlayers && badPlayers->status == 400);
	auto noSpreads = client.Get("/spreads");
	CHECK(noSpreads && noSpreads->status == 503 && noSpreads->body.find("<form id=\"spreads\" action=\"/spreads\"") !=
		std::string::npos);
	auto badSpreads = client.Get("/spreads/block?rank_min=4&rank_max=2");
	CHECK(badSpreads && badSpreads->status == 400);
	for (const char* list : {"/levels", "/episodes", "/stories"}) {
		auto l = client.Get(list);
		CHECK(l && l->status == 503 && l->body.find("<form id=\"campaign\" action=\"" + std::string(list) + "\"") !=
			std::string::npos && l->body.find("<a href=\"" + std::string(list) + "\" class=\"current\">") != std::string::npos);
	}
	auto badRanking = client.Get("/rankings?ranking=fastest");
	CHECK(badRanking && badRanking->status == 400 && badRanking->body.find("Rank by count, gold") != std::string::npos);
	auto rankingBlock = client.Get("/rankings/block?ranking=gold");
	CHECK(rankingBlock && rankingBlock->status == 503);
	auto noRandom = client.Get("/random?in=players");
	CHECK(noRandom && noRandom->status == 503);
	auto badRandom = client.Get("/random?in=episodes");
	CHECK(badRandom && badRandom->status == 400 && badRandom->body.find("A random level, userlevel or player.") != std::string::npos);
	CHECK(badRandom->body.find("<button type=\"submit\" formaction=\"/random\" formnovalidate title=\"a random one\">random"
		"</button></form>") != std::string::npos);
	auto noMaxes = client.Get("/maxes");
	CHECK(noMaxes && noMaxes->status == 503 && noMaxes->body.find("The database is not available.") != std::string::npos);
	auto badMaxes = client.Get("/maxes/block?type=any");
	CHECK(badMaxes && badMaxes->status == 400);
	auto noUserlevels = client.Get("/userlevels");
	CHECK(noUserlevels && noUserlevels->status == 503 && noUserlevels->body.find("The database is not available.") != std::string::npos &&
		noUserlevels->body.find("<a href=\"/userlevels\" class=\"current\">") != std::string::npos);
	auto badUserlevels = client.Get("/userlevels?sort=size");
	CHECK(badUserlevels && badUserlevels->status == 400 &&
		badUserlevels->body.find("The list sorts by id, mode, name, author, favs, scores, gold or date.") != std::string::npos);
	auto badUserlevelBlock = client.Get("/userlevels/block?order=up");
	CHECK(badUserlevelBlock && badUserlevelBlock->status == 400);
	auto scores = client.Get("/scores");
	CHECK(scores && scores->status == 503 && scores->body.find("<a href=\"/scores\" class=\"current\">") != std::string::npos &&
		scores->body.find("<form id=\"scores\"") != std::string::npos);
	auto missing = client.Get("/nothing/here");
	CHECK(missing && missing->status == 404 && missing->body.find("There is no page") != std::string::npos);
	auto font = client.Get("/fonts/Sys.otf"); // no game_dir: none served
	CHECK(font && font->status == 404);
	auto post = client.Post("/", "x", "text/plain");
	CHECK(post && post->status >= 400);
	auto script = client.Get("/site.js");
	CHECK(script && script->status == 200 && script->body.find("setUpResults") != std::string::npos &&
		script->get_header_value("Content-Type").find("text/javascript") == 0);
	CHECK(home && home->body.find("<script src=\"/site.js?v=") != std::string::npos);
	auto form = client.Get("/search");
	CHECK(form && form->status == 200 && form->body.find("id=\"search-in\"") != std::string::npos &&
		form->body.find("id=\"results\"") == std::string::npos);
	auto noDatabase = client.Get("/search?q=x&in=players");
	CHECK(noDatabase && noDatabase->status == 400 && noDatabase->body.find("not available") != std::string::npos);
	auto badDate = client.Get("/search?in=userlevels&from=2020-02-30");
	CHECK(badDate && badDate->status == 400 && badDate->body.find("YYYY-MM-DD") != std::string::npos);
	// The boards' pages need the database (none here).
	for (const char* path : {"/level/12", "/episode/3", "/story/0", "/userlevel/30000"}) {
		auto board = client.Get(path);
		CHECK(board && board->status == 503 && board->body.find("not available") != std::string::npos);
	}
	auto block = client.Get("/level/12/scores?from=0");
	CHECK(block && block->status == 503);
	auto map = client.Get("/level/12/map");
	CHECK(map && map->status == 503);
	auto noMap = client.Get("/episode/3/map");
	CHECK(noMap && noMap->status == 404);
	auto bigId = client.Get("/level/9999999999");
	CHECK(bigId && (bigId->status == 404 || bigId->status == 503));
	auto player = client.Get("/player/x");
	CHECK(player && player->status == 404);
	auto noDb = client.Get("/player/3");
	CHECK(noDb && noDb->status == 503);
	auto theirs = client.Get("/player/3/scores");
	CHECK(theirs && theirs->status == 303 && theirs->get_header_value("Location") == "/scores?player=3");
	auto list = client.Get("/scores?type=episode&player=3");
	CHECK(list && list->status == 503 && list->body.find("The database is not available.") != std::string::npos &&
		list->body.find("<option value=\"episode\" selected>") != std::string::npos);
	auto badList = client.Get("/scores?mode=race");
	CHECK(badList && badList->status == 400 && badList->body.find("race has no scores") != std::string::npos);
	auto listBlock = client.Get("/scores/block?from=100&before=5");
	CHECK(listBlock && listBlock->status == 503);
	auto listCount = client.Get("/scores/count");
	CHECK(listCount && listCount->status == 200 && listCount->body == "-1\n");
	server.stop();
}

// A map: inflated, its entities counted, as the editor's file.
void testMap()
{
	std::string block(0x4c6, '\0');
	const std::pair<int, uint16_t> counts[] = {{0, 1}, {1, 3}, {2, 4}, {3, 1}, {4, 1}, {6, 2}, {28, 1}, {30, 2}};
	size_t records = 0;
	for (const auto& [type, n] : counts) {
		std::memcpy(&block[0x476 + 2 * type], &n, 2);
		records += n * (type == 6 ? 2u : 1u);
	}
	const std::string title = "a/b: \"c\"?";
	std::memcpy(&block[0x1e], title.data(), title.size());
	block += std::string(5 * records, '\x01');
	std::string zlib(compressBound(static_cast<uLong>(block.size())), '\0');
	uLongf size = static_cast<uLongf>(zlib.size());
	compress(reinterpret_cast<Bytef*>(&zlib[0]), &size, reinterpret_cast<const Bytef*>(block.data()), static_cast<uLong>(block.size()));
	zlib.resize(size);
	std::string inflated, error;
	CHECK(levels::inflateMap(zlib, inflated, error) && inflated == block);
	CHECK(levels::describeEntities(levels::entityCounts(inflated)) ==
		"1 ninja, 3 mines, 4 gold, 1 exit door, 1 exit switch, 2 locked doors, 1 shove thwomp, 2 other entities");
	const std::string file = levels::editorFile(inflated);
	uint32_t version = 0, length = 0;
	std::memcpy(&version, file.data(), 4);
	std::memcpy(&length, file.data() + 4, 4);
	CHECK(version == 6 && length == file.size() && file.size() == block.size() + 8 && file.compare(8, std::string::npos, block) == 0);
	CHECK(levels::editorFileName(title) == "a_b_ _c__" && levels::editorFileName("") == "Untitled" &&
		levels::editorFileName("caf\xc3\xa9") == "caf\xc3\xa9");
	// Short of its records, or no zlib at all.
	const std::string cut = block.substr(0, block.size() - 5);
	std::string zcut(compressBound(static_cast<uLong>(cut.size())), '\0');
	size = static_cast<uLongf>(zcut.size());
	compress(reinterpret_cast<Bytef*>(&zcut[0]), &size, reinterpret_cast<const Bytef*>(cut.data()), static_cast<uLong>(cut.size()));
	zcut.resize(size);
	CHECK(!levels::inflateMap(zcut, inflated, error) && error.find("shorter") != std::string::npos);
	CHECK(!levels::inflateMap("not zlib", inflated, error));
	CHECK(levels::describeEntities(levels::entityCounts(std::string(0x4c6, '\0'))).empty());
}

// A board's page and its blocks, rendered (no database).
void testBoardPage()
{
	CHECK(web::scoreText(5514) == "91.900" && web::scoreText(5515) == "91.917" && web::scoreText(0) == "0.000");
	web::Site site;
	web::SideData side;
	web::BoardSummary s;
	s.board = scores::Board::Level;
	s.id = 12;
	s.code = "SI-A-02-02";
	s.name = "a <level>";
	s.parent = web::BoardLink{2, "SI-A-02", ""};
	s.scores = 1234;
	s.ranked = 250;
	s.hasMap = true;
	s.entities = "1 ninja, 2 mines";
	s.prev = 11;
	std::vector<web::BoardRun> runs;
	web::BoardRun r;
	r.rank = 100;
	r.tiedRank = 100;
	r.id = 777;
	r.playerId = 5;
	r.player = "p<1>";
	r.score = 5514;
	r.ogScore = 5514;
	r.frames = 3000;
	r.gold = 2;
	r.engine = "ngine 0.6.0 2026-x86";
	r.time = "2026-12-30 10:11";
	runs.push_back(r);
	r.rank = 101;
	r.tiedRank = 100; // tied
	r.id = 4294967296ULL + 5;
	r.parentType = 1;
	r.parentId = 4242;
	r.ogScore.reset();
	runs.push_back(r);
	r.rank = 102;
	r.tiedRank = 102;
	r.parentType = 0;
	r.id = 778;
	r.score = 5515;
	r.ogScore = 5514; // differs
	runs.push_back(r);
	r.rank = 103;
	r.tiedRank = 103;
	r.id = 779;
	r.score.reset();
	r.engine.reset();
	r.frames.reset();
	r.gold.reset(); // archived without a replay: the server's score
	runs.push_back(r);
	const std::string html = web::renderPage(site, web::boardPage(site, side, s, runs, 100, 120, 20));
	CHECK(html.find("<title>API++ :: SI-A-02-02</title>") != std::string::npos);
	CHECK(html.find(">Level SI-A-02-02: a &lt;level&gt;</th>") != std::string::npos);
	// The neighbours, at the title row's right (none after the last).
	CHECK(html.find("<th colspan=\"2\"><span class=\"nav\"><a href=\"/level/11\">prev</a> <a class=\"off\">next</a></span>"
		"Level SI-A-02-02") != std::string::npos);
	CHECK(html.find("<td class=\"label\">episode</td><td><a href=\"/episode/2\">SI-A-02</a>") != std::string::npos);
	CHECK(html.find("<td class=\"label\">scores</td><td>1,234</td>") != std::string::npos);
	CHECK(html.find("1 ninja, 2 mines") != std::string::npos && html.find("href=\"/level/12/map\" download") != std::string::npos);
	CHECK(html.find("Leaderboard: 250 runs") != std::string::npos);
	CHECK(html.find("data-src=\"/level/12/scores\" data-total=\"250\" data-from=\"100\" data-start=\"120\" data-block=\"100\" "
		"data-page=\"20\"") != std::string::npos);
	CHECK(html.find("<tr data-rank=\"100\"><td class=\"n\">100th</td><td class=\"n\">777</td><td><a href=\"/player/5\">p&lt;1&gt;</a>"
		"</td><td class=\"n\" title=\"by ngine 0.6.0, model 2026-x86; the server&#39;s: 91.900\"><a href=\"/score/level/777\">91.900</a></td>"
		"<td class=\"n\">3000</td>"
		"<td class=\"n\">2</td><td class=\"nowrap\" title=\"2026-12-30 10:11 UTC\">2026-12-30</td></tr>") != std::string::npos);
	CHECK(html.find("title=\"tied: the same score as the 100th\">101st</td>") != std::string::npos);
	CHECK(html.find("title=\"part of episode run 4242: this level&#39;s part of that run, unfolded from its replay\">4242*</td>") !=
		std::string::npos && html.find("the server&#39;s: none (an unfolded run)") != std::string::npos);
	CHECK(html.find("the server&#39;s: 91.900 (they differ)\"><a href=\"/score/level/778\">91.917*</a></td>") != std::string::npos);
	CHECK(html.find("title=\"the server&#39;s: not simulated (no replay)\"><a href=\"/score/level/779\">91.900</a></td>"
		"<td class=\"n\"></td>") != std::string::npos);
	// An unfolded run's score links to its own page, by its made id.
	CHECK(html.find("<a href=\"/score/level/4294967301\">") != std::string::npos);
	// Without the script: a block per page.
	CHECK(html.find("<a href=\"/level/12?from=0\">first</a> <a href=\"/level/12?from=0\">prev</a> <span>101-104 of 250</span> "
		"<a href=\"/level/12?from=200\">next</a> <a href=\"/level/12?from=200\">last</a>") != std::string::npos);
	const std::string blockHtml = web::boardBlock(runs, scores::Board::Level, 250, 100);
	CHECK(blockHtml.find("<table data-total=\"250\" data-from=\"100\"><tbody>") == 0 &&
		blockHtml.find("<tr data-rank=\"103\">") != std::string::npos);
	// An episode, a story, a userlevel.
	web::BoardSummary e;
	e.board = scores::Board::Episode;
	e.id = 2;
	e.code = "SI-A-02";
	e.parent = web::BoardLink{0, "SI-A", ""};
	e.children = {{10, "SI-A-02-00", "x"}, {11, "SI-A-02-01", "y"}};
	const std::string eh = web::renderPage(site, web::boardPage(site, side, e, {}, 0, 0, 20));
	CHECK(eh.find("<a href=\"/level/10\">SI-A-02-00</a> x<br><a href=\"/level/11\">SI-A-02-01</a> y") != std::string::npos &&
		eh.find("<td class=\"label\">story</td><td><a href=\"/story/0\">SI-A</a>") != std::string::npos &&
		eh.find("Leaderboard: no runs ranked yet") != std::string::npos && eh.find("entities") == std::string::npos);
	// The cleanliness: none without a 0th; unknown with a level short of
	// one; else the levels' 0ths less 4 * 90 s, against the 0th.
	CHECK(eh.find("<td class=\"label\">cleanliness</td><td><span class=\"dim\">none (no 0th)</span></td>") != std::string::npos);
	e.zeroth = 30000;
	e.levelSum = 40000;
	e.levelsWithZeroth = 3;
	CHECK(web::renderPage(site, web::boardPage(site, side, e, {}, 0, 0, 20)).find("<td class=\"label\">cleanliness</td><td>"
		"<span class=\"dim\">unknown (2 of its 5 levels without a 0th)</span></td>") != std::string::npos);
	e.levelsWithZeroth = 5;
	e.levelSum = 52000;
	e.cleanliness = web::cleanliness(scores::Board::Episode, 52000, 30000);
	CHECK(e.cleanliness == 400 && web::renderPage(site, web::boardPage(site, side, e, {}, 0, 0, 20)).find("<td class=\"label\">"
		"cleanliness</td><td>6.667 <span class=\"dim\">(its levels' 0ths, 866.667, less 360 for their starts, against the 0th's "
		"500.000)</span></td>") != std::string::npos);
	CHECK(web::cleanliness(scores::Board::Story, 24 * 5400 + 1000, 1020) == -20 && web::levelsPer(scores::Board::Story) == 25);
	web::BoardSummary st;
	st.board = scores::Board::Story;
	st.code = "SI-A";
	st.children = {{0, "SI-A-00", ""}, {1, "SI-A-01", ""}};
	CHECK(web::renderPage(site, web::boardPage(site, side, st, {}, 0, 0, 20)).find(
		"<a href=\"/episode/0\">SI-A-00</a>, <a href=\"/episode/1\">SI-A-01</a>") != std::string::npos);
	web::BoardSummary u;
	u.board = scores::Board::Userlevel;
	u.id = 30000;
	u.mode = 1;
	u.name = "u";
	u.authorId = 7;
	u.time = "2021-05-06 07:08";
	u.favs = 12;
	const std::string uh = web::renderPage(site, web::boardPage(site, side, u, {}, 0, 0, 20));
	CHECK(uh.find(">Userlevel 30000: u</th>") != std::string::npos && uh.find(">Coop<") != std::string::npos &&
		uh.find("<a href=\"/player/7\"><span class=\"dim\">player 7</span></a>") != std::string::npos &&
		uh.find("2021-05-06 07:08 UTC") != std::string::npos && uh.find("<td class=\"label\">favs</td><td>12</td>") != std::string::npos &&
		uh.find("no map in the database") != std::string::npos && uh.find("label\">code") == std::string::npos &&
		uh.find("class=\"nav\"") == std::string::npos);
}

// The players function: its parameters, its page and blocks.
void testPlayerList()
{
	web::PlayerListQuery q;
	std::string error;
	using P = std::multimap<std::string, std::string>;
	CHECK(web::parsePlayerListQuery(P{{"from", "300"}}, q, error) && q.sort == web::PlayerSort::Id && q.descending &&
		web::playerListQueryString(q) == "sort=id&order=desc");
	CHECK(web::parsePlayerListQuery(P{{"sort", "name"}}, q, error) && q.sort == web::PlayerSort::Name && !q.descending);
	CHECK(web::parsePlayerListQuery(P{{"sort", "last"}}, q, error) && q.sort == web::PlayerSort::Last && q.descending);
	CHECK(web::parsePlayerListQuery(P{{"sort", "scores"}, {"order", "asc"}}, q, error) && q.sort == web::PlayerSort::Scores &&
		!q.descending && web::playerListQueryString(q) == "sort=scores&order=asc");
	CHECK(!web::parsePlayerListQuery(P{{"sort", "rank"}}, q, error) && !error.empty());
	CHECK(!web::parsePlayerListQuery(P{{"order", "up"}}, q, error));

	web::Site site;
	web::SideData side;
	std::vector<web::PlayerRow> rows(2);
	rows[0].id = 9;
	rows[0].name = "p<9>";
	rows[0].scores = 12345;
	rows[0].userlevelScores = 7;
	rows[0].maps = 3;
	rows[0].first = "2026-12-28 02:05";
	rows[0].last = "2026-12-31 10:00";
	rows[1].id = 4;
	q = web::PlayerListQuery();
	// The ids as the server means them (signed): -1 the last by id.
	{
		std::vector<web::PlayerRow> minus(1);
		minus[0].id = 4294967295u;
		minus[0].name = "x";
		CHECK(web::playersBlock(minus, 1, 0).find("<td class=\"n\">-1</td><td><a href=\"/player/4294967295\">x</a>") !=
			std::string::npos);
		CHECK(web::signedId(4294967295u) == "-1" && web::signedId(7) == "7" && web::signedId(2147483648u) == "-2147483648");
		CHECK(web::listOrderSql(web::playerListColumns(), web::playerListOrder(q), "p.id") ==
			"-(p.id >= 2147483648) DESC, p.id DESC");
		web::PlayerListQuery byName;
		byName.sort = web::PlayerSort::Name;
		byName.descending = false;
		CHECK(web::listOrderSql(web::playerListColumns(), web::playerListOrder(byName), "p.id") == "p.name ASC, p.id ASC");
	}
	const std::string html = web::renderPage(site, web::playersListPage(site, side, q, "", &rows, 250, 100, 105, 20));
	CHECK(html.find("<a href=\"/players\" class=\"current\">") != std::string::npos &&
		html.find("<table class=\"box results board players\" id=\"players-list\">") != std::string::npos &&
		html.find("<th colspan=\"7\">Players: 250</th>") != std::string::npos);
	CHECK(html.find("data-src=\"/players/block?sort=id&amp;order=desc\" data-total=\"250\" data-from=\"100\" data-start=\"105\" "
		"data-block=\"100\" data-page=\"20\">") != std::string::npos);
	// The headers: the current one's order turned, the others' own.
	CHECK(html.find("<th class=\"n desc\"><a href=\"/players?sort=id&amp;order=asc\">ID</a></th><th><a href=\"/players?sort=name&amp;"
		"order=asc\">name</a></th><th class=\"n\"><a href=\"/players?sort=scores&amp;order=desc\">scores</a></th><th class=\"n\">"
		"<a href=\"/players?sort=userlevel_scores&amp;order=desc\">userlevel scores</a></th><th class=\"n\"><a href=\"/players?"
		"sort=maps&amp;order=desc\">maps</a></th><th><a href=\"/players?sort=first&amp;order=desc\">first seen</a></th>") !=
		std::string::npos);
	CHECK(html.find("<tr data-rank=\"100\"><td class=\"n\">9</td><td><a href=\"/player/9\">p&lt;9&gt;</a></td><td class=\"n\">"
		"<a href=\"/scores?player=9&amp;obsolete=0\" title=\"their best runs, by type in the scores function\">12,345</a></td>"
		"<td class=\"n\">7</td><td class=\"n\"><a href=\"/search?in=userlevels&amp;author=9\" title=\"their maps\">3</a></td>"
		"<td class=\"nowrap\" title=\"2026-12-28 02:05 UTC\">2026-12-28</td>") != std::string::npos);
	// Zero links nowhere; a blacklisted player's runs let in.
	CHECK(html.find("<tr data-rank=\"101\"><td class=\"n\">4</td><td><a href=\"/player/4\"><span class=\"dim\">player 4</span>"
		"</a></td><td class=\"n\">0</td><td class=\"n\">0</td><td class=\"n\">0</td>") != std::string::npos);
	rows[0].blacklisted = true;
	CHECK(web::playersBlock(rows, 250, 100).find("/scores?player=9&amp;obsolete=0&amp;blacklisted=1") != std::string::npos);
	CHECK(web::parsePlayerListQuery(P{{"sort", "maps"}}, q, error) && q.sort == web::PlayerSort::Maps && q.descending &&
		web::parsePlayerListQuery(P{{"sort", "userlevel_scores"}}, q, error) && q.sort == web::PlayerSort::UserlevelScores);
	CHECK(html.find("<tr data-rank=\"101\"><td class=\"n\">4</td>") != std::string::npos &&
		html.find("<td class=\"dim\">never</td><td class=\"dim\">never</td></tr>") != std::string::npos);
	CHECK(html.find("<a href=\"/players?sort=id&amp;order=desc&amp;from=200\">next</a>") != std::string::npos);
	q.sort = web::PlayerSort::Name;
	q.descending = false;
	CHECK(web::renderPage(site, web::playersListPage(site, side, q, "", &rows, 250, 0, 0, 20)).find(
		"<th class=\"asc\"><a href=\"/players?sort=name&amp;order=desc\">name</a></th>") != std::string::npos);
	const std::string block = web::playersBlock(rows, 250, 100);
	CHECK(block.find("<table data-total=\"250\" data-from=\"100\">") == 0 && block.find("<tr data-rank=\"101\">") != std::string::npos);
	const web::Page wrong = web::playersListPage(site, side, q, "The order is asc or desc.", nullptr, 0, 0, 0, 20);
	CHECK(wrong.status == 400);
}

// The userlevels function: its order, its page and blocks.
void testUserlevelList()
{
	using P = std::multimap<std::string, std::string>;
	web::ListOrder o;
	std::string error;
	const auto& cols = web::userlevelListColumns();
	CHECK(web::parseListOrder(P{}, cols, o, error) && o.sort == 0 && o.descending &&
		web::listOrderString(cols, o) == "sort=id&order=desc" && web::listOrderSql(cols, o, "u.id") == "u.id DESC");
	CHECK(web::parseListOrder(P{{"sort", "author"}}, cols, o, error) && o.sort == static_cast<int>(web::UserlevelSort::Author) &&
		!o.descending && web::listOrderSql(cols, o, "u.id") == "p.name IS NULL ASC, p.name ASC, u.id ASC");
	CHECK(web::parseListOrder(P{{"sort", "favs"}, {"order", "asc"}}, cols, o, error) && !o.descending &&
		web::listOrderSql(cols, o, "u.id") == "u.fav_count ASC, u.id ASC");
	CHECK(!web::parseListOrder(P{{"sort", "size"}}, cols, o, error) &&
		error == "The list sorts by id, mode, name, author, favs, scores, gold or date.");
	web::Site site;
	web::SideData side;
	std::vector<web::UserlevelRow> rows(2);
	rows[0].id = 125000;
	rows[0].mode = 1;
	rows[0].name = "a <map>";
	rows[0].authorId = 77;
	rows[0].author = "m&m";
	rows[0].favs = 1234;
	rows[0].scores = 5;
	rows[0].gold = 12;
	rows[0].date = "2026-12-30 14:05";
	rows[1].id = 124999;
	rows[1].authorId = 4294967295u;
	rows[1].date = "2026-12-29 01:00";
	o = web::ListOrder();
	const std::string html = web::renderPage(site, web::userlevelsListPage(site, side, o, "", &rows, 125175, 0, 0, 20));
	CHECK(html.find("<a href=\"/userlevels\" class=\"current\">") != std::string::npos &&
		html.find("<table class=\"box results board userlevels\" id=\"userlevels-list\">") != std::string::npos &&
		html.find("<th colspan=\"8\">Userlevels: 125,175</th>") != std::string::npos &&
		html.find("data-src=\"/userlevels/block?sort=id&amp;order=desc\" data-total=\"125175\" data-from=\"0\"") != std::string::npos);
	CHECK(html.find("<th class=\"n desc\"><a href=\"/userlevels?sort=id&amp;order=asc\">ID</a></th><th><a href=\"/userlevels?"
		"sort=mode&amp;order=asc\">mode</a></th><th><a href=\"/userlevels?sort=name&amp;order=asc\">name</a></th><th><a href=\""
		"/userlevels?sort=author&amp;order=asc\">author</a></th><th class=\"n\"><a href=\"/userlevels?sort=favs&amp;order=desc\">"
		"favs</a></th>") != std::string::npos);
	CHECK(html.find("<tr data-rank=\"0\"><td class=\"n\">125000</td><td>coop</td><td><a href=\"/userlevel/125000\">a &lt;map&gt;"
		"</a></td><td><a href=\"/search?in=userlevels&amp;author=77\" title=\"their maps\">m&amp;m</a></td><td class=\"n\">1,234</td>"
		"<td class=\"n\">5</td><td class=\"n\">12</td><td class=\"nowrap\" title=\"2026-12-30 14:05 UTC\">2026-12-30</td></tr>") !=
		std::string::npos);
	CHECK(html.find("<td><a href=\"/search?in=userlevels&amp;author=4294967295\" title=\"their maps\"><span class=\"dim\">player -1"
		"</span></a></td><td class=\"n\">0</td><td class=\"n\">0</td><td class=\"n\"><span class=\"dim\" title=\"no map\">-</span></td>") !=
		std::string::npos);
	CHECK(html.find("<a href=\"/userlevels?sort=id&amp;order=desc&amp;from=100\">next</a>") != std::string::npos);
	CHECK(web::userlevelsBlock(rows, 125175, 300).find("<table data-total=\"125175\" data-from=\"300\">") == 0);
	CHECK(web::userlevelsListPage(site, side, o, "bad", nullptr, 0, 0, 0, 20).status == 400 &&
		web::userlevelsListPage(site, side, o, "", nullptr, 0, 0, 0, 20).status == 503);
}

// The maxes function: its parameters, order, page and blocks.
void testMaxes()
{
	using P = std::multimap<std::string, std::string>;
	web::MaxQuery q;
	std::string error;
	CHECK(web::parseMaxQuery(P{}, q, error) && q.board == scores::Board::Level && q.mode == 0 && q.tab < 0 && !q.player &&
		web::maxQueryString(q) == "type=level&mode=solo&tab=&player=");
	CHECK(web::parseMaxQuery(P{{"type", "userlevel"}, {"mode", ""}, {"tab", "3"}, {"player", "-1"}}, q, error) &&
		q.board == scores::Board::Userlevel && q.mode < 0 && q.tab < 0 && q.player && *q.player == 4294967295u &&
		web::maxQueryString(q) == "type=userlevel&mode=&tab=&player=-1");
	CHECK(web::parseMaxQuery(P{{"type", "episode"}, {"mode", "coop"}, {"tab", "2"}, {"player", "42"}}, q, error) &&
		q.board == scores::Board::Episode && q.mode == 1 && q.tab == 2 && *q.player == 42);
	CHECK(!web::parseMaxQuery(P{{"type", "any"}}, q, error) && error == "The maxes are of levels, episodes, stories or userlevels.");
	CHECK(!web::parseMaxQuery(P{{"player", "x1"}}, q, error) && !web::parseMaxQuery(P{{"player", "4294967296"}}, q, error) &&
		!web::parseMaxQuery(P{{"mode", "duo"}}, q, error) && !web::parseMaxQuery(P{{"tab", "7"}}, q, error));
	std::vector<web::Max> m(3);
	m[0].board = 9;
	m[0].ties = 2;
	m[1].board = 5;
	m[1].ties = 40;
	m[2].board = 3;
	m[2].ties = 2;
	web::sortMaxes(m);
	CHECK(m[0].board == 5 && m[1].board == 3 && m[2].board == 9);

	web::Site site;
	web::SideData side;
	web::MaxList list;
	list.query = web::MaxQuery();
	list.computedAt = 1767225600; // 2026-01-01 00:00 UTC
	web::Max a;
	a.board = 12;
	a.mode = 0;
	a.tab = 0;
	a.code = "SI-A-00-02";
	a.name = "a <b>";
	a.ties = 40;
	a.score = 5460;
	list.maxes = {a};
	const std::string html = web::renderPage(site, web::maxesPage(site, side, list.query, "", {}, &list, 0, 0, 20));
	CHECK(html.find("<a href=\"/maxes\" class=\"current\">") != std::string::npos &&
		html.find("<a href=\"/spreads\">spreads</a>") < html.find("<a href=\"/maxes\""));
	CHECK(html.find("<th colspan=\"7\">Maxes of solo levels: 1 level with 2 or more ties <span class=\"dim\">(as of 00:00 UTC)</span></th>") !=
		std::string::npos && html.find("data-src=\"/maxes/block?type=level&amp;mode=solo&amp;tab=&amp;player=\"") != std::string::npos);
	CHECK(html.find("<th class=\"n\">#</th><th class=\"n\">ID</th><th>mode</th><th>tab</th><th>code</th><th>name</th>"
		"<th class=\"n\" title=\"the runs tied for 0th\">ties</th>") != std::string::npos);
	CHECK(html.find("<tr data-rank=\"0\"><td class=\"n\">0</td><td class=\"n\">12</td><td>Solo</td><td>SI</td><td class=\"nowrap\">"
		"SI-A-00-02</td><td><a href=\"/level/12\">a &lt;b&gt;</a></td><td class=\"n\" title=\"40 runs at 91.000\">40</td></tr>") !=
		std::string::npos);
	CHECK(html.find("name=\"player\"") != std::string::npos && html.find("<form id=\"maxes\" action=\"/maxes\"") != std::string::npos);
	// A player's: the title names them; an unknown one, a message.
	list.query.player = 7;
	list.playerKnown = true;
	list.player = "p&q";
	CHECK(web::renderPage(site, web::maxesPage(site, side, list.query, "", {}, &list, 0, 0, 20)).find(
		"Maxes of solo levels that <a href=\"/player/7\">p&amp;q</a> has not tied: 1 level") != std::string::npos);
	list.playerKnown = false;
	const web::Page unknown = web::maxesPage(site, side, list.query, "", {}, &list, 0, 0, 20);
	CHECK(unknown.status == 404 && web::renderPage(site, unknown).find("There is no player 7 in the database.") != std::string::npos);
	// Userlevels: no tab or code; episodes: the code links.
	list.query = web::MaxQuery();
	list.query.board = scores::Board::Userlevel;
	list.query.mode = -1;
	list.maxes[0].board = 30000;
	list.maxes[0].name = "u";
	const std::string uh = web::renderPage(site, web::maxesPage(site, side, list.query, "", {}, &list, 0, 0, 20));
	CHECK(uh.find("<th colspan=\"5\">Maxes of every mode&#39;s userlevels: 1 userlevel") != std::string::npos &&
		uh.find("<td class=\"n\">30000</td><td>Solo</td><td><a href=\"/userlevel/30000\">u</a></td><td class=\"n\"") != std::string::npos);
	list.query.board = scores::Board::Episode;
	list.maxes[0].board = 2;
	list.maxes[0].code = "SI-A-02";
	CHECK(web::maxesBlock(list, 0, 100).find("<td>SI</td><td class=\"nowrap\"><a href=\"/episode/2\">SI-A-02</a></td><td class=\"n\"") !=
		std::string::npos);
	list.maxes.clear();
	CHECK(web::renderPage(site, web::maxesPage(site, side, list.query, "", {}, &list, 0, 0, 20)).find("No 0th tied that many times there.") !=
		std::string::npos);
	CHECK(web::maxesPage(site, side, list.query, "bad", {}, nullptr, 0, 0, 20).status == 400);
	// The minimum ([web] maxes_min_ties): in the title and the cache's key, not the link.
	list.query.minTies = 5;
	CHECK(web::renderPage(site, web::maxesPage(site, side, list.query, "", {}, &list, 0, 0, 20)).find(" with 5 or more ties ") !=
		std::string::npos);
	CHECK(web::maxQueryKey(list.query) == web::maxQueryString(list.query) + "&min_ties=5" &&
		web::maxQueryString(list.query).find("min_ties") == std::string::npos);
}

// The game's log lines held on a thread, then printed: a solved error as a
// warning (gameside/game_log.h).
void testGameLog()
{
	gameside::holdGameLog();
	rsblsb::__RSBLSB_LOG_ERROR("String missing end quote on line: %d, col %d", 1, 2022);
	rsblsb::__RSBLSB_LOG_NORMAL("plain %s", "line");
	rsblsb::__RSBLSB_LOG_WARNING("careful");
	const std::vector<gameside::GameLogLine> lines = gameside::takeGameLog();
	CHECK(lines.size() == 3 && lines[0].level == gameside::GameLogLine::Error &&
		lines[0].text == "String missing end quote on line: 1, col 2022" && lines[1].text == "plain line");
	CHECK(gameside::gameLogText(lines[0]) == "ERROR: String missing end quote on line: 1, col 2022" &&
		gameside::gameLogText(lines[0], true) == "WARNING: String missing end quote on line: 1, col 2022" &&
		gameside::gameLogText(lines[1], true) == "plain line" && gameside::gameLogText(lines[2]) == "WARNING: careful");
	// No longer held; another thread never was.
	CHECK(gameside::takeGameLog().empty());
	gameside::holdGameLog();
	std::thread other([] { rsblsb::__RSBLSB_LOG_NORMAL("(apipp_tests: a game log line from another thread, printed)"); });
	other.join();
	CHECK(gameside::takeGameLog().empty());
}

// The decor's sprites, from web/sprites.svg.
void testDecor()
{
	const std::string gold = web::spriteMarkup("gold");
	CHECK(!gold.empty() && gold.find("<rect") != std::string::npos && gold.find("class=\"d") != std::string::npos &&
		gold.find("style=") == std::string::npos);
	CHECK(!web::spriteMarkup("floorguard").empty() && !web::spriteMarkup("zap-drone").empty() &&
		web::spriteMarkup("nope").empty() && web::spriteSvg("nope", "0 0 1 1", "").empty());
	// The deathball's parts in the sheet's order (site.js turns the rings).
	const std::string ball = web::spriteMarkup("deathball");
	CHECK(ball.find("<circle") < ball.find("<path") && ball.find("<path", ball.find("<path") + 1) != std::string::npos);
	CHECK(web::spriteSvg("gold", "-11 -11 22 22", "class=\"sprite gold\"").find("<svg class=\"sprite gold\" viewBox=\"-11 -11 22 22\" "
		"aria-hidden=\"true\" focusable=\"false\">") == 0);
	// Each palette colour the decor takes is the sheet's own in vasquez.
	const std::string css = web::decorCss(web::paletteIndex("vasquez"));
	int same = 0;
	for (const web::DecorColour& d : web::decorColours()) {
		web::Rgb c;
		const bool known = web::paletteColour(web::paletteIndex("vasquez"), d.swatch, d.index, c);
		std::string line = std::string("\t") + d.variable + ": ";
		const size_t at = css.find(line);
		same += known && at != std::string::npos && css.compare(at + line.size(), 7, web::cssColour(c)) == 0 ? 1 : 0;
	}
	CHECK(same == static_cast<int>(web::decorColours().size()) && same == 17);
	web::Decor d = web::Decor::None;
	CHECK(web::parseDecor("static", d) && d == web::Decor::Static && !web::parseDecor("Static", d) &&
		std::string(web::decorName(web::Decor::Dynamic)) == "dynamic");
}

// A player's page, rendered from its figures.
void testPlayerPage()
{
	web::HighscoreStats a;
	a.best = 10;
	a.ranked = 4;
	a.tops[0] = 1;
	a.tops[7] = 4;
	a.points = 25;
	a.rankSum = 30;
	web::HighscoreStats b = a;
	b += a;
	CHECK(b.best == 20 && b.ranked == 8 && b.tops[0] == 2 && b.tops[7] == 8 && b.points == 50 && b.rankSum == 60);
	web::Site site;
	web::SideData side;
	web::PlayerSummary p;
	p.id = 42;
	p.name = "a <name>";
	p.levels[0] = a;   // solo levels
	p.episodes[0] = a; // solo episodes
	p.levels[1] = a;   // co-op levels
	p.campaign = b;
	p.campaign += a;
	p.userlevelScores = 1234;
	p.maps = 3;
	p.favs = 10;
	p.first = web::MapRef{100, "first <map>", "2020-01-02 03:04", 1};
	p.last = web::MapRef{300, "last", "2021-05-06 07:08", 2};
	p.mostFavved = web::MapRef{200, "best", "2020-07-08 09:10", 7};
	const std::string html = web::renderPage(site, web::playerPage(site, side, p));
	CHECK(html.find("<title>API++ :: a &lt;name&gt;</title>") != std::string::npos && html.find("Player a &lt;name&gt;") != std::string::npos);
	CHECK(html.find("<a href=\"/search?in=userlevels&amp;author=42\">3</a>") != std::string::npos &&
		html.find("1,234") != std::string::npos);
	// The vanilla scores: the best runs, by type in the scores function.
	CHECK(html.find("<td class=\"label\">vanilla scores</td><td>30 <span class=\"dim\">(best runs: levels</span> <a href=\""
		"/scores?type=level&amp;player=42&amp;obsolete=0\">20</a><span class=\"dim\">, episodes</span> <a href=\"/scores?type="
		"episode&amp;player=42&amp;obsolete=0\">10</a><span class=\"dim\">, stories</span> <a href=\"/scores?type=story&amp;"
		"player=42&amp;obsolete=0\">0</a><span class=\"dim\">)</span></td>") != std::string::npos);
	{
		web::PlayerSummary q = p;
		q.unfoldedBest = 7;
		CHECK(web::renderPage(site, web::playerPage(site, side, q)).find("obsolete=0\">13</a> <span class=\"dim\" title=\"level "
			"runs unfolded from their episode and story runs\">+ 7 unfolded</span><span class=\"dim\">, episodes") != std::string::npos);
	}
	// The highscores by mode: solo (levels, episodes, all), co-op (the
	// same), hardcore (stories).
	CHECK(html.find("<th class=\"group\" colspan=\"3\">solo</th><th class=\"group\" colspan=\"3\">coop</th>"
		"<th class=\"group\">hardcore</th>") != std::string::npos);
	auto cells = [](std::vector<std::string> v) {
		std::string s;
		for (const std::string& x : v) {
			s += "<td class=\"n\">" + x + "</td>";
		}
		return s;
	};
	const std::string dimNone = "<span class=\"dim\">none</span>";
	CHECK(html.find("<td class=\"label\">0th</td>" + cells({"1", "1", "2", "1", "0", "1", "0"}) + "</tr>") != std::string::npos);
	CHECK(html.find("<td class=\"label\">top 1000</td>" + cells({"4", "4", "8", "4", "0", "4", "0"}) + "</tr>\n<tr><td "
		"class=\"label\">all</td>" + cells({"4", "4", "8", "4", "0", "4", "0"}) + "</tr>\n<tr><td class=\"label\">points") !=
		std::string::npos &&
		html.find("<td class=\"label\">points</td>" + cells({"25", "25", "50", "25", "0", "25", "0"})) != std::string::npos);
	CHECK(html.find("<td class=\"label\">average rank</td>" + cells({"7.50", "7.50", "7.50", "7.50", dimNone, "7.50", dimNone})) !=
		std::string::npos);
	// The maps.
	CHECK(html.find("<a href=\"/userlevel/100\">first &lt;map&gt;</a> <span class=\"dim\">2020-01-02</span>") != std::string::npos &&
		html.find("<a href=\"/userlevel/200\">best</a> <span class=\"dim\">7 favs</span>") != std::string::npos &&
		html.find("<td class=\"label\">average favs</td><td>3.33</td>") != std::string::npos &&
		html.find("<td class=\"label\">maps</td><td><a href=\"/search?in=userlevels&amp;author=42\">3</a></td>") != std::string::npos);
	CHECK(html.find("blacklisted") == std::string::npos);
	web::PlayerSummary none;
	none.id = 7;
	none.blacklistedSince = "2024-01-01";
	const std::string nh = web::renderPage(site, web::playerPage(site, side, none));
	CHECK(nh.find("not seen yet") != std::string::npos && nh.find("since 2024-01-01") != std::string::npos &&
		nh.find("<td class=\"label\">first</td><td><span class=\"dim\">none</span>") != std::string::npos &&
		nh.find("<td class=\"label\">average favs</td><td><span class=\"dim\">none</span>") != std::string::npos);
}

// A serialized level replay, as Replay::serializeNoMalloc writes it: per
// player recorded, its inputs (all the same length).
std::string levelReplayOf(const std::vector<std::string>& players, unsigned mode, unsigned levelId, unsigned char type = 1)
{
	auto put = [](std::string& s, uint32_t v) {
		for (int i = 0; i < 4; i++) {
			s += static_cast<char>((v >> (8 * i)) & 0xff);
		}
	};
	const uint32_t frames = players.empty() ? 0 : static_cast<uint32_t>(players[0].size());
	std::string s(1, static_cast<char>(type));
	put(s, static_cast<uint32_t>(0x1a + 4 * players.size() + frames * players.size()));
	put(s, 1);
	put(s, frames);
	put(s, levelId);
	put(s, mode);
	put(s, 0);
	s += static_cast<char>(players.size() == 2 ? 3 : 1);
	for (size_t i = 0; i < players.size(); i++) {
		put(s, 0xffffffffu);
	}
	for (const std::string& p : players) {
		s += p;
	}
	return s;
}

std::string zlibOf(const std::string& raw)
{
	uLongf size = compressBound(static_cast<uLong>(raw.size()));
	std::string z(size, '\0');
	compress(reinterpret_cast<Bytef*>(&z[0]), &size, reinterpret_cast<const Bytef*>(raw.data()), static_cast<uLong>(raw.size()));
	z.resize(size);
	return z;
}

// Replays read: inflated, split into level replays, their inputs as runs.
void testReplay()
{
	const std::string inputs("\0\0\2\2\3\7\4\5\6\1", 10);
	const std::vector<levels::InputRun> runs = levels::inputRuns(inputs);
	CHECK(runs.size() == 8 && runs[0].start == 1 && runs[0].end == 2 && runs[0].length() == 2 && runs[0].input == 0 &&
		runs[1].start == 3 && runs[1].end == 4 && runs[1].input == 2 && runs[7].start == 10 && runs[7].end == 10 && runs[7].input == 1);
	CHECK(levels::inputRuns(std::string("\x0a\x02", 2)).size() == 1); // (bits above the three ignored)
	CHECK(levels::inputRuns("").empty());
	const char* names[8] = {"-", "J", "R", "RJ", "L", "LJ", "LR", "LRJ"};
	bool named = true;
	for (unsigned i = 0; i < 8; i++) {
		named = named && levels::inputName(static_cast<unsigned char>(i)) == names[i];
	}
	CHECK(named);

	const std::string solo = levelReplayOf({inputs}, 0, 12);
	levels::LevelReplay level;
	std::string error;
	CHECK(levels::readLevelReplay(solo, level, error) && level.frames == 10 && level.gameMode == 0 &&
		level.playerIds.size() == 1 && level.playerIds[0] == -1 && level.inputs.size() == 1 && level.inputs[0] == inputs);
	const std::string coop = levelReplayOf({"\2\2\2", "\1\1\4"}, 1, 12);
	CHECK(levels::readLevelReplay(coop, level, error) && level.gameMode == 1 && level.inputs.size() == 2 &&
		level.inputs[1] == "\1\1\4");
	CHECK(!levels::readLevelReplay(solo.substr(0, 20), level, error) && !error.empty());
	std::string bad = solo;
	bad[9] = 11; // 11 frames said, 10 there
	CHECK(!levels::readLevelReplay(bad, level, error) && error.find("frames") != std::string::npos);
	bad = solo;
	bad[0] = 3; // no such type
	CHECK(!levels::readLevelReplay(bad, level, error));

	// Split: a level's one; an episode's five; a story's 25.
	std::vector<std::string> parts;
	CHECK(levels::splitReplay(solo, parts, error) && parts.size() == 1 && parts[0] == solo);
	auto put = [](std::string& s, uint32_t v) {
		for (int i = 0; i < 4; i++) {
			s += static_cast<char>((v >> (8 * i)) & 0xff);
		}
	};
	std::string episode;
	put(episode, 0xffc0038eu);
	std::vector<std::string> five;
	for (int i = 0; i < 5; i++) {
		five.push_back(levelReplayOf({std::string(static_cast<size_t>(i + 1), '\2')}, 0, static_cast<unsigned>(i), 1));
		put(episode, static_cast<uint32_t>(five.back().size()));
	}
	for (const std::string& f : five) {
		episode += f;
	}
	CHECK(levels::splitReplay(episode, parts, error) && parts == five);
	CHECK(!levels::splitReplay(episode.substr(0, episode.size() - 1), parts, error) && parts.empty() &&
		error.find("past its end") != std::string::npos);
	CHECK(!levels::splitReplay(episode.substr(0, 10), parts, error));
	std::string story, body;
	put(story, 0xff3800ceu);
	std::vector<std::string> many;
	for (int i = 0; i < 25; i++) {
		many.push_back(levelReplayOf({std::string(static_cast<size_t>(i % 3 + 1), '\1')}, 0, static_cast<unsigned>(i), 2));
		body += many.back();
	}
	put(story, static_cast<uint32_t>(body.size()));
	for (const std::string& m : many) {
		put(story, static_cast<uint32_t>(m.size()));
	}
	story += body;
	CHECK(levels::splitReplay(story, parts, error) && parts == many);

	// Inflated as stored.
	std::string raw;
	CHECK(levels::inflateReplay(zlibOf(story), raw, error) && raw == story);
	CHECK(!levels::inflateReplay("not zlib", raw, error) && raw.empty() && !error.empty());
	CHECK(!levels::inflateReplay(zlibOf(story).substr(0, 20), raw, error)); // (cut short)

	// The attract file: two sizes, the level block, the level replay.
	const std::string attract = levels::attractFile("BLOCK", solo);
	CHECK(attract.size() == 8 + 5 + solo.size() && attract.compare(0, 8, std::string("\5\0\0\0", 4) +
		std::string(1, static_cast<char>(solo.size())) + std::string("\0\0\0", 3)) == 0 && attract.substr(8, 5) == "BLOCK" &&
		attract.substr(13) == solo);
	CHECK(web::attractFileName(12) == "12" && web::attractFileName(148041) == "16969");

	// Made ids.
	int type = 0;
	uint32_t parent = 0;
	unsigned index = 0;
	CHECK(web::unfoldedParts(scores::unfoldedId(2, 680959, 24), type, parent, index) && type == 2 && parent == 680959 &&
		index == 24);
	CHECK(web::unfoldedParts(scores::unfoldedId(1, 4294967295u, 4), type, parent, index) && type == 1 &&
		parent == 4294967295u && index == 4);
	CHECK(!web::unfoldedParts(5960000, type, parent, index));
	CHECK(web::scorePath(scores::Board::Userlevel, 5) == "/score/userlevel/5" &&
		web::scorePath(scores::Board::Level, scores::unfoldedId(1, 7, 3)) == "/score/level/1000000000703");
}

// A run's page: its fields, the downloads, the analysis.
void testScorePage()
{
	web::Site site;
	web::SideData side;
	web::ScoreDetail d;
	d.board = scores::Board::Level;
	d.mode = 0;
	d.name = "a <level>";
	web::BoardRun& r = d.run;
	r.id = 777;
	r.boardId = 12;
	r.code = "SI-A-02-02";
	r.rank = 3;
	r.tiedRank = 2;
	r.ranked = true;
	r.playerId = 5;
	r.player = "p<1>";
	r.score = 5514;
	r.ogScore = 5514;
	r.frames = 10;
	r.gold = 2;
	r.engine = "ngine 0.6.0 2026-x86";
	r.time = "2026-12-30 10:11";
	d.hasReplay = true;
	web::ScorePart part;
	part.frames = 10;
	part.players.push_back(levels::inputRuns(std::string("\0\0\2\2\3\7\4\5\6\1", 10)));
	d.parts.push_back(part);
	d.attractReplay = "x";
	d.attractLevel = 12;
	d.hasMap = true;
	std::string html = web::renderPage(site, web::scorePage(site, side, d, 20));
	CHECK(html.find("<title>API++ :: level run 777</title>") != std::string::npos &&
		html.find(">Level run 777: SI-A-02-02</th>") != std::string::npos);
	CHECK(html.find("<td class=\"label\">level</td><td><a href=\"/level/12\">SI-A-02-02 a &lt;level&gt;</a>") != std::string::npos &&
		html.find("<td class=\"label\">player</td><td><a href=\"/player/5\">p&lt;1&gt;</a>") != std::string::npos);
	CHECK(html.find("<td class=\"label\">rank</td><td>3rd <span class=\"dim\">(tied: the same score as the 2nd)</span>") !=
		std::string::npos);
	CHECK(html.find("<td class=\"label\">score</td><td>91.900 <span class=\"dim\">by ngine 0.6.0, model 2026-x86</span>") !=
		std::string::npos && html.find("<td class=\"label\">server's score</td><td>91.900</td>") != std::string::npos);
	CHECK(html.find("<a class=\"button\" href=\"/score/level/777/replay\" download>download</a>") != std::string::npos &&
		html.find("<a class=\"button\" href=\"/score/level/777/attract\" download=\"12\">download</a>") != std::string::npos);
	// The analysis: a row per run of inputs, the keys ticked or crossed.
	CHECK(html.find("<table class=\"box results paged analysis\" id=\"analysis\">") != std::string::npos &&
		html.find("Replay analysis: 8 runs of inputs over 10 frames</th>") != std::string::npos &&
		html.find("data-page=\"20\"><th class=\"n\" data-sort=\"num\">start</th><th class=\"n\" data-sort=\"num\">end</th>"
			"<th class=\"n\" data-sort=\"num\">length</th><th>input</th><th class=\"key\" data-sort=\"num\">L</th>"
			"<th class=\"key\" data-sort=\"num\">J</th><th class=\"key\" data-sort=\"num\">R</th></tr>") != std::string::npos);
	const std::string tick = "<td class=\"key on\" data-v=\"1\">&#x2713;</td>", cross = "<td class=\"key\" data-v=\"0\">&#x2717;</td>";
	CHECK(html.find("<tr><td class=\"n\" data-v=\"5\">5</td><td class=\"n\" data-v=\"5\">5</td><td class=\"n\" data-v=\"1\">1</td>"
		"<td class=\"input\">RJ</td>" + cross + tick + tick + "</tr>") != std::string::npos);
	CHECK(html.find("<td class=\"input\">-</td>" + cross + cross + cross) != std::string::npos &&
		html.find("<td class=\"input\">LRJ</td>" + tick + tick + tick) != std::string::npos);
	// No attract without the map; none for an episode.
	d.hasMap = false;
	html = web::renderPage(site, web::scorePage(site, side, d, 20));
	CHECK(html.find("/attract") == std::string::npos && html.find("/replay\" download") != std::string::npos);
	// Not ranked: why.
	d.run.ranked = false;
	d.run.obsolete = true;
	html = web::renderPage(site, web::scorePage(site, side, d, 20));
	CHECK(html.find("<td class=\"label\">rank</td><td><span class=\"dim\">none: obsolete: the player has a better run on this board") !=
		std::string::npos);

	// An episode's co-op run: the level and player columns.
	web::ScoreDetail e;
	e.board = scores::Board::Episode;
	e.mode = 1;
	e.run.id = 88;
	e.run.boardId = 3;
	e.run.code = "C-A-00";
	e.run.ranked = true;
	e.hasReplay = true;
	for (unsigned i = 0; i < 5; i++) {
		web::ScorePart p;
		p.levelId = 100 + i;
		p.code = "C-A-00-0" + std::to_string(i);
		p.frames = 3;
		p.players.push_back(levels::inputRuns("\2\2\2"));
		p.players.push_back(levels::inputRuns(std::string("\0\1\1", 3)));
		e.parts.push_back(p);
	}
	html = web::renderPage(site, web::scorePage(site, side, e, 20));
	// An episode run: no mode row, one score row; not simulated with
	// splits yet.
	CHECK(html.find(">Episode run 88: C-A-00</th>") != std::string::npos && html.find(">mode</td>") == std::string::npos &&
		html.find("/attract") == std::string::npos && html.find("/score/episode/88/replay") != std::string::npos &&
		html.find(">server's score</td>") == std::string::npos && html.find(">deaths</td>") == std::string::npos);
	CHECK(html.find("<td class=\"label\">level scores</td><td><span class=\"dim\">not known yet: the run is simulated again for "
		"them</span></td>") != std::string::npos);
	{
		web::ScoreDetail f = e;
		f.run.score = 30000;
		f.run.ogScore = 30001;
		f.run.engine = "ngine 1.0 x";
		f.hasSplits = true;
		f.splits = {7000, 12000, 15000, 20000, 30000};
		f.partScores = {6000, 10400, scores::kNoPartScore, 10400, 15400};
		const std::string fh = web::renderPage(site, web::scorePage(site, side, f, 20));
		CHECK(fh.find("<td class=\"label\">score</td><td>500.000 <span class=\"dim\">by ngine 1.0, model x</span> <span class=\"dim\">"
			"&middot; the server's:</span> 500.017</td>") != std::string::npos);
		CHECK(fh.find("<td class=\"label\">level scores</td><td><span class=\"splits\"><span title=\"C-A-00-00\">100.000</span> "
			"<span title=\"C-A-00-01\">173.333</span> <span title=\"C-A-00-02\"><span class=\"dim\">-</span></span> ") !=
			std::string::npos && fh.find("<td class=\"label\">splits</td><td><span class=\"splits\"><span title=\"C-A-00-00\">"
			"116.667</span> ") != std::string::npos && fh.find("<span title=\"C-A-00-04\">500.000</span></span></td>") !=
			std::string::npos);
		f.board = scores::Board::Story;
		f.run.deaths = 3;
		CHECK(web::renderPage(site, web::scorePage(site, side, f, 20)).find("<td class=\"label\">deaths</td><td>3</td>") !=
			std::string::npos);
		f.splits.clear();
		f.partScores.clear();
		CHECK(web::renderPage(site, web::scorePage(site, side, f, 20)).find("<td class=\"label\">splits</td><td><span "
			"class=\"dim\">none: the simulation failed</span></td>") != std::string::npos);
	}
	CHECK(html.find("Replay analysis: 15 runs of inputs over 15 frames (5 levels; frames count from 1 in each)") != std::string::npos &&
		html.find("<th data-sort=\"num\">level</th><th class=\"n\" data-sort=\"num\">player</th><th class=\"n\" data-sort=\"num\">"
			"start</th>") !=
			std::string::npos);
	CHECK(html.find("<tr><td class=\"nowrap\" data-v=\"4\"><a href=\"/level/104\">C-A-00-04</a></td><td class=\"n\" data-v=\"2\">2</td>"
		"<td class=\"n\" data-v=\"2\">2</td><td class=\"n\" data-v=\"3\">3</td><td class=\"n\" data-v=\"2\">2</td>"
		"<td class=\"input\">J</td>") != std::string::npos);

	// An unfolded run: its parent linked, no replay of its own.
	web::ScoreDetail u = d;
	u.run.id = scores::unfoldedId(2, 680959, 7);
	u.run.parentType = 2;
	u.run.parentId = 680959;
	u.run.ogScore.reset();
	u.attractReplay.clear();
	html = web::renderPage(site, web::scorePage(site, side, u, 20));
	CHECK(html.find(">Level run 680959*: SI-A-02-02</th>") != std::string::npos &&
		html.find("<a href=\"/score/story/680959\">story run 680959</a>") != std::string::npos &&
		html.find("with the attempts before the one that won") != std::string::npos &&
		html.find("in its parent's (above)") != std::string::npos && html.find("/replay\" download") == std::string::npos &&
		html.find("none (an unfolded run)") != std::string::npos);

	// No replay yet; one that does not read.
	web::ScoreDetail n = d;
	n.hasReplay = false;
	n.parts.clear();
	html = web::renderPage(site, web::scorePage(site, side, n, 20));
	CHECK(html.find("No replay archived yet.") != std::string::npos && html.find("not archived yet") != std::string::npos &&
		html.find("id=\"analysis\"") == std::string::npos);
	n.hasReplay = true;
	n.replayError = "the replay does not inflate";
	html = web::renderPage(site, web::scorePage(site, side, n, 20));
	CHECK(html.find("The replay does not read: the replay does not inflate.") != std::string::npos);
}

// The campaign's lists: their parameters, their pages.
void testCampaign()
{
	web::CampaignQuery q;
	std::string error;
	// No parameters: solo's SI for levels and episodes, every story.
	CHECK(web::parseCampaignQuery({}, scores::Board::Episode, q, error) && q.board == scores::Board::Episode && q.mode == 0 &&
		q.tab == 0);
	CHECK(web::parseCampaignQuery({{"from", "3"}}, scores::Board::Level, q, error) && q.mode == 0 && q.tab == 0);
	CHECK(web::parseCampaignQuery({}, scores::Board::Story, q, error) && q.mode < 0 && q.tab < 0);
	CHECK(web::parseCampaignQuery({{"mode", "race"}, {"tab", "6"}}, scores::Board::Level, q, error) && q.mode == 2 && q.tab == 6);
	CHECK(web::parseCampaignQuery({{"mode", ""}, {"tab", ""}}, scores::Board::Level, q, error) && q.mode < 0 && q.tab < 0);
	CHECK(!web::parseCampaignQuery({{"mode", "hardcore"}}, scores::Board::Level, q, error) && !error.empty());
	CHECK(!web::parseCampaignQuery({{"tab", "7"}}, scores::Board::Level, q, error) && !error.empty());
	CHECK(!web::parseCampaignQuery({{"tab", "12"}}, scores::Board::Level, q, error));

	web::Site site;
	web::SideData side;
	const std::vector<std::pair<int, int>> pairs = {{0, 0}, {0, 6}, {1, 0}, {2, 6}};
	std::vector<web::CampaignBoard> boards(2);
	boards[0].id = 3;
	boards[0].code = "SI-A-00-03";
	boards[0].name = "a <level>";
	boards[0].scores = 1234;
	boards[0].gold = 17;
	boards[0].zeroth = web::CampaignZeroth{5953467, 6927, 42, std::string("p<1>"), std::nullopt};
	boards[1].id = 12000;
	boards[1].mode = 2;
	boards[1].tab = 6;
	boards[1].code = "RT-A-00-00";
	boards[1].name = "race";
	q = web::CampaignQuery();
	std::string html = web::renderPage(site, web::campaignPage(site, side, q, "", pairs, &boards, 20));
	CHECK(html.find("<title>API++ :: levels</title>") != std::string::npos &&
		html.find("<a href=\"/levels\" class=\"current\">") != std::string::npos);
	CHECK(html.find("<table class=\"box results paged\" id=\"campaign-list\">") != std::string::npos &&
		html.find(">2 levels: 1,234 scores, 17 gold (1 unknown)</th>") != std::string::npos);
	CHECK(html.find("data-page=\"20\"><th class=\"n\" data-sort=\"num\">ID</th><th data-sort=\"num\">mode</th>"
		"<th data-sort=\"num\">tab</th><th>code</th><th>name</th><th class=\"n\" data-sort=\"num\">0th</th><th>player</th>"
		"<th class=\"n\" data-sort=\"num\">scores</th><th class=\"n\" data-sort=\"num\">gold</th></tr>") != std::string::npos);
	CHECK(html.find("<tr><td class=\"n\" data-v=\"3\">3</td><td data-v=\"0\">Solo</td><td data-v=\"0\">SI</td>"
		"<td class=\"nowrap\">SI-A-00-03</td><td><a href=\"/level/3\">a &lt;level&gt;</a></td><td class=\"n\" data-v=\"6927\">"
		"<a href=\"/score/level/5953467\">115.450</a></td><td><a href=\"/player/42\">p&lt;1&gt;</a></td>"
		"<td class=\"n\" data-v=\"1234\">1234</td><td class=\"n\" data-v=\"17\">17</td></tr>") != std::string::npos);
	CHECK(html.find("<td data-v=\"2\">Race</td><td data-v=\"26\">RT</td>") != std::string::npos &&
		html.find("<td class=\"n\" data-v=\"-1\"><span class=\"dim\">none</span></td>") != std::string::npos &&
		html.find("<td class=\"n\" data-v=\"-1\"><span class=\"dim\">unknown</span></td>") != std::string::npos);
	// The form: the type's modes; per mode its tabs (site.js: data-tabs).
	CHECK(html.find("<option value=\"race\">race</option>") != std::string::npos &&
		html.find("data-tabs=\"{&quot;any&quot;:[[&quot;0&quot;,&quot;SI / CI&quot;],[&quot;6&quot;,&quot;?! / !? / RT&quot;]],"
			"&quot;solo&quot;:[[&quot;0&quot;,&quot;SI&quot;],[&quot;6&quot;,&quot;?! / !?&quot;]],&quot;coop&quot;:[[&quot;0&quot;,"
			"&quot;CI&quot;]],&quot;race&quot;:[[&quot;6&quot;,&quot;RT&quot;]]}\"") != std::string::npos);
	// Episodes and stories: no name; the code links.
	q.board = scores::Board::Story;
	q.mode = 0;
	q.tab = 0;
	boards.resize(1);
	boards[0].code = "SI-00";
	boards[0].zeroth.reset();
	html = web::renderPage(site, web::campaignPage(site, side, q, "", pairs, &boards, 20));
	CHECK(html.find("<td class=\"nowrap\"><a href=\"/story/3\">SI-00</a></td><td class=\"n\" data-v=\"-1\"><span class=\"dim\">"
		"none</span></td><td class=\"n\" data-v=\"-999999999\"><span class=\"dim\">none</span></td><td class=\"n\" "
		"data-v=\"-1\"><span class=\"dim\">none</span></td><td data-v=\"\">") != std::string::npos &&
		html.find("<th class=\"n\" data-sort=\"num\">0th</th><th class=\"n\" data-sort=\"num\">cleanliness</th>"
		"<th class=\"n\" data-sort=\"num\">deaths</th><th>player</th>") != std::string::npos);
	boards[0].zeroth = web::CampaignZeroth{77, 90000, 5, std::nullopt, 4u};
	boards[0].cleanliness = 1234;
	html = web::renderPage(site, web::campaignPage(site, side, q, "", pairs, &boards, 20));
	CHECK(html.find("<a href=\"/score/story/77\">1500.000</a></td><td class=\"n\" data-v=\"1234\">20.567</td>"
		"<td class=\"n\" data-v=\"4\">4</td><td><a href=\"/player/5\">") != std::string::npos);
	boards[0].cleanliness.reset();
	boards[0].zeroth->deaths.reset();
	html = web::renderPage(site, web::campaignPage(site, side, q, "", pairs, &boards, 20));
	CHECK(html.find("1500.000</a></td><td class=\"n\" data-v=\"-999999999\"><span class=\"dim\">unknown</span></td>"
		"<td class=\"n\" data-v=\"-1\"><span class=\"dim\">unknown</span></td>") != std::string::npos);
	boards[0].zeroth.reset();
	html = web::renderPage(site, web::campaignPage(site, side, q, "", pairs, &boards, 20));
	CHECK(html.find("<td class=\"nowrap\"><a href=\"/story/3\">SI-00</a></td><td class=\"n\" data-v=\"-1\">") !=
		std::string::npos && html.find("<th>name</th>") == std::string::npos && html.find(">1 story: 1,234 scores, 17 gold</th>") !=
		std::string::npos && html.find("<option value=\"solo\" selected>") != std::string::npos &&
		html.find("<option value=\"0\" selected>SI / CI</option>") == std::string::npos);
	boards.clear();
	html = web::renderPage(site, web::campaignPage(site, side, q, "", pairs, &boards, 20));
	CHECK(html.find(">0 stories</th>") != std::string::npos && html.find("None there.") != std::string::npos);
	const web::Page wrong = web::campaignPage(site, side, q, "A tab is a number from 0 to 6.", pairs, nullptr, 20);
	CHECK(wrong.status == 400 && web::renderPage(site, wrong).find("A tab is a number") != std::string::npos);
}

// The spreads: their parameters, their order, their pages.
void testSpreads()
{
	web::SpreadQuery q;
	std::string error;
	using P = std::multimap<std::string, std::string>;
	// No query's parameter: levels, solo, any tab, 0th to 1st, no ties, largest.
	CHECK(web::parseSpreadQuery(P{{"from", "200"}}, q, error) && q.board == scores::Board::Level && q.mode == 0 && q.tab < 0 &&
		q.rankMin == 0 && q.rankMax == 1 && !q.ties && !q.smallest);
	CHECK(web::spreadQueryString(q) == "type=level&mode=solo&tab=&rank_min=0&rank_max=1&order=largest");
	CHECK(web::parseSpreadQuery(P{{"type", "story"}, {"mode", ""}, {"tab", "4"}, {"rank_min", "5"}, {"rank_max", "19"},
		{"ties", "1"}, {"order", "smallest"}}, q, error) && q.board == scores::Board::Story && q.mode < 0 && q.tab == 4 &&
		q.rankMin == 5 && q.rankMax == 19 && q.ties && q.smallest);
	CHECK(web::spreadQueryString(q) == "type=story&mode=&tab=4&rank_min=5&rank_max=19&ties=1&order=smallest");
	CHECK(web::parseSpreadQuery(P{{"rank_min", "3"}}, q, error) && q.rankMin == 3 && q.rankMax == 4 && q.mode < 0);
	CHECK(!web::parseSpreadQuery(P{{"rank_min", "3"}, {"rank_max", "3"}}, q, error) && !error.empty());
	CHECK(!web::parseSpreadQuery(P{{"rank_min", "9"}, {"rank_max", "2"}}, q, error));
	CHECK(!web::parseSpreadQuery(P{{"type", "userlevel"}}, q, error));
	CHECK(!web::parseSpreadQuery(P{{"type", ""}, {"mode", "hardcore"}}, q, error));
	CHECK(!web::parseSpreadQuery(P{{"tab", "9"}}, q, error));
	CHECK(!web::parseSpreadQuery(P{{"rank_max", "-1"}}, q, error));
	CHECK(!web::parseSpreadQuery(P{{"order", "biggest"}}, q, error));

	// Largest first, equal spreads by board; smallest first.
	std::vector<web::Spread> s(4);
	const int spreads[4][3] = {{9, 600, 500}, {2, 700, 650}, {5, 400, 300}, {1, 100, 100}};
	for (int i = 0; i < 4; i++) {
		s[i].board = static_cast<uint32_t>(spreads[i][0]);
		s[i].high = spreads[i][1];
		s[i].low = spreads[i][2];
	}
	web::sortSpreads(s, false);
	CHECK(s[0].board == 5 && s[1].board == 9 && s[2].board == 2 && s[3].board == 1);
	web::sortSpreads(s, true);
	CHECK(s[0].board == 1 && s[1].board == 2 && s[2].board == 5 && s[3].board == 9);

	web::Site site;
	web::SideData side;
	web::SpreadList list;
	list.query = web::SpreadQuery();
	list.query.tab = 0;
	list.boards = 3;
	list.computedAt = 1798755832;
	list.spreads.resize(2);
	list.spreads[0].board = 7;
	list.spreads[0].code = "SI-A-01-02";
	list.spreads[0].name = "a <b>";
	list.spreads[0].high = 6927;
	list.spreads[0].low = 6846;
	list.spreads[0].highRank = 0;
	list.spreads[0].lowRank = 1;
	list.spreads[0].runs = 2;
	list.spreads[1] = list.spreads[0];
	list.spreads[1].board = 3;
	list.spreads[1].low = 6900;
	const std::map<scores::Board, std::vector<std::pair<int, int>>> pairs = {
		{scores::Board::Level, {{0, 0}, {1, 0}, {2, 0}}}, {scores::Board::Story, {{0, 0}, {0, 4}}}};
	const web::Page page = web::spreadsPage(site, side, list.query, "", pairs, &list, 0, 0, 20);
	const std::string html = web::renderPage(site, page);
	CHECK(page.status == 200 && html.find("<a href=\"/spreads\" class=\"current\">") != std::string::npos);
	CHECK(html.find(">Largest 0th to 1st spreads: solo levels in SI: 2 levels (1 with fewer than two runs in the range "
		"left out) <span class=\"dim\">(as of 22:23 UTC)</span>") != std::string::npos);
	CHECK(html.find("data-src=\"/spreads/block?type=level&amp;mode=solo&amp;tab=0&amp;rank_min=0&amp;rank_max=1&amp;"
		"order=largest\" data-total=\"2\"") != std::string::npos);
	CHECK(html.find("<tr data-rank=\"0\"><td class=\"n\">0</td><td>Solo</td><td>SI</td><td class=\"nowrap\">SI-A-01-02</td>"
		"<td><a href=\"/level/7\">a &lt;b&gt;</a></td><td class=\"n\" title=\"115.450 (0th) to 114.100 (1st), 2 runs\">1.350"
		"</td></tr>") != std::string::npos);
	CHECK(html.find("<tr data-rank=\"1\"><td class=\"n\">1</td>") != std::string::npos);
	// The form: the type (no any), the type's modes, every type's tabs.
	CHECK(html.find("<option value=\"level\" selected>levels</option><option value=\"episode\">episodes</option>"
		"<option value=\"story\">stories</option>") != std::string::npos &&
		html.find("<option value=\"solo\" selected>solo</option><option value=\"coop\">coop</option>") != std::string::npos &&
		html.find("&quot;story&quot;:{&quot;any&quot;:[[&quot;0&quot;,&quot;SI&quot;],[&quot;4&quot;,&quot;SU&quot;]],"
			"&quot;solo&quot;:") != std::string::npos && html.find("&quot;episode&quot;:{&quot;any&quot;:[]}") != std::string::npos);
	CHECK(html.find("name=\"ties\" value=\"0\" checked>") != std::string::npos &&
		html.find("name=\"order\" value=\"largest\" checked>") != std::string::npos &&
		html.find("name=\"rank_max\" min=\"0\" max=\"999999999\" value=\"1\">") != std::string::npos);
	// Episodes: the code links; a block.
	list.query.board = scores::Board::Episode;
	list.query.ties = true;
	const std::string block = web::spreadsBlock(list, 1, 100);
	CHECK(block.find("<table data-total=\"2\" data-from=\"1\">") == 0 && block.find("data-rank=\"0\"") == std::string::npos &&
		block.find("<tr data-rank=\"1\"><td class=\"n\">1</td><td>Solo</td><td>SI</td><td class=\"nowrap\"><a href=\"/episode/3\">"
		"SI-A-01-02</a></td><td class=\"n\" title=\"115.450 (0th) to 115.000 (1st), 2 runs\">0.450</td></tr>") != std::string::npos);
	list.spreads.clear();
	CHECK(web::renderPage(site, web::spreadsPage(site, side, list.query, "", pairs, &list, 0, 0, 20)).find(
		"No board has two runs there.") != std::string::npos);
	const web::Page wrong = web::spreadsPage(site, side, list.query, "The order is largest or smallest.", pairs, nullptr, 0, 0, 20);
	CHECK(wrong.status == 400);
}

// The rankings: their parameters, their order and ties, their pages.
// Episode and story runs' packed splits and level scores.
void testSplits()
{
	const std::vector<int32_t> v = {0, 1, -1, 5400, scores::kNoPartScore, 2147483647};
	const std::string packed = scores::packInts(v);
	CHECK(packed.size() == 24 && packed.substr(12, 4) == std::string("\x18\x15\0\0", 4) && scores::unpackInts(packed) == v);
	CHECK(scores::unpackInts("").empty() && scores::unpackInts(std::string("\1\0\0\0\2", 5)) == std::vector<int32_t>{1});
	// From ngine's splits: played levels only; a story's level score from
	// its winning attempt.
	scores::SimRun run;
	run.splits.resize(5);
	const char* const status[5] = {"Win", "Win", "Death", "Unplayed", "Unplayed"};
	for (int i = 0; i < 5; i++) {
		run.splits[i].status = status[i];
		run.splits[i].score = 80.0 + i;
		run.splits[i].frames = 600;
		run.splits[i].attemptFrames = 100;
		run.splits[i].gold = 2;
	}
	std::vector<int32_t> splits, parts;
	scores::runParts(scores::Board::Episode, run, splits, parts);
	CHECK((splits == std::vector<int32_t>{4800, 4860, 4920}) && (parts == std::vector<int32_t>{5041, 5041, scores::kNoPartScore}));
	scores::runParts(scores::Board::Story, run, splits, parts);
	CHECK(splits.size() == 3 && (parts == std::vector<int32_t>{5541, 5541, scores::kNoPartScore}));
	CHECK(scores::pendingCondition(scores::Board::Story) == "(s.engine IS NULL OR s.splits IS NULL)" &&
		scores::pendingCondition(scores::Board::Level) == "s.engine IS NULL");

	web::BoardSummary s;
	s.board = scores::Board::Story;
	s.ranked = 1;
	std::vector<web::BoardRun> runs(1);
	runs[0].rank = 0;
	runs[0].id = 9;
	runs[0].score = 6000;
	runs[0].frames = 10;
	runs[0].gold = 3;
	runs[0].deaths = 7;
	web::Site site;
	web::SideData side;
	const std::string html = web::renderPage(site, web::boardPage(site, side, s, runs, 0, 0, 20));
	CHECK(html.find("<th>gold</th><th>deaths</th><th>date</th>") != std::string::npos &&
		html.find("<td class=\"n\">3</td><td class=\"n\">7</td>") != std::string::npos &&
		html.find("<th colspan=\"8\">") != std::string::npos);
	s.board = scores::Board::Episode;
	CHECK(web::renderPage(site, web::boardPage(site, side, s, runs, 0, 0, 20)).find("<th>deaths</th>") == std::string::npos);
}

// get_scores bodies the game's JSON reader rejects (a name ending in a
// backslash or a quote), read as its callback would have.
void testScoresBody()
{
	auto row = [](int rank, const std::string& name) {
		return "{\"score\":" + std::to_string(179950 - rank * 100) + ",\"rank\":" + std::to_string(rank) + ",\"user_id\":" +
			std::to_string(1000 + rank) + ",\"user_name\":" + name + ",\"replay_id\":" + std::to_string(4184000 + rank) + "}";
	};
	// (The names as a JSON server writes them: "ab\\" is ab and a backslash.)
	const std::string body = "{\"userInfo\":{},\"scores\":[" + row(0, "\"r0\"") + "," + row(1, "\"ends in a backslash\\\\\"") +
		"," + row(2, "\"ends in a quote\\\"\"") + "],\"query_type\":0,\"level_id\":23672}";
	gameside::Scores s;
	CHECK(gameside::readScoresBody(body, "me", s) && s.levelType == 0 && s.id == 23672 && s.queryType == 0 && s.count == 3 &&
		s.rows.size() == 3 && s.mine.score == -1 && s.mine.name.empty());
	CHECK(s.rows[1].score == 179850 && s.rows[1].rank == 1 && s.rows[1].userId == 1001 && s.rows[1].replayId == 4184001 &&
		s.rows[1].name == "ends in a backsl" && s.rows[2].name == "ends in a quote\"" && s.rows[0].name == "r0");
	// userInfo: the logged-in player's name; a story; a name not a string.
	const std::string story = "{\"userInfo\":{\"my_score\":5,\"my_rank\":8,\"my_replay_id\":9,\"my_display_name\":\"x\"},"
		"\"scores\":[" + row(0, "12") + "],\"query_type\":2,\"story_id\":7}";
	CHECK(gameside::readScoresBody(story, "a player name longer than 16", s) && s.levelType == 2 && s.id == 7 &&
		s.queryType == 2 && s.mine.score == 5 && s.mine.rank == 8 && s.mine.replayId == 9 && s.mine.name == "a player name lo" &&
		s.rows.size() == 1 && s.rows[0].name.empty());
	// level_id first; an empty board; 25 rows: 20 kept, all counted.
	CHECK(gameside::readScoresBody("{\"scores\":[],\"query_type\":0,\"episode_id\":3,\"level_id\":4}", "", s) &&
		s.levelType == 0 && s.id == 4 && s.rows.empty() && s.count == 0);
	std::string many = "{\"scores\":[";
	for (int i = 0; i < 25; i++) {
		many += (i ? "," : "") + row(i, "\"p\"");
	}
	CHECK(gameside::readScoresBody(many + "],\"query_type\":0,\"level_id\":1}", "", s) && s.rows.size() == 20 && s.count == 25);
	// What the callback would not take either: out untouched.
	s = gameside::Scores();
	const std::string noReplay = "{\"score\":1,\"rank\":0,\"user_id\":2,\"user_name\":\"n\"}";
	CHECK(!gameside::readScoresBody("{\"scores\":[" + noReplay + "],\"query_type\":0,\"level_id\":1}", "", s) && s.id == -1);
	CHECK(!gameside::readScoresBody("{\"scores\":[],\"query_type\":9,\"level_id\":1}", "", s));
	CHECK(!gameside::readScoresBody("{\"scores\":[],\"level_id\":1}", "", s));
	CHECK(!gameside::readScoresBody("{\"scores\":[],\"query_type\":0}", "", s));
	CHECK(!gameside::readScoresBody("{\"query_type\":0,\"level_id\":1}", "", s));
	CHECK(!gameside::readScoresBody("{\"scores\":[],\"query_type\":0,\"level_id\":\"1\"}", "", s));
	CHECK(!gameside::readScoresBody("{\"scores\":[" + row(0, "\"p\"") + "],\"query_type\":0,\"level_id\":1", "", s));
	CHECK(!gameside::readScoresBody("-1337", "", s) && !gameside::readScoresBody("", "", s) && s.id == -1);
}

void testRankings()
{
	web::RankingQuery q;
	std::string error;
	using Params = std::multimap<std::string, std::string>;
	// No parameters: 0th count, solo levels and episodes.
	CHECK(web::parseRankingQuery(Params{{"from", "100"}}, q, error) && q.kind == web::RankingKind::Count && q.rankMin == 0 &&
		q.rankMax == 0 && !q.ties && q.modes == (std::set<int>{0}) &&
		q.types == (std::set<scores::Board>{scores::Board::Level, scores::Board::Episode}) && q.tabs.empty());
	const std::string defaults = web::rankingQueryString(q);
	CHECK(defaults == "ranking=count&rank_min=0&rank_max=0&mode=solo&type=level&type=episode");
	// What does not apply to a kind is left out; the tabs by key.
	CHECK(web::parseRankingQuery(Params{{"ranking", "points"}, {"ties", "1"}, {"rank_min", "3"}, {"mode", "coop"},
		{"mode", "hardcore"}, {"type", "story"}, {"tab", "SI"}, {"tab", "?"}, {"min_runs", "4"}}, q, error));
	CHECK(q.kind == web::RankingKind::Points && q.ties && q.rankMin < 0 && q.rankMax < 0 && q.minRuns < 0 &&
		q.modes == (std::set<int>{1, 3}) && q.types == (std::set<scores::Board>{scores::Board::Story}) &&
		q.tabs == (std::set<std::pair<int, int>>{{0, 0}, {0, 3}}));
	CHECK(web::rankingQueryString(q) == "ranking=points&ties=1&mode=coop&mode=hardcore&type=story&tab=SI&tab=%3F");
	CHECK(web::parseRankingQuery(Params{{"ranking", "gold"}, {"ties", "1"}}, q, error) && !q.ties && q.modes.empty() &&
		q.types.empty() && web::rankingQueryString(q) == "ranking=gold");
	CHECK(web::parseRankingQuery(Params{{"ranking", "average_rank"}, {"min_runs", "5"}, {"tab", "?!"}}, q, error) &&
		q.minRuns == 5 && web::rankingQueryString(q) == "ranking=average_rank&min_runs=5&tab=%3F%21");
	CHECK(web::parseRankingQuery(Params{{"ranking", "count"}, {"rank_min", ""}, {"rank_max", ""}}, q, error) &&
		q.rankMin < 0 && q.rankMax < 0 && web::rankingQueryString(q) == "ranking=count&rank_min=&rank_max=");
	CHECK(web::parseRankingQuery(Params{{"ranking", "count"}, {"rank_max", "19"}}, q, error) && q.rankMin < 0 && q.rankMax == 19);
	// The canonical string reads back the same.
	web::RankingQuery back;
	CHECK(web::parseRankingQuery(Params{{"ranking", "count"}, {"rank_min", "0"}, {"rank_max", "0"}, {"mode", "solo"},
		{"type", "level"}, {"type", "episode"}}, back, error) && web::rankingQueryString(back) == defaults);
	for (const Params& bad : {Params{{"ranking", "fastest"}}, Params{{"rank_min", "a"}}, Params{{"rank_min", "5"},
			{"rank_max", "2"}}, Params{{"mode", "ninja"}}, Params{{"type", "map"}}, Params{{"tab", "ZZ"}},
			Params{{"ranking", "average_rank"}, {"min_runs", "-1"}}}) {
		CHECK(!web::parseRankingQuery(bad, q, error) && !error.empty());
	}
	CHECK(web::tabKey(0, 6) == "?!" && web::tabKey(1, 6) == "CT" && web::tabKey(0, 0) == "SI" && web::tabKey(1, 3).empty());

	// The order: best first, equal values by id, ties found.
	std::vector<web::RankedPlayer> players = {{1, 0, 3}, {2, 0, 5}, {3, 0, 3}};
	std::vector<uint32_t> tied;
	web::rankPlayers(players, web::RankingKind::Count, 0, tied);
	CHECK(players.size() == 3 && players[0].player == 2 && players[1].player == 1 && players[2].player == 3 &&
		tied == (std::vector<uint32_t>{0, 1, 1}));
	players = {{1, 10, 5}, {2, 3, 1}, {3, 4, 2}, {4, 0, 0}, {5, 1, 2}};
	web::rankPlayers(players, web::RankingKind::AverageRank, 2, tied); // (lower first; under 2 runs out)
	CHECK(players.size() == 3 && players[0].player == 5 && players[1].player == 1 && players[2].player == 3 &&
		tied == (std::vector<uint32_t>{0, 1, 1}));
	players = {{7, 100, 1}, {8, 300, 2}};
	web::rankPlayers(players, web::RankingKind::Score, 0, tied);
	CHECK(players[0].player == 8 && tied == (std::vector<uint32_t>{0, 1}));
	CHECK(web::rankingValueText({0, 6927, 1}, web::RankingKind::Score) == "115.450" &&
		web::rankingValueText({0, 60LL * 1234567 + 30, 1}, web::RankingKind::Score) == "1,234,567.500" &&
		web::rankingValueText({0, 9, 4}, web::RankingKind::AverageRank) == "2.25" &&
		web::rankingValueText({0, 0, 12345}, web::RankingKind::Count) == "12,345" &&
		web::rankingValueText({0, 2094, 9}, web::RankingKind::Gold) == "2,094");

	// The pages.
	web::Site site;
	web::SideData side;
	web::Ranking r;
	r.query = web::RankingQuery();
	r.players = {{20, 0, 9}, {21, 0, 9}, {22, 0, 4}};
	web::rankPlayers(r.players, web::RankingKind::Count, 0, r.tied);
	r.boards = 725;
	r.computedAt = 1798755832; // 2026-12-31 22:23:52 UTC
	const std::map<uint32_t, std::string> names = {{20, "a <b>"}};
	std::string html = web::renderPage(site, web::rankingsPage(site, side, r.query, "", &r, names, 0, 0, 20));
	CHECK(html.find("<a href=\"/rankings\" class=\"current\">") != std::string::npos && html.find("<form id=\"rankings\"") !=
		std::string::npos);
	CHECK(html.find(">0th count: solo levels and episodes: 3 players; most possible: 725 (a run per board) "
		"<span class=\"dim\">(as of 22:23 UTC)</span></th>") != std::string::npos);
	CHECK(html.find("data-src=\"/rankings/block?ranking=count&amp;rank_min=0&amp;rank_max=0&amp;mode=solo&amp;type=level&amp;"
		"type=episode\" data-total=\"3\" data-from=\"0\" data-start=\"0\" data-block=\"100\" data-page=\"20\"><th>rank</th>"
		"<th>player</th><th class=\"n\">runs</th>") != std::string::npos);
	CHECK(html.find("<tr data-rank=\"0\"><td class=\"n\">0th</td><td><a href=\"/player/20\">a &lt;b&gt;</a></td>"
		"<td class=\"n\">9</td></tr>") != std::string::npos);
	CHECK(html.find("<tr data-rank=\"1\"><td class=\"n\" title=\"tied: the same as the 0th\">1st</td><td><a href=\"/player/21\">"
		"<span class=\"dim\">player 21</span></a></td><td class=\"n\">9</td></tr>") != std::string::npos);
	// The form: the query's choices checked, the kinds' own rows marked.
	CHECK(html.find("name=\"ranking\" value=\"count\" checked> count") != std::string::npos &&
		html.find("name=\"mode\" value=\"solo\" checked> solo") != std::string::npos &&
		html.find("name=\"mode\" value=\"coop\"> coop") != std::string::npos &&
		html.find("name=\"type\" value=\"episode\" checked> episodes") != std::string::npos &&
		html.find("name=\"type\" value=\"story\"> stories") != std::string::npos &&
		html.find("name=\"tab\" value=\"?!\"> ?! / !?") != std::string::npos &&
		html.find("<tr data-kinds=\"count\"><td class=\"label\">ranks</td>") != std::string::npos &&
		html.find("<tr data-kinds=\"count points average_rank\"><td class=\"label\">ties</td>") != std::string::npos);
	const std::string block = web::rankingsBlock(r, names, 2, 100);
	CHECK(block.find("<table data-total=\"3\" data-from=\"2\"><tbody>\n<tr data-rank=\"2\">") == 0 &&
		block.find("data-rank=\"1\"") == std::string::npos);
	// The yardsticks.
	web::Ranking g = r;
	g.query.kind = web::RankingKind::Gold;
	g.gold = 2094;
	g.boardsWithoutGold = 2;
	html = web::renderPage(site, web::rankingsPage(site, side, g.query, "", &g, names, 0, 0, 20));
	CHECK(html.find("Gold: solo levels and episodes: 3 players; most possible: 2,094 (2 boards whose gold is unknown left out)") !=
		std::string::npos && html.find("<th class=\"n\">gold</th>") != std::string::npos);
	g.query.kind = web::RankingKind::Score;
	g.query.modes.clear();
	g.query.types.clear();
	g.query.tabs = {{0, 0}, {1, 6}};
	g.communityTotal = 60 * 1000 + 6;
	html = web::renderPage(site, web::rankingsPage(site, side, g.query, "", &g, names, 0, 0, 20));
	CHECK(html.find("Total score: every mode boards in SI and CT: 3 players; community total: 1,000.100 (the boards&#39; 0ths)") !=
		std::string::npos);
	g.query.kind = web::RankingKind::AverageRank;
	g.query.ties = true;
	g.minRuns = 100;
	html = web::renderPage(site, web::rankingsPage(site, side, g.query, "", &g, names, 0, 0, 20));
	CHECK(html.find("Average rank, with ties: every mode boards in SI and CT: 3 players; best possible: 0.00 (players with "
		"100 runs or more)") != std::string::npos && html.find("placeholder=\"100\"") != std::string::npos);
	g.query.kind = web::RankingKind::Count;
	g.query.rankMin = 0;
	g.query.rankMax = 19;
	CHECK(web::renderPage(site, web::rankingsPage(site, side, g.query, "", &g, names, 0, 0, 20)).find(">Top 20 count, with ties") !=
		std::string::npos);
	g.query.rankMin = 5;
	g.query.rankMax = -1;
	CHECK(web::renderPage(site, web::rankingsPage(site, side, g.query, "", &g, names, 0, 0, 20)).find(">5th and below count") !=
		std::string::npos);
	web::Ranking empty;
	html = web::renderPage(site, web::rankingsPage(site, side, empty.query, "", &empty, names, 0, 0, 20));
	CHECK(html.find("No player has a run there.") != std::string::npos);
	const web::Page wrong = web::rankingsPage(site, side, empty.query, "A bad query.", nullptr, names, 0, 0, 20);
	CHECK(wrong.status == 400 && web::renderPage(site, wrong).find("A bad query.") != std::string::npos);

	// The cache: kept for its seconds, the oldest going past the most.
	web::RankingCache cache;
	auto kept = std::make_shared<web::Ranking>(r);
	kept->computedAt = 1000;
	cache.keep("a", kept);
	CHECK(cache.find("a", 300, 1299) == kept && cache.find("a", 300, 1300) == nullptr && cache.find("a", 300, 1000) == nullptr);
	for (size_t i = 0; i <= web::RankingCache::kCached; i++) {
		auto k = std::make_shared<web::Ranking>(r);
		k->computedAt = 2000 + static_cast<int64_t>(i);
		cache.keep("k" + std::to_string(i), k);
	}
	CHECK(cache.find("k0", 300, 2001) == nullptr && cache.find("k1", 300, 2001) != nullptr);

	// The boards' gold from a map: entity type 2's count.
	std::string map(0x4c6, '\0');
	const uint16_t four = 4, one = 1;
	std::memcpy(&map[0x476 + 2 * 2], &four, 2);
	std::memcpy(&map[0x476], &one, 2);
	map += std::string(5 * 5, '\x01');
	std::string zlib(compressBound(static_cast<uLong>(map.size())), '\0');
	uLongf size = static_cast<uLongf>(zlib.size());
	compress(reinterpret_cast<Bytef*>(&zlib[0]), &size, reinterpret_cast<const Bytef*>(map.data()), static_cast<uLong>(map.size()));
	zlib.resize(size);
	CHECK(db::goldOfMap(zlib) == std::optional<uint32_t>(4) && !db::goldOfMap("not a map"));
}

// The scores function: its parameters, and its pages and blocks rendered.
void testScoresPage()
{
	auto parse = [](std::multimap<std::string, std::string> params, web::ScoreQuery& q, std::string& error) {
		return web::parseScoreQuery(params, q, error);
	};
	web::ScoreQuery q;
	std::string error;
	CHECK(parse({}, q, error) && q.board == scores::Board::Level && q.mode < 0 && q.tab < 0 && !q.ranked() &&
		q.player < 0 && q.obsolete && !q.blacklisted && web::scoreQueryString(q).empty());
	CHECK(parse({{"type", "episode"}, {"mode", "coop"}, {"tab", "6"}, {"rank_min", "0"}, {"rank_max", "19"},
		{"player", "42"}, {"obsolete", "0"}, {"blacklisted", "0"}, {"blacklisted", "1"}}, q, error));
	CHECK(q.board == scores::Board::Episode && q.mode == 1 && q.tab == 6 && q.rankMin == 0 && q.rankMax == 19 &&
		q.player == 42 && !q.obsolete && q.blacklisted && q.ranked());
	CHECK(web::scoreQueryString(q) == "type=episode&mode=coop&tab=6&rank_min=0&rank_max=19&player=42&obsolete=0&blacklisted=1");
	// The form's hidden field, then its ticked box: the last value wins.
	CHECK(parse({{"obsolete", "0"}, {"obsolete", "1"}}, q, error) && q.obsolete);
	CHECK(parse({{"obsolete", "0"}}, q, error) && !q.obsolete);
	CHECK(!parse({{"mode", "race"}}, q, error) && error.find("race has no scores") != std::string::npos);
	CHECK(!parse({{"type", "userlevel"}}, q, error));
	CHECK(!parse({{"mode", "coop"}, {"tab", "3"}}, q, error) && error == "No such tab in coop.");
	CHECK(!parse({{"rank_min", "5"}, {"rank_max", "4"}}, q, error) && error == "The ranks' range ends before it starts.");
	CHECK(!parse({{"rank_min", "-1"}}, q, error) && !parse({{"player", "4294967296"}}, q, error) &&
		parse({{"player", "4294967295"}}, q, error));

	web::Site site;
	web::SideData side;
	web::ScoreQuery lq;
	lq.player = 7;
	web::ScoreBlock block;
	block.from = 100;
	block.more = true;
	web::BoardRun a;
	a.id = 900;
	a.boardId = 12;
	a.code = "SI-A-02-02";
	a.playerId = 7;
	a.player = "p<7>";
	a.score = 5514;
	a.ogScore = 5514;
	a.rank = 3;
	a.tiedRank = 3;
	a.engine = "ngine 0.6.0 2026-x86";
	a.time = "2026-12-30 10:00";
	web::BoardRun o = a; // obsolete
	o.id = 800;
	o.ranked = false;
	o.obsolete = true;
	web::BoardRun bl = a; // a blacklisted player's
	bl.id = 700;
	bl.ranked = false;
	bl.blacklisted = true;
	web::BoardRun un = a; // the best, without a replay
	un.id = 600;
	un.ranked = false;
	un.score.reset();
	un.engine.reset();
	block.runs = {a, o, bl, un};
	const std::string html = web::renderPage(site, web::scoresPage(site, side, lq, "", &block, 120, 20));
	CHECK(html.find("<tr data-id=\"900\"><td class=\"n\">3rd</td><td class=\"n\">900</td><td class=\"nowrap\">"
		"<a href=\"/level/12\">SI-A-02-02</a></td><td><a href=\"/player/7\">p&lt;7&gt;</a></td>") != std::string::npos);
	CHECK(html.find("<tr data-id=\"800\" class=\"obsolete\"><td class=\"n\" title=\"obsolete: the player has a better "
		"run on this board\">-</td>") != std::string::npos);
	CHECK(html.find("<tr data-id=\"700\" class=\"blacklisted\"><td class=\"n\" title=\"blacklisted: the player is off "
		"the leaderboards\">-</td>") != std::string::npos);
	CHECK(html.find("<tr data-id=\"600\"><td class=\"n\" title=\"not ranked: not simulated (no replay)\">-</td>") !=
		std::string::npos);
	CHECK(html.find("data-query=\"player=7\" data-from=\"100\" data-start=\"120\" data-more=\"1\"") != std::string::npos &&
		html.find("<th>level</th>") != std::string::npos && html.find("Level runs, newest first") != std::string::npos);
	// The links without the script: the cursors are the replay ids.
	CHECK(html.find("<a href=\"/scores?player=7\">first</a> <a href=\"/scores?player=7&amp;from=0&amp;after=900\">prev</a> "
		"<span>101-104</span> <a href=\"/scores?player=7&amp;from=200&amp;before=600\">next</a>") != std::string::npos);
	// The form: the query's values, the hidden fields before the boxes.
	CHECK(html.find("<input form=\"scores\" type=\"number\" name=\"player\" min=\"0\" max=\"4294967295\" "
		"placeholder=\"player id\" value=\"7\">") != std::string::npos);
	CHECK(html.find("<input form=\"scores\" type=\"hidden\" name=\"obsolete\" value=\"0\"><input form=\"scores\" "
		"type=\"checkbox\" name=\"obsolete\" value=\"1\" id=\"scores-obsolete\" checked>") != std::string::npos &&
		html.find("id=\"scores-blacklisted\">") != std::string::npos);
	// The tabs: stories in solo's four, none in co-op; episodes not the secret ones.
	CHECK(html.find("&quot;story&quot;:{&quot;any&quot;:[[&quot;0&quot;") != std::string::npos &&
		html.find("&quot;coop&quot;:[]}") != std::string::npos);
	web::ScoreQuery eq;
	eq.board = scores::Board::Episode;
	eq.mode = 0;
	const std::string eh = web::renderPage(site, web::scoresPage(site, side, eq, "", &block, 100, 20));
	CHECK(html.find("&quot;story&quot;:{&quot;any&quot;:[[&quot;0&quot;,&quot;SI&quot;],[&quot;1&quot;,&quot;S&quot;],"
		"[&quot;2&quot;,&quot;SL&quot;],[&quot;4&quot;,&quot;SU&quot;]]") != std::string::npos &&
		html.find("&quot;episode&quot;:{&quot;any&quot;:[[&quot;0&quot;,&quot;SI / CI&quot;]") != std::string::npos &&
		html.find("CI / RI") == std::string::npos);
	CHECK(eh.find("<option value=\"4\">SU</option>") != std::string::npos && eh.find(">?</option>") == std::string::npos &&
		eh.find("<a href=\"/episode/12\">") != std::string::npos);
	web::ScoreBlock top;
	top.runs = {a};
	const std::string th = web::renderPage(site, web::scoresPage(site, side, web::ScoreQuery(), "", &top, 0, 20));
	CHECK(th.find("<a class=\"off\">first</a> <a class=\"off\">prev</a> <span>1-1</span> <a class=\"off\">next</a>") !=
		std::string::npos && th.find("data-query=\"\"") != std::string::npos);
	const std::string bh = web::scoresBlock(block, scores::Board::Story);
	CHECK(bh.find("<table data-from=\"100\" data-more=\"1\"><tbody>") == 0 &&
		bh.find("<a href=\"/story/12\">") != std::string::npos);
	const std::string err = web::renderPage(site, web::scoresPage(site, side, lq, "bad <one>", nullptr, 0, 20));
	CHECK(err.find("bad &lt;one&gt;") != std::string::npos && err.find("scores-list") == std::string::npos);
}

// The search: its parameters, patterns, and pages (no database).
void testSearch()
{
	auto parse = [](std::map<std::string, std::string> params, web::SearchQuery& q, std::string& error) {
		q = web::SearchQuery();
		return web::parseSearch(params, q, error);
	};
	web::SearchQuery q;
	std::string error;
	CHECK(parse({{"q", "  test  "}, {"in", "userlevels"}, {"author", "54303"}, {"from", "2020-01-01"},
		{"to", "2022-12-31"}, {"mode", "coop"}}, q, error));
	CHECK(q.kind == web::SearchKind::Userlevels && q.text == "test" && q.author == 54303 && q.mode == 1 &&
		q.from == "2020-01-01" && q.to == "2022-12-31");
	CHECK(parse({{"q", "a"}}, q, error) && q.kind == web::SearchKind::Levels && q.mode < 0 && q.tab < 0);
	CHECK(parse({{"mode", "solo"}, {"tab", "6"}}, q, error) && q.mode == 0 && q.tab == 6);
	CHECK(parse({{"tab", "3"}}, q, error) && q.tab == 3);           // ? (solo only), any mode
	CHECK(!parse({{"mode", "coop"}, {"tab", "3"}}, q, error));      // no ? in coop
	CHECK(!parse({{"tab", "7"}}, q, error) && !parse({{"tab", "-1"}}, q, error));
	CHECK(!parse({{"in", "maps"}}, q, error) && !parse({{"mode", "duel"}}, q, error));
	CHECK(!parse({{"in", "userlevels"}, {"author", "x1"}}, q, error));
	CHECK(!parse({{"in", "userlevels"}, {"author", "4294967295"}}, q, error));
	CHECK(!parse({{"in", "userlevels"}, {"from", "2021-02-29"}}, q, error));   // not a leap year
	CHECK(parse({{"in", "userlevels"}, {"from", "2024-02-29"}}, q, error));
	CHECK(!parse({{"in", "userlevels"}, {"from", "2022-01-01"}, {"to", "2021-12-31"}}, q, error));
	CHECK(!parse({{"q", std::string(65, 'x')}}, q, error) && parse({{"q", std::string(64, 'x')}}, q, error));
	CHECK(parse({{"in", "players"}, {"mode", "duel"}}, q, error)); // players: no filters read
	CHECK(web::likePattern("50%_a\\b") == "%50\\%\\_a\\\\b%" && web::likePattern("") == "%%");
	CHECK(web::tabLabel(-1, 0) == "SI / CI / RI" && web::tabLabel(0, 6) == "?! / !?" && web::tabLabel(1, 6) == "CT" &&
		web::tabLabel(-1, 6) == "?! / !? / CT / RT" && web::tabLabel(2, 3).empty());

	web::Site site;
	web::SideData side;
	parse({{"in", "userlevels"}, {"q", "<x>"}, {"mode", "race"}}, q, error);
	web::SearchResult r;
	web::UserlevelHit h;
	h.id = 30001;
	h.mode = 2;
	h.name = "a<b";
	h.authorId = 9;
	h.date = "2021-05-06";
	r.userlevels.push_back(h);
	r.total = 1500; // more than shown
	const std::string html = web::renderPage(site, web::searchPage(site, side, q, "", &r, 1, 20));
	CHECK(html.find("value=\"&lt;x&gt;\"") != std::string::npos);
	CHECK(html.find("<a href=\"/userlevel/30001\">a&lt;b</a>") != std::string::npos);
	CHECK(html.find("<a href=\"/player/9\">player 9</a>") != std::string::npos && html.find(">Race<") != std::string::npos);
	CHECK(html.find("1,500 userlevels match: the first 1 (by id)") != std::string::npos);
	CHECK(html.find("data-page=\"20\"") != std::string::npos && html.find("data-sort=\"num\">ID") != std::string::npos);
	// The userlevels' filters shown and on; the levels' hidden and off.
	CHECK(html.find("<tr data-for=\"userlevels\"><td class=\"label\">mode") != std::string::npos);
	CHECK(html.find("<tr data-for=\"levels\" hidden>") != std::string::npos &&
		html.find("name=\"tab\" id=\"search-tab\"") != std::string::npos);
	CHECK(html.find("<option value=\"race\" selected>") != std::string::npos);
	web::SearchResult none;
	parse({{"in", "players"}, {"q", "zz"}}, q, error);
	CHECK(web::renderPage(site, web::searchPage(site, side, q, "", &none, 1000, 20)).find("No players match.") != std::string::npos);
}

// The request counter: addresses taken apart, the brief descriptions, the
// sums.
void testTraffic()
{
	gameside::RequestRecord r;
	gameside::parseRequestUrl("https://server.invalid/prod/steam/get_scores?app_id=230270&steam_id=7&user_id=5&"
		"steam_auth=0A1B2C&level_id=12&qt=0", "prod/steam", r);
	CHECK(r.name == "get_scores" && r.kind == gameside::RequestKind::GetScores);
	CHECK(r.query == "get_scores?app_id=230270&steam_id=7&user_id=5&level_id=12&qt=0"); // no server, no ticket
	CHECK(r.params.size() == 2 && r.params[0].first == "level_id" && r.params[1].second == "0");
	CHECK(gameside::describeRequest(r.name, r.params) == "level 12");
	gameside::parseRequestUrl("https://server.invalid/prod/steam/search/levels?app_id=1&steam_auth=XY&search=a%20b&mode=0",
		"prod/steam", r);
	CHECK(r.name == "search/levels" && r.kind == gameside::RequestKind::Other && r.params.size() == 2 &&
		r.params[0].second == "a b" && r.query.find("steam_auth") == std::string::npos);
	gameside::parseRequestUrl("http://127.0.0.1:8080/prod/steam/login?app_id=1&steam_auth=XY", "prod/steam", r);
	CHECK(r.name == "login" && r.kind == gameside::RequestKind::Login && r.params.empty() && r.query == "login?app_id=1");
	using P = std::vector<std::pair<std::string, std::string>>;
	CHECK(gameside::describeRequest("get_scores", P{{"episode_id", "3"}, {"qt", "1"}}) == "episode 3 qt=1");
	CHECK(gameside::describeRequest("get_replay", P{{"replay_id", "99"}, {"qt", "4"}}) == "story 99");
	CHECK(gameside::describeRequest("get_replay", P{{"replay_id", "99"}}) == "level 99");
	CHECK(gameside::describeRequest("get_replay", P{{"replay_id", "99"}, {"qt", "2"}}) == "replay 99 qt=2");
	CHECK(gameside::describeRequest("query_levels", P{{"qt", "10"}, {"mode", "1"}, {"page", "4"}}) == "coop page 4");
	CHECK(gameside::describeRequest("query_levels", P{{"qt", "7"}, {"mode", "0"}, {"page", "0"}}) == "solo page 0 qt=7");

	// Sums: what a save takes, the window, the latest requests.
	gameside::takeUnsavedTraffic();
	const gameside::TrafficTotals before = gameside::sessionTraffic();
	gameside::RequestRecord a;
	a.finishedAt = std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
	a.kind = gameside::RequestKind::GetReplay;
	a.name = "get_replay";
	a.bytesIn = 1000;
	a.bytesOut = 600;
	a.seconds = 0.25;
	a.httpCode = 200;
	gameside::RequestRecord b = a;
	b.httpCode = 504;
	gameside::recordRequest(a);
	gameside::recordRequest(b);
	const gameside::TrafficTotals session = gameside::sessionTraffic();
	CHECK(session.total() == before.total() + 2 && session.failed == before.failed + 1 &&
		session.bytesIn == before.bytesIn + 2000);
	double covered = 0;
	const gameside::TrafficTotals window = gameside::windowTraffic(covered);
	CHECK(window.requests[static_cast<int>(gameside::RequestKind::GetReplay)] >= 2 && covered > 0);
	const gameside::TrafficTotals taken = gameside::takeUnsavedTraffic();
	CHECK(taken.total() == 2 && taken.bytesOut == 1200 && gameside::peekUnsavedTraffic().total() == 0);
	gameside::returnUnsavedTraffic(taken); // a failed save gives them back
	CHECK(gameside::peekUnsavedTraffic().total() == 2);
	gameside::takeUnsavedTraffic();
	const std::vector<gameside::RequestRecord> recent = gameside::recentRequests(1);
	CHECK(recent.size() == 1 && recent[0].httpCode == 504);
}

// The dump format: values back as they went in, damage and other versions
// refused.
void testDump()
{
	const std::string path = (std::filesystem::temp_directory_path() / "apipp_tests.dump").string();
	dump::Table t;
	t.name = "things";
	t.columns = {{"id", dump::Type::Uint, false, true, "int unsigned"}, {"delta", dump::Type::Int, true, false, "int"},
		{"name", dump::Type::Text, true, false, "varchar(64)"}, {"data", dump::Type::Bytes, false, false, "mediumblob"},
		{"at", dump::Type::DateTime, false, false, "datetime"}};
	std::vector<dump::Row> rows;
	for (int i = 0; i < 3000; i++) {
		std::string bytes(static_cast<size_t>(i % 700), '\0');
		for (size_t k = 0; k < bytes.size(); k++) {
			bytes[k] = static_cast<char>((k * 31 + static_cast<size_t>(i)) & 0xff);
		}
		rows.push_back({std::to_string(i == 2999 ? 18446744073709551615ULL : static_cast<unsigned long long>(i)),
			i % 3 == 0 ? dump::Value() : dump::Value(std::to_string(i % 2 ? -9223372036854775807LL - 1 : i - 1500)),
			i % 5 == 0 ? dump::Value() : dump::Value(i % 7 ? "n\xc3\xa1me " + std::to_string(i) : std::string()), bytes,
			std::string("2026-12-29 01:02:03")});
	}
	std::string error;
	{
		dump::Writer w;
		CHECK(w.open(path, error) && w.header({{"schema_version", "5"}, {"future_key", "x"}}, error));
		CHECK(w.beginTable(t, error));
		bool ok = true;
		for (const dump::Row& r : rows) {
			ok = ok && w.row(r, error);
		}
		CHECK(ok && w.endTable(error));
		dump::Table empty;
		empty.name = "nothing";
		empty.columns = {{"k", dump::Type::Text, false, true, "varchar(8)"}};
		CHECK(w.beginTable(empty, error) && w.endTable(error));
		CHECK(!w.row({std::string("x")}, error) || true); // (outside a table: not checked)
		CHECK(w.finish(error));
	}
	{
		dump::Writer w;
		dump::Table one;
		one.name = "bad";
		one.columns = {{"n", dump::Type::Uint, false, true, ""}};
		const std::string other = path + ".bad";
		CHECK(w.open(other, error) && w.header({}, error) && w.beginTable(one, error));
		CHECK(!w.row({std::string("-1")}, error));             // not unsigned
		CHECK(!w.row({dump::Value()}, error));                 // NULL in a column without
		CHECK(!w.row({std::string("1"), std::string("2")}, error)); // too many values
		w.abandon();
		CHECK(!std::filesystem::exists(other + ".part"));
	}
	{
		dump::Reader r;
		CHECK(r.open(path, error) && r.headerValue("schema_version") == "5" && r.headerValue("future_key") == "x");
		std::vector<dump::Row> got;
		std::vector<std::string> tables;
		dump::Reader::Event e;
		bool ok = true;
		while ((ok = r.next(e, error)) && e != dump::Reader::Event::End) {
			if (e == dump::Reader::Event::Table) {
				tables.push_back(r.table().name);
				CHECK(r.table().columns.size() == (tables.size() == 1 ? 5u : 1u));
			} else if (e == dump::Reader::Event::Rows && tables.size() == 1) {
				got.insert(got.end(), r.rows().begin(), r.rows().end());
			}
		}
		CHECK(ok && tables.size() == 2 && tables[1] == "nothing");
		CHECK(got == rows);
		CHECK(r.position() == r.fileSize());
	}
	{
		// A byte changed in the middle: a block's CRC-32 fails.
		std::string bytes;
		CHECK(util::readFile(path, bytes));
		std::string damaged = bytes;
		damaged[damaged.size() / 2] = static_cast<char>(damaged[damaged.size() / 2] ^ 0x40);
		const std::string bad = path + ".damaged";
		// Reads a whole file (each reader closed before the file changes);
		// the error, "" when it read to the end.
		auto readAll = [&bad]() {
			std::string why;
			dump::Reader r;
			dump::Reader::Event e;
			if (r.open(bad, why)) {
				while (r.next(e, why) && e != dump::Reader::Event::End) {
				}
			}
			return why;
		};
		CHECK(util::writePrivateFile(bad, damaged));
		error = readAll();
		CHECK(error.find("damaged") != std::string::npos || error.find("cut") != std::string::npos);
		// Cut short.
		CHECK(util::writePrivateFile(bad, bytes.substr(0, bytes.size() - 20)));
		error = readAll();
		CHECK(error.find("cut") != std::string::npos || error.find("damaged") != std::string::npos);
		// Another format version.
		std::string later = bytes;
		later[8] = 2;
		CHECK(util::writePrivateFile(bad, later));
		error = readAll();
		CHECK(error.find("format 2") != std::string::npos);
		std::error_code ec;
		std::filesystem::remove(bad, ec);
	}
	std::error_code ec;
	std::filesystem::remove(path, ec);
}

// The network report: every line within the width; colors only when asked.
void testNetworkReport()
{
	app::NetworkFigures f;
	f.now = 1798500000;
	f.sessionStartedAt = f.now - 3725;
	f.lifetime.requests[static_cast<int>(gameside::RequestKind::GetScores)] = 1234567;
	f.lifetime.bytesIn = 2500000000ULL;
	f.session.requests[static_cast<int>(gameside::RequestKind::GetReplay)] = 4000;
	f.session.seconds = 480;
	f.window.requests[static_cast<int>(gameside::RequestKind::GetReplay)] = 300;
	f.window.seconds = 36;
	f.windowCovered = 300;
	gameside::RequestRecord r;
	r.finishedAt = f.now - 1;
	r.seconds = 0.12;
	r.name = "get_replay";
	r.params = {{"replay_id", "5954626"}, {"qt", "0"}};
	r.httpCode = 200;
	r.bytesIn = 1300;
	f.recent = {r};
	pipeline::Upcoming u;
	u.at = f.now + 0.4;
	u.task = "replays";
	u.name = "get_replay";
	u.params = "level 5954627";
	f.next = {u};
	const std::vector<std::string> plain = app::networkReport(f, false, 80);
	const std::vector<std::string> colored = app::networkReport(f, true, 80);
	bool narrow = true, escapes = false, found = false, rate = false;
	for (const std::string& l : plain) {
		narrow = narrow && l.size() <= 79;
		escapes = escapes || l.find('\x1b') != std::string::npos;
		found = found || l.find("level 5954626") != std::string::npos;
		rate = rate || (l.find("get_replay") == 2 && l.find("1.00") != std::string::npos); // 300 in 300 s
	}
	CHECK(narrow && !escapes && found && rate);
	CHECK(plain.size() == colored.size() && colored[0].find('\x1b') != std::string::npos);
	CHECK(app::thousandsOf(1234567) == "1,234,567" && app::thousandsOf(12) == "12");
	CHECK(app::bytesText(512) == "512 B" && app::bytesText(2100) == "2.10 kB" && app::bytesText(2.5e9) == "2.50 GB");
}

} // namespace

int main(int argc, char** argv)
{
	std::setvbuf(stdout, nullptr, _IONBF, 0); // (a crash keeps what came before it)
	if (argc >= 2 && std::strcmp(argv[1], "--echo-args") == 0) {
#ifdef _WIN32
		_setmode(_fileno(stdout), _O_BINARY);
#endif
		for (int i = 2; i < argc; i++) {
			std::printf("[%s]\n", argv[i]);
		}
		return 0;
	}
	if (argc == 3 && std::strcmp(argv[1], "--palette") == 0) {
		// A palette's every colour: swatch, index, colour (for choosing
		// [web.colors] and the decor's colours).
		const int palette = web::paletteIndex(argv[2]);
		if (palette < 0) {
			std::printf("no palette %s\n", argv[2]);
			return 1;
		}
		for (const std::string& swatch : web::swatchNames()) {
			for (int i = 0; i < web::swatchSize(swatch); i++) {
				web::Rgb c;
				web::paletteColour(palette, swatch, i, c);
				std::printf("%s %d %s\n", swatch.c_str(), i, web::cssColour(c).c_str());
			}
		}
		return 0;
	}
	if (argc == 4 && std::strcmp(argv[1], "--players-check") == 0) {
		// A manual check of the players' figures as runs are archived
		// (db/player_stats.h), on a scratch database only: it must be the
		// config's and named on the command line. Archives runs through
		// scores::Keeper, checks, then takes them away again.
		app::Config config;
		std::string error;
		if (!app::loadConfig(argv[2], config, error) || config.database.database != argv[3]) {
			std::printf("%s\n", error.empty() ? "the database named is not the config's" : error.c_str());
			return 1;
		}
		db::ConnectOptions o;
		o.host = config.database.host;
		o.port = config.database.port;
		o.socket = config.database.socket;
		o.user = config.database.user;
		o.password = config.database.password;
		o.database = config.database.database;
		db::Connection c;
		try {
		c.connect(o);
		auto row = [&c](const std::string& id) {
			const db::Row r = c.query("SELECT vanilla_scores, IFNULL(DATE_FORMAT(first_seen, '%Y-%m-%d %H:%i:%s'), ''), "
				"IFNULL(DATE_FORMAT(last_seen, '%Y-%m-%d %H:%i:%s'), ''), userlevel_scores, maps FROM players WHERE id = " + id).at(0);
			return std::vector<std::string>{*r[0], *r[1], *r[2], *r[3], *r[4]};
		};
		// A player with runs, and a level they have none on.
		const std::string player = c.scalar("SELECT id FROM players WHERE vanilla_scores > 0 AND first_seen IS NOT NULL ORDER BY vanilla_scores, id LIMIT 1");
		const std::string level = player.empty() ? std::string() : c.scalar("SELECT MIN(id) FROM levels WHERE id NOT IN "
			"(SELECT level_id FROM level_scores WHERE player_id = " + player + ")");
		if (player.empty() || level.empty()) {
			std::printf("no player with runs, or none with a level free\n");
			return 1;
		}
		const std::string fresh = c.scalar("SELECT MAX(id) + 1 FROM players");
		const uint32_t run = static_cast<uint32_t>(std::stoul(c.scalar("SELECT GREATEST(MAX(id), 3000000000) + 1 FROM level_scores "
			"WHERE id < 1000000000000")));
		const std::vector<std::string> before = row(player);
		scores::Keeper keeper(c, scores::Ngine(""));
		scores::Stats stats;
		auto add = [&](uint32_t id, const std::string& who, scores::Board board = scores::Board::Level, const std::string& on = "") {
			scores::NewRun r;
			r.replayId = id;
			r.playerId = static_cast<uint32_t>(std::stoul(who));
			r.boardId = static_cast<uint32_t>(std::stoul(on.empty() ? level : on));
			keeper.archive(board, {r}, stats);
			return c.scalar(std::string("SELECT DATE_FORMAT(`timestamp`, '%Y-%m-%d %H:%i:%s') FROM ") + scores::boardInfo(board).scores +
				" WHERE id = " + std::to_string(id));
		};
		int failed = 0;
		auto check = [&failed](bool ok, const char* what) {
			std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
			failed += ok ? 0 : 1;
		};
		const std::string t1 = add(run, player);
		const std::vector<std::string> a = row(player);
		check(std::stoull(a[0]) == std::stoull(before[0]) + 1, "a run on a new board: vanilla + 1");
		check(a[1] == before[1] && a[2] == t1 && t1 >= before[2], "first seen kept, last seen the run's time");
		add(run + 1, player);
		check(row(player)[0] == a[0], "a second run on that board: vanilla the same");
		const std::string t3 = add(run + 2, fresh);
		const std::vector<std::string> f = row(fresh);
		check(f[0] == "1" && f[1] == t3 && f[2] == t3 && f[3] == "0" && f[4] == "0",
			"a new player: vanilla 1, first and last seen the run's time");
		// A map of theirs, published long before: counted, and first seen then.
		const std::string map = c.scalar("SELECT GREATEST(COALESCE(MAX(id), 0), 4000000000) + 1 FROM userlevels");
		c.exec("INSERT INTO userlevels (id, name, mode, player_id, fav_count, `timestamp`, updated_at) VALUES (" + map +
			", 'players check', 0, " + fresh + ", 0, '2001-02-03 04:05:06', UTC_TIMESTAMP())");
		db::notePlayerMaps(c, {static_cast<uint32_t>(std::stoul(fresh))});
		const std::vector<std::string> m = row(fresh);
		check(m[4] == "1" && m[1] == "2001-02-03 04:05:06" && m[2] == t3, "a map: maps 1, first seen its time");
		// A userlevel run on it: counted, vanilla the same.
		const uint32_t userRun = static_cast<uint32_t>(std::stoul(c.scalar("SELECT GREATEST(COALESCE(MAX(id), 0), 3000000000) + 1 "
			"FROM userlevel_scores")));
		const std::string t4 = add(userRun, fresh, scores::Board::Userlevel, map);
		const std::vector<std::string> u = row(fresh);
		check(u[3] == "1" && u[0] == "1" && u[2] == t4 && u[1] == m[1], "a userlevel run: userlevel scores 1, last seen its time");
		// Back as it was.
		c.exec("DELETE FROM level_scores WHERE id IN (" + std::to_string(run) + "," + std::to_string(run + 1) + "," +
			std::to_string(run + 2) + ")");
		c.exec("DELETE FROM userlevel_scores WHERE id = " + std::to_string(userRun));
		c.exec("DELETE FROM userlevels WHERE id = " + map);
		c.exec("DELETE FROM players WHERE id = " + fresh);
		db::notePlayerRuns(c, {static_cast<uint32_t>(std::stoul(player))}, "");
		c.exec("UPDATE players SET first_seen = " + (before[1].empty() ? std::string("NULL") : c.quote(before[1])) +
			", last_seen = " + (before[2].empty() ? std::string("NULL") : c.quote(before[2])) + " WHERE id = " + player);
		check(row(player) == before, "the player as before");
		std::printf("player %s, level %s, runs %u..%u: %d failed\n", player.c_str(), level.c_str(), run, run + 2, failed);
		return failed == 0 ? 0 : 1;
		} catch (const std::exception& e) {
			std::printf("players check: %s\n", e.what());
			return 1;
		}
	}
	if (argc == 5 && std::strcmp(argv[1], "--serve") == 0) {
		// For live checks of the pages: the web server alone on a config's
		// database (no pipeline, no Steam), on 127.0.0.1:PORT for SECONDS.
		app::Config config;
		std::string error;
		if (!app::loadConfig(argv[2], config, error)) {
			std::printf("%s\n", error.c_str());
			return 1;
		}
		config.web.address = "127.0.0.1";
		config.web.port = std::atoi(argv[3]);
		web::DatabaseSide side(config);
		web::Pool pool(config, static_cast<size_t>(config.web.threads));
		web::WebServer server(config, side, &pool);
		if (!server.bind(error)) {
			std::printf("%s\n", error.c_str());
			return 1;
		}
		side.start();
		server.start();
		std::printf("serving at %s for %s s\n", server.url().c_str(), argv[4]);
		std::this_thread::sleep_for(std::chrono::seconds(std::atoi(argv[4])));
		server.stop();
		side.stop();
		return 0;
	}
	testNames();
	testUtf8();
	testLevelList();
	testFixture();
	testScores();
	testSeedNames();
	testArchiveFixtures();
	testProcess(argv[0]);
	testScheduler();
	testSchedulerIntervals();
	testFreshReplays();
	testFailurePolicy();
	testAnswers();
	testConfig();
	testTomlEdit();
	testSettings();
	testTraffic();
	testDump();
	testNetworkReport();
	testWeb();
	testSearch();
	testMap();
	testBoardPage();
	testPlayerPage();
	testDecor();
	testGameLog();
	testMaxes();
	testUserlevelList();
	testPlayerList();
	testScoresPage();
	testReplay();
	testScorePage();
	testRankings();
	testScoresBody();
	testSplits();
	testCampaign();
	testSpreads();
	std::printf("%d checks, %d failed\n", checks, failures);
	return failures == 0 ? 0 : 1;
}
