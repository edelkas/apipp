#include "cm.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <vector>

#include <zlib.h>

#include "protobuf.h"

namespace steam {
namespace {

const uint32_t kProtoFlag = 0x80000000u;

int64_t nowMs()
{
	return std::chrono::duration_cast<std::chrono::milliseconds>(
		std::chrono::steady_clock::now().time_since_epoch()).count();
}

uint32_t readU32(const std::string& s, size_t at)
{
	uint32_t v = 0;
	for (int i = 0; i < 4; i++) {
		v |= static_cast<uint32_t>(static_cast<unsigned char>(s[at + i])) << (8 * i);
	}
	return v;
}

void appendU32(std::string& s, uint32_t v)
{
	for (int i = 0; i < 4; i++) {
		s.push_back(static_cast<char>(v >> (8 * i)));
	}
}

bool parseHeader(const std::string& data, ProtoHeader& h)
{
	ProtoReader r(data);
	while (r.next()) {
		switch (r.field()) {
		case 1: h.steamId = r.value(); break;
		case 2: h.sessionId = r.int32(); break;
		case 10: h.jobSource = r.value(); break;
		case 11: h.jobTarget = r.value(); break;
		case 12: h.jobName = r.bytes(); break;
		case 13: h.eresult = r.int32(); break;
		case 14: h.errorMessage = r.bytes(); break;
		default: break;
		}
	}
	return r.ok();
}

// gzip (Multi's size_unzipped > 0).
bool gunzip(const std::string& in, size_t expected, std::string& out)
{
	out.assign(expected, '\0');
	z_stream z = {};
	if (inflateInit2(&z, 16 + MAX_WBITS) != Z_OK) {
		return false;
	}
	z.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(in.data()));
	z.avail_in = static_cast<uInt>(in.size());
	z.next_out = reinterpret_cast<Bytef*>(&out[0]);
	z.avail_out = static_cast<uInt>(out.size());
	const int rc = inflate(&z, Z_FINISH);
	inflateEnd(&z);
	return rc == Z_STREAM_END && z.total_out == expected;
}

// "host:port" endpoints from ISteamDirectory/GetCMListForConnect's JSON,
// in order (the list is small and flat: no general JSON parser needed).
std::vector<std::string> websocketEndpoints(const std::string& json)
{
	std::vector<std::string> out;
	size_t pos = 0;
	const std::string key = "\"endpoint\":\"";
	while ((pos = json.find(key, pos)) != std::string::npos) {
		pos += key.size();
		const size_t end = json.find('"', pos);
		if (end == std::string::npos) {
			break;
		}
		// Only entries whose type is websockets (cmtype= asks for those).
		const size_t object = json.rfind('{', pos);
		const size_t close = json.find('}', pos);
		const std::string entry = json.substr(object, close - object);
		if (entry.find("\"type\":\"websockets\"") != std::string::npos) {
			out.push_back(json.substr(pos, end - pos));
		}
		pos = end;
	}
	return out;
}

} // namespace

const char* eresultName(int eresult)
{
	switch (eresult) {
	case 1: return "OK";
	case 2: return "Fail";
	case 3: return "NoConnection";
	case 5: return "InvalidPassword";
	case 6: return "LoggedInElsewhere";
	case 7: return "InvalidProtocolVer";
	case 8: return "InvalidParam";
	case 9: return "FileNotFound";
	case 10: return "Busy";
	case 11: return "InvalidState";
	case 15: return "AccessDenied";
	case 16: return "Timeout";
	case 18: return "AccountNotFound";
	case 20: return "ServiceUnavailable";
	case 21: return "NotLoggedOn";
	case 27: return "Expired";
	case 42: return "NoMatch";
	case 48: return "TryAnotherCM";
	case 63: return "AccountLogonDenied";
	case 65: return "InvalidLoginAuthCode";
	case 84: return "RateLimitExceeded";
	case 85: return "AccountLoginDeniedNeedTwoFactor";
	case 88: return "TwoFactorCodeMismatch";
	default: return "?";
	}
}

