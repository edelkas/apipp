#include "pipeline.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <utility>
#include <vector>

#include "app/log.h"
#include "db/connection.h"
#include "db/players.h"
#include "db/schema.h"
#include "db/traffic.h"
#include "db/userlevels.h"
#include "gameside/gameside.h"
#include "gameside/traffic.h"
#include "levels/level_list.h"
#include "pipeline/fresh.h"
#include "pipeline/scheduler.h"
#include "scores/answers.h"
#include "scores/ngine.h"
#include "scores/runs.h"
#include "util/daemon.h"

namespace pipeline {

using scores::Board;
using scores::BoardInfo;

namespace {

const int kNewestSource = 10; // query_levels' qt for the newest levels
const char* const kModeNames[] = {"solo", "coop", "race"};
// The server's replay types: 0 levels (and userlevels), 1 episodes, 2 stories.
const char* const kTypeNames[] = {"level", "episode", "story"};
const char* const kReplayTables[] = {"level_replays", "episode_replays", "story_replays"};

const size_t kQueueLimit = 1000;  // answers waiting to be stored; the fetcher waits beyond
const size_t kBatchLimit = 200;   // answers stored together
const double kSummaryEvery = 600; // seconds between the log's summaries
const double kLongestPause = 300; // seconds, after failures in a row
const double kIdleWait = 1.0;     // seconds between looks when nothing is due

// Metadata keys (docs/database.md).
const char* const kKeyCampaign = "pipeline_campaign_next";   // "<board> <id>": the next campaign board
const char* const kKeyUserlevel = "pipeline_userlevel_next"; // the next userlevel board (an id, or above)
const char* const kKeyFresh = "pipeline_fresh_replays";     // new runs' replays waiting ("type:id,...")
const char* const kKeyStartedAt = "pipeline_started_at";
const char* const kKeyPid = "pipeline_pid";
std::string sweepKey(int mode) { return std::string("pipeline_sweep_") + kModeNames[mode] + "_page"; }
std::string replayKey(int type) { return std::string("pipeline_replays_") + kTypeNames[type] + "_next"; }

double seconds()
{
	return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

std::string every(int interval)
{
	return interval < 0 ? "off" : interval == 0 ? "full throttle" : "every " + std::to_string(interval) + " s";
}

std::string thousands(uint64_t n)
{
	std::string digits = std::to_string(n), out;
	for (size_t i = 0; i < digits.size(); i++) {
		if (i != 0 && (digits.size() - i) % 3 == 0) {
			out += ',';
		}
		out += digits[i];
	}
	return out;
}

db::ConnectOptions options(const app::Config& config)
{
	db::ConnectOptions o;
	o.host = config.database.host;
	o.port = config.database.port;
	o.socket = config.database.socket;
	o.user = config.database.user;
	o.password = config.database.password;
	o.database = config.database.database;
	return o;
}

enum class Kind { Levels, Scores, Replay, Cursor };

// A fetched answer, as the processor needs it.
struct Result {
	Kind kind = Kind::Cursor;
	std::string what; // the request, for the log
	// Levels: a page of query_levels.
	int mode = 0;
	int page = 0;
	levels::LevelList list;
	// Scores: a board's global top 20.
	Board board = Board::Level;
	uint32_t boardId = 0;
	std::vector<gameside::Score> rows;
	std::map<int, std::string> names; // whole names by replay id
	// Replay.
	int type = 0;
	uint32_t replayId = 0;
	bool found = false; // false: the server has none by that id
	bool retry = false; // a failed replay asked for again (in failed_replays)
	uint32_t levelId = 0;
	uint32_t playerId = 0;
	std::string data;
	// The task's cursor, saved once the answer is stored.
	std::string cursorKey;
	std::string cursorValue;
};

enum class Task { Newest, Sweep, Campaign, UserlevelScores, Replays };
enum class Outcome { Done, Failed, Idle };

struct TaskState {
	Task task;
	int mode;              // Newest, Sweep: the mode
	uint64_t item = 0;     // the item of the last request (a page, a board index, an id)
	int type = 0;          // Replays: its type
	bool retrying = false; // Replays: the last request retried a failed replay
	bool fresh = false;    // Replays: ... asked for a new run's replay
	bool newest = false;   // UserlevelScores: ... read one of the newest userlevels
	// The replay task has a current item per type (they take turns); the
	// userlevel boards, one in the round and one among the newest.
	int slot() const { return task == Task::Replays ? type : task == Task::UserlevelScores && newest ? 1 : 0; }
};

struct CampaignBoard {
	Board board;
	uint32_t id;
};

std::string label(const CampaignBoard& b)
{
	return std::string(scores::boardInfo(b.board).name) + " " + std::to_string(b.id);
}

bool transportOk(const gameside::Answer& a, std::string& why)
{
	if (!a.completed) {
		why = "no answer";
	} else if (a.transport != 3) {
		why = "the request failed";
	} else if (a.body == "-1337") {
		why = "not authenticated (-1337)";
	} else {
		return true;
	}
	return false;
}

struct Counters {
	uint64_t requests = 0;
	uint64_t failures = 0;
	uint64_t skipped = 0;
	uint64_t pages = 0;
	uint64_t userlevelsAdded = 0;
	uint64_t userlevelsChanged = 0;
	uint64_t boards = 0;
	uint64_t runsAdded = 0;
	uint64_t serverScores = 0;
	uint64_t playersAdded = 0;
	uint64_t replaysAsked = 0;
	uint64_t replaysMissing = 0;
	uint64_t replaysAdded = 0;
	uint64_t orphans = 0;
	uint64_t attached = 0;
	uint64_t simulated = 0;
	uint64_t scored = 0;
	uint64_t unfolded = 0;
	uint64_t notStored = 0;
	uint64_t replaysFailed = 0;  // noted in failed_replays
	uint64_t freshQueued = 0;    // new runs' replays queued
	uint64_t freshAsked = 0;     // ... asked for
	uint64_t newestBoards = 0;   // userlevel boards read among the newest
	uint64_t retries = 0;        // failed replays asked for again
	uint64_t resolved = 0;       // ... answered (the replay, or none by that id)
};

// The fetcher's state as the report reads it (copied after each request).
struct Snapshot {
	Scheduler scheduler;
	std::vector<std::pair<Task, int>> tasks; // each task and its mode
	int sweepPage[3] = {1, 1, 1};
	size_t campaignPos = 0;
	std::vector<uint32_t> userlevelsAhead; // the next userlevel boards, in order
	std::vector<uint32_t> newestAhead;     // ... and the next among the newest
	uint64_t userlevelPicks = 0;
	int newestEvery = 0;
	std::vector<std::pair<int, uint64_t>> freshAhead; // the new runs' replays first in line
	uint64_t replayNext[3] = {0, 0, 0};
	int64_t replayMax[3] = {-1, -1, -1};
	int replayTurn = 0;
	bool retryDue = false;
	bool hasUserlevels = false;
	double pauseUntil = 0;    // steady seconds
	std::string inFlight;     // the task whose request is out ("" none)
	double inFlightSince = 0; // steady seconds
};

const double kTrafficSaveEvery = 60; // seconds between writes of the server figures

double unixSeconds()
{
	return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
}

} // namespace

struct Pipeline::Impl {
	explicit Impl(const app::Config& c) : config(c), ngine(c.general.ngine), keeper(pc, ngine) {}

	app::Config config;
	db::Connection fc; // the fetcher's
	db::Connection pc; // the processor's
	scores::Ngine ngine;
	scores::Keeper keeper;
	int waitMs = 40000;

	// The fetcher's plan and cursors.
	Scheduler scheduler;
	std::vector<TaskState> tasks;
	std::vector<CampaignBoard> campaign;
	size_t campaignPos = 0;
	int sweepPage[3] = {1, 1, 1};
	uint64_t userlevelNext = 0;
	std::atomic<bool> hasUserlevels{false};
	std::atomic<uint64_t> replayNext[3];
	std::atomic<int64_t> replayMax[3]; // the highest replay id known, -1 for none
	int replayTurn = 0;
	FreshReplays fresh;         // new runs' replays, asked for first (the processor adds)
	uint64_t freshSaved = 0;    // fresh.changes() when it was last saved (the processor's)
	uint64_t userlevelPicks = 0; // userlevel boards picked (every userlevel_newest_every-th: a newest one)
	uint64_t newestNext = UINT64_MAX; // the next of the newest userlevels: this id or the first below (MAX: the newest)
	bool newestAheadStale = true; // newestAhead to be read again (newestAheadAt: newestNext then)
	uint64_t newestAheadAt = 0;
	std::vector<uint32_t> newestAhead;
	uint64_t failedCount = 0;   // failed_replays at open()
	uint64_t failedDue = 0;     // ... due for a retry then
	bool retryDue = false;      // a failed replay's retry is due
	double nextRetryCheck = 0;  // when to look again
	FailurePolicy failures{0, 0, kLongestPause};
	double pauseUntil = 0;

