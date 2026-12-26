#include "SteamHTMLInterface.h"

#include "../physics/external.h"
#include "../rsblsb/Log.h"
#include "../rsblsb/Svars.h"

#include <cstring>
#include "../game/NPPCache.h"

#ifndef NPP_KEEP_ORIGINAL_EXIT_RACE
#define NPP_KEEP_ORIGINAL_EXIT_RACE 0 // set by the game build (CMakeLists.txt)
#endif

using rsblsb::HtmlRequest;
using rsblsb::String;

namespace {
const unsigned int kMaxUrlLength = 0x1000;
// The server's answer when the ticket was refused: authenticate again and
// resend.
const char* const kAuthenticateAgain = "-1337";
const int kAuthenticateAgainValue = -1337;

// Hex, high nibble first. RECON: inlined; only its `digits` survives
// (_ZZ17byteArrayToStringPKhjPcE6digits).
void byteArrayToString(const unsigned char* bytes, unsigned int size, char* out)
{
	static const char* digits = "0123456789ABCDEF";
	for (unsigned int i = 0; i < size; i++) {
		out[2 * i] = digits[bytes[i] >> 4];
		out[2 * i + 1] = digits[bytes[i] & 0xf];
	}
	out[2 * size] = 0;
}

bool debugCurl()
{
	return rsblsb::shared::getSvars()->getBool("sys_debug_curl");
}

// Sends `request` once. Returns whether the worker keeps it: to send it
// again (the server asked for a new ticket) or, for a URL that is too long,
// after reporting it failed (RECON: so the binary reports it again on every
// pass, a bug).
bool sendRequest(SteamHTMLInterface* html, CURL* curl, HtmlRequest* request, uint64 steamId, uint32 appId)
{
	String& url = request->url;
	if (static_cast<unsigned int>(url.getLength()) >= kMaxUrlLength) {
		rsblsb::__RSBLSB_LOG_ERROR("Unable to process HTML request, URL too long: %s", url.c_str());
		html->callbackRequest(request, rsblsb::HTML_REQUEST_FAILED);
		return true;
	}
	const int userId = npp_cache->stats->userId;
	const char* serverName = nvars->getString("server_name");
	const char* serverEndpoint = nvars->getString("server_endpoint");
	const bool serverOverride = nvars->getBool("server_override");
#if !NPP_2026
	nvars->getString("server_bin"); // RECON: looked up here and not used (2026 drops it)
#endif
	curl_httppost* form = nullptr;
	curl_httppost* formLast = nullptr;

	String address;
	curl_easy_reset(curl);
	if (!serverOverride) {
		address.appendFormat("%s/%s/%s", serverName, serverEndpoint, url.c_str());
	}
	else {
		address.appendFormat("%s", nvars->getString("server_bin"));
	}
	curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeMemoryCallback);
	curl_easy_setopt(curl, CURLOPT_WRITEDATA, request);
	curl_easy_setopt(curl, CURLOPT_USERAGENT, "libcurl-agent/1.0");
	curl_easy_setopt(curl, CURLOPT_PORT, static_cast<long>(request->port));
	curl_easy_setopt(curl, CURLOPT_TIMEOUT, static_cast<long>(html->timeout));

	// Who asks: the player's Steam ids and ticket, and the server's id.
	String auth;
	if (serverOverride) {
		auth.appendFormat("request=%s&", url.c_str());
	}
	auth.appendFormat("app_id=%u&steam_id=%llu", appId, static_cast<unsigned long long>(steamId));
	if (userId != -1) {
		auth.appendFormat("&user_id=%d", userId);
	}
	auth.append("&steam_auth=");
	auth.append(html->ticketText);

	// A GET carries the variables in the query; the same String then lists
	// them for the debug log.
	String vars;
	if (request->type == rsblsb::HTML_REQUEST_GET) {
		curl_easy_setopt(curl, CURLOPT_HTTPGET, 1L);
		for (int i = 0; i < request->vars.size(); i += 2) {
			const String& name = request->vars[i];
			const String& value = request->vars[i + 1];
			char* escapedName = curl_easy_escape(curl, name.c_str(), name.getLength());
			char* escapedValue = curl_easy_escape(curl, value.c_str(), value.getLength());
			vars.appendFormat("&%s=%s", escapedName, escapedValue);
			curl_free(escapedName);
			curl_free(escapedValue);
		}
	}
	String full(address);
	full.append("?");
	full.append(auth);
	full.append(vars);
	curl_easy_setopt(curl, CURLOPT_URL, full.c_str());

