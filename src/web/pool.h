#pragma once

// Database connections for the requests that query (searches): made when
// none is free, kept for the next request (up to `keep` of them), dropped
// when the server lost them.

#include <memory>
#include <mutex>
#include <utility>
#include <vector>

#include "app/config.h"
#include "db/connection.h"

namespace web {

class Pool {
public:
	Pool(const app::Config& config, size_t keep);
	~Pool();
	Pool(const Pool&) = delete;
	Pool& operator=(const Pool&) = delete;

	// Runs f(connection). A connection the server lost (it restarted, the
	// link dropped) is thrown away and f tried once more on a new one; other
	// errors (db::Error) reach the caller.
	template <typename F>
	auto run(F&& f) -> decltype(f(std::declval<db::Connection&>()))
	{
		threadReady();
		for (int attempt = 0;; attempt++) {
			std::unique_ptr<db::Connection> c = take();
			try {
				auto result = f(*c);
				give(std::move(c));
				return result;
			} catch (const db::Error& e) {
				if (!db::connectionLost(e) || attempt > 0) {
					throw;
				}
			}
		}
	}

private:
	// The client library's per-thread state, once per server thread.
	static void threadReady();
	std::unique_ptr<db::Connection> take();
	void give(std::unique_ptr<db::Connection> c);

	db::ConnectOptions options_;
	size_t keep_;
	std::mutex lock_;
	std::vector<std::unique_ptr<db::Connection>> idle_;
};

} // namespace web
