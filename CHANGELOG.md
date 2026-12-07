# Changelog

Versions are per-repo; each release is a tag with a GitHub Release, and from
v1.1.4 on the per-OS bundles are attached to it (earlier bundles went only to a
private download share). The `v1.1.x` line is the native-renderer port; `v1.0.x`
was the stock SDK-renderer port it grew out of. See [PORTS.md](PORTS.md) for the
per-platform build and packaging notes.

## Unreleased

- **Render above 720p.** `internal_resolution_scale` under `[Graphics]` in `daytona.ini` now applies to the native
  renderer: the game is drawn at 1280x720 times it (2 = 2560x1440, 3 = 3840x2160, up to 6) and scaled to the window
  as before. The default stays 1, the console's own 720p. A scale the graphics device cannot make a frame for steps
  down to one it can, and the log says so. `DT_PLUME_SCALE=<n>` overrides the ini for one run. RecompLauncher has it
  as "Render resolution". The picture is still 16:9: an ultrawide window gets bars at the sides, as before.
- Tested: `src/dt_plume.cpp` compiles (Linux, syntax only). Not tested: anything running. This was written where
  there is no game and no GPU, so it has not been seen to draw a frame at any scale, 1 included.

- **Windows: `daytona.exe --update`.** A few plain message boxes: it asks GitHub for the newest release and, when
  there is one, offers to download the Windows zip, check its SHA-256 and replace the program files next to
  `daytona.exe` (files in use are moved aside as `<name>.old` and removed at the next start; if any file cannot be
  replaced, everything goes back). `daytona.ini`, the game files and the saved games are not touched. Never
  automatic. The code is `src/update/self_update.*`, shared with the sibling ports (it names no game); on other
  platforms `--update` does nothing and quits.
