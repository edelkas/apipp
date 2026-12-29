#pragma once

// What the game's request code sends to the server and gets back, counted.
// The game's SteamHTMLInterface.cpp is built with curl_easy_perform named
// apipp_curl_easy_perform (CMakeLists.txt), which performs the transfer and
// then reads curl's figures for it: the address, the bytes each way (HTTP
// headers and bodies; TLS and TCP overhead are not counted), the time and
// the HTTP status. The game's code itself is unchanged.
//
// The figures are kept three ways: since the process started (the
// session), over a sliding window (for rates), and as a running sum not yet
// written to the database (taken by db::saveTraffic). Thread-safe.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace gameside {

enum class RequestKind { QueryLevels = 0, GetScores, GetReplay, Login, Other };
const int kRequestKinds = 5;

// "query_levels", "get_scores", "get_replay", "login", "other".
const char* requestKindName(RequestKind kind);
// The kind of a request path's last part ("get_scores" ...).
RequestKind requestKindOf(const std::string& name);

struct RequestRecord {
	double finishedAt = 0;   // Unix time, seconds
	double seconds = 0;      // how long it took
	RequestKind kind = RequestKind::Other;
	std::string name;        // the path after the endpoint: "get_scores", "search/levels"
	// The request's own parameters, decoded (not app_id, steam_id, user_id
	// or steam_auth).
	std::vector<std::pair<std::string, std::string>> params;
	// The path and query without the server, the endpoint and steam_auth:
	// "get_scores?app_id=...&steam_id=...&level_id=12&qt=0" (for the log).
	std::string query;
	uint64_t bytesOut = 0;   // the request: headers and body
	uint64_t bytesIn = 0;    // the answer: headers and body
	long httpCode = 0;       // 0: no answer
	int curlCode = 0;        // CURLcode (0: the transfer completed)
	bool ok() const { return curlCode == 0 && httpCode == 200; }
};

struct TrafficTotals {
	uint64_t requests[kRequestKinds] = {0, 0, 0, 0, 0};
	uint64_t failed = 0;     // no answer, or an HTTP status other than 200
	uint64_t bytesIn = 0;
	uint64_t bytesOut = 0;
	double seconds = 0;      // the requests' time, summed
	uint64_t total() const;
	void add(const TrafficTotals& o);
	void add(const RequestRecord& r);
};

// The request's important parameters, briefly: "level 12", "episode 3 qt=1",
// "story 4" (get_replay's qt names the type), "solo page 3" (query_levels,
// with qt unless it is 10, the newest).
std::string describeRequest(const std::string& name, const std::vector<std::pair<std::string, std::string>>& params);

// Splits an address into its name and the parts kept (exposed for tests):
// `endpoint` is the path before the name ("prod/steam").
void parseRequestUrl(const std::string& url, const std::string& endpoint, RequestRecord& r);

// The endpoint the hook strips from addresses (gameside::init sets it).
void setTrafficEndpoint(const std::string& endpoint);

// The window the rates are over (seconds; 300 unless set).
void setTrafficWindow(double seconds);
double trafficWindow();
// Called after each request (on the game's HTTP worker thread): the log.
void setRequestObserver(std::function<void(const RequestRecord&)> observer);

// Since the process started; and when that was (Unix time).
TrafficTotals sessionTraffic();
double sessionStartedAt();
// Over the window; `covered` is the seconds it spans (the window, or less
// in a session younger than it).
TrafficTotals windowTraffic(double& covered);
// The latest requests, oldest first (up to n; 50 are kept).
std::vector<RequestRecord> recentRequests(size_t n);
// What was counted since the last take (for the database); a failed save
// gives it back.
TrafficTotals takeUnsavedTraffic();
TrafficTotals peekUnsavedTraffic();
void returnUnsavedTraffic(const TrafficTotals& t);

// For tests: counts a request as the hook would.
void recordRequest(const RequestRecord& r);

} // namespace gameside
