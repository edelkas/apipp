// InPlaceMutex (Mutex.h): the binary's inlined pthread mutex, held in place
// when the standard library stands in for pthreads.
#include "../NppVersion.h"
#include "Mutex.h"

// With NPP_PTHREADS, InPlaceMutex is Mutex itself (nothing here).
#if !NPP_PTHREADS
#include <cstring>

#ifdef _WIN32
#include <windows.h>
NPP_LAYOUT_ASSERT(sizeof(SRWLOCK) <= 0x28, "fits a pthread_mutex_t's storage");
#else
#include <pthread.h>
NPP_LAYOUT_ASSERT(sizeof(pthread_mutex_t) == 0x28, "x86-64 glibc's");
#endif

namespace rsblsb {

InPlaceMutex::InPlaceMutex()
{
#ifdef _WIN32
	std::memset(storage, 0, sizeof storage); // as glibc's pthread_mutex_init leaves it
	InitializeSRWLock(reinterpret_cast<SRWLOCK*>(storage));
#else
	pthread_mutex_init(reinterpret_cast<pthread_mutex_t*>(storage), nullptr);
#endif
	locked = false;
}

InPlaceMutex::~InPlaceMutex()
{
#ifndef _WIN32
	pthread_mutex_destroy(reinterpret_cast<pthread_mutex_t*>(storage));
#endif
}

void InPlaceMutex::lock()
{
	locked = true; // RECON: set before waiting, as Mutex::lock
#ifdef _WIN32
	AcquireSRWLockExclusive(reinterpret_cast<SRWLOCK*>(storage));
#else
	pthread_mutex_lock(reinterpret_cast<pthread_mutex_t*>(storage));
#endif
}

void InPlaceMutex::unlock()
{
#ifdef _WIN32
	ReleaseSRWLockExclusive(reinterpret_cast<SRWLOCK*>(storage));
#else
	pthread_mutex_unlock(reinterpret_cast<pthread_mutex_t*>(storage));
#endif
	locked = false;
}

} // namespace rsblsb
#endif
