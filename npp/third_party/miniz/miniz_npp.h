#pragma once

// miniz v1.16 beta r1 as the game built it. Include this, not miniz.h.
//
// The release was a single miniz.c, which set the platform macros below
// before the inflater's declarations. The only upstream copy left is
// richgel999/miniz baa0e21, the same code split into files: there miniz.h
// includes miniz_common.h and miniz_tinfl.h before it sets the macros, so
// tinfl gets a 32-bit bit buffer (TINFL_USE_64BIT_BITBUF unset) and byte-wise
// MZ_READ_LE16/32. libnpp.so's tinfl refills 32 bits at a time into a 64-bit
// buffer, as the single file did; observed in verify_thirdparty.py miniz, where
// the split build reads ahead less before a stored block (the saved m_dist
// then differs). Setting the macros first, exactly as miniz.h would, restores
// the single file's configuration; miniz.h's own identical definitions
// follow harmlessly.

#if defined(_M_IX86) || defined(_M_X64) || defined(__i386__) || defined(__i386) || defined(__i486__) || \
	defined(__i486) || defined(i386) || defined(__ia64__) || defined(__x86_64__)
#define MINIZ_X86_OR_X64_CPU 1
#endif

#if (__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__) || MINIZ_X86_OR_X64_CPU
#define MINIZ_LITTLE_ENDIAN 1
#endif

#if MINIZ_X86_OR_X64_CPU
#define MINIZ_USE_UNALIGNED_LOADS_AND_STORES 1
#endif

#if defined(_M_X64) || defined(_WIN64) || defined(__MINGW64__) || defined(_LP64) || defined(__LP64__) || \
	defined(__ia64__) || defined(__x86_64__)
#define MINIZ_HAS_64BIT_REGISTERS 1
#endif

#include "miniz.h"
