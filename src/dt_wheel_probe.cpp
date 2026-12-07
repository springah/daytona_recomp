// Daytona USA -- DT_WHEEL_PROBE=1: the steering-wheel code paths with no wheel plugged in.
//
// A TEST SWITCH. Real wheels are handled by the SDK's SDL wheel (thirdparty/
// rexglue-sdk/src/input/sdl/sdl_wheel.cpp) and src/dt_wheel.cpp. With the switch
// on, the SDK's wheel runs as its "dry run": player 1 is reported as an Xbox 360
// force-feedback wheel with no device behind it, and every force-feedback call
// the game makes is logged together with the SDL effect it would have become
// ("wheel: force feedback ..." lines). This file adds the two things a wheel
// that is not there cannot supply:
//
//   * its axes: steering from the pad's left stick and the pedals from the
//     triggers (so the keyboard still drives), or, with DT_WHEEL_PROBE=2, a
//     drive of its own in a race (full throttle, a slow weave) for unattended runs;
//   * the game's side of the story: its force-feedback "mode" and strength as
//     they change ("wheel probe ..." lines).
//
// What the game does (read from the recompiled code, 2026-12-07):
//
//   * Pad update (sub_821B3588): on connect it calls XInputGetCapabilities and
//     stores (SubType == 2, XINPUT_DEVSUBTYPE_WHEEL) in the pad record at +4.
//   * Controller update (sub_821B42A0): for a pad that is a wheel it calls the
//     wheel reader (sub_821B3168) and, when that succeeds, the force-feedback
//     state machine (sub_821B3E30).
//   * The wheel reader goes through the Xbox library's raw-state API
//     (XamInputRawState plus a descriptor lookup): wheel range in degrees
//     (270 when the device does not say), steering, two pedals, the sequential
//     shifter and an H-pattern gear. src/dt_wheel.cpp replaces it.
//   * Force feedback does NOT go through XInputSetState (that stays the two
//     rumble motors). It goes through the kernel's XInputdFF* functions, which
//     the Xbox library looks up by ordinal at start-up (xboxkrnl 642..649) and
//     calls with the device context from XamUserGetDeviceContext:
//       GetDeviceInfo -> DeviceControl(4) -> SetEffect(6 effects, 116 bytes each,
//       at 0x82B3C378) -> then, as the game's "mode" and strength change,
//       SetDeviceGain(0..31) and EffectOperation(list of {effect id, op}).
//     The async ones take an XOVERLAPPED and must answer STATUS_PENDING. The
//     SDK answers them (src/kernel/xboxkrnl/xboxkrnl_hid.cpp).
//
// What a probe run showed (Windows, 2026-12-07, a race driven by DT_WHEEL_PROBE=2):
//
//   The six effects the game downloads once. Words: id, type, flags, 0xFF, then
//   parameters. The type numbers match the USB PID effect list (1 constant force,
//   8 spring, 10 inertia, 11 friction):
//     id 1  constant force, magnitude 127 at +44, flags 0xC
//     id 2  constant force, magnitude 127 at +44, flags 0x4
//     id 3  friction,  coefficients +127/+127, saturation 255/255 (at +48..+60)
//     id 4  spring,    coefficients +127/+127, saturation 255/255
//     id 5  inertia,   coefficients -127/-127, saturation 255/255
//     id 6  spring,    coefficients -127/-127, saturation 255/255
//   The game's "mode" picks which of them play (table at 0x82074E10, 8 x 12 bytes:
//   first effect index, count, flag byte). It is the arcade drive board's command:
//     0, 1, 7  none          2  friction (id 3): on the grid, strength 1.0 falling to 0.65
//     3  spring + inertia (ids 4, 5): normal driving, strength 0.65..0.75
//     4  negative spring (id 6): "uncentering", in short bursts between mode 3
//     5  constant force id 2 (roll left) / 6  constant force id 1 (roll right):
//        scraping a wall or a car, strength 0.65..1.0
//   How strong: SetDeviceGain(strength x the player's wheel setting (0.5 by
//   default) x 31), sent whenever it changes. Which: EffectOperation with op 2 =
//   start and op 1 = stop; while a mode holds, the game re-sends "stop then start"
//   for its effects every other frame.
//   So there is no steering-torque stream: the wheel feel is six fixed effects,
//   switched by mode, with one overall gain.

#include "daytona_init.h"
#include "dt_guest_mem.h"

#include <rex/hook.h>
#include <rex/input/wheel.h>
#include <rex/logging.h>

#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <utility>

#include <fmt/format.h>

namespace dt_wheel_probe {

bool Enabled() {
    static const bool on = [] {
        const char* v = std::getenv("DT_WHEEL_PROBE");
        return v && *v && *v != '0';
    }();
    return on;
}

// After the game's XInputGetCapabilities(user, flags, caps) returned. The SDK's
// dry-run wheel already answers as a force-feedback wheel (SubType 2, FFB flag)
// for player 1; this only says so in the log, once.
void AfterGetCapabilities(uint8_t* base, uint32_t user, uint32_t result, uint32_t caps_ea) {
    if (!Enabled() || user != 0 || result != 0 || !dt_guest_mem::Readable(caps_ea, 20)) {
        return;
    }
    static std::atomic<bool> said{false};
    if (!said.exchange(true)) {
        REXLOG_WARN("wheel probe: DT_WHEEL_PROBE is on -- the game is told player 1 is SubType {} (2 = a wheel), "
                    "flags {:02X}{:02X} (0001 = force feedback); nothing is sent to a real device",
                    base[caps_ea + 1], base[caps_ea + 2], base[caps_ea + 3]);
    }
}

}  // namespace dt_wheel_probe

