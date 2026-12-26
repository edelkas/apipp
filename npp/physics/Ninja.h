#pragma once

#include <cstddef>

#include "../rsblsb/DVector2.h"
#include "../rsblsb/List.h"
#include "BaseEntity.h"
#include "external.h"
#include "HeadbandType.h"
#include "../NppVersion.h"

// 2026: the ragdoll inside Ninja is 0x110 bytes bigger (34 particles, 8 bytes
// more each; Ragdoll2.h), so Ninja and everything after a Ninja in a layout
// move by this much. The layout checks below are libnpp.so's offsets plus
// it (no x86-64 2026 binary exists to observe).
const size_t kNinjaGrowth = NPP_2026 ? 0x110 : 0;

// Reconstructed from libnpp.so; see docs/physics/ninja.md for evidence.
// Field names are RECON guesses (the binary has no field names); offsets are
// observed and pinned by the static_asserts at the end of this file.

class Simulator;
class GridSegment;
class BaseEntity;
class Ragdoll2;

namespace rsblsb {
template <typename T> class List;
}

enum NinjaState {
	// RECON: names inferred from behaviour; values observed.
	NINJA_IMMOBILE = 0,
	NINJA_RUNNING = 1,
	NINJA_SKIDDING = 2,
	NINJA_JUMPING = 3,
	NINJA_FALLING = 4,
	NINJA_WALL_SLIDING = 5,
	NINJA_DEAD = 6,           // ragdoll is simulated instead of the ninja
	NINJA_AWAITING_DEATH = 7,
	NINJA_CELEBRATING = 8,
	NINJA_DISABLED = 9,
};

// What killed the ninja (Ninja::simKill). Indexes ETYPE_TO_DTYPE (16
// entries). RECON: only suicide is named; simKill also distinguishes 1-2
// (impact sound 3), 14 (ignored under PLAYER_INVINCIBILITY_PARTIAL) and 15
// (can kill evil ninjas).
enum EnemyType_Enum : int {
	ENEMY_TYPE_SUICIDE = 0,
};

// Ninja::getInvincibility(). RECON: names.
enum PlayerInvincibility_Enum {
	PLAYER_INVINCIBILITY_NONE = 0,
	PLAYER_INVINCIBILITY_FULL = 1,    // simKill always fails; suicide is ignored
	PLAYER_INVINCIBILITY_PARTIAL = 2, // immune to enemy type 14 only
};

enum NinjaAnimationPoint_Enum : int;

// NinjaGfx::animation, chosen from the movement state by updateGraphics().
// RECON: names.
enum NinjaAnimation_Enum {
	NINJA_ANIM_STAND = 0,      // also immobile: winds down to pose 0
	NINJA_ANIM_RUN = 1,
	NINJA_ANIM_SKID = 2,
	NINJA_ANIM_AIR = 3,        // jumping and falling
	NINJA_ANIM_WALL_SLIDE = 4,
	NINJA_ANIM_DEAD = 5,       // the ragdoll is drawn instead
	NINJA_ANIM_CELEBRATE = 6,  // a dance from NINJA_ANIMATION_DANCES
	NINJA_ANIM_DISABLED = 7,
};

// Graphics state at Ninja+0xb18 (getGfx()), driven by updateGraphics().
// Poses index the ninja_animation frames. RECON: names.
struct NinjaGfx {
	int animation;      // +0x00 NinjaAnimation_Enum
	char pad04[0x08 - 0x04];
	double rotation;    // +0x08 radians, from the floor normal
	int facing;         // +0x10 -1 or +1
	char pad14[0x18 - 0x14];
	double speed;       // +0x18 drives the run cycle and the air pose
	int frame;          // +0x20 the animation's frame counter
	int lastFrame;      // +0x24
	int pose;           // +0x28 the frame drawn
	int blendPose;      // +0x2c the run cycle's previous pose, blended in
	float blend;        // +0x30 weight of blendPose
	char pad34[0x38 - 0x34];
	double runPhase;    // +0x38 fraction of a run frame carried over
	int dance;          // +0x40 NINJA_ANIMATION_DANCES index
	char pad44[0x48 - 0x44];
};
NPP_LAYOUT_ASSERT(sizeof(NinjaGfx) == 0x48, "Ninja+0xb18..0xb60");

