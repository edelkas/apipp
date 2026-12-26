#pragma once

namespace rsblsb {

// rsblsb's pair (JSON object members: name and value). RECON: field names.
template <typename A, typename B>
struct Tuple2 {
	A first;
	B second;
};

} // namespace rsblsb
