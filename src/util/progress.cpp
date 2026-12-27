#include "progress.h"

#include <cstdio>

#include "files.h"

namespace util {

Progress::Progress(std::string label, int every) : label_(std::move(label)), every_(every), terminal_(isTerminal(2)) {}

void Progress::draw(double fraction, const std::string& detail, bool last)
{
	if (fraction < 0) {
		fraction = 0;
	} else if (fraction > 1) {
		fraction = 1;
	}
	const int width = 30;
	const int filled = static_cast<int>(fraction * width + 0.5);
	std::string line = label_ + " [" + std::string(filled, '#') + std::string(width - filled, '-') + "] ";
	char percent[16];
	std::snprintf(percent, sizeof(percent), "%5.1f%%", fraction * 100);
	line += percent;
	if (!detail.empty()) {
		line += "  " + detail;
	}
	if (terminal_) {
		// Pad over what the last draw left.
		const size_t length = line.size();
		if (length < lastWidth_) {
			line += std::string(lastWidth_ - length, ' ');
		}
		lastWidth_ = length;
		std::fprintf(stderr, "\r%s%s", line.c_str(), last ? "\n" : "");
	} else {
		std::fprintf(stderr, "%s\n", line.c_str());
	}
	std::fflush(stderr);
}

void Progress::update(double fraction, const std::string& detail)
{
	if (terminal_ || updates_++ % every_ == 0) {
		draw(fraction, detail, false);
	}
}

void Progress::finish(const std::string& detail) { draw(1, detail, true); }

} // namespace util
