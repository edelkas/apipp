#pragma once

// Little-endian fields in a byte string, for the fixture formats
// (docs/fixtures.md), and their CRC-32 trailer.

#include <cstdint>
#include <string>

namespace util {

class ByteWriter {
public:
	void u8(uint8_t v) { out_.push_back(static_cast<char>(v)); }
	void u32(uint32_t v) { le(v, 4); }
	void u64(uint64_t v) { le(v, 8); }
	void i32(int32_t v) { u32(static_cast<uint32_t>(v)); }
	// A string of up to 255 bytes after its u8 length (longer ones are cut).
	void str8(const std::string& s)
	{
		const size_t n = s.size() < 255 ? s.size() : 255;
		u8(static_cast<uint8_t>(n));
		out_.append(s, 0, n);
	}
	// Bytes after their u32 length.
	void bytes(const std::string& s)
	{
		u32(static_cast<uint32_t>(s.size()));
		out_ += s;
	}
	void raw(const char* p, size_t n) { out_.append(p, n); }
	std::string& out() { return out_; }

private:
	void le(uint64_t v, int n)
	{
		for (int i = 0; i < n; i++) {
			out_.push_back(static_cast<char>((v >> (8 * i)) & 0xff));
		}
	}
	std::string out_;
};

// Reads up to `end`; once a read runs past it, ok() is false and every
// later read gives 0 / "".
class ByteReader {
public:
	ByteReader(const std::string& s, size_t end, size_t at = 0) : s_(s), end_(end), at_(at) {}
	bool ok() const { return ok_; }
	size_t at() const { return at_; }
	uint8_t u8() { return need(1) ? static_cast<uint8_t>(s_[at_++]) : 0; }
	uint32_t u32() { return static_cast<uint32_t>(le(4)); }
	uint64_t u64() { return le(8); }
	int32_t i32() { return static_cast<int32_t>(u32()); }
	std::string str8() { return take(u8()); }
	std::string bytes() { return take(u32()); }
	std::string take(size_t n)
	{
		if (!need(n)) {
			return std::string();
		}
		std::string v = s_.substr(at_, n);
		at_ += n;
		return v;
	}

private:
	uint64_t le(int n)
	{
		if (!need(static_cast<size_t>(n))) {
			return 0;
		}
		uint64_t v = 0;
		for (int i = 0; i < n; i++) {
			v |= static_cast<uint64_t>(static_cast<uint8_t>(s_[at_++])) << (8 * i);
		}
		return v;
	}
	bool need(size_t n)
	{
		if (!ok_ || at_ > end_ || end_ - at_ < n) {
			ok_ = false;
			return false;
		}
		return true;
	}
	const std::string& s_;
	size_t end_;
	size_t at_;
	bool ok_ = true;
};

// zlib's CRC-32 of the first `n` bytes.
uint32_t crc32Of(const std::string& s, size_t n);
// Appends the CRC-32 of everything before it.
void appendChecksum(std::string& file);
// Whether the file ends with the CRC-32 of the bytes before it.
bool checksumMatches(const std::string& file);
// The trailing CRC-32 as 8 hex digits ("" if the file is too short).
std::string checksumText(const std::string& file);

} // namespace util
