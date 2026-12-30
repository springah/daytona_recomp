// The game's own data files, looked at before the game starts. One that is missing leaves the game
// on the first screen it needs it for, for good; one that is damaged can crash it in its own
// unpacking code. So the program says which file it is and what to do, and ends. See dt_game_files.cpp.
#pragma once

#include <filesystem>
#include <optional>
#include <string>

namespace dt_game_files {

// The only default.xex this program runs, by its SHA-1: the recompiled code was made from it, and the table of
// data files belongs to it. Written here and not read from the build's assets/, so that no build comes out without
// the check; CMakeLists.txt compares the two.
inline constexpr char kGameSha1[] = "dc1542a916016138980df77bf6ae84aca94f2d58";

// The program's exit code then. recomplauncher.json has words for it (exit_codes).
inline constexpr int kDamaged = 23;

struct Damage {
    std::string file;    // the first one, from `root` on
    std::string wrong;   // "is missing", "is damaged", ...
    int count = 0;       // how many
};

// Looks at the files in `root`, the folder that holds default.xex, and logs what it finds. An answer
// only when the game cannot run on them. What is only unusual (a file of another size that is not a
// cut short one) is a line in the log. Never throws.
std::optional<Damage> Look(const std::filesystem::path& root);

// DT_ANY_GAME_FILES=1 in the environment: the player wants his game files as they are.
bool AnyAllowed();

// The same before a start: with damage, the words for the player (and a line in the log).
std::optional<std::string> WhyNot(const std::filesystem::path& root);

// Those words in a message box, and the program ends with kDamaged. On Linux the box is only a text on the error output,
// so there the set-up window shows them where it can (main.cpp, OnFinalizePaths).
[[noreturn]] void EndWith(const std::string& why);

// Both in one: with damage it does not return.
void EndIfDamaged(const std::filesystem::path& root);

}  // namespace dt_game_files
