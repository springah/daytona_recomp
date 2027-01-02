# daytona - ReXGlue Recompiled Project (Daytona USA / Sega Racing Classic XBLA)
#
# SDK boilerplate (SDK discovery, generated sources, rexglue_setup_target) lives
# in generated/rexglue.cmake, which `rexglue codegen` emits. Run scripts/regen.sh
# to (re)generate it together with the recompiled sources under generated/.

cmake_minimum_required(VERSION 3.25)
# 1.1.x: the native renderer replaced the Xenos GPU plugin as the default,
# which is a different product from the 1.0.x line (tags v1.0.0-v1.0.2, the
# stock SDK-renderer port; `main` is the native renderer's since 1.1). The
# version has to say which one you are holding.
#
# 1.1.1 = beta 1.1: boot no longer serializes behind the swap guard (publish-
# before-park), the swapchain retries from the Swap hook (the Deck headless
# boot), --gpu_plugin=xenos alone no longer crashes, first-launch note in the
# READMEs.
#
# 1.1.2 = beta 1.2: the attract-loop freeze (texture heap exhaustion at 1024
# slots -- cap now 4096 with a guard that degrades instead of wedging), and the
# first macOS picture (GPU plugins staged under the .so names the loader wants,
# volk finds the bundled MoltenVK, EnsureWindow grew its Cocoa branch).
#
# 1.1.3 = beta 1.3: the settings overlay EXISTS under the native renderer (the
# SDK never stood it up when a GPU plugin declines presentation -- no drawer,
# no F4 bind; the app owns the stack now and dt_plume composites it), and
# Start+Select on a pad opens it too.
#
# 1.1.4 = beta 1.4: the texture heap recycles (LRU eviction and a free list
# behind the 4096 guard, so long sessions can no longer degrade for good), and
# the three remaining Live blades (QuickChat, PlayerReview, GameInvite) get the
# open/close notification handshake instead of the SDK's silent-success stub.
# 1.1.5: build.ps1 / build.bat -- one command takes a fresh Windows clone to a
# built daytona.exe (tools via winget, VS dev shell, SDK CLI, extractor, regen,
# preset build); no runtime change.
# 1.1.6: the SDK no longer crashes on the way out after a failed launch (the
# "Entrypoint XEX not found" box), and the SDK submodule points at the public
# springah/rexglue-sdk fork so a fresh recursive clone can fetch it.
# 1.1.7: a failed launch could still hang on the way out (about one run in
# ten); it now exits at once. The binaries no longer record the build
# machine's source paths or library run-paths.
# 1.1.8: the overlay's "Save to config" keeps daytona.ini's sections and
# comments instead of flattening the file; ini keys the native renderer
# ignores say so; "Quit game" in the overlay and a Start+Select hold on a pad.
# 1.1.9: two SDK fixes found while building 1.1.8 for macOS and the Deck: a
# crash a few seconds into boot (two threads naming a new thread at once) and
# guest memory left behind in /dev/shm by every run on Linux.
# 1.1.10: `daytona --prepare` unpacks the XBLA package itself (no Python),
# `--data_root` keeps everything the game writes in one folder, and the
# bundles carry recomplauncher.json for RecompLauncher's one-click setup.
# 1.1.11: one daytona.exe on Windows (no DLLs), ultrawide, internal
# resolution up to 4K, tear-free vsync, a reworked settings overlay, the
# pad's Start+Select chord on Windows, a steering wheel with force
# feedback (built, not yet tried on a wheel), and the set-up window of the
# sibling ports (takes the game package; holds the updater).
# 1.1.12: more than 60 pictures a second at the game's own speed
# ([Display] refresh_rate), tree textures that no longer speckle, and F11
# out of fullscreen into a window that fits the desktop.
# 1.1.13: F11 is remembered at the next start, "Reset all to defaults"
# covers the port's own settings rows, and the log says how far a function
# key got (GitHub issue 12).
# 1.2.0: the first release since 1.1.10 for all three systems, with
# everything 1.1.11 to 1.1.13 added on Windows now on Steam Deck / Linux
# and macOS too. The Steam Deck / Linux build is one AppImage.
# 1.2.1: Steam's on-screen keyboard no longer opens over the game on a
# Steam Deck, and the Linux build quits when the system asks it to.
# 1.2.2: keyboard controls made for the game (arrows or WASD to drive,
# 1 to 4 for the gears, 5 to 8 for the cameras).
# 1.2.3: the F4 settings work with a controller alone, the HUD can sit at
# the edges of a wide screen, the update check on Steam Deck / Linux and
# macOS, tear-free picture on Steam Deck / Linux, old logs cleaned up.
# 1.2.4: no more block of sky missing on very wide pictures, a size setting
# for the F4 settings' text (larger by itself on a Steam Deck), and a fix
# for RecompLauncher's "Skip Easy Setup".
# 1.2.5: steering wheel pedals and buttons are set up by pressing them in
# the F4 settings, and pedals on a USB cable of their own are read.
# 1.2.6: from the first real wheel report (a Thrustmaster T300RS):
# Thrustmaster pedals right on automatic, the collision push the right way
# round, and force-feedback test buttons on the Steering wheel page.
# 1.2.7: the Steam Deck / Linux AppImage starts on older Linux systems
# (glibc 2.35, Ubuntu 22.04, and newer); its file name ends -x86_64.AppImage.
# 1.2.8: steering wheel force feedback, from two more reports: the strength
# setting scales every force, a centre dead zone and a centring strength for
# the spring, and a switch for the light steering force.
# 1.2.9: dynamic resolution: internal_resolution_scale = window draws the game
# at the window's own size and follows it; aspect_ratio = auto follows the
# window too; both F4 rows take effect at once.
# 1.2.10: stick steering settings ([Controller] stick_dead_zone,
# stick_response, stick_speed), and the Windows build scripts no longer trip
# over a Unix tool set that is first on the PATH.
# 1.2.11: steering wheel fixes from a T300RS owner's tests and a review of the
# whole wheel stack (test buttons push the way they say, pedals that have not
# reported yet, a wheel taken by another program), and a Debug page in the F4
# settings.
# 1.2.12: a 16:10 picture (aspect_ratio = 16:10, or auto on a 16:10 screen),
# so a Steam Deck's 1280x800 screen is filled; a new install on a Deck starts
# with settings for its screen.
# 1.2.13: about a third of the processor time on a Steam Deck (a thread that had
# ended kept a core, the audio thread and the game's frame wait spun), the
# Achievements list, bug fixes from a review (a save that cannot empty
# daytona.ini, folders with letters outside the system's language, lines of the
# file that are not understood are said), and the line of keys at the start.
# 1.2.14: no crackle on a Steam Deck (the audio device took four frames at a
# time), a race pauses behind the settings, a thread that is stuck is stopped
# and said, the timer thread no longer spins on Linux, and rarer bugs from the
# review (the updater and pre-releases, what an interrupted set-up left behind).
# 1.2.15: smoother and lighter. Vertex data is copied once per draw and texture
# lookups are remembered within a frame (a Steam Deck holds its pace through
# the heaviest stretch of track), vblank ticks go out at their own time, the
# timer thread sleeps on Windows, audio requests are evenly paced on Linux, and
# fixes from a review of v1.2.13 / v1.2.14 (saving daytona.ini, the pause notice).
# 1.2.16: the log file is written on a background thread (a write to a slow
# disk froze the game for a moment when it came from the game's main thread).
# 1.3.0: a new settings menu (ports_menu, shared with the sibling ports), an
# update install on Windows that survives being cut off, your own music, and a
# window that gives nothing to draw on is asked again.
# 1.3.1: songs chosen and disc music imported in the settings menu, several
# buttons for one wheel action, no start that stands still on a busy Linux
# machine, the sky in Mirror Mode on a picture that is not 16:9.
# 1.3.2: local network play (experimental, off by default), antialiasing, the
# game's own mip levels, even movement above 60 after a late picture, and lists
# of choices in the settings menu.
# 1.3.3: a damaged or missing game file is named before the start, a failed
# start ends at once, nothing the game loads is lost above 60 (the black marker
# in network races), and the menu says what antialiasing is in use.
# 1.3.4: a damaged game file is said on the screen on Linux too, the set-up
# window refuses a damaged or unreadable folder, message boxes carry the game's
# name, a disc read error has a message, and saves are replaced more safely.
# 1.3.5: the set-up window no longer stops answering where a picture takes long
# and no longer uses more and more memory, room and write access are looked at
# before the game is unpacked, and your own songs are as loud as the game's.
# 1.3.6: the set-up window is the one the ports share (ports_menu), with "Back"
# while GitHub is being asked, and it keeps to the folder that was chosen.
# 1.3.7: the game looks for a newer version at every start and asks before it
# installs one, the version before is kept, and the updater is the one the ports
# share (ports_menu).
# 1.3.8: a start that waits for GitHub's answer says so, and the first pictures on
# macOS are black.
project(daytona VERSION 1.3.8 LANGUAGES C CXX)

