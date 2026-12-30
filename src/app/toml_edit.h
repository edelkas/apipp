#pragma once

// Changes to a TOML file's text that keep the rest of it as it is (its
// comments, order and spacing): a key's value replaced in place, a key
// added to its table or taken out. For the config command; the document is
// one that parses (the caller checks it before and after).

#include <cstddef>
#include <string>
#include <vector>

namespace app {

// Where the document's keys and table headers are.
struct TomlEntry {
	std::vector<std::string> path; // the tables above it, then the key (dotted keys taken apart)
	size_t lineStart = 0;          // the line the key is on
	size_t valueStart = 0, valueEnd = 0;
	size_t lineEnd = 0;            // past the newline after the value (and its comment)
};
struct TomlHeader {
	std::vector<std::string> path;
	bool arrayOfTables = false;    // [[...]]
	size_t lineStart = 0, lineEnd = 0;
};
struct TomlLayout {
	std::vector<TomlEntry> entries;
	std::vector<TomlHeader> headers;
};

// False when the text is not TOML it can follow (it should not happen for
// a document toml++ parsed).
bool scanToml(const std::string& text, TomlLayout& out, std::string& error);

// Sets the key at `path` (its tables, then the key) to `literal` (a TOML
// value): in place when the key is there; else on a new line after its
// table's last key; else in a new table at the end. False, the text
// unchanged, when the key lies in an inline table or an array of tables.
bool setTomlValue(std::string& text, const std::vector<std::string>& path, const std::string& literal, std::string& error);

// Takes out the key at `path` (its line, or lines for a value over several);
// `removed` false when it was not there.
bool removeTomlValue(std::string& text, const std::vector<std::string>& path, bool& removed, std::string& error);

// A key as TOML writes it: bare (port, solid_text) when it can be, else quoted.
std::string tomlKey(const std::string& key);

} // namespace app
