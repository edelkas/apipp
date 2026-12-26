#pragma once
// A stand-in for the Steamworks SDK's <steam/steam_api.h>: only what the
// reconstruction uses, with the SDK's names. The interfaces keep the SDK's
// vtable order up to the slots the game calls; the slots it does not call
// are placeholders named after the SDK's methods. The test harness
// implements SteamUser(), SteamUtils() and the callback registration
// (net_harness.cpp); the game build, the offline backend
// (src/platform/steam_offline).

#include <cstddef>
#include <cstdint>

typedef uint32_t uint32;
typedef uint64_t uint64;
typedef int32_t HSteamUser;
typedef uint32 HAuthTicket;
typedef uint64 SteamAPICall_t;
const HAuthTicket k_HAuthTicketInvalid = 0;
struct SteamNetworkingIdentity; // (2026) only passed as null

// The SDK the build follows: 2018 (libnpp.so) or the 2026 update's newer one
// (npp.dll), as NPP_GAME_VERSION (src/NppVersion.h: 2026 when unset). The
// interfaces' slots are the same; some methods gained parameters.
#if !defined(NPP_GAME_VERSION) || NPP_GAME_VERSION >= 2026
#define NPP_STEAM_SDK_2026 1
#else
#define NPP_STEAM_SDK_2026 0
#endif

enum EResult {
	k_EResultOK = 1,
};

class CSteamID {
public:
	CSteamID() : steamId(0) {}
	explicit CSteamID(uint64 id) : steamId(id) {}
	uint64 ConvertToUint64() const { return steamId; }

private:
	uint64 steamId;
};

struct GetAuthSessionTicketResponse_t {
	enum { k_iCallback = 163 }; // k_iSteamUserCallbacks + 63
	HAuthTicket m_hAuthTicket;
	EResult m_eResult;
};

class ISteamUser {
public:
	virtual HSteamUser GetHSteamUser() = 0; // +0x00
	virtual bool BLoggedOn() = 0;           // +0x08
	virtual CSteamID GetSteamID() = 0;      // +0x10
	virtual void InitiateGameConnection() {}
	virtual void TerminateGameConnection() {}
	virtual void TrackAppUsageEvent() {}
	virtual void GetUserDataFolder() {}
	virtual void StartVoiceRecording() {}
	virtual void StopVoiceRecording() {}
	virtual void GetAvailableVoice() {}
	virtual void GetVoice() {}
	virtual void DecompressVoice() {}
	virtual void GetVoiceOptimalSampleRate() {}
#if NPP_STEAM_SDK_2026
	// SteamUser023: the remote identity, null for any (npp.dll 0x10444175
	// pushes 4 arguments; with thiscall the callee pops them).
	virtual HAuthTicket GetAuthSessionTicket(void* ticket, int maxTicket, uint32* ticketSize,
		const SteamNetworkingIdentity* identity) = 0; // +0x68 (x86 +0x34)
	// SteamUser023 adds it here, so every later slot moves down one: npp.dll
	// calls CancelAuthTicket at +0x44 (x86; 0x10443d40, 0x10444270). Found
	// with the real steam_api.dll (30u): without it, CancelAuthTicket landed
	// on EndAuthSession, which pops a CSteamID (8 bytes) and so unbalanced
	// the caller's stack.
	virtual void GetAuthTicketForWebApi() {}
#else
	virtual HAuthTicket GetAuthSessionTicket(void* ticket, int maxTicket, uint32* ticketSize) = 0; // +0x68
#endif
	virtual void BeginAuthSession() {}
	virtual void EndAuthSession() {}
	virtual void CancelAuthTicket(HAuthTicket ticket) = 0; // 2018 +0x80; 2026 x86 +0x44
};

enum EFloatingGamepadTextInputMode {
	k_EFloatingGamepadTextInputModeModeSingleLine = 0,
	k_EFloatingGamepadTextInputModeModeMultipleLines = 1,
	k_EFloatingGamepadTextInputModeModeEmail = 2,
	k_EFloatingGamepadTextInputModeModeNumeric = 3,
};

// The floating gamepad keyboard was closed.
struct FloatingGamepadTextInputDismissed_t {
	enum { k_iCallback = 738 }; // k_iSteamUtilsCallbacks + 38
};

