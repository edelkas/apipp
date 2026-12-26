#pragma once

#include "../NppVersion.h"

#include <cstddef>

#include "../rsblsb/DVector2.h"

// Base of every level entity (doors, drones, mines, ...). Entities live by
// value in typed arrays inside Simulator and are registered in its GridEntity.
// RECON: only what the reconstructed Ninja code uses; see
// docs/physics/overview.md for the entity arrays.

class Simulator;
class Ninja;
class Segment;

// Stored as a byte at BaseEntity+0x0e; also the index of the entity's count
// and array in Simulator, and the object id of the level format. Values from
// the constructors (each sets its own); the names follow the class names.
// RECON: names; 0, 7 and 9 have no entity class (ninja spawn, locked and trap
// door switches, which load folds into the doors).
enum EntityType_Enum {
	ENTITY_TYPE_NINJA = 0,                    // spawn point only
	ENTITY_TYPE_MINE = 1,
	ENTITY_TYPE_GOLD = 2,
	ENTITY_TYPE_EXIT_DOOR = 3,
	ENTITY_TYPE_EXIT_SWITCH = 4,
	ENTITY_TYPE_DOOR_REGULAR = 5,
	ENTITY_TYPE_DOOR_LOCKED = 6,
	ENTITY_TYPE_DOOR_LOCKED_SWITCH = 7,
	ENTITY_TYPE_DOOR_TRAP = 8,
	ENTITY_TYPE_DOOR_TRAP_SWITCH = 9,
	ENTITY_TYPE_LAUNCH_PAD = 10,
	ENTITY_TYPE_ONE_WAY_PLATFORM = 11,
	ENTITY_TYPE_DRONE_CHAINGUN = 12,
	ENTITY_TYPE_DRONE_LASER = 13,
	ENTITY_TYPE_DRONE_ZAP = 14,
	ENTITY_TYPE_DRONE_CHASER = 15,
	ENTITY_TYPE_FLOOR_GUARD = 16,
	ENTITY_TYPE_BOUNCE_BLOCK = 17,
	ENTITY_TYPE_ROCKET = 18,
	ENTITY_TYPE_TURRET = 19,
	ENTITY_TYPE_THWOMP = 20,
	ENTITY_TYPE_TOGGLE_MINE = 21,
	ENTITY_TYPE_EVIL_NINJA = 22,
	ENTITY_TYPE_DUAL_LASER = 23,
	ENTITY_TYPE_BOOST_PAD = 24,
	ENTITY_TYPE_BAT = 25,
	ENTITY_TYPE_MICRO_DRONE = 26,
	ENTITY_TYPE_EYE_BAT = 27,
	ENTITY_TYPE_SHOVE_THWOMP = 28,
	ENTITY_TYPE_PLAYER_CONTROLLED_ROCKET = 29,
	// RECON: killer kind compared in Ninja::postCollision (the laser drone's
	// value; which entity reports it is not read yet).
	ENTITY_TYPE_EVIL_NINJA_KILL = 13,
};

// Response of a solid entity to an overlapping circle (filled by
// collideVsCircle_Physical). Layout from Ninja::collideVsObjects and the
// entities' implementations (EntityThwomp: solid 0, crushing 1; bounce block:
// 0, 0). RECON: field names.
struct CollisionResultPhysical {
	// RECON: `crushing` is left uninitialized (Ninja::collideVsObjects stores
	// only depth, normal and solid = 1). Entities write both flags whenever
	// they report a hit, except EntityShoveThwomp, which leaves `crushing`
	// as it was.
	CollisionResultPhysical() : depth(0.0), solid(true) {}

	double depth;             // +0x00 push distance along normal
	rsblsb::DVector2 normal;  // +0x08
	bool solid;               // +0x18 cancel velocity into the surface (else push it)
	bool crushing;            // +0x19 counts towards being crushed
};

// Response of an entity to a ninja or ragdoll particle touching it (filled
// by collideVsCircle_Logical). The callers zero +0x00..+0x11 and
// +0x14..+0x5c: Ninja::postCollision before every entity (O: before its loop
// and at the end of each iteration), Ragdoll2::postCollision only once, so
// there fields an entity does not write keep the previous entity's values.
// RECON: field names; the offsets are observed in Ninja::postCollision and the
// entities.
struct CollisionResultLogical {
	enum Event {
		EVENT_NONE = 0,
		EVENT_EXIT = 1,
		EVENT_KILLED = 2,
		EVENT_COUNTED = 3,    // RECON: bumps a per-tick, per-player counter (gold?)
		EVENT_OPEN_DOOR = 4,
		EVENT_DOOR = 5,          // regular or locked door opened: payload as appendDoorPayload
		EVENT_TRAP_DOOR = 6,     // trap door closed
		EVENT_LAUNCH = 7,
		EVENT_EVIL_NINJA_CHASE = 8,
		EVENT_COUNT = 9,
	};

