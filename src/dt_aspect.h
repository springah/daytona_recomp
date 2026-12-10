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

// daytona.ini's [Graphics] hud_position: "centre" (the default: with a wide picture the whole
// HUD stays in a 16:9 block in the middle) or "edges" (in a race, lap and lap times go to the
// left edge of the wide screen and position, traffic radar and course map to the right edge;
// menus and everything else stay as they are). Takes effect at once; does nothing at 16:9.
void SetHudPosition(std::string_view value);
bool HudAtEdges();

// Is this upright rectangle (in the pixels the game's 2D quads are drawn in on the wide screen)
// one of the quads of the sky behind a race? The sky is four copies of a panorama, each a flat
// quad and a row of picture tiles, placed afresh every picture (dt_aspect.cpp, sub_821E7E10);
// true for a rectangle that lies in one of the four as placed in the last half second, with
// its left, right and top on that copy's grid of tiles. For the renderer, whose "continue a
// menu panel to the screen's edge" must not take a sky tile for a panel.
bool IsSkyQuad(float x0, float y0, float x1, float y1);

}  // namespace dt_aspect
