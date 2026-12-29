#include "terminal.h"

#include <cstdlib>
#include <cstring>

#ifdef _WIN32
#include <windows.h>
#ifndef ENABLE_VIRTUAL_TERMINAL_PROCESSING
#define ENABLE_VIRTUAL_TERMINAL_PROCESSING 0x0004
#endif
#else
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>
#endif

namespace util {

#ifdef _WIN32

bool stdinIsTerminal()
{
	DWORD mode = 0;
	return GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &mode) != 0;
}

bool stdoutIsTerminal()
{
	DWORD mode = 0;
	return GetConsoleMode(GetStdHandle(STD_OUTPUT_HANDLE), &mode) != 0;
}

bool enableAnsi()
{
	const HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
	DWORD mode = 0;
	if (!GetConsoleMode(out, &mode)) {
		return false;
	}
	return (mode & ENABLE_VIRTUAL_TERMINAL_PROCESSING) != 0 ||
		SetConsoleMode(out, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING) != 0;
}

namespace {
bool consoleSize(int& columns, int& rows)
{
	CONSOLE_SCREEN_BUFFER_INFO info;
	if (!GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &info)) {
		return false;
	}
	columns = info.srWindow.Right - info.srWindow.Left + 1;
	rows = info.srWindow.Bottom - info.srWindow.Top + 1;
	return columns > 0 && rows > 0;
}
} // namespace

int terminalColumns()
{
	int c = 80, r = 24;
	return consoleSize(c, r) ? c : 80;
}

int terminalRows()
{
	int c = 80, r = 24;
	return consoleSize(c, r) ? r : 24;
}

RawInput::RawInput()
{
	const HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
	DWORD mode = 0;
	if (GetConsoleMode(in, &mode)) {
		saved_ = mode;
		// Keys as they come, unechoed; Ctrl+C still goes to the handler.
		active_ = SetConsoleMode(in, (mode & ~static_cast<DWORD>(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT)) |
			ENABLE_PROCESSED_INPUT) != 0;
	}
}

RawInput::~RawInput()
{
	if (active_) {
		SetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), static_cast<DWORD>(saved_));
	}
}

#else

bool stdinIsTerminal() { return isatty(STDIN_FILENO) != 0; }

bool stdoutIsTerminal() { return isatty(STDOUT_FILENO) != 0; }

bool enableAnsi()
{
	const char* term = std::getenv("TERM");
	return stdoutIsTerminal() && term != nullptr && *term != '\0' && std::strcmp(term, "dumb") != 0;
}

int terminalColumns()
{
	winsize w;
	return ioctl(STDOUT_FILENO, TIOCGWINSZ, &w) == 0 && w.ws_col > 0 ? w.ws_col : 80;
}

int terminalRows()
{
	winsize w;
	return ioctl(STDOUT_FILENO, TIOCGWINSZ, &w) == 0 && w.ws_row > 0 ? w.ws_row : 24;
}

RawInput::RawInput()
{
	if (!stdinIsTerminal()) {
		return;
	}
	termios* saved = new termios;
	if (tcgetattr(STDIN_FILENO, saved) != 0) {
		delete saved;
		return;
	}
	termios raw = *saved;
	raw.c_lflag &= ~static_cast<tcflag_t>(ICANON | ECHO); // (ISIG stays: Ctrl+C still signals)
	raw.c_cc[VMIN] = 1;
	raw.c_cc[VTIME] = 0;
	if (tcsetattr(STDIN_FILENO, TCSANOW, &raw) != 0) {
		delete saved;
		return;
	}
	termios_ = saved;
	active_ = true;
}

RawInput::~RawInput()
{
	if (termios_ != nullptr) {
		tcsetattr(STDIN_FILENO, TCSANOW, static_cast<termios*>(termios_));
		delete static_cast<termios*>(termios_);
	}
}

#endif

} // namespace util
