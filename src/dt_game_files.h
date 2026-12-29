// The game's own data files, looked at before the game starts. One that is missing leaves the game
// on the first screen it needs it for, for good; one that is damaged can crash it in its own
// unpacking code. So the program says which file it is and what to do, and ends. See dt_game_files.cpp.
#pragma once

#include <filesystem>

namespace dt_game_files {

// The program's exit code then. recomplauncher.json has words for it (exit_codes).
inline constexpr int kDamaged = 23;

// Returns when the game can start from `root`, the folder that holds default.xex. What is only
// unusual (a file of another size that is not a cut short one) is a line in the log.
void EndIfDamaged(const std::filesystem::path& root);

}  // namespace dt_game_files
