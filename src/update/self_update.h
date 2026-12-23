/**
 * @file        self_update.h
 * @brief       Check a GitHub repository's releases for a newer build, download it, and put it in place.
 *
 * SHARED between the recomp ports: this file and self_update.cpp name no game and use nothing from the SDK (Win32
 * or POSIX, and the C++ standard library only). A port supplies a Config and its own user interface. Keep the copies in the
 * sibling ports identical.
 *
 * What it does, and only when asked (nothing here runs by itself):
 *   Check     one HTTPS GET of api.github.com/repos/<owner>/<repo>/releases (the list: "latest" skips
 *             pre-releases). It sends no cookie and no token, only a User-Agent of "<product>/<version>".
 *   Install   downloads <asset_prefix><tag>.zip and its .sha256 from that release, checks the SHA-256, unpacks the
 *             zip with Windows' own tar.exe, checks every file against the zip's own list (there, size, CRC-32), has
 *             them written through to the disk, then replaces every file the bundle holds (never the ones in
 *             Config::keep), one after the other, the exe last: the old file gets <name>.old as a second name, which
 *             works for a running exe and its loaded DLLs, and the new one takes its place in one step. Where Windows
 *             refuses that (FAT and exFAT have no second names; perhaps a synchronised folder) it takes two, and for a
 *             moment there is no file of that name, for the exe too. A write-protected file loses that mark. A step that
 *             fails puts every file back. After the last one the .exe and .dll files are read again, twice within 1.5 s: one
 *             that is gone or changed (a virus scanner) puts every file back too. When the program itself ends part-way,
 *             the next start does it, provided there is an exe that starts: a player who has none has to rename
 *             <exe>.old by hand. The rest of the folder is left alone. Before the first file moves, the names, sizes and
 *             SHA-256 of the old and the new files are written down (_update_swap.txt), and the old files stay until the
 *             next start has checked:
 *   FinishInterrupted  at the next start, BEFORE the program loads any other file of the bundle: tells by those sums
 *             which version this program is and what lies in every file's place, and brings the folder to ONE whole
 *             version: all new and right, so the old files go; or all old, put back. When it can do neither, the
 *             caller must not go on (Recovery). Nothing whose only copy it is gets deleted. Only the .exe and .dll
 *             files decide; texts beside them are the player's to change or remove.
 *   (lock)    Install, FinishInterrupted and CleanUp hold _update_lock open while they work; it goes with the process.
 *             A copy that starts meanwhile waits for it, 15 s at most, and touches nothing. Install holds it from before
 *             the download: a copy that starts during a slow one gives up after those 15 s and says so. A second Install at
 *             the same time is refused.
 *   HoldExit  every orderly way out of the program asks this first. False = files are being swapped right now: wait. (A
 *             Windows shutdown or log-off does not ask: the next start puts that right.)
 *   Relaunch  starts the new exe with this run's own arguments; the caller then quits. When it cannot be started, the old
 *             version is put back.
 *   RunPrompt the whole of the above as plain Windows message boxes, for a port with no window of its own.
 *   CleanUp   at every start: removes the .old files still listed (_update_old.txt), <exe>.old whether listed or not, and the
 *             work folder. An .old file whose successor is missing or empty is put back instead.
 *
 * Known limits: whoever can write to the repository's releases decides what is installed (the SHA-256 comes from the same place;
 * nothing is signed). A copy that starts in the very moment in which a swap begins can have loaded a DLL of the old version. After
 * a power cut on exFAT the order of the writes is the disk's own affair. A bundle holds plain files with plain names: one with two
 * names that differ in case only, with a name ending in .old or .new, or beginning with _update_, is refused. Once a whole new
 * version has started, its old files are gone: when it then turns out not to work, the player unpacks the earlier release's zip
 * over the folder (every file except Config::keep). Nothing here goes back to an older version by itself.
 *
 * An update made by a version from before the list of checksums (2026-12-23) knows neither the list nor the lock: it leaves .old
 * files and their names only, which CleanUp deals with at the new version's first start.
 *
 * Downloads are accepted only from https://github.com/<owner>/<repo>/releases/download/. A release without a
 * .sha256 file is not installed.
 *
 * Linux and macOS have the Check alone: the same request, made by running the system's own curl (no library is
 * linked for it; 20 s at most; a clear message when curl is missing or there is no network), and OpenInBrowser
 * (xdg-open, open). Nothing is downloaded or installed there: Release::zip_url and sha_url stay empty, Install and
 * Relaunch answer "not available", and RunPrompt prints the check's answer to the terminal.
 *
 * Testing without a network: set the environment variable RECOMP_UPDATE_TEST_URL to http://127.0.0.1:<port> and
 * serve /repos/<owner>/<repo>/releases plus the assets from there. No other host is accepted: with any other value the check
 * answers with an error and asks nobody. OpenInBrowser opens nothing and answers false while the variable is set. Only with a
 * right value (HasStandIn)
 * RECOMP_UPDATE_TEST_SWAP is looked at too, one or several of these with commas between: "wait:<ms>" waits before the install
 * begins; "hold:<ms>" stops for that long half-way through the swap; "die:<n>" ends the process on the spot after n steps (two
 * for every replaced file: the old one aside, the new one in); "nolink" does without second names, as on exFAT; "copy" copies
 * the new files in, as when they cannot be moved; "lose:<n>" removes the n-th unpacked file, as a virus scanner would;
 * "stuck:<n>" lets the n-th file go in by the two steps only; "onestep" lets the install fail where it would need them; "gone"
 * removes the new exe right after the swap, "harm" changes it, "harmdll" the file before it, "late" removes the exe only when
 * the install has ended; "lostold", with one of those, removes a library's .old file too. In FinishInterrupted: "back:<n>"
 * ends the process after n old files were put back; "refuse" does as if Windows would not let the place of the running program
 * be taken.
 *
 * No message box for an unattended run: with RECOMP_NO_BOXES=1 in the environment, or a stand-in for GitHub as above, RunPrompt's
 * boxes are not shown; their text goes to stderr ("message box (not shown): ...") and a question is answered with No, or, with
 * RECOMP_NO_BOXES=yes and such a stand-in, with Yes. A port asks BoxesOff before any box of its own.
 */
