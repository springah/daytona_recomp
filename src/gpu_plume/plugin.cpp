// rexgpu-plume -- the GPU plugin for Daytona's native renderer.
//
// This plugin does NOT draw. That is deliberate, and it is the whole design.
//
// Daytona's native renderer (src/dt_plume.cpp, DT_PLUME=1) is driven by the
// game's intercepted D3D9 calls, not by the PM4 ring: by the time a packet
// reaches the ring the draw has already been recorded through the hooks. So
// replacing rexglue's Xenos emulation does not mean reimplementing it -- the
// drawing already has another route.
//
// What it DOES mean was measured, not guessed. Running with no GPU plugin at
// all (DT_PLUME_NOGPU=1, commit e5c1bdc) gets the guest through boot and shader
// creation and then hangs before the first draw, because a GPU is not only a
// thing that draws. It is also:
//
//   1. a vblank tick, and the interrupt callback the guest waits on;
//   2. the GPU register window at 0x7FC80000;
//   3. something that drains the ring, so the guest does not block writing
//      into one it believes is full.
//
// All three are BOOKKEEPING, and none of them needs to DRAW. This plugin
// supplies exactly those three and discards the draws, which makes
//   --gpu_plugin=plume   vs   --gpu_plugin=xenos
// a no-rebuild A/B between "the native renderer draws" and "Xenos emulation
// draws", with the guest equally happy either way.
//
// ⚠ Presentation stays with the app. dt_plume owns its own window and
// swapchain (commit 997456c), so has_presentation() is false and provider()
// and presenter() stay null. A plugin that claimed presentation would have to
// hand ReXApp a GraphicsProvider it cannot build without a backend.

#include <rex/system/gpu_plugin.h>

#include <rex/chrono/clock.h>
#include <rex/cvar.h>
#include <rex/kernel/xboxkrnl/video.h>
#include <rex/logging.h>
#include <rex/memory/ring_buffer.h>
#include <rex/memory/utils.h>
#include <rex/platform.h>
#include <rex/system/function_dispatcher.h>
#include <rex/system/interfaces/graphics.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xmemory.h>
#include <rex/system/xthread.h>
#include <rex/system/xvideo.h>
#include <rex/thread.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <mutex>
#include <cstring>
#include <thread>
#include <vector>

// For the vblank thread's precise wait (VsyncLoop): a high-resolution waitable timer on Windows,
// clock_nanosleep on Linux. macOS keeps the 1 ms sleep and needs neither.
#if REX_PLATFORM_WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002   // Windows 10 1803 and later
#endif
#elif REX_PLATFORM_LINUX
#include <cerrno>
#include <time.h>
#endif

// The rate of the vblank tick handed to the game. Not a player's setting: the port's frame-rate
// mode (src/dt_fps_blend.cpp) sets it, and keeps the game at 60 steps a second while it does.
// A setting rather than a function call because this plugin is a separate library in the
// shared build and only has the runtime in common with the game's executable.
REXCVAR_DEFINE_INT32(plume_vblank_hz, 60, "GPU",
                     "Native renderer: vblank ticks per second. Set by the frame-rate mode; "
                     "anything but 60 without that mode changes the game's speed.");

namespace {

// X_STATUS is a typedef in namespace rex, but X_STATUS_SUCCESS and friends are
// MACROS that cast to an unqualified X_STATUS -- writing the qualified form
// expands to `rex::((X_STATUS)0)`, which does not compile. Pull the name in
// once and use both unqualified.
using rex::X_STATUS;

// The register window the guest reaches through MMIO. Register index is
// (addr & 0xFFFF) / 4, so the file has to cover the whole 16-bit space.
constexpr uint32_t kRegisterCount = 0x5003;

// Register indices we have to answer for by name. Values copied from
// rexglue's own GraphicsSystem::ReadRegister/WriteRegister -- these are what
// the guest's D3D9 runtime actually reads, and inventing our own answers here
// would be inventing hardware.
constexpr uint32_t kReg_RB_EDRAM_TIMING = 0x0F00;
constexpr uint32_t kReg_RB_BC_CONTROL = 0x0F01;
constexpr uint32_t kReg_CP_RB_RPTR = 0x01C4;
constexpr uint32_t kReg_CP_RB_WPTR = 0x01C5;
constexpr uint32_t kReg_D1MODE_V_COUNTER = 0x194C;
constexpr uint32_t kReg_INTERRUPT_STATUS = 0x1951;
constexpr uint32_t kReg_D1MODE_VIEWPORT_SIZE = 0x1961;
constexpr uint32_t kReg_COHER_STATUS_HOST = 0x0A31;
constexpr uint32_t kReg_SCRATCH_UMSK = 0x01DC;
constexpr uint32_t kReg_SCRATCH_ADDR = 0x01DD;
constexpr uint32_t kReg_SCRATCH_REG0 = 0x0578;   // "interrupt sync" per the table
constexpr uint32_t kReg_VGT_EVENT_INITIATOR = 0x21F9;
constexpr uint32_t kReg_PA_SC_VIZ_QUERY_STATUS_0 = 0x0C44;
constexpr uint32_t kReg_PA_SC_VIZ_QUERY_STATUS_1 = 0x0C45;

// The guest's "nothing written yet" sentinel for the ring write pointer, as
// used by rexglue's command processor.
constexpr uint32_t kWritePointerUnset = 0xBAADF00D;

class PlumeGraphicsSystem final : public rex::system::IGraphicsSystem {
 public:
  PlumeGraphicsSystem() { std::memset(registers_, 0, sizeof(registers_)); }
  ~PlumeGraphicsSystem() override { Shutdown(); }

  // No host presentation: dt_plume owns its own window and swapchain.
  X_STATUS SetupPresentation(rex::ui::WindowedAppContext* app_context) override {
    (void)app_context;
    REXLOG_INFO("rexgpu-plume: no host presentation -- the native renderer owns its window");
    return X_STATUS_SUCCESS;
  }

  bool has_presentation() const override { return false; }

  X_STATUS SetupGuestGpu(rex::runtime::FunctionDispatcher* function_dispatcher,
                         rex::system::KernelState* kernel_state) override {
    if (function_dispatcher == nullptr || kernel_state == nullptr) {
      REXLOG_ERROR("rexgpu-plume: SetupGuestGpu called without a dispatcher or kernel state");
      return X_STATUS_INVALID_PARAMETER;
    }
    function_dispatcher_ = function_dispatcher;
    kernel_state_ = kernel_state;
    memory_ = kernel_state->memory();

    // The GPU register window, 0x7FC80000-0x7FC8FFFF. Without it every guest
    // register access faults instead of reading a value.
    if (!memory_->AddVirtualMappedRange(
            0x7FC80000, 0xFFFF0000, 0x0000FFFF, this,
            reinterpret_cast<rex::runtime::MMIOReadCallback>(ReadRegisterThunk),
            reinterpret_cast<rex::runtime::MMIOWriteCallback>(WriteRegisterThunk))) {
      REXLOG_ERROR("rexgpu-plume: could not map the GPU register window at 0x7FC80000");
      return X_STATUS_UNSUCCESSFUL;
    }

    workers_running_ = true;

    // The ring drainer. It walks the PM4 stream for the packets that write
    // guest memory and discards the rest -- see DrainLoop for why discarding
    // everything is not enough.
    drain_thread_ = rex::system::object_ref<rex::system::XHostThread>(
        new rex::system::XHostThread(kernel_state_, 128 * 1024, 0, [this]() {
            DrainLoop();
            return 0;
        }));
    drain_thread_->set_name("plume ring drain");
    drain_thread_->Create();

    // The vblank tick. This is the one the guest was actually waiting on.
    vsync_thread_ = rex::system::object_ref<rex::system::XHostThread>(
        new rex::system::XHostThread(kernel_state_, 128 * 1024, 0, [this]() {
            VsyncLoop();
            return 0;
        }));
    vsync_thread_->set_name("plume vsync");
    vsync_thread_->Create();

    REXLOG_INFO("rexgpu-plume: guest GPU up -- registers mapped, ring drainer and vblank running "
                "(no draws are executed; drawing comes from the D3D9 hooks)");
    return X_STATUS_SUCCESS;
  }

  void SetInterruptCallback(uint32_t callback, uint32_t user_data) override {
    interrupt_callback_ = callback;
    interrupt_callback_data_ = user_data;
    REXLOG_INFO("rexgpu-plume: SetInterruptCallback({:08X}, {:08X})", callback, user_data);
  }

  void InitializeRingBuffer(uint32_t ptr, uint32_t size_log2) override {
    read_ptr_ = 0;
    ring_ptr_ = ptr;
    // Matches rexglue's CommandProcessor::InitializeRingBuffer: the guest
    // stores log2 of the size in QUADWORDS, hence the +3.
    ring_size_ = uint32_t(1) << (size_log2 + 3);
    REXLOG_INFO("rexgpu-plume: ring buffer at {:08X}, {} bytes", ptr, ring_size_);
  }

