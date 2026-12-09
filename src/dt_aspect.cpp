// Daytona USA -- a wider picture than 16:9, from the game's own display mode.
//
// The game is a port of a PC-style engine and keeps a table of 16 display modes
// at 0x82002420, 12 bytes each: {width, height, widescreen flag} -- 320x240 up
// to 1600x1200 (4:3), 800x480 / 1024x600 / 1280x768 / 1360x768 / 1920x1200 /
// 1280x720 / 1920x1080 (wide), and the arcade's own 496x384 and 992x768. On the
// console it always picks mode 13 (1920x1080). sub_82136AC0(out, mode) copies a
// table entry into a mode record {mode, width, height, pad, double aspect =
// width / height, u8 wide}; the current record lives at 0x82500518 (a second
// copy at +32) and everything that needs the screen's shape reads it:
//
//   * the 3D camera (sub_82139110) takes width and height from it;
//   * the 2D layout object (constructor sub_821ADF38, sizes in sub_821AE418,
//     matrix in sub_821AE090) takes width, height and the wide flag, draws its
//     496x384-authored pieces (the course map, the traffic radar) at scale
//     height/384 about the MIDDLE of the screen, and for a wide mode multiplies
//     its X by (height*496)/(width*384) so shapes keep their proportions. It
//     needs no help: on a wider mode those pieces stay where a centred 16:9
//     screen would have them;
//   * everything else 2D (the rest of the HUD, the menus, the title) is placed
//     in pixels of the mode it was authored for and converted to the running
//     mode by sub_82136CA8, which reads the mode TABLE and so does need help:
//     see the hook below.
//
// Nothing in there says 16:9 for a wide mode (the 9/16 constant at 0x82072E60
// is only for a NON-wide display showing wide content). So a wider picture is a
// wider mode: this hook rewrites the width of the record the game asks for to
// height x the wanted aspect. The game then lays out a wider screen and hands
// the renderer the same 0..1 screen-space vertices as before, now meaning a
// wider screen; the renderer's part is to give that frame a wider target and
// present it at that shape (dt_plume: frame_width in EnsureOffscreen, RecordPresentBlit).
//
// daytona.ini: [Graphics] aspect_ratio = 21:9 (or 32:9, any <width>:<height>, or a number such
// as 2.37), or `auto` for the shape of the window as it opens (the monitor, when the game starts
// fullscreen); DT_ASPECT=<the same> overrides it for one run. Read once at start.

#include "dt_aspect.h"

#include "daytona_init.h"
#include "dt_fps_blend.h"
#include "dt_guest_mem.h"

#include <rex/hook.h>
#include <rex/logging.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace dt_aspect {

namespace {

std::string g_ini_value;   // written once at start-up, before the game's threads exist
std::atomic<uint32_t> g_window_w{0};   // the window as it opened, for "auto"
std::atomic<uint32_t> g_window_h{0};

// "auto" -> the shape of the window as it opened: the monitor when the game starts fullscreen,
// the `resolution` window otherwise. Not wider than 16:9 (a 16:10 Deck, a 4:3 window) is the
// game's own 16:9, and wider than 4:1 is held to 4:1.
float FromWindow(const char* where) {
    const uint32_t w = g_window_w.load();
    const uint32_t h = g_window_h.load();
    if (w == 0 || h == 0) {
        REXLOG_WARN("aspect: {} = auto, but the window has no size yet; staying 16:9", where);
        return 0.0f;
    }
    const float aspect = std::min(static_cast<float>(w) / static_cast<float>(h), 4.0f);
    if (aspect < 16.0f / 9.0f + 0.01f) {
        REXLOG_WARN("aspect: {} = auto -- the window is {}x{}, not wider than 16:9; staying 16:9", where, w, h);
        return 0.0f;
    }
    REXLOG_WARN("aspect: {} = auto -- the window is {}x{}, so the game is told its screen is {:.4f}:1 "
                "instead of 16:9", where, w, h, aspect);
    return aspect;
}

// "21:9", "2.37", "auto" -> width / height; 0 for 16:9, empty, or anything out of range.
float Parse(const std::string& text, const char* where) {
    if (text.empty()) {
        return 0.0f;
    }
    if (text == "auto" || text == "Auto" || text == "AUTO") {
        return FromWindow(where);
    }
    float w = 0.0f, h = 0.0f;
    float aspect = 0.0f;
    if (std::sscanf(text.c_str(), "%f:%f", &w, &h) == 2 && w > 0.0f && h > 0.0f) {
        aspect = w / h;
    } else {
        aspect = static_cast<float>(std::atof(text.c_str()));
    }
    if (aspect > 16.0f / 9.0f - 0.01f && aspect < 16.0f / 9.0f + 0.01f) {
        return 0.0f;   // 16:9: the game's own
    }
    // Narrower than 16:9 is the game's own business (its 4:3 modes); wider than 4:1 is a typo.
    if (!(aspect > 16.0f / 9.0f) || aspect > 4.0f) {
        REXLOG_WARN("aspect: {} = {} ignored (want something between 16:9 and 4:1)", where, text);
        return 0.0f;
    }
    REXLOG_WARN("aspect: {} = {} -- the game is told its screen is {:.4f}:1 instead of 16:9", where, text, aspect);
    return aspect;
}

}  // namespace

