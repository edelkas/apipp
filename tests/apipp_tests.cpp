// Unit tests for what the live runs cannot easily reach: the name rules,
// UTF-8 cleaning, the level list parser, the fixture format. No framework:
// each CHECK reports and counts its failure.

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include <zlib.h>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

#include "app/config.h"
#include "db/players.h"
#include "fixtures/fixtures.h"
#include "pipeline/scheduler.h"
#include "scores/answers.h"
#include "levels/fixture.h"
#include "levels/level_list.h"
#include "scores/ngine.h"
#include "scores/runs.h"
#include "util/files.h"
#include "util/process.h"
#include "util/utf8.h"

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
	std::filesystem::remove(file);
}

} // namespace

int main(int argc, char** argv)
{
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
	std::printf("%d checks, %d failed\n", checks, failures);
	return failures == 0 ? 0 : 1;
}
