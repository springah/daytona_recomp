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
    bool chosen = false;    // put there by the menu
    bool copy = false;      // an import's copy of a course song (dt_music_sets.cpp): not the player's
};

// The menu's own note in the music folder: which files it put there and what the songs were called. A line counts as
// long as the file has the size it says. The folder itself is what decides; without the note only the names are lost.
struct ChosenSong {
    std::string file;
    uint64_t size = 0;
    std::string shown;
};
std::vector<ChosenSong> ReadChosen(const std::filesystem::path& music_dir);

struct SongRequest {
    size_t slot = 0;
    std::filesystem::path source;                  // copied into the music folder as <slot><its kind>; empty: only `remove`
    std::string shown;                             // the song's name
    std::vector<std::filesystem::path> remove;     // files of the music folder that make room
};
struct SongResult {
    bool ok = false;
    bool cancelled = false;
    bool cut = false;                  // longer than the ten minutes that are played
    std::string why;                   // when not ok: why, in plain words
    std::vector<std::string> kept;     // of `remove`, what could not be deleted
};

// Does a request on a thread of its own: the game goes on. The song is read as the start of the game would read it and
// copied under another name, which becomes the right one when all of it is there; only then is anything removed. The
// source is never changed. At any stop there is the old song, the new one, or both, and never half of one.
class SongJob {
public:
    // False while one runs, and when the system has no thread for it.
    bool Start(const std::filesystem::path& music_dir, SongRequest request);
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
