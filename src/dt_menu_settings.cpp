// Daytona USA -- the settings of the new in-game menu (dt_menu_settings.h).
//
// One table (Specs): a setting as the menu library describes it, plus where its present value comes from.

#include "dt_menu_settings.h"

#include "dt_aspect.h"
#include "dt_fps_blend.h"
#include "dt_ini_edit.h"
#include "dt_menu_keys.h"
#include "dt_plume.h"

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/logging.h>

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <utility>
#include <vector>

namespace dt_menu {

namespace {

using pmenu::Choice;
using pmenu::Kind;
using pmenu::Setting;
using pmenu::When;

struct Spec {
    Setting setting;
    std::function<std::string()> now;                               // the value in force, as the model keeps it
    std::function<std::string(const std::string&)> to_file;         // as daytona.ini spells it; null = the same
};

std::string Cvar(const char* name) { return rex::cvar::GetFlagByName(name); }

Setting Base(const char* id, const char* label, const char* help, const char* section, const char* key) {
    Setting s;
    s.id = id;
    s.label = label;
    s.help = help;
    s.section = section;
    s.key = key;
    return s;
}

// A setting that is an SDK cvar holding the same text as the file.
Spec OfCvar(Setting s, const char* cvar) {
    if (s.when == When::Now && !s.apply) {
        s.apply = [cvar](const std::string& v) { rex::cvar::SetFlagByName(cvar, v); };
    }
    return {std::move(s), [cvar] { return Cvar(cvar); }, nullptr};
}

Setting Toggle(Setting s, const char* fallback, When when = When::Now) {
    s.kind = Kind::Toggle;
    s.fallback = fallback;
    s.when = when;
    return s;
}

Setting Pick(Setting s, std::vector<Choice> choices, const std::string& fallback, When when = When::Now) {
    s.kind = Kind::Choice;
    s.choices = std::move(choices);
    s.fallback = fallback;
    s.when = when;
    return s;
}

Setting Slide(Setting s, int min, int max, int step, const char* unit, const char* fallback) {
    s.kind = Kind::Slider;
    s.min = min;
    s.max = max;
    s.step = step;
    s.unit = unit;
    s.fallback = fallback;
    return s;
}

std::vector<Spec> DisplaySpecs(const SettingsHost& host) {
    NativeIniSettings* const picked = host.picked;
    std::vector<Spec> all;

    {
        Setting s = Toggle(Base("fullscreen", "Fullscreen",
                                "Fullscreen or a window. There is a key for it too: see Keyboard keys under Controls.",
                                "Display", "fullscreen"),
                           "false");
        s.apply = [set = host.set_fullscreen](const std::string& v) {
            rex::cvar::SetFlagByName("fullscreen", v);
            if (set) set(v == "true");
        };
        all.push_back(OfCvar(std::move(s), "fullscreen"));
    }
    {
        Setting s = Pick(Base("window_size", "Window size", "The size of the window.", "Display", "resolution"),
                         {{"1280x720", ""}, {"1600x900", ""}, {"1920x1080", ""}, {"2560x1080", ""},
                          {"2560x1440", ""}, {"3440x1440", ""}, {"3840x2160", ""}},
                         host.steam_deck ? "1280x800" : "1920x1080", When::NextStart);
        s.keep_unlisted = true;   // any size typed into the file
        all.push_back({std::move(s), [] { return Cvar("window_width") + "x" + Cvar("window_height"); }, nullptr});
    }
    {
        std::vector<Choice> which{{"0", "Default"}};
        for (int i = 1; i <= std::max(host.monitors, 1); ++i) which.push_back({std::to_string(i), ""});
        Setting s = Pick(Base("monitor", "Monitor", "Which screen the game opens on.", "Display", "monitor"),
                         std::move(which), "0", When::NextStart);
        s.keep_unlisted = true;   // a monitor that is not plugged in now
        all.push_back(OfCvar(std::move(s), "monitor"));
    }
    all.push_back(OfCvar(Toggle(Base("vsync", "V-Sync", "No tearing. It does not slow the game down.", "Display",
                                     "vsync"),
                                "true", When::NextStart),
                         "vsync"));
    {
        Setting s = Pick(Base("frame_rate", "Frame rate",
                              "Pictures drawn per second. The game's speed stays the same: a higher rate adds pictures "
                              "in between.",
                              "Display", "refresh_rate"),
                         {{"60", "60 (as on the console)"}, {"display", "Match the display"}}, host.fresh.rate);
        s.keep_unlisted = true;   // 61 to 480, typed into the file
        s.unlisted_label = [](const std::string& v) { return v + " pictures a second"; };
        s.apply = [picked](const std::string& v) {
            picked->rate = v;
            dt_fps_blend::Set(v);
        };
        all.push_back({std::move(s), [picked] { return picked->rate; }, nullptr});
    }
    {
        Setting s = Pick(Base("internal_resolution", "Internal resolution",
                              "How sharply the game is drawn. Higher needs a faster graphics card.", "Graphics",
                              "internal_resolution_scale"),
                         {{"window", "Window size"}, {"1", "1x (720p)"}, {"2", "2x (1440p)"}, {"3", "3x (4K)"},
                          {"4", "4x"}, {"5", "5x"}, {"6", "6x"}},
                         host.fresh.scale == 0 ? std::string("window") : std::to_string(host.fresh.scale));
        s.keep_unlisted = true;   // 7 and 8
        s.unlisted_label = [](const std::string& v) { return v + "x"; };
        s.apply = [picked](const std::string& v) {
            picked->scale = v == "window" ? 0 : std::atoi(v.c_str());
            // The emulated renderer's own setting for the same thing, where a build has it.
            if (picked->scale > 0 && rex::cvar::GetFlagInfo("resolution_scale") != nullptr) {
                rex::cvar::SetFlagByName("resolution_scale", v);
            }
            dt_plume::SetInternalResolutionScale(uint32_t(picked->scale));
        };
        all.push_back({std::move(s),
                       [picked] { return picked->scale == 0 ? std::string("window") : std::to_string(picked->scale); },
                       nullptr});
    }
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
                              "Where the race HUD sits on a picture wider than 16:9.", "Graphics", "hud_position"),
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
    all.push_back(OfCvar(Toggle(Base("mute", "Mute", "No sound at all.", "", "audio_mute"), "false"), "audio_mute"));
    all.push_back(OfCvar(Toggle(Base("custom_music", "Your own music",
                                     "Plays the songs in the music folder in place of the game's.", "Audio",
                                     "custom_music"),
                                "true", When::NextStart),
                         "custom_music"));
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
    all.push_back(OfCvar(Pick(Base("stick_speed", "Stick speed", "How fast the steering follows the stick.",
                                   "Controller", "stick_speed"),
                              {{"slower", "Slower"}, {"game", "Game"}, {"faster", "Faster"}, {"fastest", "Fastest"}},
                              "game"),
                         "stick_speed"));
    all.push_back(OfCvar(Slide(Base("key_ramp", "Key steering ramp",
                                    "How long a held steering key takes to reach full lock.", "", "mnk_stick_ramp_ms"),
                               0, 1000, 10, " ms", "120"),
                         "mnk_stick_ramp_ms"));
    return all;
}

// The keys keep the SDK's own names and format ("Left, A"), so the value in force, the file's text and what the row
// shows are the same words. The default is the one the setting has in this run (SetKeyboardDefaults in main.cpp).
std::vector<Spec> KeySpecs() {
    std::vector<Spec> all;
    for (const KeyRow& row : KeyRows()) {
        const rex::cvar::FlagEntry* const flag = rex::cvar::GetFlagInfo(row.setting);
        if (flag == nullptr) continue;
        Setting s = Base(row.setting, row.label, row.help, "", row.setting);
        s.kind = Kind::KeyBind;
        s.fallback = flag->default_value;
        s.key_scope = row.scope;
        all.push_back(OfCvar(std::move(s), row.setting));
    }
    return all;
}

// The two that are marked for the next start, because that is what switching them on can need: see FollowWheelSwitches.
struct WheelSwitch {
    const char* setting;
    const char* cvar;
};
constexpr WheelSwitch kWheelSwitches[] = {
    {"wheel_enabled", "wheel"},
    {"wheel_force_feedback", "wheel_force_feedback"},
};

// The rows of the Steering wheel page, then the four that are set by turning or pressing (dt_menu_wheel.cpp). Those are
// text in the SDK's own format ("auto", "2-", "1DD2:100C/1+", "a:0 b:1"), kept as it was typed until it is changed.
std::vector<Spec> WheelSpecs() {
    std::vector<Spec> all;
    all.push_back(OfCvar(Toggle(Base("wheel_enabled", "Use a steering wheel",
                                     "Gives a wheel to player 1. Off works at once; on may need the next start, or the "
                                     "wheel plugged in again.",
                                     "Wheel", "enabled"),
                                "true", When::NextStart),
                         "wheel"));
    all.push_back(OfCvar(Slide(Base("wheel_rotation", "Wheel rotation",
                                    "Degrees the wheel turns from one end to the other. The same number as in the "
                                    "wheel's own software.",
                                    "Wheel", "rotation"),
                               90, 1440, 10, " degrees", "270"),
                         "wheel_rotation"));
    all.push_back(OfCvar(Toggle(Base("wheel_force_feedback", "Force feedback",
                                     "The game's forces on the wheel. Off works at once; on may need the next start.",
                                     "Wheel", "force_feedback"),
                                "true", When::NextStart),
                         "wheel_force_feedback"));
    all.push_back(OfCvar(Slide(Base("wheel_strength", "Strength",
                                    "Every force, in percent of what the game asks for.", "Wheel",
                                    "force_feedback_strength"),
                               0, 400, 10, " %", "100"),
                         "wheel_force_feedback_strength"));
    all.push_back(OfCvar(Slide(Base("wheel_centring", "Centring spring",
                                    "The pull back to the middle, on top of Strength. Collisions keep their push.",
                                    "Wheel", "force_feedback_centring"),
                               0, 200, 10, " %", "100"),
                         "wheel_force_feedback_centring"));
    all.push_back(OfCvar(Slide(Base("wheel_dead_zone", "Centre dead zone",
                                    "The part around the middle where the centring spring does not pull.", "Wheel",
                                    "force_feedback_dead_zone"),
                               0, 25, 1, " %", "0"),
                         "wheel_force_feedback_dead_zone"));
    all.push_back(OfCvar(Toggle(Base("wheel_light_steering", "Light steering",
                                     "The lighter steering the game asks for while driving. Off may calm a strong wheel "
                                     "that swings from side to side.",
                                     "Wheel", "force_feedback_light_steering"),
                                "true"),
                         "wheel_force_feedback_light_steering"));
    all.push_back(OfCvar(Toggle(Base("wheel_flip_push", "Reverse collision push",
                                     "For a wheel that pushes toward the wall instead of away from it.", "Wheel",
                                     "force_feedback_flip_push"),
                                "false"),
                         "wheel_force_feedback_flip_push"));
    for (const auto& [cvar, key] : {std::pair{"wheel_steering_axis", "steering_axis"},
                                    std::pair{"wheel_accelerator_axis", "accelerator_axis"},
                                    std::pair{"wheel_brake_axis", "brake_axis"},
                                    std::pair{"wheel_buttons", "buttons"}}) {
        Setting s = Pick(Base(cvar, key, "", "Wheel", key), {{"auto", "Auto"}}, "auto");
        s.keep_unlisted = true;
        all.push_back(OfCvar(std::move(s), cvar));
    }
    return all;
}

std::vector<Spec> DebugSpecs(const SettingsHost& host) {
    NativeIniSettings* const picked = host.picked;
    std::vector<Spec> all;
    {
        Setting s = Pick(Base("texture_filtering", "Texture filtering",
                              "How sharp the road stays in the distance. Game is what the game asks for.", "Graphics",
                              "anisotropic_filtering"),
                         {{"app", "Game"}, {"off", "Off"}, {"2", "2x"}, {"4", "4x"}, {"8", "8x"}, {"16", "16x"}},
                         host.fresh.anisotropic, When::NextStart);
        s.keep_unlisted = true;   // 1
        s.unlisted_label = [](const std::string& v) { return v + "x"; };
        all.push_back({std::move(s), [picked] { return picked->anisotropic; }, nullptr});
    }
    all.push_back({Toggle(Base("console_colours", "Console colours",
                               "The darker middle tones the console sends to a TV.", "Graphics", "gamma_ramp"),
                          host.fresh.gamma_ramp ? "true" : "false", When::NextStart),
                   [picked] { return std::string(picked->gamma_ramp ? "true" : "false"); },
                   [](const std::string& v) { return std::string(v == "true" ? "on" : "off"); }});
    {
        Setting s = Pick(Base("menu_text_size", "Menu text size", "The size of this menu's text.", "Display",
                              "settings_text_size"),
                         {{"normal", "Normal"}, {"large", "Large"}, {"larger", "Larger"}}, host.fresh.text_size);
        s.apply = [picked](const std::string& v) { picked->text_size = v; };   // read at every picture
        all.push_back({std::move(s), [picked] { return picked->text_size; }, nullptr});
    }
    all.push_back(OfCvar(Toggle(Base("key_hints", "Key hints at start",
                                     "Shows the useful keys for ten seconds when the game starts.", "Display",
                                     "startup_hint"),
                                "true", When::NextStart),
                         "show_startup_hints"));
    all.push_back(OfCvar(Pick(Base("log_level", "Log detail", "How much is written to the log.", "Diagnostics",
                                   "log_level"),
                              {{"off", "Off"}, {"critical", "Critical"}, {"error", "Errors"}, {"warn", "Warnings"},
                               {"info", "Info"}, {"debug", "Debug"}, {"trace", "Trace"}},
                              "warn"),
                         "log_level"));
    all.push_back(OfCvar(Toggle(Base("wheel_log", "Wheel log",
                                     "Logs the wheel's axes and buttons, and every force the game sends it.", "Wheel",
                                     "log"),
                                "false"),
                         "wheel_log"));
    all.push_back(OfCvar(Toggle(Base("stick_log", "Stick log",
                                     "Logs what the game makes of the stick, and what the stick settings did.",
                                     "Diagnostics", "stick_log"),
                                "false"),
                         "stick_log"));
    return all;
}

std::vector<Spec> Specs(const SettingsHost& host) {
    std::vector<Spec> all;
    const auto add = [&all](std::vector<Spec> more) {
        all.insert(all.end(), std::make_move_iterator(more.begin()), std::make_move_iterator(more.end()));
    };
    add(DisplaySpecs(host));
    add(SoundSpecs());
    add(ControlsSpecs());
    add(KeySpecs());
    add(WheelSpecs());
    add(DebugSpecs(host));
    return all;
}

class IniStore final : public pmenu::Store {
public:
    explicit IniStore(const SettingsHost& host)
        : specs_(Specs(host)), path_(host.ini_path), replace_file_(host.replace_file) {}

