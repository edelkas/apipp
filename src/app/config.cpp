#include "config.h"

#include <cstdio>
#include <cstdlib>
#include <optional>
#include <set>
#include <sstream>

#include <toml++/toml.hpp>

#include "web/palettes.h"

namespace app {

std::string environment(const std::string& name)
{
	if (name.empty()) {
		return std::string();
	}
	const char* value = std::getenv(name.c_str());
	return value == nullptr ? std::string() : std::string(value);
}

namespace {

// Reads one table's keys into their fields, checking types and refusing
// keys it does not know (a typo would otherwise go unnoticed).
class Section {
public:
	Section(const toml::table* table, std::string name, std::string& error)
		: table_(table), name_(std::move(name)), error_(error) {}

	void string(const char* key, std::string& out)
	{
		known_.insert(key);
		if (const toml::node* node = find(key)) {
			if (auto v = node->value<std::string>()) {
				out = *v;
			} else {
				fail(key, "a string");
			}
		}
	}
	void integer(const char* key, int& out, long long low, long long high)
	{
		known_.insert(key);
		if (const toml::node* node = find(key)) {
			auto v = node->value<long long>();
			if (v && *v >= low && *v <= high) {
				out = static_cast<int>(*v);
			} else {
				fail(key, "an integer from " + std::to_string(low) + " to " + std::to_string(high));
			}
		}
	}
	// A number of seconds: an integer or a float, from low to high.
	void seconds(const char* key, double& out, double low, double high)
	{
		known_.insert(key);
		if (const toml::node* node = find(key)) {
			auto v = node->value<double>(); // (toml++ converts integers too)
			if (v && *v >= low && *v <= high) {
				out = *v;
			} else {
				char range[64];
				std::snprintf(range, sizeof range, "a number of seconds from %g to %g", low, high);
				fail(key, range);
			}
		}
	}
	void unsignedInteger(const char* key, unsigned int& out)
	{
		int v = static_cast<int>(out);
		integer(key, v, 0, 0x7fffffff);
		out = static_cast<unsigned int>(v);
	}
	void boolean(const char* key, bool& out)
	{
		known_.insert(key);
		if (const toml::node* node = find(key)) {
			if (auto v = node->value<bool>()) {
				out = *v;
			} else {
				fail(key, "true or false");
			}
		}
	}
	// A SteamID64: an integer or a string of digits.
	void steamId(const char* key, uint64_t& out)
	{
		known_.insert(key);
		if (const toml::node* node = find(key)) {
			if (auto v = node->value<long long>(); v && *v >= 0) {
				out = static_cast<uint64_t>(*v);
			} else if (auto s = node->value<std::string>()) {
				char* end = nullptr;
				out = std::strtoull(s->c_str(), &end, 10);
				if (s->empty() || *end != '\0') {
					fail(key, "a SteamID64");
				}
			} else {
				fail(key, "a SteamID64");
			}
		}
	}
	// A secret: the value itself, or the environment variable `key`_env
	// names (which wins when it is set).
	void secret(const char* key, std::string& out)
	{
		string(key, out);
		std::string variable;
		const std::string envKey = std::string(key) + "_env";
		known_.insert(envKey);
		if (const toml::node* node = find(envKey.c_str())) {
			if (auto v = node->value<std::string>()) {
				variable = *v;
			} else {
				fail(envKey.c_str(), "a string");
			}
		}
		const std::string value = environment(variable);
		if (!value.empty()) {
			out = value;
		}
	}
	// A sub-table of strings, any keys.
	void stringMap(const char* key, std::map<std::string, std::string>& out)
	{
		known_.insert(key);
		if (const toml::node* node = find(key)) {
			const toml::table* t = node->as_table();
			if (t == nullptr) {
				fail(key, "a table");
				return;
			}
			for (const auto& [k, v] : *t) {
				if (auto s = v.value<std::string>()) {
					out[std::string(k.str())] = *s;
				} else {
					fail((std::string(key) + "." + std::string(k.str())).c_str(), "a string");
				}
			}
		}
	}

