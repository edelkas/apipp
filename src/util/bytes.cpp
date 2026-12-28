#include "bytes.h"

#include <cstdio>

#include <zlib.h>

namespace util {

uint32_t crc32Of(const std::string& s, size_t n)
{
	uLong c = crc32(0L, Z_NULL, 0);
	size_t done = 0;
	while (done < n) {
		const size_t chunk = n - done < 0x40000000 ? n - done : 0x40000000;
		c = crc32(c, reinterpret_cast<const Bytef*>(s.data() + done), static_cast<uInt>(chunk));
		done += chunk;
	}
	return static_cast<uint32_t>(c);
}

void appendChecksum(std::string& file)
{
	const uint32_t c = crc32Of(file, file.size());
	for (int i = 0; i < 4; i++) {
		file.push_back(static_cast<char>((c >> (8 * i)) & 0xff));
	}
}

namespace {

uint32_t trailer(const std::string& file)
{
	uint32_t v = 0;
	for (int i = 0; i < 4; i++) {
		v |= static_cast<uint32_t>(static_cast<uint8_t>(file[file.size() - 4 + static_cast<size_t>(i)])) << (8 * i);
	}
	return v;
}

} // namespace

bool checksumMatches(const std::string& file)
{
	return file.size() >= 4 && trailer(file) == crc32Of(file, file.size() - 4);
}

std::string checksumText(const std::string& file)
{
	if (file.size() < 4) {
		return std::string();
	}
	char text[9];
	std::snprintf(text, sizeof(text), "%08x", trailer(file));
	return text;
}

} // namespace util
