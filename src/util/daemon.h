#pragma once

// `apipp start --daemon`: the work goes on in a background process, and the
// command returns once that process has started (or failed to).
//
// POSIX: the process forks twice and leaves the terminal's session (setsid);
// its standard streams go to /dev/null. Windows: it starts a detached copy
// of itself (no console) with the same arguments but --daemon. Either way
// the background process says how its start went through a pipe, which the
// foreground one prints before it exits.

#include <string>

namespace util {

// Starts the background process. In the foreground process, returns the
// exit status to end with (0 once the background one reported it runs);
// in the background process (POSIX: the forked child), returns -1 and the
// caller carries on. Call before any thread starts.
int daemonize(int argc, char** argv, std::string& error);

// Whether this is the background process.
bool isDaemon();

// The background process's report, once: it runs (ok), or why not.
void reportStart(bool ok, const std::string& message);

// This process's id.
long currentPid();

} // namespace util
