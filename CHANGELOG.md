# Changelog

Versions are per-repo; each release is a tag with a GitHub Release, and from
v1.1.4 on the per-OS bundles are attached to it (earlier bundles went only to a
private download share). The `v1.1.x` line is the native-renderer port; `v1.0.x`
was the stock SDK-renderer port it grew out of. See [PORTS.md](PORTS.md) for the
per-platform build and packaging notes.

## v1.3.8 — 2027-01-02

Windows, Steam Deck / Linux and macOS.

**New**

- **On Windows a start that waits for GitHub says so.** While the game waits for the answer whether a newer version is out, a
  notice at the bottom right says "Checking for updates...", in the text size you chose for the menu. It comes only when the
  answer takes longer than about half a second; a quicker one shows nothing. Until now the window was plain black for up to
  3 seconds.

**Changed**

- While the start waits, the window has the dark background of the set-up window. It turns black when the game starts.
- For those who build it or list it: the `ports_menu` library is newer (`191e825`). A `.recomp.json` at the root says what the
  project is, in the open format that lists of recompilation projects read.

**Fixed**

- **On macOS the first pictures of a start are black.** They were flat magenta for a fraction of a second.

## v1.3.7 — 2027-01-02

Windows, Steam Deck / Linux and macOS.

**New**

- **The game looks for a newer version at every start.** It asks GitHub once and gives up after 3 seconds at most; without a
  network, or when nothing newer is out, it just starts.
  - On Windows the start waits for the answer, and when there is a newer version the game asks before it starts: "Yes,
    update", "Not now" or "Skip this version". After a yes it downloads and installs the new version and starts it by itself.
    "Not now" asks again at the next start. A skipped version is not asked about again, a newer one is.
  - On a Steam Deck, other Linux systems and macOS nothing waits and nothing is installed. A line in the game says for ten
    seconds that a newer version is out; the Updates page says where to get it.
  - Nothing is installed without a yes. The question carries the game's name and version, and nothing about you or your PC;
    GitHub sees your internet address, as with any web page.
- **The check can be switched off:** "Check at every start" on the Updates page of the F4 settings, or
  `check_at_start = false` under `[Updates]` in `daytona.ini`. The game then asks GitHub only when you press "Check for
  updates" or "Check now", or start it with `--update`, as before. `skip_version` there holds the version you skipped.
- **The version before is kept after an update on Windows,** in a folder `previous version` beside `daytona.exe`, if that can
  be done. Until now it was gone once the new one had started. It is always one version, and never your game files, saved
  games or `daytona.ini`. To go back you copy its files by hand: `RUN.txt` and the README have the steps.

**Changed**

- `RUN.txt` and the README no longer say that nothing is asked of the network unless you press a button. They say what is asked
  at a start, and how to switch it off.
- Started by RecompLauncher the game does not ask, because the launcher updates it. Nor does a run with a test switch that is
  for runs nobody watches, `RECOMP_NO_BOXES` or `DT_QUIT_AFTER` for one; the log says why.

**Fixed**

- **After "Remove" on the last file in the set-up window the cursor no longer goes to "Install",** where another press began
  that. It goes to the file before, or to "Add a file...".
- **Setting a keyboard key back to its default cannot put one key on two rows any more.**
- **Escape can be given to a control:** on a row that waits for a key, hold it for a second. A short press still cancels.
- The outline of the chosen settings row is whole at the page's edges, and the buttons of the set-up window are no longer cut
  for one picture after an update has replaced the files.
- For those who build it: the updater, the file dialog, the reader for archives and SHA-1 come from the `ports_menu` library now
  (`PMENU_BUILD_FILES`, which `CMakeLists.txt` switches on); `src/update/` is gone. The updater works as before. The SDK is
  nine changes newer. `DT_UPDATE_AT_START=1` with a stand-in for GitHub makes an unattended run ask at its start
  ([BUILDING.md](BUILDING.md)).

## v1.3.6 — 2027-01-02

Windows, Steam Deck / Linux and macOS.

**Changed**

- **The set-up window is now the one the sibling ports share.** It looks as before, with the same pages and, but for one
  sentence, the same words. What is new in it is below. The settings menu and the game are as they were.
- **The Updates page has "Back" while GitHub is being asked,** and "Play" when your game is there. Until now there was no
  button until the answer came, which can take half a minute without a network. An answer that comes later waits on the page.
- The Updates page says that an update replaces `daytona.exe` "and the files that came with it". It said "and the text files
  beside it".

**Fixed**

- **"Add more files" after the first set-up leads to a page with "Play".** When the game was not there at the start, that
  page had none, and the way back to the game was a new start.
- **"Play" keeps to the folder you chose.** After "Play from where it is", adding something that held no game made "Play"
  go back to the folder the program had started with.
- **With a pad or the keyboard the list of files can be entered again after its last "Remove".** The cursor left it at once
  every time.
- **No page offers "Play" once an update has replaced the program's files.** Only the Updates page knew it.
- **The set-up window answers also when new work for it keeps coming in,** and it always gets its short rest between two
  pictures; now and then the next one was asked for too early.
- On macOS, closing the window or pressing Cmd+Q no longer hangs when new work for the window keeps coming in.
- For those who build it: the SDK is seven changes newer, and the `ports_menu` library brings the set-up window's pages
  (`PMENU_REXGLUE_SETUP`, which `CMakeLists.txt` switches on).

## v1.3.5 — 2027-01-02

Windows, Steam Deck / Linux and macOS.

**New**

