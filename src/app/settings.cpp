#include "settings.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <stdexcept>
#include <system_error>

#include <toml++/toml.hpp>

#include "app/toml_edit.h"
#include "gameside/gameside.h"
#include "util/files.h"

namespace app {

namespace {

const char* const kSecretHow = "a secret: never shown, nor set from the command line (it would stay in the shell's "
							   "history); put it in the file, or name an environment variable with ";

std::vector<std::string> split(const std::string& s, char by)
{
	std::vector<std::string> out;
	size_t from = 0;
	for (;;) {
		const size_t at = s.find(by, from);
		out.push_back(s.substr(from, at == std::string::npos ? std::string::npos : at - from));
		if (at == std::string::npos) {
			return out;
		}
		from = at + 1;
	}
}

// The setting's place in the file: its tables, then its key.
std::vector<std::string> placeOf(const Setting& s)
{
	std::vector<std::string> path = split(s.field->section, '.');
	path.push_back(s.field->key);
	if (!s.entry.empty()) {
		path.push_back(s.entry);
	}
	return path;
}

// A setting's value as TOML ("" for a secret, or a request path not set).
std::string valueOf(const Setting& s, const Config& c)
{
	if (s.entry.empty()) {
		return fieldValue(*s.field, c);
	}
	const auto it = c.server.paths.find(s.entry);
	return it == c.server.paths.end() ? std::string() : tomlString(it->second);
}

bool sameSetting(const Setting& s, const Config& a, const Config& b)
{
	return s.entry.empty() ? sameValue(*s.field, a, b) : valueOf(s, a) == valueOf(s, b);
}

// How a value reads in a message: its TOML, or what the default is.
std::string shown(const Setting& s, const std::string& value)
{
	if (s.field->type == FieldType::Secret) {
		return "(hidden)";
	}
	return value.empty() && !s.entry.empty() ? std::string("(not set: the game's path)") : value;
}

std::string secretState(const Field& f, const Config& c)
{
	const std::string& v = *static_cast<const std::string*>(f.at(const_cast<Config&>(c)));
	return v.empty() ? "(hidden: not set)" : "(hidden: set)";
}

// The file: its text, whether there is one, and what it sets.
struct File {
	bool exists = false;
	std::string text;
	Config config;
	toml::table root;
};

bool readConfigFile(const std::string& path, File& f, std::string& error)
{
	f.exists = std::filesystem::exists(std::filesystem::u8path(path));
	if (!f.exists) {
		return true;
	}
	if (!util::readFile(path, f.text)) {
		error = path + ": cannot read the file";
		return false;
	}
	if (!loadConfigText(f.text, path, f.config, error)) {
		return false;
	}
	f.root = toml::parse(f.text, path); // (it parsed above)
	return true;
}

bool inFile(const File& f, const Setting& s)
{
	std::string dotted;
	for (const std::string& p : placeOf(s)) {
		dotted += (dotted.empty() ? "" : ".") + p;
	}
	return static_cast<bool>(f.root.at_path(dotted));
}

// The new text into the file. Written over the old one in place, so that
// the file keeps its owner, mode and ACLs (a file put there by rename
// would not, and renames over a network share can fail); a private copy
// beside it first (FILE.new), kept should that write fail. A new file is
// private: it may come to hold secrets.
bool writeConfigFile(const std::string& path, const std::string& text, bool exists, std::string& error)
{
	if (!exists) {
		if (!util::writePrivateFile(path, text)) {
			error = path + ": cannot write the file";
			return false;
		}
		return true;
	}
	const std::string copy = path + ".new";
	if (!util::writePrivateFile(copy, text)) {
		error = copy + ": cannot write the file";
		return false;
	}
	std::FILE* f = std::fopen(path.c_str(), "wb");
	bool ok = f != nullptr && std::fwrite(text.data(), 1, text.size(), f) == text.size();
	ok = f != nullptr && std::fclose(f) == 0 && ok;
	if (!ok) {
		error = path + ": cannot write the file (the new text is in " + copy + ")";
		return false;
	}
	std::error_code ec;
	std::filesystem::remove(std::filesystem::u8path(copy), ec);
	return true;
}

// A value from the command line as TOML: text for a string (quotes
// optional), "MENU 28" for a colour; the rest as TOML writes it.
std::string literalFor(const Setting& s, const std::string& value)
{
	const bool quoted = !value.empty() && (value[0] == '"' || value[0] == '\'');
	if (!s.entry.empty() || s.field->type == FieldType::String) {
		return quoted ? value : tomlString(value);
	}
	if (s.field->type == FieldType::Colour && value.find('[') == std::string::npos) {
		std::vector<std::string> words;
		std::string word;
		for (char ch : value + " ") {
			if (ch == ' ' || ch == ',' || ch == '\t') {
				if (!word.empty()) {
					words.push_back(word);
				}
				word.clear();
			} else {
				word += ch;
			}
		}
		if (words.size() == 2) {
			return "[" + tomlString(words[0]) + ", " + words[1] + "]";
		}
	}
	return value;
}

std::string padded(std::string s, size_t width)
{
	if (s.size() < width) {
		s.append(width - s.size(), ' ');
	} else {
		s += ' ';
	}
	return s;
}

} // namespace

bool findSetting(const std::string& name, Setting& out, std::string& error)
{
	out = Setting();
	if ((out.field = findField(name)) != nullptr) {
		return true;
	}
	const std::string paths = "server.paths.";
	if (name.compare(0, paths.size(), paths) == 0) {
		const std::string entry = name.substr(paths.size());
		const std::vector<std::string>& names = gameside::requestPathNames();
		if (std::find(names.begin(), names.end(), entry) == names.end()) {
			error = "[server.paths] has no request \"" + entry + "\" (the game's svar names without server_url_)";
			return false;
		}
		out.field = findField("server.paths");
		out.entry = entry;
		return true;
	}
	error = "no setting \"" + name + "\" (apipp config lists them; docs/config.md)";
	return false;
}

std::string liveNote(const Field& f)
{
	return f.live == Live::Restart ? "Read when apipp starts: a change takes effect at the next start."
		: "Live: changed at the prompt of apipp start, it takes effect at once.";
}

bool describeSettings(const std::string& path, const std::string& name, const Config* running, std::string& out,
	std::string& error)
{
	File file;
	if (!readConfigFile(path, file, error)) {
		return false;
	}
	out.clear();
	const Config& c = file.config;
	bool section = name.empty();
	for (const Field& f : configFields()) {
		const std::string s = f.section;
		section = section || s == name || s.compare(0, name.size() + 1, name + ".") == 0;
	}
	if (!section) {
		// One setting.
		Setting s;
		if (!findSetting(name, s, error)) {
			return false;
		}
		const bool set = inFile(file, s);
		if (s.field->type == FieldType::Secret) {
			out += s.name() + " = " + secretState(*s.field, c) + (set ? "" : " (not in " + path + ")") + "\n";
			out += std::string("It is ") + kSecretHow + s.name() + "_env.\n";
			return true;
		}
		out += s.name() + " = " + shown(s, valueOf(s, c)) +
			(set ? std::string() : file.exists ? " (the default: not in " + path + ")" : " (the default: no file " + path + ")") +
			"\n";
		if (running != nullptr && !sameSetting(s, *running, c)) {
			out += "This start runs with " + shown(s, valueOf(s, *running)) +
				(s.field->live == Live::Restart ? " until apipp starts again.\n" : ".\n");
		}
		out += liveNote(*s.field) + "\n";
		return true;
	}
	// A section, or all: as TOML, with notes.
	if (!file.exists) {
		out += "# No file " + path + ": every setting has its default.\n";
	}
	std::string current;
	for (const Field& f : configFields()) {
		const std::string sec = f.section;
		if (!name.empty() && sec != name && sec.compare(0, name.size() + 1, name + ".") != 0) {
			continue;
		}
		if (sec != current) {
			out += (current.empty() ? "" : "\n") + std::string("[") + sec + "]\n";
			current = sec;
		}
		Setting s;
		s.field = &f;
		std::vector<std::string> notes;
		if (!inFile(file, s)) {
			notes.push_back("default");
		}
		if (f.live != Live::Restart) {
			notes.push_back("live");
		}
		std::string value = f.type == FieldType::Secret ? secretState(f, c) : fieldValue(f, c);
		if (running != nullptr && !sameValue(f, *running, c)) {
			notes.push_back(f.type == FieldType::Secret ? std::string("running: another") : "running: " + fieldValue(f, *running));
		}
		std::string line = std::string(f.key) + " = " + value;
		if (!notes.empty()) {
			line = padded(line, 44) + "#";
			for (size_t i = 0; i < notes.size(); i++) {
				line += (i == 0 ? " " : ", ") + notes[i];
			}
		}
		out += line + "\n";
	}
	if (name.empty()) {
		out += "\n# live: changed at the prompt of apipp start, it takes effect at once; the others at the next start.\n";
	}
	return true;
}

bool changeSetting(const std::string& path, const std::string& name, const std::string* value, SettingChange& change,
	std::string& error)
{
	change = SettingChange();
	Setting& s = change.setting;
	if (!findSetting(name, s, error)) {
		return false;
	}
	if (s.field->type == FieldType::Secret) {
		error = s.name() + " is " + kSecretHow + s.name() + "_env";
		return false;
	}
	File file;
	if (!readConfigFile(path, file, error)) {
		error = "fix the file first: " + error;
		return false;
	}
	std::string text = file.text;
	const std::vector<std::string> place = placeOf(s);
	bool removed = false;
	if (value != nullptr) {
		std::string literal = literalFor(s, *value);
		if (s.entry.empty()) {
			Config probe = file.config;
			if (!readField(*s.field, literal, probe, error)) {
				return false;
			}
			literal = fieldValue(*s.field, probe); // (as the file will have it)
		} else {
			try {
				const toml::table t = toml::parse("v = " + literal);
				if (!t["v"].is_string()) {
					throw std::runtime_error("not a string");
				}
			} catch (const std::exception&) {
				error = s.name() + " must be a string (a path)";
				return false;
			}
		}
		if (!setTomlValue(text, place, literal, error)) {
			return false;
		}
	} else if (!removeTomlValue(text, place, removed, error)) {
		return false;
	}
	if (!loadConfigText(text, path, change.fresh, error)) {
		error = "not saved: " + error;
		return false;
	}
	change.before = valueOf(s, file.config);
	change.after = valueOf(s, change.fresh);
	change.fileChanged = text != file.text;
	if (change.fileChanged && !writeConfigFile(path, text, file.exists, error)) {
		return false;
	}
	const std::string n = s.name();
	const std::string after = shown(s, change.after), before = shown(s, change.before);
	if (value == nullptr) {
		change.message = removed ? n + ": taken out of " + path + ": back to the default, " + after +
				(change.after == change.before ? std::string() : " (was " + before + ")") + "."
			: n + " is not in " + path + ": it has the default, " + after + ", already.";
	} else if (!change.fileChanged) {
		change.message = n + " = " + after + " already: " + path + " is unchanged.";
	} else {
		change.message = n + " = " + after + (change.after == change.before ? " (as it was)" : " (was " + before + ")") +
			": saved to " + path + ".";
	}
	return true;
}

int configCommand(const std::string& path, const std::vector<std::string>& args, bool reset)
{
	std::string error;
	if (args.empty() || (args.size() == 1 && !reset)) {
		std::string out;
		if (!describeSettings(path, args.empty() ? std::string() : args[0], nullptr, out, error)) {
			std::fprintf(stderr, "apipp: config: %s\n", error.c_str());
			return 1;
		}
		std::printf("%s", out.c_str());
		return 0;
	}
	if (reset && args.size() != 1) {
		std::fprintf(stderr, "apipp: config NAME --reset (no value)\n");
		return 2;
	}
	std::string value;
	for (size_t i = 1; i < args.size(); i++) {
		value += (i == 1 ? "" : " ") + args[i];
	}
	SettingChange change;
	if (!changeSetting(path, args[0], reset ? nullptr : &value, change, error)) {
		std::fprintf(stderr, "apipp: config: %s\n", error.c_str());
		return 1;
	}
	std::printf("%s\n", change.message.c_str());
	if (change.after != change.before) {
		std::printf("%s\n", change.setting.field->live == Live::Restart
				? "A running apipp start goes on with the old value until it starts again."
				: "A running apipp start goes on with the old value: give the same command at its prompt to change it there "
				  "at once.");
	}
	return 0;
}

} // namespace app
