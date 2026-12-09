# Daytona USA ReXGlue Recompilation

![Daytona USA's title screen in a 21:9 window](docs/title-21x9.jpg)

**Daytona USA** (Xbox 360 / XBLA, 2011) recompiled to run natively on Windows,
Steam Deck / Linux and macOS, built on the
[ReXGlue SDK](https://github.com/rexglue/rexglue-sdk). The whole game is drawn
by a native renderer (D3D12 or Vulkan) instead of GPU emulation. No game files
are included: you bring your own copy.

> **Looking for a new maintainer.** This port is a hobby and I would like to
> hand it on, for all three systems or any one of them: see
> [#11](https://github.com/springah/daytona_recomp/issues/11).

> **Built with heavy use of AI coding tools.** A hobby project: expect rough
> edges. No warranty.

## Play

<a href="https://recomplauncher.com/game/daytona-recomp"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

1. Download the bundle for your system from
   [Releases](https://github.com/springah/daytona_recomp/releases): a Windows
   zip, a Steam Deck / Linux tarball or a macOS app.
2. Start `daytona.exe` (or `run.sh`, or `Daytona.app`).
3. Add your own Daytona USA XBLA package. On Windows (v1.1.11 and later) a set-up window
   asks for it and unpacks it. On v1.1.10, run the extractor first; `RUN.txt`
   in the bundle walks through it.

The bundles are **for people who own the game**: they hold the port and the
game's own program code, recompiled, and no game data. See [Legal](#legal).

**v1.1.10** is the current release on all three systems.
**[v1.1.13](https://github.com/springah/daytona_recomp/releases/tag/v1.1.13)**
is a Windows pre-release, a test build: 4K, ultrawide and steering wheels
(v1.1.11), more than 60 pictures a second at the game's normal speed
(v1.1.12), and small fixes (v1.1.13). It is not what the Releases page shows
as "Latest"; see the roadmap below for what each part still needs.

## Settings

Press **F4** in the game (or Start+Select on a pad) for the settings overlay,
or edit `daytona.ini` beside the executable; each key has a comment there.

| Section | What is in it |
|---------|---------------|
| `[Display]` | Window size, `fullscreen` (also F11, which is remembered from v1.1.13), `monitor`, `vsync`, and `refresh_rate` (`60`, `display` or a number: pictures per second, the game's speed stays the same) |
| `[Graphics]` | `internal_resolution_scale` (2 = 1440p, 3 = 4K) and `aspect_ratio` (`16:9`, `21:9`, `32:9` or `auto`) |
| `[Wheel]` | Steering wheel and force feedback: on or off, rotation, strength, and which axis and button is which |

## Roadmap

| Feature | Status |
|---------|--------|
| Native renderer (D3D12 / Vulkan), no GPU emulation | Done |
| Windows, Steam Deck / Linux and macOS builds | Done (beta) |
| Settings overlay: rebinding, display, save, quit | Done |
| Any window size, fullscreen | Done |
| Render above 720p, up to 4K | Windows, v1.1.11 |
| Ultrawide: a wider picture, not a stretched one | Windows, v1.1.11 |
| One `daytona.exe` with no DLLs, and `daytona.exe --update` | Windows, v1.1.11 |
| Set-up window: takes your game package and unpacks it | Windows, v1.1.11 |
| Steering wheel and force feedback | Windows, v1.1.11: built, not yet tried on a real wheel. Reports wanted in [#8](https://github.com/springah/daytona_recomp/issues/8) |
| The v1.1.11 to v1.1.13 features on Steam Deck / Linux and macOS | No builds yet. The source builds for Linux and runs there; not tried on a Steam Deck or a Mac |
| More than 60 pictures a second (100, 120, 144: your display's rate), with the game still running at its proper speed | Windows, v1.1.12: `refresh_rate = display`. The HUD's moving parts still step at 60; v1.1.13 has a test switch for them (`DT_HUD_BLEND=1`, see the changelog) |
| Keyboard controls | Basic (WASD, Return, Space, Shift) |
| Android | Maybe |

What each item does, and what was and was not tested, is in
[CHANGELOG.md](CHANGELOG.md).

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
