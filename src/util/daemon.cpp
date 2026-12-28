#include "daemon.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#ifdef _WIN32
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace util {

namespace {

// The foreground process's end: what the background one reported.
int finish(const std::string& report)
{
	if (report.compare(0, 3, "ok ") == 0) {
		std::string pid = report.substr(3);
		while (!pid.empty() && (pid.back() == '\n' || pid.back() == '\r')) {
			pid.pop_back();
		}
		std::printf("apipp runs in the background (process %s).\n", pid.c_str());
		return 0;
	}
	if (report.compare(0, 6, "error ") == 0) {
		std::fprintf(stderr, "apipp: the background process did not start: %s", report.substr(6).c_str());
		return 1;
	}
	std::fprintf(stderr, "apipp: the background process ended before it reported (the log may say why)\n");
	return 1;
}

std::string reportLine(bool ok, const std::string& message)
{
	return ok ? "ok " + std::to_string(currentPid()) + "\n" : "error " + message + "\n";
}

} // namespace

#ifdef _WIN32

namespace {

const wchar_t* const kReportVariable = L"APIPP_DAEMON_REPORT";
HANDLE reportHandle = nullptr;
bool background = false;
bool checked = false;

// The background copy finds its pipe's handle in the environment (and takes
// the variable out, so the programs it runs do not see it).
void check()
{
	if (checked) {
		return;
	}
	checked = true;
	wchar_t value[32];
	const DWORD n = GetEnvironmentVariableW(kReportVariable, value, 32);
	if (n > 0 && n < 32) {
		reportHandle = reinterpret_cast<HANDLE>(static_cast<uintptr_t>(_wcstoui64(value, nullptr, 10)));
		SetHandleInformation(reportHandle, HANDLE_FLAG_INHERIT, 0); // not to ngine
		SetEnvironmentVariableW(kReportVariable, nullptr);
		background = true;
	}
}

std::wstring wide(const std::string& s)
{
	if (s.empty()) {
		return std::wstring();
	}
	const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
	std::wstring w(static_cast<size_t>(n), L'\0');
	MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &w[0], n);
	return w;
}

// As util::runProgram quotes (CommandLineToArgvW's rules).
void appendQuoted(std::wstring& line, const std::wstring& arg)
{
	if (!arg.empty() && arg.find_first_of(L" \t\n\v\"") == std::wstring::npos) {
		line += arg;
		return;
	}
	line += L'"';
	for (size_t i = 0;; i++) {
		size_t backslashes = 0;
		while (i < arg.size() && arg[i] == L'\\') {
			i++;
			backslashes++;
		}
		if (i == arg.size()) {
			line.append(backslashes * 2, L'\\');
			break;
		}
		line.append(arg[i] == L'"' ? backslashes * 2 + 1 : backslashes, L'\\');
		line += arg[i];
	}
	line += L'"';
}

} // namespace

