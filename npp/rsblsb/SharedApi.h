#pragma once

// The rsblsb::shared globals live in their own module (libRsblsbShared.so,
// RsblsbShared.dll) that the executable, the game and the renderers all
// import, so every module sees the same engine, file system, svars...
// (RsblsbShared.dll's 15 exports; libRsblsbShared.so's 13 own symbols).
//
// In the modular game build (CMake, NPP_MODULAR_BUILD) on Windows the
// declarations are dllimport, and dllexport inside RsblsbShared itself.
// Elsewhere (the test harnesses, which define the globals themselves, and
// ELF builds) the macro is empty.
#if defined(NPP_MODULAR_BUILD) && defined(_WIN32)
#if defined(RSBLSB_SHARED_BUILD)
#define RSBLSB_SHARED_API __declspec(dllexport)
#else
#define RSBLSB_SHARED_API __declspec(dllimport)
#endif
#else
#define RSBLSB_SHARED_API
#endif

// A module's entry point the engine looks up by name: getGame in the game
// library, getRenderer in a renderer (each the module's only export).
#if defined(NPP_MODULAR_BUILD) && defined(_WIN32)
#define RSBLSB_MODULE_ENTRY __declspec(dllexport)
#elif defined(NPP_MODULAR_BUILD)
#define RSBLSB_MODULE_ENTRY __attribute__((visibility("default")))
#else
#define RSBLSB_MODULE_ENTRY
#endif
