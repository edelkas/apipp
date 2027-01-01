// apipp: a third-party API server for N++.
//
//   apipp [--config FILE] start [--daemon] [--port N] [--local] [--no-server]
//   apipp [--config FILE] config [NAME [VALUE] | NAME --reset]
//   apipp [--config FILE] init
//   apipp [--config FILE] seed levels [--fixture FILE]
//   apipp [--config FILE] seed userlevels [--restart] [--mode solo|coop|race]
//   apipp [--config FILE] blacklist --id N [--reason TEXT]
//   apipp [--config FILE] export FILE [--force] | import FILE
//   apipp version
//   apipp fixture build --levels DIR --out FILE
// The config defaults to apipp.toml in the working directory (docs/config.md).
//
// Tools for testing the Steam side and the server (README.md):
//   apipp steam logon  --steam-id ID [--token-env VAR]
//   apipp steam login  --steam-id ID --token-out FILE [--username-env VAR] [--password-env VAR] [--guard-file FILE]
//   apipp steam ticket --steam-id ID --out FILE [--token-env VAR] [--ownership FILE]
//   apipp get PATH --steam-id ID --ticket FILE [--user-id N] [--var NAME=VALUE]... --out FILE
//   apipp game REQUEST [options] --steam-id ID [--ownership FILE] [--debug-curl] [--login]
//   apipp game batch FILE --steam-id ID ...
//   apipp game REQUEST --server http://127.0.0.1:PORT   (a mock server: no Steam at all)
// `game` sends requests through N++'s own request code (npp/, src/gameside)
// on a Steam session kept alive for the run.
//
// Secrets (refresh tokens, passwords, tickets) are only read from the
// config, the environment or files and only written to files (mode 0600);
// nothing here prints them.

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include <chrono>
#include <memory>
#include <thread>

#include "app/commands.h"
#include "app/config.h"
#include "app/log.h"
#include "app/settings.h"
#include "gameside/gameside.h"
#include "steam/keeper.h"
#include "steam/session.h"
#include "steam/transport.h"
#include "util/daemon.h"
#include "util/files.h"

extern "C" void SteamAPI_RunCallbacks(); // src/gameside/steam_api.cpp

namespace {

const uint32_t kNppAppId = 230270;
const char* const kServerHost = "dojo.nplusplus.ninja";
const char* const kServerEndpoint = "/prod/steam/";

struct Args {
	std::vector<std::string> positional;
	std::map<std::string, std::vector<std::string>> options;

	std::string get(const std::string& name, const std::string& fallback = std::string()) const
	{
		auto it = options.find(name);
		return it == options.end() || it->second.empty() ? fallback : it->second.back();
	}
	bool has(const std::string& name) const { return options.count(name) != 0; }
};

Args parseArgs(int argc, char** argv, int from)
{
	// Options without a value.
	static const char* const kFlags[] = {"--debug-curl", "--login", "--no-app-id", "--no-steam-id", "--restart",
		"--version", "--help", "--no-simulate", "--redo", "--remove", "--daemon", "--force", "--local", "--no-server", "--reset"};
	Args a;
	for (int i = from; i < argc; i++) {
		const std::string arg = argv[i];
		bool flag = false;
		for (const char* f : kFlags) {
			flag = flag || arg == f;
		}
		if (flag) {
			a.options[arg.substr(2)].push_back("1");
		} else if (arg.compare(0, 2, "--") == 0 && i + 1 < argc) {
			a.options[arg.substr(2)].push_back(argv[++i]);
		} else {
			a.positional.push_back(arg);
		}
	}
	return a;
}

int fail(const std::string& message)
{
	std::fprintf(stderr, "apipp: %s\n", message.c_str());
	return 1;
}

std::string env(const std::string& name)
{
	const char* v = std::getenv(name.c_str());
	return v == nullptr ? std::string() : std::string(v);
}

bool readFile(const std::string& path, std::string& out) { return util::readFile(path, out); }

// A file only its owner can read, for secrets.
bool writePrivateFile(const std::string& path, const std::string& data) { return util::writePrivateFile(path, data); }

std::string trim(std::string s)
{
	while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) {
		s.pop_back();
	}
	return s;
}

bool fromHex(const std::string& hex, std::string& out)
{
	if (hex.size() % 2 != 0) {
		return false;
	}
	out.clear();
	for (size_t i = 0; i < hex.size(); i += 2) {
		char* end = nullptr;
		const std::string byte = hex.substr(i, 2);
		const long v = std::strtol(byte.c_str(), &end, 16);
		if (end != byte.c_str() + 2) {
			return false;
		}
		out.push_back(static_cast<char>(v));
	}
	return true;
}

std::string isoDate(uint32_t t)
{
	char buffer[32];
	const std::time_t tt = t;
	std::strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M:%S UTC", std::gmtime(&tt));
	return buffer;
}

