#include "keeper.h"

#include <cctype>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <fcntl.h>
#include <sys/stat.h>
#include <fstream>
#include <sstream>
#include <unistd.h>

#include "transport.h"

namespace steam {

namespace {

const int kPumpSliceMs = 500;     // the thread holds the session this long at a time
const int kReconnectDelayMs = 15000;

bool readHexFile(const std::string& path, std::string& bytes)
{
	std::ifstream in(path);
	if (!in) {
		return false;
	}
	std::stringstream text;
	text << in.rdbuf();
	std::string hex;
	for (char c : text.str()) {
		if (std::isxdigit(static_cast<unsigned char>(c))) {
			hex += c;
		}
	}
	if (hex.empty() || hex.size() % 2 != 0) {
		return false;
	}
	bytes.clear();
	for (size_t i = 0; i < hex.size(); i += 2) {
		bytes += static_cast<char>(std::stoi(hex.substr(i, 2), nullptr, 16));
	}
	return true;
}

void writePrivateHexFile(const std::string& path, const std::string& bytes)
{
	const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
	if (fd < 0) {
		return;
	}
	::fchmod(fd, 0600);
	const std::string text = hexUpper(bytes) + "\n";
	const ssize_t written = ::write(fd, text.data(), text.size());
	(void)written;
	::close(fd);
}

// An ownership ticket still good for an hour, for this account and app.
bool usableOwnership(const std::string& ticket, uint64_t steamId, uint32_t appId)
{
	OwnershipTicketInfo info;
	std::string error;
	return parseOwnershipTicket(ticket, info, error) && info.signatureValid && info.steamId == steamId &&
		info.appId == appId && info.expires > std::time(nullptr) + 3600;
}

} // namespace

TicketKeeper::~TicketKeeper()
{
	stop();
}

bool TicketKeeper::start(const Options& options, std::string& error)
{
	stop();
	options_ = options;
	stopping_ = false;
	{
		std::lock_guard<std::mutex> guard(lock_);
		if (!options_.ownershipCachePath.empty()) {
			std::string cached;
			if (readHexFile(options_.ownershipCachePath, cached) &&
				usableOwnership(cached, options_.steamId, options_.appId)) {
				ownership_ = cached;
			}
		}
		if (!connectLocked(error)) {
			return false;
		}
	}
	thread_ = std::thread(&TicketKeeper::run, this);
	return true;
}

bool TicketKeeper::connectLocked(std::string& error)
{
	session_.reset(new SteamSession());
	if (!session_->logOnWithToken(options_.refreshToken, options_.steamId, error)) {
		session_.reset();
		return false;
	}
	if (!usableOwnership(ownership_, options_.steamId, options_.appId)) {
		std::string fresh;
		if (!session_->ownershipTicket(options_.appId, fresh, error)) {
			session_->disconnect();
			session_.reset();
			return false;
		}
		ownership_ = fresh;
		if (!options_.ownershipCachePath.empty()) {
			writePrivateHexFile(options_.ownershipCachePath, ownership_);
		}
	}
	// Playing N++, as the game's Steam client would be.
	if (!session_->setGamePlayed(options_.appId, error)) {
		session_->disconnect();
		session_.reset();
		return false;
	}
	return true;
}

bool TicketKeeper::ticket(std::string& ticket, std::string& error)
{
	std::lock_guard<std::mutex> guard(lock_);
	if (stopping_) {
		error = "the keeper is stopped";
		return false;
	}
	if ((session_ == nullptr || !session_->connected()) && !connectLocked(error)) {
		return false;
	}
	if (session_->authSessionTicket(options_.appId, ownership_, ticket, error)) {
		return true;
	}
	// Once more on a new session (the connection may have died unnoticed).
	std::string retryError;
	if (connectLocked(retryError) && session_->authSessionTicket(options_.appId, ownership_, ticket, retryError)) {
		return true;
	}
	error += "; again: " + retryError;
	return false;
}

void TicketKeeper::run()
{
	auto lastFailure = std::chrono::steady_clock::time_point();
	for (;;) {
		{
			std::lock_guard<std::mutex> guard(lock_);
			if (stopping_) {
				return;
			}
			std::string error;
			if (session_ != nullptr && !session_->pump(kPumpSliceMs, error)) {
				std::fprintf(stderr, "steam: the session dropped (%s)\n", error.c_str());
				session_->disconnect();
				session_.reset();
			}
			if (session_ == nullptr &&
				std::chrono::steady_clock::now() - lastFailure > std::chrono::milliseconds(kReconnectDelayMs)) {
				if (!connectLocked(error)) {
					std::fprintf(stderr, "steam: logging on again failed (%s)\n", error.c_str());
					lastFailure = std::chrono::steady_clock::now();
				}
			}
		}
		// Let ticket() in between slices.
		std::this_thread::sleep_for(std::chrono::milliseconds(20));
	}
}

void TicketKeeper::stop()
{
	{
		std::lock_guard<std::mutex> guard(lock_);
		stopping_ = true;
	}
	if (thread_.joinable()) {
		thread_.join();
	}
	std::lock_guard<std::mutex> guard(lock_);
	if (session_ != nullptr) {
		std::string error;
		session_->setGamePlayed(0, error);
		session_->disconnect();
		session_.reset();
	}
}

} // namespace steam