// One frame of the ninja's pose animation (the animation file, loaded into
// ninja_animation): the 13 skeleton points, unscaled.
struct NinjaAnimationFrame {
	rsblsb::DVector2 points[13];
};
NPP_LAYOUT_ASSERT(sizeof(NinjaAnimationFrame) == 0xd0, "calcNinjaPos stride");
// The frames (game/NinjaAnimation.h; NPPGame::init loads them).
class NinjaAnimation;
extern NinjaAnimation* ninja_animation; // 0x059db4d0 (Ghidra 0x05adb4d0)

// The pose of frame `pose`, x mirrored by `facing`, blended towards
// `blendPose` by `blend` when that is positive, then rotated by `rotation`.
// Frames outside ninja_animation leave `out` alone (or unblended).
void calcNinjaPos(int pose, int blendPose, rsblsb::DVector2* out, float facing, float blend,
	float rotation); // 0x04ab3fe0

// The 13 pose points as floats, for EvilNinjaFrame::skeleton.
// RECON: rsblsb::Vec2 in the binary (getNinjaSkeletonState's symbol).
struct NinjaSkeletonPoint {
	NinjaSkeletonPoint() : x(0.0f), y(0.0f) {}
	float x, y;
};
void getNinjaSkeletonState(const rsblsb::DVector2* points, NinjaSkeletonPoint* out); // 0x04ab5ea0

// Points of the ninja's pose (getAnimationPointPos). RECON: only the count
// is known; point 6 is where headbands attach.
const int kNinjaAnimationPoints = 13;
const int kHeadbandAnimationPoint = 6;

class Ninja {
public:
	// Disabled, with no headbands; everything else waits for init().
	Ninja();  // 0x04aaf710
	~Ninja(); // 0x04aaf840

	void init(unsigned int playerId, rsblsb::DVector2 startPos);

	// Per-tick physics, in the order Simulator::tick calls them.
	void integrate();
	void preCollision();
	void solveInternalConstraints();
	void collideVsObjects(Simulator& sim, rsblsb::List<BaseEntity*>* nearby);
	void collideVsTiles(const Simulator& sim);
	void postCollision(Simulator& sim, rsblsb::List<BaseEntity*>* nearby);
	// Input is one byte per tick: bit 0 jump, bit 1 right, bit 2 left, bit 3 suicide.
	void think(const Simulator& sim, unsigned char input, unsigned int frame);

	// Pushes the ninja out of a surface and records the contact. Inlined in
	// collideVsObjects and collideVsTiles; the out-of-line copy (0x04ab1900)
	// has no callers in libnpp.so.
	void respondToCollision(double normalX, double normalY, double depth, bool solid, bool crushing);

	// State changes requested by the simulator. simKill and simWin fail (false)
	// for a ninja that is already dead, awaiting death, celebrating or disabled.
	bool simKill(EnemyType_Enum type, double x, double y, double dirX, double dirY);
	bool simWin();
	// Launch pad: boost (x, y) * timeRatio. Fails (false) while awaiting death.
	bool simLaunch(double x, double y);
	void simStop();
	void simSetInvincibility(PlayerInvincibility_Enum value) { invincibility = value; }
	void simSetCanCollectGold(bool value) { goldCollectionEnabled = value; }
	void setEvilness(bool value) { evil = value; }
	void enable();
	void disable();
	void respawn();
	void setHeadbandType(HeadbandType::Enum type);
	void allocHeadBands(); // 0x04aaf970
	// Follows the profile's headband choice and moves the headbands with the pose.
	void tickHeadbands(); // 0x04ab3be0
	// Animation state and pose from the movement state; Simulator::updateNinjaGraphics
	// runs it each tick.
	void updateGraphics(); // 0x04ab0060
	// Pose point `point` in the world: the ragdoll's while dead or disabled.
	// RECON: not reconstructed yet (render settings: r_scale and the
	// er_ninja_thick_<r_resolution_suffix> svar).
	rsblsb::DVector2 getAnimationPointPos(NinjaAnimationPoint_Enum point) const; // 0x04ab0760
	// Draws the ninja into six sprites and `out`. RECON: not reconstructed
	// yet. 0x04ab5ef0
	void render(struct SpriteSheetData* sprites, struct EntityVertexData* out) const;
	void freeHeadbands();

