#pragma once

// The bar's lists sorted on the server and paged in blocks (the players,
// the userlevels; docs/web.md): their ?sort=NAME&order=asc|desc, and the
// SQL of the order.

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace web {

// A column the list sorts by.
struct SortColumn {
	const char* name;      // ?sort=NAME
	const char* sql;       // its expressions, ", " between them (each gets the direction)
	bool ascendingFirst;   // its order when picked (names: A first; else the most first)
};

struct ListOrder {
	int sort = 0;            // an index in the columns
	bool descending = true;
};

// From ?sort=...&order=... (the last value of each): none, the first
// column descending; a sort alone, its own order. False with `error` for a
// name or order not known.
bool parseListOrder(const std::multimap<std::string, std::string>& params, const std::vector<SortColumn>& columns,
	ListOrder& out, std::string& error);
// "sort=name&order=asc".
std::string listOrderString(const std::vector<SortColumn>& columns, const ListOrder& o);
// "name ASC, id ASC": the column's expressions, then `tie` (none for the
// first column, the list's key) the same way.
std::string listOrderSql(const std::vector<SortColumn>& columns, const ListOrder& o, const std::string& tie);

// An id as the server means it: a 32-bit signed number (4294967295 is -1,
// the author of maps with none).
std::string signedId(uint32_t id);

} // namespace web
