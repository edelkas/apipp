#pragma once

namespace rsblsb {

// 2D vector of doubles, the simulator's basic type.
// RECON: the binary passes and returns DVector2 by invisible reference
// (Itanium ABI), so the class is non-trivial for calls: it has a user-declared
// copy constructor or destructor. The copy constructor below reproduces that.
struct DVector2 {
	double x;
	double y;

	DVector2() : x(0.0), y(0.0) {}
	DVector2(double x, double y) : x(x), y(y) {}
	DVector2(const DVector2& other) : x(other.x), y(other.y) {}
	DVector2& operator=(const DVector2& other) {
		x = other.x;
		y = other.y;
		return *this;
	}
};

} // namespace rsblsb
