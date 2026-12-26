#pragma once

// The threading primitives under the developer's Mutex, WaitCondition and
// ThreadBody (Mutex.h, ThreadBody.h). The originals use POSIX threads on
// every platform: glibc's on Linux, pthreads-win32 on Windows (the 2026
// modules import pthreadVCE2.dll, version 2.8.0). Objects holding these
// cross the module boundaries (the original RsblsbShared.dll's
// clearSharedMemory destroys the engine's, the audio engine's and the
// resource manager's mutexes with pthread_mutex_destroy), so the game
// build uses the same library and the same layouts: a pthread_mutex_t is
// 4 bytes on x86 Windows, 0x28 on x86-64 glibc.
//
//   NPP_PTHREADS 1: pthreads (the Windows x86 game build links the user's
//                   own pthreadVCE2.dll through an import library made from
//                   src/platform/win32/imports/pthreadVCE2.def).
//   NPP_PTHREADS 0: the standard library stands in (std::mutex, ...), for
//                   the test harnesses, which have no pthreads library.
#ifndef NPP_PTHREADS
#define NPP_PTHREADS 0
#endif

#if NPP_PTHREADS
#ifdef _WIN32
// pthreads-win32 2.8.0's ABI (its pthread.h): every object is a pointer to
// the library's own structure, except pthread_t, a handle and a reuse
// count. The functions are cdecl. Declared here so that no header of the
// library is needed; only the functions the original modules import.
extern "C" {
struct ptw32_handle_t {
	void* p;
	unsigned int x;
};
typedef ptw32_handle_t pthread_t;
typedef struct pthread_attr_t_* pthread_attr_t;
typedef struct pthread_mutex_t_* pthread_mutex_t;
typedef struct pthread_mutexattr_t_* pthread_mutexattr_t;
typedef struct pthread_cond_t_* pthread_cond_t;
typedef struct pthread_condattr_t_* pthread_condattr_t;

__declspec(dllimport) int __cdecl pthread_create(pthread_t* thread, const pthread_attr_t* attr,
	void* (__cdecl* start)(void*), void* arg);
__declspec(dllimport) int __cdecl pthread_cancel(pthread_t thread);
// Not imported by the originals (SteamHTMLInterface's exit fix).
__declspec(dllimport) int __cdecl pthread_join(pthread_t thread, void** result);
__declspec(dllimport) int __cdecl pthread_mutex_init(pthread_mutex_t* mutex, const pthread_mutexattr_t* attr);
__declspec(dllimport) int __cdecl pthread_mutex_destroy(pthread_mutex_t* mutex);
__declspec(dllimport) int __cdecl pthread_mutex_lock(pthread_mutex_t* mutex);
__declspec(dllimport) int __cdecl pthread_mutex_trylock(pthread_mutex_t* mutex);
__declspec(dllimport) int __cdecl pthread_mutex_unlock(pthread_mutex_t* mutex);
__declspec(dllimport) int __cdecl pthread_cond_init(pthread_cond_t* cond, const pthread_condattr_t* attr);
__declspec(dllimport) int __cdecl pthread_cond_destroy(pthread_cond_t* cond);
__declspec(dllimport) int __cdecl pthread_cond_wait(pthread_cond_t* cond, pthread_mutex_t* mutex);
__declspec(dllimport) int __cdecl pthread_cond_broadcast(pthread_cond_t* cond);
}
#else
#include <pthread.h>
#endif
#endif
