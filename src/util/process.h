#pragma once

#include <string>
#include <vector>

namespace util {

// Runs `args[0]` (a path, or a name looked up on the PATH) with the other
// arguments, no shell in between, and waits for it. Returns its exit status,
// or -1 with `error` set when it could not be started or did not exit
// normally. Its standard output and error go to `outputFile` ("" to keep
// them on ours).
int runProgram(const std::vector<std::string>& args, const std::string& outputFile, std::string& error);

} // namespace util
