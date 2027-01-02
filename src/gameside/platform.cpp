// The game-side collaborators of the request code, for a program without
// the game: the svars it reads (the game's baked values, or the settings'),
// a zeroed NPPCache with only the profile head (user id and name), a clock
// and sleep for rsblsb (OpSys), and a driver that sends one request at a
// time and waits for the game's callback.
#include "gameside.h"
#include "board.h"
#include "traffic.h"
#include "game_log.h"

#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <mutex>
#include <thread>

#include <steam/steam_api.h>

#include "game/NPPCache.h"
#include "game/UserProfile.h"
#include "net/NPPServerInterface.h"
#include "net/SteamHTMLInterface.h"
#include "physics/external.h"
#include "rsblsb/File.h"
#include "rsblsb/OpSys.h"
#include "rsblsb/Svars.h"

// -- the platform ---------------------------------------------------------------

namespace {

class ApippOpSys : public rsblsb::OpSys {
public:
	bool init() override { return true; }
	void startup() override {}
	void shutdown() override {}
	void endFrame() override {}
	void sleep(float seconds) override
	{
		std::this_thread::sleep_for(std::chrono::duration<double>(seconds > 0 ? seconds : 0));
	}
	void usleep(unsigned int microseconds) override
	{
		std::this_thread::sleep_for(std::chrono::microseconds(microseconds));
	}
	void openDialogBox(const char*, ...) override {}
	void openDialogBoxWithErrorCode(int) override {}
	bool pollEvents(rsblsb::SystemEventQueue&) override { return false; }
	void setMouseCursorVisibility(bool) override {}
	void setWindowCaption(const rsblsb::String&, const rsblsb::String&) override {}
	void setWindowIcon(const rsblsb::String&) override {}
	double getTimerFactor() const override { return 1e-9; }
	double getTimerTime() const override
	{
		return static_cast<double>(std::chrono::duration_cast<std::chrono::nanoseconds>(
			std::chrono::steady_clock::now().time_since_epoch()).count());
	}
	// Local time, as the game's platforms read it.
	void getSystemTime(rsblsb::SystemTime& out) const override
	{
		const auto now = std::chrono::system_clock::now();
		const std::time_t t = std::chrono::system_clock::to_time_t(now);
		std::tm local = {};
#ifdef _WIN32
		localtime_s(&local, &t);
#else
		localtime_r(&t, &local);
#endif
		out = rsblsb::SystemTime();
		out.year = static_cast<short>(local.tm_year + 1900);
		out.month = static_cast<signed char>(local.tm_mon + 1);
		out.day = static_cast<signed char>(local.tm_mday);
		out.hour = static_cast<signed char>(local.tm_hour);
		out.minute = static_cast<signed char>(local.tm_min);
		out.second = static_cast<short>(local.tm_sec);
		out.hundredths = static_cast<short>(
			std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000 / 10);
	}
	bool createUDPPort(rsblsb::IPAddress, int, rsblsb::UDPPort*) override { return false; }
	void freeUDPPort(rsblsb::UDPPort*) override {}
	int sendUDPPacket(rsblsb::UDPPort&, rsblsb::IPAddress, int, const void*, int) override { return -1; }
};

ApippOpSys opsys;
rsblsb::Svars svars;
alignas(NPPCache) unsigned char cacheStorage[sizeof(NPPCache)]; // zeroed: only `stats` is set
NPPStats stats;

} // namespace

rsblsb::OpSys* rsblsb::shared::global_opsys = &opsys;
// No files are read: the built-in level loaders are linked, never called.
rsblsb::FileSystem* rsblsb::shared::global_filesystem = nullptr;
rsblsb::Svars* rsblsb::shared::getSvars() { return &svars; }
rsblsb::Svars* nvars = &svars;
NPPCache* npp_cache = reinterpret_cast<NPPCache*>(cacheStorage);
NPPServerInterface* server_interface = nullptr;

// The ++ / track / follow callback saves the profile; there is none here.
bool UserProfile::saveToFile(unsigned int, int)
{
	return true;
}

// -- setup ------------------------------------------------------------------------

