#pragma once

namespace rsblsb {
// A stopwatch over the OpSys clock (milliseconds when the scale says so).
// Layout from the three functions. RECON: member names.
class Timer {
public:
	Timer();     // 0x04b46200
	void start(); // 0x04b46210
	void end();   // 0x04b46270
	// Since start(), scaled; 0 without an OpSys. 0x04b462b0
	double getTimeSinceStart() const;

	double startTime = 0; // +0x00
	double endTime = 0;   // +0x08
	double elapsed = 0;   // +0x10 (endTime - startTime) * scale
	double scale = 0;     // +0x18 1 without an OpSys
};
} // namespace rsblsb