	// The processor's.
	std::deque<std::pair<Board, uint32_t>> leftover; // boards with runs not simulated
	uint64_t leftoverRuns = 0;
	uint64_t orphanCount = 0;
	double lastSummary = 0;
	double startedAt = 0;

	// Between the threads.
	mutable std::mutex queueLock;
	std::condition_variable queueSpace; // the fetcher waits for room
	std::condition_variable queueItems; // the processor waits for answers
	std::deque<Result> queue;
	bool fetcherDone = false;
	bool processorDone = false;

	std::mutex wakeLock;
	std::condition_variable wakeUp;
	bool woken = false;

	std::atomic<bool> stopping{false};
	std::atomic<bool> started{false};
	mutable std::mutex failureLock;
	std::string failureText;

	mutable std::mutex countersLock;
	Counters counters;

	// For the report: the fetcher's state, and the server figures saved.
	mutable std::mutex snapshotLock;
	Snapshot snapshot;
	uint64_t aheadFor = UINT64_MAX; // userlevelNext when userlevelsAhead was read
	std::vector<uint32_t> userlevelsAhead;
	mutable std::mutex trafficLock;
	gameside::TrafficTotals savedTraffic; // in metadata
	std::string trafficSince;
	double lastTrafficSave = 0;

	// New intervals, for the fetcher to take (setIntervals).
	std::mutex intervalLock;
	bool intervalsPending = false;
	app::Config::Userlevels pendingUserlevels;
	app::Config::Scores pendingScores;

	std::thread fetcher;
	std::thread processor;

	template <typename F>
	void count(F f)
	{
		std::lock_guard<std::mutex> guard(countersLock);
		f(counters);
	}

	// -- both ---------------------------------------------------------------------

	void wake()
	{
		{
			std::lock_guard<std::mutex> guard(wakeLock);
			woken = true;
		}
		wakeUp.notify_all();
	}

	void fail(const std::string& why)
	{
		{
			std::lock_guard<std::mutex> guard(failureLock);
			if (failureText.empty()) {
				failureText = why;
			}
		}
		APIPP_LOG_ERROR("pipeline: %s; stopping", why.c_str());
		stopping = true;
		wake();
		queueSpace.notify_all();
		queueItems.notify_all();
	}

	// -- open ---------------------------------------------------------------------

	bool open(std::string& error)
	{
		waitMs = (config.server.timeout + 10) * 1000;
		failures = FailurePolicy(config.server.retries, config.server.retryDelay, kLongestPause);
		try {
			fc.connect(options(config));
			db::requireSchema(fc);
			pc.connect(options(config));
			// One pipeline per database: a lock held by the fetcher's
			// connection for as long as it lives.
			if (fc.scalar("SELECT GET_LOCK(" + fc.quote(db::pipelineLockName(config.database.database)) + ", 0)") != "1") {
				error = "another `apipp start` keeps the database " + config.database.database + " up to date already";
				return false;
			}
			loadPlan();
			findLeftover();
			fresh.load(db::metadata(fc, kKeyFresh));
			freshSaved = fresh.changes();
			db::setMetadata(pc, kKeyStartedAt, pc.scalar("SELECT UTC_TIMESTAMP()"));
			db::setMetadata(pc, kKeyPid, std::to_string(util::currentPid()));
			return true;
		} catch (const db::Error& e) {
			error = e.what();
			return false;
		}
	}

	void loadPlan()
	{
		// The campaign's boards with scores: solo levels, solo episodes,
		// co-op levels, co-op episodes, then the stories (race boards have
		// none).
		campaign.clear();
		for (int mode = 0; mode < 2; mode++) {
			for (const db::Row& row : fc.query("SELECT id FROM levels WHERE mode = " + std::to_string(mode) + " ORDER BY id")) {
				campaign.push_back({Board::Level, static_cast<uint32_t>(std::stoul(*row[0]))});
			}
			for (const db::Row& row : fc.query("SELECT id FROM episodes WHERE mode = " + std::to_string(mode) +
					" ORDER BY id")) {
				campaign.push_back({Board::Episode, static_cast<uint32_t>(std::stoul(*row[0]))});
			}
		}
		for (const db::Row& row : fc.query("SELECT id FROM stories ORDER BY id")) {
			campaign.push_back({Board::Story, static_cast<uint32_t>(std::stoul(*row[0]))});
		}
		const std::string next = db::metadata(fc, kKeyCampaign);
		campaignPos = 0;
		for (size_t i = 0; i < campaign.size(); i++) {
			if (label(campaign[i]) == next) {
				campaignPos = i;
			}
		}
		for (int mode = 0; mode < 3; mode++) {
			const std::string page = db::metadata(fc, sweepKey(mode));
			sweepPage[mode] = page.empty() ? 1 : std::max(1, std::atoi(page.c_str()));
		}
		const std::string ul = db::metadata(fc, kKeyUserlevel);
		userlevelNext = ul.empty() ? 0 : std::stoull(ul);
		hasUserlevels = !fc.query("SELECT 1 FROM userlevels LIMIT 1").empty();
		// The highest replay id of each type known: every run's id (but the
		// unfolded ones', above 2^32), and the orphans'.
		const char* const kMaxima[] = {
			"SELECT GREATEST(COALESCE((SELECT MAX(id) FROM level_scores WHERE id < 4294967296), -1),"
			" COALESCE((SELECT MAX(id) FROM userlevel_scores), -1),"
			" COALESCE((SELECT MAX(id) FROM orphan_replays WHERE type = 0), -1))",
			"SELECT GREATEST(COALESCE((SELECT MAX(id) FROM episode_scores), -1),"
			" COALESCE((SELECT MAX(id) FROM orphan_replays WHERE type = 1), -1))",
			"SELECT GREATEST(COALESCE((SELECT MAX(id) FROM story_scores), -1),"
			" COALESCE((SELECT MAX(id) FROM orphan_replays WHERE type = 2), -1))",
		};
		for (int type = 0; type < 3; type++) {
			const std::string cursor = db::metadata(fc, replayKey(type));
			replayNext[type] = cursor.empty() ? 0 : std::stoull(cursor);
			replayMax[type] = std::stoll(fc.scalar(kMaxima[type]));
		}
		orphanCount = std::stoull(pc.scalar("SELECT COUNT(*) FROM orphan_replays"));
		{
			std::lock_guard<std::mutex> guard(trafficLock);
			savedTraffic = db::savedTraffic(fc, trafficSince);
		}
		const std::vector<db::Row> failed = fc.query("SELECT COUNT(*), COALESCE(SUM(next_retry_at <= UTC_TIMESTAMP()), 0) "
			"FROM failed_replays");
		failedCount = std::stoull(*failed[0][0]);
		failedDue = std::stoull(*failed[0][1]);
		retryDue = failedDue > 0 && config.scores.replayRetryInterval >= 0;
		nextRetryCheck = 0;

		// The tasks, in the order ties go.
		const double now = seconds();
		scheduler = Scheduler();
		tasks.clear();
		for (int mode = 0; mode < 3; mode++) {
			scheduler.add(std::string("newest ") + kModeNames[mode], config.userlevels.newestInterval, now);
			tasks.push_back({Task::Newest, mode});
		}
		for (int mode = 0; mode < 3; mode++) {
			scheduler.add(std::string("sweep ") + kModeNames[mode], config.userlevels.sweepInterval, now);
			tasks.push_back({Task::Sweep, mode});
		}
		scheduler.add("campaign boards", config.scores.campaignInterval, now);
		tasks.push_back({Task::Campaign, 0});
		scheduler.add("userlevel boards", config.scores.userlevelInterval, now);
		tasks.push_back({Task::UserlevelScores, 0});
		scheduler.add("replays", config.scores.replayInterval, now);
		tasks.push_back({Task::Replays, 0});
	}

	// The boards with runs that have a replay and no engine (or, episodes and
	// stories, no splits: scores::pendingCondition): simulated when the
	// queue is empty.
	void findLeftover()
	{
		leftover.clear();
		leftoverRuns = 0;
		for (Board board : scores::kSimulationOrder) {
			const BoardInfo& b = scores::boardInfo(board);
			for (const db::Row& row : pc.query(std::string("SELECT s.") + b.column + ", COUNT(*) FROM " + b.replays + " r JOIN " +
					b.scores + " s ON s.id = r.id WHERE " + scores::pendingCondition(board) + " GROUP BY s." + b.column + " ORDER BY 1")) {
				leftover.emplace_back(board, static_cast<uint32_t>(std::stoul(*row[0])));
				leftoverRuns += std::stoull(*row[1]);
			}
		}
	}

