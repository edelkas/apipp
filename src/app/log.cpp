#include "log.h"

#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <ctime>
#include <mutex>

namespace app {
namespace log {

namespace {

std::mutex lock;
FILE* file = nullptr;
Level fileLevel = kInfo;
Level consoleLevel = kWarning;
bool consolePaused = false; // (the prompt's live report has the terminal)

const char* name(Level level)
{
	switch (level) {
	case kDebug: return "DEBUG";
	case kInfo: return "INFO ";
	case kWarning: return "WARN ";
	case kError: return "ERROR";
	default: return "     ";
	}
}

std::string timestamp()
{
	const auto now = std::chrono::system_clock::now();
	const std::time_t t = std::chrono::system_clock::to_time_t(now);
	std::tm utc = {};
#ifdef _WIN32
	gmtime_s(&utc, &t);
#else
	gmtime_r(&t, &utc);
#endif
	char buffer[64];
	const int ms = static_cast<int>(
		std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000);
	std::snprintf(buffer, sizeof(buffer), "%04d-%02d-%02d %02d:%02d:%02d.%03d", utc.tm_year + 1900, utc.tm_mon + 1,
		utc.tm_mday, utc.tm_hour, utc.tm_min, utc.tm_sec, ms);
	return buffer;
}

} // namespace

Level parseLevel(const std::string& text)
{
	if (text == "debug") {
		return kDebug;
	}
	if (text == "warning") {
		return kWarning;
	}
	if (text == "error") {
		return kError;
	}
	if (text == "none") {
		return kNone;
	}
	return kInfo;
}

bool open(const std::string& path, Level toFile, Level toConsole, bool append, std::string& error)
{
	std::lock_guard<std::mutex> guard(lock);
	if (file != nullptr) {
		std::fclose(file);
		file = nullptr;
	}
	fileLevel = toFile;
	consoleLevel = toConsole;
	if (path.empty()) {
		return true;
	}
	file = std::fopen(path.c_str(), append ? "ab" : "wb");
	if (file == nullptr) {
		error = "cannot open the log file " + path;
		return false;
	}
	return true;
}

void setLevels(Level toFile, Level toConsole)
{
	std::lock_guard<std::mutex> guard(lock);
	fileLevel = toFile;
	consoleLevel = toConsole;
}

void pauseConsole(bool paused)
{
	std::lock_guard<std::mutex> guard(lock);
	consolePaused = paused;
}

void close()
{
	std::lock_guard<std::mutex> guard(lock);
	if (file != nullptr) {
		std::fclose(file);
		file = nullptr;
	}
}

void write(Level level, const char* format, ...)
{
	std::lock_guard<std::mutex> guard(lock);
	const bool toFile = file != nullptr && level >= fileLevel;
	const bool toConsole = level >= consoleLevel && !consolePaused;
	if (!toFile && !toConsole) {
		return;
	}
	char text[2048];
	va_list args;
	va_start(args, format);
	std::vsnprintf(text, sizeof(text), format, args);
	va_end(args);

	if (toFile) {
		std::fprintf(file, "%s %s %s\n", timestamp().c_str(), name(level), text);
		std::fflush(file);
	}
	if (toConsole) {
		std::fprintf(stderr, "apipp: %s%s\n", level >= kError ? "error: " : level == kWarning ? "warning: " : "",
			text);
	}
}

} // namespace log
} // namespace app
