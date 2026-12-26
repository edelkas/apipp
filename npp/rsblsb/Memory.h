#pragma once

namespace rsblsb {
// malloc / free under one global lock (rsblsb's `mtx`, 0x05f66... in the
// binary). 0x04b47070, 0x04b470b0
void* threadSafeMalloc(unsigned int size);
void threadSafeFree(void* p);
} // namespace rsblsb