	// State transitions. Each leaves the current state first (exitCurrentState:
	// a jump ends with the fall gravity). think() and the sim* methods use
	// them; GCC inlined every call, so the out-of-line copies have no callers.
	void exitCurrentState();
	void actionStand();
	void actionRun(double direction); // RECON: the argument is unused
	void actionSkid();
	void actionJump(double dirX, double dirY, bool offWall);
	void actionFall();
	void actionWallSlide();
	void actionDoubleLaunch(rsblsb::DVector2 dir);
	void actionDie();
	void actionWin();

	unsigned int getPID() const { return pid; }
	unsigned int getIndex() const { return pid; }
	rsblsb::DVector2 getPos() const { return pos; }
	rsblsb::DVector2 getVel() const { return vel; }
	// RECON: the binary (0x04aaf8c0) reads +0x20, the current position, not
	// oldPos (+0x40); kept as observed (no caller in libnpp.so).
	rsblsb::DVector2 getOldPos() const { return pos; }
	rsblsb::DVector2 getStartingPos() const { return startingPos; }
	rsblsb::DVector2 getDeathPos() const { return deathPos; }
	rsblsb::DVector2 getRagdollPos() const; // 0x04aaf8a0 the ragdoll's average position
	rsblsb::DVector2 getExitHitPos() const { return exitHitPos; }
	double getRadius() const { return radius; }
	bool canCollectGold() const { return goldCollectionEnabled && !evil; }
	PlayerInvincibility_Enum getInvincibility() const { return invincibility; }
	bool isEvil() const { return evil; }
	bool isCelebrating() const { return state == NINJA_CELEBRATING; }
	bool isEnabled() const { return state != NINJA_DISABLED; }
	bool isDisabled() const { return state == NINJA_DISABLED; }
	// Whether enemies should chase or shoot at this ninja.
	bool isValidTarget() const
	{
		if (state == NINJA_DEAD || state == NINJA_DISABLED) {
			return false;
		}
		if (isUntouchable()) {
			return false;
		}
		return !evil;
	}
	// Celebrating with option_winvincible set: nothing can touch it.
	// RECON: helper; the binary tests the two fields inline.
	bool isUntouchable() const { return winInvincible && state == NINJA_CELEBRATING; }
	const NinjaGfx* getGfx() const { return &gfx; }
	bool didSuicide() const { return suicided; }
	// RECON: inline accessors (UserProfile::checkLevelTrophies reads these).
	int getDeathType() const { return deathType; }
	const rsblsb::DVector2& getDeathDir() const { return deathDir; }
	int getNumEvilNinjasChasing() const { return numEvilNinjasChasing; }
	int getState() const { return state; }
	bool isDead() const { return state == NINJA_DISABLED || state == NINJA_DEAD; }
	bool isInAir() const { return airborne; }
	void simSetPos(rsblsb::DVector2 p) { pos = p; }
	void simSetVel(rsblsb::DVector2 v) { vel = v; }

private:
	friend struct NinjaLayout;
	friend class Simulator; // RECON: tick reads the pose (animationPoints) directly
	friend bool checkLineSegVsNinja(rsblsb::DVector2 a, rsblsb::DVector2 b, double length, const Ninja* ninja);

	void addContact(double normalX, double normalY);
	void checkImpact(Simulator& sim, rsblsb::DVector2 normal);
	static bool isZapKill(EntityType_Enum type);
	void thinkAwaitingDeath(const Simulator& sim, unsigned int unused);
	void thinkCelebrating(const Simulator& sim, unsigned int frame);
	void updateMovementSounds();
	void updateInputBuffers(bool& launchPadBuffered, bool& jumpBuffered, bool& wallBuffered, bool& floorBuffered);
	void thinkGrounded(int entryState, double horizontal, bool jumpRequested, unsigned int frame);
	void thinkAirborne(int entryState, double horizontal, unsigned char input, bool jumpPressed, bool jumpBuffered,
		bool wallBuffered, bool floorBuffered, bool launchPadBuffered, unsigned int frame);
	Ragdoll2& ragdoll() { return *reinterpret_cast<Ragdoll2*>(ragdollStorage); }
	const Ragdoll2& ragdoll() const { return *reinterpret_cast<const Ragdoll2*>(ragdollStorage); }

