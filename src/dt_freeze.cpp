// Daytona USA -- the game held still while one of this port's own screens is up (dt_freeze.h).
//
// The setting is daytona.ini's [Display] menu_pauses_game (false by default). It is the host
// side of the shared menu library's contract (ports_menu.h, set_paused): while the menu is open
// the game's own time and all input to it stop, and the window, the menu, the sound device and
// the presents carry on.
//
// How. The game advances one fixed step each time its frame function (sub_8219B320: update,
// then draw and present) runs, on the game's one frame thread, which also does every D3D call.
// So the frame thread is held at the START of that function (dt_fps_blend.cpp's hook calls
// HoldIfPaused before anything else): between two frames, where the port holds none of the
// host's locks. (The function is reached through a pointer, not a direct call, so what the game
// itself holds at that point was not read from its code; in every test run its other threads
// carried on and nothing waited on the held one.) While it is held, that same thread presents the last
// finished picture again (dt_plume::PresentFrozen: the frame target as it stands, the copy into
// the window and the overlay pass, whose pre-draw hook is where the settings screen opens and
// closes), at the display's rate. No other thread is suspended anywhere; the game's other
// threads (sound streaming, file reading) keep running and find nothing new to do.
//
//   Time: no step runs, so nothing of the game's moves; its pictures and timers are counted in
//         steps, not read from a clock. The 60-step pacing of refresh_rate above 60 is told the
//         held time is not owed (FramesSinceResume / the hook's own clock), and the renderer's
//         "timing over 300 frames" line leaves it out (dt_plume::NoteFrozen).
//   Sound: the SDK's AudioSystem::Pause, waited for at most 250 ms (HoldAudio). Its worker
//         stops asking the game for frames (so the game's mixer, and the music with it, stays
//         where it is) and the XMA decoder stops; the device keeps playing: what was queued
//         plays out, the last frame faded, then silence, which is not counted as an under-run;
//         on Resume it waits for the device's buffer and two frames more (at most 30 ms) and
//         fades the first in, or, after a hold too short for the queue to run out, simply
//         carries on (the SDK's SDLAudioDriver::SetPaused).
//   Wheel: the force feedback goes to no force while held and back after (the SDK's
//         WheelFFHold: the game's effects updated in place, as when it changes its gain).
//   Input: the input system's "claimed" callbacks answer true (main.cpp): the pads, the
//         keyboard and the mouse read as untouched by the game, keys typed are not queued for
//         it, and a button or key still held when the hold ends stays hidden from the game until
//         it is let go (the press that closed the menu). The menu reads the pads itself (ImGui's
//         own SDL reads, the Start+Back chord's raw read), so it is not affected. Pad rumble is
//         stopped on entry (it would buzz for as long as the menu is up).
//   Quit: the window's close, Start+Back held 3 s and the overlay's Quit all end in the SDK's
//         OnClosing, which tells the game's threads to finish, waits 200 ms for them and exits
//         the process. A held frame thread stops presenting then and waits for that exit.
//
// Only once there is a finished picture (from the first SEGA logo on); before that a screen
// opened has nothing to be drawn over and the game is not held.
//
// Test switches (environment, read once):
//   DT_FREEZE=0 / 1      the setting off / on for this run, whatever daytona.ini says
//   DT_FREEZE_LOG=1      the game's pad reads (user 0) for 3 s after each resume, and any read
//                        with something pressed until the next hold; one line per hold with the
//                        number of reads the game made while held (it must be 0)
//   DT_FREEZE_SCRIPT="60:20 70:3000"  holds of that many ms at those seconds after the first
//                        picture, with no screen up (holds too short to make with a key)
//   DT_FREEZE_AUDIO_STALL=<ms>  the sound's Pause starts that late (the 250 ms bound's path)
//   DT_FREEZE_PRESENT_FAIL=<s>  from s seconds into each hold the held presents are not made
//                        (the release after 2 s with no menu picture)
// If no menu picture could be made for 2 s while held and the window is not minimised, the
// hold ends and the game runs on behind the menu until the screens are closed (a failing
// present must not leave the game held with no way to close the menu).
// The F4 and F7 keys themselves are pressed by DT_KEY_TEST="30:F4 40:F4" (main.cpp), pads and
// keys by REX_PAD_SCRIPT and MNK_KEY_SCRIPT (the SDK).

