// The per-request HtmlRequest callbacks NPPServerInterface's builders pass
// to execute: each reads the answer, tells the caller's ServerCallback and
// frees the request (0x0498b510..0x0498f680).

#include <cstdlib>
#include <cstring>

#include "../game/UserProfile.h"
#include "../physics/external.h"
#include "../rsblsb/JSONParser.h"
#include "../rsblsb/XMLDocument.h"
#include "NPPServerInterface.h"
#include "../game/NPPCache.h"

using rsblsb::HtmlRequest;
using rsblsb::String;

namespace {
// glibc's atoi: strtol's 64-bit value cut to 32 bits (an out-of-range
// answer can come out negative). RECON: written for builds whose atoi clamps.
int glibcAtoi(const char* text)
{
	return static_cast<int>(std::strtoll(text, nullptr, 10));
}

// The data the builders hand execute as user1.
HtmlReturnUserData* returnData(void* user1)
{
	return static_cast<HtmlReturnUserData*>(user1);
}

void tellCaller(HtmlReturnUserData* d, HtmlReturnStatus_Enum status, void* data, unsigned int size)
{
	if (d->callback != nullptr) {
		d->callback(status, d->request.url, d->request.id, d->user, data, size);
	}
}
} // namespace

// The answer is `{"user_id": <int>, "name": "<text>", ...}`: the profile
// takes both (the name cut to 15 characters).
void login_callback(HtmlRequest* request, void* user1, void*)
{
	HtmlReturnUserData* d = returnData(user1);
	NPPServerInterface* server = d->server;
	HtmlReturnStatus_Enum status = HTML_RETURN_BAD_ANSWER;
	if (d->request.returnSize != 0) {
		rsblsb::JSONVariable answer;
		rsblsb::JSONParser parser;
		status = HTML_RETURN_INCOMPLETE;
		if (parser.parseText(reinterpret_cast<const char*>(request->returnData), answer) &&
			answer.hasMember(String("user_id")) && answer.hasMember(String("name"))) {
			NPPStats* profile = npp_cache->stats;
			profile->userId = answer.getMember(String("user_id")).value.i;
			String::strncpy(profile->name, answer.getMember(String("name")).stringValue.c_str(), 0x10);
			status = HTML_RETURN_OK;
		}
	}
	server->loggedIn = status == HTML_RETURN_OK;
	tellCaller(d, status, nullptr, 0);
	server->freeRequest(d->id);
}

// The answer is a JSON object: score, rank, replay_id, user_id, qt and the
// level_id / episode_id / story_id that qt names (4 story, 1 episode, else
// level), and optionally `better`.
void submit_score_callback(HtmlRequest* request, void* user1, void*)
{
	HtmlReturnUserData* d = returnData(user1);
	NPPServerInterface* server = d->server;
	SubmittedScore result = {};
	result.score = -1;
	result.rank = -1;
	result.replayId = -1;
	result.userId = -1;
	result.levelType = PLAYING_LEVEL_TYPE_LEVEL;
	HtmlReturnStatus_Enum status = HTML_RETURN_NO_ANSWER;
	if (request->returnData != nullptr) {
		rsblsb::JSONVariable answer;
		rsblsb::JSONParser parser;
		status = HTML_RETURN_BAD_ANSWER;
		if (parser.parseText(reinterpret_cast<const char*>(request->returnData), answer)) {
			status = HTML_RETURN_INCOMPLETE;
			if (answer.hasMember(String("score")) && answer.hasMember(String("rank")) &&
				answer.hasMember(String("replay_id")) && answer.hasMember(String("user_id")) &&
				answer.hasMember(String("qt")) &&
				(answer.hasMember(String("level_id")) || answer.hasMember(String("episode_id")) ||
					answer.hasMember(String("story_id")))) {
				result.score = answer.getMember(String("score")).value.i;
				result.rank = answer.getMember(String("rank")).value.i;
				result.replayId = answer.getMember(String("replay_id")).value.i;
				result.userId = answer.getMember(String("user_id")).value.i;
				int qt = answer.getMember(String("qt")).value.i;
				if (qt == 4) {
					result.levelType = PLAYING_LEVEL_TYPE_STORY;
					result.id = answer.getMember(String("story_id")).value.i;
				}
				else if (qt == 1) {
					result.levelType = PLAYING_LEVEL_TYPE_EPISODE;
					result.id = answer.getMember(String("episode_id")).value.i;
				}
				else {
					// RECON: the binary's "type 3" for other qt values is never reached
					// (it tests the type still 0 first, 0x0498c534).
					result.id = answer.getMember(String("level_id")).value.i;
				}
				result.better = answer.getMember(String("better")).value.b;
				status = HTML_RETURN_OK;
			}
		}
	}
	tellCaller(d, status, &result, sizeof(result));
	server->freeRequest(d->id);
}

