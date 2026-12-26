#pragma once

// Recorded inputs of a run: one input byte per player per frame (the bits
// Ninja::think reads), with the run's mode and players. Serialized for the
// leaderboards, the replay cache and the attract mode.

// RECON: names; only the values the replay code tests are known.
enum GameMode_Enum {
	GAME_MODE_0 = 0,
	// GameManager::update's dispatch (updatePlaying*). RECON: names.
	GAME_MODE_SINGLE_PLAYER = 0,
	GAME_MODE_COOP = 1,
	GAME_MODE_RACE = 2,
	GAME_MODE_DEATHMATCH = 3,
	GAME_MODE_NONE = 4, // RECON: name; the count, and the level lists' default
};

// The kind of run: a level, an episode or a story (the server requests send
// level_id / episode_id / story_id for 0 / 1 / 2). A story replay records
// one player into a single long buffer (all eight arrays end to end, up to
// 0xd2f00 frames).
enum PlayingLevelType_Enum {
	PLAYING_LEVEL_TYPE_LEVEL = 0,
	PLAYING_LEVEL_TYPE_EPISODE = 1,
	PLAYING_LEVEL_TYPE_STORY = 2,
	PLAYING_LEVEL_TYPE_NONE = 3, // RECON: name; download_replay_callback's "none asked"
};

// RECON: names.
enum ReplayState_Enum {
	REPLAY_STATE_IDLE = 0,
	REPLAY_STATE_RECORDING = 1,
	REPLAY_STATE_PLAYING = 2,
};

class Replay {
public:
	static const unsigned int kMaxPlayers = 8;
	static const unsigned int kFramesPerPlayer = 0x1a5e0;            // 30 minutes at 60 Hz
	static const unsigned int kLongFrames = kFramesPerPlayer * kMaxPlayers; // 4 hours, type 2
	static const unsigned int kHeaderSize = 0x1a;
	static const unsigned int kVersion = 1;

	Replay(); // 0x04aa8590
	// Starts an empty replay for recording: `players` holds 8 flags.
	void init(GameMode_Enum mode, PlayingLevelType_Enum levelType, unsigned int unknown04, const int* players,
		unsigned int unknown10); // 0x04aa85f0
	void reset(unsigned int unknown10); // 0x04aa86c0
	// Serialized size: the header, then per recorded player its id and one
	// byte per frame.
	unsigned int getDataSize() const;   // 0x04aa8370
	// Writes the serialized replay if it fits in `capacity`; returns the
	// bytes written, or 0.
	unsigned int serializeNoMalloc(unsigned char* out, unsigned int capacity) const; // 0x04aa83d0
	// As serializeNoMalloc into *out, allocating it (new[]) when null;
	// returns the bytes written (writeAttractModeFiles uses them).
	unsigned int serialize(unsigned char** out) const; // 0x04aa8a80
	// Reads a serialized replay; false on a bad type, size or frame count.
	bool deserialize(const unsigned char* data, unsigned int size); // 0x04aa8b10
	void copyTo(Replay* other) const; // 0x04aa8720
	// Moves to the next frame while recording or playing; false once the
	// replay has ended (played out, or the recording buffer is full).
	bool advanceFrame(); // 0x04aa8850
	// Records this frame's inputs (one byte per player).
	void writeFrames(const unsigned char* inputs); // 0x04aa88b0
	// The recorded inputs of this frame (8 bytes; type 2 fills all of them).
	void readFrames(unsigned char* inputs); // 0x04aa8990

	int state;                         // +0x00 ReplayState_Enum
	unsigned int unknown04;            // +0x04 serialized; RECON: a level or user id
	int replayId;                      // +0x08 the server id ReplayCache loaded it as; -1 from the constructor, not serialized
	GameMode_Enum gameMode;            // +0x0c
	unsigned int unknown10;            // +0x10 serialized
	unsigned char players;             // +0x14 bit per recorded player
	unsigned int numFrames;            // +0x18
	unsigned int frame;                // +0x1c the current frame
	unsigned int finished;             // +0x20 set once advanceFrame reaches the end
	PlayingLevelType_Enum levelType;   // +0x24
	int playerIds[kMaxPlayers];        // +0x28 -1 for none
	unsigned char frames[kMaxPlayers][kFramesPerPlayer]; // +0x48

private:
	int countPlayers() const;
	unsigned char* longFrames() { return frames[0]; }
	const unsigned char* longFrames() const { return frames[0]; }
};

// A run in progress (src/game/TempReplayData.h).
struct TempReplayData;
