#pragma once

// The Steam account the server requests are made as ([steam] in the
// config): a refresh token (given, or kept in token_file from an earlier
// password login), else a password login for a new one; then a session
// kept alive (steam::TicketKeeper) that makes the N++ tickets.

#include <cstdint>
#include <memory>
#include <string>

#include "app/config.h"
#include "gameside/gameside.h"
#include "steam/keeper.h"

namespace app {

class SteamAccount {
public:
	~SteamAccount() { stop(); }

	// Logs on. The account must be [steam] steam_id when that is set.
	bool start(const Config::Steam& config, std::string& error);
	void stop();

	uint64_t steamId() const { return steamId_; }
	// Tickets for gameside::setSteamAccount.
	gameside::TicketSource ticketSource();

private:
	bool passwordLogin(const Config::Steam& config, std::string& token, std::string& error);

	std::shared_ptr<steam::TicketKeeper> keeper_;
	uint64_t steamId_ = 0;
};

// Sets up the game's request code for the official server (or the one in
// [server]) with the account's tickets.
void startGameside(const Config& config, SteamAccount& account);
void stopGameside();

} // namespace app
