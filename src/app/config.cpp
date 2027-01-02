#include "config.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <optional>
#include <set>
#include <sstream>

#include <toml++/toml.hpp>

#include "app/toml_edit.h"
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
				// Keys of earlier versions, by what replaced them.
				static const std::map<std::string, std::string> renamed = {
					{"web.latest_scores", "latest_level_scores, latest_episode_scores and latest_story_scores (0.13.0)"},
				};
				const auto it = renamed.find(name_ + "." + std::string(k.str()));
				error_ = it != renamed.end() ? "[" + name_ + "] " + std::string(k.str()) + " is now " + it->second
					: "[" + name_ + "] has no key \"" + std::string(k.str()) + "\"";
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

namespace {

#define APIPP_AT(member) [](Config& c) -> void* { return &c.member; }

const double kWeek = 86400 * 7;

// (Secrets: the value itself, or the environment variable their _env key
// names, which wins when it is set: loadConfigText resolves them.)
const std::vector<Field> kFields = {
	{"general", "ngine", FieldType::String, 0, 0, Live::Restart, APIPP_AT(general.ngine)},

	{"database", "host", FieldType::String, 0, 0, Live::Restart, APIPP_AT(database.host)},
	{"database", "port", FieldType::Integer, 1, 65535, Live::Restart, APIPP_AT(database.port)},
	{"database", "socket", FieldType::String, 0, 0, Live::Restart, APIPP_AT(database.socket)},
	{"database", "user", FieldType::String, 0, 0, Live::Restart, APIPP_AT(database.user)},
	{"database", "password", FieldType::Secret, 0, 0, Live::Restart, APIPP_AT(database.password)},
	{"database", "password_env", FieldType::String, 0, 0, Live::Restart, APIPP_AT(database.passwordEnv)},
	{"database", "name", FieldType::String, 0, 0, Live::Restart, APIPP_AT(database.database)},

	{"steam", "steam_id", FieldType::SteamId, 0, 0, Live::Restart, APIPP_AT(steam.steamId)},
	{"steam", "username", FieldType::Secret, 0, 0, Live::Restart, APIPP_AT(steam.username)},
	{"steam", "username_env", FieldType::String, 0, 0, Live::Restart, APIPP_AT(steam.usernameEnv)},
	{"steam", "password", FieldType::Secret, 0, 0, Live::Restart, APIPP_AT(steam.password)},
	{"steam", "password_env", FieldType::String, 0, 0, Live::Restart, APIPP_AT(steam.passwordEnv)},
	{"steam", "refresh_token", FieldType::Secret, 0, 0, Live::Restart, APIPP_AT(steam.refreshToken)},
	{"steam", "refresh_token_env", FieldType::String, 0, 0, Live::Restart, APIPP_AT(steam.refreshTokenEnv)},
	{"steam", "token_file", FieldType::String, 0, 0, Live::Restart, APIPP_AT(steam.tokenFile)},
	{"steam", "guard_file", FieldType::String, 0, 0, Live::Restart, APIPP_AT(steam.guardFile)},
	{"steam", "ownership_file", FieldType::String, 0, 0, Live::Restart, APIPP_AT(steam.ownershipFile)},

	{"log", "path", FieldType::String, 0, 0, Live::Restart, APIPP_AT(log.path)},
	{"log", "level", FieldType::String, 0, 0, Live::Log, APIPP_AT(log.level)},
	{"log", "console_level", FieldType::String, 0, 0, Live::Log, APIPP_AT(log.consoleLevel)},
	{"log", "append", FieldType::Boolean, 0, 0, Live::Restart, APIPP_AT(log.append)},

	{"server", "url", FieldType::String, 0, 0, Live::Restart, APIPP_AT(server.url)},
	{"server", "endpoint", FieldType::String, 0, 0, Live::Restart, APIPP_AT(server.endpoint)},
	{"server", "timeout", FieldType::Integer, 1, 3600, Live::Restart, APIPP_AT(server.timeout)},
	{"server", "retries", FieldType::Integer, 0, 100, Live::Restart, APIPP_AT(server.retries)},
	{"server", "retry_delay", FieldType::Integer, 0, 3600, Live::Restart, APIPP_AT(server.retryDelay)},
	{"server", "paths", FieldType::StringMap, 0, 0, Live::Restart, APIPP_AT(server.paths)},

	{"userlevels", "newest_interval", FieldType::Integer, -1, kWeek, Live::Pipeline, APIPP_AT(userlevels.newestInterval)},
	{"userlevels", "sweep_interval", FieldType::Integer, -1, kWeek, Live::Pipeline, APIPP_AT(userlevels.sweepInterval)},
	{"userlevels", "first_id", FieldType::Unsigned, 0, 0x7fffffff, Live::Restart, APIPP_AT(userlevels.firstId)},

	{"scores", "campaign_interval", FieldType::Integer, -1, kWeek, Live::Pipeline, APIPP_AT(scores.campaignInterval)},
	{"scores", "userlevel_interval", FieldType::Integer, -1, kWeek, Live::Pipeline, APIPP_AT(scores.userlevelInterval)},
	{"scores", "userlevel_newest_every", FieldType::Integer, 0, 1000, Live::Pipeline, APIPP_AT(scores.userlevelNewestEvery)},
	{"scores", "userlevel_newest_count", FieldType::Integer, 1, 1000000, Live::Pipeline,
		APIPP_AT(scores.userlevelNewestCount)},
	{"scores", "replay_interval", FieldType::Integer, -1, kWeek, Live::Pipeline, APIPP_AT(scores.replayInterval)},
	{"scores", "replay_retry_interval", FieldType::Integer, -1, 86400 * 365, Live::Pipeline,
		APIPP_AT(scores.replayRetryInterval)},

	{"network", "rate_window", FieldType::Seconds, 10, 86400, Live::Network, APIPP_AT(network.rateWindow)},
	{"network", "report_refresh", FieldType::Seconds, 0.1, 3600, Live::Network, APIPP_AT(network.reportRefresh)},
	{"network", "color", FieldType::Boolean, 0, 0, Live::Network, APIPP_AT(network.color)},

	{"web", "enabled", FieldType::Boolean, 0, 0, Live::Restart, APIPP_AT(web.enabled)},
	{"web", "address", FieldType::String, 0, 0, Live::Restart, APIPP_AT(web.address)},
	{"web", "port", FieldType::Integer, 0, 65535, Live::Restart, APIPP_AT(web.port)},
	{"web", "tls_cert", FieldType::String, 0, 0, Live::Restart, APIPP_AT(web.tlsCert)},
	{"web", "tls_key", FieldType::String, 0, 0, Live::Restart, APIPP_AT(web.tlsKey)},
	{"web", "threads", FieldType::Integer, 1, 256, Live::Restart, APIPP_AT(web.threads)},
	{"web", "game_dir", FieldType::String, 0, 0, Live::Restart, APIPP_AT(web.gameDir)},
	{"web", "latest_level_scores", FieldType::Integer, 0, 100, Live::Web, APIPP_AT(web.latestLevelScores)},
	{"web", "latest_episode_scores", FieldType::Integer, 0, 100, Live::Web, APIPP_AT(web.latestEpisodeScores)},
	{"web", "latest_story_scores", FieldType::Integer, 0, 100, Live::Web, APIPP_AT(web.latestStoryScores)},
	{"web", "latest_top", FieldType::Integer, 0, 1000000, Live::Web, APIPP_AT(web.latestTop)},
	{"web", "latest_userlevels", FieldType::Integer, 0, 100, Live::Web, APIPP_AT(web.latestUserlevels)},
	{"web", "latest_refresh", FieldType::Seconds, 1, 86400, Live::Web, APIPP_AT(web.latestRefresh)},
	{"web", "stats_refresh", FieldType::Seconds, 1, 86400, Live::Web, APIPP_AT(web.statsRefresh)},
	{"web", "rankings_refresh", FieldType::Seconds, 0, 86400, Live::Web, APIPP_AT(web.rankingsRefresh)},
	{"web", "maxes_min_ties", FieldType::Integer, 2, 1000000, Live::Web, APIPP_AT(web.maxesMinTies)},
	{"web", "search_max", FieldType::Integer, 1, 10000, Live::Web, APIPP_AT(web.searchMax)},
	{"web", "search_page", FieldType::Integer, 10, 100, Live::Web, APIPP_AT(web.searchPage)},
	{"web", "palette", FieldType::String, 0, 0, Live::Web, APIPP_AT(web.palette)},
	{"web", "frame", FieldType::Boolean, 0, 0, Live::Web, APIPP_AT(web.frame)},
	{"web", "links", FieldType::Links, 0, 0, Live::Web, APIPP_AT(web.links)},

	{"web.colors", "background", FieldType::Colour, 0, 0, Live::Web, APIPP_AT(web.colors.background)},
	{"web.colors", "solid", FieldType::Colour, 0, 0, Live::Web, APIPP_AT(web.colors.solid)},
	{"web.colors", "border", FieldType::Colour, 0, 0, Live::Web, APIPP_AT(web.colors.border)},
	{"web.colors", "text", FieldType::Colour, 0, 0, Live::Web, APIPP_AT(web.colors.text)},
	{"web.colors", "link", FieldType::Colour, 0, 0, Live::Web, APIPP_AT(web.colors.link)},
	{"web.colors", "solid_text", FieldType::Colour, 0, 0, Live::Web, APIPP_AT(web.colors.solidText)},
	{"web.colors", "solid_link", FieldType::Colour, 0, 0, Live::Web, APIPP_AT(web.colors.solidLink)},
};

#undef APIPP_AT

const char* const kSections[] = {"general", "database", "steam", "log", "server", "userlevels", "scores", "network", "web",
	"web.colors"};

template <typename T>
T& as(const Field& f, Config& c)
{
	return *static_cast<T*>(f.at(c));
}

template <typename T>
const T& as(const Field& f, const Config& c)
{
	return *static_cast<const T*>(f.at(const_cast<Config&>(c)));
}

void readOne(Section& s, const Field& f, Config& c)
{
	switch (f.type) {
	case FieldType::String:
	case FieldType::Secret:
		s.string(f.key, as<std::string>(f, c));
		break;
	case FieldType::Integer:
		s.integer(f.key, as<int>(f, c), static_cast<long long>(f.low), static_cast<long long>(f.high));
		break;
	case FieldType::Unsigned:
		s.unsignedInteger(f.key, as<unsigned int>(f, c));
		break;
	case FieldType::Seconds:
		s.seconds(f.key, as<double>(f, c), f.low, f.high);
		break;
	case FieldType::Boolean:
		s.boolean(f.key, as<bool>(f, c));
		break;
	case FieldType::SteamId:
		s.steamId(f.key, as<uint64_t>(f, c));
		break;
	case FieldType::StringMap:
		s.stringMap(f.key, as<std::map<std::string, std::string>>(f, c));
		break;
	case FieldType::Colour:
		s.colour(f.key, as<Config::Web::Colour>(f, c));
		break;
	case FieldType::Links:
		s.links(f.key, as<std::vector<Config::Web::Link>>(f, c));
		break;
	}
}

} // namespace

