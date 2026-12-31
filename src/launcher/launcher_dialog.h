/**
 * @file        launcher_dialog.h
 * @brief       The set-up window: first-run install of the player's own game files, drawn inside daytona.exe's window.
 *
 * The sibling ports' launcher (BSD 3-Clause), with this port's text. An ImGuiDialog (the
 * SDK's overlay stack) shown from ReXApp::OnFinalizePaths before the game's executable is loaded. Three pages: Setup
 * (what will be read, add files / folders / a typed path / a dropped file), Working (worker thread, progress bar,
 * current item, Cancel) and Done (summary, Play, Quit), plus an Updates page (src/update/self_update.h: nothing is
 * asked of the network until the player opens it) and, on Linux, one that says that the game in place is damaged.
 * No settings page, no shader step.
 *
 * UI thread throughout: the drawer that draws it is driven from the UI thread while it is up (main.cpp), so a
 * dropped file and a button press never race.
 */
#pragma once

#include <rex/ui/imgui_dialog.h>

#include <atomic>
#include <filesystem>
#include <functional>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

struct ImFont;
struct ImVec2;

#include "launcher/file_picker.h"
#include "launcher/game_source.h"
#include "update/self_update.h"

namespace daytona::launcher {

// RECOMPLAUNCHER=1 (RecompLauncher sets it for every game it starts): the launcher installs and updates the game, so
// this program does not. The settings menu and the set-up window say so instead, and --update does nothing.
bool UpdatesByLauncher();
inline constexpr const char* kUpdatesByLauncher =
    "RecompLauncher started the game and updates it (the variable RECOMPLAUNCHER is set).";

// Starts this program once more with this run's command line plus --update, so that its set-up window opens on the
// Updates page (the in-game "Check for updates" hands the install over to it: the install replaces the exe, which
// cannot happen in the running game). The caller quits right after a true. Windows only: false elsewhere, and when
// the program could not be started.
bool RestartOnUpdatePage(const recomp::update::Config& updater);

// The arguments that opened the set-up window (update::Relaunch, `without`): the updated program goes on without them.
const std::vector<std::string>& SetupArguments();

// A plain message box, before there is a window of our own. Windows only; nothing elsewhere.
void ShowMessage(const std::string& title, const std::string& text);

class LauncherDialog final : public rex::ui::ImGuiDialog {
 public:
  enum class Reason {
    kNoGame,       // no default.xex in the game data root
    kNewFiles,     // the game is installed, gamedata\ holds files not processed yet
    kAsked,        // --daytona_setup
    kGameMissing,  // daytona.ini's game_path names a folder that is not there any more
  };

  struct Env {
    std::filesystem::path exe_dir;
    std::filesystem::path base_dir;      // where gamedata\ and its stamp live: beside the exe, or --data_root
    std::filesystem::path assets_dir;    // where "Install" puts the game
    std::filesystem::path current_root;  // the game data root the exe would start with
    bool current_is_in_place = false;    // that root is a "Play from where it is" choice, not our own folder
    std::filesystem::path missing_game_path;  // Reason::kGameMissing: what daytona.ini remembered
    std::string version;
    void* native_window = nullptr;  // for the file dialogs' parent
    Reason reason = Reason::kNoGame;
    GamedataScan gamedata;              // gamedata\ as it was when the window opened
    std::vector<KnownImage> images;     // the executable(s) this program holds the code for
    std::filesystem::path auto_source;  // --daytona_setup_source: install from this at once, then play
    bool auto_no_copy = false;          // --daytona_setup_no_copy: the scripted route plays from where it is
    recomp::update::Config update;      // which repository and bundle the Updates page asks about
    std::string no_updates;             // not empty: said instead of the "Check for updates" button
    std::string old_saves;              // not empty: a sentence about saves this start does not use
    bool open_update = false;           // --update: open on the Updates page and check at once
    std::string damaged;                // not empty: why the game in place did not start; the window opens on it
    std::function<std::string(const std::filesystem::path& game_root)>
        why_not;  // asked before Play: why that game cannot start, shown instead ("" = it can); may be empty
    std::function<bool(const std::filesystem::path& game_root)>
        whole;  // are that game's files all right? There is no Play for a damaged game. May be empty: not looked at
    ImFont* (*pick_font)(ImVec2 display) = nullptr;  // the font for a window of this size; may be null
    std::function<void(const std::filesystem::path& game_root)>
        on_play;  // UI thread; the dialog closes itself right after
    std::function<void(const std::filesystem::path& game_path)> on_remember_game;  // daytona.ini game_path ("" clears)
    std::function<void()> on_quit;                                                 // UI thread
  };

