/**
 * @file        setup_host.h
 * @brief       What the set-up window is told of this game.
 *
 * The window's pages are the ports' shared ones (ports_menu/setup_pages.h) and know no game: a pmenu::SetupHost tells
 * them the words that are this port's own, how its game files are read (game_source.h), how the system's file dialog is
 * opened and how the updater is asked (both the library's, ports_menu_files/). MakeSetupHost fills in all that needs
 * nothing of the app; why the window is up, and what "Play", "Quit" and the rest do, main.cpp adds.
 */
#pragma once

#include <ports_menu/setup_pages.h>
#include <ports_menu_files/self_update.h>

#include <filesystem>
#include <string>

#include "launcher/game_source.h"

namespace daytona::launcher {

struct SetupPlaces {
  std::filesystem::path exe_dir;
  std::filesystem::path base_dir;     // where gamedata\ and its stamp live: beside the exe, or --data_root
  std::filesystem::path install_dir;  // where "Install" puts the game
  std::filesystem::path game_root;    // the game data root the program would start with
  void* native_window = nullptr;      // for the file dialogs' parent
  std::string version;
  pmenu::update::Config updater;      // which repository and bundle the Updates page asks about
  pmenu::update::StartCheck start_check;   // what the program has asked by itself at its start
  GamedataScan gamedata;              // gamedata\ as it is when the window opens
};

// Nothing in it points back to `at`.
pmenu::SetupHost MakeSetupHost(const SetupPlaces& at);

}  // namespace daytona::launcher
