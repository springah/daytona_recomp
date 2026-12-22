// Daytona USA -- the settings of the new in-game menu (dt_menu.h): what each one is, where daytona.ini keeps it, what
// it is now and how a change reaches the game.
//
// The settings live where they always did: SDK settings (cvars) and the few of the port's own below. The menu's model
// starts from those, so what the command line or a test switch made of a setting is what the menu shows, and
// daytona.ini is only written to for a value the player changed in the menu.

#pragma once

#include <ports_menu/ports_menu.h>

#include <filesystem>
#include <functional>
#include <memory>
#include <string>

// The settings of the native renderer that are not SDK cvars: what daytona.ini said at start, and what has been picked
// since (main.cpp has one of each). The overlay's fonts and the frame-rate mode read the picked ones.
struct NativeIniSettings {
    std::string aspect = "16:9";
    int scale = 1;                      // [Graphics] internal_resolution_scale; 0 = the window's size
    std::string rate = "60";            // [Display] refresh_rate: "60", "display" or a number (dt_fps_blend.h)
    std::string hud = "centre";         // [Graphics] hud_position: "centre" or "edges" (dt_aspect.h)
    // [Display] settings_text_size: "normal", "large" or "larger" (see "The overlay's font" in main.cpp).
    // Takes effect at once, like the HUD position.
    std::string text_size = "normal";
    // Read when the game starts; only the new menu shows them.
    std::string anisotropic = "app";    // [Graphics] anisotropic_filtering: "app", "off", "1" (none), "2" .. "16"
    bool gamma_ramp = false;            // [Graphics] gamma_ramp
};

namespace dt_menu {

struct SettingsHost {
    std::filesystem::path ini_path;
    // Puts this text in the file in one step; false with the reason in `why`, the old file untouched.
    std::function<bool(const std::filesystem::path&, const std::string& text, std::string* why)> replace_file;
    NativeIniSettings* picked = nullptr;   // what is in force; the menu's changes go here
    NativeIniSettings fresh;               // as a new daytona.ini has them ("Reset all settings")
    bool steam_deck = false;
    int monitors = 0;                      // how many there are; 0 = not known
    std::function<void(bool)> set_fullscreen;
};

// Every setting of the menu, into the model (before Model::load).
void AddSettings(pmenu::Model& model, const SettingsHost& host);

// "Use a steering wheel" and "Force feedback" carry the star, and the library applies nothing for such a setting. But
// switching them off works at once, and so does on again for a wheel that is still open: every frame of the open menu
// the SDK's settings get the rows' values.
void FollowWheelSwitches(const pmenu::Model& model);

// Where the model loads from (the settings in force) and saves to (daytona.ini, the changed keys only).
std::unique_ptr<pmenu::Store> MakeStore(const SettingsHost& host);

}  // namespace dt_menu
