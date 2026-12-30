#include "data.h"

#include <algorithm>
#include <chrono>
#include <ctime>

#include "app/log.h"
#include "db/connection.h"
#include "db/schema.h"

namespace web {

namespace {

// Level runs unfolded from episode and story runs have made ids from 2^32
// up (scores/runs.h): not runs anyone submitted.
const char* const kSubmitted = "4294967296";

uint64_t number(const std::optional<std::string>& v) { return v ? std::stoull(*v) : 0; }

double now()
{
	return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

} // namespace

std::vector<LatestScore> readLatestScores(db::Connection& c, int count, int top)
{
	std::vector<LatestScore> out;
	if (count <= 0) {
		return out;
	}
	// The newest ranked runs of each type (by id: the server's order), then
	// the newest of those by when they were archived (ids of different types
	// do not compare). Ranked: the player's best, simulated, not blacklisted.
	const std::string n = std::to_string(count);
	const std::string ranked = top > 0 ? "s.`rank` < " + std::to_string(top) : std::string("s.`rank` IS NOT NULL");
	auto part = [&](int type, const char* scores, const char* boards, const char* column, const char* extra) {
		return "(SELECT " + std::to_string(type) + " AS t, s.id, s.player_id, p.name, b.code, s.`rank`, s.timestamp, s." +
			column + " AS board_id FROM " +
			scores + " s JOIN " + boards + " b ON b.id = s." + column + " JOIN players p ON p.id = s.player_id WHERE " +
			extra + ranked + " ORDER BY s.id DESC LIMIT " + n + ")";
	};
	const std::string sql = "SELECT t, player_id, name, code, `rank`, board_id, DATE_FORMAT(timestamp, '%Y-%m-%d %H:%i') FROM (" +
		part(0, "level_scores", "levels", "level_id", (std::string("s.id < ") + kSubmitted + " AND ").c_str()) +
		" UNION ALL " + part(1, "episode_scores", "episodes", "episode_id", "") + " UNION ALL " +
		part(2, "story_scores", "stories", "story_id", "") + ") x ORDER BY timestamp DESC, t, id DESC LIMIT " + n;
	for (const db::Row& r : c.query(sql)) {
		LatestScore s;
		s.type = static_cast<int>(number(r[0]));
		s.playerId = static_cast<uint32_t>(number(r[1]));
		s.player = r[2];
		s.board = r[3].value_or("");
		s.rank = static_cast<unsigned int>(number(r[4]));
		s.boardId = static_cast<uint32_t>(number(r[5]));
		s.time = r[6].value_or("");
		out.push_back(std::move(s));
	}
	return out;
}

std::vector<LatestUserlevel> readLatestUserlevels(db::Connection& c, int count)
{
	std::vector<LatestUserlevel> out;
	if (count <= 0) {
		return out;
	}
	for (const db::Row& r : c.query("SELECT u.id, u.name, u.player_id, p.name, DATE_FORMAT(u.timestamp, '%Y-%m-%d %H:%i')"
									" FROM userlevels u"
									" LEFT JOIN players p ON p.id = u.player_id ORDER BY u.id DESC LIMIT " +
			 std::to_string(count))) {
		LatestUserlevel u;
		u.id = static_cast<uint32_t>(number(r[0]));
		u.name = r[1].value_or("");
		u.authorId = static_cast<uint32_t>(number(r[2]));
		u.author = r[3];
		u.time = r[4].value_or("");
		out.push_back(std::move(u));
	}
	return out;
}

Stats countStats(db::Connection& c)
{
	Stats s;
	const std::vector<db::Row> totals = c.query(std::string(
		"SELECT (SELECT COUNT(*) FROM levels), (SELECT COUNT(*) FROM episodes), (SELECT COUNT(*) FROM stories),"
		" (SELECT COUNT(*) FROM userlevels),"
		// Not the server's -1 (4294967295): some userlevels' author in its lists, no player.
		" (SELECT COUNT(*) FROM players WHERE id < 4294967295), (SELECT COALESCE(MAX(id), 0) FROM players WHERE id < 4294967295),"
		// The highest replay id of each type: levels and userlevels share one.
		" GREATEST(COALESCE((SELECT MAX(id) FROM level_scores WHERE id < ") + kSubmitted + "), 0),"
		"  COALESCE((SELECT MAX(id) FROM userlevel_scores), 0), COALESCE((SELECT MAX(id) FROM orphan_replays WHERE type = 0), 0))"
		" + GREATEST(COALESCE((SELECT MAX(id) FROM episode_scores), 0), COALESCE((SELECT MAX(id) FROM orphan_replays WHERE type = 1), 0))"
		" + GREATEST(COALESCE((SELECT MAX(id) FROM story_scores), 0), COALESCE((SELECT MAX(id) FROM orphan_replays WHERE type = 2), 0)),"
		" (SELECT COUNT(*) FROM level_replays) + (SELECT COUNT(*) FROM episode_replays) + (SELECT COUNT(*) FROM story_replays)");
	const db::Row& t = totals.at(0);
	s.levels = number(t[0]);
	s.episodes = number(t[1]);
	s.stories = number(t[2]);
	s.userlevels = number(t[3]);
	s.playersArchived = number(t[4]);
	s.playersTotal = number(t[5]);
	s.scoresTotal = number(t[6]);
	s.scoresWithReplay = number(t[7]);
	// Runs (not the unfolded ones) and those simulated (`engine` set, won or not).
	for (const db::Row& r : c.query(std::string("SELECT COUNT(*), COUNT(engine) FROM level_scores WHERE id < ") +
			 kSubmitted +
			 " UNION ALL SELECT COUNT(*), COUNT(engine) FROM episode_scores"
			 " UNION ALL SELECT COUNT(*), COUNT(engine) FROM story_scores"
			 " UNION ALL SELECT COUNT(*), COUNT(engine) FROM userlevel_scores")) {
		s.scoresArchived += number(r[0]);
		s.scoresSimulated += number(r[1]);
	}
	s.countedAt = static_cast<int64_t>(std::time(nullptr));
	s.ready = true;
	return s;
}

DatabaseSide::DatabaseSide(const app::Config& config) : config_(config), web_(config.web) {}

DatabaseSide::~DatabaseSide() { stop(); }

void DatabaseSide::start() { thread_ = std::thread([this] { run(); }); }

void DatabaseSide::stop()
{
	{
		std::lock_guard<std::mutex> l(lock_);
		stopping_ = true;
	}
	wake_.notify_all();
	if (thread_.joinable()) {
		thread_.join();
	}
}

SideData DatabaseSide::side() const
{
	std::lock_guard<std::mutex> l(lock_);
	return data_;
}

void DatabaseSide::setWeb(const app::Config::Web& web)
{
	{
		std::lock_guard<std::mutex> l(lock_);
		web_ = web;
		newSettings_ = true;
	}
	wake_.notify_all();
}

void DatabaseSide::readLists(db::Connection& c)
{
	int rows = 0, top = 0, userlevelRows = 0;
	{
		std::lock_guard<std::mutex> l(lock_);
		rows = web_.latestScores;
		top = web_.latestTop;
		userlevelRows = web_.latestUserlevels;
	}
	std::vector<LatestScore> scores = readLatestScores(c, rows, top);
	std::vector<LatestUserlevel> userlevels = readLatestUserlevels(c, userlevelRows);
	std::lock_guard<std::mutex> l(lock_);
	data_.scores = std::move(scores);
	data_.userlevels = std::move(userlevels);
	data_.listsReady = true;
}

void DatabaseSide::countStats(db::Connection& c)
{
	Stats s = web::countStats(c);
	std::lock_guard<std::mutex> l(lock_);
	data_.stats = s;
}

void DatabaseSide::run()
{
	db::ThreadScope scope;
	db::Connection c;
	bool connected = false, warned = false;
	double listsDue = 0, statsDue = 0, retryAt = 0;
	std::unique_lock<std::mutex> l(lock_);
	while (!stopping_) {
		if (newSettings_) {
			// New rows or intervals: the lists read again now, the stats
			// within the new interval.
			newSettings_ = false;
			listsDue = 0;
			statsDue = std::min(statsDue, now() + web_.statsRefresh);
		}
		const double latestRefresh = web_.latestRefresh, statsRefresh = web_.statsRefresh;
		const double t = now();
		const double next = connected ? std::min(listsDue, statsDue) : retryAt;
		if (t < next) {
			wake_.wait_for(l, std::chrono::duration<double>(next - t), [this] { return stopping_ || newSettings_; });
			continue;
		}
		l.unlock();
		try {
			if (!connected) {
				db::ConnectOptions o;
				o.host = config_.database.host;
				o.port = config_.database.port;
				o.socket = config_.database.socket;
				o.user = config_.database.user;
				o.password = config_.database.password;
				o.database = config_.database.database;
				c.connect(o);
				connected = true;
				if (warned) {
					APIPP_LOG_INFO("web: the database answers again");
					warned = false;
				}
			}
			if (now() >= listsDue) {
				readLists(c);
				listsDue = now() + latestRefresh;
			}
			if (now() >= statsDue) {
				const double began = now();
				countStats(c);
				statsDue = now() + statsRefresh;
				APIPP_LOG_DEBUG("web: stats counted in %.2f s", now() - began);
			}
		} catch (const db::Error& e) {
			// Shown as they were; tried again in 10 s (a lost connection
			// anew).
			if (!warned) {
				APIPP_LOG_WARNING("web: reading the database: %s (trying again every 10 s)", e.what());
				warned = true;
			}
			if (!connected || db::connectionLost(e)) {
				c.close();
				connected = false;
			}
			retryAt = now() + 10;
			listsDue = std::max(listsDue, retryAt);
			statsDue = std::max(statsDue, retryAt);
		}
		l.lock();
	}
}

} // namespace web
