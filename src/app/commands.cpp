#include "commands.h"

#include <chrono>
#include <cstdio>
#include <thread>

#include <curl/curl.h>
#include <openssl/crypto.h>
#include <toml++/toml.hpp>
#include <zlib.h>

#include "app/log.h"
#include "app/steam_account.h"
#include "db/connection.h"
#include "db/traffic.h"
#include "db/schema.h"
#include "db/players.h"
#include "db/gold.h"
#include "db/userlevels.h"
#include "gameside/gameside.h"
#include "levels/fixture.h"
#include "levels/level_list.h"
#include "util/files.h"
#include "util/progress.h"

extern const char* const apipp_build_time; // build_time.cpp, written at each build

namespace app {

namespace {

const int kNewestSource = 10; // query_levels' qt for the newest levels
const char* const kModeNames[] = {"solo", "coop", "race"};

db::ConnectOptions connectOptions(const Config& config, bool withDatabase)
{
	db::ConnectOptions o;
	o.host = config.database.host;
	o.port = config.database.port;
	o.socket = config.database.socket;
	o.user = config.database.user;
	o.password = config.database.password;
	if (withDatabase) {
		o.database = config.database.database;
	}
	return o;
}

// Connects to the configured database, at the current schema.
void openDatabase(const Config& config, db::Connection& c)
{
	c.connect(connectOptions(config, true));
	db::requireSchema(c);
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

std::string idOrNull(uint32_t id) { return id == levels::kNone ? std::string("NULL") : std::to_string(id); }

// Runs `insert` for rows in batches ("INSERT ... VALUES <rows> AS new ON
// DUPLICATE KEY UPDATE ..."); returns {inserted, updated}.
struct Upserted {
	uint64_t inserted = 0;
	uint64_t updated = 0;
};

void upsert(db::Connection& c, const std::string& head, const std::vector<std::string>& rows, const std::string& tail,
	Upserted& counts, size_t batch = 250)
{
	for (size_t i = 0; i < rows.size(); i += batch) {
		std::string sql = head;
		for (size_t k = i; k < rows.size() && k < i + batch; k++) {
			sql += (k == i ? "" : ",") + rows[k];
		}
		const size_t n = std::min(batch, rows.size() - i);
		// MySQL counts 1 per row inserted, 2 per row changed, 0 per row kept.
		const uint64_t affected = c.exec(sql + tail);
		const uint64_t updated = affected > n ? affected - n : 0;
		counts.updated += updated;
		counts.inserted += affected - 2 * updated;
	}
}

} // namespace

// -- init ------------------------------------------------------------------------------

int initDatabase(const Config& config)
{
	try {
		db::Connection c;
		c.connect(connectOptions(config, false));
		db::createDatabase(c, config.database.database);
		c.exec("USE " + db::Connection::identifier(config.database.database));
		std::string message;
		if (!db::createTables(c, message)) {
			APIPP_LOG_ERROR("init: %s", message.c_str());
			return 1;
		}
		APIPP_LOG_INFO("init: database %s on MySQL %s: %s", config.database.database.c_str(), c.serverVersion().c_str(),
			message.c_str());
		std::printf("Database %s: %s.\n", config.database.database.c_str(), message.c_str());
		return 0;
	} catch (const db::Error& e) {
		APIPP_LOG_ERROR("init: %s", e.what());
		return 1;
	}
}

// -- seed levels ------------------------------------------------------------------------

int seedLevels(const Config& config, const std::string& fixtureFile)
{
	std::string bytes;
	if (fixtureFile.empty()) {
		bytes = levels::builtInFixture();
		if (bytes.empty()) {
			APIPP_LOG_ERROR("seed levels: this build has no levels fixture built in; give --fixture FILE");
			return 1;
		}
	} else if (!util::readFile(fixtureFile, bytes)) {
		APIPP_LOG_ERROR("seed levels: cannot read %s", fixtureFile.c_str());
		return 1;
	}
	levels::Fixture fixture;
	std::string error;
	if (!levels::readFixture(bytes, fixture, error)) {
		APIPP_LOG_ERROR("seed levels: %s", error.c_str());
		return 1;
	}
	const std::string checksum = levels::fixtureChecksum(bytes);
	try {
		db::Connection c;
		openDatabase(config, c);
		db::Transaction t(c);
		std::vector<std::string> rows;
		Upserted stories, episodes, levelRows, maps;

		for (const levels::FixtureStory& s : fixture.stories) {
			rows.push_back("(" + std::to_string(s.id) + "," + c.quote(s.code) + "," + std::to_string(s.mode) + "," +
				std::to_string(s.tab) + ")");
		}
		upsert(c, "INSERT INTO stories (id, code, mode, tab) VALUES ", rows,
			" AS new ON DUPLICATE KEY UPDATE code = new.code, mode = new.mode, tab = new.tab", stories);
		rows.clear();
		for (const levels::FixtureEpisode& e : fixture.episodes) {
			rows.push_back("(" + std::to_string(e.id) + "," + c.quote(e.code) + "," + std::to_string(e.mode) + "," +
				std::to_string(e.tab) + "," + idOrNull(e.storyId) + ")");
		}
		upsert(c, "INSERT INTO episodes (id, code, mode, tab, story_id) VALUES ", rows,
			" AS new ON DUPLICATE KEY UPDATE code = new.code, mode = new.mode, tab = new.tab, story_id = new.story_id",
			episodes);
		rows.clear();
		for (const levels::FixtureLevel& l : fixture.levels) {
			rows.push_back("(" + std::to_string(l.id) + "," + c.quote(l.code) + "," + c.quote(l.name) + "," +
				std::to_string(l.mode) + "," + std::to_string(l.tab) + "," + idOrNull(l.episodeId) + ")");
		}
		upsert(c, "INSERT INTO levels (id, code, name, mode, tab, episode_id) VALUES ", rows,
			" AS new ON DUPLICATE KEY UPDATE code = new.code, name = new.name, mode = new.mode, tab = new.tab, "
			"episode_id = new.episode_id",
			levelRows);
		rows.clear();
		for (const levels::FixtureLevel& l : fixture.levels) {
			rows.push_back("(" + std::to_string(l.id) + "," + db::Connection::blob(l.mapData) + ")");
		}
		upsert(c, "INSERT INTO map_data (id, data) VALUES ", rows, " AS new ON DUPLICATE KEY UPDATE data = new.data", maps,
			100);
		db::fillGold(c, true, false); // (the campaign's: its maps may have changed)

		db::setMetadata(c, db::kKeyLevelsSeededAt, c.scalar("SELECT UTC_TIMESTAMP()"));
		db::setMetadata(c, db::kKeyLevelsFixture, checksum);
		t.commit();

		auto line = [](const char* what, size_t total, const Upserted& u) {
			std::printf("  %-9s %5zu (%llu new, %llu changed)\n", what, total, static_cast<unsigned long long>(u.inserted),
				static_cast<unsigned long long>(u.updated));
		};
		std::printf("Seeded the official campaign from the %s fixture (CRC-32 %s):\n",
			fixtureFile.empty() ? "built-in" : "given", checksum.c_str());
		line("stories", fixture.stories.size(), stories);
		line("episodes", fixture.episodes.size(), episodes);
		line("levels", fixture.levels.size(), levelRows);
		line("map data", fixture.levels.size(), maps);
		APIPP_LOG_INFO("seed levels: %zu stories, %zu episodes, %zu levels (fixture %s); new %llu/%llu/%llu, "
			"changed %llu/%llu/%llu, maps new %llu changed %llu",
			fixture.stories.size(), fixture.episodes.size(), fixture.levels.size(), checksum.c_str(),
			static_cast<unsigned long long>(stories.inserted), static_cast<unsigned long long>(episodes.inserted),
			static_cast<unsigned long long>(levelRows.inserted), static_cast<unsigned long long>(stories.updated),
			static_cast<unsigned long long>(episodes.updated), static_cast<unsigned long long>(levelRows.updated),
			static_cast<unsigned long long>(maps.inserted), static_cast<unsigned long long>(maps.updated));
		return 0;
	} catch (const db::Error& e) {
		APIPP_LOG_ERROR("seed levels: %s", e.what());
		return 1;
	}
}

// -- seed userlevels --------------------------------------------------------------------

namespace {

std::string seedKey(int mode, const char* what)
{
	return std::string("seed_userlevels_") + kModeNames[mode] + "_" + what;
}

// One page of the newest list, retried as [server] says. False when every
// try failed (the reason logged).
bool fetchNewestPage(const Config& config, int mode, int page, levels::LevelList& list)
{
	const int waitMs = (config.server.timeout + 10) * 1000;
	for (int attempt = 0; attempt <= config.server.retries; attempt++) {
		if (attempt > 0) {
			std::this_thread::sleep_for(std::chrono::seconds(config.server.retryDelay));
		}
		const auto started = std::chrono::steady_clock::now();
		const gameside::Answer answer = gameside::queryUserLevels(mode, kNewestSource, 0, 0xffffffffu, page, waitMs);
		const long ms = static_cast<long>(std::chrono::duration_cast<std::chrono::milliseconds>(
			std::chrono::steady_clock::now() - started).count());
		std::string error;
		if (!answer.completed) {
			error = "no answer";
		} else if (answer.transport != 3) {
			error = "the request failed";
		} else if (answer.body == "-1337") {
			error = "not authenticated (-1337)";
		} else if (!levels::parseLevelList(answer.body, list, error)) {
			// (error says how; the body itself is never logged)
		} else if (list.mode != static_cast<uint32_t>(mode) || list.page != page || list.source != kNewestSource) {
			error = "the list is for another mode, page or source";
		} else {
			APIPP_LOG_DEBUG("query_levels %s page %d: %u levels, %zu bytes, %ld ms", kModeNames[mode], page, list.count,
				answer.body.size(), ms);
			return true;
		}
		APIPP_LOG_WARNING("query_levels %s page %d (try %d of %d): %s (%zu bytes, %ld ms)", kModeNames[mode], page,
			attempt + 1, config.server.retries + 1, error.c_str(), answer.body.size(), ms);
	}
	return false;
}

} // namespace

int seedUserlevels(const Config& config, bool restart, int onlyMode)
{
	db::Connection c;
	try {
		openDatabase(config, c);
	} catch (const db::Error& e) {
		APIPP_LOG_ERROR("seed userlevels: %s", e.what());
		return 1;
	}
	SteamAccount account;
	std::string error;
	if (!account.start(config.steam, error)) {
		APIPP_LOG_ERROR("seed userlevels: %s", error.c_str());
		return 1;
	}
	startGameside(config, account);
	int rc = 0;
	try {
		for (int mode = 0; mode < 3 && rc == 0; mode++) {
			if (onlyMode >= 0 && mode != onlyMode) {
				continue;
			}
			if (restart) {
				db::deleteMetadata(c, seedKey(mode, "next_page"));
				db::deleteMetadata(c, seedKey(mode, "max_id"));
				db::deleteMetadata(c, seedKey(mode, "done_at"));
			}
			const std::string doneAt = db::metadata(c, seedKey(mode, "done_at"));
			if (!doneAt.empty()) {
				std::printf("%s: seeded already (%s UTC); --restart seeds again\n", kModeNames[mode], doneAt.c_str());
				continue;
			}
			const std::string next = db::metadata(c, seedKey(mode, "next_page"));
			int page = next.empty() ? 0 : std::atoi(next.c_str());
			const std::string maxText = db::metadata(c, seedKey(mode, "max_id"));
			uint32_t maxId = maxText.empty() ? 0 : static_cast<uint32_t>(std::stoul(maxText));
			if (page > 0) {
				APIPP_LOG_INFO("seed userlevels: %s resumes at page %d", kModeNames[mode], page);
			}

			char label[16];
			std::snprintf(label, sizeof(label), "%-4s", kModeNames[mode]);
			util::Progress progress(label);
			db::PageStats total;
			int pages = 0;
			uint32_t lowest = maxId;
			for (;;) {
				levels::LevelList list;
				if (!fetchNewestPage(config, mode, page, list)) {
					std::fprintf(stderr, "\n");
					APIPP_LOG_ERROR("seed userlevels: %s page %d failed; run again to resume there", kModeNames[mode], page);
					rc = 1;
					break;
				}
				db::Transaction t(c);
				if (list.count == 0) {
					db::setMetadata(c, seedKey(mode, "done_at"), c.scalar("SELECT UTC_TIMESTAMP()"));
					db::deleteMetadata(c, seedKey(mode, "next_page"));
					t.commit();
					break;
				}
				if (maxId == 0) {
					maxId = list.levels.front().id; // newest first
					db::setMetadata(c, seedKey(mode, "max_id"), std::to_string(maxId));
				}
				db::PageStats stats;
				db::storeLevelList(c, list, config.userlevels.firstId, stats);
				db::setMetadata(c, seedKey(mode, "next_page"), std::to_string(page + 1));
				t.commit();

				total.added += stats.added;
				total.changed += stats.changed;
				total.unchanged += stats.unchanged;
				total.skipped += stats.skipped;
				total.mapsAdded += stats.mapsAdded;
				total.names.added += stats.names.added;
				total.names.renamed += stats.names.renamed;
				total.names.completed += stats.names.completed;
				pages++;
				lowest = list.levels.back().id;
				APIPP_LOG_INFO("seed userlevels: %s page %d: ids %u..%u, %d new, %d changed, %d unchanged, %d new players",
					kModeNames[mode], page, list.levels.front().id, lowest, stats.added, stats.changed, stats.unchanged,
					stats.names.added);
				// The ids fall from the newest towards the first userlevel id.
				const double span = maxId > config.userlevels.firstId ? maxId - config.userlevels.firstId : 1;
				progress.update((maxId - lowest) / span, "page " + std::to_string(page) + ", id " + std::to_string(lowest));
				page++;
			}
			if (rc == 0) {
				progress.finish(std::to_string(pages) + " pages, " + thousands(total.added) + " new, " +
					thousands(total.changed) + " changed");
				APIPP_LOG_INFO("seed userlevels: %s done: %d pages, %d new, %d changed, %d unchanged, %d maps, "
					"%d new players, %d renamed, %d names completed",
					kModeNames[mode], pages, total.added, total.changed, total.unchanged, total.mapsAdded,
					total.names.added, total.names.renamed, total.names.completed);
			}
		}
	} catch (const db::Error& e) {
		APIPP_LOG_ERROR("seed userlevels: %s", e.what());
		rc = 1;
	}
	stopGameside();
	account.stop();
	try {
		db::saveTraffic(c);
	} catch (const db::Error& e) {
		APIPP_LOG_WARNING("seed userlevels: the server figures were not saved: %s", e.what());
	}
	if (rc == 0) {
		try {
			std::printf("userlevels: %s in the database\n", thousands(std::stoull(c.scalar("SELECT COUNT(*) FROM userlevels")))
				.c_str());
		} catch (const db::Error&) {
		}
	}
	return rc;
}

// -- blacklist -------------------------------------------------------------------------

int blacklistPlayer(const Config& config, uint32_t playerId, const std::string& reason, bool remove)
{
	try {
		db::Connection c;
		openDatabase(config, c);
		if (remove) {
			const uint64_t removed = c.exec("DELETE FROM blacklist WHERE player_id = " + std::to_string(playerId));
			if (removed == 0) {
				std::printf("Player %u is not blacklisted.\n", playerId);
				return 0;
			}
			const int boards = refreshPlayerBoards(c, playerId);
			std::printf("Player %u is off the blacklist; %d boards re-ranked.\n", playerId, boards);
			APIPP_LOG_INFO("blacklist: player %u removed, %d boards re-ranked", playerId, boards);
			return 0;
		}
		db::Transaction t(c);
		db::ensurePlayer(c, playerId);
		const std::vector<db::Row> was =
			c.query("SELECT `timestamp`, reason FROM blacklist WHERE player_id = " + std::to_string(playerId));
		if (was.empty()) {
			c.exec("INSERT INTO blacklist (player_id, `timestamp`, reason) VALUES (" + std::to_string(playerId) +
				", UTC_TIMESTAMP(), " + c.quote(reason) + ")");
		} else {
			c.exec("UPDATE blacklist SET reason = " + c.quote(reason) + " WHERE player_id = " + std::to_string(playerId));
		}
		t.commit();
		if (was.empty()) {
			const int boards = refreshPlayerBoards(c, playerId);
			std::printf("Player %u blacklisted; %d boards re-ranked.\n", playerId, boards);
			APIPP_LOG_INFO("blacklist: player %u added, %d boards re-ranked", playerId, boards);
		} else {
			std::printf("Player %u was blacklisted already (since %s UTC); reason updated.\n", playerId,
				was[0][0].value_or("?").c_str());
			APIPP_LOG_INFO("blacklist: player %u's reason updated", playerId);
		}
		return 0;
	} catch (const db::Error& e) {
		APIPP_LOG_ERROR("blacklist: %s", e.what());
		return 1;
	}
}

// -- version ---------------------------------------------------------------------------

int printVersion()
{
	std::printf("apipp %s\n", APIPP_VERSION);
	std::string compiler;
#if defined(_MSC_VER)
	compiler = "MSVC " + std::to_string(_MSC_FULL_VER / 10000000) + "." + std::to_string(_MSC_FULL_VER / 100000 % 100) +
		"." + std::to_string(_MSC_FULL_VER % 100000);
#elif defined(__clang__)
	compiler = std::string("clang ") + __clang_version__;
#elif defined(__GNUC__)
	compiler = std::string("GCC ") + __VERSION__;
#endif
#if defined(_WIN64)
	const char* platform = "Windows x64";
#elif defined(_WIN32)
	const char* platform = "Windows x86";
#elif defined(__linux__) && defined(__x86_64__)
	const char* platform = "Linux x86-64";
#else
	const char* platform = "an unknown platform";
#endif
	std::printf("built %s with %s for %s\n", apipp_build_time, compiler.c_str(), platform);
	std::printf("N++ request code: the reconstruction at commit %s (npp/SYNC.md), game version %d\n", APIPP_NPP_COMMIT,
		NPP_GAME_VERSION);
	const std::string& fixture = levels::builtInFixture();
	levels::Fixture f;
	std::string error;
	if (!fixture.empty() && levels::readFixture(fixture, f, error)) {
		std::printf("database schema %d; levels fixture built in: %zu stories, %zu episodes, %zu levels (CRC-32 %s)\n",
			db::kSchemaVersion, f.stories.size(), f.episodes.size(), f.levels.size(),
			levels::fixtureChecksum(fixture).c_str());
	} else {
		std::printf("database schema %d; no levels fixture built in\n", db::kSchemaVersion);
	}
	const curl_version_info_data* curl = curl_version_info(CURLVERSION_NOW);
	std::printf("libraries: MySQL client %s, %s, libcurl %s (%s), zlib %s, toml++ %d.%d.%d\n",
		db::Connection::clientVersion().c_str(), OpenSSL_version(OPENSSL_VERSION), curl->version,
		curl->ssl_version != nullptr ? curl->ssl_version : "no TLS", zlibVersion(), TOML_LIB_MAJOR, TOML_LIB_MINOR,
		TOML_LIB_PATCH);
	return 0;
}

// -- fixture build ---------------------------------------------------------------------

int buildLevelsFixture(const std::string& levelsDir, const std::string& out)
{
	levels::Fixture fixture;
	std::string error;
	if (!levels::buildFixture(levelsDir, fixture, error)) {
		std::fprintf(stderr, "apipp: %s\n", error.c_str());
		return 1;
	}
	const std::string bytes = levels::writeFixture(fixture);
	// Read back, as seed levels will.
	levels::Fixture check;
	if (!levels::readFixture(bytes, check, error) || check.levels.size() != fixture.levels.size()) {
		std::fprintf(stderr, "apipp: the fixture does not read back: %s\n", error.c_str());
		return 1;
	}
	FILE* f = std::fopen(out.c_str(), "wb");
	if (f == nullptr || std::fwrite(bytes.data(), 1, bytes.size(), f) != bytes.size() || std::fclose(f) != 0) {
		std::fprintf(stderr, "apipp: cannot write %s\n", out.c_str());
		return 1;
	}
	size_t perMode[3] = {0, 0, 0};
	for (const levels::FixtureLevel& l : fixture.levels) {
		perMode[l.mode]++;
	}
	std::printf("%s: %zu stories, %zu episodes, %zu levels (%zu solo, %zu co-op, %zu race), %zu bytes, CRC-32 %s\n",
		out.c_str(), fixture.stories.size(), fixture.episodes.size(), fixture.levels.size(), perMode[0], perMode[1],
		perMode[2], bytes.size(), levels::fixtureChecksum(bytes).c_str());
	return 0;
}

} // namespace app