void describeOwnership(const std::string& ticket, uint64_t steamId)
{
	steam::OwnershipTicketInfo info;
	std::string error;
	if (!steam::parseOwnershipTicket(ticket, info, error)) {
		std::printf("ownership ticket: %s\n", error.c_str());
		return;
	}
	std::printf("ownership ticket: %zu bytes, version %u, app %u, %s account, flags 0x%x, created %s, expires %s, "
		"signature %s\n",
		ticket.size(), info.version, info.appId, info.steamId == steamId ? "the expected" : "ANOTHER", info.flags,
		isoDate(info.created).c_str(), isoDate(info.expires).c_str(), info.signatureValid ? "valid" : "NOT VALID");
}

uint64_t steamIdOption(const Args& a)
{
	return std::strtoull(a.get("steam-id").c_str(), nullptr, 10);
}

std::string tokenFor(const Args& a, uint64_t steamId)
{
	return env(a.get("token-env", "STEAM_TOKEN_" + std::to_string(steamId)));
}

int steamLogon(const Args& a)
{
	const uint64_t steamId = steamIdOption(a);
	const std::string token = tokenFor(a, steamId);
	if (steamId == 0 || token.empty()) {
		return fail("give --steam-id, and the refresh token in STEAM_TOKEN_<id> or --token-env");
	}
	steam::SteamSession session;
	std::string error;
	if (!session.logOnWithToken(token, steamId, error)) {
		return fail(error);
	}
	std::printf("logged on through %s as the expected account; %zu game connect tokens\n",
		session.endpoint().c_str(), session.gcTokenCount());
	std::string ownership;
	if (!session.ownershipTicket(kNppAppId, ownership, error)) {
		session.disconnect();
		return fail(error);
	}
	describeOwnership(ownership, steamId);
	session.disconnect();
	return 0;
}

int steamLogin(const Args& a)
{
	const uint64_t steamId = steamIdOption(a);
	const std::string user = env(a.get("username-env", "STEAM_USERNAME_" + std::to_string(steamId)));
	const std::string password = env(a.get("password-env", "STEAM_PASSWORD_" + std::to_string(steamId)));
	const std::string out = a.get("token-out");
	// Without --steam-id the variables must be named, and the account the
	// login gives is reported.
	if ((steamId == 0 && (!a.has("username-env") || !a.has("password-env"))) || user.empty() || password.empty() ||
		out.empty()) {
		return fail("give --token-out, the account name and password in the environment, and --steam-id "
			"(or name the variables with --username-env and --password-env)");
	}
	std::string guard;
	if (a.has("guard-file")) {
		readFile(a.get("guard-file"), guard);
		guard = trim(guard);
	}
	steam::SteamSession session;
	steam::PasswordLoginResult result;
	std::string error;
	auto ask = [](int type, const std::string& hint) {
		std::fprintf(stderr, "Steam Guard: enter the %s%s%s: ", type == 2 ? "code Steam e-mailed" : "authenticator code",
			hint.empty() ? "" : " for ", hint.c_str());
		std::string code;
		std::getline(std::cin, code);
		return trim(code);
	};
	if (!session.passwordLogin(user, password, guard, ask, result, error)) {
		return fail(error);
	}
	if (steamId != 0 && result.steamId != steamId) {
		return fail("the account name belongs to another Steam ID");
	}
	if (steamId == 0) {
		std::printf("logged in as Steam ID %llu\n", static_cast<unsigned long long>(result.steamId));
	}
	if (!writePrivateFile(out, result.refreshToken + "\n")) {
		return fail("cannot write " + out);
	}
	uint64_t id = 0;
	int64_t nbf = 0, exp = 0;
	steam::refreshTokenInfo(result.refreshToken, id, nbf, exp);
	std::printf("refresh token written to %s (expires %s)\n", out.c_str(), isoDate(static_cast<uint32_t>(exp)).c_str());
	if (!result.guardData.empty() && a.has("guard-file")) {
		writePrivateFile(a.get("guard-file"), result.guardData + "\n");
		std::printf("Steam Guard machine token written to %s\n", a.get("guard-file").c_str());
	}
	return 0;
}

int steamTicket(const Args& a)
{
	const uint64_t steamId = steamIdOption(a);
	const std::string token = tokenFor(a, steamId);
	const std::string out = a.get("out");
	if (steamId == 0 || token.empty() || out.empty()) {
		return fail("give --steam-id, --out, and the refresh token in STEAM_TOKEN_<id> or --token-env");
	}
	steam::SteamSession session;
	std::string error;
	if (!session.logOnWithToken(token, steamId, error)) {
		return fail(error);
	}
	std::string ownership;
	const std::string cache = a.get("ownership");
	if (!cache.empty()) {
		std::string hex;
		steam::OwnershipTicketInfo info;
		std::string parseError;
		if (readFile(cache, hex) && fromHex(trim(hex), ownership) &&
			steam::parseOwnershipTicket(ownership, info, parseError) && info.signatureValid &&
			info.steamId == steamId && info.appId == kNppAppId && info.expires > std::time(nullptr) + 3600) {
			std::printf("reusing the ownership ticket in %s\n", cache.c_str());
		} else {
			ownership.clear();
		}
	}
	if (ownership.empty()) {
		if (!session.ownershipTicket(kNppAppId, ownership, error)) {
			session.disconnect();
			return fail(error);
		}
		if (!cache.empty()) {
			writePrivateFile(cache, steam::hexUpper(ownership) + "\n");
		}
	}
	describeOwnership(ownership, steamId);
	if (!session.setGamePlayed(kNppAppId, error)) {
		session.disconnect();
		return fail(error);
	}
	std::string ticket;
	if (!session.authSessionTicket(kNppAppId, ownership, ticket, error)) {
		session.disconnect();
		return fail(error);
	}
	session.setGamePlayed(0, error);
	session.disconnect();
	if (!writePrivateFile(out, steam::hexUpper(ticket) + "\n")) {
		return fail("cannot write " + out);
	}
	std::printf("ticket of %zu bytes registered with Steam and written to %s\n", ticket.size(), out.c_str());
	return 0;
}

