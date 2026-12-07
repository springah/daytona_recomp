/**
 * @file        file_picker_impl.h
 * @brief       FilePicker's private state (see file_picker.cpp). Ported from futari_recomp (BSD 3-Clause).
 */
#pragma once

#include <filesystem>
#include <mutex>
#include <string>
#include <thread>

#include "launcher/file_picker.h"

namespace daytona::launcher {

struct FilePicker::Impl {
  std::mutex mutex;
  PickState state = PickState::kIdle;
  std::filesystem::path picked;
  std::string error;
  std::thread thread;  // the dialog's own thread.
};

}  // namespace daytona::launcher
