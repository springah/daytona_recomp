// Daytona USA -- local network play: the game's own system link mode.
//
// The game has a complete system link (local network) mode that nothing in it switches on: one byte
// of the race settings, which its menu clears. With [Network] lan = on (the SDK's setting `net_lan`,
// rex/system/lan.h) this file sets that byte, answers yes where the Multiplayer menu asks about Xbox
// LIVE, and has every packet checked before the game reads it (dt_lan_check.h). Off, which is the
// default, every hook here passes the call on and does nothing else.

#include "daytona_init.h"
#include "dt_guest_mem.h"
#include "dt_lan.h"
#include "dt_lan_check.h"

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/system/lan.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>
#include <utility>

namespace lan = rex::system::lan;

namespace {

constexpr uint32_t kTitleId = 0x58410B1D;
std::string g_version;

// ── Who may move which car (dt_lan_check::MayMove) ──────────────────────────
// The session (r3 of the game's functions) has the order of the race at +2788, how many, and their
// ids from +2792; and at +1360 a list of who is here, oneself first: id at +72, address at +12.
constexpr uint32_t kSession = 0x82B31D08u;
thread_local const uint8_t* t_reading = nullptr;   // the game's memory, while it reads car packets (sub_82207A30)

dt_lan_check::Race RaceNow(const uint8_t* base) {
    dt_lan_check::Race race;
    race.players = std::min(REX_LOAD_U32(kSession + 2788), 9u);
    for (uint32_t i = 0; i < 8; ++i) race.order[i] = REX_LOAD_U32(kSession + 2792 + 4 * i);
    const uint32_t head = REX_LOAD_U32(kSession + 1360);
    if (!dt_guest_mem::Readable(head, 4)) return race;
    for (uint32_t node = REX_LOAD_U32(head); node != head && race.here_count < 8 && dt_guest_mem::Readable(node, 76);
         node = REX_LOAD_U32(node)) {
        race.here[race.here_count++] = {REX_LOAD_U32(node + 72), REX_LOAD_U32(node + 12)};
    }
    return race;
}

// A join sent again by somebody who recorded it (dt_lan_check::Joins).
bool IsNewJoin(uint32_t from, const uint8_t* data, size_t size) {
    static std::mutex mutex;   // (a waiting receive ends on a thread of the SDK's)
    static dt_lan_check::Joins joins;
    const std::lock_guard<std::mutex> lock(mutex);
    return joins.Take(data, size, from,
                      std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count());
}

// The SDK asks this for every packet before the game gets it. Port 1001 is the reliable layer, a
// library that does not check all of its lengths: see sub_82470570 below. What it carries is checked
// in sub_8219CBF8.
bool PacketIsWhole(uint16_t port, uint32_t from, const uint8_t* data, size_t size) {
    switch (port) {
        case 1000: return t_reading != nullptr && dt_lan_check::CarPacket(data, size) &&
                          dt_lan_check::MayMove(RaceNow(t_reading), data[2], from);
        case 1001: return IsNewJoin(from, data, size);
        case 1002: return dt_lan_check::SearchPacket(data, size);
        default: return false;
    }
}

}  // namespace

void dt_lan::SetUp(const char* version) {
    g_version = version;
    unsigned a = 0, b = 0, c = 0;
    std::sscanf(version, "%u.%u.%u", &a, &b, &c);
    lan::SetBuild({kTitleId, a * 1000000 + b * 1000 + c});
    lan::SetFilter(PacketIsWhole);
}

std::string dt_lan::Now() {
    if (const auto play = lan::Current()) return "On, " + lan::AddressText(play->address);
    const std::string problem = lan::Problem();
    return problem.empty() ? "Off" : problem;
}

std::string dt_lan::TakeRefusal() {
    const auto other = lan::TakeOtherVersion();
    if (!other) return {};
    static uint32_t said = 0;   // (it comes again every second)
    if (std::exchange(said, other->version) != other->version) {
        REXLOG_WARN("network play: {} runs version {}, this is {}", lan::AddressText(other->address),
                    lan::VersionText(other->version), g_version);
    }
    return fmt::format("{} has version {}, you have {}. Both need the same one to race.",
                       lan::AddressText(other->address), lan::VersionText(other->version), g_version);
}

