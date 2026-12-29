#pragma once

// The dump format (docs/dump.md): a whole database as tables of typed
// values, independent of the database engine. `apipp export` writes one,
// `apipp import` reads one into a database.
//
// A file is "APIPPDMP", a u32 format version, then blocks. Each block is a
// type byte, its stored length, its length unpacked and the unpacked bytes'
// CRC-32 (u32 each), then the bytes, zlib-packed. Blocks: a header (key and
// value strings), then per table its description, its rows (in blocks of
// about 1 MiB) and its end (the row count), then the end of the file.
// Readers skip block types they do not know, header keys they do not know,
// and tables they have no use for: later versions can add to all three.
//
// Values travel as text, typed by their column: integers in decimal (stored
// as varints), text in UTF-8, bytes as they are, times as "YYYY-MM-DD
// HH:MM:SS" in UTC, decimals as text.

#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace dump {

const uint32_t kFormatVersion = 1;

enum class Type : uint8_t { Int = 1, Uint = 2, Text = 3, Bytes = 4, DateTime = 5, Decimal = 6 };

// "int", "uint", "text", "bytes", "datetime", "decimal".
const char* typeName(Type t);

struct Column {
	std::string name;
	Type type = Type::Text;
	bool nullable = false;
	bool key = false;         // part of the primary key
	std::string declared;     // the source's own type ("int unsigned"), for information
};

struct Table {
	std::string name;
	std::vector<Column> columns;
};

typedef std::optional<std::string> Value; // nullopt: NULL
typedef std::vector<Value> Row;

typedef std::vector<std::pair<std::string, std::string>> Header;

class Writer {
public:
	Writer() = default;
	~Writer();
	Writer(const Writer&) = delete;
	Writer& operator=(const Writer&) = delete;

	// Writes to `path`.part (only its owner can read it), renamed to `path`
	// by finish().
	bool open(const std::string& path, std::string& error);
	bool header(const Header& h, std::string& error);
	bool beginTable(const Table& t, std::string& error);
	// One row, a value per column; false for a value its type cannot hold.
	bool row(const Row& values, std::string& error);
	bool endTable(std::string& error);
	bool finish(std::string& error);
	// Removes the .part file of a dump not finished.
	void abandon();

	uint64_t bytesWritten() const { return written_; }

private:
	bool block(uint8_t type, const std::string& raw, std::string& error);
	bool flushRows(std::string& error);

	std::FILE* file_ = nullptr;
	std::string path_;
	Table table_;
	bool inTable_ = false;
	std::string rows_;      // the rows block being filled
	uint64_t rowsInBlock_ = 0;
	uint64_t tableRows_ = 0;
	uint64_t totalRows_ = 0;
	uint64_t tables_ = 0;
	uint64_t written_ = 0;
};

class Reader {
public:
	enum class Event { Table, Rows, TableEnd, End };

	Reader() = default;
	~Reader();
	Reader(const Reader&) = delete;
	Reader& operator=(const Reader&) = delete;

	// Opens the file and reads its header.
	bool open(const std::string& path, std::string& error);
	const Header& header() const { return header_; }
	std::string headerValue(const std::string& key) const;

	// The next event: a table begins (table()), rows of it (rows()), it
	// ends (its row count checked), or the file ends. False with `error` on
	// a damaged or cut file.
	bool next(Event& event, std::string& error);
	const Table& table() const { return table_; }
	std::vector<Row>& rows() { return rows_; }
	uint64_t fileSize() const { return size_; }
	uint64_t position() const { return position_; }

private:
	bool readBlock(uint8_t& type, std::string& raw, std::string& error);

	std::FILE* file_ = nullptr;
	Header header_;
	Table table_;
	std::vector<Row> rows_;
	uint64_t tableRows_ = 0;
	uint64_t size_ = 0;
	uint64_t position_ = 0;
	bool ended_ = false;
};

} // namespace dump
