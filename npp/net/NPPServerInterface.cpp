#include "NPPServerInterface.h"

#include <cstring>

#include "../rsblsb/Svars.h"
#include "SteamHTMLInterface.h"

using rsblsb::HtmlRequest;
using rsblsb::String;

extern rsblsb::Svars* nvars;

NPPServerInterface::NPPServerInterface()
	: initialized(false), loggedIn(false), lastRequestId(-1), trackRequestInFlight(false), trackValues(),
	  trackValuesLength(0), trackRetries(0), html(nullptr)
{
}

NPPServerInterface::~NPPServerInterface() {}

void NPPServerInterface::init()
{
	initialized = true;
	trackRequestInFlight = false;
	trackValues[0] = '\0';
	trackValuesLength = 0;
	html = new SteamHTMLInterface();
	html->cancelCallback = cancelRequest;
	html->cancelUser = this;
}

void NPPServerInterface::shutdown()
{
	initialized = false;
	requestsLock.lock();
	for (std::map<int, HtmlReturnUserData*>::iterator it = requests.begin(); it != requests.end(); ++it) {
		delete it->second;
	}
	requests.clear();
	requestsLock.unlock();
	if (html != nullptr) {
		html->shutdown();
		delete html; // RECON: the pointer is left dangling, as in the binary
	}
}

int NPPServerInterface::getNewRequest(HtmlReturnUserData** data)
{
	HtmlReturnUserData* request = new HtmlReturnUserData();
	requestsLock.lock();
	int id = ++lastRequestId;
	requests.insert(std::make_pair(id, request));
	requestsLock.unlock();
	request->id = id;
	*data = request;
	return id;
}

HtmlReturnUserData* NPPServerInterface::getExistingRequestData(int id)
{
	requestsLock.lock();
	HtmlReturnUserData* data = nullptr;
	std::map<int, HtmlReturnUserData*>::iterator it = requests.find(id);
	if (it != requests.end()) {
		data = it->second;
	}
	requestsLock.unlock();
	return data;
}

bool NPPServerInterface::verifyRequestIDWithUserData(int id, const HtmlReturnUserData* data)
{
	requestsLock.lock();
	std::map<int, HtmlReturnUserData*>::iterator it = requests.find(id);
	bool ok = it != requests.end() && it->second != nullptr && it->second == data;
	requestsLock.unlock();
	return ok;
}

// RECON: the binary does not check that `id` is in the table (it erases
// whatever lookup returns); here an unknown id does nothing. It then takes
// the lock again for an empty walk over the table (left out).
void NPPServerInterface::freeRequest(int id)
{
	requestsLock.lock();
	std::map<int, HtmlReturnUserData*>::iterator it = requests.find(id);
	if (it != requests.end()) {
		delete it->second;
		requests.erase(it);
	}
	requestsLock.unlock();
}

// -- building requests ---------------------------------------------------------------
HtmlReturnUserData* NPPServerInterface::beginRequest(ServerCallback callback, void* user)
{
	HtmlReturnUserData* data;
	int id = getNewRequest(&data);
	data->request.reset();
	data->id = id;
	data->server = this;
	data->callback = callback;
	data->user = user;
	return data;
}

void NPPServerInterface::setURL(HtmlRequest& request, const String& url)
{
	if (request.status == rsblsb::HTML_REQUEST_IDLE) {
		request.url = url;
	}
}

void NPPServerInterface::setPort(HtmlRequest& request, int port, rsblsb::HtmlRequestType_Enum type)
{
	if (request.status == rsblsb::HTML_REQUEST_IDLE) {
		request.port = port;
		request.type = type;
	}
}

void NPPServerInterface::addIntVar(HtmlRequest& request, const char* name, int value)
{
	request.addVar(String(name), String(value));
}

void NPPServerInterface::addUIntVar(HtmlRequest& request, const char* name, unsigned int value)
{
	request.addVar(String(name), String(value));
}