# A preset names the compiler "clang++", and from the second configure on the cache has that bare name in place of the
# full path that CMake found for it. build.ps1 takes that for another compiler and sets the folder up afresh, and every
# option set by hand (DT_EMULATED_GPU, RECOMP_TEST_HOOKS) is lost. So the cache gets the path again; CMake itself
# compares what the name leads to, and still notices a compiler that is another one.
foreach(_lang C CXX)
    if(NOT IS_ABSOLUTE "$CACHE{CMAKE_${_lang}_COMPILER}")
        set(CMAKE_${_lang}_COMPILER "${CMAKE_${_lang}_COMPILER}" CACHE STRING "The compiler, by its full path" FORCE)
    endif()
endforeach()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# SDK resolution: default to the pinned submodule when REXSDK_DIR isn't set
# (the presets pass $env{REXSDK_DIR}, which lands here as "" when unset).
# Point REXSDK_DIR elsewhere to build against a live SDK checkout instead.
if(NOT REXSDK_DIR AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/rexglue-sdk/CMakeLists.txt")
    set(REXSDK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/rexglue-sdk"
        CACHE PATH "Path to rexglue-sdk source tree" FORCE)
endif()

# Keep the build machine's directory names out of the binaries. Assertions, log
# calls and debug info record source paths; map the tree's root to "." so they
# read "./src/main.cpp" rather than the full path of whoever built it. This has
# to come before the SDK is added below, so that its targets get the flag too.
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    set(_path_maps "-ffile-prefix-map=${CMAKE_SOURCE_DIR}=.")
    cmake_path(IS_PREFIX CMAKE_SOURCE_DIR "${REXSDK_DIR}" NORMALIZE _sdk_in_tree)
    if(REXSDK_DIR AND NOT _sdk_in_tree)
        list(APPEND _path_maps "-ffile-prefix-map=${REXSDK_DIR}=./rexglue-sdk")
    endif()
    foreach(_map IN LISTS _path_maps)
        if(CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
            set(_map "/clang:${_map}")  # clang-cl spelling
        endif()
        add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX,OBJC,OBJCXX>:${_map}>")
    endforeach()
endif()

# One exe, no DLLs (Windows): the SDK's runtime and the GPU plugin (the native
# renderer's rexgpu-plume) are built as static libraries and linked WHOLE into
# daytona.exe, with the static C runtime (/MT) and Tracy off. All of this has to
# be decided before the SDK is added (generated/rexglue.cmake). Turn the option
# off for the old form: daytona.exe + rexruntime.dll + rexgpu-plume.dll with the
# DLL C runtime. Linux and macOS keep the shared libraries.
if(WIN32)
    option(DAYTONA_STATIC_RUNTIME "Link the SDK runtime and GPU plugin statically into daytona.exe (one exe, no DLLs)" ON)
else()
    set(DAYTONA_STATIC_RUNTIME OFF)
endif()
if(DAYTONA_STATIC_RUNTIME)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    set(REXGLUE_STATIC_RUNTIME ON CACHE BOOL "Static SDK runtime (see DAYTONA_STATIC_RUNTIME)" FORCE)
    set(REXGLUE_ENABLE_TRACY OFF CACHE BOOL "Tracy off: it would be a separate DLL" FORCE)
else()
    set(REXGLUE_STATIC_RUNTIME OFF CACHE BOOL "Static SDK runtime (see DAYTONA_STATIC_RUNTIME)" FORCE)
endif()

# generated/ is derived and gitignored, so a fresh clone configures against a
# tree that does not have it yet. Without this, the failure is CMake's own
# "include could not find requested file: generated/rexglue.cmake", which says
# nothing about what to run. Name the command instead.
# (adopted from the sibling repo's cmake/require_codegen.cmake, moved from a
# build-time `cmake -P` to configure time because that is where ours breaks.)
if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/generated/rexglue.cmake")
    message(FATAL_ERROR
        "generated/rexglue.cmake not found -- the recompiled sources have not "
        "been generated yet.\n"
        "  Run:  scripts/regen.sh\n"
        "(it needs the rexglue CLI built from thirdparty/rexglue-sdk; see BUILDING.md step 2)")
endif()

include(generated/rexglue.cmake)

# Hand-written host sources (the SDK app main + recompiled guest code are added
# by rexglue_setup_target below).
set(DAYTONA_SOURCES
    src/main.cpp
    # Where everything the game writes goes: --data_root, a launcher's variable, or neither.
    src/dt_data_folder.cpp
    # The first thing a start does: no path of 260 bytes or more reaches the graphics driver.
    src/dt_exe_path.cpp
    # A PC without Direct3D 12: a sentence and an exit code, not a crash.
    src/dt_delay_load.cpp
    # A file of the game that is missing or damaged: said before the start, not a stuck screen or a crash.
    src/dt_game_files.cpp
    # --prepare: unpacks the player's XBLA package (extract_game.py's reader).
    src/dt_prepare.cpp
    # The set-up window (the sibling ports' launcher): first-run install of the player's own game files, inside
    # daytona.exe. Shown when the game data root holds no default.xex.
    src/launcher/game_source.cpp
    # What the settings menu and main.cpp share with it: the restart on its Updates page, RecompLauncher, a message box.
    src/launcher/program_start.cpp
    # What the window's pages (ports_menu's) are told of this game.
    src/launcher/setup_host.cpp
    src/stubs.cpp
    # Steering wheel: the game's wheel reader, fed from the SDK's wheel (SDL).
    src/dt_wheel.cpp
    src/dt_stick.cpp
    # DT_WHEEL_PROBE=1: a wheel with no device behind it, and a log of what the game sends it (test switch).
    src/dt_wheel_probe.cpp
    src/dt_commit.cpp
    # [Network] lan, off by default: the game's own system link mode, and the check of its packets.
    src/dt_lan.cpp
    src/dt_lan_check.cpp
    # DT_AUTOPILOT=1: reach a race and drive with no key presses (test switch for unattended runs).
    src/dt_autopilot.cpp
    # DT_ASPECT: a wider display mode than 16:9, from the game's own mode record.
    src/dt_aspect.cpp
    # DT_FRAME_PROBE=1: logs the stages of one game frame and the call chain to each (developer switch).
    src/dt_frame_probe.cpp
    # [Display] refresh_rate: more than 60 pictures a second at the game's own speed (off at 60).
    src/dt_fps_blend.cpp
    # What of the in-game settings menu is this game's own (the ports_menu library, below).
    src/dt_menu.cpp
    src/dt_menu_keys.cpp
    src/dt_menu_music.cpp
    src/dt_menu_lan.cpp
    src/dt_menu_settings.cpp
    src/dt_menu_wheel.cpp
    src/daytona_debug.cpp
    # spike/d3d9-hook-trace phase 0: pass-through D3D9 call tracer (generated).
    src/dt_d3d9_trace.cpp
    src/dt_d3d9_hooks.cpp
    # DT_NOAUDIO: silent-but-functional audio for unattended runs.
    src/dt_null_audio.cpp
    # [Audio] custom_music: the player's own songs from the music folder (WAV, FLAC, OGG, MP3 -> ADX).
    src/dt_music.cpp
    # ... made as loud as the game's own songs.
    src/dt_loudness.cpp
    # ... with the single-file decoders in thirdparty/audio_decoders, which only this file includes.
    src/dt_song_decode.cpp
    # --import_music: the music of the player's Dreamcast / Saturn disc image (.chd, .cue, .gdi).
    src/dt_disc.cpp
    src/dt_music_import.cpp
    # [Audio] course_songs: the imported sets, and the menu's file list to import from.
    src/dt_music_sets.cpp
    src/dt_image_list.cpp
    # ... and a song of the player's own put in its place from the menu.
    src/dt_own_songs.cpp
    src/dt_shader_dump.cpp
    # Guarded guest-memory reads: a wrong reverse-engineered offset must log,
    # not segfault.
    src/dt_guest_mem.cpp
    # Native renderer (spike): plume bring-up + the game's 9 precompiled shaders.
    # dt_shader_blobs.cpp is GENERATED -- see _tools/daytona_d3d9_sigscan/gen_shader_blobs.py.
    src/dt_shader_blobs.cpp
    # dt_blit_blobs.cpp is GENERATED from shaders/blit.hlsl by scripts/gen_blit_blobs.py,
    # and committed, so an ordinary build needs no shader compiler. It is the only
    # shader in this port that is not the guest's: the present blit.
    src/dt_blit_blobs.cpp
    # dt_imgui_blobs.cpp likewise, from shaders/imgui.hlsl by gen_imgui_blobs.py:
    # the SDK overlay (settings/console) drawn by the native renderer.
    src/dt_imgui_blobs.cpp
    src/dt_plume.cpp
    src/dt_plume_surface.cpp
    src/dt_shader_patchtest.cpp
)

# plume (renderbag) -- the RHI the native renderer targets, replacing rexglue's
# Xenos GPU emulation. Vendored as a submodule with its own contrib deps (volk,
# Vulkan-Headers, VulkanMemoryAllocator, D3D12MemoryAllocator), so this does not
# depend on the UnleashedRecomp checkout. D3D12 is the first backend: the shader
# blobs are signed DXIL and verified.
set(PLUME_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
add_subdirectory(thirdparty/plume EXCLUDE_FROM_ALL)

# smol-v -- the SPIR-V decompressor. dt_shader_blobs stores its SPIR-V smol-v
# encoded because that is what XenosRecomp emits, and until this was linked the
# Vulkan branch of OnShaderCreated was a stub that failed every shader. That
# made a Linux/Deck build pointless: it would start and render nothing.
#
# Vendored (two files, MIT/public-domain, license.txt kept) from the same
# _tools/XenosRecomp checkout that GENERATED the blobs, so the decoder and the
# encoder cannot drift.
add_library(smolv STATIC thirdparty/smol-v/source/smolv.cpp)
target_include_directories(smolv PUBLIC thirdparty/smol-v/source)

# ports_menu -- the in-game settings menu shared by the recomp ports (Dear ImGui only, names no game). It takes the
# include folders of the ImGui the SDK builds and links none of its own: the one in rexruntime is the only one.
set(DAYTONA_PORTS_MENU_DIR "${CMAKE_SOURCE_DIR}/thirdparty/ports_menu" CACHE PATH "Path to the ports_menu source tree")
if(NOT EXISTS "${DAYTONA_PORTS_MENU_DIR}/CMakeLists.txt")
    message(FATAL_ERROR
        "The ports_menu library is not in ${DAYTONA_PORTS_MENU_DIR}.\n"
        "  It is a submodule: git submodule update --init --recursive\n"
        "  (or, for a copy elsewhere, -DDAYTONA_PORTS_MENU_DIR=<its source folder>; see BUILDING.md step 4)")
endif()
set(PMENU_IMGUI_TARGET imgui CACHE STRING "The SDK's Dear ImGui" FORCE)
set(PMENU_BUILD_TESTHOST OFF CACHE BOOL "" FORCE)
# Its second part, for games on this SDK (ports_menu_rexglue): built because the SDK's target is named here.
set(PMENU_REXGLUE_TARGETS rex::runtime CACHE STRING "The SDK" FORCE)
set(PMENU_REXGLUE_WHEEL ON CACHE BOOL "Its steering wheel pages" FORCE)
set(PMENU_REXGLUE_SETUP ON CACHE BOOL "Its set-up window" FORCE)
# Its third part (ports_menu_files): the updater, the system's file dialog, the archive reader and SHA-1.
set(PMENU_BUILD_FILES ON CACHE BOOL "Its updater and file helpers" FORCE)
add_subdirectory("${DAYTONA_PORTS_MENU_DIR}" "${CMAKE_BINARY_DIR}/ports_menu" EXCLUDE_FROM_ALL)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU" AND NOT CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    # As for the other sources (see the path maps above), for a copy outside this tree.
    foreach(part ports_menu ports_menu_rexglue ports_menu_files)
        target_compile_options(${part} PRIVATE "-ffile-prefix-map=${DAYTONA_PORTS_MENU_DIR}=./ports_menu")
    endforeach()
endif()

# Embed the application icon + VERSIONINFO resource (visible in Explorer /
# taskbar) via a Windows resource script generated with the absolute .ico path
# and project version substituted, so the RC compiler resolves the icon
# regardless of CWD. Guarded on EXISTS so the build still works if the icon is
# ever removed.
set(DAYTONA_ICON_ABS "${CMAKE_CURRENT_SOURCE_DIR}/src/daytona.ico")
# The application manifest (UTF-8 as the program's code page; see the file). As a
# source of the target CMake hands it to the linker (/MANIFESTINPUT), which merges
# it into the manifest it embeds.
set(DAYTONA_MANIFEST_ABS "${CMAKE_CURRENT_SOURCE_DIR}/src/daytona.manifest")
if(WIN32 AND EXISTS "${DAYTONA_ICON_ABS}")
    enable_language(RC)
    configure_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/src/daytona.rc.in"
        "${CMAKE_CURRENT_BINARY_DIR}/daytona.rc"
        @ONLY)
    add_executable(daytona WIN32 ${DAYTONA_SOURCES} "${CMAKE_CURRENT_BINARY_DIR}/daytona.rc"
        "${DAYTONA_MANIFEST_ABS}")
elseif(WIN32)
    add_executable(daytona WIN32 ${DAYTONA_SOURCES} "${DAYTONA_MANIFEST_ABS}")
else()
    add_executable(daytona ${DAYTONA_SOURCES})
endif()

# Linux: libgcc_s first among the libraries the program loads. glibc ends a thread
# (pthread_exit, which is how a game thread that returns is ended) by unwinding its
# stack with libgcc_s. The AppImage is built against LLVM's libc++, whose libc++abi
# brings LLVM's own libunwind, and with that one earlier in the list the two were
# mixed: libgcc_s walked the stack and the C++ personality routine asked libunwind
# about libgcc_s's context. The thread jumped into its own stack and then faulted
# there for good, a whole processor core for every game thread that had ended
# (found on a Steam Deck, 2026-12-17; every AppImage from v1.2.7). With libgcc_s
# first every _Unwind_ call is its own. scripts/build_appimage_jammy.sh checks the
# order in the finished program.
if(UNIX AND NOT APPLE)
    target_link_options(daytona PRIVATE
        "LINKER:--push-state,--no-as-needed" "-l:libgcc_s.so.1" "LINKER:--pop-state")
endif()

# Links rex::runtime, adds the generated entrypoint sources + SDK windowed-app
# main, and applies platform settings (see generated/rexglue.cmake ->
# rexglue_configure_target).
# rexgpu-plume -- the GPU plugin for the native renderer. It supplies the
# guest-side bookkeeping a GPU owes the game (vblank + interrupt callback, the
# register window, draining the ring) and executes no packets: the drawing
# arrives through the D3D9 hooks instead. Staged next to the exe by
# rexglue_setup_target's GPU_PLUGINS below. See src/gpu_plume/plugin.cpp for why
# it does not draw.
#
# Links rexruntime ONLY: it already contains the rexcore/rexui object
# libraries, and linking those again duplicates every symbol in them.
#
# One-exe build: a static library instead, linked whole into daytona.exe by
# GPU_PLUGINS (its registration is a file-scope object; see plugin.cpp).
if(DAYTONA_STATIC_RUNTIME)
    add_library(rexgpu-plume STATIC src/gpu_plume/plugin.cpp)
else()
    add_library(rexgpu-plume SHARED src/gpu_plume/plugin.cpp)
endif()
set_target_properties(rexgpu-plume PROPERTIES
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
)
target_link_libraries(rexgpu-plume PRIVATE rexruntime)

# The native renderer (plume) draws the game. The SDK's emulated GPU
# (--gpu_plugin=xenos) is the reference it is checked against, and only in a build
# made for that: -DDT_EMULATED_GPU=ON. Without it the emulated GPU is neither built
# nor linked. scripts/stage_release.ps1 and scripts/stage_appimage.sh refuse a build
# that has it.
option(DT_EMULATED_GPU "Build the SDK's emulated GPU in too, for --gpu_plugin=xenos (developers only, never for a release)" OFF)
if(DT_EMULATED_GPU)
    rexglue_setup_target(daytona GPU_PLUGINS xenos plume)
    # These files only: a definition for the whole target would compile the game's code again.
    set_property(SOURCE src/main.cpp src/dt_plume.cpp APPEND PROPERTY COMPILE_DEFINITIONS DT_EMULATED_GPU)
    message(STATUS "daytona: DT_EMULATED_GPU is on: not for a release")
else()
    rexglue_setup_target(daytona GPU_PLUGINS plume)
    # The SDK has it as a target all the same, with two libraries that only it uses: a build of everything passes them by.
    foreach(_t rexgpu-xenos snappy glslang SPIRV MachineIndependent GenericCodeGen OSDependent
            glslang-default-resource-limits)
        if(TARGET ${_t})
            set_target_properties(${_t} PROPERTIES EXCLUDE_FROM_ALL ON)
        endif()
    endforeach()
endif()
if(DAYTONA_STATIC_RUNTIME)
    # Kernel exports and cvars register through file-scope objects; a plain static
    # link drops every object file nothing references, so take all of them. (The
    # SDK's rexglue_configure_target does the same for the GPU plugins.)
    target_link_libraries(daytona PRIVATE "$<LINK_LIBRARY:WHOLE_ARCHIVE,rexruntime>")
endif()

# Same idea for the run-paths the linker records in the shared libraries. The
# SDK's libraries are built outside this build tree, so CMake would write their
# absolute directory into every library that links them. They are only ever
# loaded from beside the executable, so point them there instead.
if(UNIX)
    if(APPLE)
        set(_self_rpath "@loader_path")
    else()
        set(_self_rpath "$ORIGIN")
    endif()
    foreach(_lib rexruntime rexgpu-xenos rexgpu-plume)
        if(TARGET ${_lib})
            set_target_properties(${_lib} PROPERTIES
                BUILD_WITH_INSTALL_RPATH ON
                INSTALL_RPATH "${_self_rpath}"
                INSTALL_RPATH_USE_LINK_PATH OFF)
        endif()
    endforeach()
endif()

# For the scripted checks only: the switches that put a function of their own in front of the system's
# (src/dt_plume_surface.cpp). Never in a release: a virus scanner may take offence at such code, whether it runs or not.
# scripts/stage_release.ps1 and scripts/stage_appimage.sh refuse it.
option(RECOMP_TEST_HOOKS "Build the test switches that replace system functions (never for a release)" OFF)
if(RECOMP_TEST_HOOKS)
    set_source_files_properties(src/dt_plume.cpp src/dt_plume_surface.cpp PROPERTIES
        COMPILE_DEFINITIONS RECOMP_TEST_HOOKS)
    message(STATUS "daytona: RECOMP_TEST_HOOKS is on: not for a release")
endif()

# Version for the window title (see main.cpp OnPreLaunchModule). Passed unquoted
# and stringized in-source so it survives both the clang-cl and clang++ drivers.
# -DDAYTONA_TEST_VERSION=9.9.9: a build that calls itself that, the "newer release" of scripts/update_check.py.
if(DAYTONA_TEST_VERSION)
    target_compile_definitions(daytona PRIVATE DAYTONA_VERSION=${DAYTONA_TEST_VERSION})
else()
    target_compile_definitions(daytona PRIVATE DAYTONA_VERSION=${PROJECT_VERSION})
endif()

# The commit the program is built from, looked up at every build: the stage scripts refuse a program that was not built
# from the commit they stage.
set(DAYTONA_COMMIT_DIR "${CMAKE_BINARY_DIR}/daytona_commit")
add_custom_target(daytona_commit
    COMMAND "${CMAKE_COMMAND}" "-DROOT=${CMAKE_CURRENT_SOURCE_DIR}" "-DOUT=${DAYTONA_COMMIT_DIR}/daytona_commit_id.h"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/scripts/write_commit.cmake"
    BYPRODUCTS "${DAYTONA_COMMIT_DIR}/daytona_commit_id.h"
    COMMENT "Looking up the commit" VERBATIM)
add_dependencies(daytona daytona_commit)
target_include_directories(daytona PRIVATE "${DAYTONA_COMMIT_DIR}")

# The SDK's rex_app.cpp puts up a message box when a launch fails. Through ShowOrLogMessageBox (main.cpp) an unattended
# run gets it in its log instead (RECOMP_NO_BOXES).
set_source_files_properties("${REXGLUE_SHARE_DIR}/rex_app.cpp" PROPERTIES
    COMPILE_DEFINITIONS "ShowSimpleMessageBox=ShowOrLogMessageBox")

# The executable the recompiled code was made from, by its SHA-1: the program accepts only that one from the player (any
# other default.xex would run the wrong code and crash somewhere later). The hash is in the source, so a tree without
# assets/default.xex (the Linux release's) has the check too. Where the file is there, it must be that one.
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/src/dt_game_files.h" DAYTONA_XEX_SHA1 REGEX "^inline constexpr char kGameSha1")
string(REGEX REPLACE ".*\"([0-9a-f]+)\".*" "\\1" DAYTONA_XEX_SHA1 "${DAYTONA_XEX_SHA1}")
if(NOT DAYTONA_XEX_SHA1 MATCHES "^[0-9a-f]+$")
    message(FATAL_ERROR "daytona: no kGameSha1 found in src/dt_game_files.h")
endif()
message(STATUS "daytona: the program accepts default.xex ${DAYTONA_XEX_SHA1}")
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/assets/default.xex")
    # Exchanged later, the next build configures again and so compares again. This goes by the file's date: a copy that
    # keeps an older date is not noticed.
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/assets/default.xex")
    file(SHA1 "${CMAKE_CURRENT_SOURCE_DIR}/assets/default.xex" DAYTONA_ASSETS_SHA1)
    if(NOT DAYTONA_ASSETS_SHA1 STREQUAL DAYTONA_XEX_SHA1)
        message(FATAL_ERROR "daytona: assets/default.xex is another version of the game, or damaged (SHA-1 "
            "${DAYTONA_ASSETS_SHA1}). This port is made for ${DAYTONA_XEX_SHA1} only.")
    endif()
endif()

# plume. Linked but inert unless DT_PLUME is set in the environment -- see
# src/dt_plume.cpp.
target_link_libraries(daytona PRIVATE plume smolv ports_menu_rexglue ports_menu ports_menu_files)

# On Windows src/dt_image_list.cpp asks the shell for the player's folders. (What the updater needs, WinHTTP and BCrypt,
# ports_menu_files brings itself.)
target_include_directories(daytona PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
if(WIN32)
    target_link_libraries(daytona PRIVATE shell32 ole32)
endif()

# X11, for plume's Vulkan backend.
#
# plume calls XGetWindowAttributes (it reads the window size off the X11 handle
# in its Linux RenderWindow) but its CMakeLists never declares the dependency,
# so libplume.a leaves the symbol undefined and the FINAL link is where it
# surfaces -- here. Fixed here rather than in the plume fork because this is
# where the failure is, and because it costs one line instead of a submodule
# commit; worth pushing upstream to springah/plume eventually.
if(UNIX AND NOT APPLE)
    find_package(X11 REQUIRED)
    target_link_libraries(daytona PRIVATE X11::X11)
endif()

# SDL3 headers, for the Linux window lookup in dt_plume's EnsureWindow.
#
# Explicit rather than transitive: the SDK links SDL3::SDL3 PUBLIC from its audio
# subdirectory, but daytona links `rexruntime`, which absorbs rexcore as OBJECT
# libraries -- and that is exactly the shape where usage requirements can fail to
# propagate. Relying on it would mean a header that resolves by luck.
if(UNIX AND NOT APPLE AND TARGET SDL3::SDL3)
    target_link_libraries(daytona PRIVATE SDL3::SDL3)
endif()

# The renderer spike drives plume by hand from intercepted guest calls, so a
# wrong descriptor or a mismatched pipeline shows up as a crash with no message.
# -DDT_PLUME_D3D12_DEBUG=ON turns on the D3D12 validation layer, which names the
# offending call instead. Off by default: it is slow, and it is a diagnostic.
option(DT_PLUME_D3D12_DEBUG "Enable the D3D12 debug layer inside plume" OFF)
if(DT_PLUME_D3D12_DEBUG)
    # plume's debug path also expects the two break-on-severity knobs to be
    # defined; it never provides defaults. Both false: we want the validation
    # MESSAGES, not a debugger break in an unattended run.
    target_compile_definitions(plume PRIVATE
        D3D12_DEBUG_LAYER_ENABLED
        D3D12_DEBUG_LAYER_BREAK_ON_ERROR=false
        D3D12_DEBUG_LAYER_BREAK_ON_WARNING=false)
endif()
if(WIN32)
    # Loaded at their first use, not with the program: a graphics driver has crashed the PC in a program with a very long
    # path, and src/dt_exe_path.cpp has to be able to end such a start before anything of the graphics is loaded.
    target_link_libraries(daytona PRIVATE d3d12 dxgi delayimp)
    target_link_options(daytona PRIVATE "LINKER:/DELAYLOAD:d3d12.dll" "LINKER:/DELAYLOAD:dxgi.dll")
endif()

# ppc_config.h / ppc_detail.h are daytona's local PPC context detail headers,
# pulled in when PPC_INCLUDE_DETAIL is set.
target_include_directories(daytona PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/ppc
)
target_compile_definitions(daytona PRIVATE PPC_INCLUDE_DETAIL)

# Recompiler correctness flags (the SDK applies these within its own directory
# scope, which does not reach this target): keep u8"" literals as char[], strict
# IEEE FP for guest determinism, and no strict-aliasing assumptions on the
# generated code. GNU-driver spellings (daytona builds with clang++, not clang-cl).
target_compile_options(daytona PRIVATE
    -fno-strict-aliasing
    -ffp-model=strict
    -fno-char8_t
)
