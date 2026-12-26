#pragma once

#include "SharedApi.h"

#include "List.h"
#include "Log.h"
#include "String.h"

namespace rsblsb {
// Type of a svar (bits 16-19 of its flags): STATE_VAR_TYPE_NAMES' order.
enum SvarType_Enum {
	SVAR_TYPE_NONE = 0,
	SVAR_TYPE_BOOL = 1,
	SVAR_TYPE_INT = 2,
	SVAR_TYPE_REAL = 3, // "r32"
	SVAR_TYPE_VEC2 = 4,
	SVAR_TYPE_VEC3 = 5,
	SVAR_TYPE_VEC4 = 6,
	SVAR_TYPE_COLOUR = 7,
	SVAR_TYPE_STRING = 8,
};
extern const String EMPTY_STRING;

// "None", "bool", "int", "r32", ..., "Unused15". 0x04b3fa80
const char* getSvarTypeName(SvarType_Enum type);

// What a set* call did. RECON: names.
enum SvarSetResult_Enum {
	SVAR_SET_CREATED = 0,
	SVAR_SET_CHANGED = 1,
	SVAR_SET_WRONG_TYPE = 2,
	SVAR_SET_LOCKED = 3,   // the svar has flag 4 and the call not 0x40
	SVAR_SET_FAILED = 4,   // the name is too long to create it
};

// A svar's set* flags (stored in bits 25-31 of its flags; 0x40 inverted).
// RECON: names; only these two are tested by the code.
const unsigned int SVAR_FLAG_LOCKED = 0x04; // stored bit 27: set* refuse to change it...
const unsigned int SVAR_FLAG_FORCE = 0x40;  // ...unless called with this

// An entry of the svars' index (sorted by hash): the hash of the name, and
// flags: bits 0-15 the value slot (and the name's), 16-19 the type, 20-24 the
// name's length, 25-31 the set* flags (see insertNewVal).
struct SvarKeyHash {
	int hash;
	unsigned int flags;
};

// The game's settings store ("svars"; the engine's and nvars). Values live
// in 4-byte slots (a String takes 4: its text and its capacity); names in
// 32-byte entries indexed by the same slot.
class Svars {
public:
	Svars();  // 0x04b40f50
	~Svars(); // 0x04b40fa0

	// The value, converted (an int from a Real truncates), or 0 / false /
	// (0, 0) with a warning when missing or of another type.
	bool getBool(const char* name) const;  // 0x04933570
	int getInt(const char* name) const;    // 0x0490c3e0
	float getReal(const char* name) const; // 0x0490c320
	Vec2 getVec2(const char* name) const;  // 0x049d7c10 (a Vec3 / Vec4's first two)
	// A string svar's text, or null with a warning when it is missing or of
	// another type. RECON: inlined at every use (rsblsb's header).
	const char* getString(const char* name) const;

	// Set (creating it with `flags` when missing). An int and a Real convert
	// into each other's svars (setReal makes it a Real; setInt on a Real
	// stores the int's bits and leaves it a Real, as the binary does).
	int setInt(const char* name, int value, unsigned int flags);         // 0x04b40320
	int setReal(const char* name, float value, unsigned int flags);      // 0x04b40430
	int setBool(const char* name, bool value, unsigned int flags);       // 0x04b40550
	int setString(const char* name, const char* value, unsigned int flags); // 0x04b40640
	int setVec2(const char* name, Vec2 value, unsigned int flags);       // 0x04b407a0
	int setColour(const char* name, Colour value, unsigned int flags);   // 0x04b42260
	int setVec3(const char* name, Vec3 value, unsigned int flags);       // 0x04b42350
	int setVec4(const char* name, Vec4 value, unsigned int flags);       // 0x04b42470

	// Load a vars file (the game folder's, root's system/, the profile's):
	// its svars whose names start with `prefix`.
	void loadVarsFromFile(const String& file, const String& prefix);        // 0x04b41110
	void loadVarsFromSystemFile(const String& file, const String& prefix);  // 0x04b42120
	void loadVarsFromProfileFile(const String& file, const String& prefix); // 0x04b421c0
	// `label` prefixes the file's name in the loaded-files list and messages.
	void loadVarsFromRawFile(const String& path, const String& label, const String& prefix); // 0x04b41180

