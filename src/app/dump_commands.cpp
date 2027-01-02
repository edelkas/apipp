// export / import: the whole database to a dump file and back
// (docs/dump.md). The format (src/dump) knows nothing of MySQL; here MySQL's
// columns become typed values and back.
//
// Import adds what the database lacks and keeps what it has, as the seeding
// commands do: rows are added by primary key and never replaced; a player's
// stored name prevails (a different one in the dump becomes an alias); a
// run's missing server score is filled in. The boards that changed are then
// re-ranked; the new replays are left for `start` or `scores simulate`.

#include "commands.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <map>
#include <set>
#include <utility>

#include "app/log.h"
#include "db/player_stats.h"
#include "db/connection.h"
#include "db/gold.h"
#include "db/players.h"
#include "db/schema.h"
#include "dump/dump.h"
#include "scores/ngine.h"
#include "scores/runs.h"
#include "util/progress.h"

namespace app {

namespace {

const size_t kStatementBytes = 4 << 20; // an INSERT is sent past this
const size_t kStatementRows = 1000;

// Metadata a dump does not bring: the database's own history and state.
bool ownMetadata(const std::string& key)
{
	return key == db::kKeySchemaVersion || key == db::kKeyCreatedAt || key.compare(0, 12, "upgraded_at_") == 0 ||
		key == "pipeline_pid" || key == "pipeline_started_at" || key.compare(0, 7, "import_") == 0 ||
		key.compare(0, 12, "last_import_") == 0;
}

db::ConnectOptions connectOptions(const Config& config)
{
	db::ConnectOptions o;
	o.host = config.database.host;
	o.port = config.database.port;
	o.socket = config.database.socket;
	o.user = config.database.user;
	o.password = config.database.password;
	o.database = config.database.database;
	return o;
}

std::string thousands(uint64_t n)
{
	std::string digits = std::to_string(n), out;
	for (size_t i = 0; i < digits.size(); i++) {
		if (i != 0 && (digits.size() - i) % 3 == 0) {
			out += ',';
		}
		out += digits[i];
	}
	return out;
}

std::string megabytes(uint64_t bytes)
{
	char text[32];
	std::snprintf(text, sizeof text, "%.1f MB", static_cast<double>(bytes) / 1e6);
	return text;
}

double elapsedSince(std::chrono::steady_clock::time_point t)
{
	return std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count();
}

// A table's columns as the database has them, in order.
std::vector<dump::Column> describeTable(db::Connection& c, const std::string& table)
{
	std::vector<dump::Column> columns;
	for (const db::Row& r : c.query("SELECT COLUMN_NAME, DATA_TYPE, COLUMN_TYPE, IS_NULLABLE, COLUMN_KEY FROM "
			"information_schema.COLUMNS WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = " + c.quote(table) +
			" ORDER BY ORDINAL_POSITION")) {
		dump::Column col;
		col.name = r[0].value_or("");
		const std::string type = r[1].value_or("");
		col.declared = r[2].value_or(type);
		col.nullable = r[3].value_or("") == "YES";
		col.key = r[4].value_or("") == "PRI";
		if (type == "tinyint" || type == "smallint" || type == "mediumint" || type == "int" || type == "bigint") {
			col.type = col.declared.find("unsigned") != std::string::npos ? dump::Type::Uint : dump::Type::Int;
		} else if (type == "binary" || type == "varbinary" || type == "tinyblob" || type == "blob" ||
			type == "mediumblob" || type == "longblob") {
			col.type = dump::Type::Bytes;
		} else if (type == "datetime" || type == "timestamp") {
			col.type = dump::Type::DateTime;
		} else if (type == "decimal" || type == "float" || type == "double") {
			col.type = dump::Type::Decimal;
		} else {
			col.type = dump::Type::Text;
		}
		columns.push_back(col);
	}
	return columns;
}

std::string literal(db::Connection& c, dump::Type type, const dump::Value& v)
{
	if (!v) {
		return "NULL";
	}
	switch (type) {
	case dump::Type::Int:
	case dump::Type::Uint:
		return *v; // (decimal digits: the reader made them from varints)
	case dump::Type::Bytes:
		return db::Connection::blob(*v);
	default:
		return c.quote(*v);
	}
}

} // namespace

// -- export ----------------------------------------------------------------------------

int exportDatabase(const Config& config, const std::string& path, bool force)
{
	std::error_code ec;
	if (!force && std::filesystem::exists(path, ec)) {
		APIPP_LOG_ERROR("export: %s exists (--force to replace it)", path.c_str());
		return 1;
	}
	const auto started = std::chrono::steady_clock::now();
	dump::Writer w;
	std::string error;
	try {
		db::Connection c;
		c.connect(connectOptions(config));
		db::requireSchema(c);
		// One consistent view of every table, whatever a running `start` does.
		c.exec("SET SESSION TRANSACTION ISOLATION LEVEL REPEATABLE READ");
		c.exec("START TRANSACTION WITH CONSISTENT SNAPSHOT, READ ONLY");
		const std::vector<std::string> tables = db::tableNames();
		if (!w.open(path, error) ||
			!w.header({{"format", std::to_string(dump::kFormatVersion)},
					{"apipp_version", APIPP_VERSION},
					{"schema_version", std::to_string(db::kSchemaVersion)},
					{"created_at", c.scalar("SELECT DATE_FORMAT(UTC_TIMESTAMP(), '%Y-%m-%d %H:%i:%s')")},
					{"source_engine", "MySQL " + c.serverVersion()},
					{"database", config.database.database},
					{"tables", std::to_string(tables.size())}},
				error)) {
			APIPP_LOG_ERROR("export: %s", error.c_str());
			return 1;
		}
		uint64_t totalRows = 0;
		for (const std::string& name : tables) {
			dump::Table table;
			table.name = name;
			table.columns = describeTable(c, name);
			std::vector<size_t> key;
			bool blobs = false;
			std::string columns;
			for (size_t i = 0; i < table.columns.size(); i++) {
				if (table.columns[i].key) {
					key.push_back(i);
				}
				blobs = blobs || table.columns[i].type == dump::Type::Bytes;
				columns += (i == 0 ? "" : ", ") + db::Connection::identifier(table.columns[i].name);
			}
			if (key.empty()) {
				APIPP_LOG_ERROR("export: table %s has no primary key", name.c_str());
				w.abandon();
				return 1;
			}
			std::string order;
			for (size_t k : key) {
				order += (order.empty() ? "" : ", ") + db::Connection::identifier(table.columns[k].name);
			}
			const double count = std::stod(c.scalar("SELECT COUNT(*) FROM " + db::Connection::identifier(name)));
			if (!w.beginTable(table, error)) {
				APIPP_LOG_ERROR("export: %s", error.c_str());
				return 1;
			}
			// Page by page in key order, each page after the last one's key.
			const size_t page = blobs ? 500 : 5000;
			util::Progress progress(name);
			uint64_t rows = 0;
			std::vector<std::string> last;
			for (;;) {
				std::string where;
				if (!last.empty()) {
					std::string values;
					for (size_t k = 0; k < key.size(); k++) {
						values += (k == 0 ? "" : ", ") + literal(c, table.columns[key[k]].type, last[k]);
					}
					where = " WHERE (" + order + ") > (" + values + ")";
				}
				const std::vector<db::Row> got = c.query("SELECT " + columns + " FROM " + db::Connection::identifier(name) +
					where + " ORDER BY " + order + " LIMIT " + std::to_string(page));
				for (const db::Row& r : got) {
					if (!w.row(r, error)) {
						APIPP_LOG_ERROR("export: %s", error.c_str());
						return 1;
					}
				}
				rows += got.size();
				if (got.size() < page) {
					break;
				}
				last.clear();
				for (size_t k : key) {
					last.push_back(got.back()[k].value_or(""));
				}
				progress.update(count > 0 ? static_cast<double>(rows) / count : 1, thousands(rows) + " rows");
			}
			progress.finish(thousands(rows) + " rows");
			if (!w.endTable(error)) {
				APIPP_LOG_ERROR("export: %s", error.c_str());
				return 1;
			}
			totalRows += rows;
		}
		c.commit();
		if (!w.finish(error)) {
			APIPP_LOG_ERROR("export: %s", error.c_str());
			return 1;
		}
		std::printf("%s: %zu tables, %s rows, %s (schema %d), in %.0f s\n", path.c_str(), tables.size(),
			thousands(totalRows).c_str(), megabytes(w.bytesWritten()).c_str(), db::kSchemaVersion, elapsedSince(started));
		APIPP_LOG_INFO("export: %s: %zu tables, %llu rows, %llu bytes", path.c_str(), tables.size(),
			static_cast<unsigned long long>(totalRows), static_cast<unsigned long long>(w.bytesWritten()));
		return 0;
	} catch (const db::Error& e) {
		APIPP_LOG_ERROR("export: %s", e.what());
		w.abandon();
		return 1;
	}
}

// -- import ----------------------------------------------------------------------------

namespace {

struct Counts {
	uint64_t rows = 0;    // in the dump
	uint64_t added = 0;   // new to the database
	uint64_t kept = 0;    // there already (left as they were)
	uint64_t updated = 0; // there already, completed (a server score, a name, an alias)
	uint64_t skipped = 0; // not taken (the database's own metadata; a row whose board or player is missing)
};

class Importer {
public:
	explicit Importer(db::Connection& c) : c_(c), none_(""), keeper_(c, none_) {}