	unsigned int pid;                     // +0x00
	PlayerInvincibility_Enum invincibility; // +0x04
	bool goldCollectionEnabled;           // +0x08 canCollectGold() = this && !evil
	bool evil;                            // +0x09 isEvil(), setEvilness()
	char pad0a[0x10 - 0x0a];
	rsblsb::DVector2 startingPos;         // +0x10
	rsblsb::DVector2 pos;                 // +0x20
	rsblsb::DVector2 vel;                 // +0x30
	rsblsb::DVector2 oldPos;              // +0x40
	rsblsb::DVector2 velBeforeCollision;  // +0x50
	double radius;                        // +0x60
	double gravity;                       // +0x68 current value, switched by think()
	double drag;                          // +0x70 current value, switched by think()
	double maxSpeedAir;                   // +0x78 RECON
	double maxSpeedGround;                // +0x80
	double accelAir;                      // +0x88
	double accelGround;                   // +0x90
	double gravityFall;                   // +0x98
	double gravityJump;                   // +0xa0
	double dragRegular;                   // +0xa8
	double dragSlow;                      // +0xb0
	double frictionWall;                  // +0xb8 RECON
	double frictionGround;                // +0xc0
	double frictionGroundSlow;            // +0xc8
	int state;                            // +0xd0 NinjaState
	char padd4[0xd8 - 0xd4];
	double maxJumpDuration;               // +0xd8 RECON
	double jumpTimer;                     // +0xe0 RECON
	double jumpImpulseX;                  // +0xe8 RECON
	double jumpImpulseY;                  // +0xf0 RECON: y impulse is (this + jumpImpulseX)
	double maxSurvivableImpact;           // +0xf8
	bool jumpHeld;                        // +0x100
	char pad101[0x104 - 0x101];
	int horizontalInput;                  // +0x104 -1, 0, +1
	bool wasAirborne;                     // +0x108
	bool airborne;                        // +0x109
	bool touchingWall;                    // +0x10a
	char pad10b[0x110 - 0x10b];
	rsblsb::DVector2 wallNormal;          // +0x110
	rsblsb::DVector2 floorNormal;         // +0x120
	int floorCount;                       // +0x130
	char pad134[0x138 - 0x134];
	rsblsb::DVector2 floorNormalSum;      // +0x138
	rsblsb::DVector2 exitHitPos;          // +0x148 set by collision event 1
	bool suicided;                        // +0x158 didSuicide()
	char pad159[0x160 - 0x159];
	rsblsb::DVector2 ceilingNormal;       // +0x160
	int ceilingCount;                     // +0x170
	char pad174[0x178 - 0x174];
	rsblsb::DVector2 ceilingNormalSum;    // +0x178
	int bufferJump;                       // +0x188 frames since jump press, -1 = off
	int bufferWall;                       // +0x18c
	int bufferFloor;                      // +0x190
	int bufferLaunchPad;                  // +0x194 fixed threshold 3
	rsblsb::DVector2 bufferedWallNormal;  // +0x198
	rsblsb::DVector2 bufferedFloorNormal; // +0x1a8
	rsblsb::DVector2 bufferedLaunchPadBoost; // +0x1b8 (0, -1) after init
	double timeRatio;                     // +0x1c8 2/3 = 40 Hz / 60 Hz
	double minSurvivableCrushing;         // +0x1d0
	double crushDepth;                    // +0x1d8
	rsblsb::DVector2 crushDisplacement;   // +0x1e0
	bool crushable;                       // +0x1f0 RECON
	char pad1f1[0x1f4 - 0x1f1];
	int deathType;                        // +0x1f4 ETYPE_TO_DTYPE[enemy]; 3 after init. RECON: name
	rsblsb::DVector2 deathPos;            // +0x1f8 getDeathPos()
	rsblsb::DVector2 deathDir;            // +0x208 RECON: kill direction; ragdoll and blood use it
	bool winInvincible;                   // +0x218 option_winvincible: nothing hurts while celebrating
	char pad219[0x220 - 0x219];
	rsblsb::ChannelHandle skidSound;      // +0x220
	rsblsb::ChannelHandle wallSlideSound; // +0x230
	// +0x240: Ragdoll2 by value, reached through ragdoll(). RECON: assumed to
	// fill the gap up to the graphics state; its layout is not read yet.
	// 2026: kNinjaGrowth bytes more.
	static const size_t kRagdollBytes = 0xb18 - 0x240 + kNinjaGrowth;
	unsigned char ragdollStorage[kRagdollBytes];
	NinjaGfx gfx;                         // +0xb18 getGfx()
	int headbandType;                     // +0xb60 HeadbandType::Enum
	int headbands[2];                     // +0xb64 VFXRenderer headband ids, -1 = none
	rsblsb::DVector2 animationPoints[kNinjaAnimationPoints];    // +0xb70 pose, scaled and offset from pos
	rsblsb::DVector2 oldAnimationPoints[kNinjaAnimationPoints]; // +0xc40 previous frame's pose
	bool jumpEffects;                     // +0xd10 RECON
	char padd11[0xd18 - 0xd11];
	rsblsb::DVector2 unknownd18;          // +0xd18 zeroed by init
	rsblsb::DVector2 unknownd28;          // +0xd28 zeroed by init
	int numEvilNinjasChasing;             // +0xd38 getNumEvilNinjasChasing()
	char padd3c[0xd40 - 0xd3c];
};

