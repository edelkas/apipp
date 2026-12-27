#pragma once

// What the Steam client needs from the network: a TLS connection (OpenSSL,
// certificates checked against the system's store and the host name), a
// one-shot HTTPS GET over it, and a WebSocket client (RFC 6455) for Steam's
// connection managers, which speak binary frames at wss://HOST:PORT/cmsocket/.

#include <cstdint>
#include <string>

typedef struct ssl_ctx_st SSL_CTX;
typedef struct ssl_st SSL;

namespace steam {

class TlsStream {
public:
	TlsStream() = default;
	TlsStream(const TlsStream&) = delete;
	TlsStream& operator=(const TlsStream&) = delete;
	~TlsStream() { close(); }

	bool connect(const std::string& host, int port, int timeoutMs, std::string& error);
	bool writeAll(const void* data, size_t size, std::string& error);
	// Bytes read (> 0), 0 when nothing came within timeoutMs, -1 when the
	// connection closed or failed (error says which).
	int read(void* buffer, size_t size, int timeoutMs, std::string& error);
	void close();
	bool isOpen() const { return ssl_ != nullptr; }

private:
	intptr_t fd_ = -1; // the socket (a Winsock SOCKET or a POSIX descriptor); -1 none
	SSL_CTX* ctx_ = nullptr;
	SSL* ssl_ = nullptr;
};

// GET https://host/path (HTTP/1.1, Connection: close). Returns false on a
// network failure; otherwise status and body are set (chunked bodies are
// decoded).
bool httpsGet(const std::string& host, const std::string& path, int timeoutMs, int& status, std::string& body,
	std::string& error);
// The same for any method; a body (with its Content-Type) unless GET.
bool httpsRequest(const std::string& host, const std::string& method, const std::string& path,
	const std::string& contentType, const std::string& requestBody, int timeoutMs, int& status, std::string& body,
	std::string& error);

// A multipart/form-data body as libcurl's formadd lays out N++'s POSTs:
// text fields, then binary ones as files named after the field
// (application/octet-stream). docs/protocol.md.
class MultipartForm {
public:
	explicit MultipartForm(std::string boundary = "------------------------apippformboundary0")
		: boundary_(std::move(boundary)) {}
	void text(const std::string& name, const std::string& value);
	void file(const std::string& name, const std::string& bytes);
	std::string contentType() const;
	std::string finish() const;

private:
	std::string boundary_;
	std::string body_;
};

class WebSocket {
public:
	// wss://host:port/path
	bool connect(const std::string& host, int port, const std::string& path, int timeoutMs, std::string& error);
	bool sendBinary(const std::string& payload, std::string& error);
	// One whole message (fragments joined; pings answered, pongs dropped).
	// 1 when message is set, 0 on timeout, -1 when the connection closed or
	// failed.
	int receive(std::string& message, int timeoutMs, std::string& error);
	void close();
	bool isOpen() const { return tls_.isOpen(); }

private:
	bool sendFrame(unsigned opcode, const std::string& payload, std::string& error);
	// Reads until `pending_` holds at least `size` bytes.
	int fill(size_t size, int timeoutMs, std::string& error);

	TlsStream tls_;
	std::string pending_;   // bytes read and not yet parsed
	std::string fragments_; // a fragmented message so far
};

std::string base64Encode(const std::string& data);
bool base64Decode(const std::string& text, std::string& out);
std::string hexUpper(const std::string& data);

} // namespace steam
