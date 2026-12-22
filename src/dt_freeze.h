// Daytona USA -- the game held still while one of this port's own screens is up (the F4
// settings, the F7 / Main Menu achievements list). See dt_freeze.cpp.
//
// The setting is daytona.ini's [Display] menu_pauses_game (false by default). Off, the game runs
// on behind the screens as in v1.2.16 (and is paused only in a race, by the "a system screen is
// up" notice, as since v1.2.14).

#pragma once

#include <cstdint>

namespace dt_freeze {

// The setting, now ([Display] menu_pauses_game, or DT_FREEZE=0/1 for a run).
bool Enabled();

// A screen of the port's is up (true) or none is (false). Any thread, any time: this is the
// shape of the shared menu library's set_paused(bool). The game is held from the start of its
// next frame until this is false again. Ignored (always "not paused") with the setting off.
void SetPaused(bool paused);

// True while the game must not see any input: a screen is up, or the game is still held. For
// the input system's "claimed" callbacks (pads, keyboard and mouse).
bool InputClaimed();

// True while the game's frame thread is held.
bool Holding();

// From the game's frame function (sub_8219B320), on its thread, before a frame: while paused,
// stays here presenting the last picture with the overlay over it, at the display's rate.
// Returns true when it held (the caller does not count the time held as game time).
bool HoldIfPaused();

// From the game's XInputGetState, after it ran, before any test switch adds to the answer:
// what the game was given, for DT_FREEZE_LOG=1 (and a count of reads while held, which
// must stay 0).
void AfterGamePadRead(const uint8_t* base, uint32_t user, uint32_t result, uint32_t state_ea);

// Frames of the game run since the last resume (for the race's "screen gone" notice, sent a
// few frames after the game had the "up" one).
uint32_t FramesSinceResume();
// Called by the frame function each time a frame runs.
void CountFrame();

}  // namespace dt_freeze