bool CMConnection::connect(int timeoutMs, std::string& error)
{
	close();
	int status = 0;
	std::string body;
	if (!httpsGet("api.steampowered.com", "/ISteamDirectory/GetCMListForConnect/v1/?cellid=0&cmtype=websockets",
			timeoutMs, status, body, error)) {
		return false;
	}
	if (status != 200) {
		error = "the Steam directory answered HTTP " + std::to_string(status);
		return false;
	}
	const std::vector<std::string> endpoints = websocketEndpoints(body);
	if (endpoints.empty()) {
		error = "the Steam directory listed no WebSocket CM";
		return false;
	}
	std::string lastError;
	for (size_t i = 0; i < endpoints.size() && i < 4; i++) {
		const std::string& e = endpoints[i];
		const size_t colon = e.rfind(':');
		const std::string host = e.substr(0, colon);
		const int port = colon == std::string::npos ? 443 : std::atoi(e.c_str() + colon + 1);
		if (socket_.connect(host, port, "/cmsocket/", timeoutMs, lastError)) {
			endpoint_ = e;
			connectedAt_ = nowMs();
			lastSend_ = connectedAt_;
			return true;
		}
	}
	error = "no CM answered (last: " + lastError + ")";
	return false;
}

void CMConnection::close()
{
	socket_.close();
	incoming_.clear();
	backlog_.clear();
	steamId_ = 0;
	sessionId_ = 0;
	heartbeatMs_ = 0;
}

int64_t CMConnection::connectedMs() const
{
	return nowMs() - connectedAt_;
}

bool CMConnection::send(uint32_t emsg, const std::string& body, std::string& error, uint64_t jobSource,
	const std::string& jobName)
{
	ProtoWriter header;
	if (steamId_ != 0) {
		header.fixed64(1, steamId_);
	}
	if (sessionId_ != 0) {
		header.int32(2, sessionId_);
	}
	if (jobSource != kNoJob) {
		header.fixed64(10, jobSource);
	}
	if (!jobName.empty()) {
		header.bytes(12, jobName);
	}
	std::string packet;
	appendU32(packet, emsg | kProtoFlag);
	appendU32(packet, static_cast<uint32_t>(header.data().size()));
	packet += header.data();
	packet += body;
	lastSend_ = nowMs();
	return socket_.sendBinary(packet, error);
}

bool CMConnection::unpack(const std::string& raw, std::string& error)
{
	if (raw.size() < 8) {
		error = "a CM message shorter than its header";
		return false;
	}
	const uint32_t word = readU32(raw, 0);
	if (!(word & kProtoFlag)) {
		return true; // a non-protobuf message: none of those is needed here
	}
	CMMessage m;
	m.emsg = word & ~kProtoFlag;
	const uint32_t headerSize = readU32(raw, 4);
	if (headerSize > raw.size() - 8 || !parseHeader(raw.substr(8, headerSize), m.header)) {
		error = "a malformed CM message header";
		return false;
	}
	m.body = raw.substr(8 + headerSize);
	if (m.emsg != EMsgMulti) {
		incoming_.push_back(std::move(m));
		return true;
	}
	// Multi: size_unzipped (1), message_body (2): u32 size + message, repeated.
	uint64_t unzipped = 0;
	std::string payload;
	ProtoReader r(m.body);
	while (r.next()) {
		if (r.field() == 1) {
			unzipped = r.value();
		} else if (r.field() == 2) {
			payload = r.bytes();
		}
	}
	if (unzipped > 0) {
		std::string inflated;
		if (unzipped > (64u << 20) || !gunzip(payload, static_cast<size_t>(unzipped), inflated)) {
			error = "a Multi message that does not inflate";
			return false;
		}
		payload.swap(inflated);
	}
	size_t pos = 0;
	while (pos + 4 <= payload.size()) {
		const uint32_t size = readU32(payload, pos);
		pos += 4;
		if (size > payload.size() - pos) {
			error = "a truncated message inside a Multi";
			return false;
		}
		if (!unpack(payload.substr(pos, size), error)) {
			return false;
		}
		pos += size;
	}
	return true;
}

bool CMConnection::heartbeatIfDue(std::string& error)
{
	if (heartbeatMs_ > 0 && nowMs() - lastSend_ >= heartbeatMs_) {
		return send(EMsgClientHeartBeat, std::string(), error);
	}
	return true;
}