// Offsets observed in libnpp.so.
struct NinjaLayout {
	NPP_LAYOUT_ASSERT(offsetof(Ninja, startingPos) == 0x10, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, vel) == 0x30, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, oldPos) == 0x40, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, velBeforeCollision) == 0x50, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, gravity) == 0x68, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, drag) == 0x70, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, frictionGroundSlow) == 0xc8, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, maxJumpDuration) == 0xd8, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, jumpHeld) == 0x100, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, horizontalInput) == 0x104, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, wasAirborne) == 0x108, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, airborne) == 0x109, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, touchingWall) == 0x10a, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, wallNormal) == 0x110, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, floorNormal) == 0x120, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, floorNormalSum) == 0x138, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, exitHitPos) == 0x148, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, suicided) == 0x158, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, ceilingNormal) == 0x160, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, bufferJump) == 0x188, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, bufferLaunchPad) == 0x194, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, bufferedWallNormal) == 0x198, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, bufferedLaunchPadBoost) == 0x1b8, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, minSurvivableCrushing) == 0x1d0, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, crushDepth) == 0x1d8, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, crushDisplacement) == 0x1e0, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, deathType) == 0x1f4, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, skidSound) == 0x220, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, wallSlideSound) == 0x230, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, ragdollStorage) == 0x240, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, gfx) == 0xb18 + kNinjaGrowth, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, gfx) + offsetof(NinjaGfx, facing) == 0xb28 + kNinjaGrowth, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, headbandType) == 0xb60 + kNinjaGrowth, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, headbands) == 0xb64 + kNinjaGrowth, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, animationPoints) == 0xb70 + kNinjaGrowth, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, oldAnimationPoints) == 0xc40 + kNinjaGrowth, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, invincibility) == 0x04, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, evil) == 0x09, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, deathDir) == 0x208, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, unknownd18) == 0xd18 + kNinjaGrowth, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, pos) == 0x20, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, radius) == 0x60, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, state) == 0xd0, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, maxSurvivableImpact) == 0xf8, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, floorCount) == 0x130, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, ceilingCount) == 0x170, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, timeRatio) == 0x1c8, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, crushable) == 0x1f0, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, winInvincible) == 0x218, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, deathPos) == 0x1f8, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, jumpEffects) == 0xd10 + kNinjaGrowth, "layout");
	NPP_LAYOUT_ASSERT(offsetof(Ninja, numEvilNinjasChasing) == 0xd38 + kNinjaGrowth, "layout");
	NPP_LAYOUT_ASSERT(sizeof(Ninja) == 0xd40 + kNinjaGrowth, "Simulator stores Ninja[8] with stride 0xd40");
};
