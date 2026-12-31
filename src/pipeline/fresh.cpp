#include "fresh.h"

#include <algorithm>

namespace pipeline {

size_t FreshReplays::add(const std::vector<Item>& items)
{
	std::lock_guard<std::mutex> guard(lock_);
	size_t added = 0;
	for (const Item& item : items) {
		if (queue_.size() >= limit_) {
			break;
		}
		if (queued_.insert(item).second) {
			queue_.push_back(item);
			added++;
		}
	}
	changes_ += added > 0 ? 1 : 0;
	return added;
}

bool FreshReplays::front(Item& item) const
{
	std::lock_guard<std::mutex> guard(lock_);
	if (queue_.empty()) {
		return false;
	}
	item = queue_.front();
	return true;
}

void FreshReplays::drop(const Item& item)
{
	std::lock_guard<std::mutex> guard(lock_);
	if (queued_.erase(item) == 0) {
		return;
	}
	// Nearly always the first (the fetcher takes them in order).
	const auto it = std::find(queue_.begin(), queue_.end(), item);
	if (it != queue_.end()) {
		queue_.erase(it);
	}
	changes_++;
}

size_t FreshReplays::size() const
{
	std::lock_guard<std::mutex> guard(lock_);
	return queue_.size();
}

std::vector<FreshReplays::Item> FreshReplays::head(size_t n) const
{
	std::lock_guard<std::mutex> guard(lock_);
	return std::vector<Item>(queue_.begin(), queue_.begin() + static_cast<std::ptrdiff_t>(std::min(n, queue_.size())));
}

void FreshReplays::clear()
{
	std::lock_guard<std::mutex> guard(lock_);
	queue_.clear();
	queued_.clear();
	changes_++;
}

std::string FreshReplays::save() const
{
	std::lock_guard<std::mutex> guard(lock_);
	std::string out;
	for (const Item& item : queue_) {
		out += (out.empty() ? "" : ",") + std::to_string(item.first) + ":" + std::to_string(item.second);
	}
	return out;
}

void FreshReplays::load(const std::string& text)
{
	std::vector<Item> items;
	size_t at = 0;
	while (at < text.size()) {
		const size_t end = std::min(text.find(',', at), text.size());
		const std::string part = text.substr(at, end - at);
		at = end + 1;
		const size_t colon = part.find(':');
		if (colon != 1 || part.size() < 3 || part[0] < '0' || part[0] > '2' ||
			part.find_first_not_of("0123456789", 2) != std::string::npos || part.size() > 22) {
			continue;
		}
		items.emplace_back(part[0] - '0', std::stoull(part.substr(2)));
	}
	clear();
	add(items);
}

uint64_t FreshReplays::changes() const
{
	std::lock_guard<std::mutex> guard(lock_);
	return changes_;
}

} // namespace pipeline
