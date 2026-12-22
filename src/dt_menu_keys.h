// Daytona USA -- the keyboard keys of the in-game menu (dt_menu.h): which rows Controls > Keyboard keys has.

#pragma once

#include <ports_menu_rexglue/keys_page.h>

#include <span>

namespace dt_menu {

// In the page's order. Without the keys the game never reads (the right stick, the two stick buttons, the guide
// button): those stay lines of daytona.ini, and the menu neither shows nor writes them.
std::span<const pmenu::rexglue::KeyRow> KeyRows();

}  // namespace dt_menu