namespace gameside {

const std::vector<std::string>& requestPathNames()
{
	static const std::vector<std::string> names = {"login", "query_levels", "search_levels", "query_episodes",
		"submit_score", "submit_level", "get_replay", "get_scores", "get_favourites", "get_level", "get_episode",
		"ftnpp", "plusplus", "unplusplus", "track", "untrack", "follow_user", "unfollow_user", "flag_level_episode"};
	return names;
}

void init(const Settings& settings)
{
	rsblsb::setDefaultStateVars();
	// The game's baked server svars (NPPGame::loadBakedNPPVars), the address
	// from the settings.
	svars.setString("server_name", settings.serverName.c_str(), 0x40);
	svars.setString("server_endpoint", settings.endpoint.c_str(), 0x40);
	setTrafficEndpoint(settings.endpoint);
	svars.setInt("server_port", 0, 0x40);
	svars.setBool("server_override", false, 0x40);
	svars.setString("server_bin", "", 0x40);
	// The game's whole list (npp/game NPPGameBakedVars.cpp, the same in
	// 2018 and 2026). There is no server_url_search_episodes: an episode
	// search goes to "<server>/<endpoint>/" (docs/protocol.md).
	static const char* const kPaths[][2] = {
		{"server_url_login", "login"},
		{"server_url_query_levels", "query_levels"},
		{"server_url_search_levels", "search/levels"},
		{"server_url_query_episodes", "query_episodes"},
		{"server_url_submit_score", "submit_score"},
		{"server_url_submit_level", "submit_level"},
		{"server_url_get_replay", "get_replay"},
		{"server_url_get_scores", "get_scores"},
		{"server_url_get_favourites", "favourites"},
		{"server_url_get_level", "get_level"},
		{"server_url_get_episode", "get_episode"},
		{"server_url_ftnpp", "followtracknpp"},
		{"server_url_plusplus", "npp"},
		{"server_url_unplusplus", "unpp"},
		{"server_url_track", "track"},
		{"server_url_untrack", "untrack"},
		{"server_url_follow_user", "follow"},
		{"server_url_unfollow_user", "unfollow"},
		{"server_url_flag_level_episode", "flag_level_episode"},
	};
	svars.setString("replay_server_name", "https://s3.amazonaws.com/s3.nplusplus.org/", 0x40);
	svars.setInt("server_retry_amt", 32, 0x40);
	for (const auto& p : kPaths) {
		auto custom = settings.paths.find(std::string(p[0]).substr(11)); // without "server_url_"
		svars.setString(p[0], custom == settings.paths.end() ? p[1] : custom->second.c_str(), 0x40);
	}
	svars.setInt("net_http_timeout_time", settings.timeoutSeconds, 0x40);
	svars.setBool("sys_debug_curl", settings.debugCurl, 0);

	std::memset(&stats, 0, sizeof(stats));
	stats.userId = -1;
	npp_cache->stats = &stats;

	server_interface = new NPPServerInterface();
	server_interface->init(); // creates the SteamHTMLInterface, which asks for a ticket and starts its worker
}

// Stops the HTTP worker and wakes it if it waits for a ticket. The objects
// are not destroyed, as in the game: the worker may still be inside a
// request (up to net_http_timeout_time), and destroying authChanged under a
// waiter blocks in glibc (the reconstruction's journal, 30w).
void shutdown()
{
	if (server_interface != nullptr && server_interface->html != nullptr) {
		SteamHTMLInterface* html = server_interface->html;
		html->worker.cancel(); // std::thread: detached, told to stop
		html->authChanged.broadcast();
	}
}

int userId()
{
	return stats.userId;
}

std::string userName()
{
	return std::string(stats.name, strnlen(stats.name, sizeof(stats.name)));
}

void setUserId(int id)
{
	stats.userId = id;
}

// -- the driver -------------------------------------------------------------------

namespace {

// What the callback's data is (the game passes each request's own struct).
enum class Kind { Raw, Scores, Replay };

struct Pending {
	explicit Pending(Kind k) : kind(k) {}
	Kind kind;
	std::mutex lock;
	std::condition_variable done;
	Answer answer;
	bool abandoned = false; // the wait ended without the answer (it may still come)
};

Score toScore(const HighScore& h)
{
	Score s;
	s.score = h.score;
	s.rank = h.rank;
	s.replayId = h.replayId;
	s.userId = h.userId;
	s.name.assign(h.name, strnlen(h.name, 0x10));
	return s;
}

void decode(Pending* p, const void* data, unsigned int size)
{
	Answer& a = p->answer;
	if (p->kind == Kind::Scores && data != nullptr) {
		const HighScoreResult& r = *static_cast<const HighScoreResult*>(data);
		a.scores.levelType = r.levelType;
		a.scores.id = r.id;
		a.scores.queryType = r.queryType;
		a.scores.count = r.count;
		for (int i = 0; i < r.count && i < 20; i++) {
			a.scores.rows.push_back(toScore(r.entries[i]));
		}
		a.scores.mine = toScore(r.mine);
	} else if (p->kind == Kind::Replay && data != nullptr) {
		const DownloadedReplay& r = *static_cast<const DownloadedReplay*>(data);
		a.replay.levelType = r.levelType;
		a.replay.replayId = r.replayId;
		a.replay.levelId = r.levelId;
		a.replay.playerId = r.playerId;
		a.replay.matched = r.data != nullptr;
		if (r.data != nullptr && r.size > 0) {
			a.replay.data.assign(reinterpret_cast<const char*>(r.data), static_cast<size_t>(r.size));
		}
	} else if (data != nullptr && size > 0) {
		a.parsed.assign(static_cast<const char*>(data), size);
	}
}

// The caller's callback (on the game's HTTP worker): the outcome, the raw
// answer (from the request, still held until the game frees it after this
// returns) and what the game's callback parsed.
void onAnswer(HtmlReturnStatus_Enum status, const rsblsb::String& url, int, void* user, void* data, unsigned int size)
{
	Pending* p = static_cast<Pending*>(user);
	std::string body;
	int transport = -1;
	server_interface->requestsLock.lock();
	for (auto& entry : server_interface->requests) {
		if (entry.second != nullptr && entry.second->user == user) {
			const rsblsb::HtmlRequest& r = entry.second->request;
			if (r.returnData != nullptr) {
				body.assign(reinterpret_cast<const char*>(r.returnData), r.returnSize);
			}
			transport = r.status;
		}
	}
	server_interface->requestsLock.unlock();
	// The game's log lines since the request went (on this thread, the
	// worker): a get_scores body it rejected keeps them for getHighScores,
	// whose reading decides; the others' are printed now.
	std::vector<GameLogLine> lines = takeGameLog();
	std::lock_guard<std::mutex> guard(p->lock);
	if (p->kind == Kind::Scores && status == 3 && !p->abandoned) {
		p->answer.gameLog = std::move(lines);
	} else {
		printGameLog(lines);
	}
	p->answer.completed = true;
	p->answer.status = status;
	p->answer.transport = transport;
	p->answer.url = url.c_str();
	p->answer.body = body;
	decode(p, data, size);
	p->done.notify_all();
}

// Sends one request (`send` builds and executes it with onAnswer) and waits,
// running the Steam callbacks meanwhile (the ticket's approval).
Answer run(Kind kind, const std::function<int(Pending*)>& send, int waitMs)
{
	Pending* p = new Pending(kind);
	if (send(p) <= 0) {
		// Not sent (the builder refused it): no callback will come.
		delete p;
		return Answer();
	}
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(waitMs);
	std::unique_lock<std::mutex> guard(p->lock);
	while (!p->answer.completed && std::chrono::steady_clock::now() < deadline) {
		guard.unlock();
		SteamAPI_RunCallbacks();
		guard.lock();
		p->done.wait_for(guard, std::chrono::milliseconds(20));
	}
	Answer answer = p->answer;
	p->abandoned = !answer.completed;
	guard.unlock();
	if (answer.completed) {
		delete p;
	}
	// Not answered in time: the game's callback may still come, so `p` is
	// kept (a small leak, once per timeout).
	return answer;
}

} // namespace

Answer login(int waitMs)
{
	// An empty login: no pending replays, no play counts (16 zero bytes), no
	// options or stats. docs/protocol.md: the game's login also uploads those.
	static unsigned char data[16] = {};
	static unsigned char none[1] = {};
	return run(Kind::Raw, [](Pending* p) {
		return server_interface->login(nullptr, nullptr, data, sizeof(data), none, 0, onAnswer, p);
	}, waitMs);
}

Answer getHighScores(unsigned int id, int levelType, int query, int waitMs)
{
	Answer a = run(Kind::Scores, [=](Pending* p) {
		return server_interface->getHighScores(id, static_cast<HighScoreQuery_Enum>(query),
			static_cast<PlayingLevelType_Enum>(levelType), onAnswer, p);
	}, waitMs);
	// A body the game's JSON reader rejects (a name ending in \ or ": board.h),
	// read as its callback would have.
	a.gameStatus = a.status;
	if (a.completed && a.status == 3 && !a.body.empty() && readScoresBody(a.body, userName(), a.scores)) {
		a.status = 0;
		a.readByApipp = true;
	}
	// The game's lines about it: its errors solved when apipp read it.
	printGameLog(a.gameLog, a.readByApipp);
	return a;
}

Answer getReplay(unsigned int replayId, int levelType, int waitMs)
{
	return run(Kind::Replay, [=](Pending* p) {
		return server_interface->getReplayData(replayId, static_cast<PlayingLevelType_Enum>(levelType), onAnswer, p);
	}, waitMs);
}

Answer getReplayByPlayer(unsigned int id, unsigned int userId, int levelType, int waitMs)
{
	return run(Kind::Replay, [=](Pending* p) {
		return server_interface->getReplayData(id, userId, static_cast<PlayingLevelType_Enum>(levelType), onAnswer, p);
	}, waitMs);
}

Answer queryUserLevels(int mode, int source, int levelType, unsigned int playerId, int page, int waitMs)
{
	return run(Kind::Raw, [=](Pending* p) {
		return server_interface->queryUserLevels(static_cast<GameMode_Enum>(mode), static_cast<LevelSource_Enum>(source),
			static_cast<PlayingLevelType_Enum>(levelType), playerId, page, onAnswer, p);
	}, waitMs);
}

Answer searchUserLevels(int mode, int levelType, const std::string& text, int page, int waitMs)
{
	return run(Kind::Raw, [=](Pending* p) {
		return server_interface->searchUserLevels(static_cast<GameMode_Enum>(mode),
			static_cast<PlayingLevelType_Enum>(levelType), text.c_str(), page, onAnswer, p);
	}, waitMs);
}

Answer restoreProgress(int waitMs)
{
	return run(Kind::Raw, [](Pending* p) { return server_interface->restoreProgress(onAnswer, p); }, waitMs);
}

// -- mock-only requests -------------------------------------------------------------

namespace {

// Sends a request that reports to nobody, then gives it waitMs.
Answer fireAndWait(const std::function<void()>& send, int waitMs)
{
	send();
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(waitMs);
	while (std::chrono::steady_clock::now() < deadline) {
		SteamAPI_RunCallbacks();
		std::this_thread::sleep_for(std::chrono::milliseconds(20));
	}
	return Answer();
}

} // namespace

bool mockServer()
{
	const char* const kLocal[] = {"http://127.0.0.1:", "http://127.0.0.1/", "http://localhost:", "http://localhost/"};
	const char* value = svars.getString("server_name");
	const std::string name = value != nullptr ? value : "";
	for (const char* prefix : kLocal) {
		if (name.compare(0, std::strlen(prefix), prefix) == 0) {
			return true;
		}
	}
	return false;
}

Answer submitScore(unsigned int id, int levelType, unsigned int score, const std::string& ninjaCheck,
	const std::string& replay, int waitMs)
{
	if (!mockServer() || ninjaCheck.size() != 20) {
		return Answer();
	}
	return run(Kind::Raw, [&](Pending* p) {
		return server_interface->submitScore(id, static_cast<PlayingLevelType_Enum>(levelType), GameMode_Enum(0), score,
			reinterpret_cast<const unsigned char*>(ninjaCheck.data()),
			reinterpret_cast<const unsigned char*>(replay.data()), static_cast<unsigned int>(replay.size()), onAnswer,
			p);
	}, waitMs);
}

Answer submitLevel(int mode, const std::string& name, const std::string& data, const std::string& ninjaCheck,
	int waitMs)
{
	if (!mockServer()) {
		return Answer();
	}
	return run(Kind::Raw, [&](Pending* p) {
		return server_interface->submitLevel(static_cast<GameMode_Enum>(mode), rsblsb::String(name.c_str()),
			reinterpret_cast<const unsigned char*>(data.data()), static_cast<int>(data.size()),
			rsblsb::String(ninjaCheck.c_str()), onAnswer, p);
	}, waitMs);
}

Answer submitBuiltInLevel(int mode, int levelId, const std::string& name, const std::string& data, int waitMs)
{
	if (!mockServer()) {
		return Answer();
	}
	std::string copy = data; // the builder takes a non-const pointer
	return run(Kind::Raw, [&](Pending* p) {
		return server_interface->submitBuiltInLevel(static_cast<GameMode_Enum>(mode), levelId, name.c_str(),
			reinterpret_cast<unsigned char*>(&copy[0]), static_cast<int>(copy.size()), onAnswer, p);
	}, waitMs);
}

Answer flag(unsigned int id, int levelType, int waitMs)
{
	if (!mockServer()) {
		return Answer();
	}
	return fireAndWait([=] { server_interface->flag(id, static_cast<PlayingLevelType_Enum>(levelType)); }, waitMs);
}

Answer followTrackPlusPlus(int type, unsigned int id, int levelType, int waitMs)
{
	if (!mockServer()) {
		return Answer();
	}
	const PlayingLevelType_Enum t = static_cast<PlayingLevelType_Enum>(levelType);
	return fireAndWait([=] {
		switch (type) {
		case 0: server_interface->plusplus(id, t); break;
		case 1: server_interface->unplusplus(id, t); break;
		case 2: server_interface->trackLevel(id, t); break;
		case 3: server_interface->untrackLevel(id, t); break;
		case 4: server_interface->followPlayer(id); break;
		case 5: server_interface->unfollowPlayer(id); break;
		default: break;
		}
	}, waitMs);
}

} // namespace gameside
