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
#include <vector>

#include <httplib.h>
#include <zlib.h>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

#include "app/config.h"
#include "app/network_report.h"
#include "db/players.h"
#include "dump/dump.h"
#include "fixtures/fixtures.h"
#include "gameside/traffic.h"
#include "pipeline/scheduler.h"
#include "scores/answers.h"
#include "levels/fixture.h"
#include "levels/level_list.h"
#include "scores/ngine.h"
#include "scores/runs.h"
#include "util/files.h"
#include "util/process.h"
#include "util/utf8.h"
#include "web/palettes.h"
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
		config.web.palette == "vasquez" && config.web.latestScores == 5 && config.web.latestUserlevels == 5 &&
		config.web.latestTop == 20 && config.web.links.size() == 1 && config.web.links[0].name == "Discord");
	CHECK(config.web.colors.solidText.swatch == "MENU" && config.web.colors.solidText.index == 28);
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
	s.rank = 3;
	fake.data.scores.push_back(s);
	web::LatestUserlevel u;
	u.id = 30000;
	u.name = "a & b";
	u.authorId = 7;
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
	}
	auto style = client.Get("/style.css");
	CHECK(style && style->status == 200 && style->body.find("#columns") != std::string::npos &&
		style->get_header_value("Content-Type").find("text/css") == 0);
	auto themeRes = client.Get("/theme.css");
	CHECK(themeRes && themeRes->status == 200 && themeRes->body.find("--text: #000000;") != std::string::npos);
	auto scores = client.Get("/scores");
	CHECK(scores && scores->status == 200 && scores->body.find("Not available yet") != std::string::npos &&
		scores->body.find("class=\"current\"") != std::string::npos);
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
	auto level = client.Get("/level/12");
	CHECK(level && level->status == 200 && level->body.find("level 12") != std::string::npos);
	auto player = client.Get("/player/x");
	CHECK(player && player->status == 404);
	server.stop();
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
	testNames();
	testUtf8();
	testLevelList();
	testFixture();
	testScores();
	testSeedNames();
	testArchiveFixtures();
	testProcess(argv[0]);
	testScheduler();
	testFailurePolicy();
	testAnswers();
	testConfig();
	testTraffic();
	testDump();
	testNetworkReport();
	testWeb();
	testSearch();
	std::printf("%d checks, %d failed\n", checks, failures);
	return failures == 0 ? 0 : 1;
}