#include "dt_freeze.h"

#include "dt_fps_blend.h"
#include "dt_plume.h"

#include <rex/audio/audio_system.h>
#include <rex/cvar.h>
#include <rex/input/input.h>
#include <rex/input/input_system.h>
#include <rex/kernel.h>
#include <rex/logging.h>
#include <rex/runtime.h>
#include <rex/system/kernel_state.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstdlib>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

REXCVAR_DEFINE_BOOL(menu_pauses_game, false, "UI/Window",
                    "Hold the game still while the F4 settings or the F7 achievements list is up: "
                    "no game time passes, the sound stops where it was, nothing pressed reaches "
                    "the game ([Display] menu_pauses_game)");

namespace dt_freeze {

namespace {

using clock = std::chrono::steady_clock;

std::atomic<bool> g_wanted{false};
std::atomic<bool> g_holding{false};
std::atomic<uint32_t> g_frames_since_resume{0x7FFFFFFF};
std::atomic<uint32_t> g_pad_reads_held{0};

int EnvSwitch(const char* name) {
    const char* v = std::getenv(name);
    if (v == nullptr || *v == 0) return -1;
    return std::atoi(v) != 0 ? 1 : 0;
}

bool LogOn() {
    static const bool on = EnvSwitch("DT_FREEZE_LOG") == 1;
    return on;
}

rex::Runtime* Runtime() {
    auto* kernel = REX_KERNEL_STATE();
    return kernel != nullptr ? kernel->emulator() : nullptr;
}

bool Terminating() {
    auto* kernel = REX_KERNEL_STATE();
    return kernel == nullptr || kernel->is_terminating_title();
}

// A rumble the game started would go on for as long as the game is held.
void StopRumble() {
    rex::Runtime* rt = Runtime();
    auto* input = rt != nullptr ? static_cast<rex::input::InputSystem*>(rt->input_system()) : nullptr;
    if (input == nullptr) return;
    for (uint32_t user = 0; user < 4; ++user) {
        rex::input::X_INPUT_VIBRATION still = {};
        input->SetState(user, &still);
    }
}

// One read of every pad and the keyboard while the claim still holds. The game made none while
// it was held, and a driver only learns that its devices were claimed from a read: without this
// one the button or key that closed the menu was not seen as "held when the claim ended" and
// reached the game (seen: B, the pad's close, in a race). The answer is thrown away.
void ReadInputWhileClaimed() {
    rex::Runtime* rt = Runtime();
    auto* input = rt != nullptr ? static_cast<rex::input::InputSystem*>(rt->input_system()) : nullptr;
    if (input == nullptr) return;
    for (uint32_t user = 0; user < 4; ++user) {
        rex::input::X_INPUT_STATE state = {};
        input->GetState(user, &state);
    }
}

rex::input::InputSystem* Input() {
    rex::Runtime* rt = Runtime();
    return rt != nullptr ? static_cast<rex::input::InputSystem*>(rt->input_system()) : nullptr;
}

// The wheel's force feedback: no force while held, the game's own after (the SDK's
// WheelFFHold: its effects are updated in place, as when the game changes its gain).
void HoldWheel(bool held) {
    if (rex::input::InputSystem* input = Input()) {
        for (uint32_t user = 0; user < 4; ++user) input->WheelFFHold(user, held);
    }
}

rex::audio::AudioSystem* Audio() {
    rex::Runtime* rt = Runtime();
    return rt != nullptr ? static_cast<rex::audio::AudioSystem*>(rt->audio_system()) : nullptr;
}

// ── The sound, held with a bound ─────────────────────────────────────────────
// AudioSystem::Pause waits, with no time limit, for the audio worker to finish the game's
// callback it may be in, and then for the XMA decoder. If that ever hung, the frame thread
// would hang with it, and the window and the menu too. So Pause runs on a thread of its own
// and the hold waits for it at most kAudioWait: past that the hold goes on with the sound
// running, and whichever comes last, the Pause returning or the hold ending, calls Resume.
// Pause and Resume are only ever called under g_audio_mutex, one at a time.
constexpr auto kAudioWait = std::chrono::milliseconds(250);
std::mutex g_audio_mutex;
std::condition_variable g_audio_cv;
bool g_audio_in_flight = false;   // a Pause thread has not returned yet
bool g_audio_paused = false;      // Pause returned and Resume is owed
bool g_audio_resume_owed = false; // the hold ended before Pause returned

// DT_FREEZE_AUDIO_STALL=<ms> (test): the Pause thread waits that long first, as a stuck
// audio worker would make it.
int AudioStallMs() {
    static const int ms = [] {
        const char* v = std::getenv("DT_FREEZE_AUDIO_STALL");
        return v != nullptr ? std::max(0, std::atoi(v)) : 0;
    }();
    return ms;
}

// Returns how the sound went: "held", "not held (...)".
const char* HoldAudio() {
    rex::audio::AudioSystem* audio = Audio();
    if (audio == nullptr) return "not held (no sound system)";
    std::unique_lock<std::mutex> lock(g_audio_mutex);
    if (g_audio_in_flight) return "not held (an earlier hold's Pause has not returned)";
    if (audio->is_paused()) return "not held (already paused)";
    g_audio_in_flight = true;
    g_audio_resume_owed = false;
    std::thread([audio] {
        if (const int stall = AudioStallMs()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(stall));
        }
        audio->Pause();   // outside the lock: this is the wait that may not end
        std::lock_guard<std::mutex> lock(g_audio_mutex);
        g_audio_in_flight = false;
        if (g_audio_resume_owed) {
            g_audio_resume_owed = false;
            audio->Resume();
            REXLOG_WARN("freeze: the sound's Pause returned after the hold had ended -- resumed at once");
        } else {
            g_audio_paused = true;
        }
        g_audio_cv.notify_all();
    }).detach();
    if (g_audio_cv.wait_for(lock, kAudioWait, [] { return !g_audio_in_flight; })) return "held";
    REXLOG_WARN("freeze: the sound could not be held within {} ms -- the game is held with its sound "
                "running (it is resumed whenever the Pause returns)",
                kAudioWait.count());
    return "not held (timed out)";
}

void ReleaseAudio() {
    rex::audio::AudioSystem* audio = Audio();
    std::lock_guard<std::mutex> lock(g_audio_mutex);
    if (g_audio_paused) {
        g_audio_paused = false;
        if (audio != nullptr) audio->Resume();
    } else if (g_audio_in_flight) {
        g_audio_resume_owed = true;   // the Pause thread resumes when it returns
    }
}

// ── The release when nothing can close the menu ──────────────────────────────
// The menu opens and closes in the overlay's pre-draw hook, which runs inside a present. A
// held present that keeps failing (no swapchain picture, the copy into the window not
// recorded) would never run it, and the game would stay held with no way out. So when no
// pre-draw has run for kNoPreDraw while held, and the window is not minimised (where a
// failing present is expected and harmless), the hold ends and stays off until the screens
// are closed. DT_FREEZE_PRESENT_FAIL=<seconds> (test): from that long into each hold, the
// held presents are not made, as if they failed.
constexpr auto kNoPreDraw = std::chrono::seconds(2);
std::atomic<bool> g_screen_up{false};
std::atomic<bool> g_test_pause{false};
std::atomic<bool> g_given_up{false};

double PresentFailAfter() {
    static const double s = [] {
        const char* v = std::getenv("DT_FREEZE_PRESENT_FAIL");
        return v != nullptr && *v != 0 ? std::atof(v) : -1.0;
    }();
    return s;
}

void UpdateWanted() {
    const bool up = g_screen_up.load() || g_test_pause.load();
    if (!up && g_given_up.exchange(false)) {
        REXLOG_WARN("freeze: the screens are closed -- the game may be held again");
    }
    const bool want = up && Enabled() && !g_given_up.load();
    if (g_wanted.exchange(want, std::memory_order_acq_rel) != want) {
        REXLOG_WARN("freeze: {}", want ? "a screen is up -- the game is held from its next frame"
                                       : "no screen is up -- the game carries on");
    }
}

// DT_FREEZE_SCRIPT="60:20 70:3000" (test): holds of that many milliseconds at those seconds
// after the first frame, with no screen up (for holds too short to make with a key).
void StartScript() {
    const char* v = std::getenv("DT_FREEZE_SCRIPT");
    if (v == nullptr || *v == 0) return;
    std::vector<std::pair<double, double>> steps;
    for (const char* p = v; *p != 0;) {
        char* end = nullptr;
        const double at = std::strtod(p, &end);
        if (end == p || *end != ':') break;
        const double ms = std::strtod(end + 1, &end);
        steps.emplace_back(at, ms);
        while (*end == ' ') ++end;
        p = end;
    }
    std::thread([steps] {
        const auto t0 = clock::now();
        for (const auto& [at, ms] : steps) {
            std::this_thread::sleep_until(t0 + std::chrono::milliseconds(int64_t(at * 1000.0)));
            REXLOG_WARN("DT_FREEZE_SCRIPT: a hold of {:.0f} ms", ms);
            g_test_pause.store(true);
            UpdateWanted();
            std::this_thread::sleep_for(std::chrono::microseconds(int64_t(ms * 1000.0)));
            g_test_pause.store(false);
            UpdateWanted();
        }
    }).detach();
}

}  // namespace