- **The macOS version is back.** Every release has a file for macOS again; v1.3.4 got one some hours after the other two. It
  needs macOS 26.4 or newer and Apple Silicon, and the app now states that (v1.3.4's stated macOS 13). `RUN.txt` says what is
  different on a Mac: no message when a game file is damaged or a folder cannot be written to, a picture that may tear, and
  updates you put in place yourself.
- **A folder that cannot be written, or a drive with too little room, is said before your game is unpacked.** Both the set-up
  window and `--prepare` (what RecompLauncher uses) look first, name the folder, and leave everything as it was. The window
  knew about the room already; a folder it may not write to was told in the system's own words, and `--prepare` stopped
  part of the way.

**Fixed**

- **The set-up window no longer stops answering on some PCs.** Where one picture of it took 16 milliseconds or longer to
  draw and show (a graphics driver that makes every picture wait for a 60 Hz screen, a slow or busy PC), the window took no
  click and no key and Windows called it "not responding". It now gives the window a turn at its own events between two
  pictures.
- **The set-up window no longer uses more and more memory while it is open.** It kept what it had drawn each picture with
  until the game started: about 25 MB for every second, some 3 GB after two minutes. Left open long enough it could use up
  the PC's memory.
- **After the last "Remove" in the set-up window the cursor goes to a button.** With a pad or the keyboard no button had it
  until you pressed a direction.
- **Taking an old `gpu_plugin = xenos` line out of `daytona.ini` leaves the ends of all other lines as they are.** A file with
  both kinds, Windows' and Linux', came out with one kind.
- **When the folder you chose to play from is gone and the installed copy is damaged, the set-up window says so.** "Play the
  installed copy" was missing without a reason. For files you changed yourself the window now names the way through,
  `DT_ANY_GAME_FILES=1`, as the message box does.
- **A damaged game that you put right yourself while the set-up window is open gets its "Play" back** when you return to the
  window. It had to be opened again before.
- **When the game's disc read error ends the program, a song that is being copied or imported is cancelled first.** It could
  leave an unfinished file in the music folder.
- **The set-up window refuses a game folder also when it may not open the folder of the songs,** with "Play from where it is"
  and when the folder is the port's own. It looked at the other data files only.
- **`--prepare` does not call a `default.xex` damaged that it cannot read at the moment,** for one because another program has
  it open.
- For those who build it: `build.ps1` no longer sets the build folder up afresh every second time, which also lost options
  set by hand, such as `-DDT_EMULATED_GPU=ON`.
- For launchers: the words for exit code 24 in `recomplauncher.json` name another program that uses the file as a cause too.

**Changed**

- **Your own songs come out as loud as the game's own music.** A song is now levelled by how loud it sounds (ITU-R BS.1770,
  to -11.7 LUFS, the mean of the game's eight race songs), no longer by its signal level alone. Songs with much bass or with
  sharp peaks were up to several dB too quiet before; now a limiter holds the peaks back by up to 6 dB so that the rest can
  come up. A song that is louder than the game's music is brought down, a quiet one is raised by 12 dB at the most, as before.
  - Songs in the `music` folder get the new level by themselves: the first start of this version converts them once more.
  - **Songs from a Dreamcast or Saturn disc keep their old level until you import the disc again** (F4, Sound, "Music", not
    during a race). A copy of such a song that the import once put in the `music` folder is brought up to date with it.
  - A ready-made `.adx` still plays as it is.

## v1.3.4 — 2026-12-31

**New**

- **On a Steam Deck and other Linux systems a missing or damaged game file is said on the screen.** The program just ended
  before, and in Gaming Mode nothing told why. The set-up window opens instead, names the file and says what to do. From
  there you can add your game again; "Quit", or B on a pad, ends the program with code 23 as before. The window has no "Play"
  until the game's files are whole again, and a file or folder dropped on the page goes onto the list, as with "Add your game
  files". Without a window, as for a launcher or a script that sets `RECOMP_NO_BOXES`, nothing changes.
- **A damaged `default.xex` is named before the start,** like the game's other files, with the same message, the same exit
  code (23) and the same way through, `DT_ANY_GAME_FILES=1` at every start. Until now such a start could end without a word.
- **The game's own disc read error has a message on Windows, and ends the program with exit code 24.** It used to end
  without a word. When the PC refused to open or read a file in the last seconds, the message names it. Closing the game's
  window while the message is up ends the program with code 24 too. On Linux there is no
  message; the log names the file when it is known, and the code is the same. Do not expect to see it often: with a file that
  may not be read this game mostly goes on, or waits, and reports no error at all.

**Fixed**

- **The set-up window refuses a damaged game folder,** as v1.3.3 did for a package: when it copies the folder, when you
  choose "Play from where it is", and when you add the folder that is installed already. It names the file, and what is there
  stays as it is. Until now the window said that the game was ready, and the next start ended with code 23.
- **A folder that cannot be read whole is not installed any more.** A file whose reading broke off came out short, and a
  subfolder without permission was left out without a word. The window now says what could not be read.
- **The set-up window refuses a game folder when it may not read one of the game's data files or their folders,** also with
  "Play from where it is" and when the folder is the port's own. It says which one. It called such a folder ready to play.
- **A game unpacked right on a drive can be added also when Windows calls the recycle bin there "$Recycle.Bin".** Only the
  spelling "$RECYCLE.BIN" was left out.
- **Replacing a save is safer.** The old save is moved aside first and deleted once the folder for the new one is there. If
  that folder cannot be made, or the program ends before it is, the old save comes back. When another program keeps a file of
  it from being deleted, no other file of the old save is deleted either. Two things are as before: a program or PC that
  stops while the new save is being written can lose both, and where the old save cannot be moved but can be deleted, it is
  deleted first.
- **A pad's rumble has the time to stop when the program ends.** The stop has been sent since v1.3.2, but some pads,
  PlayStation and Switch ones among them, get it a moment later, when the program could be gone. The end now waits for it,
  0.12 seconds, and only when a pad rumbled in the last second.
- **On Linux a file that is opened for reading and writing can be read as well.** No fault in this game is known to come
  from it.
- **When the graphics card refuses memory for a picture,** the settings menu leaves out what needed it, and the game's
  brightness curve is sent again with a later picture. The game could crash there, or go on without the curve until the game
  changed it.
- **On Windows the set-up window opened with `--daytona_setup` has no "Play" for a damaged game.** It says that the game is
  damaged instead. Until now the button was there, and it ended the program with the message about the damaged file.
- **After an update that could not be installed the cursor is on "Back".** With a pad or the keyboard no button had it until
  you pressed a direction.
- **Words in `daytona.ini` may have capital letters everywhere.** `stick_speed = Faster`, for one, was refused.
- **An unknown word for `anisotropic_filtering` or `refresh_rate` is named,** at the start and in the log, as other lines of
  `daytona.ini` that are not understood. What is used in its place is as before: 4x, and 60 pictures a second.
- **A `log_max_file_size_mb` above 100 means 100,** and the log says so. Until now the size stayed at 5 without a word. Your
  `daytona.ini` is not changed.
- **`DT_PLUME=0` in the environment no longer leaves the window black.** That old test switch turned the only renderer off. It
  is ignored now, with a line in the log.
- **`THIRD-PARTY-NOTICES.txt` has the right licence texts.** xxHash stood there with the text of its command line tool, which
  is not in this program. Three parts were not named at all: yuv2rgb (inside SDL3), one function from VIXL, and AMD's D3D12
  Memory Allocator.

**Changed**

- **The notices look like the settings menu:** the line of keys at the start, an unlocked achievement and the menu's own
  messages have its dark box and thin blue line. The line of keys is as long on the screen as before, ten seconds.
- **The menu, the notices and the set-up window have another font,** Noto Sans in place of Roboto. The letters are as large as
  before.
- **The set-up window has the look of the settings menu,** and its size follows "Menu text size" as the text does. Its buttons
  always stay in sight: a page that is too long scrolls above them. A long path in the list is shortened in the middle, so
  that its "Remove" button stays there, and the sentence that RecompLauncher does the updates is shown whole, under the
  buttons. The pages and what they do are as before.
- **"Menu text size" (F4, Debug) has two smaller sizes, Tiny and Small,** below Normal. Large is as before. Larger is gone: a
  `daytona.ini` that says `larger` gets Large, and the line stays as it is until you pick another size. With Tiny and Small
  the rows of the menu are lower too, and a notice is as wide as its text size asks for.
- **The list of achievements (F7) shows each one's picture,** dimmed while it is locked, and a box with a green tick in place
  of `[x]`.
- The help of "Menu text size" says what it is for: this menu, the notices and the set-up window. The comment in a new
  `daytona.ini` says the same.
- **The old settings screen is gone.** `settings_menu = old` under `[Display]` brought back the one of v1.2.16 for a while.
  The line does nothing any more and may stay in your `daytona.ini`: F4 opens the menu, and one line in the log says so. All
  your other settings stay as they are. `menu_pauses_game`, which only that screen had, went with it.
- **The released program has only its own renderer.** The emulated one, which `--gpu_plugin=xenos` switched to, is not in it
  any more. A shortcut or command that still has that switch starts the game all the same, with its own renderer, and one
  line in the log says so; the switch can be left out. A line `gpu_plugin = xenos`, which versions up to v1.2.12 could leave
  in `daytona.ini`, does no harm: it is taken out and the game starts. The program is smaller by that.
- For those who build it: the emulated renderer is still there as the reference for pictures, in a build configured with
  `-DDT_EMULATED_GPU=ON`; both stage scripts refuse such a build. With it there is no settings screen, no achievements list
  and no unlock notice any more: F4 and F7 do nothing, the settings are what `daytona.ini` says, and an unlock is still
  written to the log and the save folder. The test switches of the old screen are gone: `DT_SAVE_INI`,
  `DT_SAVE_PICK`, `DT_DISPLAY_SIZE` and all of `DT_FREEZE` but `DT_FREEZE_LOG`.
- **A game with another `default.xex` than the one this port is made for does not start any more,** also one you changed
  yourself. Until now it was let through when the game was unpacked by hand, with `extract_game.py`, by `--prepare` before
  v1.3.3, or in the Linux set-up window before v1.3.3. If yours is refused and ran before, start it with
  `DT_ANY_GAME_FILES=1` in the environment, at every start.
- **Windows message boxes are titled "Daytona USA".** The ones for a start that fails and for a damaged game file said
  "ReXGlue", the name of the SDK.
- **The texts say that `DT_ANY_GAME_FILES=1` is needed at every start** of a game with a file you changed yourself, not only
  when the game is added.
- For launchers: `recomplauncher.json` has words for exit code 24.
- For those who build it: another file with a newer date put in the place of `assets/default.xex` is noticed by the next
  build, which stops; and the game code has to be generated again for this version's SDK.

## v1.3.3 — 2026-12-30

**New**

- **A data file of the game that is missing or damaged is named before the start.** Until now the game stood still on
  its first screen or crashed. The message says how to unpack the game again. A file of another size, as one you changed
  yourself mostly has, is let through with a line in the log. One of the original's size, or one that looks like the
  original cut short, is refused, and the message names the way through. Settings and saves stay. The songs are not
  looked at, nor is `default.xex` at a start.
- **The menu says when the graphics card cannot do the antialiasing that is chosen.** A row "Antialiasing now" under it then
  names what is in use; until now only the log did.

**Fixed**

- **Above 60 pictures a second nothing of what the game loads at its start is lost any more.** In network races that
  was the black marker that could cover the other car for the whole race. When a picture came late in the first
  seconds, two game steps ran for one picture, and what the first of them loaded was never taken in. It was so since
  rates above 60 came in (v1.2.0 and its test versions); at 60, the default, it could not happen.
- **Network play: a packet that could end the other's game is dropped,** and a join that somebody records and sends again
  puts no false "Guest" into the lobby before the host's game is started anew. It stays for your home network only, among
  people you trust: nothing is encrypted, and somebody on the same network can still pretend to be a player or end a race.
- **On Windows a wheel's endless force is sent to DirectInput as endless.** Until now it was sent as one of 71.6 minutes,
  a length that a wheel's driver may cut short.
- **A package that is damaged inside is refused,** in the set-up window and by `--prepare`, with the name of the file, and
  what is there stays as it is. It was unpacked and called ready to play.
- **`--prepare` knows the game's `default.xex`:** it refuses a package with another one, and unpacks again when the one
  that is unpacked is not the game's. `DT_ANY_GAME_FILES=1` leaves it as it is.
- **The Linux version's set-up window refuses another version of the game,** as the one on Windows does. It took any
  until now, though its text said otherwise.
- **A start that fails, and the game's disc read error, end the program for good too,** and quickly, as closing the window
  has since v1.3.2. A start that fails after "Play" in the set-up window ends with code 1.
- **The description of an achievement is shown whole at the larger text sizes.** Its second line was cut off, for one at
  1920x1080 with "Larger".

**Changed**

- **Unpacking again, in the set-up window or by `--prepare`, keeps the game files that it replaces,** in a folder
  `game.before` beside the new ones (about 230 MB; you can delete it once the game runs). They used to be deleted. When a
  file cannot be moved everything goes back to its place, and the message gives the reason.
- **The line of keys at the start has the text size of the settings menu,** as the menu's own notices have ("Achievement
  unlocked", "Song chosen"), and follows "Menu text size". On a Steam Deck it is a little smaller than before; "Large" or
  "Larger" under F4, Debug, "Menu text size" makes it bigger. The set-up window has that size too, normal at a first start.

## v1.3.2 — 2026-12-28

- **Experimental, and off by default: local network play. Race another PC or Steam Deck on your home network** from the
  game's own Multiplayer menu. F4, Network play switches it on; [docs/NETWORK.md](docs/NETWORK.md) says how. Both
  need the same version, and such a race has no pause. By script: whole races of two between two copies on one PC and
  between a Windows PC and a Steam Deck on Wi-Fi. **Nobody has played it by hand yet: testers are wanted.** More than two
  players, weak Wi-Fi and a PC that cannot hold 60 were not tried. In some races a black marker can cover the other car
  for the whole race; the cause is not known yet. Nothing is encrypted: it is for your home network only, among people
  you trust. Do not use it on a public or shared network, and do not open ports in the router.
- **Above 60 pictures a second the scenery moves evenly again after a late picture.** One picture that came late, which
  nearly every session has in its first second, left all the pictures between two game steps slightly out of place until
  the rate was changed or the game ended: the road and the scenery moved unevenly although the frame rate was right. It
  was so since v1.2.0, the first version with rates above 60. Measured by script at 90 and 120 on a PC and at 90 on a
  Steam Deck. Not judged by eye, and not tried on a real 120 Hz screen.
- **Above 60: a screen's work at the end of a step is done once a step, not once a picture.** Only the multiplayer lobby
  is known to need it (its players blinked and its clock ran fast), but the change counts for every screen.
- **Closing the game always ends it.** The program could go on without a window: for good, or for up to ten seconds on a
  busy PC. On Windows the last step of a close ran the graphics driver's own exit code and waited for it, and for driver
  threads that got no turn. Now it waits for neither, and a close that is not done after 6 seconds is ended with a line in
  the log that says where it stood. This counts for closing the window, for Quit and for "Exit Game"
  in the game's own menu. A pad's rumble is stopped as well now, as a wheel's forces were before. By script, with hangs
  made on purpose. The hang itself was seen once, in rally_recomp; what caused it that day is not known.
- **On Windows nothing of Direct3D is loaded any more before the check for a too long path** (exit code 21, v1.3.1).
  Windows loaded `d3d12.dll` and `dxgi.dll` with the program, before any code of it; now they come in at their first use.
  By the list of loaded DLLs no graphics driver was there at that moment before either. On a PC without Direct3D 12 a
  message says so, exit code 22; Windows itself said it before. By script on Windows, with a path length and a missing DLL
  that were pretended. **Not checked:** a real path of that length, a PC without Direct3D 12.
- **Settings menu: a list of the choices, and a way back for the mouse.** A, Enter or a click on a row with several
  choices, such as "Window size", opens the list of them, where it used to take the next one. Left and right step as
  before. The right mouse button goes one step back, where it used to take the choice before, and a page inside a page has
  "< Back" in its head line.
- **The settings menu's normal text is a little smaller:** 15 pixels high in a 720-line window (it was 18), 16 on a Steam
  Deck (18), 23 at 1080 lines (27), 30 at 1440 (33) and 45 at 2160 (50). "Large" and "Larger" ("Menu text size", Debug
  page) are what they were.
- **The line at the foot of the settings menu:** a message too long for it, as with a very long song name, has "..." in its
  middle and keeps its end, and at the larger text sizes the key hints no longer run into the version. **Not checked:** on
  a Steam Deck.
- **"Antialiasing" on the Display page: smooth edges in the 3D picture.** Off (as before), 2x, 4x (as on the console) or
  8x; it changes at once and is `[Graphics] antialiasing` in `daytona.ini`. It smooths outlines: cars, walls, poles, and
  the course map. Trees, fences, the road's texture, the rest of the HUD and the menus stay as they are. More than the
  graphics card can do becomes the next lower one, which only the log says. By script on Windows with an NVIDIA card, on
  all three courses, and on a Steam Deck in Gaming Mode at 1280x800 and 90 pictures a second, with "Internal resolution"
  at 1x: 2x and 4x keep the pace but for short dips (86 at the least, Off 87), 8x falls to 75 at times. At 2x internal
  resolution a Deck does not hold 90 even with Off (86 on average), and 4x takes it to 77. **Not checked:** an AMD or
  Intel card in a PC, replays, split screen, by hand.
- **The road, the walls and the kerbs are calmer in the distance.** The game brings smaller copies of its textures for
  what is far away ("mip levels"), and the native renderer drew every texture at full size. It now uses them as the game
  asks for them, as rally_recomp does. "Texture filtering" (Debug page) has more to work with: at "Game" the lines of the
  road get softer far away, at 16x they stay sharp. Seen in pictures by script on Windows, with no difference in speed,
  and on a Steam Deck. `DT_PLUME_NO_MIPS=1` gives the picture as it was.
- **"Console colours" (Debug page) changes the picture at once,** not at the next start. It stays off unless you turn it on.
- The settings menu says more about "Internal resolution", "HUD position" and "Console colours".
- `internal_resolution_scale = 7` or `8` in `daytona.ini` is shown as 6x in the settings menu, which is what is drawn.
- **Sound > "Music":** the star of a song that plays from the next start stands before its name, so a long name no longer
  pushes it out of the row.
- For builders: `build.ps1` starts a build folder over when a configure that failed half-way left it without its options
  (`-O3 -DNDEBUG`). What was built there worked, but slowly, and with a message box at every failed assertion.

## v1.3.1 — 2026-12-27

- **The update to this version, tried against GitHub itself.** After the release, on Windows, from the published v1.2.16
  and v1.3.0: the game found v1.3.1, and that version's own updater code downloaded, checked and installed it and started
  the new game. Settings, saves and songs were kept, and going back by unzipping the old version worked. By a script;
  not by hand: the button "Download and install" itself was not pressed.
- **Mirror Mode on a picture that is not 16:9: a piece of the sky is no longer black.** The game mirrors the sky there, and
  the port placed it as in the usual mode, so the right of the screen had none for part of a lap. By script on Windows
  at 16:10, 21:9 and 32:9, on all three courses; 16:9 never had it.
- **Circuit Select at 16:10 (a Steam Deck's screen): the frame that blinks round BEGINNER or EXPERT is no longer cut** at
  the screen's edge. The outer two courses stand 17 pixels of 1920 closer to the middle there; at 16:9 and wider nothing
  is different. Seen in pictures by script on Windows, not on a Deck.
- **Fixed on the Steam Deck / Linux: a start that stood still without a picture while the machine was very busy.** With
  every core of a Deck busy it was between a quarter and a third of the starts. A new thread of the game could miss the
  call to start and then slept for good; that code was there from the first version. By script on a Deck, with eight busy
  programs beside it: 12 of 40 starts stood before the fix, none of 40 after it. Windows does not have this fault.
  The starts without a picture seen earlier in WSL under a heavy load most likely have the same cause; that was not tried
  again. A rarer form, where the game went on but its pictures stayed empty, was not caught at work and is not explained;
  it did not come up in those 40 starts.
- **More than one button for a gear, or for any other action of a steering wheel.** Asked for by the owner of a
  Thrustmaster T300RS with a TH8A shifter, to be forgiven a wrong shift: with the places 1 and 3 both on gear 1, either
  gives it. F4 > Controls > Steering wheel > Pedals and buttons > "Wheel buttons" looks as before; when a new button is
  pressed for a row that has one, it now asks whether to add it, to replace the old one or to leave it, where it used to
  replace it without a word. Four at most. One of several goes when it is pressed again for its row; X takes all away, as
  before. In `daytona.ini` the name is simply there more than once in `[Wheel] buttons`: `gear1:12 gear1:14`. The old
  settings screen shows all of them, and "Assign" there replaces them.
  The gear is in while any of its buttons is held; between two places of one gear the game gets neutral for as long as the
  shifter itself is between them, and not at all if they overlap. With two different gears held at once the lower one
  counts, as before; so it does when a line written by hand has one button on two gears, which the page and the log say.
  The page and the wheel log name the button that gave the gear.
  Two buttons on "Shift up" are one as well: pressing the second while the first is held is no second shift.
  A line with each name once means what it did. **Going back to v1.3.0 or v1.2.16:** they take the last button of a
  repeated name only, and once a button is changed in their settings that one is all that is left in the line.
  Checked by script with a stand-in wheel and shifter, on Windows also in a race with the manual gearbox, and in the
  Linux build. **Not checked:** a real shifter.
- **Your own songs, chosen in the game.** F4 > Sound > "Music": choose a course, or one of the places behind "More songs",
  then a song from your folders (`.mp3`, `.ogg`, `.flac`, `.wav`, `.adx`), any song of an imported disc, or the game's
  own. It plays from the next start. The song is copied into the `music` folder under the name of its place, so the page
  and the folder are one thing; the original is not touched. A song that cannot be read is refused with the reason, and
  before a song of yours in the `music` folder makes room the page asks; a file you put there yourself is not deleted but
  moved to `music/replaced`. With two files for one place it says
  which one plays. File names only, no path, go into the log and into the note the page keeps in the folder
  (`chosen in the menu.txt`). Nothing of this is in `daytona.ini`.
  Checked by script on Windows: every state of the page with a pad's buttons, a song of each kind chosen there and found in
  the game's sound (the three courses and course select), songs that are no songs, a file gone before it was
  chosen, a music folder that cannot be written to, a copy stopped half way and a game quit during one. Tried in the Linux
  build in WSL. **Not checked:** by hand; on a Steam Deck; by ear; the other places were not reached by a script.
- **The music of the Dreamcast and Saturn versions, imported in the game.** F4 > Sound > "Music": a
  list of folders and disc images (`.chd`, `.cue`, `.gdi`) to pick from with a pad, the keyboard or the mouse, no window
  of another program: made for a Steam Deck's Gaming Mode as well. The import is the one `--import_music` does, on a thread
  of its own behind the game: the game and its sound go on, the import goes on with the menu closed, "Stop" and quitting
  the game end it, and every song it wrote by then is whole. A page says what came of it, or why the image was refused.
  Once a disc is imported, "Play the songs of" on the same page chooses whose songs the three courses play from the next
  start: the game's own, an imported disc's, or what is in the `music` folder. That is `[Audio] course_songs` (`auto`, `game`, or a folder of `music/imported`); no
  file in the `music` folder is copied, replaced or deleted for it, and your own song for a course always goes first.
  Songs the command put into `music` are known by their content and give way to what is chosen here. For a disc the port
  does not know, `course_songs.txt` beside its songs says which are the courses'. The list writes nothing, and a folder
  that does not answer (a sleeping drive, a share that is gone) does not hold it: after a second it offers the way back
  and the drives, and the next opening of the list does not start there. The folder used last is remembered in
  `cache/music`, not in `daytona.ini`.
  Checked by script on Windows: both known discs from their images and forged ones made of test tones, every state of the
  page, refusals (damaged, empty, without audio, gone since the list was read), stopping half way and quitting (by the
  menu's way, the game's own Exit Game, and "Quit and update"), a folder of odd names, links that go round in circles, and
  the forged disc's beginner song found in the game's sound in a race.
  A race with an import running came at 2500 ms per 300 pictures, as without. **Not checked:** by hand; with a real pad;
  on a Steam Deck; a real network share that stalls (a stand-in was: a folder made not to answer). File names in letters
  the menu's font does not have show as "?", with the number of them where nothing else is left, and size and date.
- **The `music` folder is there from the first start**, with a short note in it: the names a song can have, and where the
  import is. A folder that is there already is never touched, whatever is or is not in it. Checked by script on Windows.
- **`.ogg` (Vorbis) and `.flac` songs in the `music` folder, and `.mp3` on the Steam Deck / Linux as on Windows.** Read by
  three small decoders that are now in the port (dr_mp3, dr_flac and stb_vorbis, `thirdparty/audio_decoders`). MP3 no
  longer goes through FFmpeg on Windows: one decoder on every system. What a file says of itself is not trusted: no
  decoder gets more than 32 MB of its own, ten minutes are the most that is read, a song at 88.2 kHz or more is brought
  down to 44.1 or 48 kHz as it is read (`.wav` too, for the memory it would take), and a file that is damaged, cut short
  or not what its name says costs a line in the log and the game plays its own song. Checked with test tones made with
  FLAC 1.4.3 and VLC: `.flac` gives the original samples exactly, `.mp3` and `.ogg` within what the formats lose; about
  6,200 files damaged at random or forged on purpose, with the memory checks of LLVM's sanitizers on, without a fault. A
  song of each kind was found in the game's sound in a race on Windows, and read by the Linux build in WSL, as was the
  import from the settings menu.
- [docs/MUSIC.md](docs/MUSIC.md) says where the song `extra` plays: in a race started with the D-pad held to the right.
- **Started by RecompLauncher, the game leaves updates to the launcher.** One of our own behind its back left the launcher
  with a wrong version number. The Updates page, the old settings screen and the set-up window say so, and `--update`
  does nothing. How it is recognised: the variable `RECOMPLAUNCHER=1`, which the launcher sets.
- **"Skip Easy Setup" on Windows uses the launcher's data folder.** Who that changes something for:
  - Set up by the launcher's Easy Setup, or started without the launcher: nobody. Nothing changes.
  - "Skip Easy Setup" with saves in `Documents\daytona` and none in the launcher's folder: nothing changes. Settings, music
    and logs stay beside `daytona.exe`, the saves in `Documents\daytona`. A line on the Debug page says so, and how to go
    over.
  - "Skip Easy Setup" with saves in both, as after an Easy Setup earlier on: the place with the newest save is used, with
    the settings and songs that are there. Who has gone on playing with "Skip Easy Setup" has it in `Documents\daytona`,
    so nothing changes for him either, and the Debug page says so.
  - Where the saves cannot be read at a start (a drive or a share that is away), the game uses the folder it used last, and
    says so. It does not take that for "no saves".
  - "Skip Easy Setup" with no saves in `Documents\daytona`: `daytona.ini`, `music`, `cache`, `logs` and the saves are now
    in the launcher's folder, which it backs up and removes with the game. Settings changed or songs added beside
    `daytona.exe` before the first save are not looked at there: copy them over. A game in `assets` still plays.
  - On the Steam Deck / Linux this was so already (v1.2.4).
  - Set up by Easy Setup after playing without it: the start line, the log, the Debug page and the set-up window name the
    folder with the earlier saves while the launcher's has none, or only older ones. The game moves and copies nothing,
    anywhere.
- **A folder that cannot be written to is said in words.** Until now the game ended without any: it could not open its
  log. It names the folder, says where it came from and what to do, and ends with exit code 20. On Linux, where a message
  box may not show, the text goes to `deck-report.txt`, the file the AppImage leaves its notes in.
- **No account name in the log.** Every line of it has the player's profile folder as `%USERPROFILE%` (`~` on Linux),
  whoever writes it. On Windows a Documents folder that was moved out of the profile is just `Documents`: its path can
  hold a name too. Until now a game folder on the Desktop or in Downloads put the name into the log at every save of the
  settings, among other lines. `import.txt` beside imported songs names no full path any more; one that is there is only
  written again by an import of that disc.
- **On Windows the game does not start from a path of 260 bytes or more** (in UTF-8; a Japanese letter is three): a
  graphics driver has taken a whole PC down there. A message says so and what to do; exit code 21.
- The log says at every start which data folder is in use and why. `--prepare` prints `wrong-input game <reason>`, by
  which a launcher takes a wrong package back. `recomplauncher.json` says what the game opens with and has words for the
  exit codes 20 and 21.
  All of this by script on Windows, with the launcher's arguments and variables; the launcher itself was not run.

## v1.3.0 — 2026-12-26

- **A new settings menu behind F4, Start+Back or both stick clicks.** A list on the left (Display, Sound, Controls,
  Achievements, Updates, Debug, Quit) and a few rows a page, for a pad, the keyboard or the mouse. A change applies at
  once, or at the next start where the row has a star (Monitor, Your own music, Texture filtering, Console colours, Key
  hints at start), and is written to `daytona.ini` when the menu closes, only the changed keys; "Undo changes" puts back
  what the menu opened with. The game runs on behind it (a race goes to its own pause screen, as before) and gets no
  input from pads, keyboard, mouse or wheel while it is open, except that the lever of an H-pattern shifter keeps its
  place. If the changes cannot be written the menu says why when it closes; when the game is quit with the menu open,
  only the log does.
  `[Display] settings_menu = old` brings back the settings screen of v1.2.16, for this one release. The menu's key is
  F4 only (`bind_settings` counts for the old settings alone), and Return+Tab on the keyboard no longer stands for
  Start+Back there. "Achievement unlocked" is a notice of this menu, in the same place, with its icon. Its pages:
  - **Display**: "Window size" and "V-Sync" now work at once too. The window is resized when a size has stood for a
    moment (in fullscreen, when the game leaves it); V-Sync changes between two frames.
  - **Controls > Keyboard keys**: the twenty keys, named for what they do in the game ("Accelerate", "Camera 1"), and
    "Default keys". A press takes effect at once; X or Delete leaves a row without a key. A key that another row has
    is refused, except that Accelerate and Brake may share theirs with Menu up and Menu down. The seven keys the game
    never reads stay lines of `daytona.ini` only. A key row does not take mouse buttons, nor Escape, which cancels
    ("Default keys" brings it back to Pause); both can still be typed into the file.
  - **Controls > Steering wheel**: the eight wheel settings, and two pages behind them. "Pedals and buttons": which
    axis is the steering, the accelerator and the brake, set by turning or pressing it, each with what it reads now;
    and "Wheel buttons", the twenty-two buttons, set by pressing them. X or Delete puts an axis back to auto and
    leaves a button row without a button. "Test the forces": Centring spring, Push left, Push right and Stop, with
    what the wheel answered; a test ends when the page is left. The pages read the wheel itself, the game does not
    see it meanwhile. While a row waits for a button, the wheel's own B is an answer like any other. `[Wheel]` in
    `daytona.ini` keeps its keys and their format; `device` stays a line of the file only.
  - **Achievements**: the list, without the icons. F7 opens the menu on it and closes it again, and so does the
    game's own Achievements entry.
  - **Updates**: "Check now" asks GitHub for the newest release. A newer one can be installed from there on Windows
    ("Quit and update", which asks first); on Linux the page has its address and opens it, but in a Steam Deck's Gaming
    Mode it only has the address.
  - **Debug**: the log switches, and "Reset all settings", which asks first; "Undo changes" takes it back until the menu
    closes.
  - **Quit** asks "Are you sure?" on a page of its own, with the cursor on "Go back". Start+Back held for 3 seconds asks
    the same from anywhere; the old settings screen (`settings_menu = old`) still quits without asking.

  For builders: the menu is the [ports_menu](https://github.com/springah/ports_menu) library, shared with other ports,
  and its second part for games on this SDK. It is a new submodule: `git submodule update --init --recursive` brings it
  into an existing clone (BUILDING.md). Test switch: `DT_MENU_SCRIPT`.

  Checked by scripted, unattended runs on Windows: every page and what it writes, the input kept from the game, the
  keys, F7 and the game's own Achievements entry, the unlock notice, Updates against a stand-in for GitHub, the wheel
  pages with joysticks that are not there, Window size and V-Sync on the running game, a race's pacing, and
  `settings_menu = old`. On Linux by script in WSL, on software Vulkan, and on a real Steam Deck in Desktop Mode: the
  menu was drawn in 162 of 162 openings (51 of them in a gamescope of its own), the pages fit 1280x800, the unlock
  notice's icon is uploaded before the overlay's pass, V-Sync and Window size change at once, and the pictures come as
  evenly as in v1.2.16. In its Gaming Mode, started through Steam, by script as well: 20 of 20 openings, ten of them in a
  race, the main page, the wheel pages and Updates, Window size and V-Sync, and nothing pressed reached the game.
  **Not checked:** by hand; with a real pad or a real wheel, shifter or force feedback; Steam's own overlay over the
  game; "Quit and update" to its end from this menu.
  Known limit: V-Sync off cannot tear where the desktop offers no picture that does, as under gamescope. It now takes the
  nearest there is: one that does not wait for the screen, and only without that one that does. Until now it was always
  the one that waits, so that off could be slower than on. The Display page then has a line "V-Sync now", and the log
  names the choice. In a Deck's Gaming Mode off came to the one that does not wait, and the line said so. With
  V-Sync on the line is there too where the screen offers no picture that neither tears nor waits: "May tear on this
  screen", or "Waits for the screen" where nothing else is left (Vulkan; seen with pretended screens only). What is shown
  then is as before, only the line is new. A window that is moved to another screen chooses again for that one, with
  V-Sync on or off, also while the set-up window is open (Vulkan; tried with a pretended second screen only). Where
  the desktop gives the window nothing to draw on for a moment, or a change of the window's size fails, the game tries
  again at its next picture; until now that could end in a frozen picture (Vulkan) or a crash (Direct3D 12). Tried only
  with refusals made on purpose, not with a driver that really refused.
  Found on a Deck: an empty tick box, or a slider at its lowest value, could not be seen on the highlighted row. Both
  have a thin outline there now.
- **Known, and not new: on a PC that is very busy while the game starts, it can stay without a picture.** Seen only
  under a heavy load made on purpose, on Linux in WSL with the picture drawn by the processor: 7 of 10 starts of this
  version and 8 of 11 of v1.2.16 had none after 20 seconds, and 12 of 12 had one without that load.
  Closing the game and starting it again when the PC is calmer is the way round it. (Later seen on a Deck too, and a
  cause was found: see the version after this one.)
- **A new `daytona.ini` is shorter.** It no longer has `menu_pauses_game` nor the settings that only the emulated
  renderer looked at: `letterbox`, `safe_area_x`, `safe_area_y`, `upscaler`, `cas_sharpness`, `fsr_quality`, `dither`
  and `debug_overlay`. A file that has them keeps them, and they are read as before. Checked by script on Windows and
  in WSL.
- **`daytona.ini` is no longer cut short when it cannot be read to its end.** F11, "Save to config" and the set-up
  window's "Play from where it is" read the file and put it back whole. A read that failed part of the way was taken
  for the whole file, and the rest was lost. Now nothing is written and the log says why. Checked by script on Windows
  for F11 and "Save to config" (the end of the file locked: before, 7757 bytes became 4098; now it stays as it was); the
  set-up window's by reading only.
- **An update on Windows that is cut off no longer leaves half a program.** Until now the files were moved with nothing
  written down: a crash, a power cut or a closed window in the wrong moment could leave no `daytona.exe`. Now every
  unpacked file is checked against the zip's own list and brought onto the disk first, the names and SHA-256 of the old
  and new files are written down (`_update_swap.txt`), and each file is replaced, `daytona.exe` last, in one step where
  Windows allows that. The `.exe` and `.dll` files are read again right after that: one that a virus scanner took away or
  changed brings the old version back, and so does a new version that "Restart now" cannot start. The old files stay until
  the next start has checked the new ones: it finishes the update, or puts the old version back, or says what to do and
  does not go on. Closing the window while the files are exchanged waits for that, 15 s at the most; when the install
  fails meanwhile, the window stays and says so. A second start waits as well, 15 s at the most, by whatever path the
  program was started, and comes up as the new version; if the other copy is not done by then (it may still be
  downloading), it says so and ends. A second install at the same time is refused. "Restart now" keeps the program's
  arguments (`--data_root` and the like), and "Quit and update" leaves out those for the set-up window. After an install
  the set-up window no longer offers to play with the old program. Write-protected files are replaced like the others.
  An `.old` file whose successor is missing or empty is put back, not deleted. Only `.exe` and `.dll` files decide;
  `daytona.ini` and the texts are the player's.
  Known gaps: on exFAT and FAT32, and wherever Windows refuses the one step, there is a moment without a `daytona.exe`;
  a `daytona.exe` that is gone or does not start can repair nothing (RUN.txt says what to do for both). A Windows shutdown
  is not held back: the next start repairs. Releases are not signed. The update FROM v1.2.16 is still made by v1.2.16's
  own code.
  Checked by script on Windows only (`scripts/update_check.py`): killed after each file operation, damaged files, files
  taken away, a second start, two installs at once, the window closed, held and write-protected files, a folder with
  Japanese and Russian letters. **Not checked:** a real power cut, a real exFAT disk, a full disk, a network share, a
  virus scanner, a Windows shutdown, an update from GitHub itself (tried since, see v1.3.1), by hand.
- **`daytona.ini`: when a save breaks off, all of it is kept.** If the new file cannot take the old one's place and
  writing into the old one breaks off too (a full disk, for one), the complete settings stay in `daytona.ini.saved`. No
  later save touches that file, and the log names it at every start of the game. Until now it was deleted. Checked by
  script on Windows with the failure made on purpose (`DT_TEST_INI_CUT=1`), for F11, "Save to config" and the new menu.
- **A steering wheel's forces are stopped before the game ends**, by every ordinary way out: the window's close button,
  Quit, Start and Back held, and the game's own Exit Game. Until now nothing told the wheel, and what it did then was up
  to its driver. The game waits half a second for that at the most. On Windows a force that has played for an hour
  without a stop is started again; it would have ended after 71 minutes. The forces while playing are as before. Checked
  by script on Windows without a wheel, with the dry run (the same force commands) and with stand-ins that have no
  motor (the same time to close). **Not checked with a real wheel**, so nobody has felt the forces stop. A crash still
  stops nothing.
- For builders: the four wheel pages of the new menu moved into the `ports_menu` library (`PMENU_REXGLUE_WHEEL`), for
  the sibling ports to use. The pages' pictures, settings and log lines are the same before and after.
- The SDK's overlay (menu, notice, old settings screen) no longer shares its lists between threads without a lock, and
  Dear ImGui is used by one thread at a time. No fault of that kind was ever reported; it was found by reading. Checked
  by script as above, with the old settings screen opened and closed under mouse input in a race.
- Removed: the test switch `DT_UPDATE_OPEN_PAGE`, which opened a browser.
- **An option to hold the game still while the old F4 settings or the old F7 achievements list is open, anywhere:
  `[Display] menu_pauses_game`, off by default.** Only with `settings_menu = old`: the new menu never holds the game,
  and a new `daytona.ini` does not have the line. Off (the default), nothing changes from v1.2.16: only a
  race pauses (since v1.2.14, by the "a system screen is up" notice); the title, the menus, the attract
  demo, replays and results run on behind the menu, and the keyboard still reaches the game. Turned on,
  with `menu_pauses_game = true` or the old F4 settings' row "Pause the game behind this menu" (it takes
  effect at once), the game's frame thread waits at the start of its frame function (between two frames; the port holds no
  host lock there, and what the game's own code holds at that point was not read, only observed: no
  thread waited on it in any test) and presents the last picture again with the menu over it at the
  display's rate; no other thread is stopped. No game step runs, so no game time passes; the sound is
  held with the SDK's `AudioSystem::Pause`, waited for at most 250 ms (past that the hold goes on with the
  sound running and it is resumed whenever the Pause returns), and the device keeps running: what was
  queued plays out with its last frame faded, then silence that is not counted as an under-run; on the way
  back the device waits until the device's buffer and two frames more are queued (at most 30 ms) and
  fades the first in, and after a hold too short for the queue to run out the sound simply carries on.
  The pads, the keyboard and the mouse read as untouched to the game, typed keys are not queued for it,
  and a button or key still held when the menu closes stays hidden from the game until it is let go;
  pad rumble stops, and a wheel's force feedback goes to no force and comes back when the game carries
  on (its effects updated in place, as when the game changes its gain). The achievements list and the
  Start+Back chord still read the keyboard while the game is held. If no picture with the menu on it can
  be made for 2 s while the game is held and the window is not minimised, the hold ends and the game
  runs on behind the menu until it is closed, so a failing present cannot leave the menu stuck. In a race the game is still told a system screen is up, and the "gone"
  follows six of its frames after it carries on, so it lands on its own pause screen as before. Quitting
  while it is held (window close, Start+Back held 3 s, the overlay's Quit) exits as usual. Toasts (the key
  line at the start, an achievement unlocked) do not hold the game. Only once the game has shown its first picture (from the SEGA logo on). The shape
  is the one the shared menu library asks of its host (`set_paused`): `dt_freeze::SetPaused(bool)`.
  SDK: `InputSystem::SetKeyboardClaimedCallback` (the keyboard and mouse counterpart of the gamepads'
  claim; `MNK_KEY_SCRIPT` keys now obey it and the active callback, as real keys and `REX_PAD_SCRIPT` do),
  a `GetRawState` of the keyboard driver's own (what is held, whatever the title may see),
  `InputSystem::WheelFFHold`, and `AudioDriver::SetPaused`, called by `AudioSystem::Pause` / `Resume` (the
  SDL driver's fades and its under-run count). The game has no network play to keep running: its
  Multiplayer entry only shows the "Xbox LIVE privileges" box and `XNetConnect` is a stand-in.
  Test switches: `DT_FREEZE=0/1` (the setting for one run), `DT_FREEZE_LOG=1` (the game's pad reads after
  each resume, and any with something pressed), `DT_FREEZE_SCRIPT="60:20"` (holds of so many ms with no
  screen up), `DT_FREEZE_AUDIO_STALL=<ms>` (the sound's Pause starts that late),
  `DT_FREEZE_PRESENT_FAIL=<s>` (the held presents are not made from s seconds into a hold). The repo's
  `daytona.ini` is again what the game writes for a new install (it lacked the `anisotropic_filtering`
  and `gamma_ramp` comments and the `[Audio]` section). Checked on Windows (unattended, `DT_KEY_TEST` for F4 / F7,
  `REX_PAD_SCRIPT` and `MNK_KEY_SCRIPT` for presses): title screen, Main Menu, the attract demo (twice) and a
  Beginner race, held 6 to 10 s each: the game's frame counter did not move (0 frames, 0 pad reads while
  held), 92 to 100 pictures a second presented on a 100 Hz display, frozen captures identical pixel for
  pixel; in the race the lap time read 0'14"59 when it was held and 0'14"60 on the pause screen after 9.9 s.
  The game's sound output (`DT_AUDIO_DUMP`) is silent for exactly the time held, and the half second after
  each hold at the title and in the attract demo is the same audio, sample for sample, as the half second
  that followed the one before it in a run without holds. Pad Down moved the settings' selection while
  held, B closed them and, held 1.5 s past the close, never reached the game; Space held through the
  close of the F7 list reached the game only on the next press (which picked Resume on the pause screen).
  The keyboard (`MNK_KEY_SCRIPT`) scrolled the achievements list and closed it with Backspace, opened by
  F7 from the Main Menu and in a race and by the pause menu's own Achievements entry, while the game was
  given no key at all; Return+Tab held while the settings were up closed them and quit 3 s later. A Pause
  held up for 2 s (`DT_FREEZE_AUDIO_STALL`): the hold went on after 250 ms with the sound running, the
  sound was held when the Pause returned and resumed at the end; with a 1.5 s hold the late Pause was
  resumed at once. Presents made to fail (`DT_FREEZE_PRESENT_FAIL=3`): the hold ended 2 s later, F4 then
  closed the menu and the next F4 held the game again. Holds of 20 and 30 ms: "the sound never stopped",
  no wait, no fade. With the wheel's dry run (`DT_WHEEL_PROBE=2`, no wheel attached): each of four holds in
  a race set the six effects to 0 % and put them back at the game's own level after (32 % at the last). No under-run line with the
  SDL device (muted with `--audio_mute`) through eight holds in two runs. Resized,
  minimised, restored, fullscreen and back to a window (F11 by `DT_FULLSCREEN_SCRIPT`) while held: the
  picture and the menu followed. Quit while held, by `DT_QUIT_AFTER` and by Start+Back held 3 s: exit code 0, 0.2 s after
  the request. With `menu_pauses_game = false` (the default; the old
  F4 settings' row shows it unticked): no hold, the race notice as before, keys reach the game under F4 as before.
  The "timing over 300 frames" line leaves the time held out. With `refresh_rate =
  display` (100 Hz) an 8 s hold in a race: the first pictures after it were at most 1.67 vblanks apart and
  no step was caught up. Linux (WSL, software Vulkan, the AppImage built by `build_release.sh` with these
  changes): the same race script (F7 from the Main Menu and in a race, the pause menu's Achievements,
  the lists scrolled and closed by keyboard, pad B, quit while held): 0 game frames and 0 pad reads while
  held, 60 pictures a second, the dump silent for the time held, no key or button reaching the game,
  exit code 0; four holds with the SDL device (muted): no under-run line (one one-frame under-run after a
  resume before the device's buffer was waited for too).
  Pictures while held on Linux come at 60 to 78 a second (the present does not wait there).
  Not checked: by hand, with a real pad, keyboard, wheel or speakers; the fades heard (the device was
  muted in every run); a real wheel's forces stopping and coming back; a present failing for a real
  reason; a replay, results and name entry; the Steam Deck.

- **The music of the Dreamcast and Saturn versions, from your own disc image.** `--import_music=<image>`
  reads a `.chd`, a `.cue` with its `.bin` files, or a `.gdi`, imports the music into `music/imported/<disc>/`
  (with an `import.txt` saying what each song is), puts the beginner, advanced and expert songs into `music`
  where no song of yours is there for that slot, and ends without starting the game. The images are read by
  code in the port itself (CHD's LZMA, deflate and FLAC codecs included; the deflate decoder is adapted from
  zlib's puff and the CHD map from MAME, with their notices in THIRD-PARTY-NOTICES.txt); nothing is
  downloaded or linked for it. Every CHD hunk is checked against its CRC, so a damaged image costs the songs
  in the damaged part, not noise. Dreamcast Daytona USA (the US disc): its 65 music files, levelled to the
  game's loudness like any other song and written again in the game's own format, loops kept; another
  region's disc goes to the library only. Saturn Championship Circuit Edition: its 26 CD audio tracks, silence
  cut, levelled and converted; the three placed songs (the remixes of The King of Speed, Let's Go Away and Sky
  High) were identified from the track lengths and the songs' key and tempo, not by ear, and the other tracks
  are named as guesses. Saturn Daytona USA (1995) and other CD-audio discs: the tracks by number only (no
  image of the 1995 disc with its audio tracks was at hand). What an image can make the import do is bounded:
  only the 65 Dreamcast song names and 99 tracks, file names made by the port (never taken from the disc), at
  most 2 GB written, track files in the cue's own folder only. Checked on Windows: the CHD, cue and gdi of the
  same disc give the same files byte for byte (the cue and gdi made with separate tools: Python's LZMA and
  zlib, and the reference FLAC decoder); the levelled Dreamcast songs match the disc's own up to their gain;
  the imported Dreamcast beginner song and the Saturn one were found in the game's sound output in a race;
  synthetic discs (tones, pregaps, silence, big-endian audio) and damaged or forged ones (missing or cut-short
  files, file names that climb out of the folder, 20,000 entries, a 1,000-track CHD, a flipped bit) give the
  right songs or a plain refusal. Also built and run in the Linux build. Not tried: the 1995 Saturn disc's
  audio, other regions, the Steam Deck, and any way to start it from the settings screen (to come).
- **Your own music: songs in a `music` folder play in place of the game's.** The folder goes beside
  `daytona.ini` (inside `daytona-data` on the Steam Deck / Linux). A song named `beginner`, `advanced`,
  `expert`, `extra`, `course_select`, `name_entry`, `game_over`, `attract`, `online_lobby`, or
  `beginner_goal` / `beginner_replay` and so on replaces that song in both the arcade and the arranged music;
  a song named as one of the game's own 67 files replaces just that file. `.wav` and ready-made `.adx` are
  read everywhere, `.mp3` on Windows only. The port converts a song to the game's own format (CRI ADX) on the
  first start after it is added or changed, keeps it in `cache/music`, cuts it at ten minutes, levels it to the
  loudness of the game's songs, and makes a race song loop from its start to its end (or over the loop stored
  in the WAV). A ready-made `.adx` is used only if it is the plain kind the game's own are, with as many
  channels. The game's files are never changed: the game is pointed at the song when it opens its own file,
  and goes back to its own file if the song is gone. `[Audio] custom_music = false` (also in the F4 settings,
  from the next start) turns it off; with no `music` folder nothing changes. The log says what replaced what
  and why a file was not used. Checked on Windows and in the Linux build (software Vulkan): test tones were
  found in the game's own sound output at the course select and in a beginner race (on Windows the race song
  was also heard to loop at its end); files that are damaged, encrypted, too short or of the wrong shape are
  refused with a log line. Only those two songs were heard in the game; other songs and real music were not
  tried. Also run on a Steam Deck's own hardware in Desktop Mode (a 1280x722 window), not in Gaming Mode.
- **`[Graphics] anisotropic_filtering` now reaches the native renderer.** The key was already in
  `daytona.ini`, but only the emulated renderer read it. Values, the same as in the Sega Rally port: `app`
  (the default: what the game asks for, which is none, so the picture is as before), `off`, or `2` to `16`
  for every linear-filtered texture the game made with mip levels. Read when the game starts. At 8 and 16
  the distant part of a race picture has 9 % and 11 % less fine detail, which shows as less sparkle; the
  near road and the sky do not change. The effect is small, because this renderer still draws from the
  full-size texture, without mip levels. Frame time did not move. Checked on Windows and in the Linux
  build (software Vulkan), and run on a Steam Deck's own hardware in Desktop Mode (a 1280x722 window), not
  in Gaming Mode.
- **`[Graphics] gamma_ramp`: the console's display gamma ramp, off by default.** The console applies a
  gamma ramp as the picture leaves for the screen. This game installs the system's own, and the port
  reports a TV, so the ramp is the TV curve: 64 shows as 48, 128 as 115, 192 as 185, black and white
  unchanged. The emulated renderer applies it and the native one never did, which is why the native
  picture has always been the brighter of the two. `gamma_ramp = on` applies it (flat colours on the title
  screen then agree with the emulated renderer to 0.16 levels on average, against 5.99 without); `off`,
  the default, is the picture every release has had, pixel for pixel. The settings screen is not darkened
  by it. Checked on Windows and in the Linux build (software Vulkan), and run on a Steam Deck's own
  hardware in Desktop Mode (a 1280x722 window), not in Gaming Mode.
- **Building from a fresh clone works again.** Since v1.1.11 a fresh clone stopped at the configure step
  with "generated/rexglue.cmake not found -- Run: scripts/regen.sh", just after that script had run: the
  SDK's tool writes the file only when the manifest names an older SDK version than its own, and the
  manifest has named the current one since then. `scripts/regen.sh` (and so `build.ps1`) now takes the
  file from the tool's own project template when it is missing. A tree that already had the file was
  not affected, and neither were the released downloads. Checked in a fresh clone up to the file being
  there and matching the one a working tree builds with; a full build of the fresh clone was not run.

## v1.2.16 — 2026-12-21

Windows and Steam Deck / Linux (the macOS version is on hold).

- **The log file is written on a background thread.** Every line of the log was written and flushed to
  disk on the thread that logged it, which for the renderer's lines is the game's main thread, in the
  middle of drawing. On a mechanical or busy disk one such write can take tens or hundreds of
  milliseconds: a brief freeze. A player reported exactly that, cured by moving the game (and so its
  log) from a hard disk to an SSD, and his logs show the stalls where lines were being logged. The
  logging thread now only queues the line; one writer thread puts lines in the file in the same order,
  with the time they were logged. With a slow disk imitated (each write made to take 20 ms): 10 of 14
  race windows ran long before, by up to 1.1 seconds; none now, and the log is complete.
- **Nothing is lost at the end.** The queue is emptied before the game exits; a line at error level is on
  disk before the call that logged it returns, with everything before it; an unhandled crash and an
  abort (a failed assert, an uncaught exception) empty it first. `log_async = false` (as
  `REX_LOG_ASYNC=false` in the environment) brings the old behaviour back.
- **SDK.** One change (the log writer): the pin moves from `4518dae6` to `12540c60`.
- **Not checked.** Whether this is the whole cause of that player's freezes (his test of the idea is
  awaited); a real mechanical disk (a delay stood in for it); the crash and abort paths were read, not
  forced.

## v1.2.15 — 2026-12-20

Windows and Steam Deck / Linux (the macOS version is on hold).

Smoother on a Steam Deck and less processor time. Stability and speed only; no new features. Not built
or run on a Mac.

- **Smoother in the heaviest stretch of the track.** On the start/finish straight, with the grandstands
  and the pack of cars, a picture took slightly longer than its time at 90 pictures a second, every lap.
  The renderer's own work for each draw is now much smaller. Vertex data is copied once instead of three
  times (measured on Windows: 59 ms down to 23 ms per 300 frames). Each texture lookup is remembered
  between draws within a frame (49 ms down to 26 ms per 300 frames). On the Deck, in an autopilot race of
  52 measured windows, 5 to 7 windows ran long before; with the vertex change it was 0, 1 and 0 in three
  runs. With the texture change as well: 1 and 2 windows, each about 12 ms over. The renderer's
  per-draw work on the Deck went from about 408 ms to about 230 ms in every 300 frames.
- **Both changes were checked against the old code.** Old and new code ran side by side on every draw:
  over 10 million vertex comparisons and over 90 million texture-lookup comparisons on Windows and on
  the Deck, no difference. Every
  vertex layout is also compared with the old code the first time it is used, and the game falls back to
  the old code for that layout if the two ever differ.
- **Less processor time.** On the Deck the main thread went from 62 to 66 % of a core down to 56 %, and the
  whole game from about 83 % to 77 % (with the vertex change). On Windows the SDK's timer thread used 14
  to 17 % of a core by spinning; it now sleeps and uses about 1 % (SDK `timer_queue.cpp`).
- **The vertical-blank tick is on time.** The thread that delivers the game's vertical-blank tick now
  sleeps until each tick's exact time instead of looking every millisecond. On the Deck every tick goes
  out within about 0.1 ms of its time (up to 1 ms late before). On Windows it is typically 0.25 to 0.5 ms
  late (1 to 2 ms before). `DT_VBLANK_POLL=1` in the environment brings the old behaviour back.
- **Sound on Linux: the crackle fix no longer depends on the buffer the system gives.** v1.2.14 asked
  for a small audio buffer, which is only a request: Bluetooth audio or another program can force a
  bigger one, and the crackle at every new sound would be back. The SDK now asks the game for sound
  frames evenly spaced in time (about one every 4.8 ms) instead of as many at once as the device took.
  Measured on a Deck, one-frame holes in a 100 second run: with the old 1024-sample buffer forced, 23
  to 27 without the change and 1 with it; with a 2048-sample buffer forced, 73 without and 1 with; at
  the shipped setting 1 as before (the same moment of the same run each time). No under-runs in any
  run. Linux only; `REX_AUDIO_PACE_CALLBACKS=false` in the environment turns it off.
- **A diagnostic is off unless asked for.** It read the whole picture back from the GPU every 300 frames.
  It now runs only with `DT_PLUME_CENSUS=1`. On the Deck that alone took the long windows from 7 to 4 or
  5 of 52.
- **Saving settings is more robust on Windows.** If another program (a virus scanner, OneDrive, an
  editor) has `daytona.ini` open at the moment of saving, the game retries briefly and then writes the
  file in place, instead of reporting "NOT saved". Found by a review of v1.2.13 and v1.2.14, where the
  safer save was introduced.
- **A possible deadlock removed, never seen.** The pause notice sent to the game when the settings or the
  achievements list open during a race is now sent from the UI thread, not from inside the renderer. It
  took a kernel lock while the renderer's lock was held. Checked on Windows and the Deck: the settings in
  a race, the list in a race, and the game's own Achievements menu entry.
- **Quieter log.** Repeating diagnostic dumps are written the first few times and then one time in ten.
  Everything is written as before with `DT_TRACE_D3D9=1`.
- **Small fixes.** An overlay picture whose upload failed is tried again instead of never being drawn.
  The log no longer says `vsync` "has no effect" when it does. A callback is cleared on shutdown. The
  first timing line of the log no longer reads 0 ms.
- **SDK.** Two changes (the timer thread on Windows, the audio pacing on Linux): the pin moves from
  `f9935938` to `4518dae6`.
- **Not changed, on purpose.** The waits at start-up are the game's own pacing. Letting the CPU record a
  frame while the GPU finishes the previous one would gain more in heavy scenes, but it touches the
  swap-chain code where the Deck freezes of earlier versions were, so it is not in this batch.
- **Not checked.** A window resize, a track other than the autopilot's, and the frame-rate setting
  changed while playing were not run with the new texture and vertex code (covered by the self-check and
  a code review only). The save fallback was tested with a file held open by a test program, not with a
  real virus scanner or OneDrive. Bluetooth audio itself was not tried (a forced large buffer stood in
  for it). The build was played on a Steam Deck by hand before release, sound included. macOS (on hold).

## v1.2.14 — 2026-12-18

Windows and Steam Deck / Linux (the macOS version is on hold; v1.2.7 is its newest build).

Stability and less wasted processor time; four rarer bugs from the review. No new features. Not built
or run on a Mac.

- **The crackle on a Steam Deck is gone** (Linux; SDK `sdl_audio_driver.cpp`). At every new sound (a
  menu choice, a new screen) the sound had holes of exactly one audio frame, 5.3 ms each, in small
  clusters: 12 to 28 of them in the first 100 seconds, in every version tried back to v1.2.11. The SDK
  reported no under-run, and Windows had none at all. The cause: SDL asks the audio system for 1024
  samples at a time by default, four of the game's frames, and the SDK asks the game for each frame the
  device takes at once: four requests back to back, then nothing for 21 ms. The game's mixer is written
  for a console that asks for one frame every 5.3 ms and handed over empty frames. (Windows' audio system
  takes about two frames at a time whatever is asked for.) The SDK now asks for a buffer of 512 samples on
  Linux; `SDL_AUDIO_DEVICE_SAMPLE_FRAMES` in the environment still decides if a system needs more. With
  512 or 256 the same run has 1 hole, at the same moment every time.
- **An audio under-run is said in the log.** When the device needs a frame and none is ready the SDK
  plays silence, which is heard as a tick; nothing said so. One line a second at most, forty in all, with
  how long the game had gone without handing a frame over. (Frames the game itself hands over empty in
  the middle of sound are counted too, at debug level: that count is what told the two apart.)
- **The timer thread no longer spins** (Linux; SDK `timer_queue.cpp`). One timer is always armed, the
  kernel's 1 ms time stamp, so the SDK's timer thread never had more than a millisecond to wait and spun
  through most of it: 15 % of a core on a Steam Deck, now under 1 % (the whole game in a race there:
  97 % of a core before, 85 % after, the pictures as evenly spaced as before). It blocks until the next timer
  is due. Windows keeps the old wait: a timed wait there is only as fine as the system timer, and a
  timer a millisecond late is a change to the game's timing that needs measuring first. (The bundled
  library's blocking wait had its arguments in the wrong order and had never compiled; fixed.)
- **A thread that is stuck is stopped and reported** (Linux above all). When no handler takes a fault,
  the SDK's signal handler on Linux simply returns, which sends the thread back to the instruction that
  faulted, for ever: a whole core, nothing in the log. That is how the thread found on 17 December went
  unnoticed in six releases, and it is what any real crash of a thread looked like there. The same
  instruction faulting on the same address thousands of times within one second is now logged as an
  error, once, and the thread is stopped where it is (`exception_handler_posix.cpp`; the same rule in
  `mmio_handler.cpp` for a fault answered "another thread has cleared this watch" over and over, on every
  system). Stopped rather than ended with the program: that thread was one nobody needed, and the game
  played on. Within one second, so that a healthy thread's rare visits never add up.
- **The settings' VSync box works under the native renderer on Linux.** It showed unticked whatever
  `daytona.ini` said and saved nothing, because the setting it reads belongs to the emulated renderer,
  which a Linux build only loads on request. Where nobody has the setting the port now makes it
  (`RegisterNativeVsyncSetting`); it shows the file's value and "Save to config" writes it. As before it
  is read when the game starts.
- **The pause behind the settings has no gaps.** A second screen opened in a race while a first had been
  up since the menus now pauses, as does a race that starts under an open screen; and a sign-in or
  marketplace stand-in that reports itself closed while the settings are up no longer lets the race run
  on behind them.
- **The "unlocked" notice is readable on a Steam Deck.** It is drawn in the settings' font, and its box,
  icon and margins grow with it (SDK: `AchievementToastDialog::SetUiScale`).
- **`refresh_rate = display` follows the display.** The rate was read once as the window opened; a
  window moved to another monitor, or a Deck put in its dock, kept the first display's rate until the
  next start. It is asked again every two seconds.
- **A swapchain picture is never left acquired.** When the present blit could not be recorded the
  acquired picture was dropped, and a swapchain that runs out of pictures freezes (Vulkan). It is now
  presented as it is.
- **The graphics ring's drain cannot sleep through a kick.** A kick that landed between its look at the
  ring and its wait was notified to nobody and waited out a millisecond.
- **Checked.** Windows, by scripted pad and the autopilot: races at 60 and at the display's 100 pictures
  a second, the pause behind the settings and behind the list, the settings and the list at the title
  and the Main Menu (nothing sent, the game stays where it is), the notice, 0 errors, no under-run line;
  the release staging check. Linux (the AppImage built in the Ubuntu 22.04 userland, run in WSL): the two
  test races, 0 errors; and the fault of 17 December brought back on purpose (LLVM's libunwind forced
  ahead of libgcc_s): no thread left spinning, each stuck thread stopped and said in the log, a normal run
  saying nothing. Steam Deck through Steam: the same race before and after (97 % of a core, then 85 %;
  the timer thread from 15 % to under 1 %; the pictures as evenly spaced), the VSync box ticked, the
  notice at the settings' text size, the pause in a race; the sound output recorded and counted: 1 hole
  in each of three runs where the builds before had 12 to 28, and over a run with a race no clicks where
  there were 13 to 18. Two independent reviews; the second found two faults, both fixed before any of it
  was committed (the stuck-thread count could add up over hours and stop a healthy thread, so it counts
  within one second; a pause notice could be left standing by a race between two threads, so the two
  now share a lock). The Deck's owner listened to the menus and a race afterwards: "seems good".
  **Not checked:** a display change while the game runs; a failed present blit (by reading only); a
  real key or pad.
- **Not changed, on purpose.** A second audit for busy waits pointed at the ring drain's wait for the
  game, which the Deck's own log shows idle during a race (every park is at start-up); at the vblank
  thread's 1 ms poll; and at the SDK's wait on several things at once, which on Linux looks again every
  millisecond instead of being woken. That last one was tried (woken by the signal itself) and taken out
  again: it made the crackle above ten times worse, 160 holes instead of 15, because the game was then
  asked for its four frames with no pause at all between them. It is what showed where the crackle came
  from. A stand-in for an
  unimplemented system call returns its first argument; no run has ever reached one.

- **Small ones, last.** The updater also leaves out a tag with a suffix written straight on
  (`v1.3.0rc1`), not only `v1.3.0-rc1`. With `refresh_rate = display`, a moment in which the display's
  rate cannot be read (a Deck going into its dock, a window between two monitors) keeps the last known
  rate instead of dropping to 60 and coming back. The Deck's readme has a SOUND section: what the small
  audio buffer is for and which setting to raise if a system needs a larger one. Checked for this
  release: the pause signal is not sent in the attract mode's demo scenes (they have no race HUD) and
  the loop carries on after the settings close; the updater against a list with `v1.3.5rc1` in it.
- **Opening the settings or the achievements list during a race pauses it.** The car drove on behind the
  F4 settings and behind the list opened with F7. During a race (the race HUD is up) the game is now
  sent the console's "a system screen is up" notice, the one the Xbox guide sends, and pauses as it does
  for the guide: its own PAUSE menu is there when the screen is closed, and Resume carries on. Elsewhere
  nothing is sent: at the title the game takes the "gone" notice for the end of the sign-in screen it
  asked for and moves on (seen in the first test, with the notice sent everywhere). `DT_NO_OVERLAY_PAUSE=1`
  is the old behaviour.
- **The updater does not offer a pre-release.** It took the highest tag of the release list, whatever it
  was, and compared the three numbers alone: a release candidate published for testers would have been
  offered to every player and installed. A release marked as a pre-release or a draft, or a tag with a
  suffix after its numbers (`v1.3.0-rc1`), is now left out (`FullReleaseTags`, `src/update/self_update.cpp`).
- **A set-up that was closed in the middle leaves nothing behind.** The folder an archive was being opened
  into (`daytona_unpack_N`, up to the whole unpacked game) and the half-copied `assets.partial` were only
  removed by the install itself, which a closed window never reaches. They are now removed when an
  install starts and at every start of the program, by exact name only and never beside a folder given
  with `--game_data_root`.
- **A failed launch frees the renderer's objects before the device.** The present blit's objects, the
  swapchain's semaphores and the second frame slot were left out of the shutdown and outlived the device
  they came from.
- **Checked on Windows:** F4 opened and closed in a race by scripted pad: the PAUSE menu behind the
  settings, still there after closing, the race running again after A; the same with the list opened by
  the F7 path; at the title (five runs) and the Main Menu (two) nothing is sent and the game stays where
  it is, as the released v1.2.13 does. The updater against a local release list: with a pre-release, a
  suffixed tag and a draft above it, "You are up to date"; with a full v1.2.14, "v1.2.14 is available".
  Three stale folders beside the program: gone at the next start, with the log saying so, and two
  look-alike folders (`daytona_unpack_mine`, `my_unpack_1`) left alone. **On Linux** (the AppImage built
  in the Ubuntu 22.04 userland, run in WSL): the two test races, 0 errors, and the stale folders beside a
  data folder's game. An independent review found nothing that had to be fixed; its small points are in
  (the folder clean-up cannot end the program on a name it cannot read, the list scan reads a flag only
  where it is a key, the pause's count). **Not checked:** a failed launch (the shutdown change is by reading only); a real key or pad.

## v1.2.13 — 2026-12-18

Windows and Steam Deck / Linux (the macOS version is on hold; v1.2.7 is its newest build).

A third of the processor time, bug fixes from a review of the whole port, achievements, the start-up
line of keys, and small gaps closed. Not built or run on a Mac.

- **The sound was compared, not listened to.** After the audio thread's change the game's sound output
  was recorded through the same autopilot run with the build before the change and the build after it
  (WSL, PulseAudio's monitor of the output): the same four pauses between screens, and fewer short
  dropouts with the new build (24 against 49; 6 against 30 in the race). The same on a Steam Deck
  through Steam (its own sound output, recorded with `pw-record`): the same level and share of silence,
  and no gap in the race with either build. Measured, not listened to. The release's own AppImage also
  ran a race on the Deck before it was published: 0 errors, 97 % of one core.

- **The game uses about a third of the processor time it did on a Steam Deck**, and under two thirds
  on Windows. Measured in the same autopilot race, 1280x800 at 90 pictures a second on the Deck: the sum of
  the game's threads went from 295 % of one core to 96 %, the system's busy share from 41 % to 17 %; on
  a desktop PC at 60 pictures a second from 112 % to 64 %. The pictures come as evenly as before (the
  300-frame windows of the log, two races each way on the Deck). Three causes, found by profiling on the
  Deck:
  - **A game thread that had ended kept a whole core for the rest of the session** (Linux, every
    AppImage from v1.2.7). glibc ends a thread by unwinding its stack with libgcc_s; the AppImage is
    built against LLVM's libc++, whose runtime brings LLVM's own libunwind, and the two were mixed: the
    thread jumped into its own stack and then faulted there for good, with the fault quietly "handled"
    each time. libgcc_s is now first among the libraries the program loads (`CMakeLists.txt`), so every
    unwinding call is its own, and `scripts/build_appimage_jammy.sh` refuses a build where it is not.
  - **The audio thread waited by spinning** (Linux; SDK `threading_posix.cpp`). A wait on several things
    at once that can be interrupted comes round in 1 ms slices, and what was left of a slice was rounded
    down to a sleep of nothing: about 80 % of a core. It sleeps for what is left now.
  - **The game's own frame wait is a loop that asks, millions of times a second, whether the frame is
    done** (every system): 91 % of a core for the main thread on a desktop PC. Only a vblank interrupt
    can change the answer, so the loop's question now sleeps until the next interrupt has been handled,
    2 ms at most (`src/stubs.cpp`, "The wait sleeps"); the swap notice, which retires a frame the
    graphics side finished late, ends the sleep as well. `DT_FRAME_WAIT_SPIN=1` restores the old loop
    for a comparison.
- **The log's timing line covers the present of a frame that was already closed** ("closed-frame
  present"), which is where a race's pictures go on screen and was in no bucket: about 1.3 ms a picture
  on a Deck, 1.7 ms on a desktop, most of it a wait for the graphics chip. Left as it is.
- **Checked:** Windows: races at 60 and at the display's 100 pictures a second, the settings open over
  the attract mode, the referee renderer, 0 errors. Linux (WSL): the two test races, the save tests again
  (they include a caught C++ exception, which the unwinding change touches), no thread left spinning in a
  race. Steam Deck through Steam: races before and after, 0 errors. An independent review of the three
  changes found nothing that had to be fixed; its points are in. **Not checked:** the sound by ear, on
  any system, after the audio thread's change; a long session.

- **The game starts from a folder with letters outside the system's language** (Windows). From a folder
  named in Cyrillic or Chinese on a Western system it ended at once, with no window and no log: a path
  turned into narrow text throws for such a letter, and the first place that did it runs before the log
  is open. `daytona.exe` now carries an application manifest (`src/daytona.manifest`) that makes UTF-8 the
  program's code page (Windows 10 version 1903 and later), which covers every such place, the SDK's
  included. The `[Storage]` folders of `daytona.ini` are read as UTF-8 with it; a folder that an earlier
  version made under the system code page's reading of the same text, and that exists, is still used.
- **"Save to config" cannot empty daytona.ini any more.** The file was emptied and rewritten in place
  with no check: a full disk or a kill in the middle left it empty, and a folder that cannot be written
  lost the settings without a word. The new text is written beside the file and takes its name only when
  it is complete (`ReplaceTextFile`), for the F11 line and the set-up window's line too. The settings
  screen now says **Saved**, or **NOT saved** and why, under its buttons.
- **A switch given for one start is not saved.** "Save to config" wrote every setting that was not at its
  default, so `--daytona_setup` or `--update` on one command line went into the file with the next save
  and the set-up or update page opened at every start after that. Settings without a `[Section]` key are
  now kept only if they were changed in this run or the file already had them, and the port's start-up
  switches are never written (one an earlier version saved is dropped at the next save).
- **A line of daytona.ini that is not understood is said.** `force_feedback_strength = 300%` or
  `fullscreen = maybe` used to mean the default without a word. Each such line is now in the log with what
  was expected, and the line of keys at the start says how many there are.
- **"Reset all to defaults" is a new file's settings.** It went back to the SDK's own defaults, which are
  not the file's: a reset and a save wrote `fullscreen = true`, a 90 % safe area, `log_level = info` and
  a 1280x720 window, and on a Steam Deck a 16:9 picture at 60. A reset followed by a save now gives the
  file a new install has, the Deck's on a Deck (1280x800, `auto`, `display`).
- **Typing in the settings' search box no longer drives the car.** The keyboard plays on while the
  settings are open, which included the letters typed into a text box there.
- **The log is smaller.** Two lines made up most of it: one for every texture loaded (5 of the 8 MB of an
  hour's play) and one for every wait of the start-up (over half of a short run's log). The first 400 and
  40 of a run are written as before, the rest at debug level.
- One more stand-in for a call the game does not import is gone (`XamShowGamerCardUI`).
- **Checked on Windows:** started from a folder named in Cyrillic and Chinese on an English system: window,
  a new `daytona.ini`, a log, and a save there (the same build before the change: ends at once); five bad
  lines in the file: five log lines and the count on screen; a start with two one-off switches and a save:
  neither in the file, a line the file had before kept, a start-up switch in the file dropped; a save to a
  read-only file: refused, said in the log, the file as it was; reset and save by scripted pad, plain and
  as a Deck (`SteamDeck=1`): the file of a new install each time, and "Saved" on screen; a race, 0 errors;
  the release staging check ("the same 149 lines"). **On Linux** (the AppImage built in the Ubuntu 22.04
  userland, run in WSL): the two test races, 0 errors; a data folder named in Cyrillic and Chinese; the
  bad lines; a read-only file refused and left as it was; a file that is a link with mode 600: still a
  link, still 600; the one-off switches. An independent review of the change found nothing that had to
  be fixed; its small points are in. **Not checked:** real typing in the search box (no keys are sent to
  windows in these tests); a disk that fills up during a save; a Steam Deck.

- **The Achievements entry of the Main Menu works.** It opened and closed at once since August: the SDK
  keeps the achievements (the list read from the player's own game files, the unlocks in an
  `achievements` folder beside the saves) and has a list and an "unlocked" notice, but shows them through
  a drawer of its own, which the native renderer does not have; the game's call found no screen, and a
  stand-in in the port answered it. The same SDK screens are now put on the port's own overlay
  (`src/main.cpp`, "Achievements"): the menu entry opens the list (12 achievements, icons and text from
  the game files, the unlocked ones marked), D-pad or stick scrolls, B / A / Start / Back / Esc closes it
  and the menu carries on. While it is up the game is told nothing is pressed, on pad, keyboard and wheel.
  **F7** opens the same list anywhere and closes it. An unlock shows the SDK's notice at the bottom right.
  The list is drawn in the settings' font and text size.
- **One thing found on the way:** the list read the pads through the game's own path, where a lone Start
  is held back for the Start+Select chord and then replayed; closing the list with Start made the game
  open it again 70 ms later. The list now reads the pads raw.
- **A freeze on Linux / Steam Deck, found before any release and fixed.** The first time the unlock
  notice or the list drew an achievement icon, the picture stopped for good on a Steam Deck. The SDK's
  dialogs make an icon's texture while they draw, which is inside the overlay pass, after the swapchain
  image was acquired; an upload there is the RADV fault the overlay's font has been warmed around since
  August (D3D12 tolerates it). `PlumeImmediateDrawer::CreateTexture` now only makes the texture when it
  is called there and fills it at the next EndFrame (`FlushOverlayUploads`, `src/dt_plume.cpp`); until then
  its draws are left out, so an icon appears one picture late. Any dialog that shows a new picture is
  covered, not just these two.
- **The unlock notice only exists while it shows.** As first written it stayed registered with the
  overlay for the whole session, which made the overlay build an ImGui frame for every picture and take
  the window's key and mouse events on another thread than the one that draws (found by a code review
  the same day). Unlocks now wait in an inbox and the notice is made for them and removed afterwards.
- **The line of keys at the start is back** ("F4 or Start+Select - Settings | F11 - Fullscreen | F7 -
  Achievements", ten seconds at the top of the first pictures). The SDK shows such a line under its own
  presenter only, so it went away when the native renderer became the default. `startup_hint = false`
  under `[Display]` (or "Key hints at start" in the F4 settings) turns it off. The shipped `daytona.ini`
  has the key (149 lines).
- **Records.** Nothing changed, but it is now written down: the game keeps its Ranking tables, with the
  name entered after a ranked finish, in its own save, and they are there at the next start.
- **Checked, on Windows, by scripted pad and screenshots:** the list from the menu at 1280x720, scrolled,
  closed with B, the menu moving again; opened again and closed with Start (no second opening); the list
  by the F7 path at 1280x800 over the title screen, closed with Start without the game starting, and
  opened and closed by the key; the notice for one achievement (test switch `DT_ACH_TOAST_TEST`, nothing
  unlocked); the line of keys shown, and absent with `--show_startup_hints=false`; a race, 0 errors.
  **On the Steam Deck, through Steam, 1280x800 at 90 pictures a second:** the line of keys; the notice
  and the list with their icons (test switches), the picture running on at 90 afterwards, 0 errors.
  **Not checked:** earning an achievement in play; the real F7 key (the test switch
  `DT_ACH_KEY_SCRIPT` stands in for it); a real pad or wheel on the list. The notice's text is small on
  the Deck's screen (the SDK's own font and box).

- **Assign no longer takes a pedal that was held down as it started.** Such a pedal looks, when it is let
  go, exactly like one being pressed the other way, and the setting came out upside down. A pedal axis that
  moves and does not come back within three seconds is now not assigned, and the page says: "The pedal did
  not come back. Let go of it, press Assign, then press it down once and let go." (Steering is as before:
  a wheel turned and held is the answer.) SDK: `WheelCaptureStatus::kNotReleased`.
- **Pedals that share one axis** (Thrustmaster's "Combined" setting) cannot be read on auto, and nothing
  on the page said why a pedal sat at 50 %. Under the bars the Steering wheel page now says so and what to
  do (set them to "Separate" in the wheel's software, or Assign each pedal), whenever a pedal on auto does
  not rest at an end of its axis. Auto still cannot read them: which half is which pedal is not known for
  any wheel here.
- **The daytona.ini in the zip is the file the game writes for a new install.** They had drifted: the zip's
  lacked `settings_text_size` and `aspect_ratio` and three comments differed (the vsync one was wrong in
  both: it called vsync a setting of the emulated renderer only, or of Windows only). The writer's text is
  corrected and the shipped file is now its output; `scripts/stage_release.ps1` asks the built exe for a new
  file at every release and refuses if the two differ.
- **More screens looked at in 16:10** (a 1280x800 window): the Results screen and "GAME OVER" at the end of
  a race that ran out of time, the Ranking tables and the "Try four views" page of the attract mode, and
  Multiplayer, which only shows the game's own "You do not have sufficient Xbox LIVE privileges" box (there
  is no lobby to reach in this port): nothing cut off. Not reached: name entry, which needs a ranked
  finish.
- **A new daytona.ini has `stick_log`.** "Save to config" wrote that line under `[Diagnostics]` and a
  freshly written file did not have it. It is in the writer and in the shipped file now (146 lines).
- **Housekeeping.** `dist/RUN.ff.txt`, the readme of the first friends-and-family beta, is gone: it told
  people to install the Visual C++ Redistributable and that the Linux build stalls, and nothing shipped or
  referenced it. Five stand-ins in `src/stubs.cpp` for calls the game does not import are gone as well
  (`XUserWriteAchievements`, the two `XUserCreateStatsEnumeratorBy*`, `XamShowMessageComposeUI`,
  `NetDll_XNetUnregisterInAddr`); each was compared with the import list in `generated/`.
- **What was checked, and how.** A stand-in T300RS: Assign with its accelerator held down from before the
  press, then let go: "moved and did not come back in 3 s ... nothing assigned" and the message on the
  page; then a press and release: "setting 2-". A stand-in whose brake axis rests mid-way: the hint on the
  page, the brake at 50 %. The staging script run into a scratch folder: "the same 143 lines"; with one
  line of daytona.ini changed: refused. **Not checked:** a real wheel; real "Combined" pedals.

## v1.2.12 — 2026-12-17

Windows and Steam Deck / Linux (the macOS version is on hold; v1.2.7 is its newest build).

A 16:10 picture, so a Steam Deck's 1280x800 screen is filled with no bars. Not built or run on a Mac.

- **`aspect_ratio` goes down to 16:10** (it went from 16:9 upward): `16:10` in daytona.ini and in the F4
  list, and `auto` takes it from a 16:10 window. The game is told that its 1080-line screen is 1728 wide
  (the same hook that tells it 2520 for 21:9): it draws a taller view, and its 2D, authored 1920 wide,
  loses 96 px at each side, which is the room it had to spare: the title, the menus, Circuit Select and
  the race HUD all still fit. Narrower would not (4:3 cuts 240 px off each side, the lap counter and the
  position with it), so 16:10 is the limit: a 4:3 window on `auto` gets a 16:10 picture with bars.
- **The frame for a 16:10 picture keeps its width and gains lines**: 1280x800 at 1x (2560x1600 at 2x), which
  on a Deck is the screen pixel for pixel; `internal_resolution_scale = window` gives the same there.
- **A new install on a Steam Deck** (Steam sets `SteamDeck=1`) **writes a daytona.ini for its screen**:
  `resolution = 1280x800` (the old 1920x1080 window was drawn half as large again and shrunk by the Deck),
  `aspect_ratio = auto`, `refresh_rate = display` (90 pictures a second on an OLED model, the game's speed
  unchanged). A daytona.ini that exists is not touched: to get it on an installed copy, set those three
  lines, or pick them on the F4 screen and "Save to config".
- **What was checked, and how** (Windows, the autopilot): a 1280x800 window with `16:10`, and with `auto`
  at 1x and at `window`: a 1280x800 frame, no bars, the title, Main Menu, Extras, Circuit Select, "Gentlemen
  start your engines" and a race looked at in pictures, nothing cut off; a 4:3 window: a 16:10 picture with
  bars; from 1280x800 to fullscreen on a 3440x1440 monitor and back: 1.6 > 2.39 > 1.6 while running; a
  16:9 window: unchanged (1280x720). On a Steam Deck (an OLED model, Gaming Mode, started through its Steam
  entry): `auto` at 1280x800 gives a 1280x800 frame at 90 pictures a second, and screenshots of the Deck's
  own screen (title, Circuit Select, a race) have no black row at the top or the bottom and nothing cut
  off. **Not checked:** the results and name entry screens and the
  multiplayer lobby at 16:10; the "Rolling start" banner at the very edges; `hud_position = edges` (it does
  nothing below 16:9).

## v1.2.11 — 2026-12-17

Windows and Steam Deck / Linux (the macOS version is on hold; v1.2.7 is its newest build).

Steering wheel, from the T300RS owner's tests of v1.2.9 (issue 8: three comments, five logs, the last with
`log = true`). **Still nobody here with a wheel: every change below is checked from logs only.**

What he reported: the Centring spring test pulls the rim back (the first spring felt on that wheel); "Push
left" turns the rim right and "Push right" left, while in a race the kick of a wall goes the right way;
with `force_feedback_flip_push = true` the test buttons are right and the race's kick is reversed; in a
race no centring at all; after a while in the settings all three tests answered "The wheel refused it.
(Haptic error Unable to create effect)" until the game was restarted; the D-pad rows could not be
assigned; "an obvious dead zone" in the steering; and the steering lost for a while after leaving the
track.

- **The test buttons push the way they say.** On his wheel a negative SDL level turned the rim right, so
  on SDL's steering axis a positive level is a push to the LEFT, the opposite of what `PushLevel` assumed
  since 2026-12-14. The rule is turned around and so are the names of the game's two push effects (the
  unflagged one is the push to the right), which leaves the levels the game's effects are sent at exactly
  as they have been since v1.2.6 (effect 1 +32767, effect 2 -32767 at full strength): only the tests, and
  the words in the log, change. His third test is the proof that this is the right half to change: the
  race was right and the tests wrong at the default, and the switch turned both. **Anyone who set
  `force_feedback_flip_push = true` to make the test buttons right should set it back to `false`.** Not
  known: the sign on Linux, or on a wheel of another make.
