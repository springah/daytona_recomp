// Daytona USA -- the pages of the new in-game settings menu (dt_menu.h).

#include "dt_menu.h"

#include "dt_data_folder.h"
#include "dt_menu_keys.h"
#include "dt_menu_lan.h"
#include "dt_menu_music.h"
#include "dt_menu_wheel.h"
#include "dt_plume.h"
#include "launcher/program_start.h"   // UpdatesByLauncher

#include <ports_menu_rexglue/achievements_page.h>
#include <ports_menu_rexglue/common_settings.h>
#include <ports_menu_rexglue/input_reader.h>
#include <ports_menu_rexglue/keys_page.h>
#include <ports_menu_rexglue/updates_page.h>
#include <ports_menu_rexglue/wheel_pages.h>

#include <rex/filesystem.h>
#include <rex/logging.h>

#include <chrono>
#include <future>
#include <initializer_list>
#include <memory>
#include <utility>
#include <vector>

namespace dt_menu {

namespace {

namespace shared = pmenu::rexglue;
using pmenu::Row;

// What a newer release offers here: Windows installs it, the other systems only show its page.
#ifdef _WIN32
constexpr bool kInstallsUpdates = true;
constexpr const char* kUpdateByHand = "Its files are not up yet. Check again later, or see its page:";
#elif defined(__APPLE__)
constexpr bool kInstallsUpdates = false;
constexpr const char* kUpdateByHand = "Get the new Daytona.app from the release page:";
#else
constexpr bool kInstallsUpdates = false;
constexpr const char* kUpdateByHand = "Get the new .AppImage from the release page and put it where this one is:";
#endif

shared::UpdateAnswer AnswerOf(const pmenu::update::Release& release) {
    using From = pmenu::update::Release::Status;
    using To = shared::UpdateAnswer::Status;
    shared::UpdateAnswer answer;
    answer.status = release.status == From::kNewer      ? To::Newer
                    : release.status == From::kUpToDate ? To::UpToDate
                                                        : To::Error;
    answer.tag = release.tag;
    answer.page_url = release.page_url;
    answer.message = release.message;
    // A release is up a little before its files are.
    answer.can_install = kInstallsUpdates && !release.zip_url.empty() && !release.sha_url.empty();
    return answer;
}

// The Updates page, on the updater the set-up window has too (ports_menu_files/self_update.h). It asks the
// network only when "Check now" is pressed. (What the game asks by itself at its start: main.cpp, AskForNewerVersion.)
shared::UpdatesHost UpdatesOf(const Host& host, GameMenu* menu) {
    shared::UpdatesHost page;
    page.version = host.overlay.version;
    page.service = "GitHub";
    page.check = [updater = host.updater] {
        const auto on_its_way =
            std::make_shared<std::future<pmenu::update::Release>>(pmenu::update::Check(updater));
        return [on_its_way](shared::UpdateAnswer& answer) {
            if (on_its_way->wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
            answer = AnswerOf(on_its_way->get());
            return true;
        };
    };
    page.quit_and_update = [menu, start = host.quit_and_update](std::string* why) {
        if (!menu->SaveNow(why)) return false;   // before the new program reads the file
        if (shared::ScriptedRun()) {
            REXLOG_WARN("menu: a scripted run: the Updates page is NOT started, and the game goes on");
            return true;
        }
        if (start && start()) return true;
        *why = "Not started: quit, then start it with --update.";
        return false;
    };
    page.quit_question = "Quit Daytona USA and open the Updates page? It downloads and installs {tag} while the game is "
                         "closed.";
    page.quit_help = "Asks first. The game ends, and its Updates page downloads and installs {tag}.";
    page.by_hand = kUpdateByHand;
    if (!shared::SteamGamingMode()) {   // a browser would open behind the game there
        page.open_page = [updater = host.updater](const std::string& url) {
            return pmenu::update::OpenInBrowser(updater, url);
        };
    }
    // The page's own switch for [Updates] check_at_start, asked for every frame: the value is kept here in memory, and each
    // change goes into daytona.ini at once. "Undo changes" and "Reset all settings" come by here too.
    page.check_at_start = [picked = host.settings.picked] { return picked->check_at_start; };
    page.set_check_at_start = [picked = host.settings.picked, save = host.save_check_at_start](bool on) {
        if (picked->check_at_start == on) return;
        picked->check_at_start = on;
        save(on);
    };
    page.pretend = shared::ScriptedRun();
    return page;
}

std::vector<Row> SettingRows(std::initializer_list<const char*> ids) {
    std::vector<Row> rows;
    for (const char* id : ids) rows.push_back(Row::setting(id));
    return rows;
}

void AddPages(pmenu::Menu& menu, GameMenu* owner, const Host& host) {
    menu.add_category("Display", [] {
        std::vector<Row> rows = SettingRows({"fullscreen", "window_size", "monitor", "vsync", "frame_rate",
                                             "internal_resolution", "antialiasing", "aspect_ratio",
                                             "hud_position"});
        if (!dt_plume::Enabled()) {   // without the native renderer the game gets what it asks for, whatever the setting
            std::erase_if(rows, [](const Row& row) { return row.setting_id == "antialiasing"; });
        }
        // Where the graphics card or the screen cannot do what the row says, one under it says what it is now.
        shared::AddAntialiasingNow(rows, dt_plume::AntialiasingSteppedDownTo());
        using Mine = dt_plume::VsyncGives;
        using Theirs = shared::VsyncGives;
        static_assert(int(Mine::kWhatItSays) == int(Theirs::WhatItSays));
        static_assert(int(Mine::kOffNoTearing) == int(Theirs::OffNoTearing));
        static_assert(int(Mine::kOffWaiting) == int(Theirs::OffWaiting));
        static_assert(int(Mine::kOnMayTear) == int(Theirs::OnMayTear));
        static_assert(int(Mine::kOnWaiting) == int(Theirs::OnWaiting));
        shared::AddVsyncNow(rows, static_cast<Theirs>(dt_plume::WhatVsyncGives()));
        return rows;
    });
    menu.add_category("Sound", [&menu] {
        std::vector<Row> rows = SettingRows({"mute", "custom_music"});
        rows.push_back(MusicRow(menu));
        return rows;
    });
    menu.add_category("Controls", [&menu, input = host.overlay.input] {
        std::vector<Row> rows = SettingRows({"stick_dead_zone", "stick_response", "stick_speed", "key_ramp"});
        rows.push_back(Row::open_page("Keyboard keys",
                                      [&menu] { return shared::MakeKeysPage(menu, "Keyboard keys", KeyRows()); }));
        rows.push_back(Row::open_page("Steering wheel", [&menu, input] {
            return shared::MakeWheelPage(menu, "Steering wheel", WheelPages(input));
        }));
        return rows;
    });
    menu.add_category("Network play", [&menu, version = host.overlay.version] { return LanRows(menu, version); });
    const std::string& achievements = host.overlay.achievements_entry;
    menu.add_page(achievements, shared::MakeAchievementsPage(achievements, host.achievements));
    if (daytona::launcher::UpdatesByLauncher()) {
        menu.add_category("Updates", [version = host.overlay.version] {
            std::vector<Row> rows;
            rows.push_back(Row::text("This version", [version] { return "v" + version; }));
            rows.push_back(Row::text("Updates", [] { return std::string("Off: RecompLauncher does them"); }));
            rows.push_back(Row::text("Seen by", [] { return std::string("the variable RECOMPLAUNCHER=1"); }));
            rows.push_back(Row::text("Is that wrong?", [] { return std::string("Remove that variable, start again"); }));
            rows.push_back(Row::text("All versions", [] { return std::string("github.com/springah/daytona_recomp"); }));
            for (Row& row : rows) {
                row.takes_cursor = true;
                row.help = "Not started by RecompLauncher? Then the variable RECOMPLAUNCHER was left set on this PC. "
                           "Remove it and start the game again: this page then checks for updates itself.";
            }
            return rows;
        });
    } else {
        menu.add_page("Updates", shared::MakeUpdatesPage(menu, "Updates", UpdatesOf(host, owner)));
    }
    menu.add_category("Debug", [owner, logs_dir = host.logs_dir, log_name = host.log_name] {
        std::vector<Row> rows = SettingRows({"texture_filtering", "console_colours", "menu_text_size", "key_hints",
                                             "log_level", "wheel_log", "stick_log"});
        rows.push_back(owner->MarkLogRow());
        if (!shared::SteamGamingMode() && !logs_dir.empty()) {   // no file manager behind the game either
            rows.push_back(owner->LogFolderRow(log_name, [logs_dir] { return pmenu::update::OpenFolder(logs_dir); }));
        }
        rows.push_back(owner->ResetAllRow());
        // Only for who may wonder where his settings and saves are.
        const auto say = [&rows](const char* label, std::string text, std::string help, pmenu::Tone tone) {
            Row row = Row::text(label, [text = std::move(text)] { return text; }, tone);
            row.takes_cursor = true;
            row.help = std::move(help);
            rows.push_back(std::move(row));
        };
        const auto& folder = dt_data_folder::InUse();
        if (folder.from == dt_data_folder::From::kVariable) {
            const std::string where = rex::path_to_utf8(folder.root);
            say("Data folder", where,
                where + ": settings, saves, logs. Named by the variable RECOMPLAUNCHER_DATA, which RecompLauncher sets. "
                        "If you do not use the launcher, remove that variable; the game then uses its own folder" +
#ifdef _WIN32
                        " and Documents"
#endif
                        " again.",
                pmenu::Tone::Normal);
        }
        if (std::string kept = dt_data_folder::KeptInWords(); !kept.empty()) {
            say("Data folder", "Where it was before", std::move(kept), pmenu::Tone::Normal);
        }
        if (std::string unread = dt_data_folder::UnreadInWords(); !unread.empty()) {
            say("Saves", "Not all can be read right now", std::move(unread), pmenu::Tone::Marker);
        }
        if (const std::string& old = dt_data_folder::OldSaves(); !old.empty()) {
            say("Old saves", dt_data_folder::OldSavesPlace(), old, pmenu::Tone::Marker);
        }
        return rows;
    });
    menu.add_action("Quit", [quit = host.overlay.quit] { quit("the menu"); }, "Quit Daytona USA?");
}

}  // namespace

std::unique_ptr<GameMenu> MakeGameMenu(Host host) {
    shared::SetScriptVariable("DT_MENU_SCRIPT");
    host.overlay.text_size = [picked = host.settings.picked] { return picked->text_size; };
    // The menu asks for the input in every Frame, under its lock: the end of an import or a copy is looked for there.
    shared::OverlayHost overlay = host.overlay;
    const auto self = std::make_shared<GameMenu*>(nullptr);
    overlay.input = [input = host.overlay.input, self] {
        if (*self != nullptr) {
            FollowMusic(**self);
            FollowLan((*self)->menu());
        }
        return input();
    };
    auto menu = std::make_unique<GameMenu>(std::move(overlay));
    *self = menu.get();
    host.settings.set_fullscreen = menu->FullscreenApply();
    host.settings.set_window_size = menu->WindowSizeApply();
    host.settings.wheel = WheelPages(host.overlay.input);
    menu->SetUp(Settings(host.settings), host.settings.file,
                [&host, owner = menu.get()](pmenu::Menu& m) { AddPages(m, owner, host); });
    return menu;
}

}  // namespace dt_menu