	// A table of the dump begins: false when it is not taken (unknown here,
	// or without its key columns).
	bool begin(const dump::Table& table)
	{
		table_ = table;
		target_.clear();
		dumpIndex_.clear();
		key_.clear();
		counts_ = Counts();
		const std::vector<std::string> known = db::tableNames();
		if (std::find(known.begin(), known.end(), table.name) == known.end()) {
			std::printf("  %-18s not in this schema: skipped\n", table.name.c_str());
			APIPP_LOG_WARNING("import: table %s is not in schema %d; skipped", table.name.c_str(), db::kSchemaVersion);
			return false;
		}
		// The dump's columns that the table has, by name; the others dropped.
		const std::vector<dump::Column> here = describeTable(c_, table.name);
		for (size_t i = 0; i < table.columns.size(); i++) {
			for (const dump::Column& h : here) {
				if (h.name == table.columns[i].name) {
					target_.push_back(h);
					dumpIndex_.push_back(i);
					if (h.key) {
						key_.push_back(target_.size() - 1);
					}
				}
			}
			if (target_.empty() || target_.back().name != table.columns[i].name) {
				APIPP_LOG_WARNING("import: %s.%s is not in schema %d; dropped", table.name.c_str(),
					table.columns[i].name.c_str(), db::kSchemaVersion);
			}
		}
		size_t keys = 0;
		for (const dump::Column& h : here) {
			keys += h.key ? 1 : 0;
		}
		if (key_.size() != keys) {
			std::printf("  %-18s the dump lacks its key columns: skipped\n", table.name.c_str());
			APIPP_LOG_ERROR("import: %s: the dump lacks its key columns; skipped", table.name.c_str());
			return false;
		}
		return true;
	}

