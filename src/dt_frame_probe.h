// Daytona USA -- DT_FRAME_PROBE=1 (developer switch): what the game does inside one frame.
// See dt_frame_probe.cpp.

#pragma once

#include <cstdint>

namespace dt_frame_probe {

enum Tag : uint32_t {
    kSwap,
    kDraw,
    kPhysics,
    kCar,
    kAiCar,
    kCamera,
    kCopro,
    kPad,
    kFrame,
    kScene,
    kTagCount,
};

bool Enabled();

// Called at the entry of a hooked game function: `lr` is where it returns to, `sp` is r1.
void Mark(Tag tag, uint32_t lr, uint32_t sp, const uint8_t* base);

// Called after sub_821FDE60: logs the game's task list with each task's draw function and time.
void OnTaskDrawsDone(const uint8_t* base);

// Timed stages: SpanEnter returns a time to hand back to SpanExit.
double SpanEnter(uint32_t id);
void SpanExit(uint32_t id, double entered);

}  // namespace dt_frame_probe
