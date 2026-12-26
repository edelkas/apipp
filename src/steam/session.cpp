#include "session.h"

#include <chrono>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <thread>

#include <openssl/bn.h>
#include <openssl/core_names.h>
#include <openssl/evp.h>
#include <openssl/param_build.h>
#include <openssl/rsa.h>
#include <openssl/x509.h>
#include <zlib.h>

#include "protobuf.h"

namespace steam {
namespace {

const uint32_t kProtocolVersion = 65580; // the Steam client's CM protocol version
const int kOsLinux = -203;               // EOSType k_EOSTypeLinuxUnknown
const int kTimeoutMs = 20000;
const char* const kMachineName = "apipp";

// Steam's "system" public key (DER, base64), which signs app ownership
// tickets (RSA-SHA1). Public; also in SteamKit2 and steam.py.
const char* const kSteamSystemKey =
	"MIGdMA0GCSqGSIb3DQEBAQUAA4GLADCBhwKBgQDf7BrWLBBmLBc1OhSwfFkRf53T"
	"2Ct64+AVzRkeRuh7h3SiGEYxqQMUeYKO6UWiSRKpI2hzic9pobFhRr3Bvr/WARvY"
	"gdTckPv+T1JzZsuVcNfFjrocejN1oWI0Rrtgt4Bo+hOneoo3S57G9F1fOpn5nsQ6"
	"6WOiu4gZKODnFMBCiQIBEQ==";

void appendU32(std::string& s, uint32_t v)
{
	for (int i = 0; i < 4; i++) {
		s.push_back(static_cast<char>(v >> (8 * i)));
	}
}

uint32_t readU32(const std::string& s, size_t at)
{
	uint32_t v = 0;
	for (int i = 0; i < 4; i++) {
		v |= static_cast<uint32_t>(static_cast<unsigned char>(s[at + i])) << (8 * i);
	}
	return v;
}

uint64_t readU64(const std::string& s, size_t at)
{
	return readU32(s, at) | (static_cast<uint64_t>(readU32(s, at + 4)) << 32);
}

std::string eresultText(int eresult)
{
	return std::string(eresultName(eresult)) + " (" + std::to_string(eresult) + ")";
}

// A JSON string or number member of a flat JWT payload.
std::string jsonMember(const std::string& json, const std::string& name)
{
	const std::string key = "\"" + name + "\"";
	size_t pos = json.find(key);
	if (pos == std::string::npos) {
		return std::string();
	}
	pos = json.find(':', pos + key.size());
	if (pos == std::string::npos) {
		return std::string();
	}
	pos = json.find_first_not_of(" \t", pos + 1);
	if (pos == std::string::npos) {
		return std::string();
	}
	if (json[pos] == '"') {
		const size_t end = json.find('"', pos + 1);
		return end == std::string::npos ? std::string() : json.substr(pos + 1, end - pos - 1);
	}
	const size_t end = json.find_first_of(",}", pos);
	return json.substr(pos, end - pos);
}

bool rsaEncryptPkcs1(const std::string& modulusHex, const std::string& exponentHex, const std::string& plain,
	std::string& out, std::string& error)
{
	BIGNUM* n = nullptr;
	BIGNUM* e = nullptr;
	BN_hex2bn(&n, modulusHex.c_str());
	BN_hex2bn(&e, exponentHex.c_str());
	OSSL_PARAM_BLD* builder = OSSL_PARAM_BLD_new();
	OSSL_PARAM_BLD_push_BN(builder, OSSL_PKEY_PARAM_RSA_N, n);
	OSSL_PARAM_BLD_push_BN(builder, OSSL_PKEY_PARAM_RSA_E, e);
	OSSL_PARAM* params = OSSL_PARAM_BLD_to_param(builder);
	EVP_PKEY_CTX* keyContext = EVP_PKEY_CTX_new_from_name(nullptr, "RSA", nullptr);
	EVP_PKEY* key = nullptr;
	bool ok = keyContext != nullptr && EVP_PKEY_fromdata_init(keyContext) == 1 &&
		EVP_PKEY_fromdata(keyContext, &key, EVP_PKEY_PUBLIC_KEY, params) == 1;
	EVP_PKEY_CTX* encrypt = ok ? EVP_PKEY_CTX_new(key, nullptr) : nullptr;
	size_t size = 0;
	ok = ok && encrypt != nullptr && EVP_PKEY_encrypt_init(encrypt) == 1 &&
		EVP_PKEY_CTX_set_rsa_padding(encrypt, RSA_PKCS1_PADDING) == 1 &&
		EVP_PKEY_encrypt(encrypt, nullptr, &size, reinterpret_cast<const unsigned char*>(plain.data()), plain.size()) == 1;
	if (ok) {
		out.assign(size, '\0');
		ok = EVP_PKEY_encrypt(encrypt, reinterpret_cast<unsigned char*>(&out[0]), &size,
			reinterpret_cast<const unsigned char*>(plain.data()), plain.size()) == 1;
		out.resize(size);
	}
	EVP_PKEY_CTX_free(encrypt);
	EVP_PKEY_free(key);
	EVP_PKEY_CTX_free(keyContext);
	OSSL_PARAM_free(params);
	OSSL_PARAM_BLD_free(builder);
	BN_free(n);
	BN_free(e);
	if (!ok) {
		error = "RSA encryption of the password failed";
	}
	return ok;
}

bool verifySteamSignature(const std::string& data, const std::string& signature)
{
	std::string der;
	if (!base64Decode(kSteamSystemKey, der)) {
		return false;
	}
	const unsigned char* p = reinterpret_cast<const unsigned char*>(der.data());
	EVP_PKEY* key = d2i_PUBKEY(nullptr, &p, static_cast<long>(der.size()));
	if (key == nullptr) {
		return false;
	}
	EVP_MD_CTX* md = EVP_MD_CTX_new();
	const bool ok = EVP_DigestVerifyInit(md, nullptr, EVP_sha1(), nullptr, key) == 1 &&
		EVP_DigestVerify(md, reinterpret_cast<const unsigned char*>(signature.data()), signature.size(),
			reinterpret_cast<const unsigned char*>(data.data()), data.size()) == 1;
	EVP_MD_CTX_free(md);
	EVP_PKEY_free(key);
	return ok;
}

} // namespace

bool refreshTokenInfo(const std::string& token, uint64_t& steamId, int64_t& notBefore, int64_t& expires)
{
	const size_t a = token.find('.');
	const size_t b = a == std::string::npos ? std::string::npos : token.find('.', a + 1);
	std::string payload;
	if (b == std::string::npos || !base64Decode(token.substr(a + 1, b - a - 1), payload)) {
		return false;
	}
	steamId = std::strtoull(jsonMember(payload, "sub").c_str(), nullptr, 10);
	notBefore = std::strtoll(jsonMember(payload, "nbf").c_str(), nullptr, 10);
	expires = std::strtoll(jsonMember(payload, "exp").c_str(), nullptr, 10);
	return steamId != 0 && expires != 0;
}

bool parseOwnershipTicket(const std::string& t, OwnershipTicketInfo& info, std::string& error)
{
	// u32 size (this field on, not the signature), u32 version, u64 Steam ID,
	// u32 app, u32 external IP, u32 internal IP, u32 flags, u32 created,
	// u32 expires, licenses, DLC; then Steam's 128-byte signature.
	if (t.size() < 40) {
		error = "ownership ticket too short";
		return false;
	}
	const uint32_t size = readU32(t, 0);
	if (size < 40 || size > t.size()) {
		error = "ownership ticket size field out of range";
		return false;
	}
	info.version = readU32(t, 4);
	info.steamId = readU64(t, 8);
	info.appId = readU32(t, 16);
	info.externalIp = readU32(t, 20);
	info.internalIp = readU32(t, 24);
	info.flags = readU32(t, 28);
	info.created = readU32(t, 32);
	info.expires = readU32(t, 36);
	info.signatureValid = t.size() >= size + 128 && verifySteamSignature(t.substr(0, size), t.substr(size, 128));
	return true;
}

bool SteamSession::logOnWithToken(const std::string& refreshToken, uint64_t expectedSteamId, std::string& error)
{
	uint64_t tokenSteamId = 0;
	int64_t notBefore = 0;
	int64_t expires = 0;
	if (!refreshTokenInfo(refreshToken, tokenSteamId, notBefore, expires)) {
		error = "the refresh token is not a Steam JWT";
		return false;
	}
	if (expectedSteamId != 0 && tokenSteamId != expectedSteamId) {
		error = "the refresh token is for another account";
		return false;
	}
	const int64_t now = static_cast<int64_t>(std::time(nullptr));
	if (now >= expires) {
		error = "the refresh token has expired";
		return false;
	}
	if (!cm_.connect(kTimeoutMs, error)) {
		return false;
	}
	ProtoWriter hello;
	hello.varint(1, kProtocolVersion);
	if (!cm_.send(EMsgClientHello, hello.data(), error)) {
		return false;
	}

	ProtoWriter privateIp;
	privateIp.fixed32(1, 0u ^ 0xbaadf00du); // obfuscated: XOR 0xBAADF00D (none known)
	ProtoWriter logon;
	logon.varint(1, kProtocolVersion);
	logon.varint(3, 0); // cell id
	logon.bytes(6, "english");
	logon.varint(7, static_cast<uint32_t>(kOsLinux));
	logon.boolean(8, true); // should_remember_password
	logon.message(11, privateIp);
	logon.bytes(96, kMachineName);
	logon.boolean(102, true); // supports_rate_limit_response
	logon.bytes(108, refreshToken);
	cm_.setSession(tokenSteamId, 0);
	if (!cm_.send(EMsgClientLogon, logon.data(), error)) {
		return false;
	}
	CMMessage response;
	if (!cm_.waitFor(EMsgClientLogOnResponse, response, kTimeoutMs, error)) {
		return false;
	}
	int eresult = 2;
	int heartbeat = 0;
	ProtoReader r(response.body);
	while (r.next()) {
		switch (r.field()) {
		case 1: eresult = r.int32(); break;
		case 2:
			if (heartbeat == 0) {
				heartbeat = r.int32();
			}
			break;
		case 3: heartbeat = r.int32(); break;
		case 15: { // public_ip: CMsgIPAddress v4 (fixed32 1)
			ProtoReader ip(r.bytes());
			while (ip.next()) {
				if (ip.field() == 1) {
					publicIp_ = static_cast<uint32_t>(ip.value());
				}
			}
			break;
		}
		default: break;
		}
	}
	if (eresult != 1) {
		error = "Steam refused the logon: " + eresultText(eresult);
		cm_.close();
		return false;
	}
	cm_.setSession(response.header.steamId, response.header.sessionId);
	cm_.setHeartbeat(heartbeat);
	if (expectedSteamId != 0 && response.header.steamId != expectedSteamId) {
		error = "Steam logged on another account than expected";
		cm_.close();
		return false;
	}
	// Steam sends game connect tokens right after the logon.
	std::string ignored;
	collectGcTokens(5000, ignored);
	return true;
}

void SteamSession::takeGcTokens(const CMMessage& message)
{
	ProtoReader r(message.body);
	while (r.next()) {
		if (r.field() == 2 && r.bytes().size() == 20) {
			gcTokens_.push_back(r.bytes());
		}
	}
}

bool SteamSession::collectGcTokens(int timeoutMs, std::string& error)
{
	CMMessage m;
	if (!cm_.waitFor(EMsgClientGameConnectTokens, m, timeoutMs, error)) {
		return false;
	}
	takeGcTokens(m);
	return true;
}

bool SteamSession::passwordLogin(const std::string& accountName, const std::string& password,
	const std::string& guardData, const GuardCodeFunction& askCode, PasswordLoginResult& result, std::string& error)
{
	if (!cm_.connect(kTimeoutMs, error)) {
		return false;
	}
	ProtoWriter hello;
	hello.varint(1, kProtocolVersion);
	if (!cm_.send(EMsgClientHello, hello.data(), error)) {
		return false;
	}

	// 1. The RSA key to encrypt the password with.
	ProtoWriter keyRequest;
	keyRequest.bytes(1, accountName);
	std::string answer;
	if (!cm_.callService("Authentication.GetPasswordRSAPublicKey#1", keyRequest.data(), answer, kTimeoutMs, error)) {
		cm_.close();
		return false;
	}
	std::string modulus, exponent;
	uint64_t timestamp = 0;
	for (ProtoReader r(answer); r.next();) {
		if (r.field() == 1) {
			modulus = r.bytes();
		} else if (r.field() == 2) {
			exponent = r.bytes();
		} else if (r.field() == 3) {
			timestamp = r.value();
		}
	}
	std::string encrypted;
	if (modulus.empty() || exponent.empty() || !rsaEncryptPkcs1(modulus, exponent, password, encrypted, error)) {
		if (error.empty()) {
			error = "Steam sent no RSA key";
		}
		cm_.close();
		return false;
	}

	// 2. A login session with the credentials.
	ProtoWriter device;
	device.bytes(1, kMachineName);
	device.varint(2, 1); // k_EAuthTokenPlatformType_SteamClient
	device.int32(3, kOsLinux);
	ProtoWriter begin;
	begin.bytes(1, kMachineName);
	begin.bytes(2, accountName);
	begin.bytes(3, base64Encode(encrypted));
	begin.varint(4, timestamp);
	begin.boolean(5, true); // remember_login
	begin.varint(6, 1);     // platform: the Steam client (a token the CMs accept)
	begin.varint(7, 1);     // k_ESessionPersistence_Persistent
	begin.bytes(8, "Client");
	begin.message(9, device);
	if (!guardData.empty()) {
		begin.bytes(10, guardData);
	}
	if (!cm_.callService("Authentication.BeginAuthSessionViaCredentials#1", begin.data(), answer, kTimeoutMs, error)) {
		cm_.close();
		return false;
	}
	uint64_t clientId = 0;
	uint64_t steamId = 0;
	std::string requestId;
	float interval = 5.0f;
	std::vector<std::pair<int, std::string>> confirmations;
	for (ProtoReader r(answer); r.next();) {
		switch (r.field()) {
		case 1: clientId = r.value(); break;
		case 2: requestId = r.bytes(); break;
		case 3: {
			const uint32_t bits = static_cast<uint32_t>(r.value());
			std::memcpy(&interval, &bits, 4);
			break;
		}
		case 4: {
			int type = 0;
			std::string message;
			for (ProtoReader c(r.bytes()); c.next();) {
				if (c.field() == 1) {
					type = c.int32();
				} else if (c.field() == 2) {
					message = c.bytes();
				}
			}
			confirmations.emplace_back(type, message);
			break;
		}
		case 5: steamId = r.value(); break;
		default: break;
		}
	}

	// 3. Steam Guard, if Steam wants it: a code (e-mail 2, authenticator 3),
	// or a confirmation elsewhere (4, 5), which polling waits for.
	bool needsNothing = false;
	int codeType = 0;
	std::string hint;
	for (const auto& c : confirmations) {
		if (c.first == 1) {
			needsNothing = true;
		} else if ((c.first == 2 || c.first == 3) && codeType == 0) {
			codeType = c.first;
			hint = c.second;
		}
	}
	if (!needsNothing && codeType != 0) {
		const std::string code = askCode ? askCode(codeType, hint) : std::string();
		if (code.empty()) {
			error = codeType == 2 ? "Steam Guard sent a code by e-mail; none was given"
				: "Steam Guard wants the authenticator's code; none was given";
			cm_.close();
			return false;
		}
		ProtoWriter update;
		update.varint(1, clientId);
		update.fixed64(2, steamId);
		update.bytes(3, code);
		update.varint(4, static_cast<uint32_t>(codeType));
		if (!cm_.callService("Authentication.UpdateAuthSessionWithSteamGuardCode#1", update.data(), answer, kTimeoutMs,
				error)) {
			cm_.close();
			return false;
		}
	}

	// 4. Poll until the session yields its tokens (two minutes at most, for
	// a confirmation on the phone).
	const int waitMs = static_cast<int>((interval > 0.0f && interval < 30.0f ? interval : 5.0f) * 1000);
	for (int elapsed = 0; elapsed < 120000; elapsed += waitMs) {
		ProtoWriter poll;
		poll.varint(1, clientId);
		poll.bytes(2, requestId);
		if (!cm_.callService("Authentication.PollAuthSessionStatus#1", poll.data(), answer, kTimeoutMs, error)) {
			cm_.close();
			return false;
		}
		for (ProtoReader r(answer); r.next();) {
			switch (r.field()) {
			case 1: clientId = r.value() != 0 ? r.value() : clientId; break;
			case 3: result.refreshToken = r.bytes(); break;
			case 6: result.accountName = r.bytes(); break;
			case 7: result.guardData = r.bytes(); break;
			default: break;
			}
		}
		if (!result.refreshToken.empty()) {
			result.steamId = steamId;
			cm_.close();
			return true;
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(waitMs));
	}
	error = "Steam did not finish the login (no confirmation within two minutes)";
	cm_.close();
	return false;
}

bool SteamSession::setGamePlayed(uint32_t appId, std::string& error)
{
	ProtoWriter played;
	if (appId != 0) {
		ProtoWriter game;
		game.fixed64(2, appId); // game_id: a plain app's is its app id
		played.message(1, game);
	}
	played.varint(2, static_cast<uint32_t>(kOsLinux));
	return cm_.send(EMsgClientGamesPlayed, played.data(), error);
}

bool SteamSession::ownershipTicket(uint32_t appId, std::string& ticket, std::string& error)
{
	ProtoWriter request;
	request.varint(1, appId);
	CMMessage reply;
	if (!cm_.call(EMsgClientGetAppOwnershipTicket, request.data(), reply, kTimeoutMs, error)) {
		return false;
	}
	int eresult = 2;
	for (ProtoReader r(reply.body); r.next();) {
		if (r.field() == 1) {
			eresult = r.int32();
		} else if (r.field() == 3) {
			ticket = r.bytes();
		}
	}
	if (eresult != 1 || ticket.empty()) {
		error = "no ownership ticket for app " + std::to_string(appId) + ": " + eresultText(eresult);
		return false;
	}
	return true;
}

bool SteamSession::authSessionTicket(uint32_t appId, const std::string& ownership, std::string& ticket,
	std::string& error)
{
	if (gcTokens_.empty()) {
		std::string ignored;
		collectGcTokens(5000, ignored);
	}
	if (gcTokens_.empty()) {
		error = "Steam sent no game connect tokens";
		return false;
	}
	const std::string token = gcTokens_.front();
	gcTokens_.erase(gcTokens_.begin());

	// The GC token and the session header: this part is what Steam is told
	// about (ClientAuthList) and what its CRC is taken of.
	std::string session;
	appendU32(session, static_cast<uint32_t>(token.size()));
	session += token;
	appendU32(session, 24);
	appendU32(session, 1);
	appendU32(session, 2);
	appendU32(session, publicIp_);
	appendU32(session, 0); // private IP
	appendU32(session, static_cast<uint32_t>(cm_.connectedMs()));
	appendU32(session, ++authListSequence_); // connection / ticket count
	const uint32_t crc = static_cast<uint32_t>(
		crc32(0, reinterpret_cast<const Bytef*>(session.data()), static_cast<uInt>(session.size())));

	ProtoWriter entry;
	entry.fixed64(4, appId); // gameid
	entry.varint(6, crc);
	entry.bytes(7, session);
	ProtoWriter list;
	list.varint(1, static_cast<uint32_t>(gcTokens_.size())); // tokens_left
	list.message(4, entry);
	list.varint(5, appId);
	list.varint(6, authListSequence_); // message_sequence
	CMMessage ack;
	if (!cm_.call(EMsgClientAuthList, list.data(), ack, kTimeoutMs, error)) {
		return false;
	}
	bool acknowledged = false;
	for (ProtoReader r(ack.body); r.next();) {
		if (r.field() != 1) {
			continue;
		}
		if (r.wireType() == 0 && static_cast<uint32_t>(r.value()) == crc) {
			acknowledged = true;
		} else if (r.wireType() == 2) { // packed
			std::string packed = r.bytes();
			size_t pos = 0;
			while (pos < packed.size()) {
				uint64_t v = 0;
				for (int shift = 0; pos < packed.size(); shift += 7) {
					const unsigned char b = static_cast<unsigned char>(packed[pos++]);
					v |= static_cast<uint64_t>(b & 0x7f) << shift;
					if (!(b & 0x80)) {
						break;
					}
				}
				acknowledged = acknowledged || static_cast<uint32_t>(v) == crc;
			}
		}
	}
	if (!acknowledged) {
		error = "Steam did not acknowledge the ticket";
		return false;
	}
	ticket = session;
	appendU32(ticket, static_cast<uint32_t>(ownership.size()));
	ticket += ownership;
	return true;
}

bool SteamSession::pump(int timeoutMs, std::string& error)
{
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
	for (;;) {
		const int64_t left = std::chrono::duration_cast<std::chrono::milliseconds>(
			deadline - std::chrono::steady_clock::now()).count();
		if (left <= 0) {
			return true;
		}
		CMMessage m;
		const int r = cm_.receive(m, static_cast<int>(left), error);
		if (r < 0) {
			return false;
		}
		if (r == 0) {
			return true;
		}
		if (m.emsg == EMsgClientGameConnectTokens) {
			takeGcTokens(m);
		} else if (m.emsg == EMsgClientLoggedOff) {
			int eresult = 0;
			for (ProtoReader p(m.body); p.next();) {
				if (p.field() == 1) {
					eresult = p.int32();
				}
			}
			error = std::string("Steam logged us off: ") + eresultName(eresult);
			return false;
		}
		// Anything else (auth list acks, notifications) is not needed here.
	}
}

void SteamSession::disconnect()
{
	cm_.close();
}

} // namespace steam