- **A refused effect gets the wheel's force feedback opened again.** His log shows the tests accepted at
  20:22, eleven minutes of nothing, then every test refused with the game's own effects still loaded and
  none playing, and all well after a restart. In those minutes he read his driver's settings out of
  Thrustmaster's control panel. A control panel takes the wheel to play its own test forces, and the
  device then refuses new effects from the program that had it: that is my reading, not something the
  log proves. `RecoverHaptic` closes and opens the haptic device (which takes it back and makes the game's
  effects again) when a test effect is refused or one of the game's will not start: at most every three
  seconds, and for the game's effects at most twice in a row without success, so a wheel that simply
  cannot play one effect is not reopened for ever. A test button always gets one. If it is still refused,
  the page says to close the wheel's control panel.
- **Pressing the wheel's own D-pad during Assign** ends the wait at once with "it is the D-pad already,
  nothing to assign" (the D-pad is a hat, read by itself; the capture only looked at buttons and timed
  out after eight seconds with the press showing in green). Only a D-pad that moves during the capture
  counts, so a hat that does not rest in the middle cannot end every capture.
- **A T300RS gets its button order on auto** (044F:B66E, from his list): cross 5, circle 4, square 3,
  triangle 2 as A, B, X, Y; right paddle 1 and left paddle 0 as shift up and down; Start 7, Select 6.
  Other wheels keep the Logitech order.