	void rows(const std::vector<dump::Row>& rows)
	{
		// The dump's rows in the table's columns.
		std::vector<dump::Row> mapped;
		mapped.reserve(rows.size());
		for (const dump::Row& r : rows) {
			dump::Row m;
			m.reserve(dumpIndex_.size());
			for (size_t i : dumpIndex_) {
				m.push_back(r[i]);
			}
			mapped.push_back(std::move(m));
		}
		counts_.rows += mapped.size();
		for (size_t i = 0; i < mapped.size(); i += kStatementRows) {
			const std::vector<dump::Row> part(mapped.begin() + static_cast<std::ptrdiff_t>(i),
				mapped.begin() + static_cast<std::ptrdiff_t>(std::min(mapped.size(), i + kStatementRows)));
			db::Transaction t(c_);
			if (table_.name == "metadata") {
				metadataRows(part);
			} else if (table_.name == "players") {
				playerRows(part);
			} else if (table_.name == "aliases") {
				aliasRows(part);
			} else if (scoresBoard() != nullptr) {
				scoreRows(part);
			} else {
				plainRows(part);
			}
			t.commit();
		}
	}

	const Counts& counts() const { return counts_; }

	// After every table: orphans whose userlevel came, failed replays that
	// came, the changed boards re-ranked. Returns the runs left to simulate.
	uint64_t finish()
	{
		attachOrphans();
		uint64_t resolved = 0;
		static const char* const kReplays[] = {"level_replays", "episode_replays", "story_replays"};
		for (int type = 0; type < 3; type++) {
			resolved += c_.exec(std::string("DELETE f FROM failed_replays f JOIN ") + kReplays[type] +
				" r ON r.id = f.id WHERE f.type = " + std::to_string(type));
		}
		if (resolved > 0) {
			std::printf("  %s failed replays came in the dump: out of failed_replays\n", thousands(resolved).c_str());
		}
		for (uint32_t player : blacklisted_) {
			keeper_.refreshPlayer(player);
		}
		util::Progress progress("boards");
		size_t n = 0;
		for (auto it = touched_.begin(); it != touched_.end();) {
			db::Transaction tx(c_);
			for (size_t k = 0; k < 200 && it != touched_.end(); k++, it++, n++) {
				keeper_.refreshBoard(it->first, it->second);
			}
			tx.commit();
			progress.update(static_cast<double>(n) / static_cast<double>(touched_.size()),
				thousands(n) + " of " + thousands(touched_.size()));
		}
		progress.finish(thousands(touched_.size()) + " boards re-ranked");
		uint64_t pending = 0;
		for (scores::Board board : scores::kSimulationOrder) {
			const scores::BoardInfo& b = scores::boardInfo(board);
			pending += std::stoull(c_.scalar(std::string("SELECT COUNT(*) FROM ") + b.replays + " r JOIN " + b.scores +
				" s ON s.id = r.id WHERE " + scores::pendingCondition(board)));
		}
		return pending;
	}

private:
	const scores::BoardInfo* scoresBoard() const
	{
		for (scores::Board board : scores::kSimulationOrder) {
			if (table_.name == scores::boardInfo(board).scores) {
				return &scores::boardInfo(board);
			}
		}
		return nullptr;
	}