  void EnableReadPointerWriteBack(uint32_t ptr, uint32_t block_size_log2) override {
    (void)block_size_log2;   // we write back on every drain, so the frequency
                             // hint only ever makes us MORE prompt
    read_ptr_writeback_ = ptr;
    REXLOG_INFO("rexgpu-plume: read-pointer write-back to {:08X}", ptr);
  }

  void Shutdown() override {
    if (!workers_running_.exchange(false)) return;
    for (auto* t : {&drain_thread_, &vsync_thread_}) {
      if (*t) {
        (*t)->Wait(0, 0, 0, nullptr);
        t->reset();
      }
    }
    REXLOG_INFO("rexgpu-plume: shut down");
  }

 private:
  static uint32_t ReadRegisterThunk(void* ppc_context, PlumeGraphicsSystem* self, uint32_t addr) {
    (void)ppc_context;
    return self->ReadRegister(addr);
  }
  static void WriteRegisterThunk(void* ppc_context, PlumeGraphicsSystem* self, uint32_t addr,
                                 uint32_t value) {
    (void)ppc_context;
    self->WriteRegister(addr, value);
  }

  uint32_t ReadRegister(uint32_t addr) {
    const uint32_t r = (addr & 0xFFFF) / 4;
    // A guest that is stuck polling a register reads the SAME one thousands of
    // times. Nothing else in this plugin can see that, and it is the cheapest
    // way to tell "waiting on us" from "waiting on something else entirely".
    if (r < kRegisterCount) {
      if (++reg_reads_[r] == 2000) {
        REXLOG_WARN("rexgpu-plume: guest has read register {:04X} 2000 times (value {:08X}) "
                    "-- it is probably spinning on it", r, registers_[r]);
      }
    }
    switch (r) {
      case kReg_RB_EDRAM_TIMING:
        return 0x08100748;
      case kReg_RB_BC_CONTROL:
        return 0x0000200E;
      case kReg_D1MODE_V_COUNTER: {
        rex::system::X_VIDEO_MODE mode;
        rex::kernel::xboxkrnl::VdQueryVideoMode(&mode);
        return std::min(uint32_t(mode.display_height), uint32_t(0x0FFF));
      }
      case kReg_INTERRUPT_STATUS:
        return 1;   // always in vblank; the guest only tests the bit
      case kReg_D1MODE_VIEWPORT_SIZE: {
        rex::system::X_VIDEO_MODE mode;
        rex::kernel::xboxkrnl::VdQueryVideoMode(&mode);
        const uint32_t w = std::min(uint32_t(mode.display_width), uint32_t(0x0FFF));
        const uint32_t h = std::min(uint32_t(mode.display_height), uint32_t(0x0FFF));
        return (w << 16) | h;
      }
      default:
        break;
    }
    return r < kRegisterCount ? registers_[r] : 0;
  }

  void WriteRegister(uint32_t addr, uint32_t value) {
    const uint32_t r = (addr & 0xFFFF) / 4;
    if (r == kReg_CP_RB_WPTR) {
      if (wptr_writes_ < 4) {
        REXLOG_INFO("rexgpu-plume: guest set the ring write pointer to {:08X}", value);
      }
      ++wptr_writes_;
      write_ptr_.store(value);
      // Wake the drain NOW. Its idle path slept 1ms between polls, and that
      // millisecond multiplied: every kick->drain->writeback round-trip in a
      // frame paid it, and boot ran at ~5fps with the main thread busy-spinning
      // on a cursor only the drain advances. A kick is the one event the drain
      // exists to service; sleeping through it is the wrong latency trade.
      //
      // The mutex is taken and let go first: the drain looks at the pointer
      // and then waits, and a kick that landed between the two was notified to
      // nobody and waited out the drain's 1 ms (2026-12-18). With the pointer
      // looked at under the mutex there (the wait's predicate), a kick is
      // either seen by that look or wakes the wait.
      { std::lock_guard<std::mutex> lk(wake_mutex_); }
      wake_cv_.notify_one();
    }
    // Same side-effectful path as packet writes (scratch mirror, COHER flag):
    // rexglue routes MMIO and packets through one WriteRegister for a reason.
    WritePacketRegister(r, value);
  }

  // Consume the ring. Moving the read pointer is NOT enough on its own: the
  // first attempt discarded every packet, and the guest then spun forever in
  // its GPU-wait path (sub_824140B8, 4000 calls with identical arguments).
  //
  // The reason is that a GPU does not only draw -- some packets WRITE MEMORY
  // the guest then polls. Fences, event completions, query results. Those
  // writes are the guest's only evidence that work finished, and discarding
  // them leaves it waiting on a value that will never arrive.
  //
  // So this walks the PM4 stream and services exactly the packets with a
  // memory side effect, skipping everything else by its declared length. The
  // draws are still discarded: they already arrived through the D3D9 hooks.
  void DrainLoop() {
    while (workers_running_) {
      const uint32_t write_ptr = write_ptr_.load();
      if (write_ptr == kWritePointerUnset || write_ptr == read_ptr_ || ring_ptr_ == 0 ||
          memory_ == nullptr) {
        // Parked until a kick (WPTR write) wakes us; the timeout is only a
        // safety net against a missed notify, not the service latency. The
        // predicate looks at the pointer again under the mutex, so a kick that
        // came since the look above is not slept through.
        std::unique_lock<std::mutex> lk(wake_mutex_);
        wake_cv_.wait_for(lk, std::chrono::milliseconds(1), [this] {
          const uint32_t w = write_ptr_.load();
          return !workers_running_ || (w != kWritePointerUnset && w != read_ptr_ && ring_ptr_ != 0 &&
                                       memory_ != nullptr);
        });
        continue;
      }
      rex::memory::RingBuffer reader(memory_->TranslatePhysical(ring_ptr_), ring_size_);
      reader.set_read_offset(read_ptr_ * sizeof(uint32_t));
      reader.set_write_offset(write_ptr * sizeof(uint32_t));
      while (reader.read_count() >= sizeof(uint32_t)) {
        if (!ExecutePacket(&reader)) break;
        // Top-of-ring position of the last FULLY consumed packet, for the
        // publish-before-park path in WAIT_REG_MEM. Consumed-but-unpublished
        // progress was invisible to the guest for the whole length of a park
        // (the pass-end publish below is the only one), and the boot allocator
        // polls that publish for ring space.
        ring_consumed_ = uint32_t(reader.read_offset() / sizeof(uint32_t));
      }
      read_ptr_ = write_ptr;
      // The guest can learn the read pointer two ways: the write-back address
      // it gave us, and the CP_RB_RPTR register. Answer both -- which one it
      // actually polls is not ours to assume.
      registers_[kReg_CP_RB_RPTR] = read_ptr_;
      if (packets_ < 8) {
        REXLOG_INFO("rexgpu-plume: drained to {:08X} ({} packets walked so far)", read_ptr_,
                    packets_);
      }
      if (read_ptr_writeback_ != 0) {
        // Guest-endian, like every other value the guest reads back.
        rex::memory::store_and_swap<uint32_t>(memory_->TranslatePhysical(read_ptr_writeback_),
                                              read_ptr_);
      }
    }
  }

  // Undo the GPU-side endian swap a packet asks for, so a value lands in guest
  // memory the way the guest expects to read it. The mode is the low two bits
  // of the address, as it is everywhere else on this GPU.
  static uint32_t GpuSwap(uint32_t value, uint32_t endianness) {
    switch (endianness & 0x3) {
      case 1:   // 8in16
        return ((value & 0x00FF00FF) << 8) | ((value & 0xFF00FF00) >> 8);
      case 2:   // 8in32
        return __builtin_bswap32(value);
      case 3:   // 16in32
        return (value >> 16) | (value << 16);
      default:
        return value;
    }
  }

