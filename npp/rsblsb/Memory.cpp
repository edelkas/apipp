#include "Memory.h"

#include <cstdlib>

#include "Mutex.h"

namespace rsblsb {
namespace {
Mutex mtx;
}

void* threadSafeMalloc(unsigned int size)
{
	mtx.lock();
	void* p = std::malloc(size);
	mtx.unlock();
	return p;
}

void threadSafeFree(void* p)
{
	mtx.lock();
	std::free(p);
	mtx.unlock();
}
} // namespace rsblsb