void SetFromIni(std::string_view value) {
    g_ini_value.assign(value);
}

void SetWindowSize(uint32_t width, uint32_t height) {
    g_window_w.store(width);
    g_window_h.store(height);
}

float Wanted() {
    static const float wanted = [] {
        if (const char* v = std::getenv("DT_ASPECT"); v && *v) {
            return Parse(v, "DT_ASPECT");
        }
        return Parse(g_ini_value, "daytona.ini aspect_ratio");
    }();
    return wanted;
}

}  // namespace dt_aspect

// sub_82136AC0(out record, mode index): fill a display-mode record. Mode 16 means "the current
// one" and copies the global record, which has been through here already.
REX_HOOK_RAW(sub_82136AC0) {
    const uint32_t out = ctx.r3.u32;
    __imp__sub_82136AC0(ctx, base);
    const float aspect = dt_aspect::Wanted();
    if (aspect <= 0.0f || !dt_guest_mem::Readable(out, 28)) {
        return;
    }
    auto load_u32 = [&](uint32_t ea) {
        uint32_t v;
        std::memcpy(&v, base + ea, 4);
        return std::byteswap(v);
    };
    const bool wide = base[out + 24] != 0;
    const uint32_t height = load_u32(out + 8);
    if (!wide || height == 0 || height > 8192) {
        return;
    }
    // An even width, so half-pixel centres stay where the game expects them.
    const uint32_t width = static_cast<uint32_t>(std::lround(static_cast<double>(height) * aspect / 2.0)) * 2;
    const uint32_t was = load_u32(out + 4);
    uint32_t be_width = std::byteswap(width);
    std::memcpy(base + out + 4, &be_width, 4);
    uint64_t be_aspect = std::byteswap(std::bit_cast<uint64_t>(static_cast<double>(width) / height));
    std::memcpy(base + out + 16, &be_aspect, 8);
    static std::atomic<bool> said{false};
    if (was != width && !said.exchange(true)) {
        REXLOG_WARN("aspect: display mode {}x{} -> {}x{} (record {:08X})", was, height, width, height, out);
    }
}

