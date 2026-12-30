#pragma once

// The log file: one line per event, UTC times, a level each
// ("2026-12-27 04:50:12.345 INFO  seed: ..."). Events at or above the
// file's level go to the file; those at or above the console level also to
// stderr. Thread-safe. Never give it secrets or server bodies (an error
// page can echo the query, ticket included).

#include <string>

namespace app {
namespace log {

enum Level { kDebug = 0, kInfo = 1, kWarning = 2, kError = 3, kNone = 4 };

// Parses "debug", "info", "warning", "error", "none" (anything else: info).
Level parseLevel(const std::string& name);

// Opens the file (path "" for none); false with `error` set when it cannot.
bool open(const std::string& path, Level fileLevel, Level consoleLevel, bool append, std::string& error);
void close();
// New levels for the file and the console (the config command at start's prompt).
void setLevels(Level fileLevel, Level consoleLevel);
// While paused, nothing goes to stderr (the file still gets everything).
void pauseConsole(bool paused);

void write(Level level, const char* format, ...)
#if defined(__GNUC__)
	__attribute__((format(printf, 2, 3)))
#endif
	;

#define APIPP_LOG_DEBUG(...) ::app::log::write(::app::log::kDebug, __VA_ARGS__)
#define APIPP_LOG_INFO(...) ::app::log::write(::app::log::kInfo, __VA_ARGS__)
#define APIPP_LOG_WARNING(...) ::app::log::write(::app::log::kWarning, __VA_ARGS__)
#define APIPP_LOG_ERROR(...) ::app::log::write(::app::log::kError, __VA_ARGS__)

} // namespace log
} // namespace app
