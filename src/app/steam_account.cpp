#include "steam_account.h"

#include <cstdio>
#include <iostream>

#include "app/log.h"
#include "gameside/traffic.h"
#include "steam/session.h"
#include "util/files.h"

namespace app {

namespace {

const uint32_t kNppAppId = 230270;

std::string trim(std::string s)
{
	while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) {
		s.pop_back();
	}
	size_t start = 0;
	while (start < s.size() && s[start] == ' ') {
		start++;
	}
	return s.substr(start);
}

} // namespace

bool SteamAccount::passwordLogin(const Config::Steam& config, std::string& token, std::string& error)
{
	if (config.username.empty() || config.password.empty()) {
		error = "no Steam account to log in with: set [steam] username and password (or username_env and "
			"password_env), or a refresh token";
		return false;
	}
	std::string guard;
	if (!config.guardFile.empty() && util::readFile(config.guardFile, guard)) {
		guard = trim(guard);
	}
	auto ask = [](int type, const std::string& hint) {
		if (!util::isTerminal(0)) {
			return std::string(); // nobody to ask
		}
		std::fprintf(stderr, "Steam Guard: enter the %s%s%s: ", type == 2 ? "code Steam e-mailed" : "authenticator code",
			hint.empty() ? "" : " for ", hint.c_str());
		std::string code;
		std::getline(std::cin, code);
		return trim(code);
	};
	steam::SteamSession session;
	steam::PasswordLoginResult result;
	APIPP_LOG_INFO("steam: logging in with the account's password");
	if (!session.passwordLogin(config.username, config.password, guard, ask, result, error)) {
		error = "Steam login failed: " + error;
		return false;
	}
	if (config.steamId != 0 && result.steamId != config.steamId) {
		error = "the Steam account name belongs to another Steam ID than [steam] steam_id";
		return false;
	}
	token = result.refreshToken;
	if (!config.tokenFile.empty()) {
		if (util::writePrivateFile(config.tokenFile, token + "\n")) {
			APIPP_LOG_INFO("steam: the new refresh token is kept in %s", config.tokenFile.c_str());
		} else {
			APIPP_LOG_WARNING("steam: cannot write the refresh token to %s", config.tokenFile.c_str());
		}
	}
	if (!result.guardData.empty() && !config.guardFile.empty()) {
		util::writePrivateFile(config.guardFile, result.guardData + "\n");
	}
	return true;
}

bool SteamAccount::start(const Config::Steam& config, std::string& error)
{
	stop();
	// The token: given, else kept from an earlier login, else a new one.
	std::string token = config.refreshToken;
	bool fromFile = false;
	if (token.empty() && !config.tokenFile.empty() && util::readFile(config.tokenFile, token)) {
		token = trim(token);
		fromFile = !token.empty();
	}
	bool fresh = false;
	if (token.empty()) {
		if (!passwordLogin(config, token, error)) {
			return false;
		}
		fresh = true;
	}
	for (;;) {
		uint64_t id = 0;
		int64_t notBefore = 0, expires = 0;
		if (!steam::refreshTokenInfo(token, id, notBefore, expires)) {
			error = "the Steam refresh token is not one";
		} else if (config.steamId != 0 && id != config.steamId) {
			error = "the Steam refresh token is for another account than [steam] steam_id";
		} else {
			steam::TicketKeeper::Options options;
			options.refreshToken = token;
			options.steamId = id;
			options.appId = kNppAppId;
			options.ownershipCachePath = config.ownershipFile;
			auto keeper = std::make_shared<steam::TicketKeeper>();
			if (keeper->start(options, error)) {
				keeper_ = keeper;
				steamId_ = id;
				APIPP_LOG_INFO("steam: logged on as %llu", static_cast<unsigned long long>(id));
				return true;
			}
			error = "Steam logon failed: " + error;
		}
		// A kept token may have expired or been revoked: log in again once.
		if (!fromFile || fresh) {
			return false;
		}
		APIPP_LOG_WARNING("steam: the kept refresh token did not work (%s); logging in again", error.c_str());
		if (!passwordLogin(config, token, error)) {
			return false;
		}
		fresh = true;
	}
}

void SteamAccount::stop()
{
	if (keeper_ != nullptr) {
		keeper_->stop(); // N++ no longer played; the connection closed
		keeper_.reset();
		APIPP_LOG_INFO("steam: logged off");
	}
}

gameside::TicketSource SteamAccount::ticketSource()
{
	std::shared_ptr<steam::TicketKeeper> keeper = keeper_;
	return [keeper](std::string& ticket) {
		std::string error;
		if (keeper == nullptr || !keeper->ticket(ticket, error)) {
			APIPP_LOG_ERROR("steam: no ticket: %s", error.c_str());
			return false;
		}
		APIPP_LOG_DEBUG("steam: made a new ticket");
		return true;
	};
}

void startGameside(const Config& config, SteamAccount& account)
{
	gameside::setSteamAccount(account.steamId(), account.ticketSource());
	gameside::Settings settings;
	settings.serverName = config.server.url;
	settings.endpoint = config.server.endpoint;
	settings.timeoutSeconds = config.server.timeout;
	settings.paths = config.server.paths;
	gameside::setTrafficWindow(config.network.rateWindow);
	// Every request in the debug log: the path and query without the server
	// and the ticket (steam_auth), then what came of it.
	gameside::setRequestObserver([](const gameside::RequestRecord& r) {
		if (r.curlCode != 0) {
			APIPP_LOG_DEBUG("server: %s: no answer (curl error %d), %llu B out, %.0f ms", r.query.c_str(), r.curlCode,
				static_cast<unsigned long long>(r.bytesOut), r.seconds * 1000);
		} else {
			APIPP_LOG_DEBUG("server: %s: HTTP %ld, %llu B in, %llu B out, %.0f ms", r.query.c_str(), r.httpCode,
				static_cast<unsigned long long>(r.bytesIn), static_cast<unsigned long long>(r.bytesOut), r.seconds * 1000);
		}
	});
	gameside::init(settings);
}

void stopGameside() { gameside::shutdown(); }

} // namespace app
