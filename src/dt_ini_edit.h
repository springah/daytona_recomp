// Daytona USA -- one key of daytona.ini read or changed in the file's text, every other byte left as it is.
//
// The line rules are the ones the port reads the file with (ReadIni in main.cpp): section and key names compare
// without case, a comment starts at the first # or ;, and the last line that sets a key is the one that counts.
// An empty section name means the lines above the first [Section], which the SDK reads as settings by name.

#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace dt_ini {

// The line the port puts above the settings it keeps at the top of the file.
inline constexpr const char* kFlatMarker = "# Changed in the in-game settings overlay (read at startup)";

// The value the file has for this key; nothing when no line sets it.
std::optional<std::string> Get(std::string_view text, std::string_view section, std::string_view key);

// Puts `value` in the key's line: only the value's own characters change, so the spacing, a comment after it and the
// line's end stay. A key the file does not have gets a line after the last setting of its section, in a new section
// at the end when there is none, or (empty section) above the first section. `section` and `key` are written as given.
void Set(std::string& text, std::string_view section, std::string_view key, std::string_view value);

}  // namespace dt_ini
