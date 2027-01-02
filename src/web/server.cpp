#include "server.h"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <map>
#include <cstdio>
#include <exception>
#include <optional>
#include <random>

#include <httplib.h>
#include <zlib.h>

#include "app/log.h"
#include "levels/map.h"
#include "levels/replay.h"
#include "web/boards.h"
#include "web/campaign.h"
#include "web/palettes.h"
#include "web/players.h"
#include "web/score.h"
#include "web/scorelist.h"
#include "web/search.h"

// web/style.css, built in (cmake/embed.cmake).
extern const unsigned char apipp_web_style[];
extern const unsigned long apipp_web_style_size;
// web/site.js, built in.
extern const unsigned char apipp_web_script[];
extern const unsigned long apipp_web_script_size;
extern const unsigned char apipp_web_icon[];
extern const unsigned long apipp_web_icon_size;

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

const char* const kCookie = "palette";
const char* const kDecorCookie = "decor";

std::string percentEncode(const std::string& s)
{
	std::string out;
	for (unsigned char ch : s) {
		if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' ||
			ch == '.' || ch == '~') {
			out += static_cast<char>(ch);
		} else {
			char hex[4];
			std::snprintf(hex, sizeof hex, "%%%02X", ch);
			out += hex;
		}
	}
	return out;
}

std::string percentDecode(const std::string& s)
{
	std::string out;
	for (size_t i = 0; i < s.size(); i++) {
		const auto hex = [](char ch) {
			return ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'a' && ch <= 'f' ? ch - 'a' + 10 : ch >= 'A' && ch <= 'F' ? ch - 'A' + 10 : -1;
		};
		if (s[i] == '%' && i + 2 < s.size() && hex(s[i + 1]) >= 0 && hex(s[i + 2]) >= 0) {
			out += static_cast<char>(hex(s[i + 1]) * 16 + hex(s[i + 2]));
			i += 2;
		} else {
			out += s[i];
		}
	}
	return out;
}

// A number parameter (digits only, at most `most`), else `otherwise`.
uint64_t numberParam(const httplib::Request& req, const char* name, uint64_t otherwise, uint64_t most)
{
	const std::string v = req.get_param_value(name);
	if (v.empty() || v.size() > 12 || v.find_first_not_of("0123456789") != std::string::npos) {
		return otherwise;
	}
	return std::min<uint64_t>(std::stoull(v), most);
}

// The request's parameters, each name's values in their order.
std::multimap<std::string, std::string> paramsOf(const httplib::Request& req)
{
	std::multimap<std::string, std::string> out;
	for (const auto& [k, v] : req.params) {
		out.emplace(k, v);
	}
	return out;
}

// A cursor parameter: a replay id (digits, below 2^63).
std::optional<uint64_t> cursorParam(const httplib::Request& req, const char* name)
{
	const std::string v = req.get_param_value(name);
	if (v.empty() || v.size() > 18 || v.find_first_not_of("0123456789") != std::string::npos) {
		return std::nullopt;
	}
	return std::stoull(v);
}

// The id in a board's address (\\d{1,10}); false past the 32 bits ids have.
bool boardId(const httplib::Request& req, uint32_t& id)
{
	const uint64_t v = std::stoull(req.matches[1].str());
	id = static_cast<uint32_t>(v);
	return v <= 0xffffffffULL;
}

} // namespace

std::string cookieValue(const std::string& header, const std::string& cookie)
{
	// "a=b; palette=solarized%20dark; c=d"
	size_t at = 0;
	while (at < header.size()) {
		const size_t end = std::min(header.find(';', at), header.size());
		std::string pair = header.substr(at, end - at);
		const size_t first = pair.find_first_not_of(' ');
		pair = first == std::string::npos ? std::string() : pair.substr(first);
		const std::string name = cookie + "=";
		if (pair.compare(0, name.size(), name) == 0) {
			const std::string value = percentDecode(pair.substr(name.size()));
			return value.size() > 64 ? std::string() : value;
		}
		at = end + 1;
	}
	return "";
}

int cookiePalette(const std::string& header)
{
	const std::string value = cookieValue(header, kCookie);
	return value.empty() ? -1 : paletteIndex(value);
}

Decor cookieDecor(const std::string& header)
{
	Decor d = Decor::Dynamic;
	parseDecor(cookieValue(header, kDecorCookie), d);
	return d;
}

bool safeBack(const std::string& back)
{
	if (back.empty() || back.size() > 2048 || back[0] != '/' || (back.size() > 1 && (back[1] == '/' || back[1] == '\\'))) {
		return false;
	}
	for (unsigned char ch : back) {
		if (ch < 0x20 || ch == 0x7f || ch == '\\') {
			return false;
		}
	}
	return back.compare(0, 7, "/config") != 0;
}

WebServer::WebServer(const app::Config& config, const SideSource& source, Pool* pool)
	: config_(config), source_(source), pool_(pool)
{
	loadFiles();
}

WebServer::~WebServer() { stop(); }

std::shared_ptr<const Ranking> WebServer::ranking(const RankingQuery& q, double keep)
{
	const std::string key = rankingQueryString(q);
	const int64_t now = static_cast<int64_t>(std::time(nullptr));
	if (std::shared_ptr<const Ranking> kept = rankings_.find(key, keep, now)) {
		return kept;
	}
	// (Two pages asking at once may both compute it: the later one is kept.)
	auto r = std::make_shared<const Ranking>(pool_->run([&](db::Connection& c) { return computeRanking(c, q); }));
	APIPP_LOG_INFO("web: ranking %s: %zu players in %.2f s", key.c_str(), r->players.size(), r->seconds);
	if (keep > 0) {
		rankings_.keep(key, r);
	}
	return r;
}

std::shared_ptr<const SpreadList> WebServer::spreadList(const SpreadQuery& q, double keep)
{
	const std::string key = spreadQueryString(q);
	const int64_t now = static_cast<int64_t>(std::time(nullptr));
	if (std::shared_ptr<const SpreadList> kept = spreads_.find(key, keep, now)) {
		return kept;
	}
	auto r = std::make_shared<const SpreadList>(pool_->run([&](db::Connection& c) { return computeSpreads(c, q); }));
	APIPP_LOG_INFO("web: spreads %s: %zu boards in %.2f s", key.c_str(), r->spreads.size(), r->seconds);
	if (keep > 0) {
		spreads_.keep(key, r);
	}
	return r;
}