	// The value slot of the svar named `name` with hash `hash`, or null;
	// `flags` / `index` (optional) get its flags and index entry (0 / -1 when
	// missing). See Svars.cpp for the binary's collision handling.
	const void* getValByHash(int hash, const char* name, unsigned int* flags, int* index) const; // 0x04b42560

	// The svar's index entry, or -1: a binary search on the name's hash.
	// RECON: inlined where the binary asks whether a svar exists. As in
	// getValByHash, the search's upper bound is `count`, one past the last
	// entry (so the stale entry after the end can be probed).
	int findIndex(const char* name) const
	{
		int hash = hashName(name);
		int high = count;
		int low = 0;
		while (low <= high) {
			int mid = (high - low) / 2 + low;
			if (hash < keys[mid].hash) {
				high = mid - 1;
			} else if (hash > keys[mid].hash) {
				low = mid + 1;
			} else {
				return mid;
			}
		}
		return -1;
	}
	SvarType_Enum typeAt(int entry) const { return static_cast<SvarType_Enum>((keys[entry].flags >> 16) & 0xf); }

	// The lookup hash: h = h * 31 + c over the first 32 characters.
	// RECON: inlined with every lookup.
	static int hashName(const char* name)
	{
		unsigned int hash = 0;
		for (int i = 0; i < 32 && name[i] != '\0'; i++) {
			hash = hash * 31 + static_cast<unsigned int>(static_cast<int>(static_cast<signed char>(name[i])));
		}
		return static_cast<int>(hash);
	}

	// RECON: member names. The default initializers keep the fakes some test
	// harnesses build (without the constructor) empty.
	SvarKeyHash* keys = nullptr;    // +0x00 room for 2048, sorted by hash
	char (*names)[32] = nullptr;    // +0x08 2048 names, by value slot
	unsigned int* values = nullptr; // +0x10 0x6000 slots
	int count = -1;                 // +0x18 entries in `keys` (0 once constructed)
	int nextSlot = 0;               // +0x1c
	List<String> loadedFiles;       // +0x20 the vars files loaded (label + name)

private:
	// getValByHash for the setters (the slot is theirs to write).
	void* findForSet(const char* name, unsigned int& stored, int& index) const;
	// Creates the svar (its slots after the last), keeps `keys` sorted; null
	// with an error when the name has 32 characters or more. 0x04b428b0
	void* insertNewVal(const char* name, unsigned int flags, SvarType_Enum type, unsigned int* outFlags, int* outIndex);
};

inline const char* Svars::getString(const char* name) const
{
	unsigned int flags;
	const void* value = getValByHash(hashName(name), name, &flags, nullptr);
	if (value == nullptr) {
		__RSBLSB_LOG_WARNING("SVAR: %s not found (looking for String)", name);
		return nullptr;
	}
	SvarType_Enum type = static_cast<SvarType_Enum>((flags >> 16) & 0xf);
	if (type != SVAR_TYPE_STRING) {
		__RSBLSB_LOG_WARNING("SVAR: %s is not a String, it's a: %s", name, getSvarTypeName(type));
		return nullptr;
	}
	return *static_cast<const char* const*>(value);
}

namespace shared {
// The engine's svars (libRsblsbShared). RECON: the same store as nvars.
RSBLSB_SHARED_API Svars* getSvars();
// Creates the store and returns it (Engine::init keeps it). RECON:
// declared only; imported from libRsblsbShared.
RSBLSB_SHARED_API Svars* initializeSvars();
} // namespace shared

// The engine's defaults (Engine::init): con_, in_, net_, r_, sv_ and sys_
// svars, then loadBakedSystemVars (which forces most of them again, with
// other values), then, unless sys_ignore_variable_constraints, checks
// sv_fps >= 1 and the net_max_message_size / net_max_download_frames
// constraints (logged, reset to 32768 / 16). 0x04b3fa90
void setDefaultStateVars();
// The baked system vars, forced. See Svars.cpp for three mangled names.
// 0x04b408c0
void loadBakedSystemVars();
} // namespace rsblsb

extern rsblsb::Svars* nvars; // RECON: global queried for gameplay options
