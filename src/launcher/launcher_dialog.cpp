/**
 * @file        launcher_dialog.cpp
 * @brief       The set-up window's screens (see the header). UI thread throughout; the work runs on worker_.
 */
#include "launcher/launcher_dialog.h"

#include <imgui.h>
#include <rex/filesystem.h>
#include <rex/logging.h>
#include <rex/platform/env.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <mutex>
#include <system_error>
#include <utility>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace daytona::launcher {

namespace {

#ifdef _WIN32
// Test switches belong to the run they were set for: a scripted pad must not drive the program that is started next.
void ForgetTestScripts() {
  for (const wchar_t* name : {L"REX_PAD_SCRIPT", L"DT_OVERLAY_OPEN", L"DT_MENU_SCRIPT", L"DT_UPDATE_AUTO"}) {
    SetEnvironmentVariableW(name, nullptr);
  }
}
#endif

}  // namespace

bool UpdatesByLauncher() {
  static const bool by = rex::platform::env::get("RECOMPLAUNCHER").value_or("") == "1";
  return by;
}

bool RestartOnUpdatePage(const recomp::update::Config& updater) {
#ifdef _WIN32
  ForgetTestScripts();
  SetEnvironmentVariableW(L"DT_QUIT_AFTER", nullptr);
  // --data_root and the like stay as they were; what was said about the set-up window was for this run.
  const bool started = recomp::update::Relaunch(updater, rex::filesystem::GetExecutableFolder(), SetupArguments(), nullptr,
                                                {"--update"});
  REXLOG_WARN("update: {}", started ? "started the program again with --update"
                                    : "could not start the program again with --update");
  return started;
#else
  (void)updater;
  return false;
#endif
}

const std::vector<std::string>& SetupArguments() {
  static const std::vector<std::string> names = {"--update", "--daytona_setup", "--daytona_setup_source=",
                                                 "--daytona_setup_no_copy"};
  return names;
}

void ShowMessage(const std::string& title, const std::string& text) {
#ifdef _WIN32
  if (recomp::update::BoxesOff()) {
    std::fprintf(stderr, "message box (not shown): %s\n", text.c_str());
    std::fflush(stderr);
    return;
  }
  MessageBoxW(nullptr, rex::to_path(text).wstring().c_str(), rex::to_path(title).wstring().c_str(),
              MB_OK | MB_ICONWARNING | MB_SETFOREGROUND);
#else
  (void)title;
  (void)text;
#endif
}

namespace {

// DT_UPDATE_AUTO="install,restart" (test runs, and only with a stand-in for GitHub: RECOMP_UPDATE_TEST_URL): the Updates
// page's buttons as if they were pressed. install: "Download and install"; restart: "Restart now"; cancel: "Cancel" while
// it downloads; quit: "Quit" while the files are being exchanged.
bool TestPresses(const char* button) {
  static const std::string wanted = [] {
    const char* v = recomp::update::HasStandIn() ? std::getenv("DT_UPDATE_AUTO") : nullptr;
    return "," + std::string(v != nullptr ? v : "") + ",";
  }();
  return wanted.find("," + std::string(button) + ",") != std::string::npos;
}

// The file dialogs, the archive reader (Windows' own tar.exe) and the updater's download and
// install exist on Windows only; on the other systems the window offers what works there: a
// typed path, the gamedata folder, and the update CHECK with a button to the release page.
#ifdef _WIN32
constexpr bool kOnWindows = true;
#else
constexpr bool kOnWindows = false;
#endif

// What a player does with a newer release where this program does not install it by itself.
#if defined(__APPLE__)
constexpr const char* kUpdateByHand =
    "This program does not install it by itself on macOS: download the new Daytona.app from the release page. "
    "Your game files are inside this app (Contents/MacOS/assets); move them into the new one.";
#elif defined(_WIN32)
constexpr const char* kUpdateByHand = "That release has no download this program can install by itself.";
#else
constexpr const char* kUpdateByHand =
    "This program does not install it by itself on Steam Deck / Linux: download the new .AppImage file from the "
    "release page and put it where this one is. Your game, settings and saved games are in the folder beside it "
    "and stay as they are.";
#endif

std::string Utf8(const std::filesystem::path& p) { return rex::path_to_utf8(p); }

std::string Trim(std::string s) {
  const auto not_space = [](unsigned char c) { return !std::isspace(c); };
  s.erase(s.begin(), std::find_if(s.begin(), s.end(), not_space));
  s.erase(std::find_if(s.rbegin(), s.rend(), not_space).base(), s.end());
  if (s.size() >= 2 && s.front() == '"' && s.back() == '"') {
    s = s.substr(1, s.size() - 2);
  }
  return s;
}

void WrappedText(const std::string& text) { ImGui::TextWrapped("%s", text.c_str()); }

const ImVec4 kWarn(1.0f, 0.75f, 0.45f, 1.0f);
const ImVec4 kGood(0.6f, 1.0f, 0.6f, 1.0f);
const ImVec4 kBad(1.0f, 0.6f, 0.5f, 1.0f);

// The key's state as the drawer fed it, whatever ImGui's key ownership says:
// ImGui's own navigation takes Esc and the gamepad's B for "cancel" and
// IsKeyPressed then answers false to everyone else.
bool RawDown(ImGuiKey key) { return ImGui::GetIO().KeysData[key - ImGuiKey_NamedKey_BEGIN].Down; }

}  // namespace

