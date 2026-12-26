// miniz v1.16 beta r1 as one C++ translation unit, as the game built it (its
// statics have C++ linkage in libnpp.so), without asserts (libnpp.so imports
// no __assert_fail).
//
// RECON: libnpp.so has no zlib-style functions (mz_deflate, mz_inflate, ...)
// and no ZIP functions, so they are switched off here; mz_adler32, mz_crc32
// and mz_free are outside those switches, as in the binary. npp.dll (2026)
// has the zlib-style ones, for its gzip save files (rsblsb/Gzip.cpp).
#ifndef NDEBUG
#define NDEBUG
#endif
#include "../../NppVersion.h"
#if !NPP_2026
#define MINIZ_NO_ZLIB_APIS
#endif
#define MINIZ_NO_ARCHIVE_APIS
#include "miniz_npp.h" // the single-file configuration; see there
#include "miniz.c"
#include "miniz_tdef.c"
#include "miniz_tinfl.c"