std::string tomlString(const std::string& s)
{
	std::string out = "\"";
	for (unsigned char ch : s) {
		switch (ch) {
		case '"': out += "\\\""; break;
		case '\\': out += "\\\\"; break;
		case '\b': out += "\\b"; break;
		case '\t': out += "\\t"; break;
		case '\n': out += "\\n"; break;
		case '\f': out += "\\f"; break;
		case '\r': out += "\\r"; break;
		default:
			if (ch < 0x20 || ch == 0x7f) {
				char hex[8];
				std::snprintf(hex, sizeof hex, "\\u%04x", ch);
				out += hex;
			} else {
				out += static_cast<char>(ch);
			}
		}
	}
	return out + "\"";
}

const std::vector<Field>& configFields() { return kFields; }

const Field* findField(const std::string& name)
{
	for (const Field& f : kFields) {
		if (f.name() == name) {
			return &f;
		}
	}
	return nullptr;
}

std::string fieldValue(const Field& f, const Config& c)
{
	switch (f.type) {
	case FieldType::String:
		return tomlString(as<std::string>(f, c));
	case FieldType::Secret:
		return std::string();
	case FieldType::Integer:
		return std::to_string(as<int>(f, c));
	case FieldType::Unsigned:
		return std::to_string(as<unsigned int>(f, c));
	case FieldType::Seconds: {
		char text[32];
		std::snprintf(text, sizeof text, "%.15g", as<double>(f, c));
		return text;
	}
	case FieldType::Boolean:
		return as<bool>(f, c) ? "true" : "false";
	case FieldType::SteamId:
		return std::to_string(as<uint64_t>(f, c));
	case FieldType::StringMap: {
		const auto& m = as<std::map<std::string, std::string>>(f, c);
		if (m.empty()) {
			return "{}";
		}
		std::string out = "{ ";
		for (const auto& [k, v] : m) {
			out += (out.size() > 2 ? ", " : "") + tomlKey(k) + " = " + tomlString(v);
		}
		return out + " }";
	}
	case FieldType::Colour: {
		const auto& colour = as<Config::Web::Colour>(f, c);
		return "[" + tomlString(colour.swatch) + ", " + std::to_string(colour.index) + "]";
	}
	case FieldType::Links: {
		std::string out = "[";
		for (const Config::Web::Link& l : as<std::vector<Config::Web::Link>>(f, c)) {
			out += (out.size() > 1 ? ", " : "") + std::string("{ name = ") + tomlString(l.name) + ", url = " + tomlString(l.url) + " }";
		}
		return out + "]";
	}
	}
	return std::string();
}

