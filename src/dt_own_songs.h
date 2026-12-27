// Daytona USA -- custom soundtrack, part 4: the places a player's own song can have, and putting one there from the
// settings menu (see dt_own_songs.cpp).
#pragma once

#include <array>
#include <atomic>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace dt_music {

struct Slot {
    const char* name;    // the friendly name its file has in the music folder (dt_music_internal.h, kFriendly)
    const char* label;   // as the menu says it
    const char* when;    // when it plays, where the label does not say it; may be empty
};
constexpr size_t kSlotCount = 17;
constexpr std::array<Slot, kSlotCount> kSlots = {{
    // The three courses first, in the order of kCourseList.
    {"beginner", "Beginner", ""},
    {"advanced", "Advanced", ""},
    {"expert", "Expert", ""},
    {"beginner_goal", "Beginner, goal", ""},
    {"beginner_replay", "Beginner, replay", ""},
    {"advanced_goal", "Advanced, goal", ""},
    {"advanced_replay", "Advanced, replay", ""},
    {"expert_goal", "Expert, goal", ""},
    {"expert_replay", "Expert, replay", ""},
    {"extra", "Extra",
     "The game's fourth race song: hold the D-pad to the right from the mission select until an Arcade race has loaded."},
    {"extra_goal", "Extra, goal", ""},
    {"extra_replay", "Extra, replay", ""},
    {"course_select", "Course select", ""},
    {"name_entry", "Name entry", ""},
    {"game_over", "Game over", ""},
    {"attract", "Title demo", "The race the game shows by itself when nobody presses Start."},
    {"online_lobby", "Online lobby", ""},
}};

// A file in the music folder that is for a slot.
struct OwnFile {
    std::filesystem::path path;
    std::string file;       // its name
    std::string shown;      // the song's: what it was called where the menu took it from, else the file's
    bool chosen = false;    // named in the menu's note (below), so it goes before an import's songs. Says nothing about whose it is
    bool made = false;      // the menu made this file: see MenuCopy
    bool copy = false;      // an import's copy of a course song (dt_music_sets.cpp): not the player's
    std::filesystem::path twin;   // copy: the imported song it is the same as
    uint64_t size = 0;
    std::filesystem::file_time_type time{};
};

// The menu's own note in the music folder: what the songs it put there were called. A line counts as long as the file has
// the size it says. Anybody can write such a note, so it only gives names to show, and never says that a file may go.
struct ChosenSong {
    std::string file;
    uint64_t size = 0;
    std::string shown;
};
std::vector<ChosenSong> ReadChosen(const std::filesystem::path& music_dir);

// The folder for the player's own files that made room, in the music folder. No song is read from it.
constexpr const char* kReplacedFolder = "replaced";

// At the start of the game: what a copy that was cut off with the program has left in the music folder.
void ClearUnfinishedSongs(const std::filesystem::path& music_dir);

// The proof that the menu made a file of the music folder, and that there is another one of it where the player took it from:
// what the copy was when it was written. In the cache folder, where nobody puts songs. Only a file that still is exactly that
// (or byte for byte an imported song) is ever deleted; every other one, and any without a proof, is moved into kReplacedFolder.
struct MenuCopy {
    std::string file;
    uint64_t size = 0;
    int64_t time = 0;
    uint64_t sum = 0;       // of the content
};
std::vector<MenuCopy> ReadMenuCopies(const std::filesystem::path& cache_dir);
int64_t TimeOf(std::filesystem::file_time_type time);
bool SameFile(const std::filesystem::path& a, const std::filesystem::path& b);

struct SongRequest {
    size_t slot = 0;
    std::filesystem::path source;                  // copied into the music folder as <slot><its kind>; empty: only `remove`
    std::string shown;                             // the song's name
    // The files of the music folder that are there for the slot now and make room, as the player was told of them. One that
    // the menu made, or that is an import's copy, is deleted; any other may be all he has of that song, and is moved into
    // music/replaced.
    std::vector<OwnFile> old;
};
struct SongResult {
    bool ok = false;
    bool cancelled = false;
    bool cut = false;                  // longer than the ten minutes that are played
    std::string why;                   // when not ok: why, in plain words
    std::string target;                // the new song's file
    std::vector<std::string> kept;     // of `old`, what could not be taken away
};

// Does a request on a thread of its own: the game goes on. The song is read as the start of the game would read it and
// copied under another name, which becomes the right one when all of it is there; only then does anything go. The source is
// never changed. At any stop there is the old song, the new one, or both, and never half of one (a program ended between two
// steps can leave the place empty for once: the old song is in music/replaced then). A file for the slot that
// has come or changed since the player was asked is never replaced: the request is refused then.
class SongJob {
public:
    // False while one runs, and when the system has no thread for it.
    bool Start(const std::filesystem::path& music_dir, const std::filesystem::path& cache_dir, SongRequest request);
    bool Running() const;
    double Fraction() const;      // of the copy
    void Cancel();
    const SongRequest& Request() const { return request_; }
    SongResult Result() const;    // once Running() is false

private:
    struct State {
        std::atomic<bool> running{true}, cancel{false};
        std::atomic<double> fraction{0.0};
        std::mutex mutex;
        SongResult result;
    };
    SongRequest request_;
    std::shared_ptr<State> state_;
};

}  // namespace dt_music