	// A POST sends every variable as a form field.
	curl_slist* headers = nullptr;
	if (request->type == rsblsb::HTML_REQUEST_POST) {
		if (userId != -1) {
			String id(userId);
			curl_formadd(&form, &formLast, CURLFORM_COPYNAME, "user_id", CURLFORM_COPYCONTENTS, id.c_str(),
				CURLFORM_END);
		}
		for (int i = 0; i < request->vars.size(); i += 2) {
			const char* name = request->vars[i].c_str();
			const char* value = request->vars[i + 1].c_str();
			curl_formadd(&form, &formLast, CURLFORM_COPYNAME, name, CURLFORM_COPYCONTENTS, value, CURLFORM_END);
			vars.appendFormat("\"%s\":\"%s\" ", name, value);
		}
		for (int i = 0; i < request->binaryVars.size(); i++) {
			const rsblsb::HTMLBinaryVar& var = request->binaryVars[i];
			curl_formadd(&form, &formLast, CURLFORM_COPYNAME, var.name.c_str(), CURLFORM_BUFFER, var.name.c_str(),
				CURLFORM_BUFFERPTR, var.data, CURLFORM_BUFFERLENGTH, static_cast<long>(var.size), CURLFORM_END);
		}
		headers = curl_slist_append(nullptr, "Cache-Control: no-cache");
		curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
		curl_easy_setopt(curl, CURLOPT_HTTPPOST, form);
	}
	if (debugCurl()) {
		rsblsb::__RSBLSB_LOG_NORMAL("CURL %s request: %s VARS: %s",
			request->type == rsblsb::HTML_REQUEST_POST ? "POST" : "GET", address.c_str(), vars.c_str());
	}

	CURLcode result = curl_easy_perform(curl);
#if !NPP_2026
	// 2026 (npp.dll 0x10444300) logs nothing here.
	if (result != CURLE_OK) {
		rsblsb::__RSBLSB_LOG_ERROR("SteamHTMLInterface.cc, curl_easy_perform, returned error code: %i", result);
	}
#endif
	double time;
	curl_easy_getinfo(curl, CURLINFO_TOTAL_TIME, &time); // RECON: not used
	long httpCode;
	curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpCode);
	if (httpCode == 200) {
		String answer(reinterpret_cast<const char*>(request->returnData));
		if (request->returnSize == std::strlen(kAuthenticateAgain) && answer.asInt() == kAuthenticateAgainValue) {
			if (debugCurl()) {
				rsblsb::__RSBLSB_LOG_NORMAL("CURL: need to authenticate and try again");
			}
			html->refreshAuthData();
			request->clearReturnData();
			// RECON: the form and the header list are not freed here.
			return true;
		}
		if (debugCurl()) {
			rsblsb::__RSBLSB_LOG_NORMAL("CURL response: %s", answer.c_str());
		}
	}
	else if (debugCurl()) {
		rsblsb::__RSBLSB_LOG_NORMAL("CURL request failed");
	}
	// Completed whatever the HTTP code, as long as curl got an answer.
	html->callbackRequest(request, result == CURLE_OK ? rsblsb::HTML_REQUEST_COMPLETED : rsblsb::HTML_REQUEST_FAILED);
	if (form != nullptr) {
		curl_formfree(form);
	}
	if (headers != nullptr) {
		curl_slist_free_all(headers);
	}
	return false;
}
} // namespace

size_t writeMemoryCallback(char* data, size_t size, size_t count, void* request)
{
	unsigned int bytes = static_cast<unsigned int>(size) * static_cast<unsigned int>(count);
	static_cast<HtmlRequest*>(request)->setReturnData(reinterpret_cast<const unsigned char*>(data), bytes);
	return bytes;
}

void* steam_request_url(void* body)
{
	rsblsb::ThreadBody* worker = static_cast<rsblsb::ThreadBody*>(body);
	SteamHTMLInterface* html = static_cast<SteamHTMLInterface*>(worker->user);
	html->requestLock.lock();
	unsigned int number = html->numWorkers++;
	html->requestLock.unlock();
	CURL* curl = (&html->curl)[number];

	HtmlRequest* request = nullptr;
	for (;;) {
		if (!worker->isRunning()) {
			return nullptr;
		}
		html->authLock.lock();
		uint64 steamId = html->steamId;
		uint32 appId = html->appId;
		uint32 ticketSize = html->ticketSize;
		HAuthTicket ticketHandle = html->ticketHandle;
		bool approved = html->ticketApproved;
		html->authLock.unlock();
		if (ticketHandle == k_HAuthTicketInvalid || !approved || steamId == 0 || appId == 0 || ticketSize == 0) {
			// No usable ticket: ask for a new one if this one was approved
			// (RECON: and so is incomplete), then wait for Steam's answer.
			if (approved) {
				html->refreshAuthData();
			}
			html->authLock.lock();
			html->authChanged.wait(html->authLock);
			html->authLock.unlock();
		}
		// RECON: the values read before the wait are used after it.
		bool keep = request != nullptr;
		if (approved && request != nullptr) {
			keep = sendRequest(html, curl, request, steamId, appId);
			if (!keep) {
				request = nullptr;
			}
		}
		if (!keep) {
			html->requestLock.lock();
			if (html->nextRequest != nullptr) {
				request = html->nextRequest;
				html->nextRequest = nullptr;
			}
			html->requestLock.unlock();
		}
		if (!worker->continueRunning(request != nullptr)) {
			return nullptr;
		}
	}
}

