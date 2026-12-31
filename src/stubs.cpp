// Daytona USA (XBLA) -- Game-specific Xbox 360 API stubs
// These override or supplement the ReXGlue SDK's built-in kernel stubs.

#include "daytona_init.h"
#include "daytona_debug.h"
#include "daytona_symbols.h"
#include "dt_d3d9_trace.h"
#include "dt_frame_probe.h"
#include "dt_game_files.h"
#include "dt_guest_mem.h"
#include "dt_menu_music.h"
#include "dt_shader_dump.h"
#include "dt_aspect.h"
#include "dt_plume.h"
#include "dt_shader_patchtest.h"
#include <rex/hook.h>
#include <rex/chrono/clock.h>
#include <rex/logging.h>
#include <rex/process_exit.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xtypes.h>
#include <rex/thread.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <cstdio>
#include <cstdlib>
#include <string>

#include <fmt/format.h>

// Return a zero result from a stub (r3 = 0)
#define DT_STUB_RETURN(name, val) \
    extern "C" REX_FUNC(name) { (void)base; ctx.r3.u64 = (val); }

#define DT_STUB(name) DT_STUB_RETURN(name, 0)

// ── XUI / Overlay blades (no Xbox Live) ──────────────────────────────────────
// Wrappers: UiShowFriends, UiShowAchievements, UiShowMarketplace, UiShowGamerCard
//
// These are NOT no-ops, and the difference is the whole point. A blade stub that
// returns SUCCESS and does nothing FREEZES the menu that opened it: the title
// takes success to mean the blade is up, and then waits to be told it closed --
// XN_SYS_UI (0x9) going false, read through the title's game-logic
// XNotifyGetNext poll. Nothing sends it, and the menu never comes back. That is
// exactly what Achievements did, and every one of these had the same shape.
//
// A stub reporting success without doing the job is worse than one that fails,
// because failure is something the title knows how to handle.
//
// The SDK implements MessageBox, Keyboard, DeviceSelector and (since November
// 2026) the Achievements list -- none of the others -- but it has the shape, in xeXamDispatchDialog: broadcast XN_SYS_UI =
// true, run the dialog, delay, broadcast false. With no dialog to show, this is
// that sequence with the middle removed: the blade opens and closes at once.
namespace {
}  // namespace
extern std::atomic<bool> g_dt_overlay_notice_up;   // main.cpp
extern std::mutex g_dt_overlay_notice_mutex;       // main.cpp
namespace {
void DtBladeOpenClose(const char* name, std::atomic<uint32_t>& calls) {
    if (calls.fetch_add(1, std::memory_order_relaxed) == 0) {
        REXLOG_WARN("{}: this port has no such blade -- reporting it opened and closed "
                    "immediately, so the title does not wait for one", name);
    }
    REX_KERNEL_STATE()->BroadcastNotification(0x9, true);
    // The delay is the SDK's, and its reason is worth keeping: a title may not
    // create its notification listener until after the call returns, and a
    // `false` broadcast too early is one nobody is listening for -- which is the
    // same freeze by a different route.
    rex::thread::Sleep(std::chrono::milliseconds(100));
    // One of the port's own screens may be up over a race, with the game paused
    // for it (main.cpp, NoteOverlayScreen): this "closed" must not let the race
    // run on behind it, so the game is then told again that a screen is up.
    // Under the port's mutex, so that its own "gone" cannot fall between the
    // two notices here and leave the last word "up".
    std::lock_guard<std::mutex> lock(g_dt_overlay_notice_mutex);
    REX_KERNEL_STATE()->BroadcastNotification(0x9, false);
    if (g_dt_overlay_notice_up.load(std::memory_order_acquire)) {
        REX_KERNEL_STATE()->BroadcastNotification(0x9, true);
    }
}
}  // namespace

