#pragma once

#include "../NppVersion.h"
#include "PThreads.h"

#if !NPP_PTHREADS
#include <condition_variable>
#include <mutex>
#endif

namespace rsblsb {
// The developer's lock: a pthread_mutex_t and a flag (libnpp.so: the flag
// at +0x28, 0x30 bytes; npp.dll x86: +0x4, 8 bytes). lock and unlock are
// inlined everywhere; the constructor is pthread_mutex_init with no
// attributes, the destructor (0x04aa00e0) pthread_mutex_destroy.
// Without NPP_PTHREADS, std::mutex stands in (PThreads.h).
class Mutex {
public:
#if NPP_PTHREADS
	Mutex() { pthread_mutex_init(&mutex, nullptr); }
	~Mutex() { pthread_mutex_destroy(&mutex); }
#else
	Mutex() = default;
#endif
	Mutex(const Mutex&) = delete;
	Mutex& operator=(const Mutex&) = delete;

	void lock()
	{
		locked = true; // RECON: set before waiting, as the binary does
#if NPP_PTHREADS
		pthread_mutex_lock(&mutex);
#else
		mutex.lock();
#endif
	}
	// RECON: the binary's inlined pthread_mutex_trylock leaves the flag
	// alone (UserProfile::saveToFile).
	bool tryLock()
	{
#if NPP_PTHREADS
		return pthread_mutex_trylock(&mutex) == 0;
#else
		return mutex.try_lock();
#endif
	}
	void unlock()
	{
#if NPP_PTHREADS
		pthread_mutex_unlock(&mutex);
#else
		mutex.unlock();
#endif
		locked = false;
	}
	// Whether lock was called without unlock (RECON: no accessor in the
	// binary; for tests).
	bool isLocked() const { return locked; }

#if NPP_PTHREADS
	pthread_mutex_t* native() { return &mutex; } // for pthread_cond_wait (ThreadBody)

private:
	pthread_mutex_t mutex;
#else
private:
	std::mutex mutex;
#endif
	bool locked = false; // RECON: name
};
#if NPP_PTHREADS
NPP_LAYOUT_ASSERT(sizeof(Mutex) == 0x30, "libnpp.so's Mutex");
#endif
NPP_LAYOUT_ASSERT_X86(!NPP_PTHREADS || sizeof(Mutex) == 8, "npp.dll's Mutex");

// A condition variable (a pthread_cond_t in the binary). Its destructor
// (pthread_cond_destroy, 0x04aa00f0) is emitted; the constructor
// (pthread_cond_init with no attributes) is inlined in ThreadBody's.
// RECON: the class of ThreadBody::wake and of NPPGame.cpp's
// waitingForBuiltInLevelUpload; wait and broadcast inlined. Without
// NPP_PTHREADS, std::condition_variable_any stands in.
class WaitCondition {
public:
#if NPP_PTHREADS
	WaitCondition() { pthread_cond_init(&condition, nullptr); }
	~WaitCondition() { pthread_cond_destroy(&condition); }
#else
	WaitCondition() = default;
#endif
	WaitCondition(const WaitCondition&) = delete;
	WaitCondition& operator=(const WaitCondition&) = delete;

	// Wakes every waiter (pthread_cond_broadcast, inlined:
	// upload_built_in_level_callback).
	void broadcast()
	{
#if NPP_PTHREADS
		pthread_cond_broadcast(&condition);
#else
		condition.notify_all();
#endif
	}
	// Waits for a broadcast with `mutex` locked (pthread_cond_wait:
	// ThreadBody::continueRunning). Does not touch the mutex's flag.
	void wait(Mutex& mutex)
	{
#if NPP_PTHREADS
		pthread_cond_wait(&condition, mutex.native());
#else
		condition.wait(mutex);
#endif
	}

private:
#if NPP_PTHREADS
	pthread_cond_t condition;
#else
	std::condition_variable_any condition;
#endif
};

// A pthread_cond_t that is never destroyed: the originals' global ones
// (AttractMode's am_wc, ProfileSave's sg_wc and sc_wc) are plain data with
// no destructor, and their worker threads still wait on them at exit.
// RECON: a class of ours. With glibc 2.25 and later a destructor's
// pthread_cond_destroy waits for those waiters, so the exit hangs (the
// Linux build, 30w). Without NPP_PTHREADS, std::condition_variable_any.
class RawWaitCondition {
public:
#if NPP_PTHREADS
	RawWaitCondition() { pthread_cond_init(&condition, nullptr); }
#else
	RawWaitCondition() = default;
#endif
	RawWaitCondition(const RawWaitCondition&) = delete;
	RawWaitCondition& operator=(const RawWaitCondition&) = delete;

	void broadcast()
	{
#if NPP_PTHREADS
		pthread_cond_broadcast(&condition);
#else
		condition.notify_all();
#endif
	}
	void wait(Mutex& mutex)
	{
#if NPP_PTHREADS
		pthread_cond_wait(&condition, mutex.native());
#else
		condition.wait(mutex);
#endif
	}

private:
#if NPP_PTHREADS
	pthread_cond_t condition;
#else
	std::condition_variable_any condition;
#endif
};

#if NPP_PTHREADS
// With pthreads every Mutex has the binary's layout.
using InPlaceMutex = Mutex;
#else
// Mutex at the binary's size, for the classes whose layout is kept (a
// pthread_mutex_t, 0x28 bytes, then the flag; 0x30 bytes). The binary inlines
// its construction (pthread_mutex_init with no attributes) and destruction
// (pthread_mutex_destroy). RECON: a separate class so that the classes that
// use rsblsb::Mutex keep std::mutex; under Windows an SRWLOCK sits in the
// storage (MutexInPlace.cpp).
class InPlaceMutex {
public:
	InPlaceMutex();
	~InPlaceMutex();
	InPlaceMutex(const InPlaceMutex&) = delete;
	InPlaceMutex& operator=(const InPlaceMutex&) = delete;
	void lock();
	void unlock();
	bool isLocked() const { return locked; }

private:
	alignas(8) unsigned char storage[0x28]; // pthread_mutex_t
	bool locked;                            // +0x28 RECON: name
};
NPP_LAYOUT_ASSERT(sizeof(InPlaceMutex) == 0x30, "the binary's Mutex size");
#endif
} // namespace rsblsb
