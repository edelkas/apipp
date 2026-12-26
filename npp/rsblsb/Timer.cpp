#include "Timer.h"

#include "OpSys.h"

namespace rsblsb {
Timer::Timer() = default;

void Timer::start()
{
	if (shared::global_opsys == nullptr) {
		scale = 1.0;
		startTime = 0;
	}
	else {
		scale = shared::global_opsys->getTimerFactor();
		startTime = shared::global_opsys->getTimerTime();
	}
	elapsed = 0;
}

void Timer::end()
{
	if (shared::global_opsys == nullptr) {
		endTime = 0;
		elapsed = 0;
		return;
	}
	endTime = shared::global_opsys->getTimerTime();
	elapsed = (endTime - startTime) * scale;
}

double Timer::getTimeSinceStart() const
{
	if (shared::global_opsys == nullptr) {
		return 0;
	}
	return (shared::global_opsys->getTimerTime() - startTime) * scale;
}
} // namespace rsblsb