void NPPServerInterface::addTextVar(HtmlRequest& request, const char* name, const char* value)
{
	request.addVar(String(name), String(value));
}

// The level / episode / story id and its "qt". RECON: submitScore prints the
// id with String(int) (ids from 2^31 go negative), getReplayData with
// String(unsigned).
void NPPServerInterface::addLevelTypeVars(HtmlRequest& request, unsigned int id, PlayingLevelType_Enum levelType,
	bool signedId)
{
	const char* name;
	const char* qt;
	switch (levelType) {
	case PLAYING_LEVEL_TYPE_LEVEL: name = "level_id"; qt = "0"; break;
	case PLAYING_LEVEL_TYPE_EPISODE: name = "episode_id"; qt = "1"; break;
	case PLAYING_LEVEL_TYPE_STORY: name = "story_id"; qt = "4"; break;
	default: return;
	}
	if (signedId) {
		addIntVar(request, name, static_cast<int>(id));
	}
	else {
		addUIntVar(request, name, id);
	}
	addTextVar(request, "qt", qt);
}

namespace {
// A request's url and port from the svars.
String urlSvar(const char* name)
{
	return String(nvars->getString(name));
}
} // namespace

int NPPServerInterface::login(const char* username, const char* password, unsigned char* data, unsigned int size,
	unsigned char* stats, unsigned int statsSize, ServerCallback callback, void* user)
{
	HtmlReturnUserData* d = beginRequest(callback, user);
	HtmlRequest& r = d->request;
	if (r.status == rsblsb::HTML_REQUEST_IDLE) {
		r.type = rsblsb::HTML_REQUEST_POST;
	}
	setURL(r, urlSvar("server_url_login"));
	setPort(r, nvars->getInt("server_port"), rsblsb::HTML_REQUEST_POST);
	if (username != nullptr) {
		addTextVar(r, "username", username);
	}
	if (password != nullptr) {
		addTextVar(r, "password", password);
	}
	addUIntVar(r, "size", size);
	r.addBinaryVar(String("data"), data, size);
	addUIntVar(r, "stats_size", statsSize);
	r.addBinaryVar(String("stats"), stats, statsSize);
	r.execute(html, login_callback, d, nullptr);
	return r.id;
}

int NPPServerInterface::logout()
{
	return -1;
}

int NPPServerInterface::submitScore(unsigned int id, PlayingLevelType_Enum levelType, GameMode_Enum,
	unsigned int score, const unsigned char* ninjaCheck, const unsigned char* replay, unsigned int replaySize,
	ServerCallback callback, void* user)
{
	HtmlReturnUserData* d = beginRequest(callback, user);
	HtmlRequest& r = d->request;
	setURL(r, urlSvar("server_url_submit_score"));
	setPort(r, nvars->getInt("server_port"), rsblsb::HTML_REQUEST_POST);
	addLevelTypeVars(r, id, levelType, true);
	addUIntVar(r, "size", replaySize);
	addIntVar(r, "score", static_cast<int>(score)); // RECON: printed signed
	r.addBinaryVar(String("ninja_check"), ninjaCheck, 20); // a SHA-1
	r.addBinaryVar(String("replay_data"), replay, replaySize);
	r.execute(html, submit_score_callback, d, nullptr);
	return r.id;
}

int NPPServerInterface::submitLevel(GameMode_Enum mode, const String& name, const unsigned char* data, int size,
	const String& ninjaCheck, ServerCallback callback, void* user)
{
	HtmlReturnUserData* d = beginRequest(callback, user);
	HtmlRequest& r = d->request;
	setURL(r, urlSvar("server_url_submit_level"));
	setPort(r, nvars->getInt("server_port"), rsblsb::HTML_REQUEST_POST);
	addIntVar(r, "size", size);
	r.addVar(String("name"), name);
	addIntVar(r, "mode", mode);
	r.addVar(String("ninja_check"), ninjaCheck);
	r.addBinaryVar(String("data"), data, static_cast<unsigned int>(size));
	r.execute(html, submit_level_callback, d, nullptr);
	return r.id;
}

