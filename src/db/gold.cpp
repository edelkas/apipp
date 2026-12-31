#include "gold.h"

#include <vector>

#include "db/connection.h"
#include "levels/map.h"

namespace db {

namespace {

const int kGoldType = 2; // the entity counts' gold (levels/map.cpp)
const size_t kPerUpdate = 1000;

// Sets `table`.gold from map_data for the rows `where` picks, a batch at a
// time; returns how many were read.
uint64_t fillFromMaps(Connection& c, const char* table, const std::string& where)
{
	uint64_t read = 0;
	uint64_t after = 0;
	bool first = true;
	for (;;) {
		// A batch of ids, then their maps (in id order, so the batches go on
		// from the last id).
		const std::vector<Row> rows = c.query(std::string("SELECT t.id, m.data FROM ") + table +
			" t LEFT JOIN map_data m ON m.id = t.id WHERE " + where + (first ? "" : " AND t.id > " + std::to_string(after)) +
			" ORDER BY t.id LIMIT " + std::to_string(kPerUpdate));
		if (rows.empty()) {
			return read;
		}
		first = false;
		std::string cases, ids;
		for (const Row& r : rows) {
			const std::string& id = *r[0];
			after = std::stoull(id);
			const std::optional<uint32_t> gold = r[1] ? goldOfMap(*r[1]) : std::nullopt;
			cases += " WHEN " + id + " THEN " + (gold ? std::to_string(*gold) : std::string("NULL"));
			ids += (ids.empty() ? "" : ",") + id;
			read++;
		}
		c.exec(std::string("UPDATE ") + table + " SET gold = CASE id" + cases + " END WHERE id IN (" + ids + ")");
		if (rows.size() < kPerUpdate) {
			return read;
		}
	}
}

} // namespace

std::optional<uint32_t> goldOfMap(const std::string& zlib)
{
	std::string block, error;
	if (!levels::inflateMap(zlib, block, error)) {
		return std::nullopt;
	}
	return levels::entityCounts(block)[kGoldType];
}

uint64_t fillGold(Connection& c, bool all, bool userlevels)
{
	// (A NULL gold with no map stays NULL: read again each time, which
	// costs only the boards without a map.)
	const std::string where = all ? "TRUE" : "t.gold IS NULL";
	uint64_t read = fillFromMaps(c, "levels", where);
	if (userlevels) {
		read += fillFromMaps(c, "userlevels", where);
	}
	// Sums: NULL when a part has none.
	c.exec("UPDATE episodes e LEFT JOIN (SELECT episode_id, SUM(gold) g, COUNT(*) - COUNT(gold) missing FROM levels"
		" WHERE episode_id IS NOT NULL GROUP BY episode_id) x ON x.episode_id = e.id"
		" SET e.gold = IF(x.missing = 0, x.g, NULL)");
	c.exec("UPDATE stories s LEFT JOIN (SELECT story_id, SUM(gold) g, COUNT(*) - COUNT(gold) missing FROM episodes"
		" WHERE story_id IS NOT NULL GROUP BY story_id) x ON x.story_id = s.id"
		" SET s.gold = IF(x.missing = 0, x.g, NULL)");
	return read;
}

void fillUserlevelGold(Connection& c, const std::string& ids)
{
	if (!ids.empty()) {
		fillFromMaps(c, "userlevels", "t.id IN (" + ids + ")");
	}
}

} // namespace db