// The answer is a JSON object: level_id, episode_id or story_id (the first
// present names the type), query_type (0..8), optionally userInfo with
// my_score / my_rank / my_replay_id, and scores, an array of rows (score,
// rank, replay_id, user_id, user_name; a row missing one ends the answer).
// Without a usable answer the type, id and query come from the request's own
// vars, over what the answer had set. RECON quirks kept: every
// row is written (no limit at 20), and a name is copied with its character
// count as the only bound, so long or multi-byte names spill into the next
// row (or are cut).
void get_highscore_callback(HtmlRequest* request, void* user1, void*)
{
	HtmlReturnUserData* d = returnData(user1);
	NPPServerInterface* server = d->server;
	HighScoreResult result;
	std::memset(&result, 0, sizeof(result)); // RECON: the binary leaves the names' tails unset
	result.levelType = PLAYING_LEVEL_TYPE_NONE;
	result.id = -1;
	result.queryType = 9;
	result.count = 0;
	for (int i = 0; i <= 20; i++) {
		HighScore& entry = i < 20 ? result.entries[i] : result.mine;
		entry.score = entry.rank = entry.replayId = entry.userId = -1;
	}
	rsblsb::JSONVariable answer;
	rsblsb::JSONParser parser;
	HtmlReturnStatus_Enum status = HTML_RETURN_NO_ANSWER;
	bool usable = false;
	if (request->returnData != nullptr) {
		status = HTML_RETURN_INCOMPLETE;
		if (parser.parseText(reinterpret_cast<const char*>(request->returnData), answer)) {
			usable = true;
		}
	}
	if (usable) {
		usable = false;
		if (answer.hasMember(String("level_id"))) {
			result.levelType = PLAYING_LEVEL_TYPE_LEVEL;
			result.id = answer.getMember(String("level_id")).value.i;
			usable = true;
		}
		else if (answer.hasMember(String("episode_id"))) {
			result.levelType = PLAYING_LEVEL_TYPE_EPISODE;
			result.id = answer.getMember(String("episode_id")).value.i;
			usable = true;
		}
		else if (answer.hasMember(String("story_id"))) {
			result.levelType = PLAYING_LEVEL_TYPE_STORY;
			result.id = answer.getMember(String("story_id")).value.i;
			usable = true;
		}
	}
	if (usable) {
		usable = answer.hasMember(String("query_type")) &&
			static_cast<unsigned int>(answer.getMember(String("query_type")).value.i) <= 8;
	}
	if (usable) {
		result.queryType = answer.getMember(String("query_type")).value.i;
		const rsblsb::JSONVariable& info = answer.getMember(String("userInfo"));
		if (answer.hasMember(String("userInfo")) && info.hasMember(String("my_score")) &&
			info.hasMember(String("my_rank")) && info.hasMember(String("my_replay_id"))) {
			result.mine.score = info.getMember(String("my_score")).value.i;
			result.mine.rank = info.getMember(String("my_rank")).value.i;
			result.mine.replayId = info.getMember(String("my_replay_id")).value.i;
			String::strncpy(result.mine.name, npp_cache->stats->name, 0x10);
		}
		else {
			result.mine.score = -1;
		}
		usable = answer.hasMember(String("scores"));
	}
	if (usable) {
		const rsblsb::JSONVariable& scores = answer.getMember(String("scores"));
		int count = scores.elements.count;
		status = HTML_RETURN_OK;
		for (int i = 0; i < count; i++) {
			const rsblsb::JSONVariable& row = scores.elements.data[i];
			if (!row.hasMember(String("score")) || !row.hasMember(String("rank")) ||
				!row.hasMember(String("replay_id")) || !row.hasMember(String("user_id")) ||
				!row.hasMember(String("user_name"))) {
				// The rows so far stay; the rest is read from the request.
				status = HTML_RETURN_INCOMPLETE;
				usable = false;
				break;
			}
			// Through the row array, as the binary does, so a spilled name lands
			// in the next row.
			HighScore* entry = result.entries + i;
			entry->score = row.getMember(String("score")).value.i;
			entry->rank = row.getMember(String("rank")).value.i;
			entry->replayId = row.getMember(String("replay_id")).value.i;
			entry->userId = row.getMember(String("user_id")).value.i;
			const rsblsb::JSONVariable& name = row.getMember(String("user_name"));
			if (name.type == rsblsb::JSON_STRING) {
				String::strncpy(entry->name, name.stringValue.c_str(), name.stringValue.getLength());
			}
			else {
				entry->name[0] = '\0';
			}
		}
		if (usable) {
			result.count = count;
		}
	}
	if (!usable) {
		const rsblsb::List<String>& vars = d->request.vars;
		for (int i = 0; i < vars.count; i += 2) {
			if (vars[i] == "level_id") {
				result.levelType = PLAYING_LEVEL_TYPE_LEVEL;
				result.id = glibcAtoi(vars[i + 1].c_str());
			}
			else if (vars[i] == "episode_id") {
				result.levelType = PLAYING_LEVEL_TYPE_EPISODE;
				result.id = glibcAtoi(vars[i + 1].c_str());
			}
			else if (vars[i] == "story_id") {
				result.levelType = PLAYING_LEVEL_TYPE_STORY;
				result.id = glibcAtoi(vars[i + 1].c_str());
			}
			else if (vars[i] == "qt") {
				int qt = glibcAtoi(vars[i + 1].c_str());
				if (static_cast<unsigned int>(qt) <= 8) {
					result.queryType = qt;
				}
			}
		}
	}
	tellCaller(d, status, &result, 0);
	server->freeRequest(d->id);
}

