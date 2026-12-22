// Daytona USA -- the Achievements page of the in-game menu (dt_menu.h): the list from the player's own game files, with
// what this player has unlocked. Kept by the SDK's AchievementManager; the page only reads it.
//
// No icons: this port's overlay has no place to make a texture before its pass begins (the pre-draw hook already runs
// inside it), and an upload there stopped the picture on a Steam Deck (g_imgui_pending in dt_plume.cpp).

#pragma once

#include <ports_menu/ports_menu.h>

#include <functional>
#include <memory>

namespace rex::system {
class AchievementManager;
}

namespace dt_menu {

inline constexpr const char* kAchievementsEntry = "Achievements";   // its name in the menu's left list

// `manager` may answer null (no game running yet): the list is empty then.
std::unique_ptr<pmenu::Page> MakeAchievementsPage(std::function<rex::system::AchievementManager*()> manager);

}  // namespace dt_menu