	int column(const char* name) const
	{
		for (size_t i = 0; i < target_.size(); i++) {
			if (target_[i].name == name) {
				return static_cast<int>(i);
			}
		}
		return -1;
	}

	std::string keyOf(const dump::Row& r) const
	{
		std::string k;
		for (size_t i : key_) {
			k += r[i].value_or("\x01NULL") + '\x1f';
		}
		return k;
	}

	std::string tuple(const dump::Row& r, const std::vector<size_t>& columns) const
	{
		std::string out;
		for (size_t i : columns) {
			out += (out.empty() ? "" : ",") + literal(c_, target_[i].type, r[i]);
		}
		return columns.size() == 1 ? out : "(" + out + ")";
	}

	std::string names(const std::vector<size_t>& columns) const
	{
		std::string out;
		for (size_t i : columns) {
			out += (out.empty() ? "" : ",") + db::Connection::identifier(target_[i].name);
		}
		return columns.size() == 1 ? out : "(" + out + ")";
	}

	// The keys of these rows that the table has.
	std::set<std::string> existing(const std::vector<dump::Row>& rows) const
	{
		std::set<std::string> have;
		if (rows.empty()) {
			return have;
		}
		std::string list;
		for (const dump::Row& r : rows) {
			list += (list.empty() ? "" : ",") + tuple(r, key_);
		}
		std::string select;
		for (size_t i : key_) {
			select += (select.empty() ? "" : ",") + db::Connection::identifier(target_[i].name);
		}
		for (const db::Row& r : c_.query("SELECT " + select + " FROM " + db::Connection::identifier(table_.name) +
				" WHERE " + names(key_) + " IN (" + list + ")")) {
			std::string k;
			for (const auto& v : r) {
				k += v.value_or("\x01NULL") + '\x1f';
			}
			have.insert(k);
		}
		return have;
	}

	// INSERT IGNORE of the rows (a row whose player or board is missing is
	// ignored); returns how many went in.
	uint64_t insert(const std::vector<dump::Row>& rows)
	{
		std::vector<size_t> all;
		for (size_t i = 0; i < target_.size(); i++) {
			all.push_back(i);
		}
		const std::string head = "INSERT IGNORE INTO " + db::Connection::identifier(table_.name) + " " +
			(all.size() == 1 ? "(" + names(all) + ")" : names(all)) + " VALUES ";
		uint64_t added = 0;
		std::string values;
		for (const dump::Row& r : rows) {
			std::string t = tuple(r, all);
			values += (values.empty() ? "" : ",") + (all.size() == 1 ? "(" + t + ")" : t);
			if (values.size() > kStatementBytes) {
				added += c_.exec(head + values);
				values.clear();
			}
		}
		if (!values.empty()) {
			added += c_.exec(head + values);
		}
		return added;
	}

