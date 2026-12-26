#include "ThreadBody.h"

#include "OpSys.h"

namespace rsblsb {
ThreadBody::ThreadBody() = default;

void ThreadBody::execute()
{
	wakeLock.lock();
	lock.lock();
	hasWork = true;
	busy = true;
	wake.broadcast();
	wakeLock.unlock();
	lock.unlock();
#if NPP_PTHREADS
	// RECON: the binary unlocks wakeLock a second time (no effect on an
	// unlocked default pthread mutex; undefined with std::mutex, so only
	// here).
	wakeLock.unlock();
#endif
}

void ThreadBody::kill()
{
	lock.lock();
	running = false;
	busy = true;
	lock.unlock();
	wake.broadcast();
}

void ThreadBody::cancel()
{
	if (created) {
#if NPP_PTHREADS
		pthread_cancel(thread);
#else
		// RECON: std::thread cannot be cancelled, so the thread is left to
		// see `running` and return.
		thread.detach();
#endif
	}
	created = false;
	running = false;
	hasWork = false;
	busy = false;
}

bool ThreadBody::continueRunning(bool moreWork)
{
	hasWork = moreWork;
	lock.lock();
	busy = moreWork;
	bool result = running;
	if (running && !moreWork) {
		result = true;
		wake.wait(lock);
	}
	lock.unlock();
	return result;
}

void ThreadBody::block()
{
	for (;;) {
		lock.lock();
		if (!hasWork && !busy) {
			break;
		}
		lock.unlock();
	}
	lock.unlock();
}

void ThreadBody::blockAndSleep(float seconds)
{
	for (;;) {
		lock.lock();
		if (!hasWork && !busy) {
			break;
		}
		lock.unlock();
		shared::global_opsys->sleep(seconds);
	}
	lock.unlock();
}

void ThreadBody::sleep(float seconds)
{
	shared::global_opsys->sleep(seconds);
}

namespace {
// The thread start, with no attributes (pthread_create's second argument
// is null in every variant).
void startThread(ThreadBody& body, ThreadBody::Function function, void* argument)
{
#if NPP_PTHREADS
	pthread_create(&body.thread, nullptr, function, argument);
#else
	body.thread = std::thread(function, argument);
#endif
}
} // namespace

void ThreadBody::create(Function function, void* data)
{
	running = true;
	user = data;
	startThread(*this, function, this);
	created = true;
	block();
}

void ThreadBody::createWithPriority(Function function, void* data, int priority)
{
	running = true;
	user = data;
	// RECON: the binary fills a pthread_attr_t (explicit scheduling, the
	// priority as sched_priority) and then creates the thread without it.
	(void)priority;
	startThread(*this, function, data);
	created = true;
	block();
}

void ThreadBody::createWithCPUID(Function function, void* data, int cpu)
{
	running = true;
	user = data;
	(void)cpu; // RECON: never read
	startThread(*this, function, data);
	created = true;
	block();
}

void ThreadBody::createWithPriorityAndCPUID(Function function, void* data, int priority, int cpu)
{
	// The same code as createWithPriority; the CPU id is never read.
	createWithPriority(function, data, priority);
	(void)cpu;
}
} // namespace rsblsb
