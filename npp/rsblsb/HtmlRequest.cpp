#include "HtmlRequest.h"

#include <cstdlib>
#include <cstring>

#include "Log.h"
#include "Memory.h"

namespace rsblsb {

// -- HtmlInterface -------------------------------------------------------------------
HtmlInterface::HtmlInterface() : initialized(false), lastRequestId(0) {}

HtmlInterface::~HtmlInterface()
{
	initialized = false;
}

bool HtmlInterface::isInitialized()
{
	return initialized;
}

void HtmlInterface::setHTMLInterface(HtmlRequest* request)
{
	request->owner = this;
}

void HtmlInterface::callbackRequest(HtmlRequest* request, HtmlRequestStatus_Enum status)
{
	request->status = status;
	if (request->callback != nullptr) {
		request->callback(request, request->user1, request->user2);
	}
}

// -- HtmlRequest ---------------------------------------------------------------------
HtmlRequest::HtmlRequest() : returnData(nullptr)
{
	reset();
}

HtmlRequest::HtmlRequest(const String& url, HtmlRequestType_Enum type)
	: url(url), status(HTML_REQUEST_IDLE), type(type), id(-1), port(80), returnData(nullptr), returnSize(0),
	  callback(nullptr), user1(nullptr), user2(nullptr)
{
}

HtmlRequest::HtmlRequest(const String& url, HtmlRequestCallback callback, void* user1, void* user2,
	HtmlRequestType_Enum type)
	: url(url), status(HTML_REQUEST_IDLE), type(type), id(-1), port(80), returnData(nullptr), returnSize(0),
	  callback(callback), user1(user1), user2(user2)
{
}

HtmlRequest::~HtmlRequest()
{
	free();
}

// The variables' storage and each binary variable's block.
namespace {
void freeVars(List<String>& vars, List<HTMLBinaryVar>& binaryVars)
{
	vars.freeData();
	for (int i = 0; i < binaryVars.size(); i++) {
		std::free(binaryVars[i].data);
	}
	binaryVars.freeData();
}
} // namespace

void HtmlRequest::reset()
{
	freeVars(vars, binaryVars);
	url = "";
	port = 80;
	status = HTML_REQUEST_IDLE;
	type = HTML_REQUEST_POST;
	threadSafeFree(returnData);
	returnData = nullptr;
	returnSize = 0;
	callback = nullptr;
	user1 = nullptr;
	user2 = nullptr;
	id = -1;
}

void HtmlRequest::free()
{
	freeVars(vars, binaryVars);
	threadSafeFree(returnData);
	returnData = nullptr;
	returnSize = 0;
	status = HTML_REQUEST_IDLE;
	callback = nullptr;
	user1 = nullptr;
	user2 = nullptr;
}

void HtmlRequest::execute(HtmlInterface* html, HtmlRequestCallback callback, void* user1, void* user2)
{
	if (html == nullptr) {
		return;
	}
	status = HTML_REQUEST_RUNNING;
	html->lock.lock();
	int number = ++html->lastRequestId;
	html->lock.unlock();
	id = number;
	this->callback = callback;
	this->user1 = user1;
	this->user2 = user2;
	html->executeRequest(this);
}

void HtmlRequest::addVar(const String& name, const String& value)
{
	vars.append(name);
	vars.append(value);
}

void HtmlRequest::addBinaryVar(const String& name, const void* data, unsigned int size)
{
	HTMLBinaryVar* var = addBinaryVarNoCopy(name, size);
	std::memcpy(var->data, data, size); // RECON: unchecked, as in the binary
}

HTMLBinaryVar* HtmlRequest::addBinaryVarNoCopy(const String& name, unsigned int size)
{
	HTMLBinaryVar var;
	var.name = name;
	var.data = std::malloc(size);
	if (var.data == nullptr) {
		__RSBLSB_LOG_ERROR("Unable to allocate memory for HTML request binary variable.  Name: %s.  Size: %lu",
			name.c_str(), static_cast<unsigned long>(size));
		return nullptr;
	}
	var.size = size;
	binaryVars.append(var);
	return &binaryVars[binaryVars.size() - 1];
}

void HtmlRequest::setReturnData(const unsigned char* data, unsigned int size)
{
	unsigned char* at = allocReturnData(size);
	if (at != nullptr) {
		std::memcpy(at, data, size);
		returnData[returnSize] = '\0';
	}
}

void HtmlRequest::clearReturnData()
{
	threadSafeFree(returnData);
	returnData = nullptr;
	returnSize = 0;
}

unsigned char* HtmlRequest::allocReturnData(unsigned int size)
{
	if (size == 0) {
		return nullptr;
	}
	unsigned char* old = returnData;
	unsigned int oldSize = returnSize;
	returnSize = oldSize + size;
	returnData = static_cast<unsigned char*>(threadSafeMalloc(oldSize + 1 + size));
	if (old != nullptr) {
		if (oldSize != 0) {
			std::memcpy(returnData, old, oldSize);
		}
		threadSafeFree(old);
	}
	return returnData + oldSize;
}
} // namespace rsblsb
