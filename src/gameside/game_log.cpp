#include "game_log.h"

#include <cstdarg>
#include <cstdio>

#include "rsblsb/Log.h"

// npp/rsblsb/Log.cpp's own functions, renamed in the build (CMakeLists.txt).
namespace rsblsb {
void npp_game_log_normal(const char* format, ...);
void npp_game_log_warning(const char* format, ...);
void npp_game_log_error(const char* format, ...);
} // namespace rsblsb

namespace gameside {

namespace {

thread_local bool held = false;
thread_local std::vector<GameLogLine> heldLines;

std::string format(const char* fmt, va_list args)
{
	va_list copy;
	va_copy(copy, args);
	const int n = std::vsnprintf(nullptr, 0, fmt, copy);
	va_end(copy);
	if (n <= 0) {
		return "";
	}
	std::string out(static_cast<size_t>(n) + 1, '\0');
	std::vsnprintf(&out[0], out.size(), fmt, args);
	out.resize(static_cast<size_t>(n));
	return out;
}

void print(const GameLogLine& line, bool errorsAsWarnings)
{
	switch (line.level) {
	case GameLogLine::Normal: rsblsb::npp_game_log_normal("%s", line.text.c_str()); break;
	case GameLogLine::Warning: rsblsb::npp_game_log_warning("%s", line.text.c_str()); break;
	case GameLogLine::Error:
		if (errorsAsWarnings) {
			rsblsb::npp_game_log_warning("%s", line.text.c_str());
		} else {
			rsblsb::npp_game_log_error("%s", line.text.c_str());
		}
		break;
	}
}

void logLine(GameLogLine::Level level, const char* fmt, va_list args)
{
	GameLogLine line;
	line.level = level;
	line.text = format(fmt, args);
	if (held) {
		heldLines.push_back(std::move(line));
	} else {
		print(line, false);
	}
}

} // namespace

void holdGameLog()
{
	printGameLog(takeGameLog());
	held = true;
}

std::vector<GameLogLine> takeGameLog()
{
	held = false;
	std::vector<GameLogLine> out;
	out.swap(heldLines);
	return out;
}

void printGameLog(const std::vector<GameLogLine>& lines, bool errorsAsWarnings)
{
	for (const GameLogLine& l : lines) {
		print(l, errorsAsWarnings);
	}
}

std::string gameLogText(const GameLogLine& line, bool errorsAsWarnings)
{
	const bool error = line.level == GameLogLine::Error && !errorsAsWarnings;
	const bool warning = line.level == GameLogLine::Warning || (line.level == GameLogLine::Error && errorsAsWarnings);
	return std::string(error ? "ERROR: " : warning ? "WARNING: " : "") + line.text;
}

} // namespace gameside

// The game's log functions: held or printed (game_log.h).
namespace rsblsb {

void __RSBLSB_LOG_NORMAL(const char* format, ...)
{
	va_list args;
	va_start(args, format);
	gameside::logLine(gameside::GameLogLine::Normal, format, args);
	va_end(args);
}

void __RSBLSB_LOG_WARNING(const char* format, ...)
{
	va_list args;
	va_start(args, format);
	gameside::logLine(gameside::GameLogLine::Warning, format, args);
	va_end(args);
}

void __RSBLSB_LOG_ERROR(const char* format, ...)
{
	va_list args;
	va_start(args, format);
	gameside::logLine(gameside::GameLogLine::Error, format, args);
	va_end(args);
}

} // namespace rsblsb