  // A register write from the COMMAND STREAM, with the side effects the guest
  // depends on. Two of them, both copied from rexglue's WriteRegister because
  // they are hardware behaviour, not emulator invention:
  //
  //   - SCRATCH WRITEBACK. A write to SCRATCH_REG0..7 whose bit is set in
  //     SCRATCH_UMSK is mirrored into guest memory at SCRATCH_ADDR + reg*4.
  //     ⚠ This is the swap release latch. D3D's swap sequence is
  //         type-0 write SCRATCH_REG -> WAIT_REG_MEM [mem]==value -> INTERRUPT
  //     with SCRATCH_ADDR aimed at the block the ISR reads its callback from:
  //     the scratch writeback stores the release value, the wait observes it,
  //     and only then does the interrupt fire -- by which time the guest has
  //     filled in the callback. Without the writeback the wait parks forever
  //     (measured: WAIT_REG_MEM mem 10090046 ==1, current=00000000, 1000+
  //     spins) and no swap ever retires.
  //
  //   - COHER_STATUS_HOST writes SET bit 31 (the "flush requested" flag the
  //     next WAIT_REG_MEM poll acknowledges by clearing).
  void WritePacketRegister(uint32_t r, uint32_t value) {
    if (r >= kRegisterCount) return;
    if (r == kReg_COHER_STATUS_HOST) value |= 0x80000000u;
    registers_[r] = value;
    if (r >= kReg_SCRATCH_REG0 && r < kReg_SCRATCH_REG0 + 8) {
      const uint32_t scratch = r - kReg_SCRATCH_REG0;
      if ((registers_[kReg_SCRATCH_UMSK] >> scratch) & 1) {
        const uint32_t addr = registers_[kReg_SCRATCH_ADDR] + scratch * 4;
        rex::memory::store_and_swap<uint32_t>(memory_->TranslatePhysical(addr), value);
        if (scratch_writebacks_ < 8) {
          REXLOG_WARN("rexgpu-plume: scratch writeback -- reg {} value {:08X} -> phys {:08X}",
                      scratch, value, addr);
        }
        ++scratch_writebacks_;
        // Boot-pace geometry: scratch reg 1 is the swap-in-flight latch. The
        // vblank ISR clears it +1-2ms after ticks; when the STREAM sets it
        // relative to the tick tells how many whole ticks each in-flight
        // period spans, i.e. why boot pays 2-4 ticks per frame instead of 1.
        if (scratch == 1 && vblanks_ < 2400 && latch_set_logged_ < 80) {
          ++latch_set_logged_;
          const double after_tick = (std::chrono::duration_cast<std::chrono::nanoseconds>(
              std::chrono::steady_clock::now().time_since_epoch()).count() -
              last_tick_ns_.load()) / 1e6;
          REXLOG_WARN("rexgpu-plume: latch reg1 {} value {:08X} at +{:.2f}ms after tick "
                      "(vblank {}, {} swaps seen)",
                      value != 0 ? "SET" : "stream-clear", value, after_tick, vblanks_, swaps_);
        }
      }
    }
  }

  void StoreGuest(uint32_t address, uint32_t value) {
    const uint32_t endianness = address & 0x3;
    address &= ~uint32_t(0x3);
    rex::memory::store<uint32_t>(memory_->TranslatePhysical(address),
                                 GpuSwap(value, endianness));
  }

