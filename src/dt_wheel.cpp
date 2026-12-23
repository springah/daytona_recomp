// Daytona USA -- steering wheel: the thin layer between the SDK's wheel and the game.
//
// The game has the Xbox 360 wheel support in it (see the notes at the top of
// dt_wheel_probe.cpp). The SDK finds a wheel through SDL, gives it to player 1
// and reports that player's pad as a wheel (SubType 2); what is left for the
// port is the two places where the game's own code has to meet it:
//
//   * The wheel reader (sub_821B3168). The game's reads the wheel through the
//     Xbox library's raw-state calls and a table of device descriptors, which
//     has no PC counterpart. It is replaced: the wheel record the reader fills
//     is filled here from the SDK's wheel state, with the reader's own rules
//     (the 12-frame shift debounce, the steering lock) kept as they are.
//   * The "is a wheel" flag (pad record +4). The game sets it once, when a pad
//     connects, from XInputGetCapabilities. On a PC the keyboard is player 1's
//     pad from the first frame and SDL can report the wheel a moment later (or
//     the wheel can be plugged in mid-game), so the flag is kept in step after
//     every pad update (sub_821B3588) instead.
//
// With no wheel the SDK answers "not connected", the flag stays 0 and the game
// never calls the reader: a gamepad or the keyboard is read exactly as before.
// Force feedback is not here: the game sends it through the kernel's
// XInputdFF* calls, which the SDK answers.

#include "daytona_init.h"
#include "dt_frame_probe.h"
#include "dt_guest_mem.h"
#include "dt_menu.h"
#include "dt_stick.h"

#include <rex/hook.h>
#include <rex/input/input_system.h>
#include <rex/input/wheel.h>
#include <rex/logging.h>
#include <rex/runtime.h>
#include <rex/system/kernel_state.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace dt_wheel_probe {
bool Enabled();
// DT_WHEEL_PROBE: steering and pedals for the wheel that is not there, from the
// pad state (or the probe's own drive). A no-op when the probe is off.
void Drive(const uint8_t* base, uint32_t pad_ea, rex::input::WheelState& state);
}  // namespace dt_wheel_probe

namespace dt_wheel {
// Before a hard exit of the port's own while the game runs: every force off, half a second at the most.
void StopForcesForExit();
}  // namespace dt_wheel

namespace {

uint32_t LoadU32(const uint8_t* base, uint32_t ea) {
    uint32_t v;
    std::memcpy(&v, base + ea, 4);
    return std::byteswap(v);
}
void StoreU32(uint8_t* base, uint32_t ea, uint32_t v) {
    v = std::byteswap(v);
    std::memcpy(base + ea, &v, 4);
}
float LoadF32(const uint8_t* base, uint32_t ea) {
    return std::bit_cast<float>(LoadU32(base, ea));
}
void StoreF32(uint8_t* base, uint32_t ea, float f) {
    StoreU32(base, ea, std::bit_cast<uint32_t>(f));
}

rex::input::InputSystem* Input() {
    auto* kernel_state = REX_KERNEL_STATE();
    auto* emulator = kernel_state ? kernel_state->emulator() : nullptr;
    return emulator ? static_cast<rex::input::InputSystem*>(emulator->input_system()) : nullptr;
}

}  // namespace

void dt_wheel::StopForcesForExit() {
    if (rex::input::InputSystem* input = Input()) input->StopForcesForExit();
}

namespace {

// The game's layout: the input manager holds four pad records (88 bytes each,
// from +0) and four wheel records (120 bytes each, from +360).
constexpr uint32_t kPadRecordSize = 88;
constexpr uint32_t kWheelRecordsOffset = 360;
constexpr uint32_t kWheelRecordSize = 120;
// Manager +840 (wheel records +480): the steering lock the game wants, in degrees.
constexpr uint32_t kSteeringLockOffset = 480;
// Frames the game waits after a sequential shift before it takes the next.
constexpr int8_t kShiftDebounceFrames = 12;

}  // namespace

