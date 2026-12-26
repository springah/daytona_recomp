// Daytona USA -- custom soundtrack, part 3: the imported sets (music/imported/<set>/), and which of
// them the three courses play ([Audio] course_songs). See dt_music_sets.cpp.
#pragma once

#include "dt_own_songs.h"

#include <array>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace dt_music {

// The three courses' songs, by the friendly names their files have in the music folder.
constexpr size_t kCourses = 3;
struct Course {
    const char* place;    // beginner.wav ...
    const char* label;    // as the menu says it
};
constexpr std::array<Course, kCourses> kCourseList = {{{"beginner", "Beginner"}, {"advanced", "Advanced"}, {"expert", "Expert"}}};

// [Audio] course_songs: one of these two, or the name of a folder under music/imported.
constexpr std::string_view kAuto = "auto";   // the songs in the music folder, whoever put them there
constexpr std::string_view kGame = "game";   // the game's own (a player's own song still wins)

struct ImportedSet {
    std::string id;                              // the folder's name: lower-case letters, digits, '-'
    std::string title;                           // "Dreamcast, Daytona USA"
    int songs = 0;                               // the .adx files in it
    std::array<std::string, kCourses> course;    // the file that is a course's song; empty = none
    struct Song {
        std::string file;
        std::string about;                       // what import.txt says it is; may be empty
    };
    std::vector<Song> list;                      // the .adx files, by name
    bool playable() const { return !course[0].empty() || !course[1].empty() || !course[2].empty(); }
};

// What is in the music folder as far as the three courses go. A picture of one moment: reading it
// opens files, so the menu has it read off its own thread.
struct Library {
    std::vector<ImportedSet> sets;               // by title
    struct InFolder {
        std::string own;                         // the player's file for this course; empty = none
        std::string own_shown;                   // ... and what the song is called
        std::string copy_of;                     // the set whose song <place>.adx is, byte for byte
        std::vector<std::filesystem::path> copies;   // ... and that file (on Linux "Beginner.adx" may be one too)
    };
    std::array<InFolder, kCourses> folder;
    std::array<std::vector<OwnFile>, kSlotCount> slot;   // the files for each slot, the one that plays first
    const ImportedSet* Find(std::string_view id) const;
};
Library ReadLibrary(const std::filesystem::path& music_dir);

// `choice` as it counts: "auto", "game", or a set that is there and has a course's song. Anything
// else is "auto", with the reason in `why` (may be null).
std::string UsableChoice(const Library& library, const std::string& choice, std::string* why = nullptr);

// Who gives course `i` its song under `choice` (already usable); `without_own`: were the player's own not there.
struct CourseSong {
    enum class From { kGame, kOwn, kSet } from = From::kGame;
    std::string text;                            // "The game's own", "beginner.wav", a set's title
    std::string set;                             // kSet: its id
};
CourseSong SongOfCourse(const Library& library, const std::string& choice, size_t i, bool without_own = false);

// The set the menu shows as chosen: `choice` itself, or for "auto" the set all of whose songs in the
// music folder are its copies; "game" when there are none, "" when they are mixed.
std::string ShownChoice(const Library& library, const std::string& choice);

// The note an import leaves in its set: which song belongs to which course. Never over one that is
// there: a player may have filled it in. `course`: a file name each, or empty.
void WriteCourseNote(const std::filesystem::path& set_dir, const std::array<std::string, kCourses>& course);

// The music folder and the setting this run started with (dt_music::SetFolders, the course_songs cvar).
std::filesystem::path MusicFolder();
std::filesystem::path CacheFolder();

}  // namespace dt_music
