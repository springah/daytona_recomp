// Daytona USA -- the steering wheel pages of the in-game menu (dt_menu.h): Controls > Steering wheel, and behind it
// "Pedals and buttons" (with "Wheel buttons") and "Test the forces".
//
// The settings are in the menu's table (dt_menu_settings.cpp). An axis is set by moving it and a button by pressing it:
// the SDK does the watching (InputSystem::WheelCaptureStart) and hands back the value in the setting's own format. The
// pages read the device itself, so they show what the wheel does while the game gets a wheel at rest (dt_wheel.cpp).

#pragma once

#include <ports_menu/ports_menu.h>

#include <functional>
#include <memory>

namespace rex::input {
class InputSystem;
}

namespace dt_menu {

struct WheelPagesHost {
    std::function<rex::input::InputSystem*()> input;   // null once the game shuts down
    // While true a press on the wheel is the answer to a waiting row and nothing else: its B must not cancel the row.
    std::function<void(bool)> buttons_are_answers;
};

// The page Controls > Steering wheel. `menu` outlives it.
std::unique_ptr<pmenu::Page> MakeWheelPage(pmenu::Menu& menu, WheelPagesHost host);

}  // namespace dt_menu