  // Owned by the drawer, as every ImGuiDialog: it deletes itself on Close().
  LauncherDialog(rex::ui::ImGuiDrawer* drawer, Env env);
  ~LauncherDialog() override;

  static LauncherDialog* instance() { return instance_; }

  // A file or folder dropped on the window (UI thread).
  void AddSource(const std::filesystem::path& path);

  // The window has the focus again (UI thread): a game that was damaged may have been put right meanwhile.
  void LookAgain();

  // The program was asked to end while an update exchanges its files, and ends as soon as that is over (UI thread).
  void WillClose() { will_close_ = true; }
  // Asked when the exchange that WillClose was about is over (UI thread). kFailed: the player has not seen that yet, so
  // the window stays and shows it.
  enum class AfterExchange { kNotYet, kDone, kFailed };
  AfterExchange HowTheExchangeEnded();

  // Keyboard and gamepad navigation, and the dialog owns the input while it is up.
  bool WantsGamepadNavigation() const override { return true; }

 protected:
  void OnDraw(ImGuiIO& io) override;
  void OnClose() override;

 private:
  enum class Page { kSetup, kWorking, kDone, kUpdate, kDamaged };
  struct SourceRow {
    std::filesystem::path path;
    bool automatic = false;  // the gamedata folder
    std::string text;
  };

  void DrawSetup();
  void DrawWorking();
  void DrawDone();
  void DrawUpdate();
  void DrawDamaged();
  void StartUpdateCheck();
  void PollUpdateInstall();

  void StartInstall(std::vector<std::filesystem::path> sources, bool records_stamp, bool no_copy);
  std::filesystem::path PlayRoot() const;
  void LookAtGame();
  void PollWorker();
  void PollPicker();
  void FinishPlay();
  void GoTo(Page page);
  void FocusHere();
  bool BackPressed() const;
  void AfterRelease(std::function<void()> action);
  void AddTyped();

  Env env_;
  Page page_ = Page::kSetup;
  bool auto_started_ = false;
  bool update_opened_ = false;
  bool play_existing_ = false;  // asked-for window with a game in place: offer Play
  bool game_whole_ = false;     // LookAtGame: the game that Play would start is there and not damaged
  bool focus_pending_ = true;
  std::function<void()> after_release_;
  bool back_pressed_ = false;
  bool back_was_down_ = false;

  // Setup page.
  std::vector<SourceRow> sources_;
  char path_buffer_[1024] = {};
  std::string status_;
  FilePicker picker_;
  bool preview_dirty_ = true;
  InPlaceGame preview_;  // the game on the list that can be played where it is

  // Worker.
  std::unique_ptr<Progress> progress_;
  std::thread worker_;
  std::atomic<bool> worker_done_{false};
  InstallResult result_;
  bool records_stamp_ = false;
  std::vector<std::string> log_;
  std::string current_;
  float fraction_ = -1.0f;

  // Updates page.
  std::future<recomp::update::Release> update_check_;
  recomp::update::Release update_release_;
  bool update_answered_ = false;
  std::future<recomp::update::InstallResult> update_install_;
  std::shared_ptr<recomp::update::Progress> update_progress_;
  recomp::update::InstallResult update_result_;
  bool update_installed_ = false;
  bool files_changed_ = false;  // recomp::update::Waiting after an install
  bool will_close_ = false;

  static inline LauncherDialog* instance_ = nullptr;
};

}  // namespace daytona::launcher
