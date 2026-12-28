#include "players.h"

#include <map>
#include <set>
#include <utility>

#include "util/utf8.h"

namespace db {

namespace {

const size_t kLevelListNameBytes = 16;

struct Known {
	bool exists = false;
	bool hasName = false;
	std::string name;
	bool truncated = false;
};

std::string idList(const std::vector<uint32_t>& ids)
{
	std::string out;
	for (uint32_t id : ids) {
		out += (out.empty() ? "" : ",") + std::to_string(id);
	}
	return out;
}

} // namespace

NameDecision decideName(bool hasName, const std::string& current, bool currentTruncated, const SeenName& seen)
{
	NameDecision d;
	// A level list's field holds 16 bytes: a name that fills it may be cut.
	const bool cut = seen.fromLevelList && seen.raw.size() >= kLevelListNameBytes;
	const std::string name = util::cleanUtf8(seen.raw, cut);
	if (name.empty()) {
		return d; // nothing to go by
	}
	if (!hasName) {
		d.change = true;
		d.name = name;
		d.truncated = cut;
		return d;
	}
	if (cut) {
		// The start of a name: no change if what we have starts the same
		// (whole or cut, it is the same name as far as this shows).
		if (util::startsWith(current, name)) {
			return d;
		}
		d.change = true;
		d.archive = true;
		d.name = name;
		d.truncated = true;
		return d;
	}
	// A whole name.
	if (current == name) {
		if (currentTruncated) {
			d.change = true; // it was whole after all
			d.name = name;
		}
		return d;
	}
	if (currentTruncated && util::startsWith(name, current)) {
		d.change = true; // the whole of the name we had cut: not a new name
		d.name = name;
		return d;
	}
	d.change = true;
	d.archive = true;
	d.name = name;
	return d;
}

void ensurePlayer(Connection& c, uint32_t playerId)
{
	c.exec("INSERT IGNORE INTO players (id) VALUES (" + std::to_string(playerId) + ")");
}

void recordNames(Connection& c, const std::vector<SeenName>& seen, NameStats& stats)
{
	if (seen.empty()) {
		return;
	}
	std::map<uint32_t, Known> known;
	std::vector<uint32_t> ids;
	for (const SeenName& s : seen) {
		if (known.emplace(s.playerId, Known()).second) {
			ids.push_back(s.playerId);
		}
	}
	for (const Row& r : c.query("SELECT id, name, name_truncated FROM players WHERE id IN (" + idList(ids) + ")")) {
		Known& k = known[static_cast<uint32_t>(std::stoul(*r[0]))];
		k.exists = true;
		k.hasName = r[1].has_value();
		k.name = r[1].value_or(std::string());
		k.truncated = r[2].value_or("0") != "0";
	}

	// New players in one statement; then the names, in the order seen.
	std::string inserts;
	for (uint32_t id : ids) {
		if (!known[id].exists) {
			inserts += (inserts.empty() ? "" : ",") + ("(" + std::to_string(id) + ")");
			stats.added++;
		}
	}
	if (!inserts.empty()) {
		c.exec("INSERT INTO players (id) VALUES " + inserts);
	}
	for (const SeenName& s : seen) {
		Known& k = known[s.playerId];
		const NameDecision d = decideName(k.hasName, k.name, k.truncated, s);
		if (!d.change) {
			continue;
		}
		if (d.archive) {
			c.exec("INSERT INTO aliases (player_id, name, replaced_at) VALUES (" + std::to_string(s.playerId) + ", " +
				c.quote(k.name) + ", UTC_TIMESTAMP())");
			stats.renamed++;
		} else if (!k.hasName) {
			stats.named++;
		} else if (k.name != d.name) {
			stats.completed++;
		}
		c.exec("UPDATE players SET name = " + c.quote(d.name) + ", name_truncated = " + (d.truncated ? "TRUE" : "FALSE") +
			" WHERE id = " + std::to_string(s.playerId));
		k.hasName = true;
		k.name = d.name;
		k.truncated = d.truncated;
	}
}

// -- seed players ----------------------------------------------------------------------

SeedAction decideSeedName(bool exists, bool hasName, const std::string& current, bool currentTruncated,
	bool fixtureNamed, const std::string& fixtureName, bool aliasKnown)
{
	if (!fixtureNamed || fixtureName.empty()) {
		return exists ? SeedAction::None : SeedAction::Insert;
	}
	if (!exists) {
		return SeedAction::Insert;
	}
	if (!hasName) {
		return SeedAction::SetName;
	}
	if (current == fixtureName) {
		return currentTruncated ? SeedAction::Confirm : SeedAction::None;
	}
	if (currentTruncated && util::startsWith(fixtureName, current)) {
		return SeedAction::Complete;
	}
	return aliasKnown ? SeedAction::None : SeedAction::Alias;
}

void seedNames(Connection& c, const std::vector<SeedPlayer>& players, SeedStats& stats)
{
	if (players.empty()) {
		return;
	}
	std::vector<uint32_t> ids;
	for (const SeedPlayer& p : players) {
		ids.push_back(p.id);
	}
	std::map<uint32_t, Known> known;
	for (const Row& r : c.query("SELECT id, name, name_truncated FROM players WHERE id IN (" + idList(ids) + ")")) {
		Known& k = known[static_cast<uint32_t>(std::stoul(*r[0]))];
		k.exists = true;
		k.hasName = r[1].has_value();
		k.name = r[1].value_or(std::string());
		k.truncated = r[2].value_or("0") != "0";
	}
	// The aliases, compared byte for byte (the column's collation would
	// ignore case and accents).
	std::set<std::pair<uint32_t, std::string>> aliases;
	for (const Row& r : c.query("SELECT player_id, CAST(name AS BINARY) FROM aliases WHERE player_id IN (" + idList(ids) +
			")")) {
		aliases.emplace(static_cast<uint32_t>(std::stoul(*r[0])), r[1].value_or(std::string()));
	}
	std::string inserts;
	for (const SeedPlayer& p : players) {
		const std::string name = p.named ? util::cleanUtf8(p.name, false) : std::string();
		Known& k = known[p.id];
		const SeedAction a = decideSeedName(k.exists, k.hasName, k.name, k.truncated, p.named, name,
			aliases.count(std::make_pair(p.id, name)) != 0);
		const std::string id = std::to_string(p.id);
		switch (a) {
		case SeedAction::None:
			stats.unchanged++;
			break;
		case SeedAction::Insert:
			inserts += (inserts.empty() ? "(" : ",(") + id + "," + (name.empty() ? "NULL" : c.quote(name)) + ",FALSE)";
			stats.added++;
			k.exists = true;
			k.hasName = !name.empty();
			k.name = name;
			break;
		case SeedAction::SetName:
		case SeedAction::Complete:
		case SeedAction::Confirm:
			c.exec("UPDATE players SET name = " + c.quote(name) + ", name_truncated = FALSE WHERE id = " + id);
			(a == SeedAction::SetName ? stats.named : a == SeedAction::Complete ? stats.completed : stats.confirmed)++;
			k.hasName = true;
			k.name = name;
			k.truncated = false;
			break;
		case SeedAction::Alias:
			c.exec("INSERT INTO aliases (player_id, name, replaced_at) VALUES (" + id + ", " + c.quote(name) + ", NULL)");
			aliases.emplace(p.id, name);
			stats.aliases++;
			break;
		}
	}
	if (!inserts.empty()) {
		c.exec("INSERT INTO players (id, name, name_truncated) VALUES " + inserts);
	}
}

} // namespace db
