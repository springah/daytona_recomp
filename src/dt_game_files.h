// The game's own files, looked at before the game starts. A data file that is missing leaves the game
// on the first screen it needs it for, for good; one that is damaged can crash it in its own
// unpacking code, and a default.xex that is damaged can end the start without a word. So the program
// says which file it is and what to do, and ends. See dt_game_files.cpp.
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

// Looks at the data files in `root`, the folder that holds default.xex, and logs what it finds. An answer
// only when the game cannot run on them. What is only unusual (a file of another size that is not a
// cut short one) is a line in the log. Never throws.
// "Nothing wrong" and "could not look" have the same answer: a start goes on with either. Who has to tell them apart
// asks for `unread`: the first subfolder or file, from `root` on, that the system does not give out, or empty.
std::optional<Damage> Look(const std::filesystem::path& root, std::filesystem::path* unread = nullptr);

// DT_ANY_GAME_FILES=1 in the environment: the player wants his game files as they are.
bool AnyAllowed();

// The words for the player: what is wrong is the same in both, what to do is not.
struct Refusal {
    std::string box;    // the message box: the program ends after it
    std::string page;   // the set-up window's page, above its button for adding the game files
};

// The same before a start, and default.xex itself has to be the one above: with damage, those words (and a line in the
// log).
std::optional<Refusal> WhyNot(const std::filesystem::path& root);

// The message box, and the program ends with kDamaged. On Linux the box is only a text on the error output, so there the
// set-up window shows its page where it can (main.cpp, OnFinalizePaths).
[[noreturn]] void EndWith(const Refusal& why);

// Both in one: with damage it does not return.
void EndIfDamaged(const std::filesystem::path& root);

// The game has said that it cannot read its disc (stubs.cpp notes it): the SDK's message is up, or the program ends.
void NoteDiscError();
bool DiscErrorSeen();

}  // namespace dt_game_files
