// Daytona USA -- the keyboard keys of the in-game menu (dt_menu.h): which rows Controls > Keyboard keys has, and a key's
// name in daytona.ini for the key the menu library saw.

#pragma once

#include <ports_menu/ports_menu.h>

#include <cstdint>
#include <span>
#include <string>

namespace dt_menu {

// One row of the page. The setting's name is its id in the menu, its line above the first section of daytona.ini and
// the SDK's setting, all three.
struct KeyRow {
    const char* setting;
    const char* label;   // what the key does in the game, not which pad button it stands for
    const char* scope;   // pmenu::Setting::key_scope
    const char* help;
};

// In the page's order. Without the keys the game never reads (the right stick, the two stick buttons, the guide
// button): those stay lines of daytona.ini, and the menu neither shows nor writes them.
std::span<const KeyRow> KeyRows();

// The window's key code, 0 when it has none for this key.
uint16_t VkOf(ImGuiKey key);

// The name the keybind_* settings use ("Left", "Control"), empty when they have none.
std::string KeyName(ImGuiKey key);

}  // namespace dt_menu
