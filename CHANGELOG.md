# Changelog

Versions are per-repo; each release is a tag with a GitHub Release, and from
v1.1.4 on the per-OS bundles are attached to it (earlier bundles went only to a
private download share). The `v1.1.x` line is the native-renderer port; `v1.0.x`
was the stock SDK-renderer port it grew out of. See [PORTS.md](PORTS.md) for the
per-platform build and packaging notes.

## v1.2.2 — 2026-12-10

Keyboard controls, on all three systems.

- **Keyboard controls made for the game.** The keyboard used the SDK's generic layout, in which the
  accelerator and the brake were the mouse buttons and the arrow keys changed the camera. This port now has
  its own default keys: Left / Right or A / D steer; Up or W accelerates and Down or S brakes; 1 2 3 4 are the
  four gears, with Ctrl / Shift or Q / E to shift down and up; 5 6 7 8 pick the camera (V.R.1 to V.R.4);
  Enter or Esc pauses; in the menus the arrows or WASD move, Space or Enter chooses and Backspace goes back.
  Steering keys ramp to full lock over 120 ms, so a tap is a small correction (`mnk_stick_ramp_ms`, 0 = at
  once). Every key can still be rebound in the F4 settings, "Reset all to defaults" returns to this layout,
  and a key saved in `daytona.ini` before keeps its saved value. SDK: a bind may name several keys
  (`"Up, W"`), an app can set a setting's default (`rex::cvar::SetDefault`), and the left stick's keys can
  ramp (SDK `3ded40dd`, `8147e210`). Checked on Windows by scripted key presses inside the keyboard driver (`MNK_KEY_SCRIPT`, a new test
  switch that types into no window): the menus moved down and up, the game was taken from the title into a
  race, Up took the car from 0 to 215 km/h, and the camera key changed the view. **Not checked:** by hand on
  a real keyboard; whether 120 ms feels right; the brake, the gear keys and the shift keys; Linux and macOS.

## v1.2.1 — 2026-12-10

Two fixes for the Steam Deck / Linux build, a few hours after v1.2.0. The Windows and macOS files are rebuilt
at the same version so the three stay together and the Windows updater has a file to offer; nothing changes
for a player on those two.