	// Rows added by key, the existing ones kept.
	void plainRows(const std::vector<dump::Row>& rows)
	{
		const std::set<std::string> have = existing(rows);
		std::vector<dump::Row> fresh;
		for (const dump::Row& r : rows) {
			if (have.count(keyOf(r)) == 0) {
				fresh.push_back(r);
			}
		}
		const uint64_t added = insert(fresh);
		counts_.kept += rows.size() - fresh.size();
		counts_.added += added;
		counts_.skipped += fresh.size() - added;
		if (table_.name == "blacklist" && added > 0) {
			// The newly blacklisted players' boards are re-ranked at the end.
			const int player = column("player_id");
			for (const dump::Row& r : fresh) {
				if (player >= 0 && r[static_cast<size_t>(player)]) {
					blacklisted_.insert(static_cast<uint32_t>(std::stoul(*r[static_cast<size_t>(player)])));
				}
			}
		}
	}

	void metadataRows(const std::vector<dump::Row>& rows)
	{
		const int key = column("key");
		std::vector<dump::Row> taken;
		for (const dump::Row& r : rows) {
			if (key >= 0 && r[static_cast<size_t>(key)] && ownMetadata(*r[static_cast<size_t>(key)])) {
				counts_.skipped++;
			} else {
				taken.push_back(r);
			}
		}
		plainRows(taken);
	}

	// New players as they are; a known player's name by the seeding rule
	// (the stored name prevails, the dump's becomes an alias).
	void playerRows(const std::vector<dump::Row>& rows)
	{
		const int id = column("id"), name = column("name"), cut = column("name_truncated");
		const std::set<std::string> have = existing(rows);
		std::vector<dump::Row> fresh;
		std::vector<db::SeedPlayer> known;
		for (const dump::Row& r : rows) {
			if (have.count(keyOf(r)) == 0) {
				fresh.push_back(r);
				continue;
			}
			const bool whole = cut < 0 || r[static_cast<size_t>(cut)].value_or("0") == "0";
			if (name >= 0 && r[static_cast<size_t>(name)] && whole) {
				known.push_back({static_cast<uint32_t>(std::stoul(*r[static_cast<size_t>(id)])), true,
					*r[static_cast<size_t>(name)]});
			} else {
				counts_.kept++;
			}
		}
		const uint64_t added = insert(fresh);
		counts_.added += added;
		counts_.skipped += fresh.size() - added;
		db::SeedStats stats;
		db::seedNames(c_, known, stats);
		counts_.updated += static_cast<uint64_t>(stats.named + stats.completed + stats.confirmed + stats.aliases);
		counts_.kept += static_cast<uint64_t>(stats.unchanged);
	}

	// Aliases have no key of their own across databases: one is added
	// unless the player has that alias already.
	void aliasRows(const std::vector<dump::Row>& rows)
	{
		const int player = column("player_id"), name = column("name"), when = column("replaced_at");
		if (player < 0 || name < 0) {
			counts_.skipped += rows.size();
			return;
		}
		std::string players;
		for (const dump::Row& r : rows) {
			players += (players.empty() ? "" : ",") + r[static_cast<size_t>(player)].value_or("0");
		}
		std::set<std::pair<std::string, std::string>> have;
		for (const db::Row& r : c_.query("SELECT player_id, CAST(name AS BINARY) FROM aliases WHERE player_id IN (" +
				players + ")")) {
			have.emplace(r[0].value_or(""), r[1].value_or(""));
		}
		std::string values;
		uint64_t fresh = 0;
		for (const dump::Row& r : rows) {
			const auto pair = std::make_pair(r[static_cast<size_t>(player)].value_or(""), r[static_cast<size_t>(name)].value_or(""));
			if (!have.insert(pair).second) {
				counts_.kept++;
				continue;
			}
			fresh++;
			values += (values.empty() ? "(" : ",(") + pair.first + "," + c_.quote(pair.second) + "," +
				(when >= 0 ? literal(c_, dump::Type::DateTime, r[static_cast<size_t>(when)]) : std::string("NULL")) + ")";
		}
		if (!values.empty()) {
			const uint64_t added = c_.exec("INSERT IGNORE INTO aliases (player_id, name, replaced_at) VALUES " + values);
			counts_.added += added;
			counts_.skipped += fresh - added;
		}
	}