  bool ExecutePacket(rex::memory::RingBuffer* reader) {
    ++packets_;
    const uint32_t packet = reader->ReadAndSwap<uint32_t>();
    if (packet == 0) return true;
    const uint32_t type = packet >> 30;
    const uint32_t count = ((packet >> 16) & 0x3FFF) + 1;

    switch (type) {
      case 0: {   // register writes
        if (reader->read_count() < count * sizeof(uint32_t)) return false;
        const uint32_t base = packet & 0x7FFF;
        const bool one_reg = ((packet >> 15) & 0x1) != 0;
        for (uint32_t i = 0; i < count; ++i) {
          const uint32_t value = reader->ReadAndSwap<uint32_t>();
          WritePacketRegister(one_reg ? base : base + i, value);
        }
        return true;
      }
      case 1: {   // two registers
        if (reader->read_count() < 2 * sizeof(uint32_t)) return false;
        const uint32_t r0 = packet & 0x7FF;
        const uint32_t r1 = (packet >> 11) & 0x7FF;
        const uint32_t v0 = reader->ReadAndSwap<uint32_t>();
        const uint32_t v1 = reader->ReadAndSwap<uint32_t>();
        WritePacketRegister(r0, v0);
        WritePacketRegister(r1, v1);
        return true;
      }
      case 2:     // nop, carries no data
        return true;
      default:
        break;
    }

    // Type 3.
    if (reader->read_count() < count * sizeof(uint32_t)) return false;
    const uint32_t opcode = (packet >> 8) & 0x7F;
    // ── PREDICATION (packet bit 0 + BIN_SELECT/BIN_MASK) ──────────────────────
    // Reference: command_processor.cpp:861-871. Every type-3 packet whose low
    // bit is set executes only if (bin_select_ & bin_mask_) != 0; predicated
    // swaps never execute. THIS is what ends the XPS replay storm: the played
    // command buffer predicates its re-kick block, the real CP skips it once
    // the bins stop intersecting, and a drain without this check fires the
    // ghost kick every round -- measured as prod racing cons 6:1 on the SAME
    // buffer and the player's [+64] counter decrementing past zero, where
    // xenos holds prod=cons+1 with a fresh buffer per frame.
    static const bool no_bin = std::getenv("DT_PLUME_NOBIN") != nullptr;
    if (!no_bin && (packet & 1)) {
      const bool any_pass = (bin_select_ & bin_mask_) != 0;
      if (!any_pass || opcode == 0x64 /* XE_SWAP */) {
        if (predicated_skips_ < 8) {
          REXLOG_WARN("rexgpu-plume: predicated SKIP opcode {:02X} ({} words) "
                      "select={:016X} mask={:016X}",
                      opcode, count, bin_select_, bin_mask_);
        }
        ++predicated_skips_;
        reader->set_read_offset(reader->read_offset() + count * sizeof(uint32_t));
        return true;
      }
    }
    // DT_PLUME_NOSWEEP=1 reverts the one-sweep side-effect port (bd8f87b) to
    // skip-by-length, because boot progress regressed from FrameRender-and-
    // resolves to a park at KickOff #12 in the same change window. The gate
    // covers the whole blast radius so the A/B is one env var, not a rebuild.
    static const bool no_sweep = std::getenv("DT_PLUME_NOSWEEP") != nullptr;
    if (no_sweep) {
      switch (opcode) {
        case 0x21: case 0x3E: case 0x45: case 0x46: case 0x5A: case 0x4F:
        case 0x23: case 0x2D: case 0x55: case 0x56: case 0x2F: {
          const size_t skip_end = reader->read_offset() + count * sizeof(uint32_t);
          reader->set_read_offset(skip_end);
          return true;
        }
        default:
          break;
      }
    }
    // What the guest actually submits is the whole question when it waits for
    // work it believes is outstanding. Log the opcodes once each.
    if (opcode < 128 && !opcode_seen_[opcode]) {
      opcode_seen_[opcode] = true;
      REXLOG_WARN("rexgpu-plume: first PM4 type-3 opcode {:02X} ({} words)", opcode, count);
    }
    const size_t end = reader->read_offset() + count * sizeof(uint32_t);

    switch (opcode) {
      case 0x3F:      // INDIRECT_BUFFER
      case 0x37: {    // INDIRECT_BUFFER_PFD
        // Its contents can write memory too, so follow it rather than skip it.
        // ⚠ The pointer must be masked to the physical range before it is
        // translated: rexglue round-trips it through CpuToGpu (p & 0x1FFFFFFF)
        // for exactly this reason. Passing the raw pointer translates to the
        // wrong place, the sub-buffer decodes as garbage, and every packet
        // inside it -- which is ALL the real work, since the ring itself only
        // ever carries ME_INIT and INDIRECT_BUFFER -- is silently lost.
        const uint32_t list_ptr = reader->ReadAndSwap<uint32_t>() & 0x1FFFFFFF;
        const uint32_t list_words = reader->ReadAndSwap<uint32_t>() & 0xFFFFF;
        if (indirect_buffers_ < 4) {
          REXLOG_WARN("rexgpu-plume: indirect buffer at {:08X}, {} words", list_ptr, list_words);
        }
        ++indirect_buffers_;
        if (list_words != 0 && indirect_depth_ >= 4) {
          // A silent skip here silently drops every packet inside -- including
          // fences -- and a dropped fence is a guest that waits forever.
          REXLOG_WARN("rexgpu-plume: indirect buffer SKIPPED at depth {} ({} words) -- "
                      "fences inside it are lost", indirect_depth_, list_words);
        }
        if (list_words != 0 && indirect_depth_ < 4) {
          ++indirect_depth_;
          rex::memory::RingBuffer sub(memory_->TranslatePhysical(list_ptr),
                                      list_words * sizeof(uint32_t));
          sub.set_write_offset(list_words * sizeof(uint32_t));
          // ⚠ do/while, NOT while. set_write_offset takes the offset modulo
          // the capacity, so a buffer that is exactly full sets write_offset
          // to 0 -- and read_count() then reads 0 == 0 as EMPTY. A pre-test
          // loop therefore executes nothing at all, silently, which is how
          // every packet in every indirect buffer went missing while the walk
          // looked like it was running. rexglue's do/while is load-bearing.
          do {
            if (!ExecutePacket(&sub)) {
              // Breaking here abandons the REST of the buffer -- the fences
              // sit at the end, so this is exactly how they get dropped.
              REXLOG_WARN("rexgpu-plume: packet failed inside indirect buffer at {:08X} -- "
                          "{} of {} words abandoned",
                          list_ptr, sub.read_count() / 4, list_words);
              break;
            }
          } while (sub.read_count() >= sizeof(uint32_t));
          --indirect_depth_;
        }
        break;
      }
      case 0x3C: {    // WAIT_REG_MEM -- the CPU<->GPU handshake
        // ⚠ This packet is LOAD-BEARING for the swap protocol and skipping it
        // is what kept the boot swap from ever retiring. The guest emits:
        //     WAIT_REG_MEM (wait here) ... INTERRUPT (notify)
        // and only writes the ISR's callback mailbox ([[device+11028]+16])
        // while the CP is parked at the wait. Blow through the wait and the
        // interrupt is delivered to a NULL mailbox -- one-shot, lost, and the
        // present-wait spins forever. Measured, not theorised: under xenos
        // the ISR logs callback=82233568; under a skip-the-wait drain it
        // logged callback=00000000 and the mailbox never filled.
        const uint32_t wait_info = reader->ReadAndSwap<uint32_t>();
        const uint32_t poll_addr = reader->ReadAndSwap<uint32_t>();
        const uint32_t ref = reader->ReadAndSwap<uint32_t>();
        const uint32_t mask = reader->ReadAndSwap<uint32_t>();
        const uint32_t wait = reader->ReadAndSwap<uint32_t>();
        const bool is_memory = (wait_info & 0x10) != 0;
        if (waits_ < 8) {
          REXLOG_WARN("rexgpu-plume: WAIT_REG_MEM {} {:08X} op={} ref={:08X} mask={:08X}",
                      is_memory ? "mem" : "reg", poll_addr, wait_info & 0x7, ref, mask);
        }
        ++waits_;
        // Park accounting. The boot-pace hunt showed the guest's boot frames
        // eat whole vblank ticks somewhere that is not the swap retire and not
        // a register spin; a drain parked HERE serializes every kick queued
        // behind it, which fits. Cheap: two counters and a clock read only on
        // waits that actually spun.
        const auto park_t0 = std::chrono::steady_clock::now();
        // Publish consumed ring progress BEFORE a potential park. The pass-end
        // publish in DrainLoop is the only other one, so a 15ms park at the
        // swap guard used to hide every packet this pass had already consumed
        // -- the guest's ring-space allocator saw no progress and stalled the
        // NEXT frame's content behind the park. Only what is fully consumed is
        // published, which is simply the truth arriving earlier.
        if (ring_consumed_ != ring_published_) {
          ring_published_ = ring_consumed_;
          registers_[kReg_CP_RB_RPTR] = ring_published_;
          if (read_ptr_writeback_ != 0) {
            rex::memory::store_and_swap<uint32_t>(
                memory_->TranslatePhysical(read_ptr_writeback_), ring_published_);
          }
        }
        uint32_t spins = 0;
        bool matched = false;
        uint32_t value = 0;
        do {
          if (is_memory) {
            value = rex::memory::load<uint32_t>(
                memory_->TranslatePhysical(poll_addr & ~uint32_t(0x3)));
            value = GpuSwap(value, poll_addr & 0x3);
          } else {
            const uint32_t r = poll_addr;
            // Coherency polls wait for the HOST to acknowledge a cache-flush
            // request by clearing the status. There is no cache here, so the
            // honest acknowledgement is immediate.
            if (r == kReg_COHER_STATUS_HOST) registers_[r] = 0;
            value = r < kRegisterCount ? registers_[r] : 0;
          }
          switch (wait_info & 0x7) {
            case 0x1: matched = (value & mask) < ref; break;
            case 0x2: matched = (value & mask) <= ref; break;
            case 0x3: matched = (value & mask) == ref; break;
            case 0x4: matched = (value & mask) != ref; break;
            case 0x5: matched = (value & mask) >= ref; break;
            case 0x6: matched = (value & mask) > ref; break;
            case 0x7: matched = true; break;
            default: matched = false; break;
          }
          if (!matched) {
            if (!workers_running_) return false;
            if (++spins == 1000) {
              // The first of a run at the default level: the start parks here a
              // few thousand times and these lines were over half of its log
              // (2026-12-17). The rest are written at debug level.
              constexpr uint64_t kLoudParks = 40;
              if (park_lines_ < kLoudParks) {
                REXLOG_WARN("rexgpu-plume: WAIT_REG_MEM parked 1000 spins -- {} {:08X} op={} "
                            "ref={:08X} mask={:08X} current={:08X}",
                            is_memory ? "mem" : "reg", poll_addr, wait_info & 0x7, ref, mask,
                            value);
              } else {
                if (park_lines_ == kLoudParks) {
                  REXLOG_WARN("rexgpu-plume: {} parks logged; further ones are written at debug "
                              "level only", kLoudParks);
                }
                REXLOG_DEBUG("rexgpu-plume: WAIT_REG_MEM parked 1000 spins -- {} {:08X} op={} "
                             "ref={:08X} mask={:08X} current={:08X}",
                             is_memory ? "mem" : "reg", poll_addr, wait_info & 0x7, ref, mask,
                             value);
              }
              ++park_lines_;
            }
            // The value being polled is written by a guest CPU thread (the
            // scratch-mailbox fill / release-latch clear), which lands within
            // microseconds OF THAT THREAD RUNNING -- but the thread may need a
            // schedule first. The old shape (500 yields, then sleep) put every
            // boot kick to sleep, and Sleep here is quantized by the OS timer
            // (~15.6ms default on Windows): measured 8-15ms parks, 475 of them
            // in boot's first 10s, drain parked 49% of wall time, boot at a
            // third of the referee's speed. Yield for long enough to cover a
            // thread schedule instead, and only then concede to the coarse
            // sleep as the deep-stall fallback.
            if (spins < 500 ||
                std::chrono::steady_clock::now() - park_t0 < std::chrono::milliseconds(4)) {
              std::this_thread::yield();
            } else {
              rex::thread::Sleep(std::chrono::milliseconds(wait >= 0x100 ? wait / 0x100 : 1));
            }
          }
        } while (!matched);
        if (spins > 0) {
          const double ms = std::chrono::duration<double, std::milli>(
              std::chrono::steady_clock::now() - park_t0).count();
          park_ms_ += ms;
          if (ms >= 1.0) {
            ++park_count_1ms_;
            if (park_count_1ms_ <= 40) {
              // Phase of the clear relative to the vblank tick: ~constant small
              // values mean the clear is vblank-gated guest work; uniform noise
              // means thread scheduling.
              const double after_tick = (std::chrono::duration_cast<std::chrono::nanoseconds>(
                  std::chrono::steady_clock::now().time_since_epoch()).count() -
                  last_tick_ns_.load()) / 1e6;
              REXLOG_WARN("rexgpu-plume: WAIT_REG_MEM park #{} took {:.2f}ms, cleared {:+.2f}ms "
                          "after tick -- {} {:08X} op={} ref={:08X} mask={:08X}",
                          park_count_1ms_, ms, after_tick, is_memory ? "mem" : "reg", poll_addr,
                          wait_info & 0x7, ref, mask);
            }
          }
        }
        break;
      }
      // -- The full guest-visible side-effect surface, ported in ONE sweep
      // from rexglue's generic command_processor.cpp rather than discovered
      // one hang at a time. That file is the complete specification of what a
      // Xenos owes the guest short of drawing; after this block, anything the
      // guest still waits on is provably a product of EXECUTION, not
      // bookkeeping. Every case follows the reference exactly.
      case 0x21: {    // REG_RMW -- register read/modify/write
        const uint32_t rmw_info = reader->ReadAndSwap<uint32_t>();
        const uint32_t and_mask = reader->ReadAndSwap<uint32_t>();
        const uint32_t or_mask = reader->ReadAndSwap<uint32_t>();
        const uint32_t r = rmw_info & 0x1FFF;
        uint32_t value = r < kRegisterCount ? registers_[r] : 0;
        value &= ((rmw_info >> 31) & 0x1) ? registers_[and_mask & 0x1FFF] : and_mask;
        value |= ((rmw_info >> 30) & 0x1) ? registers_[or_mask & 0x1FFF] : or_mask;
        WritePacketRegister(r, value);
        break;
      }
      case 0x3E: {    // REG_TO_MEM -- register value into guest memory
        const uint32_t reg_addr = reader->ReadAndSwap<uint32_t>();
        const uint32_t mem_addr = reader->ReadAndSwap<uint32_t>();
        const uint32_t r = reg_addr & 0x1FFF;
        StoreGuest(mem_addr, r < kRegisterCount ? registers_[r] : 0);
        break;
      }
      case 0x45: {    // COND_WRITE -- conditional write to memory or register
        const uint32_t wait_info = reader->ReadAndSwap<uint32_t>();
        const uint32_t poll_addr = reader->ReadAndSwap<uint32_t>();
        const uint32_t ref = reader->ReadAndSwap<uint32_t>();
        const uint32_t mask = reader->ReadAndSwap<uint32_t>();
        const uint32_t write_addr = reader->ReadAndSwap<uint32_t>();
        const uint32_t write_data = reader->ReadAndSwap<uint32_t>();
        uint32_t value;
        if (wait_info & 0x10) {
          value = rex::memory::load<uint32_t>(
              memory_->TranslatePhysical(poll_addr & ~uint32_t(0x3)));
          value = GpuSwap(value, poll_addr & 0x3);
        } else {
          const uint32_t pr = poll_addr & 0x1FFF;
          value = pr < kRegisterCount ? registers_[pr] : 0;
        }
        bool matched;
        switch (wait_info & 0x7) {
          case 0x1: matched = (value & mask) < ref; break;
          case 0x2: matched = (value & mask) <= ref; break;
          case 0x3: matched = (value & mask) == ref; break;
          case 0x4: matched = (value & mask) != ref; break;
          case 0x5: matched = (value & mask) >= ref; break;
          case 0x6: matched = (value & mask) > ref; break;
          case 0x7: matched = true; break;
          default: matched = false; break;
        }
        if (matched) {
          if (wait_info & 0x100) {
            StoreGuest(write_addr, write_data);
          } else {
            WritePacketRegister(write_addr & 0x1FFF, write_data);
          }
        }
        break;
      }
      case 0x46: {    // EVENT_WRITE -- initiator into VGT_EVENT_INITIATOR
        const uint32_t initiator = reader->ReadAndSwap<uint32_t>();
        WritePacketRegister(kReg_VGT_EVENT_INITIATOR, initiator & 0x3F);
        break;   // remaining words (if any) skipped by declared length
      }
      case 0x5A: {    // EVENT_WRITE_EXT -- screen-extent event, writes 6 shorts
        const uint32_t initiator = reader->ReadAndSwap<uint32_t>();
        uint32_t address = reader->ReadAndSwap<uint32_t>();
        WritePacketRegister(kReg_VGT_EVENT_INITIATOR, initiator & 0x3F);
        address &= ~uint32_t(0x3);
        // Reference values (rexglue): full-surface extents, 8in16-swapped.
        const uint16_t extents[6] = {
            0, uint16_t(8192 >> 3), 0, uint16_t(8192 >> 3), 0, 1};
        uint8_t* dst = memory_->TranslatePhysical<uint8_t*>(address);
        if (dst != nullptr) {
          for (int i = 0; i < 6; ++i) {
            dst[i * 2 + 0] = uint8_t(extents[i] >> 8);
            dst[i * 2 + 1] = uint8_t(extents[i]);
          }
        }
        break;
      }
      case 0x4F: {    // MEM_WRITE_CNTR -- CP_PROG_COUNTER to memory
        const uint32_t mem_addr = reader->ReadAndSwap<uint32_t>();
        StoreGuest(mem_addr, 0);   // we have no microcode counter; 0, like idle
        break;
      }
      // ── BIN registers: the state the predicate check reads ────────────────
      case 0x60: {    // SET_BIN_MASK_LO
        bin_mask_ = (bin_mask_ & 0xFFFFFFFF00000000ull) | reader->ReadAndSwap<uint32_t>();
        LogBinChange("MASK_LO");
        break;
      }
      case 0x61: {    // SET_BIN_MASK_HI
        bin_mask_ = (bin_mask_ & 0xFFFFFFFFull) |
                    (static_cast<uint64_t>(reader->ReadAndSwap<uint32_t>()) << 32);
        LogBinChange("MASK_HI");
        break;
      }
      case 0x62: {    // SET_BIN_SELECT_LO
        bin_select_ = (bin_select_ & 0xFFFFFFFF00000000ull) | reader->ReadAndSwap<uint32_t>();
        LogBinChange("SELECT_LO");
        break;
      }
      case 0x63: {    // SET_BIN_SELECT_HI
        bin_select_ = (bin_select_ & 0xFFFFFFFFull) |
                      (static_cast<uint64_t>(reader->ReadAndSwap<uint32_t>()) << 32);
        LogBinChange("SELECT_HI");
        break;
      }
      case 0x50: {    // SET_BIN_MASK (64-bit, hi then lo)
        const uint64_t hi = reader->ReadAndSwap<uint32_t>();
        const uint64_t lo = reader->ReadAndSwap<uint32_t>();
        bin_mask_ = (hi << 32) | lo;
        LogBinChange("MASK64");
        break;
      }
      case 0x51: {    // SET_BIN_SELECT (64-bit, hi then lo)
        const uint64_t hi = reader->ReadAndSwap<uint32_t>();
        const uint64_t lo = reader->ReadAndSwap<uint32_t>();
        bin_select_ = (hi << 32) | lo;
        LogBinChange("SELECT64");
        break;
      }
      case 0x23: {    // VIZ_QUERY -- fake every query visible (reference does)
        const uint32_t dword0 = reader->ReadAndSwap<uint32_t>();
        const uint32_t id = dword0 & 0x3F;
        if (dword0 & 0x100) {
          WritePacketRegister(kReg_VGT_EVENT_INITIATOR, 8);   // VIZQUERY_END
          if (id < 32) {
            registers_[kReg_PA_SC_VIZ_QUERY_STATUS_0] |= uint32_t(1) << id;
          } else {
            registers_[kReg_PA_SC_VIZ_QUERY_STATUS_1] |= uint32_t(1) << (id - 32);
          }
        } else {
          WritePacketRegister(kReg_VGT_EVENT_INITIATOR, 7);   // VIZQUERY_START
        }
        break;
      }
      case 0x2D: {    // SET_CONSTANT -- register ranges by type
        const uint32_t offset_type = reader->ReadAndSwap<uint32_t>();
        const uint32_t index = offset_type & 0x7FF;
        uint32_t rbase;
        switch ((offset_type >> 16) & 0xFF) {
          case 0: rbase = index + 0x4000; break;   // ALU
          case 1: rbase = index + 0x4800; break;   // FETCH
          case 2: rbase = index + 0x4900; break;   // BOOL
          case 3: rbase = index + 0x4908; break;   // LOOP
          case 4: rbase = index + 0x2000; break;   // REGISTERS
          default: rbase = UINT32_MAX; break;
        }
        for (uint32_t i = 0; i + 1 < count; ++i) {
          const uint32_t value = reader->ReadAndSwap<uint32_t>();
          if (rbase != UINT32_MAX) WritePacketRegister(rbase + i, value);
        }
        break;
      }
      case 0x55:      // SET_CONSTANT2 -- raw register index
      case 0x56: {    // SET_SHADER_CONSTANTS -- same shape
        const uint32_t offset_type = reader->ReadAndSwap<uint32_t>();
        const uint32_t rbase = offset_type & 0xFFFF;
        for (uint32_t i = 0; i + 1 < count; ++i) {
          WritePacketRegister(rbase + i, reader->ReadAndSwap<uint32_t>());
        }
        break;
      }
      case 0x2F: {    // LOAD_ALU_CONSTANT -- register ranges from guest memory
        const uint32_t address = reader->ReadAndSwap<uint32_t>() & 0x3FFFFFFF;
        const uint32_t offset_type = reader->ReadAndSwap<uint32_t>();
        const uint32_t index = offset_type & 0x7FF;
        const uint32_t size_dwords = reader->ReadAndSwap<uint32_t>() & 0xFFF;
        uint32_t rbase;
        switch ((offset_type >> 16) & 0xFF) {
          case 0: rbase = index + 0x4000; break;
          case 1: rbase = index + 0x4800; break;
          case 2: rbase = index + 0x4900; break;
          case 3: rbase = index + 0x4908; break;
          case 4: rbase = index + 0x2000; break;
          default: rbase = UINT32_MAX; break;
        }
        const uint8_t* src = memory_->TranslatePhysical<const uint8_t*>(address);
        if (rbase != UINT32_MAX && src != nullptr) {
          for (uint32_t i = 0; i < size_dwords; ++i) {
            WritePacketRegister(rbase + i, rex::memory::load_and_swap<uint32_t>(src + i * 4));
          }
        }
        break;
      }
      case 0x3D: {    // MEM_WRITE -- N words to consecutive addresses
        uint32_t address = reader->ReadAndSwap<uint32_t>();
        for (uint32_t i = 0; i + 1 < count; ++i) {
          StoreGuest(address, reader->ReadAndSwap<uint32_t>());
          address += 4;
        }
        break;
      }
      case 0x58: {    // EVENT_WRITE_SHD -- the VS|PS-done fence
        const uint32_t initiator = reader->ReadAndSwap<uint32_t>();
        const uint32_t address = reader->ReadAndSwap<uint32_t>();
        const uint32_t value = reader->ReadAndSwap<uint32_t>();
        // Bit 31 asks for the GPU's own counter instead of the given value.
        // rexglue writes its swap counter; ours is the count of XE_SWAP
        // packets seen, which advances at the same moments.
        const uint32_t written = ((initiator >> 31) & 0x1) ? uint32_t(swaps_) : value;
        StoreGuest(address, written);
        if (fences_ < 16) {
          REXLOG_WARN("rexgpu-plume: EVENT_WRITE_SHD -> phys {:08X} = {:08X}{}",
                      address & ~uint32_t(3), written,
                      ((initiator >> 31) & 0x1) ? " (counter)" : "");
        }
        ++fences_;
        break;
      }
      case 0x5B: {    // EVENT_WRITE_ZPD -- z-pass done, i.e. an occlusion query
        // ⚠ This packet HAS a memory side effect and skipping it caused an
        // interrupt STORM: 2.7 million re-arms in 40 seconds. The protocol
        // (from rexglue's handler, which is the reference): D3D pre-writes
        // 0xFFFFFEED markers into the sample-count struct at
        // [RB_SAMPLE_COUNT_ADDR] on D3DISSUE_END; the GPU's ZPD event
        // OVERWRITES the struct with real counts; the guest's XPS/tiling
        // callback polls the struct and treats a surviving marker as "query
        // still running" -- and re-queues its command buffer, forever. The
        // earlier version of this case read the packet and wrote nothing,
        // WITH a comment predicting a stalled query would hang. It did.
        //
        // No depth work happens here, so report a fixed non-zero sample count
        // (rexglue's own workaround, cvar default 1000) on the end-marker.
        reader->ReadAndSwap<uint32_t>();   // initiator
        const uint32_t counts_addr = registers_[0x2325];   // RB_SAMPLE_COUNT_ADDR
        if (zpds_ < 12) {
          const uint8_t* q = counts_addr ? memory_->TranslatePhysical<const uint8_t*>(counts_addr)
                                         : nullptr;
          uint32_t w[8] = {};
          if (q) std::memcpy(w, q, 32);
          REXLOG_WARN("rexgpu-plume: ZPD #{} counts_addr={:08X} struct: {:08X} {:08X} {:08X} "
                      "{:08X} {:08X} {:08X} {:08X} {:08X}",
                      zpds_, counts_addr, w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7]);
        }
        ++zpds_;
        if (counts_addr != 0) {
          uint8_t* p = memory_->TranslatePhysical<uint8_t*>(counts_addr);
          if (p != nullptr) {
            // Struct is LITTLE-endian (le<> fields; D3D writes it swapped).
            auto ld = [&](uint32_t off) {
              uint32_t v;
              std::memcpy(&v, p + off, 4);
              return v;
            };
            const uint32_t kFinished = 0xEDFEFFFFu;   // 0xFFFFFEED as LE bytes
            const bool end_zpass = ld(16) == kFinished && ld(20) == kFinished;
            const bool end_zfail = ld(8) == kFinished && ld(12) == kFinished;
            std::memset(p, 0, 32);
            if (end_zpass || end_zfail) {
              const uint32_t fake = 1000;
              std::memcpy(p + 16, &fake, 4);   // ZPass_A
              std::memcpy(p + 0, &fake, 4);    // Total_A
            }
          }
        }
        break;
      }
      case 0x64:      // XE_SWAP -- rexglue's VdSwap token; count it, the
                      // EVENT_WRITE_SHD counter semantics depend on it
        ++swaps_;
        break;
      case 0x54: {    // INTERRUPT -- from the command stream
        // ⚠ NOT the same interrupt as the vblank one. Source 1 means "the
        // command stream reached here", and the guest's handler branches on
        // that: firing source 0 instead tells it a frame flipped, which is not
        // the thing it is waiting for. The CPU also comes from the packet's
        // mask rather than being assumed.
        const uint32_t cpu_mask = reader->ReadAndSwap<uint32_t>();
        if (cs_interrupts_ < 4) {
          REXLOG_WARN("rexgpu-plume: command-stream INTERRUPT, cpu mask {:02X}", cpu_mask);
        }
        ++cs_interrupts_;
        // Dispatched INLINE, in stream order -- deliberately, after trying it
        // the other way. The ISR reads its callback from a SINGLE mailbox slot
        // ([[device+11028]+16]) that each kick REWRITES via the scratch
        // writeback earlier in the same stream. A deferred dispatch (added
        // when the mailbox read as null -- which was really the missing
        // scratch writeback, not a race) batches notifications, and by
        // delivery time the mailbox holds only the LAST kick's callback:
        // every earlier notification is delivered to the wrong target or
        // lost, the D3D worker never sees its completion, it stops
        // submitting, and the fence parks two behind the cursor for good.
        //
        // The stream itself guarantees the ordering this needs: the scratch
        // writeback that fills the mailbox executes BEFORE this packet, in
        // this same drain. rexglue dispatches inline for the same reason.
        //
        // NOT paced. A 1ms sleep here was tried as a latency-model hypothesis:
        // it proved our zero latency sets the descriptor loop's RATE (65kHz ->
        // 1kHz) but not its EXIT -- and it throttled the loop's legitimate
        // pre-boot churn from a tenth of a second into minutes, so boot never
        // reached FrameRender at all. The loop's exit is content, not time.
        for (uint32_t n = 0; n < 6; ++n) {
          if (cpu_mask & (1u << n)) DispatchInterrupt(1, n);
        }
        break;
      }
      default:
        break;
    }

