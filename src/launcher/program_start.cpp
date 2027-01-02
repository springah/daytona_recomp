/**
 * @file        program_start.cpp
 * @brief       How this program was started and how it starts itself again (see the header).
 */
#include "launcher/program_start.h"

#include <rex/filesystem.h>
#include <rex/logging.h>
#include <rex/platform/env.h>

#include <cstdio>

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

#ifdef _WIN32
void ForgetTestScripts() {
  for (const wchar_t* name : {L"REX_PAD_SCRIPT", L"DT_OVERLAY_OPEN", L"DT_MENU_SCRIPT", L"DT_UPDATE_AUTO",
                              L"DT_UPDATE_AT_START"}) {
    SetEnvironmentVariableW(name, nullptr);
  }
}
#endif

bool UpdatesByLauncher() {
  static const bool by = rex::platform::env::get("RECOMPLAUNCHER").value_or("") == "1";
  return by;
}

bool RestartOnUpdatePage(const pmenu::update::Config& updater) {
#ifdef _WIN32
  ForgetTestScripts();
  SetEnvironmentVariableW(L"DT_QUIT_AFTER", nullptr);
  // --data_root and the like stay as they were; what was said about the set-up window was for this run.
  const bool started = pmenu::update::Relaunch(updater, rex::filesystem::GetExecutableFolder(), SetupArguments(), nullptr,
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
  if (pmenu::update::BoxesOff()) {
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

}  // namespace daytona::launcher