std::shared_ptr<const MaxList> WebServer::maxList(const MaxQuery& q, double keep)
{
	const std::string key = maxQueryKey(q);
	const int64_t now = static_cast<int64_t>(std::time(nullptr));
	if (std::shared_ptr<const MaxList> kept = maxes_.find(key, keep, now)) {
		return kept;
	}
	auto r = std::make_shared<const MaxList>(pool_->run([&](db::Connection& c) { return computeMaxes(c, q); }));
	APIPP_LOG_INFO("web: maxes %s: %zu boards in %.2f s", key.c_str(), r->maxes.size(), r->seconds);
	if (keep > 0) {
		maxes_.keep(key, r);
	}
	return r;
}

std::shared_ptr<const UserlevelOrder> WebServer::userlevelOrder(const ListOrder& order, double keep)
{
	const std::string key = listOrderString(userlevelListColumns(), order);
	const int64_t now = static_cast<int64_t>(std::time(nullptr));
	if (std::shared_ptr<const UserlevelOrder> kept = userlevelOrders_.find(key, keep, now)) {
		return kept;
	}
	auto r = std::make_shared<const UserlevelOrder>(pool_->run([&](db::Connection& c) { return readUserlevelOrder(c, order); }));
	if (keep > 0) {
		userlevelOrders_.keep(key, r);
	}
	return r;
}

// A block of the userlevels from place `from` in a kept order.
static std::vector<UserlevelRow> userlevelBlock(Pool& pool, const UserlevelOrder& order, uint64_t from, unsigned count)
{
	if (from >= order.ids.size()) {
		return {};
	}
	const auto first = order.ids.begin() + static_cast<std::ptrdiff_t>(from);
	const std::vector<uint32_t> ids(first, first + static_cast<std::ptrdiff_t>(std::min<uint64_t>(count, order.ids.size() - from)));
	return pool.run([&](db::Connection& c) { return readUserlevelRows(c, ids); });
}

std::optional<uint32_t> WebServer::randomId(SearchKind kind, double keep)
{
	const int64_t now = static_cast<int64_t>(std::time(nullptr));
	std::shared_ptr<const std::vector<uint32_t>> ids;
	{
		std::lock_guard<std::mutex> hold(randomLock_);
		const RandomIds& r = random_[static_cast<int>(kind)];
		if (r.ids && static_cast<double>(now - r.readAt) < keep) {
			ids = r.ids;
		}
	}
	if (!ids) {
		// (Two pages at once may both read them: the later is kept.)
		ids = std::make_shared<const std::vector<uint32_t>>(pool_->run([&](db::Connection& c) { return randomIds(c, kind); }));
		std::lock_guard<std::mutex> hold(randomLock_);
		random_[static_cast<int>(kind)] = {ids, now};
	}
	if (ids->empty()) {
		return std::nullopt;
	}
	static thread_local std::mt19937_64 random{std::random_device{}()};
	return (*ids)[std::uniform_int_distribution<size_t>(0, ids->size() - 1)(random)];
}

SideData WebServer::side() const { return source_.side(); }

void WebServer::loadFiles()
{
	style_.assign(reinterpret_cast<const char*>(apipp_web_style), apipp_web_style_size);
	script_.assign(reinterpret_cast<const char*>(apipp_web_script), apipp_web_script_size);
	favicon_.assign(reinterpret_cast<const char*>(apipp_web_icon), apipp_web_icon_size); // (web/favicon.ico)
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
		if (found == 0) {
			APIPP_LOG_WARNING("web: no Sys fonts in %s (nor its Fonts folder): the pages use another font", dir.c_str());
		} else {
			APIPP_LOG_INFO("web: %d of the 4 Sys fonts from %s", found, dir.c_str());
		}
	}
	faces_ = fonts;
	look_ = makeLook(config_.web);
}

std::shared_ptr<const WebServer::Look> WebServer::makeLook(const app::Config::Web& web) const
{
	auto look = std::make_shared<Look>();
	look->web = web;
	look->palette = std::max(0, paletteIndex(web.palette));
	for (int p = 0; p < paletteCount(); p++) {
		look->themes.push_back(themeCss(web, faces_, p));
		look->themeUrls.push_back("/theme.css?p=" + std::to_string(p) + "&v=" + checksum(look->themes.back()));
	}
	Site& site = look->site;
	site.version = APIPP_VERSION;
	site.styleUrl = "/style.css?v=" + checksum(style_);
	site.themeUrl = look->themeUrls[static_cast<size_t>(look->palette)];
	site.scriptUrl = "/site.js?v=" + checksum(script_);
	site.favicon = !favicon_.empty();
	site.frame = web.frame;
	site.links = web.links;
	site.defaultPalette = paletteName(look->palette);
	return look;
}

std::shared_ptr<const WebServer::Look> WebServer::look() const
{
	std::lock_guard<std::mutex> guard(lookLock_);
	return look_;
}

void WebServer::setWeb(const app::Config::Web& web)
{
	std::shared_ptr<const Look> look = makeLook(web);
	std::lock_guard<std::mutex> guard(lookLock_);
	look_ = std::move(look);
}

