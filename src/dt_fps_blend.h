// Daytona USA -- more pictures per second than the game's 60 steps, at the game's own speed.
// See dt_fps_blend.cpp.
//
// The setting is daytona.ini's [Display] refresh_rate:
//   60        one picture per game step, as on the console (the default)
//   display   as many pictures per second as the display shows (100 on a 100 Hz monitor)
//   <number>  that many pictures per second, 61 to 480
// The game itself always runs 60 steps a second; the pictures between two steps are drawn with
// the 3D scene and the sky part of the way between them. Native renderer only.

#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace dt_fps_blend {

// From daytona.ini before the game starts, or from the settings overlay at any time (it takes
// effect within a frame). Unknown text and numbers of 60 or less mean 60.
void Set(std::string_view text);

// The setting as it would be written to the ini: "60", "display" or the number.
std::string Setting();

// The mode needs the native renderer's own vblank tick; off under the emulated renderer.
void SetNativeRenderer(bool native);

// Reads the rate of the display the game's window is on (for "display"). Call once the window
// exists, with its native handle (used on Windows; may be null elsewhere); safe to call again.
void ReadDisplayRate(void* native_window);

// That rate, rounded; 0 when it is not known.
int DisplayRate();

// Pictures per second in force. 60 = the mode is off.
int Rate();

// How many times the game's frame routine has run. With the mode off that is one per game step
// (developer probes use it to tell one step from the next).
uint32_t FrameCount();

// For the 2D half of the mode (dt_aspect.cpp). Steps: game steps run so far while the mode is on.
// PictureFraction: while a picture is being drawn with the mode on, how far it is from the step
// before (0) to the newest step (1); 1 at any other time.
uint32_t Steps();
float PictureFraction();

}  // namespace dt_fps_blend
