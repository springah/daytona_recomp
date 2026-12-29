// Daytona USA -- native renderer bring-up on plume (renderbag).
//
// The long-term goal is to replace rexglue's Xenos GPU emulation with a native
// renderer driven by the intercepted D3D9 calls (see
// _tools/daytona_d3d9_sigscan/RENDERER_INPUT_SPEC.md and SHADOW_STATE_TABLE.md).
//
// THIS STAGE (P0) DELIBERATELY DOES NOT DRAW. It stands up the plume device and
// resolves the game's shaders to their precompiled DXIL, and nothing else. The
// window and the present loop stay with rexglue until the draw path exists, so
// nothing here can affect a normal run.
//
// Gated behind DT_PLUME -- unset, every entry point is a no-op.

#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>

namespace rex::ui {
class ImGuiDrawer;
class ImmediateDrawer;
}  // namespace rex::ui

namespace dt_plume {

// True when DT_PLUME is set in the environment.
bool Enabled();

// Create the render interface + device. Idempotent, lazily called on first
// shader creation. Returns false if plume could not initialise (logged).
bool Init();

// Called from the CreateVertexShader / CreatePixelShader hooks with the FNV-1a
// of the guest shader container -- the same hash dt_shader_dump computes, and
// the key into the generated dt_shader_blobs table. Looks the shader up and
// creates the plume shader object.
void OnShaderCreated(uint64_t container_hash, bool is_vertex);

// The guest object address the create call RETURNED, paired with the container
// hash it was built from. This is the only place the two are visible together,
// and it is what lets SetVertexShader/SetPixelShader (which pass an opaque
// handle) be resolved back to a shader we have a blob for.
//
// `code`/`code_size` are the container's physical region -- the microcode as
// created. It is kept so the LIVE copy can be located inside the shader object
// later: the guest D3D9 runtime patches the vertex layout into the vfetch
// instructions at bind time (proven, commit 3755cbc), and that patched copy is
// the only place the vertex format, stride and offset ever appear.
void OnShaderObject(uint32_t shader_object_ea, uint64_t container_hash,
                    const uint8_t* code, uint32_t code_size);

// Resolve a guest address to a host pointer. The caller owns `base`, which the
// REX_RAW_ADDR macro needs in scope, so it is supplied as a callback.
//
// `size` is how many bytes the caller will read. It is not advisory: these
// addresses come from offsets that are still being reverse-engineered, so a
// wrong one is arbitrary, and most of the 4 GB guest reservation is
// uncommitted. The callback returns nullptr unless the WHOLE range is readable
// (see dt_guest_mem.h for why a crash here is the expensive failure mode).
using GuestResolve = const uint8_t* (*)(uint32_t ea, uint32_t size, void* ctx);

// Locate each shader's live microcode and decode the patched vfetch operands
// into a vertex input layout. Safe to call repeatedly; a layout is only derived
// once the runtime has actually patched that shader (i.e. once it has been
// bound), so early calls simply report nothing yet.
void DeriveVertexLayouts(const char* reason, GuestResolve resolve, void* ctx);

// D3D9 patches shaders two ways: DirectShaderPatch rewrites the stored microcode
// in place, and IncrementalShaderPatchAndLoad (its fallback) writes into a
// separate ucode buffer. The 94.6% path takes the second, which is why its
// stored microcode never changes. This is called after that fallback runs, with
// the ucode buffer it just filled -- the only place that layout is ever visible.
void OnIncrementalPatch(uint32_t shader_ea, uint32_t decl_ea, uint32_t ucode_ea,
                        GuestResolve resolve, void* ctx);

// THE patcher itself: sub_82231BF8, the leaf both patch paths converge on.
//
// Read out of the guest (daytona_recomp.8.cpp:52944 and the two call sites at
// sub_82233260+0xD0 / sub_822324F8+0x12C), its contract is:
//
//   sub_82231BF8(r3 = D3DVertexShader*, r4 = destination microcode,
//                r5 = D3DVertexDeclaration*, r6 = per-element stride bytes,
//                r7 = shader variant index)
//
// and its final loop is
//
//   for each patched element i:  memcpy(r4 + (index[i] & 0xFFF) * 12, triple, 12)
//
// i.e. it writes whole 3-dword vfetch instructions into `r4` indexed by
// INSTRUCTION NUMBER -- the same numbering dt_shader_blobs stores in
// element.address. That is the only moment a patched vertex layout exists in
// addressable memory for the 83%-of-draws shader: IncrementalShaderPatchAndLoad
// hands this function a scratch copy it has just memcpy'd INTO THE PM4 COMMAND
// BUFFER (sub_822324F8 builds an IM_LOAD_IMMEDIATE packet around it), so the
// result is DMA'd to the GPU and the shader object is never touched.
//
// `ucode_ea` must be latched before __imp__ runs: r4 is volatile.
void OnVfetchPatch(uint32_t shader_ea, uint32_t ucode_ea, uint32_t decl_ea,
                   uint32_t variant, GuestResolve resolve, void* ctx);

// Build one plume graphics pipeline per observed (VS, PS, topology) combination.
// Needs the vertex layouts, so it only builds a combination once that shader's
// layout is known. Safe to call repeatedly; already-built ones are skipped.
// Hand the renderer the application's existing window to present into, instead
// of it creating a second one. Call once, after the SDK's window exists
// (OnPostSetup) and before the first frame.
//
// The port used to show two windows: the SDK's, which owns input, F11 and the
// close button, and the renderer's, which had the picture. Passing the SDK's
// native handle here means there is one window that both owns input and shows
// the game. A null handle, or never calling this, leaves the old behaviour --
// the renderer makes its own.
void SetHostWindow(void* native_handle);

// The SDK overlay in detached mode (settings dialog, debug console, hints).
// main.cpp hands over the SDK's ImGuiDrawer once the window exists; every
// present then composites it over the blitted frame.
void SetImGuiDrawer(rex::ui::ImGuiDrawer* drawer);

// Factory for ReXApp::OnCreateImmediateDrawer -- the plume-backed renderer the
// SDK's ImGui draws through. Owned by the SDK after return.
std::unique_ptr<rex::ui::ImmediateDrawer> CreateImmediateDrawer();

// Runs on the RENDER thread immediately before the overlay's ImGuiDrawer::Draw
// each present. This is where the app mutates the dialog list (open/close the
// settings dialog): AddDialog/RemoveDialog from the key callback's UI thread
// would race the Draw that iterates it.
void SetOverlayPreDraw(std::function<void()> fn);
// Runs on the render thread OUTSIDE the overlay's pass, before a picture of the
// swapchain is acquired: the place to make textures for the overlay. The
// drawer's CreateTexture copies the pixels in at once here (the pre-draw hook
// and a dialog's OnDraw are inside the pass, where it must not). At every frame
// end, so what it does when there is nothing to do must cost nothing. No ImGui
// calls.
void SetOverlayPrepare(std::function<void()> fn);

// Runs `fn` while the renderer draws nothing, or returns false at once when it
// is busy: this call never waits (the UI thread must not wait for a present into
// its own window), and a caller may try it again. From the pre-draw hook to the
// end of the present, the wait for the frame's GPU work included, it is busy.
// For the UI thread to change what the overlay consists of.
bool TryBetweenDraws(const std::function<void()>& fn);

// One frame of the overlay alone on a cleared window, for the time before the
// game runs: the set-up window (src/launcher) is an overlay dialog, and with
// no guest there is no Swap to composite it on. Brings the device, the queue
// and the swapchain up if they are not (SetHostWindow and SetImGuiDrawer
// first); the frame target is left for the first guest frame. Call it from
// one thread at a time and stop before the game starts. False when nothing
// could be shown (no device, no window yet, no drawer).
bool PresentOverlayOnly();

void BuildPipelines(const char* reason);

// True when a combination has been discovered that has no pipeline yet.
//
// The caller that matters is the guest Swap hook. Building on discovery INSIDE
// the renderer is not possible: the only build call that does not need a guest
// memory resolver lives at the tail of EndFrame, and EndFrame cannot run until
// a frame is open, which needs a recorded draw, which needs a pipeline. That
// loop kept the FIRST pipeline -- and therefore the whole picture -- waiting for
// the 600-frame periodic tick. Asking from outside the loop breaks it.
bool PipelinesDirty();

// Turn the native renderer OFF for this run, regardless of DT_PLUME. For
// configurations that cannot host it -- an explicit --gpu_plugin=xenos runs the
// Xenos renderer on the same window, and the two together die silently seconds
// after launch. Must win over the env default, hence a call and not a setenv.
void ForceDisable();

// daytona.ini's [Graphics] internal_resolution_scale: the frame target is
// 1280x720 times this (2 = 2560x1440, 3 = 3840x2160), and the present scales
// it to the window as before. 0 is "the window's size" (the ini's `window`):
// the largest picture of the game's shape that fits in the window, pixel for
// pixel, following the window when it is resized or goes fullscreen.
// May be called at any time: a change is taken up at the next guest Swap, with
// no restart. Values above what the renderer or the device can make are
// stepped down.
void SetInternalResolutionScale(uint32_t scale);
uint32_t InternalResolutionScale();
// [Graphics] antialiasing: 1 (off, the default), 2, 4 or 8 samples a pixel where the game
// itself asks the console for multisampling: the 3D picture, not the HUD. May be called at
// any time: taken up at the next guest Swap. What the card cannot make is stepped down.
void SetAntialiasing(uint32_t samples);
// The samples in use, when they are fewer than what SetAntialiasing asked for (1: none); 0 =
// as asked, or not taken up yet. Any thread.
uint32_t AntialiasingSteppedDownTo();
// [Graphics] anisotropic_filtering: -1 what the game asks for (app), 0 none
// (off), else 2 to 16 for every linear-filtered texture the game made with mip
// levels. Call before the first frame; read when the first sampler is made, so
// a later change takes effect at the next start.
void SetAnisotropicFiltering(int level);
// [Graphics] gamma_ramp: the console's display gamma ramp in the copy into the
// window (darker middle tones, as the console sends the picture to a TV and as
// the emulated renderer shows it). Off by default. A change shows at once.
void SetGammaRamp(bool on);
// The frame target as it is right now (0x0 before the first frame).
void FrameTargetSize(uint32_t* width, uint32_t* height);

// daytona.ini's [Display] vsync for the native renderer. On (the default) shows
// the picture without tearing and without waiting for the screen; off allows
// tearing. May be called at any time, from any thread: a change is taken up
// between two pictures, at the next present.
void SetVsync(bool on);
// What is asked for now (DT_PLUME_VSYNC has the last word).
bool Vsync();
// What the setting comes to where the display does not offer what it stands for (Vulkan): the nearest there is.
// Off, no present that tears (gamescope, for one): one that does not wait (mailbox), else the one that does (FIFO).
// On, no tear-free present that does not wait (macOS, for one): one that may tear, and only without that FIFO.
enum class VsyncGives { kWhatItSays, kOffNoTearing, kOffWaiting, kOnMayTear, kOnWaiting };
VsyncGives WhatVsyncGives();
// Which screen the window is on, asked for now and then on the window's thread (0 = not known). When it is another one
// than before, the present mode is chosen again for it (Vulkan), and WhatVsyncGives says what that came to.
void WindowIsOn(uint64_t screen);
// The window as the swapchain has it, in pixels (0x0 before there is one).
void WindowPixels(uint32_t* width, uint32_t* height);

// Create the swapchain if it does not exist yet. Safe and cheap to call every
// guest Swap; returns immediately once there is one.
//
// Needed because the FIRST attempt happens at the first frame, which since the
// intro-logo fix is t+0.1s. On Windows that is fine -- an HWND has a client rect
// the moment it exists. On X11 the window is not mapped that early, it measures
// 0x0, and plume calls the swapchain empty. Retrying from EndFrame was the
// obvious fix and the wrong one: EndFrame only runs when the guest swaps, so a
// guest that stops swapping never retries -- which is exactly the state a Deck
// was found in, with a perfectly good 1280x722 window and a headless renderer.
void RetrySwapchain();

// Create the static expansion index buffers. QUADLIST and TRIANGLEFAN do not
// exist in D3D12/Vulkan, and neither depends on the vertex data, so one index
// buffer per topology serves every draw.
bool BuildIndexBuffers();

// Snapshot a draw's vertex data into a plume buffer, byte-swapping per
// component. Guest data is big-endian, and the swap width differs per attribute
// (a blanket dword swap would reverse the 8-8-8-8 COLOR channels), so this needs
// the derived layout. Bounded: only the first few draws per combination are
// captured, since the point is to validate the path, not to feed a renderer yet.
// Takes only `base`: start/count/shader are latched by OnDrawVertices before
// __imp__ runs. Argument registers are volatile, so r5/r6 read after the call
// are clobbered, and the draw's internal flush rewrites the bound shader.
void SnapshotDrawVertices(const uint8_t* base);

// ── Draw-state shadow ────────────────────────────────────────────────────────
// Argument decoding lives in gen_trace.py's SEMANTIC map, from the XDK 20500
// d3d9.h prototypes. These run on the game's render thread at up to ~885
// draws/frame, so they must stay cheap.
void OnSetVertexShader(uint32_t shader_ea);
void OnSetPixelShader(uint32_t shader_ea);
void OnSetVertexDeclaration(uint32_t decl_ea);
void OnSetStreamSource(uint32_t stream, uint32_t buffer_ea, uint32_t offset, uint32_t stride);
// `base` is the guest memory base, needed by the bounded vertex snapshot.
void OnDrawVertices(uint32_t device_ea, uint32_t primitive_type, uint32_t start_vertex,
                    uint32_t vertex_count, const uint8_t* base);

// D3DDevice_GpuBeginShaderConstantF4 -- the game's ONLY route for float shader
// constants. It hands back a pointer and the game writes the values into it, so
// there is no device-side shadow to read: the address must be captured here, at
// the call, and the values read later once the game has filled them.
//
// Measured: PixelShader=0 with StartRegister=72 Count=4 (the mvp matrix) and
// PixelShader=1 with StartRegister=40 Count=4. `dest_ea` is the RETURN value,
// so it can only be read after __imp__ runs.
void OnGpuBeginShaderConstantF4(bool pixel_shader, uint32_t start_register, uint32_t count,
                                uint32_t dest_ea, const uint8_t* base);

// D3DDevice_ClearF (sub_8222C390) -- the only clear the guest ever issues, and
// with the frame target now persisting across Swaps, the only thing that
// clears ours. D3DDevice_Clear tail-calls it, so this one hook covers both.
//
//   Flags   D3DCLEAR_TARGET0..3 = 0x01..0x08, ZBUFFER = 0x10, STENCIL = 0x20
//   rect_ea nullptr = whole target (all observed calls)
//   color_ea  D3DVECTOR4 of big-endian floats in guest memory
void OnClear(uint32_t flags, uint32_t rect_ea, uint32_t color_ea, float z, uint32_t stencil,
             const uint8_t* base);

// D3DDevice_Resolve -- the handshake that closes the architecture. The GPU
// plugin discards draws, so EDRAM is empty, so the guest's resolve would write
// nothing -- and the guest re-submits its rendering forever waiting for output
// that never lands (measured: two descriptor stacks churning at loop rate;
// xenos converges in six rounds). But THIS renderer has the frame: so at
// resolve time, submit whatever has been recorded and write those pixels into
// the destination texture in guest memory, tiled and byte-ordered the way the
// guest expects to read them.
//
// `dest_texture_ea` is the guest D3DBaseTexture object (its GPU fetch constant
// is embedded in the header); resolution and scaling are derived from it.
void OnResolve(uint32_t dest_texture_ea, const uint8_t* base);

// D3DDevice_ResolveEx (sub_8222DA70) -- the resolve's Flags word, which carries
// D3DRESOLVE_CLEARRENDERTARGET (0x0100) and D3DRESOLVE_CLEARDEPTHSTENCIL
// (0x0200): a console title may clear EDRAM entirely through Resolve and never
// call Clear once. Taken here rather than at D3DDevice_Resolve because that is
// a shim which shifts its arguments and tail-calls this, so this one hook sees
// both entry points with Flags still in r4.
//
// MEASURED: Daytona sets 0x0300 (both clear bits) on three resolves in four,
// clear colour (1,1,1,0). So this is not a hypothetical -- with the frame
// target persisting across Swap, the resolve-clear is the majority of what
// clears it. Recorded as a pending clear that the next BeginFrame executes,
// because a resolve-clear happens after the copy-out. DT_PLUME_RESOLVECLEAR=0
// reverts to ignoring the bits.
//
// `stack_ea` is the guest r1 at entry; pClearColor lives at r1+92 and
// ClearStencil at r1+108 (the shim's `stw r31,92(r1)` / `stw r29,108(r1)`).
// ClearZ is a float parameter, hence in f1, hence passed in.
void OnResolveFlags(uint32_t flags, uint32_t stack_ea, float clear_z, const uint8_t* base);

// D3DDevice_InvalidateGpuCache(pDevice, pBaseAddress, Size, Flags)
// (XDK 20209 d3d9.h:2286) -- the guest's own "I rewrote this memory" signal,
// which on real hardware it MUST issue or the GPU's texture cache serves stale
// texels. Exact, free, and blind to none of the changes the sampled content
// probe cannot see. r4/r5 verified against the recompiled body.
void OnGpuCacheInvalidate(uint32_t base_addr, uint32_t size);

// D3DDevice_Swap -- the game's frame boundary, and so ours.
//
// Every draw between two Swaps is recorded into ONE command list against ONE
// colour+depth target, cleared once. This closes that list, copies the result
// into a swapchain backbuffer, presents it, and frees the frame's uploads.
//
// A frame in which the game drew nothing never opened a list, so this is a
// no-op rather than a present of a stale picture.
//
// `gamma_ramp` is the display gamma ramp the device holds (CDevice+15280,
// 1536 bytes: red, green and blue, 256 big-endian 16-bit entries each, top ten
// bits used), or nullptr. It goes into the copy into the window.
void OnFrameEnd(const uint8_t* gamma_ramp);

// The game held still (dt_freeze.h): the last picture the game finished, presented again with
// the overlay drawn over it (its pre-draw hook runs as at every present). From the game's frame
// thread, between two of its frames. False when nothing could be shown (no picture yet, a frame
// still open, a minimised window); the caller paces itself either way. Not counted in the
// "timing over 300 frames" line.
bool PresentFrozen();
// True once there is a finished picture to present again.
bool HasPicture();
// How many presents so far ran the overlay's pre-draw hook (where the menu opens and closes).
uint64_t PreDrawCount();
// The game's window is minimised (a failing present is expected then).
bool WindowMinimised();
// The game was held this long: the "timing over 300 frames" window does not count it.
void NoteFrozen(std::chrono::steady_clock::duration held);

// Log what resolved and what did not.
void Dump(const char* reason);

void Shutdown();

}  // namespace dt_plume
