// Daytona USA -- the Updates page of the in-game menu (dt_menu_updates.h).

#include "dt_menu_updates.h"

#include <rex/logging.h>

#include <chrono>
#include <future>
#include <string>
#include <utility>
#include <vector>

namespace dt_menu {

namespace {

using pmenu::Row;
using pmenu::Tone;
using Status = recomp::update::Release::Status;

// What a newer release offers here: Windows installs it, the other systems only show its page.
#ifdef _WIN32
constexpr bool kInstallsUpdates = true;
#else
constexpr bool kInstallsUpdates = false;
#endif
#if defined(__APPLE__)
constexpr const char* kUpdateByHand = "Get the new Daytona.app from the release page:";
#else
constexpr const char* kUpdateByHand = "Get the new .AppImage from the release page and put it where this one is:";
#endif

// Lives as long as the page, that is, the menu: closing and opening it neither loses the answer nor asks again.
struct Updates {
    pmenu::Menu& menu;
    recomp::update::Config updater;
    std::function<bool()> quit_and_update;
    std::future<recomp::update::Release> check;   // valid while the request is on its way, on the updater's own thread
    recomp::update::Release answer;
    bool answered = false;

    void Ask() {
        if (check.valid()) return;
        answered = false;
        REXLOG_WARN("menu: Check now pressed -- asking GitHub for the newest release");
        check = recomp::update::Check(updater);
    }

    void Poll() {
        if (!check.valid() || check.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
        answer = check.get();
        answered = true;
        REXLOG_WARN("menu: update check: {}", answer.message);
    }

    std::string ByHand() const { return std::string(kUpdateByHand) + "\n" + answer.page_url; }

    void OpenPage() {
        const bool opened = recomp::update::OpenInBrowser(updater, answer.page_url);
        REXLOG_WARN("menu: the release page {} {}", answer.page_url,
                    opened ? "was handed to the browser" : "could not be opened");
        menu.status(opened ? "Release page opened." : "Could not open a browser.", !opened);
    }
};

// Asks before the game ends. The cursor starts on the way back.
std::unique_ptr<pmenu::Page> ConfirmPage(const std::shared_ptr<Updates>& u) {
    return std::make_unique<pmenu::RowsPage>("Quit and update", [u] {
        const std::string help = "Quit Daytona USA and open the Updates page? It downloads and installs " + u->answer.tag +
                                 " while the game is closed.";
        std::vector<Row> rows;
        rows.push_back(Row::action("Stay in the game", "Back", [u] { u->menu.pop(); }));
        rows.back().help = help;
        rows.push_back(Row::action("Quit and update", "Quit", [u] {
            REXLOG_WARN("menu: Quit and update accepted -- starting the Updates page, then quitting");
            if (!u->quit_and_update || !u->quit_and_update()) {
                u->menu.status("Not started: quit, then start it with --update.", true);
            }
        }));
        rows.back().help = help;
        return rows;
    });
}

std::vector<Row> Rows(const std::shared_ptr<Updates>& u) {
    u->Poll();
    const bool newer = u->answered && u->answer.status == Status::kNewer;
    std::vector<Row> rows;
    rows.push_back(Row::text("This version", [u] { return "v" + u->updater.current_version; }));
    rows.push_back(Row::action("Check for updates", "Check now", [u] { u->Ask(); }));
    const size_t check_row = rows.size() - 1;
    if (u->check.valid()) {
        rows.push_back(Row::text("Newest release", [] { return std::string("Asking GitHub..."); }, Tone::Dim));
        return rows;
    }
    if (!u->answered) {
        rows[check_row].help = "Asks GitHub for the newest release. Nothing is asked until you press it.";
        return rows;
    }
    // The answer's whole sentence is the help of the row the cursor is on; the row below has the short of it.
    std::string help = u->answer.message + ".";
    switch (u->answer.status) {
        case Status::kUpToDate:
            rows.push_back(Row::text("Newest release", [u] { return u->answer.tag + ": you are up to date"; }, Tone::Good));
            break;
        case Status::kNewer:
            rows.push_back(Row::text("Newest release", [u] { return u->answer.tag + ": newer than yours"; }, Tone::Good));
            break;
        case Status::kError:
            rows.push_back(Row::text("Newest release", [] { return std::string("Could not check"); }, Tone::Bad));
            if (u->answer.message.rfind("Could not check", 0) == 0) {
                help += " Check the internet connection and try again.";
            }
            break;
    }
    if (newer && kInstallsUpdates) {
        rows.push_back(Row::open_page("Quit and update", [u] { return ConfirmPage(u); }));
        rows.back().help = "Asks first. The game ends, and its Updates page downloads and installs " + u->answer.tag + ".";
    } else if (newer) {
        help = u->ByHand();   // with the address; the row above already says which release it is
        rows.push_back(Row::action("Release page", "Open release page", [u] { u->OpenPage(); }));
        rows.back().help = help;
    }
    rows[check_row].help = std::move(help);
    return rows;
}

}  // namespace

std::unique_ptr<pmenu::Page> MakeUpdatesPage(pmenu::Menu& menu, recomp::update::Config updater,
                                             std::function<bool()> quit_and_update) {
    const auto u = std::make_shared<Updates>(menu, std::move(updater), std::move(quit_and_update));
    return std::make_unique<pmenu::RowsPage>("Updates", [u] { return Rows(u); });
}

}  // namespace dt_menu
