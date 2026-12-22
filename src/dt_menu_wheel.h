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

using InputSource = std::function<rex::input::InputSystem*()>;   // null once the game shuts down

// The page Controls > Steering wheel. `menu` outlives it.
std::unique_ptr<pmenu::Page> MakeWheelPage(pmenu::Menu& menu, InputSource input);

// Whether the game has a wheel now (the dry run counts), and whether its forces can be sent (also true without a wheel:
// there is nothing they wait for).
bool WheelWorks(const InputSource& input);
bool WheelForcesWork(const InputSource& input);

}  // namespace dt_menu