class ISteamUtils {
public:
	virtual void GetSecondsSinceAppActive() {}
	virtual void GetSecondsSinceComputerActive() {}
	virtual void GetConnectedUniverse() {}
	virtual void GetServerRealTime() {}
	virtual void GetIPCountry() {}
	virtual void GetImageSize() {}
	virtual void GetImageRGBA() {}
	virtual void GetCSERIPPort() {}
	virtual void GetCurrentBatteryPower() {}
	virtual uint32 GetAppID() = 0; // +0x48
	// The rest in the SDK's order (npp.dll, x86: IsSteamInBigPictureMode
	// at +0x68, IsSteamRunningOnSteamDeck +0x88, ShowFloatingGamepadTextInput
	// +0x8c, DismissFloatingGamepadTextInput +0x94). Defaults for the fakes.
	virtual void SetOverlayNotificationPosition() {}
	virtual void IsAPICallCompleted() {}
	virtual void GetAPICallFailureReason() {}
	virtual void GetAPICallResult() {}
	virtual void RunFrame() {}
	virtual void GetIPCCallCount() {}
	virtual void SetWarningMessageHook() {}
	virtual void IsOverlayEnabled() {}
	virtual void BOverlayNeedsPresent() {}
	virtual void CheckFileSignature() {}
	virtual void ShowGamepadTextInput() {}
	virtual void GetEnteredGamepadTextLength() {}
	virtual void GetEnteredGamepadTextInput() {}
	virtual void GetSteamUILanguage() {}
	virtual void IsSteamRunningInVR() {}
	virtual void SetOverlayNotificationInset() {}
	virtual bool IsSteamInBigPictureMode() { return false; }
	virtual void StartVRDashboard() {}
	virtual void IsVRHeadsetStreamingEnabled() {}
	virtual void SetVRHeadsetStreamingEnabled() {}
	virtual void IsSteamChinaLauncher() {}
	virtual void InitFilterText() {}
	virtual void FilterText() {}
	virtual void GetIPv6ConnectivityState() {}
	virtual bool IsSteamRunningOnSteamDeck() { return false; }
	virtual bool ShowFloatingGamepadTextInput(EFloatingGamepadTextInputMode mode, int x, int y, int width, int height)
	{
		return false;
	}
	virtual void SetGameLauncherMode() {}
	virtual bool DismissFloatingGamepadTextInput() { return false; }
};

// Only the slots the game calls are typed; the rest keep the offsets.
class ISteamRemoteStorage {
public:
	virtual bool FileWrite(const char* file, const void* data, int size) // +0x00 (2026)
	{
		(void)file, (void)data, (void)size;
		return false;
	}
	virtual int FileRead(const char* file, void* data, int size) = 0; // +0x08
	virtual SteamAPICall_t FileWriteAsync(const char* file, const void* data, uint32 size) = 0; // +0x10
	virtual void FileReadAsync() {}
	virtual void FileReadAsyncComplete() {}
	virtual void FileForget() {}
	virtual bool FileDelete(const char* file) { (void)file; return false; } // +0x30
	virtual void FileShare() {}
	virtual void SetSyncPlatforms() {}
	virtual void FileWriteStreamOpen() {}
	virtual void FileWriteStreamWriteChunk() {}
	virtual void FileWriteStreamClose() {}
	virtual void FileWriteStreamCancel() {}
	virtual bool FileExists(const char* file) = 0; // +0x68
	virtual void FilePersisted() {}
	virtual int GetFileSize(const char* file) = 0; // +0x78
	virtual long long GetFileTimestamp(const char* file) = 0; // +0x80
	virtual void GetSyncPlatforms() {}
	virtual int GetFileCount() { return 0; } // +0x90 (2026)
	virtual const char* GetFileNameAndSize(int index, int* size) // +0x98 (2026)
	{
		(void)index;
		*size = 0;
		return "";
	}
	virtual void GetQuota() {}
	virtual bool IsCloudEnabledForAccount() = 0; // +0xa8
	virtual bool IsCloudEnabledForApp() = 0;     // +0xb0
};

