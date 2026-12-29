// The game's own data files, looked at before the game starts. One that is missing leaves the game
// on the first screen it needs it for, for good; one that is damaged can crash it in its own
// unpacking code. So the program says which file it is and what to do, and ends. See dt_game_files.cpp.
#pragma once

#include <filesystem>
#include <optional>
#include <string>

namespace dt_game_files {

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

// The same before a start: with damage, the message, and the program ends with kDamaged.
void EndIfDamaged(const std::filesystem::path& root);

}  // namespace dt_game_files
