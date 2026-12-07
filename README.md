# Daytona USA ReXGlue Recompilation

<a href="https://recomplauncher.com/game/daytona-recomp"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

![Daytona USA in a 21:9 window: the race shows more of the track to the sides, and the HUD stays in the middle](docs/ultrawide-21x9.jpg)

*v1.1.11 on Windows in a 21:9 window (2580x1080, drawn at twice the console's
resolution): a wider picture, not a stretched one.*

> ⚠️ **Disclaimer — built with heavy use of AI.** The recompilation, port code,
> tooling, and documentation in this repo were developed largely with the assistance
> of AI coding tools (large language models). It's a hobby project: verify things
> yourself before relying on them, and expect rough edges. No warranty.

> 📣 **Looking for a new maintainer.** This port is a hobby, and I would like
> to hand it on to someone who wants to carry it: Windows, Steam Deck / Linux
> and macOS, or any one of them. The port is in working order (v1.1.10 on all
> three), and the build and release steps are written down in
> [PORTS.md](PORTS.md). If you would like to take it over, as a maintainer here
> or in a fork of your own, please reply on
> [#11](https://github.com/springah/daytona_recomp/issues/11). Pull requests
> stay welcome in the meantime.

A static recompilation of **Daytona USA** (Xbox 360 / XBLA, 2011) for native PC
execution, built on the [ReXGlue SDK](https://github.com/rexglue/rexglue-sdk)
(a Xenia-derived runtime + PPC→C++ recompiler).

The game's D3D9 calls are intercepted app-side and drawn through a **native
renderer** ([plume](https://github.com/springah/plume) RHI -- D3D12 on Windows,
Vulkan on Linux/Steam Deck, Vulkan-over-MoltenVK on macOS) instead of Xenos GPU
emulation. The whole game renders this way -- boot, menus, attract, races --
referee-verified against the emulated renderer screen by screen. The emulated
renderer is still built (`--gpu_plugin=xenos`) and serves as the reference. The
`native-renderer` branch is the product and the default; `main` tracks it. The
stock SDK-renderer port this grew out of is the `v1.0.x` tag line.

No copyrighted game files are included. This tree excludes the extracted game
directory, `default.xex`, media archives, audio, images, and build outputs — you
supply your own legally obtained Daytona USA XBLA package. See
[Legal](#legal) below for what the release bundles do and do not contain.

This is one of a family of Xbox 360 recomps built on the ReXGlue SDK; daytona
pins its SDK fork at a recorded commit as a submodule. Version history is in [CHANGELOG.md](CHANGELOG.md);
per-OS build and packaging notes are in [PORTS.md](PORTS.md).

## What the port adds

| | Windows | Steam Deck / Linux | macOS |
|---|---|---|---|
| Native renderer, no GPU emulation | D3D12 | Vulkan | Vulkan over MoltenVK |
| Any window size, fullscreen (F11) | ✅ | ✅ | ✅ |
| Settings overlay in the game (F4, or Start+Select on a pad) | ✅ | ✅ | ✅ |
| Render above 720p, up to 4K | ✅ v1.1.11 | not built yet | not built yet |
| Ultrawide (21:9, 32:9, or the shape of the window) | ✅ v1.1.11 | not built yet | not built yet |
| `vsync` without tearing | ✅ v1.1.11 | — | — |
| Steering wheel and force feedback | 🧪 v1.1.11, not yet tried on a real wheel ([#8](https://github.com/springah/daytona_recomp/issues/8)) | not built yet | not built yet |
| One executable, no DLLs; `daytona.exe --update` | ✅ v1.1.11 | — | — |

v1.1.10 is the current release on all three systems. **v1.1.11 is a Windows
pre-release**: a test build for the rows that name it. [Settings](#settings)
says where each one is switched, and the [Roadmap](#roadmap) what has and has
not been tested.

## Just want to play?

Each [GitHub Release](https://github.com/springah/daytona_recomp/releases)
carries a prebuilt bundle per platform: a Windows zip, a Steam Deck / Linux
tarball and a macOS app (the v1.1.11 pre-release: the Windows zip only). They contain the port and the game's own program code
recompiled, so they are **for people who own the game only**, and they contain
no game *data*: you add your own XBLA content package after unpacking. The
`RUN.txt` inside each bundle walks through it (on Windows: drag your package
onto `extract_game.bat`, then double-click `daytona.exe`; the Deck / Linux
tarball needs glibc 2.43 or newer). Everything below is
for building from source.

## Prerequisites

| Tool | Version | Notes |
|------|---------|-------|
| CMake | 3.25+ | |
| Ninja | any | `winget install Ninja-build.Ninja` |
| LLVM / clang | 20+ (validated on 22) | Standalone [LLVM](https://github.com/llvm/llvm-project/releases); daytona builds with the **clang++** (GNU) driver targeting the MSVC ABI |
| Git + Bash | any | `scripts/regen.sh` is a bash script |

**Windows:** the clang++ build targets `x86_64-pc-windows-msvc`, so it needs the
MSVC headers/libs + Windows SDK on `INCLUDE`/`LIB` (a "x64 Native Tools" command
prompt sets these, or set them manually).

**Linux:** Clang 20+, GTK3 dev headers (`libgtk-3-dev` / `gtk3`), and X11/XCB
interop (`libx11-xcb-dev` / `libx11` / `libX11-devel`). The SDK renders via XCB;
on Wayland, XWayland must be running.

## Game files

Provide your own Daytona USA XBLA STFS package in `game/`, then extract it from
the repository root:

```sh
python3 scripts/extract_game.py
```

This unpacks the package into `extracted/` (the runtime game data, passed via
`--game_data_root`) and copies the shell executable to `assets/default.xex` (the
codegen input). `game/`, `extracted/`, and `assets/` are gitignored. On Windows,
dragging the package onto `extract_game.bat` does the same, except that it
unpacks everything into `assets/` beside the executable, which is the layout a
release bundle runs from (the same script, flattened next to `daytona.exe`,
defaults to that layout).

The game can also unpack the package itself, with no Python:
`daytona --prepare --game=<package> --data_root=<folder>` unpacks it into
`<folder>/game` (the same files the script writes) and prints `progress` lines
without opening a window; `daytona --data_root=<folder>` then plays from there.
This is RecompLauncher's setup step. Run again, it sees the game is already
unpacked and stops, even without `--game`.

The package this tree was prepared against: title/media `XA-2845`, media ID
`3CA562D4`, 240058368 bytes, sha256
`db2381451a15a4e537154712213a0309e9ddc33d20bdc03421d80c9939893cef`.

## Build

### The short road (Windows): `build.ps1`

```powershell
git clone -c core.symlinks=true --recurse-submodules https://github.com/springah/daytona_recomp
cd daytona_recomp
.\build.ps1 -GameSource "D:\path\to\your\content\package" -Run
```

`build.ps1` (or a double-click on `build.bat`) does steps 1–4 below in one go:
it fetches missing submodules and repairs libmspack's symlinks, installs any
missing tool through winget (Git, Python 3, CMake, Ninja, LLVM, VS 2022 Build
Tools with the C++ workload), enters the x64 developer environment, builds the
ReXGlue CLI, extracts your package into `extracted/` + `assets/default.xex`
(skipped when both already exist, so a bare `.\build.ps1` is a rebuild), runs
`scripts/regen.sh`, and builds the `win-amd64-release` preset. `-Config Debug`
or `RelWithDebInfo` picks another preset; `-NoInstall` reports missing tools
instead of installing them. The compiler output goes to `out/build/*.log`
rather than the terminal. The manual steps follow for Linux, macOS, and anyone
who wants to see what the script does.

### 1. Clone (SDK included)

```sh
git clone -c core.symlinks=true --recurse-submodules <repo-url> daytona_recomp
```

The [ReXGlue SDK](https://github.com/rexglue/rexglue-sdk) is a submodule at
`thirdparty/rexglue-sdk`, **pinned at a recorded commit** of the
[springah/rexglue-sdk](https://github.com/springah/rexglue-sdk) fork (currently
v0.9.3.1 plus 25 changes, on its `unified/main` branch; [PORTS.md](PORTS.md)
says which) so every build links a recorded SDK SHA. To develop against a live SDK checkout
instead, set `REXSDK_DIR` to it at configure time (step 4) — when unset, the
build uses the submodule.

> **Windows:** clone with `-c core.symlinks=true` (as above) or the SDK's
> `libmspack` submodule checks out its symlinks as plain text files and the build
> fails in `lzxd.c`. Fixing it after the fact: `git -C thirdparty/rexglue-sdk/thirdparty/libmspack
> config core.symlinks true`, delete the offending files, `git checkout -- .`.

### 2. Build the ReXGlue CLI (for codegen)

```sh
cmake --preset win-amd64 -S thirdparty/rexglue-sdk -B thirdparty/rexglue-sdk/out/build/win-amd64
cmake --build thirdparty/rexglue-sdk/out/build/win-amd64 --config Release --target rexglue
# -> thirdparty/rexglue-sdk/out/win-amd64/Release/rexglue.exe (regen.sh finds it
#    automatically, falling back to a ../rexglue-sdk sibling build)
```

### 3. Regenerate the recompiled code

```sh
scripts/regen.sh
```

This runs `rexglue codegen daytona_manifest.toml`, emitting `generated/`
(`rexglue.cmake` + `generated/default/` with the recompiled C++). daytona is a
single-module title, so this is one codegen pass. Function-entry seeds the
analyzer can't discover on its own live in `daytona_functions.toml`. `generated/`
is gitignored.

### 4. Configure & build

```sh
cmake --preset win-amd64-release      # or linux-amd64-release
cmake --build out/build/win-amd64-release --target daytona
```

The SDK defaults to the pinned `thirdparty/rexglue-sdk` submodule and is built
from source as part of the daytona build; add `-DREXSDK_DIR=<path>` to build
against a live SDK checkout instead. On Windows the result is one file,
`daytona.exe`: the SDK runtime, both renderers and the C++ runtime are linked
into it (`DAYTONA_STATIC_RUNTIME`, on by default), so there is no DLL beside it
and no Visual C++ Redistributable to install. Linux and macOS keep the runtime
and the two renderer plugins as shared libraries next to the executable.

## Run

A packaged build launches on a plain double-click: `daytona.exe` defaults its
game data root to an `assets/` folder next to the executable, matching the
sibling recomps. No launcher `.bat` or command-line flag is needed. To assemble
one, put `daytona.exe` (+ optional `daytona.ini`) next to a copy of the
extracted game data renamed to `assets/`.

To run the raw build-output exe (which has no `assets/` beside it), point it at
the extracted game directory with `--game_data_root`, which always overrides the
default:

```bat
out\build\win-amd64-release\daytona.exe --game_data_root=extracted
```

```sh
# Linux
LD_LIBRARY_PATH="$PWD/thirdparty/rexglue-sdk/out/linux-amd64/Release" \
  out/build/linux-amd64-release/daytona --game_data_root="$PWD/extracted"
```

If neither an `assets/` folder beside the exe nor `--game_data_root` is present,
startup exits with `[ERROR] --game_data_root was not provided.`

`--data_root=<folder>` keeps everything in one folder instead, for launchers
that keep a game's files with it (RecompLauncher passes its own): `daytona.ini`,
`cache/`, `logs/` and the saves (`saves/`) go there, and the game is read from
`<folder>/game`. Without it, nothing moves.

## Settings

Settings live in `daytona.ini` beside the executable (written with its defaults
on the first run; each key has a comment there). The same settings are in the
overlay in the game: **F4**, or Start+Select on a pad. "Save to config" writes
them back to the file; a footer line says when a change needs a restart.

| Section | What is in it |
|---------|---------------|
| `[Display]` | `resolution` (the window), `fullscreen` (also F11), `monitor`, `vsync` (a picture without tearing; it does not slow the game) |
| `[Graphics]` | `internal_resolution_scale` (1 = 720p as on the console, 2 = 1440p, 3 = 4K, up to 6) and `aspect_ratio` (`16:9`, `21:9`, `32:9`, any `width:height`, or `auto` for the shape of the window or monitor: a wider picture, not a stretched one). Both are read when the game starts |
| `[Wheel]` | A steering wheel becomes player 1's by itself: `enabled`, `rotation` (the wheel's turn in degrees as set in its own software), `force_feedback`, `force_feedback_strength`, `force_feedback_reverse`, and, for a wheel whose axes or buttons are not in the usual order, `steering_axis`, `accelerator_axis`, `brake_axis`, `buttons`, `device`, `log`. **Not yet tried on a real wheel**; see the roadmap row below |

A file from an older version keeps working: a key it lacks takes its default,
and the overlay's save adds it.

For unattended test runs there are switches in the environment, all listed in
[CHANGELOG.md](CHANGELOG.md): `DT_AUTOPILOT=1` presses its way from the title
to a race and drives, and `DT_WHEEL_PROBE=1` runs the wheel and force-feedback
code with no wheel plugged in and logs what the game sends.

During a healthy run the log prints repeated
`NtQueryInformationFile(XFileXctdCompressionInformation) unimplemented` messages
(the game streams XCTD-compressed assets; the query is a non-fatal stub).
`logs/` and `*.log` are gitignored.

## Repository layout

```text
CMakeLists.txt          links rex::runtime via generated/rexglue.cmake
CMakePresets.json       win / linux / mac presets (SDK from the submodule)
daytona_manifest.toml   ReXGlue codegen manifest
daytona_functions.toml  function-entry seeds + analysis tuning
src/                    host sources (main.cpp, stubs.cpp, dt_plume.cpp native renderer,
                        dt_d3d9_hooks.cpp hook layer, gpu_plume/ ring-drain GPU plugin,
                        dt_aspect.cpp ultrawide, dt_wheel.cpp steering wheel,
                        dt_autopilot.cpp / dt_wheel_probe.cpp test switches)
ppc/                    local PPC detail headers (PPC_INCLUDE_DETAIL)
shaders/                native-renderer shader sources
scripts/regen.sh        codegen driver
scripts/extract_game.py STFS package extractor (extract_game.bat wraps it on Windows)
scripts/gen_third_party_notices.sh  regenerates THIRD-PARTY-NOTICES.txt from the submodules
dist/                   files that ship in a bundle: RUN.release.txt, run.sh (Deck launcher)
mac-build/build_app.sh  assembles Daytona.app from the mac-arm64 build
generated/              codegen output (gitignored, regenerate via regen.sh)
thirdparty/rexglue-sdk  ReXGlue SDK submodule, pinned at a recorded commit of the fork
thirdparty/plume        plume rendering abstraction submodule
thirdparty/smol-v       SPIR-V compression (Vulkan path)
```

## Roadmap

| Feature | Status |
|---------|--------|
| Native rendering (D3D12/Vulkan through plume, replacing GPU emulation) | **Done** -- the default on this branch |
| Arbitrary window size / resolution scaling | **Done** (aspect-fit blit; `resolution` in daytona.ini; F11 fullscreen) |
| Render above 720p (1440p, 4K) | **Done** on Windows (`internal_resolution_scale` = 2 or 3 in `daytona.ini`); not yet run on Linux / Steam Deck or macOS |
| Ultrawide (a wider picture, not a stretched one) | **Working** on Windows, native renderer (`aspect_ratio` under `[Graphics]`; the default is still `16:9`). The race shows more to the sides; the HUD and the menus' text stay in a 16:9 block in the middle, and the menus' bars and panels run to the screen's edges. Not yet run on Linux / Steam Deck or macOS, or with `--gpu_plugin=xenos`; not yet played by hand; Records, Save Data, Achievements, name entry, replays and split screen have not been looked at |
| Steering wheel and force feedback | **Built, not yet tried on a wheel** (`[Wheel]` in `daytona.ini`). A wheel SDL recognises becomes player 1's and is reported to the game as an Xbox 360 wheel, so the game's own wheel code reads it and sends its own force feedback. Checked only from logs of unattended runs with no device: a pad or keyboard plays as before, and the game's wheel calls arrive and are translated. Axis and button defaults, force direction and strength are unverified; reports from wheel owners are wanted ([#8](https://github.com/springah/daytona_recomp/issues/8)). Not built on Linux / Steam Deck or macOS |
| In-game settings overlay (rebinding, resolution, save-to-config, quit) | **Done** (F4, or Start+Select on a pad; hold Start+Select 3 s to quit) |
| Windows build | **Done** (beta) |
| Linux / Steam Deck build (native Vulkan, no Proton) | **Done** (beta) |
| macOS build (arm64, Vulkan via MoltenVK) | **Done** (beta; see `mac-build/build_app.sh`) |
| Keyboard control mapping | Basic (WASD + Return/Space/Shift) |
| Android port | Maybe |

## Credits

- [ReXGlue SDK](https://github.com/rexglue/rexglue-sdk) — Xbox 360 runtime + recompiler (Xenia-derived)
- [Xenia](https://github.com/xenia-project) — the emulator ReXGlue's runtime is rooted in
- [plume](https://github.com/renderbag/plume) — the render interface the native renderer is written against
- Original Daytona USA recompilation work by Subarasheese

## Legal

Daytona USA, and all of its code, data, audio, and artwork, are the property of
SEGA. This project is not affiliated with, endorsed by, or connected to SEGA in
any way.

Nothing here is a substitute for owning the game:

- **No game data is distributed.** No content package, no game executable, no
  textures, no audio, no artwork off the console — not here and not in the
  release bundles. The port is inert without a package you provide. The only
  game-derived files in this repository are the application icon, for
  identification, and one screenshot of the port running, to show what it
  does; see [NOTICE.md](NOTICE.md).
- **The recompiled C++ is produced on your machine, from your own package.** It
  is a translation of SEGA's executable code, so it belongs to you no more than
  the game does. Don't redistribute it. The release bundles necessarily contain
  it, compiled, and are inert without a package you provide. They are published
  on the same footing as other recompilation projects: for people who already
  own the game. If you don't own it, don't download them.
- **Do not ask for game files.** Requests for packages, links, or "where do I
  get default.xex" will be closed. The only supported route is the game's
  content package copied off your own console.

## Licence

The contents of this repository — the host app and native renderer, the
tooling, the codegen inputs, the build files, and the docs — are under the
[BSD 3-Clause licence](LICENSE), matching the SDK's own licence and the Xenia
lineage behind it. That licence covers **this repository only**; it grants no
rights whatsoever to the game, or to the recompiled code generated from it.
[NOTICE.md](NOTICE.md) spells out exactly what is and is not covered, and
[THIRD-PARTY-NOTICES.txt](THIRD-PARTY-NOTICES.txt) carries the licences of
everything a binary bundle links.

Contributions welcome — see [CONTRIBUTING.md](CONTRIBUTING.md).
