#pragma once

namespace HeadbandType {
// RECON: values 0 and 15 draw no headband (tickHeadbands, thinkAwaitingDeath);
// 1..11 unlock by UserProfile::isHeadbandUnlocked's conditions.
enum Enum {
	NONE = 0,
};
} // namespace HeadbandType