- **Why he feels no centring in a race: measured, not changed.** His last log has the spring (effect 4)
  running for the whole of the driving, stopped only for the pushes; the game's gain while driving is 10
  to 12 of 31, so since v1.2.8 it goes out "scaled to 32-39 %" (coefficients about +11,600 to +12,700,
  saturation 23,000 to 25,400), and his driver's master gain of 39 % comes on top. A spring's pull grows
  with the distance from the middle, so near the middle that is next to nothing; the test plays it at
  full, and that he feels. The remedy to try is Force feedback strength at 300 % (and Centring spring
  strength at 200 %); the docs say so now. Whether the default should be higher waits for his answer (a
  G923 owner had the opposite trouble).
- **A review of the whole wheel stack before this release** (three readers, one each for the input half,
  the force-feedback half and the port's side, then a second pass over the fixes) found these, all fixed:
  - *A pedal axis that has not reported yet read as half pressed.* His log has it for the first quarter
    second (axes 0, then 32512 at rest, untouched); a device that reports only changes would read half
    throttle and half brake until each pedal was first touched, also with a setting like `2-`. A plain 0
    that has never been anything else is now a released pedal, and `auto` takes the resting end from the
    axis's first real value: at the bottom only for a value within 4000 of that end, so a hard first press
    on such a device cannot turn a top-resting pedal upside down. The repeated "first reported 0 ... may
    read half pressed" warning in his log is gone with it. The settings page describes a pedal by the same
    rule, on the device the setting names.
  - *A collision push could come back and stay on* after the wheel was unplugged in the middle of one and
    plugged in again: the title's "wants" are frozen while the wheel is out, so a push is no longer among
    them.
  - *A refused update of an effect* (strength, the game's gain) was not recovered and logged six lines a
    second: it now gets one reopening of the force feedback, and is said once per effect.
  - *Switching "Light steering" or taking the centring to or from 0 restarted every playing effect*; now
    only the one the setting is about.
  - *An Assign whose page was left* (another category, the search box, F4 closed) never ended, and B then
    cancelled it for ever instead of closing the settings: it is cancelled half a second after the page
    stops being drawn.
  - *A wheel setting cleared to nothing was not saved* (the old line stayed and came back): it is written
    as `auto` (axes, buttons) or empty (device).
  - *The stick settings' text was read on the game's thread* while the settings screen could be writing
    it: they are turned into numbers on the thread that writes them.
  - `wheel_dry_run`, the test switch, could be ticked under "Show advanced settings" and left player 1 a
    wheel nobody holds: hidden.
  - The kernel's XInputdFF calls answered "pending" to a caller that passed no XOVERLAPPED: they answer
    success (Daytona passes one; nothing changes for it).
  - Docs said the keyboard and a gamepad "keep working beside" a wheel. Their buttons and the menus do;
    in a race the game steers and reads the pedals from the wheel alone.
  Found and left for now: Assign takes a pedal that is held down as it starts for its resting position
  (press it after pressing Assign); Thrustmaster pedals on "Combined" read wrongly on auto (use
  "Separate", or Assign); a pedal set or shifter that SDL takes for a gamepad cannot be assigned; the
  Centre dead zone also applies to the game's short uncentring spring; and the shipped daytona.ini lacks
  two keys the game writes into a new one (`aspect_ratio`, `settings_text_size`), as before. The readers
  found nothing wrong in the code that reads and writes the game's memory, the steering lock and gear
  logic, the arithmetic of the forces, or the locking.
- **Not changed, and why.** The steering dead zone he noticed is the game's own for a wheel: 5 % of the
  wheel's input does nothing and full lock is reached at 65 % of it (the player block's +248 and +252);
  whether the game's options can change it is for him to look. The steering "lost" after leaving the
  track: for those 27 seconds the log has the wheel read from full left to full right, the accelerator at
  0 and the game in its standing-still force mode, so the port's input was getting through and it is the
  game holding the car.
- **A Debug page in the F4 settings**, so a report needs no daytona.ini edited (the tester had to add
  `log = true` by hand before his log showed anything of the race): "Wheel log" and a new "Stick log"
  (`[Diagnostics] stick_log`, what `DT_STICK_LOG=1` does) as switches that take effect at once and are
  kept by "Save to config"; this run's log file and its folder; "Open the logs folder" (not in the Deck's
  Gaming Mode, where a file manager would open behind the game); "Mark the log", which writes a numbered
  line to find a moment by. SDK: the settings dialog takes several sections of the app's own
  (`SetSettingsOverlaySection` kept one and the second replaced the first).