bool sameValue(const Field& f, const Config& a, const Config& b)
{
	if (f.type == FieldType::Secret) {
		return as<std::string>(f, a) == as<std::string>(f, b);
	}
	return fieldValue(f, a) == fieldValue(f, b);
}

void copyField(const Field& f, Config& to, const Config& from)
{
	switch (f.type) {
	case FieldType::String:
	case FieldType::Secret:
		as<std::string>(f, to) = as<std::string>(f, from);
		break;
	case FieldType::Integer:
		as<int>(f, to) = as<int>(f, from);
		break;
	case FieldType::Unsigned:
		as<unsigned int>(f, to) = as<unsigned int>(f, from);
		break;
	case FieldType::Seconds:
		as<double>(f, to) = as<double>(f, from);
		break;
	case FieldType::Boolean:
		as<bool>(f, to) = as<bool>(f, from);
		break;
	case FieldType::SteamId:
		as<uint64_t>(f, to) = as<uint64_t>(f, from);
		break;
	case FieldType::StringMap:
		as<std::map<std::string, std::string>>(f, to) = as<std::map<std::string, std::string>>(f, from);
		break;
	case FieldType::Colour:
		as<Config::Web::Colour>(f, to) = as<Config::Web::Colour>(f, from);
		break;
	case FieldType::Links:
		as<std::vector<Config::Web::Link>>(f, to) = as<std::vector<Config::Web::Link>>(f, from);
		break;
	}
}

