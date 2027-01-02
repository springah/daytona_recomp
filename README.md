# Daytona USA ReXGlue Recompilation

![A race on the beginner course in a 21:9 window](docs/race-21x9.jpg)

**Daytona USA** (Xbox 360 / XBLA, 2011) recompiled to run natively on Windows,
Steam Deck / Linux and macOS, built on the
[ReXGlue SDK](https://github.com/rexglue/rexglue-sdk). The whole game is drawn
by a native renderer (D3D12 or Vulkan) instead of GPU emulation. No game files
are included: you bring your own copy. The macOS version needs macOS 26.4 or
newer and Apple Silicon.

> **Looking for a new maintainer.** This port is a hobby and I would like to
> hand it on, for all its systems or any one of them: see
> [#11](https://github.com/springah/daytona_recomp/issues/11).

> **Built with heavy use of AI coding tools.** A hobby project: expect rough
> edges. No warranty.

## Play

<a href="https://recomplauncher.com/game/daytona-recomp"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

1. Download the Windows zip, the Steam Deck / Linux AppImage or the macOS zip from
   [Releases](https://github.com/springah/daytona_recomp/releases). The newest
   one is [**v1.3.8**](https://github.com/springah/daytona_recomp/releases/tag/v1.3.8).
2. Start `daytona.exe`, the AppImage or `Daytona.app`.
3. Add your own Daytona USA XBLA package: a set-up window asks for it and
   unpacks it.

`RUN.txt` in the zip, or the AppImage's `--readme`, has the details. On a Steam
Deck the game, settings and saves live in a `daytona-data` folder beside the
AppImage.

The bundles are **for people who own the game**: they hold the port and the
game's own program code, recompiled, and no game data. See [Legal](#legal).

## Features

- Native renderer (D3D12 / Vulkan), no GPU emulation
- Any window size, fullscreen, and rendering above 720p, up to 4K
- Ultrawide: a wider picture, not a stretched one
- High frame rates: 90, 100, 120 or 144 fps to match your display, with the game at its normal speed
- Picture without tearing (`vsync`)
- Settings inside the game, usable with a controller alone
- Steering wheels with force feedback; reports are wanted in
  [#8](https://github.com/springah/daytona_recomp/issues/8) (see also
  [#16](https://github.com/springah/daytona_recomp/issues/16), a Moza R5)
- Keyboard controls, every key rebindable
- A list of the game's achievements (F7)
- A set-up window that takes your game package and unpacks it
- One file to download: `daytona.exe` with no DLLs, or an AppImage
- Update check, at every start (it can be switched off) or when you press it: Windows
  asks you, then downloads and installs, and puts itself right when that is cut off;
  Steam Deck / Linux and macOS say where to get the new version. See [Updates](#updates)
- Your own music, chosen in the settings menu, and the music of your own
  Dreamcast or Saturn disc image; see [docs/MUSIC.md](docs/MUSIC.md)
- Experimental, off by default: local network play, a race against another PC or Steam
  Deck on your home network; testers wanted; see [docs/NETWORK.md](docs/NETWORK.md)
- Antialiasing, for smoother edges in the 3D picture, off by default
- Anisotropic filtering, for sharper road and ground at a distance
- The console's gamma ramp, with darker middle tones, off by default

What each item does is in [CHANGELOG.md](CHANGELOG.md).

## Settings

Press **F4** in the game, or Start+Back (Start+Select on a Steam Deck) or both
stick clicks on a pad. On the left are Display, Sound, Controls, Network play,
Achievements, Updates, Debug and Quit. A change acts at once, or at the next start
where the row has a star, and is saved when the menu closes; "Undo changes" puts
back what you opened it with. The game runs on behind the menu and gets no input meanwhile
(but the lever of an H-pattern shifter keeps its place); a race goes to its own
pause screen.

**F11** is fullscreen and **F7** opens the menu on the achievements. The
**Debug** page is for bug reports. The settings are kept in `daytona.ini`,
beside `daytona.exe` or in the AppImage's `daytona-data` folder, with comments
for most of them. The keyboard keys, Mute and Key steering ramp get a line there
once you change them.

## Updates

At every start the game asks GitHub once whether a newer version is out, and gives up
after 3 seconds at most. On Windows the start waits for the answer that long and no
longer. It sends its own name and version and nothing about you or your PC; as with any
visit to a web page, GitHub sees your internet address.

- **Windows:** when there is one, the game asks before it starts: "Yes, update", "Not now"
  or "Skip this version". Nothing is installed without a yes.
- **Steam Deck / Linux and macOS:** nothing waits and nothing is installed. The game shows
  a line for ten seconds; you get the new version from its page.
- **To switch it off:** F4, Updates, "Check at every start", or `check_at_start = false`
  under `[Updates]` in `daytona.ini`. The game then asks only when you press "Check for
  updates" or start it with `--update`.
- A version you skipped is not asked about again, a newer one is. "Check for updates" still
  offers the skipped one; an empty `skip_version =` in `daytona.ini` takes the skip back.
- Started by RecompLauncher, the game does not ask: the launcher updates it.

### Going back to the version before (Windows)

After an update the files it replaced are put in a folder `previous version` beside
`daytona.exe`, if that can be done. To go back:

1. Start the new version once, if you have not, and close the game.
2. Open the folder `previous version`. If `daytona.exe` is not in it, no version was kept:
   copy nothing, and get the older version from the
   [Releases](https://github.com/springah/daytona_recomp/releases) page. Do not start the
   program inside this folder.
3. Copy everything in it except `daytona.ini` and the folders `assets`, `cache`, `logs` and
   `music`, should any of them be there, over the files beside `daytona.exe`, subfolders too,
   and let Windows replace the files that are there. Copy, do not move. `_update_previous.txt`
   can be left out.
4. Start the game. If that version asks at its start too (v1.3.7 and newer), it offers the
   newer version again; "Skip this version" stops that.

Your game files, saved games and `daytona.ini` are not in that folder, and copying does not
touch them. A `daytona.ini` is in it only if the program was started there: leave that one
where it is, or your own settings are replaced by it. What the newer version has changed in
your files stays changed, and files that only the newer version brought stay beside the
program. The folder holds one version: the next update
replaces it. You may delete it while the game is closed.

## Build

On Windows, with your own package:

```powershell
git clone -c core.symlinks=true --recurse-submodules https://github.com/springah/daytona_recomp
cd daytona_recomp
.\build.ps1 -GameSource "D:\path\to\your\content\package" -Run
```

[BUILDING.md](BUILDING.md) has the prerequisites, the game files, the steps by
hand for Linux and macOS, and the repository layout. [PORTS.md](PORTS.md) has
the per-OS packaging and release notes.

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
