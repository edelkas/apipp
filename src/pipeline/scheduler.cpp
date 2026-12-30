#include "scheduler.h"

namespace pipeline {

int Scheduler::add(const std::string& name, double interval, double now)
{
	tasks_.push_back({name, interval, now});
	return static_cast<int>(tasks_.size()) - 1;
}

int Scheduler::pick(double now, const std::vector<bool>& hasWork, double& wait) const
{
	int best = -1;
	for (size_t i = 0; i < tasks_.size(); i++) {
		if (tasks_[i].interval < 0 || i >= hasWork.size() || !hasWork[i]) {
			continue;
		}
		if (best < 0 || tasks_[i].due < tasks_[static_cast<size_t>(best)].due) {
			best = static_cast<int>(i);
		}
	}
	if (best < 0) {
		wait = -1;
		return -1;
	}
	const double due = tasks_[static_cast<size_t>(best)].due;
	if (due > now) {
		wait = due - now;
		return -1;
	}
	wait = 0;
	return best;
}

void Scheduler::ran(int task, double started, double finished)
{
	Task& t = tasks_[static_cast<size_t>(task)];
	if (t.interval <= 0) {
		t.due = finished;
		return;
	}
	t.due += t.interval;
	if (t.due < started) {
		t.due = started + t.interval; // it missed a turn: the cadence starts again from this run
	}
}

void Scheduler::setInterval(int task, double interval, double now)
{
	Task& t = tasks_[static_cast<size_t>(task)];
	if (interval == t.interval) {
		return;
	}
	const bool wasOff = t.interval < 0;
	t.interval = interval;
	if (interval < 0) {
		return;
	}
	if (wasOff) {
		t.due = now;
	} else if (t.due > now + interval) {
		t.due = now + interval;
	}
}

FailurePolicy::Item& FailurePolicy::item(int key)
{
	for (auto& i : items_) {
		if (i.first == key) {
			return i.second;
		}
	}
	items_.push_back({key, Item()});
	return items_.back().second;
}

void FailurePolicy::succeeded(int key, double now)
{
	item(key).failures = 0;
	inARow_ = 0;
	lastSuccess_ = now;
	pauseUntil_ = 0;
}

bool FailurePolicy::failed(int key, double now)
{
	Item& i = item(key);
	if (i.failures == 0) {
		i.first = now;
	}
	i.failures++;
	inARow_++;
	double pause = delay_ > 1 ? delay_ : 1;
	for (int k = 1; k < inARow_ && pause < longest_; k++) {
		pause *= 2;
	}
	pauseUntil_ = now + (pause < longest_ ? pause : longest_);
	if (i.failures > retries_ && lastSuccess_ > i.first) {
		i.failures = 0;
		return true;
	}
	return false;
}

} // namespace pipeline
