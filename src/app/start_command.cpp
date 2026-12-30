// start: keeps the database up to date (docs/pipeline.md), at a prompt or in
// the background (--daemon).

#include "commands.h"

#include <algorithm>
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
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <cerrno>
#include <poll.h>
#include <unistd.h>
#endif

#include "app/log.h"
#include "app/network_report.h"
#include "app/settings.h"
#include "app/steam_account.h"
#include "pipeline/pipeline.h"
#include "gameside/traffic.h"
#include "util/daemon.h"
#include "util/terminal.h"
#include "web/data.h"
#include "web/server.h"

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
	"  help     this list\n"
	"  network  the server figures, the latest requests and the next ones, live (any key: back)\n"
	"  config [NAME [VALUE] | NAME --reset]\n"
	"           the settings (all, a section's, or one); with a value, the setting changed in the\n"
	"           config file and, where it can be, here at once (the others at the next start)\n"
	"  quit     stop (Ctrl+C too): the request in flight ends, and what was fetched is stored\n";

std::string trimmed(const std::string& s);

// What this start runs with, and the parts a live setting goes to.
struct Running {
	std::string path; // the config file
	Config config;    // the settings in use (the file's, start's options, and live changes)
	pipeline::Pipeline& pipeline;
	web::WebServer* server;
	web::DatabaseSide* side;
};

// A live setting's new value, to the part that uses it.
void applyLive(Running& r, const Field& f, const Config& fresh)
{
	copyField(f, r.config, fresh);
	switch (f.live) {
	case Live::Restart:
		break;
	case Live::Log:
		log::setLevels(log::parseLevel(r.config.log.level), log::parseLevel(r.config.log.consoleLevel));
		break;
	case Live::Pipeline:
		r.pipeline.setIntervals(r.config.userlevels, r.config.scores);
		break;
	case Live::Network:
		gameside::setTrafficWindow(r.config.network.rateWindow);
		break;
	case Live::Web:
		if (r.server != nullptr) {
			r.server->setWeb(r.config.web);
		}
		if (r.side != nullptr) {
			r.side->setWeb(r.config.web);
		}
		break;
	}
}

// config at the prompt: "config", "config web", "config web.palette
// midnight", "config web.palette --reset".
void configAtPrompt(Running& r, const std::string& args)
{
	const size_t space = args.find_first_of(" \t");
	const std::string name = args.substr(0, space);
	const std::string value = space == std::string::npos ? std::string() : trimmed(args.substr(space));
	std::string error;
	if (value.empty()) {
		std::string out;
		if (!describeSettings(r.path, name, &r.config, out, error)) {
			std::printf("config: %s\n", error.c_str());
			return;
		}
		std::printf("%s", out.c_str());
		return;
	}
	SettingChange change;
	if (!changeSetting(r.path, name, value == "--reset" ? nullptr : &value, change, error)) {
		std::printf("config: %s\n", error.c_str());
		return;
	}
	const Setting& s = change.setting;
	std::printf("%s\n", change.message.c_str());
	// (Compared with what runs: the file may have had it already.)
	Config probe = r.config;
	copyField(*s.field, probe, change.fresh);
	if (sameValue(*s.field, probe, r.config)) {
		return;
	}
	if (s.field->live == Live::Restart) {
		std::printf("It takes effect when apipp starts again.\n");
		return;
	}
	applyLive(r, *s.field, change.fresh);
	APIPP_LOG_INFO("config: %s = %s (at the prompt)", s.name().c_str(), fieldValue(*s.field, r.config).c_str());
	std::printf("In effect now.\n");
}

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
	// Keys, not lines: while the report runs, any input counts as a key.
	std::atomic<bool> keyMode{false};
	unsigned keys = 0; // (under lock)
};

void pressed(const std::shared_ptr<Input>& input)
{
	{
		std::lock_guard<std::mutex> guard(input->lock);
		input->keys++;
	}
	input->changed.notify_all();
}

