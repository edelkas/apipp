#include "server.h"

#include <chrono>
#include <cstdio>
#include <exception>

#include <httplib.h>
#include <zlib.h>

#include "app/log.h"
#include "web/search.h"

// web/style.css, built in (cmake/embed.cmake).
extern const unsigned char apipp_web_style[];
extern const unsigned long apipp_web_style_size;
// web/site.js, built in.
extern const unsigned char apipp_web_script[];
extern const unsigned long apipp_web_script_size;

namespace web {

namespace {

const char* const kFontFiles[4] = {"Sys.otf", "Sys-Bold.otf", "Sys-Italic.otf", "Sys-BoldItalic.otf"};
const char* const kHtml = "text/html; charset=utf-8";
const char* const kCss = "text/css; charset=utf-8";
const char* const kScript = "text/javascript; charset=utf-8";
// Files whose address carries their checksum (?v=...) never change at it.
const char* const kForever = "public, max-age=31536000, immutable";

std::string checksum(const std::string& bytes)
{
	char text[16];
	std::snprintf(text, sizeof text, "%08lx",
		crc32(0L, reinterpret_cast<const Bytef*>(bytes.data()), static_cast<uInt>(bytes.size())));
	return text;
}

bool readFile(const std::string& path, std::string& out)
{
	std::FILE* f = std::fopen(path.c_str(), "rb");
	if (f == nullptr) {
		return false;
	}
	out.clear();
	char buffer[65536];
	size_t n;
	while ((n = std::fread(buffer, 1, sizeof buffer, f)) > 0) {
		out.append(buffer, n);
	}
	std::fclose(f);
	return true;
}

} // namespace

WebServer::WebServer(const app::Config& config, const SideSource& source, Pool* pool)
	: config_(config), source_(source), pool_(pool)
{
	loadFiles();
}

WebServer::~WebServer() { stop(); }

SideData WebServer::side() const { return source_.side(); }

void WebServer::loadFiles()
{
	style_.assign(reinterpret_cast<const char*>(apipp_web_style), apipp_web_style_size);
	script_.assign(reinterpret_cast<const char*>(apipp_web_script), apipp_web_script_size);
	Fonts fonts;
	bool* present[4] = {&fonts.regular, &fonts.bold, &fonts.italic, &fonts.boldItalic};
	const std::string& dir = config_.web.gameDir;
	if (!dir.empty()) {
		int found = 0;
		for (int i = 0; i < 4; i++) {
			// The NPP folder (its Fonts), or a folder with the fonts in it.
			*present[i] = readFile(dir + "/Fonts/" + kFontFiles[i], fonts_[i]) || readFile(dir + "/" + kFontFiles[i], fonts_[i]);
			found += *present[i] ? 1 : 0;
		}
		readFile(dir + "/npp.ico", favicon_);
		if (found == 0) {
			APIPP_LOG_WARNING("web: no Sys fonts in %s (nor its Fonts folder): the pages use another font", dir.c_str());
		} else {
			APIPP_LOG_INFO("web: %d of the 4 Sys fonts from %s%s", found, dir.c_str(), favicon_.empty() ? "" : ", and npp.ico");
		}
	}
	theme_ = themeCss(config_.web, fonts);
	site_.version = APIPP_VERSION;
	site_.styleUrl = "/style.css?v=" + checksum(style_);
	site_.themeUrl = "/theme.css?v=" + checksum(theme_);
	site_.scriptUrl = "/site.js?v=" + checksum(script_);
	site_.favicon = !favicon_.empty();
	site_.links = config_.web.links;
}

bool WebServer::bind(std::string& error, bool anyPort)
{
	const app::Config::Web& w = config_.web;
	const bool tls = !w.tlsCert.empty();
	if (tls) {
		auto ssl = std::make_unique<httplib::SSLServer>(w.tlsCert.c_str(), w.tlsKey.c_str());
		if (!ssl->is_valid()) {
			error = "cannot use the certificate " + w.tlsCert + " with the key " + w.tlsKey + " (PEM files)";
			return false;
		}
		server_ = std::move(ssl);
	} else {
		server_ = std::make_unique<httplib::Server>();
	}
	// Not httplib's default (SO_REUSEPORT, on Windows SO_REUSEADDR), which
	// lets a second server take a port in use and share its connections: a
	// port in use is refused. On POSIX, SO_REUSEADDR only allows a restart
	// while the last run's connections linger.
	server_->set_socket_options([](socket_t sock) {
		int on = 1;
#ifdef _WIN32
		setsockopt(sock, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&on), sizeof on);
#else
		setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
#endif
	});
	const size_t threads = static_cast<size_t>(w.threads);
	server_->new_task_queue = [threads] { return new httplib::ThreadPool(threads); };
	server_->set_read_timeout(10);
	server_->set_write_timeout(10);
	server_->set_keep_alive_timeout(5);
	server_->set_keep_alive_max_count(100);
	server_->set_payload_max_length(64 * 1024); // GET requests: nothing to upload
	server_->set_default_headers({
		{"X-Content-Type-Options", "nosniff"},
		{"Content-Security-Policy", "default-src 'self'; frame-ancestors 'none'; form-action 'self'"},
		{"Referrer-Policy", "strict-origin-when-cross-origin"},
	});
	routes();
	if (anyPort) {
		port_ = server_->bind_to_any_port(w.address);
		if (port_ <= 0) {
			error = "cannot listen on " + w.address;
			return false;
		}
	} else {
		port_ = w.effectivePort();
		if (!server_->bind_to_port(w.address, port_)) {
			error = "cannot listen on " + w.address + ":" + std::to_string(port_) +
				" (another program uses it, or ports below 1024 need privileges: --port)";
			return false;
		}
	}
	return true;
}