LauncherDialog::LauncherDialog(rex::ui::ImGuiDrawer* drawer, Env env) : ImGuiDialog(drawer), env_(std::move(env)) {
  instance_ = this;
  // The window was asked for (--daytona_setup, --update) with a game already in place: the Setup and Updates pages
  // then have a Play button for it.
  play_existing_ = env_.reason == Reason::kAsked && GameInPlace(env_.current_root);
  if (!env_.damaged.empty()) {
    page_ = Page::kDamaged;
  }
  if (!env_.auto_source.empty()) {
    return;  // the scripted route builds its own list in OnDraw
  }
  if (!env_.gamedata.files.empty()) {
    SourceRow row;
    row.path = env_.gamedata.dir;
    row.automatic = true;
    row.text = "gamedata\\  (" + std::to_string(env_.gamedata.files.size()) + " file(s), " +
               FormatBytes(env_.gamedata.bytes) + ")";
    sources_.push_back(std::move(row));
  }
}

LauncherDialog::~LauncherDialog() {
  if (worker_.joinable()) {
    if (progress_) {
      progress_->cancel.store(true);
    }
    worker_.join();
  }
  if (instance_ == this) {
    instance_ = nullptr;
  }
}

void LauncherDialog::OnClose() {
  if (instance_ == this) {
    instance_ = nullptr;
  }
}

void LauncherDialog::OnDraw(ImGuiIO& io) {
  if (!auto_started_ && !env_.auto_source.empty()) {
    auto_started_ = true;
    REXLOG_WARN("Launcher: scripted set-up from {}", Utf8(env_.auto_source));
    // A scripted run over the gamedata folder itself has read everything in it:
    // record the stamp, so the next start does not offer the same files as new.
    std::error_code ec;
    const bool covers_gamedata = std::filesystem::equivalent(env_.auto_source, env_.base_dir / "gamedata", ec) && !ec;
    StartInstall({env_.auto_source}, covers_gamedata, env_.auto_no_copy);
  }
  if (env_.open_update && !update_opened_ && env_.auto_source.empty()) {
    update_opened_ = true;
    GoTo(Page::kUpdate);
    StartUpdateCheck();
  }
  PollPicker();
  PollWorker();
  // DT_SETUP_INPUT_LOG=1: what the window saw of the mouse, for "I clicked and nothing happened" reports.
  static const bool log_input = std::getenv("DT_SETUP_INPUT_LOG") != nullptr;
  if (log_input) {
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
      REXLOG_WARN("Launcher: input: mouse down at {:.0f},{:.0f} (frame {})", io.MousePos.x, io.MousePos.y,
                  ImGui::GetFrameCount());
    }
    if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
      REXLOG_WARN("Launcher: input: mouse up at {:.0f},{:.0f} (frame {}){}", io.MousePos.x, io.MousePos.y,
                  ImGui::GetFrameCount(), after_release_ ? ", an action is waiting" : "");
    }
  }
  {
    const bool back_down = RawDown(ImGuiKey_GamepadFaceRight) || RawDown(ImGuiKey_Escape);
    back_pressed_ = back_down && !back_was_down_ && !ImGui::IsAnyItemActive();
    back_was_down_ = back_down;
  }
  if (after_release_) {
    bool held = false;
    for (ImGuiKey key : {ImGuiKey_GamepadFaceDown, ImGuiKey_GamepadFaceRight, ImGuiKey_Enter, ImGuiKey_KeypadEnter,
                         ImGuiKey_Space, ImGuiKey_Escape}) {
      held = held || RawDown(key);
    }
    if (!held) {
      auto action = std::move(after_release_);
      after_release_ = nullptr;
      action();
      return;  // the action may have closed the dialog
    }
  }

  ImFont* font = env_.pick_font ? env_.pick_font(io.DisplaySize) : nullptr;
  const float font_px = font ? font->LegacySize : 20.0f;
  if (font) {
    ImGui::PushFont(font, font->LegacySize);
  }
  const ImVec2 size(std::min(io.DisplaySize.x - 40.0f, 48.0f * font_px),
                    std::min(io.DisplaySize.y - 40.0f, 29.0f * font_px));
  ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Always,
                          ImVec2(0.5f, 0.5f));
  ImGui::SetNextWindowSize(size, ImGuiCond_Always);
  ImGui::SetNextWindowBgAlpha(1.0f);
  if (focus_pending_) {
    ImGui::SetNextWindowFocus();
  }
  const std::string title = "Daytona USA (recompiled) v" + env_.version + "##daytona_launcher";
  constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
                                      ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove;
  if (ImGui::Begin(title.c_str(), nullptr, kFlags)) {
    if (!font) {
      ImGui::SetWindowFontScale(io.DisplaySize.y >= 1000.0f ? 2.0f : 1.5f);
    }
    switch (page_) {
      case Page::kSetup:
        DrawSetup();
        break;
      case Page::kWorking:
        DrawWorking();
        break;
      case Page::kDone:
        DrawDone();
        break;
      case Page::kUpdate:
        DrawUpdate();
        break;
      case Page::kDamaged:
        DrawDamaged();
        break;
    }
  }
  ImGui::End();
  if (font) {
    ImGui::PopFont();
  }
}

