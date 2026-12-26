#pragma once

#include "../NppVersion.h"

#include <cstddef>
#include <map>
#include <tuple>
#include <utility>

namespace rsblsb {

namespace detail {
// Bytes that bring a std::map up to libstdc++'s 0x30 on 64-bit targets
// (MSVC's x64 map is 0x10), so the members after a Dictionary keep
// libnpp.so's offsets. None on 32-bit targets: the Windows x86 build keeps
// MSVC's map, like npp.dll.
template <std::size_t N>
struct DictionaryPad {
	unsigned char layoutPad[N];
};
template <>
struct DictionaryPad<0> {};
constexpr std::size_t kDictionaryPad = NPP_LP64_LAYOUT_TARGET ? 0x30 - sizeof(std::map<int, int>) : 0;
} // namespace detail

// rsblsb's map: a std::map underneath (libstdc++'s red-black tree in the
// binary). RECON: only the operations reconstructed code uses.
template <typename K, typename V>
class Dictionary : private detail::DictionaryPad<detail::kDictionaryPad> {
public:
	// Adds `key` with `value` unless present; the stored value either way.
	V* insert(const K& key, const V& value)
	{
		map.insert(std::pair<K, V>(key, value));
		return &map.find(key)->second;
	}
	// The value at `key`, added (default-constructed) if missing. As in the
	// binary: insert the pair (key, V()), then find the key again, so the
	// result is &end->second if the key's ordering is broken. The value is
	// built in place here (List has no copy).
	V* insert(const K& key)
	{
		map.emplace(std::piecewise_construct, std::forward_as_tuple(key), std::forward_as_tuple());
		return &map.find(key)->second;
	}
	// The value at `key`, added if missing: the binary inlines the tree
	// search and calls insert(key) only on a miss.
	V& operator[](const K& key)
	{
		V* found = find(key);
		return found != nullptr ? *found : *insert(key);
	}
	V* find(const K& key)
	{
		auto found = map.find(key);
		return found == map.end() ? nullptr : &found->second;
	}
	const V* find(const K& key) const
	{
		auto found = map.find(key);
		return found == map.end() ? nullptr : &found->second;
	}
	void clear() { map.clear(); }
	int size() const { return static_cast<int>(map.size()); }

	std::map<K, V> map;
};

} // namespace rsblsb
