// A guard, before anything else: the program does not start from a path of 260 bytes or
// more in UTF-8. Windows counts letters, not bytes, and accepts such a folder (90 Japanese
// letters are 270 bytes), but a graphics driver met with one has taken the whole PC down.
// See dt_exe_path.cpp.
#pragma once

#include <cstddef>
#include <string_view>

namespace dt_exe_path {

// The program's exit code then. recomplauncher.json has words for it (exit_codes).
inline constexpr int kTooLong = 21;
// This many bytes and more are too many.
inline constexpr std::size_t kLimit = 260;

// How many bytes a Windows name is in UTF-8.
constexpr std::size_t Utf8Bytes(std::wstring_view text) {
  std::size_t bytes = 0;
  for (std::size_t i = 0; i < text.size(); ++i) {
    const auto unit = static_cast<char32_t>(text[i]);
    if (unit < 0x80) {
      bytes += 1;
    } else if (unit < 0x800) {
      bytes += 2;
    } else if (unit >= 0xD800 && unit < 0xDC00 && i + 1 < text.size() &&
               static_cast<char32_t>(text[i + 1]) >= 0xDC00 && static_cast<char32_t>(text[i + 1]) < 0xE000) {
      bytes += 4;   // two units, one letter
      ++i;
    } else {
      bytes += unit < 0x10000 ? 3 : 4;
    }
  }
  return bytes;
}

constexpr bool TooLong(std::size_t bytes) { return bytes >= kLimit; }

}  // namespace dt_exe_path