// Only the slots the game calls are typed (RequestCurrentStats in
// NPPGame::init, the achievements in unlockTrophy). The 2026 SDK's
// interface (STEAMUSERSTATS_INTERFACE_VERSION013) has no
// RequestCurrentStats, so every slot moves up one: npp.dll calls
// GetAchievement at +0x14, SetAchievement at +0x18 and StoreStats at +0x24
// (x86; unlockTrophy 0x10504fd0, syncTrophies 0x104fd730), and its init asks
// for no stats.
class ISteamUserStats {
public:
#if !NPP_STEAM_SDK_2026
	virtual bool RequestCurrentStats() = 0; // +0x00 (2018 only)
#endif
	virtual void GetStatInt32() {}
	virtual void GetStatFloat() {}
	virtual void SetStatInt32() {}
	virtual void SetStatFloat() {}
	virtual void UpdateAvgRateStat() {}
	virtual bool GetAchievement(const char* name, bool* achieved) = 0; // 2018 +0x30; 2026 x86 +0x14
	virtual bool SetAchievement(const char* name) = 0;                 // 2018 +0x38; 2026 x86 +0x18
	virtual void ClearAchievement() {}
	virtual void GetAchievementAndUnlockTime() {}
	virtual bool StoreStats() = 0; // 2018 +0x50; 2026 x86 +0x24
};

// Only the slot the 2026 main calls is typed (the starting language).
class ISteamApps {
public:
	virtual bool BIsSubscribed() { return false; }
	virtual bool BIsLowViolence() { return false; }
	virtual bool BIsCybercafe() { return false; }
	virtual bool BIsVACBanned() { return false; }
	virtual const char* GetCurrentGameLanguage() = 0; // +0x10 (x86)
};

ISteamUser* SteamUser();
ISteamUserStats* SteamUserStats();
ISteamRemoteStorage* SteamRemoteStorage();
ISteamUtils* SteamUtils();
ISteamApps* SteamApps();

// Startup and shutdown (the executable's main). SteamAPI_InitEx is an
// inline wrapper in the SDK (over SteamInternal_SteamAPI_Init), a function
// here.
typedef char SteamErrMsg[1024];
enum ESteamAPIInitResult {
	k_ESteamAPIInitResult_OK = 0,
	k_ESteamAPIInitResult_FailedGeneric = 1,
	k_ESteamAPIInitResult_NoSteamClient = 2,
	k_ESteamAPIInitResult_VersionMismatch = 3,
};
extern "C" bool SteamAPI_RestartAppIfNecessary(uint32 ownAppId);
ESteamAPIInitResult SteamAPI_InitEx(SteamErrMsg* outErrMsg);
bool SteamAPI_Init();
extern "C" void SteamAPI_Shutdown();

// Crash dumps (the Windows engine's structured-exception translator).
extern "C" void SteamAPI_SetMiniDumpComment(const char* msg);
extern "C" void SteamAPI_WriteMiniDump(uint32 uStructuredExceptionCode, void* pvExceptionInfo, uint32 uBuildID);

// Callbacks: an object registered with Steam, which calls Run with the
// result.
class CCallbackBase {
public:
	CCallbackBase() : m_nCallbackFlags(0), m_iCallback(0) {}
	virtual void Run(void* param) = 0;
	virtual void Run(void* param, bool ioFailure, uint64 apiCall) = 0;
	virtual int GetCallbackSizeBytes() = 0;

protected:
	enum { k_ECallbackFlagsRegistered = 0x01, k_ECallbackFlagsGameServer = 0x02 };
	unsigned char m_nCallbackFlags;
	int m_iCallback;
	friend void SteamAPI_RegisterCallback(CCallbackBase* callback, int id);
	friend void SteamAPI_UnregisterCallback(CCallbackBase* callback);
};

void SteamAPI_RegisterCallback(CCallbackBase* callback, int id);
void SteamAPI_UnregisterCallback(CCallbackBase* callback);
// Runs the registered callbacks whose results arrived (once a frame; the
// engine's frame loop).
extern "C" void SteamAPI_RunCallbacks();

template <class T, class P, bool bGameServer>
class CCallback : protected CCallbackBase {
public:
	typedef void (T::*func_t)(P*);
	CCallback(T* obj, func_t func) : m_pObj(nullptr), m_Func(nullptr)
	{
		if (obj != nullptr && func != nullptr) {
			Register(obj, func);
		}
	}
	~CCallback()
	{
		if (m_nCallbackFlags & k_ECallbackFlagsRegistered) {
			SteamAPI_UnregisterCallback(this);
		}
	}
	void Register(T* obj, func_t func)
	{
		m_pObj = obj;
		m_Func = func;
		SteamAPI_RegisterCallback(this, P::k_iCallback);
	}
	void Run(void* param) override { (m_pObj->*m_Func)(static_cast<P*>(param)); }
	void Run(void* param, bool, uint64) override { Run(param); }
	int GetCallbackSizeBytes() override { return sizeof(P); }

protected:
	T* m_pObj;
	func_t m_Func;
};

