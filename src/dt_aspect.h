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

// The game window's size in pixels, for "auto". Call it once the window exists
// and before the game runs, and again whenever the window changes size (the
// renderer does, when it rebuilds its swapchain): under "auto" the picture
// takes the window's new shape at a guest Swap, once the size has stood still.
void SetWindowSize(uint32_t width, uint32_t height);

// The aspect in force (width / height), or 0 when it is the game's own 16:9.
// Decided at the first call; since 2026-12-16 it can change while the game
// runs (OnGuestSwap), so nothing should keep a copy of it.
float Wanted();

// A new aspect_ratio value picked while the game runs (the F4 screen): taken
// up at the next guest Swap, with no restart.
void SetLive(std::string_view value);

// Called at every guest Swap, before the renderer's own end of frame: the one point where the
// picture's shape may change while the game runs.
void OnGuestSwap(uint8_t* base);

// daytona.ini's [Graphics] hud_position: "centre" (the default: with a wide picture the whole
// HUD stays in a 16:9 block in the middle) or "edges" (in a race, lap and lap times go to the
// left edge of the wide screen and position, traffic radar and course map to the right edge;
// menus and everything else stay as they are). Takes effect at once; does nothing at 16:9.
void SetHudPosition(std::string_view value);
bool HudAtEdges();

// Is the race HUD up (the layer of its POSITION label is registered), as of the last guest Swap?
// That is a race being driven, as opposed to the title, the menus or a loading screen. Any thread.
bool RaceHudIsUp();

// Is this upright rectangle (in the pixels the game's 2D quads are drawn in on the wide screen)
// one of the quads of the sky behind a race? The sky is four copies of a panorama, each a flat
// quad and a row of picture tiles, placed afresh every picture (dt_aspect.cpp, sub_821E7E10);
// true for a rectangle that lies in one of the four as placed in the last half second, with
// its left, right and top on that copy's grid of tiles. For the renderer, whose "continue a
// menu panel to the screen's edge" must not take a sky tile for a panel.
bool IsSkyQuad(float x0, float y0, float x1, float y1);

}  // namespace dt_aspect
