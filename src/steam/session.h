#pragma once

// A logged-on Steam session, as much of one as N++'s server needs: logon
// with a refresh token (or with an account name and password, which yields
// a new refresh token first), the app ownership ticket, and session auth
// tickets built and registered as the Steam client's
// ISteamUser::GetAuthSessionTicket does. docs/steam.md.

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "cm.h"

namespace steam {

// Steam Guard: asked for a code of this kind (2 e-mail, 3 authenticator);
// returns the code, or "" to give up. The hint is Steam's (the e-mail
// domain, for instance).
typedef std::function<std::string(int guardType, const std::string& hint)> GuardCodeFunction;

struct PasswordLoginResult {
	std::string refreshToken; // keep secret: it logs on as the account for months
	std::string guardData;    // Steam Guard's machine token, when Steam gives one (reuse it to skip the code)
	std::string accountName;
	uint64_t steamId = 0;
};

// The parts of an ownership ticket (CMsgClientGetAppOwnershipTicketResponse)
// worth knowing; Steam signs it (RSA-SHA1, 128 bytes at the end).
struct OwnershipTicketInfo {
	uint32_t version = 0;
	uint64_t steamId = 0;
	uint32_t appId = 0;
	uint32_t externalIp = 0;
	uint32_t internalIp = 0;
	uint32_t flags = 0;
	uint32_t created = 0; // Unix time
	uint32_t expires = 0;
	bool signatureValid = false; // checked against Steam's system key
};
bool parseOwnershipTicket(const std::string& ticket, OwnershipTicketInfo& info, std::string& error);

class SteamSession {
public:
	// Connects and logs on with a refresh token. expectedSteamId, if not 0,
	// must be the account the token is for (checked before connecting, from
	// the token itself, and after logon).
	bool logOnWithToken(const std::string& refreshToken, uint64_t expectedSteamId, std::string& error);
	// Gets a refresh token with the account's name and password (Steam Guard
	// through askCode when Steam wants a code). Does not log on.
	bool passwordLogin(const std::string& accountName, const std::string& password, const std::string& guardData,
		const GuardCodeFunction& askCode, PasswordLoginResult& result, std::string& error);

	// The app ownership ticket (valid about 21 days; it can be reused).
	bool ownershipTicket(uint32_t appId, std::string& ticket, std::string& error);
	// A session auth ticket for the app (GC token, session header, ownership
	// ticket), registered with Steam (ClientAuthList) so a game server's
	// AuthenticateUserTicket / BeginAuthSession accepts it.
	bool authSessionTicket(uint32_t appId, const std::string& ownership, std::string& ticket, std::string& error);

	// Tells Steam which game the session plays (empty: none).
	bool setGamePlayed(uint32_t appId, std::string& error);

	// Reads the connection for timeoutMs, sending heartbeats when due and
	// taking new game connect tokens; false when it fails or Steam logs the
	// session off. A session's tickets work only while it lives: the N++
	// server refused one about 30 s after its session closed (measured
	// 2026-12-26, docs/protocol.md), so keep calling this (TicketKeeper).
	bool pump(int timeoutMs, std::string& error);

	// Drops the connection without logging off. Its tickets stop working
	// soon after (see pump).
	void disconnect();
	bool connected() const { return cm_.isOpen(); }

	uint64_t steamId() const { return cm_.steamId(); }
	uint32_t publicIp() const { return publicIp_; }
	size_t gcTokenCount() const { return gcTokens_.size(); }
	const std::string& endpoint() const { return cm_.endpoint(); }

private:
	bool collectGcTokens(int timeoutMs, std::string& error);
	void takeGcTokens(const CMMessage& message);

	CMConnection cm_;
	uint32_t publicIp_ = 0;
	std::vector<std::string> gcTokens_; // 20 bytes each: token, Steam ID, time
	uint32_t authListSequence_ = 0;
};

// The Steam ID a refresh token is for (its JWT "sub"), and its expiry;
// false if the token is not a JWT.
bool refreshTokenInfo(const std::string& token, uint64_t& steamId, int64_t& notBefore, int64_t& expires);

} // namespace steam
