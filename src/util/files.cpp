#include "files.h"

#include <cstdio>
#include <fstream>
#include <sstream>

#ifdef _WIN32
#include <io.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace util {

bool readFile(const std::string& path, std::string& out)
{
	std::ifstream in(path, std::ios::binary);
	if (!in) {
		return false;
	}
	std::ostringstream s;
	s << in.rdbuf();
	out = s.str();
	return true;
}

bool writePrivateFile(const std::string& path, const std::string& data)
{
#ifdef _WIN32
	FILE* f = std::fopen(path.c_str(), "wb");
	if (f == nullptr) {
		return false;
	}
	const bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
	return std::fclose(f) == 0 && ok;
#else
	const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
	if (fd < 0) {
		return false;
	}
	::fchmod(fd, 0600); // an existing file keeps its mode through open
	size_t done = 0;
	while (done < data.size()) {
		const ssize_t n = ::write(fd, data.data() + done, data.size() - done);
		if (n <= 0) {
			::close(fd);
			return false;
		}
		done += static_cast<size_t>(n);
	}
	return ::close(fd) == 0;
#endif
}

bool isTerminal(int fd)
{
#ifdef _WIN32
	return _isatty(fd) != 0;
#else
	return ::isatty(fd) != 0;
#endif
}

} // namespace util
