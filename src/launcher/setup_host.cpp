/**
 * @file        setup_host.cpp
 * @brief       What the set-up window is told of this game (see the header). All of it runs on the UI thread, but for
 *              SetupHost::install, which the pages call on a worker thread of theirs.
 */
#include "launcher/setup_host.h"

#include <ports_menu_files/file_picker.h>
#include <rex/logging.h>

#include <chrono>
#include <cstdlib>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

#include "dt_game_files.h"
#include "launcher/program_start.h"

namespace daytona::launcher {

namespace {

// The file dialogs, the archive reader (Windows' own tar.exe) and the updater's download and
// install exist on Windows only; on the other systems the window offers what works there: a
// typed path, the gamedata folder, and the update CHECK with a button to the release page.
#ifdef _WIN32
constexpr bool kOnWindows = true;
#else
constexpr bool kOnWindows = false;
#endif

// DT_UPDATE_AUTO="install,restart" (test runs, and only with a stand-in for GitHub: RECOMP_UPDATE_TEST_URL): the Updates
// page's buttons as if they were pressed. install: "Download and install"; restart: "Restart now"; cancel: "Cancel" while
// it downloads; quit: "Quit" while the files are being exchanged. To the question at a start (DT_UPDATE_AT_START, main.cpp):
// yes, not now, or skip.
bool TestPresses(const char* button) {
  static const std::string wanted = [] {
    const char* v = pmenu::update::HasStandIn() ? std::getenv("DT_UPDATE_AUTO") : nullptr;
    return "," + std::string(v != nullptr ? v : "") + ",";
  }();
  return wanted.find("," + std::string(button) + ",") != std::string::npos;
}

// The updater works on threads of its own and answers through futures; the pages ask once a picture. UI thread only.
struct Updater {
  pmenu::update::Config config;
  std::filesystem::path exe_dir;
  std::future<pmenu::update::Release> asked;
  pmenu::update::Release release;  // the last answer: the install needs its addresses
  std::future<pmenu::update::InstallResult> installing;
  std::shared_ptr<pmenu::update::Progress> progress;
  std::optional<std::chrono::steady_clock::time_point> ready;  // DT_UPDATE_LATE
};

template <class T>
bool Ready(const std::future<T>& answer) {
  return answer.valid() && answer.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
}

pmenu::SetupRelease ReleaseOf(const pmenu::update::Release& from) {
  using Status = pmenu::update::Release::Status;
  using State = pmenu::SetupRelease::State;
  pmenu::SetupRelease to;
  to.state = from.status == Status::kNewer      ? State::Newer
             : from.status == Status::kUpToDate ? State::UpToDate
                                                : State::Failed;
  to.message = from.message;
  to.tag = from.tag;
  to.page_url = from.page_url;
  to.installable = !from.zip_url.empty() && !from.sha_url.empty();
  return to;
}

pmenu::SetupUpdateStep StepOf(pmenu::update::Progress& progress) {
  using Stage = pmenu::SetupUpdateStep::Stage;
  pmenu::SetupUpdateStep step;
  {
    const std::lock_guard<std::mutex> lock(progress.mutex);
    step.stage = progress.stage == "Downloading"  ? Stage::Download
                 : progress.stage == "Checking"   ? Stage::Check
                 : progress.stage == "Unpacking"  ? Stage::Unpack
                 : progress.stage == "Installing" ? Stage::Exchange
                                                  : Stage::Other;
  }
  step.done = progress.done.load();
  step.total = progress.total.load();
  return step;
}

pmenu::SetupUpdates UpdatesOf(const SetupPlaces& at) {
  const auto updater = std::make_shared<Updater>();
  updater->config = at.updater;
  updater->exe_dir = at.exe_dir;

  pmenu::SetupUpdates to;
  if (UpdatesByLauncher()) {
    to.off = kUpdatesByLauncher;
  }
  to.installs = kOnWindows;
  // What the program has asked by itself at its start (main.cpp, AskForNewerVersion). The answer goes where that of `check`
  // goes: what the pages hand to `install` has no addresses.
  to.at_start = [updater, start = at.start_check](pmenu::SetupRelease& answer) {
    using Found = pmenu::update::StartCheck::Found;
    const Found found = start.Look();
    if (found == Found::kWaiting) {
      return false;
    }
    updater->release = start.release();
    answer = ReleaseOf(updater->release);
    answer.skipped = found == Found::kSkipped;
    return true;
  };
  to.keeps_previous = at.updater.keep_previous;
  // The only thing here that asks the network, and the pages call it only when the player wants to know.
  to.check = [updater] { updater->asked = pmenu::update::Check(updater->config); };
  to.checked = [updater](pmenu::SetupRelease& answer) {
    if (!Ready(updater->asked)) {
      return false;
    }
    updater->release = updater->asked.get();
    answer = ReleaseOf(updater->release);
    return true;
  };
  to.install = [updater](const pmenu::SetupRelease&) {
    updater->progress = std::make_shared<pmenu::update::Progress>();
    updater->ready.reset();
    updater->installing =
        pmenu::update::DownloadAndInstall(updater->config, updater->release, updater->exe_dir, updater->progress);
  };
  to.step = [updater] { return updater->progress ? StepOf(*updater->progress) : pmenu::SetupUpdateStep{}; };
  to.cancel = [updater] {
    if (updater->progress) {
      updater->progress->cancel.store(true);
    }
  };
  to.installed = [updater](pmenu::SetupUpdateResult& answer) {
    if (!Ready(updater->installing)) {
      return false;
    }
    // DT_UPDATE_LATE=<seconds> (test runs, and only with a stand-in for GitHub): the result is taken that much later, as by a
    // window that stood still meanwhile.
    if (const char* v = std::getenv("DT_UPDATE_LATE"); v != nullptr && pmenu::update::HasStandIn()) {
      const auto now = std::chrono::steady_clock::now();
      if (!updater->ready) {
        updater->ready = now;
      }
      if (now - *updater->ready < std::chrono::seconds(std::atoi(v))) {
        return false;
      }
    }
    const pmenu::update::InstallResult result = updater->installing.get();
    updater->progress.reset();
    answer.ok = result.ok;
    answer.message = result.message;
    return true;
  };
  to.files_changed = [updater] { return pmenu::update::Waiting(updater->exe_dir); };
  to.restart = [updater](std::string* why) {
#ifdef _WIN32
    ForgetTestScripts();
#endif
    return pmenu::update::Relaunch(updater->config, updater->exe_dir, SetupArguments(), why);
  };
  to.open_page = [updater](const std::string& url) { return pmenu::update::OpenInBrowser(updater->config, url); };
  return to;
}

pmenu::SetupResult ResultOf(InstallResult from) {
  using Status = InstallResult::Status;
  using Kind = pmenu::SetupResult::Kind;
  using Remember = pmenu::SetupResult::Remember;
  pmenu::SetupResult to;
  switch (from.status) {
    case Status::kOk:
      to.kind = Kind::Ok;
      break;
    case Status::kNoGame:
      to.kind = Kind::NoGame;
      break;
    case Status::kNothing:
      to.kind = Kind::Nothing;
      break;
    case Status::kRefused:
      to.kind = Kind::Refused;
      break;
    case Status::kFailed:
      to.kind = Kind::Failed;
      break;
    case Status::kCancelled:
      to.kind = Kind::Cancelled;
      break;
  }
  to.headline = std::move(from.headline);
  for (auto& [level, text] : from.lines) {
    to.lines.emplace_back(level == Level::kOk      ? pmenu::Tone::Good
                          : level == Level::kWarn  ? pmenu::Tone::Marker
                          : level == Level::kError ? pmenu::Tone::Bad
                                                   : pmenu::Tone::Normal,
                          std::move(text));
  }
  // Only when it worked. Otherwise play_root is the folder the program was started with, and by then the player may have
  // chosen another one in this window.
  if (from.status == Status::kOk) {
    to.game_root = std::move(from.play_root);
  }
  to.remember = from.remember == InstallResult::Remember::kSet     ? Remember::Set
                : from.remember == InstallResult::Remember::kClear ? Remember::Clear
                                                                   : Remember::Keep;
  return to;
}

// The words that are not the library's own.
void OwnWords(pmenu::SetupWords& words) {
  // (the message box's words for it: dt_game_files.cpp)
  words.damaged_own_change =
      "If you changed a file of it yourself: start the game with DT_ANY_GAME_FILES=1 in the environment, at every start.";
  // What a player does with a newer release where this program does not install it by itself.
#if defined(__APPLE__)
  words.by_hand =
      "This program does not install it by itself on macOS: download the new Daytona.app from the release page. "
      "Your game files are inside this app (Contents/MacOS/assets); move them into the new one.";
#elif !defined(_WIN32)
  words.by_hand =
      "This program does not install it by itself on Steam Deck / Linux: download the new .AppImage file from the "
      "release page and put it where this one is. Your game, settings and saved games are in the folder beside it "
      "and stay as they are.";
#endif
}

}  // namespace

pmenu::SetupHost MakeSetupHost(const SetupPlaces& at) {
  // The executable(s) this program holds the code for.
  const std::vector<KnownImage> images = {{"Daytona USA (Xbox Live Arcade)", dt_game_files::kGameSha1}};

  pmenu::SetupHost host;
  OwnWords(host.words);
  host.title = "Daytona USA (recompiled) v" + at.version;
  host.name = "Daytona USA";
  host.platform = "Xbox 360, Xbox Live Arcade";
  host.version = at.version;
  host.size = "about 230 MB";
  host.program = at.updater.exe_name;
  host.settings = "daytona.ini";
  host.game_root = at.game_root;
  host.install_root = at.install_dir;

  host.drop_folder = at.base_dir / "gamedata";
  if (!at.gamedata.files.empty()) {
    pmenu::SetupSource row;
    row.path = at.gamedata.dir;
    row.automatic = true;
    row.text = "gamedata\\  (" + std::to_string(at.gamedata.files.size()) + " file(s), " + FormatBytes(at.gamedata.bytes) + ")";
    host.sources.push_back(std::move(row));
  }
  host.drop_folder_seen = [base_dir = at.base_dir, gamedata = at.gamedata] {
    if (WriteGamedataStamp(base_dir, gamedata)) {
      REXLOG_WARN("Launcher: gamedata recorded as processed");
    }
  };

  host.opens_archives = kOnWindows;
  if (kOnWindows) {
    const auto picker = std::make_shared<pmenu::files::FilePicker>();
    host.choose = [picker, window = at.native_window](bool folder, const std::string& title) {
      picker->Open(window, folder, title);
    };
    host.chosen = [picker](std::filesystem::path& chosen, std::string& error) {
      using pmenu::files::PickState;
      switch (picker->Poll(chosen, error)) {
        case PickState::kPending:
          return pmenu::SetupChoice::Waiting;
        case PickState::kPicked:
          return pmenu::SetupChoice::Chosen;
        case PickState::kFailed:
          return pmenu::SetupChoice::Failed;
        default:
          return pmenu::SetupChoice::Closed;
      }
    };
  }
  host.play_in_place = [images](const std::vector<std::filesystem::path>& sources) {
    const InPlaceGame game = FindInPlaceGame(sources, images);
    return game.available ? game.path : std::filesystem::path();
  };

  // On the pages' worker thread. It has copies of all it needs, tells the screen through `screen` alone, and must never
  // wait for the UI thread, which waits for it when the window goes.
  host.install = [images, exe_dir = at.exe_dir, install_dir = at.install_dir, game_root = at.game_root](
                     const std::vector<std::filesystem::path>& sources, bool no_copy, pmenu::SetupProgress& screen) {
    InstallOptions options;
    options.sources = sources;
    options.exe_dir = exe_dir;
    options.assets_dir = install_dir;
    options.current_root = game_root;
    options.no_copy = no_copy;
    options.images = images;
    Progress progress(screen);
    return ResultOf(RunInstall(options, progress));
  };
  host.has_game = [](const std::filesystem::path& root) { return GameInPlace(root); };

  host.updates = UpdatesOf(at);

  // The pages log nothing themselves; scripts/update_check.py looks for these lines as they are here.
  host.log = [](const std::string& line) { REXLOG_WARN("Launcher: {}", line); };
  // DT_SETUP_INPUT_LOG=1: what the window saw of the mouse, for "I clicked and nothing happened" reports.
  host.log_input = std::getenv("DT_SETUP_INPUT_LOG") != nullptr;
  host.test_press = [](const char* button) { return TestPresses(button); };
  return host;
}

}  // namespace daytona::launcher
