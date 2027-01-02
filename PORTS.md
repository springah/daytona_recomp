# Daytona USA — Ports

Per-OS build and release notes. Build prerequisites and the Windows walkthrough
live in [BUILDING.md](BUILDING.md); version history is in [CHANGELOG.md](CHANGELOG.md).

## Platforms

| OS | Build | Status |
|----|-------|--------|
| Windows (x64) | `build.ps1` (one shot: tools, SDK CLI, extract, regen, build), or by hand the `win-amd64-release` preset (clang++ GNU driver, MSVC ABI) → `out/build/win-amd64-release` | v1.3.8 (SDK v0.9.3.1 + 147 changes, D3D12, one `daytona.exe`) |
| Steam Deck / Linux (x64) | `linux-amd64-release` preset (any x64 Linux, WSL included) | v1.3.8 (Vulkan; one AppImage; built in an Ubuntu 22.04 userland under WSL with LLVM's libc++ shipped inside, so it needs glibc 2.35 or newer, from v1.2.7 on; v1.2.6 and earlier need glibc 2.43; on a Steam Deck start it in Desktop Mode, or add it to Steam as a non-Steam game to start it in Game Mode) |
| macOS (arm64) | `mac-arm64-release` preset on an Apple Silicon Mac, bundled by `mac-build/build_app.sh` | v1.3.8 (Vulkan over MoltenVK; needs macOS 26.4 or newer; no macOS build was made from v1.2.8 to v1.3.3) |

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
v0.9.3.1 tag plus 147 changes, at `3225dcb` (branch `unified/main`, the fork's one line for
all its ports; `git log v0.9.3.1..HEAD` in the submodule lists them). It
carries the fixes the earlier pin (`daytona/exit-fix`, v0.9.2) had: a clean
exit after a failed launch and when the title quits itself, a new guest
thread named under its lock (a boot crash on
macOS), and the guest memory's shared-memory name removed as soon as it is
created. On top of that, the ones this port uses: `1bbef9ae`, the static
runtime behind the one-file `daytona.exe`; `fb171e1e`, a host can replace a
kernel export in that build; `f214bd76`, a
steering wheel through SDL with force feedback (`XInputdFF*`);
`5846d5e9`, a window as
big as the screen shrinks to fit when it leaves fullscreen; `036d954a`, the log
says how far a function key got; `fadc8b78`, text input is on only while an
overlay text box is active (no Steam keyboard over the game on a Deck);
`e0560d67`, a quit request from the system closes the app; `3ded40dd`, an app
can set a setting's default; and `8147e210`, keyboard binds with several
keys, a stick ramp and scripted keys for tests. (The fork's changes to its own
settings screen are in it too, but this port has its own menu, `ports_menu`,
and does not use them.) The later ones are mostly the
overlay with a pad alone and the steering wheel work (assigning by pressing,
force feedback settings and tests, the T300RS fixes and the pedal capture)
and play on the home network (`net_lan`, off unless the app turns it on). The
newest 59 are mostly about saves, file access, sound decoding, message boxes, the end
of the program and the SDK's own tests; seven of the last let the window's loop run only what
was queued when it was woken, so that it gets back to the window's events, let a quit end
although new work keeps being queued, mend files opened for reading and writing on macOS,
and add a ticker for an app's own window (`UiTicker`), which times the set-up window's pictures.
The nine after those are tests and comments, a log line for a wake-up of the loop that is refused, and very old and very far
dates on Linux. v1.3.8 and v1.3.7 are at the current pin; v1.3.6 was built at `c188d9d`, nine changes before it; v1.3.5 and v1.3.4 were built at `3d0348f`, seven changes before that; v1.3.3 was built at `ad79de7`, 43 changes before that; v1.3.2 at `36e940c`, eight changes before that; v1.3.1 at `9db2a64`, 20 changes before that; v1.3.0 at `ccf0406`, two changes before that; v1.2.16 at `12540c60`, 11 changes before that; v1.2.15 at `4518dae6`, one change before that.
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

If a build folder was last configured with `RECOMP_TEST_HOOKS` (the scripted checks,
[BUILDING.md](BUILDING.md)), turn it off first and build again: both stage scripts refuse
such a program.

- **Windows:** `build.ps1` (or the `win-amd64-release` preset by hand) builds
  `out\build\win-amd64-release\`. Then `.\scripts\stage_release.ps1 <version>`
  stages the public zip from that tree into the git-ignored `out\release\`:
  `Daytona-USA-PC-v<version>.zip` and `.zip.sha256`, one root folder, text files
  CRLF. The script is the allow-list of rule 2 below (`daytona.exe`, the only
  binary: the SDK runtime and the renderer are linked into it; `daytona.ini`,
  `RUN.txt` from `dist/RUN.release.txt`, the extractor,
  `THIRD-PARTY-NOTICES.txt`, `recomplauncher.json`, `assets\PUT_GAME_FILES_HERE.txt`;
  no DLL) and runs rules 1, 3, 6 and 7 for it:
  it refuses unless everything is committed and every submodule is at its
  recorded commit, and `daytona.exe` was built from that commit (every build
  writes it into the program and the log's first lines, `scripts/write_commit.cmake`;
  a new commit means a new build, a few seconds, also when only documents changed).
  What no commit vouches for is `generated/`: the recompiled game code is not in
  git. (`-Rehearsal` stages all the same, never for a release: the zip is then
  called `Daytona USA PC REHEARSAL DO NOT UPLOAD`.) It also refuses unless
  `<version>` equals `project(daytona VERSION ...)`, the build
  tree's cache and the `Daytona USA v` stamp in `daytona.exe`; the tree is a
  Release build of this checkout against the pinned SDK; `daytona.exe` is not
  running; the notices are current; the staged tree is exactly the list; no user
  folder or build folder is recorded in a binary; and every DLL import is staged
  or part of Windows. It then boots the unzipped copy against `extracted\` for
  40 s (`-SkipBoot` to skip). `Daytona-USA-PC-v<version>.commit.txt` beside the
  zip names the commit it came from: the release tag goes on that one. Rule 4 (diff the file list against the previous
  release) stays a manual step. Nothing is uploaded.
- **Steam Deck / Linux:** build the `linux-amd64-release` preset in a git clone
  (WSL counts; a copy without `.git` cannot stamp the SDK version into the
  binaries). Then `APPIMAGETOOL=<path to appimagetool> scripts/stage_appimage.sh
  <version>` makes `out/release/Daytona-USA-Deck-v<version>-x86_64.AppImage`
  and its `.sha256`: one file holding `daytona`, the SDK runtime, the GPU
  plugin and `libTracyClient.so` under `usr/bin/`, `dist/AppRun` as the start
  script, the icon and desktop entry, `recomplauncher.json` at the top, and
  `RUN.txt` (from `dist/RUN.appimage.txt`) and the notices under
  `usr/share/doc/daytona/`. The script refuses on a version or SDK-stamp
  mismatch, a checkout with changes or a program that was not built from its commit
  (`REHEARSAL=1` stages all the same, never for a release, and the file's name says
  so), a runtime with no SDK version, game data, a build-machine path or an
  unresolved library. A `.commit.txt` beside the file names the commit, as on
  Windows. Rule 5 below. For a release, build it as "The Linux
  AppImage for older systems" below says, so the file also starts on older systems.
- **macOS:** build the `mac-arm64-release` preset in a git clone on an Apple Silicon
  Mac, then run `mac-build/build_app.sh` with `SKIP_ASSETS=1` and its paths set (`BUILD`,
  `SDK`, `ICON_SRC`, `APP`; it deletes an app that is already at `APP`). The zip holds
  `Daytona.app` and, beside it, `RUN.txt`, `extract_game.py`, `recomplauncher.json`, the
  notices and MoltenVK's licence. Rule 8 below. macOS 26.4 is the oldest system it is
  built for (the preset's `CMAKE_OSX_DEPLOYMENT_TARGET`): the SDK uses a function of
  the system's C++ library that is there from 26.4 on. `build_app.sh` and
  `recomplauncher.json` name the same version.

### The Linux AppImage for older systems (Ubuntu 22.04 userland)

A build on the WSL Ubuntu (26.04) needs that system's glibc 2.43 and a GCC 13
or newer libstdc++ on the player's machine. Release AppImages are therefore
built inside an Ubuntu 22.04 ("jammy") userland, against LLVM's libc++, by
`scripts/build_appimage_jammy.sh <git ref> <version>`, run in WSL from the
checkout, of the commit to be released (not a copy kept elsewhere: an old one lacks
the commit check). Everything it makes lives in `~/dt-jammy`:

- `root/`: ubuntu-base 22.04.5 (cdimage.ubuntu.com, 29 MB) plus about 200 MB
  of packages: clang-20, lld, libc++ / libc++abi / libunwind from apt.llvm.org,
  cmake from apt.kitware.com, ninja and the X11 / Wayland / audio / udev
  headers SDL3 configures against, and mesa's software Vulkan driver for test
  runs, from archive.ubuntu.com. Set up on the first run, about 1.7 GB.
- It is entered with `bwrap` as fake root (a user namespace with only your own
  id, mapped to 0): `build_appimage_jammy.sh enter [command]`. apt works with
  `APT::Sandbox::User "root"`; packages whose set-up needs other user ids
  (dbus and friends) cannot be installed, so every install is
  `--no-install-recommends`.
- `src/daytona_recomp`: a git clone of the local checkout (`SRC`, by default
  `/mnt/d/projects/daytona_recomp`) at the ref, with `generated/` copied in.
  **The submodules come from that checkout's own folders, at the commits the ref
  records, and not from their public addresses:** the script needs a checkout
  whose submodules are filled, and a build by it does not show that a public clone
  builds. `LOCAL_CHANGES=1` also carries the checkout's uncommitted changes. That is not
  refused: it goes through as a rehearsal, the file is named `-TEST` and its commit
  file lists the changes. A submodule moved to another commit is not carried: the
  recorded one is built. `REHEARSAL=1` names the file `-REHEARSAL-DO-NOT-UPLOAD`.
- Staging the same commit twice gives two files with different SHA-256 (the packing
  puts times in), with the same program inside; the Windows zip is no different. So
  the file that was tested is the one to publish, never one staged again.
- The settings menu's library, `ports_menu` (now `191e825`), is a submodule like
  the others. Only for a ref from before it was one the script fetches it from the
  network, from https://github.com/springah/ports_menu at `PORTS_MENU_REF` (default
  `168cbf4`; `PORTS_MENU=<repository>` names another source).
- A test build beside the release one: `J=<another folder>
  USERLAND=~/dt-jammy/root NAME_TAG=<text>` uses the finished userland
  read-only and puts the text into the file's name.
- Configure: the `linux-amd64-release` preset with `clang-20`,
  `-DREXGLUE_BUILD_TESTS=OFF`, `-stdlib=libc++` added to `CMAKE_CXX_FLAGS` and
  both linker flag sets. No CMake file knows about it; the normal builds are
  unchanged.
- `stage_appimage.sh` runs inside the userland; when the binaries need libc++
  it stages `libc++.so.1`, `libc++abi.so.1` and `libunwind.so.1` into
  `usr/bin/` and `dist/LLVM-runtime-LICENSE.txt` beside the notices.
- The script then refuses if any ELF in the AppImage asks for glibc newer than
  2.35, for any libstdc++ version, or for a library Ubuntu 22.04 cannot find.
  `TEST=1` adds two unattended runs (`DT_AUTOPILOT`, game data from
  `~/dt1112/daytona_recomp/extracted`): inside the userland, on the WSLg
  display with mesa's software Vulkan, and on the WSL system itself.
- The result is copied to `~/dt-jammy/out/`. First build about 25 minutes.

## Releases

One SemVer tag per release; per-OS bundles are named
`Daytona-USA-PC-vX.Y.Z.zip`, `Daytona-USA-Deck-vX.Y.Z-x86_64.AppImage`
(`-Linux-x64.AppImage` up to v1.2.6, a `.tar.gz` up to v1.1.10), `Daytona-USA-macOS-vX.Y.Z.zip` (up to v1.2.7, and from v1.3.4 on). No game content goes into a bundle or a tag,
ever.

Each tag gets a **GitHub Release with the per-OS bundles attached** (from v1.1.4
on; earlier bundles went only to a private download share, and those carried the
game data for a closed circle of testers — nothing like them is ever published).
The release notes are the changelog entry people can link to. A release asset is
public the moment it is uploaded, so rules 2–8 below run on a bundle *before* it
is attached, never after. A platform whose bundle is not restaged yet is simply
absent from that release; say so in the notes rather than linking an older one.

A tag must be an ancestor of `main`:
`git merge-base --is-ancestor <tag> main` is the check. The `v1.0.x`
tags and `beta1` point into the stock-renderer history and stay for the record;
nothing is released from them.

Packaging rules — each one is here because it broke once (here or in the
sibling futari port):

1. **Stage into a fresh directory.** Don't repack the previous bundle in place;
   the working copy collects debug leftovers and run logs.
2. **A public bundle carries no game data.** Ship the executable; on Linux and
   macOS also the SDK runtime (`rexruntime`) and the GPU plugin
   (`rexgpu-plume`), which on Windows are linked into `daytona.exe`; never a
   build with the emulated renderer in it (`DT_EMULATED_GPU`, for developers); `daytona.ini`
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
   publishing, and confirm every difference is intended. The in-game update
   (Windows) only adds and replaces files: one that a new bundle no longer has
   stays in the player's folder.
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