// ── The wheel reader ─────────────────────────────────────────────────────────
// sub_821B3168(wheel records = manager + 360, user) -> nonzero when the wheel
// was read. Record: +0 u8 initialised, +4 f32 accelerator (0..1), +8 f32 brake
// (0..1), +12 f32 steering (-1..1), +16 s8 sequential shift (-1 down / 0 / +1
// up), +17 s8 H-pattern position (1..6, 0 none), +18 s8 shift debounce, +20 f32
// wheel rotation in degrees, +24 u8 has an H-pattern shifter.
REX_HOOK_RAW(sub_821B3168) {
    const uint32_t wheels = ctx.r3.u32;
    const uint32_t user = ctx.r4.u32;
    const uint32_t rec = wheels + user * kWheelRecordSize;
    const uint32_t pad = wheels - kWheelRecordsOffset + user * kPadRecordSize;
    rex::input::WheelState state;
    rex::input::InputSystem* input = Input();
    if (user > 3 || input == nullptr || input->GetWheelState(user, &state) != 0 ||
        !dt_guest_mem::Readable(rec, kWheelRecordSize) || !dt_guest_mem::Readable(pad, kPadRecordSize) ||
        !dt_guest_mem::Readable(wheels + kSteeringLockOffset, 4)) {
        // No host wheel for this user: the game's own reader, which finds none.
        __imp__sub_821B3168(ctx, base);
        return;
    }
    dt_wheel_probe::Drive(base, pad, state);
    // A paddle that was pulled in the settings menu, or is still held from before, is no gear change in the game: the
    // two count again once both have been seen let go. (The menu never sees the paddles, so it cannot wait for them.)
    static bool paddles_hidden = false;
    const bool claimed = dt_menu::InputClaimed();
    paddles_hidden = claimed || (paddles_hidden && (state.shift_up || state.shift_down));
    if (paddles_hidden) state.shift_up = state.shift_down = false;
    if (claimed) {
        // The new settings menu has the input: the wheel is straight and nothing is pressed. (Its buttons are
        // hidden with the pads'. An H-pattern lever keeps its place: it is where it is, not a press.)
        state.steering = state.accelerator = state.brake = 0.0f;
    }

    // Steering, as the game's reader scales it: `steering` spans the wheel's
    // whole rotation; when that is more than the lock the game wants, the lock
    // becomes full deflection and the rest of the turn is clipped.
    const float rotation = state.rotation_degrees;
    const float lock = LoadF32(base, wheels + kSteeringLockOffset);
    float steering = std::clamp(state.steering, -1.0f, 1.0f);
    if (rotation > 0.0f) {
        const float share = lock / rotation;
        if (share > 0.0f && share < 1.0f) {
            const float turned = std::min(std::abs(steering), share) / share;
            steering = steering < 0.0f ? -turned : turned;
        }
    }

    // The sequential shifter: one step, then kShiftDebounceFrames frames of
    // nothing, so a held paddle repeats slowly (the game's own rule).
    int8_t debounce = static_cast<int8_t>(base[rec + 18]);
    if (debounce > 0) {
        --debounce;
    }
    int8_t shift = 0;
    if (debounce <= 0) {
        if (state.shift_down) {
            shift = -1;
            debounce = kShiftDebounceFrames;
        } else if (state.shift_up) {
            shift = 1;
            debounce = kShiftDebounceFrames;
        }
    }

    // dev: DT_FREEZE_LOG=1 (dt_freeze.cpp: what the game was given of the pads) has the wheel too, on change.
    static const bool log_given = [] {
        const char* v = std::getenv("DT_FREEZE_LOG");
        return v != nullptr && std::atoi(v) != 0;
    }();
    if (log_given) {
        const auto percent = [](float f) { return static_cast<int>(std::lround(f * 100.0f)); };
        const std::array<int, 5> now = {percent(steering), percent(state.accelerator), percent(state.brake),
                                        state.shift_up ? 1 : state.shift_down ? -1 : 0, state.gear};
        static std::array<int, 5> last = {-999, 0, 0, 0, 0};
        static uint32_t lines = 0;
        if (now != last && ++lines <= 400) {
            REXLOG_WARN("freeze log: the game was given the wheel at steering {} % accelerator {} % brake {} % "
                        "shift {} gear {}",
                        now[0], now[1], now[2], now[3], now[4]);
        }
        last = now;
    }

    const bool first = base[rec + 0] == 0;
    base[rec + 0] = 1;
    StoreF32(base, rec + 4, std::clamp(state.accelerator, 0.0f, 1.0f));
    StoreF32(base, rec + 8, std::clamp(state.brake, 0.0f, 1.0f));
    StoreF32(base, rec + 12, steering);
    base[rec + 16] = static_cast<uint8_t>(shift);
    base[rec + 17] = state.has_h_shifter ? std::min<uint8_t>(state.gear, 6) : 0;
    base[rec + 18] = static_cast<uint8_t>(debounce);
    StoreF32(base, rec + 20, rotation);
    base[rec + 24] = state.has_h_shifter ? 1 : 0;
    if (first) {
        REXLOG_WARN("wheel: the game now reads player {}'s steering wheel ({}; rotation {:.0f} degrees, "
                    "the game's steering lock {:.0f} degrees; force feedback {})",
                    user + 1, state.simulated ? "no device, dry run" : "from SDL", rotation, lock,
                    state.force_feedback ? "on" : "off");
    }
    ctx.r3.u64 = 1;
}

