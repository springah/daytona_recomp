// Daytona USA -- DT_AUTOPILOT=1: an unattended run that reaches a race and drives.
//
// A TEST SWITCH. Scripted key presses need the game window in front, which an
// unattended run on a desktop somebody is using cannot count on. This injects
// the presses where the game reads its pad instead (user 0's XInputGetState
// answer), on a clock that starts at the first poll:
//
//   38 s and 42 s   Start      (title screen)
//   46 s .. 78 s    A every 4 s (save notice, Main Menu, Arcade, course, car,
//                                transmission: the defaults all the way down)
//   from 82 s       right trigger held and a slow weave on the left stick
//                   (DT_AUTOPILOT_LINE: along a line of points, round after round)
//
// The times are the ones the keyboard recipe used (Return at 40 s, then Space
// every 4 s); they lean on the boot taking under 38 s. The game only parses a
// pad state whose packet number changed, so every injected change bumps it.

#include "dt_guest_mem.h"

#include <rex/logging.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dt_autopilot {

namespace {

// DT_AUTOPILOT_SCRIPT="38:Start 42:Start 46:A 50:A 54:Down 55:A 110:Drive" (with
// DT_AUTOPILOT=1): the presses come from this list instead of the fixed ones,
// each as seconds:Button, so a tour of other screens needs no rebuild. Drive
// starts the throttle and the weave from that time on; without it nothing drives.
struct Step {
    double at;
    uint16_t buttons;
};
struct Script {
    bool on = false;
    std::vector<Step> steps;
    double drive_at = -1.0;
};

constexpr struct {
    std::string_view name;
    uint16_t mask;
} kButtons[] = {
    {"Up", 0x0001},    {"Down", 0x0002}, {"Left", 0x0004}, {"Right", 0x0008},
    {"Start", 0x0010}, {"Back", 0x0020}, {"LB", 0x0100},   {"RB", 0x0200},
    {"A", 0x1000},     {"B", 0x2000},    {"X", 0x4000},    {"Y", 0x8000},
};

const char* ButtonName(uint16_t mask) {
    for (const auto& b : kButtons) {
        if (b.mask == mask) return b.name.data();   // literals: null-terminated
    }
    return "?";
}

Script ParseScript() {
    Script script;
    const char* v = std::getenv("DT_AUTOPILOT_SCRIPT");
    if (!v || !*v) return script;
    script.on = true;
    std::string_view text(v);
    while (!text.empty()) {
        const size_t space = text.find(' ');
        const std::string_view token = text.substr(0, space);
        text = space == std::string_view::npos ? std::string_view{} : text.substr(space + 1);
        const size_t colon = token.find(':');
        if (colon == std::string_view::npos) continue;
        const double at = std::atof(std::string(token.substr(0, colon)).c_str());
        const std::string_view what = token.substr(colon + 1);
        if (what == "Drive") {
            script.drive_at = at;
            continue;
        }
        bool known = false;
        for (const auto& b : kButtons) {
            if (b.name == what) {
                script.steps.push_back({at, b.mask});
                known = true;
            }
        }
        if (!known) REXLOG_WARN("autopilot: DT_AUTOPILOT_SCRIPT has no button named {}", what);
    }
    REXLOG_WARN("autopilot: {} scripted presses from DT_AUTOPILOT_SCRIPT", script.steps.size());
    return script;
}

// The car this player drives, as the game keeps it for the other players (448 bytes, the arcade
// board's own memory, so little-endian; the others' follow): place at +92 (x) and +100 (z) in metres,
// metres a step at +116, direction at +142 (a turn is 65536; 0 looks along z, a quarter against x).
constexpr uint32_t kOwnCar = 0x82E20890u + 8192u;
const uint8_t* Car(const uint8_t* base, uint32_t which) {
    return base + kOwnCar + which * 448u + (base[0x82E28891u] & 1) * 0x4000u;
}
struct Place {
    float x, z, speed;
    int16_t direction;
};
Place PlaceOf(const uint8_t* car) {
    static_assert(std::endian::native == std::endian::little);
    Place p;
    std::memcpy(&p.x, car + 92, 4);
    std::memcpy(&p.z, car + 100, 4);
    std::memcpy(&p.speed, car + 116, 4);
    std::memcpy(&p.direction, car + 142, 2);
    return p;
}

// DT_AUTOPILOT_LOG=1: where the first two cars are, four times a second, while driving.
void LogCars(const uint8_t* base, double t) {
    static const bool on = std::getenv("DT_AUTOPILOT_LOG") != nullptr;
    static double next = 0.0;
    if (!on || t < next) return;
    next = t + 0.25;
    const Place own = PlaceOf(Car(base, 0)), other = PlaceOf(Car(base, 1));
    REXLOG_WARN("autopilot: at {:.2f} own {:.1f} {:.1f} speed {:.2f} direction {}, next {:.1f} {:.1f} speed {:.2f} "
                "direction {}",
                t, own.x, own.z, own.speed, own.direction, other.x, other.z, other.speed, other.direction);
}

// DT_AUTOPILOT_LINE=<file>: drive along these points ("x z" a line, once round the course) in place of
// the weave, well enough to come to the finish.
std::vector<std::pair<float, float>> ReadLine() {
    std::vector<std::pair<float, float>> line;
    const char* const name = std::getenv("DT_AUTOPILOT_LINE");
    std::FILE* const file = name != nullptr ? std::fopen(name, "r") : nullptr;
    if (name != nullptr && file == nullptr) REXLOG_WARN("autopilot: cannot read {}", name);
    float x, z;
    while (file != nullptr && std::fscanf(file, "%f %f", &x, &z) == 2) line.emplace_back(x, z);
    if (file != nullptr) std::fclose(file);
    return line;
}
const std::vector<std::pair<float, float>>& Line() {
    static const auto line = ReadLine();
    return line;
}
bool OnALine() { return Line().size() > 2; }

int16_t FollowLine(const uint8_t* base, uint8_t& throttle, uint8_t& brake) {
    const auto& line = Line();
    const Place car = PlaceOf(Car(base, 0));
    size_t nearest = 0;
    float best = 1.0e12f;
    for (size_t i = 0; i < line.size(); ++i) {
        const float dx = line[i].first - car.x, dz = line[i].second - car.z;
        if (dx * dx + dz * dz < best) best = dx * dx + dz * dz, nearest = i;
    }
    // The point three quarters of a second ahead, and at least 15 m.
    size_t ahead = nearest;
    for (float way = 0.0f, want = std::max(15.0f, car.speed * 45.0f); way < want;) {
        const size_t after = (ahead + 1) % line.size();
        way += std::max(0.1f, std::hypot(line[after].first - line[ahead].first, line[after].second - line[ahead].second));
        ahead = after;
    }
    constexpr float kTurn = 65536.0f / 6.2831853f;
    const float to = std::atan2(-(line[ahead].first - car.x), line[ahead].second - car.z) * kTurn;
    const int16_t off = static_cast<int16_t>(static_cast<int32_t>(to) - car.direction);
    // Which way a stick to the right turns the car: the other way on the
    // scale of `direction`, but Mirror Mode swaps it, so it is watched.
    static int16_t direction_before = car.direction;
    static float stick_before = 0.0f, agree = -1.0f;
    const float turned = static_cast<int16_t>(car.direction - direction_before);
    agree = std::clamp(agree * 0.999f + stick_before * turned * 1.0e-7f, -20.0f, 20.0f);
    direction_before = car.direction;
    const float stick = std::clamp((agree >= 0.0f ? 1.0f : -1.0f) * off * 8.0f, -32000.0f, 32000.0f);
    stick_before = stick;
    // Far off the way it should go: slower.
    if (std::abs(off) > 5000 && car.speed > 0.8f) throttle = 0;
    if (std::abs(off) > 9000 && car.speed > 0.8f) brake = 160;
    return static_cast<int16_t>(stick);
}

}  // namespace