// sub_821E7E10(layer, piece 0..3, x, y): place one of the four copies of the sky backdrop, in
// pixels of mode 12 (1280x720). Its only caller, sub_821E7ED8, lays a 4096x2048 panorama out
// twice across and twice down so that it wraps:
//
//   x = (half the width of mode 12, plus or minus the heading's scroll, plus a constant) % 4096
//   pieces 3 and 1 at x, pieces 2 and 0 at x - 4096 or x + 4096 (it depends on the direction)
//
// The remainder keeps the sign of what went in, and the stock numbers always leave the left
// piece starting at or before the left edge of a 1280-wide screen. Two things break that on a
// wider screen. "Half the width of mode 12" comes from the mode record, which is the widened one
// (853 instead of 640 at 21:9), so the whole sky sits that much further right, on top of the
// centring the conversion below already does. And the screen now starts left of 0 in these
// units, where nothing was promised. Seen 2026-12-07 at 21:9: for about a second at a time the
// top left corner of a race had no sky (black), 400 to 540 px wide.
//
// So: take the widening back out of x, then move the pair so that the left piece starts at or
// before the wide screen's left edge. The pair is 8192 wide; the screen is at most 2560.
REX_HOOK_RAW(sub_821E7E10) {
    const float aspect = dt_aspect::Wanted();
    if (aspect > 0.0f) {
        constexpr int32_t kPeriod = 4096;
        const int32_t wide = static_cast<int32_t>(std::lround(720.0 * aspect / 2.0)) * 2;
        // What the widened record added to x, and also how far left of 0 the screen now starts.
        const int32_t extra = (wide - 1280) / 2;
        // The un-widened x is r5 - extra, and measured from the screen's left edge that is
        // (r5 - extra) + extra: r5 itself. An even piece is its partner's x plus or minus one
        // period, so both have the same remainder.
        int32_t from_left = ctx.r5.s32 % kPeriod;
        if (from_left > 0) {
            from_left -= kPeriod;   // now in (-4096, 0]: starts at or before the left edge
        }
        int32_t x = from_left - extra;
        if ((ctx.r4.u32 & 1u) == 0) {
            x += kPeriod;           // the partner continues to the right
        }
        ctx.r5.s64 = x;
    }
    __imp__sub_821E7E10(ctx, base);
}

