// Daytona USA -- the steering wheel pages of the in-game menu (dt_menu_wheel.h).
//
// A value column holds about forty letters, so it has the short of a thing ("Axis 1 on Fake Pedals") and the help under
// the rows has the whole of it, with the device's vendor:product id. A help stays within two lines (about 120 letters at
// the largest text size), whatever the device is called: the page's rows have the room that the longest help leaves.

#include "dt_menu_wheel.h"

#include <rex/cvar.h>
#include <rex/input/input_system.h>
#include <rex/input/wheel.h>
#include <rex/logging.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dt_menu {

namespace {

using pmenu::Capture;
using pmenu::Row;
using pmenu::Tone;
using rex::input::WheelAxisInfo;
using rex::input::WheelCaptureKind;
using rex::input::WheelCaptureResult;
using rex::input::WheelCaptureStatus;
using rex::input::WheelFFTestInfo;
using rex::input::WheelFFTestKind;
using rex::input::WheelSetupInfo;

constexpr uint32_t kUser = rex::input::kWheelUserIndex;
constexpr const char* kButtonsSetting = "wheel_buttons";

struct AxisRow {
    const char* setting;
    const char* label;
    const char* now_label;
    WheelCaptureKind kind;
    const char* prompt;   // in the row while it waits
    const char* how;      // under the rows, after "Choose it, then "
};
constexpr AxisRow kSteering = {"wheel_steering_axis", "Steering", "Steering now", WheelCaptureKind::kSteering,
                               "Turn the wheel right", "turn the wheel to the right, a quarter turn or more."};
constexpr AxisRow kAccelerator = {"wheel_accelerator_axis", "Accelerator", "Accelerator now", WheelCaptureKind::kPedal,
                                  "Press it down, let go", "press it all the way down once and let go."};
constexpr AxisRow kBrake = {"wheel_brake_axis", "Brake", "Brake now", WheelCaptureKind::kPedal,
                            "Press it down, let go", "press it all the way down once and let go."};

// The names of the `buttons` setting, in the order a player looks for them.
constexpr std::pair<const char*, const char*> kButtonRows[] = {
    {"a", "A"},
    {"b", "B"},
    {"x", "X"},
    {"y", "Y"},
    {"start", "Start"},
    {"back", "Back"},
    {"shift_up", "Shift up"},
    {"shift_down", "Shift down"},
    {"gear1", "Gear 1"},
    {"gear2", "Gear 2"},
    {"gear3", "Gear 3"},
    {"gear4", "Gear 4"},
    {"gear5", "Gear 5"},
    {"gear6", "Gear 6"},
    {"lb", "LB"},
    {"rb", "RB"},
    {"ls", "Left stick press"},
    {"rs", "Right stick press"},
    {"up", "D-pad up"},
    {"down", "D-pad down"},
    {"left", "D-pad left"},
    {"right", "D-pad right"},
};
static_assert(std::size(kButtonRows) == rex::input::kWheelButtonNames.size());

std::string Lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string Capitalised(std::string s) {
    if (!s.empty()) s[0] = char(std::toupper(static_cast<unsigned char>(s[0])));
    return s;
}

std::string DeviceText(uint16_t vendor, uint16_t product, const std::string& name) {
    char id[16];
    std::snprintf(id, sizeof(id), "%04X:%04X", vendor, product);
    return name.empty() ? std::string(id) : name + " (" + id + ")";
}

// For a sentence that has more to say than the name.
std::string Shortened(const std::string& name, size_t letters) {
    if (name.size() <= letters) return name;
    size_t end = letters;
    while (end > 0 && (static_cast<unsigned char>(name[end]) & 0xC0) == 0x80) --end;   // not inside a letter
    return name.substr(0, end) + "...";
}

// ── The `buttons` setting: name:button pairs ─────────────────────────────────

using Buttons = std::vector<std::pair<std::string, std::string>>;   // "a", "5" or "1DD2:100C/3"

Buttons ParseButtons(std::string_view text) {
    Buttons pairs;
    while (!text.empty()) {
        const size_t end = text.find_first_of(" ,;\t");
        const std::string_view pair = text.substr(0, end);
        text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
        const size_t sep = pair.find_first_of(":=");
        if (pair.empty() || sep == std::string_view::npos) continue;
        pairs.emplace_back(Lower(std::string(pair.substr(0, sep))), std::string(pair.substr(sep + 1)));
    }
    return pairs;
}

std::string ButtonOf(const Buttons& pairs, std::string_view name) {
    std::string value;
    for (const auto& [n, v] : pairs) {
        if (n == name) value = v;
    }
    return value;
}

// `name` on `value` (empty = on none): what that name had goes, and so does any other name on that button.
std::string WithButton(Buttons pairs, const std::string& name, const std::string& value) {
    std::erase_if(pairs, [&](const auto& p) {
        return p.first == name || (!value.empty() && Lower(p.second) == Lower(value));
    });
    if (!value.empty()) pairs.emplace_back(name, value);
    std::string text;
    for (const auto& [n, v] : pairs) text += (text.empty() ? "" : " ") + n + ":" + v;
    return text;
}

const char* ButtonLabel(std::string_view name) {
    for (const auto& [n, label] : kButtonRows) {
        if (name == n) return label;
    }
    return "?";
}

std::string ButtonText(const std::string& value) {
    const size_t slash = value.find('/');
    return slash == std::string::npos ? "Button " + value
                                      : "Button " + value.substr(slash + 1) + " on " + value.substr(0, slash);
}

// ── What the pages share ─────────────────────────────────────────────────────

struct Wheel {
    pmenu::Menu& menu;
    InputSource input;
    std::string waiting;        // the setting or button name a capture runs for; empty = none
    bool could_not_start = false;
    float seconds_left = 0.0f;

