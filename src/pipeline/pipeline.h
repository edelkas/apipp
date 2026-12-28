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

#include <memory>
#include <string>

#include "app/config.h"

namespace pipeline {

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

private:
	struct Impl;
	std::unique_ptr<Impl> impl_;
};

} // namespace pipeline