// sub_82136CA8(out xy, to mode, in xy, from mode): move a 2D position authored for one display
// mode to another. The HUD and the menus are authored in pixels of a particular mode (mostly
// 13, 1920x1080) and every position goes through here on its way to the screen:
//
//   out = (in - centre of `from`) * (width of `to` / width of `from`) + centre of `to`
//
// It reads the mode TABLE, not the current record, so it still thinks mode 13 is 1920 wide and
// the 2D picture lands in a 16:9 block at the left of a wider screen. `to` is the mode the game
// is running; its centre is really half the widened width, so add the difference. (Mode 16 on
// either side means "already in screen pixels" and the game copies the position as it is.)
REX_HOOK_RAW(sub_82136CA8) {
    const uint32_t out = ctx.r3.u32;
    const uint32_t to = ctx.r4.u32;
    const uint32_t from = ctx.r6.u32;
    const uint32_t in = ctx.r5.u32;
    const uint32_t lr = static_cast<uint32_t>(ctx.lr);
    __imp__sub_82136CA8(ctx, base);
    {
        // dev: DT_ASPECT_LOG=1 names each caller once, with the position it converted
        static const bool log = std::getenv("DT_ASPECT_LOG") != nullptr;
        static std::atomic<uint32_t> seen[32];
        // dev: DT_ASPECT_LOG=<seconds> also lists 400 conversions in a row from that time on
        static const double burst_at = log ? std::atof(std::getenv("DT_ASPECT_LOG")) : 0.0;
        static const auto t0 = std::chrono::steady_clock::now();
        static std::atomic<int> burst{0};
        if (log && burst_at > 1.0 && out && burst.load() < 400 &&
            std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() >= burst_at &&
            dt_guest_mem::Readable(in, 8) && dt_guest_mem::Readable(out, 8)) {
            auto f = [&](uint32_t ea) {
                uint32_t v; std::memcpy(&v, base + ea, 4);
                return std::bit_cast<float>(std::byteswap(v));
            };
            REXLOG_WARN("aspect: #{} lr={:08X} {}->{} out=({:.1f},{:.1f}) in_ea={:08X} out_ea={:08X}",
                        burst.fetch_add(1), lr, from, to, f(out), f(out + 4), in, out);
        }
        if (log && out && dt_guest_mem::Readable(in, 8) && dt_guest_mem::Readable(out, 8)) {
            for (auto& s : seen) {
                uint32_t was = s.load();
                if (was == lr) break;
                if (was == 0 && s.compare_exchange_strong(was, lr)) {
                    auto f = [&](uint32_t ea) {
                        uint32_t v; std::memcpy(&v, base + ea, 4);
                        return std::bit_cast<float>(std::byteswap(v));
                    };
                    REXLOG_WARN("aspect: convert lr={:08X} from={} to={} in=({:.1f},{:.1f}) out=({:.1f},{:.1f}) in_ea={:08X} out_ea={:08X}",
                                lr, from, to, f(in), f(in + 4), f(out), f(out + 4), in, out);
                    break;
                }
                if (was == lr) break;
            }
        }
    }
    {
        // dev: DT_HUD_PROBE=1 -- how much of the 2D picture moves from one game step to the next
        // (the question behind "the HUD still moves 60 times a second" in the frame-rate mode).
        // Run at refresh_rate = 60, where one frame is one step. Every 600 frames it logs how
        // many steps kept the same list of 2D positions as the step before, in how many of
        // those something moved a little (48 px or less: a slide, not a jump), and what moved
        // in the last such step.
        static const bool probe = std::getenv("DT_HUD_PROBE") != nullptr;
        const bool drawn = lr == 0x821E55F8 || lr == 0x821E4F88 || lr == 0x821E61F0 || lr == 0x821E7E90;
        if (probe && drawn && out != 0 && dt_guest_mem::Readable(out, 8)) {
            struct Item { uint32_t lr; float x, y; };
            static std::vector<Item> cur, prev;
            static std::string last_moved;
            static uint32_t frame = 0, frames = 0, same_list = 0, slid = 0, jumped = 0, slides = 0, most = 0;
            const uint32_t now = dt_fps_blend::FrameCount();
            if (now != frame) {
                frame = now;
                if (cur.size() == prev.size() && !cur.empty() &&
                    std::equal(cur.begin(), cur.end(), prev.begin(),
                               [](const Item& a, const Item& b) { return a.lr == b.lr; })) {
                    ++same_list;
                    uint32_t small = 0, big = 0;
                    std::string moved;
                    for (size_t i = 0; i < cur.size(); ++i) {
                        const float d = std::max(std::fabs(cur[i].x - prev[i].x), std::fabs(cur[i].y - prev[i].y));
                        if (d == 0.0f) continue;
                        if (d > 48.0f) { ++big; continue; }
                        if (++small <= 6) {
                            char text[96];
                            std::snprintf(text, sizeof text, " #%zu lr=%08X (%.1f,%.1f)->(%.1f,%.1f)", i, cur[i].lr,
                                          prev[i].x, prev[i].y, cur[i].x, cur[i].y);
                            moved += text;
                        }
                    }
                    if (small != 0) { ++slid; slides += small; most = std::max(most, small); last_moved = moved; }
                    if (big != 0) ++jumped;
                }
                std::swap(prev, cur);
                cur.clear();
                if (++frames == 600) {
                    REXLOG_WARN("hud-probe: 600 steps, {} 2D positions in the last one; {} steps kept the list of the "
                                "step before; in {} of those something slid (48 px or less), {} slides in all, at "
                                "most {} in one step; {} had a jump; last slide:{}",
                                prev.size(), same_list, slid, slides, most, jumped,
                                last_moved.empty() ? " none" : last_moved);
                    frames = same_list = slid = jumped = slides = most = 0;
                    last_moved.clear();
                }
            }
            uint32_t bx, by;
            std::memcpy(&bx, base + out, 4);
            std::memcpy(&by, base + out + 4, 4);
            cur.push_back({lr, std::bit_cast<float>(std::byteswap(bx)), std::bit_cast<float>(std::byteswap(by))});
        }
    }
    {
        // dev, off by default: DT_HUD_BLEND=1 -- the 2D half of the frame-rate mode (refresh_rate
        // above 60). The 3D scene is drawn part of the way between two game steps, but a 2D item
        // that moves (the cars on the traffic radar, the markers on the course map, the rev
        // marker: about 20 small items in a race, DT_HUD_PROBE) still jumps once per step. Here
        // each 2D position is placed the same fraction of the way from where the item was a step
        // ago.
        //
        // An item is the same item as a step ago when it is at the same place in the list of 2D
        // positions, came from the same draw routine, was already moving in the step before, and
        // moves now about as it did then (within 6 px plus half of that movement, 48 px at most).
        // So text and other items that stand still are never touched, and an item that starts to
        // move joins in a step later. The list keeps its length and order in all but a few steps
        // of a race. A step's list is only known whole once a picture of it has been drawn, so
        // the first picture of a step trusts that the list is as long as the last step's; the log
        // line counts the pictures where an item was moved on that trust and the list had in fact
        // changed (a moving item may then have been drawn up to a step's movement off, for that
        // one picture). The sky's sprites (lr 821E7E90) are left alone: the mode moves the sky.
        static const bool hud_blend = [] {
            const char* v = std::getenv("DT_HUD_BLEND");
            return v != nullptr && *v == '1';
        }();
        const bool item = lr == 0x821E55F8 || lr == 0x821E4F88 || lr == 0x821E61F0;
        if (hud_blend && item && out != 0 && dt_guest_mem::Readable(out, 8)) {
            struct Item { uint32_t lr; float x, y; };
            static std::vector<Item> now_list;        // this picture, as the game placed them
            static std::vector<Item> step_list[3];    // [2] the newest step drawn whole, [1] and [0] the two before
            static uint32_t step_of[3] = {0xFFFFFFF0u, 0xFFFFFFF4u, 0xFFFFFFF8u};
            static bool agree[3] = {false, false, false};   // agree[n]: step_list[n-1] and [n] are one step apart
                                                            // and have the same length and routines
            static uint32_t picture = 0xFFFFFFFFu, picture_step = 0;
            static bool trusted = false;              // this picture moved an item before its list was known
            static uint32_t pictures = 0, moved = 0, wrong = 0, steps_differ = 0;
            const uint32_t now = dt_fps_blend::FrameCount();
            if (now != picture) {
                if (picture != 0xFFFFFFFFu && step_of[2] != picture_step) {
                    // The picture just finished was the first of its step: its list is that step's.
                    std::swap(step_list[0], step_list[1]);
                    std::swap(step_list[1], step_list[2]);
                    step_of[0] = step_of[1];
                    step_of[1] = step_of[2];
                    agree[1] = agree[2];
                    step_list[2] = now_list;
                    step_of[2] = picture_step;
                    agree[2] = step_of[1] + 1 == step_of[2] && step_list[1].size() == step_list[2].size() &&
                               std::equal(step_list[1].begin(), step_list[1].end(), step_list[2].begin(),
                                          [](const Item& a, const Item& b) { return a.lr == b.lr; });
                    if (!agree[2]) {
                        ++steps_differ;
                        if (trusted) ++wrong;
                    }
                }
                trusted = false;
                now_list.clear();
                picture = now;
                picture_step = dt_fps_blend::Steps();
                if (++pictures == 1000) {
                    REXLOG_WARN("hud-blend: 1000 pictures, {} 2D positions moved part of the way; the list changed "
                                "in {} steps, in {} of them an item had been moved before that was known",
                                moved, steps_differ, wrong);
                    pictures = moved = wrong = steps_differ = 0;
                }
            }
            uint32_t bx, by;
            std::memcpy(&bx, base + out, 4);
            std::memcpy(&by, base + out + 4, 4);
            const float x = std::bit_cast<float>(std::byteswap(bx));
            const float y = std::bit_cast<float>(std::byteswap(by));
            const size_t index = now_list.size();
            now_list.push_back({lr, x, y});
            const float fraction = dt_fps_blend::PictureFraction();
            // `before`: the step before this picture's; `older`: the one before that.
            const std::vector<Item>* before = nullptr;
            const std::vector<Item>* older = nullptr;
            bool on_trust = false;
            if (step_of[2] == picture_step) {                       // a later picture of a step known whole
                if (agree[2] && agree[1]) {
                    before = &step_list[1];
                    older = &step_list[0];
                }
            } else if (step_of[2] + 1 == picture_step && agree[2]) {   // the first picture of a new step
                before = &step_list[2];
                older = &step_list[1];
                on_trust = true;
            }
            if (fraction < 1.0f && before != nullptr && index < before->size() && (*before)[index].lr == lr) {
                const Item& was = (*before)[index];
                const float dx = x - was.x;
                const float dy = y - was.y;
                const float px = was.x - (*older)[index].x;     // its movement in the step before
                const float py = was.y - (*older)[index].y;
                const bool was_moving = px != 0.0f || py != 0.0f;
                const bool alike = std::fabs(dx - px) <= 6.0f + 0.5f * std::fabs(px) &&
                                   std::fabs(dy - py) <= 6.0f + 0.5f * std::fabs(py);
                if (was_moving && alike && (dx != 0.0f || dy != 0.0f) && std::fabs(dx) <= 48.0f &&
                    std::fabs(dy) <= 48.0f) {
                    bx = std::byteswap(std::bit_cast<uint32_t>(was.x + dx * fraction));
                    by = std::byteswap(std::bit_cast<uint32_t>(was.y + dy * fraction));
                    std::memcpy(base + out, &bx, 4);
                    std::memcpy(base + out + 4, &by, 4);
                    ++moved;
                    if (on_trust) trusted = true;
                }
            }
        }
    }
    const float aspect = dt_aspect::Wanted();
    if (aspect <= 0.0f || out == 0 || to >= 16 || from >= 16 || !dt_guest_mem::Readable(out, 8)) {
        return;
    }
    // A position can come through here more than once on its way to the screen, and in the stock
    // game the later passes are 13 -> 13 and change nothing. Shift in every pass and the item
    // moves two or three times as far (seen 2026-12-07: everything, then only the countdown digit
    // and PRESS START BUTTON). So shift only where a position is finally DRAWN:
    //
    //   sub_821E5598  quad: origin + size   (nearly everything; most quads have origin 0,0)
    //   sub_821E4EA8  filled rectangle, four corners
    //   sub_821E6190  text / button-glyph object, position converted in place
    //   sub_821E7E10  sprite position, always 12 -> 13
    //
    // and NOT in the passes that feed those:
    //
    //   sub_821803E0, sub_8218A9F8, sub_8217E098  layout item -> position (then drawn as a quad)
    //   sub_82125448, sub_821257F8                a sprite building its matrix
    //   sub_821E7988                              the full-screen rectangle, already widened
    const bool draws = lr == 0x821E55F8 || lr == 0x821E4F88 || lr == 0x821E61F0 || lr == 0x821E7E90;
    static const bool off = [] {
        const char* v = std::getenv("DT_ASPECT_HUD");   // dev: "left" keeps the uncorrected placement
        return v && *v == 'l';
    }();
    if (off || !draws) {
        return;
    }
    constexpr uint32_t kModeTable = 0x82002420;   // 12 bytes a mode: width, height, wide flag
    uint32_t be;
    std::memcpy(&be, base + kModeTable + to * 12, 4);
    const uint32_t table_w = std::byteswap(be);
    std::memcpy(&be, base + kModeTable + to * 12 + 4, 4);
    const uint32_t table_h = std::byteswap(be);
    if (base[kModeTable + to * 12 + 8] == 0 || table_h == 0) {
        return;   // a 4:3 mode: not widened (see sub_82136AC0 above)
    }
    const uint32_t wide_w = static_cast<uint32_t>(std::lround(static_cast<double>(table_h) * aspect / 2.0)) * 2;
    const float shift = (static_cast<float>(wide_w) - static_cast<float>(table_w)) * 0.5f;
    std::memcpy(&be, base + out, 4);
    const float x = std::bit_cast<float>(std::byteswap(be)) + shift;
    be = std::byteswap(std::bit_cast<uint32_t>(x));
    std::memcpy(base + out, &be, 4);
    static std::atomic<bool> said{false};
    if (!said.exchange(true)) {
        REXLOG_WARN("aspect: 2D positions for mode {} ({}x{}) move right by {:.0f} px to the middle of {}x{}",
                    to, table_w, table_h, shift, wide_w, table_h);
    }
}
