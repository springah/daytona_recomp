// Daytona USA -- the settings of the new in-game menu (dt_menu.h): what each one is, where daytona.ini keeps it, what
// it is now and how a change reaches the game.
//
// The settings live where they always did: SDK settings (cvars) and the few of the port's own below. The menu starts from
// those, so what the command line or a test switch made of a setting is what it shows, and daytona.ini is only written to
// for a value the player changed in the menu (ports_menu_rexglue/cvar_settings.h).

#pragma once

#include <ports_menu_rexglue/cvar_settings.h>
#include <ports_menu_rexglue/wheel_pages.h>

#include <functional>
#include <string>
#include <vector>

// The settings of the native renderer that are not SDK cvars: what daytona.ini said at start, and what has been picked
// since (g_ini_picked in main.cpp). The overlay's fonts and the frame-rate mode read the picked ones.
struct NativeIniSettings {
    std::string aspect = "16:9";
    int scale = 1;                      // [Graphics] internal_resolution_scale; 0 = the window's size
    std::string antialiasing = "off";   // [Graphics] antialiasing: "off", "2", "4", "8"
    std::string rate = "60";            // [Display] refresh_rate: "60", "display" or a number (dt_fps_blend.h)
    std::string hud = "centre";         // [Graphics] hud_position: "centre" or "edges" (dt_aspect.h)
    // [Display] settings_text_size: "tiny", "small", "normal" or "large" (see "The overlay's font" in main.cpp).
    // Takes effect at once, like the HUD position.
    std::string text_size = "normal";
    std::string anisotropic = "app";    // [Graphics] anisotropic_filtering: "app", "off", "1" (none), "2" .. "16"; at start
    bool gamma_ramp = false;            // [Graphics] gamma_ramp; at once
    // [Updates] check_at_start, not the renderer's but kept the same way. No setting of the menu's: its Updates page has the
    // switch (dt_menu.cpp). Counts at the next start.
    bool check_at_start = true;
};

namespace dt_menu {

struct SettingsHost {
    pmenu::rexglue::SettingsFile file;     // daytona.ini
    NativeIniSettings* picked = nullptr;   // what is in force; the menu's changes go here
    NativeIniSettings fresh;               // as a new daytona.ini has them ("Reset all settings")
    bool steam_deck = false;
    int monitors = 0;                      // how many there are; 0 = not known
    // What the two window settings do with a new value ("true", "1600x900"). MakeGameMenu fills them in; an empty second
    // one = the size waits for the next start.
    std::function<void(const std::string&)> set_fullscreen, set_window_size;
    pmenu::rexglue::WheelHost wheel;       // MakeGameMenu as well (dt_menu_wheel.h)
};

// Every setting of the menu.
std::vector<pmenu::rexglue::HostSetting> Settings(const SettingsHost& host);

}  // namespace dt_menu