	std::string plan() const
	{
		std::string out;
		out += "userlevels: each mode's newest page " + every(config.userlevels.newestInterval) + ", an older page " +
			every(config.userlevels.sweepInterval) + " (next: solo page " + std::to_string(sweepPage[0]) + ", coop page " +
			std::to_string(sweepPage[1]) + ", race page " + std::to_string(sweepPage[2]) + ")\n";
		out += "campaign boards: " + every(config.scores.campaignInterval) + ", " + thousands(campaign.size()) +
			" boards round and round" + (campaign.empty() ? "" : " (next: " + label(campaign[campaignPos]) + ")") + "\n";
		out += "userlevel boards: " + every(config.scores.userlevelInterval) + ", round and round (next: id " +
			std::to_string(userlevelNext) + " or the first above)" + (config.scores.userlevelNewestEvery > 0
				? "; 1 in " + std::to_string(config.scores.userlevelNewestEvery) + " among the newest " +
					thousands(static_cast<uint64_t>(config.scores.userlevelNewestCount))
				: std::string()) + "\n";
		out += "replays: " + every(config.scores.replayInterval) + ", new runs' first" +
			(fresh.size() > 0 ? " (" + thousands(fresh.size()) + " waiting)" : std::string()) +
			", then up to the highest id known; next";
		for (int type = 0; type < 3; type++) {
			out += std::string(type == 0 ? " " : ", ") + kTypeNames[type] + " " + std::to_string(replayNext[type].load()) +
				" (known up to " + std::to_string(replayMax[type].load()) + ")";
		}
		out += "\n";
		if (failedCount > 0) {
			out += thousands(failedCount) + " replays failed every try earlier (failed_replays); " +
				(config.scores.replayRetryInterval < 0
						? std::string("not retried (replay_retry_interval = -1)")
						: thousands(failedDue) + " due again now, each retried " + every(config.scores.replayRetryInterval)) +
				"\n";
		}
		if (!leftover.empty()) {
			out += thousands(leftoverRuns) + " runs with a replay on " + thousands(leftover.size()) +
				" boards are not simulated yet: done when nothing else waits\n";
		}
		return out;
	}

	// -- the fetcher --------------------------------------------------------------

	void sleepFor(double s)
	{
		std::unique_lock<std::mutex> guard(wakeLock);
		wakeUp.wait_for(guard, std::chrono::duration<double>(s), [this] { return stopping.load() || woken; });
		woken = false;
	}

	void push(Result&& r)
	{
		std::unique_lock<std::mutex> guard(queueLock);
		queueSpace.wait(guard, [this] { return queue.size() < kQueueLimit || processorDone; });
		if (processorDone) {
			return;
		}
		queue.push_back(std::move(r));
		guard.unlock();
		queueItems.notify_one();
	}

	void pushCursor(const std::string& key, const std::string& value)
	{
		Result r;
		r.kind = Kind::Cursor;
		r.cursorKey = key;
		r.cursorValue = value;
		push(std::move(r));
	}

	bool hasWork(const TaskState& t) const
	{
		switch (t.task) {
		case Task::Campaign:
			return !campaign.empty();
		case Task::UserlevelScores:
			return hasUserlevels;
		case Task::Replays:
			if (retryDue || fresh.size() > 0) {
				return true;
			}
			for (int type = 0; type < 3; type++) {
				if (static_cast<int64_t>(replayNext[type]) <= replayMax[type]) {
					return true;
				}
			}
			return false;
		default:
			return true;
		}
	}

	// The fetcher's state for the report (on the fetcher's thread). The next
	// userlevel boards are looked up when the cursor moved.
	void publish(const std::string& inFlight, double since)
	{
		if (aheadFor != userlevelNext) {
			aheadFor = userlevelNext;
			userlevelsAhead.clear();
			try {
				const std::string from = std::to_string(userlevelNext);
				for (const char* sql : {"SELECT id FROM userlevels WHERE id >= ", "SELECT id FROM userlevels WHERE id < "}) {
					for (const db::Row& r : fc.query(sql + from + " ORDER BY id LIMIT 8")) {
						if (userlevelsAhead.size() < 8) {
							userlevelsAhead.push_back(static_cast<uint32_t>(std::stoul(*r[0])));
						}
					}
				}
			} catch (const db::Error&) {
				aheadFor = UINT64_MAX; // (the fetcher's own query reports a lost connection)
			}
		}
		if (newestAheadStale || newestAheadAt != newestNext) {
			newestAheadStale = false;
			newestAheadAt = newestNext;
			newestAhead.clear();
			try {
				for (int k = 0; k < 8; k++) {
					const std::string id = newestBoard(newestAhead.empty() ? newestNext
						: newestAhead.back() == 0 ? UINT64_MAX : static_cast<uint64_t>(newestAhead.back()) - 1);
					if (id.empty()) {
						break;
					}
					newestAhead.push_back(static_cast<uint32_t>(std::stoul(id)));
				}
			} catch (const db::Error&) {
				newestAheadStale = true; // (the fetcher's own query reports a lost connection)
			}
		}
		std::lock_guard<std::mutex> guard(snapshotLock);
		snapshot.scheduler = scheduler;
		snapshot.newestAhead = newestAhead;
		snapshot.userlevelPicks = userlevelPicks;
		snapshot.newestEvery = config.scores.userlevelNewestEvery;
		snapshot.freshAhead = fresh.head(8);
		snapshot.tasks.clear();
		for (const TaskState& t : tasks) {
			snapshot.tasks.emplace_back(t.task, t.mode);
		}
		for (int k = 0; k < 3; k++) {
			snapshot.sweepPage[k] = sweepPage[k];
			snapshot.replayNext[k] = replayNext[k];
			snapshot.replayMax[k] = replayMax[k];
		}
		snapshot.campaignPos = campaignPos;
		snapshot.userlevelsAhead = userlevelsAhead;
		snapshot.replayTurn = replayTurn;
		snapshot.retryDue = retryDue;
		snapshot.hasUserlevels = hasUserlevels;
		snapshot.pauseUntil = pauseUntil;
		snapshot.inFlight = inFlight;
		snapshot.inFlightSince = since;
	}

	// A task's interval, as the config has it.
	int intervalOf(const TaskState& t) const
	{
		switch (t.task) {
		case Task::Newest:
			return config.userlevels.newestInterval;
		case Task::Sweep:
			return config.userlevels.sweepInterval;
		case Task::Campaign:
			return config.scores.campaignInterval;
		case Task::UserlevelScores:
			return config.scores.userlevelInterval;
		case Task::Replays:
			return config.scores.replayInterval;
		}
		return -1;
	}

	// The intervals setIntervals left (on the fetcher's thread: the
	// scheduler and these settings are its own).
	void takeIntervals()
	{
		{
			std::lock_guard<std::mutex> guard(intervalLock);
			if (!intervalsPending) {
				return;
			}
			intervalsPending = false;
			config.userlevels.newestInterval = pendingUserlevels.newestInterval;
			config.userlevels.sweepInterval = pendingUserlevels.sweepInterval;
			config.scores.campaignInterval = pendingScores.campaignInterval;
			config.scores.userlevelInterval = pendingScores.userlevelInterval;
			config.scores.userlevelNewestEvery = pendingScores.userlevelNewestEvery;
			config.scores.userlevelNewestCount = pendingScores.userlevelNewestCount;
			config.scores.replayInterval = pendingScores.replayInterval;
			config.scores.replayRetryInterval = pendingScores.replayRetryInterval;
		}
		const double now = seconds();
		for (size_t i = 0; i < tasks.size(); i++) {
			scheduler.setInterval(static_cast<int>(i), intervalOf(tasks[i]), now);
		}
		if (config.scores.replayRetryInterval < 0) {
			retryDue = false;
		} else {
			nextRetryCheck = 0; // (looked at again now)
		}
		newestAheadStale = true; // (the newest userlevels' window may have changed)
		APIPP_LOG_INFO("pipeline: new intervals: userlevels newest %s, sweep %s; campaign boards %s; userlevel boards %s "
			"(1 in %d among the newest %d); replays %s; failed replays retried %s",
			every(config.userlevels.newestInterval).c_str(), every(config.userlevels.sweepInterval).c_str(),
			every(config.scores.campaignInterval).c_str(), every(config.scores.userlevelInterval).c_str(),
			config.scores.userlevelNewestEvery, config.scores.userlevelNewestCount, every(config.scores.replayInterval).c_str(),
			every(config.scores.replayRetryInterval).c_str());
	}