void LauncherDialog::GoTo(Page page) {
  page_ = page;
  focus_pending_ = true;
}

void LauncherDialog::FocusHere() {
  if (focus_pending_) {
    focus_pending_ = false;
    ImGui::SetKeyboardFocusHere();
    // ImGui only activates the focused item on Enter / Space / A once its
    // navigation cursor is visible, which by default needs an arrow key first:
    // show it at once so the first press works.
    ImGui::SetNavCursorVisible(true);
  }
}

bool LauncherDialog::BackPressed() const { return !after_release_ && back_pressed_; }

void LauncherDialog::AfterRelease(std::function<void()> action) {
  if (std::getenv("DT_SETUP_INPUT_LOG") != nullptr) {
    REXLOG_WARN("Launcher: input: a button was pressed (frame {}){}", ImGui::GetFrameCount(),
                after_release_ ? "; ignored, an earlier action is still waiting" : "");
  }
  if (!after_release_) {
    after_release_ = std::move(action);
  }
}

void LauncherDialog::AddSource(const std::filesystem::path& path) {
  if (page_ == Page::kWorking || path.empty()) {
    return;
  }
  std::error_code ec;
  if (!std::filesystem::exists(path, ec)) {
    status_ = "Not found: " + Utf8(path);
    return;
  }
  for (const auto& row : sources_) {
    if (row.path == path) {
      status_ = Utf8(path) + " is in the list already.";
      return;
    }
  }
  SourceRow row;
  row.path = path;
  if (std::filesystem::is_directory(path, ec)) {
    row.text = Utf8(path) + "  (folder)";
  } else {
    row.text = Utf8(path) + "  (" + FormatBytes(uint64_t(std::filesystem::file_size(path, ec))) + ")";
  }
  sources_.push_back(std::move(row));
  status_.clear();
  preview_dirty_ = true;
  REXLOG_WARN("Launcher: added source {}", Utf8(path));
  if (page_ == Page::kDone) {
    GoTo(Page::kSetup);
  }
}

void LauncherDialog::AddTyped() {
  const std::string typed = Trim(path_buffer_);
  if (!typed.empty()) {
    AddSource(rex::to_path(typed));
    path_buffer_[0] = 0;
  }
}

