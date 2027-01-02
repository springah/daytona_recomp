// Daytona USA -- the settings of the new in-game menu (dt_menu_settings.h).
//
// One table: a setting as the menu library describes it, plus where its present value comes from. The rows that the
// sibling ports have too are declared in the library (common_settings.h: words, choices, defaults, place in the file);
// here is only what they do in this game.

#include "dt_menu_settings.h"

#include "dt_aspect.h"
#include "dt_fps_blend.h"
#include "dt_menu_keys.h"
#include "dt_menu_lan.h"
#include "dt_plume.h"

#include <ports_menu_rexglue/common_settings.h>

#include <rex/cvar.h>

#include <cstdlib>
#include <iterator>
#include <utility>
#include <vector>

namespace dt_menu {

namespace {

namespace shared = pmenu::rexglue;

using pmenu::Setting;
using pmenu::When;

using pmenu::rexglue::Base;
using pmenu::rexglue::HostSetting;
using pmenu::rexglue::OfCvar;
using pmenu::rexglue::Pick;
using pmenu::rexglue::Slide;
using pmenu::rexglue::Toggle;
using Spec = HostSetting;

std::vector<Spec> DisplaySpecs(const SettingsHost& host) {
    NativeIniSettings* const picked = host.picked;
    std::vector<Spec> all;

    all.push_back(shared::FullscreenSetting(host.set_fullscreen));
    all.push_back(shared::WindowSizeSetting(host.steam_deck ? "1280x800" : "1920x1080", host.set_window_size));
    all.push_back(shared::MonitorSetting(host.monitors));
    all.push_back(shared::VsyncSetting({[] { return std::string(dt_plume::Vsync() ? "true" : "false"); },
                                        [](const std::string& v) { dt_plume::SetVsync(v == "true"); }}));   // the next picture
    all.push_back(shared::FrameRateSetting(
        {{"60", "60 (as on the console)"}, {"display", "Match the display"}}, host.fresh.rate,
        "Pictures drawn per second. The game's speed stays the same: a higher rate adds pictures in between.",
        {[picked] { return picked->rate; },
         [picked](const std::string& v) {
             picked->rate = v;
             dt_fps_blend::Set(v);
         }}));
    all.push_back(shared::InternalResolutionSetting(
        {[picked] { return picked->scale == 0 ? std::string("window") : std::to_string(picked->scale); },
         [picked](const std::string& v) {
             picked->scale = v == "window" ? 0 : std::atoi(v.c_str());
             // The emulated renderer's own setting for the same thing, where a build has it.
             if (picked->scale > 0 && rex::cvar::GetFlagInfo("resolution_scale") != nullptr) {
                 rex::cvar::SetFlagByName("resolution_scale", v);
             }
             dt_plume::SetInternalResolutionScale(uint32_t(picked->scale));
         }}));
    all.push_back(shared::AntialiasingSetting(
        {[picked] { return picked->antialiasing; },
         [picked](const std::string& v) {
             picked->antialiasing = v;
             dt_plume::SetAntialiasing(v == "off" ? 1u : uint32_t(std::atoi(v.c_str())));   // the next picture
         }}));
    {
        Setting s = Pick(Base("aspect_ratio", "Aspect ratio",
                              "The shape of the picture. A wider one shows more of the track, it does not stretch.",
                              "Graphics", "aspect_ratio"),
                         {{"16:9", ""}, {"auto", "Same as the window"}, {"16:10", ""}, {"21:9", ""}, {"32:9", ""}},
                         host.fresh.aspect);
        s.keep_unlisted = true;   // 3440:1440, 2.37 ...
        s.apply = [picked](const std::string& v) {
            picked->aspect = v;
            dt_aspect::SetLive(v);   // taken up at the game's next frame
        };
        all.push_back({std::move(s), [picked] { return picked->aspect; }, nullptr});
    }
    {
        Setting s = Pick(Base("hud_position", "HUD position",
                              "Where the race HUD sits on a picture wider than 16:9. At the edges lap and lap times go left, "
                              "position, traffic radar and course map right.",
                              "Graphics", "hud_position"),
                         {{"centre", "Centre"}, {"edges", "Edges of the screen"}}, host.fresh.hud);
        s.apply = [picked](const std::string& v) {
            picked->hud = v;
            dt_aspect::SetHudPosition(v);
        };
        all.push_back({std::move(s), [picked] { return picked->hud; }, nullptr});
    }
    return all;
}

std::vector<Spec> SoundSpecs() {
    std::vector<Spec> all;
    all.push_back(shared::MuteSetting());
    all.push_back(OfCvar(Toggle(Base("custom_music", "Your own music",
                                     "Plays the songs in the music folder in place of the game's.", "Audio",
                                     "custom_music"),
                                "true", When::NextStart),
                         "custom_music"));
    {
        // No row of its own: the page "Music" sets it (dt_menu_music.cpp). Its values are auto, game
        // and the names of the imported sets, so there is no list of them here.
        Setting s = Pick(Base("course_songs", "Course songs", "", "Audio", "course_songs"), {}, "auto", When::NextStart);
        s.keep_unlisted = true;
        all.push_back(OfCvar(std::move(s), "course_songs"));
    }
    return all;
}

std::vector<Spec> ControlsSpecs() {
    std::vector<Spec> all;
    all.push_back(OfCvar(Slide(Base("stick_dead_zone", "Stick dead zone",
                                    "The part around the stick's centre that does nothing. 9 % is the game's own.",
                                    "Controller", "stick_dead_zone"),
                               0, 30, 1, " %", "9"),
                         "stick_dead_zone"));
    all.push_back(OfCvar(Pick(Base("stick_response", "Stick response", "How much steering a small push gives.",
                                   "Controller", "stick_response"),
                              {{"gentle", "Gentle"}, {"game", "Game"}, {"quick", "Quick"}, {"direct", "Direct"}},
                              "game"),
                         "stick_response"));
    all.push_back(shared::StickSpeedSetting());
    all.push_back(shared::KeyRampSetting());
    return all;
}

std::vector<Spec> UpdatesSpecs(const SettingsHost& host) {
    std::vector<Spec> all;
    all.push_back({Toggle(Base("check_at_start", "Check at every start",
                               "Asks GitHub once at each start, for 3 seconds at most. Off: only when you press Check now.",
                               "Updates", "check_at_start"),
                          host.fresh.check_at_start ? "true" : "false", When::NextStart),
                   [picked = host.picked] { return std::string(picked->check_at_start ? "true" : "false"); }, nullptr});
    return all;
}

std::vector<Spec> DebugSpecs(const SettingsHost& host) {
    NativeIniSettings* const picked = host.picked;
    std::vector<Spec> all;
    all.push_back(shared::TextureFilteringSetting([picked] { return picked->anisotropic; }));
    {
        Setting s = Toggle(Base("console_colours", "Console colours",
                                "The darker middle tones the console sends to a TV. Off is brighter, as the game draws it.",
                                "Graphics", "gamma_ramp"),
                           host.fresh.gamma_ramp ? "true" : "false");
        s.apply = [picked](const std::string& v) {
            picked->gamma_ramp = v == "true";
            dt_plume::SetGammaRamp(picked->gamma_ramp);   // read at every picture
        };
        all.push_back({std::move(s), [picked] { return std::string(picked->gamma_ramp ? "true" : "false"); },
                       [](const std::string& v) { return std::string(v == "true" ? "on" : "off"); }});
    }
    all.push_back(shared::MenuTextSizeSetting({[picked] { return picked->text_size; },
                                               [picked](const std::string& v) { picked->text_size = v; }}));   // the next picture
    all.push_back(shared::KeyHintsSetting());
    all.push_back(shared::LogDetailSetting());
    all.push_back(shared::WheelLogSetting(host.wheel));
    all.push_back(shared::StickLogSetting());
    return all;
}

}  // namespace

std::vector<HostSetting> Settings(const SettingsHost& host) {
    std::vector<Spec> all;
    const auto add = [&all](std::vector<Spec> more) {
        all.insert(all.end(), std::make_move_iterator(more.begin()), std::make_move_iterator(more.end()));
    };
    add(DisplaySpecs(host));
    add(SoundSpecs());
    add(LanSettings());
    add(ControlsSpecs());
    // (The keys' defaults are the ones they have in this run: SetKeyboardDefaults in main.cpp.)
    add(pmenu::rexglue::KeySettings(KeyRows()));
    add(pmenu::rexglue::WheelSettings(host.wheel));
    add(UpdatesSpecs(host));
    add(DebugSpecs(host));
    return all;
}

}  // namespace dt_menu
