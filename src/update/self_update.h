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
 *             zip with Windows' own tar.exe, then replaces every file the bundle holds (never the ones in
 *             Config::keep): the old file is renamed to <name>.old, which works for a running exe and its loaded
 *             DLLs, and the new one is moved in. A failure part-way puts every file back. The rest of the folder is
 *             left alone.
 *   Relaunch  starts the new exe; the caller then quits.
 *   RunPrompt the whole of the above as plain Windows message boxes, for a port with no window of its own.
 *   CleanUp   at the next start: removes the .old files the update listed (_update_old.txt) and the work folder.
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
 * serve /repos/<owner>/<repo>/releases plus the assets from there. No other host is accepted.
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
  std::string owner;              // "springah"
  std::string repo;               // the GitHub repository, e.g. "daytona_recomp"
  std::string product;            // User-Agent name, e.g. "daytona_recomp"
  std::string title;              // message box caption for RunPrompt, e.g. "Daytona USA"; empty: `product`
  std::string current_version;    // this build, e.g. "0.4.2"
  std::string asset_prefix;       // the bundle is <asset_prefix><tag>.zip, e.g. "DaytonaUSA-PC-"
  std::string exe_name;           // "daytona.exe"
  std::vector<std::string> keep;  // bundle files never copied over the player's own, e.g. {"daytona.ini"}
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

// Starts the request on a thread of its own and returns at once (10 s connect / 15 s total at most).
std::future<Release> Check(const Config& config);

// Downloads, verifies, unpacks and installs `release` into `exe_dir` on a thread of its own.
std::future<InstallResult> DownloadAndInstall(const Config& config, const Release& release,
                                              const std::filesystem::path& exe_dir, std::shared_ptr<Progress> progress);

// Starts <exe_dir>\<exe_name>. The caller quits right after a true.
bool Relaunch(const Config& config, const std::filesystem::path& exe_dir);

// For a port without a window of its own: check, ask, download, install and offer to start the new program, each
// step a plain Windows message box. Blocks until the player has answered the last one (the download shows nothing
// while it runs; the box before it says so). True when the new program was started: the caller quits either way.
bool RunPrompt(const Config& config, const std::filesystem::path& exe_dir);

// Removes what an earlier update left behind (the listed .old files, the work folder). Cheap; call once at start-up.
void CleanUp(const Config& config, const std::filesystem::path& exe_dir);

// Opens `url` in the default browser. Only this repository's pages on https://github.com/ are opened. On Linux and
// macOS true means the desktop's opener (xdg-open, open) was started.
bool OpenInBrowser(const Config& config, const std::string& url);

// Shows a folder of this game's own (its logs) in the system's file manager. The folder must exist. On Linux and
// macOS true means the desktop's opener was started.
bool OpenFolder(const std::filesystem::path& folder);

}  // namespace recomp::update
