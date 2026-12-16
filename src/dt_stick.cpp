// Daytona USA -- the pad's left stick as steering: dead zone, response, speed.
//
// What the game does with the stick by itself (read from the recompiled code and
// measured with DT_STICK_LOG, 2026-12-17):
//
//   * The pad update (sub_821B3588) stores the raw stick as an int in the pad
//     record at +36 (record = 88 bytes, four of them in the input manager). The
//     menus' digital directions are taken from that raw value.
//   * The steering function (sub_8214BEE8) scales it to -1..1, drops everything
//     inside the DEAD ZONE (a float in the pad record at +60; 0.09 unless told
//     otherwise) and stretches the rest back over 0..1.
//   * sub_8214A598(steer, previous, pedal, pedal) then makes the CURVE: the
//     target is |steer| ^ p with p = 2.0 - 0.1 * (1 - (1 - f4) * f3), so the stick
//     is squared: half stick is a quarter of the steering. And the SPEED: the
//     value it keeps (previous) moves toward that target by a limited step each
//     frame, slower on the throttle. A wheel does not go through it.
//
// The three settings sit on exactly those three points, and the game's own code
// still does the work:
//
//   stick_dead_zone   the number in the pad record (written after every pad
//                     update, from dt_wheel.cpp's hook: OnPadUpdate below);
//   stick_response    the stick is reshaped just before the curve, so that the
//                     whole curve has another exponent (1 direct ... 3 gentle);
//   stick_speed       the step the game took is made longer or shorter, never
//                     past the target.
//
// At their defaults nothing is written and nothing is changed. The steering keys
// go the same way as the stick (they are the stick, to the game); held, they are
// full lock under any response.

#include "dt_stick.h"

#include "daytona_init.h"
#include "dt_guest_mem.h"

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>

REXCVAR_DEFINE_INT32(stick_dead_zone, 9, "Input",
                     "Stick steering: the part of the stick's travel around the centre that does "
                     "nothing, in percent (9 is the game's own)")
    .range(0, 30);
REXCVAR_DEFINE_STRING(stick_response, "game", "Input",
                      "Stick steering: how the stick's travel becomes steering. game = the game's "
                      "own curve (half stick is a quarter of the steering); quick and direct give "
                      "more steering for a small push; gentle gives less")
    .allowed({"direct", "quick", "game", "gentle"});
REXCVAR_DEFINE_STRING(stick_speed, "game", "Input",
                      "Stick steering: how fast the steering follows the stick. game = the game's "
                      "own")
    .allowed({"slower", "game", "faster", "fastest"});

REXCVAR_DEFINE_BOOL(stick_log, false, "Input",
                    "Log what the game makes of the stick, and what the stick settings did with it "
                    "(for a report; also DT_STICK_LOG=1)");

namespace {

constexpr uint32_t kDefaultDeadZone = 0x82044768;   // f32 0.09
constexpr uint32_t kCurveBase = 0x82044718;         // f32 2.0  (0x820446B0 + 104)
constexpr uint32_t kCurvePedals = 0x82044778;       // f32 0.1
constexpr uint32_t kSteeringCaller = 0x8214C61C;    // sub_8214BEE8's call of sub_8214A598

float LoadF32(const uint8_t* base, uint32_t ea) {
    uint32_t v;
    std::memcpy(&v, base + ea, 4);
    return std::bit_cast<float>(std::byteswap(v));
}
void StoreF32(uint8_t* base, uint32_t ea, float f) {
    const uint32_t v = std::byteswap(std::bit_cast<uint32_t>(f));
    std::memcpy(base + ea, &v, 4);
}

// The whole curve's exponent for a response setting; the game's own is 2.
double ResponseExponent(const std::string& name) {
    if (name == "direct") return 1.0;
    if (name == "quick") return 1.5;
    if (name == "gentle") return 3.0;
    return 2.0;
}
// How much longer or shorter the step toward the target is.
double SpeedFactor(const std::string& name) {
    if (name == "slower") return 0.6;
    if (name == "faster") return 1.6;
    if (name == "fastest") return 3.0;
    return 1.0;
}

// The settings as numbers, re-read twice a second (two of them are strings).
struct Settings {
    int dead_zone = 9;
    double exponent = 2.0;
    double speed = 1.0;
};
// The numbers the game's thread reads. Two of the settings are strings, and a
// string must not be read on the game's thread while the settings screen
// writes it on the render thread: RefreshSettings (below) turns them into
// these on the thread that writes them.
std::atomic<int> g_dead_zone{9};
std::atomic<double> g_exponent{2.0};
std::atomic<double> g_speed{1.0};

Settings Current() {
    return {g_dead_zone.load(), g_exponent.load(), g_speed.load()};
}

bool Log() {
    static const bool env = std::getenv("DT_STICK_LOG") != nullptr;
    return env || REXCVAR_GET(stick_log);
}

}  // namespace

