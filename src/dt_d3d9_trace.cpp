// Only the kEntries TABLE below is GENERATED, by
// ../_tools/daytona_d3d9_sigscan/gen_trace.py (in the shared projects/_tools
// tree, outside this repo -- it exists, it is just not reachable from a clone).
//
// Everything after the table is HAND-WRITTEN and would be destroyed by a naive
// regeneration: the argument histograms, the per-draw sequence capture, the
// positive control, and the DT_TRACE_D3D9 gate. Regenerate the table only, and
// paste it back in -- do not overwrite the file.
#include "dt_d3d9_trace.h"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <string>
#include <vector>

#include <fmt/format.h>

#include <rex/logging.h>

namespace dt_d3d9_trace {

const Entry kEntries[kEntryCount] = {
    {0x8213DB98, "sub_8213DB98", "NOT-D3D9:CoproPopPolarPair", 45, 3},
    {0x82161FE0, "sub_82161FE0", "", 64, 5},
    {0x821B7000, "sub_821B7000", "??0Disassembler@D3D@@QAA@P6AJPAXPBDK@Z0P6AJ0KI0I@Z0@Z", 21, 2},
    {0x821C29D0, "sub_821C29D0", "?DoPrint@Disassembler@D3D@@AAAXPBDPAD@Z", 63, 3},
    {0x821DC0E0, "sub_821DC0E0", "D3DDevice_QueryBufferSpace", 75, 1},
    {0x821FDE60, "sub_821FDE60", "", 56, 1},
    {0x82202020, "sub_82202020", "", 54, 1},
    {0x8221D0D0, "sub_8221D0D0", "", 7, 3},
    {0x8221D100, "sub_8221D100", "", 7, 1},
    {0x8221D130, "sub_8221D130", "", 9, 1},
    {0x8221D590, "sub_8221D590", "", 13, 1},
    {0x8221D5F0, "sub_8221D5F0", "", 7, 1},
    {0x8221D620, "sub_8221D620", "", 36, 1},
    {0x8221D7F8, "sub_8221D7F8", "", 14, 1},
    {0x8221D838, "sub_8221D838", "", 7, 2},
    {0x8221D868, "sub_8221D868", "", 9, 2},
    {0x8221DBD8, "sub_8221DBD8", "", 41, 2},
    {0x8221DCA0, "sub_8221DCA0", "", 38, 2},
    {0x8221DD98, "sub_8221DD98", "", 14, 1},
    {0x8221DE98, "sub_8221DE98", "", 2, 1},
    {0x8221DEA8, "sub_8221DEA8", "", 18, 1},
    {0x8221DF00, "sub_8221DF00", "", 16, 1},
    {0x8221DF50, "sub_8221DF50", "", 16, 1},
    {0x8221E690, "sub_8221E690", "", 7, 1},
    {0x8221E970, "sub_8221E970", "", 50, 1},
    {0x8221EB18, "sub_8221EB18", "", 50, 1},
    {0x8221EED8, "sub_8221EED8", "", 23, 4},
    {0x8221EF78, "sub_8221EF78", "", 27, 3},
    {0x8221EFF8, "sub_8221EFF8", "", 27, 3},
    {0x8221F398, "sub_8221F398", "D3DDevice_SetScissorRect", 62, 2},
    {0x8221F490, "sub_8221F490", "D3DDevice_SetStreamSource", 72, 4},
    {0x8221F640, "sub_8221F640", "D3DDevice_GetRenderTarget", 17, 1},
    {0x8221F688, "sub_8221F688", "D3DDevice_GetDepthStencilSurface", 15, 1},
    {0x8221F868, "sub_8221F868", "", 22, 3},
    {0x8221FC10, "sub_8221FC10", "", 3, 1},
    {0x8221FC20, "sub_8221FC20", "D3DDevice_SetViewport", 32, 3},
    {0x822203C0, "sub_822203C0", "D3DResource_GetType", 35, 1},
    {0x82221700, "sub_82221700", "D3DResource_Release", 32, 6},
    {0x82221818, "sub_82221818", "D3DDevice_InvalidateGpuCache", 64, 2},
    {0x82221918, "sub_82221918", "D3DDevice_DrawVertices", 261, 1},
    {0x82222B70, "sub_82222B70", "", 8, 2},
    {0x82222B90, "sub_82222B90", "", 7, 3},
    {0x82222BB0, "sub_82222BB0", "", 1, 2},
    {0x822230A8, "sub_822230A8", "XMicrocodeShaderForEachInstruction", 93, 2},
    {0x82223668, "sub_82223668", "", 54, 3},
    {0x82223740, "sub_82223740", "", 54, 3},
    {0x82223818, "sub_82223818", "", 23, 3},
    {0x82223878, "sub_82223878", "", 23, 3},
    {0x822238D8, "sub_822238D8", "", 21, 3},
    {0x82223930, "sub_82223930", "", 21, 3},
    {0x82223988, "sub_82223988", "", 20, 4},
    {0x82223A10, "sub_82223A10", "D3DDevice_SetPixelShader", 111, 1},
    {0x82223BD0, "sub_82223BD0", "D3DDevice_SetVertexShader", 115, 3},
    {0x82223DA0, "sub_82223DA0", "D3DDevice_SetVertexDeclaration", 5, 2},
    {0x82224010, "sub_82224010", "", 1, 1},
    {0x82224018, "sub_82224018", "", 4, 1},
    {0x82224D40, "sub_82224D40", "", 10, 2},
    {0x82224D68, "sub_82224D68", "", 5, 2},
    {0x82224D80, "sub_82224D80", "", 5, 4},
    {0x82224D98, "sub_82224D98", "", 5, 3},
    {0x82224DB0, "sub_82224DB0", "", 5, 3},
    {0x82224DC8, "sub_82224DC8", "", 6, 1},
    {0x82224DE0, "sub_82224DE0", "", 12, 7},
    {0x82224E10, "sub_82224E10", "", 5, 4},
    {0x82224E28, "sub_82224E28", "", 5, 1},
    {0x822250D8, "sub_822250D8", "", 2, 5},
    {0x822253C0, "sub_822253C0", "", 22, 1},
    {0x82225418, "sub_82225418", "", 22, 1},
    {0x822267F8, "sub_822267F8", "", 31, 3},
    {0x82226878, "sub_82226878", "", 5, 1},
    {0x822274D0, "sub_822274D0", "", 19, 3},
    {0x822280D0, "sub_822280D0", "", 5, 3},
    {0x822280E8, "sub_822280E8", "", 5, 3},
    {0x82228100, "sub_82228100", "", 1, 3},
    {0x82228790, "sub_82228790", "", 1, 9},
    {0x82228798, "sub_82228798", "", 1, 4},
    {0x822287A0, "sub_822287A0", "", 1, 3},
    {0x822287A8, "sub_822287A8", "", 5, 3},
    {0x822287C0, "sub_822287C0", "", 5, 3},
    {0x822287D8, "sub_822287D8", "", 5, 3},
    {0x822287F0, "sub_822287F0", "", 5, 4},
    {0x82228808, "sub_82228808", "", 1, 3},
    {0x82228810, "sub_82228810", "", 1, 4},
    {0x82228818, "sub_82228818", "", 1, 4},
    {0x82228978, "sub_82228978", "", 5, 3},
    {0x82228990, "sub_82228990", "", 17, 9},
    {0x822289D8, "sub_822289D8", "", 1, 2},
    {0x822289E0, "sub_822289E0", "", 44, 1},
    {0x82229388, "sub_82229388", "D3DDevice_Suspend", 38, 2},
    {0x82229420, "sub_82229420", "D3DDevice_Resume", 33, 2},
    {0x822298B0, "sub_822298B0", "", 34, 3},
    {0x82229A70, "sub_82229A70", "", 5, 1},
    {0x82229AF8, "sub_82229AF8", "?BlockSizeOfGpuFormat@D3D@@YAXKPAK0@Z", 38, 2},
    {0x82229C18, "sub_82229C18", "?AlignTextureDimensions@D3D@@YAKPAK00KKKH@Z", 72, 1},
    {0x8222A0B8, "sub_8222A0B8", "?GetMipTailLevelOffsetCoords@D3D@@YAKKKKKKKKPAI00@Z", 86, 1},
    {0x8222A860, "sub_8222A860", "?SetTextureHeader@D3D@@YAXW4_D3DRESOURCETYPE@@IIIIKW4_D3DFORMAT@@W4MIPPACKINGTYPE@1@KHIPAUD3DBaseTexture@@PAK4@Z", 189, 1},
    {0x8222AB58, "sub_8222AB58", "?SetSurfaceHeader@D3D@@YAXIIW4_D3DFORMAT@@W4_D3DMULTISAMPLE_TYPE@@PBU_D3DSURFACE_PARAMETERS@@PAUD3DSurface@@PAK4@Z", 156, 1},
    {0x8222ADC8, "sub_8222ADC8", "", 4, 1},
    {0x8222ADD8, "sub_8222ADD8", "", 7, 1},
    {0x8222ADF8, "sub_8222ADF8", "", 7, 1},
    {0x8222B070, "sub_8222B070", "D3DDevice_SetTexture", 99, 2},
    {0x8222B200, "sub_8222B200", "", 19, 1},
    {0x8222C390, "sub_8222C390", "D3DDevice_ClearF", 0, 0},
    {0x8222C6A8, "sub_8222C6A8", "D3DDevice_SetPredication", 92, 3},
    {0x8222C818, "sub_8222C818", "D3DDevice_BeginTiling", 219, 1},
    {0x8222DA70, "sub_8222DA70", "D3DDevice_ResolveEx", 0, 0},
    {0x82230DB0, "sub_82230DB0", "", 58, 1},
    {0x82233260, "sub_82233260", "D3DVertexShader_Bind", 93, 1},
    {0x822337F0, "sub_822337F0", "", 23, 2},
    {0x82295A08, "sub_82295A08", "", 103, 1},
    {0x822BD598, "sub_822BD598", "", 58, 13},
    {0x822FE328, "sub_822FE328", "?bfi@D3D@@YAXPAEKKJ@Z", 39, 10},
    {0x8232BDF0, "sub_8232BDF0", "", 34, 3},
    {0x82345D58, "sub_82345D58", "", 92, 3},
    {0x823CB3C0, "sub_823CB3C0", "?WriteData@CCapture@D3D@@QAAXW4RecordType@@PBXKKKK@Z", 47, 10},
    {0x823DBDF8, "sub_823DBDF8", "", 62, 2},
    {0x82441640, "sub_82441640", "", 57, 4},
    {0x8248EB18, "sub_8248EB18", "", 49, 1},
    {0x824C8668, "sub_824C8668", "", 186, 4},
    {0x824CAFF0, "sub_824CAFF0", "", 19, 1},
    {0x824DA560, "sub_824DA560", "?ReportUnexpectedMemexport@D3D@@YAXH@Z", 2, 2},
    {0x824F2A20, "sub_824F2A20", "", 36, 1},
    {0x824F7D28, "sub_824F7D28", "", 49, 1},
    {0x824F8C60, "sub_824F8C60", "?DoDisassembly_InstructionCallback@Disassembler@D3D@@AAAJKKPATGPUSHADER_INSTRUCTION@@@Z", 774, 1},
    {0x824F9AA0, "sub_824F9AA0", "XDisassembleMicrocodeShaderRaw", 69, 1},
};

namespace {

struct Slot {
    std::atomic<uint32_t> count{0};
    std::atomic<bool>     captured{false};
    uint32_t r3{}, r4{}, r5{}, r6{}, r7{}, lr{};
};

Slot g_slots[kEntryCount];
std::atomic<uint64_t> g_total{0};
std::atomic<uint32_t> g_dumps{0};
std::atomic<uint64_t> g_frames{0};

// Entry points that MUST fire if the hook layer is linked and the game renders
// at all. If these read zero the whole table is meaningless -- say so, rather
// than presenting an empty profile as if it were a finding.
constexpr size_t kControls[] = {30, 39, 100};

// ---- per-draw call-sequence capture ----------------------------------------
// Call COUNTS tell you frequency; building a renderer needs call ORDER around a
// draw -- which state is set per-draw, which is left standing from the previous
// one. D3DDevice_DrawVertices delimits a state block, so we snapshot the calls
// between consecutive draws for the first few draws of a few different frames.
constexpr size_t kDrawIndex   = 39;
constexpr size_t kSeqCapacity = 512;   // calls captured per draw block
constexpr size_t kSeqBlocks   = 12;    // draw blocks retained

struct SeqBlock {
    uint64_t frame = 0;
    uint32_t draw  = 0;
    uint32_t len   = 0;
    bool     overflowed = false;
    uint16_t entries[kSeqCapacity]{};
};

SeqBlock g_blocks[kSeqBlocks];
std::atomic<uint32_t> g_block_count{0};
// Single-writer scratch: Daytona issues its draw calls from one render thread
// (confirmed in the phase-0 trace -- every render hook logged the same thread
// id). If that ever stops holding, the worst case is an interleaved block, not
// a crash: len is clamped and the buffer is fixed-size.
uint16_t g_scratch[kSeqCapacity];
uint32_t g_scratch_len = 0;
bool     g_scratch_overflow = false;
std::atomic<uint32_t> g_draws{0};
std::atomic<bool> g_seq_printed{false};
uint32_t g_last_draw_total = 0;   // frame-tick thread only
uint32_t g_draw_baseline   = 0;

// ---- first-argument histogram ----------------------------------------------
// r4 is the first meaningful argument on nearly every D3D9 entry point (the
// sampler index, stream number, primitive type, render-state value, ...), since
// r3 is always the D3DDevice*. Knowing its DISTINCT values is what tells a
// renderer author how wide each case actually has to be: which samplers exist,
// how many vertex streams, which primitive topologies are used at all. Static
// analysis cannot answer that; only a run can.
// r4..r7 are tracked because the interesting scalar is not always r4:
//   DrawVertices(dev, PrimitiveType, StartVertex, VertexCount)  -> r4, r6
//   SetStreamSource(dev, Stream, pVB, Offset, Stride, ...)      -> r4, r7 (stride
//     is the vertex size, i.e. the layout the host renderer must reproduce)
//   SetTexture(dev, Sampler, pTex, ...)                         -> r4
constexpr size_t kArgSlots = 12;
constexpr size_t kArgRegs  = 4;   // r4, r5, r6, r7

struct ArgHist {
    uint32_t value[kArgSlots]{};
    uint32_t count[kArgSlots]{};
    uint32_t distinct = 0;
    uint32_t overflow = 0;   // distinct values beyond kArgSlots
};

ArgHist g_args[kEntryCount][kArgRegs];

void NoteArg(size_t index, size_t reg, uint32_t v) {
    ArgHist& h = g_args[index][reg];
    // Read distinct ONCE into a local and bound every access by it. Re-reading
    // h.distinct between the bounds check and the store lets two threads both
    // see kArgSlots-1, both store, and both increment -- walking distinct past
    // the array and turning the next call into an out-of-bounds write. A lost
    // update here is harmless; an OOB write corrupts the neighbouring histogram.
    const uint32_t d = h.distinct < kArgSlots ? h.distinct : kArgSlots;
    for (uint32_t i = 0; i < d; ++i) {
        if (h.value[i] == v) { ++h.count[i]; return; }
    }
    if (d < kArgSlots) {
        h.value[d] = v;
        h.count[d] = 1;
        h.distinct = d + 1;
    } else {
        ++h.overflow;
    }
}

// A counter bump WITHOUT a locked read-modify-write. fetch_add is a `lock xadd`,
// and the untraced path below did three of them on every intercepted D3D9 call
// -- thousands a frame, about 1 % of the game's main thread in a 2026-12-18
// profile. A plain load and store is a couple of ordinary instructions. Two
// threads bumping at once can lose a count; for a positive control, a "how
// many entry points fired" tally and a dump cadence that is harmless, and the
// calls come from one render thread anyway (see g_scratch below).
template <typename T>
T Bump(std::atomic<T>& a) {
    const T v = a.load(std::memory_order_relaxed);
    a.store(v + 1, std::memory_order_relaxed);
    return v;
}

}  // namespace

bool TraceEnabled();

namespace {
// TraceEnabled() read once, at start-up. Record() used to ask the function on
// every call, and its function-local static pays a thread-safe-init guard check
// each time; this is one plain load. (Nothing calls Record before main: the
// hooks only run once the guest does.)
const bool g_trace_on = TraceEnabled();

// The untraced summary lines repeat all run long (one a second, and one every
// 600 frames) and were most of a player's log. Since 2026-12-18 the first
// `keep_first` of each print, then one in ten; under DT_TRACE_D3D9=1 all of them.
std::atomic<uint32_t> g_periodic_dumps{0};
std::atomic<uint32_t> g_tick_dumps{0};
bool KeepRepeating(std::atomic<uint32_t>& count, uint32_t keep_first) {
    if (g_trace_on) return true;
    const uint32_t n = count.fetch_add(1, std::memory_order_relaxed) + 1;
    return n <= keep_first || (n - keep_first) % 10u == 0u;
}
}  // namespace

void Record(size_t index, const PPCContext& ctx) {
    if (index >= kEntryCount) return;
    Slot& s = g_slots[index];

    // The untraced path, i.e. normal play: only the unconditional counting the
    // comments below explain, done with unlocked bumps (see Bump). Same counters, same dump
    // cadence, same summary line as before 2026-12-18; only cheaper.
    if (!g_trace_on) {
        Bump(s.count);
        if (index == kDrawIndex) Bump(g_draws);
        const uint64_t v0 = Bump(g_total);
        if (v0 != 0u && (v0 % 500000u) == 0u && KeepRepeating(g_periodic_dumps, 10)) {
            Dump("periodic");
        }
        return;
    }

    // From here on DT_TRACE_D3D9=1: exactly the old behaviour, locked counts.
    s.count.fetch_add(1, std::memory_order_relaxed);

    // Draw counting is unconditional, and must stay outside the capture guard
    // below. It used to live inside it, which meant it stopped counting once the
    // 12 sample blocks were full -- at roughly frame 89 on a race scene, before
    // OnFrame() arms its baseline at frame 120. So `per` was 0 forever, the
    // baseline was never set, and the SCENE CHANGE detector could not fire at
    // all. (That is why the attract sweep found it useless as a course marker.)
    if (index == kDrawIndex) g_draws.fetch_add(1, std::memory_order_relaxed);

    // Everything below is phase-0 profiling: argument histograms and per-draw
    // call-order capture. It is only ever read out of the census, so it now
    // rides the same DT_TRACE_D3D9 switch that prints the census, instead of
    // costing every intercepted call forever. NoteArg alone is four linear scans
    // of up to twelve slots -- up to 48 comparisons per call, on 125 entry
    // points, one of which the guest calls 1.33M times a run.
    //
    // What stays unconditional is the counting above, because that is what keeps
    // the positive control and the one-line summary honest with the census off.
    // (With the census off that counting is the early return at the top.)

    if (!s.captured.load(std::memory_order_relaxed)) {
        s.r3 = ctx.r3.u32; s.r4 = ctx.r4.u32; s.r5 = ctx.r5.u32;
        s.r6 = ctx.r6.u32; s.r7 = ctx.r7.u32;
        s.lr = static_cast<uint32_t>(ctx.lr);
        s.captured.store(true, std::memory_order_relaxed);
    }
    NoteArg(index, 0, ctx.r4.u32);
    NoteArg(index, 1, ctx.r5.u32);
    NoteArg(index, 2, ctx.r6.u32);
    NoteArg(index, 3, ctx.r7.u32);

    // Per-draw sequence capture. Sampled, not continuous: we want a handful of
    // representative draw blocks, not a 4-million-entry firehose.
    if (g_block_count.load(std::memory_order_relaxed) < kSeqBlocks) {
        if (index == kDrawIndex) {
            const uint32_t d = g_draws.load(std::memory_order_relaxed);
            // Sample early draws, then spread out to catch later render states.
            if (d <= 4 || d == 64 || d == 256 || d == 1024 || d == 4096 || (d % 20000) == 0) {
                const uint32_t b = g_block_count.fetch_add(1, std::memory_order_relaxed);
                if (b < kSeqBlocks) {
                    SeqBlock& blk = g_blocks[b];
                    blk.frame = g_frames.load(std::memory_order_relaxed);
                    blk.draw  = d;
                    blk.len   = g_scratch_len < kSeqCapacity ? g_scratch_len : kSeqCapacity;
                    blk.overflowed = g_scratch_overflow;
                    for (uint32_t i = 0; i < blk.len; ++i) blk.entries[i] = g_scratch[i];
                }
            }
            g_scratch_len = 0;
            g_scratch_overflow = false;
        } else if (g_scratch_len < kSeqCapacity) {
            g_scratch[g_scratch_len++] = static_cast<uint16_t>(index);
        } else {
            g_scratch_overflow = true;
        }
    }

    // Periodic dump without touching a clock on the hot path.
    // NB: must skip v==0 -- dumping on the very first intercepted call reports a
    // control failure before the game has begun rendering, which reads as "the
    // hooks are not linked" when in fact they are.
    const uint64_t v = g_total.fetch_add(1, std::memory_order_relaxed);
    if (v != 0u && (v % 500000u) == 0u) Dump("periodic");
}

void OnFrame() {
    const uint64_t f = g_frames.fetch_add(1, std::memory_order_relaxed) + 1;

    // "Did we leave the menu?" detector.
    //
    // The phase-0 trace was taken on a screen that never advanced, and that was
    // only noticed afterwards by eyeballing the numbers. Draws-per-frame is the
    // sharpest available proxy for a scene change (a Model 2 race scene cannot
    // possibly draw ~19 quads/frame), so watch it live and say so loudly instead
    // of leaving it to be inferred from a table later.
    const uint32_t draws = g_draws.load(std::memory_order_relaxed);
    const uint32_t per   = static_cast<uint32_t>(draws - g_last_draw_total);
    g_last_draw_total = draws;
    if (g_draw_baseline == 0 && f > 120 && per > 0) {
        g_draw_baseline = per;
        REXLOG_WARN("D3D9 TRACE: draws/frame baseline = {} at frame {}", per, f);
    } else if (g_draw_baseline != 0 && per > 0) {
        const uint32_t hi = g_draw_baseline * 3, lo = g_draw_baseline / 3;
        if (per > hi || per < lo) {
            REXLOG_WARN("D3D9 TRACE: *** SCENE CHANGE *** draws/frame {} -> {} at frame {} "
                        "(baseline was {})", g_draw_baseline, per, f, g_draw_baseline);
            g_draw_baseline = per;
            Dump("scene change");
        }
    }

    if ((f == 60 || (f % 600) == 0) && KeepRepeating(g_tick_dumps, 5)) Dump("frame tick");
}

// The full census is ~480 lines and it is dumped at frame 60, at every scene
// change, and every 600 frames -- which is 6,000+ lines before a default run
// reaches a race, i.e. the log is almost entirely this table. It is a phase-0
// instrument, not a permanent one, so it prints only under DT_TRACE_D3D9=1.
//
// What survives the gate is one summary line per dump (so the cadence and the
// call volume are still on the record) and, unconditionally, the POSITIVE
// CONTROL failure: "the hook layer is not intercepting" is the one thing this
// file must never fall silent about.
//
// The same switch also gates COLLECTION in Record() -- see there. One lever, so
// the census can never disagree with the data behind it.
bool TraceEnabled() {
    static const bool on = [] {
        const char* p = std::getenv("DT_TRACE_D3D9");
        return p != nullptr && std::atoi(p) != 0;
    }();
    return on;
}

void Dump(const char* reason) {
    const uint32_t n      = g_dumps.fetch_add(1, std::memory_order_relaxed) + 1;
    const uint64_t frames = g_frames.load(std::memory_order_relaxed);

    uint32_t control_total = 0;
    for (size_t i : kControls) control_total += g_slots[i].count.load(std::memory_order_relaxed);

    size_t fired = 0;
    for (size_t i = 0; i < kEntryCount; ++i)
        if (g_slots[i].count.load(std::memory_order_relaxed)) ++fired;

    if (!TraceEnabled()) {
        if (control_total == 0) {
            REXLOG_ERROR("D3D9 TRACE POSITIVE CONTROL FAILED ({}, dump #{}, frames={}): no control "
                         "entry point fired -- the hook layer is NOT intercepting", reason, n,
                         frames);
            return;
        }
        REXLOG_WARN("D3D9 trace ({}) dump #{}: frames={} {} of {} entry points fired, {} calls "
                    "(set DT_TRACE_D3D9=1 for the full census)",
                    reason, n, frames, fired, kEntryCount,
                    g_total.load(std::memory_order_relaxed));
        return;
    }

    REXLOG_WARN("===== D3D9 CALL TRACE ({}) dump #{} frames={} =====", reason, n, frames);

    if (frames == 0) {
        REXLOG_ERROR("D3D9 TRACE: frame count is 0 -- the game has not presented a frame.");
        REXLOG_ERROR("Nothing below can be read as 'this entry point is unused'; the render");
        REXLOG_ERROR("path simply has not run yet. Re-run for longer or check boot progress.");
    }

    if (control_total == 0) {
        REXLOG_ERROR("D3D9 TRACE POSITIVE CONTROL FAILED: no control entry point fired.");
        for (size_t i : kControls)
            REXLOG_ERROR("   control {} {} -- 0 calls", kEntries[i].sym,
                         kEntries[i].name[0] ? kEntries[i].name : "(unidentified)");
        REXLOG_ERROR("The hook layer is NOT intercepting. The table below is INVALID --");
        REXLOG_ERROR("it is NOT evidence that these entry points are unused.");
    } else {
        REXLOG_WARN("positive control OK: {} calls across {} control points",
                    control_total, sizeof(kControls) / sizeof(kControls[0]));
    }

    std::vector<size_t> order(kEntryCount);
    for (size_t i = 0; i < kEntryCount; ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [](size_t a, size_t b) {
        return g_slots[a].count.load(std::memory_order_relaxed) >
               g_slots[b].count.load(std::memory_order_relaxed);
    });

    REXLOG_WARN("{} of {} hooked entry points fired; {} total intercepted calls",
                fired, kEntryCount, g_total.load(std::memory_order_relaxed));
    REXLOG_WARN("{:>11}  {:>8}  {:<14} {:<46} {:>5}  {}",
                "CALLS", "PER-FRAME", "GUEST", "D3D9 SYMBOL", "INSN", "FIRST ARGS");
    for (size_t i : order) {
        const uint32_t c = g_slots[i].count.load(std::memory_order_relaxed);
        if (c == 0) continue;
        const Entry& e = kEntries[i];
        const Slot&  s = g_slots[i];
        const double per = frames ? static_cast<double>(c) / static_cast<double>(frames) : 0.0;
        REXLOG_WARN("{:>11}  {:>8.1f}  {:<14} {:<46} {:>5}  r3={:08X} r4={:08X} r5={:08X} r6={:08X} lr={:08X}",
                    c, per, e.sym, e.name[0] ? e.name : "(unidentified)", e.ninsn,
                    s.r3, s.r4, s.r5, s.r6, s.lr);
    }

    REXLOG_WARN("-- reachable but never fired ({}) --", kEntryCount - fired);
    for (size_t i = 0; i < kEntryCount; ++i) {
        if (g_slots[i].count.load(std::memory_order_relaxed)) continue;
        const Entry& e = kEntries[i];
        REXLOG_WARN("   {:<14} {:<46} ({} static game callers)",
                    e.sym, e.name[0] ? e.name : "(unidentified)", e.game_callers);
    }
    // First-argument distributions for the entry points that fire often enough to
    // matter. Narrow distributions are the useful result: "only samplers 0 and 1"
    // or "only one primitive type" each collapse a whole branch of the renderer.
    REXLOG_WARN("-- argument distributions (r4..r7), entries with >1000 calls --");
    static const char* kRegName[kArgRegs] = {"r4", "r5", "r6", "r7"};
    for (size_t i : order) {
        const uint32_t c = g_slots[i].count.load(std::memory_order_relaxed);
        if (c < 1000) continue;
        const Entry& e = kEntries[i];
        REXLOG_WARN("   {:<14} {}", e.sym, e.name[0] ? e.name : "(unidentified)");
        for (size_t r = 0; r < kArgRegs; ++r) {
            const ArgHist& h = g_args[i][r];
            if (h.distinct == 0) continue;
            // A register with one value is either a genuine constant or an
            // unused argument slot; either way it is worth seeing.
            std::string vals;
            for (uint32_t k = 0; k < h.distinct && k < kArgSlots; ++k) {
                if (!vals.empty()) vals += " ";
                vals += fmt::format("{:X}({})", h.value[k], h.count[k]);
            }
            REXLOG_WARN("        {} {:>2} distinct{:<6} {}",
                        kRegName[r], h.distinct, h.overflow ? "+more" : "", vals);
        }
    }

    // Per-draw call sequences: what state the game sets between consecutive draws.
    // Printed ONCE (when the last block is captured) and again on shutdown -- the
    // blocks never change after capture, and reprinting them on every periodic
    // dump rotated the log file and buried everything else.
    const uint32_t nb = g_block_count.load(std::memory_order_relaxed);
    const bool final_dump = reason && reason[0] == 's';   // "shutdown"
    if (nb < kSeqBlocks && !final_dump) {
        REXLOG_WARN("-- per-draw call sequences: {}/{} blocks captured so far --", nb, kSeqBlocks);
        REXLOG_WARN("===== end D3D9 CALL TRACE =====");
        return;
    }
    if (!final_dump && g_seq_printed.exchange(true, std::memory_order_relaxed)) {
        REXLOG_WARN("-- per-draw call sequences: {} blocks (already printed above) --", nb);
        REXLOG_WARN("===== end D3D9 CALL TRACE =====");
        return;
    }
    REXLOG_WARN("-- per-draw call sequences ({} blocks captured) --",
                nb < kSeqBlocks ? nb : kSeqBlocks);
    for (uint32_t b = 0; b < nb && b < kSeqBlocks; ++b) {
        const SeqBlock& blk = g_blocks[b];
        REXLOG_WARN("  [draw #{} @ frame {}] {} calls before this draw{}",
                    blk.draw, blk.frame, blk.len, blk.overflowed ? " (TRUNCATED)" : "");
        // Run-length encode: the game re-sets the same state repeatedly, and the
        // raw list is unreadable without collapsing runs.
        uint32_t i = 0;
        while (i < blk.len) {
            const uint16_t e = blk.entries[i];
            uint32_t run = 1;
            while (i + run < blk.len && blk.entries[i + run] == e) ++run;
            const Entry& en = kEntries[e];
            if (run > 1)
                REXLOG_WARN("      {}x {:<14} {}", run, en.sym,
                            en.name[0] ? en.name : "(unidentified)");
            else
                REXLOG_WARN("         {:<14} {}", en.sym,
                            en.name[0] ? en.name : "(unidentified)");
            i += run;
        }
    }
    REXLOG_WARN("===== end D3D9 CALL TRACE =====");
}

}  // namespace dt_d3d9_trace