    // Whatever a handler did or did not read, the packet's declared length is
    // what advances the stream. Trusting a handler to consume exactly the
    // right number of words is how a parser loses sync on the first opcode it
    // gets slightly wrong.
    reader->set_read_offset(end);   // set_read_offset wraps for us
    return true;
  }

  // The vblank tick, at the guest's own refresh rate, banking debt the same
  // way rexglue does: catch up in whole intervals rather than sleeping to the
  // next one, so a late wake-up does not silently drop frames.
  void VsyncLoop() {
    // The guest's vblank is a CONSOLE property, fixed at the title's authentic
    // 60Hz. It is deliberately NOT the host display's refresh rate.
    //
    // It used to read VdQueryVideoMode's refresh_rate, which daytona.ini feeds
    // from a `refresh_rate` key sitting in [Display] next to `resolution` and
    // `fullscreen`, where it reads like "match my monitor". It is not that. The
    // guest paces itself off this tick 1:1 -- measured, by halving it: at 30Hz
    // the entire game ran at 30fps, attract included, i.e. at HALF SPEED. So a
    // player on a 144Hz panel who set refresh_rate = 144 would have got a game
    // running 2.4x too fast, and it would have looked like a broken port rather
    // than a wrong setting.
    //
    // The one way to a faster tick for a player is the port's frame-rate
    // setting ([Display] refresh_rate, src/dt_fps_blend.cpp): it asks for the
    // display's rate through the plume_vblank_hz setting below AND runs the
    // game's update only 60 times a second itself, drawing in-between pictures
    // on the other ticks. The game's speed does not change. It can change while
    // the game runs (the settings overlay), so it is read every pass.
    //
    // DT_PLUME_VBLANKHZ overrides it for experiments -- that is how the 1:1
    // pacing was established. Without that mode it changes the game's speed.
    double refresh_hz = 60.0;
    bool from_switch = false;
    if (const char* p = std::getenv("DT_PLUME_VBLANKHZ")) {
      const double hz = std::atof(p);
      if (hz >= 1.0 && hz <= 1000.0) {
        refresh_hz = hz;
        from_switch = true;
        REXLOG_WARN("rexgpu-plume: DT_PLUME_VBLANKHZ={} -- the guest paces off this 1:1, so the "
                    "GAME SPEED changes with it unless the frame-rate mode is on. Diagnostic only.",
                    refresh_hz);
      }
    }
    const uint64_t tick_frequency = rex::chrono::Clock::guest_tick_frequency();
    uint64_t interval = std::max(uint64_t(1), uint64_t(double(tick_frequency) / refresh_hz));
    uint64_t last = rex::chrono::Clock::QueryGuestTickCount();

    // Where each tick belongs (2026-12-18). Tick n is due at base + n periods, worked out from n
    // each time rather than by adding a rounded-down interval, so the schedule does not drift; a
    // rate change starts a new base, which still owes nothing. Both ways of waiting below are
    // measured against this same schedule, so their lateness figures compare.
    uint64_t base = last;
    uint64_t tick_n = 1;
    auto due_of = [&](uint64_t n) {
      return base + uint64_t(double(n) * double(tick_frequency) / refresh_hz);
    };

    // How the thread waits for the next tick (2026-12-18). It used to look every millisecond, so a
    // tick went out up to a millisecond late, plus the scheduler's slack, at random. It now sleeps
    // until the tick's own time on a timer that wakes on time. DT_VBLANK_POLL=1 brings the old
    // 1 ms look back, unchanged, so the two can be compared in the same minutes. macOS keeps the
    // 1 ms look: the port's Mac build is on hold and this cannot be tried there.
    bool poll = false;
    if (const char* p = std::getenv("DT_VBLANK_POLL")) poll = std::atoi(p) == 1;
#if REX_PLATFORM_MAC
    poll = true;
#endif
#if REX_PLATFORM_WIN32
    // A high-resolution waitable timer wakes within a fraction of a millisecond of its time; an
    // ordinary one only on the system's timer tick. Older Windows (before 10 1803) cannot make
    // one, and then the thread looks every millisecond as before rather than spinning.
    HANDLE wait_timer = nullptr;
    if (!poll) {
      wait_timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                          TIMER_MODIFY_STATE | SYNCHRONIZE);
      if (wait_timer == nullptr) {
        REXLOG_WARN("rexgpu-plume: no high-resolution timer on this Windows (error {}); the vblank "
                    "thread looks every millisecond instead", GetLastError());
        poll = true;
      }
    }
#endif
    REXLOG_WARN("rexgpu-plume: vblank wait: {}",
                poll ? "a look every millisecond (DT_VBLANK_POLL=1 or no precise timer)"
                     : "sleeps until each tick's time");

