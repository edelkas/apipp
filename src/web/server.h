#pragma once

// The web server `apipp start` runs (docs/web.md): HTTP, or HTTPS with
// [web] tls_cert and tls_key, on its own threads (cpp-httplib's pool).
// GET and HEAD only; pages from web/site.h with the figures a SideSource
// keeps.

#include <memory>
#include <optional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "app/config.h"
#include "web/data.h"
#include "web/pool.h"
#include "web/rankings.h"
#include "web/site.h"

namespace httplib {
class Server;
struct Request;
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
	// The live settings ([web]'s Live::Web ones: the palette, the colours,
	// the frame, the links, the search's sizes), for the next requests.
	void setWeb(const app::Config::Web& web);

private:
	// What the pages look like, made anew when the settings change.
	struct Look {
		app::Config::Web web;               // (its live settings)
		Site site;                          // the default palette's
		std::vector<std::string> themes;    // /theme.css of each palette
		std::vector<std::string> themeUrls; // ... and its address
		int palette = 0;                    // [web] palette's index
	};

	void loadFiles();
	void routes();
	SideData side() const;
	std::shared_ptr<const Look> look() const;
	std::shared_ptr<const Look> makeLook(const app::Config::Web& web) const;
	// The site as this request sees it: the visitor's palette, its address.
	Site siteFor(const httplib::Request& req, const Look& look) const;

	const app::Config config_; // the settings read once: the socket, TLS, threads, the fonts' folder
	const SideSource& source_;
	Pool* pool_;
	std::unique_ptr<httplib::Server> server_;
	std::thread thread_;
	int port_ = 0;
	std::string style_, script_;
	std::string fonts_[4]; // Sys, Sys-Bold, Sys-Italic, Sys-BoldItalic (empty: not there)
	std::string favicon_;
	Fonts faces_; // which fonts there are
	mutable std::mutex lookLock_;
	std::shared_ptr<const Look> look_;
	RankingCache rankings_; // computed rankings, kept [web] rankings_refresh seconds
	// The ranking of `q`: kept, or computed now (and kept).
	std::shared_ptr<const Ranking> ranking(const RankingQuery& q, double keep);
	KeptResults<SpreadList> spreads_; // computed spreads, kept as long
	KeptResults<UserlevelOrder> userlevelOrders_; // the userlevels list's orders, as long
	KeptResults<MaxList> maxes_;                  // computed maxes, as long
	std::shared_ptr<const MaxList> maxList(const MaxQuery& q, double keep);
	std::shared_ptr<const UserlevelOrder> userlevelOrder(const ListOrder& order, double keep);
	// The random button's ids by kind (SearchKind), read again after
	// [web] stats_refresh seconds; a random one of them.
	struct RandomIds {
		std::shared_ptr<const std::vector<uint32_t>> ids;
		int64_t readAt = 0;
	};
	std::mutex randomLock_;
	RandomIds random_[3];
	std::optional<uint32_t> randomId(SearchKind kind, double keep);
	std::shared_ptr<const SpreadList> spreadList(const SpreadQuery& q, double keep);
};

// A cookie's value in a request's Cookie header (percent-decoded; "" none).
std::string cookieValue(const std::string& cookieHeader, const std::string& cookie);
// The palette a request's cookie names (index), -1 for none or unknown.
int cookiePalette(const std::string& cookieHeader);
// The decor its cookie names (dynamic for none or unknown).
Decor cookieDecor(const std::string& cookieHeader);
// Whether `back` is an address of this site to return to: a path, not
// another site's (//host), nor /config.
bool safeBack(const std::string& back);

} // namespace web