	void fetchLoop()
	{
		db::ThreadScope scope;
		while (!stopping) {
			takeIntervals();
			publish(std::string(), 0);
			const double now = seconds();
			if (now < pauseUntil) {
				sleepFor(pauseUntil - now);
				continue;
			}
			// Whether a failed replay is due again (looked at once a minute).
			if (config.scores.replayRetryInterval >= 0 && now >= nextRetryCheck) {
				nextRetryCheck = now + 60;
				try {
					retryDue = !fc.query("SELECT 1 FROM failed_replays WHERE next_retry_at <= UTC_TIMESTAMP() LIMIT 1")
						.empty();
				} catch (const db::Error& e) {
					if (db::connectionLost(e)) {
						fail(std::string("the database: ") + e.what());
						break;
					}
					APIPP_LOG_ERROR("failed replays: %s", e.what());
				}
			}
			std::vector<bool> work(tasks.size());
			for (size_t i = 0; i < tasks.size(); i++) {
				work[i] = hasWork(tasks[i]);
			}
			double wait = 0;
			const int i = scheduler.pick(now, work, wait);
			if (i < 0) {
				sleepFor(wait < 0 ? kIdleWait : std::min(wait, kIdleWait));
				continue;
			}
			TaskState& t = tasks[static_cast<size_t>(i)];
			publish(scheduler.name(i), now);
			std::string what, why;
			Outcome outcome = Outcome::Failed;
			try {
				outcome = run(t, what, why);
			} catch (const db::Error& e) {
				if (db::connectionLost(e)) {
					fail(std::string("the database: ") + e.what());
					break;
				}
				why = e.what();
			}
			if (outcome == Outcome::Idle) {
				continue;
			}
			const double finished = seconds();
			APIPP_LOG_DEBUG("%s (%s): %.0f ms, %.1f s late", what.c_str(), scheduler.name(i).c_str(),
				(finished - now) * 1000, now - scheduler.due(i));
			scheduler.ran(i, now, finished);
			// The item's key: the task, and for replays the type (each type
			// has its own current id); retries of failed replays apart.
			const int key = t.retrying ? 1000 + t.type : t.fresh ? 2000 + t.type : i * 3 + t.slot();
			if (outcome == Outcome::Done) {
				failures.succeeded(key, finished);
				continue;
			}
			count([](Counters& c) { c.failures++; });
			APIPP_LOG_WARNING("%s: %s", what.c_str(), why.c_str());
			// (A retry that fails again was noted in failed_replays and is
			// asked for at its next turn: nothing to pass over.)
			if (failures.failed(key, finished) && !t.retrying) {
				APIPP_LOG_WARNING("%s: passed over after %d tries", what.c_str(), config.server.retries + 1);
				count([](Counters& c) { c.skipped++; });
				skip(t, why);
			}
			pauseUntil = failures.pauseUntil();
		}
		{
			std::lock_guard<std::mutex> guard(queueLock);
			fetcherDone = true;
		}
		queueItems.notify_all();
	}

	Outcome run(TaskState& t, std::string& what, std::string& why)
	{
		switch (t.task) {
		case Task::Newest:
			return fetchPage(t, t.mode, 0, what, why);
		case Task::Sweep:
			return fetchPage(t, t.mode, sweepPage[t.mode], what, why);
		case Task::Campaign:
			return fetchCampaign(t, what, why);
		case Task::UserlevelScores:
			return fetchUserlevel(t, what, why);
		case Task::Replays:
			return fetchReplay(t, what, why);
		}
		return Outcome::Idle;
	}

	// When the next retry of a failed replay is due, as SQL.
	std::string nextRetrySql() const
	{
		return config.scores.replayRetryInterval < 0 ? std::string("NULL")
			: "UTC_TIMESTAMP() + INTERVAL " + std::to_string(config.scores.replayRetryInterval) + " SECOND";
	}

	void skip(TaskState& t, const std::string& why)
	{
		switch (t.task) {
		case Task::Newest:
			break;
		case Task::Sweep:
			sweepPage[t.mode] = static_cast<int>(t.item) + 1;
			pushCursor(sweepKey(t.mode), std::to_string(sweepPage[t.mode]));
			break;
		case Task::Campaign:
			campaignPos = (static_cast<size_t>(t.item) + 1) % campaign.size();
			pushCursor(kKeyCampaign, label(campaign[campaignPos]));
			break;
		case Task::UserlevelScores:
			if (t.newest) {
				newestNext = t.item == 0 ? UINT64_MAX : t.item - 1; // (the round's cursor stays)
				break;
			}
			userlevelNext = t.item + 1;
			pushCursor(kKeyUserlevel, std::to_string(userlevelNext));
			break;
		case Task::Replays:
			// Noted, to be asked for again (the sweep only goes up).
			try {
				fc.exec("INSERT INTO failed_replays (type, id, failures, first_failed_at, last_failed_at, next_retry_at, "
					"last_error) VALUES (" + std::to_string(t.type) + "," + std::to_string(t.item) + "," +
					std::to_string(config.server.retries + 1) + ", UTC_TIMESTAMP(), UTC_TIMESTAMP(), " + nextRetrySql() + "," +
					fc.quote(why.substr(0, 255)) + ") AS new ON DUPLICATE KEY UPDATE failures = failed_replays.failures + "
					"new.failures, last_failed_at = new.last_failed_at, next_retry_at = new.next_retry_at, "
					"last_error = new.last_error");
				count([](Counters& c) { c.replaysFailed++; });
			} catch (const db::Error& e) {
				APIPP_LOG_ERROR("get_replay %s %llu: not noted in failed_replays: %s", kTypeNames[t.type],
					static_cast<unsigned long long>(t.item), e.what());
			}
			if (t.fresh) {
				fresh.drop({t.type, t.item}); // (the sweep's cursor stays)
				break;
			}
			replayNext[t.type] = t.item + 1;
			pushCursor(replayKey(t.type), std::to_string(t.item + 1));
			break;
		}
	}

	Outcome fetchPage(TaskState& t, int mode, int page, std::string& what, std::string& why)
	{
		what = std::string("query_levels ") + kModeNames[mode] + " page " + std::to_string(page);
		t.item = static_cast<uint64_t>(page);
		count([](Counters& c) { c.requests++; });
		const gameside::Answer a = gameside::queryUserLevels(mode, kNewestSource, 0, 0xffffffffu, page, waitMs);
		Result r;
		if (!transportOk(a, why) || !levels::parseLevelList(a.body, r.list, why)) {
			return Outcome::Failed;
		}
		if (r.list.mode != static_cast<uint32_t>(mode) || r.list.page != page || r.list.source != kNewestSource) {
			why = "the list is for another mode, page or source";
			return Outcome::Failed;
		}
		r.kind = Kind::Levels;
		r.what = what;
		r.mode = mode;
		r.page = page;
		if (t.task == Task::Sweep) {
			if (r.list.count == 0) {
				// Past the last page: round again from page 1 (page 0 is the
				// newest task's).
				APIPP_LOG_INFO("userlevels: the %s sweep passed the last page (%d); back to page 1", kModeNames[mode],
					page - 1);
				sweepPage[mode] = 1;
				r.kind = Kind::Cursor;
			} else {
				sweepPage[mode] = page + 1;
			}
			r.cursorKey = sweepKey(mode);
			r.cursorValue = std::to_string(sweepPage[mode]);
		}
		push(std::move(r));
		return Outcome::Done;
	}

	// A board's global top 20: the rows, or an empty board.
	bool readScores(const gameside::Answer& a, int levelType, uint32_t id, Result& r, std::string& why)
	{
		if (!transportOk(a, why)) {
			return false;
		}
		if (scores::emptyBoard(a.body, levelType, id)) {
			r.rows.clear();
			return true;
		}
		if (a.status != 0) {
			why = "the game did not read it (status " + std::to_string(a.status) + ")";
		} else if (a.scores.levelType != levelType || a.scores.id != static_cast<int>(id) || a.scores.queryType != 0) {
			why = "the board is another one";
		} else {
			r.rows = a.scores.rows;
			r.names = scores::fullNames(a.body);
			return true;
		}
		return false;
	}

	Outcome fetchScores(Board board, uint32_t id, std::string& what, std::string& why, Result& r)
	{
		const BoardInfo& b = scores::boardInfo(board);
		what = std::string("get_scores ") + b.name + " " + std::to_string(id);
		count([](Counters& c) { c.requests++; });
		const gameside::Answer a = gameside::getHighScores(id, b.levelType, 0, waitMs);
		if (!readScores(a, b.levelType, id, r, why)) {
			return Outcome::Failed;
		}
		if (a.readByApipp) {
			APIPP_LOG_INFO("%s: the game's JSON reader rejected it (a name ending in a backslash or a quote?): read by apipp",
				what.c_str());
		}
		r.kind = Kind::Scores;
		r.what = what;
		r.board = board;
		r.boardId = id;
		return Outcome::Done;
	}

