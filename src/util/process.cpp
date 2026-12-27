#include "process.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

namespace util {

#ifdef _WIN32

namespace {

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

// One argument as CommandLineToArgvW and the C runtime split them again:
// quoted when it holds spaces or quotes, backslashes doubled before a quote.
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
		if (arg[i] == L'"') {
			line.append(backslashes * 2 + 1, L'\\');
		} else {
			line.append(backslashes, L'\\');
		}
		line += arg[i];
	}
	line += L'"';
}

} // namespace

int runProgram(const std::vector<std::string>& args, const std::string& outputFile, std::string& error)
{
	if (args.empty()) {
		error = "no program";
		return -1;
	}
	std::wstring line;
	for (size_t i = 0; i < args.size(); i++) {
		if (i != 0) {
			line += L' ';
		}
		appendQuoted(line, wide(args[i]));
	}
	SECURITY_ATTRIBUTES inherit = {sizeof(inherit), nullptr, TRUE};
	HANDLE out = INVALID_HANDLE_VALUE;
	STARTUPINFOW startup = {};
	startup.cb = sizeof(startup);
	if (!outputFile.empty()) {
		out = CreateFileW(wide(outputFile).c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inherit, CREATE_ALWAYS,
			FILE_ATTRIBUTE_NORMAL, nullptr);
		if (out == INVALID_HANDLE_VALUE) {
			error = "cannot write " + outputFile;
			return -1;
		}
		startup.dwFlags = STARTF_USESTDHANDLES;
		startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
		startup.hStdOutput = out;
		startup.hStdError = out;
	}
	PROCESS_INFORMATION process = {};
	const BOOL started = CreateProcessW(nullptr, &line[0], nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr,
		&startup, &process);
	if (out != INVALID_HANDLE_VALUE) {
		CloseHandle(out);
	}
	if (!started) {
		error = "cannot run " + args[0] + " (error " + std::to_string(GetLastError()) + ")";
		return -1;
	}
	WaitForSingleObject(process.hProcess, INFINITE);
	DWORD status = 0;
	GetExitCodeProcess(process.hProcess, &status);
	CloseHandle(process.hThread);
	CloseHandle(process.hProcess);
	return static_cast<int>(status);
}

#else

int runProgram(const std::vector<std::string>& args, const std::string& outputFile, std::string& error)
{
	if (args.empty()) {
		error = "no program";
		return -1;
	}
	std::vector<char*> argv;
	for (const std::string& a : args) {
		argv.push_back(const_cast<char*>(a.c_str()));
	}
	argv.push_back(nullptr);
	posix_spawn_file_actions_t actions;
	posix_spawn_file_actions_init(&actions);
	if (!outputFile.empty()) {
		posix_spawn_file_actions_addopen(&actions, 1, outputFile.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
		posix_spawn_file_actions_adddup2(&actions, 1, 2);
	}
	pid_t pid = 0;
	const int rc = posix_spawnp(&pid, argv[0], &actions, nullptr, argv.data(), environ);
	posix_spawn_file_actions_destroy(&actions);
	if (rc != 0) {
		error = "cannot run " + args[0] + ": " + std::strerror(rc);
		return -1;
	}
	int status = 0;
	while (waitpid(pid, &status, 0) < 0) {
		if (errno != EINTR) {
			error = "waiting for " + args[0] + ": " + std::strerror(errno);
			return -1;
		}
	}
	if (!WIFEXITED(status)) {
		error = args[0] + " did not exit normally";
		return -1;
	}
	return WEXITSTATUS(status);
}

#endif

} // namespace util
