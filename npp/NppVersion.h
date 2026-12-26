#pragma once

// Which version of the game the source builds, chosen at build time:
//   2018: the version of the Linux build libnpp.so, which the
//         reconstruction is verified against (tools/verify builds with
//         /DNPP_GAME_VERSION=2018).
//   2026: the "TEN++" update (lib/win/npp.dll), the default. Its changes are
//         listed in docs/npp-dll-differences.md.
// Code that differs is in `#if NPP_2026` blocks; some structures differ in
// layout too, so each version keeps its own.
#ifndef NPP_GAME_VERSION
#define NPP_GAME_VERSION 2026
#endif

#if NPP_GAME_VERSION != 2018 && NPP_GAME_VERSION != 2026
#error "NPP_GAME_VERSION must be 2018 or 2026"
#endif

#define NPP_2026 (NPP_GAME_VERSION >= 2026)

// 2026: the build number NPPGame's constructor logs (npp.dll 0x104fceb0:
// "Initializing NPP Build 2159"). libnpp.so logs none.
#define NPP_BUILD_NUMBER 2159

// 2026 only: npp.dll, loading the profile, first deletes every Steam cloud
// file whose name does not contain "nprofile.gz" (so a 2018 cloud save is
// gone on the first launch). Reproduced, but off unless built with
// /DNPP_CLOUD_DELETE_OLD_FILES=1 (src/game/ProfileSave.cpp,
// cloud_delete_old_files).
#ifndef NPP_CLOUD_DELETE_OLD_FILES
#define NPP_CLOUD_DELETE_OLD_FILES 0
#endif

// The layout checks (NPP_LAYOUT_ASSERT, a static_assert) pin libnpp.so's
// offsets and sizes: x86-64 with 8-byte pointers. They hold on 64-bit
// targets (the x64 test harnesses, a Linux x86-64 build) and are skipped on
// 32-bit ones (the Windows x86 game build, whose layouts are MSVC's x86
// ones, like npp.dll's; the x86 harnesses check those they rely on).
#if defined(_WIN64) || defined(__x86_64__) || defined(__LP64__)
#define NPP_LP64_LAYOUT_TARGET 1
#define NPP_LAYOUT_ASSERT(condition, message) static_assert(condition, message)
#else
#define NPP_LP64_LAYOUT_TARGET 0
#define NPP_LAYOUT_ASSERT(condition, message) static_assert(true, message)
#endif

// The x86 layouts the original Windows modules (2026, MSVC x86) share
// across module boundaries, where an object made by one module is used by
// another's code (the module swap, docs/platform.md): checked only in 32-bit
// builds. Offsets from the original modules' code.
#if defined(_M_IX86) || defined(__i386__)
#define NPP_LAYOUT_ASSERT_X86(condition, message) static_assert(condition, message)
#else
#define NPP_LAYOUT_ASSERT_X86(condition, message) static_assert(true, message)
#endif

// Layout checks that hold for libnpp.so's x64 2018 layout but depend on a
// 2026 change whose x64 size is not known (no 2026 x64 binary exists; e.g.
// TextTrans holds Strings in 2026). A static_assert in 2018 builds, nothing
// in 2026 builds. npp.dll's x86 offsets are checked by the x86 harnesses.
#if NPP_2026 || !NPP_LP64_LAYOUT_TARGET
#define NPP_LAYOUT_ASSERT_2018(condition, message) static_assert(true, message)
#else
#define NPP_LAYOUT_ASSERT_2018(condition, message) static_assert(condition, message)
#endif