// ── What another player's messages make the game do ──────────────────────────
// Every message from another machine becomes an object here (r3 the bytes, r4 how many, r5 where to
// put the object), whichever way it came. One that is not whole is answered as the game answers an
// unknown kind: -1, and no object.
REX_HOOK_RAW(sub_8219CBF8) {
    const uint32_t size = ctx.r4.u32, out = ctx.r5.u32;
    const bool host_answers = static_cast<uint32_t>(ctx.lr) == 0x822057DC;   // in sub_822053D8: we may join
    if (lan::Enabled()) {
        const uint8_t* const data =
            size > 0 && size <= 4096 ? dt_guest_mem::Resolve(base, ctx.r3.u32, size) : nullptr;
        if (data == nullptr || !dt_lan_check::Message(data, size, host_answers)) {
            lan::Log("dropped a message of {} bytes, kind {}: not whole", size, data != nullptr ? data[0] : -1);
            REX_STORE_U32(out, 0);
            ctx.r3.s64 = -1;
            return;
        }
    }
    __imp__sub_8219CBF8(ctx, base);
}

// The reliable layer (the library on UDP 1001) takes a packet of a connected machine apart here: r3 the
// connection, r4 the packet, whose parts it lists from +52 on, 24 bytes each with the kind at +15, and
// counts at +828. 0 drops the packet. A kind 3 begins a message sent in several parts. The library makes
// room for the length that part names and copies the others in without a look at how much is left, so a
// wrong one writes past the end. The game never sends one: it splits what is longer than 1220 bytes, and
// its longest message, the list of eight players, has 891.
REX_HOOK_RAW(sub_82470570) {
    const uint32_t packet = ctx.r4.u32;
    __imp__sub_82470570(ctx, base);
    if (!lan::Enabled() || ctx.r3.u32 == 0) return;
    const uint32_t parts = std::min(REX_LOAD_U16(packet + 828), uint16_t(32));
    for (uint32_t i = 0; i < parts; ++i) {
        if (REX_LOAD_U8(packet + 52 + 24 * i + 15) != 3) continue;
        lan::Log("dropped a packet of the reliable layer: it begins a message in several parts");
        ctx.r3.u64 = 0;
        return;
    }
}

REX_HOOK_RAW(sub_82207A30) {   // reads the car packets
    t_reading = base;
    __imp__sub_82207A30(ctx, base);
    t_reading = nullptr;
}

// A car's state on its way into the table, whichever way it came: r4 its event, the player first.
REX_HOOK_RAW(sub_821E9C00) {
    if (lan::Enabled() && dt_guest_mem::Readable(ctx.r4.u32, 8)) {
        const uint32_t player = REX_LOAD_U8(ctx.r4.u32);
        if (player != 0 && !dt_lan_check::MayMove(RaceNow(base), player, 0)) {
            lan::Log("dropped a car's state: player {} is not another one in this race", player);
            return;
        }
        // (The event: the player, the length at +2, the state's address at +4. Its form was checked.)
        const uint32_t state = REX_LOAD_U32(ctx.r4.u32 + 4), clock = REX_LOAD_U32(0x82B3CB00u + 12);
        if (player != 0 && dt_guest_mem::Readable(state, 72) && !dt_lan_check::InTime(base + state, clock)) {
            lan::Log("dropped a car's state: from the future");
            return;
        }
    }
    __imp__sub_821E9C00(ctx, base);
}

// ── The clock the other cars are moved by ────────────────────────────────────
// Between its packets, fifteen a second, the game drives another player's car itself: every step it
// takes the car as it was at the packet's time stamp and runs it forward by the packet's age, in
// whole steps. (sub_821BAA20; sixty steps are kept for it.) Age and length of a step come from two
// clocks, read once a step in sub_821BA088: the time, and the time between the last two
// pictures. On the console both follow the screen: a step is a picture, 16 or 17 ms.
// Here a step does not come at an even beat (at 90 pictures a second 11 and 22 ms by turns), and a
// picture is shorter than a step above 60, so the car was a step too far one time and too short the
// next. So these two get the clock of the console: every step one sixtieth of a second after the last,
// kept to the real time slowly. The time stamp and the step length in our own packets come from
// these two as well; the form of a packet stays the same.
namespace {
thread_local bool t_in_net_step = false;   // (the swap callback asks for the time too, on a thread of its own)
double g_net_clock = 0.0;   // microseconds, as sub_821F17E0 counts
}  // namespace

