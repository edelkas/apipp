#pragma once

#include "../NppVersion.h"

// The option values the options screen edits (the binary's NPPOptions.cc).
#include "NPPOption.h"

// The option values (NPPCache +0x18; setDefaultOptions resets them).
// NPPOption_Enum gives each option's field. Values are indices into the
// option's values unless noted. 0x804 bytes. Offsets below are NPPCache's
// (this struct's plus 0x18). RECON: names, after the options' keys or what
// reads them.
//
// The defaults are the binary's: NPPCache's constructor writes them inline
// (the members with initializers; the rest is left as it was), and
// setDefaultOptions assigns a value-initialized NPPOptions (the rest
// zeroed), then fills optionUnlocked and songEnabled.
struct NPPOptions {
	// The volumes, 0..9; NPPSoundManager plays at volume / 9.
	unsigned int musicVolume = 9; // +0x18
	int bgmType = 0;              // +0x1c 0 shuffle, 1 in order
	unsigned int sfxVolume = 9;   // +0x20
	// The blood option: 2 draws none (VFXRenderer::bleed).
	int goreSetting = 0;              // +0x24
	unsigned int colourblindness = 0; // +0x28 0 off, 1 red-green, 2 blue-yellow, 3 monochromatism
	// RECON: no option names these three; 1 by default.
	int unknown2c = 1; // +0x2c
	int unknown30 = 1; // +0x30
	int unknown34 = 1; // +0x34
	// Nonzero: the time bars show over a replay being played back
	// (InGameOverlayMenu::render).
	int replayTimeBars = 1; // +0x38
	// Nonzero: retrying a level after dying skips the ready state
	// (GameManager::updatePostGame).
	int quickRetry = 1; // +0x3c
	// The particle option: 0 draws a quarter of the mine explosions'
	// particles, 2 four times as many (VFXRenderer::spawnParticles).
	int particleQuality = 1;  // +0x40
	int vectorSilhouette = 1; // +0x44
	int serialNumbers = 1;    // +0x48
	// Nonzero: a replay being played back shows its inputs over the ninjas
	// (InGameOverlayMenu::render).
	int replayInputs = 0; // +0x4c
	// Nonzero: in co-op, the last player alive lets a dead one end the try
	// (GameManager::updatePlayingCoOp). The options' "CAS".
	int coopDeadRestart = 1;     // +0x50
	unsigned int numberwang = 0; // +0x54 an index into NUMBERWANG_VALUES_STRS
	// Nonzero: the episode restart shortcut (GameManager::update).
	int episodeRestartShortcut = 0; // +0x58
	int editorShowHelp = 1;         // +0x5c
	int editorReverseSwap = 0;      // +0x60
	int editorModalPickup = 1;      // +0x64 0 modal, 1 toggle
	int editorModalModify = 1;      // +0x68
	int editorModalFineGrid = 1;    // +0x6c
	// The timer bar option, an index into TIMERBAR_SIZES: a saved story's
	// time is capped to it (GameManager::startGameFromSavedStory).
	int timerBarSize = 0;   // +0x70
	int anarchy = 0;        // +0x74
	int mysteriousness = 0; // +0x78 0 low, 1 high
	int winInvincible = 0;  // +0x7c nonzero makes celebrating ninjas untouchable
	int isItArt = 1;        // +0x80 0 yes, 1 maybe, 2 no
	// The gamification option. Nonzero: colours unlock with progress
	// (getUnlockedColours); zero: all listed ones are open.
	int colourProgression = 1; // +0x84
	int unknown88 = 0;         // +0x88 RECON: no option names it
	// The trigger finger option (0..1; 0 shows "on"): while 0, holding up
	// also sets input bit 8 (InputSource::generateInputFrames).
	int upOption = 1; // +0x8c
	// The in plain sight option. How players are coloured (the colour
	// getters): 0 gives every player player 0's colours, 2 draws them in the
	// palette's background colours. RECON: meaning of the values.
	int colourMode = 1;    // +0x90
	int enlightenment = 1; // +0x94 0 on, 1 off
	// The ACC option. Nonzero: a quit from the post-game menu may deal a new
	// colour (GameManager::updatePostGame).
	int dealColours = 0; // +0x98
	// The retry delay option. Nonzero: the post-game menu waits
	// pog_menu_input_delay (else 5) unless player 0 gave up
	// (GameManager::setPlayingState).
	int unknown9c = 1;                // +0x9c
	unsigned int triggerDeadzone = 5; // +0xa0 1..9
	// The submit level scores option (the side menus toggle it too); set, an
	// episode won in co-op opens the post-game menu with +0x164 = 0.
	int unknownA4 = 0;             // +0xa4
	unsigned int screenScale = 10; // +0xa8 1..10
	unsigned char pad0ac[0x220 - 0xac];
	// Per NPPOption: nonzero once unlocked (the options screen shows locked
	// ones as "??????????"). The post-game menu sets the unlockable ones
	// (PostGameMenu::checkUnlocks). The timer bar's counts the sizes unlocked
	// (0..5; single-player sets GameManager +0xd0185 once the time left
	// reaches that size) and in plain sight's its two unlocks (2: the
	// invisible value too). RECON: 126 entries, up to songEnabled (only the
	// first NPP_OPTION_COUNT are used); setDefaultOptions clears them all.
	int optionUnlocked[126]; // +0x220
	// The options' playlist: nonzero plays the credits entry (0 is the
	// headings' row, which the playlist walk does not skip; setDefaultOptions
	// leaves it 0 and enables 1..256). RECON: name.
	int songEnabled[257]; // +0x418
};
NPP_LAYOUT_ASSERT(sizeof(NPPOptions) == 0x804, "NPPOptions layout");

// The defaults: every option at its default, optionUnlocked 0..19 and
// 28..32 set (the rest locked), songs 1..256 enabled. 0x04aa0420
void setDefaultOptions(NPPOptions* options);
