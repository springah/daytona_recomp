// Daytona USA -- custom soundtrack: .mp3, .ogg (Vorbis) and .flac songs into samples
// (dt_song_decode.cpp). Not for anything but dt_music.cpp.
#pragma once

#include "dt_music_internal.h"

#include <filesystem>
#include <string>

namespace dt_music::detail {

// The first kMaxSeconds of the song, its first two channels. False with a plain reason in `why` for
// a file that is not of that kind, damaged from the start or made to do harm. A file that breaks off
// gives what comes before the break.
bool DecodeMp3(const std::filesystem::path& path, Pcm& out, std::string& why);
bool DecodeFlac(const std::filesystem::path& path, Pcm& out, std::string& why);
bool DecodeOgg(const std::filesystem::path& path, Pcm& out, std::string& why);

}  // namespace dt_music::detail