std::string urlEscape(const std::string& s)
{
	std::string out;
	for (unsigned char c : s) {
		if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
			out.push_back(static_cast<char>(c));
		} else {
			char buffer[4];
			std::snprintf(buffer, sizeof(buffer), "%%%02X", c);
			out += buffer;
		}
	}
	return out;
}

int serverGet(const Args& a)
{
	if (a.positional.size() < 2) {
		return fail("give the request's path (get_scores, get_replay, query_levels, ...)");
	}
	const uint64_t steamId = steamIdOption(a);
	std::string ticket;
	if (steamId == 0 || !readFile(a.get("ticket"), ticket) || a.get("out").empty()) {
		return fail("give --steam-id, --ticket FILE and --out FILE");
	}
	// The game's query string: app_id, steam_id, user_id (when known),
	// steam_auth, then the request's vars (docs/protocol.md).
	std::string query = "app_id=" + std::to_string(kNppAppId) + "&steam_id=" + std::to_string(steamId);
	if (a.has("user-id")) {
		query += "&user_id=" + a.get("user-id");
	}
	query += "&steam_auth=" + trim(ticket);
	auto vars = a.options.find("var");
	if (vars != a.options.end()) {
		for (const std::string& v : vars->second) {
			const size_t eq = v.find('=');
			query += "&" + urlEscape(v.substr(0, eq)) + "=" + (eq == std::string::npos ? "" : urlEscape(v.substr(eq + 1)));
		}
	}
	int status = 0;
	std::string body, error;
	if (!steam::httpsGet(kServerHost, kServerEndpoint + a.positional[1] + "?" + query, 30000, status, body, error)) {
		return fail(error);
	}
	if (!writePrivateFile(a.get("out"), body)) {
		return fail("cannot write " + a.get("out"));
	}
	std::printf("HTTP %d, %zu bytes%s\n", status, body.size(),
		body == "-1337" ? " (-1337: not authenticated)" : body.empty() ? " (empty)" : "");
	return status == 200 ? 0 : 1;
}

// --- requests through the game's code -------------------------------------------

// Tickets for the game's request code, from a Steam session kept alive for
// the whole run (a ticket stops working soon after its session closes).
// The session logs on at the first ticket.
std::shared_ptr<steam::TicketKeeper> keeper;
uint64_t accountSteamId = 0; // the account of `game` requests

// A top-level member of a flat JSON object, found by its quoted name; enough
// for the login answer ({"user_id": N, "name": "..."}).
bool jsonIntField(const std::string& json, const std::string& name, int& value)
{
	const size_t at = json.find("\"" + name + "\"");
	if (at == std::string::npos) {
		return false;
	}
	const size_t colon = json.find(':', at);
	if (colon == std::string::npos) {
		return false;
	}
	char* end = nullptr;
	const long v = std::strtol(json.c_str() + colon + 1, &end, 10);
	if (end == json.c_str() + colon + 1) {
		return false;
	}
	value = static_cast<int>(v);
	return true;
}

bool jsonStringField(const std::string& json, const std::string& name, std::string& value)
{
	const size_t at = json.find("\"" + name + "\"");
	if (at == std::string::npos) {
		return false;
	}
	size_t i = json.find('"', json.find(':', at));
	if (i == std::string::npos) {
		return false;
	}
	value.clear();
	for (i++; i < json.size() && json[i] != '"'; i++) {
		if (json[i] == '\\' && i + 1 < json.size()) {
			i++; // escapes kept as their character (the length is what is shown)
		}
		value += json[i];
	}
	return true;
}


gameside::TicketSource makeTicketSource(const Args& a, uint64_t steamId)
{
	steam::TicketKeeper::Options options;
	options.refreshToken = tokenFor(a, steamId);
	options.steamId = steamId;
	options.appId = kNppAppId;
	options.ownershipCachePath = a.get("ownership");
	return [options](std::string& ticket) {
		std::string error;
		if (keeper == nullptr) {
			if (options.refreshToken.empty()) {
				std::fprintf(stderr, "apipp: no refresh token to make a ticket with\n");
				return false;
			}
			auto k = std::make_shared<steam::TicketKeeper>();
			if (!k->start(options, error)) {
				std::fprintf(stderr, "apipp: %s\n", error.c_str());
				return false;
			}
			keeper = k;
		}
		if (!keeper->ticket(ticket, error)) {
			std::fprintf(stderr, "apipp: %s\n", error.c_str());
			return false;
		}
		std::fprintf(stderr, "apipp: made a new ticket\n");
		return true;
	};
}

