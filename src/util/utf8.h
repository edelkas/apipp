#pragma once

#include <string>

namespace util {

// `bytes` as valid UTF-8: NULs dropped, each invalid sequence replaced by
// U+FFFD. With `cutAtEnd` (text cut at a byte count, as a level list's
// 16-byte author names are), an incomplete sequence at the very end is
// dropped instead.
std::string cleanUtf8(const std::string& bytes, bool cutAtEnd = false);

// Whether `text` starts with `prefix`.
inline bool startsWith(const std::string& text, const std::string& prefix)
{
	return text.size() >= prefix.size() && text.compare(0, prefix.size(), prefix) == 0;
}

} // namespace util
