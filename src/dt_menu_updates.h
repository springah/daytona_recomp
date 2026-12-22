// Daytona USA -- the Updates page of the in-game menu (dt_menu.h), on the updater the set-up window has too
// (src/update/self_update.h). Nothing asks the network by itself: only the "Check now" button does.

#pragma once

#include "update/self_update.h"

#include <ports_menu/ports_menu.h>

#include <functional>
#include <memory>

namespace dt_menu {

// `quit_and_update` ends the game and opens the set-up window's Updates page, which downloads and installs (Windows
// only); false when the program could not be started again, and the game goes on.
std::unique_ptr<pmenu::Page> MakeUpdatesPage(pmenu::Menu& menu, recomp::update::Config updater,
                                             std::function<bool()> quit_and_update);

}  // namespace dt_menu