void report(const char* what, const gameside::Answer& answer, const std::string& out)
{
	std::printf("%s: %s, status %d, transport %d, %zu bytes%s, parsed %zu bytes\n", what,
		answer.completed ? "answered" : "NO ANSWER", answer.status, answer.transport, answer.body.size(),
		answer.body == "-1337" ? " (-1337)" : "", answer.parsed.size());
	if (answer.readByApipp) {
		std::printf("%s: the game's JSON reader rejected it (status %d): read by apipp\n", what, answer.gameStatus);
	}
	if (!out.empty()) {
		writePrivateFile(out, answer.body);
		if (!answer.parsed.empty()) {
			writePrivateFile(out + ".parsed", answer.parsed);
		}
	}
}

// What the game made of an answer, without names (their lengths only).
void describe(const char* what, const gameside::Answer& answer)
{
	if (std::strcmp(what, "scores") == 0 && answer.completed) {
		const gameside::Scores& s = answer.scores;
		std::printf("game: type %d, id %d, query %d, %d rows; mine: score %d rank %d replay %d\n", s.levelType, s.id,
			s.queryType, s.count, s.mine.score, s.mine.rank, s.mine.replayId);
		for (const gameside::Score& r : s.rows) {
			std::printf("  rank %d score %d replay %d user %d name %zu bytes\n", r.rank, r.score, r.replayId,
				r.userId, r.name.size());
		}
	}
	if ((std::strcmp(what, "replay") == 0 || std::strcmp(what, "replay-by-player") == 0) && answer.completed) {
		const gameside::Replay& r = answer.replay;
		std::printf("game: type %d, replay %u, level %d, player %d, matched %d, %zu bytes", r.levelType, r.replayId,
			r.levelId, r.playerId, r.matched ? 1 : 0, r.data.size());
		if (answer.body.size() >= 16) {
			uint32_t h[4];
			std::memcpy(h, answer.body.data(), 16);
			std::printf("; header %u %u %u %u", h[0], h[1], h[2], h[3]);
		}
		std::printf("\n");
	}
}

bool isLocalServer(const std::string& url)
{
	const char* const kLocal[] = {"http://127.0.0.1:", "http://127.0.0.1/", "http://localhost:", "http://localhost/"};
	for (const char* prefix : kLocal) {
		if (url.compare(0, std::strlen(prefix), prefix) == 0) {
			return true;
		}
	}
	return false;
}

int runRequest(const std::string& what, const Args& a);

int gameRequest(const Args& a)
{
	if (a.positional.size() < 2) {
		return fail("give the request: login, scores, replay, replay-by-player, levels, search, recover; "
			"for a mock server (--server http://127.0.0.1:PORT) also submit-score, submit-level, "
			"submit-built-in, flag, ftnpp");
	}
	const std::string what = a.positional[1];
	const std::string server = a.get("server");
	const bool mock = !server.empty() && isLocalServer(server);
	if (!server.empty() && !mock) {
		return fail("--server must be a local mock (http://127.0.0.1 or http://localhost)");
	}
	const bool changesData = what == "submit-score" || what == "submit-level" || what == "submit-built-in" ||
		what == "flag" || what == "ftnpp";
	if (changesData && !mock) {
		return fail(what + " is only sent to a mock server: give --server http://127.0.0.1:PORT");
	}
	uint64_t steamId = steamIdOption(a);
	if (mock) {
		// No Steam at all: a placeholder account and ticket.
		if (steamId == 0) {
			steamId = 1;
		}
		gameside::setSteamAccount(steamId, [](std::string& ticket) {
			ticket = "MOCK-TICKET-0123";
			return true;
		});
	} else {
		if (steamId == 0) {
			return fail("give --steam-id");
		}
		accountSteamId = steamId;
		gameside::setSteamAccount(steamId, makeTicketSource(a, steamId));
	}
	gameside::Settings settings;
	settings.debugCurl = a.has("debug-curl");
	if (mock) {
		settings.serverName = server;
	}
	gameside::init(settings);
	if (a.has("user-id")) {
		gameside::setUserId(std::atoi(a.get("user-id").c_str()));
	}
	if (a.has("login") && what != "login") {
		const gameside::Answer answer = gameside::login();
		report("login", answer, std::string());
		std::printf("user id %d, name of %zu bytes\n", gameside::userId(), gameside::userName().size());
	}
	int rc = 0;
	if (what == "batch") {
		// One request per line ("scores --id 0 --query 3 --out f.json"), on
		// one ticket; '#' starts a comment, "sleep N" waits N seconds.
		std::ifstream in(a.positional.size() > 2 ? a.positional[2] : std::string());
		if (!in) {
			rc = fail("give the batch file");
		}
		std::string line;
		while (rc == 0 && std::getline(in, line)) {
			std::istringstream words(line);
			std::vector<std::string> tokens{"game"};
			for (std::string w; words >> w;) {
				tokens.push_back(w);
			}
			if (tokens.size() < 2 || tokens[1][0] == '#') {
				continue;
			}
			if (tokens[1] == "sleep" && tokens.size() > 2) {
				const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(std::atoi(tokens[2].c_str()));
				while (std::chrono::steady_clock::now() < until) {
					SteamAPI_RunCallbacks(); // as the game's frame loop would
					std::this_thread::sleep_for(std::chrono::milliseconds(50));
				}
				continue;
			}
			std::vector<char*> argv;
			for (std::string& t : tokens) {
				argv.push_back(&t[0]);
			}
			std::printf("== %s\n", line.c_str());
			const Args one = parseArgs(static_cast<int>(argv.size()), argv.data(), 0);
			runRequest(one.positional[1], one);
		}
	} else {
		rc = runRequest(what, a);
	}
	gameside::shutdown();
	if (keeper != nullptr) {
		keeper->stop(); // N++ no longer played; the connection closed
		keeper.reset();
	}
	return rc;
}

