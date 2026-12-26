// The part of the Steamworks API the game's request code calls (the
// reconstruction's stand-in <steam/steam_api.h>), over API++'s own Steam
// client: SteamUser()->GetAuthSessionTicket hands over a ticket the
// TicketSource makes (src/steam: logged on through a connection manager,
// registered with Steam), and the approval arrives as Steam's would, a
// GetAuthSessionTicketResponse_t delivered by SteamAPI_RunCallbacks.
//
// Timing: the game's HTTP worker reads ticketApproved, unlocks, then locks
// again to wait for authChanged; an approval broadcast in between is lost
// and the worker waits for good (SteamHTMLInterface.cpp, steam_request_url).
// Steam's own approval comes a network round trip later, when the worker is
// waiting; here it is delivered no sooner than kApprovalDelay after the
// ticket, and the latest approval is delivered again every kRepeatApproval
// (a repeat only sets the flag again and wakes the worker).
#include "gameside.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>

#include <steam/steam_api.h>

namespace {

const uint32 kNppAppId = 230270;
const std::chrono::milliseconds kApprovalDelay(250);
const std::chrono::milliseconds kRepeatApproval(2000);

struct Queued {
	GetAuthSessionTicketResponse_t response;
	std::chrono::steady_clock::time_point due;
};

std::mutex lock;
gameside::TicketSource ticketSource;
uint64 steamId = 0;
HAuthTicket lastHandle = 0;
std::map<CCallbackBase*, int> registered;
std::deque<Queued> pending; // delivered by SteamAPI_RunCallbacks once due
bool haveApproval = false;
GetAuthSessionTicketResponse_t lastApproval;
std::chrono::steady_clock::time_point lastDelivery;

void queue(const GetAuthSessionTicketResponse_t& response)
{
	pending.push_back({response, std::chrono::steady_clock::now() + kApprovalDelay});
}

class ApippUser : public ISteamUser {
public:
	HSteamUser GetHSteamUser() override { return 1; }
	bool BLoggedOn() override { return steamId != 0; }
	CSteamID GetSteamID() override { return CSteamID(steamId); }
	HAuthTicket GetAuthSessionTicket(void* buffer, int maxTicket, uint32* ticketSize,
		const SteamNetworkingIdentity*) override
	{
		return makeTicket(buffer, maxTicket, ticketSize);
	}
	void CancelAuthTicket(HAuthTicket) override {}

private:
	// Called on the game's HTTP worker (refreshAuthData): may take a few
	// seconds when a new ticket has to be made.
	HAuthTicket makeTicket(void* buffer, int maxTicket, uint32* ticketSize)
	{
		// The new handle first: from here on no earlier approval is repeated
		// (one would reach the game after its new handle and cancel it).
		gameside::TicketSource source;
		HAuthTicket handle;
		{
			std::lock_guard<std::mutex> guard(lock);
			source = ticketSource;
			handle = ++lastHandle;
			haveApproval = false;
		}
		std::string ticket;
		if (std::getenv("APIPP_TRACE") != nullptr) {
			std::fprintf(stderr, "steam: ticket %u asked for\n", handle);
		}
		const bool ok = source && source(ticket);
		GetAuthSessionTicketResponse_t response;
		std::lock_guard<std::mutex> guard(lock);
		if (!ok || ticket.empty() || static_cast<int>(ticket.size()) > maxTicket) {
			if (ticketSize != nullptr) {
				*ticketSize = 0;
			}
			response.m_hAuthTicket = handle;
			response.m_eResult = static_cast<EResult>(2); // k_EResultFail
			queue(response);
			return handle;
		}
		std::memcpy(buffer, ticket.data(), ticket.size());
		if (ticketSize != nullptr) {
			*ticketSize = static_cast<uint32>(ticket.size());
		}
		response.m_hAuthTicket = handle;
		response.m_eResult = k_EResultOK; // already registered with Steam by the TicketSource
		queue(response);
		return handle;
	}
};

class ApippUtils : public ISteamUtils {
public:
	uint32 GetAppID() override { return kNppAppId; }
};

ApippUser user;
ApippUtils utils;

} // namespace

namespace gameside {

void setSteamAccount(uint64_t id, TicketSource source)
{
	std::lock_guard<std::mutex> guard(lock);
	steamId = id;
	ticketSource = std::move(source);
}

} // namespace gameside

ISteamUser* SteamUser() { return &user; }
ISteamUtils* SteamUtils() { return &utils; }

void SteamAPI_RegisterCallback(CCallbackBase* callback, int id)
{
	std::lock_guard<std::mutex> guard(lock);
	callback->m_nCallbackFlags |= CCallbackBase::k_ECallbackFlagsRegistered;
	callback->m_iCallback = id;
	registered[callback] = id;
}

void SteamAPI_UnregisterCallback(CCallbackBase* callback)
{
	std::lock_guard<std::mutex> guard(lock);
	callback->m_nCallbackFlags &= ~CCallbackBase::k_ECallbackFlagsRegistered;
	registered.erase(callback);
}

extern "C" void SteamAPI_RunCallbacks()
{
	std::deque<GetAuthSessionTicketResponse_t> due;
	std::map<CCallbackBase*, int> targets;
	{
		std::lock_guard<std::mutex> guard(lock);
		const auto now = std::chrono::steady_clock::now();
		while (!pending.empty() && pending.front().due <= now) {
			due.push_back(pending.front().response);
			pending.pop_front();
		}
		for (const GetAuthSessionTicketResponse_t& r : due) {
			haveApproval = r.m_eResult == k_EResultOK;
			lastApproval = r;
			lastDelivery = now;
		}
		// The latest approval again, now and then (see the top).
		if (due.empty() && pending.empty() && haveApproval && now - lastDelivery >= kRepeatApproval &&
			lastApproval.m_hAuthTicket == lastHandle) {
			due.push_back(lastApproval);
			lastDelivery = now;
		}
		targets = registered;
	}
	for (GetAuthSessionTicketResponse_t& response : due) {
		for (auto& target : targets) {
			if (target.second == GetAuthSessionTicketResponse_t::k_iCallback) {
				static HAuthTicket traced = 0; // each ticket once (approvals repeat)
				if (std::getenv("APIPP_TRACE") != nullptr && response.m_hAuthTicket != traced) {
					traced = response.m_hAuthTicket;
					std::fprintf(stderr, "steam: ticket %u: %s delivered\n", response.m_hAuthTicket,
						response.m_eResult == k_EResultOK ? "approval" : "refusal");
				}
				target.first->Run(&response);
			}
		}
	}
}
