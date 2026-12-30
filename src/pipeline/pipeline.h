#pragma once

// The background work of `apipp start` (docs/pipeline.md): requests to the
// server on a schedule, their answers incorporated into the database.
//
// Two threads. The fetcher makes one request at a time, the one the
// scheduler picks: each mode's newest userlevels, an older page of them, a
// campaign board's top 20, a userlevel's top 20, the next replay. Its
// answers go to a queue. The processor takes them in batches: userlevels
// and names stored, new runs and replays archived, the boards with new
// replays simulated (each once per batch), the others re-ranked, then each
// task's cursor saved in metadata, so a restart resumes where the stored
// work ends. When the queue is empty it simulates runs left unsimulated.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "app/config.h"
#include "gameside/traffic.h"

namespace pipeline {

// A request the fetcher is expected to make (Pipeline::upcoming).
struct Upcoming {
	double at = 0;      // Unix time, estimated
	std::string task;   // the scheduler's name: "replays", "newest solo"
	std::string name;   // "get_replay"
	std::string params; // gameside::describeRequest's form: "level 5954626"
};

// How the pipeline stands (Pipeline::status).
struct Status {
	double runningFor = 0;     // seconds since start
	std::string inFlight;      // the task whose request is out ("" none)
	double inFlightFor = 0;    // seconds
	double pausedFor = 0;      // seconds left of a pause after failures (0: none)
	size_t queued = 0;         // answers waiting to be stored
	uint64_t requests = 0;     // since start
	uint64_t failures = 0;
	uint64_t skipped = 0;      // items passed over
	uint64_t replaysFailed = 0; // noted in failed_replays
	uint64_t replayNext[3] = {0, 0, 0};
	int64_t replayMax[3] = {-1, -1, -1};
};

class Pipeline {
public:
	explicit Pipeline(const app::Config& config);
	~Pipeline();
	Pipeline(const Pipeline&) = delete;
	Pipeline& operator=(const Pipeline&) = delete;

	// Connects (a connection per thread), takes the database's pipeline lock
	// (one `start` per database) and reads where each task resumes. False
	// with `error` set when it cannot.
	bool open(std::string& error);
	// Where each task resumes and how often it runs, a line per task (call
	// before start: the threads move the cursors).
	std::string plan() const;
	// Starts both threads (the game's request code must be set up).
	void start();
	// Stops: the request in flight ends, the answers fetched are stored.
	void stop();
	// False once it stopped, or stopped by itself (failure() says why).
	bool running() const;
	std::string failure() const;
	// What it did since start, in a few lines.
	std::string summary() const;
	// The next n requests, estimated: the scheduler run forward from the
	// fetcher's latest state, each request taking the recent average.
	std::vector<Upcoming> upcoming(size_t n) const;
	Status status() const;
	// The server figures over the database's life (saved, and counted since
	// the last save), and since when ("" for never).
	gameside::TrafficTotals lifetimeTraffic(std::string& since) const;
	// New intervals for the tasks ([userlevels] newest_interval and
	// sweep_interval, [scores]' four), taken by the fetcher before its next
	// pick (any thread).
	void setIntervals(const app::Config::Userlevels& userlevels, const app::Config::Scores& scores);

private:
	struct Impl;
	std::unique_ptr<Impl> impl_;
};

} // namespace pipeline