void LauncherDialog::DrawSetup() {
  switch (env_.reason) {
    case Reason::kNewFiles:
      WrappedText(
          "New files were found in the gamedata folder since the last "
          "set-up. Install them now?");
      break;
    case Reason::kAsked:
      WrappedText(
          "Set-up. Add your game files, then press Install (puts the game where this program looks for it) or Play "
          "from where it is.");
      break;
    case Reason::kGameMissing:
      ImGui::PushStyleColor(ImGuiCol_Text, kWarn);
      WrappedText("The game you chose to play from is not there any more:\n" + Utf8(env_.missing_game_path) +
                  "\nPut it back where it was and start again, or add your game files below.");
      ImGui::PopStyleColor();
      break;
    case Reason::kNoGame:
      WrappedText("This program runs from your own copy of Daytona USA (Xbox 360, Xbox Live Arcade). Put it in the "
                  "gamedata folder (" +
                  Utf8(env_.base_dir / "gamedata") +
                  "), or add it here: the game package copied off your console (a file with a long hexadecimal "
                  "name)" +
                  std::string(kOnWindows ? ", a folder it was unpacked to, or a zip / 7z / rar file holding either."
                                         : " or a folder it was unpacked to.") +
                  " Files are recognised by what they hold, not by name.");
      break;
  }
  if (!env_.old_saves.empty()) {
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Text, kWarn);
    WrappedText(env_.old_saves);
    ImGui::PopStyleColor();
  }
  ImGui::Spacing();
  if (env_.reason == Reason::kNewFiles && !env_.gamedata.fresh.empty()) {
    ImGui::TextDisabled("New or changed:");
    const size_t shown = std::min<size_t>(env_.gamedata.fresh.size(), 5);
    for (size_t i = 0; i < shown; ++i) {
      ImGui::BulletText("%s", env_.gamedata.fresh[i].c_str());
    }
    if (env_.gamedata.fresh.size() > shown) {
      ImGui::TextDisabled("   and %zu more", env_.gamedata.fresh.size() - shown);
    }
    ImGui::Spacing();
  }

  const bool busy = picker_.pending();
  ImGui::BeginDisabled(busy);
  if (sources_.empty()) {
    FocusHere();
  }
  if (preview_dirty_) {
    preview_dirty_ = false;
    std::vector<std::filesystem::path> paths;
    for (const auto& row : sources_) {
      paths.push_back(row.path);
    }
    preview_ = paths.empty() ? InPlaceGame{} : FindInPlaceGame(paths, env_.images);
  }
  if (kOnWindows) {
    if (ImGui::Button("Add a file...")) {
      picker_.Open(env_.native_window, false, "Pick your Daytona USA package (or an archive holding it)");
    }
    ImGui::SameLine();
    if (ImGui::Button("Add a folder...")) {
      picker_.Open(env_.native_window, true, "Pick the folder that holds your game files");
    }
    ImGui::SameLine();
    ImGui::TextDisabled("or drop a file on this window");
    ImGui::TextUnformatted("Or type a path:");
  } else {
    ImGui::TextUnformatted("Type or paste the path of your game package, or of the folder it was unpacked to:");
  }
  ImGui::SetNextItemWidth(-90.0f * (ImGui::GetFontSize() / 10.0f) / 2.0f);
  const bool entered =
      ImGui::InputText("##path", path_buffer_, sizeof(path_buffer_), ImGuiInputTextFlags_EnterReturnsTrue);
  ImGui::SameLine();
  if (ImGui::Button("Add") || entered) {
    AddTyped();
  }
  ImGui::EndDisabled();
  ImGui::Spacing();

  ImGui::TextUnformatted(sources_.empty() ? "Nothing to read yet." : "Will be read:");
  const bool offer_in_place = preview_.available && !sources_.empty();
  // The player is only asked "which way" when the new files are the first game;
  // later additions keep the way in use.
  const bool keep_way = env_.reason == Reason::kNewFiles && env_.current_is_in_place;
  const float footer = ImGui::GetFrameHeightWithSpacing() * 2.2f +
                       ImGui::GetTextLineHeightWithSpacing() * (status_.empty() ? 0.0f : 2.0f) +
                       ImGui::GetTextLineHeightWithSpacing() * ((offer_in_place && !keep_way) ? 3.0f : 0.0f);
  if (ImGui::BeginChild("##sources", ImVec2(0, -footer), ImGuiChildFlags_Borders)) {
    int remove = -1;
    for (size_t i = 0; i < sources_.size(); ++i) {
      ImGui::PushID(int(i));
      ImGui::TextUnformatted(sources_[i].text.c_str());
      if (!sources_[i].automatic) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Remove")) {
          remove = int(i);
        }
      }
      ImGui::PopID();
    }
    if (remove >= 0) {
      sources_.erase(sources_.begin() + remove);
      preview_dirty_ = true;
    }
  }
  ImGui::EndChild();
  if (!status_.empty()) {
    ImGui::PushStyleColor(ImGuiCol_Text, kWarn);
    WrappedText(status_);
    ImGui::PopStyleColor();
  }
  ImGui::TextDisabled("Your files are only read, never changed or moved.");
  if (offer_in_place && !keep_way) {
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextDisabled(
        "Install copies the game (about 230 MB) into %s and plays from there. Play from where it is copies nothing "
        "and plays from %s, which must stay where it is.",
        Utf8(env_.assets_dir.filename()).c_str(), Utf8(preview_.path).c_str());
    ImGui::PopTextWrapPos();
  }
  ImGui::Separator();
  ImGui::BeginDisabled(sources_.empty() || busy);
  if (!sources_.empty()) {
    FocusHere();
  }
  const auto start = [this](bool no_copy) {
    std::vector<std::filesystem::path> paths;
    bool stamp = false;
    for (const auto& row : sources_) {
      paths.push_back(row.path);
      stamp = stamp || row.automatic;
    }
    StartInstall(std::move(paths), stamp, no_copy);
  };
  if (keep_way) {
    if (ImGui::Button("Add the new files")) {
      start(true);
    }
  } else {
    if (ImGui::Button("Install")) {
      start(false);
    }
    if (offer_in_place) {
      ImGui::SameLine();
      if (ImGui::Button("Play from where it is")) {
        start(true);
      }
    }
  }
  ImGui::EndDisabled();
  ImGui::SameLine();
  if (env_.reason == Reason::kGameMissing && GameInPlace(env_.assets_dir)) {
    if (ImGui::Button("Play the installed copy")) {
      REXLOG_WARN("Launcher: the remembered game path is missing; playing the installed copy");
      AfterRelease([this] { FinishPlay(); });
    }
    ImGui::SameLine();
  }
  if (play_existing_) {
    if (ImGui::Button("Play")) {
      AfterRelease([this] { FinishPlay(); });
    }
    ImGui::SameLine();
  }
  if (env_.reason == Reason::kNewFiles) {
    if (ImGui::Button("Skip")) {
      WriteGamedataStamp(env_.base_dir, env_.gamedata);
      REXLOG_WARN("Launcher: new files in gamedata skipped; recorded as seen");
      AfterRelease([this] { FinishPlay(); });
    }
    ImGui::SameLine();
  }
  if (env_.no_updates.empty()) {
    if (ImGui::Button("Check for updates")) {
      AfterRelease([this] {
        GoTo(Page::kUpdate);
        StartUpdateCheck();
      });
    }
    ImGui::SameLine();
  }
  if (ImGui::Button("Quit")) {
    if (env_.on_quit) {
      env_.on_quit();
    }
  }
  if (!env_.no_updates.empty()) {
    ImGui::SameLine();
    ImGui::TextDisabled("%s", env_.no_updates.c_str());
  }
}