Site WebServer::siteFor(const httplib::Request& req, const Look& look) const
{
	Site site = look.site;
	const std::string cookies = req.get_header_value("Cookie");
	site.decor = cookieDecor(cookies);
	const int p = cookiePalette(cookies);
	if (p >= 0) {
		site.palette = paletteName(p);
		site.themeUrl = look.themeUrls[static_cast<size_t>(p)];
	}
	site.self = safeBack(req.target) ? req.target : "/";
	return site;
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
	auto page = [](httplib::Response& res, const Site& site, const Page& p) {
		res.status = p.status;
		res.set_header("Cache-Control", "no-cache");
		res.set_content(renderPage(site, p), kHtml);
	};

	s.Get("/", [this, page](const httplib::Request& req, httplib::Response& res) {
		const Site site = siteFor(req, *look());
		page(res, site, homePage(site, side()));
	});
	for (const Function& f : functions()) {
		const std::string path = f.path;
		if (path == "/scores" || path == "/rankings" || path == "/spreads" || path == "/maxes" || path == "/players" || path == "/userlevels" || path == "/levels" || path == "/episodes" || path == "/stories") {
			continue; // (below)
		}
		s.Get(path, [this, page, path](const httplib::Request& req, httplib::Response& res) {
			const Site site = siteFor(req, *look());
			page(res, site, messagePage(site, side(), 200, path.substr(1), path,
				"Not available yet: this function comes in a later version."));
		});
	}
	// The visitor's settings: a cookie, then back to the page they were on.
	s.Get("/config", [this, page](const httplib::Request& req, httplib::Response& res) {
		const std::string back = req.get_param_value("back");
		const std::string flags = std::string("; Path=/; SameSite=Lax; HttpOnly") + (config_.web.tlsCert.empty() ? "" : "; Secure");
		Decor decor = Decor::Dynamic;
		if (req.has_param("decor") && !parseDecor(req.get_param_value("decor"), decor)) {
			const Site site = siteFor(req, *look());
			page(res, site, messagePage(site, side(), 400, "config", "", "The decor is none, static or dynamic."));
			return;
		}
		if (req.has_param("palette")) {
			const std::string name = req.get_param_value("palette");
			const int p = name.empty() ? -1 : paletteIndex(name);
			if (!name.empty() && p < 0) {
				const Site site = siteFor(req, *look());
				page(res, site, messagePage(site, side(), 400, "config", "", "There is no palette by that name."));
				return;
			}
			res.set_header("Set-Cookie", p < 0 ? std::string(kCookie) + "=" + flags + "; Max-Age=0"
				: std::string(kCookie) + "=" + percentEncode(paletteName(p)) + flags + "; Max-Age=31536000");
		}
		// (The default, dynamic, as no cookie.)
		if (req.has_param("decor")) {
			res.set_header("Set-Cookie", decor == Decor::Dynamic ? std::string(kDecorCookie) + "=" + flags + "; Max-Age=0"
				: std::string(kDecorCookie) + "=" + decorName(decor) + flags + "; Max-Age=31536000");
		}
		res.set_header("Cache-Control", "no-store");
		res.set_redirect(safeBack(back) ? back : "/", 303);
	});
	// The search box's random button: to a random level's, userlevel's or
	// player's page (?in=KIND; the box's text is ignored).
	s.Get("/random", [this, page](const httplib::Request& req, httplib::Response& res) {
		const std::string in = req.get_param_value("in");
		const SearchKind kind = in == "userlevels" ? SearchKind::Userlevels : in == "players" ? SearchKind::Players
			: SearchKind::Levels;
		auto fail = [&](int status, const std::string& why) {
			const std::shared_ptr<const Look> look = this->look();
			const Site site = siteFor(req, *look);
			page(res, site, messagePage(site, side(), status, "random", "", why));
		};
		if (!in.empty() && in != "levels" && in != "userlevels" && in != "players") {
			fail(400, "A random level, userlevel or player.");
			return;
		}
		if (pool_ == nullptr) {
			fail(503, "The database is not available.");
			return;
		}
		std::optional<uint32_t> id;
		try {
			id = randomId(kind, look()->web.statsRefresh);
		} catch (const db::Error& e) {
			APIPP_LOG_WARNING("web: random: %s", e.what());
			fail(503, "The database failed (logged). Try again later.");
			return;
		}
		if (!id) {
			fail(404, std::string("There are no ") + kindName(kind) + " yet.");
			return;
		}
		res.set_header("Cache-Control", "no-store");
		res.set_redirect(randomPath(kind, *id), 302);
	});
	s.Get("/search", [this, page](const httplib::Request& req, httplib::Response& res) {
		const std::shared_ptr<const Look> look = this->look();
		const Site site = siteFor(req, *look);
		// The first value of each parameter.
		std::map<std::string, std::string> params;
		for (const auto& [k, v] : req.params) {
			params.emplace(k, v);
		}
		SearchQuery query;
		std::string error;
		const bool valid = parseSearch(params, query, error);
		const size_t max = static_cast<size_t>(look->web.searchMax);
		const int pageSize = look->web.searchPage;
		if (params.empty() || !valid) {
			// The form alone (the bar's search link, or a bad request).
			page(res, site, searchPage(site, side(), query, error, nullptr, max, pageSize));
			return;
		}
		if (pool_ == nullptr) {
			page(res, site, searchPage(site, side(), query, "The database is not available.", nullptr, max, pageSize));
			return;
		}
		SearchResult result;
		try {
			result = pool_->run([&](db::Connection& c) { return runSearch(c, query, max); });
		} catch (const db::Error& e) {
			APIPP_LOG_WARNING("web: search: %s", e.what());
			Page p = searchPage(site, side(), query, "The search failed (the database: logged). Try again later.",
				nullptr, max, pageSize);
			p.status = 503;
			page(res, site, p);
			return;
		}
		page(res, site, searchPage(site, side(), query, "", &result, max, pageSize));
	});
	// The boards' pages: the summary and the leaderboard's block holding
	// rank `from` (?from=R; site.js pages it from there).
	for (scores::Board board : {scores::Board::Level, scores::Board::Episode, scores::Board::Story, scores::Board::Userlevel}) {
		const std::string what = scores::boardInfo(board).name;
		const std::string base = "/" + what + "/(\\d{1,10})";
		s.Get(base, [this, page, board, what](const httplib::Request& req, httplib::Response& res) {
			const std::shared_ptr<const Look> look = this->look();
			const Site site = siteFor(req, *look);
			uint32_t id = 0;
			const bool valid = boardId(req, id);
			if (pool_ == nullptr) {
				page(res, site, messagePage(site, side(), 503, what, "", "The database is not available."));
				return;
			}
			const uint64_t start = numberParam(req, "from", 0, 0xffffffffULL);
			uint64_t from = start / kBoardBlock * kBoardBlock;
			BoardSummary summary;
			std::vector<BoardRun> runs;
			bool found = false;
			try {
				found = valid && pool_->run([&](db::Connection& c) {
					if (!readBoardSummary(c, board, id, summary)) {
						return false;
					}
					if (summary.ranked > 0 && from >= summary.ranked) {
						from = (summary.ranked - 1) / kBoardBlock * kBoardBlock; // (past the end: the last block)
					}
					runs = readBoardRuns(c, board, id, from, kBoardBlock, summary.ranked);
					return true;
				});
			} catch (const db::Error& e) {
				APIPP_LOG_WARNING("web: %s %u: %s", what.c_str(), id, e.what());
				page(res, site, messagePage(site, side(), 503, what, "", "The database failed (logged). Try again later."));
				return;
			}
			if (!found) {
				page(res, site, messagePage(site, side(), 404, "not found", "", "There is no " + what + " " +
					req.matches[1].str() + "."));
				return;
			}
			page(res, site, boardPage(site, side(), summary, runs, from, std::min(start, std::max<uint64_t>(summary.ranked, 1) - 1),
				look->web.searchPage));
		});
		// A block of the leaderboard, for site.js: ?from=R&count=N (at most a block).
		s.Get(base + "/scores", [this, board, what](const httplib::Request& req, httplib::Response& res) {
			uint32_t id = 0;
			if (!boardId(req, id) || pool_ == nullptr) {
				res.status = pool_ == nullptr ? 503 : 404;
				res.set_content(pool_ == nullptr ? "the database is not available\n" : "no such board\n", "text/plain; charset=utf-8");
				return;
			}
			const uint64_t from = numberParam(req, "from", 0, 0xffffffffULL);
			const unsigned count = static_cast<unsigned>(std::max<uint64_t>(1, numberParam(req, "count", kBoardBlock, kBoardBlock)));
			uint64_t ranked = 0;
			std::vector<BoardRun> runs;
			try {
				runs = pool_->run([&](db::Connection& c) { return readBoardRuns(c, board, id, from, count, ranked); });
			} catch (const db::Error& e) {
				APIPP_LOG_WARNING("web: %s %u's runs: %s", what.c_str(), id, e.what());
				res.status = 503;
				res.set_content("the database failed (logged)\n", "text/plain; charset=utf-8");
				return;
			}
			res.set_header("Cache-Control", "no-cache");
			res.set_content(boardBlock(runs, board, ranked, from), kHtml);
		});
		if (board != scores::Board::Level && board != scores::Board::Userlevel) {
			continue;
		}
		// The map as the editor's file (its levels folder).
		s.Get(base + "/map", [this, page, board, what](const httplib::Request& req, httplib::Response& res) {
			const Site site = siteFor(req, *look());
			uint32_t id = 0;
			if (!boardId(req, id) || pool_ == nullptr) {
				page(res, site, messagePage(site, side(), pool_ == nullptr ? 503 : 404, "map", "",
					pool_ == nullptr ? "The database is not available." : "There is no such map."));
				return;
			}
			std::string title, zlib, block, error;
			bool found = false;
			try {
				found = pool_->run([&](db::Connection& c) { return readMapTitle(c, board, id, title) && readMap(c, id, zlib); });
			} catch (const db::Error& e) {
				APIPP_LOG_WARNING("web: %s %u's map: %s", what.c_str(), id, e.what());
				page(res, site, messagePage(site, side(), 503, "map", "", "The database failed (logged). Try again later."));
				return;
			}
			if (!found || !levels::inflateMap(zlib, block, error)) {
				page(res, site, messagePage(site, side(), 404, "map", "", found ? "The map does not read: " + error + "."
					: "There is no map of " + what + " " + req.matches[1].str() + "."));
				return;
			}
			// The name the editor gives the file; an ASCII one for old browsers.
			const std::string name = levels::editorFileName(title);
			std::string ascii;
			for (char ch : name) {
				ascii += static_cast<unsigned char>(ch) < 0x80 ? ch : '_';
			}
			res.set_header("Content-Disposition", "attachment; filename=\"" + ascii + "\"; filename*=UTF-8''" + percentEncode(name));
			res.set_header("Cache-Control", "no-cache");
			res.set_content(levels::editorFile(block), "application/octet-stream");
		});
	}
	// A player's page.
	s.Get("/player/(\\d{1,10})", [this, page](const httplib::Request& req, httplib::Response& res) {
		const Site site = siteFor(req, *look());
		uint32_t id = 0;
		const bool valid = boardId(req, id);
		if (pool_ == nullptr) {
			page(res, site, messagePage(site, side(), 503, "player", "", "The database is not available."));
			return;
		}
		PlayerSummary player;
		bool found = false;
		try {
			found = valid && pool_->run([&](db::Connection& c) { return readPlayerSummary(c, id, player); });
		} catch (const db::Error& e) {
			APIPP_LOG_WARNING("web: player %u: %s", id, e.what());
			page(res, site, messagePage(site, side(), 503, "player", "", "The database failed (logged). Try again later."));
			return;
		}
		if (!found) {
			page(res, site, messagePage(site, side(), 404, "not found", "", "There is no player " + req.matches[1].str() + "."));
			return;
		}
		page(res, site, playerPage(site, side(), player));
	});
	// A run's page (/score/level/N: the board's type, then the run's id; an
	// unfolded run's made id too), its replay and its attract file.
	auto runOf = [](const httplib::Request& req, scores::Board& board, uint64_t& id) {
		if (!scores::parseBoard(req.matches[1].str(), board)) {
			return false;
		}
		id = std::stoull(req.matches[2].str());
		return true;
	};
	const std::string runPath = "/score/(level|episode|story|userlevel)/(\\d{1,15})";
	s.Get(runPath, [this, page, runOf](const httplib::Request& req, httplib::Response& res) {
		const std::shared_ptr<const Look> look = this->look();
		const Site site = siteFor(req, *look);
		scores::Board board = scores::Board::Level;
		uint64_t id = 0;
		runOf(req, board, id);
		if (pool_ == nullptr) {
			page(res, site, messagePage(site, side(), 503, "run", "", "The database is not available."));
			return;
		}
		ScoreDetail detail;
		bool found = false;
		try {
			found = pool_->run([&](db::Connection& c) { return readScoreDetail(c, board, id, detail); });
		} catch (const db::Error& e) {
			APIPP_LOG_WARNING("web: %s run %llu: %s", req.matches[1].str().c_str(), static_cast<unsigned long long>(id), e.what());
			page(res, site, messagePage(site, side(), 503, "run", "", "The database failed (logged). Try again later."));
			return;
		}
		if (!found) {
			page(res, site, messagePage(site, side(), 404, "not found", "", "There is no " + req.matches[1].str() + " run " +
				req.matches[2].str() + "."));
			return;
		}
		page(res, site, scorePage(site, side(), detail, look->web.searchPage));
	});
	auto download = [](httplib::Response& res, const std::string& name, const std::string& bytes) {
		res.set_header("Content-Disposition", "attachment; filename=\"" + name + "\"");
		res.set_header("Cache-Control", "no-cache");
		res.set_content(bytes, "application/octet-stream");
	};
	// The replay as stored: zlib, as the server sends it.
	s.Get(runPath + "/replay", [this, page, runOf, download](const httplib::Request& req, httplib::Response& res) {
		const Site site = siteFor(req, *look());
		scores::Board board = scores::Board::Level;
		uint64_t id = 0;
		runOf(req, board, id);
		std::string zlib;
		bool found = false;
		if (pool_ != nullptr) {
			try {
				found = id <= 0xffffffffULL && pool_->run([&](db::Connection& c) { return readReplay(c, board, id, zlib); });
			} catch (const db::Error& e) {
				APIPP_LOG_WARNING("web: %s replay %llu: %s", req.matches[1].str().c_str(), static_cast<unsigned long long>(id),
					e.what());
				page(res, site, messagePage(site, side(), 503, "replay", "", "The database failed (logged). Try again later."));
				return;
			}
		}
		if (!found) {
			page(res, site, messagePage(site, side(), pool_ == nullptr ? 503 : 404, "replay", "", pool_ == nullptr
				? "The database is not available." : "There is no replay of " + req.matches[1].str() + " run " +
					req.matches[2].str() + "."));
			return;
		}
		download(res, req.matches[1].str() + "-" + req.matches[2].str() + ".replay", zlib);
	});
	// The attract file: the level's map and the run's level replay.
	s.Get(runPath + "/attract", [this, page, runOf, download](const httplib::Request& req, httplib::Response& res) {
		const Site site = siteFor(req, *look());
		scores::Board board = scores::Board::Level;
		uint64_t id = 0;
		runOf(req, board, id);
		ScoreDetail detail;
		std::string zlib, block, error;
		bool found = false;
		if (pool_ != nullptr && (board == scores::Board::Level || board == scores::Board::Userlevel)) {
			try {
				found = pool_->run([&](db::Connection& c) {
					return readScoreDetail(c, board, id, detail) && !detail.attractReplay.empty() &&
						readMap(c, detail.attractLevel, zlib);
				});
			} catch (const db::Error& e) {
				APIPP_LOG_WARNING("web: %s attract %llu: %s", req.matches[1].str().c_str(), static_cast<unsigned long long>(id),
					e.what());
				page(res, site, messagePage(site, side(), 503, "attract", "", "The database failed (logged). Try again later."));
				return;
			}
		}
		if (!found || !levels::inflateMap(zlib, block, error)) {
			page(res, site, messagePage(site, side(), pool_ == nullptr ? 503 : 404, "attract", "", pool_ == nullptr
				? "The database is not available." : found ? "The map does not read: " + error + "."
				: "There is no attract file of " + req.matches[1].str() + " run " + req.matches[2].str() +
					" (a level's or userlevel's run, with its replay and its map)."));
			return;
		}
		download(res, attractFileName(detail.attractLevel), levels::attractFile(block, detail.attractReplay));
	});
	// The campaign's lists: /levels, /episodes, /stories (?mode=M&tab=N).
	for (scores::Board board : {scores::Board::Level, scores::Board::Episode, scores::Board::Story}) {
		const std::string path = board == scores::Board::Level ? "/levels" : board == scores::Board::Episode ? "/episodes"
			: "/stories";
		s.Get(path, [this, page, board, path](const httplib::Request& req, httplib::Response& res) {
			const std::shared_ptr<const Look> look = this->look();
			const Site site = siteFor(req, *look);
			std::map<std::string, std::string> params; // (the first value of each)
			for (const auto& [k, v] : req.params) {
				params.emplace(k, v);
			}
			CampaignQuery query;
			std::string error;
			const bool valid = parseCampaignQuery(params, board, query, error);
			if (pool_ == nullptr) {
				Page p = campaignPage(site, side(), query, "The database is not available.", {}, nullptr, look->web.searchPage);
				p.status = 503;
				page(res, site, p);
				return;
			}
			std::vector<std::pair<int, int>> pairs;
			std::vector<CampaignBoard> boards;
			try {
				pool_->run([&](db::Connection& c) {
					pairs = campaignTabs(c, board);
					if (valid) {
						boards = readCampaign(c, query);
					}
					return true;
				});
			} catch (const db::Error& e) {
				APIPP_LOG_WARNING("web: %s: %s", path.c_str(), e.what());
				Page p = campaignPage(site, side(), query, "The database failed (logged). Try again later.", pairs, nullptr,
					look->web.searchPage);
				p.status = 503;
				page(res, site, p);
				return;
			}
			page(res, site, campaignPage(site, side(), query, error, pairs, valid ? &boards : nullptr, look->web.searchPage));
		});
	}
	// The rankings: the form, and the ranking from place `from` (?from=N,
	// floored to a block); site.js pages it from there.
	auto names = [](db::Connection& c, const Ranking& r, uint64_t from, uint64_t count) {
		std::map<uint32_t, std::string> out;
		std::string ids;
		for (uint64_t i = from; i < r.players.size() && i < from + count; i++) {
			ids += (ids.empty() ? "" : ",") + std::to_string(r.players[static_cast<size_t>(i)].player);
		}
		if (!ids.empty()) {
			for (const db::Row& row : c.query("SELECT id, name FROM players WHERE id IN (" + ids + ") AND name IS NOT NULL")) {
				out[static_cast<uint32_t>(std::stoul(*row[0]))] = *row[1];
			}
		}
		return out;
	};
	s.Get("/rankings", [this, page, names](const httplib::Request& req, httplib::Response& res) {
		const std::shared_ptr<const Look> look = this->look();
		const Site site = siteFor(req, *look);
		const int pageSize = look->web.searchPage;
		const std::map<uint32_t, std::string> none;
		RankingQuery query;
		std::string error;
		if (!parseRankingQuery(paramsOf(req), query, error)) {
			page(res, site, rankingsPage(site, side(), query, error, nullptr, none, 0, 0, pageSize));
			return;
		}
		if (pool_ == nullptr) {
			Page p = rankingsPage(site, side(), query, "The database is not available.", nullptr, none, 0, 0, pageSize);
			p.status = 503;
			page(res, site, p);
			return;
		}
		const uint64_t start = numberParam(req, "from", 0, 0xffffffffULL);
		std::shared_ptr<const Ranking> r;
		std::map<uint32_t, std::string> shown;
		uint64_t from = start / kRankingBlock * kRankingBlock;
		try {
			r = ranking(query, look->web.rankingsRefresh);
			const uint64_t n = r->players.size();
			if (n > 0 && from >= n) {
				from = (n - 1) / kRankingBlock * kRankingBlock; // (past the end: the last block)
			}
			shown = pool_->run([&](db::Connection& c) { return names(c, *r, from, kRankingBlock); });
		} catch (const db::Error& e) {
			APIPP_LOG_WARNING("web: rankings: %s", e.what());
			Page p = rankingsPage(site, side(), query, "The database failed (logged). Try again later.", nullptr, none, 0, 0,
				pageSize);
			p.status = 503;
			page(res, site, p);
			return;
		}
		const uint64_t n = r->players.size();
		page(res, site, rankingsPage(site, side(), query, "", r.get(), shown, from,
			std::min(start, std::max<uint64_t>(n, 1) - 1), pageSize));
	});
	// A block of it, for site.js: the query, ?from=N&count=C.
	s.Get("/rankings/block", [this, names](const httplib::Request& req, httplib::Response& res) {
		auto text = [&res](int status, const std::string& t) {
			res.status = status;
			res.set_content(t + "\n", "text/plain; charset=utf-8");
		};
		RankingQuery query;
		std::string error;
		if (!parseRankingQuery(paramsOf(req), query, error)) {
			text(400, error);
			return;
		}
		if (pool_ == nullptr) {
			text(503, "the database is not available");
			return;
		}
		const uint64_t from = numberParam(req, "from", 0, 0xffffffffULL);
		const unsigned count = static_cast<unsigned>(std::max<uint64_t>(1, numberParam(req, "count", kRankingBlock, kRankingBlock)));
		std::shared_ptr<const Ranking> r;
		std::map<uint32_t, std::string> shown;
		try {
			r = ranking(query, look()->web.rankingsRefresh);
			shown = pool_->run([&](db::Connection& c) { return names(c, *r, from, count); });
		} catch (const db::Error& e) {
			APIPP_LOG_WARNING("web: rankings block: %s", e.what());
			text(503, "the database failed (logged)");
			return;
		}
		res.set_header("Cache-Control", "no-cache");
		res.set_content(rankingsBlock(*r, shown, from, count), kHtml);
	});
	// The spreads: the form, and the spreads from place `from` (as the
	// rankings); a block of them for site.js.
	auto typePairs = [](db::Connection& c) {
		std::map<scores::Board, std::vector<std::pair<int, int>>> out;
		for (scores::Board b : {scores::Board::Level, scores::Board::Episode, scores::Board::Story}) {
			out[b] = campaignTabs(c, b);
		}
		return out;
	};
	s.Get("/spreads", [this, page, typePairs](const httplib::Request& req, httplib::Response& res) {
		const std::shared_ptr<const Look> look = this->look();
		const Site site = siteFor(req, *look);
		const int pageSize = look->web.searchPage;
		SpreadQuery query;
		std::string error;
		const bool valid = parseSpreadQuery(paramsOf(req), query, error);
		if (pool_ == nullptr) {
			Page p = spreadsPage(site, side(), query, "The database is not available.", {}, nullptr, 0, 0, pageSize);
			p.status = 503;
			page(res, site, p);
			return;
		}
		const uint64_t start = numberParam(req, "from", 0, 0xffffffffULL);
		uint64_t from = start / kRankingBlock * kRankingBlock;
		std::map<scores::Board, std::vector<std::pair<int, int>>> pairs;
		std::shared_ptr<const SpreadList> list;
		try {
			pairs = pool_->run([&](db::Connection& c) { return typePairs(c); });
			if (valid) {
				list = spreadList(query, look->web.rankingsRefresh);
				const uint64_t n = list->spreads.size();
				if (n > 0 && from >= n) {
					from = (n - 1) / kRankingBlock * kRankingBlock; // (past the end: the last block)
				}
			}
		} catch (const db::Error& e) {
			APIPP_LOG_WARNING("web: spreads: %s", e.what());
			Page p = spreadsPage(site, side(), query, "The database failed (logged). Try again later.", pairs, nullptr, 0, 0,
				pageSize);
			p.status = 503;
			page(res, site, p);
			return;
		}
		const uint64_t n = list ? list->spreads.size() : 0;
		page(res, site, spreadsPage(site, side(), query, error, pairs, list.get(), from,
			std::min(start, std::max<uint64_t>(n, 1) - 1), pageSize));
	});
	s.Get("/spreads/block", [this](const httplib::Request& req, httplib::Response& res) {
		auto text = [&res](int status, const std::string& t) {
			res.status = status;
			res.set_content(t + "\n", "text/plain; charset=utf-8");
		};
		SpreadQuery query;
		std::string error;
		if (!parseSpreadQuery(paramsOf(req), query, error)) {
			text(400, error);
			return;
		}
		if (pool_ == nullptr) {
			text(503, "the database is not available");
			return;
		}
		const uint64_t from = numberParam(req, "from", 0, 0xffffffffULL);
		const unsigned count = static_cast<unsigned>(std::max<uint64_t>(1, numberParam(req, "count", kRankingBlock, kRankingBlock)));
		std::shared_ptr<const SpreadList> list;
		try {
			list = spreadList(query, look()->web.rankingsRefresh);
		} catch (const db::Error& e) {
			APIPP_LOG_WARNING("web: spreads block: %s", e.what());
			text(503, "the database failed (logged)");
			return;
		}
		res.set_header("Cache-Control", "no-cache");
		res.set_content(spreadsBlock(*list, from, count), kHtml);
	});
	// The maxes: the form, and the maxes from place `from` (as the spreads);
	// a block of them for site.js.
	auto maxPairs = [](db::Connection& c) {
		std::map<scores::Board, std::vector<std::pair<int, int>>> out;
		for (scores::Board b : {scores::Board::Level, scores::Board::Episode, scores::Board::Story}) {
			out[b] = campaignTabs(c, b);
		}
		for (const db::Row& r : c.query("SELECT DISTINCT mode FROM userlevels ORDER BY mode")) {
			out[scores::Board::Userlevel].push_back({std::stoi(r[0].value_or("0")), -1}); // (no tabs)
		}
		return out;
	};
	s.Get("/maxes", [this, page, maxPairs](const httplib::Request& req, httplib::Response& res) {
		const std::shared_ptr<const Look> look = this->look();
		const Site site = siteFor(req, *look);
		const int pageSize = look->web.searchPage;
		MaxQuery query;
		std::string error;
		const bool valid = parseMaxQuery(paramsOf(req), query, error);
		query.minTies = look->web.maxesMinTies;
		if (pool_ == nullptr) {
			Page p = maxesPage(site, side(), query, "The database is not available.", {}, nullptr, 0, 0, pageSize);
			p.status = 503;
			page(res, site, p);
			return;
		}
		const uint64_t start = numberParam(req, "from", 0, 0xffffffffULL);
		uint64_t from = start / kRankingBlock * kRankingBlock;
		std::map<scores::Board, std::vector<std::pair<int, int>>> pairs;
		std::shared_ptr<const MaxList> list;
		try {
			pairs = pool_->run([&](db::Connection& c) { return maxPairs(c); });
			if (valid) {
				list = maxList(query, look->web.rankingsRefresh);
				const uint64_t n = list->maxes.size();
				if (n > 0 && from >= n) {
					from = (n - 1) / kRankingBlock * kRankingBlock; // (past the end: the last block)
				}
			}
		} catch (const db::Error& e) {
			APIPP_LOG_WARNING("web: maxes: %s", e.what());
			Page p = maxesPage(site, side(), query, "The database failed (logged). Try again later.", pairs, nullptr, 0, 0,
				pageSize);
			p.status = 503;
			page(res, site, p);
			return;
		}
		const uint64_t n = list ? list->maxes.size() : 0;
		page(res, site, maxesPage(site, side(), query, error, pairs, list.get(), from,
			std::min(start, std::max<uint64_t>(n, 1) - 1), pageSize));
	});
	s.Get("/maxes/block", [this](const httplib::Request& req, httplib::Response& res) {
		auto text = [&res](int status, const std::string& t) {
			res.status = status;
			res.set_content(t + "\n", "text/plain; charset=utf-8");
		};
		MaxQuery query;
		std::string error;
		if (!parseMaxQuery(paramsOf(req), query, error)) {
			text(400, error);
			return;
		}
		if (pool_ == nullptr) {
			text(503, "the database is not available");
			return;
		}
		query.minTies = look()->web.maxesMinTies;
		const uint64_t from = numberParam(req, "from", 0, 0xffffffffULL);
		const unsigned count = static_cast<unsigned>(std::max<uint64_t>(1, numberParam(req, "count", kRankingBlock, kRankingBlock)));
		std::shared_ptr<const MaxList> list;
		try {
			list = maxList(query, look()->web.rankingsRefresh);
		} catch (const db::Error& e) {
			APIPP_LOG_WARNING("web: maxes block: %s", e.what());
			text(503, "the database failed (logged)");
			return;
		}
		res.set_header("Cache-Control", "no-cache");
		res.set_content(maxesBlock(*list, from, count), kHtml);
	});
	// The players: the list from place `from` (?from=N, floored to a block;
	// ?sort=...&order=...), a block of it for site.js.
	s.Get("/players", [this, page](const httplib::Request& req, httplib::Response& res) {
		const std::shared_ptr<const Look> look = this->look();
		const Site site = siteFor(req, *look);
		PlayerListQuery query;
		std::string error;
		if (!parsePlayerListQuery(paramsOf(req), query, error)) {
			page(res, site, playersListPage(site, side(), query, error, nullptr, 0, 0, 0, look->web.searchPage));
			return;
		}
		if (pool_ == nullptr) {
			Page p = playersListPage(site, side(), query, "The database is not available.", nullptr, 0, 0, 0, look->web.searchPage);
			p.status = 503;
			page(res, site, p);
			return;
		}
		const uint64_t start = numberParam(req, "from", 0, 0xffffffffULL);
		uint64_t from = start / kPlayerBlock * kPlayerBlock, total = 0;
		std::vector<PlayerRow> rows;
		try {
			pool_->run([&](db::Connection& c) {
				rows = readPlayerList(c, query, from, kPlayerBlock, total);
				if (rows.empty() && total > 0 && from >= total) {
					from = (total - 1) / kPlayerBlock * kPlayerBlock; // (past the end: the last block)
					rows = readPlayerList(c, query, from, kPlayerBlock, total);
				}
				return true;
			});
		} catch (const db::Error& e) {
			APIPP_LOG_WARNING("web: players: %s", e.what());
			Page p = playersListPage(site, side(), query, "The database failed (logged). Try again later.", nullptr, 0, 0, 0,
				look->web.searchPage);
			p.status = 503;
			page(res, site, p);
			return;
		}
		page(res, site, playersListPage(site, side(), query, "", &rows, total, from,
			std::min(start, std::max<uint64_t>(total, 1) - 1), look->web.searchPage));
	});
	s.Get("/players/block", [this](const httplib::Request& req, httplib::Response& res) {
		auto text = [&res](int status, const std::string& t) {
			res.status = status;
			res.set_content(t + "\n", "text/plain; charset=utf-8");
		};
		PlayerListQuery query;
		std::string error;
		if (!parsePlayerListQuery(paramsOf(req), query, error)) {
			text(400, error);
			return;
		}
		if (pool_ == nullptr) {
			text(503, "the database is not available");
			return;
		}
		const uint64_t from = numberParam(req, "from", 0, 0xffffffffULL);
		const unsigned count = static_cast<unsigned>(std::max<uint64_t>(1, numberParam(req, "count", kPlayerBlock, kPlayerBlock)));
		uint64_t total = 0;
		std::vector<PlayerRow> rows;
		try {
			rows = pool_->run([&](db::Connection& c) { return readPlayerList(c, query, from, count, total); });
		} catch (const db::Error& e) {
			APIPP_LOG_WARNING("web: players block: %s", e.what());
			text(503, "the database failed (logged)");
			return;
		}
		res.set_header("Cache-Control", "no-cache");
		res.set_content(playersBlock(rows, total, from), kHtml);
	});
	// The userlevels, the same way.
	s.Get("/userlevels", [this, page](const httplib::Request& req, httplib::Response& res) {
		const std::shared_ptr<const Look> look = this->look();
		const Site site = siteFor(req, *look);
		ListOrder query;
		std::string error;
		if (!parseListOrder(paramsOf(req), userlevelListColumns(), query, error)) {
			page(res, site, userlevelsListPage(site, side(), query, error, nullptr, 0, 0, 0, look->web.searchPage));
			return;
		}
		if (pool_ == nullptr) {
			Page p = userlevelsListPage(site, side(), query, "The database is not available.", nullptr, 0, 0, 0, look->web.searchPage);
			p.status = 503;
			page(res, site, p);
			return;
		}
		const uint64_t start = numberParam(req, "from", 0, 0xffffffffULL);
		uint64_t from = start / kUserlevelBlock * kUserlevelBlock, total = 0;
		std::vector<UserlevelRow> rows;
		try {
			const std::shared_ptr<const UserlevelOrder> order = userlevelOrder(query, look->web.rankingsRefresh);
			total = order->ids.size();
			if (total > 0 && from >= total) {
				from = (total - 1) / kUserlevelBlock * kUserlevelBlock; // (past the end: the last block)
			}
			rows = userlevelBlock(*pool_, *order, from, kUserlevelBlock);
		} catch (const db::Error& e) {
			APIPP_LOG_WARNING("web: userlevels: %s", e.what());
			Page p = userlevelsListPage(site, side(), query, "The database failed (logged). Try again later.", nullptr, 0, 0, 0,
				look->web.searchPage);
			p.status = 503;
			page(res, site, p);
			return;
		}
		page(res, site, userlevelsListPage(site, side(), query, "", &rows, total, from,
			std::min(start, std::max<uint64_t>(total, 1) - 1), look->web.searchPage));
	});
	s.Get("/userlevels/block", [this](const httplib::Request& req, httplib::Response& res) {
		auto text = [&res](int status, const std::string& t) {
			res.status = status;
			res.set_content(t + "\n", "text/plain; charset=utf-8");
		};
		ListOrder query;
		std::string error;
		if (!parseListOrder(paramsOf(req), userlevelListColumns(), query, error)) {
			text(400, error);
			return;
		}
		if (pool_ == nullptr) {
			text(503, "the database is not available");
			return;
		}
		const uint64_t from = numberParam(req, "from", 0, 0xffffffffULL);
		const unsigned count = static_cast<unsigned>(std::max<uint64_t>(1, numberParam(req, "count", kUserlevelBlock, kUserlevelBlock)));
		uint64_t total = 0;
		std::vector<UserlevelRow> rows;
		try {
			const std::shared_ptr<const UserlevelOrder> order = userlevelOrder(query, look()->web.rankingsRefresh);
			total = order->ids.size();
			rows = userlevelBlock(*pool_, *order, from, count);
		} catch (const db::Error& e) {
			APIPP_LOG_WARNING("web: userlevels block: %s", e.what());
			text(503, "the database failed (logged)");
			return;
		}
		res.set_header("Cache-Control", "no-cache");
		res.set_content(userlevelsBlock(rows, total, from), kHtml);
	});
	// A player's scores: the scores function's, by them.
	s.Get("/player/(\\d{1,10})/scores", [](const httplib::Request& req, httplib::Response& res) {
		res.set_redirect("/scores?player=" + req.matches[1].str(), 303);
	});
	// The scores function: the form, and the block of runs from position
	// `from` (?from=N, floored to a block; its cursor ?before=ID, the
	// block's runs older than it, or ?after=ID, newer; neither: by OFFSET,
	// near the top only). site.js pages it from there.
	s.Get("/scores", [this, page](const httplib::Request& req, httplib::Response& res) {
		const std::shared_ptr<const Look> look = this->look();
		const Site site = siteFor(req, *look);
		const int pageSize = look->web.searchPage;
		ScoreQuery query;
		std::string error;
		if (!parseScoreQuery(paramsOf(req), query, error)) {
			page(res, site, scoresPage(site, side(), query, error, nullptr, 0, pageSize));
			return;
		}
		if (pool_ == nullptr) {
			Page p = scoresPage(site, side(), query, "The database is not available.", nullptr, 0, pageSize);
			p.status = 503;
			page(res, site, p);
			return;
		}
		const uint64_t start = numberParam(req, "from", 0, 0xffffffffULL);
		ScoreCursor at;
		at.from = start / kScoreBlock * kScoreBlock;
		at.before = cursorParam(req, "before");
		at.after = at.before ? std::nullopt : cursorParam(req, "after");
		ScoreBlock block;
		try {
			pool_->run([&](db::Connection& c) {
				if (readScoreBlock(c, query, at, kScoreBlock, block, error) && block.runs.empty() && at.from > 0) {
					readScoreBlock(c, query, ScoreCursor(), kScoreBlock, block, error); // (past the end: the top)
				}
				return true;
			});
		} catch (const db::Error& e) {
			APIPP_LOG_WARNING("web: scores: %s", e.what());
			Page p = scoresPage(site, side(), query, "The database failed (logged). Try again later.", nullptr, 0, pageSize);
			p.status = 503;
			page(res, site, p);
			return;
		}
		if (!error.empty()) {
			page(res, site, scoresPage(site, side(), query, error, nullptr, 0, pageSize));
			return;
		}
		const uint64_t shown = start >= block.from && start < block.from + block.runs.size() ? start : block.from;
		page(res, site, scoresPage(site, side(), query, "", &block, shown, pageSize));
	});
	// A block of it, for site.js: the query, ?from=N&count=C and a cursor.
	s.Get("/scores/block", [this](const httplib::Request& req, httplib::Response& res) {
		auto text = [&res](int status, const std::string& t) {
			res.status = status;
			res.set_content(t + "\n", "text/plain; charset=utf-8");
		};
		ScoreQuery query;
		std::string error;
		if (!parseScoreQuery(paramsOf(req), query, error)) {
			text(400, error);
			return;
		}
		if (pool_ == nullptr) {
			text(503, "the database is not available");
			return;
		}
		ScoreCursor at;
		at.from = numberParam(req, "from", 0, 0xffffffffULL);
		at.before = cursorParam(req, "before");
		at.after = at.before ? std::nullopt : cursorParam(req, "after");
		const unsigned count = static_cast<unsigned>(std::max<uint64_t>(1, numberParam(req, "count", kScoreBlock, kScoreBlock)));
		ScoreBlock block;
		bool read = false;
		try {
			read = pool_->run([&](db::Connection& c) { return readScoreBlock(c, query, at, count, block, error); });
		} catch (const db::Error& e) {
			APIPP_LOG_WARNING("web: scores block: %s", e.what());
			text(503, "the database failed (logged)");
			return;
		}
		if (!read) {
			text(400, error);
			return;
		}
		res.set_header("Cache-Control", "no-cache");
		res.set_content(scoresBlock(block, query.board), kHtml);
	});
	// Its total, for site.js: up to the cap and one more ("10,000+"); -1
	// when counting took too long.
	s.Get("/scores/count", [this](const httplib::Request& req, httplib::Response& res) {
		ScoreQuery query;
		std::string error;
		int64_t n = -1;
		if (pool_ != nullptr && parseScoreQuery(paramsOf(req), query, error)) {
			try {
				n = pool_->run([&](db::Connection& c) { return countScores(c, query); });
			} catch (const db::Error& e) {
				APIPP_LOG_WARNING("web: scores count: %s", e.what());
			}
		}
		res.set_header("Cache-Control", "no-cache");
		res.set_content(std::to_string(n) + "\n", "text/plain; charset=utf-8");
	});
	s.Get("/site.js", [this](const httplib::Request&, httplib::Response& res) {
		res.set_header("Cache-Control", kForever);
		res.set_content(script_, kScript);
	});

	s.Get("/style.css", [this](const httplib::Request&, httplib::Response& res) {
		res.set_header("Cache-Control", kForever);
		res.set_content(style_, kCss);
	});
	// Each palette's theme (?p=index; none: [web] palette's).
	s.Get("/theme.css", [this](const httplib::Request& req, httplib::Response& res) {
		const std::shared_ptr<const Look> look = this->look();
		const std::string p = req.get_param_value("p");
		size_t index = static_cast<size_t>(look->palette);
		if (!p.empty() && p.size() <= 3 && p.find_first_not_of("0123456789") == std::string::npos &&
			static_cast<size_t>(std::stoi(p)) < look->themes.size()) {
			index = static_cast<size_t>(std::stoi(p));
		}
		res.set_header("Cache-Control", req.has_param("v") ? kForever : "no-cache");
		res.set_content(look->themes[index], kCss);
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
	s.set_error_handler([this, page](const httplib::Request& req, httplib::Response& res) {
		if (!res.body.empty()) {
			return httplib::Server::HandlerResponse::Unhandled;
		}
		const int status = res.status;
		const Site site = siteFor(req, *look());
		if (status == 404) {
			page(res, site, messagePage(site, side(), 404, "not found", "", "There is no page at this address."));
		} else {
			page(res, site, messagePage(site, side(), status, "error", "",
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
