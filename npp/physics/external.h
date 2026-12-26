#pragma once

#include <cstddef>

#include "../rsblsb/DVector2.h"
#include "../rsblsb/Log.h"
#include "../rsblsb/Mutex.h"
#include "../rsblsb/Renderer.h"
#include "../game/NPPOptions.h"
#include "../game/PlayerData.h"
#include "../rsblsb/String.h"
#include "BaseEntity.h"

// Collaborators of the physics code that are not reconstructed yet:
// declarations only, with signatures from the libnpp.so symbols (RECON where
// a return type or member had to be guessed).

class Ninja;
class EntityRenderer;
struct EvilNinjaFrame; // one 0x78-byte trail sample (Simulator +0x33ebc0)

#include "entities/EntityEvilNinja.h"

#include "../rsblsb/AudioEngine.h"

#include "../game/NPPSoundManager.h"

struct RagParticle2;
class GridSegment;

// RECON: values seen so far (the three rings of a mine explosion).
enum ParticleType_Enum {
	PARTICLE_ROCKET_TRAIL_1 = 0x14,  // RECON: names
	PARTICLE_ROCKET_TRAIL_2 = 0x15,
	PARTICLE_ROCKET_TRAIL_3 = 0x16,
	PARTICLE_DEATHBALL_ZAP_1 = 0x1b,
	PARTICLE_DEATHBALL_ZAP_2 = 0x1c,
	PARTICLE_DEATHBALL_ZAP_3 = 0x1d,
	PARTICLE_MINE_EXPLOSION_1 = 0x1e, // the rocket's explosion too
	PARTICLE_MINE_EXPLOSION_2 = 0x1f,
	PARTICLE_MINE_EXPLOSION_3 = 0x20,
	PARTICLE_TURRET_EXPLOSION = 0x21,
};

enum LaserFXType_Enum {
	// RECON: names, from the callers.
	LASER_FX_DUAL_LASER = 0,
	LASER_FX_DRONE_LASER = 1,
};

// One beam in VFXRenderer's table, filled by fireLaserShot and then updated
// in place by the laser that owns it. RECON: names.
struct LaserShot {
	float fromX, fromY;      // +0x00
	float toX, toY;          // +0x08
	float intensity;         // +0x10 the lasers set 1 each tick and 0 when they stop
	LaserFXType_Enum type;   // +0x14
	int variant;             // +0x18 clamped to 0..1 (the drone laser's two beams)
};

// The visual effects (src/game/VFXRenderer.h; include it to call them).
class VFXRenderer;

extern NPPSoundManager* npp_sound_manager;

// The head of the user profile (UserProfile; the simulation sees it as its
// play statistics). RECON: names; only the fields the simulation and the
// server callbacks touch.
struct NPPStats {
	int userId;      // +0x000 the server's id, -1 before a login (login_callback)
	char name[0x10]; // +0x004 the server's name for the player (login_callback)
	unsigned char pad014[0x138 - 0x14];
	unsigned long long minesArmed;          // +0x138 toggle mines turned deadly
	unsigned long long lockedDoorsOpened;   // +0x140
	unsigned long long trapDoorsClosed;     // +0x148
	unsigned long long exitSwitchesTouched; // +0x150
	unsigned long long exitDoorsTouched;    // +0x158 not counted while celebrating
};


// Each player's headband choice: an int per pid at stats + 0x6b3b820
// (Ninja::init, tickHeadbands). RECON: NPPStats heads the whole profile; the
// layout in between is unknown.
const unsigned int kProfileHeadbandsOffset = 0x6b3b820;

// Whether the ninjas wear their profile's headbands (default true, as the
// game). Not in the binary: tools that only simulate (ngine) set it false,
// so the profile is never read past NPPStats and needs no backing beyond
// it. Headbands are visual: their type only picks visual effects, which
// draw no random numbers and feed nothing back into the simulation.
// Defined in Ninja.cpp.
extern bool npp_headbands_enabled;

// HeadbandType::NONE (0) when headbands are disabled.
inline int profileHeadbandType(const NPPStats* stats, unsigned int pid)
{
	if (!npp_headbands_enabled) {
		return 0;
	}
	return reinterpret_cast<const int*>(reinterpret_cast<const unsigned char*>(stats) + kProfileHeadbandsOffset)[pid];
}

// The game's shared caches. RECON: names; only what the simulation reads.
struct LevelQuery;

class LevelQueryCache;

// A colour the random-colour picker can hand out: its index and whether it
// is unlocked (then still to be used). RECON: names. 0x08 bytes.
struct ColourUnlock {
	int colour;
	int unlocked;
};

class ReplayCache;
class HighScoreCache;
class SocialSideMenu;
class PreferencesSideMenu;

// The game's shared caches: game/NPPCache.h (include it to use one).
struct NPPCache;
extern NPPCache* npp_cache;

// stb.h's random number in [0, 1] (0x04ae1bd0; src/stb/stb_rand.cpp).
double stb_frand();
namespace rsblsb {
// time(nullptr). 0x04aecd00
unsigned int getDefaultRandomSeed();
} // namespace rsblsb
