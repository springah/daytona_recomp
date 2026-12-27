// Daytona USA -- the settings menu's page "Local network play" ([Network] in daytona.ini, dt_lan.h).
#pragma once

#include <ports_menu/ports_menu.h>
#include <ports_menu_rexglue/cvar_settings.h>

#include <string>
#include <vector>

namespace dt_menu {

std::vector<pmenu::rexglue::HostSetting> LanSettings();

// The rows of the menu's entry. `version`: this program's, which both players need.
std::vector<pmenu::Row> LanRows(pmenu::Menu& menu, const std::string& version);

// From inside OverlayMenu::Frame, open or not (MakeGameMenu): a player who was refused for his version
// is told to this one.
void FollowLan(pmenu::Menu& menu);

}  // namespace dt_menu
