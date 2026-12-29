#pragma once

// The web server `apipp start` runs (docs/web.md): HTTP, or HTTPS with
// [web] tls_cert and tls_key, on its own threads (cpp-httplib's pool).
// GET and HEAD only; pages from web/site.h with the figures a SideSource
// keeps.

#include <memory>
#include <string>
#include <thread>

#include "app/config.h"
#include "web/data.h"
#include "web/pool.h"
#include "web/site.h"

namespace httplib {
class Server;
}

namespace web {

class WebServer {
public:
	// `pool` serves the searches (null: none, they say so).
	WebServer(const app::Config& config, const SideSource& source, Pool* pool);
	~WebServer();
	WebServer(const WebServer&) = delete;
	WebServer& operator=(const WebServer&) = delete;

	// Takes the address and port ([web] address and port; with `anyPort` a
	// free port the system picks, for tests). False with `error` set when
	// it cannot (in use, no permission, a bad certificate).
	bool bind(std::string& error, bool anyPort = false);
	// Serves on a thread of its own until stop().
	void start();
	void stop();
	int port() const { return port_; }
	// http://127.0.0.1:8080/ (the address as configured; 0.0.0.0 is every one).
	std::string url() const;

private:
	void loadFiles();
	void routes();
	SideData side() const;

	const app::Config config_;
	const SideSource& source_;
	Pool* pool_;
	std::unique_ptr<httplib::Server> server_;
	std::thread thread_;
	int port_ = 0;
	Site site_;
	std::string style_, theme_, script_;
	std::string fonts_[4]; // Sys, Sys-Bold, Sys-Italic, Sys-BoldItalic (empty: not there)
	std::string favicon_;
};

} // namespace web
