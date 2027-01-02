#include "userlevels.h"

#include <map>
#include <set>

#include "app/log.h"
#include "db/gold.h"
#include "db/player_stats.h"
#include "util/utf8.h"

namespace db {

namespace {

struct Stored {
	std::string name;
	int mode = 0;
	uint32_t playerId = 0;
	int64_t favCount = 0;
	std::string timestamp;
};

std::string idList(const std::vector<const levels::ListedLevel*>& levels)
{
	std::string out;
	for (const levels::ListedLevel* l : levels) {
		out += (out.empty() ? "" : ",") + std::to_string(l->id);
	}
	return out;
}

} // namespace

void storeLevelList(Connection& c, const levels::LevelList& list, unsigned int firstId, PageStats& stats)
{
	std::vector<const levels::ListedLevel*> page;
	std::set<uint32_t> seenIds;
	std::vector<SeenName> names;
	for (const levels::ListedLevel& l : list.levels) {
		if (l.id < firstId) {
			stats.skipped++;
			continue;
		}
		if (!seenIds.insert(l.id).second) {
			continue; // listed twice
		}
		if (l.mode != static_cast<int>(list.mode)) {
			APIPP_LOG_WARNING("userlevel %u: its header says mode %d, its list mode %u", l.id, l.mode, list.mode);
		}
		page.push_back(&l);
		SeenName n;
		n.playerId = l.authorId;
		n.raw = l.authorName;
		n.fromLevelList = true;
		names.push_back(n);
	}
	if (page.empty()) {
		return;
	}
	// The authors first: userlevels refer to them.
	recordNames(c, names, stats.names);

	const std::string ids = idList(page);
	std::map<uint32_t, Stored> stored;
	for (const Row& r : c.query("SELECT id, name, mode, player_id, fav_count, `timestamp` FROM userlevels WHERE id IN (" +
			ids + ")")) {
		Stored& s = stored[static_cast<uint32_t>(std::stoul(*r[0]))];
		s.name = r[1].value_or(std::string());
		s.mode = std::stoi(r[2].value_or("0"));
		s.playerId = static_cast<uint32_t>(std::stoul(r[3].value_or("0")));
		s.favCount = std::stoll(r[4].value_or("0"));
		s.timestamp = r[5].value_or(std::string());
	}

	std::string inserts;
	std::set<uint32_t> authors; // (their maps counted again below)
	for (const levels::ListedLevel* l : page) {
		const std::string name = util::cleanUtf8(l->title, l->titleFull);
		const int mode = static_cast<int>(list.mode);
		const int64_t favs = l->favCount < 0 ? 0 : l->favCount;
		auto it = stored.find(l->id);
		if (it == stored.end()) {
			inserts += std::string(inserts.empty() ? "" : ",") + "(" + std::to_string(l->id) + ", " + c.quote(name) +
				", " + std::to_string(mode) + ", " + std::to_string(l->authorId) + ", " + std::to_string(favs) + ", " +
				c.quote(l->published) + ", UTC_TIMESTAMP())";
			authors.insert(l->authorId);
			stats.added++;
			continue;
		}
		const Stored& s = it->second;
		if (s.name == name && s.mode == mode && s.playerId == l->authorId && s.favCount == favs &&
			s.timestamp == l->published) {
			stats.unchanged++;
			continue;
		}
		c.exec("UPDATE userlevels SET name = " + c.quote(name) + ", mode = " + std::to_string(mode) +
			", player_id = " + std::to_string(l->authorId) + ", fav_count = " + std::to_string(favs) +
			", `timestamp` = " + c.quote(l->published) + ", updated_at = UTC_TIMESTAMP() WHERE id = " +
			std::to_string(l->id));
		if (s.playerId != l->authorId || s.timestamp != l->published) {
			authors.insert(s.playerId);
			authors.insert(l->authorId);
		}
		stats.changed++;
	}
	if (!inserts.empty()) {
		c.exec("INSERT INTO userlevels (id, name, mode, player_id, fav_count, `timestamp`, updated_at) VALUES " + inserts);
	}
	notePlayerMaps(c, authors);

	// Map data for the levels that have none yet (a published level's map
	// does not change).
	std::set<uint32_t> haveMap;
	for (const Row& r : c.query("SELECT id FROM map_data WHERE id IN (" + ids + ")")) {
		haveMap.insert(static_cast<uint32_t>(std::stoul(*r[0])));
	}
	std::string maps, added;
	for (const levels::ListedLevel* l : page) {
		if (haveMap.count(l->id) == 0) {
			maps += std::string(maps.empty() ? "" : ",") + "(" + std::to_string(l->id) + ", " +
				Connection::blob(l->mapData) + ")";
			added += (added.empty() ? "" : ",") + std::to_string(l->id);
			stats.mapsAdded++;
		}
	}
	if (!maps.empty()) {
		c.exec("INSERT INTO map_data (id, data) VALUES " + maps);
		fillUserlevelGold(c, added); // (the rankings' most possible gold)
	}
}

} // namespace db
