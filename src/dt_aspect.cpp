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
// as 2.37), or `auto` for the shape of the window (the monitor, when fullscreen);
// DT_ASPECT=<the same> overrides it for one run. Read at start, and since 2026-12-16 changed
// while the game runs: `auto` follows the window when it is resized or goes fullscreen, and the
// F4 screen's row is taken up at once (OnGuestSwap at the end of this file rewrites the running
// mode's record between two frames; SyncLayoutToMode brings the 2D layout object along).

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
#include <mutex>
#include <string>
#include <vector>

namespace dt_aspect {

namespace {

std::string g_ini_value;   // written once at start-up, before the game's threads exist
std::atomic<uint32_t> g_window_w{0};   // the window as it opened, for "auto"
std::atomic<uint32_t> g_window_h{0};

// The picture's shape can be anything from 16:10 to 4:1. Wider than 16:9 was the first half
// (2026-12-07); 16:10, for a Steam Deck's 1280x800 screen, is from 2026-12-17: told that its
// 1080-line screen is 1728 wide, the game draws a taller view and its 2D, authored 1920 wide,
// loses 96 px at each side, which is the room it had to spare: the title, the menus and the race
// HUD all still fit, and Circuit Select with a little help (ColumnShift). Narrower than that they would not (4:3 would cut 240 px
// off each side, the lap counter and the position with it), so 16:10 is the limit and a window
// narrower than 16:10 gets a 16:10 picture with bars.
constexpr float kNarrowest = 1.6f;
constexpr float kSixteenNine = 16.0f / 9.0f;

// "auto" -> the shape of the window: the monitor when the game starts fullscreen, the
// `resolution` window otherwise, held between 16:10 and 4:1.
// The shape `auto` gives a window of that size (0 = the game's own 16:9), with nothing logged.
float ShapeOfWindow(uint32_t w, uint32_t h) {
    if (w == 0 || h == 0) return 0.0f;
    const float aspect = std::clamp(static_cast<float>(w) / static_cast<float>(h), kNarrowest, 4.0f);
    return std::abs(aspect - kSixteenNine) < 0.01f ? 0.0f : aspect;
}

float FromWindow(const char* where) {
    const uint32_t w = g_window_w.load();
    const uint32_t h = g_window_h.load();
    if (w == 0 || h == 0) {
        REXLOG_WARN("aspect: {} = auto, but the window has no size yet; staying 16:9", where);
        return 0.0f;
    }
    const float aspect = ShapeOfWindow(w, h);
    if (aspect <= 0.0f) {
        REXLOG_WARN("aspect: {} = auto -- the window is {}x{}, which is 16:9; staying 16:9", where, w, h);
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
    // Narrower than 16:10 would cut the HUD off at the sides; wider than 4:1 is a typo.
    if (!(aspect > kNarrowest - 0.005f) || aspect > 4.0f) {
        REXLOG_WARN("aspect: {} = {} ignored (want something between 16:10 and 4:1)", where, text);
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
    if (width == 0 || height == 0) return;   // minimised: keep the last real size
    g_window_w.store(width);
    g_window_h.store(height);
}

namespace {
// The aspect in force. Decided at the first call (as it always was), and since 2026-12-16
// changed at a guest Swap when the window changes shape under `auto`: see OnGuestSwap.
std::atomic<float> g_wanted{-1.0f};
std::atomic<bool> g_follows_window{false};   // the setting in force is `auto`
// A setting picked on the F4 screen while the game runs, waiting for the next guest Swap.
std::mutex g_live_mutex;
std::string g_live_text;
bool g_live_pending = false;
}  // namespace

void SetLive(std::string_view value) {
    std::lock_guard<std::mutex> lock(g_live_mutex);
    g_live_text.assign(value);
    g_live_pending = true;
}

float Wanted() {
    static const bool decided = [] {
        std::string text = g_ini_value;
        const char* where = "daytona.ini aspect_ratio";
        if (const char* v = std::getenv("DT_ASPECT"); v && *v) {
            text = v;
            where = "DT_ASPECT";
        }
        g_follows_window.store(text == "auto" || text == "Auto" || text == "AUTO");
        g_wanted.store(Parse(text, where));
        return true;
    }();
    (void)decided;
    return g_wanted.load();
}

}  // namespace dt_aspect

namespace {

// dev: who called -- the return addresses up the guest's stack from the frame at `sp` (each
// frame keeps its caller's return address at back chain - 8).
std::string GuestCallers(uint32_t sp, const uint8_t* base, int depth_max) {
    std::string trace;
    for (int depth = 0; depth < depth_max && dt_guest_mem::Readable(sp, 4); ++depth) {
        uint32_t be;
        std::memcpy(&be, base + sp, 4);
        const uint32_t up = std::byteswap(be);
        if (up <= sp || !dt_guest_mem::Readable(up - 8, 8)) break;
        std::memcpy(&be, base + up - 8, 4);
        char text[12];
        std::snprintf(text, sizeof text, " %08X", std::byteswap(be));
        trace += text;
        sp = up;
    }
    return trace;
}

}  // namespace

// ── hud_position = edges ─────────────────────────────────────────────────────
//
// With a wide picture the conversion hook below keeps all 2D in a 16:9 block in the middle.
// `[Graphics] hud_position = edges` moves the RACE HUD's side items out to the edges of the wide
// screen: lap and lap times to the left edge, position, traffic radar and course map to the
// right edge, each as far from its edge as on a 16:9 screen. Everything else stays where it is.
//
// What "the race HUD" is, from the game itself. Its HD 2D is made of animation layers with the
// designer's names (class a2d::aet::Entity; each live one is registered under a number in the
// map at 0x82557E8C and points at its layer record, whose first word is the name). The race HUD
// is the set of layers named below, and nothing else in the game uses those names:
//
//   left    p_txt_lap_c, p_around_now_c / _slash_c / _max_c   LAP and "1/8"
//           lap_time_N, p_lap_time_NN_lt, p_lap_NN_rt          the list of lap times
//   right   p_txt_posi_c, p_order_*                            POSITION and "40/40"
//           p_txt_traffic_c, game_window_frame                 the radar's label and frame
//   middle  p_count_*, meter, p_speed*, rolling_go, and any other name: not moved
//
// An item is drawn one of two ways, and both end in sub_821E7B70, which puts one sprite on the
// frame's draw list:
//
//   * an Entity draws itself (sub_821257F8; the rev counter, the radar's frame, banners):
//     every sprite it queues belongs to that layer;
//   * a digit, a label or a line of text is one of the 252 sprite slots that sub_821803E0
//     walks (table 0x82B35E28, 68 bytes a slot, the slot being drawn at +17136); a slot names
//     the Entity it is placed at in its first word.
//
// So the side is decided per LAYER, by name: a number's digits and its label are different
// layers of the same group and move together, and a banner that slides across the screen is
// one layer and never moves. The sprite is moved as it is queued, by adding the distance to
// its own position (in the pixels of the mode it was authored for), which the game then
// converts and draws as usual.
//
// The course map and the cars on the radar are not sprites: the game draws them as polygons
// through the arcade's own "window" projection (sub_821AE090 builds its matrix). While the race
// HUD is on screen that projection is moved right by the same distance.

namespace {

std::atomic<bool> g_hud_edges{false};
std::atomic<bool> g_race_hud_up{false};   // RaceHudUp at the last guest Swap (RaceHudIsUp)
const std::chrono::steady_clock::time_point g_program_start = std::chrono::steady_clock::now();

enum class Side { kNone, kLeft, kRight };

// `name` is `prefix`, one or two digits, `suffix`.
bool IsNumbered(std::string_view name, std::string_view prefix, std::string_view suffix) {
    if (name.size() < prefix.size() + 1 + suffix.size() || name.substr(0, prefix.size()) != prefix ||
        name.substr(name.size() - suffix.size()) != suffix) {
        return false;
    }
    const std::string_view digits = name.substr(prefix.size(), name.size() - prefix.size() - suffix.size());
    return !digits.empty() && digits.size() <= 2 &&
           std::all_of(digits.begin(), digits.end(), [](char c) { return c >= '0' && c <= '9'; });
}

Side SideOfLayer(std::string_view name) {
    static constexpr std::string_view kLeft[] = {"p_txt_lap_c", "p_around_now_c", "p_around_slash_c", "p_around_max_c"};
    static constexpr std::string_view kRight[] = {"p_txt_posi_c",     "p_order_slash_c",  "p_order_now_01_c",
                                                  "p_order_now_10_c", "p_order_max_01_c", "p_order_max_10_c",
                                                  "p_txt_traffic_c",  "game_window_frame"};
    for (std::string_view known : kLeft) {
        if (name == known) return Side::kLeft;
    }
    for (std::string_view known : kRight) {
        if (name == known) return Side::kRight;
    }
    // The list of lap times: one row a lap.
    if (IsNumbered(name, "lap_time_", "") || IsNumbered(name, "p_lap_time_", "_lt") || IsNumbered(name, "p_lap_", "_rt")) {
        return Side::kLeft;
    }
    return Side::kNone;
}

uint32_t LoadU32(const uint8_t* base, uint32_t ea) {
    uint32_t v;
    std::memcpy(&v, base + ea, 4);
    return std::byteswap(v);
}

void StoreF32(uint8_t* base, uint32_t ea, float value) {
    const uint32_t v = std::byteswap(std::bit_cast<uint32_t>(value));
    std::memcpy(base + ea, &v, 4);
}

// The layer name of an Entity, or empty when `entity` is not one.
std::string_view LayerName(const uint8_t* base, uint32_t entity) {
    constexpr uint32_t kEntityVtable = 0x820009CC;   // a2d::aet::Entity
    if (!dt_guest_mem::Readable(entity, 16) || LoadU32(base, entity) != kEntityVtable) return {};
    const uint32_t layer = LoadU32(base, entity + 12);
    if (!dt_guest_mem::Readable(layer, 4)) return {};
    const uint32_t name = LoadU32(base, layer);
    if (!dt_guest_mem::Readable(name, 32)) return {};
    const char* text = reinterpret_cast<const char*>(base + name);
    return std::string_view(text, strnlen(text, 32));
}

// The Entity registered under `key` (what the game's sub_82127408 answers), or 0.
uint32_t EntityByKey(const uint8_t* base, uint32_t key) {
    constexpr uint32_t kEntityMap = 0x82557E8C;   // std::map<number, Entity*>; its head node at +4
    const uint32_t head = LoadU32(base, kEntityMap + 4);
    if (!dt_guest_mem::Readable(head, 12)) return 0;
    uint32_t node = LoadU32(base, head + 4);   // the root
    for (int depth = 0; depth < 64 && node != head && dt_guest_mem::Readable(node, 20); ++depth) {
        const uint32_t node_key = LoadU32(base, node + 12);
        if (key == node_key) return LoadU32(base, node + 16);
        node = LoadU32(base, node + (key < node_key ? 0 : 8));
    }
    return 0;
}

// "The race HUD is up": the layer of its POSITION label is registered. (Some of the names above
// are used by other screens too: the circuit select has its own p_lap_NN_rt.) Looked up once a
// picture; the registered layers are a few dozen.
bool RaceHudUp(const uint8_t* base) {
    static uint32_t picture = 0xFFFFFFFFu;   // only the thread that draws the 2D comes here
    static bool up = false;
    const uint32_t now = dt_fps_blend::FrameCount();
    if (now == picture) return up;
    picture = now;
    up = false;
    constexpr uint32_t kEntityMap = 0x82557E8C;
    const uint32_t head = LoadU32(base, kEntityMap + 4);
    if (!dt_guest_mem::Readable(head, 12)) return false;
    // In key order, from the leftmost node: next = the right child's leftmost, else up until
    // coming from a left child. (The node after the last is the head.)
    uint32_t node = LoadU32(base, head);
    for (int n = 0; n < 512 && node != head && dt_guest_mem::Readable(node, 20); ++n) {
        if (LayerName(base, LoadU32(base, node + 16)) == "p_txt_posi_c") {
            up = true;
            break;
        }
        uint32_t right = LoadU32(base, node + 8);
        if (right != head && dt_guest_mem::Readable(right, 20)) {
            node = right;
            for (uint32_t left = LoadU32(base, node); left != head && dt_guest_mem::Readable(left, 20);
                 left = LoadU32(base, node)) {
                node = left;
            }
        } else {
            uint32_t parent = LoadU32(base, node + 4);
            while (parent != head && dt_guest_mem::Readable(parent, 20) && LoadU32(base, parent + 8) == node) {
                node = parent;
                parent = LoadU32(base, node + 4);
            }
            node = parent;
        }
    }
    return up;
}

// The mode the game runs in, its width in the mode table, and how far a side item moves, in
// pixels of that mode: half of what the wide screen has more than the table's 16:9.
constexpr uint32_t kModeTable = 0x82002420;    // 12 bytes a mode: width, height, wide flag
constexpr uint32_t kModeRecord = 0x82500518;   // the running mode's record; its index first

float EdgeDistance(const uint8_t* base, uint32_t* running_mode) {
    const float aspect = dt_aspect::Wanted();
    if (aspect <= 0.0f || !g_hud_edges.load(std::memory_order_relaxed)) return 0.0f;
    const uint32_t mode = LoadU32(base, kModeRecord);
    if (mode >= 16 || base[kModeTable + mode * 12 + 8] == 0) return 0.0f;
    const uint32_t table_w = LoadU32(base, kModeTable + mode * 12);
    const uint32_t table_h = LoadU32(base, kModeTable + mode * 12 + 4);
    if (table_w == 0 || table_h == 0) return 0.0f;
    const uint32_t wide_w = static_cast<uint32_t>(std::lround(static_cast<double>(table_h) * aspect / 2.0)) * 2;
    if (wide_w <= table_w) return 0.0f;
    if (running_mode) *running_mode = mode;
    return (static_cast<float>(wide_w) - static_cast<float>(table_w)) * 0.5f;
}

// Which layer the sprites being queued belong to, on the thread that draws the 2D.
thread_local Side t_entity_side = Side::kNone;   // inside an Entity's own draw
thread_local uint32_t t_entity = 0;               // ... and which one draws
thread_local uint32_t t_slot_table = 0;          // inside the walk over the sprite slots

// The layer the sprite being queued belongs to, or empty.
std::string_view LayerBeingDrawn(const uint8_t* base) {
    if (t_slot_table != 0 && dt_guest_mem::Readable(t_slot_table, 17140)) {
        const uint32_t slot = LoadU32(base, t_slot_table + 17136);
        const uint32_t entity = slot < 252 ? EntityByKey(base, LoadU32(base, t_slot_table + slot * 68)) : 0;
        return entity != 0 ? LayerName(base, entity) : std::string_view();
    }
    return t_entity != 0 ? LayerName(base, t_entity) : std::string_view();
}

// Circuit Select on a picture narrower than 16:9. The 2D gives up the same strip at both sides there (96 of 1920 px at
// 16:10), and all of the game's 2D stays clear of it but one thing: the frame that blinks round the chosen course is wider
// than the course's plate and starts 85 px from the edge. So the outer two columns of that screen (plate, frame, map and
// number of laps) stand closer to the middle, by as much as brings the frame into the picture. Nothing changes its shape.
// Returns the pixels (of the mode the sprite is authored for) that this sprite moves to the right; 0 for all others.
float ColumnShift(const uint8_t* base, uint32_t sprite) {
    const float aspect = dt_aspect::Wanted();
    if (aspect <= 0.0f || aspect >= 16.0f / 9.0f) return 0.0f;
    constexpr uint32_t kQuadVtable = 0x82076E04;
    if (!dt_guest_mem::Readable(sprite, 252) || LoadU32(base, sprite) != kQuadVtable) return 0.0f;
    static uint32_t seen = 0xFFFFFFF0u;   // the last picture with that screen; only the thread that draws the 2D comes here
    const uint32_t picture = dt_fps_blend::FrameCount();
    const std::string_view name = LayerBeingDrawn(base);
    const bool plates = name.starts_with("circuit_select");
    if (plates) seen = picture;
    if (!plates && (picture - seen > 2 || (name != "map" && !name.starts_with("p_lap_bgn_") && !name.starts_with("p_lap_exp_")))) {
        return 0.0f;
    }
    const uint32_t from = LoadU32(base, sprite + 240);
    if (from >= 16) return 0.0f;
    const uint32_t from_w = LoadU32(base, kModeTable + from * 12), from_h = LoadU32(base, kModeTable + from * 12 + 4);
    if (from_w == 0 || from_h == 0) return 0.0f;
    const auto f = [&](uint32_t at) { return std::bit_cast<float>(LoadU32(base, sprite + at)); };
    // The sprite's middle: its size through the first row of its matrix, and its position.
    const float middle = f(188) + f(136) + 0.5f * (f(16) * f(124) + f(20) * f(128));
    const float width = static_cast<float>(from_w), scale = width / 1920.0f;
    constexpr float kFrameFromEdge = 85.0f, kClear = 6.0f;   // of 1920
    const float cut = 0.5f * (width - static_cast<float>(from_h) * aspect);
    const float shift = cut + (kClear - kFrameFromEdge) * scale;
    if (shift <= 0.0f) return 0.0f;
    return middle < width * 0.40f ? shift : middle > width * 0.60f ? -shift : 0.0f;
}

// When a right-hand HUD item was last queued (steady clock, ms): "the race HUD is on screen",
// for the map and radar projection.
std::atomic<int64_t> g_hud_seen_ms{0};

int64_t NowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

}  // namespace

namespace dt_aspect {

void SetHudPosition(std::string_view value) {
    const bool edges = value == "edges" || value == "edge" || value == "Edges";
    if (g_hud_edges.exchange(edges) != edges) {
        REXLOG_WARN("aspect: hud_position = {} -- the race HUD's side items {}", edges ? "edges" : "centre",
                    edges ? "go to the edges of a wide screen" : "stay in the 16:9 block in the middle");
    }
}

bool HudAtEdges() {
    return g_hud_edges.load();
}

}  // namespace dt_aspect

// sub_821257F8(entity): an Entity draws itself (every registered one, once a frame).
REX_HOOK_RAW(sub_821257F8) {
    const Side before = t_entity_side;
    const uint32_t outer = t_entity;
    t_entity = ctx.r3.u32;
    t_entity_side = g_hud_edges.load(std::memory_order_relaxed) && RaceHudUp(base)
                        ? SideOfLayer(LayerName(base, ctx.r3.u32))
                        : Side::kNone;
    __imp__sub_821257F8(ctx, base);
    t_entity_side = before;
    t_entity = outer;
}

// sub_821803E0(table): draw the sprite slots.
REX_HOOK_RAW(sub_821803E0) {
    {
        // DT_HUD_POSITION_AT=<seconds> (test runs): switch to `edges` that long after the program
        // started, so one run shows the same race before and after.
        static const char* at_env = std::getenv("DT_HUD_POSITION_AT");
        static bool switched = false;
        if (at_env && !switched &&
            std::chrono::duration<double>(std::chrono::steady_clock::now() - g_program_start).count() >= std::atof(at_env)) {
            switched = true;
            dt_aspect::SetHudPosition("edges");
        }
    }
    const uint32_t before = t_slot_table;
    t_slot_table = ctx.r3.u32;
    __imp__sub_821803E0(ctx, base);
    t_slot_table = before;
}

// sub_821E7B70(sprite, priority, layer, ...): put a sprite on the frame's draw list.
REX_HOOK_RAW(sub_821E7B70) {
    const uint32_t sprite = ctx.r3.u32;
    if (const float shift = ColumnShift(base, sprite); shift != 0.0f) {
        StoreF32(base, sprite + 188, std::bit_cast<float>(LoadU32(base, sprite + 188)) + shift);
    }
    Side side = t_entity_side;
    if (side == Side::kNone && t_slot_table != 0 && g_hud_edges.load(std::memory_order_relaxed) && RaceHudUp(base) &&
        dt_guest_mem::Readable(t_slot_table, 17140)) {
        const uint32_t slot = LoadU32(base, t_slot_table + 17136);
        if (slot < 252) {
            const uint32_t entity = EntityByKey(base, LoadU32(base, t_slot_table + slot * 68));
            if (entity != 0) side = SideOfLayer(LayerName(base, entity));
        }
    }
    uint32_t running = 0;
    const float distance = side == Side::kNone ? 0.0f : EdgeDistance(base, &running);
    if (distance > 0.0f && dt_guest_mem::Readable(sprite, 252)) {
        // Where each kind of sprite keeps its position and the mode it is authored for.
        constexpr uint32_t kQuadVtable = 0x82076E04;   // x at +188, mode at +240
        constexpr uint32_t kTextVtable = 0x82076E20;   // x at +108, mode at +164
        const uint32_t vtable = LoadU32(base, sprite);
        const uint32_t x_at = vtable == kQuadVtable ? 188u : vtable == kTextVtable ? 108u : 0u;
        const uint32_t mode_at = vtable == kQuadVtable ? 240u : 164u;
        if (x_at != 0) {
            const uint32_t from = LoadU32(base, sprite + mode_at);
            // In pixels of `from`: the conversion multiplies by width(running) / width(from).
            float in_from = distance;
            if (from < 16) {
                const uint32_t from_w = LoadU32(base, kModeTable + from * 12);
                const uint32_t run_w = LoadU32(base, kModeTable + running * 12);
                if (from_w != 0 && run_w != 0) in_from = distance * static_cast<float>(from_w) / static_cast<float>(run_w);
            }
            const float x = std::bit_cast<float>(LoadU32(base, sprite + x_at));
            StoreF32(base, sprite + x_at, x + (side == Side::kLeft ? -in_from : in_from));
            if (side == Side::kRight) g_hud_seen_ms.store(NowMs(), std::memory_order_relaxed);
            static std::atomic<bool> said{false};
            if (!said.exchange(true)) {
                REXLOG_WARN("aspect: hud_position = edges -- the race HUD's left items move {:.0f} px left and its right "
                            "items {:.0f} px right (pixels of mode {})", distance, distance, running);
            }
        } else {
            static std::atomic<bool> said{false};
            if (!said.exchange(true)) {
                REXLOG_WARN("aspect: hud_position = edges -- a HUD sprite of a kind not known here (vtable {:08X}) "
                            "stays where it is", vtable);
            }
        }
    }
    __imp__sub_821E7B70(ctx, base);
}

// The 2D layout object (the `view` of sub_821AE090 below; made once by sub_821ADF38) copies the
// screen's width and height out of the mode record when it is made (floats at +296 / +300) and
// works its scales and offsets out from them in sub_821AE418(this, f1, f2), which also keeps its
// two arguments at +268 / +272. So when the picture's shape changes while the game runs
// (OnGuestSwap, at the end of this file) the record is new but this object still has the old
// width, and the pieces it places (the traffic radar's panel, the course map) sit where the old
// screen's middle was. Here, on the way to the matrix that uses them: give it the new width and
// have the game's own function work the sizes out again.
//
// Guarded: the first time, the function is run with the OLD width and must give back exactly
// the numbers that are there; if it does not, +268 / +272 are not what they are taken for, the
// numbers are put back and the object is left alone for good (and the log says so).
std::atomic<uint32_t> g_shape_changes{0};   // times the shape changed while the game ran
void SyncLayoutToMode(PPCContext& ctx, uint8_t* base, uint32_t layout) {
    if (g_shape_changes.load(std::memory_order_relaxed) == 0) return;
    if (!dt_guest_mem::Readable(layout, 328) || !dt_guest_mem::Readable(kModeRecord, 28)) return;
    const float have = std::bit_cast<float>(LoadU32(base, layout + 296));
    const float want = static_cast<float>(LoadU32(base, kModeRecord + 4));
    const float height = static_cast<float>(LoadU32(base, kModeRecord + 8));
    if (have == want || std::bit_cast<float>(LoadU32(base, layout + 300)) != height) return;
    static std::atomic<int> state{0};   // 0 untried, 1 works, 2 does not
    if (state.load() == 2) return;
    static constexpr uint32_t kOut[] = {284, 288, 292, 304, 308, 312, 316};
    auto run = [&] {
        PPCContext c = ctx;
        c.r3.u64 = layout;
        c.f1.f64 = static_cast<double>(std::bit_cast<float>(LoadU32(base, layout + 268)));
        c.f2.f64 = static_cast<double>(std::bit_cast<float>(LoadU32(base, layout + 272)));
        sub_821AE418(c, base);
    };
    if (state.load() == 0) {
        uint32_t before[std::size(kOut)];
        for (size_t i = 0; i < std::size(kOut); ++i) before[i] = LoadU32(base, layout + kOut[i]);
        run();
        bool same = true;
        for (size_t i = 0; i < std::size(kOut); ++i) same = same && before[i] == LoadU32(base, layout + kOut[i]);
        if (!same) {
            for (size_t i = 0; i < std::size(kOut); ++i) {
                const uint32_t be = std::byteswap(before[i]);
                std::memcpy(base + layout + kOut[i], &be, 4);
            }
            state.store(2);
            REXLOG_WARN("aspect: the 2D layout object {:08X} does not give its own sizes back when asked "
                        "again; it keeps the width it was made with ({:.0f})", layout, have);
            return;
        }
        state.store(1);
    }
    StoreF32(base, layout + 296, want);
    run();
    REXLOG_WARN("aspect: 2D layout object {:08X}: width {:.0f} -> {:.0f}, sizes worked out again", layout, have, want);
}

// sub_821AE090(out matrix, view, window 0..3): the projection of one of the arcade's four 2D
// "windows". In a race these draw the course map and the cars on the traffic radar. The matrix
// is a perspective one: clip x = x * (float at +0) + z * (float at +8) and w = z, so the float at
// +8 is where the window's middle is on the screen, in units of half the screen's width, plus
// to the right. (dev: DT_HUD_EDGE_LOG=1 lists the first 40 matrices built.)
REX_HOOK_RAW(sub_821AE090) {
    const uint32_t out = ctx.r3.u32;
    const uint32_t window = ctx.r5.u32;
    SyncLayoutToMode(ctx, base, ctx.r4.u32);
    __imp__sub_821AE090(ctx, base);
    static const char* log_env = std::getenv("DT_HUD_EDGE_LOG");
    static std::atomic<int> logged{0};
    static std::atomic<uint32_t> last_key{0};
    uint32_t running = 0;
    const float distance = EdgeDistance(base, &running);
    const bool hud_on = NowMs() - g_hud_seen_ms.load(std::memory_order_relaxed) < 250;
    const uint32_t key = dt_guest_mem::Readable(out, 64)
                             ? (window << 28) ^ (LoadU32(base, out + 8) >> 8) ^ (LoadU32(base, out + 24) << 4) ^ (hud_on ? 1u : 0u)
                             : 0u;
    if (log_env && logged.load() < 200 && key != 0 && last_key.exchange(key) != key) {
        logged.fetch_add(1);
        REXLOG_WARN("aspect: window projection {} m0={:.4f} m8={:.4f} m20={:.4f} m24={:.4f} hud_on={} distance={:.0f} from{}",
                    window, std::bit_cast<float>(LoadU32(base, out)), std::bit_cast<float>(LoadU32(base, out + 8)),
                    std::bit_cast<float>(LoadU32(base, out + 20)), std::bit_cast<float>(LoadU32(base, out + 24)), hud_on,
                    distance, GuestCallers(ctx.r1.u32, base, 5));
    }
    // Window 0 is the main view (the 3D scene): never moved. dev: DT_HUD_EDGE_WINDOWS=<bit mask>.
    static const uint32_t windows = [] {
        const char* v = std::getenv("DT_HUD_EDGE_WINDOWS");
        return v && *v ? static_cast<uint32_t>(std::strtoul(v, nullptr, 0)) : 0xEu;
    }();
    if (distance <= 0.0f || !hud_on || window > 3 || ((windows >> window) & 1u) == 0 || !dt_guest_mem::Readable(out, 64)) {
        return;
    }
    const uint32_t table_w = LoadU32(base, kModeTable + running * 12);
    const float wide_w = static_cast<float>(table_w) + 2.0f * distance;
    // `distance` px to the right on a screen `wide_w` px wide, in units of half its width.
    const float m8 = std::bit_cast<float>(LoadU32(base, out + 8));
    StoreF32(base, out + 8, m8 + 2.0f * distance / wide_w);
}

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
//
// What the position set here is, found 2026-12-10: each piece is an animation layer ("stage_bg")
// that draws five quads, a flat one over the whole 4096x2048 and four 1024x1024 picture tiles
// along its top. The position goes into the layer's matrix; the quads themselves have origin
// 0,0, and that origin is moved to the middle of the wide screen when the quad is drawn (the
// conversion hook below, like every other quad). So the position set here must NOT be moved to
// the middle as well. Until v1.2.3 it was (this routine's conversion was in that hook's list of
// places where a position is drawn), and the whole sky sat that distance too far right: 320 px
// at 21:9, 960 px at 32:9. Whenever the left piece began less than that far left of the screen,
// the left of the screen had no sky. It showed as a black block only while the sky was turning:
// with the sky standing still the renderer's "continue a panel to the screen's edge" (dt_plume,
// FillWideSides) took the first tile for a menu panel and laid a mirrored copy of it over the
// hole.
//
// Mirror mode, found 2026-12-27: there the game's four layers are drawn mirrored, so a piece at x covers [x - 4096, x], x runs
// the other way with the heading, and pieces 2 and 0 are at x + 4096. What has to start at or before the screen's left edge is
// then what ends at x: x at or right of that edge. Until v1.3.0 the pair was placed as in the usual mode here too, a whole
// period too far left, and the right of a wide or narrow (16:10) screen had no sky for part of a lap.
//
// Where the pieces are is kept for that renderer code, so it leaves the sky alone (IsSkyQuad).
namespace {

struct SkyPiece {
    float left = 0.0f, top = 0.0f;     // on the wide screen, in the pixels its quads are drawn in
    float width = 0.0f, height = 0.0f;
    int64_t placed_ms = 0;
};
std::mutex g_sky_mutex;
SkyPiece g_sky_pieces[4];
thread_local int t_sky_piece = -1;   // the piece being placed, inside sub_821E7E10
thread_local bool t_sky_mirrored = false;

// The game's own question (sub_82142400): is this race in mirror mode?
bool MirrorMode(const PPCContext& ctx, uint8_t* base) {
    PPCContext c = ctx;
    sub_82142400(c, base);
    return (c.r3.u32 & 0xFF) != 0;
}

}  // namespace

namespace dt_aspect {

bool IsSkyQuad(float x0, float y0, float x1, float y1) {
    const int64_t now = NowMs();
    std::lock_guard<std::mutex> lock(g_sky_mutex);
    for (const SkyPiece& piece : g_sky_pieces) {
        if (piece.width <= 0.0f || now - piece.placed_ms > 500) continue;
        if (x0 < piece.left - 1.0f || x1 > piece.left + piece.width + 1.0f || y0 < piece.top - 1.0f ||
            y1 > piece.top + piece.height + 1.0f) {
            continue;
        }
        // On the piece's grid of tiles (an eighth of its width: half a tile), both ends.
        const float grid = piece.width / 8.0f;
        const auto on_grid = [grid](float d) { return std::fabs(d - std::round(d / grid) * grid) < 0.75f; };
        if (on_grid(x0 - piece.left) && on_grid(x1 - piece.left) && on_grid(y0 - piece.top)) return true;
    }
    return false;
}

}  // namespace dt_aspect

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
        t_sky_mirrored = MirrorMode(ctx, base);
        int32_t from_left = ctx.r5.s32 % kPeriod;
        if (t_sky_mirrored) {
            if (from_left < 0) from_left += kPeriod;   // now in [0, 4096): ends at or after the left edge
        } else if (from_left > 0) {
            from_left -= kPeriod;   // now in (-4096, 0]: starts at or before the left edge
        }
        // dev: DT_SKY_FORCE=<n> puts the left piece n pixels (of mode 12; 0 or below covers the
        // screen, above 0 leaves a gap that wide) from the screen's left edge whatever the
        // heading. DT_SKY_LOG=1 lists a placement now and then, DT_SKY_LOG=<n> four in every n.
        static const char* force = std::getenv("DT_SKY_FORCE");
        if (force && *force) from_left = std::atoi(force);
        static const char* log = std::getenv("DT_SKY_LOG");
        static const uint32_t every = log && std::atoi(log) > 4 ? static_cast<uint32_t>(std::atoi(log)) : 240u;
        static std::atomic<uint32_t> calls{0};
        if (log && (calls.fetch_add(1) % every) < 4) {
            REXLOG_WARN("aspect: sky piece {} x_in={} y={} -> {} px of mode 12 from the screen's left edge{}", ctx.r4.u32,
                        ctx.r5.s32, ctx.r6.s32, from_left + ((ctx.r4.u32 & 1u) == 0 ? kPeriod : 0), t_sky_mirrored ? " (mirrored: its right end)" : "");
        }
        int32_t x = from_left - extra;
        if ((ctx.r4.u32 & 1u) == 0) {
            x += kPeriod;           // the partner continues to the right
        }
        ctx.r5.s64 = x;
        t_sky_piece = ctx.r4.u32 < 4 ? static_cast<int>(ctx.r4.u32) : -1;
    }
    __imp__sub_821E7E10(ctx, base);
    t_sky_piece = -1;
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
        // dev: DT_ASPECT_LOG=<seconds> also lists 1500 conversions in a row from that time on
        static const double burst_at = log ? std::atof(std::getenv("DT_ASPECT_LOG")) : 0.0;
        static const auto t0 = std::chrono::steady_clock::now();
        static std::atomic<int> burst{0};
        if (log && burst_at > 1.0 && out && burst.load() < 1500 &&
            std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() >= burst_at &&
            dt_guest_mem::Readable(in, 8) && dt_guest_mem::Readable(out, 8)) {
            auto f = [&](uint32_t ea) {
                uint32_t v; std::memcpy(&v, base + ea, 4);
                return std::bit_cast<float>(std::byteswap(v));
            };
            const std::string trace = GuestCallers(ctx.r1.u32, base, 9);
            REXLOG_WARN("aspect: #{} lr={:08X} {}->{} in=({:.1f},{:.1f}) out=({:.1f},{:.1f}) in_ea={:08X} out_ea={:08X} from{}",
                        burst.fetch_add(1), lr, from, to, f(in), f(in + 4), f(out), f(out + 4), in, out, trace);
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
        // The 2D half of the frame-rate mode (refresh_rate above 60): on whenever that mode is
        // on, off with it; DT_HUD_BLEND=0 turns it off alone (until v1.2.2 it was a test switch,
        // DT_HUD_BLEND=1). The 3D scene is drawn part of the way between two game steps, but a 2D item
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
        static const bool hud_blend_allowed = [] {
            const char* v = std::getenv("DT_HUD_BLEND");
            return v == nullptr || *v != '0';
        }();
        // The setting can change while the game runs (the F4 overlay's Frame rate row).
        const bool hud_blend = hud_blend_allowed && dt_fps_blend::Rate() > 60;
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
    //
    // and NOT in the passes that feed those:
    //
    //   sub_821803E0, sub_8218A9F8, sub_8217E098  layout item -> position (then drawn as a quad)
    //   sub_82125448, sub_821257F8                a sprite building its matrix
    //   sub_821E7988                              the full-screen rectangle, already widened
    //   sub_821E7E10                              the sky: a layer's position, always 12 -> 13; its
    //                                             quads are then drawn through sub_821E5598 (until
    //                                             v1.2.3 this one was shifted too, and the sky sat
    //                                             that far to the right: see sub_821E7E10 above)
    const bool draws = lr == 0x821E55F8 || lr == 0x821E4F88 || lr == 0x821E61F0;
    const bool places_sky = lr == 0x821E7E90 && t_sky_piece >= 0;
    static const bool off = [] {
        const char* v = std::getenv("DT_ASPECT_HUD");   // dev: "left" keeps the uncorrected placement
        return v && *v == 'l';
    }();
    if (off || (!draws && !places_sky)) {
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
    if (places_sky) {
        // Not moved (see above); only noted, for IsSkyQuad: where this piece's quads will be
        // drawn, which is this position plus the shift their own origin gets, and how large the
        // piece (4096x2048 in pixels of `from`) is there.
        std::memcpy(&be, base + kModeTable + from * 12, 4);
        const uint32_t from_w = std::byteswap(be);
        if (from_w == 0) return;
        const float scale = static_cast<float>(table_w) / static_cast<float>(from_w);
        std::memcpy(&be, base + out, 4);
        const float placed_x = std::bit_cast<float>(std::byteswap(be));
        std::memcpy(&be, base + out + 4, 4);
        const float placed_y = std::bit_cast<float>(std::byteswap(be));
        std::lock_guard<std::mutex> lock(g_sky_mutex);
        const float left = placed_x + shift - (t_sky_mirrored ? 4096.0f * scale : 0.0f);
        g_sky_pieces[t_sky_piece] = SkyPiece{left, placed_y, 4096.0f * scale, 2048.0f * scale, NowMs()};
        return;
    }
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

// ── The picture's shape while the game runs ──────────────────────────────────
// The game keeps the running mode's record at kModeRecord (and a copy 32 bytes on) and reads
// width, height and aspect from there. Rewriting them between two frames is how the shape
// changes without a restart; what picks the change up by itself and what does not is noted at
// OnGuestSwap's caller in the changelog, because it was found by trying.
namespace dt_aspect {

namespace {

void RewriteModeRecord(uint8_t* base, uint32_t ea, float aspect) {
    if (!dt_guest_mem::Readable(ea, 28)) return;
    const uint32_t mode = LoadU32(base, ea);
    const uint32_t height = LoadU32(base, ea + 8);
    if (mode >= 16 || base[ea + 24] == 0 || height == 0 || height > 8192) return;
    const uint32_t width = aspect > 0.0f
        ? static_cast<uint32_t>(std::lround(static_cast<double>(height) * aspect / 2.0)) * 2
        : LoadU32(base, kModeTable + mode * 12);
    const uint32_t be_width = std::byteswap(width);
    std::memcpy(base + ea + 4, &be_width, 4);
    const uint64_t be_aspect = std::byteswap(std::bit_cast<uint64_t>(static_cast<double>(width) / height));
    std::memcpy(base + ea + 16, &be_aspect, 8);
}

}  // namespace

bool RaceHudIsUp() { return g_race_hud_up.load(std::memory_order_relaxed); }

void OnGuestSwap(uint8_t* base) {
    // (The Swap comes from the thread that draws the 2D, which is the one RaceHudUp keeps its
    // once-a-picture answer for.)
    g_race_hud_up.store(RaceHudUp(base), std::memory_order_relaxed);
    float now = Wanted();
    float want = now;
    // dev: DT_ASPECT_SCRIPT="40=21:9,60=16:9" changes the shape at those seconds.
    static const char* script = std::getenv("DT_ASPECT_SCRIPT");
    if (script != nullptr && *script != 0) {
        static const auto t0 = std::chrono::steady_clock::now();
        const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        static size_t done = 0;
        size_t index = 0;
        for (const char* p = script; p != nullptr && *p != 0; ++index) {
            char* end = nullptr;
            const double at = std::strtod(p, &end);
            if (end == p || *end != '=') break;
            const char* comma = std::strchr(end, ',');
            if (t >= at && index >= done) {
                done = index + 1;
                const char* value = end + 1;
                want = Parse(comma != nullptr ? std::string(value, static_cast<size_t>(comma - value))
                                              : std::string(value),
                             "DT_ASPECT_SCRIPT");
            }
            p = comma != nullptr ? comma + 1 : nullptr;
        }
    }
    // A setting picked on the F4 screen.
    {
        std::lock_guard<std::mutex> lock(g_live_mutex);
        if (g_live_pending) {
            g_live_pending = false;
            g_follows_window.store(g_live_text == "auto" || g_live_text == "Auto" || g_live_text == "AUTO");
            want = Parse(g_live_text, "the settings screen");
        }
    }
    // `auto` follows the window: once its size has stood still for four Swaps (a window being
    // dragged changes every frame), the picture takes its shape. Fewer Swaps than the renderer
    // waits before it rebuilds its frame target (six), so the target is rebuilt once, at the
    // new shape, and not once for the window and again for the shape.
    if (g_follows_window.load()) {
        static uint32_t seen_w = 0, seen_h = 0, still = 0;
        const uint32_t w = g_window_w.load();
        const uint32_t h = g_window_h.load();
        if (w != seen_w || h != seen_h) {
            seen_w = w;
            seen_h = h;
            still = 0;
        } else if (still < 1000) {
            ++still;
        }
        if (still == 4) want = ShapeOfWindow(w, h);
    }
    if (want == now) return;
    g_shape_changes.fetch_add(1);
    g_wanted.store(want);
    RewriteModeRecord(base, kModeRecord, want);
    RewriteModeRecord(base, kModeRecord + 32, want);
    REXLOG_WARN("aspect: the picture's shape changes while the game runs: {:.4f}:1 -> {:.4f}:1 (0 = 16:9); "
                "the running mode's record is now {}x{}", now, want, LoadU32(base, kModeRecord + 4),
                LoadU32(base, kModeRecord + 8));
}

}  // namespace dt_aspect