namespace dt_stick {

bool LogOn() {
    return Log();
}

void RefreshSettings() {
    const int dz = std::clamp(REXCVAR_GET(stick_dead_zone), 0, 30);
    const double e = ResponseExponent(REXCVAR_GET(stick_response));
    const double s = SpeedFactor(REXCVAR_GET(stick_speed));
    if (dz != g_dead_zone.load() || e != g_exponent.load() || s != g_speed.load()) {
        REXLOG_WARN("stick: dead zone {} % (the game's is 9), response exponent {:.1f} (the game's is 2), "
                    "steering speed x {:.1f}", dz, e, s);
    }
    g_dead_zone.store(dz);
    g_exponent.store(e);
    g_speed.store(s);
}

void OnPadUpdate(uint8_t* base, uint32_t pad) {
    if (!dt_guest_mem::Readable(pad + 60, 4) || !dt_guest_mem::Readable(kDefaultDeadZone, 4)) return;
    const Settings now = Current();
    // 9 is the game's own number, bit for bit, so a file that never changed the
    // setting runs the game's arithmetic on the game's value.
    const float want = now.dead_zone == 9 ? LoadF32(base, kDefaultDeadZone)
                                          : static_cast<float>(now.dead_zone) / 100.0f;
    if (LoadF32(base, pad + 60) != want) StoreF32(base, pad + 60, want);
}

}  // namespace dt_stick

// sub_8214A598(f1 steer after the dead zone, f2 the steering held from the last
// frame, f3 / f4 the two pedals as the caller worked them out) -> f1 the steering
// to hold now.
REX_HOOK_RAW(sub_8214A598) {
    const double steer = ctx.f1.f64;
    const double previous = ctx.f2.f64;
    const double f3 = ctx.f3.f64;
    const double f4 = ctx.f4.f64;
    const Settings now = Current();
    const bool ours = static_cast<uint32_t>(ctx.lr) == kSteeringCaller &&
                      (now.exponent != 2.0 || now.speed != 1.0) &&
                      dt_guest_mem::Readable(kCurveBase, 4) && dt_guest_mem::Readable(kCurvePedals, 4);
    double shaped = steer;
    if (ours && now.exponent != 2.0 && steer != 0.0) {
        // The game raises this to about 2; raising it to exponent / 2 first makes
        // the whole thing |steer| ^ exponent (to within the pedals' 0.1).
        shaped = std::copysign(std::pow(std::min(std::abs(steer), 1.0), now.exponent / 2.0), steer);
        ctx.f1.f64 = static_cast<double>(static_cast<float>(shaped));
    }
    __imp__sub_8214A598(ctx, base);
    const double game_out = ctx.f1.f64;   // the game's step, before the speed setting
    double out = game_out;
    if (ours && now.speed != 1.0) {
        // Where the game is heading, by its own formula, to stop a longer step there.
        const double pedals = 1.0 - (1.0 - f4) * f3;
        const double p = static_cast<double>(LoadF32(base, kCurveBase)) -
                         static_cast<double>(LoadF32(base, kCurvePedals)) * pedals;
        const double target = std::copysign(std::pow(std::min(std::abs(shaped), 1.0), p), shaped);
        const double lo = std::min(previous, target);
        const double hi = std::max(previous, target);
        // Only a step that lies between the two is one we understand; anything
        // else is left exactly as the game made it.
        if (out >= lo - 1e-4 && out <= hi + 1e-4) {
            out = std::clamp(previous + (out - previous) * now.speed, lo, hi);
            ctx.f1.f64 = static_cast<double>(static_cast<float>(out));
        }
    }
    if (Log() && static_cast<uint32_t>(ctx.lr) == kSteeringCaller) {
        static std::atomic<uint32_t> calls{0};
        if (calls.fetch_add(1) % 20 == 0) {
            REXLOG_WARN("stick: steer in {:+.4f} -> shaped {:+.4f}; held {:+.4f} -> {:+.4f} (the game's own "
                        "step ends at {:+.4f}); pedals {:.2f} {:.2f}",
                        steer, shaped, previous, out, game_out, f3, f4);
        }
    }
}
