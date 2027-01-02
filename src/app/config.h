#pragma once

// API++'s settings, from a TOML file (docs/config.md lists every key;
// apipp.example.toml is a commented example). Secrets may be given in the
// file or, better, named by environment variable (the *_env keys); the
// variable wins when both are set.

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace app {

struct Config {
	struct General {
		std::string ngine = "ngine"; // the ngine executable (a path, or a name on the PATH)
	} general;

	struct Database {
		std::string host = "127.0.0.1";
		int port = 3306;
		std::string socket;             // a Unix socket or Windows named pipe instead of TCP (optional)
		std::string user = "apipp";
		std::string password;           // or the variable password_env names
		std::string passwordEnv;
		std::string database = "apipp";
	} database;

	struct Steam {
		uint64_t steamId = 0;           // 0: the account the login gives (else they must match)
		std::string username;           // or the variable username_env names
		std::string usernameEnv;
		std::string password;           // or password_env's
		std::string passwordEnv;
		std::string refreshToken;       // or refresh_token_env's; skips the password login
		std::string refreshTokenEnv;
		std::string tokenFile;          // where the password login's refresh token is kept (0600); optional
		std::string guardFile;          // Steam Guard's machine token (0600); optional
		std::string ownershipFile;      // the app ownership ticket, reused for weeks (0600); optional
	} steam;

	struct Log {
		std::string path = "apipp.log"; // "" for none
		std::string level = "info";     // error, warning, info, debug
		std::string consoleLevel = "warning"; // what also goes to stderr ("none" for nothing)
		bool append = true;             // false: start the file anew on each run
	} log;

	struct Server {
		std::string url = "https://dojo.nplusplus.ninja"; // scheme and host (and port)
		std::string endpoint = "prod/steam";               // the path before each request's own
		int timeout = 30;               // seconds a request may take
		int retries = 3;                // more tries for a failed request (not -1337, which re-tickets)
		int retryDelay = 10;            // seconds between them
		// Each request's path, by the game's svar name without "server_url_"
		// (get_scores, get_replay, query_levels, ...): the defaults are the
		// game's; only the ones given here change.
		std::map<std::string, std::string> paths;
	} server;

	// The intervals of `apipp start` (docs/pipeline.md), in seconds: 0 is
	// full throttle (one request after another), -1 turns the task off.
	struct Userlevels {
		int newestInterval = 300;       // between reads of each mode's newest page (page 0)
		int sweepInterval = 3600;       // between reads of one older page per mode, round and round
		unsigned int firstId = 20000;   // ids below are official levels
	} userlevels;

	struct Scores {
		int campaignInterval = 20;      // between get_scores of the campaign's boards, round and round
		int userlevelInterval = 10;     // between get_scores of the userlevels, round and round
		int userlevelNewestEvery = 10;  // ... 1 in this many goes to one of the newest userlevels (0: none)
		int userlevelNewestCount = 100; // ... the newest this many, from the newest down, round and round
		int replayInterval = 5;         // between get_replay requests, up to the highest replay id known
		int replayRetryInterval = 86400; // before a failed replay (every try) is asked for again; -1 never
	} scores;

	// The server figures (docs/pipeline.md, the network report).
	struct Network {
		double rateWindow = 300;        // seconds the rates are over
		double reportRefresh = 1;       // seconds between the report's refreshes
		bool color = true;              // ANSI colors in the report, where the terminal shows them
	} network;

	// The web pages `apipp start` serves (docs/web.md).
	struct Web {
		bool enabled = true;            // false: no web server (start --no-server)
		std::string address = "0.0.0.0"; // where to listen (start --local: 127.0.0.1)
		int port = 0;                   // 0: 80, or 443 with TLS (start --port)
		std::string tlsCert;            // PEM certificate (chain) and key: HTTPS when both are given
		std::string tlsKey;
		int threads = 8;                // requests served at once
		std::string gameDir;            // N++'s NPP folder: its Fonts/Sys*.otf ("" none)
		int latestLevelScores = 5;      // rows of the latest highscores: levels
		int latestEpisodeScores = 3;    // ... episodes
		int latestStoryScores = 3;      // ... stories
		int latestTop = 20;             // ... only runs ranked this high (0th to 19th); 0 any rank
		int latestUserlevels = 5;       // rows of the latest userlevels
		double latestRefresh = 10;      // seconds between reads of those lists
		double statsRefresh = 60;       // seconds between recounts of the stats
		double rankingsRefresh = 300;   // seconds a computed ranking or spreads list is kept (0: computed for each page)
		int maxesMinTies = 2;           // the maxes function's boards: at least this many runs tied for 0th (2 to 1,000,000)
		int searchMax = 1000;           // search results sent at most (the browser pages them)
		int searchPage = 20;            // ... shown per page at first (10 to 100)
		std::string palette = "vasquez"; // the default; each visitor may pick another (the Config box)
		bool frame = true;              // a frame of tiles around the pages, as around a level in play
		// The pages' colours: a swatch and an index in it, as the game names
		// its colours (src/web/palettes.h).
		struct Colour {
			std::string swatch;
			int index;
		};
		struct Colours {
			Colour background{"BACKGROUND", 2};  // the play area's background
			Colour solid{"BACKGROUND", 0};       // the tiles: bars and table headers
			Colour border{"BACKGROUND", 1};      // the tiles' outline
			Colour text{"NINJA", 0};             // text on the background
			Colour link{"NINJA", 1};             // links on the background
			Colour solidText{"MENU", 28};        // text on the solid colour (the level's name in play)
			Colour solidLink{"TIME_BAR", 0};     // links on it (the time bar's time left)
		} colors;
		struct Link {
			std::string name;
			std::string url;
		};
		std::vector<Link> links = {{"Discord", "https://discord.gg/nplusplus"}};

		// The port to listen on.
		int effectivePort() const { return port != 0 ? port : (tlsCert.empty() ? 80 : 443); }
	} web;
};

// Reads `path` into `config` (keys missing from the file keep their
// defaults, unknown keys are an error). False with `error` set on failure.
bool loadConfig(const std::string& path, Config& config, std::string& error);
// The same from the file's text (`path` names it in errors).
bool loadConfigText(const std::string& text, const std::string& path, Config& config, std::string& error);

// The value of `name` in the environment, or "".
std::string environment(const std::string& name);

// -- The settings, one by one (the config command, src/app/config_command.cpp)

// What a change of the setting needs while `apipp start` runs: a restart,
// or it is taken at once by the part that uses it.
enum class Live {
	Restart,  // the database, the Steam account, the server, the web server's socket...
	Log,      // the log's levels
	Pipeline, // the tasks' intervals
	Network,  // the network report and the rates' window
	Web,      // what the pages show and how
};

enum class FieldType { String, Secret, Integer, Unsigned, Seconds, Boolean, SteamId, StringMap, Colour, Links };

struct Field {
	const char* section; // "web", "web.colors"
	const char* key;     // "port"
	FieldType type;
	double low, high;    // Integer, Seconds: the range
	Live live;
	void* (*at)(Config&); // the field in a config
	std::string name() const { return std::string(section) + "." + key; }
};

// Every setting, in the file's order (sections as in docs/config.md).
const std::vector<Field>& configFields();
// The setting named "section.key", or null.
const Field* findField(const std::string& name);
// A field's value as TOML ("8080", "\"vasquez\"", "[\"MENU\", 28]");
// a secret's as "" (never shown).
std::string fieldValue(const Field& f, const Config& config);
bool sameValue(const Field& f, const Config& a, const Config& b);
void copyField(const Field& f, Config& to, const Config& from);
// Reads one field from TOML text (`literal`, a value as in the file) into
// `config`, checked as loadConfig checks it alone (its type and range).
bool readField(const Field& f, const std::string& literal, Config& config, std::string& error);
// A TOML basic string: "a \"b\"\n".
std::string tomlString(const std::string& s);

} // namespace app