    // The value in force, not the file's text: the file was read when the game started, and the command line or the
    // environment may have had the last word since.
    bool read(const std::string& section, const std::string& key, std::string& value) override {
        const Spec* spec = Find(section, key);
        if (spec == nullptr) return false;
        value = spec->now();
        return true;
    }

    bool write(const std::vector<pmenu::Change>& changes, std::string* why) override {
        std::string text;
        {
            std::ifstream in(path_, std::ios::binary);
            std::error_code ec;
            if (in) {
                text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
            }
            // A file that is there and cannot be read must not be replaced by one that holds these keys alone.
            if (in.bad() || (!in.is_open() && std::filesystem::exists(path_, ec))) {
                REXLOG_ERROR("daytona.ini: settings NOT saved: {} cannot be read", rex::path_to_utf8(path_));
                if (why != nullptr) *why = "daytona.ini: the file cannot be read";
                return false;
            }
        }
        std::string said;
        for (const pmenu::Change& c : changes) {
            const Spec* spec = Find(c.section, c.key);
            const std::string value = spec != nullptr && spec->to_file ? spec->to_file(c.value) : c.value;
            dt_ini::Set(text, c.section, c.key, value);
            said += (said.empty() ? "" : ", ") + (c.section.empty() ? std::string() : "[" + c.section + "] ") + c.key +
                    " = " + value;
        }
        std::string reason;
        if (!replace_file_ || !replace_file_(path_, text, &reason)) {
            REXLOG_ERROR("daytona.ini: {} NOT saved to {}: {}", said, rex::path_to_utf8(path_), reason);
            if (why != nullptr) *why = "daytona.ini: " + reason;
            return false;
        }
        REXLOG_WARN("daytona.ini: {} saved to {}", said, rex::path_to_utf8(path_));
        return true;
    }

private:
    const Spec* Find(const std::string& section, const std::string& key) const {
        for (const Spec& s : specs_) {
            if (s.setting.section == section && s.setting.key == key) return &s;
        }
        return nullptr;
    }

    std::vector<Spec> specs_;
    std::filesystem::path path_;
    std::function<bool(const std::filesystem::path&, const std::string&, std::string*)> replace_file_;
};

}  // namespace

void AddSettings(pmenu::Model& model, const SettingsHost& host) {
    for (Spec& spec : Specs(host)) model.add(std::move(spec.setting));
}

void FollowWheelSwitches(const pmenu::Model& model) {
    for (const WheelSwitch& s : kWheelSwitches) {
        const std::string& value = model.get(s.setting);
        if (Cvar(s.cvar) != value) rex::cvar::SetFlagByName(s.cvar, value);
    }
}

std::unique_ptr<pmenu::Store> MakeStore(const SettingsHost& host) { return std::make_unique<IniStore>(host); }

}  // namespace dt_menu