REX_HOOK_RAW(sub_821F17E0) {   // the time in microseconds, r3 64-bit
    __imp__sub_821F17E0(ctx, base);
    if (!t_in_net_step) return;
    constexpr double kStep = 1000000.0 / 60.0;
    const double now = static_cast<double>(ctx.r3.u64);
    g_net_clock += kStep;
    const double off = now - g_net_clock;
    if (std::abs(off) > 250000.0) g_net_clock = now;   // the first one, or a long stop
    else g_net_clock += off * 0.02;
    ctx.r3.u64 = static_cast<uint64_t>(g_net_clock);
}
REX_HOOK_RAW(sub_821304A0) {   // the length of a step in microseconds, to *r3
    const uint32_t out = ctx.r3.u32;
    __imp__sub_821304A0(ctx, base);
    if (!t_in_net_step) return;
    REX_STORE_U32(out, 16667);
    ctx.r3.u64 = 1;
}
REX_HOOK_RAW(sub_821BA088) {   // once a step
    t_in_net_step = lan::Enabled();
    __imp__sub_821BA088(ctx, base);
    t_in_net_step = false;
}

// ── The menu's questions about Xbox LIVE ─────────────────────────────────────
// Yes, but only where the multiplayer menu itself asks (the return address says who
// does): the ranking tables ask the same functions, and a yes there would start
// calls to a service that is gone.

// "Is this profile LIVE enabled?"
REX_HOOK_RAW(sub_821F19A8) {
    const uint32_t from = static_cast<uint32_t>(ctx.lr);
    __imp__sub_821F19A8(ctx, base);
    if (lan::Enabled() && from == 0x821A45C8) ctx.r3.u64 = 1;
}

// "Is it connected to LIVE?"
REX_HOOK_RAW(sub_821F19F8) {
    const uint32_t from = static_cast<uint32_t>(ctx.lr);
    __imp__sub_821F19F8(ctx, base);
    if (lan::Enabled() && (from == 0x821A45E0 || from == 0x821A11E4 || from == 0x8219F484)) {
        ctx.r3.u64 = 1;
    }
}

// "May this profile play in multiplayer?" The SDK says yes to the privilege, but the game asks for a
// LIVE profile first.
REX_HOOK_RAW(sub_821F1A90) {
    const uint32_t from = static_cast<uint32_t>(ctx.lr);
    __imp__sub_821F1A90(ctx, base);
    if (lan::Enabled() && from == 0x821A4600) ctx.r3.u64 = 1;
}

// ── The system link byte ─────────────────────────────────────────────────────
// The menu fills the race settings (r4) for the entry chosen. +33 is "system link",
// which it clears; the session keeps a copy at +2881.
REX_HOOK_RAW(sub_821A1E38) {
    const uint32_t settings = ctx.r4.u32;
    __imp__sub_821A1E38(ctx, base);
    if (lan::Enabled()) REX_STORE_U8(settings + 33, 1);
}

// ── The session's states, for the log ────────────────────────────────────────
REX_HOOK_RAW(sub_82209CA8) {
    if (!lan::LogOn()) return __imp__sub_82209CA8(ctx, base);
    static constexpr const char* kNames[] = {"opening", "ending", "creating", "host lobby", "searching",
                                             "connecting", "joined", "closing"};
    const uint32_t session = ctx.r3.u32, state = ctx.r4.u32, from = static_cast<uint32_t>(ctx.lr);
    lan::Log("session {:08X}: state {} ({}), set from {:08X}, reason {}, phase {}", session, state,
             state < 8 ? kNames[state] : "?", from, REX_LOAD_U32(session + 780), REX_LOAD_U32(session + 1156));
    if (state == 1) {
        std::string text;
        for (uint32_t i = 0; i < 200; ++i) {
            const uint32_t c = REX_LOAD_U16(session + 268 + i * 2);
            if (!c) break;
            text += c < 0x80 ? char(c) : '?';
        }
        lan::Log("  the game's own words: \"{}\"", text);
    }
    __imp__sub_82209CA8(ctx, base);
}

// ── Pacing, for the log ──────────────────────────────────────────────────────
void dt_lan::NotePicture() {
    if (!lan::LogOn()) return;
    using clock = std::chrono::steady_clock;
    static clock::time_point last{}, since{};
    static int pictures = 0, late = 0;
    static double longest = 0.0;
    const clock::time_point now = clock::now();
    if (last == clock::time_point{}) {
        last = since = now;
        return;
    }
    const double gap = std::chrono::duration<double, std::milli>(now - last).count();
    last = now;
    ++pictures;
    late += gap > 25.0;
    longest = std::max(longest, gap);
    const double seconds = std::chrono::duration<double>(now - since).count();
    if (seconds < 5.0) return;
    lan::Log("PACING {:.1f} pictures a second, longest gap {:.1f} ms, {} gaps over 25 ms", pictures / seconds,
             longest, late);
    since = now;
    pictures = late = 0;
    longest = 0.0;
}
