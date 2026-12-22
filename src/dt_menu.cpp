// Daytona USA -- the new in-game settings menu on this port's overlay (dt_menu.h).

#include "dt_menu.h"

#include "dt_menu_achievements.h"
#include "dt_menu_input.h"
#include "dt_menu_keys.h"
#include "dt_menu_updates.h"
#include "dt_menu_wheel.h"

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/logging.h>
#include <rex/ui/imgui_dialog.h>
#include <rex/ui/imgui_drawer.h>
#include <rex/ui/window.h>

#include <imgui.h>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <utility>

namespace dt_menu {

namespace {

std::atomic<bool> g_input_claimed{false};
// The game asked for its achievements and the menu has not opened yet: the press that chose the entry is still held.
std::atomic<bool> g_game_asked{false};

}  // namespace

bool InputClaimed() {
    return g_game_asked.load(std::memory_order_acquire) || g_input_claimed.load(std::memory_order_acquire);
}

// The menu as a dialog of the overlay's drawer. It asks for no ImGui navigation: the menu has its own.
class MenuDialog final : public rex::ui::ImGuiDialog {
public:
    MenuDialog(rex::ui::ImGuiDrawer* drawer, GameMenu* owner) : ImGuiDialog(drawer), owner_(owner) {}

protected:
    void OnDraw(ImGuiIO& io) override { owner_->Draw(io.DisplaySize.x, io.DisplaySize.y, ImGui::GetTime()); }

private:
    GameMenu* owner_;
};

GameMenu::GameMenu(Host host) : host_(std::move(host)) {
    // Fullscreen: remembered as the menu's own change, so that main.cpp's "F11 is saved at once" leaves it alone.
    host_.settings.set_fullscreen = [this, set = host_.settings.set_fullscreen](bool on) {
        fullscreen_from_menu_ = on ? "true" : "false";
        if (set) set(on);
    };
    AddSettings(model_, host_.settings);
    store_ = MakeStore(host_.settings);
    model_.load(*store_);

    pmenu::Hooks hooks;   // no set_paused: the game runs on behind the menu
    hooks.quit = [this] { host_.quit("Start+Back held"); };
    hooks.log = [](const std::string& line) { REXLOG_WARN("menu: {}", line); };
    hooks.closed = [this] { OnClosed(); };
    hooks.key_name = KeyName;
    menu_ = std::make_unique<pmenu::Menu>(model_, store_.get(), std::move(hooks));
    menu_->footer_text = "v" + host_.version;
    BuildPages();

    input_ = std::make_unique<InputReader>(host_.window);
    input_->SetScriptMouseTarget(host_.drawer);
    REXLOG_WARN("menu: the new settings menu is in use ({}); [Display] settings_menu = old brings the old one back",
                pmenu::shortcut_words());
}

GameMenu::~GameMenu() {
    g_input_claimed.store(false, std::memory_order_release);
    g_game_asked.store(false, std::memory_order_release);
}

// ── The pages ────────────────────────────────────────────────────────────────

void GameMenu::BuildPages() {
    using pmenu::Row;
    const auto settings_page = [this](const char* label, std::vector<const char*> ids) {
        menu_->add_category(label, [ids] {
            std::vector<Row> rows;
            for (const char* id : ids) rows.push_back(Row::setting(id));
            return rows;
        });
    };
    settings_page("Display", {"fullscreen", "window_size", "monitor", "vsync", "frame_rate", "internal_resolution",
                              "aspect_ratio", "hud_position"});
    settings_page("Sound", {"mute", "custom_music"});
    menu_->add_category("Controls", [this] {
        std::vector<Row> rows;
        for (const char* id : {"stick_dead_zone", "stick_response", "stick_speed", "key_ramp"}) {
            rows.push_back(Row::setting(id));
        }
        rows.push_back(Row::open_page("Keyboard keys", [this] { return KeysPage(); }));
        rows.push_back(Row::open_page("Steering wheel", [this] {
            return MakeWheelPage(*menu_, {host_.input, [this](bool on) { input_->SetWheelAnswers(on); }});
        }));
        return rows;
    });
    menu_->add_page(kAchievementsEntry, MakeAchievementsPage(host_.achievements));
    menu_->add_page("Updates", MakeUpdatesPage(*menu_, host_.updater, [this] {
        SaveNow();   // before the new program reads the file
        return host_.quit_and_update && host_.quit_and_update();
    }));
    menu_->add_category("Debug", [this] { return DebugRows(); });
    menu_->add_action("Quit", [this] { host_.quit("the menu"); }, "Quit Daytona USA?");
}

std::unique_ptr<pmenu::Page> GameMenu::KeysPage() {
    using pmenu::Row;
    return std::make_unique<pmenu::RowsPage>("Keyboard keys", [this] {
        std::vector<Row> rows;
        for (const KeyRow& key : KeyRows()) {
            if (model_.find(key.setting) != nullptr) rows.push_back(Row::setting(key.setting));
        }
        rows.push_back(Row::action("All keys", "Default keys", [this] {
            std::vector<std::string> ids;
            for (const KeyRow& key : KeyRows()) ids.push_back(key.setting);
            menu_->status(model_.reset_some(ids) != 0 ? "The keys are back to their defaults."
                                                      : "The keys are at their defaults already.",
                          false);
        }));
        rows.back().help = "\"Undo changes\" puts them back until the menu is closed.";
        return rows;
    });
}

std::vector<pmenu::Row> GameMenu::DebugRows() {
    using pmenu::Row;
    std::vector<Row> rows;
    for (const char* id : {"texture_filtering", "console_colours", "menu_text_size", "key_hints", "log_level",
                           "wheel_log", "stick_log"}) {
        rows.push_back(Row::setting(id));
    }
    rows.push_back(Row::action("Mark the log", "Write a mark", [this] {
        ++marks_;
        REXLOG_WARN("===== mark {} (pressed on the Debug page of the settings) =====", marks_);
        menu_->status("Mark " + std::to_string(marks_) + " written to the log.", false);
    }));
    rows.back().help = "Writes a numbered line into the log, to find this moment by.";
    // No file manager from the Deck's Gaming Mode: it would open behind the game.
    static const bool gaming_mode = std::getenv("SteamGamepadUI") != nullptr;
    if (!gaming_mode && !host_.logs_dir.empty()) {
        rows.push_back(Row::action("Log folder", host_.log_name.empty() ? std::string("Open") : host_.log_name, [this] {
            const bool opened = recomp::update::OpenFolder(host_.logs_dir);
            menu_->status(opened ? "Logs folder opened." : "The logs folder could not be opened.", !opened);
        }));
        rows.back().help = "Opens the folder. The button shows the name of this run's log.";
    }
    rows.push_back(Row::open_page("Reset all settings", [this] { return ResetPage(); }));
    rows.back().help = "Asks first.";
    return rows;
}

// The cursor starts on the way back.
std::unique_ptr<pmenu::Page> GameMenu::ResetPage() {
    using pmenu::Row;
    return std::make_unique<pmenu::RowsPage>("Reset all settings", [this] {
        std::vector<Row> rows;
        rows.push_back(Row::action("Keep my settings", "Back", [this] { menu_->pop(); }));
        rows.push_back(Row::action("Every setting in this menu", "Reset", [this] {
            const int n = model_.reset_all();
            menu_->pop();
            menu_->status(n != 0 ? "All settings are back to their defaults."
                                 : "All settings are at their defaults already.",
                          false);
        }));
        rows.back().help = "\"Undo changes\" puts them back until the menu is closed.";
        return rows;
    });
}

// ── Its life on the overlay ──────────────────────────────────────────────────

void GameMenu::Frame() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);

    // F11, or anything else outside the menu, changed the window: the row follows.
    if (const std::string now = rex::cvar::GetFlagByName("fullscreen"); now != model_.get("fullscreen")) {
        fullscreen_from_menu_.clear();
        model_.adopt("fullscreen", now);
    }

    if (open_requested_.exchange(false)) menu_->open();
    const bool game_asked = g_game_asked.load(std::memory_order_acquire);
    if (game_asked) {
        for_game_ = true;
        menu_->open_at(kAchievementsEntry);
        REXLOG_WARN("menu: opened on the achievements for the game");
    }

    // While it is closed the pads are only read for the shortcut, twenty times a second: far below a deliberate press
    // of two buttons, and it keeps the reads (each takes the input drivers' locks) few. A key wakes it at once.
    const auto now = std::chrono::steady_clock::now();
    const bool busy = menu_->owns_input() || input_->HasNews();
    if (busy || now - last_read_ >= std::chrono::milliseconds(50)) {
        const float dt = last_read_ == std::chrono::steady_clock::time_point{}
                             ? 0.0f
                             : std::min(std::chrono::duration<float>(now - last_read_).count(), 0.5f);
        last_read_ = now;
        const bool owns = menu_->update_input(input_->Read(host_.input ? host_.input() : nullptr), dt);
        g_input_claimed.store(owns, std::memory_order_release);
        input_->SetWaitingForKey(menu_->capturing());
    }
    if (game_asked) g_game_asked.store(false, std::memory_order_release);   // the claim above has taken over

    if (menu_->is_open() || was_open_) FollowWheelSwitches(model_);
    if (menu_->is_open() != was_open_) {
        was_open_ = menu_->is_open();
        // The game's own request has told the game already that a system screen is up; the SDK does that.
        if (was_open_ ? !for_game_ : told_screen_up_) host_.screen_up(was_open_);
        told_screen_up_ = was_open_ && !for_game_;
    }
    if (input_->Scripted()) {   // where the cursor is, for a run nobody watches
        const std::string focus = menu_->is_open() ? menu_->focus_description() : std::string("(closed)");
        if (focus != focus_logged_) {
            focus_logged_ = focus;
            REXLOG_WARN("menu script: cursor at {}", focus);
        }
    }

    // A dialog that stayed on the overlay would cost an ImGui frame at every picture.
    const bool wanted = menu_->wants_draw();
    if (wanted && dialog_ == nullptr) dialog_ = std::make_unique<MenuDialog>(host_.drawer, this);
    if (!wanted && dialog_ != nullptr) dialog_.reset();
}

