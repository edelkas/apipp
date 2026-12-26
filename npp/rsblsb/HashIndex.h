#pragma once

namespace rsblsb {
// A hash of keys to indices into the owner's array, chaining indices that
// share a bucket (id Software's idHashIndex, as in the Doom 3 source,
// adapted: null tables instead of INVALID_INDEX, and the quirks noted
// below). 0x28 bytes. Methods are the binary's (libnpp.so); first, next
// and add are inlined there. RECON: the inline names.
class HashIndex {
public:
	// As idHashIndex: 1024 buckets and indices, nothing allocated (inlined in
	// UserProfile's constructor).
	HashIndex() { initInternal(0x400, 0x400); }
	// Inlined wherever one is destroyed: ~UserProfile (freeNPPCache's
	// delete), FontData's and Font's (~Font). free is idempotent, so the
	// owners' explicit frees before it are harmless.
	~HashIndex() { free(); }
	// RECON: not copied anywhere (idHashIndex copies; a copy here would
	// free twice).
	HashIndex(const HashIndex&) = delete;
	HashIndex& operator=(const HashIndex&) = delete;
	void initInternal(int hashSize, int indexSize);     // 0x04aebe40
	void allocateInternal(int hashSize, int indexSize); // 0x04aebe60
	void free();                                        // 0x04aebf30
	void resizeIndex(int indexSize);                    // 0x04aebf70
	// Makes room for `index` (moving every larger index up one), then adds it.
	void insertIndex(int key, int index);               // 0x04acff50

	// The first index in key's bucket, or -1.
	int first(int key) const
	{
		return hash != nullptr ? hash[key & hashMask & lookupMask] : -1;
	}
	// The index chained after `index`, or -1.
	int next(int index) const
	{
		return indexChain != nullptr ? indexChain[index & lookupMask] : -1;
	}
	void add(int key, int index)
	{
		if (hash == nullptr) {
			allocateInternal(hashSize, index >= indexSize ? index + 1 : indexSize);
		}
		else if (index >= indexSize) {
			resizeIndex(index * 2); // RECON: twice (Doom 3: index + 1), as readProfile inlines it
		}
		int bucket = key & hashMask;
		indexChain[index] = hash[bucket];
		hash[bucket] = index;
	}

	int hashSize;     // +0x00
	int indexSize;    // +0x04
	int* hash;        // +0x08
	int* indexChain;  // +0x10
	int hashMask;     // +0x18
	int lookupMask;   // +0x1c 0 until the tables exist, then -1
	int granularity;  // +0x20 indexChain grows in steps of this (0x400)
};
} // namespace rsblsb
