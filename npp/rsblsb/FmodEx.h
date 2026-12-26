#pragma once

#include "../NppVersion.h"

// The part of the FMOD Ex (4.44) programmer's API that rsblsb::AudioEngine
// uses: the C++ classes' methods (imported by libnpp.so under their C++
// names), FMOD_System_Create and the types they take. FMOD Ex is
// proprietary; this declares the interface only, so the engine compiles
// against it and links with the real library (or a stand-in, as the test
// harness does). Constant values are the ones the binary passes; their
// names are FMOD's own where they are known (RECON where marked).
#include <cstddef>

// FMOD's calling conventions: __stdcall on 32-bit Windows (the binaries'
// imports are mangled QAG, member __stdcall), the default elsewhere.
#if defined(_WIN32) && !defined(_WIN64)
#define F_API __stdcall
#define F_CALLBACK __stdcall
#else
#define F_API
#define F_CALLBACK
#endif

typedef enum {
	FMOD_OK = 0,
	FMOD_RESULT_FORCEINT = 65536,
} FMOD_RESULT; // the rest of FMOD's error codes are only compared with FMOD_OK

typedef unsigned int FMOD_MODE;
typedef unsigned int FMOD_TIMEUNIT;
typedef unsigned int FMOD_CAPS;
typedef unsigned int FMOD_INITFLAGS;

const FMOD_MODE FMOD_LOOP_OFF = 0x00000001;
const FMOD_MODE FMOD_LOOP_NORMAL = 0x00000002;
const FMOD_MODE FMOD_2D = 0x00000008;
const FMOD_MODE FMOD_HARDWARE = 0x00000020;
const FMOD_MODE FMOD_SOFTWARE = 0x00000040;
const FMOD_MODE FMOD_OPENMEMORY = 0x00000800;
const FMOD_MODE FMOD_OPENONLY = 0x00002000;
const FMOD_MODE FMOD_ACCURATETIME = 0x00004000;

const FMOD_TIMEUNIT FMOD_TIMEUNIT_MS = 0x00000001;
const FMOD_CAPS FMOD_CAPS_HARDWARE_EMULATED = 0x00000002;
const FMOD_INITFLAGS FMOD_INIT_ENABLE_PROFILE = 0x00000020; // RECON: name of the binary's 0x20

// FMOD_VERSION of the SDK the game was built against (init warns below it).
const unsigned int FMOD_VERSION = 0x00044461;

typedef enum {
	FMOD_CHANNEL_FREE = -1,
	FMOD_CHANNEL_REUSE = -2,
} FMOD_CHANNELINDEX;

typedef enum {
	FMOD_CHANNEL_CALLBACKTYPE_END = 0,
	FMOD_CHANNEL_CALLBACKTYPE_FORCEINT = 65536,
} FMOD_CHANNEL_CALLBACKTYPE; // the other types are ignored

// Passed through from getDriverCaps; an enum in FMOD (its C++ methods'
// mangled names, which the Windows modules import, say so).
typedef enum {
	FMOD_SPEAKERMODE_FORCEINT = 65536,
} FMOD_SPEAKERMODE;

typedef enum {
	FMOD_SOUND_FORMAT_PCMFLOAT = 5,
	FMOD_SOUND_FORMAT_FORCEINT = 65536,
} FMOD_SOUND_FORMAT;

typedef enum {
	FMOD_DSP_RESAMPLER_LINEAR = 1,
	FMOD_DSP_RESAMPLER_FORCEINT = 65536,
} FMOD_DSP_RESAMPLER;

typedef enum {
	FMOD_SOUND_TYPE_MPEG = 12,
	FMOD_SOUND_TYPE_OGGVORBIS = 13,
	FMOD_SOUND_TYPE_WAV = 19,
	FMOD_SOUND_TYPE_FORCEINT = 65536,
} FMOD_SOUND_TYPE;

struct FMOD_GUID {
	unsigned int Data1;
	unsigned short Data2;
	unsigned short Data3;
	unsigned char Data4[8];
};

typedef struct FMOD_SYSTEM FMOD_SYSTEM;
typedef struct FMOD_CHANNEL FMOD_CHANNEL;

typedef FMOD_RESULT (F_CALLBACK* FMOD_CHANNEL_CALLBACK)(FMOD_CHANNEL* channel, FMOD_CHANNEL_CALLBACKTYPE type,
	void* commanddata1, void* commanddata2);