// The answer is the new level's id as decimal text; the caller gets it as an
// int (-1 when there is none).
void submit_level_callback(HtmlRequest* request, void* user1, void*)
{
	HtmlReturnUserData* d = returnData(user1);
	NPPServerInterface* server = d->server;
	int levelId = -1;
	HtmlReturnStatus_Enum status = HTML_RETURN_NO_ANSWER;
	const char* answer = reinterpret_cast<const char*>(request->returnData);
	if (answer != nullptr) {
		bool numeric = true;
		for (unsigned int i = 0; i < request->returnSize; i++) {
			if (!String::isCharNumeric(answer[i]) && answer[i] != '-') {
				numeric = false;
			}
		}
		if (numeric) {
			levelId = glibcAtoi(answer);
		}
		status = numeric && levelId > 0 ? HTML_RETURN_OK : HTML_RETURN_BAD_ANSWER;
	}
	tellCaller(d, status, &levelId, sizeof(levelId));
	server->freeRequest(d->id);
}

// RECON: the request's returnData is passed on, so the caller's callback
// must copy what it keeps (the request is freed right after).
void query_level_callback(HtmlRequest* request, void* user1, void*)
{
	HtmlReturnUserData* d = returnData(user1);
	NPPServerInterface* server = d->server;
	HtmlReturnStatus_Enum status = request->returnData == nullptr || request->returnSize < 0x14
		? HTML_RETURN_BAD_ANSWER : HTML_RETURN_OK;
	tellCaller(d, status, request->returnData, request->returnSize);
	server->freeRequest(d->id);
}

// The answer is a 0x10-byte header (+4 replay id, +8 level id, +0xc player
// id) and the replay. It is used only if it matches what was asked for: the
// replay id, or (when none was asked) both the level and the player id.
// RECON: ids below 0x11f (levels) and 0x1a04 (episodes) are accepted for
// any asked replay id, as in the binary.
void download_replay_callback(HtmlRequest* request, void* user1, void*)
{
	HtmlReturnUserData* d = returnData(user1);
	NPPServerInterface* server = d->server;
	HtmlReturnStatus_Enum status = request->returnData == nullptr || request->returnSize < 0x14
		? HTML_RETURN_NO_ANSWER : HTML_RETURN_OK;
	if (d->callback != nullptr) {
		DownloadedReplay replay;
		replay.levelType = PLAYING_LEVEL_TYPE_NONE;
		replay.replayId = 0xffffffffu;
		replay.levelId = -1;
		replay.playerId = -1;
		replay.unknown10 = false;
		replay.unknown11 = false;
		replay.data = nullptr;
		replay.size = -1;
		const rsblsb::List<String>& vars = d->request.vars;
		if ((vars.count & 1) == 0) {
			for (int i = 0; i < vars.count; i += 2) {
				if (vars[i] == "replay_id") {
					replay.replayId = static_cast<unsigned int>(glibcAtoi(vars[i + 1].c_str()));
				}
				if (vars[i] == "level_id") {
					replay.levelId = glibcAtoi(vars[i + 1].c_str());
				}
				if (vars[i] == "player_id") { // RECON: no builder sends it
					replay.playerId = glibcAtoi(vars[i + 1].c_str());
				}
				if (vars[i] == "qt") {
					int qt = vars[i + 1].asInt();
					if (qt == 4) {
						replay.levelType = PLAYING_LEVEL_TYPE_STORY;
					}
					else if (qt == 1) {
						replay.levelType = PLAYING_LEVEL_TYPE_EPISODE;
					}
					else if (qt == 0) {
						replay.levelType = PLAYING_LEVEL_TYPE_LEVEL;
					}
				}
			}
		}
		if (status == HTML_RETURN_OK && request->returnSize > 0x14 && replay.levelType < PLAYING_LEVEL_TYPE_NONE) {
			const unsigned char* answer = request->returnData;
			unsigned int answerReplayId;
			int answerLevelId;
			int answerPlayerId;
			std::memcpy(&answerReplayId, answer + 4, 4);
			std::memcpy(&answerLevelId, answer + 8, 4);
			std::memcpy(&answerPlayerId, answer + 0xc, 4);
			bool matches;
			if (replay.replayId == 0xffffffffu) {
				matches = replay.levelId != -1 && replay.playerId != -1 && answerLevelId == replay.levelId &&
					answerPlayerId == replay.playerId;
				if (matches) {
					replay.replayId = answerReplayId;
				}
			}
			else {
				matches = answerReplayId == replay.replayId ||
					(replay.levelType == PLAYING_LEVEL_TYPE_LEVEL && answerReplayId < 0x11f) ||
					(replay.levelType == PLAYING_LEVEL_TYPE_EPISODE && answerReplayId < 0x1a04);
				if (matches) {
					replay.levelId = answerLevelId;
					replay.playerId = answerPlayerId;
				}
			}
			if (matches) {
				replay.data = answer + 0x10;
				replay.size = static_cast<int>(request->returnSize - 0x10);
			}
		}
		d->callback(status, d->request.url, d->request.id, d->user, &replay, sizeof(replay));
	}
	server->freeRequest(d->id);
}