int CMConnection::readSocket(int timeoutMs, std::string& error)
{
	const int64_t deadline = nowMs() + timeoutMs;
	while (incoming_.empty()) {
		if (!heartbeatIfDue(error)) {
			return -1;
		}
		int64_t left = deadline - nowMs();
		if (left <= 0) {
			return 0;
		}
		if (heartbeatMs_ > 0) {
			left = std::min<int64_t>(left, heartbeatMs_);
		}
		std::string raw;
		const int r = socket_.receive(raw, static_cast<int>(left), error);
		if (r < 0) {
			return -1;
		}
		if (r > 0 && !unpack(raw, error)) {
			return -1;
		}
	}
	return 1;
}

int CMConnection::receive(CMMessage& message, int timeoutMs, std::string& error)
{
	if (!backlog_.empty()) {
		message = std::move(backlog_.front());
		backlog_.pop_front();
		return 1;
	}
	const int r = readSocket(timeoutMs, error);
	if (r <= 0) {
		return r;
	}
	message = std::move(incoming_.front());
	incoming_.pop_front();
	return 1;
}

bool CMConnection::call(uint32_t emsg, const std::string& body, CMMessage& reply, int timeoutMs, std::string& error,
	const std::string& jobName)
{
	const uint64_t job = nextJob_++;
	if (!send(emsg, body, error, job, jobName)) {
		return false;
	}
	const int64_t deadline = nowMs() + timeoutMs;
	for (;;) {
		const int64_t left = deadline - nowMs();
		const int r = left > 0 ? readSocket(static_cast<int>(left), error) : 0;
		if (r < 0) {
			return false;
		}
		if (r == 0) {
			error = "no answer from Steam within " + std::to_string(timeoutMs / 1000) + " s";
			return false;
		}
		CMMessage m = std::move(incoming_.front());
		incoming_.pop_front();
		if (m.header.jobTarget == job) {
			reply = std::move(m);
			return true;
		}
		backlog_.push_back(std::move(m));
	}
}

bool CMConnection::callService(const std::string& method, const std::string& body, std::string& response,
	int timeoutMs, std::string& error)
{
	CMMessage reply;
	const uint32_t emsg = steamId_ == 0 ? EMsgServiceMethodCallFromClientNonAuthed : EMsgServiceMethodCallFromClient;
	if (!call(emsg, body, reply, timeoutMs, error, method)) {
		return false;
	}
	if (reply.header.eresult != 1) {
		error = method + ": " + eresultName(reply.header.eresult) + " (" + std::to_string(reply.header.eresult) + ")";
		if (!reply.header.errorMessage.empty()) {
			error += ", " + reply.header.errorMessage;
		}
		return false;
	}
	response = reply.body;
	return true;
}

bool CMConnection::waitFor(uint32_t emsg, CMMessage& message, int timeoutMs, std::string& error)
{
	for (auto it = backlog_.begin(); it != backlog_.end(); ++it) {
		if (it->emsg == emsg) {
			message = std::move(*it);
			backlog_.erase(it);
			return true;
		}
	}
	const int64_t deadline = nowMs() + timeoutMs;
	for (;;) {
		const int64_t left = deadline - nowMs();
		const int r = left > 0 ? readSocket(static_cast<int>(left), error) : 0;
		if (r < 0) {
			return false;
		}
		if (r == 0) {
			error = "timed out waiting for EMsg " + std::to_string(emsg);
			return false;
		}
		CMMessage m = std::move(incoming_.front());
		incoming_.pop_front();
		if (m.emsg == emsg) {
			message = std::move(m);
			return true;
		}
		if (m.emsg == EMsgClientLoggedOff) {
			int eresult = 0;
			ProtoReader reader(m.body);
			while (reader.next()) {
				if (reader.field() == 1) {
					eresult = reader.int32();
				}
			}
			error = std::string("Steam logged us off: ") + eresultName(eresult) + " (" + std::to_string(eresult) + ")";
			return false;
		}
		backlog_.push_back(std::move(m));
	}
}

} // namespace steam
