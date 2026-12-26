#pragma once

#include "../NppVersion.h"
#include "../rsblsb/HtmlRequest.h"
#include "../rsblsb/Mutex.h"
#include "../rsblsb/ThreadBody.h"

#include <cstddef>
#include <curl/curl.h>
#include <steam/steam_api.h>

// The game's HTTP client: libcurl on a worker thread (steam_request_url),
// one request at a time, each signed with the player's Steam auth ticket.
// 0x10004f8 bytes in libnpp.so, 0x10003a0 in npp.dll (x86). The request goes to
// server_name/server_endpoint/<url> (or to server_bin, with the url as the
// `request` variable, when server_override is set) with app_id, steam_id,
// user_id and steam_auth in the query. RECON: member names.
class SteamHTMLInterface : public rsblsb::HtmlInterface {
public:
	SteamHTMLInterface();                                       // 0x049943e0
	~SteamHTMLInterface() override;                             // 0x049946d0 (deleting: 0x049946b0)
	// Starts the worker (as the constructor does). 0x04994640
	void init();
	// Stops the worker and gives back the ticket. 0x04994880
	void shutdown() override;
	// Makes `request` the next one; a request still waiting is cancelled
	// (HtmlInterface::cancelCallback). 0x04994900
	void executeRequest(rsblsb::HtmlRequest* request) override;
	// Asks Steam for a new auth ticket (approved later by
	// onAuthSessionTicketResponse). 0x04994190
	void refreshAuthData();
	// RECON: unused; forwards to callbackRequest. 0x04994310
	void _callbackRequest(rsblsb::HtmlRequest* request, rsblsb::HtmlRequestStatus_Enum status);

	// Steam's answer about the ticket. 0x04994320 (run by
	// CCallback::Run, 0x049949a0)
	STEAM_CALLBACK(SteamHTMLInterface, onAuthSessionTicketResponse, GetAuthSessionTicketResponse_t,
		authTicketCallback);                                     // +0x58

	// RECON: the worker takes the handle of its number (+0x1000170), so
	// +0x80 is probably an array; only [0] is ever set.
	CURL* curl;                                                 // +0x80
	unsigned char unknown88[0x1000000];                         // +0x88 RECON: never seen used
	rsblsb::ThreadBody worker;                                  // +0x1000088
	rsblsb::Mutex requestLock;                                  // +0x1000138
	rsblsb::HtmlRequest* nextRequest;                           // +0x1000168
	unsigned int numWorkers;                                    // +0x1000170 numbers the workers
	bool started;                                               // +0x1000174
	// The auth data, read by the worker under authLock; authChanged is
	// broadcast when Steam answers about the ticket. The worker waits on it
	// (pthread_cond_wait, a cancellation point: see shutdown).
	rsblsb::Mutex authLock;                                     // +0x1000178 (x86 +0x1000074)
	rsblsb::WaitCondition authChanged;                          // +0x10001a8 (x86 +0x100007c)
	uint64 steamId;                                             // +0x10001d8 (x86 +0x1000080)
	uint32 appId;                                               // +0x10001e0
	unsigned char ticket[0x100];                                // +0x10001e4
	char ticketText[0x204];                                     // +0x10002e4 the ticket in hex
	uint32 ticketSize;                                          // +0x10004e8 (x86 +0x1000390)
	HAuthTicket ticketHandle;                                   // +0x10004ec
	bool ticketApproved;                                        // +0x10004f0
};
// npp.dll (constructor 0x10443910, destructor 0x10443d40).
NPP_LAYOUT_ASSERT_X86(offsetof(SteamHTMLInterface, authTicketCallback) == 0x20 &&
	offsetof(SteamHTMLInterface, curl) == 0x34 && offsetof(SteamHTMLInterface, worker) == 0x1000038 &&
	offsetof(SteamHTMLInterface, requestLock) == 0x1000060 && offsetof(SteamHTMLInterface, nextRequest) == 0x1000068 &&
	offsetof(SteamHTMLInterface, started) == 0x1000070 && offsetof(SteamHTMLInterface, authLock) == 0x1000074 &&
	offsetof(SteamHTMLInterface, authChanged) == 0x100007c && offsetof(SteamHTMLInterface, steamId) == 0x1000080 &&
	offsetof(SteamHTMLInterface, ticket) == 0x100008c && offsetof(SteamHTMLInterface, ticketSize) == 0x1000390 &&
	offsetof(SteamHTMLInterface, ticketApproved) == 0x1000398 && sizeof(SteamHTMLInterface) == 0x10003a0,
	"npp.dll's SteamHTMLInterface");

// The worker thread: `body` is the interface's ThreadBody. Returns when the
// body stops running. 0x04993460
void* steam_request_url(void* body);
// libcurl's write callback: appends to the request's answer. RECON: the
// binary's signature has unsigned ints for curl's size_t. 0x04993440
size_t writeMemoryCallback(char* data, size_t size, size_t count, void* request);
