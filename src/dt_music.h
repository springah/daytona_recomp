// Daytona USA -- custom soundtrack: the player's own songs in place of the game's music
// (see dt_music.cpp).
#pragma once

#include <filesystem>

namespace rex::filesystem {
class VirtualFileSystem;
}

namespace dt_music {

// Where the player's songs are (the `music` folder beside daytona.ini) and where converted
// songs are kept (cache/music). From OnConfigurePaths, once the ini has been read.
void SetFolders(const std::filesystem::path& music_dir, const std::filesystem::path& cache_dir);

// Before the game starts (OnPostSetup): every song in the music folder that names one of the
// game's music files is converted if it has to be (once; the result is kept in the cache) and
// the game's file is pointed at it. Nothing happens with no music folder, an empty one, or
// custom_music = false.
void Apply(rex::filesystem::VirtualFileSystem* vfs);

}  // namespace dt_music
