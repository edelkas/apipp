#pragma once

// The few protobuf wire-format pieces the Steam messages need: a writer
// that appends fields, and a reader that walks a message's fields. No
// schema: callers name fields by number (docs/steam.md lists the messages).

#include <cstdint>
#include <string>

namespace steam {

class ProtoWriter {
public:
	void varint(unsigned field, uint64_t value)
	{
		key(field, 0);
		rawVarint(value);
	}
	void boolean(unsigned field, bool value) { varint(field, value ? 1 : 0); }
	// int32 fields: negative values go out as 10-byte varints, as protobuf does.
	void int32(unsigned field, int32_t value) { varint(field, static_cast<uint64_t>(static_cast<int64_t>(value))); }
	void fixed32(unsigned field, uint32_t value)
	{
		key(field, 5);
		for (int i = 0; i < 4; i++) {
			out_.push_back(static_cast<char>(value >> (8 * i)));
		}
	}
	void fixed64(unsigned field, uint64_t value)
	{
		key(field, 1);
		for (int i = 0; i < 8; i++) {
			out_.push_back(static_cast<char>(value >> (8 * i)));
		}
	}
	void bytes(unsigned field, const std::string& value)
	{
		key(field, 2);
		rawVarint(value.size());
		out_ += value;
	}
	void message(unsigned field, const ProtoWriter& inner) { bytes(field, inner.out_); }

	const std::string& data() const { return out_; }

private:
	void key(unsigned field, unsigned wireType) { rawVarint((static_cast<uint64_t>(field) << 3) | wireType); }
	void rawVarint(uint64_t value)
	{
		while (value >= 0x80) {
			out_.push_back(static_cast<char>((value & 0x7f) | 0x80));
			value >>= 7;
		}
		out_.push_back(static_cast<char>(value));
	}

	std::string out_;
};

// Walks the fields of one message:
//   ProtoReader r(data);
//   while (r.next()) { switch (r.field()) { case 1: x = r.value(); ... } }
// value() is the varint or fixed value, bytes() the length-delimited one.
// ok() is false after a malformed field (next() then returns false).
class ProtoReader {
public:
	explicit ProtoReader(const std::string& data) : data_(data) {}

	bool next()
	{
		if (pos_ >= data_.size() || !ok_) {
			return false;
		}
		uint64_t key;
		if (!readVarint(key)) {
			return fail();
		}
		field_ = static_cast<unsigned>(key >> 3);
		wireType_ = static_cast<unsigned>(key & 7);
		bytes_.clear();
		value_ = 0;
		switch (wireType_) {
		case 0:
			return readVarint(value_) || fail();
		case 1:
			return readFixed(8) || fail();
		case 5:
			return readFixed(4) || fail();
		case 2: {
			uint64_t size;
			if (!readVarint(size) || size > data_.size() - pos_) {
				return fail();
			}
			bytes_ = data_.substr(pos_, static_cast<size_t>(size));
			pos_ += static_cast<size_t>(size);
			return true;
		}
		default:
			return fail(); // groups (3, 4) are not used by Steam's messages
		}
	}

	unsigned field() const { return field_; }
	unsigned wireType() const { return wireType_; }
	uint64_t value() const { return value_; }
	int32_t int32() const { return static_cast<int32_t>(static_cast<uint32_t>(value_)); }
	const std::string& bytes() const { return bytes_; }
	bool ok() const { return ok_; }

private:
	bool fail()
	{
		ok_ = false;
		return false;
	}
	bool readVarint(uint64_t& out)
	{
		out = 0;
		for (int shift = 0; shift < 64; shift += 7) {
			if (pos_ >= data_.size()) {
				return false;
			}
			const unsigned char b = static_cast<unsigned char>(data_[pos_++]);
			out |= static_cast<uint64_t>(b & 0x7f) << shift;
			if (!(b & 0x80)) {
				return true;
			}
		}
		return false;
	}
	bool readFixed(int size)
	{
		if (data_.size() - pos_ < static_cast<size_t>(size)) {
			return false;
		}
		for (int i = 0; i < size; i++) {
			value_ |= static_cast<uint64_t>(static_cast<unsigned char>(data_[pos_ + i])) << (8 * i);
		}
		pos_ += size;
		return true;
	}

	const std::string& data_;
	size_t pos_ = 0;
	bool ok_ = true;
	unsigned field_ = 0;
	unsigned wireType_ = 0;
	uint64_t value_ = 0;
	std::string bytes_;
};

} // namespace steam