int daemonize(int argc, char** argv, std::string& error)
{
	check();
	if (background) {
		return -1;
	}
	SECURITY_ATTRIBUTES inherit = {sizeof(inherit), nullptr, TRUE};
	HANDLE readEnd = nullptr, writeEnd = nullptr;
	if (!CreatePipe(&readEnd, &writeEnd, &inherit, 0)) {
		error = "cannot make a pipe (error " + std::to_string(GetLastError()) + ")";
		return 1;
	}
	SetHandleInformation(readEnd, HANDLE_FLAG_INHERIT, 0);
	HANDLE nul = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit,
		OPEN_EXISTING, 0, nullptr);

	std::wstring exe(32768, L'\0');
	exe.resize(GetModuleFileNameW(nullptr, &exe[0], static_cast<DWORD>(exe.size())));
	std::wstring line;
	appendQuoted(line, exe);
	for (int i = 1; i < argc; i++) {
		if (std::strcmp(argv[i], "--daemon") != 0) {
			line += L' ';
			appendQuoted(line, wide(argv[i]));
		}
	}
	SetEnvironmentVariableW(kReportVariable, std::to_wstring(reinterpret_cast<uintptr_t>(writeEnd)).c_str());
	// Only the pipe and NUL are inherited: a copy of our standard output
	// would keep whoever reads it (a pipe, a service manager) waiting for
	// its end as long as the background process lives.
	HANDLE inherited[2] = {writeEnd, nul};
	SIZE_T attributesSize = 0;
	InitializeProcThreadAttributeList(nullptr, 1, 0, &attributesSize);
	std::string attributes(attributesSize, '\0');
	auto list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(&attributes[0]);
	const bool listed = InitializeProcThreadAttributeList(list, 1, 0, &attributesSize) &&
		UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited,
			sizeof(HANDLE) * (nul != INVALID_HANDLE_VALUE ? 2 : 1), nullptr, nullptr);
	STARTUPINFOEXW startup = {};
	startup.StartupInfo.cb = sizeof(startup);
	startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
	startup.StartupInfo.hStdInput = nul;
	startup.StartupInfo.hStdOutput = nul;
	startup.StartupInfo.hStdError = nul;
	startup.lpAttributeList = listed ? list : nullptr;
	PROCESS_INFORMATION process = {};
	// Out of the terminal's job if it allows (closing the terminal would end
	// the job's processes).
	DWORD flags = DETACHED_PROCESS | CREATE_NEW_PROCESS_GROUP | CREATE_BREAKAWAY_FROM_JOB |
		(listed ? EXTENDED_STARTUPINFO_PRESENT : 0);
	BOOL started = CreateProcessW(exe.c_str(), &line[0], nullptr, nullptr, TRUE, flags, nullptr, nullptr,
		&startup.StartupInfo, &process);
	if (!started && GetLastError() == ERROR_ACCESS_DENIED) {
		flags &= ~static_cast<DWORD>(CREATE_BREAKAWAY_FROM_JOB);
		started = CreateProcessW(exe.c_str(), &line[0], nullptr, nullptr, TRUE, flags, nullptr, nullptr,
			&startup.StartupInfo, &process);
	}
	const DWORD startError = GetLastError();
	if (listed) {
		DeleteProcThreadAttributeList(list);
	}
	SetEnvironmentVariableW(kReportVariable, nullptr);
	CloseHandle(writeEnd);
	if (nul != INVALID_HANDLE_VALUE) {
		CloseHandle(nul);
	}
	if (!started) {
		CloseHandle(readEnd);
		error = "cannot start the background process (error " + std::to_string(startError) + ")";
		return 1;
	}
	CloseHandle(process.hThread);
	CloseHandle(process.hProcess);
	// Until the background process reports and closes its end (or ends).
	std::string report;
	char buffer[512];
	DWORD n = 0;
	while (ReadFile(readEnd, buffer, sizeof(buffer), &n, nullptr) && n > 0) {
		report.append(buffer, n);
	}
	CloseHandle(readEnd);
	return finish(report);
}

bool isDaemon()
{
	check();
	return background;
}

void reportStart(bool ok, const std::string& message)
{
	check();
	if (reportHandle == nullptr) {
		return;
	}
	const std::string line = reportLine(ok, message);
	DWORD written = 0;
	WriteFile(reportHandle, line.data(), static_cast<DWORD>(line.size()), &written, nullptr);
	CloseHandle(reportHandle);
	reportHandle = nullptr;
}

long currentPid() { return static_cast<long>(GetCurrentProcessId()); }

#else

namespace {

int reportFd = -1;
bool background = false;

} // namespace

int daemonize(int argc, char** argv, std::string& error)
{
	(void)argc;
	(void)argv;
	if (background) {
		return -1;
	}
	int fds[2];
	if (pipe(fds) != 0) {
		error = std::string("cannot make a pipe: ") + std::strerror(errno);
		return 1;
	}
	std::fflush(stdout);
	std::fflush(stderr);
	const pid_t child = fork();
	if (child < 0) {
		error = std::string("cannot fork: ") + std::strerror(errno);
		close(fds[0]);
		close(fds[1]);
		return 1;
	}
	if (child == 0) {
		// Out of the terminal's session, then forked again so that the
		// process cannot get a terminal back.
		close(fds[0]);
		setsid();
		const pid_t second = fork();
		if (second != 0) {
			_exit(second < 0 ? 1 : 0);
		}
		std::signal(SIGPIPE, SIG_IGN); // a report the foreground no longer reads
		fcntl(fds[1], F_SETFD, FD_CLOEXEC); // not to ngine
		const int null = open("/dev/null", O_RDWR);
		if (null >= 0) {
			dup2(null, 0);
			dup2(null, 1);
			dup2(null, 2);
			if (null > 2) {
				close(null);
			}
		}
		reportFd = fds[1];
		background = true;
		return -1;
	}
	close(fds[1]);
	std::string report;
	char buffer[512];
	for (;;) {
		const ssize_t n = read(fds[0], buffer, sizeof(buffer));
		if (n > 0) {
			report.append(buffer, static_cast<size_t>(n));
		} else if (n == 0 || errno != EINTR) {
			break;
		}
	}
	close(fds[0]);
	waitpid(child, nullptr, 0);
	return finish(report);
}

bool isDaemon() { return background; }

void reportStart(bool ok, const std::string& message)
{
	if (reportFd < 0) {
		return;
	}
	const std::string line = reportLine(ok, message);
	const ssize_t written = write(reportFd, line.data(), line.size());
	(void)written;
	close(reportFd);
	reportFd = -1;
}

long currentPid() { return static_cast<long>(getpid()); }

#endif

} // namespace util
