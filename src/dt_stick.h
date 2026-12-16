// Daytona USA -- the pad's left stick as steering: dead zone, response, speed (see dt_stick.cpp).
#pragma once

#include <cstdint>

namespace dt_stick {

// After the game's pad update has filled the pad record at `pad`: put the
// stick_dead_zone setting where the game keeps its dead zone for that pad.
void OnPadUpdate(uint8_t* base, uint32_t pad);

}  // namespace dt_stick
