// Daytona USA -- DT_FRAME_PROBE=1 (developer switch): what the game does inside one frame.
//
// For the 120 fps research. The game advances one fixed step per vblank, so drawing more often
// than it steps needs to know where in a frame it simulates (cars, physics), where it builds the
// picture (camera, geometry, draws) and where it swaps. This logs, per frame, the order and the
// time of those stages, and once per call site the game's own call chain down to it.
//
// The call chain is read off the guest stack: a function that calls another has stored its
// return address at (caller's frame - 8) and every frame starts with a pointer to the one above
// it (the Xbox 360 ABI: mflr r12; stw r12,-8(r1); stwu r1,-N(r1)).
//
// Off unless DT_FRAME_PROBE is set; with it unset every hook below is one branch.

#include "dt_frame_probe.h"

#include "daytona_init.h"
#include "dt_guest_mem.h"

#include <rex/hook.h>
#include <rex/logging.h>

#include <bit>
#include <chrono>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

namespace dt_frame_probe {

namespace {

const char* const kTagNames[kTagCount] = {"swap",   "draw",  "physics", "car",   "ai-car",
                                          "camera", "copro", "pad",     "frame", "scene"};

struct Run {
    Tag tag;
    uint32_t count;
    double first_ms;
    double last_ms;
};

std::mutex g_mutex;
std::vector<Run> g_runs;                       // this frame, in order
std::unordered_set<uint64_t> g_sites;          // (tag, return address) already shown
std::string g_last_shape;                      // the stage order last logged
uint32_t g_frame = 0;
uint32_t g_shape_lines = 0;
uint32_t g_chain_lines = 0;
std::chrono::steady_clock::time_point g_frame_start = std::chrono::steady_clock::now();
size_t g_main_thread = 0;

// Timed stages (whole functions): time inside each this frame, and when it was first entered.
struct Span {
    const char* name;
    double total_ms = 0.0;
    double first_ms = -1.0;
    uint32_t count = 0;
};
Span g_spans[] = {{"update 8219B1D0"},    {"draw 8219ADF8"},      {"tasks 821FEC08"},  {"upd-DF530"},
                  {"upd-9D340"},         {"draw-cam 82139C60"}, {"draw-E7AA8"},      {"draw-ADA78"},
                  {"draw-list 821DB100"}, {"draw-FC940"},        {"scene3d 821AFAA0"}, {"pads 821E91B0"},
                  {"upd-B110"},          {"cam-inner 82139AE0"}};

uint32_t Load32(const uint8_t* base, uint32_t ea) {
    uint32_t v;
    std::memcpy(&v, base + ea, 4);
    return std::byteswap(v);
}

std::string Chain(uint32_t lr, uint32_t sp, const uint8_t* base) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%08X", lr);
    std::string out = buf;
    for (int depth = 0; depth < 24; ++depth) {
        if (!dt_guest_mem::Readable(sp, 4)) break;
        const uint32_t up = Load32(base, sp);
        if (up <= sp || up - sp > 0x100000 || !dt_guest_mem::Readable(up - 8, 4)) break;
        const uint32_t ret = Load32(base, up - 8);
        if (ret < 0x82000000u || ret >= 0x83000000u) break;
        std::snprintf(buf, sizeof(buf), " < %08X", ret);
        out += buf;
        sp = up;
    }
    return out;
}

}  // namespace

bool Enabled() {
    static const bool on = std::getenv("DT_FRAME_PROBE") != nullptr;
    return on;
}

void Mark(Tag tag, uint32_t lr, uint32_t sp, const uint8_t* base) {
    if (!Enabled()) return;
    const auto now = std::chrono::steady_clock::now();
    const size_t thread = std::hash<std::thread::id>{}(std::this_thread::get_id());
    std::lock_guard<std::mutex> lock(g_mutex);
    const double ms = std::chrono::duration<double, std::milli>(now - g_frame_start).count();

    const uint64_t site = (static_cast<uint64_t>(tag) << 32) | lr;
    if (g_chain_lines < 400 && g_sites.insert(site).second) {
        ++g_chain_lines;
        REXLOG_WARN("frame-probe: chain {} (frame {}, thread {:04X}): {}", kTagNames[tag], g_frame,
                    static_cast<uint32_t>(thread & 0xFFFF), Chain(lr, sp, base));
    }

    if (tag == kSwap) g_main_thread = thread;
    if (!g_runs.empty() && g_runs.back().tag == tag) {
        ++g_runs.back().count;
        g_runs.back().last_ms = ms;
    } else {
        g_runs.push_back({tag, 1, ms, ms});
    }

    if (tag != kSwap) return;
    // The frame closes at the swap: log its stages when their order is new, and now and then.
    std::string shape;
    std::string line;
    for (const Run& r : g_runs) {
        shape += kTagNames[r.tag];
        shape += ' ';
        char buf[96];
        if (r.count == 1) {
            std::snprintf(buf, sizeof(buf), "%s @%.2f | ", kTagNames[r.tag], r.first_ms);
        } else {
            std::snprintf(buf, sizeof(buf), "%s x%u @%.2f-%.2f | ", kTagNames[r.tag], r.count, r.first_ms,
                          r.last_ms);
        }
        line += buf;
    }
    ++g_frame;
    const bool periodic = (g_frame % 120) == 0;
    if ((shape != g_last_shape && g_shape_lines < 300) || periodic) {
        if (!periodic) ++g_shape_lines;
        g_last_shape = shape;
        REXLOG_WARN("frame-probe: frame {} ({:.2f} ms since the last swap): {}", g_frame, ms, line);
    }
    if (shape == g_last_shape && (periodic || g_shape_lines < 300)) {
        std::string spans;
        for (Span& sp : g_spans) {
            if (sp.count == 0) continue;
            char buf[96];
            std::snprintf(buf, sizeof(buf), "%s x%u @%.2f %.2fms | ", sp.name, sp.count, sp.first_ms, sp.total_ms);
            spans += buf;
        }
        if (periodic) REXLOG_WARN("frame-probe: frame {} stages: {}", g_frame, spans);
    }
    for (Span& sp : g_spans) sp = Span{sp.name};
    g_runs.clear();
    g_frame_start = now;
}