namespace {

using dt_wheel_probe::Enabled;

uint32_t LoadU32(const uint8_t* base, uint32_t ea) {
    uint32_t v;
    std::memcpy(&v, base + ea, 4);
    return std::byteswap(v);
}

bool AutoDrive() {
    static const bool on = [] {
        const char* v = std::getenv("DT_WHEEL_PROBE");
        return v && *v == '2';
    }();
    return on;
}

uint32_t Millis() {
    using clock = std::chrono::steady_clock;
    static const clock::time_point t0 = clock::now();
    return static_cast<uint32_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(clock::now() - t0).count());
}

std::atomic<uint32_t> g_lines{0};
constexpr uint32_t kMaxLines = 4000;

template <typename... Args>
void Say(fmt::format_string<Args...> f, Args&&... args) {
    const uint32_t n = g_lines.fetch_add(1);
    if (n > kMaxLines) {
        return;
    }
    if (n == kMaxLines) {
        REXLOG_WARN("wheel probe: {} lines logged, saying no more", kMaxLines);
        return;
    }
    REXLOG_WARN("wheel probe [{:7}ms] {}", Millis(), fmt::format(f, std::forward<Args>(args)...));
}

}  // namespace

// ── The wheel that is not there ──────────────────────────────────────────────
// The wheel reader itself is in dt_wheel.cpp (fed by the SDK's wheel). With the
// probe on, the SDK's wheel is its dry run, which has no axes, so this supplies
// them: from the pad record the game's pad update has just parsed (88 bytes a
// user at manager + 0: +36 s32 left stick X, +52 left trigger << 7, +56 right
// trigger << 7), or from the probe's own drive.
namespace dt_wheel_probe {

void Drive(const uint8_t* base, uint32_t pad_ea, rex::input::WheelState& state) {
    if (!Enabled() || !state.simulated) {
        return;
    }
    const int32_t stick_x = static_cast<int32_t>(LoadU32(base, pad_ea + 36));
    state.brake = static_cast<float>(LoadU32(base, pad_ea + 52)) / (255.0f * 128.0f);
    state.accelerator = static_cast<float>(LoadU32(base, pad_ea + 56)) / (255.0f * 128.0f);
    state.steering = static_cast<float>(stick_x) / 32767.0f;
    if (AutoDrive()) {
        // DT_WHEEL_PROBE=2: an unattended drive -- full throttle and a slow weave, so a scripted
        // run produces driving and collision forces without anyone at the keyboard.
        state.accelerator = 1.0f;
        state.brake = 0.0f;
        state.steering = 0.30f * std::sin(static_cast<float>(Millis()) * 0.0012f);
    }
    static std::atomic<bool> said{false};
    if (!said.exchange(true)) {
        Say("no device: steering from the left stick, pedals from the triggers{}",
            AutoDrive() ? " (DT_WHEEL_PROBE=2: the probe drives)" : "");
    }
}

}  // namespace dt_wheel_probe

// sub_821B3CE0(manager, user, mode, f1 strength): the game choosing a force-
// feedback "mode" (7 = none) and a strength for a wheel. Logged on change; lr
// says which part of the game asked.
REX_HOOK_RAW(sub_821B3CE0) {
    if (Enabled()) {
        static std::atomic<uint32_t> last_mode{0xFFFFFFFF};
        static std::atomic<uint32_t> last_strength{0xFFFFFFFF};
        const uint32_t mode = ctx.r5.u32;
        const float strength = static_cast<float>(ctx.f1.f64);
        const uint32_t bits = std::bit_cast<uint32_t>(strength);
        if (last_mode.exchange(mode) != mode || last_strength.exchange(bits) != bits) {
            Say("game: set mode {} strength {:.3f} (user {}, caller {:08X})", mode, strength, ctx.r4.u32,
                static_cast<uint32_t>(ctx.lr));
        }
    }
    __imp__sub_821B3CE0(ctx, base);
}

// sub_821B3D38(manager, user, f1): a per-player wheel setting written to the wheel record at +116.
REX_HOOK_RAW(sub_821B3D38) {
    if (Enabled()) {
        static std::atomic<uint32_t> last{0xFFFFFFFF};
        const float value = static_cast<float>(ctx.f1.f64);
        const uint32_t bits = std::bit_cast<uint32_t>(value);
        if (last.exchange(bits) != bits) {
            Say("game: wheel record +116 (player setting) = {:.3f} (user {}, caller {:08X})", value, ctx.r4.u32,
                static_cast<uint32_t>(ctx.lr));
        }
    }
    __imp__sub_821B3D38(ctx, base);
}