	Outcome fetchCampaign(TaskState& t, std::string& what, std::string& why)
	{
		const CampaignBoard& cb = campaign[campaignPos];
		t.item = campaignPos;
		Result r;
		const Outcome o = fetchScores(cb.board, cb.id, what, why, r);
		if (o != Outcome::Done) {
			return o;
		}
		campaignPos = (campaignPos + 1) % campaign.size();
		if (campaignPos == 0) {
			APIPP_LOG_INFO("campaign boards: all %zu read; round again", campaign.size());
		}
		r.cursorKey = kKeyCampaign;
		r.cursorValue = label(campaign[campaignPos]);
		push(std::move(r));
		return o;
	}

	// Among the newest userlevels ([scores] userlevel_newest_count), the one
	// at `from` or the first below; past the window's end, the newest again
	// ("" when there are no userlevels).
	std::string newestBoard(uint64_t from)
	{
		const std::string lowest = fc.scalar("SELECT MIN(id) FROM (SELECT id FROM userlevels ORDER BY id DESC LIMIT " +
			std::to_string(std::max(1, config.scores.userlevelNewestCount)) + ") x");
		if (lowest.empty()) {
			return "";
		}
		std::string id = from == UINT64_MAX ? std::string()
			: fc.scalar("SELECT MAX(id) FROM userlevels WHERE id <= " + std::to_string(from) + " AND id >= " + lowest);
		return id.empty() ? fc.scalar("SELECT MAX(id) FROM userlevels") : id;
	}

	Outcome fetchUserlevel(TaskState& t, std::string& what, std::string& why)
	{
		t.newest = false;
		userlevelPicks++;
		// One read in userlevel_newest_every goes to the newest userlevels,
		// from the newest down (most runs come in on those), with a cursor
		// of its own: the round's goes on as it was.
		if (newestTurn(userlevelPicks, config.scores.userlevelNewestEvery)) {
			const std::string newest = newestBoard(newestNext);
			if (!newest.empty()) {
				const uint32_t uid = static_cast<uint32_t>(std::stoul(newest));
				t.item = uid;
				t.newest = true;
				Result r;
				const Outcome o = fetchScores(Board::Userlevel, uid, what, why, r);
				what += " (one of the newest)";
				r.what = what;
				if (o != Outcome::Done) {
					return o;
				}
				newestNext = uid == 0 ? UINT64_MAX : static_cast<uint64_t>(uid) - 1;
				count([](Counters& c) { c.newestBoards++; });
				push(std::move(r)); // (no cursor: the round's stays)
				return o;
			}
		}
		std::string id = fc.scalar("SELECT MIN(id) FROM userlevels WHERE id >= " + std::to_string(userlevelNext));
		if (id.empty()) {
			id = fc.scalar("SELECT MIN(id) FROM userlevels");
			if (id.empty()) {
				return Outcome::Idle;
			}
			if (userlevelNext != 0) {
				APIPP_LOG_INFO("userlevel boards: past the last userlevel; round again");
			}
		}
		const uint32_t uid = static_cast<uint32_t>(std::stoul(id));
		t.item = uid;
		Result r;
		const Outcome o = fetchScores(Board::Userlevel, uid, what, why, r);
		if (o != Outcome::Done) {
			return o;
		}
		userlevelNext = static_cast<uint64_t>(uid) + 1;
		r.cursorKey = kKeyUserlevel;
		r.cursorValue = std::to_string(userlevelNext);
		push(std::move(r));
		return o;
	}

	// The first id from `from` up whose replay is not archived (in its
	// replays table or the orphans).
	uint64_t nextUnarchived(int type, uint64_t from)
	{
		const std::string table = kReplayTables[type];
		uint64_t id = from;
		for (int guard = 0; guard < 100000; guard++) {
			const std::string n = std::to_string(id);
			if (!fc.query("SELECT 1 FROM " + table + " WHERE id = " + n).empty()) {
				// The end of the run of archived ids from here.
				const std::string end = fc.scalar("SELECT a.id + 1 FROM " + table + " a LEFT JOIN " + table +
					" b ON b.id = a.id + 1 WHERE a.id >= " + n + " AND b.id IS NULL ORDER BY a.id LIMIT 1");
				id = end.empty() ? id + 1 : std::max(id + 1, static_cast<uint64_t>(std::stoull(end)));
			} else if (!fc.query("SELECT 1 FROM orphan_replays WHERE type = " + std::to_string(type) + " AND id = " + n)
					.empty()) {
				id++;
			} else {
				return id;
			}
		}
		return id;
	}

	// One get_replay: the replay, or none by that id (true), or a failure.
	bool askReplay(int type, uint64_t id, Result& r, std::string& why)
	{
		count([](Counters& c) {
			c.requests++;
			c.replaysAsked++;
		});
		const gameside::Answer a = gameside::getReplay(static_cast<unsigned int>(id), type, waitMs);
		if (!transportOk(a, why)) {
			return false;
		}
		r.kind = Kind::Replay;
		r.type = type;
		r.replayId = static_cast<uint32_t>(id);
		if (a.body.empty()) {
			r.found = false; // the server has no replay by that id
		} else if (a.replay.matched && !a.replay.data.empty() && a.replay.replayId == id && a.replay.levelId >= 0 &&
			a.replay.playerId >= 0) {
			r.found = true;
			r.levelId = static_cast<uint32_t>(a.replay.levelId);
			r.playerId = static_cast<uint32_t>(a.replay.playerId);
			r.data = a.replay.data;
		} else {
			why = "not the replay asked for (" + std::to_string(a.body.size()) + " bytes)";
			return false;
		}
		return true;
	}

	// A failed replay asked for again. It is claimed first (its next retry
	// set), so it is not picked twice; an answer removes it (the processor),
	// a failure counts in the row.
	Outcome retryReplay(TaskState& t, std::string& what, std::string& why)
	{
		const std::vector<db::Row> due = fc.query("SELECT type, id FROM failed_replays WHERE next_retry_at <= "
			"UTC_TIMESTAMP() ORDER BY next_retry_at, type, id LIMIT 1");
		if (due.empty()) {
			retryDue = false;
			return Outcome::Idle;
		}
		const int type = std::atoi(due[0][0]->c_str());
		const uint64_t id = std::stoull(*due[0][1]);
		const std::string where = " WHERE type = " + std::to_string(type) + " AND id = " + std::to_string(id);
		if (nextUnarchived(type, id) != id) {
			// Archived since (seeded, say): nothing to ask for.
			fc.exec("DELETE FROM failed_replays" + where);
			APIPP_LOG_INFO("get_replay %s %llu: archived since; out of failed_replays", kTypeNames[type],
				static_cast<unsigned long long>(id));
			return Outcome::Idle;
		}
		fc.exec("UPDATE failed_replays SET next_retry_at = " + nextRetrySql() + where);
		t.retrying = true;
		t.item = id;
		t.type = type;
		what = std::string("get_replay ") + kTypeNames[type] + " " + std::to_string(id) + " (a retry)";
		count([](Counters& c) { c.retries++; });
		Result r;
		if (!askReplay(type, id, r, why)) {
			fc.exec("UPDATE failed_replays SET failures = failures + 1, last_failed_at = UTC_TIMESTAMP(), last_error = " +
				fc.quote(why.substr(0, 255)) + where);
			return Outcome::Failed;
		}
		r.what = what;
		r.retry = true; // no cursor: the sweep is elsewhere
		push(std::move(r));
		return Outcome::Done;
	}

	Outcome fetchReplay(TaskState& t, std::string& what, std::string& why)
	{
		t.retrying = false;
		t.fresh = false;
		// New runs' replays go first (get_scores just archived those runs).
		FreshReplays::Item next;
		while (fresh.front(next)) {
			if (nextUnarchived(next.first, next.second) != next.second) {
				fresh.drop(next); // archived since (the sweep, a retry)
				continue;
			}
			t.fresh = true;
			t.type = next.first;
			t.item = next.second;
			what = std::string("get_replay ") + kTypeNames[next.first] + " " + std::to_string(next.second) + " (a new run's)";
			count([](Counters& c) { c.freshAsked++; });
			Result r;
			if (!askReplay(next.first, next.second, r, why)) {
				return Outcome::Failed; // (asked for again at the next turn)
			}
			r.what = what;
			fresh.drop(next);
			push(std::move(r)); // (no cursor: the sweep's stays)
			return Outcome::Done;
		}
		// Failed replays whose retry is due go next.
		if (retryDue) {
			const Outcome o = retryReplay(t, what, why);
			if (o != Outcome::Idle) {
				return o;
			}
			t.retrying = false;
		}
		// The types take turns, among those with ids left to ask for.
		int type = -1;
		for (int k = 0; k < 3; k++) {
			const int candidate = (replayTurn + k) % 3;
			if (static_cast<int64_t>(replayNext[candidate]) <= replayMax[candidate]) {
				type = candidate;
				break;
			}
		}
		if (type < 0) {
			return Outcome::Idle;
		}
		const uint64_t id = nextUnarchived(type, replayNext[type]);
		if (id != replayNext[type]) {
			replayNext[type] = id; // archived already: passed over without a request
			pushCursor(replayKey(type), std::to_string(id));
		}
		if (static_cast<int64_t>(id) > replayMax[type]) {
			return Outcome::Idle;
		}
		replayTurn = (type + 1) % 3;
		t.item = id;
		t.type = type;
		what = std::string("get_replay ") + kTypeNames[type] + " " + std::to_string(id);
		Result r;
		if (!askReplay(type, id, r, why)) {
			return Outcome::Failed;
		}
		r.what = what;
		replayNext[type] = id + 1;
		r.cursorKey = replayKey(type);
		r.cursorValue = std::to_string(id + 1);
		push(std::move(r));
		return Outcome::Done;
	}

