// start: keeps the database up to date (docs/pipeline.md), at a prompt or in
// the background (--daemon).

#include "commands.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <cstdio>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#else
#include <cerrno>
#include <poll.h>
#include <unistd.h>
#endif

#include "app/log.h"
#include "app/steam_account.h"
#include "pipeline/pipeline.h"
#include "util/daemon.h"

namespace app {

namespace {

std::atomic<bool> stopRequested{false};

#ifdef _WIN32
BOOL WINAPI onConsoleEvent(DWORD)
{
	stopRequested = true;
	return TRUE;
}
#else
extern "C" void onSignal(int) { stopRequested = true; }
#endif

// Ctrl+C (and on POSIX SIGTERM and SIGHUP) asks for a clean stop.
void installStopHandlers()
{
#ifdef _WIN32
	SetConsoleCtrlHandler(onConsoleEvent, TRUE);
#else
	struct sigaction action = {};
	action.sa_handler = onSignal;
	sigemptyset(&action.sa_mask);
	action.sa_flags = SA_RESTART; // the other threads' calls go on
	sigaction(SIGINT, &action, nullptr);
	sigaction(SIGTERM, &action, nullptr);
	sigaction(SIGHUP, &action, nullptr);
#endif
}

const char* const kHelp =
	"Commands:\n"
	"  help  this list\n"
	"  quit  stop (Ctrl+C too): the request in flight ends, and what was fetched is stored\n";

// The lines typed at the prompt, read on a thread of their own. Not through
// stdio: a read blocked in std::getline holds stdin's lock, and exit()
// waits for it, so apipp stopped by a signal would hang while its input
// stays open (a supervisor's pipe, say).
struct Input {
	std::mutex lock;
	std::condition_variable changed;
	std::deque<std::string> lines;
	bool closed = false;
	std::atomic<bool> done{false}; // the prompt is over: the reader ends (POSIX)
};

// Reads the standard input into `input` until it closes (or, on POSIX,
// until input->done).
void readInput(const std::shared_ptr<Input>& input)
{
	std::string pending;
	auto deliver = [&](const char* data, size_t n) {
		pending.append(data, n);
		size_t end;
		bool any = false;
		while ((end = pending.find('\n')) != std::string::npos) {
			std::lock_guard<std::mutex> guard(input->lock);
			input->lines.push_back(pending.substr(0, end));
			pending.erase(0, end + 1);
			any = true;
		}
		if (any) {
			input->changed.notify_all();
		}
	};
	char buffer[512];
#ifdef _WIN32
	// (A ReadFile still blocked when apipp ends does not hold it up.)
	const HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
	for (;;) {
		DWORD n = 0;
		if (!ReadFile(in, buffer, sizeof buffer, &n, nullptr)) {
			if (GetLastError() == ERROR_OPERATION_ABORTED) {
				continue; // Ctrl+C at the console
			}
			break;
		}
		if (n == 0) {
			break;
		}
		deliver(buffer, n);
	}
#else
	while (!input->done) {
		pollfd fd = {STDIN_FILENO, POLLIN, 0};
		const int ready = poll(&fd, 1, 250);
		if (ready < 0 && errno == EINTR) {
			continue;
		}
		if (ready == 0) {
			continue;
		}
		if (ready < 0) {
			break;
		}
		const ssize_t n = read(STDIN_FILENO, buffer, sizeof buffer);
		if (n < 0 && (errno == EINTR || errno == EAGAIN)) {
			continue;
		}
		if (n <= 0) {
			break;
		}
		deliver(buffer, static_cast<size_t>(n));
	}
#endif
	if (!pending.empty()) {
		deliver("\n", 1); // a last line without its newline
	}
	{
		std::lock_guard<std::mutex> guard(input->lock);
		input->closed = true;
	}
	input->changed.notify_all();
}

std::string trimmed(const std::string& s)
{
	const size_t first = s.find_first_not_of(" \t\r\n");
	if (first == std::string::npos) {
		return std::string();
	}
	return s.substr(first, s.find_last_not_of(" \t\r\n") - first + 1);
}

void prompt()
{
	std::printf("> ");
	std::fflush(stdout);
}

// The prompt, until quit, Ctrl+C, or the pipeline stopping by itself.
void runPrompt(const pipeline::Pipeline& p)
{
	auto input = std::make_shared<Input>();
	std::thread reader([input] { readInput(input); });
	struct Finish {
		std::shared_ptr<Input> input;
		std::thread& reader;
		~Finish()
		{
			input->done = true;
#ifdef _WIN32
			reader.detach(); // may stay in ReadFile: the process ends anyway
#else
			reader.join(); // ends within its poll timeout
#endif
		}
	} finish{input, reader};
	prompt();
	bool closedSaid = false;
	for (;;) {
		std::string line;
		bool got = false, closed = false;
		{
			std::unique_lock<std::mutex> guard(input->lock);
			input->changed.wait_for(guard, std::chrono::milliseconds(250),
				[&] { return !input->lines.empty() || (input->closed && !closedSaid); });
			if (!input->lines.empty()) {
				line = input->lines.front();
				input->lines.pop_front();
				got = true;
			}
			closed = input->closed;
		}
		if (stopRequested || !p.running()) {
			std::printf("\n");
			return;
		}
		if (got) {
			const std::string command = trimmed(line);
			if (command == "quit" || command == "exit") {
				return;
			}
			if (command == "help") {
				std::printf("%s", kHelp);
			} else if (!command.empty()) {
				std::printf("Unknown command \"%s\": type help for the list.\n", command.c_str());
			}
			prompt();
		} else if (closed && !closedSaid) {
			// (Ctrl+C on Windows also ends the read: give its handler a moment.)
			std::this_thread::sleep_for(std::chrono::milliseconds(300));
			if (!stopRequested) {
				std::printf("\nThe standard input closed: Ctrl+C or a signal stops apipp.\n");
			}
			closedSaid = true;
		}
	}
}

} // namespace

int startPipeline(const Config& config, bool background)
{
	auto refuse = [background](const std::string& why) {
		APIPP_LOG_ERROR("start: %s", why.c_str());
		if (background) {
			util::reportStart(false, why);
		}
		return 1;
	};
	pipeline::Pipeline p(config);
	std::string error;
	if (!p.open(error)) {
		return refuse(error);
	}
	SteamAccount account;
	if (!account.start(config.steam, error)) {
		return refuse(error);
	}
	startGameside(config, account);
	installStopHandlers();
	const std::string plan = p.plan(); // (before the threads move the cursors)
	p.start();
	APIPP_LOG_INFO("start: apipp %s runs as process %ld%s", APIPP_VERSION, util::currentPid(),
		background ? " in the background" : "");
	if (background) {
		util::reportStart(true, std::string());
		while (!stopRequested && p.running()) {
			std::this_thread::sleep_for(std::chrono::milliseconds(250));
		}
	} else {
		std::printf("API++ %s keeps the database %s up to date:\n%s\nType help for the commands.\n", APIPP_VERSION,
			config.database.database.c_str(), plan.c_str());
		runPrompt(p);
		std::printf("Stopping: the request in flight ends, then what was fetched is stored...\n");
	}
	p.stop();
	stopGameside();
	account.stop();
	const std::string failure = p.failure();
	if (!background) {
		std::printf("%s\n", p.summary().c_str());
		if (!failure.empty()) {
			std::fprintf(stderr, "apipp: stopped by itself: %s\n", failure.c_str());
		}
	}
	return failure.empty() ? 0 : 1;
}

} // namespace app