// Reads the standard input into `input` until it closes (or, on POSIX,
// until input->done).
void readInput(const std::shared_ptr<Input>& input)
{
	std::string pending;
	auto deliver = [&](const char* data, size_t n) {
		if (input->keyMode) {
			pressed(input);
			return;
		}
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
	DWORD consoleMode = 0;
	const bool console = GetConsoleMode(in, &consoleMode) != 0;
	for (;;) {
		if (console) {
			// The console's events are looked at first, so that a line read
			// is only begun when a key that types is waiting: the report can
			// then switch the console to keys without a read left pending.
			if (WaitForSingleObject(in, 250) != WAIT_OBJECT_0) {
				continue;
			}
			INPUT_RECORD events[32];
			DWORD count = 0;
			if (input->keyMode) {
				if (!ReadConsoleInputW(in, events, 32, &count)) {
					break;
				}
				for (DWORD i = 0; i < count; i++) {
					const KEY_EVENT_RECORD& k = events[i].Event.KeyEvent;
					const WORD vk = k.wVirtualKeyCode;
					if (events[i].EventType == KEY_EVENT && k.bKeyDown && vk != VK_SHIFT && vk != VK_CONTROL &&
						vk != VK_MENU && vk != VK_CAPITAL && vk != VK_LWIN && vk != VK_RWIN) {
						pressed(input);
					}
				}
				continue;
			}
			if (!PeekConsoleInputW(in, events, 32, &count)) {
				break;
			}
			bool typing = false;
			for (DWORD i = 0; i < count; i++) {
				const KEY_EVENT_RECORD& k = events[i].Event.KeyEvent;
				typing = typing || (events[i].EventType == KEY_EVENT && k.bKeyDown && k.uChar.UnicodeChar != 0);
			}
			if (!typing) {
				if (count == 0) {
					Sleep(10);
				} else {
					ReadConsoleInputW(in, events, count, &count); // (key-ups, focus, mouse: dropped)
				}
				continue;
			}
		}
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

// The network report, redrawn in place every [network] report_refresh
// seconds until a key (any input), Ctrl+C or the pipeline stopping. Where
// stdout is no terminal that shows ANSI escapes, printed once.
void showNetwork(const pipeline::Pipeline& p, const Config& config, const std::shared_ptr<Input>& input)
{
	auto figures = [&] {
		NetworkFigures f;
		f.now = std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
		f.lifetime = p.lifetimeTraffic(f.lifetimeSince);
		f.session = gameside::sessionTraffic();
		f.sessionStartedAt = gameside::sessionStartedAt();
		f.window = gameside::windowTraffic(f.windowCovered);
		f.windowSeconds = config.network.rateWindow;
		f.recent = gameside::recentRequests(5);
		f.next = p.upcoming(5);
		f.status = p.status();
		f.refresh = config.network.reportRefresh;
		return f;
	};
	if (!util::enableAnsi()) {
		NetworkFigures once = figures();
		once.live = false;
		for (const std::string& line : networkReport(once, false, 1000)) {
			std::printf("%s\n", line.c_str());
		}
		return;
	}
	{
		std::lock_guard<std::mutex> guard(input->lock);
		input->keys = 0;
	}
	input->keyMode = true;
	util::RawInput raw;
	log::pauseConsole(true); // (log lines would break the redraw; the file still has them)
	std::printf("\x1b[?25l");  // the cursor hidden
	size_t drawn = 0;
	auto over = [&] {
		return input->keys > 0 || !input->lines.empty() || input->closed || stopRequested || !p.running();
	};
	for (bool done = false; !done;) {
		std::vector<std::string> lines = networkReport(figures(), config.network.color, util::terminalColumns());
		const size_t rows = static_cast<size_t>(std::max(3, util::terminalRows() - 1));
		if (lines.size() > rows) {
			lines.resize(rows);
		}
		std::string out;
		if (drawn > 0) {
			out += "\r\x1b[" + std::to_string(drawn) + "A"; // back to the report's first line
		}
		out += "\x1b[J";
		for (const std::string& line : lines) {
			out += line + "\n";
		}
		std::fwrite(out.data(), 1, out.size(), stdout);
		std::fflush(stdout);
		drawn = lines.size();
		// Until the next redraw, in short waits (Ctrl+C notifies nobody).
		const auto until = std::chrono::steady_clock::now() +
			std::chrono::milliseconds(static_cast<long long>(config.network.reportRefresh * 1000));
		std::unique_lock<std::mutex> guard(input->lock);
		while (!(done = over()) && std::chrono::steady_clock::now() < until) {
			input->changed.wait_for(guard, std::chrono::milliseconds(100));
		}
	}
	input->keyMode = false;
	{
		std::lock_guard<std::mutex> guard(input->lock);
		input->keys = 0;
	}
	std::printf("\x1b[?25h");
	std::fflush(stdout);
	log::pauseConsole(false);
}

// The prompt, until quit, Ctrl+C, or the pipeline stopping by itself.
void runPrompt(Running& r)
{
	const pipeline::Pipeline& p = r.pipeline;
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
			} else if (command == "network") {
				showNetwork(p, r.config, input);
			} else if (command == "config" || command.compare(0, 7, "config ") == 0 || command.compare(0, 7, "config\t") == 0) {
				configAtPrompt(r, trimmed(command.substr(6)));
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

int startPipeline(const Config& config, const std::string& configPath, bool background)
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
	// The web pages: the port taken now, so that a busy one stops the start
	// before the Steam logon.
	std::unique_ptr<web::DatabaseSide> side;
	std::unique_ptr<web::Pool> pool;
	std::unique_ptr<web::WebServer> server;
	if (config.web.enabled) {
		side = std::make_unique<web::DatabaseSide>(config);
		pool = std::make_unique<web::Pool>(config, static_cast<size_t>(config.web.threads));
		server = std::make_unique<web::WebServer>(config, *side, pool.get());
		if (!server->bind(error)) {
			return refuse("web: " + error);
		}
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
	std::string webLine = "The web pages are off (--no-server).";
	if (server) {
		side->start();
		server->start();
		webLine = "The web pages are at " + server->url() + (config.web.address == "0.0.0.0" ? " (every address)" : "");
		APIPP_LOG_INFO("web: serving at %s", server->url().c_str());
	}
	if (background) {
		util::reportStart(true, std::string());
		while (!stopRequested && p.running()) {
			std::this_thread::sleep_for(std::chrono::milliseconds(250));
		}
	} else {
		std::printf("API++ %s keeps the database %s up to date:\n%s\n%s\nType help for the commands.\n", APIPP_VERSION,
			config.database.database.c_str(), plan.c_str(), webLine.c_str());
		Running running{configPath, config, p, server.get(), side.get()};
		runPrompt(running);
		std::printf("Stopping: the request in flight ends, then what was fetched is stored...\n");
	}
	if (server) {
		server->stop();
		side->stop();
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