#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace recomp::update {

struct Config {
  std::string owner;              // of the GitHub repository
  std::string repo;               // its name, e.g. "game_recomp"
  std::string product;            // User-Agent name, e.g. "game_recomp"
  std::string title;              // message box caption for RunPrompt, e.g. "Game"; empty: `product`
  std::string current_version;    // this build, e.g. "0.4.2"
  std::string asset_prefix;       // the bundle is <asset_prefix><tag>.zip, e.g. "Game-PC-"
  std::string exe_name;           // "game.exe"
  std::vector<std::string> keep;  // bundle files never copied over the player's own, e.g. {"game.ini"}
};

struct Release {
  enum class Status { kUpToDate, kNewer, kError };
  Status status = Status::kError;
  std::string tag;       // "v0.4.3-alpha"
  std::string page_url;  // https://github.com/<owner>/<repo>/releases/tag/<tag>
  std::string zip_url;   // empty when the release has no bundle for this port
  std::string sha_url;   // empty when the release has no .sha256 beside the bundle
  std::string message;   // one line for the user interface
};

struct Progress {
  std::atomic<uint64_t> done{0};
  std::atomic<uint64_t> total{0};  // 0 = unknown
  std::atomic<bool> cancel{false};
  std::mutex mutex;
  std::string stage;  // guarded by mutex: "Downloading", "Checking", "Unpacking", "Installing"
};

struct InstallResult {
  bool ok = false;
  std::string message;
};

// -1, 0, 1 as `a` is older than, the same as, newer than `b`. "v1.5.6", "1.5.6", "0.4.2-alpha", "1.5.5-rc3":
// numeric major.minor.patch first. A build's own version carries no suffix, so a suffix only decides between two
// tags of the same number (-rc3 < release, rcN by N).
int CompareVersions(const std::string& a, const std::string& b);