bool readField(const Field& f, const std::string& literal, Config& config, std::string& error)
{
	toml::table root;
	try {
		root = toml::parse(tomlKey(f.key) + " = " + literal + "\n");
	} catch (const toml::parse_error& e) {
		error = f.name() + ": not a TOML value: " + std::string(e.description());
		return false;
	}
	error.clear();
	if (f.type == FieldType::StringMap) {
		as<std::map<std::string, std::string>>(f, config).clear(); // (a whole new table)
	}
	Section s(&root, f.section, error);
	readOne(s, f, config);
	return error.empty();
}

bool loadConfig(const std::string& path, Config& config, std::string& error)
{
	std::FILE* file = std::fopen(path.c_str(), "rb");
	if (file == nullptr) {
		error = path + ": cannot open the file";
		return false;
	}
	std::string text;
	char buffer[65536];
	size_t n;
	while ((n = std::fread(buffer, 1, sizeof buffer, file)) > 0) {
		text.append(buffer, n);
	}
	std::fclose(file);
	return loadConfigText(text, path, config, error);
}

bool loadConfigText(const std::string& text, const std::string& path, Config& config, std::string& error)
{
	toml::table root;
	try {
		root = toml::parse(text, path);
	} catch (const toml::parse_error& e) {
		std::ostringstream message;
		message << path << ":" << e.source().begin.line << ":" << e.source().begin.column << ": " << e.description();
		error = message.str();
		return false;
	}
	error.clear();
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
	// Each section: its fields, its sub-sections (as keys), the keys it does
	// not know.
	for (const std::string section : kSections) {
		const toml::table* table = &root;
		size_t from = 0;
		while (table != nullptr && from <= section.size()) {
			const size_t dot = std::min(section.find('.', from), section.size());
			const toml::node* node = table->get(section.substr(from, dot - from));
			table = node == nullptr ? nullptr : node->as_table();
			from = dot + 1;
		}
		Section s(table, section, error);
		for (const Field& f : kFields) {
			if (section == f.section) {
				readOne(s, f, config);
			}
		}
		for (const std::string child : kSections) {
			if (child.size() > section.size() && child.compare(0, section.size() + 1, section + ".") == 0 &&
				child.find('.', section.size() + 1) == std::string::npos) {
				s.subtable(child.substr(section.size() + 1).c_str());
			}
		}
		s.finish();
	}
	if (!error.empty()) {
		error = path + ": " + error;
		return false;
	}
	const std::pair<const std::string*, std::string*> secrets[] = {{&config.database.passwordEnv, &config.database.password},
		{&config.steam.usernameEnv, &config.steam.username}, {&config.steam.passwordEnv, &config.steam.password},
		{&config.steam.refreshTokenEnv, &config.steam.refreshToken}};
	for (const auto& [variable, value] : secrets) {
		const std::string v = environment(*variable);
		if (!v.empty()) {
			*value = v;
		}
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
	const Config::Web::Colours& c = config.web.colors;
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
