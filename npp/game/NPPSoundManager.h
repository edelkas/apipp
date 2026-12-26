#pragma once

#include "../rsblsb/AudioEngine.h"
#include "MusicCredits.h"

// RECON: names. Ninja::simKill plays 0 for suicide and 3 for enemy types
// 1-2; 1 and 2 pick from other sets (playRagdollImpact).
enum RagdollSound_Enum {
	RAGDOLL_SOUND_DEFAULT = 0,
	RAGDOLL_SOUND_1 = 1,
	RAGDOLL_SOUND_SOFT = 2,
	RAGDOLL_SOUND_3 = 3,
};

// The game's sounds and music on top of rsblsb::AudioEngine: each sound is
// a resource pack event looked up by name (ResourceManager::soundLookup)
// and played at the effects volume (options 0..9); the music walks the
// soundtrack (MusicCredits.h) through the options' playlist. The `x`
// positions the simulation passes are unused: with snd_pan_based_on_position
// every sound is panned to 0.5, else 0. RECON: field names; the layout is
// the binary's (8 bytes).
class NPPSoundManager {
public:
	NPPSoundManager();  // 0x04aa05c0 (empty)
	~NPPSoundManager(); // 0x04aa05d0 (empty)
	// Reads the pan option, registers the soundtrack and shuffles the
	// shuffle deck. 0x04aa05e0
	void init();
	void setSoundData(); // 0x04aa06d0 rereads snd_pan_based_on_position
	void setMusicData(); // 0x04aa06f0 registers the soundtrack again

	// The music. Each plays the track at the music volume and, if it
	// started, makes it current and writes "artist - title" to the cache.
	void playNextSong();               // 0x04aa0740 the next one in the playlist
	void playPrevSong();               // 0x04aa08a0 restarts it past half a second, else the previous one
	void playSong(int index);          // 0x04aa0a30 credits entry index + 1 (RECON: the last index it takes reads past the table)
	void playShuffleSong(bool restart); // 0x04aa0b30 the shuffle deck's next enabled track

	void playChaseDroneStartChasing(double x) const;  // 0x04aa0d00
	void playChaingunPreShoot(double x) const;        // 0x04aa0e30
	void playChaingunPostShoot(double x) const;       // 0x04aa0f60
	void playChaingunShot(double x) const;            // 0x04aa1090
	// A zap (one of three) or, with `wall`, the bounce off a tile.
	void playDeathballZap(double x, bool wall) const; // 0x04aa11c0
	void playDoorExitOpen(double x) const;            // 0x04aa1640
	void playDoorExitVictory(double x) const;         // 0x04aa1770
	void playDoorLockedClosedToOpen(double x) const;  // 0x04aa18a0
	void playDoorRegularClosedToOpen(double x) const; // 0x04aa19d0
	void playDoorRegularOpenToClosed(double x) const; // 0x04aa1b00
	void playDoorTrapOpenToClosed(double x) const;    // 0x04aa1c30
	void playDroneLaserPreShot(double x) const;       // 0x04aa1d60
	void playDroneLaserPostShot(double x) const;      // 0x04aa1e90
	void playDroneLaserShot(double x) const;          // 0x04aa1fc0
	rsblsb::ChannelHandle playDroneLaserShootingLoop(double x) const; // 0x04aa20f0
	void playEvilNinjaAppearing(double x) const;      // 0x04aa2230 (empty)
	rsblsb::ChannelHandle playFloorChaserStartChasing(double x) const; // 0x04aa2240
	void playGaussTurretFire(double x) const;         // 0x04aa2380
	rsblsb::ChannelHandle playGaussTurretTargetLoop(double x) const; // 0x04aa24b0
	void playGuassTurretPostFire(double x) const;     // 0x04aa25f0 (sic)
	void playGoldPickup(double x) const;              // 0x04aa2720
	rsblsb::ChannelHandle playLaserTurretLoop(double x) const; // 0x04aa2850
	void playLaunchpadLaunch(double x) const;         // 0x04aa2990
	void playShoveActivate(double x) const;           // 0x04aa2bf0
	void playShoveReleased(double x) const;           // 0x04aa2d20
	void playToggleMineMoveOff(double x) const;       // 0x04aa2e50
	void playToggleMineMoveOn(double x) const;        // 0x04aa2f80
	void playNinjaJump(double x) const;               // 0x04aa30b0
	void playNinjaLand(double x, double intensity) const; // 0x04aa3520
	rsblsb::ChannelHandle playNinjaSkid(double x) const;      // 0x04aa3a80
	rsblsb::ChannelHandle playNinjaWallslide(double x) const; // 0x04aa3bc0
	void playRocketTurretFire(double x) const;        // 0x04aa3cf0
	rsblsb::ChannelHandle playRocketThrust(double x) const; // 0x04aa3f50
	void playExplosion(double x) const;               // 0x04aa4090
	void playZap(double x) const;                     // 0x04aa4530
	void playThwompStartChasing(double x) const;      // 0x04aa5010
	void playThwompStopChasing(double x) const;       // 0x04aa5140
	void playEvilNinjaSpawn(double x) const;          // 0x04aa5270 (empty)
	void playEvilNinjaTrigger(double x) const;        // 0x04aa5280
	// The rocket's thrust gets louder as it closes in (full at 0, three
	// quarters from 250 on). 0x04aa53b0
	void setRocketThurstDistanceToTarget(rsblsb::ChannelHandle& channel, double distance) const;
	void setVolume(rsblsb::ChannelHandle& channel, double volume) const; // 0x04aa5430 times the effects volume
	void playBoostPad(double x) const;                // 0x04aa5470
	void playRaceCount(int count) const;              // 0x04aa55a0 3, 2, 1 (others: nothing)
	void playRaceStart() const;                       // 0x04aa58e0
	void playUIBack() const;                          // 0x04aa5a00
	void playUIError() const;                         // 0x04aa5b20
	void playUIFocus() const;                         // 0x04aa5c40
	void playUIMove() const;                          // 0x04aa5d60
	void playUIPage() const;                          // 0x04aa5e80
	void playUISelect() const;                        // 0x04aa5fa0
	void playRagdollImpact(double x, RagdollSound_Enum kind) const; // 0x04aa60c0

	bool panBasedOnPosition; // +0x00 snd_pan_based_on_position
	int currentSong;         // +0x04 the playing track's credits entry, -1 before any
};

extern NPPSoundManager* npp_sound_manager;

// The shuffle deck (playShuffleSong) and how many songs it has dealt since
// its back half was last shuffled. RECON: file statics in the binary
// (shuffle_song_indices, num_shuffle_songs_played); extern for the tests.
extern int shuffle_song_indices[kNumMusicCredits];
extern unsigned int num_shuffle_songs_played;
