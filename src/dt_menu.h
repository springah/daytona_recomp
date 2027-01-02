// Daytona USA -- the new in-game settings menu: what of it is this game's own.
//
// In use whenever the native renderer draws the overlay. With --gpu_plugin=xenos the SDK owns the overlay, and there is
// no settings screen (main.cpp, NoSettingsScreen).
//
// The menu itself is the ports_menu library, and everything any game on this SDK needs around it is that library's second
// part, ports_menu_rexglue: its life on the overlay (OverlayMenu, whose header says who calls what when), the input, the
// store over the settings in force and the ini file, the pages for the keys, the steering wheel, the achievements and the
// updates, the window's size. Here are the settings, the pages they are on, and the words.
//
//   dt_menu_settings.*   every setting: label, values, ini key, how it applies
//   dt_menu_keys.*       the rows of the Keyboard keys page
//   dt_menu_wheel.*      what the Steering wheel pages are told about this game
//   dt_menu.cpp          the pages, and what the Updates page asks and says
//
// In a race the game is told a system screen is up and goes to its own pause screen
// (OverlayHost::screen_up).
//
// Test switch: DT_MENU_SCRIPT (ports_menu_rexglue/input_reader.h; BUILDING.md).

#pragma once

#include "dt_menu_settings.h"

#include <ports_menu_files/self_update.h>
#include <ports_menu_rexglue/overlay_menu.h>

#include <filesystem>
#include <functional>
#include <memory>
#include <string>

namespace dt_menu {

using GameMenu = pmenu::rexglue::OverlayMenu;
// True while the game must not see any input because of the menu. Any thread.
using pmenu::rexglue::InputClaimed;

struct Host {
    pmenu::rexglue::OverlayHost overlay;
    SettingsHost settings;
    std::function<rex::system::AchievementManager*()> achievements;   // null while no game runs
    pmenu::update::Config updater;
    std::function<void(bool on)> save_check_at_start;    // into daytona.ini, [Updates] check_at_start
    // Ends the game and opens the set-up window's Updates page, which downloads and installs (Windows only); false when
    // the program could not be started again, and the game goes on.
    std::function<bool()> quit_and_update;
    std::filesystem::path logs_dir;                      // empty: not known
    std::string log_name;                                // this run's log
};

// On the UI thread, once the overlay's drawer and the window exist and every setting has its value.
std::unique_ptr<GameMenu> MakeGameMenu(Host host);

}  // namespace dt_menu