	// -- the processor ------------------------------------------------------------

	void raiseReplayMax(int type, int64_t id)
	{
		int64_t was = replayMax[type];
		while (id > was && !replayMax[type].compare_exchange_weak(was, id)) {
		}
		if (id > was) {
			APIPP_LOG_INFO("replays: %s ids known up to %lld (were %lld)", kTypeNames[type], static_cast<long long>(id),
				static_cast<long long>(was));
			wake();
		}
	}

	bool boardExists(Board board, uint32_t id)
	{
		return !pc.query(std::string("SELECT 1 FROM ") + scores::boardInfo(board).boards + " WHERE id = " + std::to_string(id))
			.empty();
	}

	// Returns whether userlevels were added.
	bool storeLevels(const Result& r)
	{
		db::PageStats stats;
		db::Transaction t(pc);
		db::storeLevelList(pc, r.list, config.userlevels.firstId, stats);
		t.commit();
		count([&](Counters& c) {
			c.pages++;
			c.userlevelsAdded += static_cast<uint64_t>(stats.added);
			c.userlevelsChanged += static_cast<uint64_t>(stats.changed);
			c.playersAdded += static_cast<uint64_t>(stats.names.added);
		});
		if (stats.added > 0) {
			hasUserlevels = true;
			APIPP_LOG_INFO("userlevels: %s page %d: %d new, %d changed", kModeNames[r.mode], r.page, stats.added,
				stats.changed);
		} else {
			APIPP_LOG_DEBUG("userlevels: %s page %d: %d changed, %d unchanged", kModeNames[r.mode], r.page, stats.changed,
				stats.unchanged);
		}
		return stats.added > 0;
	}

	void storeScores(const Result& r, std::set<std::pair<Board, uint32_t>>& refresh)
	{
		const BoardInfo& b = scores::boardInfo(r.board);
		std::vector<db::SeenName> seen;
		std::vector<scores::NewRun> runs;
		int64_t highest = -1;
		for (const gameside::Score& row : r.rows) {
			if (row.replayId < 0 || row.userId < 0) {
				continue;
			}
			db::SeenName s;
			s.playerId = static_cast<uint32_t>(row.userId);
			auto it = r.names.find(row.replayId);
			s.raw = it != r.names.end() ? it->second : row.name;
			s.fromLevelList = it == r.names.end(); // the game's 16 bytes: possibly cut
			seen.push_back(s);
			scores::NewRun run;
			run.replayId = static_cast<uint32_t>(row.replayId);
			run.playerId = static_cast<uint32_t>(row.userId);
			run.boardId = r.boardId;
			run.ogScore = scores::serverScore(row.score);
			runs.push_back(run);
			highest = std::max<int64_t>(highest, row.replayId);
		}
		db::NameStats names;
		{
			db::Transaction t(pc);
			db::recordNames(pc, seen, names);
			t.commit();
		}
		scores::Stats stats;
		const std::vector<uint32_t> added = keeper.archive(r.board, runs, stats); // the new runs, no replays yet
		// Their replays, asked for before the sweep's next ids.
		std::vector<FreshReplays::Item> items;
		for (uint32_t id : added) {
			items.emplace_back(b.levelType, id);
		}
		const size_t queued = fresh.add(items);
		if (queued > 0) {
			count([&](Counters& c) { c.freshQueued += queued; });
			wake();
		}
		// Runs first seen through get_replay get the server's score.
		uint64_t serverScores = 0;
		{
			db::Transaction t(pc);
			for (const scores::NewRun& run : runs) {
				serverScores += pc.exec(std::string("UPDATE ") + b.scores + " SET og_score = " + std::to_string(*run.ogScore) +
					" WHERE id = " + std::to_string(run.replayId) + " AND og_score IS NULL");
			}
			t.commit();
		}
		if (stats.archived > 0 || serverScores > 0) {
			refresh.insert({r.board, r.boardId});
		}
		if (stats.archived > 0) {
			APIPP_LOG_INFO("%s: %d new runs", r.what.c_str(), stats.archived);
		}
		count([&](Counters& c) {
			c.boards++;
			c.runsAdded += static_cast<uint64_t>(stats.archived);
			c.serverScores += serverScores;
			c.playersAdded += static_cast<uint64_t>(names.added + stats.players);
		});
		if (highest >= 0) {
			raiseReplayMax(b.levelType, highest);
		}
	}

	// A failed replay's retry answered: out of failed_replays.
	void resolveFailed(const Result& r)
	{
		if (pc.exec("DELETE FROM failed_replays WHERE type = " + std::to_string(r.type) + " AND id = " +
				std::to_string(r.replayId)) > 0) {
			count([](Counters& c) { c.resolved++; });
			APIPP_LOG_INFO("%s: answered (%s); out of failed_replays", r.what.c_str(),
				r.found ? "the replay" : "none by that id");
		}
	}

	void storeReplay(const Result& r, std::set<std::pair<Board, uint32_t>>& simulate)
	{
		if (!r.found) {
			count([](Counters& c) { c.replaysMissing++; });
			return;
		}
		Board board = r.type == 1 ? Board::Episode : r.type == 2 ? Board::Story
			: r.levelId < config.userlevels.firstId ? Board::Level : Board::Userlevel;
		if (!boardExists(board, r.levelId)) {
			// A board we do not have (a userlevel deleted before it was
			// listed): kept apart until it turns up.
			pc.exec("INSERT IGNORE INTO orphan_replays (type, id, board_id, player_id, data, `timestamp`) VALUES (" +
				std::to_string(r.type) + "," + std::to_string(r.replayId) + "," + std::to_string(r.levelId) + "," +
				std::to_string(r.playerId) + "," + db::Connection::blob(r.data) + ", UTC_TIMESTAMP())");
			orphanCount++;
			count([](Counters& c) { c.orphans++; });
			APIPP_LOG_INFO("%s: its %s %u is not in the database; kept in orphan_replays", r.what.c_str(),
				scores::boardInfo(board).name, r.levelId);
			return;
		}
		archiveReplay(board, r.replayId, r.levelId, r.playerId, r.data, r.what);
		simulate.insert({board, r.levelId});
	}

	// A replay with its run: the run added (no server score) if it is new.
	void archiveReplay(Board board, uint32_t replayId, uint32_t boardId, uint32_t playerId, const std::string& data,
		const std::string& what)
	{
		const BoardInfo& b = scores::boardInfo(board);
		scores::Stats stats;
		const std::vector<db::Row> known = pc.query(std::string("SELECT player_id, ") + b.column + " FROM " + b.scores +
			" WHERE id = " + std::to_string(replayId));
		if (known.empty()) {
			scores::NewRun run;
			run.replayId = replayId;
			run.playerId = playerId;
			run.boardId = boardId;
			run.replay = data;
			keeper.archive(board, {run}, stats);
		} else {
			if (*known[0][0] != std::to_string(playerId) || *known[0][1] != std::to_string(boardId)) {
				APIPP_LOG_WARNING("%s: the replay is player %u's on %s %u, the run player %s's on %s %s", what.c_str(),
					playerId, b.name, boardId, known[0][0]->c_str(), b.name, known[0][1]->c_str());
			}
			stats.replays += static_cast<int>(pc.exec(std::string("INSERT IGNORE INTO ") + b.replays + " (id, data) VALUES (" +
				std::to_string(replayId) + "," + db::Connection::blob(data) + ")"));
		}
		APIPP_LOG_DEBUG("%s: archived (%s %u, player %u, %zu bytes)", what.c_str(), b.name, boardId, playerId, data.size());
		count([&](Counters& c) {
			c.replaysAdded += static_cast<uint64_t>(stats.replays);
			c.runsAdded += static_cast<uint64_t>(stats.archived);
			c.playersAdded += static_cast<uint64_t>(stats.players);
		});
	}

