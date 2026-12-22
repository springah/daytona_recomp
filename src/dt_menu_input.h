// Daytona USA -- the keyboard, the mouse and the pads as the in-game menu reads them (dt_menu.h).
//
// The menu asks what is held, whatever the game is allowed to see. The keyboard comes from the window's own key events;
// the pads from the SDK's input system, whose raw state also has the keyboard's pad keys merged in (the keyboard plays
// as player 1's pad): those are taken out again here, so that a key is a key and never also a pad button.

#pragma once

#include <ports_menu/ports_menu.h>
#include <rex/input/input_system.h>
#include <rex/ui/window_listener.h>

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace dt_menu {

// Listens to the window in front of every other listener. Its events come on the UI thread; the menu reads on the
// thread that presents.
class InputReader final : public rex::ui::WindowInputListener, public rex::ui::WindowListener {
public:
    // UI thread, both.
    explicit InputReader(rex::ui::Window* window);
    ~InputReader() override;

    // A key went down since the last Read (so a tap between two reads is not missed), or a scripted press is on or due.
    bool HasNews() const;
    // What is held now. The returned key_down refers to this object.
    pmenu::RawInput Read(rex::input::InputSystem* input);

    // A key row waits for its key: a key pressed now is the answer and nobody else's until it is let go. (F11 would also
    // change the window, and a key just given to Achievements would go on to open them, by its own repeats.)
    void SetWaitingForKey(bool waiting) { waiting_.store(waiting, std::memory_order_release); }

    // A row waits for a button of the steering wheel, whose buttons are player 1's pad buttons too: until this is false
    // again, and the button let go, the menu does not see them there. (The one pressed may be the wheel's B.)
    // On the thread that reads.
    void SetWheelAnswers(bool on) {
        wheel_ends_ |= wheel_answers_ && !on;
        wheel_answers_ = on;
    }

    // DT_MENU_SCRIPT was given (see dt_menu_input.cpp), and who gets its clicks (the overlay's drawer).
    bool Scripted() const { return !script_.empty(); }
    void SetScriptMouseTarget(rex::ui::WindowInputListener* target) { mouse_target_ = target; }

private:
    void OnKeyDown(rex::ui::KeyEvent& e) override;
    void OnKeyUp(rex::ui::KeyEvent& e) override;
    void OnMouseDown(rex::ui::MouseEvent& e) override;
    void OnMouseUp(rex::ui::MouseEvent& e) override;
    void OnLostFocus(rex::ui::UISetupEvent& e) override;
    void OnClosing(rex::ui::UIEvent& e) override;

    struct Step {
        double at;
        double hold;
        std::string name;      // as written, for the log
        uint16_t vk = 0;       // a key ...
        uint16_t buttons = 0;  // ... or pad buttons (XInput's bits) ...
        bool mouse = false;    // ... or a click at x, y
        int x = 0, y = 0;
        bool started = false, ended = false;
    };
    void ParseScript();
    void RunScript(pmenu::RawInput& in);
    void SendMouse(bool down, int x, int y);

    static constexpr int kKeys = 256;
    rex::ui::Window* window_ = nullptr;
    std::atomic<bool> down_[kKeys] = {};      // held
    std::atomic<bool> pressed_[kKeys] = {};   // went down since the last Read
    std::atomic<bool> news_{false};
    std::atomic<bool> waiting_{false};        // SetWaitingForKey
    bool kept_[kKeys] = {};                   // pressed while it was set, still held (UI thread)
    std::atomic<uint32_t> mouse_{0};          // one bit a button
    bool held_[kKeys] = {};                   // what the last Read saw
    uint16_t WithoutWheelAnswers(rex::input::InputSystem* input, uint16_t buttons);
    bool wheel_answers_ = false;              // SetWheelAnswers
    bool wheel_ends_ = false;                 // it has just become false: one more Read as if it had not
    uint16_t wheel_hidden_ = 0;               // the wheel's buttons kept from the menu, as pad buttons
    std::vector<Step> script_;
    rex::ui::WindowInputListener* mouse_target_ = nullptr;
};

}  // namespace dt_menu
