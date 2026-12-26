// rsblsb's log functions (libnpp.so 0x04b2f610..0x04b2fa6f): printf to
// stdout, one line each, and the crash handler's stack trace. The headless
// runner and the test harnesses replace them with their own (stderr,
// captured logs).
#include "Log.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>

#if defined(__GLIBC__)
#include <cxxabi.h>
#include <execinfo.h>
#endif

namespace rsblsb {

void __RSBLSB_LOG_NORMAL(const char* format, ...)
{
	va_list args;
	va_start(args, format);
	std::vprintf(format, args);
	va_end(args);
	std::putchar('\n');
}

void __RSBLSB_LOG_WARNING(const char* format, ...)
{
	std::printf("WARNING: ");
	va_list args;
	va_start(args, format);
	std::vprintf(format, args);
	va_end(args);
	std::putchar('\n');
}

void __RSBLSB_LOG_ERROR(const char* format, ...)
{
	std::printf("ERROR: ");
	va_list args;
	va_start(args, format);
	std::vprintf(format, args);
	va_end(args);
	std::putchar('\n');
}

// Each frame from backtrace_symbols ("module(symbol+offset) [address]")
// is split at its last '(', last '+' and the ')' after them, and the
// symbol demangled. The first four frames are skipped. RECON: which four
// (presumably this function, the signal handler and the trampoline). Kept
// as the binary has them: __cxa_demangle gets a 1 KB stack buffer (it may
// try to realloc it), and every format but the "+ offset" one ends in
// '\n' (the log adds another). 0x04b2f8a0
void printStackTrace()
{
	__RSBLSB_LOG_ERROR("Stack Trace:");
#if defined(__GLIBC__)
	void* frames[64];
	const int count = backtrace(frames, 64);
	if (count == 0) {
		__RSBLSB_LOG_ERROR("<<Corrupted stack>>");
		return;
	}
	char** symbols = backtrace_symbols(frames, count);
	char demangled[1024];
	size_t demangledSize = sizeof(demangled);
	for (int k = 4; k < count; k++) {
		char* line = symbols[k];
		char* open = nullptr;
		char* plus = nullptr;
		char* close = nullptr;
		for (char* c = line; *c != '\0'; c++) {
			if (*c == '(') {
				open = c;
			} else if (*c == '+') {
				plus = c;
			} else if (*c == ')' && (plus != nullptr || open != nullptr)) {
				close = c;
			}
		}
		if (open == nullptr || close == nullptr || close <= open) {
			__RSBLSB_LOG_ERROR("  %-40s\n", line);
			continue;
		}
		*open = '\0';
		*close = '\0';
		const char* offset = nullptr;
		if (plus != nullptr) {
			*plus = '\0';
			offset = plus + 1;
		}
		int status = 0;
		char* name = abi::__cxa_demangle(open + 1, demangled, &demangledSize, &status);
		const char* symbol = status == 0 ? name : open + 1;
		if (offset == nullptr) {
			__RSBLSB_LOG_ERROR("  %-30s ( %-40s    %-6s) %s\n", line, symbol, "", close + 1);
		} else {
			__RSBLSB_LOG_ERROR("  %-30s ( %-40s  + %-6s) %s", line, symbol, offset, close + 1);
		}
	}
	std::free(symbols);
#endif
}

} // namespace rsblsb
