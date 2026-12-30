#pragma once

// The config command (docs/config.md): a setting's value shown, or changed
// in the file, its comments and layout kept. From the command line
// (apipp config) and from start's prompt, where the settings a running
// start can take at once (Live, app/config.h) take effect then.

#include <string>
#include <vector>

#include "app/config.h"

namespace app {

// A setting by name: "web.port"; "server.paths.get_scores" for one of
// [server.paths]' requests (`entry`).
struct Setting {
	const Field* field = nullptr;
	std::string entry;
	std::string name() const { return field == nullptr ? std::string() : field->name() + (entry.empty() ? "" : "." + entry); }
};
bool findSetting(const std::string& name, Setting& out, std::string& error);

// What config shows for `name`: every setting (""), a section's ("web"),
// or one. With `running`, the values a running start has where they differ
// from the file's. Secrets are never shown, only whether they are set.
bool describeSettings(const std::string& path, const std::string& name, const Config* running, std::string& out,
	std::string& error);

struct SettingChange {
	Setting setting;
	std::string before, after; // TOML values ("" for a secret, or a request path not set)
	bool fileChanged = false;
	Config fresh;              // the file as it is now, read again
	std::string message;       // one line: what was done
};
// Sets the setting to `value` (as on the command line: text, a number, a
// TOML value), or with null takes it out of the file (back to its
// default). The new file is checked whole before it replaces the old one.
// Secrets are refused (they would stay in the shell's history).
bool changeSetting(const std::string& path, const std::string& name, const std::string* value, SettingChange& change,
	std::string& error);

// When a change takes effect, for a running start or not.
std::string liveNote(const Field& f);

// apipp config [NAME [VALUE...]] | config NAME --reset
int configCommand(const std::string& path, const std::vector<std::string>& args, bool reset);

} // namespace app
