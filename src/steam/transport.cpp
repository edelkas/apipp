#include "transport.h"

#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <chrono>
#include <cstring>
#include <mutex>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <wincrypt.h>
#else
#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/sha.h>
#include <openssl/ssl.h>
#include <openssl/x509v3.h>

namespace steam {
namespace {

// The few socket calls that differ between Winsock and POSIX.
#ifdef _WIN32
typedef SOCKET Socket;
const Socket kNoSocket = INVALID_SOCKET;

void startSockets()
{
	static std::once_flag once;
	std::call_once(once, [] {
		WSADATA data;
		WSAStartup(MAKEWORD(2, 2), &data);
	});
}

void closeSocket(Socket s) { ::closesocket(s); }

// Winsock takes the timeouts in milliseconds (0: none).
void setTimeout(Socket s, int option, int timeoutMs)
{
	const DWORD ms = static_cast<DWORD>(timeoutMs);
	setsockopt(s, SOL_SOCKET, option, reinterpret_cast<const char*>(&ms), sizeof(ms));
}

std::string socketError() { return "socket error " + std::to_string(WSAGetLastError()); }

// OpenSSL does not read Windows' certificate store: the trusted roots are
// copied from it into the context's store.
bool loadSystemCertificates(SSL_CTX* ctx)
{
	HCERTSTORE store = CertOpenSystemStoreW(0, L"ROOT");
	if (store == nullptr) {
		return false;
	}
	X509_STORE* x509 = SSL_CTX_get_cert_store(ctx);
	int added = 0;
	for (PCCERT_CONTEXT c = nullptr; (c = CertEnumCertificatesInStore(store, c)) != nullptr;) {
		const unsigned char* der = c->pbCertEncoded;
		X509* cert = d2i_X509(nullptr, &der, static_cast<long>(c->cbCertEncoded));
		if (cert != nullptr) {
			if (X509_STORE_add_cert(x509, cert) == 1) {
				added++;
			}
			X509_free(cert);
		}
	}
	CertCloseStore(store, 0);
	ERR_clear_error(); // duplicates are refused with an error; harmless
	return added > 0;
}
#else
typedef int Socket;
const Socket kNoSocket = -1;

void startSockets() {}
void closeSocket(Socket s) { ::close(s); }

void setTimeout(Socket s, int option, int timeoutMs)
{
	timeval tv = {timeoutMs / 1000, (timeoutMs % 1000) * 1000};
	setsockopt(s, SOL_SOCKET, option, &tv, sizeof(tv));
}

std::string socketError() { return std::strerror(errno); }

bool loadSystemCertificates(SSL_CTX* ctx) { return SSL_CTX_set_default_verify_paths(ctx) == 1; }
#endif

std::string sslError(const char* what)
{
	std::string text = what;
	unsigned long code;
	while ((code = ERR_get_error()) != 0) {
		char buffer[256];
		ERR_error_string_n(code, buffer, sizeof(buffer));
		text += std::string(": ") + buffer;
	}
	return text;
}

int64_t nowMs()
{
	return std::chrono::duration_cast<std::chrono::milliseconds>(
		std::chrono::steady_clock::now().time_since_epoch()).count();
}

// Waits until fd is readable (or writable), at most timeoutMs. 1 ready,
// 0 timeout, -1 error.
int waitFd(Socket fd, bool forWrite, int timeoutMs)
{
#ifdef _WIN32
	WSAPOLLFD p = {fd, static_cast<SHORT>(forWrite ? POLLOUT : POLLIN), 0};
	const int r = WSAPoll(&p, 1, timeoutMs);
	return r < 0 ? -1 : r;
#else
	pollfd p = {fd, static_cast<short>(forWrite ? POLLOUT : POLLIN), 0};
	for (;;) {
		const int r = ::poll(&p, 1, timeoutMs);
		if (r < 0 && errno == EINTR) {
			continue;
		}
		return r < 0 ? -1 : r;
	}
#endif
}

} // namespace

bool TlsStream::connect(const std::string& host, int port, int timeoutMs, std::string& error)
{
	close();
	startSockets();
	addrinfo hints = {};
	hints.ai_family = AF_UNSPEC;
	hints.ai_socktype = SOCK_STREAM;
	addrinfo* found = nullptr;
	const std::string service = std::to_string(port);
	const int rc = getaddrinfo(host.c_str(), service.c_str(), &hints, &found);
	if (rc != 0) {
		error = "cannot resolve " + host + ": " + gai_strerror(rc);
		return false;
	}
	Socket connected = kNoSocket;
	for (addrinfo* a = found; a != nullptr && connected == kNoSocket; a = a->ai_next) {
		const Socket fd = ::socket(a->ai_family, a->ai_socktype, a->ai_protocol);
		if (fd == kNoSocket) {
			continue;
		}
		setTimeout(fd, SO_SNDTIMEO, timeoutMs);
		if (::connect(fd, a->ai_addr, static_cast<int>(a->ai_addrlen)) == 0) {
			connected = fd;
		} else {
			closeSocket(fd);
		}
	}
	freeaddrinfo(found);
	fd_ = static_cast<intptr_t>(connected);
	if (connected == kNoSocket) {
		fd_ = -1;
		error = "cannot connect to " + host + ":" + service;
		return false;
	}

	ctx_ = SSL_CTX_new(TLS_client_method());
	if (ctx_ == nullptr) {
		error = sslError("SSL_CTX_new");
		close();
		return false;
	}
	SSL_CTX_set_min_proto_version(ctx_, TLS1_2_VERSION);
	SSL_CTX_set_verify(ctx_, SSL_VERIFY_PEER, nullptr);
	if (!loadSystemCertificates(ctx_)) {
		error = sslError("no system certificates");
		close();
		return false;
	}
	ssl_ = SSL_new(ctx_);
	// (A Winsock SOCKET fits OpenSSL's int, as OpenSSL itself assumes.)
	SSL_set_fd(ssl_, static_cast<int>(fd_));
	SSL_set_tlsext_host_name(ssl_, host.c_str());
	SSL_set1_host(ssl_, host.c_str()); // the certificate must name the host
	// The handshake runs blocking, bounded by the socket's timeouts.
	setTimeout(static_cast<Socket>(fd_), SO_RCVTIMEO, timeoutMs);
	if (SSL_connect(ssl_) != 1) {
		error = sslError(("TLS handshake with " + host + " failed").c_str());
		const long verify = SSL_get_verify_result(ssl_);
		if (verify != X509_V_OK) {
			error += std::string(" (certificate: ") + X509_verify_cert_error_string(verify) + ")";
		}
		close();
		return false;
	}
	setTimeout(static_cast<Socket>(fd_), SO_RCVTIMEO, 0);
	return true;
}

bool TlsStream::writeAll(const void* data, size_t size, std::string& error)
{
	const char* p = static_cast<const char*>(data);
	while (size > 0) {
		const int n = SSL_write(ssl_, p, static_cast<int>(size));
		if (n <= 0) {
			error = sslError("TLS write failed");
			return false;
		}
		p += n;
		size -= static_cast<size_t>(n);
	}
	return true;
}

int TlsStream::read(void* buffer, size_t size, int timeoutMs, std::string& error)
{
	if (ssl_ == nullptr) {
		error = "not connected";
		return -1;
	}
	if (SSL_pending(ssl_) == 0) {
		const int ready = waitFd(static_cast<Socket>(fd_), false, timeoutMs);
		if (ready < 0) {
			error = "poll: " + socketError();
			return -1;
		}
		if (ready == 0) {
			return 0;
		}
	}
	const int n = SSL_read(ssl_, buffer, static_cast<int>(size));
	if (n > 0) {
		return n;
	}
	const int code = SSL_get_error(ssl_, n);
	if (code == SSL_ERROR_WANT_READ || code == SSL_ERROR_WANT_WRITE) {
		return 0; // a TLS record not complete yet (or a session ticket)
	}
	error = code == SSL_ERROR_ZERO_RETURN ? "connection closed" : sslError("TLS read failed");
	return -1;
}

void TlsStream::close()
{
	if (ssl_ != nullptr) {
		SSL_shutdown(ssl_);
		SSL_free(ssl_);
		ssl_ = nullptr;
	}
	if (ctx_ != nullptr) {
		SSL_CTX_free(ctx_);
		ctx_ = nullptr;
	}
	if (fd_ != -1) {
		closeSocket(static_cast<Socket>(fd_));
		fd_ = -1;
	}
}

// --- HTTPS GET -------------------------------------------------------------

namespace {

bool decodeChunked(const std::string& in, std::string& out)
{
	out.clear();
	size_t pos = 0;
	for (;;) {
		const size_t eol = in.find("\r\n", pos);
		if (eol == std::string::npos) {
			return false;
		}
		const unsigned long size = std::strtoul(in.substr(pos, eol - pos).c_str(), nullptr, 16);
		pos = eol + 2;
		if (size == 0) {
			return true;
		}
		if (in.size() - pos < size) {
			return false;
		}
		out += in.substr(pos, size);
		pos += size + 2; // the chunk's CRLF
	}
}

std::string lower(std::string s)
{
	for (char& c : s) {
		c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	}
	return s;
}

} // namespace

bool httpsGet(const std::string& host, const std::string& path, int timeoutMs, int& status, std::string& body,
	std::string& error)
{
	return httpsRequest(host, "GET", path, std::string(), std::string(), timeoutMs, status, body, error);
}

std::string MultipartForm::contentType() const
{
	return "multipart/form-data; boundary=" + boundary_;
}

void MultipartForm::text(const std::string& name, const std::string& value)
{
	body_ += "--" + boundary_ + "\r\nContent-Disposition: form-data; name=\"" + name + "\"\r\n\r\n" + value + "\r\n";
}

void MultipartForm::file(const std::string& name, const std::string& bytes)
{
	body_ += "--" + boundary_ + "\r\nContent-Disposition: form-data; name=\"" + name + "\"; filename=\"" + name +
		"\"\r\nContent-Type: application/octet-stream\r\n\r\n" + bytes + "\r\n";
}

std::string MultipartForm::finish() const
{
	return body_ + "--" + boundary_ + "--\r\n";
}

bool httpsRequest(const std::string& host, const std::string& method, const std::string& path,
	const std::string& contentType, const std::string& requestBody, int timeoutMs, int& status, std::string& body,
	std::string& error)
{
	TlsStream tls;
	if (!tls.connect(host, 443, timeoutMs, error)) {
		return false;
	}
	std::string request = method + " " + path + " HTTP/1.1\r\nHost: " + host +
		"\r\nUser-Agent: apipp\r\nAccept: */*\r\nConnection: close\r\n";
	if (method != "GET") {
		if (!contentType.empty()) {
			request += "Content-Type: " + contentType + "\r\n";
		}
		request += "Content-Length: " + std::to_string(requestBody.size()) + "\r\nCache-Control: no-cache\r\n";
	}
	request += "\r\n";
	request += requestBody;
	if (!tls.writeAll(request.data(), request.size(), error)) {
		return false;
	}
	std::string response;
	char buffer[16384];
	const int64_t deadline = nowMs() + timeoutMs;
	for (;;) {
		const int left = static_cast<int>(deadline - nowMs());
		if (left <= 0) {
			error = "timed out reading from " + host;
			return false;
		}
		std::string readError;
		const int n = tls.read(buffer, sizeof(buffer), left, readError);
		if (n < 0) {
			break; // closed: the response is complete (Connection: close)
		}
		response.append(buffer, static_cast<size_t>(n));
	}
	const size_t headerEnd = response.find("\r\n\r\n");
	if (headerEnd == std::string::npos || response.compare(0, 5, "HTTP/") != 0) {
		error = "malformed HTTP response from " + host;
		return false;
	}
	status = std::atoi(response.c_str() + response.find(' ') + 1);
	const std::string headers = lower(response.substr(0, headerEnd));
	body = response.substr(headerEnd + 4);
	if (headers.find("transfer-encoding: chunked") != std::string::npos) {
		std::string decoded;
		if (!decodeChunked(body, decoded)) {
			error = "malformed chunked body from " + host;
			return false;
		}
		body = decoded;
	}
	return true;
}

// --- WebSocket -------------------------------------------------------------

namespace {
const char* const kWebSocketGuid = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";

std::string sha1(const std::string& data)
{
	unsigned char digest[SHA_DIGEST_LENGTH];
	SHA1(reinterpret_cast<const unsigned char*>(data.data()), data.size(), digest);
	return std::string(reinterpret_cast<char*>(digest), sizeof(digest));
}
} // namespace

bool WebSocket::connect(const std::string& host, int port, const std::string& path, int timeoutMs, std::string& error)
{
	pending_.clear();
	fragments_.clear();
	if (!tls_.connect(host, port, timeoutMs, error)) {
		return false;
	}
	unsigned char nonce[16];
	RAND_bytes(nonce, sizeof(nonce));
	const std::string key = base64Encode(std::string(reinterpret_cast<char*>(nonce), sizeof(nonce)));
	const std::string request = "GET " + path + " HTTP/1.1\r\nHost: " + host + ":" + std::to_string(port) +
		"\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: " + key +
		"\r\nSec-WebSocket-Version: 13\r\nUser-Agent: apipp\r\n\r\n";
	if (!tls_.writeAll(request.data(), request.size(), error)) {
		return false;
	}
	const int64_t deadline = nowMs() + timeoutMs;
	size_t headerEnd;
	while ((headerEnd = pending_.find("\r\n\r\n")) == std::string::npos) {
		char buffer[4096];
		const int left = static_cast<int>(deadline - nowMs());
		const int n = left > 0 ? tls_.read(buffer, sizeof(buffer), left, error) : 0;
		if (n <= 0) {
			if (n == 0) {
				error = "timed out waiting for the WebSocket handshake";
			}
			tls_.close();
			return false;
		}
		pending_.append(buffer, static_cast<size_t>(n));
	}
	const std::string headers = lower(pending_.substr(0, headerEnd));
	pending_.erase(0, headerEnd + 4);
	if (headers.compare(0, 12, "http/1.1 101") != 0) {
		error = "WebSocket upgrade refused: " + headers.substr(0, headers.find('\r'));
		tls_.close();
		return false;
	}
	const std::string accept = lower(base64Encode(sha1(key + kWebSocketGuid)));
	if (headers.find("sec-websocket-accept: " + accept) == std::string::npos) {
		error = "WebSocket upgrade: wrong Sec-WebSocket-Accept";
		tls_.close();
		return false;
	}
	return true;
}

bool WebSocket::sendFrame(unsigned opcode, const std::string& payload, std::string& error)
{
	std::string frame;
	frame.push_back(static_cast<char>(0x80 | opcode)); // FIN
	const uint64_t size = payload.size();
	if (size < 126) {
		frame.push_back(static_cast<char>(0x80 | size)); // masked, as every client frame must be
	} else if (size < 65536) {
		frame.push_back(static_cast<char>(0x80 | 126));
		frame.push_back(static_cast<char>(size >> 8));
		frame.push_back(static_cast<char>(size));
	} else {
		frame.push_back(static_cast<char>(0x80 | 127));
		for (int i = 7; i >= 0; i--) {
			frame.push_back(static_cast<char>(size >> (8 * i)));
		}
	}
	unsigned char mask[4];
	RAND_bytes(mask, sizeof(mask));
	frame.append(reinterpret_cast<char*>(mask), 4);
	const size_t start = frame.size();
	frame += payload;
	for (size_t i = 0; i < payload.size(); i++) {
		frame[start + i] = static_cast<char>(frame[start + i] ^ mask[i & 3]);
	}
	return tls_.writeAll(frame.data(), frame.size(), error);
}

bool WebSocket::sendBinary(const std::string& payload, std::string& error)
{
	return sendFrame(2, payload, error);
}

int WebSocket::fill(size_t size, int timeoutMs, std::string& error)
{
	const int64_t deadline = nowMs() + timeoutMs;
	while (pending_.size() < size) {
		const int left = static_cast<int>(deadline - nowMs());
		if (left <= 0) {
			return 0;
		}
		char buffer[16384];
		const int n = tls_.read(buffer, sizeof(buffer), left, error);
		if (n < 0) {
			return -1;
		}
		pending_.append(buffer, static_cast<size_t>(n));
	}
	return 1;
}

int WebSocket::receive(std::string& message, int timeoutMs, std::string& error)
{
	const int64_t deadline = nowMs() + timeoutMs;
	for (;;) {
		const int left = static_cast<int>(deadline - nowMs());
		// The frame header: 2 bytes, then 2 or 8 of length, then (from a
		// server, never) a mask.
		int r = fill(2, left > 0 ? left : 0, error);
		if (r <= 0) {
			return r;
		}
		const unsigned char b0 = static_cast<unsigned char>(pending_[0]);
		const unsigned char b1 = static_cast<unsigned char>(pending_[1]);
		size_t headerSize = 2;
		uint64_t size = b1 & 0x7f;
		if (size == 126) {
			headerSize = 4;
		} else if (size == 127) {
			headerSize = 10;
		}
		const bool masked = (b1 & 0x80) != 0;
		if (masked) {
			headerSize += 4;
		}
		r = fill(headerSize, left > 0 ? left : 0, error);
		if (r <= 0) {
			return r;
		}
		if (headerSize >= 4 && (b1 & 0x7f) >= 126) {
			size = 0;
			const size_t lengthBytes = (b1 & 0x7f) == 126 ? 2 : 8;
			for (size_t i = 0; i < lengthBytes; i++) {
				size = (size << 8) | static_cast<unsigned char>(pending_[2 + i]);
			}
		}
		if (size > (64u << 20)) {
			error = "WebSocket frame too large";
			return -1;
		}
		r = fill(headerSize + static_cast<size_t>(size), left > 0 ? left : 0, error);
		if (r <= 0) {
			return r;
		}
		std::string payload = pending_.substr(headerSize, static_cast<size_t>(size));
		if (masked) {
			const std::string mask = pending_.substr(headerSize - 4, 4);
			for (size_t i = 0; i < payload.size(); i++) {
				payload[i] = static_cast<char>(payload[i] ^ mask[i & 3]);
			}
		}
		pending_.erase(0, headerSize + static_cast<size_t>(size));
		const unsigned opcode = b0 & 0x0f;
		const bool fin = (b0 & 0x80) != 0;
		switch (opcode) {
		case 0x0: // continuation
		case 0x1: // text
		case 0x2: // binary
			fragments_ += payload;
			if (fin) {
				message.swap(fragments_);
				fragments_.clear();
				return 1;
			}
			break;
		case 0x8: // close
			error = "the server closed the WebSocket";
			sendFrame(0x8, payload.substr(0, 2), error);
			tls_.close();
			return -1;
		case 0x9: // ping
			if (!sendFrame(0xa, payload, error)) {
				return -1;
			}
			break;
		default: // pong, reserved
			break;
		}
	}
}

void WebSocket::close()
{
	if (tls_.isOpen()) {
		std::string ignored;
		sendFrame(0x8, std::string("\x03\xe8", 2), ignored); // 1000, normal closure
		tls_.close();
	}
	pending_.clear();
	fragments_.clear();
}

// --- encodings ---------------------------------------------------------------

std::string base64Encode(const std::string& data)
{
	std::string out(4 * ((data.size() + 2) / 3), '\0');
	const int n = EVP_EncodeBlock(reinterpret_cast<unsigned char*>(&out[0]),
		reinterpret_cast<const unsigned char*>(data.data()), static_cast<int>(data.size()));
	out.resize(static_cast<size_t>(n));
	return out;
}

bool base64Decode(const std::string& text, std::string& out)
{
	std::string clean;
	for (char c : text) {
		if (c == '-') {
			clean.push_back('+'); // base64url
		} else if (c == '_') {
			clean.push_back('/');
		} else if (c != '\n' && c != '\r' && c != ' ') {
			clean.push_back(c);
		}
	}
	while (clean.size() % 4 != 0) {
		clean.push_back('=');
	}
	out.assign(3 * clean.size() / 4, '\0');
	const int n = EVP_DecodeBlock(reinterpret_cast<unsigned char*>(&out[0]),
		reinterpret_cast<const unsigned char*>(clean.data()), static_cast<int>(clean.size()));
	if (n < 0) {
		return false;
	}
	size_t padding = 0;
	for (size_t i = clean.size(); i > 0 && clean[i - 1] == '='; i--) {
		padding++;
	}
	out.resize(static_cast<size_t>(n) - padding);
	return true;
}

std::string hexUpper(const std::string& data)
{
	static const char digits[] = "0123456789ABCDEF";
	std::string out;
	out.reserve(data.size() * 2);
	for (unsigned char c : data) {
		out.push_back(digits[c >> 4]);
		out.push_back(digits[c & 15]);
	}
	return out;
}

} // namespace steam
