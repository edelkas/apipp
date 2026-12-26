#pragma once

// What a restricted (underage) account may not use. RECON: names; the level
// lists ask about 1.
enum AgeRestrict_Enum {
	AGE_RESTRICT_USER_LEVELS = 1,
};

// Always false in this build. 0x04a948c0
bool isAgeRestricted(AgeRestrict_Enum what);
