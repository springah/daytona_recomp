// Daytona USA -- the keyboard keys of the in-game menu (dt_menu_keys.h).

#include "dt_menu_keys.h"

#include <rex/ui/keybinds.h>
#include <rex/ui/virtual_key.h>

namespace dt_menu {

namespace {

using rex::ui::VirtualKey;

// A race reads the triggers and the game's menus read the stick's up and down: each pair below is one key by default
// (Up and W, Down and S), and may be. Every other key counts in both places, or was not shown to count in only one.
constexpr const char* kRace = "race";
constexpr const char* kMenus = "menus";

constexpr KeyRow kKeyRows[] = {
    {"keybind_lstick_left", "Steer left", "", "Also left in the game's menus."},
    {"keybind_lstick_right", "Steer right", "", "Also right in the game's menus."},
    {"keybind_right_trigger", "Accelerate", kRace, "May be the same key as Menu up."},
    {"keybind_left_trigger", "Brake", kRace, "May be the same key as Menu down."},
    {"keybind_left_shoulder", "Shift down", "", ""},
    {"keybind_right_shoulder", "Shift up", "", ""},
    {"keybind_x", "Gear 1", "", ""},
    {"keybind_a", "Gear 2 / confirm", "", ""},
    {"keybind_y", "Gear 3", "", ""},
    {"keybind_b", "Gear 4 / back", "", ""},
    {"keybind_dpad_up", "Camera 1", "", ""},
    {"keybind_dpad_down", "Camera 2", "", ""},
    {"keybind_dpad_left", "Camera 3", "", ""},
    {"keybind_dpad_right", "Camera 4", "", ""},
    {"keybind_lstick_up", "Menu up", kMenus, "Up in the game's own menus. May be the same key as Accelerate."},
    {"keybind_lstick_down", "Menu down", kMenus, "Down in the game's own menus. May be the same key as Brake."},
    {"keybind_start", "Pause", "", "Also starts the game at the title."},
    {"keybind_back", "Special", "", ""},
    {"bind_fullscreen", "Fullscreen", "", "Changes between fullscreen and a window."},
    {"bind_achievements", "Achievements", "", "Opens this menu on the achievements, and closes it."},
};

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

}  // namespace

std::span<const KeyRow> KeyRows() { return kKeyRows; }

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

std::string KeyName(ImGuiKey key) {
    const VirtualKey vk = VirtualKey(VkOf(key));
    if (vk == VirtualKey::kNone) return {};
    if (vk == VirtualKey::kReturn) return "Return";   // the SDK has a second name for it (NumpadEnter)
    return rex::ui::VirtualKeyToString(vk);
}

}  // namespace dt_menu
