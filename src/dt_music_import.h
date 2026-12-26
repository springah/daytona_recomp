// Daytona USA -- custom soundtrack, part 2: the music of another version of the game, imported
// from a disc image the player provides (see dt_music_import.cpp).
#pragma once

#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace dt_music {

// What an import did, in lines a player can read (also written to the source's import.txt).
struct ImportReport {
    bool ok = false;           // the image was read and something was imported (or was already there)
    bool cancelled = false;
    std::string refusal;       // when not ok: why, in plain words
    std::string source;        // the folder name under music/imported, e.g. "dreamcast"
    std::string disc;          // what the disc is, e.g. "Dreamcast: Daytona USA (MK-51037)"
    int imported = 0;          // songs written to music/imported/<source>
    int unchanged = 0;         // songs that were there already, the same
    int failed = 0;            // songs that could not be read (the rest went on)
    int placed = 0;            // songs also put in music/ under a name the game uses
    std::vector<std::string> lines;
};

// Every song on the disc image `image` into `music_dir`/imported/<source>/. With `copies` (the
// command) the songs with a known place also go into `music_dir` under a friendly name, where no
// file for that place is there yet (a player's own song is never replaced or shadowed); without
// (the settings menu) course_songs says what plays (dt_music_sets.h). Runs on the caller's thread;
// `cancel` (may be null) stops it between songs; `progress` (may be null) is told 0..1 and what is
// being done. Every file is written whole or not at all, so a stop at any point leaves nothing half
// written. Importing the same image again changes nothing.
ImportReport ImportFromDisc(const std::filesystem::path& image, const std::filesystem::path& music_dir, bool copies,
                            const std::atomic<bool>* cancel = nullptr,
                            const std::function<void(double, const std::string&)>& progress = {});

// The disc images a player has put where the game looks for them: `music_dir` itself and its
// `import` sub-folder (.chd, .cue, .gdi), sorted by name.
std::vector<std::filesystem::path> FindDiscImages(const std::filesystem::path& music_dir);

// An import on a thread of its own, for a screen that shows it as it goes (dt_menu_music.cpp):
// Start, then read Fraction / Status every frame, Cancel to stop it, Report when done.
class ImportJob {
public:
    ~ImportJob();   // cancels, and waits for it
    // False while one runs, and when the system has no thread for it: then the report says so.
    bool Start(const std::filesystem::path& image, const std::filesystem::path& music_dir, bool copies);
    bool Running() const { return running_.load(); }
    double Fraction() const { return fraction_.load(); }
    std::string Status() const;
    void Cancel() { cancel_.store(true); }
    // The result once Running() is false (empty before).
    ImportReport Report() const;

private:
    std::thread thread_;
    std::atomic<bool> running_{false}, cancel_{false};
    std::atomic<double> fraction_{0.0};
    mutable std::mutex mutex_;
    std::string status_;
    ImportReport report_;
};

// daytona --import_music=<image>: the import, its lines on the terminal (and in import.txt),
// then the program ends without starting the game. `base_dir` is where daytona.ini is (the
// executable's folder, or --data_root). Returns the exit code: 0 when the import went through.
int RunImportCommand(const std::filesystem::path& image, const std::filesystem::path& base_dir);

}  // namespace dt_music