	// Orphans whose userlevel turned up: their runs and replays stored.
	void attachOrphans(std::set<std::pair<Board, uint32_t>>& simulate)
	{
		for (const db::Row& row : pc.query("SELECT o.id, o.board_id, o.player_id, o.data FROM orphan_replays o "
				"JOIN userlevels u ON u.id = o.board_id WHERE o.type = 0")) {
			const uint32_t id = static_cast<uint32_t>(std::stoul(*row[0]));
			const uint32_t board = static_cast<uint32_t>(std::stoul(*row[1]));
			archiveReplay(Board::Userlevel, id, board, static_cast<uint32_t>(std::stoul(*row[2])), row[3].value_or(""),
				"orphan replay " + std::to_string(id));
			pc.exec("DELETE FROM orphan_replays WHERE type = 0 AND id = " + std::to_string(id));
			simulate.insert({Board::Userlevel, board});
			orphanCount--;
			count([](Counters& c) { c.attached++; });
			APIPP_LOG_INFO("orphan replay %u: its userlevel %u turned up; stored", id, board);
		}
	}

	void countSimulation(const scores::Stats& s)
	{
		count([&](Counters& c) {
			c.simulated += static_cast<uint64_t>(s.simulated);
			c.scored += static_cast<uint64_t>(s.scored);
			c.unfolded += static_cast<uint64_t>(s.unfolded);
		});
	}

	void incorporate(std::vector<Result>& batch)
	{
		std::set<std::pair<Board, uint32_t>> simulate; // boards with new replays
		std::set<std::pair<Board, uint32_t>> refresh;  // boards with new runs or server scores
		std::map<std::string, std::string> cursors;
		bool userlevelsAdded = false;
		for (const Result& r : batch) {
			try {
				switch (r.kind) {
				case Kind::Levels:
					userlevelsAdded = storeLevels(r) || userlevelsAdded;
					break;
				case Kind::Scores:
					storeScores(r, refresh);
					break;
				case Kind::Replay:
					storeReplay(r, simulate);
					if (r.retry) {
						resolveFailed(r); // (after the replay is stored)
					}
					break;
				case Kind::Cursor:
					break;
				}
			} catch (const db::Error& e) {
				if (db::connectionLost(e)) {
					throw;
				}
				APIPP_LOG_ERROR("%s: not stored: %s", r.what.c_str(), e.what());
				count([](Counters& c) { c.notStored++; });
			}
			if (!r.cursorKey.empty()) {
				cursors[r.cursorKey] = r.cursorValue; // a task's answers come in order: the last is the furthest
			}
		}
		if (userlevelsAdded && orphanCount > 0) {
			attachOrphans(simulate);
		}
		// The boards with new replays, levels first (docs/scores.md): each
		// simulated once, then brought up to date.
		for (Board board : scores::kSimulationOrder) {
			for (const auto& s : simulate) {
				if (s.first != board) {
					continue;
				}
				scores::Stats stats;
				std::string error;
				try {
					if (keeper.simulateBoard(board, s.second, keeper.pendingRuns(board, s.second), stats, error)) {
						refresh.erase(s);
					} else {
						APIPP_LOG_WARNING("simulate: %s", error.c_str());
					}
				} catch (const db::Error& e) {
					if (db::connectionLost(e)) {
						throw;
					}
					APIPP_LOG_ERROR("simulate %s %u: %s", scores::boardInfo(board).name, s.second, e.what());
				}
				countSimulation(stats);
			}
		}
		for (const auto& b : refresh) {
			db::Transaction t(pc);
			keeper.refreshBoard(b.first, b.second);
			t.commit();
		}
		// The new runs' replays waiting, when that changed (a restart keeps
		// them).
		if (fresh.changes() != freshSaved) {
			freshSaved = fresh.changes();
			cursors[kKeyFresh] = fresh.save();
		}
		// The cursors last: what they point past is stored.
		if (!cursors.empty()) {
			db::Transaction t(pc);
			for (const auto& c : cursors) {
				db::setMetadata(pc, c.first, c.second);
			}
			t.commit();
		}
	}

	void simulateLeftover()
	{
		const std::pair<Board, uint32_t> board = leftover.front();
		leftover.pop_front();
		scores::Stats stats;
		std::string error;
		if (!keeper.simulateBoard(board.first, board.second, keeper.pendingRuns(board.first, board.second), stats, error)) {
			APIPP_LOG_WARNING("simulate: %s", error.c_str());
		}
		countSimulation(stats);
		if (leftover.empty()) {
			APIPP_LOG_INFO("pipeline: the runs left unsimulated at the start are simulated");
		}
	}

	// The server figures not saved yet, into metadata (on the processor's
	// thread). A failure leaves them for the next save.
	void saveTrafficNow()
	{
		lastTrafficSave = seconds();
		try {
			const gameside::TrafficTotals t = db::saveTraffic(pc);
			std::lock_guard<std::mutex> guard(trafficLock);
			savedTraffic.add(t);
			if (trafficSince.empty() && t.total() > 0) {
				trafficSince = pc.scalar("SELECT `value` FROM metadata WHERE `key` = 'server_traffic_since'");
			}
		} catch (const db::Error& e) {
			APIPP_LOG_WARNING("server figures: not saved this time: %s", e.what());
		}
	}

	void processLoop()
	{
		db::ThreadScope scope;
		for (;;) {
			std::vector<Result> batch;
			{
				std::unique_lock<std::mutex> guard(queueLock);
				const auto timeout = leftover.empty() ? std::chrono::milliseconds(1000) : std::chrono::milliseconds(0);
				queueItems.wait_for(guard, timeout, [this] { return !queue.empty() || fetcherDone; });
				while (!queue.empty() && batch.size() < kBatchLimit) {
					batch.push_back(std::move(queue.front()));
					queue.pop_front();
				}
				if (batch.empty() && fetcherDone) {
					break;
				}
			}
			queueSpace.notify_all();
			try {
				if (!batch.empty()) {
					incorporate(batch);
				} else if (!leftover.empty() && !stopping) {
					simulateLeftover();
				}
			} catch (const db::Error& e) {
				fail(std::string("the database: ") + e.what());
				break;
			}
			if (seconds() - lastSummary >= kSummaryEvery) {
				lastSummary = seconds();
				APIPP_LOG_INFO("pipeline: %s", summaryLine().c_str());
			}
			if (seconds() - lastTrafficSave >= kTrafficSaveEvery) {
				saveTrafficNow();
			}
		}
		saveTrafficNow(); // (the fetcher has stopped: every request is counted)
		{
			std::lock_guard<std::mutex> guard(queueLock);
			processorDone = true;
		}
		queueSpace.notify_all();
	}

	// -- the report -----------------------------------------------------------

	static std::vector<std::pair<std::string, std::string>> boardParams(Board board, uint32_t id)
	{
		const char* key = board == Board::Episode ? "episode_id" : board == Board::Story ? "story_id" : "level_id";
		return {{key, std::to_string(id)}, {"qt", "0"}};
	}

