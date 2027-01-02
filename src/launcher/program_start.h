/**
 * @file        program_start.h
 * @brief       How this program was started and how it starts itself again: what the set-up window, the settings menu
 *              and main.cpp share. None of it needs the set-up window.
 */
#pragma once

#include <ports_menu_files/self_update.h>

#include <string>
#include <vector>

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
bool RestartOnUpdatePage(const pmenu::update::Config& updater);

// The arguments that opened the set-up window (update::Relaunch, `without`): the updated program goes on without them.
const std::vector<std::string>& SetupArguments();

#ifdef _WIN32
// Test switches belong to the run they were set for: a scripted pad must not drive the program that is started next.
void ForgetTestScripts();
#endif

// A plain message box, before there is a window of our own. Windows only; nothing elsewhere.
void ShowMessage(const std::string& title, const std::string& text);

}  // namespace daytona::launcher
