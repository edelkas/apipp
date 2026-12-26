#pragma once

#include "../NppVersion.h"

#include <cstddef>

// A linked-list ring buffer (RECON: the expansion of LLRB): variable-size
// records written one after another into a fixed buffer, wrapping at its
// end and evicting the oldest records they overwrite. Each record links to
// the next newer and older one. The head is the current record: undo and
// redo move it along the links, and a push after an undo drops the records
// newer than the head. C linkage in the binary.

// The 0x18-byte header in front of each record's data. RECON: names.
struct LLRBRecord {
	int type;           // +0x00 the caller's tag
	int size;           // +0x04 bytes of data after the header
	LLRBRecord* newer;  // +0x08
	LLRBRecord* older;  // +0x10
};
NPP_LAYOUT_ASSERT(sizeof(LLRBRecord) == 0x18, "LLRBRecord size");

struct LLRB {
	// RECON: constructed with no buffer and no records; the capacity is left
	// for initLLRB (as UserProfile's constructor inlines it).
	void* owned = nullptr;            // +0x00 the buffer when initLLRB allocated it
	unsigned char* buffer = nullptr;  // +0x08
	size_t capacity;                  // +0x10
	LLRBRecord* head = nullptr;       // +0x18 the current record
	LLRBRecord* tail = nullptr;       // +0x20 the oldest record
};
NPP_LAYOUT_ASSERT(sizeof(LLRB) == 0x28, "LLRB size");

// The sizes are 64-bit (long in the LP64 binary).
extern "C" {
// Uses buffer, or allocates size bytes when it is null.
void initLLRB(LLRB* llrb, void* buffer, size_t size); // 0x0490dc70
void freeLLRB(LLRB* llrb);                           // 0x0490dcc0
void resetLLRB(LLRB* llrb);                          // 0x0490dcd0
// Appends a record of size bytes (copied from data unless it is null) and
// returns its data, or null when size is not below the capacity.
void* pushLLRB(LLRB* llrb, const void* data, size_t size, int type); // 0x0490dce0
// Moves the head to the older / newer record and returns its data, or null
// (the head stays) when there is none.
void* undoLLRB(LLRB* llrb);                          // 0x0490ddb0
void* redoLLRB(LLRB* llrb);                          // 0x0490dde0
void* getLLRBHead(LLRB* llrb);                       // 0x0490de10
long long getLLRBNumWriteBytes(LLRB* llrb);          // 0x0490de30 the head's size
// Headers and data from the head back to the oldest record.
long long getLLRBTotalNumBytesStored(LLRB* llrb);    // 0x0490de40
// The data of the newest record, from the head back, for which
// compare(data, key) is 0; null if none.
void* findLLRB(LLRB* llrb, const void* key, int (*compare)(const void* data, const void* key)); // 0x0490dea0
}