    rex::input::InputSystem* Input() const { return input ? input() : nullptr; }

    std::optional<WheelSetupInfo> Info() const {
        WheelSetupInfo info;
        rex::input::InputSystem* const in = Input();
        if (in == nullptr || !in->GetWheelSetupInfo(kUser, &info)) return std::nullopt;
        return info;
    }

    bool DryRun() const {
        WheelFFTestInfo ff;
        rex::input::InputSystem* const in = Input();
        return in != nullptr && in->GetWheelFFTestInfo(kUser, &ff) && ff.dry_run;
    }

    // With no wheel open: why, for a row and for a sentence.
    std::string NoWheelShort() const {
        return !rex::cvar::Query<bool>("wheel") ? "Switched off" : DryRun() ? "Test run, no device" : "None found";
    }
    std::string NoWheel() const {
        return !rex::cvar::Query<bool>("wheel") ? "The steering wheel is switched off."
               : DryRun()                       ? "A test run: there is no device behind this wheel."
                                                : "No steering wheel found.";
    }
    std::string NoWheelHelp() const {
        if (!rex::cvar::Query<bool>("wheel")) {
            return "The steering wheel is switched off: see \"Use a steering wheel\" on the Steering wheel page.";
        }
        if (DryRun()) return NoWheel();
        return "No steering wheel found. Plug it in, or name it in daytona.ini ([Wheel] device) if it is not "
               "recognised.";
    }

