#pragma once

namespace rsblsb {

// Growable array from libRsblsbShared.
// Layout observed from inlined construction in the physics code (data =
// nullptr, 8 zero bytes, then 4) and destruction (delete[] data). Growth
// policy from List<DVector2>::append (0x04ab6260), List<T>::grow and
// List<T>::ensureAlloced (several instantiations, e.g. List<Vec2>): capacities
// are powers of two, and after each reallocation the growth step becomes twice
// the new capacity.
template <typename T>
class List {
public:
	List() : data(nullptr), count(0), capacity(0), growBy(4) {}
	// A copy, as inlined in GraphicsMenu::updateSettingsIndices (0x049fd5a0):
	// the assignment's steps on an empty list.
	List(const List& other) : data(nullptr), count(0), capacity(0), growBy(4) { *this = other; }
	// Frees the storage and returns to the constructed state (as inlined in
	// GridEntity::~GridEntity, 0x04aaaff0).
	~List() { freeData(); }

	// Frees the storage and returns to the constructed state. RECON: name;
	// always inlined (destructors, HtmlRequest::reset / free).
	void freeData()
	{
		if (data != nullptr) {
			delete[] data;
			data = nullptr;
		}
		count = 0;
		capacity = 0;
		growBy = 4;
	}

	int size() const { return count; }
	int getLength() const { return count; } // the original name (libCommonPlatform imports it)
	// Empties the list, keeping its storage. RECON: name; always inlined.
	void clear() { count = 0; }
	T& operator[](int i) { return data[i]; }
	const T& operator[](int i) const { return data[i]; }

	void append(const T& value)
	{
		if (data == nullptr) {
			ensureAlloced(growBy);
		}
		if (count == capacity) {
			grow();
		}
		data[count] = value;
		count++;
	}

	// Counts in one more element without assigning it (the slot keeps what
	// the storage holds) and returns it; room is made for exactly one more,
	// not by `growBy`. RECON: name; inlined in NPPLogo::loadFromFile.
	T& extend()
	{
		ensureAlloced(count + 1);
		return data[count++];
	}

	// Index of the first element equal to `value`, or -1.
	int findIndex(const T& value) const
	{
		for (int i = 0; i < count; i++) {
			if (data[i] == value) {
				return i;
			}
		}
		return -1;
	}

	// Removes the element at `index`, moving the later ones down. RECON: a
	// negative index is turned into count - index (so -1 is never in range),
	// as observed in the inlined copies (GridEntity::removeEntityFromCell).
	void removeIndex(int index)
	{
		if (data == nullptr) {
			return;
		}
		if (index < 0) {
			index = count - index;
			if (index < 0) {
				return;
			}
		}
		if (index >= count) {
			return;
		}
		count--;
		for (int i = index; i < count; i++) {
			data[i] = data[i + 1];
		}
	}

	// A range removal as the binary inlines it (renderNavigationBar's,
	// 0x0494a87b Rizin). RECON: name and intent. With first = max(0,
	// min(a, b)) and last = min(max(a, b), count), the elements from
	// first + last on move down to first and the count becomes last. So
	// (i + 1, count - 1) keeps max(i + 1, count - 1) elements: at most the
	// last one goes, whatever i is. Kept as observed.
	void removeRange(int a, int b)
	{
		int first = b < a ? b : a;
		int last = b < a ? a : b;
		if (first < 0) {
			first = 0;
		}
		if (last > count) {
			last = count;
		}
		for (int k = first; k < count - last; k++) {
			data[k] = data[k + last];
		}
		count = last;
	}

	// Removes the first element equal to `value`, if any.
	void remove(const T& value) { removeIndex(findIndex(value)); }

	// Inserts `value` at `index`, moving the later elements up. An index at
	// or past the end stores there and makes the list end after it (the
	// gap keeps whatever the storage holds). RECON (kept): a negative index
	// means count - index (past the end); one growth step is taken, which
	// may not reach a far index. 0x0498a2a0 (List<float>)
	void insert(const T& value, int index)
	{
		const int at = index >= 0 ? index : count - index;
		if (at < count) {
			if (count == capacity) {
				grow();
			}
			for (int i = count; i > at; i--) {
				data[i] = data[i - 1];
			}
			count++;
			data[at] = value;
		}
		else {
			if (capacity <= at) {
				grow();
			}
			data[at] = value;
			count = at + 1;
		}
	}

	// Counts in `n` more elements and returns the first of them (unassigned).
	// 0x04971a60 (List<LevelTransitionStrokeLines>)
	T* appendToRawPtr(int n)
	{
		ensureAlloced(count + n);
		T* first = data + count;
		count += n;
		return first;
	}

	// Makes room for at least `n` elements.
	void ensureAlloced(int n)
	{
		if (capacity < n) {
			reallocate(nextPowerOfTwo(n));
		}
	}

	// RECON: when growBy is not positive the binary does not grow, and append
	// then writes past the end; kept as observed.
	void grow()
	{
		if (growBy > 0) {
			reallocate(nextPowerOfTwo(capacity + growBy));
		}
	}

	// As inlined in reloadPalettes (0x04874721 Rizin): the step is taken from
	// `other`, room is made for its capacity (not its count), then its
	// elements are copied.
	List& operator=(const List& other)
	{
		growBy = other.growBy;
		ensureAlloced(other.capacity);
		count = other.count;
		for (int i = 0; i < count; i++) {
			data[i] = other.data[i];
		}
		return *this;
	}

private:
	static int nextPowerOfTwo(int n)
	{
		unsigned int v = static_cast<unsigned int>(n - 1);
		v |= static_cast<unsigned int>(static_cast<int>(v) >> 1);
		v |= static_cast<unsigned int>(static_cast<int>(v) >> 2);
		v |= static_cast<unsigned int>(static_cast<int>(v) >> 4);
		v |= static_cast<unsigned int>(static_cast<int>(v) >> 8);
		v |= static_cast<unsigned int>(static_cast<int>(v) >> 16);
		return static_cast<int>(v) + 1;
	}

	// The binary copies `capacity` elements, not `count`. The new storage is
	// default-initialized: element types with a constructor (DVector2) start
	// at zero, pointers keep whatever the allocator hands out (observed in the
	// whole-level test: a reused block keeps its old contents).
	void reallocate(int newCapacity)
	{
		T* old = data;
		data = new T[newCapacity];
		if (old != nullptr) {
			for (int i = 0; i < capacity; i++) {
				data[i] = old[i];
			}
			delete[] old;
		}
		capacity = newCapacity;
		growBy = newCapacity * 2;
	}

public: // the fields, for callers that copy lists by hand (JSONVariable)
	T* data;      // +0x00
	int count;    // +0x08
	int capacity; // +0x0c
	int growBy;   // +0x10 RECON: name; 4 at every construction site seen so far
};

} // namespace rsblsb
