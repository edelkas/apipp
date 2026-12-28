// start: keeps the database up to date (docs/pipeline.md), at a prompt or in
// the background (--daemon).

#include "commands.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <cstdio>
#include <deque>
#include <iostream>
#include <memory>
#include <mutex>
#include <thread>

#ifdef _WIN32
#include <windows.h>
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

// The lines typed at the prompt, read on a thread of their own (it may stay
// blocked in the read when apipp ends).
struct Input {
	std::mutex lock;
	std::condition_variable changed;
	std::deque<std::string> lines;
	bool closed = false;
};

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
	std::thread([input] {
		std::string line;
		while (std::getline(std::cin, line)) {
			{
				std::lock_guard<std::mutex> guard(input->lock);
				input->lines.push_back(line);
			}
			input->changed.notify_all();
		}
		{
			std::lock_guard<std::mutex> guard(input->lock);
			input->closed = true;
		}
		input->changed.notify_all();
	}).detach();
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