// RECON: the url is the literal "submit_built_in_level", not a svar.
int NPPServerInterface::submitBuiltInLevel(GameMode_Enum mode, int levelId, const char* name, unsigned char* data,
	int size, ServerCallback callback, void* user)
{
	HtmlReturnUserData* d = beginRequest(callback, user);
	HtmlRequest& r = d->request;
	setURL(r, String("submit_built_in_level"));
	setPort(r, nvars->getInt("server_port"), rsblsb::HTML_REQUEST_POST);
	addIntVar(r, "size", size);
	addIntVar(r, "level_id", levelId);
	addTextVar(r, "name", name);
	addTextVar(r, "user_id", "0");
	addIntVar(r, "mode", mode);
	r.addBinaryVar(String("data"), data, static_cast<unsigned int>(size));
	r.execute(html, submit_level_callback, d, nullptr);
	return r.id;
}

int NPPServerInterface::queryUserLevels(GameMode_Enum mode, LevelSource_Enum source,
	PlayingLevelType_Enum levelType, unsigned int playerId, int page, ServerCallback callback, void* user)
{
	HtmlReturnUserData* d = beginRequest(callback, user);
	HtmlRequest& r = d->request;
	setURL(r, urlSvar(levelType == PLAYING_LEVEL_TYPE_LEVEL ? "server_url_query_levels" : "server_url_query_episodes"));
	setPort(r, nvars->getInt("server_port"), rsblsb::HTML_REQUEST_GET);
	addIntVar(r, "qt", source);
	addIntVar(r, "mode", mode);
	addIntVar(r, "page", page);
	if (playerId != 0xffffffffu) {
		addIntVar(r, "player_id", static_cast<int>(playerId)); // RECON: printed signed
	}
	r.execute(html, query_level_callback, d, nullptr);
	return r.id;
}

int NPPServerInterface::searchUserLevels(GameMode_Enum mode, PlayingLevelType_Enum levelType, const char* search,
	int page, ServerCallback callback, void* user)
{
	HtmlReturnUserData* d = beginRequest(callback, user);
	HtmlRequest& r = d->request;
	setURL(r, urlSvar(levelType == PLAYING_LEVEL_TYPE_LEVEL ? "server_url_search_levels" : "server_url_search_episodes"));
	setPort(r, nvars->getInt("server_port"), rsblsb::HTML_REQUEST_GET);
	addTextVar(r, "search", search);
	addIntVar(r, "mode", mode);
	addIntVar(r, "page", page);
	r.execute(html, query_level_callback, d, nullptr);
	return r.id;
}

int NPPServerInterface::getHighScores(unsigned int id, HighScoreQuery_Enum query, PlayingLevelType_Enum levelType,
	ServerCallback callback, void* user)
{
	HtmlReturnUserData* d = beginRequest(callback, user);
	HtmlRequest& r = d->request;
	setURL(r, urlSvar("server_url_get_scores"));
	setPort(r, nvars->getInt("server_port"), rsblsb::HTML_REQUEST_GET);
	switch (levelType) {
	case PLAYING_LEVEL_TYPE_LEVEL: addUIntVar(r, "level_id", id); break;
	case PLAYING_LEVEL_TYPE_EPISODE: addUIntVar(r, "episode_id", id); break;
	case PLAYING_LEVEL_TYPE_STORY: addUIntVar(r, "story_id", id); break;
	default: break;
	}
	addIntVar(r, "qt", query);
	r.execute(html, get_highscore_callback, d, nullptr);
	return r.id;
}