void LauncherDialog::StartUpdateCheck() {
  if (update_check_.valid() || update_install_.valid()) {
    return;
  }
  update_answered_ = false;
  update_installed_ = false;
  // The only network request this program makes, and only from here.
  update_check_ = recomp::update::Check(env_.update);
}

void LauncherDialog::PollUpdateInstall() {
  if (!update_install_.valid() || update_install_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
    return;
  }
  // DT_UPDATE_LATE=<seconds> (test runs, and only with a stand-in for GitHub): the result is taken that much later, as by a
  // window that stood still meanwhile.
  if (const char* v = std::getenv("DT_UPDATE_LATE"); v != nullptr && recomp::update::HasStandIn()) {
    static const auto ready = std::chrono::steady_clock::now();
    if (std::chrono::steady_clock::now() - ready < std::chrono::seconds(std::atoi(v))) {
      return;
    }
  }
  update_result_ = update_install_.get();
  update_installed_ = true;
  files_changed_ = recomp::update::Waiting(env_.exe_dir);
  update_progress_.reset();
  focus_pending_ = true;
  REXLOG_WARN("Launcher: update install: {}{}", update_result_.message,
              files_changed_ ? " (the files are not this program's: no Play from here)" : "");
}

LauncherDialog::AfterExchange LauncherDialog::HowTheExchangeEnded() {
  PollUpdateInstall();
  if (update_install_.valid()) {
    return AfterExchange::kNotYet;
  }
  if (update_installed_ && !update_result_.ok) {
    will_close_ = false;
    return AfterExchange::kFailed;
  }
  return AfterExchange::kDone;
}