bool Enabled() {
    static const bool on = [] {
        const char* v = std::getenv("DT_AUTOPILOT");
        return v && *v && *v != '0';
    }();
    return on;
}

// After the game's XInputGetState(user, state) returned. X_INPUT_STATE in guest
// memory, big-endian: packet number u32 @0, buttons u16 @4, left trigger u8 @6,
// right trigger u8 @7, left stick X s16 @8.
void AfterGetState(uint8_t* base, uint32_t user, uint32_t result, uint32_t state_ea) {
    if (!Enabled() || user != 0 || result != 0 || !dt_guest_mem::Readable(state_ea, 16)) {
        return;
    }
    using clock = std::chrono::steady_clock;
    static const clock::time_point t0 = clock::now();
    const double t = std::chrono::duration<double>(clock::now() - t0).count();

    constexpr uint16_t kStart = 0x0010;
    constexpr uint16_t kA = 0x1000;
    constexpr uint16_t kB = 0x2000;
    constexpr uint16_t kUp = 0x0001;
    constexpr uint16_t kDown = 0x0002;
    uint16_t press = 0;
    auto pulse = [&](double at) { return t >= at && t < at + 0.25; };
    // DT_AUTOPILOT=menus: a tour of the menu screens before the race, for looking at each of
    // them (a wide screen's side fill, say). Everything after it runs 26 s later than usual.
    //
    //   38, 42 s   Start; 46 s A (save notice, back to the title); 50 s A -> Main Menu
    //   54 s Down, 55 s A -> Extras; 60 s B
    //   62..65 s Down x4, 66 s A -> Help & Options; 71 s B
    //   73..77 s Up x5 -> back on Arcade; then A every 4 s from 80 s as usual
    static const bool menus_mode = [] {
        const char* v = std::getenv("DT_AUTOPILOT");
        return v && std::strcmp(v, "menus") == 0;
    }();
    const double late = menus_mode ? 26.0 : 0.0;
    if (pulse(38.0) || pulse(42.0)) {
        press = kStart;
    }
    if (pulse(46.0) || pulse(50.0)) {
        press = kA;
    }
    if (menus_mode) {
        if (pulse(54.0)) press = kDown;
        if (pulse(55.0) || pulse(66.0)) press = kA;
        if (pulse(60.0) || pulse(71.0)) press = kB;
        for (double at = 62.0; at <= 65.0; at += 1.0) {
            if (pulse(at)) press = kDown;
        }
        for (double at = 73.0; at <= 77.0; at += 1.0) {
            if (pulse(at)) press = kUp;
        }
    }
    for (double at = 54.0 + late; at <= 78.0 + late; at += 4.0) {
        if (pulse(at)) {
            press = kA;
        }
    }
    // DT_AUTOPILOT=stop: drive until 96 s, then hold the brake so the car comes to rest on the
    // track. A still view of trees and sky, for telling flicker from motion.
    static const bool stop_mode = [] {
        const char* v = std::getenv("DT_AUTOPILOT");
        return v && std::strcmp(v, "stop") == 0;
    }();
    static const Script script = ParseScript();
    if (script.on) {
        press = 0;
        for (const Step& s : script.steps) {
            if (pulse(s.at)) press = s.buttons;
        }
    }
    const bool braking = !script.on && stop_mode && t >= 96.0 + late;
    const bool driving = script.on ? (script.drive_at >= 0.0 && t >= script.drive_at)
                                   : (t >= 82.0 + late && !braking);

    static std::atomic<uint32_t> phase{0};
    static std::atomic<uint16_t> last_press{0};
    if (last_press.exchange(press) != press) {
        phase.fetch_add(1);
        if (press) {
            REXLOG_WARN("autopilot: {} at {:.1f} s", ButtonName(press), t);
        }
    }
    static std::atomic<bool> said_drive{false};
    if (driving && !said_drive.exchange(true)) {
        REXLOG_WARN("autopilot: driving from {:.1f} s (right trigger held, slow weave)", t);
    }
    if (braking) {
        base[state_ea + 6] = 255;   // left trigger: brake
        base[state_ea + 7] = 0;
        const uint16_t centre = 0;
        std::memcpy(base + state_ea + 8, &centre, 2);
        uint32_t packet;
        std::memcpy(&packet, base + state_ea, 4);
        packet = std::byteswap(std::byteswap(packet) + 0x02000000u);
        std::memcpy(base + state_ea, &packet, 4);
        return;
    }
    if (!press && !driving) {
        return;
    }

    uint16_t buttons;
    std::memcpy(&buttons, base + state_ea + 4, 2);
    buttons = std::byteswap(buttons) | press;
    buttons = std::byteswap(buttons);
    std::memcpy(base + state_ea + 4, &buttons, 2);

    uint32_t bump = phase.load();
    if (driving) {
        LogCars(base, t);
        base[state_ea + 7] = 255;
        const int16_t stick = OnALine() ? FollowLine(base, base[state_ea + 7], base[state_ea + 6])
                                        : static_cast<int16_t>(9000.0 * std::sin(t * 1.2));
        const uint16_t be_stick = std::byteswap(static_cast<uint16_t>(stick));
        std::memcpy(base + state_ea + 8, &be_stick, 2);
        bump += static_cast<uint32_t>(t * 60.0);  // the stick moves every frame
    }
    uint32_t packet;
    std::memcpy(&packet, base + state_ea, 4);
    packet = std::byteswap(packet) + 0x01000000u + bump;
    packet = std::byteswap(packet);
    std::memcpy(base + state_ea, &packet, 4);
}

}  // namespace dt_autopilot
