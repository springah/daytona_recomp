// Daytona USA -- the steering wheel pages of the in-game menu (dt_menu_wheel.h).

#include "dt_menu_wheel.h"

#include <utility>

namespace dt_menu {

pmenu::rexglue::WheelHost WheelPages(std::function<rex::input::InputSystem*()> input) {
    pmenu::rexglue::WheelHost wheel;
    wheel.input = std::move(input);
    wheel.ini_name = "daytona.ini";
    // Of the effect types a wheel names, those the game or a test uses.
    wheel.effects_used = {"constant force", "spring", "damper", "inertia", "friction", "gain"};
    return wheel;
}

}  // namespace dt_menu
