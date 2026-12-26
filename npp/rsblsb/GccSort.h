#pragma once

// std::sort as libstdc++ (GCC 4.8) does it: introsort (median of three,
// unguarded partition, heap sort past 2 * log2(n) levels), then insertion
// sort with a 16-element threshold. The binary's sorts are instantiations
// of it, and the order of equal elements depends on the algorithm, so the
// reconstruction uses this port instead of the platform's std::sort.
// RECON: written from the instantiations (Svars 0x04b42ac0.., RenderNode
// 0x04afe850..) and libstdc++'s source.
#include <cstddef>
#include <cstring>

namespace rsblsb {
namespace gccsort {

template<class T, class Less>
void adjustHeap(T* first, std::ptrdiff_t hole, std::ptrdiff_t length, T value, Less& less)
{
	const std::ptrdiff_t top = hole;
	std::ptrdiff_t child = hole;
	while (child < (length - 1) / 2) {
		child = 2 * (child + 1);
		if (less(first[child], first[child - 1])) {
			child--;
		}
		first[hole] = first[child];
		hole = child;
	}
	if ((length & 1) == 0 && child == (length - 2) / 2) {
		child = 2 * (child + 1);
		first[hole] = first[child - 1];
		hole = child - 1;
	}
	std::ptrdiff_t parent = (hole - 1) / 2;
	while (hole > top && less(first[parent], value)) {
		first[hole] = first[parent];
		hole = parent;
		parent = (hole - 1) / 2;
	}
	first[hole] = value;
}

template<class T, class Less>
void makeHeap(T* first, T* last, Less& less)
{
	const std::ptrdiff_t length = last - first;
	if (length < 2) {
		return;
	}
	for (std::ptrdiff_t parent = (length - 2) / 2;; parent--) {
		adjustHeap(first, parent, length, first[parent], less);
		if (parent == 0) {
			return;
		}
	}
}

template<class T, class Less>
void popHeap(T* first, T* last, T* result, Less& less)
{
	T value = *result;
	*result = *first;
	adjustHeap(first, 0, last - first, value, less);
}

template<class T, class Less>
void partialSort(T* first, T* middle, T* last, Less& less)
{
	makeHeap(first, middle, less); // __heap_select
	for (T* i = middle; i < last; i++) {
		if (less(*i, *first)) {
			popHeap(first, middle, i, less);
		}
	}
	while (middle - first > 1) { // sort_heap
		middle--;
		popHeap(first, middle, middle, less);
	}
}

template<class T, class Less>
void moveMedianToFirst(T* result, T* a, T* b, T* c, Less& less)
{
	T* pick;
	if (less(*a, *b)) {
		pick = less(*b, *c) ? b : less(*a, *c) ? c : a;
	} else {
		pick = less(*a, *c) ? a : less(*b, *c) ? c : b;
	}
	T t = *result;
	*result = *pick;
	*pick = t;
}

template<class T, class Less>
T* unguardedPartition(T* first, T* last, const T* pivot, Less& less)
{
	for (;;) {
		while (less(*first, *pivot)) {
			first++;
		}
		last--;
		while (less(*pivot, *last)) {
			last--;
		}
		if (!(first < last)) {
			return first;
		}
		T t = *first;
		*first = *last;
		*last = t;
		first++;
	}
}

template<class T, class Less>
void introsortLoop(T* first, T* last, std::ptrdiff_t depth, Less& less)
{
	while (last - first > 16) {
		if (depth == 0) {
			partialSort(first, last, last, less);
			return;
		}
		depth--;
		T* mid = first + (last - first) / 2;
		moveMedianToFirst(first, first + 1, mid, last - 1, less);
		T* cut = unguardedPartition(first + 1, last, first, less);
		introsortLoop(cut, last, depth, less);
		last = cut;
	}
}

template<class T, class Less>
void unguardedLinearInsert(T* last, Less& less)
{
	T value = *last;
	T* next = last - 1;
	while (less(value, *next)) {
		*last = *next;
		last = next;
		next--;
	}
	*last = value;
}

template<class T, class Less>
void insertionSort(T* first, T* last, Less& less)
{
	if (first == last) {
		return;
	}
	for (T* i = first + 1; i != last; i++) {
		if (less(*i, *first)) {
			T value = *i;
			std::memmove(first + 1, first, (i - first) * sizeof(T));
			*first = value;
		} else {
			unguardedLinearInsert(i, less);
		}
	}
}
} // namespace gccsort

// std::sort(first, last, less), libstdc++ 4.8's way. T must be trivially
// copyable (the insertion sort memmoves).
template<class T, class Less>
void gccSort(T* first, T* last, Less less)
{
	const std::ptrdiff_t n = last - first;
	if (n == 0) {
		return;
	}
	int log2 = 63;
	while ((static_cast<unsigned long long>(n) >> log2) == 0) {
		log2--;
	}
	gccsort::introsortLoop(first, last, 2 * static_cast<std::ptrdiff_t>(log2), less);
	if (n > 16) {
		gccsort::insertionSort(first, first + 16, less);
		for (T* i = first + 16; i != last; i++) {
			gccsort::unguardedLinearInsert(i, less);
		}
	} else {
		gccsort::insertionSort(first, last, less);
	}
}
} // namespace rsblsb