int NPPServerInterface::getReplayData(unsigned int id, unsigned int userId, PlayingLevelType_Enum levelType,
	ServerCallback callback, void* user)
{
	HtmlReturnUserData* d = beginRequest(callback, user);
	HtmlRequest& r = d->request;
	setURL(r, urlSvar("server_url_get_replay"));
	setPort(r, nvars->getInt("server_port"), rsblsb::HTML_REQUEST_GET);
	addUIntVar(r, "user_id", userId);
	addLevelTypeVars(r, id, levelType, false);
	r.execute(html, download_replay_callback, d, nullptr);
	return r.id;
}

int NPPServerInterface::getReplayData(unsigned int replayId, PlayingLevelType_Enum levelType,
	ServerCallback callback, void* user)
{
	HtmlReturnUserData* d = beginRequest(callback, user);
	HtmlRequest& r = d->request;
	setURL(r, urlSvar("server_url_get_replay"));
	setPort(r, nvars->getInt("server_port"), rsblsb::HTML_REQUEST_GET);
	addUIntVar(r, "replay_id", replayId);
	switch (levelType) {
	case PLAYING_LEVEL_TYPE_LEVEL: addTextVar(r, "qt", "0"); break;
	case PLAYING_LEVEL_TYPE_EPISODE: addTextVar(r, "qt", "1"); break;
	case PLAYING_LEVEL_TYPE_STORY: addTextVar(r, "qt", "4"); break;
	default: break;
	}
	r.execute(html, download_replay_callback, d, nullptr);
	return r.id;
}

// RECON: the url is the literal "recover_data", not a svar.
int NPPServerInterface::restoreProgress(ServerCallback callback, void* user)
{
	HtmlReturnUserData* d = beginRequest(callback, user);
	HtmlRequest& r = d->request;
	setURL(r, String("recover_data"));
	setPort(r, nvars->getInt("server_port"), rsblsb::HTML_REQUEST_GET);
	r.execute(html, restore_progress_callback, d, nullptr);
	return r.id;
}

// RECON: sent without a callback, so its record stays in the table.
void NPPServerInterface::flag(unsigned int id, PlayingLevelType_Enum levelType)
{
	HtmlReturnUserData* d = beginRequest(nullptr, nullptr);
	HtmlRequest& r = d->request;
	setURL(r, urlSvar("server_url_flag_level_episode"));
	setPort(r, nvars->getInt("server_port"), rsblsb::HTML_REQUEST_POST);
	addUIntVar(r, "id", id);
	addIntVar(r, "flag_type", levelType);
	r.execute(html, nullptr, d, nullptr);
}

// -- track / follow / ++ -------------------------------------------------------------
// The batched records' request, not yet executed; the caller holds
// trackLock. Empties the batch.
HtmlReturnUserData* NPPServerInterface::buildTrackRequest()
{
	trackRequestInFlight = true;
	HtmlReturnUserData* d = beginRequest(nullptr, nullptr);
	HtmlRequest& r = d->request;
	setURL(r, urlSvar("server_url_ftnpp"));
	setPort(r, nvars->getInt("server_port"), rsblsb::HTML_REQUEST_POST);
	addTextVar(r, "values", trackValues);
	trackValues[0] = '\0';
	trackValuesLength = 0;
	return d;
}

// Appends the record "type,id" (";type,id" after others) to the `length`
// characters in `buffer`, unless it would not fit with its terminator in
// `size`; returns the new length.
int appendFollowTrackCode(TrackFollowNPP_Enum type, unsigned int id, char* buffer, int length, int size)
{
	char record[32];
	String::snprintf(record, 31, length == 0 ? "%d,%i" : ";%d,%i", type, id);
	int recordLength = String::strlen(record);
	int newLength = recordLength + length;
	if (newLength >= size - 1) {
		return length; // dropped
	}
	std::memcpy(buffer + length, record, static_cast<size_t>(recordLength));
	buffer[newLength] = '\0';
	return newLength;
}