    bool Set(const char* setting, const std::string& value) {
        if (!menu.model().set(setting, value)) return false;
        menu.log(std::string("set ") + setting + " = " + value);
        return true;
    }
};
using WheelPtr = std::shared_ptr<Wheel>;

// A row's wait, from the SDK's watching. `done` puts the answer in its setting. (The menu ends a wait itself when B or
// Esc is pressed, another row is clicked, or the menu closes. The wheel's buttons are player 1's pad buttons too, so for
// a button B is an answer: only Esc, or the eight seconds, end the wait then.)
Capture WaitFor(const WheelPtr& w, const std::string& what, WheelCaptureKind kind, const char* prompt,
                std::function<void(const WheelCaptureResult&)> done) {
    Capture c;
    c.b_is_answer = kind == WheelCaptureKind::kButton;
    c.prompt = prompt;
    if (w->waiting == what && w->seconds_left > 0.0f) {
        c.prompt += "   " + std::to_string(int(std::ceil(w->seconds_left))) + " s";
    }
    c.begin = [w, what, kind] {
        rex::input::InputSystem* const input = w->Input();
        w->could_not_start = input == nullptr || !input->WheelCaptureStart(kUser, kind);
        if (w->could_not_start) {
            w->menu.status(w->NoWheel(), true);
            return;
        }
        w->waiting = what;
        w->seconds_left = rex::input::kWheelCaptureSeconds;
    };
    c.poll = [w, done = std::move(done)] {
        if (w->could_not_start) return Capture::Poll::GaveUp;
        WheelCaptureResult result;
        if (rex::input::InputSystem* const input = w->Input()) input->WheelCapturePoll(kUser, &result);
        if (result.status == WheelCaptureStatus::kWaiting) {
            w->seconds_left = result.seconds_left;
            return Capture::Poll::Waiting;
        }
        w->waiting.clear();
        switch (result.status) {
            case WheelCaptureStatus::kDone:
                done(result);
                return Capture::Poll::Done;
            case WheelCaptureStatus::kNotReleased:
                w->menu.status("The pedal did not come back. Press it down once and let go.", true);
                break;
            case WheelCaptureStatus::kOwnDpad:
                w->menu.status("That is the wheel's own D-pad: nothing to assign.", false);
                break;
            case WheelCaptureStatus::kTimedOut:
                w->menu.status("Nothing came in 8 seconds. Left as it was.", true);
                break;
            default:
                w->menu.status("The wheel went away. Left as it was.", true);
                break;
        }
        return Capture::Poll::GaveUp;
    };
    c.cancel = [w] {
        if (w->could_not_start) return;
        if (rex::input::InputSystem* const input = w->Input()) input->WheelCaptureCancel(kUser);
        w->waiting.clear();
    };
    return c;
}

// ── Wheel buttons ────────────────────────────────────────────────────────────

void Assign(const WheelPtr& w, const std::string& name, const WheelCaptureResult& result) {
    const std::optional<WheelSetupInfo> info = w->Info();
    const Buttons pairs = ParseButtons(info ? info->buttons_map : w->menu.model().get(kButtonsSetting));
    std::string taken;
    for (const auto& [n, value] : pairs) {
        if (n != name && Lower(value) == Lower(result.setting)) {
            taken += std::string(taken.empty() ? "" : ", ") + ButtonLabel(n);
        }
    }
    // The button it has already: the setting stays as it was written.
    if (!taken.empty() || Lower(ButtonOf(pairs, name)) != Lower(result.setting)) {
        w->Set(kButtonsSetting, WithButton(pairs, name, result.setting));
    }
    std::string said = std::string(ButtonLabel(name)) + ": button " + std::to_string(result.index);
    if (!result.on_wheel) said += " on " + DeviceText(result.vendor, result.product, result.device_name);
    if (!taken.empty()) said += ", taken from " + taken;
    w->menu.status(said + ".", false);
}

void ClearButton(const WheelPtr& w, const Buttons& pairs, const std::string& name) {
    const std::string left = WithButton(pairs, name, "");
    // An empty setting is auto, in the file and to the SDK.
    w->Set(kButtonsSetting, left.empty() ? "auto" : left);
    w->menu.status(left.empty() ? "No button was left, so all are on auto again."
                                : std::string(ButtonLabel(name)) + " has no button.",
                   false);
}

std::vector<Row> ButtonRows(const WheelPtr& w) {
    const std::optional<WheelSetupInfo> info = w->Info();
    const std::string& setting = w->menu.model().get(kButtonsSetting);
    const bool automatic = info ? info->buttons_auto : setting == "auto";
    const Buttons pairs = ParseButtons(info ? info->buttons_map : setting);

    std::vector<Row> rows;
    const std::string held_now = !info ? w->NoWheelShort() : info->raw_held.empty() ? "None" : info->raw_held;
    rows.push_back(Row::text(info ? "Buttons held now" : "Wheel", [held_now] { return held_now; }));
    for (const auto& [name, label] : kButtonRows) {
        const std::string value = ButtonOf(pairs, name);
        std::string shown = value.empty() ? (automatic && !info ? "Auto" : "Not set") : ButtonText(value);
        if (automatic && !value.empty()) shown = "Auto (button " + value + ")";
        const auto slot = std::find(rex::input::kWheelButtonNames.begin(), rex::input::kWheelButtonNames.end(), name);
        const size_t bit = size_t(slot - rex::input::kWheelButtonNames.begin());
        if (info && bit < rex::input::kWheelButtonNames.size() && (info->names_held >> bit & 1u) != 0) {
            shown += "   held";
        }
        Capture capture = WaitFor(w, name, WheelCaptureKind::kButton, "Press the button",
                                  [w, name = std::string(name)](const WheelCaptureResult& r) { Assign(w, name, r); });
        if (!value.empty()) {
            capture.clear = [w, pairs, name = std::string(name)] { ClearButton(w, pairs, name); };
            capture.clear_word = "no button";
        }
        rows.push_back(Row::capturing(label, [shown] { return shown; }, std::move(capture)));
        const std::string_view id = name;
        std::string help = "Choose it, then press the button on the wheel.";
        if (w->waiting == name) {
            help = "Press the button on the wheel. Esc cancels; after 8 seconds it stops by itself.";
        } else if (!info) {
            help = w->NoWheelHelp();
        } else if (id.starts_with("gear")) {
            help += " For a shifter with a place for each gear.";
        } else if (id == "up" || id == "down" || id == "left" || id == "right") {
            help += " The wheel's own D-pad works without this.";
        }
        rows.back().help = std::move(help);
    }
    rows.push_back(Row::action("All buttons", "All to auto", [w] {
        w->menu.status(w->Set(kButtonsSetting, "auto") ? "All buttons are on auto." : "All buttons are on auto already.",
                       false);
    }));
    rows.back().help = "Auto is the usual layout of this make of wheel.";
    return rows;
}

// ── Pedals and buttons ───────────────────────────────────────────────────────

std::string AxisText(const WheelAxisInfo& a, bool whole) {
    if (a.mapped) return "Auto (the wheel's own layout)";
    std::string text = "axis " + std::to_string(a.index);
    if (!a.device_connected && !whole) return "Not connected (" + DeviceText(a.vendor, a.product, "") + ", " + text + ")";
    if (a.direction < 0) text += ", reversed";
    if (a.half) text += ", from the centre";
    if (!a.on_wheel) {
        text += " on " + (whole || a.device_name.empty()
                              ? DeviceText(a.vendor, a.product, Shortened(a.device_name, 24)) : a.device_name);
        if (!a.device_connected) text += ", not connected";
    }
    return a.automatic ? "Auto (" + text + ")" : Capitalised(text);
}

// A pedal on auto that does not rest at an end of its axis: most often two pedals sharing one axis.
bool RestsMidWay(const WheelAxisInfo& a) { return a.automatic && a.centre_guess; }

// "62 %" with a bar of strokes that grows with it: the menu has no bar of its own.
std::string Percent(float fraction, const char* after = "") {
    const int percent = int(std::lround(std::clamp(fraction, 0.0f, 1.0f) * 100.0f));
    return std::to_string(percent) + " %" + after + "   " + std::string(size_t(percent * 3 / 10), '|');
}
std::string SteeringText(float steering) {
    if (std::lround(steering * 100.0f) == 0) return "Straight";
    return Percent(std::abs(steering), steering < 0.0f ? " left" : " right");
}

Row AxisCapture(const WheelPtr& w, const AxisRow& axis, const WheelAxisInfo* a) {
    const std::string& setting = w->menu.model().get(axis.setting);
    const std::string shown = a != nullptr ? AxisText(*a, false) : setting == "auto" ? "Auto" : setting;
    Capture capture = WaitFor(w, axis.setting, axis.kind, axis.prompt, [w, axis](const WheelCaptureResult& r) {
        w->Set(axis.setting, r.setting);
        std::string said = std::string(axis.label) + ": axis " + std::to_string(r.index);
        if (r.direction < 0) said += ", reversed";
        if (r.half) said += ", from the centre";
        if (!r.on_wheel) said += " on " + DeviceText(r.vendor, r.product, r.device_name);
        w->menu.status(said + ".", false);
    });
    if (setting != "auto") {
        capture.clear = [w, axis] {
            w->Set(axis.setting, "auto");
            w->menu.status(std::string(axis.label) + " is on auto.", false);
        };
        capture.clear_word = "auto";
    }
    Row row = Row::capturing(axis.label, [shown] { return shown; }, std::move(capture));
    if (w->waiting == axis.setting) {
        row.help = Capitalised(axis.how) + " B or Esc cancels.";
    } else if (a == nullptr) {
        row.help = w->NoWheelHelp();
    } else {
        row.help = std::string("Choose it, then ") + axis.how;
        if (!a->on_wheel) row.help += " Now: " + AxisText(*a, true) + ".";
    }
    return row;
}

// A text that may not fit in the value column: the row can take the cursor then, and its help has the whole of it.
Row LongText(const char* label, const std::string& text, std::string whole, Tone tone) {
    constexpr size_t kFits = 34;
    Row row = Row::text(label, [text] { return text; }, tone);
    if (text.size() > kFits || (text != whole && !whole.empty())) {
        row.takes_cursor = true;
        row.help = whole.empty() ? text : std::move(whole);
    }
    return row;
}

std::vector<Row> PedalRows(const WheelPtr& w) {
    const std::optional<WheelSetupInfo> info = w->Info();
    std::vector<Row> rows;
    rows.push_back(LongText("Wheel", info ? info->name : w->NoWheelShort(), "", Tone::Normal));
    if (info && !info->other_devices.empty()) {
        std::string all;
        for (const std::string& other : info->other_devices) all += (all.empty() ? "" : ", ") + other;
        const size_t count = info->other_devices.size();
        rows.push_back(LongText("Also watched", count == 1 ? all : "And " + std::to_string(count) + " other devices", all,
                                Tone::Dim));
    }
    const bool mid_way = info && (RestsMidWay(info->accelerator_axis) || RestsMidWay(info->brake_axis));
    if (mid_way) {
        rows.push_back(Row::text("Check the pedals", [] { return std::string("One may read half pressed"); }, Tone::Marker));
    }

    const auto add = [&](const AxisRow& axis, const WheelAxisInfo* a, const std::string& now) {
        rows.push_back(AxisCapture(w, axis, a));
        if (mid_way && w->waiting.empty()) {
            rows.back().help = "A pedal rests mid-way. Set \"Combined\" pedals to \"Separate\" in the wheel's software, or "
                               "assign each pedal here.";
        }
        rows.push_back(Row::text(axis.now_label, [now] { return now; }, info ? Tone::Normal : Tone::Dim));
    };
    add(kSteering, info ? &info->steering_axis : nullptr, info ? SteeringText(info->steering) : "-");
    add(kAccelerator, info ? &info->accelerator_axis : nullptr, info ? Percent(info->accelerator) : "-");
    add(kBrake, info ? &info->brake_axis : nullptr, info ? Percent(info->brake) : "-");

    rows.push_back(Row::open_page("Wheel buttons", [w] {
        return std::make_unique<pmenu::RowsPage>("Wheel buttons", [w] { return ButtonRows(w); });
    }));
    if (!info) {
        rows.back().help = w->NoWheelHelp();
    } else {
        rows.back().help = "In use: " + DeviceText(info->vendor, info->product, Shortened(info->name, 70)) + ".";
    }
    return rows;
}

// ── Test the forces ──────────────────────────────────────────────────────────

// One visit to the page.
struct TestVisit {
    // The page was left, whichever way (B, another entry, the menu closed): a force that still plays ends with it.
    void Left() const {
        rex::input::InputSystem* const input = w->Input();
        WheelFFTestInfo ff;
        if (!pressed || input == nullptr || !input->GetWheelFFTestInfo(kUser, &ff) || !ff.playing) return;
        REXLOG_WARN("menu: the force test page was left: the test is stopped");
        input->WheelFFTest(kUser, WheelFFTestKind::kStop);
    }