// One request through the game's code (gameside already set up).
int runRequest(const std::string& what, const Args& a)
{
	const std::string out = a.get("out");
	auto num = [&](const char* name, long fallback) {
		return a.has(name) ? std::strtol(a.get(name).c_str(), nullptr, 10) : fallback;
	};
	auto fileOr = [&](const char* name, const std::string& fallback) {
		std::string data;
		return a.has(name) && readFile(a.get(name), data) ? data : fallback;
	};
	const bool changesData = what == "submit-score" || what == "submit-level" || what == "submit-built-in" ||
		what == "flag" || what == "ftnpp";
	if (changesData && !gameside::mockServer()) {
		return fail(what + " is only sent to a mock server");
	}
	gameside::Answer answer;
	if (what == "raw" && !gameside::mockServer()) {
		// A GET built by hand, to test what the server accepts:
		//   raw PATH [--var k=v]... [--auth valid|garbage|empty|none|short]
		//   [--no-app-id] [--no-steam-id] [--app-id N] [--steam-id-value N]
		//   [--user-id-value N] [--timeout S] [--out FILE]
		// The ticket is minted once (it ends the game's: see the login above).
		static std::string ticket;
		std::string error;
		if (ticket.empty() && (keeper == nullptr || !keeper->ticket(ticket, error))) {
			return fail("no ticket: " + error);
		}
		if (a.positional.size() < 3) {
			return fail("raw: give the path");
		}
		std::string query;
		auto add = [&query](const std::string& k, const std::string& v) {
			query += (query.empty() ? "" : "&") + k + "=" + v;
		};
		if (!a.has("no-app-id")) {
			add("app_id", a.has("app-id") ? a.get("app-id") : std::to_string(kNppAppId));
		}
		if (!a.has("no-steam-id")) {
			add("steam_id", a.has("steam-id-value") ? a.get("steam-id-value") : std::to_string(accountSteamId));
		}
		if (a.has("user-id-value")) {
			add("user_id", a.get("user-id-value"));
		}
		const std::string auth = a.has("auth") ? a.get("auth") : "valid";
		if (auth == "valid") {
			add("steam_auth", steam::hexUpper(ticket));
		} else if (auth == "garbage") {
			add("steam_auth", steam::hexUpper(std::string(ticket.size(), '\x5a')));
		} else if (auth == "short") {
			add("steam_auth", steam::hexUpper(ticket.substr(0, 60))); // the GC token and session header only
		} else if (auth == "empty") {
			add("steam_auth", "");
		}
		auto vars = a.options.find("var");
		if (vars != a.options.end()) {
			for (const std::string& v : vars->second) {
				const size_t eq = v.find('=');
				add(urlEscape(v.substr(0, eq)), eq == std::string::npos ? "" : urlEscape(v.substr(eq + 1)));
			}
		}
		const int timeoutMs = a.has("timeout") ? std::atoi(a.get("timeout").c_str()) * 1000 : 30000;
		int status = 0;
		std::string body;
		const auto started = std::chrono::steady_clock::now();
		const bool ok = steam::httpsGet(kServerHost, kServerEndpoint + a.positional[2] + "?" + query, timeoutMs,
			status, body, error);
		const long ms = static_cast<long>(std::chrono::duration_cast<std::chrono::milliseconds>(
			std::chrono::steady_clock::now() - started).count());
		if (!ok) {
			std::printf("raw: failed after %ld ms: %s\n", ms, error.c_str());
			return 1;
		}
		if (!out.empty()) {
			writePrivateFile(out, body);
		}
		// Never the body itself: an error page echoes the query (steam_auth).
		std::printf("raw: HTTP %d after %ld ms, %zu bytes%s\n", status, ms, body.size(),
			body == "-1337" ? " (-1337)" : body == "-1" ? " (-1)" : body.empty() ? " (empty)" : "");
		return 0;
	}
	if (what == "login" && !gameside::mockServer()) {
		// Not through the game's builder: with no stats it would send heap
		// bytes as the "stats" part (docs/protocol.md). Our own POST instead,
		// as inne sends it: no replays or play counts (16 zero bytes), no stats.
		std::string ticket, error;
		if (keeper == nullptr || !keeper->ticket(ticket, error)) {
			return fail("no ticket for the login: " + error);
		}
		const std::string path = "/prod/steam/login?app_id=" + std::to_string(kNppAppId) +
			"&steam_id=" + std::to_string(accountSteamId) +
			"&steam_auth=" + steam::hexUpper(ticket);
		steam::MultipartForm form;
		form.text("size", "16");
		form.text("stats_size", "0");
		form.file("data", std::string(16, '\0'));
		form.file("stats", std::string());
		int status = 0;
		std::string body;
		if (!steam::httpsRequest("dojo.nplusplus.ninja", "POST", path, form.contentType(), form.finish(), 15000,
				status, body, error)) {
			return fail("login: " + error);
		}
		int userId = -1;
		std::string name;
		jsonIntField(body, "user_id", userId);
		jsonStringField(body, "name", name);
		std::printf("login: HTTP %d, %zu bytes%s; user id %d, name of %zu bytes\n", status, body.size(),
			body == "-1337" ? " (-1337)" : "", userId, name.size());
		if (!out.empty()) {
			writePrivateFile(out, body);
		}
		if (status == 200 && userId != -1) {
			gameside::setUserId(userId); // the game's requests carry it from now on
		}
		return 0;
	}
	if (what == "login") {
		answer = gameside::login();
		report("login", answer, out);
		std::printf("user id %d, name of %zu bytes\n", gameside::userId(), gameside::userName().size());
		return 0;
	} else if (what == "scores") {
		answer = gameside::getHighScores(num("id", 0), num("type", 0), num("query", 0));
	} else if (what == "replay") {
		answer = gameside::getReplay(num("replay-id", 0), num("type", 0));
	} else if (what == "replay-by-player") {
		answer = gameside::getReplayByPlayer(num("id", 0), num("player", 0), num("type", 0));
	} else if (what == "levels") {
		answer = gameside::queryUserLevels(num("mode", 0), num("source", 10), num("type", 0),
			static_cast<unsigned int>(num("player", -1)), num("page", 0));
	} else if (what == "search") {
		answer = gameside::searchUserLevels(num("mode", 0), num("type", 0), a.get("text"), num("page", 0));
	} else if (what == "recover") {
		answer = gameside::restoreProgress();
	} else if (what == "submit-score") {
		std::string check;
		if (!fromHex(a.get("ninja-check"), check) || check.size() != 20) {
			check.assign(20, '\x11');
		}
		answer = gameside::submitScore(num("id", 0), num("type", 0), num("score", 0), check,
			fileOr("replay-file", std::string("REPLAY-BYTES")));
	} else if (what == "submit-level") {
		answer = gameside::submitLevel(num("mode", 0), a.has("name") ? a.get("name") : "mock level",
			fileOr("data-file", std::string("LEVEL-BYTES")), a.has("ninja-check") ? a.get("ninja-check") : "CHECK");
	} else if (what == "submit-built-in") {
		answer = gameside::submitBuiltInLevel(num("mode", 0), num("level-id", 0),
			a.has("name") ? a.get("name") : "mock level", fileOr("data-file", std::string("LEVEL-BYTES")));
	} else if (what == "flag") {
		answer = gameside::flag(num("id", 0), num("type", 0));
	} else if (what == "ftnpp") {
		answer = gameside::followTrackPlusPlus(num("action", 0), num("id", 0), num("type", 0));
	} else {
		return fail("unknown request " + what);
	}
	report(what.c_str(), answer, out);
	describe(what.c_str(), answer);
	return 0;
}

} // namespace


