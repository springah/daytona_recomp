// Daytona USA -- the keyboard, the mouse and the pads as the in-game menu reads them (dt_menu_input.h).
//
// Test switch: DT_MENU_SCRIPT="40:F4 42:Down 43:Pad.A 44:Pad.L3+R3 45:Pad.Start+Back:3500 50:Click.640x360" presses, at
// those seconds and for 150 ms or the given number of milliseconds, a key of the menu's keyboard (the names the
// keybind_* settings use), buttons of its pad, or the left mouse button at a point of the window. Only the menu gets
// them, never the game, and nothing is sent to any window; REX_PAD_SCRIPT and MNK_KEY_SCRIPT press what both read. The
// seconds count from the same moment as REX_PAD_SCRIPT's.

#include "dt_menu_input.h"

#include <rex/cvar.h>
#include <rex/input/pad_script.h>
#include <rex/logging.h>
#include <rex/ui/keybinds.h>
#include <rex/ui/virtual_key.h>
#include <rex/ui/window.h>
#include <rex/ui/windowed_app_context.h>

#include <chrono>
#include <cstdlib>
#include <cstring>
#include <string_view>
#include <utility>

namespace dt_menu {

namespace {

using rex::ui::VirtualKey;

// In front of the overlay's drawer (64) and of the app's key binds: while the new menu is in use its key is nobody
// else's.
constexpr size_t kZOrder = 128;

struct KeyPair {
    ImGuiKey key;
    VirtualKey vk;
};
constexpr KeyPair kKeyTable[] = {
    {ImGuiKey_Tab, VirtualKey::kTab},
    {ImGuiKey_LeftArrow, VirtualKey::kLeft},
    {ImGuiKey_RightArrow, VirtualKey::kRight},
    {ImGuiKey_UpArrow, VirtualKey::kUp},
    {ImGuiKey_DownArrow, VirtualKey::kDown},
    {ImGuiKey_PageUp, VirtualKey::kPrior},
    {ImGuiKey_PageDown, VirtualKey::kNext},
    {ImGuiKey_Home, VirtualKey::kHome},
    {ImGuiKey_End, VirtualKey::kEnd},
    {ImGuiKey_Insert, VirtualKey::kInsert},
    {ImGuiKey_Delete, VirtualKey::kDelete},
    {ImGuiKey_Backspace, VirtualKey::kBack},
    {ImGuiKey_Space, VirtualKey::kSpace},
    {ImGuiKey_Enter, VirtualKey::kReturn},
    {ImGuiKey_Escape, VirtualKey::kEscape},
    {ImGuiKey_LeftShift, VirtualKey::kShift},
    {ImGuiKey_LeftCtrl, VirtualKey::kControl},
    {ImGuiKey_LeftAlt, VirtualKey::kMenu},
    {ImGuiKey_CapsLock, VirtualKey::kCapital},
    {ImGuiKey_NumLock, VirtualKey::kNumLock},
    {ImGuiKey_ScrollLock, VirtualKey::kScroll},
    {ImGuiKey_PrintScreen, VirtualKey::kSnapshot},
    {ImGuiKey_Pause, VirtualKey::kPause},
    {ImGuiKey_GraveAccent, VirtualKey::kOem3},
    {ImGuiKey_Minus, VirtualKey::kOemMinus},
    {ImGuiKey_Equal, VirtualKey::kOemPlus},
    {ImGuiKey_LeftBracket, VirtualKey::kOem4},
    {ImGuiKey_RightBracket, VirtualKey::kOem6},
    {ImGuiKey_Backslash, VirtualKey::kOem5},
    {ImGuiKey_Semicolon, VirtualKey::kOem1},
    {ImGuiKey_Apostrophe, VirtualKey::kOem7},
    {ImGuiKey_Comma, VirtualKey::kOemComma},
    {ImGuiKey_Period, VirtualKey::kOemPeriod},
    {ImGuiKey_Slash, VirtualKey::kOem2},
    {ImGuiKey_KeypadAdd, VirtualKey::kAdd},
    {ImGuiKey_KeypadSubtract, VirtualKey::kSubtract},
    {ImGuiKey_KeypadMultiply, VirtualKey::kMultiply},
    {ImGuiKey_KeypadDivide, VirtualKey::kDivide},
    {ImGuiKey_KeypadDecimal, VirtualKey::kDecimal},
};

// 0 when the menu's key has no key of ours.
uint16_t VkOf(ImGuiKey key) {
    const auto run = [key](ImGuiKey first, int count, VirtualKey vk) -> uint16_t {
        const int i = int(key) - int(first);
        return i >= 0 && i < count ? uint16_t(uint16_t(vk) + i) : uint16_t(0);
    };
    if (uint16_t vk = run(ImGuiKey_A, 26, VirtualKey::kA)) return vk;
    if (uint16_t vk = run(ImGuiKey_0, 10, VirtualKey::k0)) return vk;
    if (uint16_t vk = run(ImGuiKey_F1, 24, VirtualKey::kF1)) return vk;
    if (uint16_t vk = run(ImGuiKey_Keypad0, 10, VirtualKey::kNumpad0)) return vk;
    for (const KeyPair& pair : kKeyTable) {
        if (pair.key == key) return uint16_t(pair.vk);
    }
    return 0;
}

constexpr uint16_t kF4 = uint16_t(VirtualKey::kF4);

struct PadBind {
    const char* cvar;
    uint16_t button;   // XInput's bit, or 0 for a direction of the left stick
};
constexpr PadBind kPadBinds[] = {
    {"keybind_a", 0x1000},           {"keybind_b", 0x2000},
    {"keybind_x", 0x4000},           {"keybind_y", 0x8000},
    {"keybind_left_shoulder", 0x0100}, {"keybind_right_shoulder", 0x0200},
    {"keybind_lstick_press", 0x0040}, {"keybind_rstick_press", 0x0080},
    {"keybind_back", 0x0020},        {"keybind_start", 0x0010},
    {"keybind_dpad_up", 0x0001},     {"keybind_dpad_down", 0x0002},
    {"keybind_dpad_left", 0x0004},   {"keybind_dpad_right", 0x0008},
};

constexpr std::pair<std::string_view, uint16_t> kPadNames[] = {
    {"Up", 0x0001},    {"Down", 0x0002}, {"Left", 0x0004}, {"Right", 0x0008}, {"Start", 0x0010},
    {"Back", 0x0020},  {"L3", 0x0040},   {"R3", 0x0080},   {"LB", 0x0100},    {"RB", 0x0200},
    {"A", 0x1000},     {"B", 0x2000},    {"X", 0x4000},    {"Y", 0x8000},
};

void AddButtons(pmenu::Pad& pad, uint16_t buttons) {
    pad.up |= (buttons & 0x0001) != 0;
    pad.down |= (buttons & 0x0002) != 0;
    pad.left |= (buttons & 0x0004) != 0;
    pad.right |= (buttons & 0x0008) != 0;
    pad.start |= (buttons & 0x0010) != 0;
    pad.back |= (buttons & 0x0020) != 0;
    pad.l3 |= (buttons & 0x0040) != 0;
    pad.r3 |= (buttons & 0x0080) != 0;
    pad.lb |= (buttons & 0x0100) != 0;
    pad.rb |= (buttons & 0x0200) != 0;
    pad.a |= (buttons & 0x1000) != 0;
    pad.b |= (buttons & 0x2000) != 0;
    pad.x |= (buttons & 0x4000) != 0;
    pad.y |= (buttons & 0x8000) != 0;
}

}  // namespace

InputReader::InputReader(rex::ui::Window* window) : window_(window) {
    ParseScript();
    if (window_ != nullptr) {
        window_->AddInputListener(this, kZOrder);
        window_->AddListener(this);
    }
}

InputReader::~InputReader() {
    if (window_ != nullptr) {
        window_->RemoveInputListener(this);
        window_->RemoveListener(this);
    }
}

void InputReader::OnClosing(rex::ui::UIEvent&) {
    if (window_ == nullptr) return;
    window_->RemoveInputListener(this);
    window_->RemoveListener(this);
    window_ = nullptr;
}

void InputReader::OnKeyDown(rex::ui::KeyEvent& e) {
    const uint16_t vk = uint16_t(e.virtual_key());
    if (vk == 0 || vk >= kKeys) return;
    if (vk == kF4 && e.is_alt_pressed()) return;   // Alt+F4 closes the window, it does not open the menu first
    down_[vk].store(true);
    if (!e.prev_state()) {
        pressed_[vk].store(true);
        news_.store(true, std::memory_order_release);
    }
    if (vk == kF4) e.set_handled(true);
}

void InputReader::OnKeyUp(rex::ui::KeyEvent& e) {
    const uint16_t vk = uint16_t(e.virtual_key());
    if (vk < kKeys) down_[vk].store(false);
}

void InputReader::OnMouseDown(rex::ui::MouseEvent& e) { mouse_.fetch_or(1u << (uint32_t(e.button()) & 31)); }
void InputReader::OnMouseUp(rex::ui::MouseEvent& e) { mouse_.fetch_and(~(1u << (uint32_t(e.button()) & 31))); }

void InputReader::OnLostFocus(rex::ui::UISetupEvent&) {
    // No key-up comes for what is let go while another window is in front.
    for (auto& key : down_) key.store(false);
    mouse_.store(0);
}

bool InputReader::HasNews() const {
    if (news_.load(std::memory_order_acquire)) return true;
    return !script_.empty();   // a scripted run reads at every picture
}

pmenu::RawInput InputReader::Read(rex::input::InputSystem* input) {
    news_.store(false, std::memory_order_release);
    for (int i = 0; i < kKeys; ++i) held_[i] = pressed_[i].exchange(false) || down_[i].load();

    pmenu::RawInput in;
    in.mouse_down = mouse_.load() != 0;
    in.key_down = [this](ImGuiKey key) {
        const uint16_t vk = VkOf(key);
        return vk != 0 && vk < kKeys && held_[vk];
    };

    const uint32_t keyboard_user = uint32_t(rex::cvar::Query<int32_t>("mnk_user_index"));
    for (uint32_t user = 0; input != nullptr && user < 4; ++user) {
        rex::input::X_INPUT_STATE state = {};
        if (input->GetRawState(user, &state) != 0) continue;
        uint16_t buttons = static_cast<uint16_t>(state.gamepad.buttons);
        int x = static_cast<int16_t>(state.gamepad.thumb_lx);
        int y = static_cast<int16_t>(state.gamepad.thumb_ly);
        if (user == keyboard_user && (buttons != 0 || x != 0 || y != 0)) {
            // The keyboard's share of it goes: every button (and stick direction) with one of its keys held, seen
            // before the pads were read or since.
            const auto bound_key_held = [this](const char* cvar) {
                for (const std::string& name : pmenu::split_keys(rex::cvar::GetFlagByName(cvar))) {
                    const uint16_t vk = uint16_t(rex::ui::ParseVirtualKey(name));
                    if (vk != 0 && vk < kKeys && (held_[vk] || down_[vk].load())) return true;
                }
                return false;
            };
            for (const PadBind& bind : kPadBinds) {
                if ((buttons & bind.button) != 0 && bound_key_held(bind.cvar)) buttons &= uint16_t(~bind.button);
            }
            if (x != 0 && bound_key_held(x < 0 ? "keybind_lstick_left" : "keybind_lstick_right")) x = 0;
            if (y != 0 && bound_key_held(y < 0 ? "keybind_lstick_down" : "keybind_lstick_up")) y = 0;
        }
        pmenu::Pad& pad = in.pads[user];
        pad.connected = true;
        AddButtons(pad, buttons);
        pad.stick_x = float(x) / 32767.0f;
        pad.stick_y = -float(y) / 32767.0f;   // the menu's +y is down
    }

    RunScript(in);
    return in;
}

// ── DT_MENU_SCRIPT ───────────────────────────────────────────────────────────

void InputReader::ParseScript() {
    const char* env = std::getenv("DT_MENU_SCRIPT");
    if (env == nullptr || *env == 0) return;
    std::string_view all(env);
    while (!all.empty()) {
        const size_t space = all.find(' ');
        const std::string_view item = all.substr(0, space);
        all = space == std::string_view::npos ? std::string_view{} : all.substr(space + 1);
        const size_t c1 = item.find(':');
        if (c1 == std::string_view::npos) continue;
        const size_t c2 = item.find(':', c1 + 1);
        const std::string_view what =
            item.substr(c1 + 1, c2 == std::string_view::npos ? std::string_view::npos : c2 - c1 - 1);
        Step step;
        step.at = std::atof(std::string(item.substr(0, c1)).c_str());
        step.hold = (c2 == std::string_view::npos ? 150.0 : std::atof(std::string(item.substr(c2 + 1)).c_str())) / 1000.0;
        step.name = std::string(what);
        bool known = false;
        if (what.starts_with("Pad.")) {
            std::string_view names = what.substr(4);
            while (!names.empty()) {
                const size_t plus = names.find('+');
                const std::string_view one = names.substr(0, plus);
                names = plus == std::string_view::npos ? std::string_view{} : names.substr(plus + 1);
                for (const auto& [name, button] : kPadNames) {
                    if (name == one) step.buttons |= button;
                }
            }
            known = step.buttons != 0;
        } else if (what.starts_with("Click.")) {
            const std::string at(what.substr(6));
            const size_t by = at.find('x');
            if (by != std::string::npos) {
                step.mouse = known = true;
                step.x = std::atoi(at.c_str());
                step.y = std::atoi(at.c_str() + by + 1);
            }
        } else {
            step.vk = uint16_t(rex::ui::ParseVirtualKey(what));
            known = step.vk != 0 && step.vk < kKeys;
        }
        if (!known) {
            REXLOG_WARN("menu script: DT_MENU_SCRIPT has nothing named {}", what);
            continue;
        }
        script_.push_back(std::move(step));
    }
    REXLOG_WARN("menu script: {} presses from DT_MENU_SCRIPT", script_.size());
}

void InputReader::RunScript(pmenu::RawInput& in) {
    if (script_.empty()) return;
    const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() -
                                                   rex::input::PadScriptClockStart()).count();
    for (Step& step : script_) {
        if (step.ended || t < step.at) continue;
        if (!step.started) {   // pressed for one read at least, however late that read comes
            step.started = true;
            REXLOG_WARN("menu script: {} at {:.1f} s", step.name, t);
            if (step.mouse) SendMouse(true, step.x, step.y);
        } else if (t >= step.at + step.hold) {
            step.ended = true;
            if (step.mouse) SendMouse(false, step.x, step.y);
            continue;
        }
        if (step.vk != 0) held_[step.vk] = true;
        if (step.mouse) in.mouse_down = true;
        if (step.buttons != 0) {
            in.pads[0].connected = true;
            AddButtons(in.pads[0], step.buttons);
        }
    }
}

// The overlay's own mouse handling, on the thread the window's events come on.
void InputReader::SendMouse(bool down, int x, int y) {
    rex::ui::Window* const window = window_;
    if (window == nullptr || mouse_target_ == nullptr) return;
    window->app_context().CallInUIThread([window, target = mouse_target_, down, x, y] {
        rex::ui::MouseEvent e(window, rex::ui::MouseEvent::Button::kLeft, x, y);
        if (down) {
            target->OnMouseMove(e);
            target->OnMouseDown(e);
        } else {
            target->OnMouseUp(e);
        }
    });
}

}  // namespace dt_menu
