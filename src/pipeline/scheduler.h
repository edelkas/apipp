#pragma once

// Which request the pipeline makes next (docs/pipeline.md). Requests go out
// one at a time. Each task has an interval in seconds: above 0, one request
// per interval; 0, one request after another (full throttle); below 0, off.
//
// The task due first goes first. A task at full throttle is due again as
// soon as its request ends, so it waits behind every task that fell due
// meanwhile: a periodic task waits at most one request per task at full
// throttle, and those share the rest of the time evenly.

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace pipeline {

class Scheduler {
public:
	// Adds a task, due at `now`; returns its index.
	int add(const std::string& name, double interval, double now);
	// Every task due at `now` (when the work starts).
	void restart(double now)
	{
		for (Task& t : tasks_) {
			t.due = now;
		}
	}

	// The task to run at `now`: among those on and with work, the one due
	// earliest, if it is due (ties: the first added). -1 when none is due;
	// `wait` is then the seconds until one is (-1: none has work).
	int pick(double now, const std::vector<bool>& hasWork, double& wait) const;

	// A request of `task` ran from `started` to `finished`. A periodic task
	// keeps its cadence (due one interval after it was due), unless it
	// started more than an interval late: then it is due an interval after
	// `started` (missed turns are not made up). A task at full throttle is
	// due at `finished`.
	void ran(int task, double started, double finished);

	// A new interval for `task` at `now` (the config command at start's
	// prompt). Off to on: due now. Shorter: due no later than one new
	// interval from now. Longer: its next turn stays, the cadence after it
	// is the new one.
	void setInterval(int task, double interval, double now);

	size_t size() const { return tasks_.size(); }
	const std::string& name(int task) const { return tasks_[static_cast<size_t>(task)].name; }
	double interval(int task) const { return tasks_[static_cast<size_t>(task)].interval; }
	double due(int task) const { return tasks_[static_cast<size_t>(task)].due; }

private:
	struct Task {
		std::string name;
		double interval;
		double due;
	};
	std::vector<Task> tasks_;
};

// What failed requests do. After a failure every request pauses for
// `delay` seconds, doubled for each failure in a row, up to `longest`. An
// item (a task's current page, board or replay id; `key` tells them apart)
// that fails more than `retries` times while other requests succeed is
// passed over; during an outage, when nothing succeeds, nothing is.
class FailurePolicy {
public:
	FailurePolicy(int retries, double delay, double longest) : retries_(retries), delay_(delay), longest_(longest) {}

	void succeeded(int key, double now);
	// A failure; true when the item is to be passed over (its count then
	// starts again).
	bool failed(int key, double now);
	// Until when requests wait (0: they do not).
	double pauseUntil() const { return pauseUntil_; }

private:
	struct Item {
		int failures = 0;
		double first = 0;
	};
	int retries_;
	double delay_;
	double longest_;
	std::vector<std::pair<int, Item>> items_;
	int inARow_ = 0;
	double lastSuccess_ = -1;
	double pauseUntil_ = 0;

	Item& item(int key);
};

} // namespace pipeline