SteamHTMLInterface::SteamHTMLInterface()
	: authTicketCallback(this, &SteamHTMLInterface::onAuthSessionTicketResponse), curl(nullptr),
	  nextRequest(nullptr), numWorkers(0), started(false), steamId(0), appId(0),
	  ticketSize(0), // RECON: not set in the binary when Steam is not running
	  ticketHandle(k_HAuthTicketInvalid), ticketApproved(false)
{
	// RECON: the binary inlines init() here.
	init();
}

SteamHTMLInterface::~SteamHTMLInterface()
{
	shutdown();
}

void SteamHTMLInterface::init()
{
	refreshAuthData();
	nextRequest = nullptr;
	numWorkers = 0;
	timeout = rsblsb::shared::getSvars()->getInt("net_http_timeout_time");
	curl = curl_easy_init();
	worker.create(steam_request_url, this);
	started = true;
	initialized = true;
}

void SteamHTMLInterface::shutdown()
{
	if (!started) {
		return;
	}
#if NPP_PTHREADS && !NPP_KEEP_ORIGINAL_EXIT_RACE
	// Ours: wait for the cancelled worker to stop. The originals do not, and
	// the caller (NPPServerInterface::shutdown) deletes the interface at
	// once; the worker, cancelled in authChanged's pthread_cond_wait, then
	// relocks authLock in the freed object (pthreads' cancellation cleanup)
	// and the game crashes on some exits. NPP_KEEP_ORIGINAL_EXIT_RACE=1
	// restores that. The worker stops at its next cancellation point (a wait;
	// a request in flight finishes first, within net_http_timeout_time).
	const bool joinWorker = worker.created;
	const pthread_t workerThread = worker.thread;
	worker.cancel();
	if (joinWorker) {
		pthread_join(workerThread, nullptr);
	}
#else
	worker.cancel();
#endif
	curl_easy_cleanup(curl);
	if (ticketHandle != k_HAuthTicketInvalid) {
		SteamUser()->CancelAuthTicket(ticketHandle);
	}
	ticketHandle = k_HAuthTicketInvalid;
	ticketApproved = false;
	ticketSize = 0;
	steamId = 0;
	appId = 0;
	started = false;
}

void SteamHTMLInterface::executeRequest(HtmlRequest* request)
{
	setHTMLInterface(request);
	requestLock.lock();
	if (nextRequest != nullptr) {
		cancelCallback(cancelUser, nextRequest);
	}
	nextRequest = request;
	requestLock.unlock();
	// RECON: the binary returns true.
	worker.lock.lock();
	bool hasWork = worker.hasWork;
	worker.lock.unlock();
	if (!hasWork) {
		worker.execute();
	}
}

void SteamHTMLInterface::refreshAuthData()
{
	authLock.lock();
	ticketApproved = false;
	steamId = SteamUser() != nullptr ? SteamUser()->GetSteamID().ConvertToUint64() : 0;
	appId = SteamUtils()->GetAppID();
#if NPP_STEAM_SDK_2026
	// 2026: any remote identity (null; npp.dll 0x10444175).
	ticketHandle = SteamUser() != nullptr ? SteamUser()->GetAuthSessionTicket(ticket, sizeof(ticket), &ticketSize, nullptr)
	                                      : k_HAuthTicketInvalid;
#else
	ticketHandle = SteamUser() != nullptr ? SteamUser()->GetAuthSessionTicket(ticket, sizeof(ticket), &ticketSize)
	                                      : k_HAuthTicketInvalid;
#endif
	byteArrayToString(ticket, ticketSize, ticketText);
	if (rsblsb::shared::getSvars()->getBool("sys_debug_curl")) {
		rsblsb::__RSBLSB_LOG_NORMAL("Asking Steam servers to approve authTicket for App %d, Steam User %d", appId,
			steamId);
		rsblsb::__RSBLSB_LOG_NORMAL(ticketText); // RECON: the ticket as the format
	}
	authLock.unlock();
}

void SteamHTMLInterface::_callbackRequest(HtmlRequest* request, rsblsb::HtmlRequestStatus_Enum status)
{
	callbackRequest(request, status);
}

void SteamHTMLInterface::onAuthSessionTicketResponse(GetAuthSessionTicketResponse_t* response)
{
	authLock.lock();
	if (response->m_eResult == k_EResultOK && response->m_hAuthTicket == ticketHandle) {
		if (rsblsb::shared::getSvars()->getBool("sys_debug_curl")) {
			rsblsb::__RSBLSB_LOG_NORMAL("Auth code has been approved by Steam servers");
		}
		ticketApproved = true;
	}
	else {
		if (rsblsb::shared::getSvars()->getBool("sys_debug_curl")) {
			rsblsb::__RSBLSB_LOG_NORMAL("Auth code was not approved by Steam servers");
		}
		ticketHandle = k_HAuthTicketInvalid;
		ticketApproved = false;
	}
	authLock.unlock();
	authChanged.broadcast();
}
