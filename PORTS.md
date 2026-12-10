# Daytona USA — Ports

Per-OS build and release notes. Build prerequisites and the Windows walkthrough
live in [BUILDING.md](BUILDING.md); version history is in [CHANGELOG.md](CHANGELOG.md).

## Platforms

| OS | Build | Status |
|----|-------|--------|
| Windows (x64) | `build.ps1` (one shot: tools, SDK CLI, extract, regen, build), or by hand the `win-amd64-release` preset (clang++ GNU driver, MSVC ABI) → `out/build/win-amd64-release` | v1.2.4 (SDK v0.9.3.1 + 34 changes, D3D12, one `daytona.exe`) |
| Steam Deck / Linux (x64) | `linux-amd64-release` preset (any x64 Linux, WSL included) | v1.2.4 (Vulkan; one AppImage; built on Ubuntu 26.04 under WSL, so it needs glibc 2.43 or newer; run on a Steam Deck in desktop mode) |
| macOS (arm64) | `mac-arm64-release` preset on an Apple Silicon Mac, bundled by `mac-build/build_app.sh` | v1.2.4 (Vulkan over MoltenVK) |

The `win-amd64-*` presets name `clang`/`clang++` with `-march=x86-64-v3` and
target `x86_64-pc-windows-msvc`, so configure from a VS developer shell (MSVC
headers and libs on `INCLUDE`/`LIB`, `rc.exe` on PATH); `build.ps1` enters one
itself and puts the standalone LLVM first on PATH. The `win-amd64-vulkan`
preset builds the Vulkan backend on Windows for debugging; it is not shipped.
The `*-arm64` presets are untested.

## SDK and renderer pins