- A release must carry the bundle's `.zip.sha256` beside the zip (`scripts/stage_release.ps1` already writes it; v1.1.10 and earlier were published without it), or the prompt only offers to open the release page.
- Tested: the check against GitHub ("You are up to date"). The install itself was tested in the sibling ports, not here. Not tested: a download from GitHub itself.
- **The log now says how far an F4 press or the Start+Select chord got** (issue #12). Until now nothing between a
  key press and the settings overlay wrote to the log, so a report that neither opens it could not be diagnosed.
  New lines, all at the default log level: the first key press and every F4 press SDL delivers (with the window it
  went to), the first pad button, the first Start and the first Back, each Start+Select chord, the settings bind
  firing, and the overlay opening or closing. Which keys are pressed is not logged, only F4. Not built or run:
  checked with a syntax-only compile on Linux.

## v1.1.10 — 2026-11-29

Setup without Python, and one-click setup from
[RecompLauncher](https://recomplauncher.com/game/daytona-recomp). Both are the
work of Xarishark (pull requests #9 and #10). The renderer and the game code
are unchanged from v1.1.9, and a game started the old way reads and writes
exactly where it did before.

- **The game unpacks the XBLA package itself.**
  `daytona --prepare --game=<package> --data_root=<folder>` unpacks your
  package into `<folder>/game` without opening a window, and
  `daytona --data_root=<folder>` then plays from there. No Python and no
  `extract_game.py` needed (the script still ships and still works). It checks
  first that the file is the Daytona USA Arcade package (title ID `58410B1D`)
  and says so in one line if it is another game's, an update or not a package.
  Run again it sees the game is already unpacked and exits at once; an unpack
  that was interrupted is cleaned up and redone by the next run.
- **`--data_root=<folder>` keeps everything in one folder:** `daytona.ini`,
  `saves/`, `logs/`, `cache/` and the unpacked `game/`. Nothing is written
  beside the program. `--game_data_root`, `--user_data_root` and `--log_file`
  still win when given.
- **Every bundle carries `recomplauncher.json`** at its top level. That is what
  lets RecompLauncher set the game up: you pick your package, it runs the
  unpack step, and Play starts the game.
- `RUN.txt` now gives the Steam Deck bundle's real requirement, glibc 2.43 or
  newer (SteamOS 3.9.7); it still said 2.38.

## v1.1.9 — 2026-11-27

Bundles for all three platforms. It carries everything in v1.1.8, which was
published for Windows only, plus two fixes found while building v1.1.8 for
macOS and the Steam Deck.

- **No more crash a few seconds into boot.** A new game thread and the thread
  that created it could both set its name at the same moment, and one freed a
  string the other had already freed. On macOS the v1.1.8 build died that way
  in 4 of 33 starts (the published v1.1.7 build: 0 of 25); with the fix, 60 of
  60 start. The same code runs on Windows and Linux, where it has not been
  seen to crash. SDK fork commit d60ae68.
- **Linux no longer leaves guest memory behind.** Every run left a file under
  `/dev/shm` that stayed until a reboot; after about twenty runs a Steam Deck's
  shared memory was full and the next start died. The game now removes the
  name as soon as it has created the memory. v1.1.7 and earlier have this. If
  you ran those a lot without rebooting, `rm /dev/shm/xenia_memory_*` (with the
  game closed) frees the space. The same change is in the macOS build. SDK
  fork commit 86d04f7.
- The Steam Deck bundle is now built on Ubuntu 26.04 and needs glibc 2.43 or
  newer, which current SteamOS has. On an older SteamOS it will not start; use
  v1.1.7 there.

## v1.1.8 — 2026-11-27

- **"Save to config" no longer wipes daytona.ini** (issue #4). The settings
  overlay's save replaced the whole file with a flat list of the changed
  settings, so every section and comment was lost. It now writes each setting
  back into its own section and keeps the rest of the file. A file that an
  earlier save flattened is repaired by the next save.
- **Settings the native renderer ignores now say so** (issue #4). `vsync`,
  `internal_resolution_scale` and `anisotropic_filtering` belong to the emulated
  renderer (`--gpu_plugin=xenos`). The default native renderer draws a 1280x720
  frame and scales it to the window, so those three do nothing there; the log
  and the comments in daytona.ini now say that. On the emulated renderer they
  were read and then dropped; they now apply.
- **A way to quit without Alt+F4** (issue #5). The settings overlay (F4, or
  Start+Select on a pad) has a "Quit game" button with a confirm step, and
  holding Start+Select for 3 seconds quits from a pad. Both take the same path
  as closing the window.
- How it was checked: by scripted runs on Windows only. The save was run at
  boot against the real settings (`DT_SAVE_INI=1`) and read back on the next
  start; the quit path was run on a timer (`DT_QUIT_AFTER=<seconds>`). Nobody
  has clicked the two buttons or held the pad chord yet. SDK fork commit
  0a99596.
- Windows bundle only. The Steam Deck and macOS bundles of this code are in
  v1.1.9.

## v1.1.7 — 2026-11-20

- **A failed launch no longer hangs on the way out.** v1.1.6 stopped the crash
  after the "Entrypoint XEX not found" box, but about one time in ten the
  process then stayed behind as a window that had stopped responding: the SDK's
  shutdown force-ended its audio thread, and when that thread happened to hold
  a lock the shutdown waited on it forever. A failed launch now ends the
  process directly, as closing the window already does. Checked on Windows
  with 38 failed launches in a row (v1.1.6: 2 hangs in 10). SDK fork commit
  c45b097.
- **The binaries no longer record where they were built.** The executable and
  the runtime carried the full source paths of the build machine (the compiler
  writes them for log and assertion messages), and the Linux and macOS
  libraries also carried that machine's library directory as a run-path. Source
  paths now read `./src/...` and the libraries look beside themselves. Nothing
  changes in how the game runs.

## v1.1.6 — 2026-11-20

- **No more crash after a failed launch.** Starting the game without its files
  shows the "Entrypoint XEX not found" box; pressing OK then crashed with heap
  corruption (0xC0000374), because the SDK destroyed the window before the
  input drivers that still pointed at it. It now exits cleanly. v1.1.5 and
  earlier have the crash. SDK fork commit ee8448e.
- **Building from source works for everyone again.** The SDK submodule pointed
  at the upstream repository, which does not contain the pinned commit, so a
  fresh `git clone --recurse-submodules` failed. It now points at the public
  [springah/rexglue-sdk](https://github.com/springah/rexglue-sdk) fork. Tags up
  to v1.1.5 keep the old pointer and cannot fetch the SDK; build v1.1.6 or later.

## v1.1.5 — 2026-10-29

- **`build.ps1` / `build.bat` — one command from a fresh Windows clone to a
  built `daytona.exe`.** The script does the README's Build section in order:
  checks out the SDK and plume submodules if they are missing and repairs
  libmspack's symlinks if they came out as text stubs, installs any missing
  tool through winget (Git, Python 3, CMake, Ninja, LLVM 20+, VS 2022 Build
  Tools with the C++ workload), enters the x64 developer environment the
  clang++ build needs for the MSVC headers and `rc.exe`, builds the ReXGlue
  CLI from the vendored SDK, extracts your content package with
  `scripts/extract_game.py` (`-GameSource <package>`, or the only file in
  `game/`; skipped when `assets/default.xex` and `extracted/` already exist),
  runs `scripts/regen.sh`, then configures and builds the `win-amd64-<Config>`
  preset. The two long compiles log to `out/build/*.log` instead of the
  terminal and are summarised; `-Run` launches the result against
  `extracted/`. `build.bat` is the double-clickable wrapper. Ported from the
  sibling futari port's script; the renderer and runtime are unchanged from
  v1.1.4.

## v1.1.4 — beta 1.4 — built 2026-08-14, published 2026-10-29

The first release with prebuilt bundles attached, for Windows, Steam Deck /
Linux and macOS. The binaries are the beta 1.4 builds of 2026-08-14; what was
added for publication is the packaging and the paperwork around them.

- **Texture heap recycles.** Beta 1.2's fix for the attract-loop freeze only
  enlarged the texture heap (1024 → 4096 slots behind a guard that degraded
  instead of wedging). The heap now has LRU eviction and a free list behind
  that guard, so a session of any length can no longer degrade for good.
- **The remaining Live blades get the handshake.** QuickChat, PlayerReview and
  GameInvite now receive the open/close notification pair instead of the SDK's
  silent-success stub, closing the last menu entries that could hang the menu
  the way Achievements once did.
- **macOS: the Metal layer's drawable size stays in pixels across fullscreen.**
- **Bundles are published on GitHub Releases.** Until now the per-OS bundles
  went only to a private download share and included the game data for a small
  circle of testers. The public bundles carry **no game data**: you add your
  own XBLA content package after unpacking (`RUN.txt` inside each bundle walks
  through it). They do contain the game's own program code, recompiled, so they
  are for people who own the game. See the README's Legal section.
- **`extract_game.bat`** — drag your content package onto it and it unpacks
  into `assets/` beside `daytona.exe`. `extract_game.py` learned the flattened
  bundle layout: beside the executable it defaults to `assets/` for everything
  and finds a `LIVE` package in its own folder.
- **`THIRD-PARTY-NOTICES.txt`** travels with every bundle, generated from the
  licence texts vendored in the SDK and renderer submodules by
  `scripts/gen_third_party_notices.sh`. The runtime statically links FFmpeg and
  libmspack (LGPL-2.1), whose written offer of source is in the file's header.
- **Docs and repo hygiene for a public release.** `CHANGELOG.md`, `NOTICE.md`
  and `CONTRIBUTING.md` added; `PORTS.md` rewritten with the GitHub Releases
  policy and the packaging rules; README gains "Just want to play?", Legal and
  Licence sections and stops describing `main` as the stock port (it tracks
  this branch). The Deck launcher `run.sh` is tracked under `dist/` so a bundle
  can be staged from a clean clone. CI's identity guard now runs on maintainer
  pushes only, so outside pull requests are not failed for their author.

## v1.1.3 — beta 1.3 — 2026-08-11

- **The settings overlay exists under the native renderer.** The SDK never
  stood it up when a GPU plugin declines presentation (no drawer, no F4 bind);
  the app owns the overlay stack now and the native renderer composites it.
  **Start+Select** on a pad opens it too, and `overlay_scale` scales the
  settings panes, not just the frame.
- The overlay font upload no longer records inside the present.

## v1.1.2 — beta 1.2 — 2026-08-11

- **The attract-loop freeze.** Texture heap exhaustion at 1024 slots; the cap is
  now 4096, behind a guard that degrades instead of wedging.
- **First macOS picture.** GPU plugins staged under the `.so` names the loader
  wants, volk finds the bundled MoltenVK, the window code grew its Cocoa branch.

## v1.1.1 — beta 1.1 — 2026-08-09

- Boot no longer serializes behind the swap guard (publish-before-park); the
  swapchain retries from the guest Swap hook, which fixed the Deck's headless
  boot. **The Deck renders** — five Vulkan gaps closed between a black window
  and the title screen.
- `--gpu_plugin=xenos` alone no longer crashes (choosing the xenos plugin
  implies the xenos renderer).
- First-launch note in the READMEs: the first start after a reboot is slow.

## v1.1.0 — beta 1 — 2026-08-07

The native renderer becomes the product: the game's D3D9 calls are intercepted
app-side and drawn through plume (D3D12 / Vulkan) instead of Xenos GPU
emulation, with the `gpu_plume` plugin keeping the guest's GPU bookkeeping
(vblank, interrupts, PM4 ring drain) alive. Friends-and-family Windows build;
the achievements stub that caused the menu freeze found and fixed, display
settings no longer change game speed, one window that the picture fills.

## v1.0.2 — 2026-06-24

Re-ship against the hardened rexglue-sdk v0.8.3.

## v1.0.0 — 2026-06-17

First playable stock port: boot fixed, mouse-and-keyboard controls, 720p
windowed.

## v0.1.1 / v0.1.0 — 2026-06-16

First versioned builds on the shared rexglue-sdk: bare-exe launch with an
`assets/` default and the application icon.
