#pragma once

// The replays of runs just archived (docs/pipeline.md): get_scores finds a
// new run with no replay; its replay is asked for before the sweep's next
// id, so that new highscores are simulated and ranked within minutes
// instead of when the sweep reaches them. A queue in the order the runs
// came, each id once, at most `limit` (the rest wait for the sweep); the
// processor adds, the fetcher takes, and the processor saves it with the
// cursors (metadata, a TEXT: 5,000 items fit), so that a restart keeps it.
// Thread-safe.

#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace pipeline {

class FreshReplays {
public:
	typedef std::pair<int, uint64_t> Item; // the server's type (0 level and userlevel, 1 episode, 2 story), the id

	explicit FreshReplays(size_t limit = 5000) : limit_(limit) {}

	// Adds the items not queued yet while there is room; returns how many.
	size_t add(const std::vector<Item>& items);
	// The first item; false when there is none.
	bool front(Item& item) const;
	// Takes `item` out (asked for, or archived already, or passed over).
	void drop(const Item& item);
	size_t size() const;
	// The first n, for the report.
	std::vector<Item> head(size_t n) const;
	void clear();
	// As text, "type:id,type:id" (for metadata), and read back (what does
	// not read is left out); changes() counts the changes, so that it is
	// saved only when it changed.
	std::string save() const;
	void load(const std::string& text);
	uint64_t changes() const;

private:
	size_t limit_;
	uint64_t changes_ = 0;
	mutable std::mutex lock_;
	std::deque<Item> queue_;
	std::set<Item> queued_;
};

// Whether the userlevel boards' pick number `pick` (from 1) goes to one of
// the newest userlevels: every `every`th (0: none).
inline bool newestTurn(uint64_t pick, int every) { return every > 0 && pick % static_cast<uint64_t>(every) == 0; }

} // namespace pipeline
