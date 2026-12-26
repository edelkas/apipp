#pragma once

#include "SharedApi.h"

// The audio engine: FMOD Ex underneath (FmodEx.h). Sound effects are loaded
// from memory into 0x200 slots and played as one-shots (playEvent, at most
// once per slot a frame) or loops (playLoop, in the "looping" channel group
// that tempMuteAllSounds pauses). Music comes from Soundtrack.fsb, an
// encrypted FMOD sound bank whose sub-sounds are indexed by name
// (registerBGM / indexBGMTracks), or else from Music/<name>.
// Layout from the constructor (0x04aea8e0) and the users.
#include "../NppVersion.h"
#include "Dictionary.h"
#include "FmodEx.h"
#include "List.h"
#include "Mutex.h"
#include "String.h"

#include <cstddef>

namespace rsblsb {

// RECON: names. The slot's type before loading is 3.
enum SoundType_Enum {
	SOUND_TYPE_WAV = 0,
	SOUND_TYPE_MP3 = 1,
	SOUND_TYPE_OGG = 2,
	SOUND_TYPE_NONE = 3,
};

// One sound effect slot (0x28 bytes).
struct SoundSlot {
	FMOD::Sound* sound = nullptr;        // +0x00
	void* unknown08 = nullptr;           // +0x08 (x86 +0x04) RECON: never used; pointer-sized (x86 slots are 0x1c bytes)
	int playing = 0;                     // +0x10 channels started minus channels ended
	bool playedThisFrame = false;        // +0x14 cleared by update
	int unknown18 = 0;                   // +0x18 RECON: never used
	bool unknown1c = false;              // +0x1c RECON: cleared by loadSound, never read
	SoundType_Enum type = SOUND_TYPE_NONE; // +0x20
};

// A playing sound as playEvent / playLoop return it (in RAX:RDX).
struct ChannelHandle {
	SoundSlot* sound = nullptr;      // +0x00
	FMOD::Channel* channel = nullptr; // +0x08
};

// The last channels a slot started (0x60 bytes): a ring of 5. RECON: names.
struct RecentChannels {
	std::size_t next = 0;  // +0x00 where the next one goes (0..4); x86 4 bytes (0x30-byte entries)
	std::size_t count = 0; // +0x08 up to 5
	ChannelHandle channels[5];    // +0x10
};

class AudioEngine {
public:
	static const int kMaxSounds = 0x200;

	AudioEngine();  // 0x04aea8e0
	~AudioEngine(); // 0x04aea9b0 (releases the FMOD system)

	// Starts FMOD: driver from s_audio_driver, 64 channels. 0x04aeab30
	void init();
	// Once a frame (Engine::main): FMOD's update, then every loaded slot may
	// play again. 0x04aeb970
	void update(float dt);

	// Pause / resume the looping sounds. 0x04aeadc0, 0x04aeade0
	void tempMuteAllSounds();
	void tempUnmuteAllSounds();

	// Loads sound `id` from the file at the raw path `path` (wav, mp3 or ogg
	// by extension) into memory, then into FMOD. 0x04aeae00
	bool loadSound(const String& path, unsigned int id);
	// The same from data already in memory (the slot's type must be set).
	// 0x04aeb080
	bool processSound(unsigned int id, const char* data, unsigned int length);

	// The soundtrack's track names. 0x04aeb160, 0x04aeb210
	void clearAllBGM();
	void registerBGM(const char* name);
	// Opens Soundtrack.fsb and maps every registered name to its sub-sound.
	// 0x04aeb2b0
	bool indexBGMTracks();
	// Stops the music and plays track `name` (from the soundtrack, else
	// streamed from Music/<name>). 0x04aeb5b0
	bool playBGM(const char* name, float volume);
	bool setBGMVolume(float volume);     // 0x04aeb800 only while playing
	bool isBGMPlaying() const;           // 0x04aeb860
	float getBGMSecondsLeft() const;     // 0x04aeb890
	float getBGMSecondsElapsed() const;  // 0x04aeb920

	// A one-shot of slot `id` (nothing if it already played this frame).
	// 0x04aeb9f0
	ChannelHandle playEvent(unsigned int id, float volume, float pan);
	// A looping sound in the "looping" group. 0x04aebbf0
	ChannelHandle playLoop(unsigned int id, float volume, float pan);
	void setPan(ChannelHandle& handle, float pan);       // 0x04aebcd0
	void setVolume(ChannelHandle& handle, float volume); // 0x04aebce0
	void stopSound(ChannelHandle& handle);               // 0x04aebcf0
	bool isPlaying(ChannelHandle& handle);               // 0x04aebd10

	SoundSlot sounds[kMaxSounds];          // +0x00000
	RecentChannels recent[kMaxSounds];     // +0x05000
	unsigned int numSounds = 0;            // +0x11000 highest loaded id + 1
	Mutex lock;                            // +0x11008 (its flag at +0x11030)
	bool initialized = false;              // +0x11038 set by init
	float bgmVolume = 1.0f;                // +0x1103c RECON: never read
	FMOD::System* system;                  // +0x11040 set by init
	FMOD::Sound* soundtrack;               // +0x11048 Soundtrack.fsb (cleared by init)
	FMOD::Sound* bgmSound;                 // +0x11050
	FMOD::Channel* bgmChannel;             // +0x11058
	FMOD::ChannelGroup* loopGroup;         // +0x11060 "looping", made by the first playLoop
	Dictionary<String, unsigned int> bgmTracks; // +0x11068 name -> sub-sound
	List<String> bgmNames;                 // +0x11098 registerBGM's names
};
// x86 (npp.dll): the destructor inlined in RsblsbShared.dll clearSharedMemory
// (0x1000b760): system +0x9814, bgmTracks +0x9828, bgmNames +0x9830, the
// mutex +0x9804, 0x9840 bytes.
NPP_LAYOUT_ASSERT_X86(sizeof(SoundSlot) == 0x1c && sizeof(RecentChannels) == 0x30, "AudioEngine x86 slots");
NPP_LAYOUT_ASSERT_X86(!NPP_PTHREADS || (offsetof(AudioEngine, lock) == 0x9804 && offsetof(AudioEngine, system) == 0x9814 &&
	offsetof(AudioEngine, bgmTracks) == 0x9828 && offsetof(AudioEngine, bgmNames) == 0x9830 &&
	sizeof(AudioEngine) == 0x9840), "AudioEngine x86 layout");

// FMOD's channel callback: when a one-shot ends, its slot's playing count
// goes down. 0x04aea8c0
FMOD_RESULT F_CALLBACK soundCallback(FMOD_CHANNEL* channel, FMOD_CHANNEL_CALLBACKTYPE type, void* commanddata1,
	void* commanddata2);

namespace shared {
extern RSBLSB_SHARED_API AudioEngine* global_audio_engine; // _ZN6rsblsb6shared19global_audio_engineE

// Stops a sound the simulation keeps a handle to. 2026 (npp.dll, inlined at
// every simulation call): skipped when there is no audio engine, and the
// handle is cleared afterwards. 2018 called stopSound directly. RECON: name.
inline void stopSimSound(ChannelHandle& handle)
{
#if NPP_2026
	if (global_audio_engine != nullptr) {
		global_audio_engine->stopSound(handle);
	}
	handle = ChannelHandle();
#else
	global_audio_engine->stopSound(handle);
#endif
}
} // namespace shared
} // namespace rsblsb
