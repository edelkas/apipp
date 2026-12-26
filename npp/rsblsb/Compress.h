#pragma once

namespace rsblsb {
// zlib-format compression over the statically linked stb_image 1.46 (inflate)
// and miniz 1.16 beta r1 (the "2" variants), vendored in src/third_party.
// Sizes are byte counts; -1 is failure unless noted. stb_image 1.46 inflates a
// stream cut short as if zeros followed (later versions fail instead).

// Inflates into a malloc'ed buffer (*out, null on failure; free() it) that
// starts as large as the input and grows. Returns the inflated size.
// RECON: on failure the binary returns an uninitialised register; this
// returns -1. 0x04b20b70
int uncompressBytesMalloc(const unsigned char* data, int size, unsigned char** out);

// Inflates into `out` (`outSize` bytes). 0x04b20bf0
int uncompressBytesNoMalloc(const unsigned char* data, int size, unsigned char* out, int outSize);

// Deflates into `out` with miniz; 0 on failure. 0x04b20c40
int compressBytesNoMalloc2(const unsigned char* data, int size, unsigned char* out, int outSize);

// Inflates into `out` with miniz. 0x04b20c90
int uncompressBytesNoMalloc2(const unsigned char* data, int size, unsigned char* out, int outSize);

// The stb_image_write deflate pair (CompressDeflate.cpp): stbi_zlib_compress
// at quality 10, under compress_mtx.

// Deflates into a malloc'ed stream (*out, null on failure; free() it).
// Returns its size. 0x04b20a80
int compressBytesMalloc(const unsigned char* data, int size, unsigned char** out);

// Deflates into `out`: the size when 0 < size < outSize, else -1 (the stream
// leaked, as in the binary). 0x04b20ae0
int compressBytesNoMalloc(const unsigned char* data, int size, unsigned char* out, int outSize);

class Mutex;
// Held around stbi_zlib_compress. 0x05f66070 (.bss)
extern Mutex compress_mtx;
} // namespace rsblsb
