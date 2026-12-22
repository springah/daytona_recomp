// Daytona USA -- the new in-game settings menu: the shared menu library (ports_menu) hosted on this port's overlay.
//
// In use when daytona.ini's [Display] settings_menu is `new` (the default) and the native renderer draws the overlay;
// `old` keeps the SDK's settings dialog of the releases before it. Only one of the two exists in a run.
//
// The game runs on behind the menu and gets no input from pads, keyboard, mouse or wheel while it is open, nor after it
// closed until what was held then has been let go (InputClaimed). In a race the game is told a system screen is up and
// goes to its own pause screen, as with the old settings (Host::screen_up).
//
//   dt_menu_settings.*       every setting: label, values, ini key, how it applies
//   dt_menu_keys.*           the rows of the Keyboard keys page, and the keys' names
//   dt_menu_wheel.*          the Steering wheel pages
//   dt_menu_achievements.*   the Achievements page
//   dt_menu_updates.*        the Updates page
//   dt_menu_input.*          what is held on the keyboard, the mouse and the pads
//   dt_menu.cpp              the other pages, and the menu's life on the overlay

#pragma once

#include "dt_menu_settings.h"
#include "update/self_update.h"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

struct ImFont;

namespace rex::ui {
class ImGuiDrawer;
class KeyEvent;
class Window;
}
namespace rex::input {
class InputSystem;
}
namespace rex::system {
class AchievementManager;
}

namespace dt_menu {

class InputReader;
class MenuDialog;

struct Host {
    SettingsHost settings;
    rex::ui::Window* window = nullptr;
    rex::ui::ImGuiDrawer* drawer = nullptr;
    std::function<rex::input::InputSystem*()> input;     // null once the game shuts down
    std::vector<ImFont*> fonts;                          // baked in the drawer's atlas, smallest first
    std::function<void(const char* source)> quit;
    std::function<void(bool up)> screen_up;              // the menu opened / closed (on the thread that presents)
    std::function<rex::system::AchievementManager*()> achievements;   // null while no game runs
    std::function<void(std::function<void()>)> later;    // runs it on the UI thread, not from inside this call
    recomp::update::Config updater;
    std::function<bool()> quit_and_update;               // see MakeUpdatesPage (dt_menu_updates.h)
    std::string version;
    std::filesystem::path logs_dir;                      // empty: not known
    std::string log_name;                                // this run's log
};

// True while the game must not see any input because of the menu. Any thread.
bool InputClaimed();

class GameMenu {
public:
    // On the UI thread, once the overlay's drawer and the window exist and every setting has its value.
    explicit GameMenu(Host host);
    ~GameMenu();
    GameMenu(const GameMenu&) = delete;
    GameMenu& operator=(const GameMenu&) = delete;

    // From the overlay's pre-draw hook, at every present: reads the input, opens and closes, and puts the menu's dialog
    // on the overlay while there is something to draw. Makes no ImGui call of its own.
    void Frame();

    // Opens it at the next Frame, as its key would (DT_OVERLAY_OPEN).
    void RequestOpen() { open_requested_ = true; }

    // The achievements key: opens the menu on the Achievements page, or closes it there. Before Frame, on its thread.
    void ToggleAchievements();
    // The game's own Achievements entry: opens that page at the next Frame; the game gets no input from this moment.
    // `on_closed` runs on the UI thread once the menu has closed, whichever page it was on by then: the game waits for
    // it. False when a request is still open (it is not kept then). Any thread.
    bool ShowAchievementsForGame(std::function<void()> on_closed);

    // The game is about to end with the menu open: what was changed is written now. UI thread.
    void SaveNow();

    // The `fullscreen` setting has this value because of the menu, which saves it itself when it closes (F11's change
    // is saved at once by main.cpp).
    bool ChangedFullscreen(const std::string& now) const;

    // DT_KEY_TEST: a key tapped, as the window would deliver it to the menu. UI thread.
    void TapKey(rex::ui::KeyEvent& e);

private:
    friend class MenuDialog;
    void Draw(float width, float height, double time);   // inside the drawer's ImGui frame
    void BuildPages();
    std::unique_ptr<pmenu::Page> KeysPage();
    std::vector<pmenu::Row> DebugRows();
    std::unique_ptr<pmenu::Page> ResetPage();
    void OnClosed();
    ImFont* PickFont(float display_height);

    Host host_;
    std::recursive_mutex mutex_;   // Frame and Draw on the presenting thread; SaveNow on the UI thread
    pmenu::Model model_;
    std::unique_ptr<pmenu::Store> store_;
    std::unique_ptr<InputReader> input_;
    std::unique_ptr<pmenu::Menu> menu_;
    std::unique_ptr<MenuDialog> dialog_;   // on the overlay only while there is something to draw
    std::chrono::steady_clock::time_point last_read_{};
    bool was_open_ = false;
    std::atomic<bool> open_requested_{false};
    bool told_screen_up_ = false;          // Host::screen_up(true) was called for this visit
    bool for_game_ = false;                // this visit answers the game's request
    std::mutex game_request_mutex_;
    bool game_waits_ = false;              // under game_request_mutex_, both
    std::function<void()> tell_game_;
    std::string fullscreen_from_menu_;
    std::string focus_logged_;
    int font_logged_ = 0;
    int marks_ = 0;
};

}  // namespace dt_menu
