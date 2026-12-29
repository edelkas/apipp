#pragma once

// The prompt's `network` report (docs/pipeline.md): the server figures over
// the database's life, this session and the rate window; the latest
// requests and the next ones. Rendered to lines here; start_command.cpp
// redraws them in place.

#include <string>
#include <vector>

#include "gameside/traffic.h"
#include "pipeline/pipeline.h"

namespace app {

struct NetworkFigures {
	double now = 0;                       // Unix time
	gameside::TrafficTotals lifetime;     // the database's
	std::string lifetimeSince;            // "" for never
	gameside::TrafficTotals session;
	double sessionStartedAt = 0;          // Unix time
	gameside::TrafficTotals window;
	double windowSeconds = 300;           // the configured window
	double windowCovered = 0;             // the seconds it spans so far
	std::vector<gameside::RequestRecord> recent; // oldest first
	std::vector<pipeline::Upcoming> next;
	pipeline::Status status;
	double refresh = 1;                   // seconds between redraws
	bool live = true;                     // redrawn in place (false: printed once)
};

// The report's lines, at most `width` characters wide (escapes not
// counted), with ANSI colors when `color`.
std::vector<std::string> networkReport(const NetworkFigures& f, bool color, int width);

// 1,234,567
std::string thousandsOf(uint64_t n);
// 512 B, 2.1 kB, 3.40 MB, 1.25 GB (powers of 1000)
std::string bytesText(double bytes);

} // namespace app