bool Enabled() {
    static const int env = EnvSwitch("DT_FREEZE");
    if (env >= 0) return env == 1;
    return REXCVAR_GET(menu_pauses_game);
}

void SetPaused(bool paused) {
    static const bool script = [] {
        StartScript();
        return true;
    }();
    (void)script;
    g_screen_up.store(paused);
    UpdateWanted();
}

bool InputClaimed() {
    return g_wanted.load(std::memory_order_acquire) || g_holding.load(std::memory_order_acquire);
}

bool Holding() { return g_holding.load(std::memory_order_acquire); }

uint32_t FramesSinceResume() { return g_frames_since_resume.load(std::memory_order_relaxed); }

void CountFrame() {
    const uint32_t n = g_frames_since_resume.load(std::memory_order_relaxed);
    if (n < 0x7FFFFFFF) g_frames_since_resume.store(n + 1, std::memory_order_relaxed);
}

bool HoldIfPaused() {
    if (!g_wanted.load(std::memory_order_acquire)) return false;
    if (!dt_plume::HasPicture()) return false;   // nothing to show the menu over yet

    const auto t0 = clock::now();
    const uint32_t frame_before = dt_fps_blend::FrameCount();
    g_pad_reads_held.store(0, std::memory_order_relaxed);
    g_holding.store(true, std::memory_order_release);
    StopRumble();
    HoldWheel(true);
    const char* audio_state = HoldAudio();
    const double audio_ms = std::chrono::duration<double, std::milli>(clock::now() - t0).count();
    REXLOG_WARN("freeze: the game is held at the start of frame {} (sound {}, {:.1f} ms)", frame_before,
                audio_state, audio_ms);

    // At the display's rate: a present waits for the screen when vsync is on; when it does not
    // (vsync off, a minimised window, nothing to show) the loop sleeps out the rest of the period.
    uint32_t presents = 0, skipped = 0;
    double longest_ms = 0.0;
    auto last = clock::now();
    uint64_t predraws_seen = dt_plume::PreDrawCount();
    auto predraw_at = clock::now();
    const double fail_after = PresentFailAfter();
    while (g_wanted.load(std::memory_order_acquire)) {
        if (Terminating()) {
            // The window was closed: OnClosing waits 200 ms for the game's threads, then exits
            // the process. Nothing more is presented meanwhile.
            REXLOG_WARN("freeze: the game is ending -- the held frame thread waits for the exit");
            for (;;) std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        const auto start = clock::now();
        const bool test_fail =
            fail_after >= 0.0 && std::chrono::duration<double>(start - t0).count() >= fail_after;
        if (!test_fail && dt_plume::PresentFrozen()) {
            ++presents;
        } else {
            ++skipped;
        }
        // Nothing can close the menu while no pre-draw runs (see kNoPreDraw).
        if (const uint64_t n = dt_plume::PreDrawCount(); n != predraws_seen) {
            predraws_seen = n;
            predraw_at = clock::now();
        } else if (dt_plume::WindowMinimised()) {
            predraw_at = clock::now();
        } else if (clock::now() - predraw_at >= kNoPreDraw) {
            g_given_up.store(true);
            UpdateWanted();
            REXLOG_WARN("freeze: no picture with the menu on it for {} s while held (the window is not "
                        "minimised) -- the game carries on behind the menu, and is not held again "
                        "until the screens are closed",
                        std::chrono::duration_cast<std::chrono::seconds>(kNoPreDraw).count());
            break;
        }
        const int hz = std::max(dt_fps_blend::DisplayRate(), 30);
        const auto period = std::chrono::duration_cast<clock::duration>(std::chrono::duration<double>(1.0 / hz));
        if (clock::now() - start < period / 2) std::this_thread::sleep_until(start + period);
        const auto now = clock::now();
        longest_ms = std::max(longest_ms, std::chrono::duration<double, std::milli>(now - last).count());
        last = now;
    }

    ReleaseAudio();
    HoldWheel(false);
    const auto held = clock::now() - t0;
    dt_plume::NoteFrozen(held);
    g_frames_since_resume.store(0, std::memory_order_relaxed);
    ReadInputWhileClaimed();   // still claimed: g_holding is true
    g_holding.store(false, std::memory_order_release);
    const double s = std::chrono::duration<double>(held).count();
    REXLOG_WARN("freeze: the game carries on after {:.2f} s held; {} pictures presented again ({:.1f} a "
                "second, the longest gap {:.1f} ms, {} not shown); game frames meanwhile {}; game pad reads "
                "meanwhile {}",
                s, presents, s > 0 ? presents / s : 0.0, longest_ms, skipped,
                dt_fps_blend::FrameCount() - frame_before, g_pad_reads_held.load(std::memory_order_relaxed));
    return true;
}

void AfterGamePadRead(const uint8_t* base, uint32_t user, uint32_t result, uint32_t state_ea) {
    if (g_holding.load(std::memory_order_relaxed)) g_pad_reads_held.fetch_add(1, std::memory_order_relaxed);
    if (!LogOn() || user != 0 || base == nullptr) return;
    // X_INPUT_STATE, big-endian: packet u32 @0, buttons u16 @4, triggers u8 @6/@7, sticks s16 @8..
    uint16_t buttons = 0;
    uint8_t lt = 0, rt = 0;
    int16_t lx = 0, ly = 0;
    if (result == 0) {
        std::memcpy(&buttons, base + state_ea + 4, 2);
        buttons = std::byteswap(buttons);
        lt = base[state_ea + 6];
        rt = base[state_ea + 7];
        uint16_t v;
        std::memcpy(&v, base + state_ea + 8, 2);
        lx = static_cast<int16_t>(std::byteswap(v));
        std::memcpy(&v, base + state_ea + 10, 2);
        ly = static_cast<int16_t>(std::byteswap(v));
    }
    const uint32_t since = FramesSinceResume();
    const bool pressed = buttons != 0 || lt > 30 || rt > 30 || std::abs(int(lx)) > 8000 || std::abs(int(ly)) > 8000;
    static std::atomic<uint32_t> lines{0};
    if ((since < 180 && (since % 20 == 0 || pressed)) || pressed) {
        if (lines.fetch_add(1) < 400) {
            REXLOG_WARN("freeze log: game pad read {} frames after the last resume: result {:X}, buttons {:04X}, "
                        "triggers {}/{}, left stick {}/{}",
                        since == 0x7FFFFFFF ? -1 : int(since), result, buttons, lt, rt, lx, ly);
        }
    }
}

}  // namespace dt_freeze
