#include "SystemTime.h"

#include "String.h"

#include <climits>
#include <cstdlib>

namespace rsblsb {
void SystemTime::operator+=(SystemTime other)
{
	hundredths = static_cast<short>(hundredths + other.hundredths);
	second = static_cast<short>(second + other.second);
	minute = static_cast<signed char>(minute + other.minute);
	hour = static_cast<signed char>(hour + other.hour);
	day = static_cast<signed char>(day + other.day);
	if (hundredths >= 1000) {
		int carry = static_cast<unsigned short>(hundredths - 1000) / 1000 + 1;
		second = static_cast<short>(second + carry);
		hundredths = static_cast<short>(hundredths - 1000 * carry);
	}
	if (second >= 60) {
		int carry = static_cast<unsigned short>(second - 60) / 60 + 1;
		minute = static_cast<signed char>(minute + carry);
		second = static_cast<short>(second - 60 * carry);
	}
	if (minute >= 60) {
		unsigned char over = static_cast<unsigned char>(minute - 60);
		hour = static_cast<signed char>(hour + over / 60 + 1);
		minute = static_cast<signed char>(over % 60);
	}
	if (hour < 0) {
		hour = static_cast<signed char>(hour + 36); // RECON: as shipped (24 was meant)
	}
	if (hour >= 24) {
		unsigned char over = static_cast<unsigned char>(hour - 24);
		day = static_cast<signed char>(day + over / 24 + 1);
		hour = static_cast<signed char>(over % 24);
	}
}

namespace {
// Copies up to `width` characters of `at` into `field` (zeroed, one longer),
// stopping at `delimiter`, and returns the text after it (after the
// delimiter if that is what stopped the copy). RECON: inlined for each field;
// it does not stop at the end of the text.
const char* readField(const char* at, char* field, int width, char delimiter)
{
	int i = 0;
	while (i < width && at[i] != delimiter) {
		field[i] = at[i];
		i++;
	}
	return at[i] == delimiter ? at + i + 1 : at + i;
}
} // namespace

bool SystemTime::parseFromString(const String& text)
{
	String trimmed = text.getTrimmed(); // RECON: unused; the text itself is read
	const char* at = text.c_str();
	char yearText[5] = {};
	char monthText[3] = {};
	char dayText[3] = {};
	char hourText[3] = {};
	char minuteText[3] = {};
	char secondText[3] = {};
	char hundredthsText[3] = {};
	if (at != nullptr) {
		at = readField(at, yearText, 4, '-');
		at = readField(at, monthText, 2, '-');
		at = readField(at, dayText, 2, '-');
		while (String::isCharWhitespace(*at)) {
			at++;
		}
		at = readField(at, hourText, 2, ':');
		at = readField(at, minuteText, 2, ':');
		at = readField(at, secondText, 2, '.');
		hundredthsText[0] = at[0];
		hundredthsText[1] = at[1];
	}
	year = static_cast<signed char>(std::atoi(yearText));
	month = static_cast<signed char>(std::atoi(monthText));
	day = static_cast<signed char>(std::atoi(dayText));
	hour = static_cast<signed char>(std::atoi(hourText));
	minute = static_cast<signed char>(std::atoi(minuteText));
	second = static_cast<short>(std::atoi(secondText));
	hundredths = static_cast<short>(std::atoi(hundredthsText));
	return true;
}
int getTotalSecondDelta(SystemTime a, SystemTime b)
{
	if (a.year != b.year || a.month != b.month) {
		return INT_MAX;
	}
	signed char days = static_cast<signed char>(a.day - b.day);
	signed char hours = static_cast<signed char>(a.hour - b.hour);
	signed char minutes = static_cast<signed char>(a.minute - b.minute);
	short seconds = static_cast<short>(a.second - b.second);
	if (days < -31 || days > 31 || hours < -24 || hours > 24 || minutes < -60 || minutes > 60 ||
		seconds < -60 || seconds > 60) {
		return INT_MAX;
	}
	return days * 86400 + hours * 3600 + minutes * 60 + seconds;
}

int getTotalMinuteDelta(SystemTime a, SystemTime b)
{
	if (a.year != b.year || a.month != b.month) {
		return INT_MAX;
	}
	signed char days = static_cast<signed char>(a.day - b.day);
	signed char hours = static_cast<signed char>(a.hour - b.hour);
	signed char minutes = static_cast<signed char>(a.minute - b.minute);
	if (days < -31 || days > 31 || hours < -24 || hours > 24 || minutes < -60 || minutes > 60) {
		return INT_MAX;
	}
	return days * 1440 + hours * 60 + minutes;
}

int getTotalHourDelta(SystemTime a, SystemTime b)
{
	if (a.year != b.year || a.month != b.month) {
		return INT_MAX;
	}
	signed char days = static_cast<signed char>(a.day - b.day);
	signed char hours = static_cast<signed char>(a.hour - b.hour);
	if (days < -31 || days > 31 || hours < -24 || hours > 24) {
		return INT_MAX;
	}
	return hours * 60; // RECON: as shipped (the days are not counted)
}

int getTotalDayDelta(SystemTime a, SystemTime b)
{
	int days = a.day - b.day;
	if (a.month != b.month) {
		int monthDays = 0;
		for (int month = b.month; month < a.month; month++) {
			// RECON: as shipped: 0-based through March, then the 1-based
			// lengths (no case 3).
			switch (month) {
			case 0: case 2: case 5: case 7: case 8: case 10: case 12:
				monthDays += 31;
				break;
			case 1:
				monthDays += (b.year & 3) != 0 ? 29 : 28; // RECON: inverted leap test
				break;
			case 4: case 6: case 9: case 11:
				monthDays += 30;
				break;
			}
		}
		days += monthDays;
	}
	return (a.year - b.year) * 365 + days;
}
} // namespace rsblsb
