/**
 * @file        file_picker.h
 * @brief       The OS's own open-file / open-folder dialog for the set-up wizard.
 *
 * Ported from futari_recomp (BSD 3-Clause), Windows part only. IFileOpenDialog on a thread of its own
 * (file_picker.cpp). The SDK's SDL3 is built without its dialog subsystem, so the wizard goes to the OS directly.
 * Poll() answers on the UI thread; a picker that is still open answers kPending.
 */
#pragma once

#include <filesystem>
#include <string>

namespace daytona::launcher {

enum class PickState { kIdle, kPending, kPicked, kCancelled, kFailed };

class FilePicker {
 public:
  // `parent` is the game window's native handle (HWND on Windows), or nullptr. `folder` asks for a folder instead
  // of a file. Any file can be picked: the wizard recognises files by their content.
  void Open(void* parent, bool folder, const std::string& title);
  PickState Poll(std::filesystem::path& picked, std::string& error);
  bool pending() const;

  ~FilePicker();

 private:
  struct Impl;
  Impl* impl_ = nullptr;
};

}  // namespace daytona::launcher
