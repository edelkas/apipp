#pragma once

// The server's figures over the database's life, in metadata
// (docs/database.md): requests by kind, failures, bytes each way, the time
// the requests took. The counter (gameside/traffic.h) sums them as requests
// happen; saveTraffic adds what it has not written yet, in one statement, so
// `start` writes them once a minute and every command at its end.

#include "connection.h"
#include "gameside/traffic.h"

namespace db {

// Adds the figures not saved yet to metadata and returns them; when the
// statement fails they stay for the next save (and the error is thrown).
gameside::TrafficTotals saveTraffic(Connection& c);
// The figures saved so far (zeros for a database that has none), and since
// when ("" for never).
gameside::TrafficTotals savedTraffic(Connection& c, std::string& since);

} // namespace db