void GameMenu::ToggleAchievements() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!menu_->capturing()) menu_->toggle_at(kAchievementsEntry);
}

bool GameMenu::ShowAchievementsForGame(std::function<void()> on_closed) {
    std::lock_guard<std::mutex> lock(game_request_mutex_);
    if (game_waits_) return false;
    game_waits_ = true;
    tell_game_ = std::move(on_closed);
    g_game_asked.store(true, std::memory_order_release);
    REXLOG_WARN("menu: the game asked for the achievements");
    return true;
}

// From inside Menu::close. (A request that came after this visit's last look at it opens the menu again.)
void GameMenu::OnClosed() {
    if (!for_game_) return;
    for_game_ = false;
    std::function<void()> tell;
    {
        std::lock_guard<std::mutex> lock(game_request_mutex_);
        tell = std::move(tell_game_);
        tell_game_ = nullptr;
        game_waits_ = false;
    }
    REXLOG_WARN("menu: closed; the game is told");
    // It broadcasts to the game, which takes the kernel's global lock: not from here, under the renderer's mutex.
    if (tell) host_.later(std::move(tell));
}

void GameMenu::SaveNow() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!model_.unsaved()) return;
    int written = 0;
    std::string why;
    if (model_.save(*store_, &written, &why)) REXLOG_WARN("menu: saved {} setting(s) as the game ends", written);
}