	// A game colour: ["SWATCH", index] (checked against the palettes later).
	void colour(const char* key, Config::Web::Colour& out)
	{
		known_.insert(key);
		if (const toml::node* node = find(key)) {
			const toml::array* a = node->as_array();
			std::optional<std::string> swatch;
			std::optional<long long> index;
			if (a != nullptr && a->size() == 2) {
				swatch = (*a)[0].value<std::string>();
				index = (*a)[1].value<long long>();
			}
			if (swatch && index && *index >= 0 && *index < 1000) {
				out.swatch = *swatch;
				out.index = static_cast<int>(*index);
			} else {
				fail(key, "a swatch and an index, as [\"BACKGROUND\", 2]");
			}
		}
	}
	// An array of { name = "...", url = "..." }.
	void links(const char* key, std::vector<Config::Web::Link>& out)
	{
		known_.insert(key);
		if (const toml::node* node = find(key)) {
			const toml::array* a = node->as_array();
			if (a == nullptr) {
				fail(key, "an array of { name = \"...\", url = \"...\" }");
				return;
			}
			out.clear();
			for (const toml::node& item : *a) {
				const toml::table* t = item.as_table();
				std::optional<std::string> name, url;
				if (t != nullptr && t->size() == 2) {
					name = (*t)["name"].value<std::string>();
					url = (*t)["url"].value<std::string>();
				}
				if (!name || !url || name->empty()) {
					fail(key, "an array of { name = \"...\", url = \"...\" }");
					return;
				}
				out.push_back({*name, *url});
			}
		}
	}
	// A sub-table read by its own Section.
	const toml::table* subtable(const char* key)
	{
		known_.insert(key);
		const toml::node* node = find(key);
		if (node != nullptr && !node->is_table()) {
			fail(key, "a table");
		}
		return node == nullptr ? nullptr : node->as_table();
	}

	// Unknown keys; call after reading every field.
	void finish()
	{
		if (table_ == nullptr || !error_.empty()) {
			return;
		}
		for (const auto& [k, v] : *table_) {
			if (known_.count(std::string(k.str())) == 0) {
				error_ = "[" + name_ + "] has no key \"" + std::string(k.str()) + "\"";
				return;
			}
		}
	}

private:
	const toml::node* find(const char* key) const { return table_ == nullptr ? nullptr : table_->get(key); }
	void fail(const char* key, const std::string& expected)
	{
		if (error_.empty()) {
			error_ = "[" + name_ + "] " + key + " must be " + expected;
		}
	}