#define STEAM_CALLBACK_4(thisclass, func, param, var) \
	CCallback<thisclass, param, false> var;           \
	void func(param* pParam)

// The SDK's member-less form: a nested callback class that finds its owner
// by its own offset (registered when the owner is constructed).
template <int sizeof_P>
class CCallbackImpl : protected CCallbackBase {
public:
	~CCallbackImpl()
	{
		if (m_nCallbackFlags & k_ECallbackFlagsRegistered) {
			SteamAPI_UnregisterCallback(this);
		}
	}

protected:
	void Run(void* param, bool, uint64) override { Run(param); }
	int GetCallbackSizeBytes() override { return sizeof_P; }
	void Register(int id) { SteamAPI_RegisterCallback(this, id); }
	using CCallbackBase::Run;
};

#define STEAM_CALLBACK_3(thisclass, func, param)                                                          \
	struct CCallbackInternal_##func : private CCallbackImpl<sizeof(param)> {                              \
		CCallbackInternal_##func() { this->Register(param::k_iCallback); }                                \
		CCallbackInternal_##func(const CCallbackInternal_##func&) { this->Register(param::k_iCallback); } \
		CCallbackInternal_##func& operator=(const CCallbackInternal_##func&) { return *this; }            \
                                                                                                          \
	private:                                                                                              \
		void Run(void* pvParam) override                                                                  \
		{                                                                                                 \
			thisclass* owner = reinterpret_cast<thisclass*>(reinterpret_cast<char*>(this) -                \
				offsetof(thisclass, m_steamcallback_##func));                                              \
			owner->func(static_cast<param*>(pvParam));                                                    \
		}                                                                                                 \
	} m_steamcallback_##func;                                                                             \
	void func(param* pParam)

// STEAM_CALLBACK(class, func, param[, var]) picks the form by its count.
#define STEAM_CALLBACK_EXPAND(x) x
#define STEAM_CALLBACK_PICK(_1, _2, _3, _4, NAME, ...) NAME
#define STEAM_CALLBACK(...) \
	STEAM_CALLBACK_EXPAND(STEAM_CALLBACK_PICK(__VA_ARGS__, STEAM_CALLBACK_4, STEAM_CALLBACK_3, , )(__VA_ARGS__))

// Call results: an object registered for one API call's result.
extern "C" void SteamAPI_RegisterCallResult(CCallbackBase* callback, SteamAPICall_t call);
extern "C" void SteamAPI_UnregisterCallResult(CCallbackBase* callback, SteamAPICall_t call);

template <class T, class P>
class CCallResult : public CCallbackBase {
public:
	typedef void (T::*func_t)(P*, bool);
	CCallResult() : m_hAPICall(0), m_pObj(nullptr), m_Func(nullptr) { m_iCallback = P::k_iCallback; }
	~CCallResult() { Cancel(); }
	void Set(SteamAPICall_t call, T* obj, func_t func)
	{
		if (m_hAPICall != 0) {
			SteamAPI_UnregisterCallResult(this, m_hAPICall);
		}
		m_hAPICall = call;
		m_pObj = obj;
		m_Func = func;
		if (call != 0) {
			SteamAPI_RegisterCallResult(this, call);
		}
	}
	void Cancel()
	{
		if (m_hAPICall != 0) {
			SteamAPI_UnregisterCallResult(this, m_hAPICall);
			m_hAPICall = 0;
		}
	}
	void Run(void* param) override
	{
		m_hAPICall = 0;
		(m_pObj->*m_Func)(static_cast<P*>(param), false);
	}
	void Run(void* param, bool ioFailure, uint64 call) override
	{
		if (call == m_hAPICall) {
			m_hAPICall = 0;
			(m_pObj->*m_Func)(static_cast<P*>(param), ioFailure);
		}
	}
	int GetCallbackSizeBytes() override { return sizeof(P); }

private:
	SteamAPICall_t m_hAPICall; // +0x10
	T* m_pObj;                 // +0x18
	func_t m_Func;             // +0x20
};

struct RemoteStorageFileWriteAsyncComplete_t {
	enum { k_iCallback = 1307 };
	int m_eResult;
};
