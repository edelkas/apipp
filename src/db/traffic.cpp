#include "traffic.h"

#include <cstdlib>
#include <string>

namespace db {

namespace {

// server_requests_<kind>; server_failed, server_bytes_in, server_bytes_out,
// server_request_ms; server_traffic_since.
std::string requestsKey(int kind)
{
	return std::string("server_requests_") + gameside::requestKindName(static_cast<gameside::RequestKind>(kind));
}

const char* const kFailed = "server_failed";
const char* const kBytesIn = "server_bytes_in";
const char* const kBytesOut = "server_bytes_out";
const char* const kMs = "server_request_ms";
const char* const kSince = "server_traffic_since";

} // namespace

gameside::TrafficTotals saveTraffic(Connection& c)
{
	const gameside::TrafficTotals t = gameside::takeUnsavedTraffic();
	if (t.total() == 0) {
		return t;
	}
	std::string rows;
	auto add = [&](const std::string& key, uint64_t n) {
		rows += (rows.empty() ? "(" : ",(") + c.quote(key) + ",'" + std::to_string(n) + "')";
	};
	for (int k = 0; k < gameside::kRequestKinds; k++) {
		add(requestsKey(k), t.requests[k]);
	}
	add(kFailed, t.failed);
	add(kBytesIn, t.bytesIn);
	add(kBytesOut, t.bytesOut);
	add(kMs, static_cast<uint64_t>(t.seconds * 1000 + 0.5));
	try {
		c.exec("INSERT INTO metadata (`key`, `value`) VALUES " + rows +
			" AS new ON DUPLICATE KEY UPDATE `value` = CAST(CAST(metadata.`value` AS UNSIGNED) + "
			"CAST(new.`value` AS UNSIGNED) AS CHAR)");
		c.exec(std::string("INSERT IGNORE INTO metadata (`key`, `value`) VALUES ('") + kSince +
			"', DATE_FORMAT(UTC_TIMESTAMP(), '%Y-%m-%d %H:%i:%s'))");
	} catch (const Error&) {
		gameside::returnUnsavedTraffic(t);
		throw;
	}
	return t;
}

gameside::TrafficTotals savedTraffic(Connection& c, std::string& since)
{
	gameside::TrafficTotals t;
	since.clear();
	for (const Row& r : c.query("SELECT `key`, `value` FROM metadata WHERE `key` LIKE 'server\\_%'")) {
		if (!r[0] || !r[1]) {
			continue;
		}
		const std::string& key = *r[0];
		const uint64_t n = std::strtoull(r[1]->c_str(), nullptr, 10);
		for (int k = 0; k < gameside::kRequestKinds; k++) {
			if (key == requestsKey(k)) {
				t.requests[k] = n;
			}
		}
		if (key == kFailed) {
			t.failed = n;
		} else if (key == kBytesIn) {
			t.bytesIn = n;
		} else if (key == kBytesOut) {
			t.bytesOut = n;
		} else if (key == kMs) {
			t.seconds = static_cast<double>(n) / 1000;
		} else if (key == kSince) {
			since = *r[1];
		}
	}
	return t;
}

} // namespace db