	// Runs: new ones added (their boards re-ranked at the end); a known run
	// without a server score takes the dump's.
	void scoreRows(const std::vector<dump::Row>& rows)
	{
		const scores::BoardInfo& b = *scoresBoard();
		const int id = column("id"), board = column(b.column), og = column("og_score");
		std::string ids;
		for (const dump::Row& r : rows) {
			ids += (ids.empty() ? "" : ",") + r[static_cast<size_t>(id)].value_or("0");
		}
		std::map<std::string, bool> have; // id -> has a server score
		for (const db::Row& r : c_.query(std::string("SELECT id, og_score IS NOT NULL FROM ") + b.scores + " WHERE id IN (" +
				ids + ")")) {
			have[r[0].value_or("")] = r[1].value_or("0") == "1";
		}
		std::vector<dump::Row> fresh;
		std::string cases, fill;
		std::set<std::pair<scores::Board, uint32_t>> filled;
		for (const dump::Row& r : rows) {
			const std::string& runId = r[static_cast<size_t>(id)].value_or("");
			auto h = have.find(runId);
			if (h == have.end()) {
				fresh.push_back(r);
				continue;
			}
			if (!h->second && og >= 0 && r[static_cast<size_t>(og)]) {
				cases += " WHEN " + runId + " THEN " + *r[static_cast<size_t>(og)];
				fill += (fill.empty() ? "" : ",") + runId;
				counts_.updated++;
				if (board >= 0 && r[static_cast<size_t>(board)]) {
					touched_.emplace(b.board, static_cast<uint32_t>(std::stoul(*r[static_cast<size_t>(board)])));
				}
			} else {
				counts_.kept++;
			}
		}
		if (!fill.empty()) {
			c_.exec(std::string("UPDATE ") + b.scores + " SET og_score = CASE id" + cases + " END WHERE og_score IS NULL "
				"AND id IN (" + fill + ")");
		}
		const uint64_t added = insert(fresh);
		counts_.added += added;
		counts_.skipped += fresh.size() - added;
		for (const dump::Row& r : fresh) {
			if (board >= 0 && r[static_cast<size_t>(board)]) {
				touched_.emplace(b.board, static_cast<uint32_t>(std::stoul(*r[static_cast<size_t>(board)])));
			}
		}
	}

	// Orphan replays whose userlevel is in the database now: their runs
	// and replays stored (simulated later).
	void attachOrphans()
	{
		uint64_t attached = 0;
		for (const db::Row& row : c_.query("SELECT o.id, o.board_id, o.player_id, o.data FROM orphan_replays o "
				"JOIN userlevels u ON u.id = o.board_id WHERE o.type = 0")) {
			scores::NewRun run;
			run.replayId = static_cast<uint32_t>(std::stoul(*row[0]));
			run.boardId = static_cast<uint32_t>(std::stoul(*row[1]));
			run.playerId = static_cast<uint32_t>(std::stoul(*row[2]));
			run.replay = row[3].value_or("");
			scores::Stats stats;
			keeper_.archive(scores::Board::Userlevel, {run}, stats); // (its own transaction)
			c_.exec("DELETE FROM orphan_replays WHERE type = 0 AND id = " + std::to_string(run.replayId));
			touched_.emplace(scores::Board::Userlevel, run.boardId);
			attached++;
		}
		if (attached > 0) {
			std::printf("  %s orphan replays have their userlevel now: stored\n", thousands(attached).c_str());
		}
	}

