#include "dump.h"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <filesystem>

#include <zlib.h>

#ifndef _WIN32
#include <fcntl.h>
#include <unistd.h>
#endif

namespace dump {

namespace {

const char kMagic[8] = {'A', 'P', 'I', 'P', 'P', 'D', 'M', 'P'};

enum BlockType : uint8_t { kHeader = 1, kTable = 2, kRows = 3, kTableEnd = 4, kEnd = 5 };

const size_t kRowsBlockBytes = 1 << 20;        // a rows block is flushed past this
const uint32_t kLargestBlock = 256u << 20;     // a reader refuses blocks above this
const uint8_t kNullable = 1;
const uint8_t kKey = 2;

void putVarint(std::string& out, uint64_t v)
{
	while (v >= 0x80) {
		out.push_back(static_cast<char>((v & 0x7f) | 0x80));
		v >>= 7;
	}
	out.push_back(static_cast<char>(v));
}

void putString(std::string& out, const std::string& s)
{
	putVarint(out, s.size());
	out += s;
}

void putU32(std::string& out, uint32_t v)
{
	for (int i = 0; i < 4; i++) {
		out.push_back(static_cast<char>((v >> (8 * i)) & 0xff));
	}
}

uint32_t getU32(const unsigned char* p)
{
	return static_cast<uint32_t>(p[0]) | static_cast<uint32_t>(p[1]) << 8 | static_cast<uint32_t>(p[2]) << 16 |
		static_cast<uint32_t>(p[3]) << 24;
}

// Reads from a block's bytes; past the end, ok() turns false.
class Cursor {
public:
	explicit Cursor(const std::string& s) : s_(s) {}
	bool ok() const { return ok_; }
	bool atEnd() const { return at_ == s_.size(); }
	uint64_t varint()
	{
		uint64_t v = 0;
		for (int shift = 0; shift < 64; shift += 7) {
			if (at_ >= s_.size()) {
				ok_ = false;
				return 0;
			}
			const uint8_t b = static_cast<uint8_t>(s_[at_++]);
			v |= static_cast<uint64_t>(b & 0x7f) << shift;
			if ((b & 0x80) == 0) {
				return v;
			}
		}
		ok_ = false;
		return 0;
	}
	uint8_t byte()
	{
		if (at_ >= s_.size()) {
			ok_ = false;
			return 0;
		}
		return static_cast<uint8_t>(s_[at_++]);
	}
	std::string string()
	{
		const uint64_t n = varint();
		if (!ok_ || n > s_.size() - at_) {
			ok_ = false;
			return std::string();
		}
		std::string v = s_.substr(at_, static_cast<size_t>(n));
		at_ += static_cast<size_t>(n);
		return v;
	}

private:
	const std::string& s_;
	size_t at_ = 0;
	bool ok_ = true;
};

bool parseInt(const std::string& s, int64_t& v)
{
	if (s.empty()) {
		return false;
	}
	errno = 0;
	char* end = nullptr;
	const long long n = std::strtoll(s.c_str(), &end, 10);
	if (errno != 0 || end != s.c_str() + s.size()) {
		return false;
	}
	v = n;
	return true;
}

bool parseUint(const std::string& s, uint64_t& v)
{
	if (s.empty() || s[0] == '-' || s[0] == '+') {
		return false;
	}
	errno = 0;
	char* end = nullptr;
	const unsigned long long n = std::strtoull(s.c_str(), &end, 10);
	if (errno != 0 || end != s.c_str() + s.size()) {
		return false;
	}
	v = n;
	return true;
}

} // namespace

const char* typeName(Type t)
{
	switch (t) {
	case Type::Int:
		return "int";
	case Type::Uint:
		return "uint";
	case Type::Text:
		return "text";
	case Type::Bytes:
		return "bytes";
	case Type::DateTime:
		return "datetime";
	case Type::Decimal:
		return "decimal";
	}
	return "?";
}

// -- the writer ------------------------------------------------------------------

Writer::~Writer()
{
	abandon();
}

bool Writer::open(const std::string& path, std::string& error)
{
	path_ = path;
	const std::string part = path + ".part";
#ifdef _WIN32
	file_ = std::fopen(part.c_str(), "wb");
#else
	const int fd = ::open(part.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
	file_ = fd < 0 ? nullptr : fdopen(fd, "wb");
	if (file_ == nullptr && fd >= 0) {
		::close(fd);
	}
#endif
	if (file_ == nullptr) {
		error = "cannot write " + part;
		return false;
	}
	std::string head(kMagic, 8);
	putU32(head, kFormatVersion);
	if (std::fwrite(head.data(), 1, head.size(), file_) != head.size()) {
		error = "cannot write " + part;
		return false;
	}
	written_ = head.size();
	return true;
}

bool Writer::block(uint8_t type, const std::string& raw, std::string& error)
{
	uLongf packedSize = compressBound(static_cast<uLong>(raw.size()));
	std::string packed(packedSize, '\0');
	if (compress2(reinterpret_cast<Bytef*>(&packed[0]), &packedSize, reinterpret_cast<const Bytef*>(raw.data()),
			static_cast<uLong>(raw.size()), 6) != Z_OK) {
		error = "zlib could not pack a block";
		return false;
	}
	packed.resize(packedSize);
	std::string head;
	head.push_back(static_cast<char>(type));
	putU32(head, static_cast<uint32_t>(packed.size()));
	putU32(head, static_cast<uint32_t>(raw.size()));
	putU32(head, static_cast<uint32_t>(crc32(0L, reinterpret_cast<const Bytef*>(raw.data()), static_cast<uInt>(raw.size()))));
	if (std::fwrite(head.data(), 1, head.size(), file_) != head.size() ||
		std::fwrite(packed.data(), 1, packed.size(), file_) != packed.size()) {
		error = "cannot write " + path_ + ".part (" + std::strerror(errno) + ")";
		return false;
	}
	written_ += head.size() + packed.size();
	return true;
}

bool Writer::header(const Header& h, std::string& error)
{
	std::string raw;
	putVarint(raw, h.size());
	for (const auto& kv : h) {
		putString(raw, kv.first);
		putString(raw, kv.second);
	}
	return block(kHeader, raw, error);
}

bool Writer::beginTable(const Table& t, std::string& error)
{
	table_ = t;
	inTable_ = true;
	tableRows_ = 0;
	rows_.clear();
	rowsInBlock_ = 0;
	std::string raw;
	putString(raw, t.name);
	putVarint(raw, t.columns.size());
	for (const Column& c : t.columns) {
		putString(raw, c.name);
		raw.push_back(static_cast<char>(c.type));
		raw.push_back(static_cast<char>((c.nullable ? kNullable : 0) | (c.key ? kKey : 0)));
		putString(raw, c.declared);
	}
	return block(kTable, raw, error);
}

bool Writer::row(const Row& values, std::string& error)
{
	if (values.size() != table_.columns.size()) {
		error = table_.name + ": a row of " + std::to_string(values.size()) + " values for " +
			std::to_string(table_.columns.size()) + " columns";
		return false;
	}
	std::string encoded;
	for (size_t i = 0; i < values.size(); i++) {
		const Column& c = table_.columns[i];
		if (c.nullable) {
			encoded.push_back(values[i] ? 1 : 0);
			if (!values[i]) {
				continue;
			}
		} else if (!values[i]) {
			error = table_.name + "." + c.name + ": NULL in a column that has none";
			return false;
		}
		const std::string& v = *values[i];
		if (c.type == Type::Int) {
			int64_t n = 0;
			if (!parseInt(v, n)) {
				error = table_.name + "." + c.name + ": not an integer";
				return false;
			}
			putVarint(encoded, (static_cast<uint64_t>(n) << 1) ^ static_cast<uint64_t>(n >> 63)); // zigzag
		} else if (c.type == Type::Uint) {
			uint64_t n = 0;
			if (!parseUint(v, n)) {
				error = table_.name + "." + c.name + ": not an unsigned integer";
				return false;
			}
			putVarint(encoded, n);
		} else {
			putString(encoded, v);
		}
	}
	rows_ += encoded;
	rowsInBlock_++;
	tableRows_++;
	totalRows_++;
	return rows_.size() < kRowsBlockBytes || flushRows(error);
}

bool Writer::flushRows(std::string& error)
{
	if (rowsInBlock_ == 0) {
		return true;
	}
	std::string raw;
	putVarint(raw, rowsInBlock_);
	raw += rows_;
	rows_.clear();
	rowsInBlock_ = 0;
	return block(kRows, raw, error);
}

bool Writer::endTable(std::string& error)
{
	if (!flushRows(error)) {
		return false;
	}
	std::string raw;
	putVarint(raw, tableRows_);
	inTable_ = false;
	tables_++;
	return block(kTableEnd, raw, error);
}

bool Writer::finish(std::string& error)
{
	if (inTable_ && !endTable(error)) {
		return false;
	}
	std::string raw;
	putVarint(raw, tables_);
	putVarint(raw, totalRows_);
	if (!block(kEnd, raw, error)) {
		return false;
	}
	const bool flushed = std::fflush(file_) == 0;
	const bool closed = std::fclose(file_) == 0;
	file_ = nullptr;
	if (!flushed || !closed) {
		error = "cannot write " + path_ + ".part";
		return false;
	}
	std::error_code ec;
	std::filesystem::rename(path_ + ".part", path_, ec);
	if (ec) {
		error = "cannot rename " + path_ + ".part to " + path_ + ": " + ec.message();
		return false;
	}
	return true;
}

void Writer::abandon()
{
	if (file_ != nullptr) {
		std::fclose(file_);
		file_ = nullptr;
		std::error_code ec;
		std::filesystem::remove(path_ + ".part", ec);
	}
}

// -- the reader ------------------------------------------------------------------

Reader::~Reader()
{
	if (file_ != nullptr) {
		std::fclose(file_);
	}
}

bool Reader::readBlock(uint8_t& type, std::string& raw, std::string& error)
{
	unsigned char head[13];
	if (std::fread(head, 1, sizeof head, file_) != sizeof head) {
		error = "the dump is cut short (no end block)";
		return false;
	}
	type = head[0];
	const uint32_t stored = getU32(head + 1);
	const uint32_t rawSize = getU32(head + 5);
	const uint32_t crc = getU32(head + 9);
	if (stored > kLargestBlock || rawSize > kLargestBlock) {
		error = "the dump is damaged (a block of " + std::to_string(rawSize) + " bytes)";
		return false;
	}
	std::string packed(stored, '\0');
	if (stored > 0 && std::fread(&packed[0], 1, stored, file_) != stored) {
		error = "the dump is cut short";
		return false;
	}
	position_ += sizeof head + stored;
	raw.assign(rawSize, '\0');
	uLongf size = rawSize;
	if (uncompress(reinterpret_cast<Bytef*>(rawSize > 0 ? &raw[0] : nullptr), &size,
			reinterpret_cast<const Bytef*>(packed.data()), stored) != Z_OK ||
		size != rawSize ||
		static_cast<uint32_t>(crc32(0L, reinterpret_cast<const Bytef*>(raw.data()), static_cast<uInt>(raw.size()))) != crc) {
		error = "the dump is damaged (a block's CRC-32 does not match)";
		return false;
	}
	return true;
}

bool Reader::open(const std::string& path, std::string& error)
{
	file_ = std::fopen(path.c_str(), "rb");
	if (file_ == nullptr) {
		error = "cannot read " + path;
		return false;
	}
	std::error_code ec;
	size_ = static_cast<uint64_t>(std::filesystem::file_size(path, ec));
	unsigned char head[12];
	if (std::fread(head, 1, sizeof head, file_) != sizeof head || std::memcmp(head, kMagic, 8) != 0) {
		error = path + " is not an API++ dump";
		return false;
	}
	position_ = sizeof head;
	const uint32_t version = getU32(head + 8);
	if (version != kFormatVersion) {
		error = path + " is a dump of format " + std::to_string(version) + "; this build reads format " +
			std::to_string(kFormatVersion) + (version > kFormatVersion ? " (a newer apipp made it)" : "");
		return false;
	}
	uint8_t type = 0;
	std::string raw;
	if (!readBlock(type, raw, error)) {
		return false;
	}
	if (type != kHeader) {
		error = "the dump has no header";
		return false;
	}
	Cursor c(raw);
	const uint64_t n = c.varint();
	for (uint64_t i = 0; i < n && c.ok(); i++) {
		std::string key = c.string();
		std::string value = c.string();
		header_.emplace_back(std::move(key), std::move(value));
	}
	if (!c.ok()) {
		error = "the dump's header is damaged";
		return false;
	}
	return true;
}

std::string Reader::headerValue(const std::string& key) const
{
	for (const auto& kv : header_) {
		if (kv.first == key) {
			return kv.second;
		}
	}
	return std::string();
}

bool Reader::next(Event& event, std::string& error)
{
	if (ended_) {
		event = Event::End;
		return true;
	}
	for (;;) {
		uint8_t type = 0;
		std::string raw;
		if (!readBlock(type, raw, error)) {
			return false;
		}
		Cursor c(raw);
		switch (type) {
		case kTable: {
			table_ = Table();
			table_.name = c.string();
			const uint64_t n = c.varint();
			for (uint64_t i = 0; i < n && c.ok(); i++) {
				Column col;
				col.name = c.string();
				col.type = static_cast<Type>(c.byte());
				const uint8_t flags = c.byte();
				col.nullable = (flags & kNullable) != 0;
				col.key = (flags & kKey) != 0;
				col.declared = c.string();
				if (col.type < Type::Int || col.type > Type::Decimal) {
					error = "table " + table_.name + ": column " + col.name + " of an unknown type (" +
						std::to_string(static_cast<int>(col.type)) + ")";
					return false;
				}
				table_.columns.push_back(std::move(col));
			}
			if (!c.ok()) {
				error = "the dump is damaged (a table's description)";
				return false;
			}
			tableRows_ = 0;
			event = Event::Table;
			return true;
		}
		case kRows: {
			rows_.clear();
			const uint64_t n = c.varint();
			for (uint64_t i = 0; i < n && c.ok(); i++) {
				Row row;
				row.reserve(table_.columns.size());
				for (const Column& col : table_.columns) {
					if (col.nullable && c.byte() == 0) {
						row.emplace_back(std::nullopt);
						continue;
					}
					if (col.type == Type::Int) {
						const uint64_t z = c.varint();
						row.emplace_back(std::to_string(static_cast<int64_t>((z >> 1) ^ (~(z & 1) + 1))));
					} else if (col.type == Type::Uint) {
						row.emplace_back(std::to_string(c.varint()));
					} else {
						row.emplace_back(c.string());
					}
				}
				rows_.push_back(std::move(row));
			}
			if (!c.ok() || !c.atEnd()) {
				error = "the dump is damaged (rows of " + table_.name + ")";
				return false;
			}
			tableRows_ += rows_.size();
			event = Event::Rows;
			return true;
		}
		case kTableEnd: {
			const uint64_t n = c.varint();
			if (!c.ok() || n != tableRows_) {
				error = "the dump is damaged (" + table_.name + " should have " + std::to_string(n) + " rows, has " +
					std::to_string(tableRows_) + ")";
				return false;
			}
			event = Event::TableEnd;
			return true;
		}
		case kEnd:
			ended_ = true;
			event = Event::End;
			return true;
		default:
			break; // a block of a later version: skipped
		}
	}
}

} // namespace dump
