// Daytona USA -- a wider picture than 16:9 (see dt_aspect.cpp).
#pragma once

#include <cstdint>
#include <string_view>

namespace dt_aspect {

// daytona.ini's [Graphics] aspect_ratio: "16:9" (the game's own), "21:9", "32:9",
// any <width>:<height>, a number such as 2.37, or "auto" (the shape of the window
// as it opens: see SetWindowSize). Read once, before the game starts; a change
// takes effect at the next start. DT_ASPECT overrides it.
void SetFromIni(std::string_view value);

// The game window's size in pixels as it opened, for "auto". Call it once the
// window exists and before the game runs; a later resize or F11 is not followed.
void SetWindowSize(uint32_t width, uint32_t height);

// The aspect asked for (width / height), or 0 when the game's own 16:9 stays.
// Fixed from its first call on: the game's display mode and the frame target
// are both sized from it once.
float Wanted();

}  // namespace dt_aspect
