#pragma once

namespace rsblsb {
// Logging from libRsblsbShared (printf-style; Log.cpp: stdout, "WARNING: " /
// "ERROR: " prefixes). The headless runner and the test harnesses define
// their own instead of linking Log.cpp.
void __RSBLSB_LOG_ERROR(const char* format, ...);
void __RSBLSB_LOG_NORMAL(const char* format, ...);
void __RSBLSB_LOG_WARNING(const char* format, ...);
// The call stack to the log (backtrace; onSignalAbort). 0x04b2f8a0
void printStackTrace();
} // namespace rsblsb
