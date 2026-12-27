#pragma once

#include <string>

namespace util {

// A progress bar on stderr, redrawn in place on a terminal; elsewhere (a
// pipe, a file) a plain line every `every` updates.
class Progress {
public:
	explicit Progress(std::string label, int every = 10);
	// fraction in [0, 1]; detail: what is shown after the bar.
	void update(double fraction, const std::string& detail);
	// The last line, kept.
	void finish(const std::string& detail);

private:
	void draw(double fraction, const std::string& detail, bool last);

	std::string label_;
	int every_;
	int updates_ = 0;
	bool terminal_;
	size_t lastWidth_ = 0;
};

} // namespace util