std::string WebServer::url() const
{
	const bool tls = !config_.web.tlsCert.empty();
	const bool usual = port_ == (tls ? 443 : 80);
	return std::string(tls ? "https://" : "http://") + config_.web.address + (usual ? "" : ":" + std::to_string(port_)) + "/";
}

void WebServer::routes()
{
	httplib::Server& s = *server_;
	auto page = [this](httplib::Response& res, const Page& p) {
		res.status = p.status;
		res.set_header("Cache-Control", "no-cache");
		res.set_content(renderPage(site_, p), kHtml);
	};

	s.Get("/", [this, page](const httplib::Request&, httplib::Response& res) { page(res, homePage(site_, side())); });
	for (const Function& f : functions()) {
		const std::string path = f.path;
		s.Get(path, [this, page, path](const httplib::Request&, httplib::Response& res) {
			page(res, messagePage(site_, side(), 200, path.substr(1), path, "Not available yet: this function comes in a later version."));
		});
	}
	s.Get("/search", [this, page](const httplib::Request& req, httplib::Response& res) {
		// The first value of each parameter.
		std::map<std::string, std::string> params;
		for (const auto& [k, v] : req.params) {
			params.emplace(k, v);
		}
		SearchQuery query;
		std::string error;
		const bool valid = parseSearch(params, query, error);
		const size_t max = static_cast<size_t>(config_.web.searchMax);
		const int pageSize = config_.web.searchPage;
		if (params.empty() || !valid) {
			// The form alone (the bar's search link, or a bad request).
			page(res, searchPage(site_, side(), query, error, nullptr, max, pageSize));
			return;
		}
		if (pool_ == nullptr) {
			page(res, searchPage(site_, side(), query, "The database is not available.", nullptr, max, pageSize));
			return;
		}
		SearchResult result;
		try {
			result = pool_->run([&](db::Connection& c) { return runSearch(c, query, max); });
		} catch (const db::Error& e) {
			APIPP_LOG_WARNING("web: search: %s", e.what());
			Page p = searchPage(site_, side(), query, "The search failed (the database: logged). Try again later.",
				nullptr, max, pageSize);
			p.status = 503;
			page(res, p);
			return;
		}
		page(res, searchPage(site_, side(), query, "", &result, max, pageSize));
	});
	// The pages of a level, a userlevel, a player: not there yet.
	const std::pair<const char*, const char*> things[] = {{"level", "level"}, {"userlevel", "userlevel"}, {"player", "player"}};
	for (const auto& [path, name] : things) {
		const std::string what = name;
		s.Get(std::string("/") + path + "/(\\d{1,10})", [this, page, what](const httplib::Request& req, httplib::Response& res) {
			page(res, messagePage(site_, side(), 200, what + " " + req.matches[1].str(), "",
				"Not available yet: the " + what + "'s page comes in a later version."));
		});
	}
	s.Get("/site.js", [this](const httplib::Request&, httplib::Response& res) {
		res.set_header("Cache-Control", kForever);
		res.set_content(script_, kScript);
	});

	s.Get("/style.css", [this](const httplib::Request&, httplib::Response& res) {
		res.set_header("Cache-Control", kForever);
		res.set_content(style_, kCss);
	});
	s.Get("/theme.css", [this](const httplib::Request&, httplib::Response& res) {
		res.set_header("Cache-Control", kForever);
		res.set_content(theme_, kCss);
	});
	for (int i = 0; i < 4; i++) {
		if (!fonts_[i].empty()) {
			s.Get(std::string("/fonts/") + kFontFiles[i], [this, i](const httplib::Request&, httplib::Response& res) {
				res.set_header("Cache-Control", "public, max-age=604800");
				res.set_content(fonts_[i], "font/otf");
			});
		}
	}
	if (!favicon_.empty()) {
		s.Get("/favicon.ico", [this](const httplib::Request&, httplib::Response& res) {
			res.set_header("Cache-Control", "public, max-age=86400");
			res.set_content(favicon_, "image/x-icon");
		});
	}

	// Errors with no page of their own: one in the layout.
	s.set_error_handler([this, page](const httplib::Request&, httplib::Response& res) {
		if (!res.body.empty()) {
			return httplib::Server::HandlerResponse::Unhandled;
		}
		const int status = res.status;
		if (status == 404) {
			page(res, messagePage(site_, side(), 404, "not found", "", "There is no page at this address."));
		} else {
			page(res, messagePage(site_, side(), status, "error", "",
				"The request failed (HTTP " + std::to_string(status) + ")."));
		}
		res.status = status;
		return httplib::Server::HandlerResponse::Handled;
	});
	s.set_exception_handler([](const httplib::Request& req, httplib::Response& res, std::exception_ptr ep) {
		std::string what = "unknown";
		try {
			std::rethrow_exception(ep);
		} catch (const std::exception& e) {
			what = e.what();
		} catch (...) {
		}
		APIPP_LOG_ERROR("web: %s %s: %s", req.method.c_str(), req.path.c_str(), what.c_str());
		res.status = 500;
		res.set_content("API++: the page failed (logged).\n", "text/plain; charset=utf-8");
	});
	s.set_logger([](const httplib::Request& req, const httplib::Response& res) {
		APIPP_LOG_DEBUG("web: %s %s: %d, %zu B, from %s", req.method.c_str(), req.path.c_str(), res.status,
			res.body.size(), req.remote_addr.c_str());
	});
}

void WebServer::start()
{
	if (server_ && !thread_.joinable()) {
		thread_ = std::thread([this] { server_->listen_after_bind(); });
	}
}

void WebServer::stop()
{
	if (server_) {
		server_->stop();
	}
	if (thread_.joinable()) {
		thread_.join();
	}
}

} // namespace web