- **Steam's on-screen keyboard no longer opens over the game on a Steam Deck.** Started from Steam on a
  Deck, the game came up with Steam's keyboard covering the lower half of the screen. The SDK turned text
  input on once, when the window opened, and left it on; under Steam on a Deck (`SteamDeck=1`) SDL answers
  that by asking Steam for its keyboard. Text input is now on only while a text box of the settings overlay
  or the set-up window is active, so the keyboard appears when there is something to type into (the set-up
  window's path box) and not otherwise (SDK `fadc8b78`). Checked on a Deck through a Steam shortcut in
  Desktop Mode: no keyboard at the title screen, and the keyboard does come up for the set-up window's
  path box. On Windows, typing into that box works as before. **Not checked:** the Deck's Gaming Mode.
- **The Linux build quits when the system asks it to.** A plain `kill`, a terminal's Ctrl+C, a session
  logging out and Steam's way of closing a game all send a quit request, and the game ignored it: it had to
  be killed, which from an AppImage can leave its mount behind in `/tmp`. The request is now the same as
  the window's close button (SDK `e0560d67`). Checked: in WSL the game exits with code 0 a quarter of a
  second after `kill`; started through Steam on the Deck it was gone 0.6 s after the request, with nothing
  left mounted. macOS already quit this way (0.3 s) and is unchanged.

## v1.2.0 — 2026-12-10

The first release since v1.1.10 for all three systems. Everything the Windows test builds v1.1.11 to v1.1.13
added (their entries follow below) is now built and run on a Steam Deck and on a Mac as well: 4K, ultrawide,
the reworked F4 settings, the set-up window, the frame-rate setting. No source change was needed for either
system. What is new in this version:

- **Steam Deck / Linux: the download is one AppImage**, `Daytona-USA-Deck-v1.2.0-Linux-x64.AppImage`, in
  place of the tarball. The game, the SDK runtime, both renderers, the help text and the licence notices are
  inside it. An AppImage is read-only, so what is yours lives in a folder named `daytona-data` beside the
  file, made at the first start: the game (`game/`), `daytona.ini`, `saves/` and `logs/` (the port's existing
  `--data_root` switch; `--data_root=<folder>` or `DAYTONA_DATA` picks another place).
  `./Daytona-USA-Deck-v1.2.0-Linux-x64.AppImage --prepare --game=<your package>` unpacks your package without
  a window; `--readme` and `--notices` print the help text and the licences. Coming from the v1.1.10
  tarball: move its `assets` folder to `daytona-data/game` and its `daytona.ini` to `daytona-data/`.
  RecompLauncher installs an AppImage by unpacking it, so the file also runs unpacked, carries
  `recomplauncher.json` at the top of its own file tree, and the listing names an AppImage where it named
  `run.sh`. Made by the new `scripts/stage_appimage.sh` with appimagetool; the AppImage runtime's own licence
  is inside (`AppImage-runtime-LICENSE.txt`). Checked: the file starts on SteamOS 3.9.7 and in WSL; on the
  Deck it ran an autopilot race from `daytona-data` with nothing written beside the file but that folder;
  `--prepare` unpacked the real package (162 files); it starts unpacked with `APPIMAGE` unset. **Not
  checked:** an install through RecompLauncher itself, the Deck's Gaming Mode, a Linux PC other than the Deck
  and WSL.
- **The set-up window on Steam Deck / Linux and macOS** shows what works there: a box to type or paste the
  path of your package or of a folder it was unpacked to, then Install. The file dialogs, archives (zip / 7z
  / rar) and "Check for updates" are Windows-only and are no longer offered on the other two. On every
  system the window now names the real `gamedata` folder instead of "next to daytona.exe". Checked without
  clicks (`--daytona_setup_source=<package>`): the real package was unpacked and the game started, on Linux
  into `daytona-data/game` and on macOS into `Daytona.app/Contents/MacOS/assets`. The window was seen on the
  Deck; on the Mac only its log lines were read. **Not checked:** typing a path by hand on either.
- **What was run on a Steam Deck** (SteamOS 3.9.7, Desktop Mode, Vulkan on "AMD Custom GPU 0932 (RADV
  VANGOGH)"), unattended, from logs and screenshots: a race at the defaults; `refresh_rate = display`, which
  found the screen's 90 pictures a second and held 90.0 with the game at 60.0 steps a second, after a short
  dip as the race began; the F4 settings with all of their rows; `aspect_ratio = 21:9` in a window;
  `internal_resolution_scale = 2` (a 2560x1440 picture). No error lines in any log.
- **What was run on a Mac** (Apple M3 Max, macOS 27, Vulkan over MoltenVK, a 120 Hz display), unattended,
  from logs and frame dumps: a race at the defaults; `refresh_rate = display`, which held 120.0 pictures a
  second with the game at 60.0 steps; 21:9 at 2560x1080; `internal_resolution_scale = 2`; the bundled app
  with game data inside it; `codesign --verify --deep --strict` on the app after a zip round-trip. No error
  lines in any log.
- macOS: `mac-build/build_app.sh` takes the version for `Info.plist` from `CMakeLists.txt` (it was fixed at
  1.1.10).
- **Not checked on the Deck or the Mac:** anything by eye in motion (smoothness, tearing: the Vulkan path
  presents without vsync), sound, a pad, the steering wheel, F11 and its saving, the HUD test switch, the F4
  settings on the Mac (no screenshot could be taken there). `daytona.exe --update` stays Windows-only.

## v1.1.13 — 2026-12-09 (pre-release, Windows only)

A third test build for Windows, a few hours after v1.1.12: small fixes found while using it, and a log
line that issue 12 needs. Checked on the same Windows PC as v1.1.12 by unattended runs, logs and window
captures; each item says what was and was not tested. There is still no Linux / Steam Deck or macOS build
of this version (those stay on v1.1.10), but for the first time since v1.1.10 the source was built for
Linux: it compiles unchanged and ran an autopilot race at 21:9 in WSL on a software renderer, with the
frame-rate mode holding the game at 60 steps a second. Not run on a Steam Deck or a Mac.

- **F11 is remembered at the next start (native renderer).** Going into or out of fullscreen with F11 only
  lasted until the game was closed, unless "Save to config" was pressed in the F4 settings afterwards. F11 now
  writes the `fullscreen` line of `daytona.ini` at once, and nothing else in the file. Checked on Windows: a
  windowed start, F11 in, F11 out, with the line and the rest of the file compared after each. Not run on
  Linux / Steam Deck or macOS; the emulated renderer (`--gpu_plugin=xenos`) is unchanged.
- **"Reset all to defaults" in the F4 settings also resets Frame rate, Aspect ratio and Internal
  resolution.** Those three rows are this port's own and were left as they were. The frame rate goes back to
  60 at once; the other two at the next start, as when they are picked by hand. SDK: a new hook,
  `SetSettingsOverlayResetHandler`. Checked on Windows from a capture before and after the button.
- **The log says how far a function key got (GitHub #12).** On Windows nothing was written between a key
  press and the settings bind, so a log could not show whether F4 ever arrived. The SDK's window loop now
  writes one line for the first key press of a run and one for each press of F1 to F12 ("reached the window
  loop", with whether it belonged to a window of the game), and a second when it reaches the key binds. No
  other key is named. Checked on Windows with F4 and F11.
- **Test switch, off by default: the moving parts of the HUD at the display's rate (`DT_HUD_BLEND=1`).**
  With `refresh_rate` above 60 the 3D scene moves at the display's rate but the HUD's moving parts (the cars
  on the traffic radar, the markers on the course map, the rev marker: about 20 small items in a race) still
  step 60 times a second. With the switch set, a 2D item that was already moving is placed part of the way
  from where it was a step ago, like the 3D scene. Items are matched by their place in the list of 2D
  positions, so text and anything standing still is never touched. Measured in an unattended race at 100
  pictures a second: 2,500 to 6,700 positions moved per 1,000 pictures, the HUD intact in captures, and 2
  steps in the run where a moving item may have been drawn slightly off for one picture. **Not looked at
  moving by anyone yet**, which is why it is a switch and not part of the setting.
- Developer switch: `DT_HUD_PROBE=1` logs how many 2D positions move from one game step to the next.

## v1.1.12 — 2026-12-09 (pre-release, Windows only)

A second test build on top of v1.1.11, for the same reason: so the new parts can be tried. Everything
below was checked on one Windows PC (RTX 3080, a 3440x1440 monitor at 100 Hz) by unattended runs, logs
and window captures, and looked at by eye; each item says what was and was not tested. There is no
Linux / Steam Deck or macOS build of this version: those stay on v1.1.10.

- **More than 60 pictures a second, at the game's normal speed (native renderer).** `[Display] refresh_rate`
  in `daytona.ini`, or "Frame rate" in the F4 settings (it takes effect at once, so the two can be compared
  while driving): `60` is the console's picture rate and the default; `display` draws as many pictures a
  second as the monitor shows (100 on a 100 Hz monitor, 120, 144 ...); a number from 61 to 480 asks for that
  many. The game itself still runs 60 steps a second: one picture is drawn per screen refresh, and each is
  placed where it belongs between two game steps, with every object of the 3D scene and the sky moved part of
  the way from one step to the next. Objects are matched from step to step by how the camera moved, a camera
  cut is not blended across, and when the PC cannot hold the rate the game catches up instead of slowing down.
  It costs half a step to a step of added delay (8 to 17 ms). **Limits:** the HUD and other 2D still move 60
  times a second; smoke or sparks that are not part of the 3D scene's list are not moved in between; a number
  above the monitor's own rate gains nothing. Until now this key was read and ignored (a faster refresh alone
  would have been a faster game). Checked on Windows / D3D12 at 100 pictures a second on a 100 Hz monitor
  (3440x1440, 2x internal resolution) in races and the attract loop, by logs, captures and by eye; not run on
  Linux / Steam Deck or macOS.
- **Tree textures no longer speckle and flicker (native renderer).** Where the layers of a tree overlap, the
  picture showed per-pixel noise that changed every frame. It was most visible on the close trees at the edges
  of a wide picture, and was there at 16:9 too. The game gives every polygon one depth value (the arcade
  board's draw-order key) and expects polygons with the same value to tie, so that the one drawn later wins;
  the graphics card does not hand that value back bit-exact across a polygon, so equal polygons fought pixel by
  pixel. The game's shaders now receive that depth un-interpolated. The change is in the shader recompiler and
  the shader blobs are regenerated from it. Checked on Windows / D3D12 in the attract loop and in a race, by
  captures and by eye; not yet run on Linux / Steam Deck or macOS, whose shaders come from the same change.
- **F11 out of fullscreen gives a real window.** With a window size as big as the monitor (`resolution =
  3440x1440` on a 3440x1440 screen), leaving fullscreen used to give a window whose inside covered the whole
  screen with its title bar off the top, so F11 seemed to do nothing. Such a window now keeps its shape and
  opens at four fifths of the largest size that fits the desktop, centred; a window that fits is left alone.
  The change is in the SDK's window code. Checked on Windows; not run on Linux or macOS.

## v1.1.11 — 2026-12-07 (pre-release, Windows only)

A test build, so the new parts can be tried by people who have the hardware:
a steering wheel with force feedback (issue #8, **not yet tried on a real
wheel**), the pad's Start+Select chord and the overlay's input logging (issue
#12), ultrawide, and one `daytona.exe` with no DLLs. Everything below was
checked on one Windows PC by unattended runs, window captures and logs; each
item says what was and was not tested. There is no Linux / Steam Deck or macOS
build of this version: those stay on v1.1.10 until it has been built and run
there.

- **Set-up window: the port takes your game itself** (added to v1.1.11 later the same day; a v1.1.11 zip built
  before it does not have it). Started with no game to play, `daytona.exe` now opens a
  set-up window instead of failing: add the XBLA package with a file picker, by dropping it on the window, by
  typing its path, or by putting it in a `gamedata\` folder next to the executable. A zip / 7z / rar file that
  holds the package is opened too (with Windows' own `tar.exe`), and a folder the package was already unpacked
  to is accepted. Install unpacks the game (162 files, about 230 MB) into `assets\` beside the executable (or
  `<folder>\game` with `--data_root`) and Play starts it in the same run; no Python and no `extract_game.bat`.
  "Play from where it is" copies nothing and writes the folder to `[Storage] game_path` in `daytona.ini`; if that
  folder later goes missing, the window opens and says so. Sources are recognised by content, and a
  `default.xex` other than the one the build was recompiled from is refused (its SHA-1 is baked in at configure
  time). The window also has the "Check for updates" page (the updater, below). Switches: `--daytona_setup` (open it even with a game
  in place), `--daytona_setup_source=<path>` (install from that path with no clicks, then play),
  `--daytona_setup_no_copy` (with the former: play it in place). It is the design the sibling ports use
  (`src/launcher/`), with the install step written for this game around `daytona --prepare`'s unpacker. Under
  the native renderer the port draws the window itself before the game exists (`dt_plume::PresentOverlayOnly`);
  with `--gpu_plugin=xenos` the SDK's presenter draws it. `extract_game.bat`, a hand-filled `assets\` and
  `daytona --prepare` work as before. Checked on one Windows PC by unattended runs with window captures and
  logs: no game; a zip by switch, from `gamedata\` with mouse clicks, into an `assets\` that held only the
  bundle's placeholder file, and with `--data_root` (the unpacked files compared equal to the Python
  extractor's); play in place and the remembered folder at the next start; a remembered folder that is gone;
  `--daytona_setup`; `--gpu_plugin=xenos`; `--prepare` twice; a normal start. Not checked: the file and folder
  pickers, drag and drop, pad navigation, Cancel during an install, a wrong-version executable, a full disk,
  Linux, macOS (not built there; the pickers and archive opening are
  Windows-only so far).
- **Ultrawide: a wider picture, not a stretched one** (native renderer). `aspect_ratio` under `[Graphics]` in
  `daytona.ini`: `16:9` (the default, as on the console), `21:9`, `32:9`, any `width:height`, or a number such as
  `2.37`. It takes effect at the next start. The game keeps a table of display modes and always picks 1920x1080;
  the port now hands it that mode with a wider width, so its own camera draws more of the track to the sides, and
  the frame target is widened to match (1664x720 at 21:9, times `internal_resolution_scale`). The HUD and the
  menus are authored for 16:9 and are moved to a 16:9 block in the middle of the screen. `DT_ASPECT=21:9`
  overrides the setting for one run. An existing `daytona.ini` does not have the key: pick a value in the
  settings overlay (F4) and save, or add the line by hand.
- **Settings overlay (F4): player settings first.** The Display section now has Window size, Aspect ratio and
  Internal resolution (720p up to 6x) as drop-down rows; all three apply at the next start, and "Save to config"
  writes them to their own `daytona.ini` keys (a key an older file lacks is added to its section). The
  SDK's Resolution row is gone: it also changed the game's own video mode, which has to stay 1280x720. The
  simple view no longer lists the plumbing rows (`window_width`, `window_height`, `fullscreen`,
  `overlay_scale`, `audio_maxqframes`, `ffmpeg_verbose`, `input_backend`, `guide_button`, `mnk_user_index`,
  `mnk_sensitivity`, `mnk_mouse_capture`, `hid_mappings_file`); they are still there with "Show advanced
  settings" on. The three rows left have plain names (Monitor, Mute audio, Keyboard as a controller), and
  `monitor` is now saved to `[Display] monitor`. SDK side: `SetSettingsOverlayHiddenCvars`,
  `SetSettingsOverlayAdvancedCvars`, `SetSettingsOverlayCvarLabels`, `SetSettingsOverlayDisplayRows`.
  Checked from captures of both views in a 1920x1080 window and a save made by a test switch
  (`DT_SAVE_INI=1` with `DT_SAVE_PICK=21:9,3`) on a file without the `aspect_ratio` key. Not checked: the
  drop-downs clicked by hand, `--gpu_plugin=xenos`, Linux, macOS.
- **Settings overlay: "N change(s) need a restart" no longer shows before anything was changed.** The count
  was of every restart-type setting that had been set since launch, and the ini sets several while the game
  starts (9 here). It is now the number of such settings whose value differs from the one the game started
  with, so it is empty at first, counts a change, and drops again when the value is put back (SDK
  `src/core/cvar.cpp`; the starting values are taken as the game launches, `src/ui/rex_app.cpp`). Checked
  from window captures: nothing at open, 1 after changing Monitor, nothing after changing it back. The SDK's
  unit test for this was updated but not run. Window size, Aspect ratio and Internal resolution are the
  port's own rows and are still not part of the count.
- **`aspect_ratio = auto`**: the shape of the game's window as it opens. Fullscreen that is the monitor, in a
  window it is the `resolution` window; 16:9 or narrower stays the game's own 16:9. Like every other value it
  is fixed at the start (F11 or a resize does not change it until the next start). The shipped default is
  still `16:9`.
- **Wide screens: the menus fill the width** (`src/dt_plume.cpp`, `FillWideSides`). The text and the buttons stay
  in the 16:9 block; the pieces that reach that block's edge are continued to the screen's edges as they are
  drawn. Rows of tiles (the checkered bars of the title and the Main Menu, Mission Select's blue and red rows)
  get more of the same tile. Panels that end at the block's edge (the title's white panel and colour bands,
  the Main Menu's orange panel, Mission Select's halves, the loading picture's checkered sides) get copies of
  themselves outward, every other one mirrored so the joins match. Nothing is stretched and no artwork is
  added to the port: the side pieces come from the game's own textures at run time. `DT_ASPECT_FILL=0` turns
  the fill off; `DT_ASPECT_FILL=smear` continues a panel's edge column instead of mirroring it.
- **Wide screens: the sky no longer has a gap.** The game places its sky panorama from the screen's width, and
  with a wider width part of the top left had no sky for about a second at a time. The panorama's four pieces
  are now placed so one of them always starts left of the screen (`src/dt_aspect.cpp`, the `sub_821E7E10` hook).
- **`[Display] vsync` now applies to the native renderer on Windows.** It used to reach the emulated renderer
  only, and the native one always presented with tearing allowed, which shows in fullscreen. With `vsync = true`
  (the default) the picture is presented without tearing and without waiting in the present call, so the game's
  speed is not tied to the monitor. `vsync = false` is the old behaviour. `DT_PLUME_VSYNC=0|1` overrides it for
  one run. Vulkan and Metal are unchanged.
- Tested (Windows, 2026-12-07, by unattended runs and window captures): `auto` picks 2.389 fullscreen on a
  3440x1440 monitor, 21:9 in a 2560x1080 window and 16:9 in a 1920x1080 window. The filled menus at 21:9 in a
  window and fullscreen at 3440x1440, scale 2: the seizure notice, logos, title, save notice, Main Menu, Extras,
  Help & Options, Arcade options, Circuit Select, Mission Select, the loading picture and a Beginner race (HUD
  unchanged, the ROLLING START banner crosses the whole width, no sky gap in 33 captures a second apart), all
  at 60 fps. 16:9 in a 1920x1080 window is unchanged through the same screens.
  A second pass the same day, from contact sheets of scripted tours: at 21:9 the Extras list, Challenge,
  Karaoke, the Multiplayer and Leaderboards "needs Xbox LIVE" pages, How to Play (first page), Controls,
  Settings, Racing Wheel, Credits, the Exit Game dialog and the Results / GAME OVER screen after a race; at
  32:9 the whole tour from the logos to a race. All filled to both edges, nothing stretched.
- Not tested: played by hand; Records, Save Data, Achievements, the later pages of How to Play and name entry
  (the scripted tours did not reach them); replays; split screen; the other courses; Linux / Steam Deck;
  macOS; `--gpu_plugin=xenos`.
  Whether the tearing was what looked like flicker on the trees in fullscreen is for a look by eye: window
  captures cannot show it.
- **Steering wheels and force feedback: built, NOT yet tried on a wheel** (issue #8). The game has the Xbox 360
  wheel support in it: when a pad reports itself as a wheel it reads steering, pedals and shifter of its own
  and drives six force-feedback effects through `XInputdFF*`. The port now answers both halves from SDL.
  - Input. A device SDL lists as a wheel (or one named by `device` under `[Wheel]`) becomes player 1's and is
    reported to the game as a wheel, so the game's own wheel code runs: steering, accelerator, brake, the
    paddles as the sequential shifter and, when its buttons are given in `buttons`, an H-pattern shifter. The
    wheel's buttons also work as pad buttons (menus, view change). The keyboard and a gamepad keep working
    beside it, and with no wheel nothing changes. `rotation` is the wheel's turn in degrees as set in its own
    software; the game makes its 270 degree lock out of it.
  - Force feedback. The game downloads six effects once (two constant forces, one a side, for scraping a wall
    or a car; friction on the grid; a centring spring with inertia for driving; a negative spring) and then
    only starts and stops them and sets one gain. Each becomes one SDL haptic effect on the steering axis; the
    game's "stop, start" every other frame is reduced to real changes; the gain times `force_feedback_strength`
    goes to the device's gain (or into the effects on a device without one). The device's own auto-centre is
    switched off while the game runs. A wheel without force feedback, or without one of the effect types,
    still steers: what it cannot play is skipped and named in the log (friction falls back to a damper).
  - Settings, `[Wheel]` in `daytona.ini`: `enabled` (false = leave a wheel alone), `rotation`,
    `force_feedback`, `force_feedback_strength` (percent, 0 to 400), `force_feedback_reverse`, `steering_axis`,
    `accelerator_axis`, `brake_axis`, `buttons`, `device`, `log`. The first five are also rows in the settings
    overlay (F4). An existing `daytona.ini` has no `[Wheel]` section: the defaults apply, and the overlay's
    "Save to config" adds it.
  - Where: SDK `src/input/sdl/sdl_wheel.cpp` (the wheel and its haptics), `src/kernel/xboxkrnl/xboxkrnl_hid.cpp`
    (the `XInputdFF*` calls, which were stubs), `include/rex/input/wheel.h`; port `src/dt_wheel.cpp` (the game's
    wheel reader, fed from the SDK). SDL's haptic subsystem is now compiled in; it is started only when a wheel
    is found. `DT_WHEEL_PROBE=1` runs all of it with no wheel plugged in and logs each force-feedback call
    beside the SDL effect it becomes (`=2` also drives); notes on the game's side are at the top of
    `src/dt_wheel_probe.cpp`.
  - Tested (Windows, 2026-12-07, unattended runs; the build PC has no wheel and no joystick SDL accepts): a
    normal `DT_AUTOPILOT=1` run is unchanged (no wheel lines in the log, a race at 60 fps, no errors). With
    `DT_WHEEL_PROBE=2` the game takes player 1 for a force-feedback wheel, races at 60 fps on the wheel
    reader, and the log shows its reset, the six effects with their SDL translations, the gain changes and the
    starts and stops (friction on the grid, spring and inertia driving, a constant force on contact).
    `enabled = false` leaves player 1 a gamepad; `force_feedback = false` reports a wheel without it and the
    game then sends no force-feedback calls.
  - NOT tested: everything that needs a device. No real wheel has been opened, read or pushed by this code:
    not the axis defaults (steering 0, accelerator 1, brake 2, Logitech's order; pedal direction is taken
    from the pedal's resting value), the button defaults, which paddle the game takes as "up", the H-pattern
    mapping, the SDL haptic calls themselves, the strength (the game asks for about a third of full force by
    default), the side a collision pushes to (`force_feedback_reverse` is there in case it is the wrong one),
    how the centring / negative spring pair feels, unplugging while playing, the new overlay rows (not looked
    at), Linux / Steam Deck, macOS (neither built with these changes). A wheel
    that shows up as an XInput pad gets input but no force feedback (SDL has no force-feedback path for
    those). Vibration through `XInputSetState` is separate and worked before.
- Test switches: `DT_AUTOPILOT=1` presses Start and A on a clock and then drives, so an unattended run reaches
  a race without the window being in front (`src/dt_autopilot.cpp`); `DT_AUTOPILOT=menus` first tours the Main
  Menu, Extras and Help & Options (the race starts 26 s later); `DT_AUTOPILOT=stop` brakes to a standstill on
  the track after 14 s of driving; `DT_AUTOPILOT_SCRIPT="38:Start 42:Start 46:A 50:A 54:Down 55:A 110:Drive"`
  (with `DT_AUTOPILOT=1`) takes the presses from a list instead, so a tour of other screens needs no rebuild;
  `DT_DUMP_IMAGE=<file>` writes the game's memory image at a chosen frame;
  `DT_ASPECT_LOG=1` names each caller of the game's 2D position converter.

- **Windows: the game is one file, `daytona.exe`.** The SDK runtime, both renderers and the C++ runtime are linked
  into it; `rexruntime.dll`, `rexgpu-plume.dll` and `rexgpu-xenos.dll` are gone from the bundle, and the Visual C++
  Redistributable is no longer needed. `--gpu_plugin=xenos` still selects the emulated renderer. This is asura's
  release format (`REXGLUE_STATIC_RUNTIME` in the SDK; here `DAYTONA_STATIC_RUNTIME`, on by default on Windows).
  The SDK pin moves to `unified/main`, which has it. One SDK change came with it: daytona defines some kernel
  calls of its own (the blades that have no dialog here, among others), which collided with the SDK's once both
  were in one link, so in the static runtime the SDK's kernel exports are weak and a game's own definition
  replaces them, as it did across the DLL boundary. Linux and macOS are unchanged (shared libraries).
- An update in place (`daytona.exe --update`) from v1.1.10 or earlier leaves the three old DLLs next to the exe.
  Nothing loads them; they can be deleted.
- `scripts/stage_release.ps1` stages and checks the one file (and refuses a build tree that still holds
  `rexruntime.dll`). Its shared body changed, so the zuma and gh copies need the same change before they are
  next used.
- Tested (Windows, 2026-12-07): `daytona.exe` imports only Windows DLLs; with no DLL beside it it boots, runs a
  Beginner race at 60 fps, opens the settings overlay (F4), quits on the held chord, and boots with
  `--gpu_plugin=xenos`. Not tested: `stage_release.ps1` end to end, `--update` into a one-file bundle.

- **The settings overlay has a real font and sizes itself to the window.** It drew ProggyTiny, a 10 px pixel font,
  stretched 1.5 times through a linear filter: soft at every size, and the same size on a 720p window and a 4K
  one. It now draws Roboto Medium (a Latin subset embedded in the executable, Apache-2.0), rasterised at the size
  it is shown at and picked from the window's height (15 px at 720 lines, 22 at 1080, 33 at 1440), and the
  dialog's layout scales with it. The child panes, combo lists and the "Quit game" box use the same font. The
  dialog also opens inside the window; before, its bottom bar could start off-screen. `overlay_scale` no longer
  has an effect on the settings dialog. This is the font and sizing rule of futari_recomp's overlay. It needs an
  SDK change (`SetSettingsOverlayFontPicker`, in `thirdparty/rexglue-sdk`), so the SDK pin moves with it.
- Tested (Windows, 2026-12-07): the overlay at 1280x720, 1920x1080 and 3200x1350 windows. Not tested: Linux /
  Steam Deck, macOS, `--gpu_plugin=xenos`.

- **Render above 720p.** `internal_resolution_scale` under `[Graphics]` in `daytona.ini` now applies to the native
  renderer: the game is drawn at 1280x720 times it (2 = 2560x1440, 3 = 3840x2160, up to 6) and scaled to the window
  as before. The default stays 1, the console's own 720p. A scale the graphics device cannot make a frame for steps
  down to one it can, and the log says so. `DT_PLUME_SCALE=<n>` overrides the ini for one run. RecompLauncher has it
  as "Render resolution". The picture is still 16:9: an ultrawide window gets bars at the sides, as before.
- Tested (Windows, D3D12, RTX 3080, 2026-12-07): scale 1, scale 2 from the ini and scale 3 from `DT_PLUME_SCALE`
  make 1280x720, 2560x1440 and 3840x2160 frames; menus and a Beginner race at scale 3 draw correctly and hold
  60 fps, with visibly sharper edges than scale 1. Not tested: the step-down on a device that refuses the size,
  scales 4 to 6, fullscreen, Vulkan (Linux / Steam Deck) and macOS.
- **Windows: Start+Select on a pad opens the settings overlay again, and holding it 3 s quits** (issue #12). From
  v1.1.8 to v1.1.10 the chord did nothing on Windows: `daytona.exe` and `rexruntime.dll` each carry their own copy
  of SDL, and the chord was watched on the copy that never receives an event. On Windows it is now read through the
  SDK's input system, once every 50 ms while the native renderer presents. Two consequences: the keyboard's Start
  and Back keys together (Return and Tab by default) make the same chord, and the chord is not read while
  `mnk_mouse_capture` is on (F4 still works). Linux and macOS keep the event watch, unchanged. With
  `--gpu_plugin=xenos` on Windows the chord still does nothing.
- Tested (Windows, 2026-12-07): Return+Tab held together opens and closes the overlay, and held for 3 s quits;
  F4, a click on "Save to config" and a click on "Quit game" then "Quit" work. Not tested: a real pad.

- **Windows: the updater (`daytona.exe --update`, or "Check for updates" in the set-up window).** The set-up
  window's Updates page asks GitHub for the newest release and, when there is one, offers to download the Windows
  zip, check its SHA-256 and replace the program files next to `daytona.exe` (files in use are moved aside as
  `<name>.old` and removed at the next start; if any file cannot be replaced, everything goes back), then
  "Restart now" starts the new program. `daytona.ini`, the game files and the saved games are not touched. Never
  automatic: nothing is asked of the network unless you open that page. `--update` opens the window straight on
  that page and checks at once; with a game in place the page also has Play. (The first v1.1.11 zip did the same
  with plain message boxes; those are now only the fallback when the window cannot be shown.) The code is
  `src/update/self_update.*`, shared with the sibling ports (it names no game); on other platforms the page says
  update checks are not available.
- A release must carry the bundle's `.zip.sha256` beside the zip (`scripts/stage_release.ps1` already writes it; v1.1.10 and earlier were published without it), or the page only offers to open the release page.
- Tested: the check against GitHub ("You are up to date"); and, against a local stand-in for GitHub serving a
  "v1.1.12" bundle (the module's `RECOMP_UPDATE_TEST_URL` hook), the whole chain by mouse clicks: found,
  downloaded, checksum checked, program files replaced, `daytona.ini` kept, Restart now, the new program in the
  game, the `.old` files gone by the start after. Not tested: a download from GitHub itself, a failed or
  cancelled download, the message-box fallback after this change.
- **The log now says how far an F4 press or the Start+Select chord got** (issue #12). Until now nothing between a
  key press and the settings overlay wrote to the log, so a report that neither opens it could not be diagnosed.
  New lines, all at the default log level, on every platform: the settings bind firing, the overlay opening or
  closing, and each Start+Select chord. On Linux and macOS also: the first key press and every F4 press SDL
  delivers (with the window it went to), the first pad button, the first Start and the first Back. On Windows
  instead: the first button read through the SDK's input system. Which keys are pressed is not logged, only F4.
  Tested on Windows (2026-12-07): the bind, overlay and chord lines print. The Linux and macOS lines have not
  been run.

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
