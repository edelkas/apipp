#include "connection.h"

#include <mysql/mysql.h>

namespace db {

ThreadScope::ThreadScope() { mysql_thread_init(); }

ThreadScope::~ThreadScope() { mysql_thread_end(); }

Connection::Connection() : mysql_(nullptr) {}

Connection::~Connection() { close(); }

void Connection::fail(const std::string& what) const
{
	if (mysql_ == nullptr) {
		throw Error(what);
	}
	throw Error(what + ": " + mysql_error(mysql_), mysql_errno(mysql_));
}

void Connection::connect(const ConnectOptions& o)
{
	close();
	mysql_ = mysql_init(nullptr);
	if (mysql_ == nullptr) {
		throw Error("mysql_init failed");
	}
	mysql_options(mysql_, MYSQL_SET_CHARSET_NAME, "utf8mb4");
	const unsigned int timeout = 10;
	mysql_options(mysql_, MYSQL_OPT_CONNECT_TIMEOUT, &timeout);
	if (mysql_real_connect(mysql_, o.host.c_str(), o.user.c_str(), o.password.c_str(),
			o.database.empty() ? nullptr : o.database.c_str(), static_cast<unsigned int>(o.port),
			o.socket.empty() ? nullptr : o.socket.c_str(), 0) == nullptr) {
		const std::string message = std::string("cannot connect to MySQL at ") +
			(o.socket.empty() ? o.host + ":" + std::to_string(o.port) : o.socket) + " as " + o.user + ": " +
			mysql_error(mysql_);
		const unsigned int code = mysql_errno(mysql_);
		mysql_close(mysql_);
		mysql_ = nullptr;
		throw Error(message, code);
	}
	exec("SET time_zone = '+00:00'");
	exec("SET SESSION sql_mode = 'STRICT_ALL_TABLES,NO_ZERO_IN_DATE,NO_ZERO_DATE,ERROR_FOR_DIVISION_BY_ZERO,"
		"NO_ENGINE_SUBSTITUTION'");
}

void Connection::close()
{
	if (mysql_ != nullptr) {
		mysql_close(mysql_);
		mysql_ = nullptr;
	}
}

uint64_t Connection::exec(const std::string& sql)
{
	if (mysql_ == nullptr) {
		throw Error("not connected to MySQL");
	}
	if (mysql_real_query(mysql_, sql.data(), static_cast<unsigned long>(sql.size())) != 0) {
		fail("MySQL statement failed");
	}
	// A statement may still give a result (SHOW, ...): drop it.
	MYSQL_RES* result = mysql_store_result(mysql_);
	if (result != nullptr) {
		mysql_free_result(result);
		return 0;
	}
	if (mysql_field_count(mysql_) != 0) {
		fail("MySQL result failed");
	}
	return mysql_affected_rows(mysql_);
}

std::vector<Row> Connection::query(const std::string& sql)
{
	if (mysql_ == nullptr) {
		throw Error("not connected to MySQL");
	}
	if (mysql_real_query(mysql_, sql.data(), static_cast<unsigned long>(sql.size())) != 0) {
		fail("MySQL query failed");
	}
	MYSQL_RES* result = mysql_store_result(mysql_);
	std::vector<Row> rows;
	if (result == nullptr) {
		if (mysql_field_count(mysql_) != 0) {
			fail("MySQL result failed");
		}
		return rows;
	}
	const unsigned int columns = mysql_num_fields(result);
	while (MYSQL_ROW r = mysql_fetch_row(result)) {
		const unsigned long* lengths = mysql_fetch_lengths(result);
		Row row(columns);
		for (unsigned int i = 0; i < columns; i++) {
			if (r[i] != nullptr) {
				row[i] = std::string(r[i], lengths[i]);
			}
		}
		rows.push_back(std::move(row));
	}
	mysql_free_result(result);
	return rows;
}

void Connection::each(const std::string& sql, const std::function<void(const char* const* values)>& row)
{
	if (mysql_ == nullptr) {
		throw Error("not connected to MySQL");
	}
	if (mysql_real_query(mysql_, sql.data(), static_cast<unsigned long>(sql.size())) != 0) {
		fail("MySQL query failed");
	}
	MYSQL_RES* result = mysql_use_result(mysql_);
	if (result == nullptr) {
		if (mysql_field_count(mysql_) != 0) {
			fail("MySQL result failed");
		}
		return;
	}
	try {
		while (MYSQL_ROW r = mysql_fetch_row(result)) {
			row(r);
		}
	} catch (...) {
		mysql_free_result(result); // (reads what is left of the result)
		throw;
	}
	// A fetch that stopped on an error (its message kept before the free).
	const unsigned int code = mysql_errno(mysql_);
	const std::string message = code != 0 ? mysql_error(mysql_) : "";
	mysql_free_result(result);
	if (code != 0) {
		throw Error("MySQL result failed: " + message, code);
	}
}

std::string Connection::scalar(const std::string& sql)
{
	const std::vector<Row> rows = query(sql);
	if (rows.empty() || rows[0].empty() || !rows[0][0]) {
		return std::string();
	}
	return *rows[0][0];
}

uint64_t Connection::lastInsertId() const { return mysql_ == nullptr ? 0 : mysql_insert_id(mysql_); }

std::string Connection::quote(const std::string& text) const
{
	if (mysql_ == nullptr) {
		throw Error("not connected to MySQL");
	}
	std::string out(text.size() * 2 + 1, '\0');
	const unsigned long n = mysql_real_escape_string(mysql_, &out[0], text.data(), static_cast<unsigned long>(text.size()));
	out.resize(n);
	return "'" + out + "'";
}

std::string Connection::blob(const std::string& bytes)
{
	static const char kHex[] = "0123456789ABCDEF";
	std::string out;
	out.reserve(bytes.size() * 2 + 3);
	out += "X'";
	for (unsigned char c : bytes) {
		out += kHex[c >> 4];
		out += kHex[c & 15];
	}
	out += "'";
	return out;
}

std::string Connection::identifier(const std::string& name)
{
	std::string out = "`";
	for (char c : name) {
		out += c;
		if (c == '`') {
			out += '`';
		}
	}
	return out + "`";
}

void Connection::rollback()
{
	if (mysql_ != nullptr) {
		mysql_real_query(mysql_, "ROLLBACK", 8);
	}
}

std::string Connection::serverVersion() const { return mysql_ == nullptr ? std::string() : mysql_get_server_info(mysql_); }

std::string Connection::clientVersion() { return mysql_get_client_info(); }

} // namespace db
