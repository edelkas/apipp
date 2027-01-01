#include "ngine.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <system_error>

#include <nlohmann/json.hpp>

#include "util/files.h"
#include "util/process.h"

#ifdef _WIN32
#include <process.h>
#define APIPP_GETPID _getpid
#else
#include <unistd.h>
#define APIPP_GETPID getpid
#endif

namespace scores {

namespace {

namespace fs = std::filesystem;

// The editor's level file, which ngine's --level reads: u32 version (6, as
// the game writes), u32 the file's size, the level block.
std::string editorLevelFile(const std::string& block)
{
	std::string file(8, '\0');
	const uint32_t version = 6;
	const uint32_t size = static_cast<uint32_t>(8 + block.size());
	for (int i = 0; i < 4; i++) {
		file[i] = static_cast<char>((version >> (8 * i)) & 0xff);
		file[4 + i] = static_cast<char>((size >> (8 * i)) & 0xff);
	}
	return file + block;
}

// A folder of its own for one run of ngine, removed afterwards.
class TempFolder {
public:
	TempFolder()
	{
		static std::atomic<int> counter(0);
		path_ = fs::temp_directory_path() /
			("apipp-ngine-" + std::to_string(APIPP_GETPID()) + "-" + std::to_string(counter++));
		std::error_code ignored;
		fs::remove_all(path_, ignored);
		fs::create_directories(path_);
	}
	~TempFolder()
	{
		std::error_code ignored;
		fs::remove_all(path_, ignored);
	}
	std::string file(const std::string& name) const { return (path_ / name).string(); }

private:
	fs::path path_;
};

uint32_t u32(const nlohmann::json& j, const char* key)
{
	auto it = j.find(key);
	return it != j.end() && it->is_number() ? it->get<uint32_t>() : 0;
}

} // namespace

int64_t toSixtieths(double seconds) { return static_cast<int64_t>(std::llround(seconds * 60.0)); }

bool Ngine::simulate(const std::vector<std::string>& levelBlocks, const std::vector<std::string>& replays,
	std::vector<SimRun>& runs, std::string& engine, std::string& error) const
{
	runs.assign(replays.size(), SimRun());
	if (replays.empty()) {
		return true;
	}
	TempFolder folder;
	std::vector<std::string> args{program_};
	for (size_t i = 0; i < levelBlocks.size(); i++) {
		const std::string path = folder.file("level" + std::to_string(i) + ".lvl");
		if (!util::writePrivateFile(path, editorLevelFile(levelBlocks[i]))) {
			error = "cannot write " + path;
			return false;
		}
		args.push_back("--level");
		args.push_back(path);
	}
	for (size_t i = 0; i < replays.size(); i++) {
		const std::string path = folder.file("run" + std::to_string(i) + ".z");
		if (!util::writePrivateFile(path, replays[i])) {
			error = "cannot write " + path;
			return false;
		}
		args.push_back("--replay");
		args.push_back(path);
	}
	const std::string output = folder.file("out.json");
	args.push_back("-o");
	args.push_back(output);
	const std::string log = folder.file("ngine.log");
	const int status = util::runProgram(args, log, error);
	if (status < 0) {
		return false;
	}
	std::string text;
	if (status == 2 || !util::readFile(output, text)) {
		std::string messages;
		util::readFile(log, messages);
		if (messages.size() > 300) {
			messages.resize(300);
		}
		error = "ngine failed (status " + std::to_string(status) + ")" + (messages.empty() ? "" : ": " + messages);
		return false;
	}
	nlohmann::json out;
	try {
		out = nlohmann::json::parse(text);
	} catch (const nlohmann::json::exception& e) {
		error = std::string("ngine's output is not JSON: ") + e.what();
		return false;
	}
	engine = "ngine " + out.value("ngine", std::string("?")) + " " + out.value("model", std::string("?"));
	const bool mapValid = out.value("map_valid", false);
	const std::string mapError = out.value("map_error", std::string("the map is not valid"));
	const nlohmann::json& list = out.contains("runs") ? out["runs"] : nlohmann::json::array();
	for (size_t i = 0; i < runs.size(); i++) {
		SimRun& run = runs[i];
		if (!mapValid) {
			run.error = mapError;
			continue;
		}
		if (i >= list.size()) {
			run.error = "ngine gave no result";
			continue;
		}
		const nlohmann::json& r = list[i];
		if (!r.value("replay_valid", false)) {
			run.error = r.value("replay_error", std::string("the replay is not valid"));
			continue;
		}
		if (!r.value("simulation_valid", false)) {
			run.error = r.value("simulation_error", std::string("not simulated"));
			continue;
		}
		run.simulated = true;
		run.status = r.value("status", std::string());
		run.hasScore = r.contains("score") && r["score"].is_number();
		run.score = run.hasScore ? r["score"].get<double>() : 0;
		run.frames = u32(r, "frames");
		run.gold = u32(r, "gold");
		if (r.contains("deaths") && r["deaths"].is_number_integer()) {
			run.deaths = r["deaths"].get<int>();
		}
		if (r.contains("splits")) {
			for (const nlohmann::json& s : r["splits"]) {
				Split split;
				split.status = s.value("status", std::string());
				split.score = s.contains("score") && s["score"].is_number() ? s["score"].get<double>() : 0;
				split.frames = u32(s, "frames");
				split.attemptFrames = s.contains("attempt_frames") ? u32(s, "attempt_frames") : split.frames;
				split.gold = u32(s, "gold");
				run.splits.push_back(split);
			}
		}
	}
	return true;
}

} // namespace scores
