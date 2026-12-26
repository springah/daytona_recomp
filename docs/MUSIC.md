# Music

The port can play your own songs in place of the game's, and can take the music
from your own Dreamcast or Saturn disc image. The game's own files are never
changed.

`custom_music` under `[Audio]` in `daytona.ini` turns this on or off: `true`, the
default, plays the songs in the `music` folder in place of the game's; `false`
plays the game's own music, whatever is in the folder. It is read at start.

## Your own songs

Put songs in the folder named `music` beside `daytona.ini` (on the Steam Deck / Linux,
inside `daytona-data`), named after what they replace. The game makes the folder at its
first start, with a short note in it. (v1.3.0 does not yet: make it yourself.) A folder
that is there is never touched.

### File names

- The race songs: `beginner`, `advanced`, `expert`, `extra`.
- `beginner_goal` / `beginner_replay`, and the same for the other courses.
- `course_select`, `name_entry`, `game_over`, `attract`, `online_lobby`.

Such a name replaces the song in both the arcade and the arranged music.

`extra` is the game's fourth race song. No course plays it by itself: hold the D-pad to
the right (Camera 4) from the mission select until the race has loaded. Down and left
pick the advanced and the expert course's song in the same way. (Found with test tones
in an Arcade race on the beginner course; Survival, Challenge and Time Trial play the
course's own song.)

A game file's own name (`d1a_bgm04_int.wav`, as in the game's
`media/rom/sound/adx`) replaces just that file, and wins over a friendly name.

### Formats and conversion

- `.mp3`, `.ogg` (Vorbis), `.flac`, `.wav` and ready-made `.adx` files, on Windows and
  on the Steam Deck / Linux. (v1.3.0 reads `.wav` and `.adx`, and `.mp3` on Windows only.)
  With two files for the same song, the first of `.adx`, `.wav`, `.flac`, `.ogg`, `.mp3`
  is used. Opus, AAC (`.m4a`) and WMA are not read. Of an `.ogg` made of several
  songs joined end to end, only the first is played, and not always to its end.
- A song is converted to the game's format on the first start after it is added or
  changed. That takes a second or two for a four-minute song, and happens once: the
  result is kept in `cache/music`.
- Songs are cut at ten minutes and levelled to the game's own loudness.
- A song at 88.2 kHz or more is brought down to 44.1 or 48 kHz as it is read.
- A ready-made `.adx` is used as it is if it is the plain kind the game's own songs
  are, with the same number of channels.
- The log lists what replaced what, and why a file was not used.

### Loops

A race song loops from its start to its end, or over the loop stored in the WAV
(`smpl` chunk) if it has one.

## Music from the Dreamcast or Saturn version

If you own Daytona USA on the Dreamcast or the Saturn, the port can take the music
from an image of your disc (`.chd`, `.cue` + `.bin`, or `.gdi`).

### In the game

Press F4 (Start+Back on a pad) and go to Sound > "Music from another version" >
"Import from a disc image". Pick the image in the list; the page is made for a pad
alone, and needs no window of another program. The game goes on while it imports, and
the import goes on with the menu closed. (v1.3.0 does not have this page yet: use the
command below.)

A folder on a drive that does not answer (one that sleeps, a network share that is
gone) does not hold the list up: after a second it offers the way back and the drives.

The same page says what the three courses play, and chooses it: the game's own songs,
those of a disc you have imported, or whatever is in the `music` folder. A new choice
plays from the next start. Your own song for a course (`beginner.wav`, say) always goes
first, and no file in the `music` folder is changed or deleted for a choice. In
`daytona.ini` it is `course_songs` under `[Audio]`:

- `auto`, the default ("The music folder" on the page): whatever is in the `music`
  folder plays;
- `game`: the game's own three songs;
- `dreamcast`, `saturn-cce` ...: that folder of `music/imported`.

The first disc you import on this page is chosen by itself, if you have chosen nothing
yet, the port knows which of its songs are the courses', and the `music` folder has no
songs that the command below put there.

### As a command

On Windows:

```
daytona.exe --import_music="D:\path\to\Daytona USA (USA).chd"
```

On the Steam Deck / Linux:

```
./Daytona-USA-Deck-*.AppImage --import_music="<image>"
```

It does not start the game: it imports, prints what it did, and ends. The songs play
from the next start. The command also puts the beginner, advanced and expert songs
into `music` as `beginner.adx`, `advanced.adx` and `expert.adx`, where you have no song
for that course yet; your own songs are never replaced. Once something is chosen on the
page in the game, that goes before these copies.

A copy is known by its content: a `beginner.adx`, `advanced.adx` or `expert.adx` that
is the same, byte for byte, as the song `course_songs.txt` names for that course. So
one you copied there yourself gives way too. And if you change that line in
`course_songs.txt`, a copy of the song it named before counts as your own song from
then on, and goes first: delete it.

Importing the same disc again changes nothing, either way. Copy the image to the PC
first: reading it straight from a network share works, but a share that stalls can
hold the import up.

### Where the songs go

Every song of the disc goes to `music/imported/<dreamcast | saturn-cce | ...>/`, with
an `import.txt` saying what each one is as far as known. Copy one into `music` under
a song's name (see "File names") to use it there.

`course_songs.txt` beside them says which three are the courses' songs. For a disc the
port does not know it is empty: put file names in, and the set can be chosen like the
others. An import never overwrites that file.

To remove an imported disc, delete its folder in `music/imported`, and `beginner.adx`,
`advanced.adx` and `expert.adx` in `music` if the command put them there.

### What each disc gives

- **Dreamcast** (Daytona USA, MK-51037, the US disc): the 65 music files, levelled to
  the XBLA game's loudness like any other song (they are 1 to 4 dB quieter on the
  disc) and written again in the game's own format; a song that loops keeps its loop.
  The courses get the Dreamcast arrangements of their songs. Another region's Dreamcast
  disc is imported too, but which songs are the courses' is not known.
- **Saturn Championship Circuit Edition** (MK-81213): the 26 CD audio tracks, with the
  silence at each end cut off, levelled and converted. The courses get the
  Circuit Edition remixes of The King of Speed, Let's Go Away and Sky High; which
  track is which was worked out from the disc's track lengths and the songs' key and
  tempo, not by ear, and the other tracks are named in `import.txt` as guesses.
- **Saturn Daytona USA** (1995) and any other disc with CD audio tracks: the tracks are
  imported by number, and which are the courses' is not known. (No image of the 1995 Saturn disc with its
  audio tracks was at hand to make a table for it.)

### What is refused, and limits

These are refused with the reason:

- a copy of a disc that has lost its audio tracks;
- a Dreamcast disc of another game;
- an image that is cut short, damaged or names files that are not beside it.

A damaged part of a CHD costs only the songs in it. An import writes at most 2 GB and
stops cleanly if the disk runs short.