// After sub_821FDE60 (the draw half's "every task draws" pass): the game keeps a list of tasks at
// [0x833F3070] (node: +0 next, +8 task; task: +0 vtable, +4 pass 0..4, +72 the time its last draw
// took, measured by the game itself). Logs each task's draw function and that time, so the task
// that works out the 3D scene can be told from the rest.
void OnTaskDrawsDone(const uint8_t* base) {
    if (!Enabled()) return;
    static uint32_t calls = 0;
    ++calls;
    if (calls != 600 && (calls % 1200) != 0) return;
    const uint32_t list_ea = 0x833F3070u;
    if (!dt_guest_mem::Readable(list_ea, 4)) return;
    const uint32_t list = Load32(base, list_ea);
    if (!dt_guest_mem::Readable(list, 4)) return;
    const uint32_t head = Load32(base, list);
    uint32_t node = dt_guest_mem::Readable(head, 12) ? Load32(base, head) : head;
    for (int i = 0; i < 200 && node != head && dt_guest_mem::Readable(node, 12); ++i) {
        const uint32_t task = Load32(base, node + 8);
        if (dt_guest_mem::Readable(task, 76)) {
            const uint32_t vtable = Load32(base, task);
            const bool ok = dt_guest_mem::Readable(vtable, 28);
            REXLOG_WARN("frame-probe: task {:08X} vtable {:08X} pass {} state {}/{} update {:08X} draw {:08X} "
                        "post {:08X} last-draw-time {}",
                        task, vtable, Load32(base, task + 4), Load32(base, task + 12), Load32(base, task + 16),
                        ok ? Load32(base, vtable + 12) : 0, ok ? Load32(base, vtable + 16) : 0,
                        ok ? Load32(base, vtable + 20) : 0, Load32(base, task + 72));
        }
        node = Load32(base, node);
    }
}

double SpanEnter(uint32_t id) {
    if (!Enabled()) return 0.0;
    const auto now = std::chrono::steady_clock::now();
    std::lock_guard<std::mutex> lock(g_mutex);
    const double ms = std::chrono::duration<double, std::milli>(now - g_frame_start).count();
    Span& sp = g_spans[id];
    if (sp.first_ms < 0.0) sp.first_ms = ms;
    ++sp.count;
    return std::chrono::duration<double, std::milli>(now.time_since_epoch()).count();
}

void SpanExit(uint32_t id, double entered) {
    if (!Enabled()) return;
    const auto now = std::chrono::steady_clock::now();
    std::lock_guard<std::mutex> lock(g_mutex);
    g_spans[id].total_ms += std::chrono::duration<double, std::milli>(now.time_since_epoch()).count() - entered;
}

}  // namespace dt_frame_probe

#define DT_PROBE_HOOK(sub, tag)                                                             \
    REX_HOOK_RAW(sub) {                                                                     \
        dt_frame_probe::Mark(dt_frame_probe::tag, static_cast<uint32_t>(ctx.lr), ctx.r1.u32, base); \
        __imp__##sub(ctx, base);                                                            \
    }

#define DT_PROBE_SPAN(sub, id)                                \
    REX_HOOK_RAW(sub) {                                       \
        const double entered = dt_frame_probe::SpanEnter(id); \
        __imp__##sub(ctx, base);                              \
        dt_frame_probe::SpanExit(id, entered);                \
    }

DT_PROBE_SPAN(sub_8219B1D0, 0)    // the frame's update half
DT_PROBE_SPAN(sub_8219ADF8, 1)    // the frame's draw half
DT_PROBE_SPAN(sub_821FEC08, 2)    // task runner (cars)
DT_PROBE_SPAN(sub_821DF530, 3)
DT_PROBE_SPAN(sub_8219D340, 4)
DT_PROBE_SPAN(sub_82139C60, 5)
DT_PROBE_SPAN(sub_821E7AA8, 6)
DT_PROBE_SPAN(sub_821ADA78, 7)
DT_PROBE_SPAN(sub_821DB100, 8)
DT_PROBE_SPAN(sub_821FC940, 9)
DT_PROBE_SPAN(sub_821AFAA0, 10)   // the 3D scene's draws
DT_PROBE_SPAN(sub_821E91B0, 11)   // pads
DT_PROBE_SPAN(sub_8219B110, 12)
DT_PROBE_SPAN(sub_82139AE0, 13)

DT_PROBE_HOOK(sub_8215D6B8, kPhysics)   // per-car physics step
DT_PROBE_HOOK(sub_821699F8, kCar)       // per-car update
DT_PROBE_HOOK(sub_821728E8, kAiCar)     // per-AI-car update
DT_PROBE_HOOK(sub_82139110, kCamera)    // the 3D camera
DT_PROBE_HOOK(sub_821E9CC8, kCopro)     // geometry coprocessor command (matrix maths)
DT_PROBE_HOOK(sub_8212BD68, kFrame)     // FrameEntry