- Docs: Thrustmaster's control panel must have the pedals on "Separate"; raise Force feedback strength if
  the race's forces are weak; keep the control panel closed while playing; reports are made from the
  Debug page.
- **What was checked, and how.** With the no-device wheel: the game's effects 1 and 2 are logged at +32767
  and -32767 as in v1.2.9, now named left and right; "Push left" sends +32767 and "Push right" -32767
  (v1.2.9: the reverse), pressed with a scripted pad. A stand-in joystick with the T300RS's ids gets the
  button order (said once) and drives a race with no error lines. The Debug page driven with a scripted
  pad: both switches (the stick lines start at once), two marks in the log, the log's name and folder
  shown, the folder opened. A second reader went through the wheel change twice and found three things
  my own reading had not, all fixed: a reopening started from inside the opening of a wheel that was
  plugged back in made every effect twice and left the first copies playing; a reopening that failed left
  the wheel without forces for good (it is now tried again every ten seconds for two minutes, and by a
  test button) and a test then claimed to have played; and while the device was lost the game's calls
  were dropped, so it would have come back with the effects of the moment it was lost (they are recorded
  now). My own reading found the endless reopening of a wheel that simply cannot play an effect, and a
  D-pad that does not rest in the middle ending every button capture. After the whole-stack review: a stand-in wheel whose pedals have not reported reads both at 0.00 (0.50
  before) with no warning; an Assign left on another page is cancelled and B then closes the settings;
  races with the no-device wheel, with changed stick settings, and plain, with no error lines. **Not
  checked:** anything on a wheel; the reopening in any of its branches (it needs a device that refuses);
  the D-pad message (the stand-in has no hat); a device that reports a pedal only when it moves.

## v1.2.10 — 2026-12-17

Windows and Steam Deck / Linux (the macOS version is on hold; v1.2.7 is its newest build).

Stick steering settings, and a fix to the Windows build scripts. Not built or run on a Mac.

- **What the game does with the stick by itself** (read from the recompiled code, measured with the new
  dev switch `DT_STICK_LOG=1`): the raw stick is scaled to -1..1; a dead zone of 9 % around the centre is
  dropped and the rest stretched back over the whole range (the number is a float in the game's pad record,
  +60); then `sub_8214A598` makes the target `|stick| ^ p` with `p = 2.0 - 0.1 x pedals`, so the stick is
  squared (half stick is a quarter of the steering), and moves the steering it holds toward that target by
  a limited step each frame, slower on the throttle. A wheel does not go through that last function.
- **Three settings on those three points** (`src/dt_stick.cpp`; rows on the first page of the F4 settings,
  `[Controller]` in daytona.ini, all live):
  - **Stick dead zone** (`stick_dead_zone`, 0 to 30 %, default 9): written where the game keeps its own
    number, after every pad update, so the game's own arithmetic does the rest. At 9 the game's constant
    is used bit for bit.
  - **Stick steering response** (`stick_response`: `direct`, `quick`, `game`, `gentle`; default `game`):
    the whole curve's exponent becomes 1, 1.5, 2 or 3 by raising the stick to exponent / 2 just before the
    game squares it. `direct` is a straight line.
  - **Stick steering speed** (`stick_speed`: `slower`, `game`, `faster`, `fastest`; default `game`): the
    step the game took toward its target is made 0.6, 1, 1.6 or 3 times as long, never past the target (the
    target is worked out again with the game's own constants; a step that does not lie between the old
    value and the target is left as the game made it).
  At the defaults nothing is written and nothing is changed. The steering keys go the same way as the stick
  (to the game they are the stick): held, they are full lock under any response; their 120 ms ramp passes
  through the response and speed settings like a stick being pushed. The menus read the raw stick and are
  not affected.
- "Save to config" on a daytona.ini from an older version writes a new section's name as the shipped file
  spells it (`[Controller]`, not `[controller]`).
- **Build scripts:** `build.ps1` and `scripts/stage_release.ps1` move a Unix tool set that has put itself
  first on the PATH (devkitPro's installer does: its `msys2\usr\bin` holds a `cmd`, a `git`, a `cmake` and a
  `link` of its own) to the end of their own process's PATH. With it first, `cmd /c` ran a file that is not
  the Windows command processor and the build did nothing, with an empty exit code.
- SDK: a developer switch `REX_PAD_SENSOR_PROBE=1` that logs whether SDL sees motion sensors on each pad
  and a few readings (for finding out whether tilt steering is possible on a given set-up). Nothing reads
  the sensors otherwise.
- **Gyro (tilt) steering was looked at and not built.** The probe on a Steam Deck in Gaming Mode: started
  through its Steam entry, the game is given Steam's stand-in pad ("Steam Deck Controller", a Steam handle
  set), which has no gyro and no accelerometer as SDL sees it; started outside Steam, SDL finds both
  sensors on the Deck's own controller but every reading is zero. So the port cannot read the Deck's
  motion sensors the way players start it. Steam's own controller settings for the game can turn the gyro
  into left-stick movement, which the stick settings above then apply to. A pad with sensors on a PC with
  no Steam Input in between (DualSense, Switch Pro) was not tried: none was connected.
