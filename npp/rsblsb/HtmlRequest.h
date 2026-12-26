#pragma once

#include "List.h"
#include "Mutex.h"
#include "String.h"

namespace rsblsb {
// An HTTP request and, once done, its answer (libRsblsbShared). Layout from
// the constructors, reset and execute (0x04b07550..0x04b08150). RECON: names
// of the fields and enum values.

// How SteamHTMLInterface sends the request (its curl code): a GET with the
// String vars in the query, or a multipart POST of every var. reset() picks
// POST. RECON: names.
enum HtmlRequestType_Enum {
	HTML_REQUEST_GET = 0,
	HTML_REQUEST_POST = 1,
};

// 0 before execute, 1 while running; the rest come from the platform
// through HtmlInterface::callbackRequest: SteamHTMLInterface reports 3 when
// curl completed (whatever the HTTP code) and 2 when it failed or the URL
// was too long. RECON: names; 4 is tested by follow_track_npp_callback.
enum HtmlRequestStatus_Enum {
	HTML_REQUEST_IDLE = 0,
	HTML_REQUEST_RUNNING = 1,
	HTML_REQUEST_FAILED = 2,
	HTML_REQUEST_COMPLETED = 3,
	HTML_REQUEST_STATUS_4 = 4,
};

// A named block of bytes sent with the request (malloc'ed, owned).
struct HTMLBinaryVar {
	String name;        // +0x00
	void* data;         // +0x40
	unsigned int size;  // +0x48
};

class HtmlRequest;
typedef void (*HtmlRequestCallback)(HtmlRequest* request, void* user1, void* user2);

// The platform's HTTP client (SteamHTMLInterface in the game). Abstract.
class HtmlInterface {
public:
	HtmlInterface();                             // 0x04b07480
	virtual ~HtmlInterface();                    // 0x04b074e0 (deleting: 0x04b074b0)
	// RECON: vtable +0x10 and +0x18 from SteamHTMLInterface's overrides
	// (0x04994880, 0x04994900); one more slot follows, meaning unknown.
	virtual void shutdown() = 0;
	virtual void executeRequest(HtmlRequest* request) = 0;

	bool isInitialized();                        // 0x04b07500
	// Makes `request` belong to this interface. 0x04b07510
	void setHTMLInterface(HtmlRequest* request);
	// Records `status` and calls the request's callback. 0x04b07520
	void callbackRequest(HtmlRequest* request, HtmlRequestStatus_Enum status);

	// RECON: names. +0x10 / +0x18 are set by NPPServerInterface::init.
	bool initialized;                            // +0x08
	int timeout;                                 // +0x0c seconds; set by the platform (SteamHTMLInterface: net_http_timeout_time)
	void (*cancelCallback)(void* user, HtmlRequest* request); // +0x10 (cancelRequest in the game)
	void* cancelUser;                            // +0x18
	int lastRequestId;                           // +0x20 numbers the executed requests
	Mutex lock;                                  // +0x28
};

class HtmlRequest {
public:
	HtmlRequest();                                                // 0x04b07550
	HtmlRequest(const String& url, HtmlRequestType_Enum type);    // 0x04b07ab0
	HtmlRequest(const String& url, HtmlRequestCallback callback, void* user1, void* user2,
		HtmlRequestType_Enum type);                               // 0x04b07c20
	~HtmlRequest();                                               // 0x04b077f0

	// Empties the request (no variables, no answer, port 80, type 1).
	void reset();                                                 // 0x04b07680
	// Frees the variables and the answer.
	void free();                                                  // 0x04b07970
	// Hands the request to `html` (numbering it); `callback` gets the
	// answer. Does nothing without an interface.
	void execute(HtmlInterface* html, HtmlRequestCallback callback, void* user1, void* user2); // 0x04b07db0

	void addVar(const String& name, const String& value);         // 0x04993070
	void addBinaryVar(const String& name, const void* data, unsigned int size); // 0x04b07e50
	// Adds an uninitialised block of `size` bytes; returns it, null if it
	// could not be allocated.
	HTMLBinaryVar* addBinaryVarNoCopy(const String& name, unsigned int size); // 0x04b07e80

	// Appends to the answer (kept NUL-terminated).
	void setReturnData(const unsigned char* data, unsigned int size); // 0x04b07fb0
	void clearReturnData();                                       // 0x04b08120
	// Grows the answer by `size` bytes; returns where they start.
	unsigned char* allocReturnData(unsigned int size);            // 0x04b08150

	HtmlInterface* owner;                // +0x00 RECON: name; set by setHTMLInterface only
	String url;                          // +0x08
	HtmlRequestStatus_Enum status;       // +0x48
	HtmlRequestType_Enum type;           // +0x4c
	List<String> vars;                   // +0x50 name, value, name, value, ...
	List<HTMLBinaryVar> binaryVars;      // +0x68
	int id;                              // +0x80 -1 until executed
	int port;                            // +0x84
	unsigned char* returnData;           // +0x88 threadSafeMalloc'ed
	unsigned int returnSize;             // +0x90
	HtmlRequestCallback callback;        // +0x98
	void* user1;                         // +0xa0
	void* user2;                         // +0xa8
};
} // namespace rsblsb
