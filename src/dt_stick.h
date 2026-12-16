// Daytona USA -- the pad's left stick as steering: dead zone, response, speed (see dt_stick.cpp).
#pragma once

#include <cstdint>

namespace dt_stick {

// After the game's pad update has filled the pad record at `pad`: put the
// stick_dead_zone setting where the game keeps its dead zone for that pad.
void OnPadUpdate(uint8_t* base, uint32_t pad);

// Takes the three stick settings up. Call it on the thread that changes them
// (the render thread, which draws the settings screen): once before the game
// starts and then every present.
void RefreshSettings();

// The stick log is on (the Debug page's "Stick log", or DT_STICK_LOG=1).
bool LogOn();

}  // namespace dt_stick