void LauncherDialog::DrawUpdate() {
  using Status = recomp::update::Release::Status;
  const auto ready = [](auto& future) {
    return future.valid() && future.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
  };
  if (ready(update_check_)) {
    update_release_ = update_check_.get();
    update_answered_ = true;
    REXLOG_WARN("Launcher: update check: {}", update_release_.message);
  }
  PollUpdateInstall();
  const bool checking = update_check_.valid();
  const bool installing = update_install_.valid();

  ImGui::TextUnformatted("Updates");
  ImGui::Separator();
  ImGui::Spacing();
  if (checking) {
    ImGui::TextUnformatted("Asking GitHub for the newest release...");
    ImGui::ProgressBar(-1.0f * float(ImGui::GetTime()), ImVec2(-1, 0), "checking...");
  } else if (installing) {
    std::string stage;
    {
      std::lock_guard<std::mutex> lock(update_progress_->mutex);
      stage = update_progress_->stage;
    }
    const double done = double(update_progress_->done.load()) / (1024.0 * 1024.0);
    const double total = double(update_progress_->total.load()) / (1024.0 * 1024.0);
    ImGui::Text("%s %s...", stage.c_str(), update_release_.tag.c_str());
    if (stage == "Downloading" && total > 0.0) {
      char label[64];
      std::snprintf(label, sizeof(label), "%.1f of %.1f MB", done, total);
      ImGui::ProgressBar(float(done / total), ImVec2(-1, 0), label);
    } else {
      ImGui::ProgressBar(-1.0f * float(ImGui::GetTime()), ImVec2(-1, 0), "working...");
    }
    const bool exchanging = stage == "Installing";
    if (exchanging && TestPresses("quit") && !will_close_ && env_.on_quit) {
      env_.on_quit();
    }
    if (exchanging) {   // too late to cancel; the way out waits for it (MayEnd in main.cpp)
      WrappedText(will_close_ ? "The files are being put in place. This window closes by itself as soon as that is done."
                              : "The files are being put in place.");
    } else {
      FocusHere();
      if (ImGui::Button("Cancel") || BackPressed() || (stage == "Downloading" && done > 0.0 && TestPresses("cancel"))) {
        update_progress_->cancel.store(true);
      }
    }
  } else if (update_installed_) {
    ImGui::PushStyleColor(ImGuiCol_Text, update_result_.ok ? kGood : kBad);
    WrappedText(update_result_.message);
    ImGui::PopStyleColor();
    ImGui::Spacing();
    if (update_result_.ok) {
      FocusHere();
      static bool auto_restart = TestPresses("restart");
      const bool restart_now = std::exchange(auto_restart, false);
      if (ImGui::Button("Restart now") || restart_now) {
        AfterRelease([this] {
#ifdef _WIN32
          ForgetTestScripts();
#endif
          // As this one was started (--data_root and the like), but not into the set-up window again.
          std::string why;
          if (recomp::update::Relaunch(env_.update, env_.exe_dir, SetupArguments(), &why)) {
            REXLOG_WARN("Launcher: the updated program was started; closing this one");
            if (env_.on_quit) {
              env_.on_quit();
            }
          } else {
            update_result_.ok = false;
            update_result_.message = why;
            files_changed_ = recomp::update::Waiting(env_.exe_dir);
            focus_pending_ = true;
            REXLOG_WARN("Launcher: update restart: {}", why);
          }
        });
      }
      ImGui::SameLine();
    }
    // The files are not this program's any more: no way from here into the game (Back leads to pages with a Play).
    if (files_changed_) {
      if (!update_result_.ok) {
        FocusHere();
      }
      if (ImGui::Button("Quit") && env_.on_quit) {
        env_.on_quit();
      }
    }
  } else if (update_answered_) {
    const ImVec4 colour = update_release_.status == Status::kNewer      ? kGood
                          : update_release_.status == Status::kUpToDate ? ImGui::GetStyleColorVec4(ImGuiCol_Text)
                                                                        : kWarn;
    ImGui::PushStyleColor(ImGuiCol_Text, colour);
    WrappedText(update_release_.message);
    ImGui::PopStyleColor();
    ImGui::Spacing();
    if (update_release_.status == Status::kNewer) {
      const bool installable = !update_release_.zip_url.empty() && !update_release_.sha_url.empty();
      if (installable) {
        WrappedText("Download and install replaces " + env_.update.exe_name +
                    " and the text files beside it. Your game files, saved games and daytona.ini are not touched.");
        // The cursor does NOT start here (it starts on "Back", below): this window can come to the front
        // while the player is typing somewhere else, and a stray Enter must not start an install. Seen
        // 2026-12-13, when a test's Updates window took a key press meant for another program.
        static bool auto_install = TestPresses("install");
        const bool install_now = std::exchange(auto_install, false);
        if (ImGui::Button("Download and install") || install_now) {
          AfterRelease([this] {
            update_progress_ = std::make_shared<recomp::update::Progress>();
            update_install_ =
                recomp::update::DownloadAndInstall(env_.update, update_release_, env_.exe_dir, update_progress_);
          });
        }
        ImGui::SameLine();
      } else {
        WrappedText(kUpdateByHand);
        if (!kOnWindows) {
          // Readable where no browser comes up (a Steam Deck in Game Mode).
          ImGui::TextDisabled("%s", update_release_.page_url.c_str());
        }
        FocusHere();
      }
      if (ImGui::Button("Open the release page")) {
        const bool opened = recomp::update::OpenInBrowser(env_.update, update_release_.page_url);
        REXLOG_WARN("Launcher: update check: the release page {} {}", update_release_.page_url,
                    opened ? "was handed to the browser" : "could not be opened");
        if (!opened) {
          update_release_.status = Status::kError;
          update_release_.message = "Could not open a browser: " + update_release_.page_url;
        }
      }
      ImGui::SameLine();
    } else {
      FocusHere();
      if (ImGui::Button("Check again")) {
        AfterRelease([this] { StartUpdateCheck(); });
      }
      ImGui::SameLine();
    }
  }
  if (!checking && !installing && !files_changed_) {
    // "Back" has the cursor before the check has answered, and when the answer offers an install (see above).
    const bool install_offered = update_answered_ && !update_installed_ &&
                                 update_release_.status == Status::kNewer && !update_release_.zip_url.empty() &&
                                 !update_release_.sha_url.empty();
    if ((!update_answered_ && !update_installed_) || install_offered) {
      FocusHere();
    }
    if (ImGui::Button("Back") || BackPressed()) {
      AfterRelease([this] { GoTo(Page::kSetup); });
    }
    // Nothing to install (or the player chose not to): straight into the game that is in place.
    if (play_existing_) {
      ImGui::SameLine();
      if (ImGui::Button("Play")) {
        AfterRelease([this] { FinishPlay(); });
      }
    }
  }
}

