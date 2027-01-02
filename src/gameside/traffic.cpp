// The request counter (traffic.h) and the hook the game's request code calls
// in place of curl_easy_perform. This file is built without that renaming,
// so curl_easy_perform below is libcurl's.
#include "traffic.h"
#include "game_log.h"

#include <chrono>
#include <cstdlib>
#include <deque>
#include <mutex>

#include <curl/curl.h>

namespace gameside {

namespace {

const size_t kRecentKept = 50;

double unixNow()
{
	return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
}

struct WindowEntry {
	double at;
	RequestKind kind;
	bool failed;
	uint64_t bytesIn, bytesOut;
	double seconds;
};

struct State {
	std::mutex lock;
	double startedAt = unixNow();
	double window = 300;
	std::string endpoint = "prod/steam";
	TrafficTotals session;
	TrafficTotals unsaved;
	std::deque<WindowEntry> windowEntries;
	std::deque<RequestRecord> recent;
	std::function<void(const RequestRecord&)> observer;

	void prune(double now)
	{
		while (!windowEntries.empty() && windowEntries.front().at < now - window) {
			windowEntries.pop_front();
		}
	}
};

State& state()
{
	static State s;
	return s;
}

int hexValue(char c)
{
	if (c >= '0' && c <= '9') {
		return c - '0';
	}
	if (c >= 'a' && c <= 'f') {
		return c - 'a' + 10;
	}
	if (c >= 'A' && c <= 'F') {
		return c - 'A' + 10;
	}
	return -1;
}

std::string percentDecoded(const std::string& s)
{
	std::string out;
	for (size_t i = 0; i < s.size(); i++) {
		if (s[i] == '%' && i + 2 < s.size() && hexValue(s[i + 1]) >= 0 && hexValue(s[i + 2]) >= 0) {
			out.push_back(static_cast<char>(hexValue(s[i + 1]) * 16 + hexValue(s[i + 2])));
			i += 2;
		} else if (s[i] == '+') {
			out.push_back(' ');
		} else {
			out.push_back(s[i]);
		}
	}
	return out;
}

bool identityParam(const std::string& name)
{
	return name == "app_id" || name == "steam_id" || name == "user_id" || name == "steam_auth";
}

const std::string* param(const std::vector<std::pair<std::string, std::string>>& params, const char* name)
{
	for (const auto& p : params) {
		if (p.first == name) {
			return &p.second;
		}
	}
	return nullptr;
}

} // namespace

const char* requestKindName(RequestKind kind)
{
	switch (kind) {
	case RequestKind::QueryLevels:
		return "query_levels";
	case RequestKind::GetScores:
		return "get_scores";
	case RequestKind::GetReplay:
		return "get_replay";
	case RequestKind::Login:
		return "login";
	case RequestKind::Other:
		break;
	}
	return "other";
}

RequestKind requestKindOf(const std::string& name)
{
	for (int k = 0; k < kRequestKinds - 1; k++) {
		if (name == requestKindName(static_cast<RequestKind>(k))) {
			return static_cast<RequestKind>(k);
		}
	}
	return RequestKind::Other;
}

uint64_t TrafficTotals::total() const
{
	uint64_t n = 0;
	for (uint64_t r : requests) {
		n += r;
	}
	return n;
}

void TrafficTotals::add(const TrafficTotals& o)
{
	for (int k = 0; k < kRequestKinds; k++) {
		requests[k] += o.requests[k];
	}
	failed += o.failed;
	bytesIn += o.bytesIn;
	bytesOut += o.bytesOut;
	seconds += o.seconds;
}

void TrafficTotals::add(const RequestRecord& r)
{
	requests[static_cast<int>(r.kind)]++;
	failed += r.ok() ? 0 : 1;
	bytesIn += r.bytesIn;
	bytesOut += r.bytesOut;
	seconds += r.seconds;
}

std::string describeRequest(const std::string& name, const std::vector<std::pair<std::string, std::string>>& params)
{
	const std::string* qt = param(params, "qt");
	const RequestKind kind = requestKindOf(name);
	std::string out;
	if (kind == RequestKind::GetScores || kind == RequestKind::GetReplay) {
		static const char* const kIds[][2] = {{"level_id", "level"}, {"episode_id", "episode"}, {"story_id", "story"}};
		if (kind == RequestKind::GetReplay && param(params, "replay_id") != nullptr) {
			const char* type = qt == nullptr || *qt == "0" ? "level" : *qt == "1" ? "episode" : *qt == "4" ? "story" : nullptr;
			out = type != nullptr ? std::string(type) + " " + *param(params, "replay_id")
				: "replay " + *param(params, "replay_id") + " qt=" + *qt;
			for (const auto& p : params) {
				if (p.first != "replay_id" && p.first != "qt") {
					out += " " + p.first + "=" + p.second;
				}
			}
			return out;
		}
		for (const auto& id : kIds) {
			if (const std::string* v = param(params, id[0])) {
				out = std::string(id[1]) + " " + *v;
				break;
			}
		}
		for (const auto& p : params) {
			const bool shown = p.first == "level_id" || p.first == "episode_id" || p.first == "story_id";
			if (!shown && !(p.first == "qt" && p.second == "0" && kind == RequestKind::GetScores)) {
				out += (out.empty() ? "" : " ") + p.first + "=" + p.second;
			}
		}
		return out;
	}
	if (kind == RequestKind::QueryLevels) {
		static const char* const kModes[] = {"solo", "coop", "race"};
		const std::string* mode = param(params, "mode");
		const std::string* page = param(params, "page");
		const int m = mode == nullptr ? 0 : std::atoi(mode->c_str());
		out = (m >= 0 && m <= 2 && (mode == nullptr || mode->size() == 1)) ? kModes[m] : "mode " + *mode;
		out += " page " + (page == nullptr ? std::string("0") : *page);
		for (const auto& p : params) {
			if (p.first != "mode" && p.first != "page" && !(p.first == "qt" && p.second == "10")) {
				out += " " + p.first + "=" + p.second;
			}
		}
		return out;
	}
	for (const auto& p : params) {
		out += (out.empty() ? "" : " ") + p.first + "=" + p.second;
	}
	return out;
}

void parseRequestUrl(const std::string& url, const std::string& endpoint, RequestRecord& r)
{
	// Past the scheme and the server.
	size_t at = url.find("://");
	at = at == std::string::npos ? 0 : at + 3;
	const size_t slash = url.find('/', at);
	std::string rest = slash == std::string::npos ? std::string() : url.substr(slash + 1);
	// Past the endpoint (and any doubled slash).
	while (!rest.empty() && rest[0] == '/') {
		rest.erase(0, 1);
	}
	if (!endpoint.empty() && rest.compare(0, endpoint.size(), endpoint) == 0 &&
		(rest.size() == endpoint.size() || rest[endpoint.size()] == '/' || rest[endpoint.size()] == '?')) {
		rest.erase(0, endpoint.size());
		while (!rest.empty() && rest[0] == '/') {
			rest.erase(0, 1);
		}
	}
	const size_t question = rest.find('?');
	r.name = rest.substr(0, question);
	r.kind = requestKindOf(r.name);
	r.query = r.name;
	r.params.clear();
	if (question == std::string::npos) {
		return;
	}
	const std::string query = rest.substr(question + 1);
	std::string kept;
	size_t start = 0;
	while (start <= query.size()) {
		size_t end = query.find('&', start);
		if (end == std::string::npos) {
			end = query.size();
		}
		const std::string pair = query.substr(start, end - start);
		if (!pair.empty()) {
			const size_t eq = pair.find('=');
			const std::string key = percentDecoded(pair.substr(0, eq));
			const std::string value = eq == std::string::npos ? std::string() : percentDecoded(pair.substr(eq + 1));
			if (key != "steam_auth") {
				kept += (kept.empty() ? "" : "&") + pair;
			}
			if (!identityParam(key)) {
				r.params.emplace_back(key, value);
			}
		}
		start = end + 1;
	}
	if (!kept.empty()) {
		r.query += "?" + kept;
	}
}

void setTrafficEndpoint(const std::string& endpoint)
{
	std::string e = endpoint;
	while (!e.empty() && e.front() == '/') {
		e.erase(0, 1);
	}
	while (!e.empty() && e.back() == '/') {
		e.pop_back();
	}
	State& s = state();
	std::lock_guard<std::mutex> guard(s.lock);
	s.endpoint = e;
}

void setTrafficWindow(double seconds)
{
	State& s = state();
	std::lock_guard<std::mutex> guard(s.lock);
	s.window = seconds > 1 ? seconds : 1;
}

double trafficWindow()
{
	State& s = state();
	std::lock_guard<std::mutex> guard(s.lock);
	return s.window;
}

void setRequestObserver(std::function<void(const RequestRecord&)> observer)
{
	State& s = state();
	std::lock_guard<std::mutex> guard(s.lock);
	s.observer = std::move(observer);
}

void recordRequest(const RequestRecord& r)
{
	State& s = state();
	std::function<void(const RequestRecord&)> observer;
	{
		std::lock_guard<std::mutex> guard(s.lock);
		s.session.add(r);
		s.unsaved.add(r);
		s.windowEntries.push_back({r.finishedAt, r.kind, !r.ok(), r.bytesIn, r.bytesOut, r.seconds});
		s.prune(r.finishedAt);
		s.recent.push_back(r);
		while (s.recent.size() > kRecentKept) {
			s.recent.pop_front();
		}
		observer = s.observer;
	}
	if (observer) {
		observer(r);
	}
}

TrafficTotals sessionTraffic()
{
	State& s = state();
	std::lock_guard<std::mutex> guard(s.lock);
	return s.session;
}

double sessionStartedAt()
{
	State& s = state();
	std::lock_guard<std::mutex> guard(s.lock);
	return s.startedAt;
}

TrafficTotals windowTraffic(double& covered)
{
	State& s = state();
	std::lock_guard<std::mutex> guard(s.lock);
	const double now = unixNow();
	s.prune(now);
	TrafficTotals t;
	for (const WindowEntry& e : s.windowEntries) {
		t.requests[static_cast<int>(e.kind)]++;
		t.failed += e.failed ? 1 : 0;
		t.bytesIn += e.bytesIn;
		t.bytesOut += e.bytesOut;
		t.seconds += e.seconds;
	}
	covered = now - s.startedAt < s.window ? now - s.startedAt : s.window;
	return t;
}

std::vector<RequestRecord> recentRequests(size_t n)
{
	State& s = state();
	std::lock_guard<std::mutex> guard(s.lock);
	const size_t from = s.recent.size() > n ? s.recent.size() - n : 0;
	return std::vector<RequestRecord>(s.recent.begin() + static_cast<std::ptrdiff_t>(from), s.recent.end());
}

TrafficTotals takeUnsavedTraffic()
{
	State& s = state();
	std::lock_guard<std::mutex> guard(s.lock);
	TrafficTotals t = s.unsaved;
	s.unsaved = TrafficTotals();
	return t;
}

TrafficTotals peekUnsavedTraffic()
{
	State& s = state();
	std::lock_guard<std::mutex> guard(s.lock);
	return s.unsaved;
}

void returnUnsavedTraffic(const TrafficTotals& t)
{
	State& s = state();
	std::lock_guard<std::mutex> guard(s.lock);
	s.unsaved.add(t);
}

} // namespace gameside