	const toml::table* table_;
	std::string name_;
	std::string& error_;
	std::set<std::string> known_;
};

} // namespace

bool loadConfig(const std::string& path, Config& config, std::string& error)
{
	toml::table root;
	try {
		root = toml::parse_file(path);
	} catch (const toml::parse_error& e) {
		std::ostringstream text;
		text << path << ":" << e.source().begin.line << ":" << e.source().begin.column << ": " << e.description();
		error = text.str();
		return false;
	}
	error.clear();
	static const char* const kSections[] = {"general", "database", "steam", "log", "server", "userlevels", "scores", "network", "web"};
	for (const auto& [k, v] : root) {
		bool known = false;
		for (const char* s : kSections) {
			known = known || k.str() == s;
		}
		if (!known || !v.is_table()) {
			error = path + ": unknown section [" + std::string(k.str()) + "]";
			return false;
		}
	}
	auto table = [&root](const char* name) { return root[name].as_table(); };

	Section general(table("general"), "general", error);
	general.string("ngine", config.general.ngine);
	general.finish();

	Section database(table("database"), "database", error);
	database.string("host", config.database.host);
	database.integer("port", config.database.port, 1, 65535);
	database.string("socket", config.database.socket);
	database.string("user", config.database.user);
	database.secret("password", config.database.password);
	database.string("name", config.database.database);
	database.finish();

	Section steam(table("steam"), "steam", error);
	steam.steamId("steam_id", config.steam.steamId);
	steam.secret("username", config.steam.username);
	steam.secret("password", config.steam.password);
	steam.secret("refresh_token", config.steam.refreshToken);
	steam.string("token_file", config.steam.tokenFile);
	steam.string("guard_file", config.steam.guardFile);
	steam.string("ownership_file", config.steam.ownershipFile);
	steam.finish();

	Section log(table("log"), "log", error);
	log.string("path", config.log.path);
	log.string("level", config.log.level);
	log.string("console_level", config.log.consoleLevel);
	log.boolean("append", config.log.append);
	log.finish();

	Section server(table("server"), "server", error);
	server.string("url", config.server.url);
	server.string("endpoint", config.server.endpoint);
	server.integer("timeout", config.server.timeout, 1, 3600);
	server.integer("retries", config.server.retries, 0, 100);
	server.integer("retry_delay", config.server.retryDelay, 0, 3600);
	server.stringMap("paths", config.server.paths);
	server.finish();

	Section userlevels(table("userlevels"), "userlevels", error);
	userlevels.integer("newest_interval", config.userlevels.newestInterval, -1, 86400 * 7);
	userlevels.integer("sweep_interval", config.userlevels.sweepInterval, -1, 86400 * 7);
	userlevels.unsignedInteger("first_id", config.userlevels.firstId);
	userlevels.finish();

	Section scores(table("scores"), "scores", error);
	scores.integer("campaign_interval", config.scores.campaignInterval, -1, 86400 * 7);
	scores.integer("userlevel_interval", config.scores.userlevelInterval, -1, 86400 * 7);
	scores.integer("replay_interval", config.scores.replayInterval, -1, 86400 * 7);
	scores.integer("replay_retry_interval", config.scores.replayRetryInterval, -1, 86400 * 365);
	scores.finish();

	Section network(table("network"), "network", error);
	network.seconds("rate_window", config.network.rateWindow, 10, 86400);
	network.seconds("report_refresh", config.network.reportRefresh, 0.1, 3600);
	network.boolean("color", config.network.color);
	network.finish();

	Section web(table("web"), "web", error);
	web.boolean("enabled", config.web.enabled);
	web.string("address", config.web.address);
	web.integer("port", config.web.port, 0, 65535);
	web.string("tls_cert", config.web.tlsCert);
	web.string("tls_key", config.web.tlsKey);
	web.integer("threads", config.web.threads, 1, 256);
	web.string("game_dir", config.web.gameDir);
	web.integer("latest_scores", config.web.latestScores, 0, 100);
	web.integer("latest_top", config.web.latestTop, 0, 1000000);
	web.integer("latest_userlevels", config.web.latestUserlevels, 0, 100);
	web.seconds("latest_refresh", config.web.latestRefresh, 1, 86400);
	web.seconds("stats_refresh", config.web.statsRefresh, 1, 86400);
	web.integer("search_max", config.web.searchMax, 1, 10000);
	web.integer("search_page", config.web.searchPage, 10, 100);
	web.string("palette", config.web.palette);
	web.links("links", config.web.links);
	Section colors(web.subtable("colors"), "web.colors", error);
	web.finish();
	Config::Web::Colours& c = config.web.colors;
	colors.colour("background", c.background);
	colors.colour("solid", c.solid);
	colors.colour("border", c.border);
	colors.colour("text", c.text);
	colors.colour("link", c.link);
	colors.colour("solid_text", c.solidText);
	colors.colour("solid_link", c.solidLink);
	colors.finish();

	if (!error.empty()) {
		error = path + ": " + error;
		return false;
	}
	static const char* const kLevels[] = {"error", "warning", "info", "debug"};
	bool levelOk = false, consoleOk = config.log.consoleLevel == "none";
	for (const char* l : kLevels) {
		levelOk = levelOk || config.log.level == l;
		consoleOk = consoleOk || config.log.consoleLevel == l;
	}
	if (!levelOk || !consoleOk) {
		error = path + ": [log] level and console_level must be error, warning, info or debug (console_level also none)";
		return false;
	}
	if (web::paletteIndex(config.web.palette) < 0) {
		error = path + ": [web] palette: no palette \"" + config.web.palette + "\" (the game's palette names)";
		return false;
	}
	const std::pair<const char*, const Config::Web::Colour*> colours[] = {{"background", &c.background},
		{"solid", &c.solid}, {"border", &c.border}, {"text", &c.text}, {"link", &c.link},
		{"solid_text", &c.solidText}, {"solid_link", &c.solidLink}};
	for (const auto& [key, colour] : colours) {
		const int size = web::swatchSize(colour->swatch);
		if (size < 0) {
			error = path + ": [web.colors] " + key + ": no swatch \"" + colour->swatch + "\"";
			return false;
		}
		if (colour->index >= size) {
			error = path + ": [web.colors] " + key + ": " + colour->swatch + " has colours 0 to " +
				std::to_string(size - 1);
			return false;
		}
	}
	for (const Config::Web::Link& l : config.web.links) {
		if (l.url.compare(0, 8, "https://") != 0 && l.url.compare(0, 7, "http://") != 0 && l.url.compare(0, 1, "/") != 0) {
			error = path + ": [web] links: " + l.name + "'s url must start with https://, http:// or /";
			return false;
		}
	}
	if (config.web.tlsCert.empty() != config.web.tlsKey.empty()) {
		error = path + ": [web] tls_cert and tls_key go together (HTTPS needs both)";
		return false;
	}
	while (!config.server.endpoint.empty() && config.server.endpoint.front() == '/') {
		config.server.endpoint.erase(0, 1);
	}
	while (!config.server.endpoint.empty() && config.server.endpoint.back() == '/') {
		config.server.endpoint.pop_back();
	}
	while (!config.server.url.empty() && config.server.url.back() == '/') {
		config.server.url.pop_back();
	}
	return true;
}

} // namespace app