	db::Connection& c_;
	const scores::Ngine none_;
	scores::Keeper keeper_;
	dump::Table table_;
	std::vector<dump::Column> target_; // the table's columns that the dump has, in the dump's order
	std::vector<size_t> dumpIndex_;     // ... and where each is in the dump's rows
	std::vector<size_t> key_;           // the key columns among target_
	Counts counts_;
	std::set<std::pair<scores::Board, uint32_t>> touched_;
	std::set<uint32_t> blacklisted_;
};

} // namespace

int importDatabase(const Config& config, const std::string& path)
{
	const auto started = std::chrono::steady_clock::now();
	dump::Reader r;
	std::string error;
	if (!r.open(path, error)) {
		APIPP_LOG_ERROR("import: %s", error.c_str());
		return 1;
	}
	const int schema = std::atoi(r.headerValue("schema_version").c_str());
	if (schema <= 0) {
		APIPP_LOG_ERROR("import: %s has no schema version", path.c_str());
		return 1;
	}
	if (schema > db::kSchemaVersion) {
		APIPP_LOG_ERROR("import: %s is of schema %d, newer than this build's (%d): import it with a newer apipp",
			path.c_str(), schema, db::kSchemaVersion);
		return 1;
	}
	std::printf("%s: database %s, made %s UTC by apipp %s (schema %d%s), %s\n", path.c_str(),
		r.headerValue("database").c_str(), r.headerValue("created_at").c_str(), r.headerValue("apipp_version").c_str(),
		schema, schema < db::kSchemaVersion ? ", older: its tables are read by column name" : "",
		megabytes(r.fileSize()).c_str());
	try {
		db::Connection c;
		c.connect(connectOptions(config));
		db::requireSchema(c);
		// Not while `start` works on the database (and no `start` meanwhile).
		if (c.scalar("SELECT GET_LOCK(" + c.quote(db::pipelineLockName(config.database.database)) + ", 0)") != "1") {
			APIPP_LOG_ERROR("import: `apipp start` keeps the database %s up to date: stop it first",
				config.database.database.c_str());
			return 1;
		}
		const std::string unfinished = db::metadata(c, "import_unfinished");
		if (!unfinished.empty()) {
			std::printf("An import of %s did not finish: its boards may not be ranked (apipp scores refresh).\n",
				unfinished.c_str());
		}
		db::setMetadata(c, "import_unfinished", path);
		Importer importer(c);
		std::printf("  %-18s %12s %12s %12s %12s %12s\n", "", "in the dump", "added", "kept", "completed", "skipped");
		bool taking = false;
		uint64_t added = 0;
		for (;;) {
			dump::Reader::Event e;
			if (!r.next(e, error)) {
				APIPP_LOG_ERROR("import: %s: %s (what came before it is stored)", path.c_str(), error.c_str());
				return 1;
			}
			if (e == dump::Reader::Event::End) {
				break;
			}
			if (e == dump::Reader::Event::Table) {
				taking = importer.begin(r.table());
			} else if (e == dump::Reader::Event::Rows && taking) {
				importer.rows(r.rows());
			} else if (e == dump::Reader::Event::TableEnd && taking) {
				const Counts& n = importer.counts();
				added += n.added;
				std::printf("  %-18s %12s %12s %12s %12s %12s\n", r.table().name.c_str(), thousands(n.rows).c_str(),
					thousands(n.added).c_str(), thousands(n.kept).c_str(), thousands(n.updated).c_str(),
					thousands(n.skipped).c_str());
				APIPP_LOG_INFO("import: %s: %llu rows, %llu added, %llu kept, %llu completed, %llu skipped",
					r.table().name.c_str(), static_cast<unsigned long long>(n.rows), static_cast<unsigned long long>(n.added),
					static_cast<unsigned long long>(n.kept), static_cast<unsigned long long>(n.updated),
					static_cast<unsigned long long>(n.skipped));
			}
		}
		const uint64_t pending = importer.finish();
		// The boards' gold the dump had not (a dump from before schema 9) or
		// those of maps it brought.
		const uint64_t gold = db::fillGold(c, false, true);
		APIPP_LOG_INFO("import: the gold of %llu maps filled", static_cast<unsigned long long>(gold));
		// The players' vanilla scores, first and last seen, from the runs now there.
		db::recountPlayers(c);
		db::deleteMetadata(c, "import_unfinished");
		db::setMetadata(c, "last_import_at", c.scalar("SELECT DATE_FORMAT(UTC_TIMESTAMP(), '%Y-%m-%d %H:%i:%s')"));
		db::setMetadata(c, "last_import_source",
			r.headerValue("database") + " (made " + r.headerValue("created_at") + ", schema " + std::to_string(schema) + ")");
		c.scalar("SELECT RELEASE_LOCK(" + c.quote(db::pipelineLockName(config.database.database)) + ")");
		std::printf("Imported in %.0f s: %s rows added. ", elapsedSince(started), thousands(added).c_str());
		if (pending > 0) {
			std::printf("%s runs with a replay are not simulated: `start` simulates them while idle, or apipp scores "
				"simulate.\n", thousands(pending).c_str());
		} else {
			std::printf("Every run with a replay is simulated.\n");
		}
		APIPP_LOG_INFO("import: %s done, %llu rows added, %llu runs to simulate", path.c_str(),
			static_cast<unsigned long long>(added), static_cast<unsigned long long>(pending));
		return 0;
	} catch (const db::Error& e) {
		APIPP_LOG_ERROR("import: %s", e.what());
		return 1;
	}
}

} // namespace app