	// The requests the fetcher makes next, from a copy of its state: the
	// scheduler run forward with each request taking the recent average.
	std::vector<Upcoming> upcoming(size_t n) const
	{
		Snapshot s;
		{
			std::lock_guard<std::mutex> guard(snapshotLock);
			s = snapshot;
		}
		double covered = 0;
		const gameside::TrafficTotals w = gameside::windowTraffic(covered);
		const double each = w.total() > 0 ? w.seconds / static_cast<double>(w.total()) : 0.15;
		const double nowSteady = seconds();
		const double nowUnix = unixSeconds();
		double t = std::max(nowSteady, s.pauseUntil);
		if (!s.inFlight.empty()) {
			t = std::max(t, s.inFlightSince + each);
		}
		size_t ahead = 0, newestShown = 0;
		std::vector<Upcoming> out;
		for (int guard = 0; out.size() < n && guard < 10000 && !stopping; guard++) {
			std::vector<bool> work(s.tasks.size());
			for (size_t i = 0; i < s.tasks.size(); i++) {
				switch (s.tasks[i].first) {
				case Task::Campaign:
					work[i] = !campaign.empty();
					break;
				case Task::UserlevelScores:
					work[i] = s.hasUserlevels && !s.userlevelsAhead.empty();
					break;
				case Task::Replays:
					work[i] = s.retryDue || !s.freshAhead.empty();
					for (int k = 0; k < 3; k++) {
						work[i] = work[i] || static_cast<int64_t>(s.replayNext[k]) <= s.replayMax[k];
					}
					break;
				default:
					work[i] = true;
				}
			}
			double wait = 0;
			const int i = s.scheduler.pick(t, work, wait);
			if (i < 0) {
				if (wait < 0) {
					break;
				}
				t += std::max(wait, 0.001);
				continue;
			}
			Upcoming u;
			u.at = nowUnix + (t - nowSteady);
			u.task = s.scheduler.name(i);
			std::vector<std::pair<std::string, std::string>> params;
			const int mode = s.tasks[static_cast<size_t>(i)].second;
			switch (s.tasks[static_cast<size_t>(i)].first) {
			case Task::Newest:
				u.name = "query_levels";
				params = {{"qt", "10"}, {"mode", std::to_string(mode)}, {"page", "0"}};
				break;
			case Task::Sweep:
				u.name = "query_levels";
				params = {{"qt", "10"}, {"mode", std::to_string(mode)}, {"page", std::to_string(s.sweepPage[mode]++)}};
				break;
			case Task::Campaign: {
				const CampaignBoard& b = campaign[s.campaignPos];
				s.campaignPos = (s.campaignPos + 1) % campaign.size();
				u.name = "get_scores";
				params = boardParams(b.board, b.id);
				break;
			}
			case Task::UserlevelScores:
				u.name = "get_scores";
				if (newestTurn(++s.userlevelPicks, s.newestEvery) && !s.newestAhead.empty()) {
					params = boardParams(Board::Userlevel, s.newestAhead[newestShown++ % s.newestAhead.size()]);
					u.params = gameside::describeRequest(u.name, params) + " (newest)";
					break;
				}
				params = boardParams(Board::Userlevel, s.userlevelsAhead[ahead % s.userlevelsAhead.size()]);
				if (++ahead >= s.userlevelsAhead.size()) {
					s.hasUserlevels = false; // (no further ids read)
				}
				break;
			case Task::Replays: {
				u.name = "get_replay";
				if (!s.freshAhead.empty()) {
					const std::pair<int, uint64_t> f = s.freshAhead.front();
					s.freshAhead.erase(s.freshAhead.begin());
					params = {{"replay_id", std::to_string(f.second)}, {"qt", f.first == 0 ? "0" : f.first == 1 ? "1" : "4"}};
					u.params = gameside::describeRequest(u.name, params) + " (new run)";
					break;
				}
				if (s.retryDue) {
					s.retryDue = false;
					u.params = "a failed replay, again";
					break;
				}
				for (int k = 0; k < 3; k++) {
					const int type = (s.replayTurn + k) % 3;
					if (static_cast<int64_t>(s.replayNext[type]) <= s.replayMax[type]) {
						params = {{"replay_id", std::to_string(s.replayNext[type]++)},
							{"qt", type == 0 ? "0" : type == 1 ? "1" : "4"}};
						s.replayTurn = (type + 1) % 3;
						break;
					}
				}
				break;
			}
			}
			if (u.params.empty()) {
				u.params = gameside::describeRequest(u.name, params);
			}
			out.push_back(u);
			s.scheduler.ran(i, t, t + each);
			t += each;
		}
		return out;
	}

	Status status() const
	{
		Status st;
		{
			std::lock_guard<std::mutex> guard(snapshotLock);
			st.inFlight = snapshot.inFlight;
			st.inFlightFor = snapshot.inFlight.empty() ? 0 : seconds() - snapshot.inFlightSince;
			st.pausedFor = std::max(0.0, snapshot.pauseUntil - seconds());
			for (int k = 0; k < 3; k++) {
				st.replayNext[k] = snapshot.replayNext[k];
				st.replayMax[k] = snapshot.replayMax[k];
			}
		}
		{
			std::lock_guard<std::mutex> guard(queueLock);
			st.queued = queue.size();
		}
		{
			std::lock_guard<std::mutex> guard(countersLock);
			st.requests = counters.requests;
			st.failures = counters.failures;
			st.skipped = counters.skipped;
			st.replaysFailed = counters.replaysFailed;
		}
		st.runningFor = seconds() - startedAt;
		return st;
	}

	gameside::TrafficTotals lifetime(std::string& since) const
	{
		gameside::TrafficTotals t;
		{
			std::lock_guard<std::mutex> guard(trafficLock);
			t = savedTraffic;
			since = trafficSince;
		}
		t.add(gameside::peekUnsavedTraffic());
		return t;
	}

	std::string summaryLine() const
	{
		Counters c;
		{
			std::lock_guard<std::mutex> guard(countersLock);
			c = counters;
		}
		const double elapsed = seconds() - startedAt;
		char time[32];
		if (elapsed < 3600) {
			std::snprintf(time, sizeof(time), "%.1f min", elapsed / 60);
		} else {
			std::snprintf(time, sizeof(time), "%.1f h", elapsed / 3600);
		}
		std::string out = std::string(time) + ": " + thousands(c.requests) + " requests (" + thousands(c.failures) +
			" failed, " + thousands(c.skipped) + " passed over); " + thousands(c.pages) + " userlevel pages: " +
			thousands(c.userlevelsAdded) + " new userlevels, " + thousands(c.userlevelsChanged) + " changed; " +
			thousands(c.boards) + " boards: " + thousands(c.runsAdded) + " new runs, " + thousands(c.serverScores) +
			" server scores added, " + thousands(c.playersAdded) + " new players; " + thousands(c.replaysAsked) +
			" replays asked for: " + thousands(c.replaysAdded) + " archived, " + thousands(c.replaysMissing) + " missing, " +
			thousands(c.orphans) + " orphans (" + thousands(c.attached) + " attached); " + thousands(c.simulated) +
			" runs simulated (" + thousands(c.scored) + " won), " + thousands(c.unfolded) + " level runs unfolded";
		if (c.notStored > 0) {
			out += "; " + thousands(c.notStored) + " answers not stored (see the errors)";
		}
		if (c.freshQueued + c.freshAsked > 0) {
			out += "; " + thousands(c.freshQueued) + " new runs' replays queued, " + thousands(c.freshAsked) + " asked for first";
		}
		if (c.newestBoards > 0) {
			out += "; " + thousands(c.newestBoards) + " userlevel boards read among the newest";
		}
		if (c.replaysFailed + c.retries > 0) {
			out += "; " + thousands(c.replaysFailed) + " replays failed every try (noted), " + thousands(c.retries) +
				" retried (" + thousands(c.resolved) + " answered)";
		}
		out += "; replays next:";
		for (int type = 0; type < 3; type++) {
			out += std::string(type == 0 ? " " : ", ") + kTypeNames[type] + " " + std::to_string(replayNext[type].load()) +
				" of " + std::to_string(replayMax[type].load());
		}
		return out;
	}
};

Pipeline::Pipeline(const app::Config& config) : impl_(new Impl(config))
{
	for (int type = 0; type < 3; type++) {
		impl_->replayNext[type] = 0;
		impl_->replayMax[type] = -1;
	}
}

Pipeline::~Pipeline() { stop(); }

bool Pipeline::open(std::string& error) { return impl_->open(error); }

std::string Pipeline::plan() const { return impl_->plan(); }

void Pipeline::start()
{
	Impl& p = *impl_;
	p.startedAt = seconds();
	p.lastSummary = p.startedAt;
	p.lastTrafficSave = p.startedAt;
	p.scheduler.restart(p.startedAt); // (open() came before the Steam logon)
	APIPP_LOG_INFO("pipeline: starting\n%s", p.plan().c_str());
	p.started = true;
	p.processor = std::thread([&p] { p.processLoop(); });
	p.fetcher = std::thread([&p] { p.fetchLoop(); });
}

void Pipeline::stop()
{
	Impl& p = *impl_;
	if (!p.started) {
		return;
	}
	p.stopping = true;
	p.wake();
	p.queueItems.notify_all();
	p.queueSpace.notify_all();
	if (p.fetcher.joinable()) {
		p.fetcher.join();
	}
	if (p.processor.joinable()) {
		p.processor.join();
	}
	p.started = false;
	APIPP_LOG_INFO("pipeline: stopped: %s", p.summaryLine().c_str());
}

bool Pipeline::running() const { return impl_->started && !impl_->stopping; }

std::string Pipeline::failure() const
{
	std::lock_guard<std::mutex> guard(impl_->failureLock);
	return impl_->failureText;
}

std::string Pipeline::summary() const { return impl_->summaryLine(); }

std::vector<Upcoming> Pipeline::upcoming(size_t n) const { return impl_->upcoming(n); }

Status Pipeline::status() const { return impl_->status(); }

gameside::TrafficTotals Pipeline::lifetimeTraffic(std::string& since) const { return impl_->lifetime(since); }

void Pipeline::setIntervals(const app::Config::Userlevels& userlevels, const app::Config::Scores& scores)
{
	{
		std::lock_guard<std::mutex> guard(impl_->intervalLock);
		impl_->pendingUserlevels = userlevels;
		impl_->pendingScores = scores;
		impl_->intervalsPending = true;
	}
	impl_->wake();
}

} // namespace pipeline
