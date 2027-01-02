# Building Daytona USA from source

This is for building the port yourself. To just play, take a bundle from the
[Releases](https://github.com/springah/daytona_recomp/releases) page; the
[README](README.md) says how. Per-OS packaging and release notes are in
[PORTS.md](PORTS.md).

The `main` branch is the product and the default.
The stock SDK-renderer port this grew out of is the `v1.0.x` tag line.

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
defaults to that layout). The script does not compare `default.xex` with the one
this port is made for: CMake does before a build, and the game at every start.

The game can also unpack the package itself, with no Python:
`daytona --prepare --game=<package> --data_root=<folder>` unpacks it into
`<folder>/game` (the same files the script writes) and prints `progress` lines
without opening a window; `daytona --data_root=<folder>` then plays from there.
This is RecompLauncher's setup step. Run again, it sees the game is already
unpacked and stops, even without `--game`, unless one of the game's data files is
damaged or its `default.xex` is not the game's: then it unpacks the package again. A `game` folder it replaces is always
kept, as `<folder>/game.before` (`game.before.2`, ... when that is taken).

A player needs none of this: started with no game to play, `daytona` opens a
set-up window (its pages are the `ports_menu` library's, shared with the sibling ports;
`src/launcher/` has what they are told of this game) that takes
the package, a zip / 7z / rar file holding it, or an unpacked folder, and
installs it into `assets/` beside the executable (`<folder>/game` with
`--data_root`; game files it replaces there are kept in a folder `game.before`
beside it), or plays an unpacked folder where it is and remembers it as
`[Storage] game_path` in `daytona.ini`. Files dropped into a `gamedata/` folder
beside the executable are listed on their own. It only accepts the game this
port is made for: its `default.xex` is known by the SHA-1 in
`src/dt_game_files.h`, and CMake stops when `assets/default.xex` is another
one. `--daytona_setup` opens the window even with a game in place;
`--daytona_setup_source=<path>` installs from that path with no clicks and then
plays (`--daytona_setup_no_copy` to play it in place instead);
`--update` opens it on its Updates page (Windows; the updater is in the `ports_menu`
library, `files/`).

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
[springah/rexglue-sdk](https://github.com/springah/rexglue-sdk) fork (on its
`unified/main` branch; [PORTS.md](PORTS.md) says which) so every build links a
recorded SDK SHA. To develop against a live SDK checkout instead, set
`REXSDK_DIR` to it at configure time (step 4) — when unset, the build uses the
submodule.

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

On Linux the preset is `linux-amd64`, on a Mac `mac-arm64`. On a Mac put Homebrew's LLVM
first in `PATH` before the first line, as the SDK's preset takes the plain `clang` and
refuses Apple's: `export PATH=/opt/homebrew/opt/llvm/bin:$PATH`.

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