	rsblsb::DVector2 normal;    // +0x00
	bool removeEntity;          // +0x10
	int event;                  // +0x14 Event
	union {                     // +0x18
		struct {
			int killerKind;     // +0x18 also the door id for EVENT_OPEN_DOOR
			double data[4];     // +0x20 passed to Simulator::eventPlayerWasKilled
			unsigned int pid;   // +0x40 RECON: player the killer belongs to
		} kill;
		struct {
			double x, y;        // +0x18 EVENT_LAUNCH boost
		} launch;
		// Entities append their payload here (count in valueCount): the
		// exit switch its door's id, the launch pad the boost's x and y, a
		// door its segment, cell, two edge indices and whether they are X
		// edges.
		const Segment* segments[8]; // +0x18 + 8 * i
		struct {
			unsigned int id;    // +0x18 + 8 * i
			unsigned int pad;
		} ids[8];
		double values[8];       // +0x18 + 8 * i
	};
	int valueCount;             // +0x58 entries used in ids[] / values[]
	char pad5c[0x60 - 0x5c];
};

NPP_LAYOUT_ASSERT(sizeof(CollisionResultLogical) == 0x60, "valueCount at +0x58");
NPP_LAYOUT_ASSERT(offsetof(CollisionResultLogical, valueCount) == 0x58, "layout");

// Per-tick animation rates of the entities, filled by setAnimationData
// from the anim_* svars (each multiplied by anim_animation_rate). Entities
// advance their animations by rate / 60 per tick.
struct EntityAnimationData {
	float animationRate;       // +0x00
	float goldCollect;         // +0x04
	float exitDoorOpen;        // +0x08
	float exitSwitchOpen;      // +0x0c
	float regularDoorOpen;     // +0x10
	float lockedDoorOpen;      // +0x14
	float trapDoorOpen;        // +0x18
	float launchPadRest;       // +0x1c
	float droneTurn;           // +0x20
	float floorGuardEyeMove;   // +0x24
	float rocketOpen;          // +0x28
	float rocketClose;         // +0x2c
	float turretOpen;          // +0x30
	float turretClose;         // +0x34
	float toggleMineTouch;     // +0x38
	float toggleMineOpen;      // +0x3c
	float boostPadFade;        // +0x40
	float batMidRotation;      // +0x44
	float batOutRotation;      // +0x48
};

void setAnimationData(EntityAnimationData& data); // 0x04abfa40

// Entities step their animations by a rate per second, at 60 ticks/s.
const float kAnimationStep = 1.0f / 60.0f;

class BaseEntity {
public:
	// Not in the binary as a function: every constructor inlines it.
	BaseEntity(unsigned int id, EntityType_Enum type)
		: gridSlot(-1), id(static_cast<unsigned short>(id)), type(static_cast<unsigned char>(type)), active(true)
	{
	}

	virtual bool collideVsCircle_Physical(CollisionResultPhysical& result, rsblsb::DVector2 pos, rsblsb::DVector2 vel,
		rsblsb::DVector2 oldPos, double radius);                                  // 0x04938f20
	virtual bool collideVsCircle_Logical(const Simulator* sim, const Ninja* ninja, CollisionResultLogical& result,
		rsblsb::DVector2 pos, rsblsb::DVector2 vel, rsblsb::DVector2 oldPos, double radius, double margin); // 0x0493a140

	int gridSlot;                    // +0x08 cell in the GridEntity, -1 when not registered
	unsigned short id;               // +0x0c index in the level (doors and switches refer to each other by it)
	unsigned char type;              // +0x0e EntityType_Enum
	bool active;                     // +0x0f think() and collisions run only when set
	rsblsb::DVector2 pos;            // +0x10
};

// The touch most deadly enemies report: a ninja overlapping the circle of
// `radius` around `entity` is killed (returns false); for anything else the
// result's normal is a throw of 12 away from the centre, lifted by 4
// (returns true). RECON: helper; the binary has this code in each class.
bool reportTouchKill(const BaseEntity& entity, double radius, const Ninja* ninja, CollisionResultLogical& result,
	rsblsb::DVector2 touchPos, double touchRadius);