int NPPServerInterface::trackfollownpp(TrackFollowNPP_Enum type, unsigned int id)
{
	trackLock.lock();
	trackValuesLength = static_cast<unsigned int>(appendFollowTrackCode(type, id, trackValues,
		static_cast<int>(trackValuesLength), 0x3fff));
	if (trackRequestInFlight) {
		trackLock.unlock();
		return -1; // sent by the callback of the one in flight
	}
	HtmlReturnUserData* d = buildTrackRequest();
	trackLock.unlock();
	d->request.execute(html, follow_track_npp_callback, d, nullptr);
	return d->request.id;
}

void NPPServerInterface::appendAndExecuteTrackfollownpp(const char* values, bool send)
{
	trackLock.lock();
	if (values == nullptr) {
		server_interface->trackRetries = 0; // RECON: the global's, not this one's
	}
	else {
		int length = String::strlen(values);
		if (trackValuesLength + length < 0x3fff) {
			unsigned int at = 0;
			if (trackValuesLength != 0) {
				trackValues[trackValuesLength] = ';';
				trackValuesLength++;
				at = trackValuesLength;
			}
			std::memcpy(trackValues + at, values, static_cast<size_t>(length));
			trackValuesLength += length;
			trackValues[trackValuesLength] = '\0';
		}
	}
	if (!trackRequestInFlight && trackValuesLength != 0 && send) {
		HtmlReturnUserData* d = buildTrackRequest();
		d->request.execute(html, follow_track_npp_callback, d, nullptr);
	}
	trackLock.unlock();
}

int NPPServerInterface::plusplus(unsigned int id, PlayingLevelType_Enum levelType)
{
	if (levelType == PLAYING_LEVEL_TYPE_EPISODE) {
		return trackfollownpp(TRACK_FOLLOW_PLUSPLUS_EPISODE, id);
	}
	if (levelType == PLAYING_LEVEL_TYPE_LEVEL) {
		return trackfollownpp(TRACK_FOLLOW_PLUSPLUS_LEVEL, id);
	}
	return -1;
}

int NPPServerInterface::unplusplus(unsigned int id, PlayingLevelType_Enum levelType)
{
	if (levelType == PLAYING_LEVEL_TYPE_EPISODE) {
		return trackfollownpp(TRACK_FOLLOW_UNPLUSPLUS_EPISODE, id);
	}
	if (levelType == PLAYING_LEVEL_TYPE_LEVEL) {
		return trackfollownpp(TRACK_FOLLOW_UNPLUSPLUS_LEVEL, id);
	}
	return -1;
}

int NPPServerInterface::trackLevel(unsigned int id, PlayingLevelType_Enum levelType)
{
	if (levelType == PLAYING_LEVEL_TYPE_EPISODE) {
		return trackfollownpp(TRACK_FOLLOW_TRACK_EPISODE, id);
	}
	if (levelType == PLAYING_LEVEL_TYPE_LEVEL) {
		return trackfollownpp(TRACK_FOLLOW_TRACK_LEVEL, id);
	}
	return -1;
}

int NPPServerInterface::untrackLevel(unsigned int id, PlayingLevelType_Enum levelType)
{
	if (levelType == PLAYING_LEVEL_TYPE_EPISODE) {
		return trackfollownpp(TRACK_FOLLOW_UNTRACK_EPISODE, id);
	}
	if (levelType == PLAYING_LEVEL_TYPE_LEVEL) {
		return trackfollownpp(TRACK_FOLLOW_UNTRACK_LEVEL, id);
	}
	return -1;
}

void NPPServerInterface::followPlayer(unsigned int id)
{
	trackfollownpp(TRACK_FOLLOW_FOLLOW_PLAYER, id);
}

void NPPServerInterface::unfollowPlayer(unsigned int id)
{
	trackfollownpp(TRACK_FOLLOW_UNFOLLOW_PLAYER, id);
}

void cancelRequest(void* server, HtmlRequest* request)
{
	static_cast<NPPServerInterface*>(server)->freeRequest(static_cast<HtmlReturnUserData*>(request->user1)->id);
}
