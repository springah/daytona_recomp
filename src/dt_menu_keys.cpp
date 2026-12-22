// Daytona USA -- the keyboard keys of the in-game menu (dt_menu_keys.h).

#include "dt_menu_keys.h"

namespace dt_menu {

namespace {

// A race reads the triggers and the game's menus read the stick's up and down: each pair below is one key by default
// (Up and W, Down and S), and may be. Every other key counts in both places, or was not shown to count in only one.
constexpr const char* kRace = "race";
constexpr const char* kMenus = "menus";

constexpr pmenu::rexglue::KeyRow kKeyRows[] = {
    {"keybind_lstick_left", "Steer left", "", "Also left in the game's menus."},
    {"keybind_lstick_right", "Steer right", "", "Also right in the game's menus."},
    {"keybind_right_trigger", "Accelerate", kRace, "May be the same key as Menu up."},
    {"keybind_left_trigger", "Brake", kRace, "May be the same key as Menu down."},
    {"keybind_left_shoulder", "Shift down", "", ""},
    {"keybind_right_shoulder", "Shift up", "", ""},
    {"keybind_x", "Gear 1", "", ""},
    {"keybind_a", "Gear 2 / confirm", "", ""},
    {"keybind_y", "Gear 3", "", ""},
    {"keybind_b", "Gear 4 / back", "", ""},
    {"keybind_dpad_up", "Camera 1", "", ""},
    {"keybind_dpad_down", "Camera 2", "", ""},
    {"keybind_dpad_left", "Camera 3", "", ""},
    {"keybind_dpad_right", "Camera 4", "", ""},
    {"keybind_lstick_up", "Menu up", kMenus, "Up in the game's own menus. May be the same key as Accelerate."},
    {"keybind_lstick_down", "Menu down", kMenus, "Down in the game's own menus. May be the same key as Brake."},
    {"keybind_start", "Pause", "", "Also starts the game at the title."},
    {"keybind_back", "Special", "", ""},
    {"bind_fullscreen", "Fullscreen", "", "Changes between fullscreen and a window."},
    {"bind_achievements", "Achievements", "", "Opens this menu on the achievements, and closes it."},
};

}  // namespace

std::span<const pmenu::rexglue::KeyRow> KeyRows() { return kKeyRows; }

}  // namespace dt_menu
