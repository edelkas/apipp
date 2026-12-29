#pragma once

// The terminal, for the prompt's live report: whether it shows ANSI
// escapes, its size, and key-at-a-time input.

namespace util {

bool stdinIsTerminal();
bool stdoutIsTerminal();
// Whether stdout is a terminal that shows ANSI escapes (on Windows, the
// console's virtual-terminal mode, turned on here).
bool enableAnsi();
// The terminal's size (80 x 24 when unknown).
int terminalColumns();
int terminalRows();

// For its life, the terminal sends keys as they are pressed, unechoed (no
// line editing); Ctrl+C still stops apipp. Nothing when stdin is no
// terminal.
class RawInput {
public:
	RawInput();
	~RawInput();
	RawInput(const RawInput&) = delete;
	RawInput& operator=(const RawInput&) = delete;
	bool active() const { return active_; }

private:
	bool active_ = false;
	unsigned long saved_ = 0; // Windows: the console mode
	void* termios_ = nullptr; // POSIX: the saved settings
};

} // namespace util
