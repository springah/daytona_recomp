// The one folder everything the game writes goes to, when there is one: daytona.ini,
// music/, cache/, logs/, the saves (saves/) and the game (game/). Without one, all of
// that is beside daytona.exe and the saves are in Documents\daytona.
//
// The twin of rally_recomp's rl_data_folder, with the same words on Windows. More here:
// the AppImage (dist/AppRun always passes --data_root), and players who had been
// starting the game through RecompLauncher before its variable counted.
#pragma once

#include <filesystem>
#include <string>

namespace dt_data_folder {

enum class From {
    kDefault,    // none was named
    kArgument,   // --data_root=<folder>
    kVariable,   // RECOMPLAUNCHER_DATA, the same folder as RecompLauncher names it for every game
                 // it starts: with its "Skip Easy Setup" it passes no arguments at all
    kKept,       // that too, but the player's saves are in the usual place and none, or older ones, in
                 // the launcher's: everything stays where it was, as if none had been named
    kOwnWord,    // Linux: the player's variable DAYTONA_DATA
    kBeside,     // Linux: daytona-data beside the AppImage
    kHome,       // Linux: in the home folder, since the one that was to be used cannot be written to
};

struct Folder {
    std::filesystem::path root;    // empty: none (kDefault, kKept)
    From from = From::kDefault;
    std::filesystem::path named;   // what was named, also when it is not used (kKept)
    bool newer_kept = false;       // kKept: there are saves in the launcher's folder too, older ones
    bool went_back = false;        // newer_kept, and the start before this one used the launcher's folder
    std::filesystem::path usual;   // kKept: where the saves are without a data folder
    std::filesystem::path unread;  // a place whose saves cannot be read at this start: the folder used
                                   // last is used again (kKept or kVariable)
    bool other_ini = false;        // kVariable: a daytona.ini beside the executable, none in this folder yet
};

// Decided at the first call, from the command line and then the variable. Never throws.
const Folder& InUse();

// [Storage] user_data_path of the daytona.ini in `dir`, read as the game reads it; empty: none. Never
// throws. In main.cpp, which has the reader.
std::filesystem::path SavesFromIni(const std::filesystem::path& dir);

// The program's exit code when it could not write where it has to.
// recomplauncher.json has words for it (exit_codes).
inline constexpr int kCannotWrite = 20;

// Before the log is opened, which would otherwise end the program without a word, and before the
// game sets log_file itself: can the folder and its logs be written to (without a folder, the
// logs beside the executable; with --log_file, that file)? If not, says which, where it came from
// and what to do, and ends the program with kCannotWrite. Leaves no file behind. On Windows in a
// message box, or on stderr alone in a run nobody watches (RECOMP_NO_BOXES); on Linux on stderr
// and in deck-report.txt, where the AppImage's own notes on a start go.
void EndIfNotWritable(const std::filesystem::path& exe_dir);

// For the log, at every start: the folder in use and why, and where the saves are.
std::string LogLine(const std::filesystem::path& saves);

// The text with the player's profile folder as %USERPROFILE% (~ on Linux), wherever it stands in
// it. Its name is his account's, for many people their real one, and players attach the log to
// public reports. On Windows a Documents folder outside the profile is written as Documents, for the
// same reason. Any other folder stays as it is. (A neighbour "D:\Documents old" becomes "Documents old":
// in a sentence a space can also be the path's end, and leaving a name in would be the worse mistake.)
std::string WithoutProfile(std::string text);

// Every line of the log from here on is written that way, whoever logs it: this port, the menu
// library, the SDK. Once, right after the log is opened (DaytonaApp::OnPostInitLogging).
void HideProfileInLog();

// Windows, with a folder in use: are there saves in the usual place without one, and none yet, or
// older ones, in `saves`? Nothing is moved or copied: OldSaves then has a sentence for the player, and
// OldSavesPlace the place, both with the full paths. Both are empty otherwise.
void LookForOldSaves(const std::filesystem::path& saves);
const std::string& OldSaves();
const std::string& OldSavesPlace();

// kKept: what stays where, and how to go over to the launcher's folder. Empty otherwise.
std::string KeptInWords();
// Folder::unread in words, for the Debug page and the log. Empty: everything could be read.
std::string UnreadInWords();
// OldSaves or Folder::unread, short, for the picture at the start. Empty: nothing to say.
std::string StartHint();

}  // namespace dt_data_folder