    // Sleeps for `ticks` of the guest clock, or 20 ms if that is less. The 20 ms bound is what
    // keeps shutdown and a rate change prompt at slow rates set by DT_PLUME_VBLANKHZ; at the
    // 60-480 Hz the game uses a period is shorter than that and the wait is one period at most.
    // The guest clock runs from the host's raw counter through a ratio (and a time scalar), not
    // from the clock the timers below use, so the wait is a duration converted from it, not an
    // absolute time.
    auto wait_ticks = [&](uint64_t ticks) {
      const double scalar = rex::chrono::Clock::guest_time_scalar();
      double ns = double(ticks) * 1e9 / double(tick_frequency) / (scalar > 0.0 ? scalar : 1.0);
      ns = std::min(ns, 20e6);
#if REX_PLATFORM_WIN32
      LARGE_INTEGER due;
      due.QuadPart = -std::max<int64_t>(1, int64_t(ns / 100.0));   // negative = relative, 100 ns
      if (!SetWaitableTimer(wait_timer, &due, 0, nullptr, nullptr, FALSE) ||
          WaitForSingleObject(wait_timer, 100) != WAIT_OBJECT_0) {
        rex::thread::Sleep(std::chrono::milliseconds(1));
      }
#elif REX_PLATFORM_LINUX
      timespec at;
      clock_gettime(CLOCK_MONOTONIC, &at);
      const int64_t total = int64_t(at.tv_nsec) + int64_t(ns);
      at.tv_sec += time_t(total / 1000000000);
      at.tv_nsec = long(total % 1000000000);
      int r;
      while ((r = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &at, nullptr)) == EINTR) {
      }
      if (r != 0) rex::thread::Sleep(std::chrono::milliseconds(1));   // never a busy loop
#else
      (void)ns;
      rex::thread::Sleep(std::chrono::milliseconds(1));
#endif
    };

    // How late each tick went out against its place in the schedule, logged every 600 ticks
    // (2026-12-18). Buckets in ms: <0.1, <0.25, <0.5, <1, <2, <4, >=4. A tick out early (the
    // 1 ms look's rounded-down interval can do that by microseconds) counts as <0.1.
    static constexpr double kLateEdgesMs[6] = {0.1, 0.25, 0.5, 1.0, 2.0, 4.0};
    uint32_t late_counts[7] = {};
    uint32_t late_ticks = 0;
    double late_max_ms = 0.0;
    auto record_late = [&](uint64_t due) {
      const uint64_t at = rex::chrono::Clock::QueryGuestTickCount();
      const double ms = at > due ? double(at - due) * 1000.0 / double(tick_frequency) : 0.0;
      uint32_t b = 0;
      while (b < 6 && ms >= kLateEdgesMs[b]) ++b;
      ++late_counts[b];
      late_max_ms = std::max(late_max_ms, ms);
      if (++late_ticks == 600) {
        // The first 5 windows, then only a window with a tick 2 ms late or more
        // (2026-12-18: an even run was the same line every ten seconds). All of
        // them with DT_VBLANK_STATS=1.
        static const bool all_windows = [] {
          const char* p = std::getenv("DT_VBLANK_STATS");
          return p != nullptr && std::atoi(p) != 0;
        }();
        static uint32_t windows = 0;
        if (++windows <= 5 || late_max_ms >= 2.0 || all_windows) {
          REXLOG_WARN("rexgpu-plume: vblank lateness over 600 ticks ({}): <0.1ms {}, <0.25 {}, "
                      "<0.5 {}, <1 {}, <2 {}, <4 {}, >=4 {}; max {:.3f}ms",
                      poll ? "1 ms look" : "timed wait", late_counts[0], late_counts[1],
                      late_counts[2], late_counts[3], late_counts[4], late_counts[5],
                      late_counts[6], late_max_ms);
        }
        for (uint32_t& c : late_counts) c = 0;
        late_ticks = 0;
        late_max_ms = 0.0;
      }
    };

    while (workers_running_) {
      if (!from_switch) {
        const double wanted = std::clamp(double(REXCVAR_GET(plume_vblank_hz)), 60.0, 480.0);
        if (wanted != refresh_hz) {
          refresh_hz = wanted;
          interval = std::max(uint64_t(1), uint64_t(double(tick_frequency) / refresh_hz));
          last = rex::chrono::Clock::QueryGuestTickCount();   // no burst of owed ticks
          base = last;
          tick_n = 1;
          REXLOG_WARN("rexgpu-plume: the vblank tick is {} Hz now (the game still steps 60 times a "
                      "second)", refresh_hz);
        }
      }
      const uint64_t now = rex::chrono::Clock::QueryGuestTickCount();
      if (poll) {
        while (now - last >= interval) {
          record_late(due_of(tick_n++));
          last_tick_ns_.store(std::chrono::duration_cast<std::chrono::nanoseconds>(
              std::chrono::steady_clock::now().time_since_epoch()).count());
          DispatchInterrupt();
          last += interval;
        }
        DeliverPendingCsInterrupts();
        rex::thread::Sleep(std::chrono::milliseconds(1));
        continue;
      }
      // Not due yet: sleep until it is, then look at the shutdown flag and the rate again.
      if (now < due_of(tick_n)) {
        wait_ticks(due_of(tick_n) - now);
        continue;
      }
      // Every tick owed is delivered, as the 1 ms look does: after a stall the guest gets the
      // ticks it missed rather than losing them.
      while (now >= due_of(tick_n)) {
        record_late(due_of(tick_n++));
        last_tick_ns_.store(std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
        DispatchInterrupt();
      }
      // Nothing ever queues a command-stream interrupt for later today (pending_cs_ is only
      // emptied), so this returns at once; it stays so that a later change can use it.
      DeliverPendingCsInterrupts();
    }
#if REX_PLATFORM_WIN32
    if (wait_timer != nullptr) CloseHandle(wait_timer);
#endif
  }

  // Is the guest's command-stream interrupt callback registered yet? The ISR
  // (sub_822346A0) reads it from [[user_data+11028]+16]; before D3D stores it,
  // a source-1 dispatch is a notification delivered to nobody. Reading the
  // same two loads the ISR performs is title-specific knowledge, which is
  // acceptable in a plugin that exists for this one title.
  bool GuestCsCallbackReady() const {
    if (interrupt_callback_data_ == 0 || memory_ == nullptr) return false;
    const uint8_t* p = memory_->TranslateVirtual<const uint8_t*>(interrupt_callback_data_ + 11028);
    if (p == nullptr) return false;
    const uint32_t block = rex::memory::load_and_swap<uint32_t>(p);
    if (block == 0) return false;
    const uint8_t* q = memory_->TranslateVirtual<const uint8_t*>(block + 16);
    if (q == nullptr) return false;
    return rex::memory::load_and_swap<uint32_t>(q) != 0;
  }

  // Deliver deferred command-stream interrupts. Called from the vsync thread
  // each tick: once the callback slot is non-null (or the bound expires), every
  // held interrupt is dispatched in submission order.
  void DeliverPendingCsInterrupts() {
    std::vector<uint32_t> masks;
    {
      std::lock_guard<std::mutex> lock(pending_cs_mutex_);
      if (pending_cs_.empty()) return;
      if (!GuestCsCallbackReady() && pending_cs_ticks_++ < 600) return;
      masks.swap(pending_cs_);
      pending_cs_ticks_ = 0;
    }
    for (uint32_t mask : masks) {
      for (uint32_t n = 0; n < 6; ++n) {
        if (mask & (1u << n)) DispatchInterrupt(1, n);
      }
    }
    static bool logged = false;
    if (!logged) {
      logged = true;
      REXLOG_WARN("rexgpu-plume: first deferred command-stream interrupt delivered "
                  "(callback ready={})", GuestCsCallbackReady());
    }
  }

  // `source` is what the guest's handler branches on: 0 = vblank, 1 = the
  // command stream reached an INTERRUPT packet.
  void DispatchInterrupt(uint32_t source = 0, uint32_t cpu = 2) {
    if (interrupt_callback_ == 0 || function_dispatcher_ == nullptr) return;
    auto* thread = rex::system::XThread::GetCurrentThread();
    if (thread == nullptr) return;
    thread->SetActiveCpu(uint8_t(cpu));
    uint64_t args[] = {source, interrupt_callback_data_};
    function_dispatcher_->ExecuteInterrupt(thread->thread_state(), interrupt_callback_, args,
                                           uint32_t(std::size(args)));
    if (source == 0) ++vblanks_;
    // Every 600 vblanks: the first 5, then one in 10 (2026-12-18; the same
    // statistics every ten seconds were a large share of a player's log), and
    // always while the guest's callback is still missing. Every one of them
    // with DT_TRACE_D3D9=1.
    static const bool every_stats_line = [] {
      const char* p = std::getenv("DT_TRACE_D3D9");
      return p != nullptr && std::atoi(p) != 0;
    }();
    static uint32_t stats_lines = 0;
    if (source == 0 && (vblanks_ % 600) == 0 &&
        (every_stats_line || ++stats_lines <= 5 || (stats_lines - 5) % 10 == 0 ||
         !GuestCsCallbackReady())) {
      // read AND write pointer, because with only the read pointer a frozen ring
      // is ambiguous: it looks the same whether the guest stopped submitting or
      // the drainer stopped consuming, and those are opposite bugs. If write ==
      // read the guest is waiting on us; if write > read we are behind.
      // Also whether the guest's command-stream interrupt callback has appeared
      // yet -- a source-1 dispatch before it does is delivered to nobody.
      REXLOG_WARN("rexgpu-plume: {} vblanks; {} INTERRUPT packets seen; rptr {:08X} wptr {:08X}{}; "
                  "cs-callback {}; {} cs pending; WAIT parks {:.0f}ms total, {} over 1ms",
                  vblanks_, cs_interrupts_, read_ptr_, write_ptr_.load(),
                  (write_ptr_.load() != read_ptr_ &&
                   write_ptr_.load() != kWritePointerUnset) ? "  <-- WE ARE BEHIND" : "",
                  GuestCsCallbackReady() ? "ready" : "NOT REGISTERED",
                  [this] {
                      std::lock_guard<std::mutex> lock(pending_cs_mutex_);
                      return pending_cs_.size();
                  }(),
                  park_ms_, park_count_1ms_);
      // WHICH registers is the guest actually watching? A stalled guest polls
      // one or two of them relentlessly, and the identity of those is the
      // shortest description of what it is waiting for. Printed as a census so
      // the same run on two platforms can be diffed: the register that differs
      // names the missing side effect.
      //
      // reg_reads_ is written by guest threads and read here on the vsync
      // thread without synchronisation. Deliberate and already the pattern in
      // this file: these are counters for a human, and a torn read costs a
      // wrong digit, not a wrong conclusion.
      {
        uint32_t top[6] = {}, topn[6] = {};
        for (uint32_t r = 0; r < kRegisterCount; ++r) {
          const uint32_t n = reg_reads_[r];
          if (n == 0) continue;
          for (uint32_t s = 0; s < 6; ++s) {
            if (n > topn[s]) {
              for (uint32_t t = 5; t > s; --t) { topn[t] = topn[t - 1]; top[t] = top[t - 1]; }
              topn[s] = n; top[s] = r;
              break;
            }
          }
        }
        std::string census;
        for (uint32_t s = 0; s < 6 && topn[s] != 0; ++s) {
          census += fmt::format("{:04X}x{} ", top[s], topn[s]);
        }
        REXLOG_WARN("rexgpu-plume:   most-read registers: {}", census);
      }
    }
  }

  rex::runtime::FunctionDispatcher* function_dispatcher_ = nullptr;
  rex::system::KernelState* kernel_state_ = nullptr;
  rex::memory::Memory* memory_ = nullptr;

  uint32_t registers_[kRegisterCount];

  uint32_t interrupt_callback_ = 0;
  uint32_t interrupt_callback_data_ = 0;

  uint32_t ring_ptr_ = 0;
  uint32_t ring_size_ = 0;
  uint32_t read_ptr_ = 0;
  uint32_t read_ptr_writeback_ = 0;
  std::atomic<uint32_t> write_ptr_{kWritePointerUnset};

  // Indirect buffers can nest; bounded so a corrupt list cannot recurse away
  // the drain thread's stack.
  uint32_t indirect_depth_ = 0;
  uint64_t packets_ = 0;
  uint64_t indirect_buffers_ = 0;
  uint64_t cs_interrupts_ = 0;
  uint64_t waits_ = 0;
  uint64_t park_lines_ = 0;  // "parked 1000 spins" lines written so far
  uint64_t scratch_writebacks_ = 0;
  uint64_t fences_ = 0;
  uint32_t swaps_ = 0;
  uint64_t zpds_ = 0;
  std::mutex pending_cs_mutex_;
  std::vector<uint32_t> pending_cs_;
  // Kick wake-up: WPTR MMIO writes notify, the drain waits. See DrainLoop.
  std::mutex wake_mutex_;
  std::condition_variable wake_cv_;
  uint32_t pending_cs_ticks_ = 0;
  bool opcode_seen_[128] = {};
  std::vector<uint32_t> reg_reads_ = std::vector<uint32_t>(kRegisterCount, 0);
  uint64_t wptr_writes_ = 0;
  // PFP predication state (reference init: command_processor.h:289-290).
  // Only the drain thread touches these; a predicated packet whose bins do
  // not intersect is skipped whole, which is what stops the XPS replay storm.
  uint64_t bin_select_ = 0xFFFFFFFFull;
  uint64_t bin_mask_ = 0xFFFFFFFFull;
  uint64_t predicated_skips_ = 0;
  uint64_t bin_changes_ = 0;

  void LogBinChange(const char* which) {
    if (bin_changes_ < 16) {
      REXLOG_WARN("rexgpu-plume: SET_BIN_{} -> select={:016X} mask={:016X}", which, bin_select_,
                  bin_mask_);
    }
    ++bin_changes_;
  }

  uint64_t vblanks_ = 0;
  // WAIT_REG_MEM park accounting (drain thread writes, vblank thread reads for
  // the report; torn reads cost a digit, same policy as the other counters).
  double park_ms_ = 0.0;
  uint32_t park_count_1ms_ = 0;
  uint32_t latch_set_logged_ = 0;
  // Publish-before-park bookkeeping (drain thread only, no sync needed).
  uint32_t ring_consumed_ = 0;
  uint32_t ring_published_ = 0;
  // When the last vblank tick fired, for phase-stamping park exits: a clear
  // that lands just AFTER a tick every time is vblank-gated guest work (the
  // park is then the swap throttle, protocol-correct); a uniform phase is a
  // scheduling artifact (fixable). Nanoseconds since steady_clock epoch.
  std::atomic<int64_t> last_tick_ns_{0};
  std::atomic<bool> workers_running_{false};
  rex::system::object_ref<rex::system::XHostThread> drain_thread_;
  rex::system::object_ref<rex::system::XHostThread> vsync_thread_;
};

}  // namespace

