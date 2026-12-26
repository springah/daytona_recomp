# Audio decoders

Single-file decoders of other projects, unchanged. Only `src/dt_song_decode.cpp`
includes them, for the songs in the `music` folder.

| File | For | From | SHA-256 |
|---|---|---|---|
| `dr_mp3.h` | `.mp3` | [mackron/dr_libs](https://github.com/mackron/dr_libs) at `dfbebc36e7a17a0f9511798c1bd77d96f0e74413` | `bd539c0cafee96a73b6075607aa3caae375ca1eda7eeb8479b87b33b16212570` |
| `dr_flac.h` | `.flac` | the same | `bd569c910a7c465e481fd50af84e2871e81e2154e30ac510d98f953cc0d5a546` |
| `stb_vorbis.c` | `.ogg` (Vorbis) | [nothings/stb](https://github.com/nothings/stb) at `21866938dc8288aec83f31bb02e655a0d3847cd7` (v1.25) | `97a8febc738e6a29fafc8d8bc557c7f17ad3db7ba6544485f59395cc6008b764` |

The two dr_libs files are the state of `master` at that commit, newer than their
last numbered versions.

Each project offers a choice of two licences. This port uses dr_libs under **MIT-0**
(`dr_libs.LICENSE`) and stb_vorbis under **MIT** (`stb.LICENSE`); both texts are in
`THIRD-PARTY-NOTICES.txt`.
