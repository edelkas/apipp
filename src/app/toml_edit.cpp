#include "toml_edit.h"

#include <algorithm>

namespace app {

namespace {

bool blank(char ch) { return ch == ' ' || ch == '\t'; }

void skipBlanks(const std::string& t, size_t& i)
{
	while (i < t.size() && blank(t[i])) {
		i++;
	}
}

bool startsWith(const std::string& t, size_t i, const char* s)
{
	return t.compare(i, std::char_traits<char>::length(s), s) == 0;
}

bool bareKeyChar(char ch)
{
	return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '_' || ch == '-';
}

// Past a string that starts at i (", ', """ or '''), escapes and all.
size_t skipString(const std::string& t, size_t i)
{
	const char quote = t[i];
	const bool basic = quote == '"';
	if (startsWith(t, i, basic ? "\"\"\"" : "'''")) {
		const char* close = basic ? "\"\"\"" : "'''";
		for (i += 3; i < t.size(); i++) {
			if (basic && t[i] == '\\') {
				i++;
			} else if (startsWith(t, i, close)) {
				i += 3;
				while (i < t.size() && t[i] == quote) { // (up to two quotes of the content may come before)
					i++;
				}
				return i;
			}
		}
		return t.size();
	}
	for (i++; i < t.size() && t[i] != quote && t[i] != '\n'; i++) {
		if (basic && t[i] == '\\') {
			i++;
		}
	}
	return std::min(t.size(), i + 1);
}

// Past the value that starts at i.
size_t skipValue(const std::string& t, size_t i)
{
	if (i >= t.size()) {
		return i;
	}
	if (t[i] == '"' || t[i] == '\'') {
		return skipString(t, i);
	}
	if (t[i] == '[' || t[i] == '{') {
		int depth = 0;
		while (i < t.size()) {
			const char ch = t[i];
			if (ch == '"' || ch == '\'') {
				i = skipString(t, i);
				continue;
			}
			if (ch == '#') {
				while (i < t.size() && t[i] != '\n') {
					i++;
				}
				continue;
			}
			if (ch == '[' || ch == '{') {
				depth++;
			} else if (ch == ']' || ch == '}') {
				depth--;
			}
			i++;
			if (depth == 0) {
				return i;
			}
		}
		return i;
	}
	while (i < t.size() && !blank(t[i]) && t[i] != '#' && t[i] != '\r' && t[i] != '\n' && t[i] != ',' && t[i] != ']' &&
		t[i] != '}') {
		i++;
	}
	return i;
}

// A key's text decoded (the escapes keys use in practice).
std::string unquote(const std::string& t, size_t from, size_t to)
{
	const char quote = t[from];
	std::string out;
	for (size_t i = from + 1; i + 1 < to; i++) {
		if (quote == '"' && t[i] == '\\' && i + 2 < to) {
			const char e = t[++i];
			out += e == 'n' ? '\n' : e == 't' ? '\t' : e;
		} else {
			out += t[i];
		}
	}
	return out;
}

// A dotted key (a.b."c d") up to `end` ('=' or ']'); i is left on `end`.
bool parseKey(const std::string& t, size_t& i, char end, std::vector<std::string>& out)
{
	out.clear();
	for (;;) {
		skipBlanks(t, i);
		if (i >= t.size()) {
			return false;
		}
		if (t[i] == '"' || t[i] == '\'') {
			const size_t from = i;
			i = skipString(t, i);
			out.push_back(unquote(t, from, i));
		} else {
			const size_t from = i;
			while (i < t.size() && bareKeyChar(t[i])) {
				i++;
			}
			if (i == from) {
				return false;
			}
			out.push_back(t.substr(from, i - from));
		}
		skipBlanks(t, i);
		if (i < t.size() && t[i] == '.') {
			i++;
			continue;
		}
		return i < t.size() && t[i] == end;
	}
}

// Past the rest of a line: blanks, a comment, the newline.
size_t endOfLine(const std::string& t, size_t i)
{
	skipBlanks(t, i);
	if (i < t.size() && t[i] == '#') {
		while (i < t.size() && t[i] != '\n') {
			i++;
		}
	}
	if (i < t.size() && t[i] == '\r') {
		i++;
	}
	if (i < t.size() && t[i] == '\n') {
		i++;
	}
	return i;
}

std::string newline(const std::string& t) { return t.find("\r\n") != std::string::npos ? "\r\n" : "\n"; }

bool prefixOf(const std::vector<std::string>& a, const std::vector<std::string>& b)
{
	return a.size() < b.size() && std::equal(a.begin(), a.end(), b.begin());
}

std::string dotted(const std::vector<std::string>& path)
{
	std::string out;
	for (const std::string& p : path) {
		out += (out.empty() ? "" : ".") + tomlKey(p);
	}
	return out;
}

// The checks both edits make: the key in no inline table nor array of tables.
bool editable(const TomlLayout& layout, const std::vector<std::string>& path, std::string& error)
{
	for (const TomlEntry& e : layout.entries) {
		if (prefixOf(e.path, path)) {
			error = dotted(path) + " is in an inline table (" + dotted(e.path) + " = {...}): edit the file by hand";
			return false;
		}
	}
	for (const TomlHeader& h : layout.headers) {
		if (h.arrayOfTables && (prefixOf(h.path, path) || h.path == path)) {
			error = dotted(path) + " is in an array of tables ([[" + dotted(h.path) + "]]): edit the file by hand";
			return false;
		}
	}
	return true;
}

} // namespace

std::string tomlKey(const std::string& key)
{
	bool bare = !key.empty();
	for (char ch : key) {
		bare = bare && bareKeyChar(ch);
	}
	if (bare) {
		return key;
	}
	std::string out = "\"";
	for (char ch : key) {
		if (ch == '"' || ch == '\\') {
			out += '\\';
		}
		out += ch;
	}
	return out + "\"";
}

bool scanToml(const std::string& t, TomlLayout& out, std::string& error)
{
	out = TomlLayout();
	std::vector<std::string> table;
	size_t i = 0;
	while (i < t.size()) {
		const size_t lineStart = i;
		skipBlanks(t, i);
		if (i >= t.size()) {
			break;
		}
		const char ch = t[i];
		if (ch == '\n' || ch == '\r' || ch == '#') {
			i = endOfLine(t, i);
			continue;
		}
		if (ch == '[') {
			TomlHeader h;
			h.arrayOfTables = startsWith(t, i, "[[");
			i += h.arrayOfTables ? 2 : 1;
			if (!parseKey(t, i, ']', h.path) || (h.arrayOfTables && !startsWith(t, i, "]]"))) {
				error = "a table header the editor cannot follow";
				return false;
			}
			i = endOfLine(t, i + (h.arrayOfTables ? 2 : 1));
			h.lineStart = lineStart;
			h.lineEnd = i;
			table = h.path;
			out.headers.push_back(h);
			continue;
		}
		TomlEntry e;
		std::vector<std::string> key;
		if (!parseKey(t, i, '=', key)) {
			error = "a line the editor cannot follow";
			return false;
		}
		i++;
		skipBlanks(t, i);
		e.path = table;
		e.path.insert(e.path.end(), key.begin(), key.end());
		e.lineStart = lineStart;
		e.valueStart = i;
		e.valueEnd = skipValue(t, i);
		e.lineEnd = endOfLine(t, e.valueEnd);
		i = e.lineEnd;
		out.entries.push_back(e);
	}
	return true;
}

bool setTomlValue(std::string& text, const std::vector<std::string>& path, const std::string& literal, std::string& error)
{
	TomlLayout layout;
	if (path.empty() || !scanToml(text, layout, error) || !editable(layout, path, error)) {
		return false;
	}
	for (const TomlEntry& e : layout.entries) {
		if (e.path == path) {
			text.replace(e.valueStart, e.valueEnd - e.valueStart, literal);
			return true;
		}
	}
	const std::vector<std::string> table(path.begin(), path.end() - 1);
	const std::string eol = newline(text);
	const std::string line = tomlKey(path.back()) + " = " + literal + eol;
	for (size_t h = 0; h < layout.headers.size(); h++) {
		const TomlHeader& header = layout.headers[h];
		if (header.arrayOfTables || header.path != table) {
			continue;
		}
		// After the table's last key (comments and blank lines after it
		// belong to what follows), or right under the header.
		const size_t blockEnd = h + 1 < layout.headers.size() ? layout.headers[h + 1].lineStart : text.size();
		size_t at = header.lineEnd;
		for (const TomlEntry& e : layout.entries) {
			if (e.lineStart >= header.lineEnd && e.lineStart < blockEnd) {
				at = std::max(at, e.lineEnd);
			}
		}
		const bool needsBreak = at > 0 && text[at - 1] != '\n';
		text.insert(at, (needsBreak ? eol : std::string()) + line);
		return true;
	}
	// A new table at the end.
	std::string block;
	if (!text.empty()) {
		block += text.back() == '\n' ? eol : eol + eol;
	}
	if (!table.empty()) {
		block += "[" + dotted(table) + "]" + eol;
	}
	text += block + line;
	return true;
}

bool removeTomlValue(std::string& text, const std::vector<std::string>& path, bool& removed, std::string& error)
{
	removed = false;
	TomlLayout layout;
	if (path.empty() || !scanToml(text, layout, error)) {
		return false;
	}
	const TomlEntry* found = nullptr;
	for (const TomlEntry& e : layout.entries) {
		if (e.path == path) {
			found = &e;
		}
	}
	if (found == nullptr) {
		return editable(layout, path, error); // (in an inline table: say so)
	}
	text.erase(found->lineStart, found->lineEnd - found->lineStart);
	removed = true;
	// A table left with nothing in it goes too (as setTomlValue added it),
	// unless a comment above its header tells of it.
	const std::vector<std::string> table(path.begin(), path.end() - 1);
	if (!scanToml(text, layout, error)) {
		return true;
	}
	for (size_t h = 0; h < layout.headers.size(); h++) {
		const TomlHeader& header = layout.headers[h];
		if (header.arrayOfTables || header.path != table) {
			continue;
		}
		const size_t blockEnd = h + 1 < layout.headers.size() ? layout.headers[h + 1].lineStart : text.size();
		if (text.find_first_not_of(" \t\r\n", header.lineEnd) < blockEnd) {
			return true; // (keys or comments left)
		}
		if (header.lineStart > 0) {
			// The line above the header (it ends at lineStart - 1, a '\n').
			const size_t end = header.lineStart - 1;
			const size_t before = end == 0 ? std::string::npos : text.rfind('\n', end - 1);
			size_t first = before == std::string::npos ? 0 : before + 1;
			skipBlanks(text, first);
			if (first < end && text[first] == '#') {
				return true;
			}
		}
		const bool last = blockEnd == text.size();
		text.erase(header.lineStart, blockEnd - header.lineStart);
		if (last) {
			// No blank lines left at the end.
			const std::string eol = newline(text);
			while (text.size() >= 2 * eol.size() && text.compare(text.size() - 2 * eol.size(), 2 * eol.size(), eol + eol) == 0) {
				text.erase(text.size() - eol.size());
			}
		}
		return true;
	}
	return true;
}

} // namespace app