#define DT_STUB_BLADE(name)                       \
    extern "C" REX_FUNC(name) {                   \
        (void)base;                               \
        static std::atomic<uint32_t> calls{0};    \
        DtBladeOpenClose(#name, calls);           \
        ctx.r3.u64 = 0;                           \
    }

// XamShowAchievementsUI had a stand-in here from August 2026 (it froze the Main
// Menu then). It is the SDK's own now: the game's Achievements entry opens the
// SDK's list, read from the player's own game files, and the SDK sends the
// "closed" notice when the list is dismissed (xam_ui.cpp).
DT_STUB_BLADE(__imp__XamShowMarketplaceUI)
DT_STUB_BLADE(__imp__XamShowFriendsUI)
// The game has wrappers for these three as well (daytona_symbols.h, the
// UiShow* table). Without an override here they resolve to the SDK's
// REX_EXPORT_STUB -- success with no notification, the Achievements freeze by
// another name -- for any menu path that reaches them.
DT_STUB_BLADE(__imp__XamShowQuickChatUI)
DT_STUB_BLADE(__imp__XamShowPlayerReviewUI)
DT_STUB_BLADE(__imp__XamShowGameInviteUI)

// ── Network stubs (offline — XNetConnect/GetConnectStatus no-op) ─────────────
// Wrappers: NetXNetConnect, NetGetConnectStatus
DT_STUB(__imp__NetDll_XNetConnect)
DT_STUB(__imp__NetDll_XNetGetConnectStatus)

// ── Leaderboard / Achievement stubs (no Xbox Live) ───────────────────────────
// Only calls the game imports get a stand-in here (the import list is
// generated/default/daytona_init.h). XUserWriteAchievements and the two
// XUserCreateStatsEnumeratorBy* calls used to have one and were never called:
// the game unlocks achievements through an XGI message (0xB0008), which the
// SDK answers. This one is a blade, despite sitting with the leaderboard calls.
DT_STUB_BLADE(__imp__XamShowGamerCardUIForXUID)

// ── Kernel I/O stubs (device driver path unused on PC) ───────────────────────
DT_STUB(__imp__IoCheckShareAccess)
DT_STUB(__imp__IoCompleteRequest)
DT_STUB(__imp__IoDeleteDevice)
DT_STUB(__imp__IoInvalidDeviceRequest)
DT_STUB(__imp__IoRemoveShareAccess)
DT_STUB(__imp__IoSetShareAccess)

// ── Kernel Object Manager stubs ───────────────────────────────────────────────
DT_STUB(__imp__ObIsTitleObject)
DT_STUB(__imp__ObReferenceObject)

namespace {

bool ShouldLog(uint32_t count) {
    return count <= 16 || (count % 1000) == 0;
}

// DT_TRACE_BOOT gates the boot-wedge instruments: the XPS command-buffer
// player/end dumps, the ring-space wait loggers, the present-wait logger, the
// ring-cursor/fence dump, the ISR source-1 dump and the KickOff dump.
//
// Those exist to diagnose ONE question -- why the boot present never retired --
// and that question is answered. They are dead weight now, and two of them are
// actively harmful by default:
//
//   * they read guest memory at HARDCODED boot-allocation addresses
//     (0xA5701980 device, 0xA5707920 fence slots). Those are this boot's
//     allocations under this configuration; in any other one they are garbage
//     or unmapped.
//   * sub_82228FB0 is a spin-loop poll measured at 3.0e9 calls in two minutes.
//     Its "every millionth" throttle still emits ~45 lines/second, which
//     rotated the 1 MB log ~9 times per run and destroyed every line the log
//     existed to carry. (This is the same failure the sub_822337C0 comment
//     already warns about, one instrument over.)
//
// Read once: a getenv per call on a 25M-calls/second path is itself a defect.
bool TraceBoot() {
    static const bool on = [] {
        const char* v = std::getenv("DT_TRACE_BOOT");
        return v != nullptr && v[0] != '\0' && v[0] != '0';
    }();
    return on;
}

void LogGuestCall(const char* name, uint32_t count, const PPCContext& ctx) {
    REXLOG_INFO("Daytona hook {} call #{} lr={:08X} r3={:08X} r4={:08X} r5={:08X}",
                name,
                count,
                static_cast<uint32_t>(ctx.lr),
                ctx.r3.u32,
                ctx.r4.u32,
                ctx.r5.u32);
}

void ReadGuestString(uint8_t* base, uint32_t address, char* out, size_t out_size) {
    if (out_size == 0) return;
    size_t i = 0;
    for (; i + 1 < out_size && address != 0; ++i) {
        const uint8_t c = REX_LOAD_U8(address + static_cast<uint32_t>(i));
        if (c == 0) break;
        out[i] = c >= 32 && c < 127 ? static_cast<char>(c) : '.';
    }
    out[i] = 0;
}

const char* DeclUsageName(uint8_t usage) {
    switch (usage) {
        case 0:  return "POSITION";
        case 1:  return "BLENDWEIGHT";
        case 2:  return "BLENDINDICES";
        case 3:  return "NORMAL";
        case 4:  return "PSIZE";
        case 5:  return "TEXCOORD";
        case 6:  return "TANGENT";
        case 7:  return "BINORMAL";
        case 8:  return "TESSFACTOR";
        case 10: return "COLOR";
        case 11: return "FOG";
        case 12: return "DEPTH";
        case 13: return "SAMPLE";
        default: return "?";
    }
}

// Dump a guest D3DVERTEXELEMENT9[] (12 bytes/element on the 360: WORD Stream,
// WORD Offset, DWORD Type, BYTE Method, BYTE Usage, BYTE UsageIndex, pad),
// terminated by Stream == 0xFF.
//
// This is the vertex format the native renderer has to reproduce. It cannot be
// read statically: the game builds the array on the stack at call time (see
// sub_8212F598, which stores Stream/Offset with sth and Method/Usage/UsageIndex
// with stb into a stack frame). Logged at WARN so it survives the shipped
// log_level=warn.
// `decl_object_ea` is what CreateVertexDeclaration RETURNED -- the handle
// SetVertexDeclaration later binds -- so the layout can be tied to the draws
// that use it (dt_plume's census reports declarations by that address).
//
// This used to dump only the first declaration, on the belief that Daytona
// created exactly one. Measured 2026-08-04 under race load: FOUR distinct
// declarations are bound (A570EBC0, A570EB20, A570EC60 and NULL), and the one
// the first-created guard captured was the menu's, not the one behind 94.6% of
// drawing. Dump every distinct one.
void DumpVertexElements(uint32_t elements_ea, uint32_t decl_object_ea, uint8_t* base) {
    static uint32_t seen[16];
    static uint32_t seen_count = 0;
    if (elements_ea == 0) return;
    for (uint32_t i = 0; i < seen_count; ++i) {
        if (seen[i] == decl_object_ea) return;
    }
    if (seen_count < 16) {
        seen[seen_count++] = decl_object_ea;
    } else {
        return;   // 16 distinct declarations would itself be news; don't spam
    }

    REXLOG_WARN("===== D3DVERTEXELEMENT9[] #{} decl={:08X} elements@{:08X} =====",
                seen_count, decl_object_ea, elements_ea);
    uint32_t max_end[8] = {};   // per-stream high-water mark, to recover the stride
    for (uint32_t i = 0; i < 64; ++i) {
        const uint32_t p      = elements_ea + i * 12;
        const uint16_t stream = REX_LOAD_U16(p);
        if (stream == 0x00FF || stream == 0xFFFF) {
            REXLOG_WARN("   [{:2}] END (stream=0x{:X})", i, stream);
            break;
        }
        const uint16_t offset = REX_LOAD_U16(p + 2);
        const uint32_t type   = REX_LOAD_U32(p + 4);
        REXLOG_WARN("   [{:2}] stream={:<2} offset={:<4} type=0x{:08X} method={} usage={} ({}) index={}",
                    i, stream, offset, type,
                    REX_LOAD_U8(p + 8), REX_LOAD_U8(p + 9),
                    DeclUsageName(REX_LOAD_U8(p + 9)), REX_LOAD_U8(p + 10));
        if (stream < 8 && offset > max_end[stream]) max_end[stream] = offset;
    }
    // The stream strides come from SetStreamSource, not from here; printing the
    // highest offset per stream is enough to sanity-check them against it.
    for (uint32_t s = 0; s < 8; ++s) {
        if (max_end[s]) REXLOG_WARN("   stream {} highest element offset = {}", s, max_end[s]);
    }
    REXLOG_WARN("===== end D3DVERTEXELEMENT9[] =====");
}

// Guest ea -> host pointer, mirroring REX_RAW_ADDR (which needs `base` in
// scope and so cannot be used from a free function). Both forms go through
// dt_guest_mem so a wrong offset yields nullptr, not a segfault.
const uint8_t* GuestResolveSized(uint32_t ea, uint32_t size, void* ctx) {
    return dt_guest_mem::Resolve(static_cast<const uint8_t*>(ctx), ea, size);
}

// dt_shader_patchtest reads container-sized blocks through a size-less
// callback. It can at least not fault on the first dword; it is DT_PATCHTEST-
// gated and not on the live path, so it does not warrant its own signature
// change.
const uint8_t* PatchTestResolve(uint32_t ea, void* ctx) {
    return GuestResolveSized(ea, sizeof(uint32_t), ctx);
}

}  // namespace

#define DT_TRACE_HOOK(name, id)                         \
    REX_HOOK_RAW(name) {                                \
        uint32_t n = daytona_debug::RecordHook(id, ctx); \
        if (ShouldLog(n)) {                             \
            LogGuestCall(#name, n, ctx);                \
        }                                               \
        __imp__##name(ctx, base);                       \
    }

#define DT_TRACE_HOOK_AFTER(name, id)                   \
    REX_HOOK_RAW(name) {                                \
        __imp__##name(ctx, base);                       \
        uint32_t n = daytona_debug::RecordHook(id, ctx); \
        if (ShouldLog(n)) {                             \
            LogGuestCall(#name, n, ctx);                \
        }                                               \
    }

#define DT_TRACE_HOOK_AROUND(name, enter_id, exit_id)       \
    REX_HOOK_RAW(name) {                                    \
        uint32_t n = daytona_debug::RecordHook(enter_id, ctx); \
        if (ShouldLog(n)) {                                 \
            LogGuestCall(#name " enter", n, ctx);           \
        }                                                   \
        __imp__##name(ctx, base);                           \
        n = daytona_debug::RecordHook(exit_id, ctx);         \
        if (ShouldLog(n)) {                                 \
            LogGuestCall(#name " exit", n, ctx);            \
        }                                                   \
    }

#define DT_TRACE_HOOK_AFTER_EXCEPT(name, id)                \
    REX_HOOK_RAW(name) {                                    \
        uint32_t n = daytona_debug::RecordHook(id, ctx);    \
        if (ShouldLog(n)) {                                 \
            LogGuestCall(#name " enter", n, ctx);           \
        }                                                   \
        __imp__##name(ctx, base);                           \
    }

// ── Graphics / GPU trace hooks ────────────────────────────────────────────────
// D3D_InterruptCallback. The source-1 (command stream) path reads a callback
// out of [[r4+11028]+16] and invokes it with [[r4+11028]+20]; that callback is
// what enqueues a swap for retirement, and the boot hang is that it never
// runs. Log exactly what the ISR sees at that decision, on the source-1 calls
// only -- the 60/s source-0 vblanks would drown everything.
REX_HOOK_RAW(sub_822346A0) {
    daytona_debug::RecordHook(daytona_debug::HookId::kD3DInterruptCallback, ctx);
    if (TraceBoot() && ctx.r3.u32 == 1) {
        static uint32_t calls = 0;
        ++calls;
        // The pending word at [block+0] is the delivery-race probe. The ISR
        // clears (1 << cpu) in it under a spinlock, so SOMETHING guest-side
        // sets it -- and if this interrupt arrives before that set, the clear
        // no-ops and whoever waits for the bit to drop waits forever. Log the
        // word BEFORE __imp__ (the ISR's clear) and AFTER, every time: a
        // delivery where before==after is a no-op clear, i.e. the race hit.
        const uint32_t block = REX_LOAD_U32(ctx.r4.u32 + 11028);
        const uint32_t cb = block != 0 ? REX_LOAD_U32(block + 16) : 0;
        const uint32_t cb_ctx = block != 0 ? REX_LOAD_U32(block + 20) : 0;
        const uint32_t pending_before = block != 0 ? REX_LOAD_U32(block + 0) : 0xDEADDEAD;
        const uint32_t latch_before = REX_LOAD_U32(0xB0090044u);
        __imp__sub_822346A0(ctx, base);
        const uint32_t latch_after = REX_LOAD_U32(0xB0090044u);
        const uint32_t pending_after = block != 0 ? REX_LOAD_U32(block + 0) : 0xDEADDEAD;
        // Storm-aware: 2.7M deliveries in 40s means per-call logging is the
        // problem, not the probe. Log the first few and every 100000th, and
        // for the XPS notify dump its ctx block -- the re-arm decision reads
        // from there, and diffing it against xenos names the field that never
        // completes under plume.
        // latch_before/latch_after bracket the ISR: the kick RELEASE LATCH
        // (scratch reg 1's mirror, physical 10090044 = virtual B0090044). The
        // drain parks on it reading 0 and the parks clear +1-2ms after vblank
        // ticks -- so SOME guest path zeroes it; a transition across THIS call
        // names this delivery as the clearer.
        if (calls <= 6 || latch_before != latch_after || (calls % 100000) == 0) {
            REXLOG_WARN("Daytona ISR source-1 #{}: callback={:08X} ctx={:08X} pending "
                        "{:08X}->{:08X}{} latch {:08X}->{:08X}",
                        calls, cb, cb_ctx, pending_before, pending_after,
                        pending_before == pending_after ? "  << NO-OP CLEAR" : "",
                        latch_before, latch_after);
            if (cb == 0x8223C150u && cb_ctx != 0) {
                std::string w;
                for (uint32_t i = 0; i < 24; ++i) {
                    w += fmt::format("{:08X} ", REX_LOAD_U32(cb_ctx + i * 4));
                }
                REXLOG_WARN("Daytona xps-ctx @{:08X}: {}", cb_ctx, w);
            }
        }
        return;
    }
    // Source-0 (vblank) deliveries: bracket the same release latch. The park
    // phase data says the clear lands 1-2ms after a tick; if the transition
    // happens across THIS call, the vblank ISR path is the clearer and the
    // whole kick handshake is serialized on the 60Hz tick.
    if (TraceBoot() && ctx.r3.u32 == 0) {
        static uint32_t v_calls = 0, v_logged = 0;
        ++v_calls;
        const uint32_t latch_before = REX_LOAD_U32(0xB0090044u);
        __imp__sub_822346A0(ctx, base);
        const uint32_t latch_after = REX_LOAD_U32(0xB0090044u);
        if (latch_before != latch_after && ++v_logged <= 60) {
            REXLOG_WARN("Daytona ISR source-0 #{}: latch {:08X}->{:08X}  << VBLANK PATH CLEARED",
                        v_calls, latch_before, latch_after);
        }
        return;
    }
    __imp__sub_822346A0(ctx, base);
}
// sub_82234FA8 = GPU descriptor submit. The old DESC diagnostic hook dumped
// guest memory at the raw register values (r3,r4,r8,r9,r10); when a register
// held a non-pointer like 0x81000000 (>=0x70000000 so it passed the weak
// safe_load guard, but unmapped) the dump itself faulted — a PHANTOM crash that
// looked like a descriptor bug. The game's own submit is fine; pass through.
REX_HOOK_RAW(sub_82234FA8) {
    __imp__sub_82234FA8(ctx, base);
}
DT_TRACE_HOOK(sub_824140B8, daytona_debug::HookId::kGpuCacheFlush)  // GpuCacheFlush
DT_TRACE_HOOK(sub_82130D68, daytona_debug::HookId::kBootPresentA)   // BootPresentA
REX_HOOK_RAW(sub_82131088) {
    uint32_t n = daytona_debug::RecordHook(daytona_debug::HookId::kBootPresentB, ctx);
    if (ShouldLog(n)) {
        REXLOG_INFO(
            "Daytona boot present B enter #{} lr={:08X} r3={:08X} r4={:08X} r5={:08X}",
            n,
            static_cast<uint32_t>(ctx.lr),
            ctx.r3.u32,
            ctx.r4.u32,
            ctx.r5.u32);
    }

    __imp__sub_82131088(ctx, base);

    if (ShouldLog(n)) {
        REXLOG_INFO(
            "Daytona boot present B exit #{} result={:08X} lr={:08X}",
            n,
            ctx.r3.u32,
            static_cast<uint32_t>(ctx.lr));
    }
}
DT_TRACE_HOOK(sub_8223CF68, daytona_debug::HookId::kD3DWorkerThread)  // D3D_WorkerThread (xps.obj)
// The XPS command-buffer PLAYER (worker-side). Decoded from the disassembly:
// r31=[r30+0] is the player-state block; the walk executes tokens where
// 0x8C.. sets the segment callback [r31+16], 0x8D.. sets flags [r31+360],
// CONDITIONAL segments are SKIPPED when ([r31+360] & [r31+356]) == 0, and the
// 0xC0000000 END token calls sub_8223BFE0 which returns 0 (done) only while
// the end word has no continuation chained after it.
//
// Under xenos this player runs ~6 times at boot and stops; under plume it
// replays at 65kHz forever. These dumps exist to DIFF those two runs: the
// word that differs by round 6 is the completion the guest is waiting for.
REX_HOOK_RAW(sub_8223CCA8) {
    if (!TraceBoot()) {
        __imp__sub_8223CCA8(ctx, base);
        return;
    }
    static uint64_t calls = 0;
    ++calls;
    const bool log = calls <= 24 || (calls % 100000) == 0;
    const uint32_t wrk = ctx.r3.u32;
    const uint32_t ply = REX_LOAD_U32(wrk + 0);
    auto dump = [&](const char* tag) {
        REXLOG_WARN("Daytona xps-play {} #{}: wrk={:08X} cpu={} prod={} cons={} slots "
                    "{:08X} {:08X} {:08X} {:08X} | ply={:08X} kick[+56]={:08X} "
                    "plays[+60]={} [+64]={:08X} [+72]={:08X} nest[+100]={} mask[+356]={:08X} "
                    "flags[+360]={:08X} cb[+16]={:08X} resume[+36]={:08X}",
                    tag, calls, wrk, REX_LOAD_U32(wrk + 4), REX_LOAD_U32(wrk + 84),
                    REX_LOAD_U32(wrk + 88), REX_LOAD_U32(wrk + 92), REX_LOAD_U32(wrk + 96),
                    REX_LOAD_U32(wrk + 100), REX_LOAD_U32(wrk + 104), ply,
                    REX_LOAD_U32(ply + 56), REX_LOAD_U32(ply + 60), REX_LOAD_U32(ply + 64),
                    REX_LOAD_U32(ply + 72), REX_LOAD_U32(ply + 100), REX_LOAD_U32(ply + 356),
                    REX_LOAD_U32(ply + 360), REX_LOAD_U32(ply + 16), REX_LOAD_U32(ply + 36));
    };
    if (log) dump("enter");
    __imp__sub_8223CCA8(ctx, base);
    if (log) dump("exit ");
}
// The END-token handler. Returns 0 = playback complete, else the address to
// continue at (a continuation was appended while we played). r5 points at the
// end word itself; its value AFTER the call says whether the chain grew.
REX_HOOK_RAW(sub_8223BFE0) {
    if (!TraceBoot()) {
        __imp__sub_8223BFE0(ctx, base);
        return;
    }
    static uint64_t calls = 0;
    ++calls;
    const bool log = calls <= 24 || (calls % 100000) == 0;
    const uint32_t ply = ctx.r3.u32;
    const uint32_t end_ea = ctx.r5.u32;
    const uint32_t word_before = REX_LOAD_U32(end_ea + 0);
    if (log) {
        REXLOG_WARN("Daytona xps-end enter #{}: ply={:08X} end@{:08X}={:08X} plays[+60]={} "
                    "kick[+56]={:08X} [+64]={:08X} [+72]={:08X}",
                    calls, ply, end_ea, word_before, REX_LOAD_U32(ply + 60),
                    REX_LOAD_U32(ply + 56), REX_LOAD_U32(ply + 64), REX_LOAD_U32(ply + 72));
    }
    __imp__sub_8223BFE0(ctx, base);
    if (log) {
        REXLOG_WARN("Daytona xps-end exit  #{}: result={:08X} end-word now {:08X} plays[+60]={}",
                    calls, ctx.r3.u32, REX_LOAD_U32(end_ea + 0), REX_LOAD_U32(ply + 60));
    }
}
DT_TRACE_HOOK(sub_82233C78, daytona_debug::HookId::kD3DSyncToPresentation)      // D3DDevice_SynchronizeToPresentationInterval (swap.obj)
// The boot present's wait loop. sub_82130D68 calls this repeatedly and spins
// until the third dword it writes reaches zero:
//
//   loc_82130D90: sub_822337C0(device, &out); if (out[2] != 0) goto loc_82130D90;
//
// and this function computes out[2] = [device+16840] - [device+16848], i.e.
// SUBMITTED minus RETIRED. So the guest is waiting for the GPU to retire what
// it has queued, and something has to advance the retired counter.
//
// Logged because that difference is the whole question when the port hangs
// here: a difference that never moves says the GPU never reported completion;
// one that moves and stops says it reported the wrong thing.
//
// ── The wait sleeps (2026-12-17) ─────────────────────────────────────────────
// That loop is the game's frame pacing: after it has queued a frame it asks,
// millions of times a second, whether the frame has been retired, until a
// vblank interrupt (sub_82233448, on another thread here) retires it. On the
// console that costs nothing anyone notices. Here it kept one processor core
// busy for the whole session: the game's main thread measured 91 % of a core on
// a desktop PC at 60 pictures a second and 88 % on a Steam Deck, with most of
// its samples in these two functions.
//
// Only a vblank interrupt can change the answer, so when the loop's question
// (and only the loop's: the call that returns to 0x82130D9C) is answered "still
// outstanding", the thread now sleeps until the next interrupt has been
// handled, or 2 ms at most, and the loop asks again. The count of interrupts is
// read BEFORE the question is put, so one that lands in between ends the sleep
// at once instead of being slept through. DT_FRAME_WAIT_SPIN=1 restores the
// spinning, for a comparison.
//
// Two handlers retire frames: the vblank one (sub_82233448), and the swap
// notice (sub_82233568, hooked further down), which retires a frame on the spot
// when the graphics side finished it late, at or after the vblank it was due at.
// Both count as a "retire event" and end the sleep.
namespace {
// Never destroyed: the interrupt thread can still be running while the program
// ends, and must not find these gone.
struct RetireEvents {
    std::mutex mutex;
    std::condition_variable cv;
    uint64_t count = 0;   // guarded by mutex
};
RetireEvents& g_retire = *new RetireEvents;

void NoteRetireEvent() {
    {
        std::lock_guard<std::mutex> lock(g_retire.mutex);
        ++g_retire.count;
    }
    g_retire.cv.notify_all();
}

bool FrameWaitSleeps() {
    static const bool sleeps = [] {
        const char* spin = std::getenv("DT_FRAME_WAIT_SPIN");
        return !(spin != nullptr && spin[0] == '1');
    }();
    return sleeps;
}
}  // namespace

// The game's vblank interrupt handler: counts the vblank and retires the queued
// frames that were due at it.
REX_HOOK_RAW(sub_82233448) {
    __imp__sub_82233448(ctx, base);
    NoteRetireEvent();
}

REX_HOOK_RAW(sub_822337C0) {
    if (!TraceBoot()) {
        constexpr uint64_t kFrameWaitLoop = 0x82130D9C;   // where sub_82130D68's loop comes back to
        if (ctx.lr != kFrameWaitLoop || !FrameWaitSleeps()) {
            __imp__sub_822337C0(ctx, base);
            return;
        }
        const uint32_t answer = ctx.r4.u32;
        uint64_t events_before = 0;
        {
            std::lock_guard<std::mutex> lock(g_retire.mutex);
            events_before = g_retire.count;
        }
        __imp__sub_822337C0(ctx, base);
        if (REX_LOAD_U32(answer + 8) != 0) {   // submitted minus retired
            std::unique_lock<std::mutex> lock(g_retire.mutex);
            g_retire.cv.wait_for(lock, std::chrono::milliseconds(2),
                                 [events_before] { return g_retire.count != events_before; });
        }
        return;
    }
    const uint32_t device = ctx.r3.u32;
    const uint32_t out = ctx.r4.u32;
    __imp__sub_822337C0(ctx, base);
    // ⚠ ON CHANGE ONLY. This is a spin loop running at millions of iterations a
    // second: a "log every 20000 calls" throttle rotated the log file five
    // times in two seconds and destroyed the startup lines this was meant to
    // be read alongside. An instrument that floods the log deletes the
    // evidence it exists to provide.
    static uint32_t last_diff = 0xFFFFFFFFu;
    static uint32_t last_vbl = 0xFFFFFFFFu;
    const uint32_t submitted = REX_LOAD_U32(out + 4);
    const uint32_t diff = REX_LOAD_U32(out + 8);
    // device+16824 is the guest's OWN vblank counter, incremented by
    // sub_82233448 on every vblank interrupt it accepts; the retire loop in
    // that same function compares it against each queued entry's target and
    // bumps device+16848 when one is due. Reporting it here says whether the
    // interrupt is reaching the guest at all -- a frozen counter means the
    // vblank never arrives, a climbing one means it arrives and the queue is
    // the problem. Those need opposite fixes.
    const uint32_t guest_vblanks = REX_LOAD_U32(device + 16824);
    const uint32_t queue_head = REX_LOAD_U32(device + 16980);
    const uint32_t queue_tail = REX_LOAD_U32(device + 16984);
    if (diff != last_diff || (guest_vblanks / 60) != (last_vbl / 60)) {
        last_diff = diff;
        last_vbl = guest_vblanks;
        REXLOG_WARN("Daytona present-wait: submitted={} outstanding={} guest-vblanks={} "
                    "queue head={} tail={} (device {:08X})",
                    submitted, diff, guest_vblanks, queue_head, queue_tail, device);
    }
}
// The swap-notify path, i.e. the two functions that can ever RETIRE a swap.
//
// sub_82233568 is reached only indirectly -- it is the callback the ISR
// (sub_822346A0) invokes through [device+11028]+16 on a SOURCE-1 interrupt.
// It either retires the swap immediately (bumps device+16848) or enqueues it
// at device+16980/16984 for sub_82233448 to retire at its target vblank.
//
// The boot hang is "submitted=1 outstanding=1, queue empty, forever", and
// these two hooks split that into cases that need opposite fixes: if 3568
// never logs, the source-1 interrupt is not reaching D3D's callback (a plugin
// problem); if it logs and nothing retires, the enqueue's conditions are
// being read wrong (a decode problem).
REX_HOOK_RAW(sub_82233568) {
    static uint32_t calls = 0;
    if (++calls <= 8) {
        REXLOG_WARN("Daytona swap-notify ENTER #{} r3={:08X} r4={:08X}", calls, ctx.r3.u32,
                    ctx.r4.u32);
    }
    __imp__sub_82233568(ctx, base);
    NoteRetireEvent();   // it may have retired a frame: the frame wait asks again
    if (calls <= 8) {
        REXLOG_WARN("Daytona swap-notify EXIT  #{}", calls);
    }
}
// Ring-cursor telemetry, 1/s from the vblank-adjacent audio thread... actually
// from wherever this hook runs; the POINT is it runs under BOTH GPU plugins so
// the words the ring-space spin (loc_82234B28) compares can be diffed:
//   [dev+11024] -> POINTER to the read-pointer writeback; its target value
//   [dev+11036] monotonic write cursor, [dev+11040] (whatever sits next).
// The spin is: space_needed = cursor - r30; in_flight = cursor - *writeback;
// wait while space_needed < in_flight.
//
// ⚠ HARDCODED ADDRESSES. `dev` and the fence-slot array below are THIS boot's
// allocations under THIS configuration; nothing guarantees them in another.
// That was acceptable for a one-question instrument, so the whole thing is
// DT_TRACE_BOOT-gated and reads nothing by default.
void DumpRingCursors(const uint8_t* base, const char* tag) {
    if (!TraceBoot()) return;
    const uint32_t dev = 0xA5701980u;
    const uint32_t wb_ptr = REX_LOAD_U32(dev + 11024);
    const uint32_t wb = wb_ptr != 0 ? REX_LOAD_U32(wb_ptr) : 0xDEADDEAD;
    REXLOG_WARN("Daytona ring-cursors[{}]: wb_ptr={:08X} *wb={:08X} cursor={:08X} +11040={:08X} "
                "+11032={:08X}",
                tag, wb_ptr, wb, REX_LOAD_U32(dev + 11036), REX_LOAD_U32(dev + 11040),
                REX_LOAD_U32(dev + 11032));
    // The whole fence-slot array. The pointer above moves through it (observed
    // at ...920 under xenos and ...940 under plume at the same boot stage), so
    // one slot's value answers nothing -- the array does.
    std::string slots;
    for (uint32_t i = 0; i < 16; ++i) {
        slots += fmt::format("{:08X} ", REX_LOAD_U32(0xA5707920u + i * 4));
    }
    REXLOG_WARN("Daytona fence-slots @A5707920: {}", slots);
}

// The ring-space wait step. The allocator (sub_82234AC8) parks in a loop that
// calls this each poll; its argument is the wait-iterator struct on the
// caller's stack. Dumping that struct IS the parked comparison -- no more
// guessing at which field means what from the disassembly.
REX_HOOK_RAW(sub_82228FB0) {
    // Measured 3.0e9 calls in the first two minutes of a run. Anything but an
    // immediate tail call here is a measurable tax on the whole port.
    if (!TraceBoot()) {
        __imp__sub_82228FB0(ctx, base);
        return;
    }
    static uint64_t calls = 0;
    ++calls;
    if (calls <= 4 || (calls % 1000000) == 0) {
        const uint32_t it = ctx.r3.u32;
        REXLOG_WARN("Daytona ring-wait poll #{}: it={:08X} [0]={:08X} [4]={:08X} [8]={:08X} "
                    "[12]={:08X} [16]={:08X}",
                    calls, it, REX_LOAD_U32(it), REX_LOAD_U32(it + 4), REX_LOAD_U32(it + 8),
                    REX_LOAD_U32(it + 12), REX_LOAD_U32(it + 16));
    }
    __imp__sub_82228FB0(ctx, base);
    if (calls <= 4) {
        REXLOG_WARN("Daytona ring-wait poll #{} result={:08X}", calls, ctx.r3.u32);
    }
}

// The class-1 ring wait itself. Decoded: wait iff range_start < reader <=
// range_end (reader = [[dev+11024]+60], range = [r4, (r4+r5) & ringmask]).
// The parked reader sits at the ring's write position, so the ONLY way to
// park forever is a range that CONTAINS that position -- a stale caller-side
// cursor, or a wrapping request. r4/r5 name which.
REX_HOOK_RAW(sub_82234418) {
    if (!TraceBoot()) {
        __imp__sub_82234418(ctx, base);
        return;
    }
    // Log only calls that will actually WAIT (the guest's own condition,
    // computed here): satisfied calls are routine and drowned the parked one.
    const uint32_t dev = ctx.r3.u32;
    const uint32_t start = ctx.r4.u32;
    const uint32_t size = ctx.r5.u32;
    const uint32_t blk = REX_LOAD_U32(dev + 11024);
    const uint32_t reader = blk != 0 ? REX_LOAD_U32(blk + 60) : 0xDEADDEAD;
    const uint32_t mask = REX_LOAD_U32(dev + 15176);
    const uint32_t end = (start + size) & mask;
    bool waits;
    if (start < end) {
        waits = (start < reader) && (reader <= end);
    } else {
        // Wrapped range: [start..mask] U [0..end].
        waits = (reader > start) || (reader <= end);
    }
    // Rate-limited, not capped: the parked call arrives after boot's routine
    // waits and a first-N cap spends itself before the one that matters.
    static uint32_t logged = 0;
    static uint64_t last_tick = 0;
    const uint64_t now_tick = static_cast<uint64_t>(rex::chrono::Clock::QueryHostTickCount());
    const bool may_log = waits && (logged < 8 || now_tick - last_tick > 500000000ull);
    if (may_log) {
        ++logged;
        last_tick = now_tick;
        REXLOG_WARN("Daytona ring-range WAITING #{}: start={:08X} size={:08X} end={:08X} "
                    "reader={:08X}{}",
                    logged, start, size, end, reader, start >= end ? " (WRAPPED)" : "");
    }
    __imp__sub_82234418(ctx, base);
    if (may_log) {
        REXLOG_WARN("Daytona ring-range WAITING #{} satisfied, reader now {:08X}", logged,
                    blk != 0 ? REX_LOAD_U32(blk + 60) : 0xDEADDEADu);
    }
}

// KickOff, with EXIT logging: under plume the main thread's last event was
// entry #11 (lr=82234B28, r4=0x17) and nothing after -- but the trace macro
// logs entries only, so "parked inside" and "returned and went quiet" look
// identical. The exit line is what separates them.
REX_HOOK_RAW(sub_82235B20) {
    uint32_t n = daytona_debug::RecordHook(daytona_debug::HookId::kD3DKickOff, ctx);
    if (ShouldLog(n)) LogGuestCall("sub_82235B20", n, ctx);
    // ⚠ HARDCODED 0xA5707920 below -- this boot's fence allocation. Gated.
    const bool log_exit = TraceBoot() && n < 40;
    // ⚠ Latched BEFORE __imp__: argument registers are volatile, and reading
    // r3 after the call dumps whatever the callee left there (measured:
    // CDCDCDCD -- uninitialised stack, not a device).
    const uint32_t dev = ctx.r3.u32;
    // The kick fence. 05707920 (physical; A-alias here) is where the stream's
    // EVENT_WRITE_SHD packets report GPU progress -- diagnosis hardcode, tied
    // to this boot's allocation, fine for a one-question instrument.
    if (log_exit) {
        REXLOG_WARN("Daytona KickOff enter #{} r4={:02X} fence={:08X}", n, ctx.r4.u32,
                    REX_LOAD_U32(0xA5707920u));
    }
    __imp__sub_82235B20(ctx, base);
    if (log_exit) {
        REXLOG_WARN("Daytona KickOff exit #{} fence={:08X}", n, REX_LOAD_U32(0xA5707920u));
        DumpRingCursors(base, "kickoff");
        // The stage-matched probe. The class-1 ring wait polls the block that
        // [device+11024] POINTS AT, and a fixed-address dump already showed
        // that block holding a richer structure under xenos than under plume
        // at "the same time" -- but wall-clock is not a stage. KickOff number
        // IS a stage, so dump the pointer AND its target here, per kick, under
        // both plugins, and diff at equal N. The kick where the layouts
        // diverge names the init step plume is missing.
        const uint32_t blk = REX_LOAD_U32(dev + 11024);
        std::string words;
        for (uint32_t i = 0; i < 16; ++i) {
            words += fmt::format("{:08X} ", REX_LOAD_U32(blk + i * 4));
        }
        REXLOG_WARN("Daytona kick-block #{}: [dev+11024]={:08X} -> {}", n, blk, words);
    }
}
DT_TRACE_HOOK(sub_82235D58, daytona_debug::HookId::kD3DBeginRingBig)  // D3D_CDevice_BeginRingBig (ring.obj)
REX_HOOK_RAW(sub_82233C80) {
    // spike/d3d9-hook-trace phase 0: this is D3DDevice_Swap (confirmed against
    // XDK 20500 d3d9.lib), so it is the frame tick. Drives the trace dump cadence
    // and doubles as the "did we render at all" control.
    dt_d3d9_trace::OnFrame();
    dt_frame_probe::Mark(dt_frame_probe::kSwap, static_cast<uint32_t>(ctx.lr), ctx.r1.u32, base);
    // Boot-pace instrument: the guest's own tick arithmetic, one line per Swap.
    // The 40s-vs-14s boot gap is tick-QUANTIZED (probe: doubling the vblank rate
    // halves it) yet the D3D9 call mix per frame is IDENTICAL under both plugins
    // -- so the extra time is a blocking wait inside equal-count calls, and the
    // question is which ticks the guest sees between its own Swaps. r3 is the
    // D3D device; +16824 = its vblank counter (bumped per accepted source-0
    // ISR), +16840/+16848 = swaps submitted/retired. First 700 frames only.
    if (TraceBoot()) {
        static uint32_t swap_no = 0;
        if (++swap_no <= 700) {
            const uint32_t device = ctx.r3.u32;
            REXLOG_WARN("Daytona boot-pace: swap #{} guest-vblanks={} submitted={} retired={}",
                        swap_no, REX_LOAD_U32(device + 16824), REX_LOAD_U32(device + 16840),
                        REX_LOAD_U32(device + 16848));
        }
    }
    // Before the present, not after: if the swapchain becomes available on this
    // tick, THIS frame should go on the screen rather than the next one.
    //
    // It lives here rather than in EndFrame because EndFrame only runs when a
    // frame is open, and the whole point is to keep retrying on a boot where the
    // window was not mapped in time. Free once a swapchain exists.
    dt_plume::RetrySwapchain();
    // Same boundary, for the same reason: every draw since the last Swap has
    // been recorded into one command list, and this is where it is submitted,
    // presented and freed. A no-op unless DT_PLUME is set.
    dt_aspect::OnGuestSwap(base);   // first: the renderer sizes its frame from the shape
    // r3 is the device; its display gamma ramp is at +15280 (D3DDevice_SetGammaRamp,
    // sub_8221F6C8, copies the corrected ramp there; D3D_InitializePresentationParameters
    // sets an identity ramp through it, which the correction turns into a curve).
    dt_plume::OnFrameEnd(dt_guest_mem::Resolve(base, ctx.r3.u32 + 15280u, 1536u));
    // Fold the domain-hook census (input, signin, session, storage) into the
    // same WARN cadence, so an unattended run records WHY it is parked.
    {
        static uint32_t frames = 0;
        // ~40 lines each time and the same all run long: the first 5, then one in
        // ten (2026-12-18); every one under DT_TRACE_D3D9=1.
        static uint32_t inventories = 0;
        static const bool trace_on = [] {
            const char* p = std::getenv("DT_TRACE_D3D9");
            return p != nullptr && std::atoi(p) != 0;
        }();
        bool inventory = (++frames % 1800) == 0;
        if (inventory && !trace_on) {
            ++inventories;
            inventory = inventories <= 5 || (inventories - 5) % 10 == 0;
        }
        if (inventory) {
            daytona_debug::LogCensus("periodic");
            dt_shader_dump::Dump("periodic");
            dt_plume::Dump("periodic");
        }
        // Re-read the shader containers well after creation, once the game
        // has been drawing, to see whether the runtime patched them.
        if (frames == 600 || frames == 3600) {
            dt_shader_patchtest::Check(frames == 600 ? "frame 600" : "frame 3600",
                                       PatchTestResolve, base);
        }
        // Layouts only exist once the runtime has patched a shader, which only
        // happens when the game binds it, so keep retrying as content changes.
        //
        // ⚠ THE % 600 TICK IS THE BACKSTOP, NOT THE MECHANISM. It used to be the
        // only caller, and that cost the first 600 guest frames of EVERY run:
        // no pipeline means DrawIntoFrame returns before BeginFrame, so no frame
        // opens, so EndFrame -- which holds the "build the combination we just
        // discovered" path -- never runs, so no pipeline. A closed loop that only
        // this counter could break, at ~29fps boot = 20.4 SECONDS of discarded
        // draws. That is the black screen where the SEGA/CRIWARE/Daytona logos
        // belong (1821 dropped draws, measured, both logs). It also cost 279,234
        // of 875,565 draws mid-race, because every combination discovered during
        // play waited up to 600 frames too.
        //
        // So ask the renderer whether it has work, every Swap. The flag clears
        // itself inside the build, so this fires once per NEW combination.
        const bool tick = (frames % 600) == 0;
        if (tick || dt_plume::PipelinesDirty()) {
            // Distinct reasons so the two triggers stay apart in the log: a run
            // whose builds all say "periodic" is one where this fix regressed.
            const char* why = tick ? "periodic" : "new combination";
            dt_plume::DeriveVertexLayouts(why, GuestResolveSized, base);
            dt_plume::BuildPipelines(why);
            dt_plume::BuildIndexBuffers();
        }
    }
    uint32_t n = daytona_debug::RecordHook(daytona_debug::HookId::kD3DDeviceSwap, ctx);

    if (ShouldLog(n)) {
        REXLOG_INFO(
            "Daytona VdSwap caller enter #{} lr={:08X} r3={:08X} r4={:08X} r5={:08X} r6={:08X} r7={:08X} r8={:08X}",
            n,
            static_cast<uint32_t>(ctx.lr),
            ctx.r3.u32,
            ctx.r4.u32,
            ctx.r5.u32,
            ctx.r6.u32,
            ctx.r7.u32,
            ctx.r8.u32);
    }

    __imp__sub_82233C80(ctx, base);

    if (ShouldLog(n)) {
        REXLOG_INFO(
            "Daytona VdSwap caller exit #{} result={:08X}",
            n,
            ctx.r3.u32);
    }
}
DT_TRACE_HOOK_AFTER(sub_822297D8, daytona_debug::HookId::kCreateDeviceLike)   // D3DDevice-like create
DT_TRACE_HOOK_AFTER(sub_8221E940, daytona_debug::HookId::kD3DSetRSPresentInterval)    // SetRenderState (A)
DT_TRACE_HOOK_AFTER(sub_8221E950, daytona_debug::HookId::kSetRenderStateB)    // SetRenderState (B)
DT_TRACE_HOOK_AFTER(sub_8221E658, daytona_debug::HookId::kD3DSetRSHalfPixelOffset)    // SetRenderState (C)
DT_TRACE_HOOK_AFTER(sub_822337E8, daytona_debug::HookId::kBackbufferSetup)    // BackbufferSetup
// D3DDevice_Clear(pDevice, Count, pRects, Flags, Color, Z, Stencil, EDRAMClear)
// -- it unpacks the D3DCOLOR into a float4 and tail-calls D3DDevice_ClearF
// (sub_8222C390), which is where dt_plume takes the clear. "SceneSetup" was a
// guess from before the D3D9 sigscan; the name stays only because HookId does.
DT_TRACE_HOOK_AFTER(sub_8222C4C8, daytona_debug::HookId::kSceneSetup)         // D3DDevice_Clear
// D3DDevice_Resolve(device, Flags, pSourceRect, pDestTexture, pDestPoint,
// DestLevel, ...) -- r6 is pDestTexture per the XDK 20500 prototype, LATCHED
// before __imp__ (volatile). This is where the native renderer hands its
// rendered frame back to the guest: the plugin discards draws, so EDRAM is
// empty and the guest's resolve would produce nothing -- and the guest
// re-submits its rendering forever waiting for it (measured, bd8f87b).
REX_HOOK_RAW(sub_8222EBC0) {
    uint32_t n = daytona_debug::RecordHook(daytona_debug::HookId::kD3DResolve, ctx);
    const uint32_t dest_texture = ctx.r6.u32;
    __imp__sub_8222EBC0(ctx, base);
    if (ShouldLog(n)) LogGuestCall("sub_8222EBC0", n, ctx);
    dt_plume::OnResolve(dest_texture, base);
}
DT_TRACE_HOOK_AFTER(sub_8212F028, daytona_debug::HookId::kBeginSceneLike)     // BeginScene
// NOT the clear -- the sigscan against d3d9.lib names this
// D3DDevice_SetShaderGPRAllocation, and the real clear is D3DDevice_ClearF
// (sub_8222C390, hooked in dt_d3d9_hooks.cpp). The stale label here cost time.
DT_TRACE_HOOK_AFTER(sub_82223F28, daytona_debug::HookId::kD3DSetShaderGPRAlloc)
DT_TRACE_HOOK(sub_824DC8A8, daytona_debug::HookId::kMemcpyLikeDc8)            // Memcpy-like (DC8)
DT_TRACE_HOOK(sub_824EB2B8, daytona_debug::HookId::kMemcpyLikeEb2)            // Memcpy-like (EB2)
// ── Boot / Init sequence hooks ────────────────────────────────────────────────
DT_TRACE_HOOK_AROUND(sub_82242A30,
                     daytona_debug::HookId::kPostStateGateEnter,
                     daytona_debug::HookId::kPostStateGateExit)   // PostStateGate
DT_TRACE_HOOK_AROUND(sub_8212C7A8,
                     daytona_debug::HookId::kBootLogoSetupEnter,
                     daytona_debug::HookId::kBootLogoSetupExit)   // BootLogoSetup
DT_TRACE_HOOK_AROUND(sub_82130870,
                     daytona_debug::HookId::kBootPollEnter,
                     daytona_debug::HookId::kBootPollExit)        // BootPoll
DT_TRACE_HOOK_AFTER(sub_8212F000, daytona_debug::HookId::kEndSceneLike)       // EndScene
DT_TRACE_HOOK_AFTER(sub_8222AF38, daytona_debug::HookId::kD3DCreateSurface)   // D3DDevice_CreateSurface (texture.obj)
DT_TRACE_HOOK_AFTER(sub_8222AE18, daytona_debug::HookId::kD3DCreateTexture)  // D3DDevice_CreateTexture (texture.obj)
DT_TRACE_HOOK_AFTER(sub_822203B8, daytona_debug::HookId::kBootBindTarget)     // BootBindTarget
DT_TRACE_HOOK_AFTER(sub_822200E0, daytona_debug::HookId::kD3DSetDepthStencil)      // D3DDevice_SetDepthStencilSurface (state.obj)
DT_TRACE_HOOK_AFTER(sub_8212E068, daytona_debug::HookId::kBootShaderPath)     // BootShaderPath
DT_TRACE_HOOK_AFTER(sub_82220730, daytona_debug::HookId::kBootAllocA)         // BootAllocA
DT_TRACE_HOOK_AFTER(sub_82221780, daytona_debug::HookId::kBootClearAllocA)    // BootClearAllocA
DT_TRACE_HOOK_AFTER(sub_822207F8, daytona_debug::HookId::kBootUnlockAllocA)   // BootUnlockAllocA
// sub_82223EA8 = D3DDevice_CreateVertexDeclaration, identified against XDK 20500
// d3d9.lib: its body walks a 12-byte-stride element array until Stream == 0xFF,
// then allocates 56 + 12*count and calls XGSetVertexDeclaration (sub_82223DB8).
// r3 on entry is the D3DVERTEXELEMENT9[]; it is clobbered by the return value,
// so capture it before calling through. The trace shows Daytona binds only ONE
// declaration game-wide, so this dump is the whole vertex format.
REX_HOOK_RAW(sub_82223EA8) {
    // D3DDevice_CreateVertexDeclaration(CONST D3DVERTEXELEMENT9* pVertexElements)
    // -- one argument in r3, returns the D3DVertexDeclaration* in r3 (XDK 20500
    // d3d9.h:2274; identity confirmed by an exact bit-field signature match).
    const uint32_t elements = ctx.r3.u32;
    __imp__sub_82223EA8(ctx, base);
    DumpVertexElements(elements, ctx.r3.u32, base);
    uint32_t n = daytona_debug::RecordHook(daytona_debug::HookId::kBootMakeDraw, ctx);
    if (ShouldLog(n)) {
        LogGuestCall("CreateVertexDeclaration", n, ctx);
    }
}
DT_TRACE_HOOK_AFTER(sub_82220808, daytona_debug::HookId::kBootAllocB)         // BootAllocB
DT_TRACE_HOOK_AFTER(sub_822217D0, daytona_debug::HookId::kBootClearAllocB)    // BootClearAllocB
DT_TRACE_HOOK_AFTER(sub_822208B8, daytona_debug::HookId::kBootUnlockAllocB)   // BootUnlockAllocB
DT_TRACE_HOOK_AFTER(sub_8212C408, daytona_debug::HookId::kBootObjectSetup)    // BootObjectSetup
DT_TRACE_HOOK_AFTER(sub_82129DE0, daytona_debug::HookId::kBootUiSetupA)       // BootUiSetupA
DT_TRACE_HOOK_AFTER(sub_82126280, daytona_debug::HookId::kBootUiSetupB)       // BootUiSetupB
DT_TRACE_HOOK_AFTER(sub_8212A850, daytona_debug::HookId::kBootUiSetupC)       // BootUiSetupC
DT_TRACE_HOOK_AFTER(sub_82128638, daytona_debug::HookId::kBootUiSetupD)       // BootUiSetupD
DT_TRACE_HOOK_AROUND(sub_8212A928,
                     daytona_debug::HookId::kBootUiSetupF,
                     daytona_debug::HookId::kBootUiSetupFExit)    // BootUiSetupF
DT_TRACE_HOOK_AROUND(sub_8212C7B8,
                     daytona_debug::HookId::kBootUiSetupG,
                     daytona_debug::HookId::kBootUiSetupGExit)    // BootUiSetupG

// ── UI texture hooks ──────────────────────────────────────────────────────────
DT_TRACE_HOOK_AFTER(sub_82241750, daytona_debug::HookId::kUiTextureSizeA)         // UiTextureSizeA
DT_TRACE_HOOK_AFTER(sub_82241740, daytona_debug::HookId::kUiTextureSizeB)         // UiTextureSizeB

// ── Shader creation (shader.obj) ──────────────────────────────────────────────
// Both take a SINGLE argument in r3 -- a pointer to the Xbox 360 shader
// container. There is no device parameter (XDK 20500 d3d9.h:2268-2269), and r3
// is overwritten with the returned shader object, so the blob must be captured
// BEFORE the call. Container header: +4 virtualSize, +8 physicalSize; the whole
// blob is virtualSize + physicalSize bytes. These two calls are the only place
// the microcode is ever visible -- everything downstream holds an opaque handle.
// The return value is the guest D3DVertexShader*/D3DPixelShader* the rest of the
// game holds. Pairing it with the container hash here is the ONLY chance to do
// so -- SetVertexShader/SetPixelShader only ever see the opaque handle.
#define DT_SHADER_CREATE_HOOK(name, is_vertex, id)                             \
    REX_HOOK_RAW(name) {                                                       \
        const uint32_t fn = ctx.r3.u32;                                        \
        uint64_t hash = 0;                                                     \
        uint32_t vsz = 0, psz = 0;                                             \
        if (fn != 0) {                                                         \
            vsz = REX_LOAD_U32(fn + 4);                                        \
            psz = REX_LOAD_U32(fn + 8);                                        \
            hash = dt_shader_dump::Record((is_vertex), fn, vsz, psz,           \
                                          REX_RAW_ADDR(fn));                   \
            if (hash != 0) {                                                   \
                dt_shader_patchtest::Remember(hash, (is_vertex), fn, vsz, psz, \
                                              REX_RAW_ADDR(fn));               \
            }                                                                  \
        }                                                                      \
        __imp__##name(ctx, base);                                              \
        if (hash != 0) {                                                       \
            /* Microcode = the container's physical region, kept so the LIVE */ \
            /* patched copy can be located inside the shader object later.  */ \
            dt_plume::OnShaderObject(ctx.r3.u32, hash,                         \
                                     REX_RAW_ADDR(fn) + vsz, psz);             \
            dt_shader_patchtest::RememberObject(hash, ctx.r3.u32);             \
        }                                                                      \
        uint32_t n = daytona_debug::RecordHook((id), ctx);                     \
        if (ShouldLog(n)) LogGuestCall(#name, n, ctx);                         \
    }

DT_SHADER_CREATE_HOOK(sub_82225658, true,  daytona_debug::HookId::kD3DCreateVertexShader)
DT_SHADER_CREATE_HOOK(sub_82225470, false, daytona_debug::HookId::kD3DCreatePixelShader)

REX_HOOK_RAW(sub_8212F990) {
    uint32_t n = daytona_debug::RecordHook(daytona_debug::HookId::kMainShaderSetup, ctx);
    if (ShouldLog(n)) {
        LogGuestCall("sub_8212F990 enter", n, ctx);
    }
    // Do not clear the built-in shader source pointers here. sub_8212F990
    // still walks those strings before the compile calls, so zeroing them can
    // stall inside the initializer. Let the original function run so the next
    // failing child call can be observed.
    __imp__sub_8212F990(ctx, base);
    n = daytona_debug::RecordHook(daytona_debug::HookId::kMainShaderSetup, ctx);
    if (ShouldLog(n)) {
        LogGuestCall("sub_8212F990 exit", n, ctx);
    }
}

REX_HOOK_RAW(sub_8212AD80) {
    uint32_t n = daytona_debug::RecordHook(daytona_debug::HookId::kBootUiSetupE, ctx);
    if (ShouldLog(n)) {
        LogGuestCall("sub_8212AD80 bypass enter", n, ctx);
    }
    // This boot UI helper compiles built-in D3DX HLSL shaders. The current
    // guest D3DX path returns 0x8000FFFF and the title asserts before first
    // present. Leave the zeroed shader fields in place so boot can continue.
    n = daytona_debug::RecordHook(daytona_debug::HookId::kBootUiSetupEExit, ctx);
    if (ShouldLog(n)) {
        LogGuestCall("sub_8212AD80 bypass exit", n, ctx);
    }
}

REX_HOOK_RAW(sub_822429C8) {
    char path[160]{};
    ReadGuestString(base, ctx.r3.u32, path, sizeof(path));
    uint32_t n = daytona_debug::RecordHook(daytona_debug::HookId::kUiTextureLoad, ctx);
    if (ShouldLog(n)) {
        REXLOG_INFO("Daytona hook sub_822429C8 enter #{} path='{}' len={} r5={:08X} r7={:08X} r8={:08X} r10={:08X}",
                    n,
                    path,
                    ctx.r4.u32,
                    ctx.r5.u32,
                    ctx.r7.u32,
                    ctx.r8.u32,
                    ctx.r10.u32);
    }
    __imp__sub_822429C8(ctx, base);
    if (ShouldLog(n)) {
        REXLOG_INFO("Daytona hook sub_822429C8 exit #{} result={:08X}", n, ctx.r3.u32);
    }
}

REX_HOOK_RAW(sub_82176F48) {
    REXLOG_INFO("Daytona parent sub_82176F48 enter lr={:08X} r3={:08X} r4={:08X} r5={:08X}",
                static_cast<uint32_t>(ctx.lr),
                ctx.r3.u32,
                ctx.r4.u32,
                ctx.r5.u32);

    __imp__sub_82176F48(ctx, base);

    REXLOG_INFO("Daytona parent sub_82176F48 exit result={:08X} lr={:08X}",
                ctx.r3.u32,
                static_cast<uint32_t>(ctx.lr));
}


REX_HOOK_RAW(sub_822F8D48) {
    const uint32_t obj = ctx.r3.u32;
    const uint32_t obj0 = obj ? REX_LOAD_U32(obj + 0) : 0;
    const uint32_t state = obj ? REX_LOAD_U32(obj + 4) : 0;

    if (state) {
        const uint32_t flags = REX_LOAD_U32(state + 40);
        if ((flags & 0x10000000u) == 0) {
            REX_STORE_U32(state + 40, flags | 0x10000000u);
        }

        const uint32_t expected = REX_LOAD_U32(state + 52);
        if (obj0 == expected) {
            REX_STORE_U32(state + 52, expected ^ 1u);
        }
    }

    __imp__sub_822F8D48(ctx, base);
}

// Daytona F9288 fix: sub_822F9288 (a boot shader-build routine) only reaches its
// build path when this memzero helper returns 0 at its two F9288 call sites
// (lr 0x822F9304 / 0x822F9484, len 0x9C0). Force that result.
REX_HOOK_RAW(sub_824DFC40) {
    const uint32_t lr = static_cast<uint32_t>(ctx.lr);
    const bool f9288_site =
        (lr == 0x822F9304u || lr == 0x822F9484u) &&
        ctx.r4.u32 == 0 &&
        ctx.r5.u32 == 0x000009C0u;
    __imp__sub_824DFC40(ctx, base);
    if (f9288_site) {
        ctx.r3.u64 = 0;
    }
}

// Trampoline: single `b 0x824C78D0` instruction.
extern "C" REX_FUNC(sub_824C8D80) {
    sub_824C78D0(ctx, base);
}

// Daytona manual missing leaf sub_82342258.
// The recompiler skipped this valid PPC leaf routine, but guest code calls it
// indirectly as a comparator from sub_824DEC68.
extern "C" REX_FUNC(sub_82342258) {
    const uint32_t left_obj = REX_LOAD_U32(ctx.r3.u32 + 0);
    const uint32_t right_obj = REX_LOAD_U32(ctx.r4.u32 + 0);

    auto key_from_word = [](uint32_t word) -> uint32_t {
        // PPC: rlwinm rX,rX,19,16,31
        return ((word << 19) | (word >> 13)) & 0xFFFFu;
    };

    uint32_t left_max = 0;
    for (uint32_t node = REX_LOAD_U32(left_obj + 0x20); node != 0; node = REX_LOAD_U32(node + 4)) {
        const uint32_t payload = REX_LOAD_U32(node + 0);
        const uint32_t word = REX_LOAD_U32(payload + 0);
        const uint32_t key = key_from_word(word);
        if (key > left_max) {
            left_max = key;
        }
    }

    uint32_t right_max = 0;
    for (uint32_t node = REX_LOAD_U32(right_obj + 0x20); node != 0; node = REX_LOAD_U32(node + 4)) {
        const uint32_t payload = REX_LOAD_U32(node + 0);
        const uint32_t word = REX_LOAD_U32(payload + 0);
        const uint32_t key = key_from_word(word);
        if (key > right_max) {
            right_max = key;
        }
    }

    if (left_max == right_max) {
        ctx.r3.s64 = 0;
    } else {
        // Matches the small helper at 0x823422CC: descending order.
        ctx.r3.s64 = (right_max > left_max) ? 1 : -1;
    }
}


// License flag: set to true for full version (trial mode when false)
static constexpr bool kFullVersion = true;

// Override the default license mask stub.
extern "C" REX_FUNC(__imp__XamContentGetLicenseMask) {
    uint32_t mask_addr = ctx.r3.u32;
    if (mask_addr) {
        REX_STORE_U32(mask_addr, kFullVersion ? 0xFFFFFFFF : 0);
    }
    ctx.r3.u64 = 0;
}

// ── Audio domain hooks ────────────────────────────────────────────────────────
// AudioInitDriver: XAudioGetSpeakerConfig + XAudioRegisterRenderDriverClient
REX_HOOK_RAW(AudioInitDriver) {
    uint32_t n = daytona_debug::RecordHook(daytona_debug::HookId::kAudioInitDriver, ctx);
    if (ShouldLog(n))
        LogGuestCall("AudioInitDriver enter", n, ctx);
    __imp__sub_8242E438(ctx, base);
    if (ShouldLog(n))
        REXLOG_INFO("Daytona AudioInitDriver exit #{} result={:08X}", n, ctx.r3.u32);
}

// AudioSubmitRenderFrame: XAudioSubmitRenderDriverFrame
REX_HOOK_RAW(AudioSubmitRenderFrame) {
    uint32_t n = daytona_debug::RecordHook(daytona_debug::HookId::kAudioSubmitRenderFrame, ctx);
    const bool log = n <= 8 || (n % 5000) == 0;
    if (log)
        LogGuestCall("AudioSubmitRenderFrame", n, ctx);
    // Piggyback the ring-cursor telemetry on the audio pump (~180/s): it runs
    // on its own thread, so it keeps reporting while the render thread is
    // parked in the ring-space spin -- which is exactly when it is needed.
    if ((n % 600) == 0) DumpRingCursors(base, "periodic");
    __imp__sub_8242E038(ctx, base);
}

// ── Input domain hooks ────────────────────────────────────────────────────────
// Plain XamInputGet* wrappers. Hooked because the first census showed the *Ex /
// RawState paths never firing, and concluding "the game never polls input" from
// that would have been wrong while these three were unhooked -- they are the
// likelier controller-poll path.
// XInputGetCapabilities(user, flags, caps). DT_WHEEL_PROBE=1 (dt_wheel_probe.cpp)
// rewrites user 0's answer into a force-feedback wheel; otherwise a plain trace.
namespace dt_wheel_probe {
void AfterGetCapabilities(uint8_t* base, uint32_t user, uint32_t result, uint32_t caps_ea);
}
namespace dt_wheel {
void StopForcesForExit();  // dt_wheel.cpp; for LaunchTitle below
}
REX_HOOK_RAW(sub_82210450) {
    uint32_t n = daytona_debug::RecordHook(daytona_debug::HookId::kInputGetCapabilities, ctx);
    if (ShouldLog(n)) {
        LogGuestCall("sub_82210450", n, ctx);
    }
    const uint32_t user = ctx.r3.u32;
    const uint32_t caps_ea = ctx.r5.u32;
    __imp__sub_82210450(ctx, base);
    dt_wheel_probe::AfterGetCapabilities(base, user, ctx.r3.u32, caps_ea);
}
// XInputGetState(user, state). DT_AUTOPILOT=1 (dt_autopilot.cpp) adds its scripted presses to
// user 0's answer; otherwise a plain trace.
namespace dt_autopilot {
void AfterGetState(uint8_t* base, uint32_t user, uint32_t result, uint32_t state_ea);
}
// DT_FREEZE_LOG=1 (test switch): what the game was given of player 1's pad and keyboard, one line for each read with
// something pressed, 400 at most. With the settings menu open there has to be none.
static void LogGamePadRead(const uint8_t* base, uint32_t user, uint32_t result, uint32_t state_ea) {
    static const bool on = [] {
        const char* v = std::getenv("DT_FREEZE_LOG");
        return v != nullptr && std::atoi(v) != 0;
    }();
    if (!on || user != 0 || result != 0) return;
    // X_INPUT_STATE, big-endian: packet u32 @0, buttons u16 @4, triggers u8 @6/@7, sticks s16 @8..
    const uint8_t* const state = base + state_ea;
    const auto be16 = [state](int at) { return uint16_t(state[at] << 8 | state[at + 1]); };
    const uint16_t buttons = be16(4);
    const int lt = state[6], rt = state[7], lx = int16_t(be16(8)), ly = int16_t(be16(10));
    if (buttons == 0 && lt <= 30 && rt <= 30 && std::abs(lx) <= 8000 && std::abs(ly) <= 8000) return;
    static std::atomic<uint32_t> lines{0};
    if (lines.fetch_add(1) >= 400) return;
    REXLOG_WARN("freeze log: game pad read: buttons {:04X}, triggers {}/{}, left stick {}/{}", buttons, lt, rt, lx, ly);
}
REX_HOOK_RAW(sub_82210458) {
    uint32_t n = daytona_debug::RecordHook(daytona_debug::HookId::kInputGetState, ctx);
    if (ShouldLog(n)) {
        LogGuestCall("sub_82210458", n, ctx);
    }
    const uint32_t user = ctx.r3.u32;
    const uint32_t state_ea = ctx.r4.u32;
    __imp__sub_82210458(ctx, base);
    // What the input system gave the game, before a test switch adds to it.
    LogGamePadRead(base, user, ctx.r3.u32, state_ea);
    dt_autopilot::AfterGetState(base, user, ctx.r3.u32, state_ea);
}
DT_TRACE_HOOK(sub_82210468, daytona_debug::HookId::kInputSetState)

// InputGetRawState: XamInputGetState + XamInputRawState + XNotifyGetNext
REX_HOOK_RAW(InputGetRawState) {
    uint32_t n = daytona_debug::RecordHook(daytona_debug::HookId::kInputGetRawState, ctx);
    const bool log = n <= 8 || (n % 2000) == 0;
    if (log)
        LogGuestCall("InputGetRawState", n, ctx);
    __imp__sub_8245D500(ctx, base);
}

// InputGetCapabilitiesEx: XamInputGetCapabilitiesEx
REX_HOOK_RAW(InputGetCapabilitiesEx) {
    uint32_t n = daytona_debug::RecordHook(daytona_debug::HookId::kInputGetCapabilitiesEx, ctx);
    if (ShouldLog(n))
        LogGuestCall("InputGetCapabilitiesEx", n, ctx);
    __imp__sub_8245D348(ctx, base);
}

// ── Video (Vd*) domain hooks ──────────────────────────────────────────────────
// D3D_VideoModeInitialize: VdGetCurrentDisplayInformation + VdSetDisplayMode + VdSetDisplayModeOverride
REX_HOOK_RAW(D3D_VideoModeInitialize) {
    uint32_t n = daytona_debug::RecordHook(daytona_debug::HookId::kD3DVideoModeInitialize, ctx);
    if (ShouldLog(n))
        LogGuestCall("D3D_VideoModeInitialize enter", n, ctx);
    __imp__sub_82237F18(ctx, base);
    if (ShouldLog(n))
        REXLOG_INFO("Daytona D3D_VideoModeInitialize exit #{} result={:08X}", n, ctx.r3.u32);
}

// D3D_DriverInitialize: VdInitializeEngines + VdSetGraphicsInterruptCallback
REX_HOOK_RAW(D3D_DriverInitialize) {
    uint32_t n = daytona_debug::RecordHook(daytona_debug::HookId::kD3DDriverInitialize, ctx);
    if (ShouldLog(n))
        LogGuestCall("D3D_DriverInitialize enter", n, ctx);
    __imp__sub_82238028(ctx, base);
    if (ShouldLog(n))
        REXLOG_INFO("Daytona D3D_DriverInitialize exit #{} result={:08X}", n, ctx.r3.u32);
}

// D3DDevice_SetRingBufferParameters: VdInitializeRingBuffer + VdEnableRingBufferRPtrWriteBack
REX_HOOK_RAW(D3DDevice_SetRingBufferParameters) {
    uint32_t n = daytona_debug::RecordHook(daytona_debug::HookId::kD3DSetRingBufferParams, ctx);
    if (ShouldLog(n))
        LogGuestCall("D3DDevice_SetRingBufferParameters enter", n, ctx);
    __imp__sub_82235EA0(ctx, base);
    if (ShouldLog(n))
        REXLOG_INFO("Daytona D3DDevice_SetRingBufferParameters exit #{} result={:08X}", n, ctx.r3.u32);
}

// ── Network domain hooks ──────────────────────────────────────────────────────
// NetXNetStartup: NetDll_XNetStartup + XamGetSystemVersion
REX_HOOK_RAW(NetXNetStartup) {
    uint32_t n = daytona_debug::RecordHook(daytona_debug::HookId::kNetXNetStartup, ctx);
    if (ShouldLog(n))
        LogGuestCall("NetXNetStartup enter", n, ctx);
    __imp__sub_8240DA60(ctx, base);
    if (ShouldLog(n))
        REXLOG_INFO("Daytona NetXNetStartup exit #{} result={:08X}", n, ctx.r3.u32);
}

// NetWsaStartup: NetDll_WSAStartup + XamGetSystemVersion
REX_HOOK_RAW(NetWsaStartup) {
    uint32_t n = daytona_debug::RecordHook(daytona_debug::HookId::kNetWsaStartup, ctx);
    if (ShouldLog(n))
        LogGuestCall("NetWsaStartup enter", n, ctx);
    __imp__sub_8240DC38(ctx, base);
    if (ShouldLog(n))
        REXLOG_INFO("Daytona NetWsaStartup exit #{} result={:08X}", n, ctx.r3.u32);
}

// ── XUI / Overlay domain hooks ────────────────────────────────────────────────
// UiShowMessageBoxEx: XamShowMessageBoxUIEx — used for in-game error dialogs
REX_HOOK_RAW(UiShowMessageBoxEx) {
    uint32_t n = daytona_debug::RecordHook(daytona_debug::HookId::kUiShowMessageBoxEx, ctx);
    if (ShouldLog(n))
        LogGuestCall("UiShowMessageBoxEx enter", n, ctx);
    __imp__sub_82210B78(ctx, base);
    if (ShouldLog(n))
        REXLOG_INFO("Daytona UiShowMessageBoxEx exit #{} result={:08X}", n, ctx.r3.u32);
}

// UiShowSignin: XamShowSigninUI
REX_HOOK_RAW(UiShowSignin) {
    uint32_t n = daytona_debug::RecordHook(daytona_debug::HookId::kUiShowSignin, ctx);
    if (ShouldLog(n))
        LogGuestCall("UiShowSignin enter", n, ctx);
    __imp__sub_8220F1D0(ctx, base);
    if (ShouldLog(n))
        REXLOG_INFO("Daytona UiShowSignin exit #{} result={:08X}", n, ctx.r3.u32);
}

// UiShowDirtyDiscError: XamShowDirtyDiscErrorUI. The SDK shows its message and ends the program; noted for a window
// that is closed meanwhile (main.cpp, EndIfDamageShown). A song that is being copied or imported is cancelled first: the
// program ends inside the SDK then, and would leave an unfinished file.
REX_HOOK_RAW(UiShowDirtyDiscError) {
    dt_game_files::NoteDiscError();
    dt_menu::StopMusicWork();
    __imp__sub_8220F250(ctx, base);
}

// ── User / Profile domain hooks ───────────────────────────────────────────────
// UserGetSigninInfo: XamUserGetSigninInfo
REX_HOOK_RAW(UserGetSigninInfo) {
    uint32_t n = daytona_debug::RecordHook(daytona_debug::HookId::kUserGetSigninInfo, ctx);
    if (ShouldLog(n))
        LogGuestCall("UserGetSigninInfo", n, ctx);
    __imp__sub_8220EC88(ctx, base);
}

// VoiceCheckHeadset: XamVoiceHeadsetPresent + XamVoiceIsActiveProcess + XamUserReadProfileSettings
REX_HOOK_RAW(VoiceCheckHeadset) {
    uint32_t n = daytona_debug::RecordHook(daytona_debug::HookId::kVoiceCheckHeadset, ctx);
    if (ShouldLog(n))
        LogGuestCall("VoiceCheckHeadset", n, ctx);
    __imp__sub_82461C58(ctx, base);
}

// ── Session domain hooks ──────────────────────────────────────────────────────
// SessionCreate: XamSessionCreateHandle + XamSessionRefObjByHandle + XMsgStartIORequest
REX_HOOK_RAW(SessionCreate) {
    uint32_t n = daytona_debug::RecordHook(daytona_debug::HookId::kSessionCreate, ctx);
    if (ShouldLog(n))
        LogGuestCall("SessionCreate enter", n, ctx);
    __imp__sub_82459FD0(ctx, base);
    if (ShouldLog(n))
        REXLOG_INFO("Daytona SessionCreate exit #{} result={:08X}", n, ctx.r3.u32);
}

// ── Platform / system domain hooks ───────────────────────────────────────────
// SysPlatformInfo: DbgPrint + ExGetXConfigSetting + XGetAVPack + XGetLanguage — read platform config
REX_HOOK_RAW(SysPlatformInfo) {
    uint32_t n = daytona_debug::RecordHook(daytona_debug::HookId::kSysPlatformInfo, ctx);
    if (ShouldLog(n))
        LogGuestCall("SysPlatformInfo enter", n, ctx);
    __imp__sub_82210CB0(ctx, base);
    if (ShouldLog(n))
        REXLOG_INFO("Daytona SysPlatformInfo exit #{} result={:08X}", n, ctx.r3.u32);
}

// LaunchTitle: XamLoaderLaunchTitle
REX_HOOK_RAW(LaunchTitle) {
    uint32_t n = daytona_debug::RecordHook(daytona_debug::HookId::kLaunchTitle, ctx);
    if (ShouldLog(n))
        LogGuestCall("LaunchTitle", n, ctx);

    char launch_path[256];
    ReadGuestString(base, ctx.r3.u32, launch_path, sizeof(launch_path));
    // Daytona's boot shell relaunches via XamLoaderLaunchTitle (e.g.
    // 'XLNI_DASH_ARCADE'). The recompiled standalone title can't relaunch, so we
    // exit cleanly. (Ignoring it and continuing → heap corruption; see notes.)
    REXLOG_INFO("Daytona requested title launch/exit path='{}'; closing PC port", launch_path);
    // A steering wheel may go on pushing after a program that did not say stop. Half a second at the most. (The
    // window's close button and "title exited" do this in the SDK, and end in the same way.)
    rex::BeginExitWatch(0);
    rex::SetExitStep("the wheel's forces");
    dt_wheel::StopForcesForExit();
    rex::FlushAndEndProcess(0);   // not std::_Exit: on Windows that runs the drivers' exit code, which may hang
}

// ── Crypto hook ───────────────────────────────────────────────────────────────
// CryptoSha: XeCryptSha
REX_HOOK_RAW(CryptoSha) {
    uint32_t n = daytona_debug::RecordHook(daytona_debug::HookId::kCryptoSha, ctx);
    if (ShouldLog(n))
        LogGuestCall("CryptoSha", n, ctx);
    __imp__sub_824F0110(ctx, base);
}

// ── Render pipeline orchestrator hooks ───────────────────────────────────────
// FrameRender (sub_8212B828): called once per frame from FrameEntry.
// Logs on first 5 calls and every 1000 thereafter to trace frame-render cadence.
REX_HOOK_RAW(FrameRender) {
    uint32_t n = daytona_debug::RecordHook(daytona_debug::HookId::kFrameRender, ctx);
    const bool log = n <= 5 || (n % 1000) == 0;
    if (log)
        LogGuestCall("FrameRender", n, ctx);
    __imp__sub_8212B828(ctx, base);
    if (log)
        REXLOG_INFO("Daytona FrameRender exit #{} result={:08X}", n, ctx.r3.u32);

    // DT_DUMP_IMAGE=<file> (dev): at FrameRender call DT_DUMP_IMAGE_AT (default 600) write the
    // game image as it stands in memory, 0x82000000..0x83000000, to that file -- unreadable pages
    // as zeros, so file offset = address - 0x82000000. For reading the game's constants and data
    // tables against the recompiled code.
    static const char* dump_path = std::getenv("DT_DUMP_IMAGE");
    if (dump_path) {
        static const uint32_t dump_at = [] {
            const char* v = std::getenv("DT_DUMP_IMAGE_AT");
            return v ? static_cast<uint32_t>(std::atoi(v)) : 600u;
        }();
        if (n == dump_at) {
            if (FILE* f = std::fopen(dump_path, "wb")) {
                static const uint8_t zeros[0x1000] = {};
                uint32_t readable = 0;
                for (uint32_t ea = 0x82000000u; ea < 0x83000000u; ea += 0x1000) {
                    const bool ok = dt_guest_mem::Readable(ea, 0x1000);
                    std::fwrite(ok ? base + ea : zeros, 1, 0x1000, f);
                    readable += ok ? 1 : 0;
                }
                std::fclose(f);
                REXLOG_WARN("DT_DUMP_IMAGE: wrote 0x82000000..0x83000000 to {} at FrameRender #{} "
                            "({} of 4096 pages readable)", dump_path, n, readable);
            } else {
                REXLOG_WARN("DT_DUMP_IMAGE: cannot write {}", dump_path);
            }
        }
    }
}

// SceneRender (sub_8212B3C8): game code -- checks render-object dirty flags, then
// calls into D3D9's tiling path (D3DDevice_EndTiling).
REX_HOOK_RAW(SceneRender) {
    uint32_t n = daytona_debug::RecordHook(daytona_debug::HookId::kSceneRender, ctx);
    dt_frame_probe::Mark(dt_frame_probe::kScene, static_cast<uint32_t>(ctx.lr), ctx.r1.u32, base);
    const bool log = n <= 5 || (n % 1000) == 0;
    if (log)
        LogGuestCall("SceneRender", n, ctx);
    __imp__sub_8212B3C8(ctx, base);
}

// D3DDevice_EndTiling (sub_8222CB88): D3D9 LIBRARY code, not game code -- ends a
// predicated tiling pass and resolves each tile out of EDRAM. It was previously
// named "Scene3dRender" and described as building the 3D draw list; that was
// wrong. Identified against d3d9.lib from XDK 20500 (tile.obj).
REX_HOOK_RAW(D3DDevice_EndTiling) {
    uint32_t n = daytona_debug::RecordHook(daytona_debug::HookId::kD3DEndTiling, ctx);
    const bool log = n <= 5 || (n % 1000) == 0;
    if (log)
        LogGuestCall("D3DDevice_EndTiling", n, ctx);
    __imp__sub_8222CB88(ctx, base);
}

// ── Shader patching: where the vertex layout actually lands ───────────────────
//
// D3D9 has TWO patch paths, tried in order inside SetPending_Shaders:
//
//   DirectShaderPatch(pDevice, pShader, pDecl, flags)   -- patches the shader's
//       stored microcode IN PLACE. This is the one whose result is visible at
//       shader_object+32, and it is why vs_bbb7/vs_e73e/vs_54cf show patched
//       vfetch operands.
//
//   IncrementalShaderPatchAndLoad(pDevice, int, pShader, pProgramControl,
//                                 pDecl, pVSUcode, pPSUcode, flags)
//       -- the fallback when DirectShaderPatch returns 0. It patches into a
//       SEPARATE ucode buffer (r8 at the call site, computed as
//       shader + *(shader+896) + 872), leaving the stored microcode untouched.
//
// That second path is why vs_0f1a -- 94.6% of all draws, bound with a NULL
// vertex declaration -- never appears patched no matter how long the game runs.
// Its layout exists only in that ucode buffer.
//
// Identified by bit-field signature match against XDK 20500 d3d9.lib
// (DirectShaderPatch 1.000, IncrementalShaderPatchAndLoad 0.944).
// ?SetPending_AluConstants@D3D@@YAXPAVCDevice@1@_KKPAX@Z
//
// The game sets vertex shader constants through the INLINE
// SetVertexShaderConstantF, which writes a shadow inside D3DDevice and emits no
// call at all -- so no hook can see it, and the shadow's offset is not
// documented anywhere we have. But DrawVertices flushes that shadow through
// this function, which receives the array's address as an argument. It is the
// one place the live constants are visible by pointer.
//
// Args (XDK 20500): r3 = CDevice*, r4 = pending mask (which registers are
// dirty), r5 = the constant array, r6 = destination in the command buffer.
REX_HOOK_RAW(sub_822324F8) {
    const uint32_t shader_ea = ctx.r5.u32;
    const uint32_t decl_ea   = ctx.r7.u32;
    const uint32_t ucode_ea  = ctx.r8.u32;
    __imp__sub_822324F8(ctx, base);
    dt_plume::OnIncrementalPatch(shader_ea, decl_ea, ucode_ea, GuestResolveSized, base);
}