namespace {

// main's arguments, for `start --daemon` on Windows (a copy of the process).
int mainArgc = 0;
char** mainArgv = nullptr;

const char* const kUsage =
	"usage: apipp [--config FILE] COMMAND\n"
	"\n"
	"  start [--daemon] [--port N] [--local] [--no-server]\n"
	"                                keep the database up to date from the server, with a prompt\n"
	"                                (help, network, quit); --daemon: in the background instead.\n"
	"                                Serves the web pages ([web]; --port, --local: 127.0.0.1 only,\n"
	"                                --no-server: none)\n"
	"  config [NAME [VALUE] | NAME --reset]\n"
	"                                show the settings (all, a section's: web, or one: web.port),\n"
	"                                or change one in the config file (--reset: back to its default)\n"
	"  init                          create the database and its tables\n"
	"  upgrade                       take the database's schema to this version's\n"
	"  seed levels [--fixture FILE]  the official levels, episodes and stories (and their maps)\n"
	"  seed players --fixture FILE   players and names from a players fixture\n"
	"  seed scores --fixture FILE    runs and replays from a scores fixture (not simulated)\n"
	"  seed userlevels [--restart] [--mode solo|coop|race]\n"
	"                                every userlevel, from the server's newest lists (resumable)\n"
	"  blacklist --id N [--reason TEXT] | --id N --remove\n"
	"                                blacklist a player, or take them off; re-ranks their boards\n"
	"  scores fetch --board B --id N [--to M] [--no-simulate]\n"
	"                                the boards' global top 20: new runs, replays, players, simulated\n"
	"  scores simulate [--board B [--id N]] [--redo]\n"
	"                                simulate the runs not simulated yet (--redo: all) with ngine\n"
	"  scores status                 a summary of the scores and replays\n"
	"  scores refresh [--board B [--id N]]\n"
	"                                recompute the bests, ranks and score counts\n"
	"                                (B: level, episode, story or userlevel)\n"
	"  export FILE [--force]         the whole database to a dump file (docs/dump.md)\n"
	"  import FILE                   a dump into the database: adds what it lacks, keeps what it has\n"
	"  version                       the version, build and libraries\n"
	"  fixture build --levels DIR --out FILE\n"
	"                                make the levels fixture from the game's NPP/Levels\n"
	"  fixture players|scores --source-db NAME --out FILE\n"
	"                                make a players / scores fixture from an archive database\n"
	"                                (raw_players; raw_scores and raw_demos: an inne dump)\n"
	"\n"
	"The config defaults to apipp.toml in the working directory (docs/config.md).\n"
	"Testing tools: apipp steam ..., apipp get ..., apipp game ... (README.md).\n";

// Loads the config (--config, else apipp.toml) and opens the log.
bool setUp(const Args& a, app::Config& config)
{
	const std::string path = a.get("config", "apipp.toml");
	std::string error;
	if (!app::loadConfig(path, config, error)) {
		std::fprintf(stderr, "apipp: %s\n", error.c_str());
		return false;
	}
	const std::vector<std::string>& names = gameside::requestPathNames();
	for (const auto& p : config.server.paths) {
		if (std::find(names.begin(), names.end(), p.first) == names.end()) {
			std::fprintf(stderr, "apipp: %s: [server.paths] has no request \"%s\"\n", path.c_str(), p.first.c_str());
			return false;
		}
	}
	if (!app::log::open(config.log.path, app::log::parseLevel(config.log.level),
			app::log::parseLevel(config.log.consoleLevel), config.log.append, error)) {
		std::fprintf(stderr, "apipp: %s\n", error.c_str());
		return false;
	}
	return true;
}

bool parseId(const std::string& text, int64_t& id)
{
	char* end = nullptr;
	const unsigned long long v = std::strtoull(text.c_str(), &end, 10);
	if (text.empty() || *end != '\0' || text[0] == '-' || v > 0xffffffffULL) {
		return false;
	}
	id = static_cast<int64_t>(v);
	return true;
}

int serviceCommand(const std::string& command, const Args& a)
{
	app::Config config;
	if (!setUp(a, config)) {
		return 1;
	}
	APIPP_LOG_DEBUG("apipp %s: %s", APIPP_VERSION, command.c_str());
	int rc = 2;
	if (command == "start") {
		// The web server's options win over [web].
		if (a.has("port")) {
			char* end = nullptr;
			const long port = std::strtol(a.get("port").c_str(), &end, 10);
			if (a.get("port").empty() || *end != '\0' || port < 1 || port > 65535) {
				return fail("start: --port takes a port, 1 to 65535");
			}
			config.web.port = static_cast<int>(port);
		}
		if (a.has("local")) {
			config.web.address = "127.0.0.1";
		}
		if (a.has("no-server")) {
			config.web.enabled = false;
		}
		if (a.has("daemon") && !util::isDaemon()) {
			std::string error;
			const int status = util::daemonize(mainArgc, mainArgv, error);
			if (status >= 0) {
				// The foreground process: the background one runs (or not).
				if (!error.empty()) {
					std::fprintf(stderr, "apipp: %s\n", error.c_str());
				}
				app::log::close();
				return status;
			}
		}
		rc = app::startPipeline(config, a.get("config", "apipp.toml"), util::isDaemon());
	} else if (command == "init") {
		rc = app::initDatabase(config);
	} else if (command == "upgrade") {
		rc = app::upgradeDatabase(config);
	} else if (command == "seed" && a.positional.size() >= 2 && a.positional[1] == "levels") {
		rc = app::seedLevels(config, a.get("fixture"));
	} else if (command == "seed" && a.positional.size() >= 2 && a.positional[1] == "userlevels") {
		int mode = -1;
		const std::string m = a.get("mode");
		if (m == "solo" || m == "0") {
			mode = 0;
		} else if (m == "coop" || m == "1") {
			mode = 1;
		} else if (m == "race" || m == "2") {
			mode = 2;
		} else if (!m.empty()) {
			std::fprintf(stderr, "apipp: --mode is solo, coop or race\n");
			return 2;
		}
		rc = app::seedUserlevels(config, a.has("restart"), mode);
	} else if (command == "seed" && a.positional.size() >= 2 &&
		(a.positional[1] == "players" || a.positional[1] == "scores")) {
		if (!a.has("fixture")) {
			std::fprintf(stderr, "apipp: seed %s --fixture FILE\n", a.positional[1].c_str());
			return 2;
		}
		rc = a.positional[1] == "players" ? app::seedPlayers(config, a.get("fixture"))
			: app::seedScores(config, a.get("fixture"));
	} else if (command == "seed") {
		std::fprintf(stderr, "apipp: seed levels, players, scores or userlevels\n");
	} else if (command == "export" || command == "import") {
		if (a.positional.size() != 2) {
			std::fprintf(stderr, "apipp: %s FILE%s\n", command.c_str(), command == "export" ? " [--force]" : "");
			return 2;
		}
		rc = command == "export" ? app::exportDatabase(config, a.positional[1], a.has("force"))
			: app::importDatabase(config, a.positional[1]);
	} else if (command == "blacklist") {
		char* end = nullptr;
		const std::string id = a.get("id");
		const unsigned long v = std::strtoul(id.c_str(), &end, 10);
		if (id.empty() || *end != '\0' || v > 0xffffffffUL) {
			std::fprintf(stderr, "apipp: blacklist --id N [--reason TEXT]\n");
			return 2;
		}
		rc = app::blacklistPlayer(config, static_cast<uint32_t>(v), a.get("reason"), a.has("remove"));
	} else if (command == "fixture") {
		const std::string what = a.positional.size() >= 2 ? a.positional[1] : std::string();
		if ((what != "players" && what != "scores") || !a.has("source-db") || !a.has("out")) {
			std::fprintf(stderr, "apipp: fixture players|scores --source-db NAME --out FILE\n");
			return 2;
		}
		rc = what == "players" ? app::buildPlayersFixture(config, a.get("source-db"), a.get("out"))
			: app::buildScoresFixture(config, a.get("source-db"), a.get("out"));
	} else if (command == "scores" || command == "export" || command == "import") {
		const std::string sub = a.positional.size() >= 2 ? a.positional[1] : std::string();
		int64_t id = -1;
		int64_t to = -1;
		if ((a.has("id") && !parseId(a.get("id"), id)) || (a.has("to") && !parseId(a.get("to"), to))) {
			std::fprintf(stderr, "apipp: --id and --to are ids (0 and up)\n");
			return 2;
		}
		if (sub == "status") {
			rc = app::printScoresStatus(config);
		} else if (sub == "fetch") {
			if (!a.has("board") || id < 0 || (to >= 0 && to < id)) {
				std::fprintf(stderr, "apipp: scores fetch --board B --id N [--to M]\n");
				return 2;
			}
			rc = app::fetchScores(config, a.get("board"), static_cast<uint32_t>(id),
				static_cast<uint32_t>(to >= 0 ? to : id), !a.has("no-simulate"));
		} else if ((sub == "simulate" || sub == "refresh") && (id < 0 || a.has("board"))) {
			rc = sub == "simulate" ? app::simulateScores(config, a.get("board"), id, a.has("redo"))
				: app::refreshScores(config, a.get("board"), id);
		} else {
			std::fprintf(stderr, "apipp: scores status, fetch, simulate or refresh (--id needs --board)\n");
		}
	}
	app::log::close();
	return rc;
}

} // namespace