// Extra information for creating a sound (0xd8 bytes on 64-bit). Only
// cbsize, length, encryptionkey and suggestedsoundtype are set by the game;
// the callbacks are declared as plain pointers here.
struct FMOD_CREATESOUNDEXINFO {
	int cbsize;                         // +0x00 sizeof(FMOD_CREATESOUNDEXINFO)
	unsigned int length;                // +0x04 bytes of memory data
	unsigned int fileoffset;            // +0x08
	int numchannels;                    // +0x0c
	int defaultfrequency;               // +0x10
	int format;                         // +0x14
	unsigned int decodebuffersize;      // +0x18
	int initialsubsound;                // +0x1c
	int numsubsounds;                   // +0x20
	int* inclusionlist;                 // +0x28
	int inclusionlistnum;               // +0x30
	void* pcmreadcallback;              // +0x38
	void* pcmsetposcallback;            // +0x40
	void* nonblockcallback;             // +0x48
	const char* dlsname;                // +0x50
	const char* encryptionkey;          // +0x58 FSB key
	int maxpolyphony;                   // +0x60
	void* userdata;                     // +0x68
	FMOD_SOUND_TYPE suggestedsoundtype; // +0x70
	void* useropen;                     // +0x78
	void* userclose;                    // +0x80
	void* userread;                     // +0x88
	void* userseek;                     // +0x90
	void* userasyncread;                // +0x98
	void* userasynccancel;              // +0xa0
	int speakermap;                     // +0xa8
	void* initialsoundgroup;            // +0xb0
	unsigned int initialseekposition;   // +0xb8
	FMOD_TIMEUNIT initialseekpostype;   // +0xbc
	int ignoresetfilesystem;            // +0xc0
	int cddaforceaspi;                  // +0xc4
	unsigned int audioqueuepolicy;      // +0xc8
	unsigned int minmidigranularity;    // +0xcc
	int nonblockthreadid;               // +0xd0
};

extern "C" FMOD_RESULT F_API FMOD_System_Create(FMOD_SYSTEM** system);

namespace FMOD {
class Sound;
class Channel;
class ChannelGroup;

class System {
public:
	FMOD_RESULT F_API release();
	FMOD_RESULT F_API getVersion(unsigned int* version);
	FMOD_RESULT F_API getNumDrivers(int* numdrivers);
	FMOD_RESULT F_API getDriverInfo(int id, char* name, int namelen, FMOD_GUID* guid);
	FMOD_RESULT F_API getDriverCaps(int id, FMOD_CAPS* caps, int* controlpaneloutputrate,
		FMOD_SPEAKERMODE* controlpanelspeakermode);
	FMOD_RESULT F_API setSpeakerMode(FMOD_SPEAKERMODE speakermode);
	FMOD_RESULT F_API setDSPBufferSize(unsigned int bufferlength, int numbuffers);
	FMOD_RESULT F_API setSoftwareFormat(int samplerate, FMOD_SOUND_FORMAT format, int numoutputchannels,
		int maxinputchannels, FMOD_DSP_RESAMPLER resamplemethod);
	FMOD_RESULT F_API setDriver(int driver);
	FMOD_RESULT F_API init(int maxchannels, FMOD_INITFLAGS flags, void* extradriverdata);
	FMOD_RESULT F_API update();
	FMOD_RESULT F_API createSound(const char* name_or_data, FMOD_MODE mode, FMOD_CREATESOUNDEXINFO* exinfo, Sound** sound);
	FMOD_RESULT F_API createStream(const char* name_or_data, FMOD_MODE mode, FMOD_CREATESOUNDEXINFO* exinfo, Sound** sound);
	FMOD_RESULT F_API createChannelGroup(const char* name, ChannelGroup** channelgroup);
	FMOD_RESULT F_API playSound(FMOD_CHANNELINDEX channelid, Sound* sound, bool paused, Channel** channel);
};

class Sound {
public:
	FMOD_RESULT F_API release();
	FMOD_RESULT F_API getNumSubSounds(int* numsubsounds);
	FMOD_RESULT F_API getSubSound(int index, Sound** subsound);
	FMOD_RESULT F_API getName(char* name, int namelen);
	FMOD_RESULT F_API getLength(unsigned int* length, FMOD_TIMEUNIT lengthtype);
};

class Channel {
public:
	FMOD_RESULT F_API stop();
	FMOD_RESULT F_API setPaused(bool paused);
	FMOD_RESULT F_API setVolume(float volume);
	FMOD_RESULT F_API setPan(float pan);
	FMOD_RESULT F_API isPlaying(bool* isplaying);
	FMOD_RESULT F_API getPosition(unsigned int* position, FMOD_TIMEUNIT postype);
	FMOD_RESULT F_API setLoopCount(int loopcount);
	FMOD_RESULT F_API setChannelGroup(ChannelGroup* channelgroup);
	FMOD_RESULT F_API setCallback(FMOD_CHANNEL_CALLBACK callback);
	FMOD_RESULT F_API setUserData(void* userdata);
	FMOD_RESULT F_API getUserData(void** userdata);
};

class ChannelGroup {
public:
	FMOD_RESULT F_API setPaused(bool paused);
};

// fmod.hpp's inline wrapper (the binary calls FMOD_System_Create directly).
inline FMOD_RESULT System_Create(System** system)
{
	return FMOD_System_Create(reinterpret_cast<FMOD_SYSTEM**>(system));
}
} // namespace FMOD

NPP_LAYOUT_ASSERT(offsetof(FMOD_CREATESOUNDEXINFO, encryptionkey) == 0x58 || sizeof(void*) != 8, "FMOD layout");
NPP_LAYOUT_ASSERT(offsetof(FMOD_CREATESOUNDEXINFO, suggestedsoundtype) == 0x70 || sizeof(void*) != 8, "FMOD layout");
NPP_LAYOUT_ASSERT(sizeof(FMOD_CREATESOUNDEXINFO) == 0xd8 || sizeof(void*) != 8, "FMOD layout");
