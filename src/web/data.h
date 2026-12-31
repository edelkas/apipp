#pragma once

// What the pages show from the database, read by one thread of its own
// (its own connection) on the [web] intervals and kept for every request:
// a page never waits for MySQL, and the database sees the same few queries
// however many visitors come.

#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>

#include "app/config.h"
#include "web/site.h"

namespace db {
class Connection;
}

namespace web {

// Where the server takes its figures from (a test gives its own).
class SideSource {
public:
	virtual ~SideSource() = default;
	virtual SideData side() const = 0;
};

class DatabaseSide : public SideSource {
public:
	explicit DatabaseSide(const app::Config& config);
	~DatabaseSide() override;
	void start();
	void stop();
	SideData side() const override;
	// The live settings: how many rows, how often (lists read again now).
	void setWeb(const app::Config::Web& web);

private:
	void run();
	void readLists(db::Connection& c);
	void countStats(db::Connection& c);

	const app::Config config_;    // the database's settings
	app::Config::Web web_;        // the lists' and intervals' (under lock_)
	bool newSettings_ = false;
	mutable std::mutex lock_;
	std::condition_variable wake_;
	bool stopping_ = false;
	SideData data_;
	std::thread thread_;
};

// The queries, for the thread above (and testable on their own).
// The newest ranked runs of one type (0 level, 1 episode, 2 story), by
// replay id: the server's order.
std::vector<LatestScore> readLatestScores(db::Connection& c, int type, int count, int top);
std::vector<LatestUserlevel> readLatestUserlevels(db::Connection& c, int count);
Stats countStats(db::Connection& c);

} // namespace web
