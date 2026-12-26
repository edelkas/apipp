#include "Compress.h"

#include <cstdlib>

#include "../third_party/miniz/miniz_npp.h"
#include "../third_party/stb/stb_image.h"

namespace rsblsb {
int uncompressBytesMalloc(const unsigned char* data, int size, unsigned char** out)
{
	int inflated = -1;
	*out = reinterpret_cast<unsigned char*>(stbi_zlib_decode_malloc_guesssize(
		reinterpret_cast<const char*>(data), size, size, &inflated));
	return *out != nullptr ? inflated : -1;
}

int uncompressBytesNoMalloc(const unsigned char* data, int size, unsigned char* out, int outSize)
{
	return stbi_zlib_decode_buffer(reinterpret_cast<char*>(out), outSize, reinterpret_cast<const char*>(data),
		size);
}

int compressBytesNoMalloc2(const unsigned char* data, int size, unsigned char* out, int outSize)
{
	// Flags: a zlib header, no extra probes (the fastest level).
	return static_cast<int>(tdefl_compress_mem_to_mem(out, static_cast<size_t>(outSize), data,
		static_cast<size_t>(size), TDEFL_WRITE_ZLIB_HEADER));
}

int uncompressBytesNoMalloc2(const unsigned char* data, int size, unsigned char* out, int outSize)
{
	return static_cast<int>(tinfl_decompress_mem_to_mem(out, static_cast<size_t>(outSize), data,
		static_cast<size_t>(size), TINFL_FLAG_PARSE_ZLIB_HEADER));
}
} // namespace rsblsb