The in-game settings menu is the [ports_menu](https://github.com/springah/ports_menu)
library, a submodule at `thirdparty/ports_menu` (now `191e825`). A clone made with
`--recurse-submodules` has it; for an older one, `git submodule update --init
--recursive` brings it. To build against a copy elsewhere, add
`-DDAYTONA_PORTS_MENU_DIR=<path>` to the first line. The library uses the Dear ImGui
the SDK builds. Its second part, `ports_menu_rexglue` (folder `rexglue/`), has what any
game on this SDK needs around the menu, the set-up window among it. Its third part,
`ports_menu_files` (folder `files/`), has the updater, the system's file dialog, the
reader for archives and SHA-1. `src/dt_menu*` has this game's settings, pages and words.

The SDK defaults to the pinned `thirdparty/rexglue-sdk` submodule and is built
from source as part of the daytona build; add `-DREXSDK_DIR=<path>` to build
against a live SDK checkout instead. On Windows the result is one file,
`daytona.exe`: the SDK runtime, the renderer and the C++ runtime are linked
into it (`DAYTONA_STATIC_RUNTIME`, on by default), so there is no DLL beside it
and no Visual C++ Redistributable to install. Linux and macOS keep the runtime
and the renderer's plugin as shared libraries next to the executable.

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

If there is no game in the `assets/` folder beside the exe, no `game_path` in
`daytona.ini` and no `--game_data_root`, the set-up window opens (see
[Game files](#game-files)).

`--data_root=<folder>` keeps everything in one folder instead, for launchers
that keep a game's files with it (RecompLauncher passes its own): `daytona.ini`,
`cache/`, `logs/` and the saves (`saves/`) go there, and the game is read from
`<folder>/game`. Without it, nothing moves.

RecompLauncher also sets two variables. The folder in `RECOMPLAUNCHER_DATA`
counts as `--data_root` when that is not given (its "Skip Easy Setup" passes no
arguments), except, on Windows, while the usual place holds the newest saves:
then everything stays where it was. When saves cannot be read, the folder used
last is used again. A game that is only in `assets`
is still played from there. With `RECOMPLAUNCHER=1` this port's own updates are
off, because the launcher updates the game. The log says at every start which
folder is in use and why (`data folder: ...`). A folder that cannot be written
to ends the start with a message and exit code 20 (`src/dt_data_folder.cpp`),
which `recomplauncher.json` has words for. On Linux `dist/AppRun` always gives
`--data_root`, and says in `DAYTONA_DATA_FROM` whose word it was. In every line
of the log the player's profile folder is written as `%USERPROFILE%` (`~` on
Linux).

**A path of 260 bytes or more in UTF-8** (`src/dt_exe_path.cpp`, Windows) ends
the start with a message and exit code 21, before `wWinMain`: a graphics driver
has taken the whole PC down there. Never try it with a real folder of that
length; `DT_TEST_EXE_PATH_BYTES=<n>` makes the check believe the path has n bytes, if
that is more than it has.

**A PC without Direct3D 12** (`src/dt_delay_load.cpp`, Windows): `d3d12.dll` and
`dxgi.dll` are loaded at their first use, and when one is not there the game
names it in a message and ends with exit code 22. `DT_TEST_NO_DLL=d3d12.dll`
pretends it.

**A damaged copy of the game** (`src/dt_game_files.cpp`): the game's data files
under `media/x360` are compared with a table of sizes and checksums before each
start, and `default.xex` with its SHA-1 in `src/dt_game_files.h`. A data file that is
missing, empty, cut short or damaged is named in a message, and so is any other
`default.xex`; the start ends with exit code 23. On Linux the set-up window opens instead
and names the file on a page of its own; the game can be added again from there, and
quitting gives the same code. `--prepare` unpacks such a copy again, and
refuses a package that is damaged inside.
`DT_ANY_GAME_FILES=1` starts it all the same. `scripts/gen_game_file_table.py
<unpacked game>` prints the table.

**A disc error of the game's own** (in the SDK, `src/system/disc_error.cpp`): the
game says that it cannot read or write a file. On Windows a message says so, on
Linux the error output; the log names the file when it is known, and the program
ends with exit code 24.

### The emulated renderer (developers only)

The SDK's emulated GPU is the reference the native renderer is checked against. It is
only in a build made for that: `cmake --preset win-amd64-release -DDT_EMULATED_GPU=ON`
(or the Linux preset), then build. Such a build still draws with the native renderer;
`--gpu_plugin=xenos` on the command line draws through the emulated GPU instead. There is
no settings screen then: F4 and F7 do nothing, and the settings are what `daytona.ini` says.

CMake remembers the option: go back with `-DDT_EMULATED_GPU=OFF` and build again. Build
with `cmake --build`: `build.ps1` may set the folder up afresh, and the option is off
then (the configure step says so when it is on). In a build without it `--gpu_plugin=xenos`
changes nothing: the native renderer draws, and the log says so. A line `gpu_plugin = xenos` in `daytona.ini`, which
versions up to v1.2.12 could leave there, is taken out, and the native renderer draws.
`scripts/stage_release.ps1` and `scripts/stage_appimage.sh` refuse a build that has it on.

### Unattended runs

During a healthy run the log prints repeated
`NtQueryInformationFile(XFileXctdCompressionInformation) unimplemented` messages
(the game streams XCTD-compressed assets; the query is a non-fatal stub).
`logs/` and `*.log` are gitignored.

For unattended test runs there are switches in the environment, all listed in
[CHANGELOG.md](CHANGELOG.md): `DT_AUTOPILOT=1` presses its way from the title
to a race and drives, and `DT_WHEEL_PROBE=1` runs the wheel and force-feedback
code with no wheel plugged in and logs what the game sends.

The in-game settings menu (`src/dt_menu*.cpp`) has one of its own:

```sh
DT_MENU_SCRIPT="40:F4 42:Down 43:Pad.A 44:Pad.L3+R3 45:Pad.Start+Back:3500 50:Click.640x360"
```

presses, at those seconds and for 150 ms or the given number of milliseconds, a
key (the names the `keybind_*` settings use), pad buttons (`Up Down Left Right
Start Back L3 R3 LB RB A B X Y`, joined with `+`), or the left mouse button at a
point of the window. Only the menu gets them, never the game, and nothing is sent
to any window; a row that would open a browser or a folder only says so in the log
of such a run. The log says what each press did and where the cursor went (`menu:` and
`menu script:` lines). `REX_PAD_SCRIPT` and `MNK_KEY_SCRIPT` press what the menu
and the game both read (add `DT_FREEZE_LOG=1` to log what reached the game),
`DT_KEY_TEST="40:F4 50:F7:2000"` taps a key the way the window delivers it (or
holds it for those milliseconds, with the keyboard's repeats), and
`DT_OVERLAY_OPEN=1` opens the menu at the start. The seconds count from about the
game's first picture. A key row that waits takes a `DT_MENU_SCRIPT` or a
`DT_KEY_TEST` key, not a `MNK_KEY_SCRIPT` one. `DT_ACH_KEY_SCRIPT="60 74"` presses
the achievements key and `DT_ACH_TOAST_TEST=60` shows the unlock notice; for the
Updates page `RECOMP_UPDATE_TEST_URL=http://127.0.0.1:<port>` stands in for GitHub
(`ports_menu_files/self_update.h` in the `ports_menu` library).

The update install (in the `ports_menu` library, `files/`, which has tests of its own
without a game) has a check with the real game, on Windows, in a scratch folder and
against a stand-in for GitHub:

```sh
python scripts/update_check.py --cur <daytona.exe> --new <a build that calls itself 9.9.9> --game <folder with default.xex>
```

The second one is a build in a folder of its own with `-DDAYTONA_TEST_VERSION=9.9.9`
(never release that). It kills the program after each file operation of the exchange,
damages files, starts a second copy, lets two install at once, closes the window, and
wants one whole version after every next start. Its switches, `DT_UPDATE_AUTO` and
`RECOMP_UPDATE_TEST_SWAP`, do nothing without a right `RECOMP_UPDATE_TEST_URL`; with a
wrong one the check answers with an error and asks nobody. The updater takes only a tag
that names a version (`v1.2.3`, no number of more than six digits), and refuses a zip
with two names that differ in case only, a name ending in `.old` or `.new`, or one
beginning with `_update_`. After an update it wants the version before in the folder
`previous version`, whole (`Config::keep_previous`). `DT_UPDATE_AT_START=1` with the
stand-in makes its runs ask at their start, which no run that nobody watches does
otherwise; `DT_UPDATE_AUTO` then answers the question with `yes`, `not now` or `skip`.
Where there is no set-up window, `--update` installs on the
window's own thread: Windows may call the program "not responding" meanwhile.

`DT_TEST_NO_IMMEDIATE=1` (Vulkan; on Windows with `DT_PLUME_BACKEND=vulkan`) pretends a
desktop without the present mode that tears, `=2` one without mailbox as well: with
V-Sync off the log and the Display page have to say what is used instead.
`DT_TEST_OTHER_SCREEN=<seconds>` with it moves the window, so to speak, to a screen
that has them all: the choice has to be made again, and the line has to go.
`DT_TEST_NO_MAILBOX=1` does the same for V-Sync on: no mailbox on the first screen, with
`=2` none on the other one. The log and the Display page have to say "May tear on this
screen", and "Waits for the screen" with `DT_TEST_NO_IMMEDIATE=1` as well.
`DT_TEST_NO_SURFACE=<n>:<word>` refuses the window's next `n` surfaces (on D3D12 the swap
chains), from the first swap chain on whose reason in the log has the word in it (`first
frame`, `set-up window`, `resize failed`; on Vulkan also `V-Sync changed` and `another
screen`): one log line for each, and then the picture is back. `DT_TEST_NO_RESIZE=<n>` lets
the first `n` resizes fail: the swap chain has to be made anew. These two put a function of
their own in front of the driver's (Vulkan), so they are only in a build made for the checks:
`cmake --preset win-amd64-release -DRECOMP_TEST_HOOKS=ON` (or the Linux preset), then build.
CMake remembers it: go back with `=OFF` and build again. An ordinary build, and a release,
does not have them and ignores the variables; the other switches here are in every build.

`DT_TEST_INI_CUT=1` lets the program's first save of `daytona.ini` break off half way,
as on a full disk: all of the text has to be in `daytona.ini.saved` then.

**Set `RECOMP_NO_BOXES=1` for every unattended run, of whatever kind.** No message box
comes up then: not for a launch that fails, an unfinished update, or `--update` where
there is no set-up window. The text goes to the log or to stderr (`message box (not
shown): ...`) and the program goes on as after OK; a question is answered with No, with
`RECOMP_NO_BOXES=yes` and a stand-in for GitHub with Yes. Such a run does not ask GitHub
for a newer version at its start either. (Nor does one with `DT_QUIT_AFTER`, `DT_NOAUDIO`,
`DT_AUTOPILOT` or a script that presses things; the log says which.) On Linux it also
keeps the set-up window's page for a damaged game away: without it such a run waits there for somebody to
press a button, with it the start ends with code 23 at once. `DT_UPDATE_BOXES=1` with it takes `--update` by the
message-box way.

`PMENU_TEST_SLOW_DRAW=<ms>` makes every picture take that much longer, as a slow
graphics card does: the menu has to appear with 100, and with 600 it closes itself
after a second or two and gives the game its input back.

For the Steering wheel pages the SDK has joysticks that are not there
(`rex/input/sdl/sdl_fake_joysticks.h`), on the same clock:

```sh
REX_FAKE_JOYSTICKS="Fake Wheel|346E:0004|wheel|3|14|0,32767,32767;Fake Pedals|1DD2:100C|other|3|2|-32768,-32768,0"
REX_FAKE_JOYSTICK_SCRIPT="20:1:a1=32767/0.4 21:1:a1=-32768/0.3 25:0:b4=1 25.3:0:b4=0"
```

is a pedal of the second device pressed and let go, then a button of the first.
They have no force feedback; the force tests run with `DT_WHEEL_PROBE=1`, which
only logs them. `DT_FREEZE_LOG=1` also logs what the game was given of the wheel.

## Repository layout

```text
CMakeLists.txt          links rex::runtime via generated/rexglue.cmake
CMakePresets.json       win / linux / mac presets (SDK from the submodule)
daytona_manifest.toml   ReXGlue codegen manifest
daytona_functions.toml  function-entry seeds + analysis tuning
src/                    host sources (main.cpp, stubs.cpp, dt_plume.cpp native renderer,
                        dt_d3d9_hooks.cpp hook layer, gpu_plume/ ring-drain GPU plugin,
                        dt_aspect.cpp ultrawide, dt_wheel.cpp steering wheel,
                        dt_menu*.cpp in-game settings menu (on the ports_menu library),
                        dt_autopilot.cpp / dt_wheel_probe.cpp test switches)
ppc/                    local PPC detail headers (PPC_INCLUDE_DETAIL)
shaders/                native-renderer shader sources
scripts/regen.sh        codegen driver
scripts/extract_game.py STFS package extractor (extract_game.bat wraps it on Windows)
scripts/gen_third_party_notices.sh  regenerates THIRD-PARTY-NOTICES.txt from the submodules
dist/                   files that ship in a bundle: RUN.release.txt; for the Steam Deck / Linux
                        AppImage, AppRun (its start script), daytona.desktop and RUN.appimage.txt;
                        run.sh starts a Linux build tree
scripts/stage_appimage.sh  makes the Steam Deck / Linux AppImage from a linux-amd64-release build
mac-build/build_app.sh  assembles Daytona.app from the mac-arm64 build
docs/                   the README's screenshot
generated/              codegen output (gitignored, regenerate via regen.sh)
thirdparty/rexglue-sdk  ReXGlue SDK submodule, pinned at a recorded commit of the fork
thirdparty/plume        plume rendering abstraction submodule
thirdparty/ports_menu   in-game settings menu and set-up window submodule, shared with sibling ports
thirdparty/smol-v       SPIR-V compression (Vulkan path)
```