- **What was checked, and how** (Windows, the autopilot's own stick, `DT_STICK_LOG`): at the defaults the
  logged numbers are the game's own (stick 0.197 gives a target of 0.039); dead zone 20 / direct / fastest:
  the pad record holds 0.20, a stick of 0.0655 is shaped to 0.256 and the steering goes to 0.0655, in steps
  three times the game's and not past the target; dead zone 0 / gentle / slower: the record holds 0, a
  stick of 0.260 gives a target of 0.0175 (its cube) in steps 0.6 times the game's; the three rows show on
  the F4 screen; a changed value is saved to and read from daytona.ini.
- **What was not checked.** A hand on a stick: whether any of the choices feels better than the game's own
  is not something a log shows. The rows changed with a pad (they are the settings screen's ordinary number
  and list rows). A second player's pad.

## v1.2.9 — 2026-12-16

Windows and Steam Deck / Linux (the macOS version is on hold; v1.2.7 is its newest build).

Dynamic resolution: the game drawn at the window's own size, and the picture following the window while the
game runs. Native renderer only; not built or run on a Mac.

- **`internal_resolution_scale = window`** (F4: Internal resolution > "Window size"). The frame the game is
  drawn into is the largest picture of the game's shape that fits in the window, pixel for pixel, instead
  of 1280x720 times a whole number: a 1600x900 window gets a 1600x900 frame, a 3440x1440 screen with
  `aspect_ratio = auto` a 3440x1440 one, and the present is a copy and not a scale. The default is still
  `1`.
- **The frame follows the window.** Resizing the window or F11 rebuilds the frame at the new size while the
  game runs (`ResizeFrameTargetLocked` in `src/dt_plume.cpp`): at a guest Swap, once the size has stood
  still for six Swaps, with the old picture carried over (scaled) into the new targets so that a screen the
  game does not redraw is not left black. The resolve mirror, its views in the texture heap and the
  present's descriptor are rebuilt with it. A frame that is not a multiple of 64 pixels across gets a
  padded readback row.
- **`aspect_ratio = auto` follows the window too.** It used to be the shape of the window as it opened. Now
  the picture takes the window's new shape when that changes (four Swaps after it stood still): the running
  display mode's record is rewritten between two frames (`dt_aspect::OnGuestSwap`), which the 3D camera, the
  HUD and the menus pick up by themselves, and the 2D layout object (traffic radar panel, course map), which
  keeps its own copy of the width, is given the new one and has the game's own `sub_821AE418` work its sizes
  out again (`SyncLayoutToMode`; guarded: it first checks that the function gives the existing sizes back).
- **Both rows of the F4 screen take effect at once.** Internal resolution and Aspect ratio no longer say
  "restart to apply" with the native renderer; "Reset all to defaults" applies them at once too, and "Save
  to config" writes `window`. Under Internal resolution the screen shows the size being drawn ("drawn at
  1600 x 686").
- Dev switches: `DT_PLUME_SCALE=<n or window>`, `DT_PLUME_SCALE_SCRIPT="30:window,50:3"`,
  `DT_ASPECT_SCRIPT="52=16:9,94=21:9"`, `DT_FULLSCREEN_SCRIPT="30:1,41:0"` (fullscreen and back with no key
  press), `DT_PLUME_RESIZE_DUMP=<folder>` (the frame right after a carry-over, as a BMP).
- **What was checked, and how** (Windows, RTX 3080, a 3440x1440 monitor; the autopilot, no hands): scripted
  changes 1x > window > 3x > window > 1x in menus and in a race on D3D12 and on Vulkan, no error lines, the
  carried-over frames dumped and looked at (on Vulkan the first attempt was upside down; fixed with the same
  flip the present uses); a window at `window` going fullscreen and back, in the menus and in the middle of
  a race, with `auto`: 1600x900 at 16:9 > 3440x1440 at 2.39:1 > back, on both backends, one rebuild per
  change; the shape changed in a race by script (16:9 <> 21:9), with the radar panel and course map in
  place afterwards (before `SyncLayoutToMode` they sat where the old screen's middle was), and the same
  with `hud_position = edges`; both F4 rows
  changed with a scripted pad alone; `window` saved to and read from daytona.ini. Linux: a development
  AppImage built in the Ubuntu 22.04 userland from these changes reached a race there and on Ubuntu 26.04
  (WSL) with no error lines; on a Steam Deck (Gaming Mode, 1280x800, the real driver) the scripted changes
  1x > window > 2x > window and 16:9 > 21:9 > 16:9 in a race went through with no error lines (`window` on
  the Deck's own screen is 1280x720, the same frame as 1x).
- **What was not checked.** Dragging the window's edge by hand (the tests used fullscreen switches and
  scripts); a monitor of another shape or more than one monitor; a Deck on an external screen; pictures
  from the Deck run (its log only); the multiplayer lobby, results and name entry screens at a changed shape; how a weak graphics
  card copes with a large window (the frame is as large as the window, so a 4K window is a 4K frame);
  anyone's eyes on a whole race after a change.

## v1.2.8 — 2026-12-16

Windows and Steam Deck / Linux. **The macOS version is on hold from this release on:** no macOS build was
made, v1.2.7 is the newest one, and the changes below were not built or run on a Mac.

Steering-wheel force feedback, after two more reports from real wheels. **Nobody here has a wheel: no force
was felt by anyone for any of the changes below.**

What the reports said. A Logitech G923: "The FFB strength option seems to do nothing", and the wheel keeps
going left and right by itself, so the car is hard to keep straight; he asked for a dead zone. Earlier, a
Thrustmaster T300RS: the collision kick is felt, no centring at all. What the code did: the game makes six
effects and sets an overall gain of about half (15 of 31); while driving it runs a spring at full
coefficients (+127) and an inertia with negative coefficients (-127), which pushes the rim along the way it
already moves. The springs went to the wheel at full coefficient and saturation with no dead band, and on a
wheel with a gain control (the G923 has one) the strength setting reached it only as the wheel's overall
gain (`SDL_SetHapticGain`). A driver that does not apply that gain to a spring leaves the setting doing
nothing to it, which fits the G923 report; a full-strength spring with no dead band plus a negative inertia
on a strong wheel fits the left-right hunting. Both are inferences from the code and the reports, not
measurements.

- **The strength setting now scales every force, on every wheel.** The game's gain times
  `force_feedback_strength` is put into each effect's level, coefficients and saturation by the SDK
  (`thirdparty/rexglue-sdk/src/input/sdl/sdl_wheel.cpp`), and a wheel with a gain control is set to 100 %
  once and left there, so the result no longer depends on what a driver does with its gain. Changing the
  setting while the game runs updates the effects in place (`SDL_UpdateHapticEffect`). Each value is still
  clamped at the wheel's full force. The test buttons follow the same rule (they no longer change the
  wheel's gain while they play). For an app that does not use the new settings the only change is this
  move from the device gain to scaled effects.
- **Centring spring strength** (new; `[Wheel] force_feedback_centring`, SDK cvar
  `wheel_force_feedback_centring`, percent, default 100, 0 to 200): the game's centring spring alone, on
  top of the overall strength, so the spring can be calmed without losing the collision kick. 0 leaves the
  spring out altogether. The game's second spring, with negative coefficients (a short "uncentring" burst),
  is not a centring spring and is not touched by it.
- **Centre dead zone** (new; `[Wheel] force_feedback_dead_zone`, SDK cvar `wheel_force_feedback_dead_zone`,
  percent of the wheel's travel either side of the centre, default 0 = as before, 0 to 25): SDL's condition
  `deadband` on the game's springs, where they do not push. N % is sent as N % of 0xFFFF (SDL's DirectInput
  and Logitech drivers take half of it either side of the centre).
- **Light steering while driving** (new; `[Wheel] force_feedback_light_steering`, SDK cvar
  `wheel_force_feedback_light_steering`, default `true` as the game asks): off, the game's negative inertia
  is not played (it is stopped on the wheel while the game runs it, and played again when switched back on).
- **On the F4 Steering wheel page**, above the force feedback tests: Force feedback strength, Centring
  spring strength and Centre dead zone with - / + buttons (steps of 10, 10 and 1), and Light steering while
  driving as a check box, all reachable with the pad alone and live. The three new settings are also rows
  of the Input list. The Centring spring test uses the centring strength and the dead zone too. "Save to
  config" writes the three new keys, "Reset all to defaults" resets them; daytona.ini, the default ini and
  both RUN.txt describe them.
- **The log shows what is sent.** Each "force feedback effect N: ... -> SDL ..." line now gives the
  scaled coefficients and saturation, the dead band and the scale in percent (and the centring strength for
  the centring spring); a setting changed while the game runs logs each effect again as it is updated
  ("effect 4 (spring, dead zone 5 %): -> ..."), and an effect a setting leaves out says so.
  The game changes its gain every few seconds while driving, so each such change now updates the six
  effects in place where it used to set the wheel's gain once; those update lines are logged only with
  `log = true` (or in the dry run), so a normal log is not filled with them.
- **What was checked, and how.** All with the dry-run wheel (`DT_WHEEL_PROBE`: no device, every effect
  logged as it would be sent). Linux build in WSL, run with no window (`SDL_VIDEODRIVER=offscreen`, the
  autopilot driving a race for 120 s), once per setting set: at the defaults the game's gain of 15 of 31
  becomes 48 % in every effect (spring +15855, saturation 31710); strength 50, centring 30, dead zone 5,
  light steering off gave constant force 24 %, centring spring 7 % (+2378, saturation 4757) with dead band
  3277, the uncentring spring 24 % with the same dead band, and in the race "start inertia (effect 5, left
  out: ...)"; strength 200 with centring 0 gave 97 % and the spring left out whenever the game started it.
  Windows build, in a window (1280x720, settings text normal and larger): the four new rows on the Steering
  wheel page, changed by a scripted pad alone (strength 120, centring 110, dead zone 1, light steering off),
  each change logged at once with the new numbers, "Save to config" writing the four keys into the [Wheel]
  section, and the Centring spring test at centring 30 % and dead zone 5 % sent with coefficients +9830 and
  dead band 3277. The build tree's daytona.ini was put back after every run.
- **What was not checked.** A real wheel, so any force at all, and whether a wheel takes
  `SDL_UpdateHapticEffect` on a playing effect smoothly; whether a G923's driver really ignored the gain
  for its spring (the reason for the first change is a guess from the report); whether these settings cure
  the left-right hunting on a G923; a setting changed in the middle of a race (it was changed in the menus,
  where the effects are already defined; the windowless run could not open the settings).

## v1.2.7 — 2026-12-14

The Steam Deck / Linux AppImage now starts on older Linux systems (glibc 2.35, Ubuntu 22.04, and newer),
and its file name no longer says "Linux".

- **What was wrong.** The AppImage was built on Ubuntu 26.04 (under WSL), so it asked for that system's C
  library, glibc 2.43, and used the system's C++ library, which had to be GCC 13's or newer. It started on
  a Steam Deck and on very new distributions only. Measured on the v1.2.6 file: glibc 2.43 was needed only
  for five float maths functions (`sqrtf`, `acosf`, `asinf`, `atan2f`, `log10f`), the rest stopped at 2.38.
  The AppImage catalogue's test, which runs on the oldest Ubuntu LTS still supported, failed for that reason.
- **What changed.** The AppImage is now built inside an Ubuntu 22.04 userland (the official ubuntu-base
  system unpacked into one folder and entered with `bwrap` as a user namespace: no admin rights, nothing
  installed on the build machine), with clang 20 from apt.llvm.org and cmake from Kitware, by the new
  `scripts/build_appimage_jammy.sh <git ref> <version>` (PORTS.md). It is built against LLVM's libc++
  instead of the system's libstdc++, and `libc++.so.1`, `libc++abi.so.1` and `libunwind.so.1` travel inside
  the AppImage next to the game, so the player's own C++ library no longer matters. They are shared
  libraries rather than linked into each binary because the game is five binaries (the program, the SDK
  runtime, two GPU plugins and Tracy) that pass C++ objects to each other; one copy of the runtime keeps
  that safe. Their licence is in the AppImage as `LLVM-runtime-LICENSE.txt` (also shown by `--notices`) and
  THIRD-PARTY-NOTICES.txt says so. One source change was needed: libc++ 20 has no `std::chrono::clock_cast`,
  so the stand-in the SDK already had for macOS (`include/rex/chrono/chrono.h`) now also applies to libc++
  builds; the Windows and macOS builds and a normal Linux build compile exactly as before.
  `recomplauncher.json` now says glibc 2.35, and RUN.txt in both downloads says glibc 2.35 or newer.
- **New file name:** `Daytona-USA-Deck-v<version>-x86_64.AppImage` (was `...-Linux-x64.AppImage`), as the
  AppImage catalogue asks. RecompLauncher still finds it: "Deck", "x86_64" and the .AppImage ending are what
  it looks for.
- **What was checked, and how.** Every ELF file in the AppImage was read with `objdump -T`: the newest glibc
  version asked for is 2.35 (the SDK runtime; everything else 2.34 or older), no libstdc++ version at all,
  and `ldd` inside the Ubuntu 22.04 userland finds every library. The AppImage was then run unattended
  (`DT_AUTOPILOT`, 120 s, mesa's software Vulkan driver, the window on the WSLg display) inside the Ubuntu
  22.04 userland and, the same file, on Ubuntu 26.04 (the Steam Deck's glibc, 2.43): both reached the
  swapchain, the menus and a race, with no error lines in the log and a clean exit.
- **What was not checked.** A real Ubuntu 22.04 installation (only its userland, in a sandbox, on WSL's
  kernel and display), a Steam Deck, any other distribution, a real GPU driver (only mesa's software one),
  and sound by ear.

## v1.2.6 — 2026-12-14

From the first detailed report by someone with a real steering wheel (a Thrustmaster T300RS with T3PA
pedals, issue 8): Thrustmaster pedals are right on automatic, the collision push goes the right way by
default, and the Steering wheel page can play test forces. All three systems.

Steering wheels, after the first detailed report from a real wheel: a Thrustmaster T300RS with T3PA pedals
(vendor 044F, product B66E; SDL lists it as a wheel and reads it as a plain joystick, 4 axes, 13 buttons, 1
hat). Its log and words said three things: on auto the brake worked as the accelerator and the other way
round; a collision pushed the wheel the wrong way until `force_feedback_reverse = true`; and the game's
centring spring and inertia were created and started without an error, yet he felt no centring and no
resistance. **Nobody here has a wheel: no force was felt by anyone for any of the changes below.**

- **Thrustmaster pedals right on auto.** Auto read accelerator = axis 1 and brake = axis 2 (Logitech's order)
  on every wheel read as a plain joystick. On the T300RS the brake is axis 1 and the accelerator axis 2
  (the clutch is axis 3; all three rest at the top, +32512, and go to -32768). Auto now looks the wheel's
  USB vendor up in a small table (`kPedalLayouts` in `thirdparty/rexglue-sdk/src/input/sdl/sdl_wheel.cpp`):
  vendor 044F (Thrustmaster) means accelerator 2, brake 1; every other make keeps the old rule, and an
  explicit `accelerator_axis` / `brake_axis` still wins. The table is per vendor, so other Thrustmaster
  wheels get the same order; that is a guess for any model but the T300RS. The log line that announces the
  wheel now ends with the layout auto uses and why ("pedals on auto: accelerator axis 2, brake axis 1
  (Thrustmaster's order: vendor 044F, from a T300RS report)"), and the Steering wheel page's "auto (axis N)"
  shows the axis read.
- **A collision pushes the other way by default, and `force_feedback_reverse` is retired.** The game's push
  to the left now goes out as a negative SDL level on the steering axis and its push to the right as a
  positive one: exactly what `force_feedback_reverse = true` sent until now. (That a positive level turns
  the rim to the right is inferred from this one wheel on Windows; no documentation says so.) The old key
  would now have meant the opposite of what it said, so it is retired: `[Wheel] force_feedback_reverse` is
  read and ignored, with one line in the log at start ("... is ignored: it was retired on 2026-12-14 ..."),
  and no longer written. The new key **`force_feedback_flip_push`** (default `false`; the SDK setting
  `wheel_force_feedback_flip_push`; F4 row "Turn collision push around") turns the push around for a wheel
  that disagrees. **What happens to an existing daytona.ini:** every shipped one has
  `force_feedback_reverse = false`; that line is now ignored, so such a wheel gets the corrected push. The
  tester's `force_feedback_reverse = true` is ignored too, and the new default is the push he set by hand,
  so his wheel stays right. Neither needs editing. The first "Save to config" replaces the old line, in its
  place under its comment (which still describes it), with `force_feedback_flip_push = <the setting now>`,
  `false` unless it was switched on in F4. The SDK keeps the old cvar `wheel_force_feedback_reverse`
  (hidden, ignored; an app that sets it to true gets the same one log line) so old configs still load.
- **Force-feedback test buttons on F4 > Input > Steering wheel**, so a tester can say what their wheel
  really plays: a line with the effect types the wheel offers (as SDL reports them, with its room for
  effects), **Centring spring** (a spring at full strength for 3 seconds), **Push left** and **Push right**
  (a constant force for 1 second that should turn the rim that way; they go through the same sign rule as
  the game's pushes, so "Push left" and the game's push to the left agree, and `force_feedback_flip_push`
  turns both), and **Stop**, below the pedal rows, reached with the pad like the rest. Each test is an
  effect of its own (the game's effects are not touched), with an SDL length of its own and removed when its
  time is up; it is at the strength setting (above 100 % it is the wheel's full force), and on a wheel with
  a gain control the device gain is 100 % while it plays and the game's gain is put back after. Force
  feedback switched off: nothing is sent, and the page and the log say so. Every test logs what was sent,
  the strength, the gain, whether the wheel accepted it (or its SDL error) and which of the game's effects
  were playing ("wheel: force feedback test Push left: SDL constant force on the steering axis, level
  -32767 ..."). Without a wheel, or on a wheel without force feedback, one line says so instead. SDK
  side: `InputSystem::GetWheelFFTestInfo` / `WheelFFTest` through the SDL driver under its lock (the
  overlay draws on the render thread), types in `rex/input/wheel.h`; an app that does not call them sees
  no change. The test spring is meant to answer the open question of the report: whether this wheel plays an
  SDL spring at all (his Thrustmaster control panel's spring setting, or our translation, are both still
  possible causes; nothing in the translation of the game's spring was changed).
- Checked on Windows at 1280x720 with the settings text at "Larger", the pad scripted (`REX_PAD_SCRIPT`):
  a fake T300 (`REX_FAKE_JOYSTICKS="Fake T300|044F:B66E|wheel|4|13|0,32512,32512,32512"`) with axis 2
  pressed then axis 1 (`wheel_log` lines: "accelerator 1.00 brake 0.00", then "accelerator 0.00 brake
  1.00"), the announcing line as quoted above, the page showing "auto (axis 2, reversed)" and "auto (axis 1,
  reversed)" and, the virtual joystick having no force feedback, the one line instead of the test rows; a
  fake 046D:C24F keeping accelerator 1, brake 2 ("Logitech's order"); without a wheel, the page's one line.
  In the dry run (`DT_WHEEL_PROBE=1`) the page has the test rows; the pad pressed Centring spring, Push left,
  Push right and Stop, and the log has each request as it would be sent and each ending. The game's two
  pushes as translated: with `force_feedback_reverse = true` (ignored) effect 2 (its push to the left) is
  level -32767 and effect 1 +32767; with `force_feedback_reverse = false` (ignored) and
  `force_feedback_flip_push = true`, +32767 and -32767, and the test pushes turned the same way (at strength
  50 %, ±16384). Save to config (`DT_SAVE_INI=1`) turned the old line into `force_feedback_flip_push =
  false` in the first case and `= true` in the second. **Not checked:** any real wheel, any force at all
  (whether the default push is now right on other wheels, whether the test spring is felt on the T300RS,
  whether a wheel accepts a seventh effect beside the game's six), a test with a game force playing, Linux,
  macOS and the Steam Deck.

## v1.2.5 — 2026-12-13

Steering wheels: pedals and buttons are set up by pressing them in the F4 settings, and pedals on a USB
cable of their own are read; and the F4 settings have a "Check for updates" button. All three systems.

Re-released the same day under the same number with the two update entries below added (the tag was
moved): a copy of v1.2.5 downloaded before about 04:00 UTC on 13 December lacks them and is not offered
the newer build by the updater.

- **The Updates page no longer starts with the cursor on "Download and install".** When a newer release
  with a download was found, the cursor went to that button as soon as the check answered, so one Enter,
  Space or A in a window that had only just appeared started an install. Seen on 2026-12-13: a test's
  Updates window came to the front while someone was typing in another program, and the key press
  started an install (against a stand-in server; it stopped at a missing file and changed nothing). The
  cursor now starts on "Back"; the install takes one deliberate move to its button. "Restart now" after
  a finished install and "Open the release page" keep the cursor as before. Checked on Windows against
  the stand-in server: with "v9.9.9 is available" and "Download and install" on offer, a picture of the
  page shows the cursor on "Back". **Not checked:** Linux and macOS (no install is offered there), and
  pressing the buttons by hand.
- **"Check for updates" in the F4 settings.** A player with a working install could not reach the updater
  from inside the game: it opened only with `daytona.exe --update` or from the set-up window, which shows
  itself only when the game data is missing. The small window at the top right of the F4 settings (the one
  with "Quit game", one more pane of the pad's LB / RB round) now has a **Check for updates** button below
  "Quit game" (`src/main.cpp`, `DaytonaSettingsDialog` and `ingame_update`). Pressing it asks GitHub once,
  with the same check as the Updates page (`recomp::update::Check`, on a thread of its own: the settings
  stay responsive and the game keeps running), and the answer shows below the button, wrapped to its width:
  "Asking GitHub for the newest release...", "You are up to date (...)", "vY is available (this is vX)", or
  the check's failure message with "Check the internet connection and try again." The answer is kept when
  F4 is closed and opened again; the network is contacted only when the button is pressed. When a newer
  release exists: on Windows a **Quit and update** button, which asks "Quit Daytona USA and open the Updates
  page?" with the cursor on Cancel (B or Cancel takes it back, to the same button), then starts the same
  program again with this run's command line plus `--update` and quits, so the set-up window's Updates page
  downloads and installs with the game not running (`daytona::launcher::RestartOnUpdatePage`,
  `src/launcher/launcher_dialog.cpp`; the test switches `REX_PAD_SCRIPT`, `DT_QUIT_AFTER` and
  `DT_OVERLAY_OPEN` are not passed on to it). On Steam Deck / Linux and macOS, what to do, the release
  page's address and **Open release page** (the browser, as on the set-up window; `DT_UPDATE_OPEN_PAGE=1`
  works here too). At the sizes where the window is the button alone (1280x720 at "Larger", a Steam Deck)
  it is as wide as its widest button and the settings dialog leaves that room free. `--update` and the
  set-up window's button are unchanged; `src/update/self_update.cpp` and the SDK were not touched.
- Checked on Windows at 1280x720 with the settings text at "Larger", F4 open at the start and a scripted pad
  only (`REX_PAD_SCRIPT="38:RB 39.5:RB 41:Down 42.5:A ..."`: RB twice to the window, Down, A), from window
  pictures and the log: against the real GitHub "You are up to date (v1.2.5; the newest release is
  v1.2.5)" (one of three tries hung past 8 s and was not answered before that run ended, as this network's
  DNS does at times; "Asking GitHub..." was on screen meanwhile); against a stand-in server on 127.0.0.1
  (`RECOMP_UPDATE_TEST_URL`) naming a v9.9.9, "v9.9.9 is available (this is v1.2.5)" and Quit and update;
  the question, B taking it back with the cursor on Quit and update, the question again, Left to Quit, A:
  the log says the program was started again with `--update`, the game ended, and the new process (the
  same command line plus ` --update`) showed the Updates page with "v9.9.9 is available"; it was then ended
  by hand. (In a second such run that page got a key press the test did not send, 0.8 s after it came to
  the front, which pressed its focused "Download and install": it stopped at the stand-in's 404 for the
  checksum and nothing was changed.) With nothing listening, "Could not check for updates: cannot connect to 127.0.0.1" and the hint.
  At 1920x1080 with normal text the window keeps its two lines of help and the answer fits on one line.
  **Not checked:** Linux and macOS (not built: the non-Windows lines compile only there), the mouse and the
  keyboard on the new buttons (ImGui buttons like the rest of the window; no clicks or key presses are sent
  in these tests), a real newer release, and the install itself after the hand-over.
- **Steering wheel: pedals and buttons set up by pressing them, in the F4 settings.** The first report from a
  real wheel (a Moza R5) was that the wheel buttons could not be remapped and the pedals did nothing. The
  settings showed the wheel's on/off, rotation and force-feedback rows but not which axis or button is
  which: a player had to edit [Wheel] in daytona.ini with numbers read out of the log. There is now a
  section **F4 > Input > Steering wheel** (`src/main.cpp`, `wheel_ui` and `DaytonaSettingsDialog::DrawWheelSection`):
  a row each for steering, accelerator and brake that shows what is set ("auto (axis 1, reversed)", "axis 0
  on Pedals (1DD2:100C)") with **Assign** (then press the pedal all the way down, or turn the wheel to the
  right; the axis that moved furthest from where it rested wins, its direction is the way it moved) and
  **Auto**; live bars of the steering, accelerator and brake the game reads; and a row for every wheel
  button (A, B, X, Y, Start, Back, shift up / down, gears 1 to 6, LB, RB, the stick presses, the d-pad) with
  **Assign** (the next button pressed on the wheel; whatever that name or that button had goes), **Clear**,
  a "held" mark and "All buttons to auto". B or Esc cancels a wait, which also gives up by itself after 8
  seconds. Results go into the existing `wheel_*_axis` / `wheel_buttons` settings in their existing format,
  so "Save to config" writes them to [Wheel] and "Reset all to defaults" puts them back to auto. Without a
  wheel the section says so in one line. Everything is reached with the pad alone (LB to the category tree,
  down to "Steering wheel", Right, then A), and with the mouse.
- **Pedals on a USB cable of their own.** Such pedals are a joystick of their own and were never read. An
  Assign watches the wheel and every other joystick that is not a gamepad, so pressing a pedal on a second
  device assigns that device's axis; it is stored as `vendor:product/axis` (`brake_axis = 1DD2:100C/0+`),
  which survives a restart and another plug order, and a plain number still means the wheel, so old ini
  files read as before. A device a setting names is opened at start (and when it is plugged in) and read for
  that pedal; buttons work the same way (`shift_up:1DD2:100C/0`). The SDK side (`thirdparty/rexglue-sdk`):
  `SDLWheel` keeps such devices open, and a capture interface goes through `InputSystem` and the SDL driver
  under the driver's lock (`GetWheelSetupInfo`, `WheelCaptureStart` / `Poll` / `Cancel`, types in
  `rex/input/wheel.h`); the overlay has a hook for a section of the app's own (`SetSettingsOverlaySection`).
  An app that uses none of these sees no change.
- **A pedal that rests at the centre of its range.** On auto a pedal's direction comes from the first value
  it reports, and a first value near the middle was taken as "rests at the top", so it read half pressed.
  Nothing on auto can tell such a pedal from one that was half pressed as the game started, so auto keeps its
  rule and now says once in the log which setting to change, with the values to try; the settings row
  shows "rests mid-way?". A new suffix, `half`, reads a pedal from the centre to the end it moves toward
  (`1+half`), and Assign writes it by itself for a pedal that rested near the centre and never went past it.
- Checked on Windows at 1280x720 with the settings text at "Larger", with a new test switch,
  `REX_FAKE_JOYSTICKS` / `REX_FAKE_JOYSTICK_SCRIPT` (`rex/input/sdl/sdl_fake_joysticks.h`): one or two
  joysticks that are not there, attached to SDL as virtual joysticks (so SDL and the driver read them with the
  same code as a real device) and moved on the same clock as `REX_PAD_SCRIPT`, which pressed every button in
  the overlay. Seen in window pictures and the log: steering assigned; the accelerator assigned on a
  reversed axis (`1-`); the brake on the second fake device (`1DD2:100C/0+`); the accelerator then on a
  pedal resting at the centre of the second device (`1DD2:100C/1+half`, 50 % at a quarter of the range);
  the bars moving with each; Shift up assigned to wheel button 7, cancelled with B, left to time out, and
  cleared; a "held" mark on B; Save to config writing [Wheel]; a new start with that [Wheel] opening the
  second device by itself and the game reading 100 % accelerator and 50 % brake from it (`log = true`);
  Reset all putting everything back to auto; the one-line message without a wheel; and the log warning for
  an auto pedal that first reported 0. **Not checked: any real wheel or pedal set** (a Moza R5 above all:
  whether its pedals are axes of the wheel or a device of their own, and which way they move), a wheel SDL
  reads through a gamepad mapping (an Xbox wheel), Linux, macOS and the Steam Deck.

## v1.2.4 — 2026-12-10

All three systems. A block of sky no longer goes missing on very wide pictures, the F4 settings' text
has a size setting (and is larger by itself on a Steam Deck), and an install through RecompLauncher
with "Skip Easy Setup" finds its data.

- **Wide picture: no more block of sky missing at the left of a race.** At 32:9 a black block could stand in
  the top left corner of a race for a second or more (about 90 to 120 px wide in the captures, as tall as
  the sky); by the same arithmetic 21:9 had it too, less often (not seen there in this round). The sky behind a race is four copies of a panorama (4096x2048 in
  the game's 1280x720 units), each an animation layer that draws a flat quad and four picture tiles; the
  game sets each layer's position, and the layer's quads are then drawn like every other 2D quad. With a
  wide picture this port moves 2D positions to the middle of the screen where they are drawn, and it did
  that twice for the sky: once for the layer's position and once more for its quads. So the whole sky sat
  too far right by the width of one side band (320 px at 21:9, 960 px at 32:9), and whenever the heading put
  the left copy's start less than that far left of the screen, the left of the screen had no sky: for 5 in
  100 headings at 21:9 and 16 in 100 at 32:9. It showed only while the sky was turning. With the sky
  standing still (driving straight), the renderer's "continue a menu panel to the screen's edge" took the
  first sky tile for a panel and laid a mirrored copy of it over the hole, so the hole was papered over
  with a mirror image of the sky next to it, which came and went as the car turned. Two changes
  (`src/dt_aspect.cpp`, `src/dt_plume.cpp`): the sky's position is no longer moved to the middle (its quads
  still are, once), and the renderer is told where the sky's four copies are and leaves their quads alone.
  Checked on Windows at 32:9 (`DT_ASPECT=32:9` in a 3840x1080 window, the autopilot's race), with two new
  dev switches: `DT_SKY_FORCE=<n>` holds the left copy n game pixels from the screen's left edge whatever
  the heading, and `DT_SKY_LOG` lists the placements. Before (the release's code with only those
  switches added): a race showed the block again, 91 px wide in one capture and 119 px a second later, and
  both widths are what "the sky starts at 1.5 x placement + 960" gives for the placements in the log at
  those moments (-579 and -561); a second race had no block in its captures at nearly the same
  placements (the sky was all but standing still in them, which is when the mirrored copy covers the hole:
  that reading was not proven for those captures); with the panel fill off (`DT_ASPECT_FILL=0`) and the sky held at -100 the block
  was 809 px wide (810 expected); with the fill on and the sky held at -566 the left 111 px were an exact
  mirror image of the next 111. After: held at -100 with the fill off, no block; held at 0, the sky starts
  exactly at the screen's edge; held at +20 (a deliberate hole) the block is 29 px, as 1.5 x 20 says; held
  at -566, the sky is pixel for pixel the same with the fill on and off. Three races with nothing held
  (two with `hud_position = edges`, one `centre`), each with the sky at -580 to -557 and turning, then at
  -331 to -43, in the seconds captured, which is where the block stood before: no block in any of the 21
  captures. At 21:9 (a 2560x1080 window): no block with the sky held at -100 and the fill off, and none in a
  race with nothing held. The menus' side fill is untouched: the title and the Main Menu at 32:9 and the
  title at 21:9 still have their bands, checkered strips and panels out to the screen's edges. At 16:9
  none of this code runs (a race was captured: as before). One race at 32:9 with `refresh_rate = display`
  (100 pictures a second) and `hud_position = edges`, the sky at -582 to -552 and then -308 to -78 in the
  captured seconds: no block. **Not checked:** by eye while playing; the other two courses and mirror mode
  (the sky there is assumed to be built the same way; if a course's sky had tiles of another size, the
  renderer would not recognise them and could mirror one again, though the sky would still cover the
  screen); Linux / Steam Deck and macOS (same code, not built or run); the before pictures at 21:9 (the
  release's code was not run again there).
- **Looked into and left as it is: the traffic radar behind scenery that is near the camera** (noted under
  v1.2.3). It is how the game draws, not a fault of the native renderer. The radar's dark panel is one quad
  that the game draws through its second view window at a depth of 1.5 units, depth-tested (less or equal,
  no depth write) against the same depth buffer as the main view, with no depth clear between the two
  windows (one clear a frame, before the scene); the radar's cars and the course map come in one
  draw of 49 quads with depths from 0.05 to 1.5 (going by what gets hidden, the cars are near 1.5 and the
  map near 0.05; that split is inferred, the dump lists only the draw's first corners). Every polygon of the main view carries one depth for all its corners, so a railing or wall
  polygon whose depth is under 1.5 covers the panel and the cars along its whole length, and almost nothing
  ever covers the map. Read from dumps of the draws (`DT_PLUME_MESHDUMP`) of frames with a railing across
  the radar: panel `depth=(1.5000,1.5000)` in the second window's projection, a main-view draw with
  polygons from 0.794 in front of it. The emulated renderer (`--gpu_plugin=xenos`) shows the same at the
  same place: in the rolling start, whose camera path does not depend on the driver, both renderers lose
  the whole radar inside the red car and both have the blue car over the panel's lower left corner; in the
  race the emulated renderer loses the panel against near walls too. (It also draws the panel solid black
  in many frames and loses parts of the course map, which the native renderer does not; those are its own.)
  Nothing was changed. Captures at 16:9 in a 1920x1080 window. **Not checked:** an Xbox 360.


- **The log names the key of each window-level bind, and a rebound settings key is now known to survive a
  restart.** A tester's F4 does not reach the game (issue 12), and the advice was: open the settings with
  Start+Back, Input > Keybinds > System, rebind "Toggle settings overlay", press "Save to config". That had
  been read from the code and never run; the worry was that the saved key is read before the bind exists
  (the bind is made late, after `daytona.ini` and the command line were read) and is then lost, or
  overwritten by the bind's default. It is not: nothing had to be fixed. The saved key is a flat line above
  the first section of `daytona.ini` (`bind_settings = F6`), the SDK keeps the value of a setting that does
  not exist yet, and the bind takes it when it is registered. The same holds for the SDK's own fullscreen
  bind (`bind_fullscreen`). What is new: one line in the log at start, `keys: bind_fullscreen = F11,
  bind_settings = F4`, read back from the binds themselves, with "(changed from F4)" after a key that is not
  the default, and a plain statement after a name that is not a key (the names are case-sensitive: `F6`, not
  `f6`; such a bind does nothing, and until now nothing said so). And a test switch,
  `DT_KEY_TEST="33:F4 41:F6"`: at those seconds a key-down for the named key is handed to the application's
  key handler on the UI thread, where the window delivers a pressed key, and the log says whether a bind took
  it. It sends nothing to any window. Checked on Windows in two runs. First run: both binds changed for the
  run (`REX_BIND_SETTINGS=F6`, `REX_BIND_FULLSCREEN=F9` in the environment), the settings opened at start, a
  scripted pad went to the bottom buttons and pressed "Save to config"; the saved file has `bind_fullscreen
  = F9` and `bind_settings = F6` in its flat block. Second run: started from that file with nothing in the
  environment; the log line reads `keys: bind_fullscreen = F9 (changed from F11), bind_settings = F6 (changed
  from F4)`, a capture of Input > Keybinds > System shows F9 and F6, each with its Reset button, a key-down
  for F4 and one for F11 were taken by no bind (the settings stayed open in the captures), and the key-down
  for F6 closed the settings. **Not checked:** a key pressed by hand, and so the step before the key
  handler (Windows delivering the key to the window, which is what fails for that tester with F4); a key
  captured with "Rebind" in the settings (the changed keys were set from the environment); pressing F9 (it
  would have put the window into fullscreen on a PC in use); `--gpu_plugin=xenos`, where the SDK makes the
  settings bind itself; Linux / Steam Deck and macOS. Known and left alone: `DT_SAVE_INI=1`, the test switch
  that saves at start, runs before the settings bind exists and so would write a file without
  `bind_settings` (read from the code, not run; the "Save to config" button comes later and does not have
  this); and "Save to config" also writes `game_data_root` and `user_data_root` into the flat block when
  they were given on the command line (seen in the saved file of the first run).
- **The F4 settings' text is readable on a Steam Deck, and has a size setting.** The settings' font was
  picked from the window's height alone (a 42nd of it: 22 px in a 1920x1080 window, 15 px at 1280x720),
  which is right while the window is shown as large as it is. On a Steam Deck in Gaming Mode it is not:
  a 1920x1080 window (what a new `daytona.ini` asks for) is shown on the 1280x800 screen at two thirds of
  its size, so the 22 px text came out under 15 px tall on a 7 inch screen, and since v1.2.3 that is where
  the settings are driven from, with the pad. Three changes. (1) The font's size is multiplied by how much
  the window is shrunk on its display: window size over display size, when that is above 1. 1920x1080 on
  1280x800 is 1.5, so 33 px, drawn 22 px tall on the Deck's screen. Steam Deck / Linux only (there the
  window and the display are both counted in X11 pixels; the display's size is read once, when the window
  opens). A window that fits its display is not touched, so nothing changes on a desktop monitor. (2) New
  setting `[Display] settings_text_size = normal | large | larger` (default `normal`: no change), also a
  "Settings text size" row in the settings' Display rows, where it takes effect at once; it is saved by
  "Save to config" and reset by "Reset all to defaults". Large and Larger are one and two steps up the
  font ladder (15, 18, 22, 27, 33, 40, 50 px). (3) Neither goes past a 32nd of the window's height (22 px
  at 720 lines, 33 px at 1080): the largest text at which the dialog still fits in a 1280x720 window with
  every row and its label whole, so on the Deck's 1080-line window Large and Larger add nothing to what
  (1) already gives, at some window heights Larger is the same as Large (1440 lines, for one), and from
  2100 lines up neither adds anything (the ladder ends at 50 px). With text that large the dialog wants the whole width of the window, where
  "Quit game" sits in the top right corner: when the two would overlap, "Quit game" is now the button
  alone (its two lines of help are its tooltip) and the dialog leaves that corner free. That was already
  the case, unfixed, in a 1280x800 window in v1.2.3. The dialog is also sized again when its font
  changes (it used to keep the size it first opened with, so F11 left a small dialog with large text or
  the other way round). The log says what was picked and why ("overlay: settings text is 33 px (window
  1920x1080, display 1280x800, shown at 1/1.50, settings_text_size = normal)"). The set-up window keeps the
  old rule. SDK: `SettingsDialog::SetReservedRight`, `kNaturalWidth` / `kNaturalHeight` / `kNaturalMargin`,
  and the re-layout; an app that does not call them gets the re-layout only.
  Checked on the Linux build in WSL (software renderer), from pictures of the window, with the settings
  opened at the start and a scripted pad (`REX_PAD_SCRIPT`): at 1280x720 and at 1920x1080 on the PC's own
  display the settings look as in v1.2.3 (15 and 22 px, "Quit game" with its help beside the dialog); with
  a new test switch, `DT_DISPLAY_SIZE=1280x800` (as if the window were on a display of that size), the
  1920x1080 window got 33 px, the dialog and the button side by side, and the cursor went down every row
  to the last, on to the bottom buttons, and round the panes with LB / RB; at 1280x720 the pad opened the
  new row's list and picked Larger (the dialog was sized again in the same picture), went down every row
  to the last with every label whole, and reached "Save to config", "Reset all to defaults", "Quit game"
  and its question; Large was picked and saved with the pad (`settings_text_size = large` in the file, 18
  px), read back at the next start, and reset to normal by "Reset all to defaults"; a 1280x800 window on a
  1280x800 display got 18 px and the button alone. Another test switch, `DT_SETTINGS_TEXT_SIZE=larger`,
  sets the size for one run. Checked after the release build on a Steam Deck (OLED, Gaming Mode, the
  v1.2.4 AppImage started through Steam): the log said "settings text is 33 px (window 1920x1080,
  display 1280x800, shown at 1/1.50, settings_text_size = normal)", so gamescope does report 1280x800
  as the display's size, and a picture showed the larger text with the settings opened, moved in and
  closed by scripted pad. On Windows the row was run at Normal and Larger in a 1280x720 window; on macOS
  it was built and the game ran, but the settings were not opened (rule (1) is compiled out on both).
  **Not checked:** by eye on the Deck's screen, whether
  22 px there is large enough; Large and Larger on a Deck; the emulated renderer's overlay (`--gpu_plugin=xenos`), which gets the same row and font; a
  window moved to another display after it opened; "Show advanced settings" at the larger sizes.
- **Under RecompLauncher with "Skip Easy Setup", the data went outside the game's folder.** Found by
  reading RecompLauncher's source (v0.95.0-beta.1) and redoing its steps by hand; see below. The launcher
  never runs an AppImage: it unpacks it into the game's folder in its library, deletes the file, and
  starts `AppRun` there with `--data_root={data}` (`{data}` is `recompdata` inside the game's folder) and
  with `RECOMPLAUNCHER_DATA` set to the same folder. That path was right. But for a game the player sets
  up by hand ("Skip Easy Setup") it starts `AppRun` with no arguments at all, and then `AppRun` took its
  own default, "daytona-data" beside the folder it is in: a folder next to the game's folder in the
  launcher's library, which the launcher neither backs up nor removes, and where the game was not found
  even when Easy Setup had unpacked it before. `dist/AppRun` now reads `RECOMPLAUNCHER_DATA` when no
  `--data_root` is given (after `DAYTONA_DATA`, before the folder beside it). `recomplauncher.json` needed
  no change: it passes the launcher's own schema (`docs/recomplauncher.schema.json`) without an error,
  and `daytona.AppImage` in `start.program` and `prepare.program` is turned into `AppRun` by the launcher
  once the AppImage is unpacked. Checked in WSL with the released v1.2.3 AppImage, as a reproduction and
  NOT with the launcher itself (it was not installed, and was not downloaded): the launcher's own checks
  of the file, redone from its source, accept it (type-2 AppImage, the runtime's section table, a
  SquashFS payload packed with zstd); unpacked with `unsquashfs` at that offset into "Recomp
  Library/Daytona USA" and never run as an AppImage, the folder has `AppRun` and `recomplauncher.json` at
  its top; the setup step, started as the launcher starts it (`AppRun --prepare --game=<package>
  --data_root=<folder>/recompdata`, in the game's folder, with `RECOMPLAUNCHER=1`, `RECOMPLAUNCHER_DATA`,
  `APPDIR`, `OWD` and `ARGV0` set and `APPIMAGE` not), unpacked the real package (162 files), printed 165
  `progress` lines, ended with 0 and left both `done` files; run again without the package it said
  "Already set up"; Play (`AppRun --data_root=<folder>/recompdata`) showed the title screen and the
  attract race, and wrote its log and saves in `recompdata` and nothing anywhere else. With no arguments
  the released `AppRun` made "Recomp Library/daytona-data" and opened the set-up window; the changed one
  used `recompdata` and found the game, and outside the launcher (no variable) it still uses the folder
  beside it. **Not checked:** RecompLauncher itself: its own SquashFS reader on this file, its download
  and checksum step, what it writes into `daytona.ini` for its settings, Big Picture mode, its Flatpak
  build, a Steam Deck. The fix is in this version's AppImage; v1.2.3's does not have it.

## v1.2.3 — 2026-12-10

All three systems. The F4 settings work with a controller alone, the race HUD can sit at the edges of a
wide screen, the HUD's moving parts follow the frame-rate setting, Steam Deck / Linux and macOS get the
update check, Steam Deck / Linux get a tear-free picture, and old logs are cleaned up.

- **The F4 settings can be used with a controller alone.** Start+Back opened the settings on a pad, but
  nothing in them could be moved or changed with it. Now, while the settings are open: the D-pad or the left
  stick moves the cursor between rows (and through the category list, where the settings shown follow the
  cursor); A ticks a box, opens a drop-down, picks an entry in it or presses a button; B closes a drop-down
  or steps out of a text box, and with nothing left to back out of it closes the settings; LB / RB step from
  pane to pane: categories, settings, the bottom buttons ("Save to config", "Reset all to defaults"), "Quit
  game". Right on a category goes to its settings. The cursor starts on the first setting, and a line at the
  bottom names the buttons when a pad is connected. "Quit game" asks first, with the cursor on Cancel, and B
  takes the question back. Every row of the simple view can be reached and changed this way except two
  kinds: a key is still bound from the keyboard (A on "Rebind" starts it, B gives up), and a number box
  (Monitor, the stick ramp) is changed with its - and + buttons, not typed. While the settings are open the
  game reads an untouched pad, so nothing moves underneath, and a button that is still held as they close
  (the B that closed them) is not passed to the game either. The keyboard and the mouse work on the settings
  as before, the keyboard still reaches the game while they are open, and Start+Back still opens and closes
  them and still quits when held for 3 s. SDK: the settings dialog asks the overlay drawer for gamepad
  navigation (the mechanism the set-up window already used), now in a gamepad-only form
  (`WantsKeyboardNavigation`, `GamepadStickMovesCursor`, `ImGuiDrawer::HasGamepadNavigation`); the gamepad
  drivers go quiet for the title while a dialog has the pads (`InputSystem::SetGamepadsClaimedCallback`; the
  XInput driver did not have this rule at all); `InputSystem::GetRawState` reads the pads regardless, for
  the Start+Back chord; `SettingsDialog::SetCloseHandler` and a pane round that an app's own windows can
  join. Any other app on this SDK gets the same navigation in its settings overlay.
  Checked on Windows with a new test switch, `REX_PAD_SCRIPT="54:Down 57:A 60:Start+Back 72:LDown"`: buttons
  and the left stick of a pad that is not there, held at those seconds, added where a real pad is read (the
  SDL input driver, behind the same rule that hides a real pad from the game, and the drawer's navigation).
  It types into no window. From window captures: with the settings open over the Main Menu the cursor went
  down the rows by D-pad and by stick, VSync was unticked, the Frame rate drop-down was opened and "Match the
  display" picked (the frame rate changed at once), the cursor went through the category list and across to
  a category's settings, LB / RB went round all four panes, "Quit game" asked and B took it back, B closed
  the settings, and in every capture the Main Menu's highlight was still on ARCADE; with the settings closed
  the next push of the stick moved it to EXTRAS and the next Down to MULTIPLAYER. In a second run Start+Back
  opened and closed the settings over the Main Menu, a Down in between moved only the settings' cursor, and
  the chord held with the settings open quit after 3 s. On the Linux build, run in WSL with the settings opened at
  the start and the same scripted pad, pictures of the window showed the cursor going down the rows, the
  Frame rate drop-down opened and closed, B closing the settings, the Main Menu's highlight on ARCADE all
  the while, and the next Down moving it to EXTRAS. **Not checked:** a real controller in the hand
  (every press above was scripted; a Steam Deck and a Mac ran the scripted presses too, see the last
  entry of this section); the XInput input backend (`input_backend = xinput`); a steering wheel's buttons (they do not
  move the cursor); "Show advanced settings". Known, and older than this change: the Start+Back press that
  OPENS the settings could reach the game first (in one of three runs Back took the Main Menu back to
  the title screen); that is the "Start+Back no longer reaches the game" entry below.
- **The moving parts of the HUD follow the frame-rate setting.** With `refresh_rate` above 60 the cars on the
  traffic radar, the course-map markers and the rev marker are now placed between game steps like the 3D
  scene, without a switch: what `DT_HUD_BLEND=1` did in v1.1.13 is on whenever the frame-rate mode is on and
  off when it is off (also when the setting is changed in the F4 settings while the game runs).
  `DT_HUD_BLEND=0` turns it off alone. Nothing else about it changed. Checked on Windows in one unattended
  race at `refresh_rate = display` (100 pictures a second) with no switch set: the log's `hud-blend:` lines
  counted 741 to 6,099 positions moved per 1,000 pictures once the race was on, and the HUD was whole in a
  capture; with `DT_HUD_BLEND=0`, and at 60, the log has no such line, and the lines start when the frame
  rate is switched to the display's in the F4 settings. **Not checked:** by eye, moving (it never has been);
  Linux / Steam Deck and macOS.
- **"Check for updates" on Steam Deck / Linux and macOS.** The set-up window's button and `--update` were
  Windows-only. On the other two systems they now do the check alone: GitHub is asked for the newest release
  (the same request as on Windows), and when one is newer the page says "vX is available (this is vY)", what
  to do with it (Linux: put the new AppImage where the old one is; macOS: get the new app), the release
  page's address, and has a button that opens that page in the browser (`xdg-open`, `open`). Nothing is
  downloaded or installed there, and the network is still only contacted when the player asks. No library was
  added: the request is made by running the system's own `curl` as a child process (no shell, 20 s at most,
  and without this program's own folder in `LD_LIBRARY_PATH`, which the AppImage's start script puts there),
  and the page says so plainly when `curl` is missing or there is no answer. `src/update/self_update.cpp` is
  the file shared with the sibling ports; only this port's copy was changed. Checked: the Linux build
  compiles in WSL (the v1.2.2 clone with every changed file copied in), and run there with `--update` and an
  empty data folder the log said "You are up to date (v1.2.2; the newest release is v1.2.2)" from the real
  GitHub; against a stand-in server on 127.0.0.1 (`RECOMP_UPDATE_TEST_URL`) that names a v9.9.9 it said
  "v9.9.9 is available (this is v1.2.2)", the page was captured, and with a stand-in `xdg-open` on the PATH
  and a new test switch, `DT_UPDATE_OPEN_PAGE=1` (as if the button was pressed), that stand-in was handed the
  release page's address; with no `xdg-open` the page said it could not open a browser; with no `curl` on the
  PATH it said "this system has no curl program to ask GitHub with"; with nothing listening it said the
  request timed out. On Windows the Updates page still answers as before. **Not checked:** a Steam Deck (Game
  Mode has no browser to come up; the address is shown for that), the AppImage itself, macOS (not built, not
  run), the button pressed by hand, and a real newer release (v1.2.2 is the newest).
- **The race HUD can sit at the edges of a wide screen.** New setting `[Graphics] hud_position = centre |
  edges` (default `centre`: no change), also a "HUD position" row in the F4 settings' Display rows, where it
  takes effect at once. With `edges` and a picture wider than 16:9, in a race: LAP with its "1/8" and the
  list of lap times sit at the left edge of the screen; POSITION with its "40/40", the traffic radar and the
  course map sit at the right edge, each as far from its edge as on a 16:9 screen; the timer, the rev counter,
  the speed, the countdown and banners such as ROLLING START stay in the middle. Menus, the title screen, the
  pause box and the results are not touched. How the race HUD is told apart: the game's HD 2D is made of
  animation layers that carry the designer's names (`p_txt_lap_c`, `p_order_now_10_c`, `game_window_frame`,
  `rolling_go` ...), each digit, label and frame is placed at or drawn by one such layer, and the side is
  decided per layer by name, so a number's digits and its label move together and a banner that slides
  across the screen is one layer and never moves; and only while the POSITION label's layer exists, because
  the circuit select reuses one of the names. The course map and the radar's cars are polygons drawn through
  the arcade's second view window, whose projection is moved by the same distance; the main view is left
  alone. Details in `src/dt_aspect.cpp`. Checked on Windows from window captures at 2560x1080 (21:9) with
  the autopilot: a race in `centre` and in `edges` (the side groups 320 px further out, the middle ones and
  the 3D scene where they were), ROLLING START and the countdown, the Main Menu (the same in both but for
  its moving background), the circuit select, the pause box over a race (same place in both), RESULTS and
  GAME OVER after the time ran out (the same in both); the key read from `daytona.ini` and written back by
  "Save to config"'s code path (`DT_SAVE_INI=1`); a race with `refresh_rate = display`; and at 32:9 (`DT_ASPECT=32:9` in a 3840x1080 window: the groups 960 px further out, nothing off the screen or
  on top of anything else). **Not checked:** by eye while playing; a race past lap 1 (the lap-time list has
  one row here, and a row a lap is expected); time attack, multiplayer and mirror mode; Linux / Steam Deck
  and macOS (same code, compiled for Linux in WSL only). Seen while checking, older than this change and
  not fixed: the radar's dark panel and its cars are drawn BEHIND scenery that is near the camera (in
  `centre` too), and at the right edge a wall or a railing is near more often, so the panel is hidden more
  often there; at 32:9 a block of sky was missing in the top left corner of one capture.
- **Start+Back no longer reaches the game.** Pressing the chord that opens the F4 settings could let the game
  see Start or Back first (Back, a frame or two ahead of Start, took the Main Menu back to the title
  screen). The two buttons are now held back from the game for 58 ms: when the other one follows within that
  time the game never hears of the press, until both are let go; a lone Start (pause) or Back reaches the
  game that much later, which at its 60 pad reads a second is four reads; a tap shorter than that is passed
  on when it ends, as long as it was. Every other button, the sticks and the triggers are untouched, and a
  button that was already passed on when the other arrives stays passed on. SDK:
  `InputSystem::ReserveChord(buttons, hold_back)`, general, off unless an app asks; it also keeps the packet
  number moving when what the title sees changes. Checked on Windows with the scripted pad
  (`REX_PAD_SCRIPT="58:Back:300 58.034:Start:266 66:Start:300 66.034:Back:266 74:Down"`, Back 34 ms ahead
  of Start and then the other way round) over the Main Menu: the settings opened and closed, the highlight
  stayed on ARCADE, and the Down after it moved it to EXTRAS; the same run with the hold-back off (new test
  switch `DT_CHORD_HOLD_BACK=0`) ended on the title screen, as before. A lone scripted Start in a race
  paused it and the log gave "reaches the title 66.3 ms (4 reads) after it was first read"; a 30 ms tap
  paused it too; a lone Back on the Main Menu went back as it should (67.7 ms). A review of
  this change then found a hole in it, closed before any release: the settings opening takes the gamepads
  away from the game, the game's next read saw "nothing held", and a button that was still being held back
  at that moment was passed on as a short tap (about one press in three by the reviewer's reckoning, and
  nearly always on Linux and macOS). Now a button that is being held back when a dialog takes the gamepads
  is kept, never a tap. Two more things from the same review: the chord is now read the same way on every
  system (`PollPadChord`, through the SDK's input system, where Linux and macOS used an SDL event watch
  that saw gamepad events only), so the keyboard's Start and Back keys (Return and Tab) open the settings
  there too instead of being held back for nothing; and in the SDK's gamepad drivers a button "still held
  when the pad comes back" is hidden only after a dialog had claimed the gamepads, where the first version
  did it on every change of the per-thread active answer, which would have hidden every button from a
  message box that polls the pad in turns with the title (other apps on this SDK, and this one with
  `--gpu_plugin=xenos`). Checked after those fixes: on Windows three runs of eight scripted chords each
  (17, 34 and 50 ms apart in both orders, and both at once), opening and closing the settings over the
  Main Menu: 24 chords, the log has no tap and no Start or Back passed on, the highlight stayed on ARCADE
  and the Down after them moved it to EXTRAS. On the Linux build in WSL: four scripted pad chords and two
  keyboard chords (Return+Tab) opened and closed the settings, the highlight stayed on ARCADE and the Down
  after them moved it to EXTRAS. **Not checked:** a real controller in the hand, and whether 58 ms covers
  every hand (a chord pressed more than 58 ms apart still lets the first button through, as before); a
  message box in another app on this SDK. A Steam Deck and a Mac ran the scripted chords afterwards (last
  entry of this section).
- **`[Display] vsync` now applies on Steam Deck / Linux and macOS too.** On those systems (the Vulkan path)
  the native renderer always presented in the mode that may tear, whatever the setting said; v1.1.11 made
  the setting work on Windows only. With `vsync = true` (the default) it now asks for Vulkan's mailbox
  present mode: the display shows the newest whole picture at each refresh, and nothing waits for the
  display, so the game's speed is not tied to it. Where a display offers no mailbox mode (macOS through
  MoltenVK has none) nothing changes yet and the present stays as it was: the other tear-free mode, FIFO,
  waits for the display when the game gets ahead of it, which would slow the game on a display below
  60 Hz, and that has not been measured on a Mac (`DT_PLUME_PRESENT=fifo`, a test switch, asks for it).
  `vsync = false` is the old behaviour. The log's "swapchain ready" line now names the mode it
  got. plume fork: `RenderSwapChainDesc::preferMailbox` and `RenderSwapChain::getPresentModeName()`, both
  additions that change nothing for a caller that does not use them. Checked on the Vulkan path on Windows
  (new test switch `DT_PLUME_BACKEND=vulkan`, an NVIDIA card, a 100 Hz monitor, in a window), with the
  autopilot through the menus into a race: mailbox at `refresh_rate = 60` held 60.0 pictures a second;
  mailbox and FIFO at `refresh_rate = display` both held
  100.0 pictures and 60.0 game steps a second once the race was on; `vsync = false` still gets the
  immediate mode. The Linux build, run in WSL (software Vulkan), got mailbox and held 60.0 pictures a
  second, and immediate with `DT_PLUME_VSYNC=0`. The Direct3D path on Windows is unchanged (run again:
  100.0 pictures, 60.0 game steps a second). A Steam Deck and a Mac were run afterwards (last entry of this
  section). **Not checked:** FIFO on a display below 60 Hz, the case that keeps a Mac on the old mode;
  fullscreen; whether
  anything tore before on either system (a Deck's own compositor does not tear in either mode).
- **All of the above, run on a Steam Deck and a Mac before release** (the working tree, not a release
  build). Steam Deck (OLED, Gaming Mode, a test AppImage started through Steam, a copy of the data folder):
  the log names the mailbox mode, a race at `refresh_rate = 60` and one at `display` (90.0 pictures, 60.0
  game steps a second) with no error line; a scripted Start+Back opened the settings over the Main Menu, the
  cursor went down to Frame rate, A opened its list ("Match the display (90 Hz)"), B closed the list and
  then the settings, two more pad chords and a keyboard chord opened and closed them, the highlight stayed
  on ARCADE in every picture and the log has no tap; `--update` showed "You are up to date (v1.2.2; the
  newest release is v1.2.2)" in the set-up window; Steam's keyboard did not come up. Mac (M3 Max, 120 Hz,
  the build tree's binary, log only: no picture can be taken there over ssh): it builds; by default the log
  says the display offers no tear-free present that does not wait and stays on the immediate mode, as
  v1.2.2; with `DT_PLUME_PRESENT=fifo` a race held 120.0 pictures and 60.0 game steps a second at
  `display` and 60 at `60`; four scripted pad chords and two keyboard chords opened and closed the settings
  by the log, with no tap and no Start or Back passed on; `--update` got the same answer from GitHub.
  **Not checked on either:** a real controller in the hand, `hud_position = edges` (neither has a wide
  screen), the HUD smoothing by eye, the "Open the release page" button, and on the Mac anything by eye.
  Seen on the Deck: with the window at 1920x1080 on its 1280x800 screen the settings' text is small.
- **Old logs are cleaned up** (asked for in issue 12). Every run writes a new `logs/daytona_NNN.log`, and
  nothing ever removed one: the folder only grew (this project's own test folder had 283 of them, 100 MB).
  At start, once this run's log is open, the game now keeps the newest 20 by number and deletes the older
  ones, and says so in the log when it did. Only files named exactly `daytona_<number>.log` are touched,
  and only in the folder the game names its logs in itself (beside the executable, or `logs/` in the data
  folder); with `--log_file` nothing is deleted anywhere. `DT_KEEP_LOGS=<n>` keeps another number, `0`
  keeps them all. Checked on Windows: 284 logs became 20 (numbers 265 to 284), three other files put in the
  folder (`notes.txt`, `daytona_keep.log`, `other_001.log`) were still there, a run with `DT_KEEP_LOGS=0`
  left 21, and the next run cut back to 20. On the Linux build in WSL with a data folder holding 30 made-up
  logs: 20 left (12 to 31) and the text file beside them. **Not checked:** macOS, a Steam Deck.
- **Two small things in the F4 settings.** The row `mnk_stick_ramp_ms` is now labelled "Steering key ramp
  (ms)". The key rows for the accelerator, the brake and the stick's up and down no longer carry a conflict
  mark: this port binds Up / W and Down / S to two controls each on purpose. SDK: an app can answer "may
  these two binds share a key" (`SetSettingsOverlayKeybindSharing`), asked for a pair of binds, so every
  other pair is still marked and still refused while rebinding; and the check now compares the keys of a
  bind one by one, so a clash on one key of "2, Space" is found (before, only two identical lists were).
  Checked on Windows from captures of the settings: no mark on those four rows and the new label; with
  `--keybind_x=2` both "A button" (2, Space) and "X button" (2) carry the mark. **Not checked:** rebinding by
  hand (the refusal while a key is being captured).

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
  Redistributable is no longer needed. `--gpu_plugin=xenos` still selects the emulated renderer. This is the SDK's
  one-file release format (`REXGLUE_STATIC_RUNTIME` in the SDK; here `DAYTONA_STATIC_RUNTIME`, on by default on Windows).
  The SDK pin moves to `unified/main`, which has it. One SDK change came with it: daytona defines some kernel
  calls of its own (the blades that have no dialog here, among others), which collided with the SDK's once both
  were in one link, so in the static runtime the SDK's kernel exports are weak and a game's own definition
  replaces them, as it did across the DLL boundary. Linux and macOS are unchanged (shared libraries).
- An update in place (`daytona.exe --update`) from v1.1.10 or earlier leaves the three old DLLs next to the exe.
  Nothing loads them; they can be deleted.
- `scripts/stage_release.ps1` stages and checks the one file (and refuses a build tree that still holds
  `rexruntime.dll`). Its shared body changed, so the sibling ports' copies need the same change before they are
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
