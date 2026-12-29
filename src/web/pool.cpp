#include "pool.h"

namespace web {

Pool::Pool(const app::Config& config, size_t keep) : keep_(keep)
{
	options_.host = config.database.host;
	options_.port = config.database.port;
	options_.socket = config.database.socket;
	options_.user = config.database.user;
	options_.password = config.database.password;
	options_.database = config.database.database;
}

Pool::~Pool() = default;

void Pool::threadReady()
{
	thread_local db::ThreadScope scope;
	(void)scope;
}

std::unique_ptr<db::Connection> Pool::take()
{
	{
		std::lock_guard<std::mutex> l(lock_);
		if (!idle_.empty()) {
			std::unique_ptr<db::Connection> c = std::move(idle_.back());
			idle_.pop_back();
			return c;
		}
	}
	auto c = std::make_unique<db::Connection>();
	c->connect(options_);
	return c;
}

void Pool::give(std::unique_ptr<db::Connection> c)
{
	std::lock_guard<std::mutex> l(lock_);
	if (idle_.size() < keep_) {
		idle_.push_back(std::move(c));
	}
}

} // namespace web
