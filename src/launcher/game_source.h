/**
 * @file        game_source.h
 * @brief       The player's game files, from their own copy: what the set-up window does behind its screens.
 *
 * The same shape as the sibling ports' game_source (BSD 3-Clause), cut down to what an
 * Arcade title needs. Every source (a file or a folder, any mix) is recognised BY CONTENT, never by name:
 *   - the game as a package: the Daytona USA Arcade title package (LIVE/STFS, title 58410B1D), unpacked with
 *     dt_prepare's reader, the one `daytona --prepare` and extract_game.py use;
 *   - the game as a folder: a folder holding default.xex (an unpack made earlier, by this program or by hand), which
 *     can be copied in or played from where it is;
 *   - archives (zip / 7z / rar, by magic): opened with Windows' own tar.exe into a temporary folder, then scanned
 *     like any folder;
 *   - anything else is ignored and listed.
 * Sources are only ever read. The game goes into <assets>.partial and is moved into place at the end, so a cancel or
 * a crash never leaves half a game. The work runs on a worker thread; Progress carries its lines to the screen.
 */
#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace pmenu {
class SetupProgress;  // ports_menu/setup_pages.h
}

namespace daytona::launcher {

// What the worker tells the screen: a front for the set-up pages' own SetupProgress, which has the lock. It waits for
// nobody. Good for as long as that one is, which is until the install returns.
struct Progress {
  explicit Progress(pmenu::SetupProgress& screen);

  pmenu::SetupProgress& screen;
  std::atomic<bool>& cancel;  // the screen's: "Cancel" was pressed, or the window goes
  bool quiet = false;         // Say() does not write to the log (the quick look at the Setup page)

  void Say(std::string line);  // the screen and the log, as "Launcher: <line>"
  void SetFraction(float f);   // below 0: unknown
  void SetCurrent(std::string text);  // the item being worked on
};

// A game executable this program holds the code for. The recompiled code is valid for exactly the default.xex it was
// made from, so any other one is refused instead of started.
struct KnownImage {
  std::string label;
  std::string xex_sha1;  // lower-case hex
};

struct InstallOptions {
  std::vector<std::filesystem::path> sources;  // files and folders, any mix
  std::filesystem::path exe_dir;
  std::filesystem::path assets_dir;    // where "Install" puts the game
  std::filesystem::path current_root;  // the game data root in use at start; may be empty
  bool no_copy = false;                // "Play from where it is": the game is not copied, the root points at it
  std::vector<KnownImage> images;      // empty: this build does not know its executable's hash, nothing is refused
};

enum class Level { kInfo, kOk, kWarn, kError };

struct InstallResult {
  enum class Status {
    kOk,       // the game is in place (installed now, or was already) and nothing went wrong
    kNoGame,   // sources understood, but they hold no game and none is installed
    kNothing,  // nothing recognised at all
    kRefused,  // a game was found but this build has no code for it: nothing installed
    kFailed,   // an error stopped the install
    kCancelled,
  };
  Status status = Status::kFailed;
  std::string headline;                              // one line for the Done page
  std::vector<std::pair<Level, std::string>> lines;  // the summary for the Done page
  size_t game_files = 0;
  // Where the game is played from after this job: a folder of the player's, or assets_dir. Always set.
  std::filesystem::path play_root;
  // What daytona.ini's game_path should say afterwards.
  enum class Remember { kKeep, kClear, kSet };
  Remember remember = Remember::kKeep;
};

// The whole job. Worker thread; never throws.
InstallResult RunInstall(const InstallOptions& options, Progress& progress);

// Is there a game to start at `root` (a folder holding default.xex)?
bool GameInPlace(const std::filesystem::path& root);

// Removes what an install that was cut short left beside `assets_dir`: the folders an archive was opened into
// ("daytona_unpack_<number>", up to the archive's whole unpacked size) and the half-copied game ("<assets>.partial").
// An install removes its own when it ends or is cancelled, but a program that is closed or killed in the middle of
// one never gets there, and the folders stayed for good. Called when an install starts and when the program starts.
// Returns how many folders went. Never throws.
int RemoveInstallLeftovers(const std::filesystem::path& assets_dir);

// The quick look behind the Setup page's second button: is there a game on the list that can be played where it is
// (a folder holding default.xex this build has code for)? Packages and archives are not opened.
struct InPlaceGame {
  bool available = false;
  std::filesystem::path path;
  std::string label;
};
InPlaceGame FindInPlaceGame(const std::vector<std::filesystem::path>& sources, const std::vector<KnownImage>& images);

// Lower-case hex SHA-1 of a file, empty if it cannot be read or `cancel` (may be null) went true.
std::string Sha1OfFile(const std::filesystem::path& path, const std::atomic<bool>* cancel = nullptr);

// --- gamedata\ next to the exe -----------------------------------------------------------------------------------

struct GamedataFile {
  std::string rel;  // relative path, forward slashes
  uint64_t size = 0;
  int64_t mtime = 0;
};

struct GamedataScan {
  std::filesystem::path dir;
  std::vector<GamedataFile> files;  // sorted by name; README.txt at the top level is left out
  uint64_t bytes = 0;
  std::vector<std::string> fresh;  // names new or changed since gamedata.stamp
  bool Unprocessed() const { return !fresh.empty(); }
};

// Lists <base_dir>\gamedata (recursively) and compares it with <base_dir>\gamedata.stamp.
GamedataScan ScanGamedata(const std::filesystem::path& base_dir);
// Records the listing as processed (Install done, or Skip).
bool WriteGamedataStamp(const std::filesystem::path& base_dir, const GamedataScan& scan);

std::string FormatBytes(uint64_t bytes);

}  // namespace daytona::launcher
