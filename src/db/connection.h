#pragma once

// A thin layer over the MySQL C API (libmysqlclient): one connection, text
// queries, values quoted by the server's rules. Failures throw db::Error
// (the server's message and code), so a command's work reads straight
// through and one catch reports it.

#include <cstdint>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

typedef struct MYSQL MYSQL;

namespace db {

class Error : public std::runtime_error {
public:
	Error(const std::string& message, unsigned int code = 0) : std::runtime_error(message), code_(code) {}
	unsigned int code() const { return code_; }

private:
	unsigned int code_;
};

// A result row: each column's text, or nullopt for NULL.
typedef std::vector<std::optional<std::string>> Row;

struct ConnectOptions {
	std::string host = "127.0.0.1";
	int port = 3306;
	std::string socket;   // a Unix socket or named pipe (optional)
	std::string user;
	std::string password;
	std::string database; // "" to connect without choosing one
};

class Connection {
public:
	Connection();
	~Connection();
	Connection(const Connection&) = delete;
	Connection& operator=(const Connection&) = delete;

	// Connects with utf8mb4, the session in UTC (time_zone +00:00) and
	// strict SQL mode.
	void connect(const ConnectOptions& options);
	void close();

	// A statement without a result; returns the rows it changed.
	uint64_t exec(const std::string& sql);
	// A statement with a result.
	std::vector<Row> query(const std::string& sql);
	// A statement with a large result: `row` is called with each row as it
	// comes from the server, not kept (values as text, NUL-terminated; null
	// for NULL). The connection takes nothing else until it returns.
	void each(const std::string& sql, const std::function<void(const char* const* values)>& row);
	// The first column of the first row ("" for none or NULL).
	std::string scalar(const std::string& sql);
	uint64_t lastInsertId() const;

	// 'text' quoted for the connection's character set.
	std::string quote(const std::string& text) const;
	// Bytes as a hex literal (X'...'; X'' when empty).
	static std::string blob(const std::string& bytes);
	// An identifier in backquotes.
	static std::string identifier(const std::string& name);

	void begin() { exec("START TRANSACTION"); }
	void commit() { exec("COMMIT"); }
	void rollback();

	std::string serverVersion() const;
	static std::string clientVersion();

private:
	[[noreturn]] void fail(const std::string& what) const;
	MYSQL* mysql_;
};

// For a thread that uses a connection made on another thread: the client
// library's per-thread state, set up for its life (mysql_thread_init / _end).
class ThreadScope {
public:
	ThreadScope();
	~ThreadScope();
	ThreadScope(const ThreadScope&) = delete;
	ThreadScope& operator=(const ThreadScope&) = delete;
};

// Whether an error is the connection's (the server gone, the link lost: a
// client error, 2000 and up) rather than one statement's.
inline bool connectionLost(const Error& e) { return e.code() >= 2000 && e.code() < 3000; }

// Rolls back unless committed: a transaction that a throw leaves.
class Transaction {
public:
	explicit Transaction(Connection& c) : c_(c) { c_.begin(); }
	~Transaction()
	{
		if (!done_) {
			c_.rollback();
		}
	}
	void commit()
	{
		c_.commit();
		done_ = true;
	}

private:
	Connection& c_;
	bool done_ = false;
};

} // namespace db