// RECON: does not free the request; on failure it resends the batch it
// carried (up to 10 times in a row), and when the request has no "values"
// var it returns with trackLock still held (as in the binary).
void follow_track_npp_callback(HtmlRequest* request, void*, void*)
{
	NPPServerInterface* server = server_interface;
	server->trackLock.lock();
	server_interface->trackRequestInFlight = false;
	if (request->status == rsblsb::HTML_REQUEST_COMPLETED) {
		server->trackLock.unlock();
		server_interface->appendAndExecuteTrackfollownpp(nullptr, false); // the retry count back to 0
		reinterpret_cast<UserProfile*>(npp_cache->stats)->saveToFile(0x80000, -1);
		return;
	}
	const rsblsb::List<String>& vars = request->vars;
	if ((vars.count & 1) != 0) {
		server->trackLock.unlock();
		return;
	}
	const char* values = nullptr;
	for (int i = 0; i < vars.count; i += 2) {
		if (vars[i] == "values") {
			values = vars[i + 1].c_str();
		}
	}
	if (values == nullptr) {
		return;
	}
	server_interface->trackRetries++;
	server->trackLock.unlock();
	if (request->status != rsblsb::HTML_REQUEST_STATUS_4 && server_interface->trackRetries < 11) {
		server_interface->appendAndExecuteTrackfollownpp(values, true);
		return;
	}
	// Given up: the records go back into the batch, unsent (the decompile
	// lost this jump to the success path's tail, 0x0498f64c).
	server_interface->appendAndExecuteTrackfollownpp(values, false);
	reinterpret_cast<UserProfile*>(npp_cache->stats)->saveToFile(0x80000, -1);
}

// RECON: the answer is passed on as text (its strlen as the size).
void restore_progress_callback(HtmlRequest* request, void* user1, void*)
{
	HtmlReturnUserData* d = returnData(user1);
	NPPServerInterface* server = d->server;
	char* answer = reinterpret_cast<char*>(request->returnData);
	if (d->callback != nullptr) {
		unsigned int size = answer != nullptr ? static_cast<unsigned int>(std::strlen(answer)) : 0;
		d->callback(answer == nullptr ? HTML_RETURN_NO_ANSWER : HTML_RETURN_OK, d->request.url, d->request.id,
			d->user, answer, size);
	}
	server->freeRequest(d->id);
}

// The storage service's XML answer: a PostResponse is fine, an Error is not.
// RECON: no builder in this build uses it.
void upload_replay_callback(HtmlRequest* request, void* user1, void*)
{
	HtmlReturnUserData* d = returnData(user1);
	NPPServerInterface* server = d->server;
	HtmlReturnStatus_Enum status = HTML_RETURN_NO_ANSWER;
	if (request->returnData != nullptr) {
		rsblsb::XMLDocument document;
		document.loadFromText(reinterpret_cast<const char*>(request->returnData));
		status = !(document.name == "PostResponse") && document.name == "Error" ? HTML_RETURN_BAD_ANSWER
																						 : HTML_RETURN_OK;
	}
	tellCaller(d, status, nullptr, 0);
	server->freeRequest(d->id);
}

// RECON: no builder in this build uses it.
void upload_level_callback(HtmlRequest* request, void* user1, void*)
{
	HtmlReturnUserData* d = returnData(user1);
	NPPServerInterface* server = d->server;
	tellCaller(d, request->returnData != nullptr ? HTML_RETURN_OK : HTML_RETURN_NO_ANSWER, nullptr, 0);
	server->freeRequest(d->id);
}

void get_episode_callback(HtmlRequest*, void*, void*) {}