// The two entry points every GPU plugin provides (rex/system/gpu_plugin.h).
//
// Shared build: exported from rexgpu-plume.dll under the fixed names the host
// looks up. One-exe build (REXGLUE_STATIC_RUNTIME): this file is linked into
// daytona.exe beside the Xenos plugin, whose entry points have the same two
// names, so here they get names of their own and no external linkage, and a
// file-scope registrar hands them to the host under "plume".
#if defined(REXGLUE_STATIC_RUNTIME)
#define rex_gpu_abi_version rex_gpu_abi_version_plume
#define rex_gpu_create rex_gpu_create_plume
namespace {
#else
extern "C" {
#endif

REX_GPU_PLUGIN_EXPORT uint32_t rex_gpu_abi_version() {
  return rex::system::kGpuPluginAbiVersion;
}

REX_GPU_PLUGIN_EXPORT rex::system::IGraphicsSystem* rex_gpu_create(
    uint32_t abi_version, const rex::system::GpuCreateInfo* info) {
  if (abi_version != rex::system::kGpuPluginAbiVersion) {
    REXLOG_ERROR("rexgpu-plume: ABI {} requested, this plugin is {}", abi_version,
                 rex::system::kGpuPluginAbiVersion);
    return nullptr;
  }
  // The backend is the app's business: this plugin never creates a device.
  // dt_plume picks its own, so anything the host asks for is acceptable.
  if (info != nullptr && info->backend != nullptr) {
    REXLOG_INFO("rexgpu-plume: host asked for backend '{}' -- not used, the native renderer "
                "creates its own device", info->backend);
  }
  return new PlumeGraphicsSystem();
}

#if defined(REXGLUE_STATIC_RUNTIME)
// The host has to link this library whole-archive or this object is dropped;
// rexglue_setup_target's GPU_PLUGINS does that.
rex::system::StaticGpuPluginRegistrar s_register_plume_plugin("plume", &rex_gpu_abi_version,
                                                              &rex_gpu_create);
}  // namespace
#else
}  // extern "C"
#endif