    void Press(WheelFFTestKind kind) {
        pressed = kind;
        rex::input::InputSystem* const input = w->Input();
        WheelFFTestInfo ff;
        if (input == nullptr || !input->GetWheelFFTestInfo(kUser, &ff)) {
            REXLOG_WARN("menu: force test: nothing sent: {}", w->NoWheel());
            w->menu.status(w->NoWheel() + " Nothing to test.", true);
            return;
        }
        input->WheelFFTest(kUser, kind);
    }

    WheelPtr w;
    std::optional<WheelFFTestKind> pressed;   // the last one on this visit
};

// Of the effect types the wheel names, those the game or a test uses.
std::string UsedEffects(const std::string& all) {
    std::string used;
    for (const char* type : {"constant force", "spring", "damper", "inertia", "friction", "gain"}) {
        if (all.find(type) != std::string::npos) used += (used.empty() ? "" : ", ") + std::string(type);
    }
    return used.empty() ? all : used;
}

// "Push left: sent, the wheel accepted it." without the name the row above has already.
std::string WithoutName(const std::string& said) {
    const size_t colon = said.find(": ");
    return Capitalised(colon == std::string::npos ? said : said.substr(colon + 2));
}

std::vector<Row> TestRows(const std::shared_ptr<TestVisit>& visit) {
    const WheelPtr& w = visit->w;
    WheelFFTestInfo ff;
    rex::input::InputSystem* const input = w->Input();
    const bool wheel = input != nullptr && input->GetWheelFFTestInfo(kUser, &ff);

    const std::string strength = " At Strength, now " + std::to_string(ff.strength_percent) + " %";
    const std::string push = strength + (ff.flip_push ? ". Reverse collision push is on: it goes the other way." : ".");
    struct Test {
        WheelFFTestKind kind;
        const char* label;
        const char* button;
        std::string help;
    };
    const Test tests[] = {
        {WheelFFTestKind::kSpring, "Centring spring", "Play for 3 seconds",
         "The wheel pulls back to the middle and resists being turned." + strength +
             ", with Centring spring and Centre dead zone as set."},
        {WheelFFTestKind::kPushLeft, "Push left", "Play for 1 second", "The wheel turns to the left." + push},
        {WheelFFTestKind::kPushRight, "Push right", "Play for 1 second", "The wheel turns to the right." + push},
        {WheelFFTestKind::kStop, "Stop", "Stop",
         "Ends a test now." + (wheel && ff.available ? " This wheel offers: " + UsedEffects(ff.effects) + "." : "")},
    };
    std::vector<Row> rows;
    std::string playing;
    for (const Test& test : tests) {
        rows.push_back(Row::action(test.label, test.button, [visit, kind = test.kind] { visit->Press(kind); }));
        Row& row = rows.back();
        if (!wheel) {
            row.help = w->NoWheelHelp();
        } else if (!ff.available) {
            row.help = ff.why_not + " There is nothing to test.";
        } else if (visit->pressed == test.kind && !ff.playing) {
            row.help = ff.last;   // the wheel's whole answer; long when it refused
        } else {
            row.help = test.help;
        }
        if (ff.playing && ff.playing_kind == test.kind) playing = test.label;
    }

    std::string result = "Nothing sent yet";
    Tone tone = Tone::Dim;
    if (!wheel) {
        result = "No wheel, nothing to test";
    } else if (!ff.available) {
        result = "No force feedback on this wheel";
    } else if (ff.playing) {
        result = playing + ", " + std::to_string(int(std::ceil(ff.seconds_left))) + " s left";
        tone = Tone::Marker;
    } else if (visit->pressed) {
        result = WithoutName(ff.last);
        tone = Tone::Normal;
    } else if (!ff.enabled) {
        result = "Force feedback is off: nothing is sent";
        tone = Tone::Marker;
    }
    rows.push_back(Row::text("Result", [result] { return result; }, tone));
    return rows;
}

std::unique_ptr<pmenu::Page> TestPage(const WheelPtr& w) {
    const auto visit = std::make_shared<TestVisit>(TestVisit{w, std::nullopt});
    auto page = std::make_unique<pmenu::RowsPage>("Test the forces", [visit] { return TestRows(visit); });
    page->left = [visit] { visit->Left(); };
    return page;
}

// ── Steering wheel ───────────────────────────────────────────────────────────

std::vector<Row> WheelRows(const WheelPtr& w) {
    std::vector<Row> rows;
    for (const char* id : {"wheel_enabled", "wheel_rotation", "wheel_force_feedback", "wheel_strength", "wheel_centring",
                           "wheel_dead_zone", "wheel_light_steering", "wheel_flip_push"}) {
        rows.push_back(Row::setting(id));
    }
    const std::optional<WheelSetupInfo> info = w->Info();
    rows.push_back(Row::open_page("Pedals and buttons", [w] {
        return std::make_unique<pmenu::RowsPage>("Pedals and buttons", [w] { return PedalRows(w); });
    }));
    rows.back().help = info ? "Which pedal and which button is which, set by pressing them. In use: " +
                                  Shortened(info->name, 40) + "."
                            : w->NoWheelHelp();
    rows.push_back(Row::open_page("Test the forces", [w] { return TestPage(w); }));
    rows.back().help = "Plays one known force at a time, to feel what the wheel does.";
    return rows;
}

}  // namespace

std::unique_ptr<pmenu::Page> MakeWheelPage(pmenu::Menu& menu, InputSource input) {
    const auto w = std::make_shared<Wheel>(menu, std::move(input));
    return std::make_unique<pmenu::RowsPage>("Steering wheel", [w] { return WheelRows(w); });
}

bool WheelWorks(const InputSource& input) {
    WheelFFTestInfo ff;
    rex::input::InputSystem* const in = input ? input() : nullptr;
    return in != nullptr && in->GetWheelFFTestInfo(kUser, &ff);
}

bool WheelForcesWork(const InputSource& input) {
    WheelFFTestInfo ff;
    rex::input::InputSystem* const in = input ? input() : nullptr;
    // Of the SDK's reasons only this one goes away with a new start ("Force feedback was switched off when the wheel was
    // found ..."); a wheel that has no forces to offer will not have them then either.
    return in == nullptr || !in->GetWheelFFTestInfo(kUser, &ff) || ff.available ||
           ff.why_not.find("was switched off") == std::string::npos;
}

}  // namespace dt_menu