void GameMenu::TapKey(rex::ui::KeyEvent& e) {
    auto* const listener = static_cast<rex::ui::WindowInputListener*>(input_.get());
    listener->OnKeyDown(e);
    listener->OnKeyUp(e);
}

bool GameMenu::ChangedFullscreen(const std::string& now) const { return fullscreen_from_menu_ == now; }

void GameMenu::Draw(float width, float height, double time) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    pmenu::Frame frame;
    frame.display = ImVec2(width, height);
    frame.font = PickFont(height);
    frame.time = time;
    menu_->draw(frame);
}

// The library's rule for the window's height, then one or two sizes up for "Menu text size", as long as a line of text
// still fits in a row. The menu grows with the window, so this is the same picture at every size of it, and a window
// that is shown shrunk (a Steam Deck's screen) needs nothing extra.
ImFont* GameMenu::PickFont(float display_height) {
    const std::vector<ImFont*>& fonts = host_.fonts;
    ImFont* font = pmenu::pick_font(fonts.data(), int(fonts.size()), display_height, menu_->theme());
    auto at = std::find(fonts.begin(), fonts.end(), font);
    if (font == nullptr || at == fonts.end()) return font;
    const std::string& size = model_.get("menu_text_size");
    const float limit = menu_->theme().row_height * pmenu::layout_scale(display_height) * 0.92f;
    for (int steps = size == "larger" ? 2 : size == "large" ? 1 : 0; steps > 0; --steps) {
        if (at + 1 == fonts.end() || (*(at + 1))->LegacySize > limit) break;
        ++at;
    }
    if (const int key = int((*at)->LegacySize) * 100000 + int(display_height); key != font_logged_) {
        font_logged_ = key;
        REXLOG_WARN("menu: text is {:.0f} px in a window {:.0f} lines high (menu text size {})", (*at)->LegacySize,
                    display_height, size);
    }
    return *at;
}

}  // namespace dt_menu
