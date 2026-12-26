#pragma once

#include "Mutex.h"

#include <cstddef>

#if !NPP_PTHREADS
#include <thread>
#endif

namespace rsblsb {
// A worker thread that sleeps until execute() hands it work. The thread
// function gets the ThreadBody itself and finds its data in `user`; it
// loops while running, calling continueRunning() between jobs (which waits
// for execute() when it has nothing left to do). Layout from the functions
// (0x04b45ca0..0x04b46120): a pthread_t, two Mutexes and a pthread_cond_t
// (npp.dll x86: +0x0, +0xc, +0x14, +0x1c, 0x28 bytes; RsblsbShared.dll
// 0x1000cb61 destroys them inside the Engine). Without NPP_PTHREADS,
// std::thread stands in (PThreads.h). RECON: member names; `wake` as a
// WaitCondition (its constructor and destructor are the cond's).
class ThreadBody {
public:
	typedef void* (*Function)(void* body);

	ThreadBody(); // 0x04b45ca0
	// Starts the thread running `function` with this body; waits until it
	// is idle. 0x04b45f50
	void create(Function function, void* data);
	// The variants below have no callers. Unlike create, they hand the
	// thread `data`, not the body. RECON: none of them has an effect beyond
	// create's: the priority goes into a pthread attribute that is never
	// passed to pthread_create (nor destroyed), and the CPU id is unused.
	void createWithPriority(Function function, void* data, int priority);           // 0x04b45fc0
	void createWithCPUID(Function function, void* data, int cpu);                   // 0x04b460a0
	void createWithPriorityAndCPUID(Function function, void* data, int priority, int cpu); // 0x04b46120
	// Wakes the thread for a job. 0x04b45d00
	void execute();
	// Asks the thread to stop (it returns at its next running check).
	// 0x04b45d70
	void kill();
	// Stops the thread at once. 0x04b45dc0
	void cancel();
	// From the thread, after a job: whether to go on (false once killed).
	// Without `moreWork` it waits for the next execute(). 0x04b45df0
	bool continueRunning(bool moreWork);
	// Waits until the thread is idle (block) or with a sleep in between.
	void block();                     // 0x04b45e70
	void blockAndSleep(float seconds); // 0x04b45ec0
	void sleep(float seconds);         // 0x04b45f30
	// RECON: inlined in the thread functions (steam_request_url).
	bool isRunning()
	{
		lock.lock();
		bool result = running;
		lock.unlock();
		return result;
	}

#if NPP_PTHREADS
	pthread_t thread;                   // +0x00 (x86 +0x0)
#else
	std::thread thread;                 // +0x00 pthread_t
#endif
	bool created = false;               // +0x08 (x86 +0x8)
	Mutex lock;                         // +0x10 (x86 +0xc) guards the flags
	Mutex wakeLock;                     // +0x40 (x86 +0x14)
	WaitCondition wake;                 // +0x70 (x86 +0x1c) waited on with `lock`
	bool running = true;                // +0xa0 (x86 +0x20)
	bool hasWork = false;               // +0xa1
	bool busy = false;                  // +0xa2
	void* user = nullptr;               // +0xa8 (x86 +0x24)
};
#if NPP_PTHREADS
NPP_LAYOUT_ASSERT(offsetof(ThreadBody, wake) == 0x70 && offsetof(ThreadBody, user) == 0xa8 &&
	sizeof(ThreadBody) == 0xb0, "libnpp.so's ThreadBody");
#endif
NPP_LAYOUT_ASSERT_X86(!NPP_PTHREADS || (offsetof(ThreadBody, wake) == 0x1c && offsetof(ThreadBody, user) == 0x24 &&
	sizeof(ThreadBody) == 0x28), "npp.dll's ThreadBody");
} // namespace rsblsb
