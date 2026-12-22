# Daytona USA ReXGlue Recompilation

![Daytona USA's title screen in a 21:9 window](docs/title-21x9.jpg)

**Daytona USA** (Xbox 360 / XBLA, 2011) recompiled to run natively on Windows
and Steam Deck / Linux (macOS is on hold: v1.2.7 is its last build), built on the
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

1. Download the file for your system from
   [Releases](https://github.com/springah/daytona_recomp/releases): a Windows
   zip or a Steam Deck / Linux AppImage (the last macOS app, in a zip, is
   v1.2.7's).
2. Start `daytona.exe` (or the AppImage; in the v1.2.7 macOS zip, `Daytona.app`).
3. Add your own Daytona USA XBLA package: a set-up window asks for it and
   unpacks it. On Windows it has file dialogs; on the other two you type or
   paste the path. On a Steam Deck the AppImage also unpacks it from a
   terminal (`--prepare --game=<your package>`). `RUN.txt` in the bundle, or
   the AppImage's `--readme`, walks through it.

The bundles are **for people who own the game**: they hold the port and the
game's own program code, recompiled, and no game data. See [Legal](#legal).

**v1.2.16** is the current release for Windows and Steam Deck / Linux. The
macOS version is on hold: v1.2.7 is its last build, and newer versions are
Windows and Linux only. On a Steam Deck the game, settings and saves live in a
`daytona-data` folder beside the AppImage, and a new install starts at the
Deck's 1280x800 with a 16:10 picture and no bars.

## Settings

Press **F4** in the game (or Start+Select on a pad) for the settings overlay,
or edit `daytona.ini` beside the executable; each key has a comment there.
**F11** is fullscreen and **F7** lists the achievements (so does the Main Menu's
Achievements entry). A line at the top names these keys for ten seconds after
the start. In a race, opening the settings or the achievements list pauses the
game, and the game's own pause menu is there when you close them; elsewhere the
game runs on behind them. `menu_pauses_game = true` under `[Display]` (or "Pause
the game behind this menu" in the F4 settings) holds the game still wherever it
is while one of them is open: no game time passes, the sound stops where it was
and carries on from there, and nothing you press reaches the game.

| Section | What is in it |
|---------|---------------|
| `[Display]` | Window size, `fullscreen` (also F11, which is remembered), `monitor`, `vsync`, `refresh_rate` (`60`, `display` or a number: pictures per second, the game's speed stays the same), `settings_text_size` (`normal`, `large` or `larger`: the text of the F4 settings), and `menu_pauses_game` (`false`, the default: only a race pauses; `true`: the game held still while F4 or F7 is open) |
| `[Graphics]` | `internal_resolution_scale` (2 = 1440p, 3 = 4K, or `window` for the window's own size, following it) and `aspect_ratio` (`16:9`, `16:10`, `21:9`, `32:9`, or `auto` for the window's shape, following it), and `anisotropic_filtering` (`app`, what the game asks for; `off`; or `2`, `4`, `8`, `16` for sharper road and ground at a distance; read at start), and `gamma_ramp` (`off`, the default, the picture as the game draws it; `on`, as the console sends it to a TV, with darker middle tones; read at start) |
| `[Controller]` | The stick as steering: `stick_dead_zone` (percent, 9 is the game's own), `stick_response` (`game`, `quick`, `direct`, `gentle`) and `stick_speed` |
| `[Wheel]` | Steering wheel and force feedback: on or off, rotation, strength, centring spring, centre dead zone, light steering, and which axis and button is which |
| `[Audio]` | `custom_music` (`true`, the default: songs in the `music` folder play in place of the game's; `false`: the game's own music, whatever is in the folder; read at start) |

### Your own music

Make a folder named `music` beside `daytona.ini` (on the Steam Deck / Linux, inside
`daytona-data`) and put songs in it, named after what they replace: `beginner`,
`advanced`, `expert`, `extra` (the race songs), `course_select`, `name_entry`,
`game_over`, `attract`, `online_lobby`, and `beginner_goal` / `beginner_replay` and the
same for the other courses. Such a name replaces the song in both the arcade and the
arranged music. A game file's own name (`d1a_bgm04_int.wav`, as in the game's
`media/rom/sound/adx`) replaces just that file, and wins over a friendly name.

`.wav` and ready-made `.adx` files work everywhere, `.mp3` on Windows only. A song is
converted to the game's format on the first start after it is added or changed (about a
second for a four-minute song; kept in `cache/music`), cut at ten minutes, and levelled
to the game's own loudness. A race song loops from its start to its end, or over the
loop stored in the WAV (`smpl` chunk) if it has one. A ready-made `.adx` is used as it
is if it is the plain kind the game's own songs are, with the same number of channels.
The log lists what replaced what, and why a file was not used. The game's own files
are never changed.

### Music from the Dreamcast or Saturn version

If you own Daytona USA on the Dreamcast or the Saturn, the port can take the music from
an image of your disc (`.chd`, `.cue` + `.bin`, or `.gdi`):

```
daytona.exe --import_music="D:\path\to\Daytona USA (USA).chd"
```

(On the Steam Deck / Linux: `./Daytona-USA-Deck-*.AppImage --import_music="<image>"`.) It
does not start the game: it imports, prints what it did, and ends. Every song of the disc goes
to `music/imported/<dreamcast | saturn-cce | ...>/`, with an `import.txt` saying what each one
is as far as known; copy one into `music` under a slot's name to use it. The beginner,
advanced and expert songs also go straight into `music` as `beginner.adx`, `advanced.adx`
and `expert.adx`, but only where you have no song for that slot yet: your own songs are never
replaced. Importing the same disc again changes nothing. The songs play from the next start.

- **Dreamcast** (Daytona USA, MK-51037, the US disc): the 65 music files, levelled to the
  XBLA game's loudness like any other song (they are 1 to 4 dB quieter on the disc) and
  written again in the game's own format; a song that loops keeps its loop. The three
  placed songs are the Dreamcast arrangements of the three courses' songs. Another region's
  Dreamcast disc is imported to the library only.
- **Saturn Championship Circuit Edition** (MK-81213): the 26 CD audio tracks, with the
  silence at each end cut off, levelled and converted. The three placed songs are the Circuit
  Edition remixes of The King of Speed, Let's Go Away and Sky High; which track is which was
  worked out from the disc's track lengths and the songs' key and tempo, not by ear, and the
  other tracks are named in `import.txt` as guesses.
- **Saturn Daytona USA** (1995) and any other disc with CD audio tracks: the tracks are
  imported by number, with no slots filled. (No image of the 1995 Saturn disc with its audio
  tracks was at hand to make a table for it.)

A copy of a disc that has lost its audio tracks, a Dreamcast disc of another game, or an
image that is cut short, damaged or names files that are not beside it is refused with the
reason; a damaged part of a CHD costs only the songs in it. An import writes at most 2 GB and
stops cleanly if the disk runs short. Copy the image to the PC first: reading it straight
from a network share works, but a share that stalls can hold the import up.

The **Debug** page of the F4 settings is for bug reports: the wheel and stick
log switches, which file this run's log is, and "Mark the log".

## Roadmap

| Feature | Status |
|---------|--------|
| Native renderer (D3D12 / Vulkan), no GPU emulation | Done |
| Windows, Steam Deck / Linux and macOS builds | Done (beta). macOS is on hold since v1.2.8; v1.2.7 is its newest build |
| Settings overlay: rebinding, display, save, quit | Done. Works with a controller alone (Start+Select opens it; D-pad or stick, A, B, LB / RB) |
| Any window size, fullscreen | Done |
| Render above 720p, up to 4K | Done |
| Ultrawide: a wider picture, not a stretched one | Done. `hud_position = edges` puts the race HUD at the screen edges |
| More than 60 pictures a second (90, 100, 120, 144: your display's rate), with the game still running at its proper speed | Done: `refresh_rate = display`. The HUD's moving parts follow it too |
| Set-up window: takes your game package and unpacks it | Done. File dialogs and archives on Windows, a typed path on the other two |
| One file to download: `daytona.exe` with no DLLs on Windows, an AppImage on Steam Deck / Linux | Done |
| Update check ("Check for updates" in the F4 settings, `--update`, or the set-up window) | Windows downloads and installs; Steam Deck / Linux and macOS say when a new version is out and open its page |
| Picture without tearing (`vsync`) | Windows and Steam Deck / Linux. Not in the macOS build (v1.2.7) |
| Steering wheel and force feedback | Built. Reports from three real wheels so far, a Moza R5 ([#16](https://github.com/springah/daytona_recomp/issues/16)), a Thrustmaster T300RS and a Logitech G923 ([#8](https://github.com/springah/daytona_recomp/issues/8)); nobody here has a wheel. Pedals and buttons are set up by pressing them in the F4 settings. More reports wanted in #8 |
| Keyboard controls | Done: arrows or WASD to drive, 1 to 4 for the gears, 5 to 8 for the cameras; every key can be rebound in the F4 settings |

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
