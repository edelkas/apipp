#pragma once

// A Steam session kept alive for as long as N++ requests are made: logged
// on with a refresh token, playing N++, heartbeating on its own thread, and
// making session auth tickets on demand. Tickets work only while their
// session lives, so the keeper logs on again when the connection drops.

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "session.h"

namespace steam {

class TicketKeeper {
public:
	struct Options {
		std::string refreshToken;
		uint64_t steamId = 0;           // the account the token must be for
		uint32_t appId = 230270;        // N++
		std::string ownershipCachePath; // optional: the app ownership ticket, hex (a 0600 file)
	};

	TicketKeeper() = default;
	TicketKeeper(const TicketKeeper&) = delete;
	TicketKeeper& operator=(const TicketKeeper&) = delete;
	~TicketKeeper();

	// Logs on and starts the heartbeat thread.
	bool start(const Options& options, std::string& error);
	// A new ticket on the live session (logged on again first if it dropped).
	bool ticket(std::string& ticket, std::string& error);
	// Stops the thread and closes the connection (without logging off).
	void stop();

private:
	bool connectLocked(std::string& error); // with lock_ held
	void run();

	Options options_;
	std::mutex lock_;
	std::unique_ptr<SteamSession> session_;
	std::string ownership_;
	std::thread thread_;
	bool stopping_ = false;
};

} // namespace steam