void LauncherDialog::DrawWorking() {
  ImGui::TextUnformatted("Installing your game files...");
  ImGui::Spacing();
  const float footer = ImGui::GetFrameHeightWithSpacing() * 3.6f;
  if (ImGui::BeginChild("##log", ImVec2(0, -footer), ImGuiChildFlags_Borders)) {
    const size_t first = log_.size() > 300 ? log_.size() - 300 : 0;
    for (size_t i = first; i < log_.size(); ++i) {
      ImGui::TextWrapped("%s", log_[i].c_str());
    }
    if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - ImGui::GetTextLineHeight() * 2.0f) {
      ImGui::SetScrollHereY(1.0f);
    }
  }
  ImGui::EndChild();
  ImGui::TextDisabled("%s", current_.c_str());
  if (fraction_ >= 0.0f) {
    char label[32];
    std::snprintf(label, sizeof(label), "%.0f%%", fraction_ * 100.0f);
    ImGui::ProgressBar(fraction_, ImVec2(-1, 0), label);
  } else {
    ImGui::ProgressBar(-1.0f * float(ImGui::GetTime()), ImVec2(-1, 0), "working...");
  }
  FocusHere();
  if (ImGui::Button("Cancel") || BackPressed()) {
    if (progress_) {
      progress_->cancel.store(true);
    }
  }
}

void LauncherDialog::DrawDone() {
  using Status = InstallResult::Status;
  const ImVec4 colour = result_.status == Status::kOk ? kGood
                        : (result_.status == Status::kNoGame || result_.status == Status::kNothing ||
                           result_.status == Status::kCancelled)
                            ? kWarn
                            : kBad;
  ImGui::PushStyleColor(ImGuiCol_Text, colour);
  WrappedText(result_.headline);
  ImGui::PopStyleColor();
  ImGui::Spacing();
  const float footer = ImGui::GetFrameHeightWithSpacing() * 1.4f;
  if (ImGui::BeginChild("##summary", ImVec2(0, -footer), ImGuiChildFlags_Borders)) {
    for (const auto& [level, text] : result_.lines) {
      if (text == result_.headline) {
        continue;
      }
      const bool tint = level != Level::kInfo;
      if (tint) {
        ImGui::PushStyleColor(ImGuiCol_Text, level == Level::kOk ? kGood : (level == Level::kWarn ? kWarn : kBad));
      }
      ImGui::TextWrapped("%s", text.c_str());
      if (tint) {
        ImGui::PopStyleColor();
      }
    }
  }
  ImGui::EndChild();
  ImGui::Separator();
  const bool can_play = GameInPlace(PlayRoot()) && env_.on_play;
  if (can_play) {
    FocusHere();
    if (ImGui::Button("Play")) {
      AfterRelease([this] { FinishPlay(); });
    }
    ImGui::SameLine();
  } else {
    FocusHere();
  }
  if (ImGui::Button("Add more files") || (!can_play && BackPressed())) {
    status_.clear();
    GoTo(Page::kSetup);
  }
  ImGui::SameLine();
  if (ImGui::Button("Quit")) {
    if (env_.on_quit) {
      env_.on_quit();
    }
  }
}

// The game in place is damaged (dt_game_files.cpp has the words), where there is no message box to say so.
void LauncherDialog::DrawDamaged() {
  WrappedText(env_.damaged);
  ImGui::Spacing();
  ImGui::Separator();
  FocusHere();
  if (ImGui::Button("Add your game files")) {
    AfterRelease([this] { GoTo(Page::kSetup); });
  }
  ImGui::SameLine();
  if ((ImGui::Button("Quit") || BackPressed()) && env_.on_quit) {
    env_.on_quit();
  }
}