// Starts the request on a thread of its own and returns at once. On Windows the limits are per step (10 s to find the address, 10 s
// to connect, 15 s for each send and each read); elsewhere 15 s for all of it.
std::future<Release> Check(const Config& config);

// Downloads, verifies, unpacks and installs `release` into `exe_dir` on a thread of its own.
std::future<InstallResult> DownloadAndInstall(const Config& config, const Release& release,
                                              const std::filesystem::path& exe_dir, std::shared_ptr<Progress> progress);

// Starts <exe_dir>\<exe_name> with the arguments and the working folder of this run. The caller quits right after a true.
// `without`: arguments that were for this run alone. "--check" leaves out --check and --check=<value>; "--from=", with the sign at
// its end, leaves out --from=<value> and --from followed by its value as the next argument.
// False: it could not be started, after 2 s of trying. The old version has then been put back where that was possible, and
// `message` says for the player which of the two it is.
// `with`: arguments added at the end.
bool Relaunch(const Config& config, const std::filesystem::path& exe_dir, const std::vector<std::string>& without = {},
              std::string* message = nullptr, const std::vector<std::string>& with = {});

// The files in the folder are another version's than this running program, or a mixture that the next start puts right: after an
// install (also when another start has finished it meanwhile), or after one that failed and could not put everything back. This
// program must not go on into the game then.
bool Waiting(const std::filesystem::path& exe_dir);

// For a port without a window of its own: check, ask, download, install and offer to start the new program, each
// step a plain Windows message box. Blocks until the player has answered the last one (the download shows nothing
// while it runs; the box before it says so). True when the new program was started (`without`: see Relaunch): the caller quits
// either way.
bool RunPrompt(const Config& config, const std::filesystem::path& exe_dir, const std::vector<std::string>& without = {});

// True for an unattended run (see "No message box" above; RECOMP_NO_BOXES=0 is not one): the program puts no box on the screen, it
// writes the text down.
bool BoxesOff();

// True when a stand-in for GitHub is in use. A port's own test switches that press an update button ask this, not the variable.
bool HasStandIn();

// Asked by every orderly way out of the program, from any thread. True: no file is being swapped and none will be from now
// on, so the process may end. False: a swap is running; ask again in a moment. ReleaseExit takes a true back (the
// program goes on after all).
bool HoldExit();
void ReleaseExit();

// What the start of the program has to do after FinishInterrupted.
struct Recovery {
  enum class Next {
    kGoOn,     // the files are one whole version, and this program is of it
    kRestart,  // the files changed under this program while it started: Relaunch, then end
    kStop,     // they are not, and cannot be made so now: show `player`, then end. Never go on.
  };
  Next next = Next::kGoOn;
  std::string log;     // one line; empty when there was nothing to do
  std::string player;  // for kStop: what happened and what to do
};

// The first start after an update, or after a swap that an earlier process did not finish: see the top of this file. Call it at the
// start, before CleanUp and before any other file of the bundle is loaded. Cheap when there is nothing. It waits up to 15 s when
// another copy of the program is installing an update at this moment, and up to 2 s for a file that is in use.
Recovery FinishInterrupted(const Config& config, const std::filesystem::path& exe_dir);

// Removes what an earlier update left behind (the listed .old files, <exe>.old, the work folder). Cheap; call once at start-up, after
// FinishInterrupted. Never removes an .old file whose successor is missing or empty: that one is put back. Does nothing while an
// interrupted swap is still unresolved, or while another copy is at work. Answers with one line for the log, empty as a rule.
std::string CleanUp(const Config& config, const std::filesystem::path& exe_dir);

// Opens `url` in the default browser. Only this repository's pages on https://github.com/ are opened. On Linux and
// macOS true means the desktop's opener (xdg-open, open) was started.
bool OpenInBrowser(const Config& config, const std::string& url);

// Shows a folder of this game's own (its logs) in the system's file manager. The folder must exist. On Linux and
// macOS true means the desktop's opener was started.
bool OpenFolder(const std::filesystem::path& folder);

}  // namespace recomp::update
