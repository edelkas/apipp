#pragma once

// File helpers shared by the CLI and the Steam client.

#include <string>

namespace util {

// The whole file; false if it cannot be read.
bool readFile(const std::string& path, std::string& out);

// Writes a file only its owner may read (mode 0600 on POSIX; on Windows the
// file gets its folder's permissions, which under the user's profile are the
// user's own), for secrets. False on failure.
bool writePrivateFile(const std::string& path, const std::string& data);

// Whether stdout / stderr is a terminal (progress bars draw only there).
bool isTerminal(int fd);

} // namespace util