std::filesystem::path LauncherDialog::PlayRoot() const {
  if (!result_.play_root.empty()) {
    return result_.play_root;
  }
  return !env_.current_root.empty() ? env_.current_root : env_.assets_dir;
}

void LauncherDialog::StartInstall(std::vector<std::filesystem::path> sources, bool records_stamp, bool no_copy) {
  if (worker_.joinable()) {
    return;
  }
  progress_ = std::make_unique<Progress>();
  worker_done_.store(false);
  records_stamp_ = records_stamp;
  result_ = {};
  log_.clear();
  current_.clear();
  fraction_ = -1.0f;
  GoTo(Page::kWorking);
  InstallOptions options;
  options.sources = std::move(sources);
  options.exe_dir = env_.exe_dir;
  options.assets_dir = env_.assets_dir;
  options.current_root = env_.current_root;
  options.no_copy = no_copy;
  options.images = env_.images;
  REXLOG_WARN("Launcher: {} started from {} source(s); game {}",
              no_copy ? "set-up (play from where it is)" : "install", options.sources.size(),
              no_copy ? std::string("stays where it is") : "into " + Utf8(env_.assets_dir));
  Progress* progress = progress_.get();
  worker_ = std::thread([this, options = std::move(options), progress] {
    try {
      result_ = RunInstall(options, *progress);
    } catch (const std::exception& e) {
      result_ = {};
      result_.headline = std::string("The install stopped on an error: ") + e.what();
    } catch (...) {
      result_ = {};
      result_.headline = "The install stopped on an unknown error.";
    }
    worker_done_.store(true);
  });
}

void LauncherDialog::PollWorker() {
  if (!worker_.joinable()) {
    return;
  }
  if (progress_) {
    log_ = progress_->Snapshot(fraction_, current_);
  }
  if (!worker_done_.load()) {
    return;
  }
  worker_.join();
  using Status = InstallResult::Status;
  const char* name = "failed";
  switch (result_.status) {
    case Status::kOk:
      name = "ok";
      break;
    case Status::kNoGame:
      name = "no game";
      break;
    case Status::kNothing:
      name = "nothing found";
      break;
    case Status::kRefused:
      name = "refused";
      break;
    case Status::kFailed:
      name = "failed";
      break;
    case Status::kCancelled:
      name = "cancelled";
      break;
  }
  REXLOG_WARN("Launcher: install finished: {} ({})", name, result_.headline);
  if (records_stamp_ &&
      (result_.status == Status::kOk || result_.status == Status::kNoGame || result_.status == Status::kNothing)) {
    if (WriteGamedataStamp(env_.base_dir, env_.gamedata)) {
      REXLOG_WARN("Launcher: gamedata recorded as processed");
    }
  }
  if (result_.status == Status::kOk && env_.on_remember_game) {
    if (result_.remember == InstallResult::Remember::kSet) {
      env_.on_remember_game(result_.play_root);
    } else if (result_.remember == InstallResult::Remember::kClear) {
      env_.on_remember_game({});
    }
  }
  if (result_.status == Status::kOk || result_.status == Status::kNoGame || result_.status == Status::kNothing) {
    // What was read is done with: "Add more files" starts a fresh list (a
    // failed or cancelled run keeps it).
    sources_.clear();
    preview_dirty_ = true;
    env_.reason = Reason::kAsked;
    env_.current_is_in_place = result_.remember == InstallResult::Remember::kSet ||
                               (result_.remember == InstallResult::Remember::kKeep && env_.current_is_in_place);
  }
  GoTo(Page::kDone);
  if (!env_.auto_source.empty()) {
    if (result_.status == Status::kOk && GameInPlace(PlayRoot())) {
      FinishPlay();
    } else {
      REXLOG_WARN("Launcher: the scripted set-up did not produce a game ({}); staying on the result page", name);
    }
  }
}

void LauncherDialog::PollPicker() {
  std::filesystem::path picked;
  std::string error;
  switch (picker_.Poll(picked, error)) {
    case PickState::kPicked:
      AddSource(picked);
      break;
    case PickState::kFailed:
      status_ = error;
      break;
    default:
      break;
  }
}

void LauncherDialog::FinishPlay() {
  if (files_changed_) {  // no page offers it then; should one ever, not into another version's files
    GoTo(Page::kUpdate);
    return;
  }
  if (env_.on_play && env_.why_not) {
    env_.damaged = env_.why_not(PlayRoot());
    if (!env_.damaged.empty()) {
      GoTo(Page::kDamaged);
      return;
    }
  }
  if (env_.on_play) {
    auto play = std::move(env_.on_play);
    env_.on_play = nullptr;
    play(PlayRoot());
  }
  Close();
}

}  // namespace daytona::launcher