// ── The "is a wheel" flag ────────────────────────────────────────────────────
// sub_821B3588(manager, user): the game's pad update. Pad record: +0 u8
// connected, +4 u32 is a wheel (set from XInputGetCapabilities when the pad
// connects, never looked at again).
REX_HOOK_RAW(sub_821B3588) {
    dt_frame_probe::Mark(dt_frame_probe::kPad, static_cast<uint32_t>(ctx.lr), ctx.r1.u32, base);
    const uint32_t manager = ctx.r3.u32;
    const uint32_t user = ctx.r4.u32;
    __imp__sub_821B3588(ctx, base);
    const uint32_t pad = manager + user * kPadRecordSize;
    if (user > 3 || !dt_guest_mem::Readable(pad, 8) || base[pad + 0] == 0) {
        return;
    }
    // The stick's dead zone setting goes where the game keeps its own (dt_stick.cpp).
    dt_stick::OnPadUpdate(base, pad);
    // dev: DT_STICK_LOG=1 writes what the game makes of player 1's stick every two seconds:
    // the raw value it stored, its own dead zone for this pad (record +60), and the constants
    // its steering function (sub_8214BEE8) uses with them.
    const bool stick_log = dt_stick::LogOn();
    if (stick_log && user == 0 && dt_guest_mem::Readable(pad, kPadRecordSize)) {
        static std::atomic<uint32_t> calls{0};
        if (calls.fetch_add(1) % 120 == 0) {
            auto f = [&](uint32_t ea) { return dt_guest_mem::Readable(ea, 4) ? LoadF32(base, ea) : -999.0f; };
            uint64_t bits = 0;
            if (dt_guest_mem::Readable(0x82044788, 8)) std::memcpy(&bits, base + 0x82044788, 8);
            const uint32_t player = 0x82B2F718;   // the per-player input block, 280 bytes each
            REXLOG_WARN("stick: raw LX {} LY {}  triggers {} {}  pad dead zone(+60) {:.4f}  +64 {:.4f}  "
                        "scale {:.8f}  default dead zone {:.4f}  trigger from {:.4f} to {:.4f} x {:.4f} ^ {:.4f}  "
                        "player block +248 {:.4f} +252 {:.4f}  wheel flag {}",
                        static_cast<int32_t>(LoadU32(base, pad + 36)), static_cast<int32_t>(LoadU32(base, pad + 40)),
                        LoadU32(base, pad + 52), LoadU32(base, pad + 56), f(pad + 60), f(pad + 64),
                        f(0x82044698), f(0x82044768), f(0x8204473C), f(0x82044738), f(0x82044784),
                        std::bit_cast<double>(std::byteswap(bits)), f(player + 248), f(player + 252),
                        LoadU32(base, pad + 4));
            // The steering stage after the dead zone (sub_8214A598): target = |x| ^ (a - b * (1 -
            // (1 - brake) * throttle)), then the value moves toward the target by limited steps.
            REXLOG_WARN("stick: curve exponent {:.4f} - {:.4f} x pedals;  step limits: snap within {:.5f}, "
                        "past {:.4f}: ({:.5f} + pedals x {:.5f}) x {:.5f}, return {:.5f} .. {:.5f}, "
                        "frame scale {:.5f};  held steering now {:.4f};  out scale {:.2f}",
                        f(0x820446B0 + 104), f(0x82044778), f(0x820446B0), f(0x820446B0 + 4),
                        f(0x820446B0 + 112), f(0x82044774), f(0x82000C24), f(0x8204476C), f(0x82044770),
                        f(0x82000A80), f(player + 272), f(0x82044780));
        }
    }
    rex::input::InputSystem* input = Input();
    const uint32_t want = (input != nullptr && input->GetWheelState(user, nullptr) == 0) ? 1 : 0;
    if (LoadU32(base, pad + 4) != want) {
        StoreU32(base, pad + 4, want);
        REXLOG_WARN("wheel: player {} is now read as a {}", user + 1, want ? "steering wheel" : "gamepad");
    }
}
