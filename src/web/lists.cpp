#include "lists.h"

#include <cstdint>

namespace web {

namespace {

std::string lastValue(const std::multimap<std::string, std::string>& params, const char* key)
{
	std::string v;
	auto range = params.equal_range(key);
	for (auto it = range.first; it != range.second; ++it) {
		v = it->second;
	}
	return v;
}

} // namespace

bool parseListOrder(const std::multimap<std::string, std::string>& params, const std::vector<SortColumn>& columns,
	ListOrder& out, std::string& error)
{
	out = ListOrder();
	error.clear();
	const std::string sort = lastValue(params, "sort"), order = lastValue(params, "order");
	if (!sort.empty()) {
		out.sort = -1;
		for (size_t i = 0; i < columns.size(); i++) {
			if (sort == columns[i].name) {
				out.sort = static_cast<int>(i);
			}
		}
		if (out.sort < 0) {
			error = "The list sorts by ";
			for (size_t i = 0; i < columns.size(); i++) {
				error += std::string(i == 0 ? "" : i + 1 == columns.size() ? " or " : ", ") + columns[i].name;
			}
			error += ".";
			out.sort = 0;
			return false;
		}
		out.descending = !columns[static_cast<size_t>(out.sort)].ascendingFirst;
	}
	if (!order.empty()) {
		if (order != "asc" && order != "desc") {
			error = "The order is asc or desc.";
			return false;
		}
		out.descending = order == "desc";
	}
	return true;
}

std::string listOrderString(const std::vector<SortColumn>& columns, const ListOrder& o)
{
	return std::string("sort=") + columns[static_cast<size_t>(o.sort)].name + "&order=" + (o.descending ? "desc" : "asc");
}

std::string listOrderSql(const std::vector<SortColumn>& columns, const ListOrder& o, const std::string& tie)
{
	const std::string dir = o.descending ? " DESC" : " ASC";
	std::string sql;
	const std::string exprs = columns[static_cast<size_t>(o.sort)].sql;
	size_t at = 0;
	while (true) {
		const size_t comma = exprs.find(", ", at);
		sql += (sql.empty() ? "" : ", ") + exprs.substr(at, comma == std::string::npos ? std::string::npos : comma - at) + dir;
		if (comma == std::string::npos) {
			break;
		}
		at = comma + 2;
	}
	return o.sort == 0 || tie.empty() ? sql : sql + ", " + tie + dir;
}

std::string signedId(uint32_t id) { return std::to_string(static_cast<int32_t>(id)); }

} // namespace web