All builds link the `thirdparty/rexglue-sdk` submodule, **pinned at a recorded
commit** of the [springah/rexglue-sdk](https://github.com/springah/rexglue-sdk)
fork of [rexglue/rexglue-sdk](https://github.com/rexglue/rexglue-sdk): its
v0.9.3.1 tag plus 32 changes (branch `unified/main`, the fork's one line for
all its ports; `git log v0.9.3.1..HEAD` in the submodule lists them). It
carries the fixes the earlier pin (`daytona/exit-fix`, v0.9.2) had: a clean
exit after a failed launch and when the title quits itself, the app's own
"Save to config", a new guest thread named under its lock (a boot crash on
macOS), and the guest memory's shared-memory name removed as soon as it is
created. On top of that, the ones this port uses: `1bbef9ae`, the static
runtime behind the one-file `daytona.exe`; `fb171e1e`, a host can replace a
kernel export in that build; `3b7137ad`, the app shapes the settings overlay
(font, hidden and advanced rows, labels, its own rows); `f214bd76`, a
steering wheel through SDL with force feedback (`XInputdFF*`);
`0afa931a`, the overlay's "need a restart" count; `5846d5e9`, a window as
big as the screen shrinks to fit when it leaves fullscreen; `e3853501`, the
app can add to the overlay's "Reset all to defaults"; `036d954a`, the log
says how far a function key got; `fadc8b78`, text input is on only while an
overlay text box is active (no Steam keyboard over the game on a Deck);
`e0560d67`, a quit request from the system closes the app; `3ded40dd`, an app
can set a setting's default; and `8147e210`, keyboard binds with several
keys, a stick ramp and scripted keys for tests.
Binaries stamp the SDK version they
were built from. `cmake --preset win-amd64-release` resolves it with no
flags or env vars; `-DREXSDK_DIR=<path>` overrides it with a live checkout.

The native renderer is written against `thirdparty/plume`, pinned at a commit on
the `daytona/d3d12-fixes` branch of [springah/plume](https://github.com/springah/plume)
(a fork of [renderbag/plume](https://github.com/renderbag/plume) carrying the
D3D12 and MoltenVK fixes this port depends on). `thirdparty/smol-v` is the
SPIR-V compressor used on the Vulkan path.

To bump a pin: fetch in the submodule, check out the tag or commit, build and
run on every platform that ships, commit the gitlink, and regenerate the notices
(below). A pin must stay reachable from a branch or tag on its remote, or
`--recurse-submodules` clones break.

Check what a build directory is pinned to before shipping from it —
`grep REXSDK_DIR out/build/<dir>/CMakeCache.txt`. A directory configured with an
explicit `-DREXSDK_DIR` keeps pointing at that checkout, not the submodule,
until it is reconfigured.

**macOS needs Homebrew LLVM.** The SDK's compiler gate rejects AppleClang, so
the `mac-*` presets point at `/opt/homebrew/opt/llvm/bin/clang++`. MoltenVK is
`dlopen`ed at runtime rather than vendored — `brew install molten-vk` to build
and run from a build directory; `mac-build/build_app.sh` bundles a copy into the
`.app` (with an ICD manifest under `Contents/Resources/vulkan/icd.d/`) so the
shipped bundle needs no Homebrew. `build_app.sh` reads the pinned SDK's
`out/mac-arm64` tree, never `REXSDK_DIR`.

## Build & stage

- **Windows:** `build.ps1` (or the `win-amd64-release` preset by hand) builds
  `out\build\win-amd64-release\`. Then `.\scripts\stage_release.ps1 <version>`
  stages the public zip from that tree into the git-ignored `out\release\`:
  `Daytona-USA-PC-v<version>.zip` and `.zip.sha256`, one root folder, text files
  CRLF. The script is the allow-list of rule 2 below (`daytona.exe`, the only
  binary: the SDK runtime and both renderers are linked into it; `daytona.ini`,
  `RUN.txt` from `dist/RUN.release.txt`, the extractor,
  `THIRD-PARTY-NOTICES.txt`, `recomplauncher.json`, `assets\PUT_GAME_FILES_HERE.txt`;
  no DLL) and runs rules 1, 3, 6 and 7 for it:
  it refuses unless `<version>` equals `project(daytona VERSION ...)`, the build
  tree's cache and the `Daytona USA v` stamp in `daytona.exe`; the tree is a
  Release build of this checkout against the pinned SDK; `daytona.exe` is not
  running; the notices are current; the staged tree is exactly the list; no user
  folder or build folder is recorded in a binary; and every DLL import is staged
  or part of Windows. It then boots the unzipped copy against `extracted\` for
  40 s (`-SkipBoot` to skip). Rule 4 (diff the file list against the previous
  release) stays a manual step. Nothing is uploaded.
- **Steam Deck / Linux:** build the `linux-amd64-release` preset in a git clone
  (WSL counts; a copy without `.git` cannot stamp the SDK version into the
  binaries). Then `APPIMAGETOOL=<path to appimagetool> scripts/stage_appimage.sh
  <version>` makes `out/release/Daytona-USA-Deck-v<version>-Linux-x64.AppImage`
  and its `.sha256`: one file holding `daytona`, the SDK runtime, both GPU
  plugins and `libTracyClient.so` under `usr/bin/`, `dist/AppRun` as the start
  script, the icon and desktop entry, `recomplauncher.json` at the top, and
  `RUN.txt` (from `dist/RUN.appimage.txt`) and the notices under
  `usr/share/doc/daytona/`. The script refuses on a version or SDK-stamp
  mismatch, a runtime with no SDK version, game data, a build-machine path or
  an unresolved library. Rule 5 below.
- **macOS:** as rule 8 below.

## Releases

One SemVer tag per release; per-OS bundles are named
`Daytona-USA-PC-vX.Y.Z.zip`, `Daytona-USA-Deck-vX.Y.Z-Linux-x64.AppImage` (a
`.tar.gz` up to v1.1.10), `Daytona-USA-macOS-vX.Y.Z.zip`. No game content goes into a bundle or a tag,
ever.

Each tag gets a **GitHub Release with the per-OS bundles attached** (from v1.1.4
on; earlier bundles went only to a private download share, and those carried the
game data for a closed circle of testers — nothing like them is ever published).
The release notes are the changelog entry people can link to. A release asset is
public the moment it is uploaded, so rules 2–8 below run on a bundle *before* it
is attached, never after. A platform whose bundle is not restaged yet is simply
absent from that release; say so in the notes rather than linking an older one.

A tag must be an ancestor of `native-renderer` (and of `main`, which tracks it):
`git merge-base --is-ancestor <tag> native-renderer` is the check. The `v1.0.x`
tags and `beta1` point into the stock-renderer history and stay for the record;
nothing is released from them.

Packaging rules — each one is here because it broke once (here or in the
sibling futari port):

1. **Stage into a fresh directory.** Don't repack the previous bundle in place;
   the working copy collects debug leftovers and run logs.
2. **A public bundle carries no game data.** Ship the executable; on Linux and
   macOS also the SDK runtime (`rexruntime`) and the two GPU plugins
   (`rexgpu-plume`, `rexgpu-xenos`), which on Windows are linked into
   `daytona.exe` (the emulated renderer stays selectable as the reference
   either way); `daytona.ini`
   from the repo root, `extract_game.py` flattened beside the executable (plus
   `extract_game.bat` on Windows), `RUN.txt` copied from
   [`dist/RUN.release.txt`](dist/RUN.release.txt), an empty `assets/` holding a
   `PUT_GAME_FILES_HERE.txt`, [`THIRD-PARTY-NOTICES.txt`](THIRD-PARTY-NOTICES.txt),
   and [`recomplauncher.json`](recomplauncher.json) from the repo root at the
   top of the bundle: beside `daytona.exe` on Windows, at the top of the
   AppImage's own file tree on Linux, and beside `Daytona.app` on macOS (never
   inside the app). RecompLauncher reads it from there to set the game up; a copy that is
   only in the repo does nothing for players.
   Linux ships as one AppImage from v1.2.0: the same binaries plus
   `libTracyClient.so` (the runtime links it) inside it, started by
   [`dist/AppRun`](dist/AppRun). An AppImage is read-only, so the player's
   game, settings, saves and logs live outside it, in `daytona-data/` beside
   the file (`--data_root`). [`dist/run.sh`](dist/run.sh) was the tarball's
   start script and stays for running from a build tree. Everything on that list is in this repo or produced by the build,
   so the rule can be executed from a clean clone. The executable carries its
   icon itself (`src/daytona.ico`). `assets/` contents are the game — they never
   go in a bundle that leaves your machine. Grep the staged tree for `.xex`
   before zipping.

   Note what "no game data" does and does not mean: the executable *is* the
   game's own program code, recompiled (daytona is a single-module title, so it
   is all in the exe). That is unavoidable in a binary port, and it is why
   `RUN.txt` and the README say the bundles are for owners only — do not
   describe a bundle as containing no game content. Rule 2 is about *data*: no
   content package, no textures, no audio.

2b. **Licence text travels with the binary.** The runtime statically links
   FFmpeg and libmspack (both LGPL-2.1), plus ~20 permissive components, and the
   plume plugin adds plume (MIT) and smol-v; every one requires its notice to
   accompany a binary distribution. Regenerate the notices whenever a submodule
   pin changes:

   ```sh
   bash scripts/gen_third_party_notices.sh > THIRD-PARTY-NOTICES.txt
   ```

   The macOS bundle also ships MoltenVK (Apache-2.0): copy Homebrew's
   `/opt/homebrew/opt/molten-vk/LICENSE` beside the notices as
   `MoltenVK-LICENSE.txt`. The LGPL also obliges a written offer of source and
   relinkable objects; that offer is in the notices' header and points at the
   SDK submodule at the release tag. That is one more reason a tag must carry
   exactly the SDK pin the bundle was built from.
3. **Zip under a single top-level `Daytona-USA-PC-vX.Y.Z/` folder.** On Windows
   `scripts/stage_release.ps1` does it (forward-slash entries, re-read after
   writing); by hand, use 7z: .NET `Compress-Archive` writes non-spec backslash
   entries and no wrapper folder.
4. **Diff the new bundle's file list against the previous release** before
   publishing, and confirm every difference is intended.
5. **The Linux AppImage is made on Linux** (WSL or the Deck), never from
   Windows, so the Unix mode bits survive. Test it both ways before attaching
   it: start the file, and start it unpacked (`--appimage-extract`, then
   `env -u APPIMAGE squashfs-root/AppRun`), which is how RecompLauncher runs it.
6. **No absolute paths in anything that ships.** `AppRun` resolves its own
   location; `daytona.ini` has none. Since v1.1.7 that covers the binaries too:
   the build maps the source tree to `.` (`-ffile-prefix-map`) and gives the
   shared libraries a run-path beside themselves. Search the staged binaries
   for the build machine's home directory before zipping; there should be no
   hit.
7. **Check what a bundle actually contains, not what you meant to put in it.**
   `strings <binary> | grep rexglue-v` reports the SDK each component was built
   against, and `Daytona USA v` the port version; every component in a bundle
   must agree.
8. **macOS: verify the app after the zip round-trip, not in place.** Zip with
   `ditto -c -k --keepParent --norsrc`; extract the result somewhere else and
   `codesign --verify --deep --strict` *that* copy. A non-Mach-O file dropped
   into `Contents/MacOS/` can pass in place and fail after the round-trip. The
   user's `assets/` goes into `Contents/MacOS/` *after* signing, which the
   ad-hoc signature tolerates (beta 1.4 shipped that way); keep everything else
   that is not code out of `MacOS/`. `spctl` reporting "rejected" is expected
   for an ad-hoc, un-notarized app; `RUN.txt` says right-click → Open.
