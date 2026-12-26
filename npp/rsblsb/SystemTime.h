#pragma once

#include "../NppVersion.h"

namespace rsblsb {
class String;

// A wall-clock time from OpSys::getSystemTime. RECON: field names;
// String::append(SystemTime) prints "%04d-%02d-%02d %02d:%02d:%02d.%02d"
// from them in this order.
struct SystemTime {
	short year;           // +0x00
	signed char month;    // +0x02
	signed char day;      // +0x03
	signed char hour;     // +0x04
	signed char minute;   // +0x05
	short second;         // +0x06
	short hundredths;     // +0x08 read with movsx (String::append, 0x04af1940)

	// Adds the day, hour, minute, second and hundredths fields (not the
	// year or month) and carries up to the day. RECON: hundredths carry at
	// 1000 (they are milliseconds here, as in PlayerStat), a negative hour
	// gets 36 added, and the day never carries. 0x04a947c0
	void operator+=(SystemTime other);
	// Reads "YYYY-MM-DD hh:mm:ss.cc" (each field up to its width or its
	// delimiter) and returns true. No callers. RECON: the year is stored
	// as atoi's low byte, sign-extended (2015 gives -33); the fields read
	// past the text's end when it is short. 0x04b45730
	bool parseFromString(const String& text);
};
// 10 bytes, passed in two registers (HighScoreCache stores exactly 10).
NPP_LAYOUT_ASSERT(sizeof(SystemTime) == 10, "SystemTime size");

// a - b in whole seconds (hundredths ignored), or 0x7fffffff when the two are
// not comparable: another year or month, or a day, hour, minute or second
// difference out of range (each field difference wraps to its own width).
int getTotalSecondDelta(SystemTime a, SystemTime b); // 0x04b45bc0
// The same in whole minutes: the seconds are neither counted nor checked.
int getTotalMinuteDelta(SystemTime a, SystemTime b); // 0x04b45b10
// RECON: named for hours, but the hour difference times 60, or 0x7fffffff
// as above (another year or month; a day difference out of -31..31, which
// is not counted; an hour difference out of -24..24). Used by the editor's
// "published ... ago" text. 0x04b459e0
int getTotalHourDelta(SystemTime a, SystemTime b);
// (a.year - b.year) * 365 + (a.day - b.day), plus the lengths of the
// months from b's up to a's when a's is later. RECON, as shipped: month
// index 3 counts 0 days and 4 counts 30, 5 counts 31 (the 0-based table is
// off from April on, see the .cpp), and February has 29 days in years not
// divisible by 4, 28 in the others. 0x04b45a50
int getTotalDayDelta(SystemTime a, SystemTime b);
} // namespace rsblsb
