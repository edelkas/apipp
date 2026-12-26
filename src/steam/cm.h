#pragma once

// A connection to one of Steam's connection managers (CMs) over WebSocket.
// Every message on it is an EMsg (high bit set: protobuf), a protobuf
// header (CMsgProtoBufHeader) and a protobuf body. Multi messages
// (several, maybe gzipped) are unpacked here, and heartbeats are sent
// while waiting. docs/steam.md describes the messages used.

#include <cstdint>
#include <deque>
#include <string>

#include "transport.h"

namespace steam {

// EMsg numbers (SteamDatabase/Protobufs, enums_clientserver.proto).
enum EMsg : uint32_t {
	EMsgMulti = 1,
	EMsgServiceMethodResponse = 147,
	EMsgServiceMethodCallFromClient = 151,
	EMsgClientHeartBeat = 703,
	EMsgClientLogOff = 706,
	EMsgClientGamesPlayed = 742,
	EMsgClientLogOnResponse = 751,
	EMsgClientLoggedOff = 757,
	EMsgClientGameConnectTokens = 779,
	EMsgClientGetAppOwnershipTicket = 857,
	EMsgClientGetAppOwnershipTicketResponse = 858,
	EMsgClientTicketAuthComplete = 5429,
	EMsgClientAuthList = 5432,
	EMsgClientLogon = 5514,
	EMsgClientAuthListAck = 5575,
	EMsgServiceMethodCallFromClientNonAuthed = 9804,
	EMsgClientHello = 9805,
};

// EResult values this client names in its messages.
const char* eresultName(int eresult);

const uint64_t kNoJob = ~0ull;

struct ProtoHeader {
	uint64_t steamId = 0;
	int32_t sessionId = 0;
	uint64_t jobSource = kNoJob;
	uint64_t jobTarget = kNoJob;
	std::string jobName; // target_job_name, for service methods
	int32_t eresult = 2; // the protobuf default (Fail)
	std::string errorMessage;
};

struct CMMessage {
	uint32_t emsg = 0;
	ProtoHeader header;
	std::string body;
};

class CMConnection {
public:
	// Asks Steam's directory for WebSocket CMs and connects to the first that
	// answers.
	bool connect(int timeoutMs, std::string& error);
	void close();
	bool isOpen() const { return socket_.isOpen(); }
	const std::string& endpoint() const { return endpoint_; }
	int64_t connectedMs() const; // milliseconds since connect

	// After logon: every message carries the session's Steam ID and id.
	void setSession(uint64_t steamId, int32_t sessionId)
	{
		steamId_ = steamId;
		sessionId_ = sessionId;
	}
	void setHeartbeat(int seconds) { heartbeatMs_ = seconds > 0 ? seconds * 1000 : 0; }
	uint64_t steamId() const { return steamId_; }

	bool send(uint32_t emsg, const std::string& body, std::string& error, uint64_t jobSource = kNoJob,
		const std::string& jobName = std::string());
	// The next message (from the backlog first). 1, 0 on timeout, -1 on a
	// closed or failed connection.
	int receive(CMMessage& message, int timeoutMs, std::string& error);
	// Sends a message with a new job id and waits for the reply to it
	// (jobid_target), keeping other messages in the backlog.
	bool call(uint32_t emsg, const std::string& body, CMMessage& reply, int timeoutMs, std::string& error,
		const std::string& jobName = std::string());
	// A unified service method ("Authentication.BeginAuthSessionViaCredentials#1"):
	// before logon through ServiceMethodCallFromClientNonAuthed, after it
	// ServiceMethodCallFromClient. False with the EResult in error unless OK.
	bool callService(const std::string& method, const std::string& body, std::string& response, int timeoutMs,
		std::string& error);
	// Waits for a message of one type (others go to the backlog).
	bool waitFor(uint32_t emsg, CMMessage& message, int timeoutMs, std::string& error);

private:
	int readSocket(int timeoutMs, std::string& error); // unpacks into incoming_
	bool unpack(const std::string& raw, std::string& error);
	bool heartbeatIfDue(std::string& error);

	WebSocket socket_;
	std::string endpoint_;
	int64_t connectedAt_ = 0;
	uint64_t steamId_ = 0;
	int32_t sessionId_ = 0;
	uint64_t nextJob_ = 1;
	int heartbeatMs_ = 0;
	int64_t lastSend_ = 0;
	std::deque<CMMessage> incoming_; // unpacked, not yet returned
	std::deque<CMMessage> backlog_;  // returned to nobody yet (call / waitFor skipped them)
};

} // namespace steam