// The game's call (SteamHTMLInterface.cpp, renamed at build time): the
// transfer, then its figures.
extern "C" CURLcode apipp_curl_easy_perform(CURL* curl)
{
	// (On the game's HTTP worker: its log lines held until the answer's
	// callback, game_log.h.)
	gameside::holdGameLog();
	const auto started = std::chrono::steady_clock::now();
	const CURLcode result = curl_easy_perform(curl);
	const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();

	gameside::RequestRecord r;
	r.finishedAt = gameside::unixNow();
	r.seconds = elapsed;
	r.curlCode = static_cast<int>(result);
	char* url = nullptr;
	if (curl_easy_getinfo(curl, CURLINFO_EFFECTIVE_URL, &url) == CURLE_OK && url != nullptr) {
		std::string endpoint;
		{
			gameside::State& s = gameside::state();
			std::lock_guard<std::mutex> guard(s.lock);
			endpoint = s.endpoint;
		}
		gameside::parseRequestUrl(url, endpoint, r);
	}
	long code = 0, headerIn = 0, requestOut = 0;
	double bodyIn = 0, bodyOut = 0;
	curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
	curl_easy_getinfo(curl, CURLINFO_HEADER_SIZE, &headerIn);
	curl_easy_getinfo(curl, CURLINFO_REQUEST_SIZE, &requestOut);
	curl_easy_getinfo(curl, CURLINFO_SIZE_DOWNLOAD, &bodyIn);
	curl_easy_getinfo(curl, CURLINFO_SIZE_UPLOAD, &bodyOut);
	r.httpCode = code;
	r.bytesIn = static_cast<uint64_t>(headerIn > 0 ? headerIn : 0) + static_cast<uint64_t>(bodyIn > 0 ? bodyIn : 0);
	r.bytesOut = static_cast<uint64_t>(requestOut > 0 ? requestOut : 0) + static_cast<uint64_t>(bodyOut > 0 ? bodyOut : 0);
	gameside::recordRequest(r);
	return result;
}
