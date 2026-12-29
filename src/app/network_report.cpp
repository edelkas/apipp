#include "network_report.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>

namespace app {

namespace {

enum class Style { Plain, Bold, Dim, Name, Good, Bad, Soon, Head };

const char* escape(Style s)
{
	switch (s) {
	case Style::Plain:
		return "";
	case Style::Bold:
		return "\x1b[1m";
	case Style::Dim:
		return "\x1b[2m";
	case Style::Name:
		return "\x1b[36m"; // cyan
	case Style::Good:
		return "\x1b[32m"; // green
	case Style::Bad:
		return "\x1b[31m"; // red
	case Style::Soon:
		return "\x1b[33m"; // yellow
	case Style::Head:
		return "\x1b[1;34m"; // bold blue
	}
	return "";
}

// A line of styled pieces, cut at the width.
class Line {
public:
	Line& add(const std::string& text, Style style = Style::Plain)
	{
		pieces_.push_back({text, style});
		return *this;
	}
	// Pads the text so far to `column` characters.
	Line& to(size_t column)
	{
		const size_t n = length();
		if (n < column) {
			add(std::string(column - n, ' '));
		}
		return *this;
	}
	size_t length() const
	{
		size_t n = 0;
		for (const auto& p : pieces_) {
			n += p.first.size();
		}
		return n;
	}
	std::string render(bool color, size_t width) const
	{
		std::string out;
		size_t n = 0;
		for (const auto& p : pieces_) {
			if (n >= width) {
				break;
			}
			const std::string text = p.first.substr(0, width - n);
			n += text.size();
			if (color && p.second != Style::Plain) {
				out += std::string(escape(p.second)) + text + "\x1b[0m";
			} else {
				out += text;
			}
		}
		return out;
	}

private:
	std::vector<std::pair<std::string, Style>> pieces_;
};

std::string format(const char* f, double v)
{
	char text[64];
	std::snprintf(text, sizeof text, f, v);
	return text;
}

// Right-aligned in `width`.
std::string right(const std::string& s, size_t width)
{
	return s.size() >= width ? s : std::string(width - s.size(), ' ') + s;
}

std::string rate(double perSecond)
{
	if (perSecond == 0) {
		return "0";
	}
	return format(perSecond >= 100 ? "%.0f" : perSecond >= 1 ? "%.2f" : "%.3f", perSecond);
}

std::string clock(double when, bool fraction)
{
	const std::time_t t = static_cast<std::time_t>(std::floor(when));
	std::tm tm{};
#ifdef _WIN32
	gmtime_s(&tm, &t);
#else
	gmtime_r(&t, &tm);
#endif
	char text[32];
	std::snprintf(text, sizeof text, "%02d:%02d:%02d", tm.tm_hour, tm.tm_min, tm.tm_sec);
	std::string out = text;
	if (fraction) {
		out += format(".%01.0f", std::floor((when - std::floor(when)) * 10));
	}
	return out;
}

std::string dateTime(double when)
{
	const std::time_t t = static_cast<std::time_t>(when);
	std::tm tm{};
#ifdef _WIN32
	gmtime_s(&tm, &t);
#else
	gmtime_r(&t, &tm);
#endif
	char text[32];
	std::strftime(text, sizeof text, "%Y-%m-%d %H:%M:%S", &tm);
	return text;
}

std::string duration(double s)
{
	if (s < 60) {
		return format("%.0f s", s);
	}
	// The larger unit, and the smaller one unless it is 0.
	auto two = [](double big, const char* bigUnit, double small, const char* smallUnit) {
		return format("%.0f ", big) + bigUnit + (small >= 1 ? format(" %.0f ", small) + smallUnit : std::string());
	};
	if (s < 3600) {
		return two(std::floor(s / 60), "min", std::fmod(std::floor(s), 60), "s");
	}
	if (s < 86400) {
		return two(std::floor(s / 3600), "h", std::fmod(std::floor(s / 60), 60), "min");
	}
	return two(std::floor(s / 86400), "d", std::fmod(std::floor(s / 3600), 24), "h");
}

} // namespace

std::string thousandsOf(uint64_t n)
{
	std::string digits = std::to_string(n);
	std::string out;
	for (size_t i = 0; i < digits.size(); i++) {
		if (i > 0 && (digits.size() - i) % 3 == 0) {
			out += ',';
		}
		out += digits[i];
	}
	return out;
}

std::string bytesText(double bytes)
{
	if (bytes < 1000) {
		return format("%.0f B", bytes);
	}
	static const char* const kUnits[] = {"kB", "MB", "GB", "TB"};
	double v = bytes / 1000;
	int u = 0;
	while (v >= 1000 && u < 3) {
		v /= 1000;
		u++;
	}
	return format(v >= 100 ? "%.0f" : v >= 10 ? "%.1f" : "%.2f", v) + " " + kUnits[u];
}

std::vector<std::string> networkReport(const NetworkFigures& f, bool color, int width)
{
	const size_t w = static_cast<size_t>(width > 20 ? width - 1 : 19);
	std::vector<Line> lines;
	const size_t c1 = 16, cw = 14; // the label column, then each figure column
	const double sessionAge = std::max(1.0, f.now - f.sessionStartedAt);
	const double windowAge = std::max(1.0, f.windowCovered);

	{
		Line l;
		l.add("Server requests", Style::Head).to(c1);
		l.add(right("database", cw), Style::Bold).add(right("session", cw), Style::Bold);
		l.add(right("per second", cw), Style::Bold);
		l.add(" (last " + duration(f.windowSeconds) + ")", Style::Dim);
		lines.push_back(l);
	}
	auto row = [&](const std::string& label, const std::string& a, const std::string& b, const std::string& c,
		Style style = Style::Plain) {
		Line l;
		l.add("  " + label, style == Style::Plain ? Style::Name : style).to(c1);
		l.add(right(a, cw)).add(right(b, cw)).add(right(c, cw));
		lines.push_back(l);
	};
	const gameside::RequestKind kinds[] = {gameside::RequestKind::GetScores, gameside::RequestKind::GetReplay,
		gameside::RequestKind::QueryLevels, gameside::RequestKind::Login, gameside::RequestKind::Other};
	for (gameside::RequestKind k : kinds) {
		const int i = static_cast<int>(k);
		const bool always = k == gameside::RequestKind::GetScores || k == gameside::RequestKind::GetReplay ||
			k == gameside::RequestKind::QueryLevels;
		if (!always && f.lifetime.requests[i] == 0 && f.session.requests[i] == 0) {
			continue;
		}
		row(gameside::requestKindName(k), thousandsOf(f.lifetime.requests[i]), thousandsOf(f.session.requests[i]),
			rate(static_cast<double>(f.window.requests[i]) / windowAge));
	}
	row("total", thousandsOf(f.lifetime.total()), thousandsOf(f.session.total()),
		rate(static_cast<double>(f.window.total()) / windowAge), Style::Bold);
	{
		Line l;
		const bool bad = f.window.failed > 0;
		l.add("  failed", f.session.failed > 0 ? Style::Bad : Style::Name).to(c1);
		l.add(right(thousandsOf(f.lifetime.failed), cw)).add(right(thousandsOf(f.session.failed), cw));
		l.add(right(rate(static_cast<double>(f.window.failed) / windowAge), cw), bad ? Style::Bad : Style::Plain);
		lines.push_back(l);
	}
	row("received", bytesText(static_cast<double>(f.lifetime.bytesIn)), bytesText(static_cast<double>(f.session.bytesIn)),
		bytesText(static_cast<double>(f.window.bytesIn) / windowAge) + "/s");
	row("sent", bytesText(static_cast<double>(f.lifetime.bytesOut)), bytesText(static_cast<double>(f.session.bytesOut)),
		bytesText(static_cast<double>(f.window.bytesOut) / windowAge) + "/s");
	auto average = [](const gameside::TrafficTotals& t) {
		return t.total() == 0 ? std::string("-") : format("%.3f s", t.seconds / static_cast<double>(t.total()));
	};
	row("request time", average(f.lifetime), average(f.session), average(f.window));
	{
		Line l;
		l.add("  waiting", Style::Name).to(c1);
		l.add(right("", cw)).add(right(format("%.0f%%", 100 * std::min(1.0, f.session.seconds / sessionAge)), cw));
		l.add(right(format("%.0f%%", 100 * std::min(1.0, f.window.seconds / windowAge)), cw));
		l.add("  of the time on the server", Style::Dim);
		lines.push_back(l);
	}
	lines.push_back(Line());

	{
		Line l;
		l.add("Since ", Style::Dim);
		l.add(f.lifetimeSince.empty() ? std::string("(no figures saved yet)") : f.lifetimeSince + " UTC");
		l.add(" (database); ", Style::Dim);
		l.add(duration(f.now - f.sessionStartedAt));
		l.add(" (session, from " + dateTime(f.sessionStartedAt) + " UTC)", Style::Dim);
		lines.push_back(l);
	}
	{
		const pipeline::Status& s = f.status;
		Line l;
		l.add("Pipeline: ", Style::Dim);
		if (s.pausedFor > 0) {
			l.add("paused " + format("%.0f s", s.pausedFor) + " after failures", Style::Bad);
		} else if (!s.inFlight.empty()) {
			l.add("a request out (" + s.inFlight + ", " + format("%.1f s", s.inFlightFor) + ")");
		} else {
			l.add("idle");
		}
		l.add("; " + thousandsOf(s.queued) + " answers to store", s.queued > 100 ? Style::Soon : Style::Plain);
		if (s.skipped + s.replaysFailed > 0) {
			l.add("; " + thousandsOf(s.skipped) + " passed over (" + thousandsOf(s.replaysFailed) + " replays noted)",
				Style::Bad);
		}
		lines.push_back(l);
		static const char* const kTypes[] = {"level", "episode", "story"};
		Line r;
		r.add("Replays next: ", Style::Dim);
		for (int k = 0; k < 3; k++) {
			r.add(std::string(k == 0 ? "" : ", ") + kTypes[k] + " ");
			if (static_cast<int64_t>(s.replayNext[k]) > s.replayMax[k]) {
				r.add("caught up at " + thousandsOf(s.replayNext[k]), Style::Good);
			} else {
				r.add(thousandsOf(s.replayNext[k]) + " of " + thousandsOf(static_cast<uint64_t>(s.replayMax[k])));
			}
		}
		lines.push_back(r);
	}
	lines.push_back(Line());

	lines.push_back(Line().add("Last requests", Style::Head).add("  (UTC)", Style::Dim));
	if (f.recent.empty()) {
		lines.push_back(Line().add("  none yet", Style::Dim));
	}
	for (const gameside::RequestRecord& r : f.recent) {
		Line l;
		l.add("  " + clock(r.finishedAt - r.seconds, true), Style::Dim).add("  ");
		l.add(r.name, Style::Name).to(30);
		l.add(gameside::describeRequest(r.name, r.params)).to(58);
		if (r.curlCode != 0) {
			l.add("no answer", Style::Bad);
		} else {
			l.add(std::to_string(r.httpCode), r.httpCode == 200 ? Style::Good : Style::Bad);
		}
		l.add(right(bytesText(static_cast<double>(r.bytesIn)), 10)).add(right(format("%.0f ms", r.seconds * 1000), 9));
		lines.push_back(l);
	}
	lines.push_back(Line().add("Next requests", Style::Head).add("  (estimated)", Style::Dim));
	if (f.next.empty()) {
		lines.push_back(Line().add("  none scheduled", Style::Dim));
	}
	for (const pipeline::Upcoming& u : f.next) {
		Line l;
		const double in = u.at - f.now;
		l.add("  " + clock(u.at, true), Style::Dim).add("  ");
		l.add(u.name, Style::Name).to(30);
		l.add(u.params).to(58);
		l.add(in < 0.05 ? std::string("now") : "in " + format(in < 10 ? "%.1f s" : "%.0f s", in), Style::Soon);
		l.add("  " + u.task, Style::Dim);
		lines.push_back(l);
	}
	lines.push_back(Line());
	if (f.live) {
		lines.push_back(Line().add("Refreshed every " + format(f.refresh < 1 ? "%.1f" : "%.0f", f.refresh) +
			" s; press any key for the prompt.", Style::Dim));
	} else {
		lines.push_back(Line().add("(Printed once: the output is not a terminal that redraws.)", Style::Dim));
	}

	std::vector<std::string> out;
	for (const Line& l : lines) {
		out.push_back(l.render(color, w));
	}
	return out;
}

} // namespace app
