#pragma once

#include "../BaseEntity.h"

class GridEdge;
class GridEntity;
class GridSegment;
class Ninja;
struct EvilNinjaFrame;

enum EvilNinjaState_Enum {
	// RECON: names.
	EVIL_NINJA_IDLE = 0,       // at home; touching it starts a chase (EVENT_EVIL_NINJA_CHASE)
	EVIL_NINJA_WAITING = 1,    // counting the delay down
	EVIL_NINJA_CHASING = 2,    // replaying the target's trail; deadly
	EVIL_NINJA_RETURNING = 3,  // back at home, animating for returnTimer ticks
};

// Evil ninja (type 22): once touched, follows the toucher's recorded trail
// after a delay, killing it if it catches up; it goes home when it reaches
// the live end of the trail.
class EntityEvilNinja : public BaseEntity {
public:
	EntityEvilNinja(unsigned int id, double x, double y); // 0x04948810
	void startIdling(bool unused); // 0x049488a0 RECON: the flag is not read
	void initForSimulator(GridEntity& entities, GridEdge& edges, GridSegment& segments); // 0x049488e0
	void think(Simulator& sim); // 0x04948900
	// Drops a chase that has no target or trail; counts the delay down.
	void sampleCurrentStateOfTarget(const Ninja* target); // 0x04948b50
	void restartAnimation(); // 0x04948bb0
	void simStop(); // 0x04948be0
	void startChasing(const Ninja* target, EvilNinjaFrame* trail, int trailIndex, int delay); // 0x04948bf0
	bool collideVsCircle_Logical(const Simulator* sim, const Ninja* ninja, CollisionResultLogical& result,
		rsblsb::DVector2 pos, rsblsb::DVector2 vel, rsblsb::DVector2 oldPos, double radius,
		double margin) override; // 0x04948c90

	rsblsb::DVector2 home;            // +0x20
	rsblsb::DVector2 lastTouch;       // +0x30 RECON: name; home, or where it was touched while idle
	double radius;                    // +0x40 10 idle, 6 chasing
	EvilNinjaState_Enum state;        // +0x48
	int delay;                        // +0x4c ticks left before chasing (120 at first)
	const Ninja* target;              // +0x50
	EvilNinjaFrame* trail;            // +0x58 the target's trail (Simulator::trails)
	int frame;                        // +0x60 next trail frame replayed
	int startFrame;                   // +0x64 RECON: not set by the ctor
	int startDelay;                   // +0x68
	float fade;                       // +0x6c 0..1, closes in on the live target
	bool unknown70;                   // +0x70 RECON: cleared by the ctor, not read here
	rsblsb::DVector2 unknown78;       // +0x78 RECON: zeroed by the ctor, not read here
	int returnTimer;                  // +0x88 RECON: not set by the ctor
};
