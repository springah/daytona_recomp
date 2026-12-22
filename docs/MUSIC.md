# Music

The port can play your own songs in place of the game's, and can take the music
from your own Dreamcast or Saturn disc image. The game's own files are never
changed.

`custom_music` under `[Audio]` in `daytona.ini` turns this on or off: `true`, the
default, plays the songs in the `music` folder in place of the game's; `false`
plays the game's own music, whatever is in the folder. It is read at start.

## Your own songs

Make a folder named `music` beside `daytona.ini` (on the Steam Deck / Linux, inside
`daytona-data`) and put songs in it, named after what they replace.

### File names

- The race songs: `beginner`, `advanced`, `expert`, `extra`.
- `beginner_goal` / `beginner_replay`, and the same for the other courses.
- `course_select`, `name_entry`, `game_over`, `attract`, `online_lobby`.

Such a name replaces the song in both the arcade and the arranged music.

A game file's own name (`d1a_bgm04_int.wav`, as in the game's
`media/rom/sound/adx`) replaces just that file, and wins over a friendly name.

### Formats and conversion

- `.wav` and ready-made `.adx` files work everywhere, `.mp3` on Windows only.
- A song is converted to the game's format on the first start after it is added or
  changed. That takes about a second for a four-minute song, and the result is kept
  in `cache/music`.
- Songs are cut at ten minutes and levelled to the game's own loudness.
- A ready-made `.adx` is used as it is if it is the plain kind the game's own songs
  are, with the same number of channels.
- The log lists what replaced what, and why a file was not used.

### Loops

A race song loops from its start to its end, or over the loop stored in the WAV
(`smpl` chunk) if it has one.

## Music from the Dreamcast or Saturn version

If you own Daytona USA on the Dreamcast or the Saturn, the port can take the music
from an image of your disc (`.chd`, `.cue` + `.bin`, or `.gdi`).

On Windows:

```
daytona.exe --import_music="D:\path\to\Daytona USA (USA).chd"
```

On the Steam Deck / Linux:

```
./Daytona-USA-Deck-*.AppImage --import_music="<image>"
```

It does not start the game: it imports, prints what it did, and ends. The songs play
from the next start.

Copy the image to the PC first: reading it straight from a network share works, but
a share that stalls can hold the import up.

### Where the songs go

Every song of the disc goes to `music/imported/<dreamcast | saturn-cce | ...>/`, with
an `import.txt` saying what each one is as far as known. Copy one into `music` under
a slot's name to use it.

The beginner, advanced and expert songs also go straight into `music` as
`beginner.adx`, `advanced.adx` and `expert.adx`, but only where you have no song for
that slot yet: your own songs are never replaced. Importing the same disc again
changes nothing.

### What each disc gives

- **Dreamcast** (Daytona USA, MK-51037, the US disc): the 65 music files, levelled to
  the XBLA game's loudness like any other song (they are 1 to 4 dB quieter on the
  disc) and written again in the game's own format; a song that loops keeps its loop.
  The three placed songs are the Dreamcast arrangements of the three courses' songs.
  Another region's Dreamcast disc is imported to the library only.
- **Saturn Championship Circuit Edition** (MK-81213): the 26 CD audio tracks, with the
  silence at each end cut off, levelled and converted. The three placed songs are the
  Circuit Edition remixes of The King of Speed, Let's Go Away and Sky High; which
  track is which was worked out from the disc's track lengths and the songs' key and
  tempo, not by ear, and the other tracks are named in `import.txt` as guesses.
- **Saturn Daytona USA** (1995) and any other disc with CD audio tracks: the tracks are
  imported by number, with no slots filled. (No image of the 1995 Saturn disc with its
  audio tracks was at hand to make a table for it.)

### What is refused, and limits

These are refused with the reason:

- a copy of a disc that has lost its audio tracks;
- a Dreamcast disc of another game;
- an image that is cut short, damaged or names files that are not beside it.

A damaged part of a CHD costs only the songs in it. An import writes at most 2 GB and
stops cleanly if the disk runs short.