int main(int argc, char** argv)
{
#ifdef _WIN32
	std::setvbuf(stdout, nullptr, _IONBF, 0); // MSVC has no line buffering; keeps stdout in step with stderr
#else
	std::setvbuf(stdout, nullptr, _IOLBF, 0); // keeps stdout in step with stderr in a pipe
#endif
	mainArgc = argc;
	mainArgv = argv;
	const Args all = parseArgs(argc, argv, 1);
	const std::string command = all.positional.empty() ? std::string() : all.positional[0];
	if (command == "version" || all.has("version")) {
		return app::printVersion();
	}
	if (command == "start" || command == "init" || command == "upgrade" || command == "seed" || command == "blacklist" ||
		command == "scores" || command == "export" || command == "import") {
		return serviceCommand(command, all);
	}
	if (command == "config") {
		// The settings: no log, no database (and the file need not exist yet).
		return app::configCommand(all.get("config", "apipp.toml"),
			std::vector<std::string>(all.positional.begin() + 1, all.positional.end()), all.has("reset"));
	}
	if (command == "fixture" && all.positional.size() >= 2 && all.positional[1] != "build") {
		return serviceCommand(command, all);
	}
	if (command == "fixture") {
		if (all.positional.size() < 2 || all.positional[1] != "build" || !all.has("levels") || !all.has("out")) {
			std::fprintf(stderr, "apipp: fixture build --levels DIR --out FILE\n");
			return 2;
		}
		return app::buildLevelsFixture(all.get("levels"), all.get("out"));
	}
	if (command == "game") {
		return gameRequest(all);
	}
	if (command == "steam" && argc >= 3) {
		const Args a = parseArgs(argc, argv, 3);
		if (std::strcmp(argv[2], "logon") == 0) {
			return steamLogon(a);
		}
		if (std::strcmp(argv[2], "login") == 0) {
			return steamLogin(a);
		}
		if (std::strcmp(argv[2], "ticket") == 0) {
			return steamTicket(a);
		}
	}
	if (command == "get") {
		return serverGet(all);
	}
	std::fprintf(command.empty() || all.has("help") ? stdout : stderr, "%s", kUsage);
	return command.empty() || all.has("help") ? 0 : 2;
}
