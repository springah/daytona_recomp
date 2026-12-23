// Daytona USA -- the steering wheel pages of the in-game menu (dt_menu.h): Controls > Steering wheel, and behind it
// "Pedals and buttons" (with "Wheel buttons") and "Test the forces".
//
// The pages and their settings are the shared ones (ports_menu_rexglue/wheel_pages.h), as they come: here is only what
// they are told about this game. They read the device itself, so they show what the wheel does while the game gets a
// wheel at rest (dt_wheel.cpp).

#pragma once

#include <ports_menu_rexglue/wheel_pages.h>

#include <functional>

namespace dt_menu {

// For the settings and for the page, both. `input` answers null once the game shuts down.
pmenu::rexglue::WheelHost WheelPages(std::function<rex::input::InputSystem*()> input);

}  // namespace dt_menu
