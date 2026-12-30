// Daytona USA (XBLA) - ReXGlue Static Recompilation
// Title ID: 58410B1D

#include "daytona_init.h"
#include "daytona_debug.h"
#include "dt_aspect.h"
#include "dt_commit.h"
#include "dt_fps_blend.h"
#include "dt_freeze.h"
#include "dt_game_files.h"
#include "dt_lan.h"
#include "dt_menu.h"
#include "dt_menu_music.h"
#include "dt_d3d9_trace.h"
#include "dt_music.h"
#include "dt_music_import.h"
#include "dt_null_audio.h"
#include "dt_overlay_font.h"
#include "dt_plume.h"
#include "dt_stick.h"
#include "dt_prepare.h"
#include "dt_shader_dump.h"
#include "launcher/game_source.h"
#include "dt_data_folder.h"
#include "launcher/launcher_dialog.h"

#include "update/self_update.h"

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/graphics/flags.h>
#include <rex/logging/api.h>
#include <rex/platform.h>
#include <rex/process_exit.h>
#include <rex/rex_app.h>
#include <rex/input/input_system.h>
#include <rex/system/kernel_state.h>
#include <rex/system.h>
#include <rex/system/xthread.h>
#include <rex/ui/flags.h>
#include <rex/ui/imgui_drawer.h>
#include <rex/ui/keybinds.h>
#include <rex/system/achievement_manager.h>
#include <rex/ui/overlay/achievement_toast.h>
#include <rex/ui/overlay/achievements_overlay.h>
#include <rex/ui/overlay/settings_overlay.h>
#include <ports_menu/ports_menu.h>
#include <ports_menu_rexglue/ini_edit.h>
#include <imgui.h>
// For the overlay-scale workaround in the pre-draw hook: walking the ImGui
// window list needs the internal header. See the lambda for why.
#include <imgui_internal.h>

#include <atomic>
#include <cstring>

// DT_WHEEL_PROBE set (dt_wheel_probe.cpp)?
namespace dt_wheel_probe {
bool Enabled();
}

// For the Start+Select -> settings chord: the SDK's input driver is SDL, so
// gamepad button events already flow through SDL's queue; an event watch sees
// them without touching the driver, and a synthetic F4 key event walks the
// same path a keyboard press would.
#include <SDL3/SDL_error.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_keycode.h>
#include <SDL3/SDL_timer.h>
#include <SDL3/SDL_video.h>

#include <algorithm>
#include <cfloat>
#include <charconv>
#include <chrono>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <vector>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>

// One folder for everything the game writes, for launchers that keep a game's
// data with it (RecompLauncher passes its {data} folder). Empty, the default,
// changes nothing: daytona.ini, logs/ and cache/ stay beside the executable,
// saves in the platform folder, the game in assets/.
REXCVAR_DEFINE_STRING(data_root, "", "Daytona",
                      "Keep settings, saves, cache and logs here, and play the game from its "
                      "game/ folder");

// The setup step: `daytona --prepare --game=<package> --data_root=<folder>`
// unpacks the player's XBLA package into <folder>/game and exits, with no
// window. See dt_prepare.h.
REXCVAR_DEFINE_BOOL(prepare, false, "Daytona",
                    "Unpack --game into --data_root's game/ folder without a window, then exit");
REXCVAR_DEFINE_STRING(game, "", "Daytona", "Your Daytona USA XBLA package, for --prepare");
// `daytona --import_music=<disc image>`: the music of the Dreamcast or Saturn version (a .chd,
// .cue or .gdi of the player's own disc) into the music folder, without a window. See
// dt_music_import.h.
REXCVAR_DEFINE_STRING(import_music, "", "Daytona",
                      "Import the music of another version of the game from this disc image (.chd, .cue "
                      "or .gdi) into the music folder, then exit");

// The set-up window (src/launcher), the same one the sibling ports have. It opens by itself when
// the game data root holds no default.xex; these are the other ways in.
REXCVAR_DEFINE_BOOL(daytona_setup, false, "Daytona",
                    "Open the set-up window at start even when the game is installed");
REXCVAR_DEFINE_STRING(daytona_setup_source, "", "Daytona",
                      "Set up from this file or folder with no clicks (your package, a folder or an "
                      "archive), then play");
REXCVAR_DEFINE_BOOL(daytona_setup_no_copy, false, "Daytona",
                    "With --daytona_setup_source: play the game from where it is instead of copying "
                    "it");

// The game has been told one of this port's own screens is up (NoteOverlayScreen)
// and is paused for it. Read by the blade stand-ins in stubs.cpp, whose own
// "closed" notice would otherwise let the race run on behind the settings.
std::atomic<bool> g_dt_overlay_notice_up{false};
// Held around each change of that flag together with the notice it stands for,
// here and in the stand-ins: without it a stand-in could read "up", the port
// send its "gone", and the stand-in then send a last "up" that nothing would
// ever take back (the game left paused with no screen on it).
std::mutex g_dt_overlay_notice_mutex;

namespace {

std::string Trim(std::string_view value) {
    const auto is_space = [](unsigned char c) { return std::isspace(c) != 0; };
    while (!value.empty() && is_space(static_cast<unsigned char>(value.front()))) {
        value.remove_prefix(1);
    }
    while (!value.empty() && is_space(static_cast<unsigned char>(value.back()))) {
        value.remove_suffix(1);
    }
    return std::string(value);
}

std::string Lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

std::string StripInlineComment(std::string_view value) {
    const size_t comment = value.find_first_of("#;");
    if (comment != std::string_view::npos) {
        value = value.substr(0, comment);
    }
    return Trim(value);
}

std::optional<int32_t> ParseInt(std::string_view value) {
    const std::string text = Trim(value);
    int32_t out = 0;
    auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), out);
    if (ec != std::errc() || ptr != text.data() + text.size()) {
        return std::nullopt;
    }
    return out;
}

std::optional<double> ParseDouble(std::string_view value) {
    try {
        size_t parsed = 0;
        const std::string text = Trim(value);
        double out = std::stod(text, &parsed);
        if (parsed != text.size()) {
            return std::nullopt;
        }
        return out;
    } catch (...) {
        return std::nullopt;
    }
}

std::optional<bool> ParseBool(std::string_view value) {
    const std::string lowered = Lower(Trim(value));
    if (lowered == "true" || lowered == "yes" || lowered == "on" || lowered == "1") {
        return true;
    }
    if (lowered == "false" || lowered == "no" || lowered == "off" || lowered == "0") {
        return false;
    }
    return std::nullopt;
}

std::optional<std::pair<int32_t, int32_t>> ParseResolution(std::string_view value) {
    std::string text = Lower(Trim(value));
    std::replace(text.begin(), text.end(), 'X', 'x');
    const size_t sep = text.find('x');
    if (sep == std::string::npos) {
        return std::nullopt;
    }
    auto width = ParseInt(text.substr(0, sep));
    auto height = ParseInt(text.substr(sep + 1));
    if (!width || !height || *width <= 0 || *height <= 0) {
        return std::nullopt;
    }
    return std::pair<int32_t, int32_t>(*width, *height);
}

int32_t ClampInt(int32_t value, int32_t min, int32_t max) {
    return std::clamp(value, min, max);
}

// What LoadDaytonaIni has to say about the file (a value it could not read, a
// folder taken the old way). The log is not open yet when the file is read, so
// the lines wait here: OnPreSetup writes them to the log, and the line of keys
// at start says how many there are.
std::vector<std::string> g_ini_warnings;
// Said in the log only: nothing the player has to put right.
std::vector<std::string> g_ini_notes;

void NoteBadIniValue(std::string_view key, std::string_view value, std::string_view wanted) {
    const size_t dot = key.find('.');
    const std::string section = dot == std::string_view::npos ? std::string() : std::string(key.substr(0, dot));
    const std::string name(dot == std::string_view::npos ? key : key.substr(dot + 1));
    g_ini_warnings.push_back((section.empty() ? std::string() : "[" + section + "] ") + name + " = " +
                             Trim(value) + " is not understood (" + std::string(wanted) +
                             "); the line is ignored");
}

bool IsValidUtf8(std::string_view text) {
    size_t i = 0;
    while (i < text.size()) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        size_t extra = 0;
        if (c < 0x80) extra = 0;
        else if (c >= 0xC2 && c <= 0xDF) extra = 1;
        else if (c >= 0xE0 && c <= 0xEF) extra = 2;
        else if (c >= 0xF0 && c <= 0xF4) extra = 3;
        else return false;
        if (extra > 0 && i + extra >= text.size()) return false;
        for (size_t k = 1; k <= extra; ++k) {
            if ((static_cast<unsigned char>(text[i + k]) & 0xC0) != 0x80) return false;
        }
        i += extra + 1;
    }
    return true;
}

#ifdef _WIN32
// (Declared here rather than through windows.h, which this file does not include.)
extern "C" __declspec(dllimport) int __stdcall MultiByteToWideChar(unsigned int, unsigned long,
                                                                   const char*, int, wchar_t*, int);
extern "C" __declspec(dllimport) int __stdcall GetLocaleInfoW(unsigned long, unsigned long, wchar_t*,
                                                              int);

// The text as the system's own (non-UTF-8) code page reads it; empty when that fails.
std::filesystem::path PathFromSystemCodePage(const std::string& text) {
    constexpr unsigned long kLocaleSystemDefault = 0x0800;
    constexpr unsigned long kDefaultAnsiCodePage = 0x1004 | 0x20000000;   // ... | LOCALE_RETURN_NUMBER
    unsigned int code_page = 0;
    if (GetLocaleInfoW(kLocaleSystemDefault, kDefaultAnsiCodePage, reinterpret_cast<wchar_t*>(&code_page),
                       int(sizeof(code_page) / sizeof(wchar_t))) == 0 ||
        code_page == 0 || code_page == 65001) {
        return {};
    }
    const int count = MultiByteToWideChar(code_page, 0, text.data(), int(text.size()), nullptr, 0);
    if (count <= 0) return {};
    std::wstring wide(size_t(count), L'\0');
    if (MultiByteToWideChar(code_page, 0, text.data(), int(text.size()), wide.data(), count) != count) {
        return {};
    }
    return std::filesystem::path(wide);
}
#endif

// A folder typed in daytona.ini ([Storage] cache_path, user_data_path). The
// file is UTF-8. Until 2026-12-17 Windows builds took the text in the system's
// own code page instead, so a folder with a letter outside ASCII was made under
// a garbled name, or under the right one if the file had been saved in that code
// page. Such a folder holds the player's saves: when the UTF-8 reading names no
// folder and the old reading names one that exists, the old one is used.
std::filesystem::path ResolveIniPath(const std::filesystem::path& exe_dir, std::string_view key,
                                     std::string_view value) {
    const std::string text = Trim(value);
    if (text.empty()) {
        return {};
    }
    const auto resolved = [&exe_dir](const std::filesystem::path& path) {
        return path.is_absolute() ? path : exe_dir / path;
    };
    std::filesystem::path path;
#ifdef _WIN32
    if (IsValidUtf8(text)) {
        try {
            path = rex::to_path(text);
        } catch (...) {
            path.clear();
        }
    }
    const bool ascii = std::all_of(text.begin(), text.end(),
                                   [](char c) { return static_cast<unsigned char>(c) < 0x80; });
    std::error_code ec;
    if (!ascii && (path.empty() || !std::filesystem::exists(resolved(path), ec))) {
        if (const std::filesystem::path old = PathFromSystemCodePage(text);
            !old.empty() && (path.empty() || std::filesystem::exists(resolved(old), ec))) {
            g_ini_notes.push_back("[storage] " + std::string(key) + " is read in the system's code "
                                  "page, as before: " + rex::path_to_utf8(resolved(old)));
            return resolved(old);
        }
    }
#else
    path = text;   // the bytes as they are, which is what a name is there
#endif
    if (path.empty()) {
        NoteBadIniValue("storage." + std::string(key), text, "a folder, in UTF-8");
        return {};
    }
    return resolved(path);
}

// The port's own folder for the game: game/ in the data folder, assets/ beside the executable without one. Where only
// the launcher's variable names a data folder, the other of the two counts as well when the game is there alone: put
// into assets/ by hand, or unpacked by the launcher's own set-up.
std::filesystem::path OwnGameFolder(const std::filesystem::path& exe_dir) {
    using dt_data_folder::From;
    const dt_data_folder::Folder& folder = dt_data_folder::InUse();
    const std::filesystem::path assets = exe_dir / "assets";
    const std::filesystem::path own = folder.root.empty() ? assets : folder.root / "game";
#ifdef _WIN32
    if (folder.from == From::kVariable || folder.from == From::kKept) {
        const std::filesystem::path other = folder.root.empty() ? folder.named / "game" : assets;
        if (!daytona::launcher::GameInPlace(own) && daytona::launcher::GameInPlace(other)) return other;
    }
#endif
    return own;
}

// [Storage] game_path from daytona.ini: the folder the game is played from when the set-up window
// was told "Play from where it is". Empty: the port's own folder (assets beside the executable, or
// --data_root's game/). What OnConfigurePaths made of it is in g_root_source; a remembered folder
// that is gone is kept in g_missing_game_path for the set-up window to say so.
std::filesystem::path g_ini_game_path;
std::filesystem::path g_missing_game_path;
enum class RootSource { kDefault, kExplicit, kIni };
RootSource g_root_source = RootSource::kDefault;

// daytona.ini.saved, .saved2, ...: the complete text of a save that broke off (ReplaceTextFile).
std::filesystem::path SavedName(std::filesystem::path target, int n) {
    target += ".saved" + (n > 1 ? std::to_string(n) : std::string());
    return target;
}

// The newest of them beside `path` (beside what it points at, when it is a link), or nothing.
std::string SavedBeside(std::filesystem::path path) {
    std::error_code ec;
    if (std::filesystem::is_symlink(path, ec)) {
        if (auto real = std::filesystem::weakly_canonical(path, ec); !ec && !real.empty()) path = std::move(real);
    }
    std::string newest;
    std::filesystem::file_time_type newest_time{};
    for (int n = 1; n < 100; ++n) {
        const std::filesystem::path name = SavedName(path, n);
        const auto time = std::filesystem::last_write_time(name, ec);
        if (ec) continue;
        if (newest.empty() || time > newest_time) {
            newest = rex::path_to_utf8(name.filename());
            newest_time = time;
        }
    }
    return newest;
}

// Replaces a text file in one step. The lines go to "<name>.tmp" beside it, and only a file that
// was written in full takes the name: until 2026-12-17 daytona.ini was emptied and rewritten in
// place with no check, so a full disk or a kill in the middle left an empty file (every setting
// gone), and a folder that cannot be written lost the settings without a word. False with the
// reason in `why`; the file that was there is untouched then, but for one case: it had to be
// rewritten in place and that broke off. All of the text is then in "<name>.saved" beside it, which
// no later save touches (SavedBeside).
bool ReplaceTextFile(const std::filesystem::path& path, const std::string& text, std::string* why) {
    const auto fail = [why](std::string text) {
        if (why != nullptr) *why = std::move(text);
        return false;
    };
    std::error_code ec;
    std::filesystem::path target = path;
    // A link stays a link: the file it points at is the one replaced.
    if (std::filesystem::is_symlink(target, ec)) {
        if (auto real = std::filesystem::weakly_canonical(target, ec); !ec && !real.empty()) {
            target = std::move(real);
        }
    }
    // A file marked read-only stays as it is (a rename would replace it on Linux).
    if (std::filesystem::exists(target, ec)) {
        std::ofstream probe(target, std::ios::binary | std::ios::app);
        if (!probe) return fail("the file cannot be written (is it read-only?)");
    }
    std::filesystem::path tmp = target;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return fail("its folder cannot be written");
        out << text;
        out.flush();
        if (!out) {
            out.close();
            std::filesystem::remove(tmp, ec);
            return fail("the write failed (is the disk full?)");
        }
    }
    // The new file is as readable and writable as the one it replaces.
    if (const auto status = std::filesystem::status(target, ec); !ec && std::filesystem::exists(status)) {
        std::filesystem::permissions(tmp, status.permissions(), ec);
    }
    // 2026-12-18: on Windows the rename fails with a sharing violation while another program has
    // the file (or the fresh .tmp) open without delete-sharing: a virus scan of the new file,
    // OneDrive or Dropbox syncing the folder, an editor. The old in-place rewrite worked then, so
    // the rename is tried a few times (this runs on the render thread: 5 x 50 ms at most) and then
    // the file is rewritten in place as before; the .tmp written in full has shown there is room.
    // DT_TEST_INI_CUT=1, for a check: this program's first save cannot do that, and the disk fills
    // up half way through the file itself.
    static std::atomic<bool> test_cut{std::getenv("DT_TEST_INI_CUT") != nullptr};
    const bool cut_short = test_cut.exchange(false);
    for (int attempt = 0;; ++attempt) {
        if (cut_short) {
            ec = std::make_error_code(std::errc::permission_denied);
        } else {
            std::filesystem::rename(tmp, target, ec);
        }
        if (!ec) return true;
        if (attempt == 4) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    const std::string reason = ec.message();
    {
        std::ofstream out(target, std::ios::binary | std::ios::trunc);
        if (out) {
            out << (cut_short ? text.substr(0, text.size() / 2) : text);
            out.flush();
        }
        if (!out || cut_short) {
            // The file may be cut short now. The complete one stays beside it, under a name of its
            // own: the next save reads the short file, and writes over the .tmp.
            out.close();
            std::filesystem::path kept = tmp;
            for (int n = 1; n < 100; ++n) {
                std::filesystem::path name = SavedName(target, n);
                if (std::filesystem::exists(name, ec)) continue;
                std::filesystem::rename(tmp, name, ec);
                if (!ec) kept = std::move(name);
                break;
            }
            const std::string text_why = "the new file could not take its place (" + reason +
                                         ") nor be written into it; all of it is in " +
                                         rex::path_to_utf8(kept.filename());
            REXLOG_ERROR("{}: {}. Rename that one to {} with the game closed",
                         rex::path_to_utf8(target.filename()), text_why,
                         rex::path_to_utf8(target.filename()));
            return fail(text_why);
        }
    }
    std::filesystem::remove(tmp, ec);
    REXLOG_WARN("{}: the new file could not take its place ({}); rewritten in place instead",
                rex::path_to_utf8(target), reason);
    return true;
}

// The same, for a file held as lines.
bool ReplaceTextFile(const std::filesystem::path& path, const std::vector<std::string>& lines, bool crlf,
                     std::string* why) {
    std::string text;
    for (const std::string& line : lines) {
        text += line;
        text += crlf ? "\r\n" : "\n";
    }
    return ReplaceTextFile(path, text, why);
}

// daytona.ini as lines, for a writer that is about to put the whole file back. False with the reason
// in `why` when the file is there but was not read to its end: writing the lines that did arrive
// would lose the rest. A file that is not there is no failure: `exists` is false, and there are no
// lines. The caller holds IniFileMutex from here to ReplaceTextFile.
bool ReadIniLines(const std::filesystem::path& path, std::vector<std::string>& lines, bool& crlf,
                  bool& exists, std::string* why) {
    lines.clear();
    crlf = false;
    std::string text;
    if (!pmenu::rexglue::ReadWholeFile(path, text, exists) && exists) {
        if (why != nullptr) *why = "the file cannot be read";
        return false;
    }
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            crlf = true;
            line.pop_back();
        }
        lines.push_back(std::move(line));
    }
    return true;
}

// Sets (or adds) one key of a [Section] of the ini and keeps every other line as it was. An empty
// value writes "key =". False when the file could not be read or written.
bool SetIniSectionValue(const std::filesystem::path& ini_path, const std::string& section,
                        const std::string& key, const std::string& value) {
    std::lock_guard<std::mutex> file_lock(pmenu::rexglue::IniFileMutex());
    std::vector<std::string> lines;
    bool crlf = false;
    bool exists = false;
    if (!ReadIniLines(ini_path, lines, crlf, exists, nullptr)) return false;
    const std::string wanted_section = Lower(section);
    const std::string wanted_key = Lower(key);
    const std::string wanted = value.empty() ? key + " =" : key + " = " + value;
    std::ptrdiff_t key_line = -1;
    std::ptrdiff_t last_used = -1;   // the section's header or its last non-blank line
    bool in_section = false;
    for (size_t i = 0; i < lines.size(); ++i) {
        const std::string text = Trim(lines[i]);
        if (text.size() >= 2 && text.front() == '[' && text.back() == ']') {
            in_section = last_used < 0 &&
                         Lower(Trim(std::string_view(text).substr(1, text.size() - 2))) == wanted_section;
            if (in_section) last_used = std::ptrdiff_t(i);
            continue;
        }
        if (!in_section || text.empty()) continue;
        last_used = std::ptrdiff_t(i);
        if (text.front() == '#' || text.front() == ';') continue;
        const size_t eq = text.find('=');
        if (eq != std::string::npos && Lower(Trim(std::string_view(text).substr(0, eq))) == wanted_key) {
            key_line = std::ptrdiff_t(i);
        }
    }
    if (key_line >= 0) {
        lines[size_t(key_line)] = wanted;
    } else if (last_used >= 0) {
        lines.insert(lines.begin() + last_used + 1, wanted);
    } else {
        if (!lines.empty() && !lines.back().empty()) lines.emplace_back();
        lines.push_back("[" + section + "]");
        lines.push_back(wanted);
    }
    return ReplaceTextFile(ini_path, lines, crlf, nullptr);
}

// What goes after "game_path =": relative to the ini's folder when the game sits under it, else
// the full path. UTF-8, as LoadDaytonaIni reads it back.
std::string IniGamePathText(const std::filesystem::path& base_dir, const std::filesystem::path& game) {
    const auto rel = game.lexically_relative(base_dir);
    std::filesystem::path shown = game;
    if (!rel.empty() && *rel.begin() != "..") shown = rel;
    shown.make_preferred();
    return rex::path_to_utf8(shown);
}

void SetCvar(std::string_view name, std::string_view value) {
    rex::cvar::SetFlagByName(name, value);
}

void SetCvarInt(std::string_view name, int32_t value) {
    SetCvar(name, std::to_string(value));
}

void SetCvarDouble(std::string_view name, double value) {
    SetCvar(name, std::to_string(value));
}

void SetCvarBool(std::string_view name, bool value) {
    SetCvar(name, value ? "true" : "false");
}

// Ini settings whose cvar is owned by the Xenos GPU plugin (vsync,
// resolution_scale, anisotropic_override). That DLL is only loaded for
// --gpu_plugin=xenos, so under the default plume renderer the cvar does not
// exist and a plain SetFlagByName fails without a word -- which is how these
// keys used to be "read" and then dropped. They are deferred instead (applied
// if the plugin registers them), and the ones that ask for something other than
// the shipped default are noted for OnPreSetup to report.
struct GpuPluginIniSetting {
    std::string text;   // "key = value" as the ini has it
    std::string cvar;
};
std::vector<GpuPluginIniSetting> g_ini_gpu_plugin_only;

// [Display] vsync as daytona.ini had it, and the value of the port's own "vsync"
// setting where no renderer brought one (RegisterNativeVsyncSetting).
bool g_ini_vsync = true;
bool g_native_vsync = true;

// [Wheel] force_feedback_reverse as the file had it (retired, ignored; see
// LoadDaytonaIni); empty when the file has no such line.
std::string g_ini_retired_reverse;

// The [Graphics] settings of the native renderer that the F4 overlay edits and
// that are not SDK cvars: what daytona.ini said at start, and what the overlay
// has picked since. SaveDaytonaIni writes the picked values back; both take
// effect at the next start. (The scale has a cvar, resolution_scale, in a build
// that links the emulated renderer in; the overlay row uses it when it exists.)
// The struct is in dt_menu_settings.h: the new settings menu edits the same values.
NativeIniSettings g_ini_at_start;
NativeIniSettings g_ini_picked;

// [Display] settings_menu: `new` (the default) is the menu of dt_menu.h, `old` the SDK's settings dialog that the
// releases up to v1.2.16 had. Read once, at start. Only under the native renderer: with --gpu_plugin=xenos the SDK
// owns the overlay and shows its own dialog.
bool g_new_settings_menu = true;

// A Steam Deck: Steam sets SteamDeck=1 for what it starts there.
bool OnSteamDeck() {
    const char* deck = std::getenv("SteamDeck");
    return deck != nullptr && deck[0] == '1';
}

// These settings as a NEW daytona.ini has them (WriteDefaultIni), which is what
// "Reset all to defaults" goes back to: on a Steam Deck a picture of the screen's
// own shape at the screen's own rate. (A file that lacks a key still reads as
// NativeIniSettings{}: an older file is the player's, and meant 16:9 at 60.)
NativeIniSettings NewFileNativeSettings() {
    NativeIniSettings fresh;
    if (OnSteamDeck()) {
        fresh.aspect = "auto";
        fresh.rate = "display";
    }
    return fresh;
}

// [Display] settings_text_size as the file or a test switch spells it -> one of
// the three names; anything else is normal.
std::string SettingsTextSizeName(std::string_view text) {
    const std::string name = Lower(Trim(text));
    return name == "large" || name == "larger" ? name : std::string("normal");
}
bool g_native_renderer = false;   // set in OnPreSetup

void SetGpuPluginCvar(std::string_view ini_key, std::string_view ini_value, std::string_view name,
                      std::string_view value, bool is_shipped_default) {
    if (is_shipped_default) {
        SetCvar(name, value);
        return;
    }
    rex::cvar::SetFlagByNameOrDefer(name, value);
    g_ini_gpu_plugin_only.push_back(
        {std::string(ini_key) + " = " + Trim(ini_value), std::string(name)});
}

void WriteDefaultIni(const std::filesystem::path& path) {
    if (std::filesystem::exists(path)) {
        return;
    }

    std::ofstream file(path);
    if (!file) {
        return;
    }

    // A Steam Deck (Steam sets SteamDeck=1 for what it starts there) gets a file
    // for its own screen: a 1280x800 window (1920x1080 there is drawn half as
    // large again and shrunk), a picture of the screen's own shape, and the
    // screen's 90 pictures a second. Only in a NEW file: one that exists is
    // the player's.
    const bool deck = OnSteamDeck();
    const char* const resolution_line = deck ? "resolution = 1280x800\n" : "resolution = 1920x1080\n";
    const char* const refresh_line = deck ? "refresh_rate = display\n" : "refresh_rate = 60\n";
    const char* const aspect_line = deck ? "aspect_ratio = auto\n" : "aspect_ratio = 16:9\n";

    file
        << "# Daytona USA Recompiled PC settings\n"
        << "# Edit this file, then restart the game. Most of it is also in the settings\n"
        << "# inside the game (F4, or Start+Back on a pad): a change there acts at once,\n"
        << "# or at the next start where the row has a star, and is written here when\n"
        << "# they close.\n"
        << "\n"
        << "[Display]\n"
        << "# Window size as WxH (host window). game_resolution is the guest\n"
        << "# render resolution; leave it at 1280x720 for authentic output.\n"
        << resolution_line
        << "game_resolution = 1280x720\n"
        << "fullscreen = false\n"
        << "monitor = 0\n"
        << "# true: no tearing, where the screen can do that without waiting.\n"
        << "vsync = true\n"
        << "# Pictures per second. The game itself always runs 60 steps a second, at\n"
        << "# its normal speed; this only adds pictures in between, with the scene and\n"
        << "# the sky moved part of the way from one step to the next. 60 = as on the\n"
        << "# console. display = as many as your monitor shows (100 on a 100 Hz\n"
        << "# monitor). Or a number, 61 to 480. The HUD still moves 60 times a second.\n"
        << "# (Native renderer only.)\n"
        << refresh_line
        << "# The size of the text in the F4 settings: normal, large or larger (\"Menu\n"
        << "# text size\" on their Debug page).\n"
        << "settings_text_size = normal\n"
        << "# true shows the keys worth knowing (settings, fullscreen, achievements) for\n"
        << "# ten seconds when the game starts.\n"
        << "startup_hint = true\n"
        << "# The settings screen F4 (or Start+Back on a pad) opens: new, or old for the\n"
        << "# one of the versions up to 1.2.16. Read when the game starts.\n"
        << "settings_menu = new\n"
        // Not written any more, and read as ever: menu_pauses_game (the menu does not
        // pause), and what only the emulated renderer looks at: letterbox, safe_area_x
        // and _y, upscaler, cas_sharpness, fsr_quality, dither and debug_overlay.
        << "\n"
        << "[Graphics]\n"
        << "# The game is drawn at 1280x720 times this, then scaled to the window:\n"
        << "# 1 = 1280x720 (as on the console), 2 = 2560x1440, 3 = 3840x2160 (4K),\n"
        << "# up to 6. Or `window`: drawn at the window's own size, pixel for pixel,\n"
        << "# following the window when it is resized or goes fullscreen. The picture's\n"
        << "# shape is aspect_ratio below at every setting.\n"
        << "internal_resolution_scale = 1\n"
        << "# Smooths the edges of the 3D picture: off, or 2, 4, 8 samples a pixel (MSAA; the\n"
        << "# console uses 4). Not the HUD, and nothing inside a texture: that is the setting\n"
        << "# above. More than the graphics card can do becomes the next lower one.\n"
        << "antialiasing = off\n"
        << "# The shape of the picture: 16:9 (as on the console), 16:10 (a Steam Deck's\n"
        << "# screen), 21:9, 32:9, any width:height from 16:10 to 4:1, or auto (the shape\n"
        << "# of the window: your monitor's when fullscreen; it follows the window when\n"
        << "# that is resized or goes fullscreen while the game runs). A wider setting\n"
        << "# shows MORE of the track to the sides and 16:10 more above and below, not a\n"
        << "# stretched picture; on a wider one the HUD and the menus stay in a 16:9\n"
        << "# block in the middle.\n"
        << aspect_line
        << "# Where the race HUD sits when aspect_ratio is wider than 16:9. centre = all\n"
        << "# of it in the 16:9 block in the middle. edges = lap and lap times at the\n"
        << "# left edge of the screen, position, traffic radar and course map at the\n"
        << "# right edge; the timer, the rev counter and the speed stay in the middle,\n"
        << "# and so do the menus.\n"
        << "hud_position = centre\n"
        << "# How textures seen at a slant are filtered: app (what the game asks for), off,\n"
        << "# or 2, 4, 8, 16 for every texture. Higher keeps the road and distant ground\n"
        << "# sharper. Read when the game starts.\n"
        << "anisotropic_filtering = app\n"
        << "# on = the picture as the console sends it to a TV (its display gamma ramp:\n"
        << "# darker middle tones, as the emulated renderer shows it); off = as the game\n"
        << "# draws it.\n"
        << "gamma_ramp = off\n"
        << "\n"
        << "[Controller]\n"
        << "# The pad's left stick as steering.\n"
        << "# The part of the stick's travel around the centre that does nothing, in\n"
        << "# percent, 0 to 30. 9 is the game's own. Smaller for a precise stick, larger\n"
        << "# for one that drifts.\n"
        << "stick_dead_zone = 9\n"
        << "# How the stick's travel becomes steering. game = the game's own curve (half\n"
        << "# stick is a quarter of the steering). quick and direct give more steering\n"
        << "# for a small push (direct is a straight line). gentle gives less.\n"
        << "stick_response = game\n"
        << "# How fast the steering follows the stick: slower, game, faster, fastest.\n"
        << "stick_speed = game\n"
        << "\n"
        << "[Wheel]\n"
        << "# A steering wheel is found by itself and becomes player 1's; the keyboard\n"
        << "# and a gamepad keep their buttons and the menus beside it, but in a race\n"
        << "# the game steers and reads the pedals from the wheel alone. false = leave\n"
        << "# a wheel alone.\n"
        << "# (Have the wheel plugged in before the game starts.)\n"
        << "enabled = true\n"
        << "# Degrees the wheel turns, lock to lock, as set in its own software\n"
        << "# (900 on most). The game makes its own steering lock out of that; at 270\n"
        << "# the wheel's whole turn is the car's whole steering.\n"
        << "rotation = 270\n"
        << "# Force feedback: the game's own wheel forces (centring, friction on the\n"
        << "# grid, the push of a wall or another car). false = none.\n"
        << "force_feedback = true\n"
        << "# How strong, in percent of what the game asks for (0 to 400; the game\n"
        << "# itself asks for about a third of the wheel's full force). Every force,\n"
        << "# the centring spring included, on every wheel.\n"
        << "force_feedback_strength = 100\n"
        << "# true turns the sideways push of a collision around, for a wheel that\n"
        << "# pushes toward the wall instead of away from it. (It replaces\n"
        << "# force_feedback_reverse, which is now ignored: the push already goes the\n"
        << "# way that setting's true sent it.) F4 > Controls > Steering wheel > Test the\n"
        << "# forces plays one force at a time, to see what the wheel does.\n"
        << "force_feedback_flip_push = false\n"
        << "# Strength of the centring spring alone, in percent, on top of the\n"
        << "# strength above (0 to 200; 0 = no centring spring). Collisions keep theirs.\n"
        << "force_feedback_centring = 100\n"
        << "# Centre dead zone of the centring spring: percent of the wheel's travel\n"
        << "# either side of the middle where it does not pull (0 to 25).\n"
        << "force_feedback_dead_zone = 0\n"
        << "# The lighter steering the game asks for while driving. false = the wheel\n"
        << "# keeps its own weight (may calm a strong wheel that swings side to side).\n"
        << "force_feedback_light_steering = true\n"
        << "# Which joystick axis is which. Easiest set in the game: F4 > Controls >\n"
        << "# Steering wheel > Pedals and buttons, choose a row, then press the pedal (or\n"
        << "# turn the wheel). By hand: auto, or a number. A wheel is not a\n"
        << "# gamepad, so every make numbers its axes its own way; auto is steering 0,\n"
        << "# accelerator 1, brake 2 (on a Thrustmaster accelerator 2, brake 1). Add -\n"
        << "# to an axis whose value falls as the pedal goes down\n"
        << "# (accelerator_axis = 2-), + to one whose value rises, and half\n"
        << "# to a pedal that rests at the centre of its range (1+half). Pedals on a\n"
        << "# USB cable of their own: their vendor:product id first (1DD2:100C/1-).\n"
        << "steering_axis = auto\n"
        << "accelerator_axis = auto\n"
        << "brake_axis = auto\n"
        << "# Which button is which, as name:number pairs (also set by pressing them:\n"
        << "# \"Wheel buttons\" on that page). auto is\n"
        << "# a:0 b:1 x:2 y:3 shift_up:4 shift_down:5 back:8 start:9 (Logitech's\n"
        << "# order; a Thrustmaster T300RS gets its own) with the d-pad from the hat. For an H-pattern shifter add its\n"
        << "# positions: gear1:12 gear2:13 gear3:14 gear4:15. A button on another\n"
        << "# device: name:vendor:product/number (shift_up:1DD2:100C/0). A name may be\n"
        << "# there up to four times, and any of its buttons does it (gear1:12 gear1:14).\n"
        << "buttons = auto\n"
        << "# Part of the device's name, for a wheel that is not recognised as one.\n"
        << "device =\n"
        << "# true writes the wheel's raw axes and buttons to the log as they change.\n"
        << "log = false\n"
        << "\n"
        << "[Audio]\n"
        << "# Your own songs in place of the game's: put them in a folder named music\n"
        << "# beside this file, named beginner, advanced, expert, extra, course_select,\n"
        << "# name_entry, ... (.mp3, .ogg, .flac, .wav or .adx), or as the game's own\n"
        << "# files are named. false = the game's own music, whatever is in the folder.\n"
        << "# Read when the game starts.\n"
        << "custom_music = true\n"
        << "# Whose songs the three courses play: auto = the songs in the music folder,\n"
        << "# game = the game's own, or a set imported from another version's disc, by\n"
        << "# its folder's name under music/imported (dreamcast, saturn-cce). F4, Sound,\n"
        << "# Music sets it. Read when the game starts.\n"
        << "course_songs = auto\n"
        << "\n"
        << "[Network]\n"
        << "# true: the game's Multiplayer menu plays with another PC or Steam Deck on\n"
        << "# your home network (never over the internet). Both need the same version of\n"
        << "# this game. Windows may ask about its firewall when a race is made or\n"
        << "# looked for: allow it. F4, Network play sets these too.\n"
        << "lan = false\n"
        << "# The name the other players see, up to 15 letters. Empty = Player and the\n"
        << "# last number of this PC's address.\n"
        << "lan_name =\n"
        << "# This PC's address on the network: auto, or one of its own.\n"
        << "lan_address = auto\n"
        << "# The other PC's address (several with commas between). Empty = they find\n"
        << "# each other. Type it on both when they do not.\n"
        << "lan_peer =\n"
        << "# Added to the game's ports 1000 to 1002 (30000: 31000 to 31002, UDP). The\n"
        << "# same on every PC.\n"
        << "lan_port_offset = 30000\n"
        << "\n"
        << "[Storage]\n"
        << "cache_path = cache\n"
        << "# Leave empty to use the platform save folder.\n"
        << "user_data_path =\n"
        << "# Where the game is played from when the set-up window was told \"Play\n"
        << "# from where it is\". Leave empty for the assets folder beside daytona.exe.\n"
        << "game_path =\n"
        << "\n"
        << "[Diagnostics]\n"
        << "log_level = warn\n"
        << "log_max_files = 5\n"
        << "log_max_file_size_mb = 5\n"
        << "# true writes what the game makes of the stick, and what the stick\n"
        << "# settings did to it, into the log (also a switch on the F4 Debug page).\n"
        << "stick_log = false\n";
}

std::unordered_map<std::string, std::string> ReadIni(const std::filesystem::path& path) {
    std::unordered_map<std::string, std::string> values;
    std::ifstream file(path);
    if (!file) {
        return values;
    }

    std::string section;
    std::string line;
    while (std::getline(file, line)) {
        line = StripInlineComment(line);
        if (line.empty()) {
            continue;
        }
        if (line.front() == '[' && line.back() == ']') {
            section = Lower(Trim(std::string_view(line).substr(1, line.size() - 2)));
            continue;
        }
        const size_t eq = line.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        std::string key = Lower(Trim(line.substr(0, eq)));
        std::string value = Trim(line.substr(eq + 1));
        if (!section.empty()) {
            key = section + "." + key;
        }
        values[std::move(key)] = std::move(value);
    }
    return values;
}

int32_t ParseAnisotropic(std::string_view value) {
    std::string text = Lower(Trim(value));
    if (text == "app" || text == "auto" || text == "default") {
        return -1;
    }
    if (text == "off" || text == "none" || text == "0") {
        return 0;
    }
    if (!text.empty() && text.back() == 'x') {
        text.pop_back();
    }
    auto parsed = ParseInt(text);
    if (!parsed) {
        return 3;
    }
    switch (ClampInt(*parsed, 1, 16)) {
        case 1: return 1;
        case 2: return 2;
        case 3:
        case 4: return 3;
        case 5:
        case 6:
        case 7:
        case 8: return 4;
        default: return 5;
    }
}

struct DaytonaIniSettings {
    bool debug_overlay = false;
};

// Set when --data_root chose the log file (see OnConfigurePaths), so the
// overlay's "Save to config" does not pin this run's file name in the ini.
bool g_log_file_from_data_root = false;

// This run's log, for the Debug page of the settings: the folder and the file's
// name (set in OnPreSetup, once the log is open).
std::filesystem::path g_shown_logs_dir;
std::string g_shown_log_name;

// The next logs/daytona_NNN.log in a folder, named as the SDK names the ones
// it writes beside the executable.
std::filesystem::path NextLogPath(const std::filesystem::path& logs_dir) {
    std::error_code ec;
    std::filesystem::create_directories(logs_dir, ec);
    int last = 0;
    for (const auto& entry : std::filesystem::directory_iterator(logs_dir, ec)) {
        const std::string stem = entry.path().stem().string();
        if (!entry.is_regular_file(ec) || !stem.starts_with("daytona_")) continue;
        if (auto number = ParseInt(std::string_view(stem).substr(8))) last = std::max(last, *number);
    }
    char name[32];
    std::snprintf(name, sizeof(name), "daytona_%03d.log", last + 1);
    return logs_dir / name;
}

// Old logs (GitHub issue 12, 2026-12-10: "the Log folder ends up weighing what
// the entire game weighs"). Every run writes a new logs/daytona_NNN.log and
// nothing ever removed one. Once this run's log is open, the folder is cut back
// to the newest `keep` files, counted by their number, this run's included.
// Only files named exactly daytona_<digits>.log are looked at; anything else a
// player put there stays. Returns how many were removed.
int PruneOldLogs(const std::filesystem::path& logs_dir, int keep) {
    if (keep < 1) return 0;
    std::error_code ec;
    std::vector<std::pair<int, std::filesystem::path>> logs;
    for (const auto& entry : std::filesystem::directory_iterator(logs_dir, ec)) {
        if (!entry.is_regular_file(ec) || entry.path().extension() != ".log") continue;
        const std::string stem = entry.path().stem().string();
        if (!stem.starts_with("daytona_") || stem.size() == 8) continue;
        const std::string_view digits = std::string_view(stem).substr(8);
        if (digits.find_first_not_of("0123456789") != std::string_view::npos) continue;
        if (auto number = ParseInt(digits)) logs.emplace_back(*number, entry.path());
    }
    if (logs.size() <= static_cast<size_t>(keep)) return 0;
    std::sort(logs.begin(), logs.end(),
              [](const auto& a, const auto& b) { return a.first > b.first; });
    int removed = 0;
    for (size_t i = static_cast<size_t>(keep); i < logs.size(); ++i) {
        if (std::filesystem::remove(logs[i].second, ec) && !ec) ++removed;
    }
    return removed;
}

// Daytona's own default keys (2026-12-10). The SDK's keyboard-as-a-controller
// layout is a generic one: its accelerator and brake are the mouse buttons, and
// nothing in it says "racing game". These are this port's defaults instead; the
// F4 settings still rebind every one of them, "Reset all to defaults" comes back
// to these, and a key a player saved before keeps its saved value.
//
// The pad's controls, from the game's own Controls page: left stick steers, RT
// accelerates, LT brakes, X / A / Y / B are gears 1 to 4, LB and RB shift down
// and up, the D-pad picks the camera (V.R.1 to V.R.4), Start pauses, Back is
// "Special".
//
//   steer            Left / Right, or A / D
//   accelerate       Up, or W        (also "up" in the menus)
//   brake            Down, or S      (also "down" in the menus)
//   gears 1 to 4     1 2 3 4         (2 is also Space, 4 is also Backspace:
//                                     confirm and back in the menus)
//   shift down / up  Control / Shift, or Q / E
//   camera 1 to 4    5 6 7 8
//   pause            Return, or Escape
//   special          Tab
//
// Up and Down are bound twice, to the trigger and to the stick's up and down:
// a race ignores the stick's up and down, and the menus are steered with them.
// The stick's keys ramp over 120 ms (mnk_stick_ramp_ms) so that a tap on a
// steering key is a small correction and not full lock.
void SetKeyboardDefaults() {
    static constexpr std::pair<const char*, const char*> kDefaults[] = {
        {"keybind_lstick_left", "Left, A"},
        {"keybind_lstick_right", "Right, D"},
        {"keybind_lstick_up", "Up, W"},
        {"keybind_lstick_down", "Down, S"},
        {"keybind_right_trigger", "Up, W"},
        {"keybind_left_trigger", "Down, S"},
        {"keybind_x", "1"},
        {"keybind_a", "2, Space"},
        {"keybind_y", "3"},
        {"keybind_b", "4, Backspace"},
        {"keybind_left_shoulder", "Control, Q"},
        {"keybind_right_shoulder", "Shift, E"},
        {"keybind_dpad_up", "5"},
        {"keybind_dpad_down", "6"},
        {"keybind_dpad_left", "7"},
        {"keybind_dpad_right", "8"},
        {"keybind_start", "Return, Escape"},
        {"keybind_back", "Tab"},
        // The game reads neither the right stick nor the stick buttons.
        {"keybind_lstick_press", ""},
        {"keybind_rstick_press", ""},
        {"keybind_rstick_up", ""},
        {"keybind_rstick_down", ""},
        {"keybind_rstick_left", ""},
        {"keybind_rstick_right", ""},
        {"mnk_stick_ramp_ms", "120"},
    };
    for (const auto& [name, value] : kDefaults) {
        if (!rex::cvar::SetDefault(name, value)) {
            REXLOG_WARN("keyboard: no setting named {} in this build", name);
        }
    }
}

// "Reset all to defaults" goes back to each setting's default, and for these the
// SDK's own default is not what a new daytona.ini has (WriteDefaultIni): a reset
// followed by "Save to config" wrote fullscreen = true, a 90 % safe area and
// log_level = info into the file (found 2026-12-17, with the Steam Deck's reset).
// The defaults are made the new file's, so a reset is a new file's settings.
// (SetDefault also moves a setting that sits at the old default, so these only
// come from the command line when they differ from it; a key in daytona.ini wins
// over both, and every file the port has written has these keys.)
void SetNewFileDefaults() {
    static constexpr std::pair<const char*, const char*> kDefaults[] = {
        {"fullscreen", "false"},
        {"present_safe_area_x", "100"},
        {"present_safe_area_y", "100"},
        {"log_level", "warn"},
        {"log_max_files", "5"},
    };
    for (const auto& [name, value] : kDefaults) rex::cvar::SetDefault(name, value);
    // The window: 1920x1080 in a new file (the SDK's default is 1280x720). A Steam
    // Deck's window is its screen, as in a new file there: 1280x800, not a
    // 1920x1080 window drawn half as large again and shrunk.
    const bool deck = OnSteamDeck();
    rex::cvar::SetDefault("window_width", deck ? "1280" : "1920");
    rex::cvar::SetDefault("window_height", deck ? "800" : "1080");
}

DaytonaIniSettings LoadDaytonaIni(const std::filesystem::path& exe_dir,
                                  rex::PathConfig& paths) {
    const std::filesystem::path ini_path = exe_dir / "daytona.ini";
    WriteDefaultIni(ini_path);
    const auto values = ReadIni(ini_path);

    DaytonaIniSettings settings;

    // A key's value as a yes / no, a whole number or a number. Nothing when the
    // key is absent or empty; a value that does not read as one is noted
    // (g_ini_warnings: until 2026-12-17 such a line was dropped without a word,
    // so `force_feedback_strength = 300%` quietly meant the default) and the
    // setting keeps its default.
    const auto ini_value = [&values](const char* key) -> const std::string* {
        const auto it = values.find(key);
        return it == values.end() || Trim(it->second).empty() ? nullptr : &it->second;
    };
    const auto ini_bool = [&ini_value](const char* key) -> std::optional<bool> {
        const std::string* text = ini_value(key);
        if (text == nullptr) return std::nullopt;
        const auto value = ParseBool(*text);
        if (!value) NoteBadIniValue(key, *text, "true or false");
        return value;
    };
    const auto ini_int = [&ini_value](const char* key) -> std::optional<int32_t> {
        const std::string* text = ini_value(key);
        if (text == nullptr) return std::nullopt;
        const auto value = ParseInt(*text);
        if (!value) NoteBadIniValue(key, *text, "a whole number, nothing after it");
        return value;
    };
    const auto ini_double = [&ini_value](const char* key) -> std::optional<double> {
        const std::string* text = ini_value(key);
        if (text == nullptr) return std::nullopt;
        const auto value = ParseDouble(*text);
        if (!value) NoteBadIniValue(key, *text, "a number");
        return value;
    };
    // A key whose value is one of a setting's own words (the upscaler, the log
    // level): noted when the setting exists in this run and refuses it.
    const auto ini_word = [&ini_value](const char* key, const char* cvar, bool lower) {
        const std::string* text = ini_value(key);
        if (text == nullptr) return;
        const std::string word = lower ? Lower(Trim(*text)) : Trim(*text);
        if (!rex::cvar::SetFlagByName(cvar, word) && rex::cvar::GetFlagInfo(cvar) != nullptr) {
            NoteBadIniValue(key, *text, "not one of this setting's values");
        }
    };

    auto set_resolution = [&](const char* key, std::string_view width_cvar,
                              std::string_view height_cvar) {
        if (const std::string* text = ini_value(key)) {
            if (auto resolution = ParseResolution(*text)) {
                SetCvarInt(width_cvar, ClampInt(resolution->first, 640, 8192));
                SetCvarInt(height_cvar, ClampInt(resolution->second, 480, 8192));
            } else {
                NoteBadIniValue(key, *text, "a size as WIDTHxHEIGHT, 1920x1080 for one");
            }
        }
    };

    set_resolution("display.resolution", "window_width", "window_height");
    set_resolution("display.game_resolution", "video_mode_width", "video_mode_height");

    if (auto value = ini_bool("display.fullscreen")) SetCvarBool("fullscreen", *value);
    if (auto value = ini_bool("display.startup_hint")) SetCvarBool("show_startup_hints", *value);
    if (auto value = ini_bool("display.menu_pauses_game")) SetCvarBool("menu_pauses_game", *value);
    if (const std::string* text = ini_value("display.settings_menu")) {
        const std::string which = Lower(Trim(*text));
        if (which == "old" || which == "new") g_new_settings_menu = which == "new";
        else NoteBadIniValue("display.settings_menu", *text, "new or old");
    }
    if (auto value = ini_int("display.monitor")) SetCvarInt("monitor", ClampInt(*value, 0, 16));
    if (auto value = ini_bool("display.vsync")) {
        SetGpuPluginCvar("vsync", *value ? "true" : "false", "vsync", *value ? "true" : "false", *value);
        dt_plume::SetVsync(*value);
        g_ini_vsync = *value;
    }
    // display.refresh_rate is the frame-rate mode's setting (dt_fps_blend.h): how many pictures a
    // second are DRAWN. It is deliberately not the guest's video mode (video_mode_refresh_rate):
    // the game paces itself off its vblank 1:1, so a faster vblank alone is a faster game
    // (measured: at 30 the whole game ran at half speed). The mode asks the native renderer for
    // a faster vblank and runs the game's update only 60 times a second, so the speed stays.
    // Until that mode existed this key was accepted and ignored.
    if (auto it = values.find("display.refresh_rate"); it != values.end()) {
        dt_fps_blend::Set(Trim(it->second));
        g_ini_at_start.rate = dt_fps_blend::Setting();
    }
    if (auto value = ini_bool("display.letterbox")) SetCvarBool("present_letterbox", *value);
    if (auto value = ini_int("display.safe_area_x")) {
        SetCvarInt("present_safe_area_x", ClampInt(*value, 0, 100));
    }
    if (auto value = ini_int("display.safe_area_y")) {
        SetCvarInt("present_safe_area_y", ClampInt(*value, 0, 100));
    }

    // One key, both renderers. The native renderer takes it directly (it sizes
    // its frame target from it, and steps down by itself if the device cannot
    // make one that large); the Xenos plugin has a cvar of its own for the same
    // idea, set as before for a --gpu_plugin=xenos run.
    if (auto it = values.find("graphics.internal_resolution_scale"); it != values.end()) {
        // `window`: the native renderer draws the game at the window's own size
        // and follows it (scale 0 inside). The Xenos plugin has no such mode
        // and stays at 1.
        if (const std::string text = Trim(it->second);
            text == "window" || text == "Window" || text == "WINDOW") {
            dt_plume::SetInternalResolutionScale(0);
            g_ini_at_start.scale = 0;
        } else if (auto value = ParseInt(it->second)) {
            const int32_t scale = ClampInt(*value, 1, 8);
            const int32_t drawn = std::min(scale, 6);   // the most the native renderer draws
            dt_plume::SetInternalResolutionScale(uint32_t(drawn));
            SetGpuPluginCvar("internal_resolution_scale", it->second, "resolution_scale",
                             std::to_string(scale), scale == 1);
            g_ini_at_start.scale = drawn;
        } else if (!text.empty()) {
            NoteBadIniValue("graphics.internal_resolution_scale", text, "a whole number, or window");
        }
    }
    // Native renderer only: the emulated one always does what the game asks for.
    if (auto it = values.find("graphics.antialiasing"); it != values.end()) {
        std::string text = Lower(Trim(it->second));
        if (text.size() == 2 && text[1] == 'x') text.pop_back();   // "4x"
        if (text == "off" || text == "none" || text == "0" || text == "1") text = "off";
        if (text == "off" || text == "2" || text == "4" || text == "8") {
            g_ini_at_start.antialiasing = text;
            dt_plume::SetAntialiasing(text == "off" ? 1u : uint32_t(text[0] - '0'));
        } else if (!text.empty()) {
            NoteBadIniValue("graphics.antialiasing", it->second, "off, 2, 4 or 8");
        }
    }
    // The game's display mode and the frame target are sized from this once, at start.
    if (auto it = values.find("graphics.aspect_ratio"); it != values.end()) {
        dt_aspect::SetFromIni(Trim(it->second));
        if (std::string text = Trim(it->second); !text.empty()) g_ini_at_start.aspect = text;
    }
    if (auto it = values.find("graphics.hud_position"); it != values.end()) {
        // "edge" is read too; anything else is centre.
        const std::string text = Lower(Trim(it->second));
        g_ini_at_start.hud = text == "edges" || text == "edge" ? "edges" : "centre";
        dt_aspect::SetHudPosition(g_ini_at_start.hud);
    }
    // DT_HUD_POSITION=edges (or centre): the same for one run, for tests.
    if (const char* v = std::getenv("DT_HUD_POSITION"); v && *v) {
        g_ini_at_start.hud = Lower(v) == "edges" ? "edges" : "centre";
        dt_aspect::SetHudPosition(g_ini_at_start.hud);
    }
    if (auto it = values.find("display.settings_text_size"); it != values.end()) {
        g_ini_at_start.text_size = SettingsTextSizeName(it->second);
    }
    // DT_SETTINGS_TEXT_SIZE=larger (or large, normal): the same for one run, for tests.
    if (const char* v = std::getenv("DT_SETTINGS_TEXT_SIZE"); v && *v) {
        g_ini_at_start.text_size = SettingsTextSizeName(v);
    }
    g_ini_picked = g_ini_at_start;
    if (auto value = ini_bool("graphics.gamma_ramp")) {
        dt_plume::SetGammaRamp(*value);
        g_ini_at_start.gamma_ramp = g_ini_picked.gamma_ramp = *value;
    }
    if (auto it = values.find("graphics.anisotropic_filtering"); it != values.end()) {
        const int32_t level = ParseAnisotropic(it->second);
        g_ini_at_start.anisotropic = g_ini_picked.anisotropic =
            level < 0 ? std::string("app") : level == 0 ? std::string("off") : std::to_string(1 << (level - 1));
        // The native renderer takes it directly, as 2..16 (the emulated one's
        // cvar counts 1 = 1:1 .. 5 = 16:1; 1:1 is none).
        dt_plume::SetAnisotropicFiltering(level <= 1 ? level : 1 << (level - 1));
        SetGpuPluginCvar("anisotropic_filtering", it->second, "anisotropic_override",
                         std::to_string(level), level == -1);
    }
    ini_word("graphics.upscaler", "present_effect", true);
    if (auto value = ini_double("graphics.cas_sharpness")) {
        SetCvarDouble("present_cas_additional_sharpness", std::clamp(*value, 0.0, 1.0));
    }
    ini_word("graphics.fsr_quality", "present_fsr_quality_mode", true);
    if (auto value = ini_bool("graphics.dither")) SetCvarBool("present_dither", *value);

    // [Network]: play on the home network (dt_lan.cpp). An address outside the home is
    // refused by the SDK, with a line in the log.
    if (auto value = ini_bool("network.lan")) SetCvarBool("net_lan", *value);
    if (const std::string* text = ini_value("network.lan_name")) SetCvar("net_lan_name", Trim(*text));
    if (const std::string* text = ini_value("network.lan_address")) SetCvar("net_lan_address", Lower(Trim(*text)));
    if (const std::string* text = ini_value("network.lan_peer")) SetCvar("net_lan_peers", Trim(*text));
    if (auto value = ini_int("network.lan_port_offset")) SetCvarInt("net_lan_port_offset", ClampInt(*value, 0, 60000));

    // [Wheel]: the SDK's steering-wheel settings (thirdparty/rexglue-sdk,
    // src/input/sdl/sdl_wheel.cpp) under plain names.
    if (auto value = ini_bool("wheel.enabled")) SetCvarBool("wheel", *value);
    if (auto value = ini_int("wheel.rotation")) SetCvarInt("wheel_rotation", ClampInt(*value, 90, 1440));
    if (auto value = ini_bool("wheel.log")) SetCvarBool("wheel_log", *value);
    if (auto value = ini_bool("wheel.force_feedback")) SetCvarBool("wheel_force_feedback", *value);
    if (auto value = ini_int("wheel.force_feedback_strength")) {
        SetCvarInt("wheel_force_feedback_strength", ClampInt(*value, 0, 400));
    }
    if (auto value = ini_bool("wheel.force_feedback_flip_push")) SetCvarBool("wheel_force_feedback_flip_push", *value);
    if (auto value = ini_int("wheel.force_feedback_centring")) {
        SetCvarInt("wheel_force_feedback_centring", ClampInt(*value, 0, 200));
    }
    if (auto value = ini_int("wheel.force_feedback_dead_zone")) {
        SetCvarInt("wheel_force_feedback_dead_zone", ClampInt(*value, 0, 25));
    }
    if (auto value = ini_bool("wheel.force_feedback_light_steering")) SetCvarBool("wheel_force_feedback_light_steering", *value);
    // Retired on 2026-12-14: the push's default direction was turned around (a
    // Thrustmaster T300RS needed `true`), so the old key is read and ignored: a
    // file with `true` gets the push it had, one with `false` the corrected one.
    // Said once at start (OnPreSetup); "Save to config" renames the line.
    if (auto it = values.find("wheel.force_feedback_reverse"); it != values.end()) {
        g_ini_retired_reverse = Trim(it->second);
    }
    // [Controller]: the pad's stick as steering (src/dt_stick.cpp).
    for (const auto& [key, cvar] : {std::pair{"controller.stick_dead_zone", "stick_dead_zone"},
                                    std::pair{"controller.stick_response", "stick_response"},
                                    std::pair{"controller.stick_speed", "stick_speed"}}) {
        if (auto it = values.find(key); it != values.end()) {
            // (An empty value is one too: `steering_axis =` is auto.)
            if (!rex::cvar::SetFlagByName(cvar, Trim(it->second)) && rex::cvar::GetFlagInfo(cvar) != nullptr) {
                NoteBadIniValue(key, it->second, "not one of this setting's values");
            }
        }
    }
    for (const auto& [key, cvar] : {std::pair{"wheel.device", "wheel_device"},
                                    std::pair{"wheel.steering_axis", "wheel_steering_axis"},
                                    std::pair{"wheel.accelerator_axis", "wheel_accelerator_axis"},
                                    std::pair{"wheel.brake_axis", "wheel_brake_axis"},
                                    std::pair{"wheel.buttons", "wheel_buttons"}}) {
        if (auto it = values.find(key); it != values.end()) {
            // (An empty value is one too: `steering_axis =` is auto.)
            if (!rex::cvar::SetFlagByName(cvar, Trim(it->second)) && rex::cvar::GetFlagInfo(cvar) != nullptr) {
                NoteBadIniValue(key, it->second, "not one of this setting's values");
            }
        }
    }

    if (auto it = values.find("storage.cache_path"); it != values.end()) {
        if (auto path = ResolveIniPath(exe_dir, "cache_path", it->second); !path.empty()) {
            paths.cache_root = path;
        }
    }
    if (auto it = values.find("storage.user_data_path"); it != values.end()) {
        if (auto path = ResolveIniPath(exe_dir, "user_data_path", it->second); !path.empty()) {
            paths.user_data_root = path;
        }
    }
    if (auto it = values.find("storage.game_path"); it != values.end()) {
        // UTF-8 (the set-up window writes it), so not through ResolveIniPath's narrow string.
        if (const std::string text = Trim(it->second); !text.empty()) {
            const std::filesystem::path path = rex::to_path(text);
            g_ini_game_path = path.is_absolute() ? path : exe_dir / path;
        }
    }

    // [Audio]: the music folder's songs (dt_music.cpp).
    if (auto value = ini_bool("audio.custom_music")) SetCvarBool("custom_music", *value);
    ini_word("audio.course_songs", "course_songs", true);

    if (auto value = ini_bool("diagnostics.debug_overlay")) settings.debug_overlay = *value;
    if (auto value = ini_bool("diagnostics.stick_log")) SetCvarBool("stick_log", *value);
    ini_word("diagnostics.log_level", "log_level", true);
    if (auto value = ini_int("diagnostics.log_max_files")) SetCvarInt("log_max_files", ClampInt(*value, 1, 50));
    if (auto value = ini_int("diagnostics.log_max_file_size_mb")) {
        SetCvarInt("log_max_file_size_mb", ClampInt(*value, 1, 256));
    }

    return settings;
}

// Settings-overlay "Save to config". The SDK's own SaveConfig rewrites the
// whole file as flat `cvar = value` lines, which erased every [Section] of the
// hand-edited ini, and the flat names are not the ones LoadDaytonaIni reads.
// This writes each ini-backed setting back into its own [Section] key (comments
// and everything else in the file kept), and any other changed cvar as a flat
// line above the first section, which the SDK's LoadConfig reads at startup.
struct IniBinding {
    const char* section;   // lower case, as ReadIni keys it
    const char* key;
    const char* cvar;
    const char* cvar2;     // the height of the two WxH settings
};
constexpr IniBinding kIniBindings[] = {
    {"display", "resolution", "window_width", "window_height"},
    {"display", "game_resolution", "video_mode_width", "video_mode_height"},
    {"display", "fullscreen", "fullscreen", nullptr},
    {"display", "startup_hint", "show_startup_hints", nullptr},
    {"display", "menu_pauses_game", "menu_pauses_game", nullptr},
    {"display", "monitor", "monitor", nullptr},
    {"display", "vsync", "vsync", nullptr},
    {"display", "letterbox", "present_letterbox", nullptr},
    {"display", "safe_area_x", "present_safe_area_x", nullptr},
    {"display", "safe_area_y", "present_safe_area_y", nullptr},
    {"graphics", "internal_resolution_scale", "resolution_scale", nullptr},
    {"graphics", "anisotropic_filtering", "anisotropic_override", nullptr},
    {"graphics", "upscaler", "present_effect", nullptr},
    {"graphics", "cas_sharpness", "present_cas_additional_sharpness", nullptr},
    {"graphics", "fsr_quality", "present_fsr_quality_mode", nullptr},
    {"graphics", "dither", "present_dither", nullptr},
    {"wheel", "enabled", "wheel", nullptr},
    {"wheel", "rotation", "wheel_rotation", nullptr},
    {"wheel", "force_feedback", "wheel_force_feedback", nullptr},
    {"wheel", "force_feedback_strength", "wheel_force_feedback_strength", nullptr},
    {"wheel", "force_feedback_flip_push", "wheel_force_feedback_flip_push", nullptr},
    {"wheel", "force_feedback_centring", "wheel_force_feedback_centring", nullptr},
    {"wheel", "force_feedback_dead_zone", "wheel_force_feedback_dead_zone", nullptr},
    {"wheel", "force_feedback_light_steering", "wheel_force_feedback_light_steering", nullptr},
    {"wheel", "steering_axis", "wheel_steering_axis", nullptr},
    {"controller", "stick_dead_zone", "stick_dead_zone", nullptr},
    {"controller", "stick_response", "stick_response", nullptr},
    {"controller", "stick_speed", "stick_speed", nullptr},
    {"wheel", "accelerator_axis", "wheel_accelerator_axis", nullptr},
    {"wheel", "brake_axis", "wheel_brake_axis", nullptr},
    {"wheel", "buttons", "wheel_buttons", nullptr},
    {"wheel", "device", "wheel_device", nullptr},
    {"wheel", "log", "wheel_log", nullptr},
    {"network", "lan", "net_lan", nullptr},
    {"network", "lan_name", "net_lan_name", nullptr},
    {"network", "lan_address", "net_lan_address", nullptr},
    {"network", "lan_peer", "net_lan_peers", nullptr},
    {"network", "lan_port_offset", "net_lan_port_offset", nullptr},
    {"audio", "custom_music", "custom_music", nullptr},
    {"audio", "course_songs", "course_songs", nullptr},
    {"diagnostics", "log_level", "log_level", nullptr},
    {"diagnostics", "stick_log", "stick_log", nullptr},
    {"diagnostics", "log_max_files", "log_max_files", nullptr},
    {"diagnostics", "log_max_file_size_mb", "log_max_file_size_mb", nullptr},
};

// The ini text for a binding's current cvar value; nullopt when the cvar is not
// registered in this run (a plugin's cvar) or has no usable value, in which
// case that ini line is left exactly as it is.
std::optional<std::string> IniValueFromCvars(const IniBinding& b) {
    if (rex::cvar::GetFlagInfo(b.cvar) == nullptr) return std::nullopt;
    const std::string value = rex::cvar::GetFlagByName(b.cvar);
    if (b.cvar2 != nullptr) {
        if (rex::cvar::GetFlagInfo(b.cvar2) == nullptr) return std::nullopt;
        const std::string second = rex::cvar::GetFlagByName(b.cvar2);
        if (value.empty() || value == "0" || second.empty() || second == "0") return std::nullopt;
        return value + "x" + second;
    }
    if (std::string_view(b.key) == "anisotropic_filtering") {
        static constexpr const char* kNames[] = {"off", "1", "2", "4", "8", "16"};
        const auto level = ParseInt(value);
        if (!level) return std::nullopt;
        if (*level < 0) return std::string("app");
        if (*level > 5) return std::nullopt;
        return std::string(kNames[*level]);
    }
    if (value.empty()) {
        // A [Wheel] setting that was cleared has to be written, or the old line stays in
        // the file and comes back at the next start: empty means auto for the axes and the
        // buttons, and "no name" for the device.
        if (std::string_view(b.section) == "wheel") {
            const std::string_view key(b.key);
            if (key == "device") return std::string();
            if (key == "steering_axis" || key == "accelerator_axis" || key == "brake_axis" || key == "buttons") {
                return std::string("auto");
            }
        }
        return std::nullopt;
    }
    return value;
}

// The line the port puts above the settings it keeps at the top of the file.
constexpr const char* kFlatMarker = "# Changed in the in-game settings overlay (read at startup)";

// Every setting's value when the game started (TakeCvarBaseline, at the end of
// start-up): what the file, the command line and the environment made of it.
// "Save to config" keeps a setting that has no [Section] key of its own only when
// it has been changed since, or when the file already had its line. Until
// 2026-12-17 every setting that differed from its default was written, so a
// one-off switch of one start (--daytona_setup, --update, a tester's
// --gpu_plugin=xenos) went into daytona.ini with the next save and came back at
// every start after it.
std::map<std::string, std::string> g_cvar_baseline;
bool g_cvar_baseline_taken = false;

void TakeCvarBaseline() {
    g_cvar_baseline.clear();
    for (const std::string& name : rex::cvar::ListFlags()) {
        g_cvar_baseline[name] = rex::cvar::GetFlagByName(name);
    }
    g_cvar_baseline_taken = true;
}

// False when the file could not be read or written, with the reason in `why`.
bool SaveDaytonaIni(const std::filesystem::path& path, std::string* why = nullptr) {
    std::lock_guard<std::mutex> file_lock(pmenu::rexglue::IniFileMutex());
    std::vector<std::string> lines;
    bool crlf = false;
    bool exists = false;
    if (std::string reason; !ReadIniLines(path, lines, crlf, exists, &reason)) {
        REXLOG_ERROR("daytona.ini: settings NOT saved to {}: {}", rex::path_to_utf8(path), reason);
        if (why != nullptr) *why = std::move(reason);
        return false;
    }

    // "section.key" -> text to write; erased as the file is walked, so what is
    // left at the end is a setting the file did not have yet.
    std::map<std::string, std::string> wanted;
    std::set<std::string> bound_cvars;
    for (const IniBinding& b : kIniBindings) {
        bound_cvars.insert(b.cvar);
        if (b.cvar2 != nullptr) bound_cvars.insert(b.cvar2);
        if (auto value = IniValueFromCvars(b)) {
            wanted[std::string(b.section) + "." + b.key] = std::move(*value);
        }
    }
    // The overlay's picks that have no cvar behind them (NativeIniSettings), and
    // whether each differs from the shipped default (a file that lacks the key
    // gets it only then).
    std::map<std::string, bool> picked_changed;
    wanted["graphics.aspect_ratio"] = g_ini_picked.aspect;
    picked_changed["graphics.aspect_ratio"] = g_ini_picked.aspect != "16:9";
    wanted["graphics.antialiasing"] = g_ini_picked.antialiasing;
    picked_changed["graphics.antialiasing"] = g_ini_picked.antialiasing != "off";
    wanted["graphics.hud_position"] = g_ini_picked.hud;
    picked_changed["graphics.hud_position"] = g_ini_picked.hud != "centre";
    wanted["display.refresh_rate"] = g_ini_picked.rate;
    picked_changed["display.refresh_rate"] = g_ini_picked.rate != "60";
    wanted["display.settings_text_size"] = g_ini_picked.text_size;
    picked_changed["display.settings_text_size"] = g_ini_picked.text_size != "normal";
    if (rex::cvar::GetFlagInfo("resolution_scale") == nullptr || dt_plume::Enabled()) {
        wanted["graphics.internal_resolution_scale"] =
            g_ini_picked.scale == 0 ? std::string("window") : std::to_string(g_ini_picked.scale);
        picked_changed["graphics.internal_resolution_scale"] = g_ini_picked.scale != 1;
    }

    std::vector<std::string> out;
    std::string section;
    size_t first_section = std::string::npos;
    bool drop_blank = false;
    bool flip_push_renamed = false;   // the retired force_feedback_reverse line became it
    std::map<std::string, std::string> flat_in_file;   // setting -> its line above the sections
    for (const std::string& raw : lines) {
        const std::string text = Trim(raw);
        if (text == kFlatMarker) {   // the flat block of an earlier save, regenerated below
            drop_blank = true;
            continue;
        }
        if (drop_blank && text.empty()) {
            drop_blank = false;
            continue;
        }
        const bool in_flat_block = drop_blank;
        drop_blank = false;
        if (text.size() >= 2 && text.front() == '[' && text.back() == ']') {
            section = Lower(Trim(std::string_view(text).substr(1, text.size() - 2)));
            if (first_section == std::string::npos) first_section = out.size();
            out.push_back(raw);
            continue;
        }
        const size_t eq = raw.find('=');
        const bool is_setting = !text.empty() && text.front() != '#' && text.front() != ';' &&
                                eq != std::string::npos;
        if (is_setting && section.empty()) {
            drop_blank = in_flat_block;   // a blank line closing that block goes too
            flat_in_file[Trim(raw.substr(0, eq))] = raw;
            continue;   // a flat cvar line from an earlier save: regenerated below
        }
        if (is_setting) {
            const std::string id = section + "." + Lower(Trim(raw.substr(0, eq)));
            // The retired key (LoadDaytonaIni) becomes its successor in the same place,
            // under the comment that described it; a second one is dropped.
            if (id == "wheel.force_feedback_reverse") {
                if (auto it = wanted.find("wheel.force_feedback_flip_push"); it != wanted.end()) {
                    out.push_back("force_feedback_flip_push = " + it->second);
                    wanted.erase(it);
                    flip_push_renamed = true;
                }
                continue;
            }
            if (id == "wheel.force_feedback_flip_push" && flip_push_renamed) continue;   // written above
            if (auto it = wanted.find(id); it != wanted.end()) {
                const size_t comment = raw.find_first_of("#;", eq + 1);
                // (An empty value is "key =", as a new file has it: no space left behind.)
                std::string line = raw.substr(0, eq + 1) + (it->second.empty() ? "" : " " + it->second);
                if (comment != std::string::npos) line += "  " + raw.substr(comment);
                out.push_back(std::move(line));
                wanted.erase(it);
                continue;
            }
        }
        out.push_back(raw);
    }

    // Every other setting that the file already kept, or that was changed in
    // this run (g_cvar_baseline), goes above the first section.
    std::vector<std::string> flat;
    std::set<std::string> flat_written;
    const auto never_kept = [](const std::string& name, const rex::cvar::FlagEntry& info) {
        // The port's own start-up switches (--daytona_setup, --update, --prepare,
        // --data_root, ...) and the SDK's commands are for one start only.
        if (info.category == "Daytona" || info.type == rex::cvar::FlagType::Command) return true;
        // Where this run keeps its files comes from the command line every time.
        if (name == "data_root" || (name == "log_file" && g_log_file_from_data_root)) return true;
        // Set by DT_WHEEL_PROBE for the run, never a setting to keep.
        if (name == "wheel_dry_run") return true;
        // The frame-rate mode sets this for itself from [Display] refresh_rate; kept in the file
        // on its own it would be a faster vblank with nothing holding the game's speed.
        return name == "plume_vblank_hz";
    };
    for (const std::string& name : rex::cvar::ListModifiedFlags()) {
        if (bound_cvars.count(name) != 0) continue;
        if (const rex::cvar::FlagEntry* info = rex::cvar::GetFlagInfo(name);
            info == nullptr || never_kept(name, *info)) {
            continue;
        }
        const std::string now = rex::cvar::GetFlagByName(name);
        const auto in_file = flat_in_file.find(name);
        if (g_cvar_baseline_taken) {
            const auto base = g_cvar_baseline.find(name);
            const bool changed_here = base == g_cvar_baseline.end() || base->second != now;
            if (!changed_here) {
                // As it started: the file's own line stays as it is (the value may be
                // the command line's for this run), and without one nothing is kept.
                if (in_file != flat_in_file.end()) {
                    flat.push_back(in_file->second);
                    flat_written.insert(name);
                }
                continue;
            }
        }
        flat.push_back(name + " = " + now);
        flat_written.insert(name);
    }
    // A line of the file for a setting this run does not have (a plugin's), or one
    // that is at its default only because this run's command line said so, stays.
    for (const auto& [name, raw] : flat_in_file) {
        if (flat_written.count(name) != 0 || bound_cvars.count(name) != 0) continue;
        const rex::cvar::FlagEntry* info = rex::cvar::GetFlagInfo(name);
        if (info != nullptr && never_kept(name, *info)) {
            continue;   // a start-up switch an earlier version saved by mistake: dropped
        }
        // (No start value on record, a setting that appeared later: nothing says the
        // player changed it, so its line stays.)
        const auto base = g_cvar_baseline.find(name);
        const bool unchanged = info == nullptr || !g_cvar_baseline_taken || base == g_cvar_baseline.end() ||
                               base->second == rex::cvar::GetFlagByName(name);
        if (unchanged) flat.push_back(raw);
    }
    if (!flat.empty()) {
        flat.insert(flat.begin(), kFlatMarker);
        flat.push_back("");
    }
    out.insert(out.begin() + (first_section == std::string::npos ? out.size() : first_section),
               flat.begin(), flat.end());

    // Settings the file lacked: added only if they are not at their default,
    // after the last setting of their section (a new section at the end of the
    // file when it has none).
    const auto last_line_of = [&out](const std::string& wanted_section) {
        size_t last = std::string::npos;
        std::string current;
        for (size_t i = 0; i < out.size(); ++i) {
            const std::string text = Trim(out[i]);
            if (text.size() >= 2 && text.front() == '[' && text.back() == ']') {
                current = Lower(Trim(std::string_view(text).substr(1, text.size() - 2)));
                if (current == wanted_section) last = i;
            } else if (current == wanted_section && !text.empty() && text.front() != '#' &&
                       text.front() != ';' && text.find('=') != std::string::npos) {
                last = i;
            }
        }
        return last;
    };
    for (const auto& [id, value] : wanted) {
        const size_t dot = id.find('.');
        const std::string sec = id.substr(0, dot);
        const std::string key = id.substr(dot + 1);
        bool changed = false;
        for (const IniBinding& b : kIniBindings) {
            if (sec == b.section && key == b.key && rex::cvar::HasNonDefaultValue(b.cvar)) {
                changed = true;
            }
        }
        if (auto it = picked_changed.find(id); it != picked_changed.end()) changed = it->second;
        if (!changed) continue;
        if (const size_t at = last_line_of(sec); at != std::string::npos) {
            out.insert(out.begin() + static_cast<std::ptrdiff_t>(at) + 1, key + " = " + value);
            continue;
        }
        out.push_back("");
        // The names are kept in lower case here; a new section is written as
        // the shipped file spells them ([Controller], [Wheel]).
        std::string title = sec;
        if (!title.empty() && title[0] >= 'a' && title[0] <= 'z') title[0] = static_cast<char>(title[0] - 'a' + 'A');
        out.push_back("[" + title + "]");
        out.push_back(key + " = " + value);
    }

    std::string reason;
    if (!ReplaceTextFile(path, out, crlf, &reason)) {
        REXLOG_ERROR("daytona.ini: settings NOT saved to {}: {}", rex::path_to_utf8(path), reason);
        if (why != nullptr) *why = std::move(reason);
        return false;
    }
    REXLOG_WARN("daytona.ini: settings saved to {}", rex::path_to_utf8(path));
    return true;
}

// Writes ONE key of daytona.ini and leaves every other line as it is: for a
// setting the player changes outside the overlay (F11), where "Save to config"
// would also keep whatever else differs in this run. The key's line is rewritten
// in place with its trailing comment; a file without the key gets it after the
// last setting of its section, or in a new section at the end.
void SaveDaytonaIniKey(const std::filesystem::path& path, std::string_view wanted_section,
                       std::string_view wanted_key, const std::string& value) {
    std::lock_guard<std::mutex> file_lock(pmenu::rexglue::IniFileMutex());
    std::vector<std::string> lines;
    bool crlf = false;
    bool exists = false;
    if (std::string why; !ReadIniLines(path, lines, crlf, exists, &why)) {
        REXLOG_ERROR("daytona.ini: [{}] {} = {} NOT saved to {}: {}", wanted_section, wanted_key, value,
                     rex::path_to_utf8(path), why);
        return;
    }
    if (!exists) return;   // no daytona.ini to keep it in
    std::string section;
    size_t last_in_section = std::string::npos;
    bool written = false;
    for (size_t i = 0; i < lines.size() && !written; ++i) {
        const std::string& raw = lines[i];
        const std::string text = Trim(raw);
        if (text.size() >= 2 && text.front() == '[' && text.back() == ']') {
            section = Lower(Trim(std::string_view(text).substr(1, text.size() - 2)));
            if (section == wanted_section) last_in_section = i;
            continue;
        }
        const size_t eq = raw.find('=');
        if (section != wanted_section || text.empty() || text.front() == '#' ||
            text.front() == ';' || eq == std::string::npos) {
            continue;
        }
        last_in_section = i;
        if (Lower(Trim(raw.substr(0, eq))) != wanted_key) continue;
        const size_t comment = raw.find_first_of("#;", eq + 1);
        std::string line = raw.substr(0, eq + 1) + " " + value;
        if (comment != std::string::npos) line += "  " + raw.substr(comment);
        if (line == raw) return;   // already says so
        lines[i] = std::move(line);
        written = true;
    }
    if (!written) {
        const std::string line = std::string(wanted_key) + " = " + value;
        if (last_in_section != std::string::npos) {
            lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(last_in_section) + 1, line);
        } else {
            lines.push_back("");
            lines.push_back("[" + std::string(wanted_section) + "]");
            lines.push_back(line);
        }
    }
    std::string reason;
    if (!ReplaceTextFile(path, lines, crlf, &reason)) {
        REXLOG_ERROR("daytona.ini: [{}] {} = {} NOT saved to {}: {}", wanted_section, wanted_key, value,
                     rex::path_to_utf8(path), reason);
        return;
    }
    REXLOG_WARN("daytona.ini: [{}] {} = {} saved to {}", wanted_section, wanted_key, value,
                rex::path_to_utf8(path));
}

// The F4 overlay, tidied for a player (2026-12-07).
//
// The simple view listed every cvar of the SDK's Audio, Input and UI/Window
// categories by its raw name. Here: which of them wait behind "Show advanced
// settings", which are not listed at all, plain labels for the ones left, and
// this port's own rows in the Display section.

// Not listed in either view. resolution: the SDK's preset row sets the GAME's
// video mode along with the window, and the game's must stay 1280x720; the
// Window size row below sets the window alone.
bool OverlayHidesCvar(std::string_view name) {
    // plume_vblank_hz belongs to the frame-rate mode (the "Frame rate" row sets it safely).
    // wheel_force_feedback_reverse is retired (ignored; see LoadDaytonaIni).
    // wheel_dry_run is DT_WHEEL_PROBE's: ticked by hand with no wheel it makes player 1 a
    // wheel nobody is holding, and the car cannot be driven.
    // log_test_*: the SDK's switches for testing its background log writer.
    // physical_alloc_slack: the SDK's room after physical allocations, for another title (Sega
    // Rally); this game does not need it, so it stays at 0 (off).
    return name == "resolution" || name == "plume_vblank_hz" || name == "wheel_force_feedback_reverse" ||
           name == "wheel_dry_run" || name == "log_test_write_delay_ms" ||
           name == "log_test_error_after_lines" || name == "physical_alloc_slack";
}

// Still there with "Show advanced settings" on. The window rows repeat the
// Display section; overlay_scale does nothing while the overlay has its own
// font; the rest are plumbing a player has no reason to touch.
bool OverlayCvarIsAdvanced(std::string_view name) {
    static constexpr std::string_view kAdvanced[] = {
        "audio_maxqframes", "audio_pace_callbacks", "ffmpeg_verbose", "input_backend", "guide_button",
        "log_async",
        "mnk_user_index",   "mnk_sensitivity",   "mnk_mouse_capture", "hid_mappings_file",
        "window_width",     "window_height",     "fullscreen",    "overlay_scale",
        "wheel_device",     "wheel_steering_axis", "wheel_accelerator_axis", "wheel_brake_axis",
        "wheel_buttons",    "wheel_log",         "stick_log",     "course_songs",
    };
    return std::find(std::begin(kAdvanced), std::end(kAdvanced), name) != std::end(kAdvanced);
}

std::string_view OverlayCvarLabel(std::string_view name) {
    if (name == "audio_mute") return "Mute audio";
    if (name == "custom_music") return "Your own music (music folder; at the next start)";
    if (name == "mnk_mode") return "Keyboard as a controller";
    if (name == "mnk_stick_ramp_ms") return "Steering key ramp (ms)";
    if (name == "stick_dead_zone") return "Stick dead zone (%)";
    if (name == "stick_response") return "Stick steering response";
    if (name == "stick_speed") return "Stick steering speed";
    if (name == "stick_log") return "Stick log";
    if (name == "show_startup_hints") return "Key hints at start";
    if (name == "menu_pauses_game") return "Pause the game behind this menu";
    if (name == "wheel_log") return "Wheel log";
    if (name == "monitor") return "Monitor";
    if (name == "wheel") return "Steering wheel";
    if (name == "wheel_rotation") return "Wheel rotation (degrees)";
    if (name == "wheel_force_feedback") return "Wheel force feedback";
    if (name == "wheel_force_feedback_strength") return "Force feedback strength (%)";
    if (name == "wheel_force_feedback_flip_push") return "Turn collision push around";
    if (name == "wheel_force_feedback_centring") return "Centring spring strength (%)";
    if (name == "wheel_force_feedback_dead_zone") return "Centre dead zone (%)";
    if (name == "wheel_force_feedback_light_steering") return "Light steering while driving";
    return {};
}

// The key rows mark a key that two binds hold. This port's own layout puts Up
// and Down on two controls each, on purpose (SetKeyboardDefaults): the
// accelerator and the stick's up, the brake and the stick's down. A race reads
// the triggers and the menus read the stick, so those two pairs never clash;
// every other pair is still marked, and refused while rebinding.
bool OverlayKeybindsMayShare(std::string_view a, std::string_view b) {
    const auto is_pair = [&](std::string_view x, std::string_view y) {
        return (a == x && b == y) || (a == y && b == x);
    };
    return is_pair("keybind_lstick_up", "keybind_right_trigger") ||
           is_pair("keybind_lstick_down", "keybind_left_trigger");
}

// Display-section rows: the window's size, and under the native renderer the
// picture's shape and how sharply the game is drawn. Called inside the
// section's two-column table. All three are read when the game starts.
void DrawOverlayDisplayRows() {
    const auto row = [](const char* label, const char* tip) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(label);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
        ImGui::TableNextColumn();
        ImGui::SetNextItemWidth(-FLT_MIN);
    };
    const auto restart_note = [](bool changed) {
        if (changed) ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.3f, 1.0f), "restart to apply");
    };

    {
        static constexpr const char* kSizes[] = {"1280x720",  "1600x900",  "1920x1080", "2560x1080",
                                                 "2560x1440", "3440x1440", "3840x2160"};
        const std::string w = rex::cvar::GetFlagByName("window_width");
        const std::string h = rex::cvar::GetFlagByName("window_height");
        const bool unset = w.empty() || w == "0" || h.empty() || h == "0";
        const std::string current = unset ? std::string("(default)") : w + "x" + h;
        row("Window size", "The window's size when the game starts\n[Requires restart to take effect]");
        if (ImGui::BeginCombo("##dt_window_size", current.c_str())) {
            bool listed = false;
            for (const char* size : kSizes) {
                const bool selected = current == size;
                listed = listed || selected;
                if (ImGui::Selectable(size, selected)) {
                    const std::string text(size);
                    const size_t x = text.find('x');
                    rex::cvar::SetFlagByName("window_width", text.substr(0, x));
                    rex::cvar::SetFlagByName("window_height", text.substr(x + 1));
                }
                if (selected) ImGui::SetItemDefaultFocus();
            }
            if (!listed) ImGui::Selectable(current.c_str(), true);   // a size typed into the ini
            ImGui::EndCombo();
        }
    }

    {
        // Takes effect at once (PickSettingsFont reads the pick every frame).
        static constexpr std::pair<const char*, const char*> kSizes[] = {
            {"normal", "Normal"}, {"large", "Large"}, {"larger", "Larger"}};
        const auto label = [](const std::string& value) {
            for (const auto& [name, text] : kSizes) {
                if (value == name) return text;
            }
            return kSizes[0].second;
        };
        row("Settings text size",
            "The size of the text in these settings. It also grows by itself when the\n"
            "window is shown smaller than it is (a 1920x1080 window on a Steam Deck's\n"
            "own screen), and it stops growing where the settings would no longer fit\n"
            "in the window. Takes effect at once.");
        if (ImGui::BeginCombo("##dt_text_size", label(g_ini_picked.text_size))) {
            for (const auto& [name, text] : kSizes) {
                const bool selected = g_ini_picked.text_size == name;
                if (ImGui::Selectable(text, selected)) g_ini_picked.text_size = name;
                if (selected) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
    }

    if (!g_native_renderer) return;

    {
        // Takes effect at once, so the two can be compared while driving.
        const int display_hz = dt_fps_blend::DisplayRate();
        const std::string match = display_hz > 0
                                      ? "Match the display (" + std::to_string(display_hz) + " Hz)"
                                      : std::string("Match the display");
        const auto label = [&](const std::string& rate) {
            if (rate == "60") return std::string("60 (as on the console)");
            if (rate == "display") return match;
            return rate + " pictures a second";
        };
        row("Frame rate",
            "How many pictures a second are drawn. The game always runs at its normal\n"
            "speed, 60 steps a second; a higher setting adds pictures in between, with\n"
            "the scene moved part of the way from one step to the next. The HUD still\n"
            "moves 60 times a second. Takes effect at once.");
        if (ImGui::BeginCombo("##dt_rate", label(g_ini_picked.rate).c_str())) {
            bool listed = false;
            for (const char* rate : {"60", "display"}) {
                const bool selected = g_ini_picked.rate == rate;
                listed = listed || selected;
                if (ImGui::Selectable(label(rate).c_str(), selected)) {
                    g_ini_picked.rate = rate;
                    dt_fps_blend::Set(rate);
                }
                if (selected) ImGui::SetItemDefaultFocus();
            }
            if (!listed) ImGui::Selectable(label(g_ini_picked.rate).c_str(), true);   // a number typed into the ini
            ImGui::EndCombo();
        }
        if (g_ini_picked.rate == "display" && display_hz > 0 && dt_fps_blend::Rate() == 60) {
            ImGui::TextDisabled("this display shows 60, so nothing is added");
        }
    }

    {
        static constexpr const char* kShapes[] = {"16:9", "auto", "16:10", "21:9", "32:9"};
        row("Aspect ratio",
            "The picture's shape. 16:9 is the console's. auto takes the shape of the\n"
            "window (the monitor's when fullscreen) and follows it when the window is\n"
            "resized. A wider shape shows more of the track to the sides, 16:10 (a\n"
            "Steam Deck's screen) more above and below; nothing is stretched. Takes\n"
            "effect at once.");
        if (ImGui::BeginCombo("##dt_aspect", g_ini_picked.aspect.c_str())) {
            bool listed = false;
            for (const char* shape : kShapes) {
                const bool selected = g_ini_picked.aspect == shape;
                listed = listed || selected;
                if (ImGui::Selectable(shape, selected)) {
                    g_ini_picked.aspect = shape;
                    dt_aspect::SetLive(shape);   // taken up at the game's next frame
                }
                if (selected) ImGui::SetItemDefaultFocus();
            }
            if (!listed) ImGui::Selectable(g_ini_picked.aspect.c_str(), true);   // 3440:1440, 2.37 ...
            ImGui::EndCombo();
        }
        (void)restart_note;   // the shape and the resolution both take effect at once now
    }

    {
        // Takes effect at once (it only moves things when the picture is wider than 16:9).
        static constexpr std::pair<const char*, const char*> kPlaces[] = {
            {"centre", "Centre (a 16:9 block in the middle)"}, {"edges", "Edges of the screen"}};
        const auto label = [](const std::string& value) {
            for (const auto& [name, text] : kPlaces) {
                if (value == name) return text;
            }
            return kPlaces[0].second;
        };
        row("HUD position",
            "Where the race HUD sits on a picture wider than 16:9. Centre keeps all of\n"
            "it in the middle, as on a 16:9 screen. Edges puts lap and lap times at the\n"
            "left edge of the screen and position, traffic radar and course map at the\n"
            "right edge; the timer, the rev counter and the speed stay in the middle.\n"
            "The menus are not changed. Takes effect at once.");
        if (ImGui::BeginCombo("##dt_hud_position", label(g_ini_picked.hud))) {
            for (const auto& [name, text] : kPlaces) {
                const bool selected = g_ini_picked.hud == name;
                if (ImGui::Selectable(text, selected)) {
                    g_ini_picked.hud = name;
                    dt_aspect::SetHudPosition(name);
                }
                if (selected) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        if (g_ini_picked.hud == "edges" && dt_aspect::Wanted() <= 0.0f) {
            ImGui::TextDisabled("the picture is 16:9, so nothing moves");
        }
    }

    {
        static constexpr const char* kScales[] = {"1x  (720p, as on the console)", "2x  (1440p)",
                                                  "3x  (2160p, 4K)", "4x  (2880p)",
                                                  "5x  (3600p)",     "6x  (4320p)"};
        // The emulated renderer (--gpu_plugin=xenos) has a cvar for this, read at its
        // start; the native renderer is told directly and takes a change at once.
        // `has_cvar` below means "the emulated renderer is the one running".
        const bool cvar_exists = rex::cvar::GetFlagInfo("resolution_scale") != nullptr;
        const bool has_cvar = cvar_exists && !dt_plume::Enabled();
        int scale = g_ini_picked.scale;
        if (has_cvar) {
            if (auto value = ParseInt(rex::cvar::GetFlagByName("resolution_scale"))) scale = *value;
        }
        const std::string other = std::to_string(scale) + "x";
        // The native renderer takes a change at once and can draw at the
        // window's own size; the emulated one (has_cvar) can do neither.
        static constexpr const char* kWindow = "Window size  (follows the window)";
        row("Internal resolution",
            has_cvar ? "How sharply the game is drawn: 720 lines times this, then scaled to the\n"
                       "window. Higher needs a faster graphics card.\n"
                       "[Requires restart to take effect]"
                     : "How sharply the game is drawn. Window size draws it at the window's own\n"
                       "size, pixel for pixel, and follows the window when it is resized or goes\n"
                       "fullscreen. The others are 720 lines times a number, then scaled to the\n"
                       "window. Higher needs a faster graphics card. Takes effect at once.");
        const char* shown = scale == 0 ? kWindow : scale >= 1 && scale <= 6 ? kScales[scale - 1] : other.c_str();
        if (ImGui::BeginCombo("##dt_scale", shown)) {
            if (!has_cvar) {
                if (ImGui::Selectable(kWindow, scale == 0)) {
                    g_ini_picked.scale = 0;
                    dt_plume::SetInternalResolutionScale(0);
                }
                if (scale == 0) ImGui::SetItemDefaultFocus();
            }
            for (int n = 1; n <= 6; ++n) {
                const bool selected = n == scale;
                if (ImGui::Selectable(kScales[n - 1], selected)) {
                    g_ini_picked.scale = n;
                    if (cvar_exists) rex::cvar::SetFlagByName("resolution_scale", std::to_string(n));
                    if (!has_cvar) dt_plume::SetInternalResolutionScale(uint32_t(n));
                }
                if (selected) ImGui::SetItemDefaultFocus();
            }
            if (scale > 6) ImGui::Selectable(other.c_str(), true);
            ImGui::EndCombo();
        }
        if (has_cvar) {
            restart_note(scale != g_ini_at_start.scale);
        } else {
            uint32_t frame_w = 0, frame_h = 0;
            dt_plume::FrameTargetSize(&frame_w, &frame_h);
            if (frame_w != 0) ImGui::TextDisabled("drawn at %u x %u", frame_w, frame_h);
        }
    }
}

class DaytonaDebugDialog : public rex::ui::ImGuiDialog {
public:
    explicit DaytonaDebugDialog(rex::ui::ImGuiDrawer* drawer) : ImGuiDialog(drawer) {}

protected:
    void OnDraw(ImGuiIO& io) override {
        auto snapshot = daytona_debug::GetSnapshot();
        UpdateVdSwapRate(snapshot, io.DeltaTime);

        ImGui::SetNextWindowPos(ImVec2(10.0f, 10.0f), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSize(ImVec2(260.0f, 80.0f), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowBgAlpha(0.55f);
        if (!ImGui::Begin("Daytona##perf", nullptr, ImGuiWindowFlags_NoResize)) {
            ImGui::End();
            return;
        }

        const float fps = io.Framerate;
        const float ms  = fps > 0.0f ? 1000.0f / fps : 0.0f;
        ImGui::Text("Host  %.1f fps  %.2f ms", fps, ms);
        ImGui::Text("Swap  %.1f fps  stage: %s",
                    vd_swap_rate_,
                    daytona_debug::StageName(snapshot.stage));

        ImGui::End();
    }

private:
    void UpdateVdSwapRate(const daytona_debug::Snapshot& snapshot, float delta_time) {
        rate_accumulator_ += std::max(delta_time, 0.0f);
        if (rate_accumulator_ < 0.25f) return;

        const uint32_t count = snapshot.hooks[static_cast<size_t>(daytona_debug::HookId::kD3DDeviceSwap)].count;
        vd_swap_rate_ = static_cast<float>(count - prev_vd_swap_count_) / rate_accumulator_;
        prev_vd_swap_count_ = count;
        rate_accumulator_ = 0.0f;
    }

    uint32_t prev_vd_swap_count_ = 0;
    float vd_swap_rate_ = 0.0f;
    float rate_accumulator_ = 0.0f;
};

// ── The overlay's font ───────────────────────────────────────────────────────
// The SDK's ImGui font is ProggyTiny at 10 px, a pixel font, and its settings
// dialog stretched it by overlay_scale (1.5) through a linear filter: soft at
// every size, and the same 15 px on a 720p window and on a 4K one. The overlay
// now draws with Roboto Medium (dt_overlay_font.h, a Latin subset embedded in
// the executable), baked at a ladder of pixel sizes and picked for the window's
// height each frame, so it is always drawn 1:1 at the size it was rasterised
// at and grows with the window. Same font, ladder and rule as futari_recomp's
// launcher and F4 overlay, which is where the sizes were tuned by eye.
//
// ProggyTiny stays the atlas's first (default) font: the debug overlay and
// anything else that is not the settings dialog still use it.
constexpr float kOverlayFontSizes[] = {15.0f, 18.0f, 22.0f, 27.0f, 33.0f, 40.0f, 50.0f};
ImFont* g_overlay_fonts[std::size(kOverlayFontSizes)] = {};
// More sizes for the new settings menu alone: its normal text (15 px in a 720-line window, 16 on a Steam Deck's 800, 23 at
// 1080, 30 at 1440, 45 at 2160) and its larger text in a 4K window. Everything else picks from the ladder. Only made when
// that menu is in use.
constexpr float kMenuFontSizes[] = {16.0f, 23.0f, 30.0f, 45.0f, 62.0f, 76.0f};
ImFont* g_menu_fonts[std::size(kMenuFontSizes)] = {};

void AddOverlayFonts(ImFontAtlas* atlas) {
    static const ImWchar kRanges[] = {0x0020, 0x00FF, 0x2013, 0x2014, 0x2018, 0x2019, 0x201C,
                                      0x201D, 0x2022, 0x2022, 0x2026, 0x2026, 0};
    const auto add = [atlas](float size) {
        ImFontConfig config;
        config.OversampleH = 2;
        config.OversampleV = 1;
        std::snprintf(config.Name, sizeof(config.Name), "Roboto Medium %.0fpx (overlay)", size);
        return atlas->AddFontFromMemoryCompressedTTF(dt_overlay_font_compressed_data,
                                                     int(dt_overlay_font_compressed_size), size, &config,
                                                     kRanges);
    };
    for (size_t i = 0; i < std::size(kOverlayFontSizes); ++i) g_overlay_fonts[i] = add(kOverlayFontSizes[i]);
    if (!g_new_settings_menu || !g_native_renderer) return;
    for (size_t i = 0; i < std::size(kMenuFontSizes); ++i) g_menu_fonts[i] = add(kMenuFontSizes[i]);
}

// ── The settings' text size ──────────────────────────────────────────────────
// The rule: 25.7 px wanted at 1080 lines -> the 22 px font; 34 at 1440 -> 33;
// 17 at 720 -> 15; 19 on a Steam Deck's 800 -> 18. The largest size that does
// not exceed the wish, and the smallest one when even that is too big. nullptr
// before the atlas is built, which keeps the SDK's stretched base font.
//
// It sizes the text for the WINDOW, which is right as long as the
// window is shown as large as it is. On a Steam Deck in Gaming Mode it is not:
// gamescope shows a 1920x1080 window on the 1280x800 screen at two thirds of its
// size, the 22 px text came out under 15 px on a 7 inch screen, and the settings
// are driven from there with the pad. So the settings dialog and the "Quit game"
// window pick their font here (the set-up window: PickNoticeFont):
//
//   1. the wish is multiplied by how much the window is shrunk on its display
//      (window size over display size, when that is above 1; Linux only, where
//      both are X11 pixels). 1920x1080 on 1280x800: 1.5, so 33 px, drawn 22 px
//      tall on the screen. A window that fits its display is not touched: on a
//      desktop this changes nothing;
//   2. the player's "Settings text size" ([Display] settings_text_size) is one
//      or two steps up the ladder from there;
//   3. and never past the largest size at which the dialog still fits in the
//      window with every row in reach: a 32nd of the window's height (22 px in
//      a 720-line window, 33 px at 1080), found by trying it at 1280x720.
//
// g_shown_display: the size of the display the window opened on, read once on
// the UI thread (ReadShownDisplay); 0 = not known, no step 1.
std::atomic<int> g_shown_display_w{0};
std::atomic<int> g_shown_display_h{0};

void ReadShownDisplay() {
    int w = 0;
    int h = 0;
#if defined(__linux__)
    int count = 0;
    if (SDL_Window** windows = SDL_GetWindows(&count)) {
        if (count > 0) {
            if (const SDL_DisplayMode* mode =
                    SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(windows[0]))) {
                w = mode->w;
                h = mode->h;
            }
        }
        SDL_free(windows);
    }
#endif
    // DT_DISPLAY_SIZE=1280x800: as if the window were on a display of that size, for tests
    // (any system).
    if (const char* v = std::getenv("DT_DISPLAY_SIZE"); v && *v) {
        if (auto size = ParseResolution(v)) {
            w = size->first;
            h = size->second;
        }
    }
    g_shown_display_w.store(w);
    g_shown_display_h.store(h);
}

int SettingsTextSteps() {
    return g_ini_picked.text_size == "larger" ? 2 : g_ini_picked.text_size == "large" ? 1 : 0;
}

ImFont* PickSettingsFont(float display_height) {
    constexpr int kCount = int(std::size(kOverlayFontSizes));
    const float window_w = ImGui::GetIO().DisplaySize.x;
    const int display_w = g_shown_display_w.load();
    const int display_h = g_shown_display_h.load();
    float shrunk = 1.0f;
    if (display_w > 0 && display_h > 0) {
        shrunk = std::max({1.0f, window_w / float(display_w), display_height / float(display_h)});
    }
    const float want = display_height / 42.0f * shrunk;
    int index = -1;
    for (int i = 0; i < kCount; ++i) {
        if (g_overlay_fonts[i] && (index < 0 || kOverlayFontSizes[i] <= want)) index = i;
    }
    if (index < 0) return nullptr;
    const float limit = display_height / 32.0f;
    const auto fits = [&](int i) { return g_overlay_fonts[i] && kOverlayFontSizes[i] <= limit; };
    for (int steps = SettingsTextSteps(); steps > 0 && index + 1 < kCount && fits(index + 1); --steps) {
        ++index;
    }
    while (index > 0 && !fits(index)) --index;

    // One line whenever the answer changes: a report of small text can then be read from the log.
    static std::atomic<int> logged{-1};
    const int key = index | (int(display_height) << 4) | (SettingsTextSteps() << 20);
    if (logged.exchange(key) != key) {
        REXLOG_WARN("overlay: settings text is {:.0f} px (window {:.0f}x{:.0f}, display {}x{}, "
                    "shown at 1/{:.2f}, settings_text_size = {})",
                    kOverlayFontSizes[index], window_w, display_height, display_w, display_h, shrunk,
                    g_ini_picked.text_size);
    }
    return g_overlay_fonts[index];
}

// The new settings menu's fonts, smallest first; empty without that menu. What the port itself writes over the game beside
// that menu (the line of keys, the set-up window) asks the library for its font too, so that it always has the menu's size:
// no second rule here.
std::vector<ImFont*> MenuFonts() {
    std::vector<ImFont*> fonts;
    if (g_menu_fonts[0] == nullptr) return fonts;
    fonts.assign(std::begin(g_overlay_fonts), std::end(g_overlay_fonts));
    fonts.insert(fonts.end(), std::begin(g_menu_fonts), std::end(g_menu_fonts));
    std::erase(fonts, nullptr);
    std::ranges::sort(fonts, {}, [](const ImFont* font) { return font->LegacySize; });
    return fonts;
}

ImFont* PickNoticeFont(ImVec2 display) {
    const std::vector<ImFont*> fonts = MenuFonts();
    if (fonts.empty()) return PickSettingsFont(display.y);
    constexpr pmenu::TextSize kSizes[] = {pmenu::TextSize::Normal, pmenu::TextSize::Large, pmenu::TextSize::Larger};
    return pmenu::pick_font(fonts.data(), int(fonts.size()), display, kSizes[SettingsTextSteps()]);
}

// The overlay's drawer, for the input system's "the gamepads are taken"
// question (OnPostSetup). The title asks from its own threads, so the pointer
// is cleared before the drawer goes.
std::atomic<rex::ui::ImGuiDrawer*> g_pad_claim_drawer{nullptr};

// The Achievements list under the native renderer (the game's own menu entry,
// or F7). While it is up the game is told nothing is pressed, on every device:
// only the list's own reading of the pads (t_achievements_poll, set around it
// on whichever thread draws the overlay) gets through. The SDK does the same
// for the list it shows under its own presenter.
std::atomic<bool> g_achievements_open{false};
thread_local bool t_achievements_poll = false;

// A text box of the settings has the keyboard (the search box, a name being
// typed): the game is told nothing is pressed until it lets go. Without it the
// letters typed there also steered and shifted, since the keyboard otherwise
// plays on while the settings are open. Set by the settings dialog as it draws.
std::atomic<bool> g_overlay_text_entry{false};

// The settings' VSync box reads and writes a setting named "vsync", which belongs
// to the emulated renderer. A Windows build has that renderer linked in, so the
// setting is there; a Linux build loads it only for --gpu_plugin=xenos, and under
// the native renderer the box showed unticked whatever daytona.ini said, and
// ticking it changed nothing and saved nothing (seen on a Steam Deck,
// 2026-12-18). Where nobody has the setting, the port makes it: it holds what the
// file said, the box shows it, and "Save to config" writes it to [Display] vsync
// like every other row. Like the file's key, it is read when the game starts.
void RegisterNativeVsyncSetting() {
    if (rex::cvar::GetFlagInfo("vsync") != nullptr) return;
    g_native_vsync = g_ini_vsync;
    rex::cvar::FlagEntry entry;
    entry.name = "vsync";
    entry.type = rex::cvar::FlagType::Boolean;
    entry.category = "GPU";
    entry.description = "Show the picture without tearing (read when the game starts)";
    entry.setter = [](std::string_view text) {
        const auto value = ParseBool(text);
        if (!value) return false;
        g_native_vsync = *value;
        return true;
    };
    entry.getter = [] { return std::string(g_native_vsync ? "true" : "false"); };
    entry.lifecycle = rex::cvar::Lifecycle::kRequiresRestart;
    entry.default_value = "true";
    // (It starts as the file had it; a value the command line or the file's
    // reader left waiting for a setting of this name is applied as it registers.)
    rex::cvar::RegisterFlag(std::move(entry));
}

// The SDK's "unlocked" notice in the settings' font: its text was the overlay's
// smallest on a Steam Deck's screen. The box, the icon and the margins grow by
// the same factor as the text (SetUiScale).
class DtAchievementToast final : public rex::ui::AchievementToastDialog {
public:
    using rex::ui::AchievementToastDialog::AchievementToastDialog;

protected:
    void OnDraw(ImGuiIO& io) override {
        ImFont* font = PickSettingsFont(io.DisplaySize.y);
        const float base = ImGui::GetFontSize();
        if (font == nullptr || base <= 0.0f) {
            rex::ui::AchievementToastDialog::OnDraw(io);
            return;
        }
        SetUiScale(std::clamp(font->LegacySize / base, 1.0f, 3.0f));
        ImGui::PushFont(font, font->LegacySize);
        rex::ui::AchievementToastDialog::OnDraw(io);
        ImGui::PopFont();
    }
};

// The SDK's list, with a way to close it from outside (F7 a second time) and
// in the settings' own font and text size (PickSettingsFont: readable on a
// Steam Deck's screen too). The SDK's drawing multiplies whatever font size is
// current by its own scale for the window height, which the settings' rule
// already contains, so the size is pushed divided by that scale.
class DtAchievementsList final : public rex::ui::AchievementsOverlayDialog {
public:
    using rex::ui::AchievementsOverlayDialog::AchievementsOverlayDialog;
    void Dismiss() { Close(); }

protected:
    void OnDraw(ImGuiIO& io) override {
        ImFont* font = PickSettingsFont(io.DisplaySize.y);
        if (font == nullptr) {
            rex::ui::AchievementsOverlayDialog::OnDraw(io);
            return;
        }
        const float sdk_scale = std::clamp(io.DisplaySize.y / 720.0f, 1.0f, 2.5f);
        ImGui::PushFont(font, font->LegacySize / sdk_scale);
        rex::ui::AchievementsOverlayDialog::OnDraw(io);
        ImGui::PopFont();
    }
};

// The line of keys shown over the first pictures of a run (ShowStartupHint):
// the SDK's start-up toast (top centre, fades in and out, takes no input, owns
// itself), in the font of the settings menu's own notices.
class DtStartupHint final : public rex::ui::ImGuiDialog {
public:
    static void Show(rex::ui::ImGuiDrawer* drawer, std::string text) {
        new DtStartupHint(drawer, std::move(text));
    }

protected:
    void OnDraw(ImGuiIO& io) override {
        constexpr float kSeconds = 10.0f, kFadeIn = 0.3f, kFadeOut = 1.0f;
        // From the first picture it is drawn on, so a slow start does not eat it.
        if (start_ < 0.0) start_ = ImGui::GetTime();
        const float elapsed = float(ImGui::GetTime() - start_);
        if (elapsed >= kSeconds) {
            Close();
            return;
        }
        float alpha = 1.0f;
        if (elapsed < kFadeIn) {
            alpha = elapsed / kFadeIn;
        } else if (elapsed > kSeconds - kFadeOut) {
            alpha = (kSeconds - elapsed) / kFadeOut;
        }
        ImFont* font = PickNoticeFont(io.DisplaySize);
        if (font != nullptr) ImGui::PushFont(font, font->LegacySize);
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, alpha);
        ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.022f),
                                ImGuiCond_Always, ImVec2(0.5f, 0.0f));
        ImGui::SetNextWindowBgAlpha(0.65f * alpha);
        constexpr ImGuiWindowFlags kFlags =
            ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
            ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav |
            ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoSavedSettings;
        if (ImGui::Begin("##dt_startup_hint", nullptr, kFlags)) {
            ImGui::PushTextWrapPos(io.DisplaySize.x * 0.95f);   // (a long path of saves that cannot be read)
            ImGui::TextUnformatted(text_.c_str());
            ImGui::PopTextWrapPos();
        }
        ImGui::End();
        ImGui::PopStyleVar();
        if (font != nullptr) ImGui::PopFont();
    }

private:
    DtStartupHint(rex::ui::ImGuiDrawer* drawer, std::string text)
        : ImGuiDialog(drawer), text_(std::move(text)) {}
    std::string text_;
    double start_ = -1.0;
};

// ── The settings' steering-wheel section ─────────────────────────────────────
// F4 > Input > Steering wheel: which axis is the steering, the accelerator and
// the brake, and which wheel button is which, set by pressing them, with live
// bars that show what the game reads. (Until 2026-12-13 a player had to edit
// [Wheel] in daytona.ini with numbers read out of the log; the first report
// from a real wheel, a Moza R5, was that its pedals did nothing.) The SDK does
// the watching (InputSystem::WheelCaptureStart: the wheel and every other
// joystick that is not a gamepad, so pedals on a cable of their own are found
// too) and writes nothing; this section puts each result into the wheel_*
// setting in that setting's own format, so "Save to config" stores it in
// [Wheel] like any other setting. Drawn on the render thread; the input system
// is asked afresh every frame (it is gone once the game shuts down).
namespace wheel_ui {

rex::input::InputSystem* Input() {
    auto* kernel_state = REX_KERNEL_STATE();
    auto* emulator = kernel_state ? kernel_state->emulator() : nullptr;
    return emulator ? static_cast<rex::input::InputSystem*>(emulator->input_system()) : nullptr;
}

// The buttons in the order a player looks for them, with their labels.
constexpr std::pair<const char*, const char*> kButtonRows[] = {
    {"a", "A"},           {"b", "B"},           {"x", "X"},
    {"y", "Y"},           {"start", "Start"},   {"back", "Back"},
    {"shift_up", "Shift up"},  {"shift_down", "Shift down"},
    {"gear1", "Gear 1"},  {"gear2", "Gear 2"},  {"gear3", "Gear 3"},
    {"gear4", "Gear 4"},  {"gear5", "Gear 5"},  {"gear6", "Gear 6"},
    {"lb", "LB"},         {"rb", "RB"},         {"ls", "Left stick press"},
    {"rs", "Right stick press"}, {"up", "D-pad up"}, {"down", "D-pad down"},
    {"left", "D-pad left"}, {"right", "D-pad right"},
};

struct Axis {
    const char* id;       // the capture target
    const char* label;
    const char* cvar;
    rex::input::WheelCaptureKind kind;
    const char* prompt;
};
constexpr Axis kAxes[] = {
    {"steer", "Steering", "wheel_steering_axis", rex::input::WheelCaptureKind::kSteering,
     "Turn the wheel to the right (a quarter turn or more)"},
    {"accel", "Accelerator", "wheel_accelerator_axis", rex::input::WheelCaptureKind::kPedal,
     "Press the accelerator all the way down"},
    {"brake", "Brake", "wheel_brake_axis", rex::input::WheelCaptureKind::kPedal,
     "Press the brake all the way down"},
};

// What a capture is for, and the steps around it. Render thread only.
struct State {
    std::string target;           // "steer", "accel", "brake", or a button name; empty = none
    bool by_pad = false;          // started with the gamepad: the cursor follows the row
    bool focus_cancel = false;    // put the cursor on the row's Cancel button
    std::string focus_assign;     // after a capture: put it back on that row's Assign
    bool cancel_pending = false;  // B was pressed during a button capture (see Cancel)
    std::chrono::steady_clock::time_point cancel_at{};
    std::chrono::steady_clock::time_point quiet_until{};   // Assign does nothing until then
    std::string message;          // what the last capture did
};
State g_state;

bool Capturing() {
    return !g_state.target.empty();
}

// When the Steering wheel section was last drawn. Only that section polls a
// running Assign, so one whose page is left (another category, the search box,
// F4 closed) would never end, and B would go on cancelling it for ever instead
// of closing the settings.
std::chrono::steady_clock::time_point g_section_drawn{};
void StopCapture(const char* why);
void AbandonIfLeft() {
    if (!Capturing()) return;
    if (std::chrono::steady_clock::now() - g_section_drawn < std::chrono::milliseconds(500)) return;
    StopCapture("Cancelled: the page was left.");
}

void StopCapture(const char* why) {
    if (!Capturing()) return;
    if (auto* input = Input()) input->WheelCaptureCancel(rex::input::kWheelUserIndex);
    g_state.message = why;
    g_state.focus_assign = g_state.by_pad ? g_state.target : std::string();
    g_state.target.clear();
    g_state.cancel_pending = false;
    g_state.quiet_until = std::chrono::steady_clock::now() + std::chrono::milliseconds(400);
}

// B on the gamepad while a capture runs. A wheel that SDL reads as a gamepad
// (an Xbox wheel) moves the settings with its own buttons too, and its B may be
// the very button being assigned: a button capture is therefore given a
// quarter of a second to see that press before B counts as "cancel".
void CancelFromPad() {
    if (!Capturing() || g_state.cancel_pending) return;
    bool button = false;
    for (const auto& [name, label] : kButtonRows) button = button || g_state.target == name;
    if (!button) {
        StopCapture("Cancelled.");
        return;
    }
    g_state.cancel_pending = true;
    g_state.cancel_at = std::chrono::steady_clock::now() + std::chrono::milliseconds(250);
}

std::string DeviceText(uint16_t vendor, uint16_t product, const std::string& name) {
    char id[16];
    std::snprintf(id, sizeof(id), "%04X:%04X", vendor, product);
    return name.empty() ? std::string(id) : name + " (" + id + ")";
}

// "auto (axis 1, reversed)", "axis 2 on Pedals (1DD2:100C)", ...
std::string DescribeAxis(const rex::input::WheelAxisInfo& a, bool pedal) {
    if (a.mapped) return "auto (the wheel's own layout)";
    std::string text = "axis " + std::to_string(a.index);
    if (a.direction < 0) text += ", reversed";
    if (a.half) text += ", from the centre";
    if (pedal && a.automatic && a.centre_guess) text += ", rests mid-way?";
    if (!a.on_wheel) {
        text += " on " + DeviceText(a.vendor, a.product, a.device_name);
        if (!a.device_connected) text += " (not connected)";
    }
    return a.automatic ? "auto (" + text + ")" : text;
}

// wheel_buttons as name -> value ("5", "1DD2:100C/3"), in the order written.
std::vector<std::pair<std::string, std::string>> ParseButtons(std::string_view text) {
    std::vector<std::pair<std::string, std::string>> pairs;
    while (!text.empty()) {
        const size_t end = text.find_first_of(" ,;\t");
        const std::string_view pair = text.substr(0, end);
        text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
        const size_t sep = pair.find_first_of(":=");
        if (pair.empty() || sep == std::string_view::npos) continue;
        pairs.emplace_back(Lower(std::string(pair.substr(0, sep))), std::string(pair.substr(sep + 1)));
    }
    return pairs;
}

std::string JoinButtons(const std::vector<std::pair<std::string, std::string>>& pairs) {
    std::string text;
    for (const auto& [name, value] : pairs) {
        if (!text.empty()) text += ' ';
        text += name + ":" + value;
    }
    return text;
}

// The map in force, with `name` on `value` (empty = cleared): whatever that
// name had goes, and so does any other name on that same button.
std::string WithButton(const std::string& in_force, const std::string& name, const std::string& value) {
    auto pairs = ParseButtons(in_force);
    std::erase_if(pairs, [&](const auto& p) {
        return p.first == name || (!value.empty() && Lower(p.second) == Lower(value));
    });
    if (!value.empty()) pairs.emplace_back(name, value);
    return JoinButtons(pairs);
}

const char* ButtonLabel(std::string_view name) {
    for (const auto& [n, label] : kButtonRows) {
        if (name == n) return label;
    }
    return "?";
}

}  // namespace wheel_ui

// ── F4 > Check for updates ───────────────────────────────────────────────────
// The answer of the in-game update check (src/update/self_update.h, the same
// check as the set-up window's Updates page). Kept outside the dialog so that
// closing and opening F4 neither loses the answer nor asks again; the request
// runs on a thread of the updater's own and the future is only polled. Render
// thread only (the settings dialog's draw). Nothing here asks the network by
// itself: only the button does.
namespace ingame_update {
std::future<recomp::update::Release> g_check;
recomp::update::Release g_answer;
bool g_answered = false;
}  // namespace ingame_update

// The settings overlay plus a "Quit game" button (GitHub issue #5: fullscreen
// had no obvious way out but Alt+F4). A small second window pinned to the top
// right, with a confirm step, because the overlay is opened mid-race too. A
// subclass, so the SDK's dialog is untouched.
//
// The same window has "Check for updates" (below "Quit game"): one request to
// GitHub when it is pressed, the answer below it, and when a newer release
// exists, on Windows "Quit and update" (after a question: the game ends and
// starts again on the set-up window's Updates page, which downloads and
// installs with the game not running), elsewhere "Open release page" and the
// page's address.
//
// On a gamepad the quit window is one more pane of the dialog's LB / RB round
// (after categories, settings and the bottom buttons), and B backs out of the
// confirm step before it closes the overlay.
class DaytonaSettingsDialog : public rex::ui::SettingsDialog {
public:
    DaytonaSettingsDialog(rex::ui::ImGuiDrawer* drawer, std::filesystem::path config_path,
                          std::function<void()> quit, recomp::update::Config updater,
                          std::function<bool()> quit_and_update)
        : SettingsDialog(drawer, std::move(config_path)),
          quit_(std::move(quit)),
          updater_(std::move(updater)),
          quit_and_update_(std::move(quit_and_update)) {
        SetExtraPanes(1);
    }
    ~DaytonaSettingsDialog() override { g_overlay_text_entry.store(false, std::memory_order_release); }

    // The force-feedback settings of the Steering wheel section, above the tests:
    // the SDK's cvars (sdl_wheel.cpp), changed with - / + buttons and a check box
    // so a pad alone can set them, and live (the effects are updated in place).
    // The same cvars are also rows of the Input list, with their labels from
    // OverlayCvarLabel.
    static void DrawForceFeedbackSettings(const std::function<void()>& item_drawn) {
        constexpr ImGuiTableFlags kFlags = ImGuiTableFlags_SizingStretchProp |
                                           ImGuiTableFlags_PadOuterX | ImGuiTableFlags_NoSavedSettings;
        if (!ImGui::BeginTable("##dt_ff_settings", 2, kFlags)) return;
        ImGui::TableSetupColumn("##label", ImGuiTableColumnFlags_WidthStretch, 0.45f);
        ImGui::TableSetupColumn("##value", ImGuiTableColumnFlags_WidthStretch, 0.55f);
        const auto label = [](const char* text, const char* tip) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(text);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
            ImGui::TableNextColumn();
        };
        const auto stepper = [&](const char* id, const char* text, const char* tip, const char* cvar, int low,
                                 int high, int step, int fallback) {
            if (rex::cvar::GetFlagInfo(cvar) == nullptr) return;
            ImGui::PushID(id);
            label(text, tip);
            const int value = rex::cvar::Query<int32_t>(cvar);
            const auto set = [cvar, low, high](int v) {
                rex::cvar::SetFlagByName(cvar, std::to_string(std::clamp(v, low, high)));
            };
            // Down / up to the next multiple of the step, so an odd value set by
            // hand in daytona.ini comes back onto the steps.
            if (ImGui::SmallButton(" - ")) set(value % step != 0 ? value - value % step : value - step);
            item_drawn();
            ImGui::SameLine();
            ImGui::Text("%3d %%", value);
            ImGui::SameLine();
            if (ImGui::SmallButton(" + ")) set(value - value % step + step);
            item_drawn();
            if (value != fallback) {
                ImGui::SameLine();
                ImGui::TextDisabled("(usual %d %%)", fallback);
            }
            ImGui::PopID();
        };
        stepper("strength", "Force feedback strength", "Every force, in percent of what the game asks for.",
                "wheel_force_feedback_strength", 0, 400, 10, 100);
        stepper("centring", "Centring spring strength",
                "The centring spring alone, on top of the strength above. 0 = no centring spring; "
                "collisions keep their push.",
                "wheel_force_feedback_centring", 0, 200, 10, 100);
        stepper("dead_zone", "Centre dead zone",
                "Percent of the wheel's travel either side of the middle where the centring spring "
                "does not pull.",
                "wheel_force_feedback_dead_zone", 0, 25, 1, 0);
        if (rex::cvar::GetFlagInfo("wheel_force_feedback_light_steering") != nullptr) {
            label("Light steering while driving",
                  "The lighter steering the game asks for while driving. Off = the wheel keeps its own "
                  "weight, which may calm a strong wheel that swings from side to side.");
            bool light = rex::cvar::Query<bool>("wheel_force_feedback_light_steering");
            if (ImGui::Checkbox("##dt_ff_light", &light)) {
                rex::cvar::SetFlagByName("wheel_force_feedback_light_steering", light ? "true" : "false");
            }
            item_drawn();
        }
        ImGui::EndTable();
    }

    // The force-feedback test rows of the Steering wheel section: buttons that
    // make the wheel play one known force (InputSystem::WheelFFTest), so a tester
    // can say what the wheel really did. The SDK makes each test an effect of
    // its own beside the game's, at the strength setting, logs what it sent and
    // what the wheel answered, and removes it when its time is up. Without a
    // wheel, or with one that has no force feedback, one line says so.
    static void DrawForceFeedbackTests(rex::input::InputSystem* input,
                                       const std::function<void()>& item_drawn) {
        using rex::input::WheelFFTestKind;
        constexpr uint32_t kUser = rex::input::kWheelUserIndex;
        const ImVec4 kPrompt(1.0f, 0.85f, 0.3f, 1.0f);
        const ImVec4 disabled = ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled);
        const auto wrapped = [](const ImVec4& color, const std::string& text) {
            ImGui::PushStyleColor(ImGuiCol_Text, color);
            ImGui::TextWrapped("%s", text.c_str());
            ImGui::PopStyleColor();
        };
        ImGui::Spacing();
        ImGui::TextDisabled("Force feedback (settings and tests)");
        rex::input::WheelFFTestInfo ff;
        if (input == nullptr || !input->GetWheelFFTestInfo(kUser, &ff)) {
            wrapped(disabled, "No steering wheel: there is no force feedback to test.");
            return;
        }
        if (!ff.available) {
            wrapped(disabled, ff.why_not + " There is nothing to test.");
            return;
        }
        wrapped(disabled, "This wheel offers: " + ff.effects);
        DrawForceFeedbackSettings(item_drawn);
        wrapped(disabled, "Centring spring: for 3 seconds the wheel should pull back to the middle and resist "
                          "being turned. Push left / right: the rim should turn that way for 1 second. At the "
                          "strength setting (" + std::to_string(ff.strength_percent) +
                              " %); the spring also at the centring strength and dead zone above.");
        if (!ff.enabled) {
            wrapped(kPrompt, "Force feedback is switched off (Wheel force feedback): the tests send nothing.");
        }
        if (ff.flip_push) {
            wrapped(kPrompt, "Turn collision push around is on: the two pushes are turned around as well.");
        }
        // The buttons on one line where they fit, else on the next.
        const float right_edge = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
        bool first = true;
        // (No tooltips: the line above says what each does, and a tooltip would
        // cover the answer below while the pad's cursor is on a button.)
        const auto button = [&](const char* label, WheelFFTestKind kind) {
            if (!first) {
                const ImGuiStyle& style = ImGui::GetStyle();
                const float width = ImGui::CalcTextSize(label).x + style.FramePadding.x * 2.0f;
                if (ImGui::GetItemRectMax().x + style.ItemSpacing.x + width <= right_edge) ImGui::SameLine();
            }
            first = false;
            if (ImGui::SmallButton(label)) input->WheelFFTest(kUser, kind);
            item_drawn();
        };
        ImGui::PushID("##dt_ff_test");
        button("Centring spring", WheelFFTestKind::kSpring);
        button("Push left", WheelFFTestKind::kPushLeft);    // the rim should turn to the left
        button("Push right", WheelFFTestKind::kPushRight);
        button("Stop", WheelFFTestKind::kStop);
        ImGui::PopID();
        if (ff.playing) {
            const char* names[] = {"Centring spring", "Push left", "Push right", "Stop"};
            const int kind = std::clamp(static_cast<int>(ff.playing_kind), 0, 3);
            wrapped(kPrompt, std::string("Playing: ") + names[kind] + ", " +
                                 std::to_string(int(std::ceil(ff.seconds_left))) + " s left.");
        }
        if (!ff.last.empty()) wrapped(kPrompt, ff.last);
    }

    // F4 > Debug: what a tester is asked for when reporting a problem, in one
    // place and without editing daytona.ini: the log switches, where the log
    // is, a mark to find a moment in it by. The switches are ordinary settings
    // ("Save to config" keeps them, "Reset all to defaults" clears them).
    static void DrawDebugSection(const std::function<void()>& item_drawn) {
        ImGui::SeparatorText("Debug");
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("For reporting a problem. Switch on what you were asked for, play until it "
                            "happens, then attach the newest file from the logs folder to your report.");
        ImGui::PopTextWrapPos();

        constexpr ImGuiTableFlags kFlags = ImGuiTableFlags_SizingStretchProp |
                                           ImGuiTableFlags_PadOuterX | ImGuiTableFlags_NoSavedSettings;
        if (ImGui::BeginTable("##dt_debug", 2, kFlags)) {
            ImGui::TableSetupColumn("##label", ImGuiTableColumnFlags_WidthStretch, 0.45f);
            ImGui::TableSetupColumn("##value", ImGuiTableColumnFlags_WidthStretch, 0.55f);
            const auto toggle = [&](const char* id, const char* text, const char* tip, const char* cvar) {
                if (rex::cvar::GetFlagInfo(cvar) == nullptr) return;
                ImGui::PushID(id);
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(text);
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
                ImGui::TableNextColumn();
                bool on = rex::cvar::Query<bool>(cvar);
                if (ImGui::Checkbox("##on", &on)) {
                    rex::cvar::SetFlagByName(cvar, on ? "true" : "false");
                    REXLOG_WARN("debug: {} switched {} in the settings", cvar, on ? "on" : "off");
                }
                item_drawn();
                if (ImGui::IsItemHovered() || ImGui::IsItemFocused()) {
                    ImGui::SameLine();
                    ImGui::TextDisabled("%s", tip);
                }
                ImGui::PopID();
            };
            toggle("wheel", "Wheel log",
                   "the wheel's axes and buttons, and every force the game sends it", "wheel_log");
            toggle("stick", "Stick log",
                   "what the game makes of the stick, and what the stick settings did", "stick_log");
            ImGui::EndTable();
        }

        ImGui::Spacing();
        static std::string note;
        static int marks = 0;
        const bool has_log = !g_shown_logs_dir.empty();
        if (!has_log) {
            ImGui::TextDisabled("Where this run's log file is could not be worked out.");
        } else {
            ImGui::Text("This run's log: %s", g_shown_log_name.empty() ? "(the newest file)"
                                                                     : g_shown_log_name.c_str());
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextDisabled("in %s", rex::path_to_utf8(g_shown_logs_dir).c_str());
            ImGui::PopTextWrapPos();
        }
        if (ImGui::Button("Mark the log")) {
            ++marks;
            REXLOG_WARN("===== mark {} (pressed on the Debug page of the settings) =====", marks);
            note = "Mark " + std::to_string(marks) + " written to the log.";
        }
        item_drawn();
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Writes a numbered line into the log, to find this moment by.");
        }
        // No file manager from the Deck's Gaming Mode: it would open behind the game.
        static const bool gaming_mode = std::getenv("SteamGamepadUI") != nullptr;
        if (has_log && !gaming_mode) {
            ImGui::SameLine();
            if (ImGui::Button("Open the logs folder")) {
                note = recomp::update::OpenFolder(g_shown_logs_dir) ? "Logs folder opened."
                                                                      : "The logs folder could not be opened.";
            }
            item_drawn();
        }
        if (!note.empty()) ImGui::TextDisabled("%s", note.c_str());
    }

    // F4 > Input > Steering wheel (see wheel_ui above), handed to the SDK as a
    // section of the dialog (SetSettingsOverlaySection). A member only for the
    // dialog's FocusLastItem.
    static void DrawWheelSection(const std::function<void()>& item_drawn) {
        using namespace wheel_ui;
        g_section_drawn = std::chrono::steady_clock::now();
        using rex::input::WheelCaptureKind;
        using rex::input::WheelCaptureStatus;
        constexpr uint32_t kUser = rex::input::kWheelUserIndex;
        constexpr ImGuiTableFlags kFlags = ImGuiTableFlags_SizingStretchProp |
                                           ImGuiTableFlags_PadOuterX | ImGuiTableFlags_NoSavedSettings;
        const ImVec4 kPrompt(1.0f, 0.85f, 0.3f, 1.0f);
        const ImVec4 kHeld(0.45f, 1.0f, 0.45f, 1.0f);
        const auto wrapped = [](const ImVec4& color, const std::string& text) {
            ImGui::PushStyleColor(ImGuiCol_Text, color);
            ImGui::TextWrapped("%s", text.c_str());
            ImGui::PopStyleColor();
        };

        ImGui::SeparatorText("Steering wheel");
        rex::input::InputSystem* input = Input();
        rex::input::WheelSetupInfo info;
        if (input == nullptr || !input->GetWheelSetupInfo(kUser, &info)) {
            g_state.target.clear();
            g_state.cancel_pending = false;
            // The dry run (DT_WHEEL_PROBE): a wheel with no device, so nothing to set
            // up, but the force-feedback tests run and are logged.
            rex::input::WheelFFTestInfo ff;
            if (input != nullptr && input->GetWheelFFTestInfo(kUser, &ff) && ff.dry_run) {
                wrapped(ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled),
                        "Dry run (DT_WHEEL_PROBE): a wheel with no device behind it. There is nothing to "
                        "set up; the force-feedback tests below are written to the log only.");
                DrawForceFeedbackTests(input, item_drawn);
                return;
            }
            wrapped(ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled),
                    rex::cvar::Query<bool>("wheel")
                        ? "No steering wheel found. Plug it in and start the game again to set it up here."
                        : "The steering wheel is switched off (Steering wheel, under Input). Switch it "
                          "on, then start the game again with the wheel plugged in.");
            return;
        }
        const auto now = std::chrono::steady_clock::now();

        // The capture, once a frame: Escape cancels at once, B after a moment
        // (CancelFromPad), and the SDK gives up by itself after 8 seconds.
        float seconds_left = 0.0f;
        if (Capturing() && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) StopCapture("Cancelled.");
        if (Capturing()) {
            rex::input::WheelCaptureResult result;
            input->WheelCapturePoll(kUser, &result);
            const auto finish = [](std::string message) {
                g_state.message = std::move(message);
                g_state.focus_assign = g_state.by_pad ? g_state.target : std::string();
                g_state.target.clear();
                g_state.cancel_pending = false;
                g_state.quiet_until = std::chrono::steady_clock::now() + std::chrono::milliseconds(400);
            };
            const std::string where =
                result.on_wheel ? std::string()
                                : " on " + DeviceText(result.vendor, result.product, result.device_name);
            if (result.status == WheelCaptureStatus::kWaiting) {
                seconds_left = result.seconds_left;
            } else if (result.status == WheelCaptureStatus::kDone) {
                const Axis* axis = nullptr;
                for (const Axis& a : kAxes) {
                    if (g_state.target == a.id) axis = &a;
                }
                if (axis != nullptr) {
                    rex::cvar::SetFlagByName(axis->cvar, result.setting);
                    std::string text = std::string(axis->label) + ": axis " + std::to_string(result.index);
                    if (result.direction < 0) text += ", reversed";
                    if (result.half) text += ", from the centre";
                    finish(text + where + ".");
                } else {
                    // Whatever this name and this button had before goes.
                    std::string taken;
                    for (const auto& [name, value] : ParseButtons(info.buttons_map)) {
                        if (name != g_state.target && Lower(value) == Lower(result.setting)) {
                            taken += std::string(taken.empty() ? "" : ", ") + ButtonLabel(name);
                        }
                    }
                    rex::cvar::SetFlagByName("wheel_buttons",
                                             WithButton(info.buttons_map, g_state.target, result.setting));
                    std::string text = std::string(ButtonLabel(g_state.target)) + ": button " +
                                       std::to_string(result.index) + where;
                    if (!taken.empty()) text += " (taken from " + taken + ")";
                    finish(text + ".");
                }
            } else if (result.status == WheelCaptureStatus::kNotReleased) {
                finish("The pedal did not come back. Let go of it, press Assign, then press it down once "
                       "and let go.");
            } else if (result.status == WheelCaptureStatus::kOwnDpad) {
                finish("That is the wheel's own D-pad: it is the D-pad already, nothing to assign.");
            } else if (result.status == WheelCaptureStatus::kTimedOut) {
                finish("Nothing was pressed in 8 seconds; left as it was.");
            } else {
                finish("The wheel went away; left as it was.");
            }
            if (Capturing() && g_state.cancel_pending && now >= g_state.cancel_at) {
                StopCapture("Cancelled.");
            }
        }
        const auto start = [&](const char* target, WheelCaptureKind kind) {
            if (now < g_state.quiet_until || Capturing()) return;   // the press that just ended one
            if (input->WheelCaptureStart(kUser, kind)) {
                g_state.target = target;
                g_state.by_pad = ImGui::GetIO().NavVisible;
                g_state.focus_cancel = g_state.by_pad;
                g_state.message.clear();
            } else {
                g_state.message = "The wheel could not be watched.";
            }
        };
        // While a capture runs: the prompt, the seconds left and Cancel.
        const auto capture_cell = [&](const char* prompt) {
            wrapped(kPrompt, std::string(prompt) + "...  " +
                                 std::to_string(int(std::ceil(seconds_left))) + " s");
            if (ImGui::SmallButton("Cancel")) StopCapture("Cancelled.");
            if (g_state.focus_cancel) {
                g_state.focus_cancel = false;
                FocusLastItem();
            }
            ImGui::SameLine();
            ImGui::TextDisabled("(B or Esc)");
        };
        // After a capture started from the pad, the cursor goes back to its Assign.
        const auto assign_focus = [](const char* target) {
            if (g_state.focus_assign == target) {
                g_state.focus_assign.clear();
                FocusLastItem();
            }
        };

        ImGui::TextDisabled("%s", DeviceText(info.vendor, info.product, info.name).c_str());
        if (!info.other_devices.empty()) {
            std::string others;
            for (const std::string& name : info.other_devices) others += (others.empty() ? "" : ", ") + name;
            wrapped(ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled), "Also watched while assigning: " + others);
        }

        if (ImGui::BeginTable("##dt_wheel_axes", 2, kFlags)) {
            ImGui::TableSetupColumn("##label", ImGuiTableColumnFlags_WidthStretch, 0.45f);
            ImGui::TableSetupColumn("##value", ImGuiTableColumnFlags_WidthStretch, 0.55f);
            for (const Axis& axis : kAxes) {
                const bool pedal = axis.kind == WheelCaptureKind::kPedal;
                const rex::input::WheelAxisInfo& a = std::string_view(axis.id) == "steer" ? info.steering_axis
                                                     : std::string_view(axis.id) == "accel"
                                                         ? info.accelerator_axis
                                                         : info.brake_axis;
                ImGui::PushID(axis.id);
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(axis.label);
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("Assign, then %s. Auto puts it back to the usual axis.",
                                      pedal ? "press the pedal all the way down" : "turn the wheel to the right");
                }
                ImGui::TableNextColumn();
                if (g_state.target == axis.id) {
                    capture_cell(axis.prompt);
                } else {
                    if (ImGui::SmallButton("Assign")) start(axis.id, axis.kind);
                    item_drawn();
                    assign_focus(axis.id);
                    if (!a.automatic) {
                        ImGui::SameLine();
                        if (ImGui::SmallButton("Auto")) rex::cvar::SetFlagByName(axis.cvar, "auto");
                    }
                    ImGui::SameLine();
                    ImGui::TextWrapped("%s", DescribeAxis(a, pedal).c_str());
                }
                ImGui::PopID();
            }
            // What the game reads now, so a pedal can be seen to work.
            const auto bar = [](const char* label, float fraction, const char* text) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                ImGui::TextDisabled("%s", label);
                ImGui::TableNextColumn();
                ImGui::ProgressBar(std::clamp(fraction, 0.0f, 1.0f), ImVec2(-FLT_MIN, 0.0f), text);
            };
            char text[32];
            std::snprintf(text, sizeof(text), "%+d %%", int(std::lround(info.steering * 100.0f)));
            bar("  steering now", (info.steering + 1.0f) * 0.5f, text);
            std::snprintf(text, sizeof(text), "%d %%", int(std::lround(info.accelerator * 100.0f)));
            bar("  accelerator now", info.accelerator, text);
            std::snprintf(text, sizeof(text), "%d %%", int(std::lround(info.brake * 100.0f)));
            bar("  brake now", info.brake, text);
            ImGui::EndTable();
        }
        // A pedal on auto whose axis does not rest at an end: most often two
        // pedals sharing one axis (a wheel's "Combined" pedal setting), which
        // auto cannot read. Say what to do where the player is looking.
        if ((info.accelerator_axis.automatic && info.accelerator_axis.centre_guess) ||
            (info.brake_axis.automatic && info.brake_axis.centre_guess)) {
            wrapped(kPrompt,
                    "A pedal on auto does not rest at an end of its axis, so it may read half pressed. If "
                    "both pedals share one axis (\"Combined\" in Thrustmaster's control panel), set them "
                    "to \"Separate\" there; or press Assign beside each pedal, then press it down once "
                    "and let go.");
        }
        if (!g_state.message.empty()) wrapped(kPrompt, g_state.message);

        DrawForceFeedbackTests(input, item_drawn);

        ImGui::Spacing();
        ImGui::TextDisabled("%s", info.buttons_auto ? "Buttons (auto: the usual layout)" : "Buttons");
        if (ImGui::BeginTable("##dt_wheel_buttons", 2, kFlags)) {
            ImGui::TableSetupColumn("##label", ImGuiTableColumnFlags_WidthStretch, 0.45f);
            ImGui::TableSetupColumn("##value", ImGuiTableColumnFlags_WidthStretch, 0.55f);
            const auto pairs = ParseButtons(info.buttons_map);
            for (const auto& [name, label] : kButtonRows) {
                std::string value;   // "button 0 on 044F:B660, button 2 on 044F:B660"
                for (const auto& [n, v] : pairs) {
                    if (n != name) continue;
                    const size_t slash = v.find('/');
                    value += (!value.empty() ? ", button " : "button ") +
                             (slash == std::string::npos ? v : v.substr(slash + 1) + " on " + v.substr(0, slash));
                }
                const auto slot = std::find(rex::input::kWheelButtonNames.begin(),
                                            rex::input::kWheelButtonNames.end(), name);
                const bool held = slot != rex::input::kWheelButtonNames.end() &&
                                  (info.names_held >> (slot - rex::input::kWheelButtonNames.begin()) & 1u);
                ImGui::PushID(name);
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(label);
                if (held) {
                    ImGui::SameLine();
                    ImGui::TextColored(kHeld, "held");
                }
                ImGui::TableNextColumn();
                if (g_state.target == name) {
                    capture_cell("Press the button on the wheel");
                } else {
                    if (ImGui::SmallButton("Assign")) start(name, WheelCaptureKind::kButton);
                    item_drawn();
                    assign_focus(name);
                    if (!value.empty()) {
                        ImGui::SameLine();
                        if (ImGui::SmallButton("Clear")) {
                            rex::cvar::SetFlagByName("wheel_buttons", WithButton(info.buttons_map, name, ""));
                        }
                    }
                    ImGui::SameLine();
                    if (value.empty()) {
                        ImGui::TextDisabled("not set");
                    } else {
                        ImGui::TextWrapped("%s", value.c_str());
                    }
                }
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        if (!info.buttons_auto) {
            if (ImGui::SmallButton("All buttons to auto")) rex::cvar::SetFlagByName("wheel_buttons", "auto");
            ImGui::SameLine();
        }
        ImGui::TextDisabled("Held on the wheel now: %s", info.raw_held.empty() ? "none" : info.raw_held.c_str());
    }

protected:
    static constexpr int kQuitPane = kPaneCount;

    bool OnGamepadBack() override {
        // B while the wheel section waits for a pedal or a button cancels that.
        if (wheel_ui::Capturing()) {
            wheel_ui::CancelFromPad();
            return true;
        }
        if (confirm_ == Confirm::kNone) return false;
        focus_target_ = confirm_ == Confirm::kUpdate ? FocusTarget::kUpdateAction : FocusTarget::kQuitButton;
        confirm_ = Confirm::kNone;
        focus_button_ = true;
        return true;
    }

    // What a newer release offers here: Windows installs it (through the
    // Updates page of a new start), the other systems only show the page.
#ifdef _WIN32
    static constexpr bool kInstallsUpdates = true;
    static constexpr const char* kUpdateAction = "Quit and update";
#else
    static constexpr bool kInstallsUpdates = false;
    static constexpr const char* kUpdateAction = "Open release page";
#endif

    // "Check for updates": one request, unless one is already on its way.
    void StartUpdateCheck() {
        using namespace ingame_update;
        if (g_check.valid()) return;
        g_answered = false;
        REXLOG_WARN("overlay: Check for updates pressed -- asking GitHub for the newest release");
        g_check = recomp::update::Check(updater_);
    }

    // The check's answer, a line of help after it, and what a newer release
    // offers. Wrapped at the window's column width.
    void DrawUpdateStatus(const ImVec2& button_size, bool focus_action) {
        using namespace ingame_update;
        using Status = recomp::update::Release::Status;
        if (g_check.valid() && g_check.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            g_answer = g_check.get();
            g_answered = true;
            REXLOG_WARN("overlay: update check: {}", g_answer.message);
        }
        const float wrap = ImGui::GetCursorPosX() + button_size.x;
        const auto wrapped = [wrap](const ImVec4* color, const std::string& text) {
            ImGui::PushTextWrapPos(wrap);
            if (color) ImGui::PushStyleColor(ImGuiCol_Text, *color);
            ImGui::TextWrapped("%s", text.c_str());
            if (color) ImGui::PopStyleColor();
            ImGui::PopTextWrapPos();
        };
        if (g_check.valid()) {
            const ImVec4 dim = ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled);
            wrapped(&dim, "Asking GitHub for the newest release...");
            return;
        }
        if (!g_answered) return;
        const ImVec4 kNewer(0.45f, 1.0f, 0.45f, 1.0f);
        const ImVec4 kFailed(1.0f, 0.85f, 0.3f, 1.0f);
        if (g_answer.status == Status::kUpToDate) {
            wrapped(nullptr, g_answer.message);
            return;
        }
        if (g_answer.status == Status::kError) {
            wrapped(&kFailed, g_answer.message);
            if (g_answer.message.rfind("Could not check", 0) == 0) {
                const ImVec4 dim = ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled);
                wrapped(&dim, "Check the internet connection and try again.");
            }
            return;
        }
        wrapped(&kNewer, g_answer.message);
        if (kInstallsUpdates) {
            if (ImGui::Button(kUpdateAction, button_size)) {
                confirm_ = Confirm::kUpdate;
                focus_button_ = true;
            }
            if (focus_action) FocusLastItem();
        } else {
#if defined(__APPLE__)
            const char* how = "Get the new Daytona.app from the release page:";
#else
            const char* how = "Get the new .AppImage from the release page and put it where this one is:";
#endif
            wrapped(nullptr, how);
            const ImVec4 dim = ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled);
            wrapped(&dim, g_answer.page_url);
            if (ImGui::Button(kUpdateAction, button_size)) {
                const bool opened = recomp::update::OpenInBrowser(updater_, g_answer.page_url);
                REXLOG_WARN("overlay: update check: the release page {} {}", g_answer.page_url,
                            opened ? "was handed to the browser" : "could not be opened");
                if (!opened) {
                    g_answer.status = Status::kError;
                    g_answer.message = "Could not open a browser: " + g_answer.page_url;
                }
            }
            if (focus_action) FocusLastItem();
        }
    }

    void OnDraw(ImGuiIO& io) override {
        g_overlay_text_entry.store(io.WantTextInput, std::memory_order_release);
        // Same font and layout unit as the settings dialog beside it.
        ImFont* font = PickSettingsFont(io.DisplaySize.y);
        const float scale = font ? font->LegacySize / 10.0f
                                 : float(rex::cvar::Query<double>("overlay_scale"));
        const ImGuiViewport* viewport = ImGui::GetMainViewport();

        // This window sits in the viewport's top right corner, beside the dialog.
        // With large text in a small window (a 1280x720 window at "Larger", a
        // Steam Deck) the dialog wants the whole width and the two would lie on
        // top of each other: then this window is the button alone (its two
        // lines of help move to the button's tooltip) and the dialog leaves
        // that much of the width free. Decided from the dialog's own size
        // before it is fitted, so at the sizes where both fit nothing changes.
        static constexpr const char* kHelp[] = {"Pad: LB / RB come round to these buttons,",
                                                "or hold Start+Back for 3 s"};
        const ImGuiStyle& style = ImGui::GetStyle();
        const float margin = 8.0f * scale;
        bool compact = false;
        if (font) {
            const auto width = [&](const char* text) {
                return font->CalcTextSizeA(font->LegacySize, FLT_MAX, 0.0f, text).x;
            };
            const float button = std::max({width("Quit game"), width("Check for updates"), width(kUpdateAction)}) +
                                 style.FramePadding.x * 2.0f;
            const float full = std::max({button, width(kHelp[0]), width(kHelp[1])}) +
                               style.WindowPadding.x * 2.0f;
            const float dialog_right = (kNaturalMargin + kNaturalWidth) * scale;
            compact = dialog_right + full + margin > viewport->WorkSize.x;
            SetReservedRight(compact ? button + style.WindowPadding.x * 2.0f + margin * 1.5f : 0.0f);
        }

        SettingsDialog::OnDraw(io);

        if (font) ImGui::PushFont(font, font->LegacySize);
        ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x - margin,
                                       viewport->WorkPos.y + margin),
                                ImGuiCond_Always, ImVec2(1.0f, 0.0f));
        ImGui::SetNextWindowBgAlpha(0.85f);
        // Not focused as it appears: it opens with the settings dialog, and the
        // gamepad's cursor must start there, not on "Quit game".
        if (!ImGui::Begin("Quit##daytona", nullptr,
                          ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove |
                              ImGuiWindowFlags_AlwaysAutoResize |
                              ImGuiWindowFlags_NoSavedSettings |
                              ImGuiWindowFlags_NoFocusOnAppearing)) {
            ImGui::End();
            if (font) ImGui::PopFont();
            return;
        }
        if (!font) ImGui::SetWindowFontScale(scale);
        if (ImGui::IsWindowFocused()) MarkPaneFocused(kQuitPane);
        // The cursor goes to this window's button when LB / RB came round to
        // it, and follows the confirm step when that was reached with the pad.
        bool focus = TakePaneFocusRequest(kQuitPane);
        if (focus) focus_target_ = FocusTarget::kQuitButton;
        if (focus_button_) {
            focus_button_ = false;
            focus = focus || io.NavVisible;
        }
        // The column the buttons and the answer of the update check share: the
        // widest button, or the two lines of help when they are shown.
        const auto text_w = [](const char* text) { return ImGui::CalcTextSize(text).x; };
        float column = std::max({text_w("Quit game"), text_w("Check for updates"), text_w(kUpdateAction)}) +
                       style.FramePadding.x * 2.0f;
        if (!compact) column = std::max({column, text_w(kHelp[0]), text_w(kHelp[1])});
        const ImVec2 button_size(column, 0.0f);
        if (confirm_ == Confirm::kNone) {
            if (ImGui::Button("Quit game", button_size)) {
                confirm_ = Confirm::kQuit;
                focus_button_ = true;
            }
            if (focus && focus_target_ == FocusTarget::kQuitButton) FocusLastItem();
            if (!compact) {
                ImGui::TextDisabled("%s", kHelp[0]);
                ImGui::TextDisabled("%s", kHelp[1]);
            } else if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s\n%s", kHelp[0], kHelp[1]);
            }
            ImGui::Spacing();
            if (daytona::launcher::UpdatesByLauncher()) {
                ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + column);
                ImGui::TextDisabled("%s", daytona::launcher::kUpdatesByLauncher);
                ImGui::PopTextWrapPos();
            } else {
                if (ImGui::Button("Check for updates", button_size)) StartUpdateCheck();
                if (focus && focus_target_ == FocusTarget::kCheckButton) FocusLastItem();
                DrawUpdateStatus(button_size, focus && focus_target_ == FocusTarget::kUpdateAction);
            }
        } else if (confirm_ == Confirm::kQuit) {
            ImGui::TextUnformatted("Quit Daytona USA?");
            if (ImGui::Button("Quit")) quit_();
            ImGui::SameLine();
            if (ImGui::Button("Cancel")) {
                confirm_ = Confirm::kNone;
                focus_target_ = FocusTarget::kQuitButton;
                focus_button_ = true;
            }
            if (focus) FocusLastItem();   // on Cancel: a second A must not quit
        } else {
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + column);
            ImGui::TextWrapped("Quit Daytona USA and open the Updates page?");
            ImGui::PopTextWrapPos();
            if (!update_failed_.empty()) {
                ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + column);
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.85f, 0.3f, 1.0f));
                ImGui::TextWrapped("%s", update_failed_.c_str());
                ImGui::PopStyleColor();
                ImGui::PopTextWrapPos();
            }
            if (ImGui::Button("Quit")) {
                REXLOG_WARN("overlay: Quit and update accepted -- starting the Updates page, then quitting");
                if (!quit_and_update_ || !quit_and_update_()) {
                    update_failed_ = "The game could not be started again. Quit, then start it with --update.";
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel")) {
                confirm_ = Confirm::kNone;
                focus_target_ = FocusTarget::kUpdateAction;
                focus_button_ = true;
                update_failed_.clear();
            }
            if (focus) FocusLastItem();   // on Cancel: a second A must not quit
        }
        ImGui::End();
        if (font) ImGui::PopFont();
    }

private:
    enum class Confirm { kNone, kQuit, kUpdate };
    enum class FocusTarget { kQuitButton, kCheckButton, kUpdateAction };
    std::function<void()> quit_;
    recomp::update::Config updater_;
    std::function<bool()> quit_and_update_;
    Confirm confirm_ = Confirm::kNone;
    bool focus_button_ = false;   // the window's buttons changed: the cursor follows
    FocusTarget focus_target_ = FocusTarget::kQuitButton;   // where it lands then
    std::string update_failed_;   // the new program could not be started
};

}  // namespace

REXCVAR_DEFINE_BOOL(update, false, "Daytona",
                    "Open the set-up window on its Updates page and check GitHub for a newer release at once "
                    "(Windows also downloads and installs it; Linux and macOS open its page)");
// DAYTONA_VERSION is a bare 1.2.3 on the command line; the updater wants it as a string.
#define DAYTONA_UPDATE_STR2(x) #x
#define DAYTONA_UPDATE_STR(x) DAYTONA_UPDATE_STR2(x)

// The SDK's rex_app.cpp, which this port compiles itself, calls this in place of its ShowSimpleMessageBox (CMakeLists.txt):
// a launch that fails puts no box on the screen of an unattended run (RECOMP_NO_BOXES). It has logged the text already.
namespace rex {
void ShowOrLogMessageBox(SimpleMessageBoxType type, std::string_view message) {
    if (recomp::update::BoxesOff()) {
        REXLOG_WARN("message box (not shown): {}", message);
        return;
    }
    ShowSimpleMessageBox(type, message);
}
}  // namespace rex

// The other daytona.ini's saves (dt_data_folder.h), by the same reader as the one in use. What there is to say about
// that file's lines is not for this start.
std::filesystem::path dt_data_folder::SavesFromIni(const std::filesystem::path& dir) {
    const size_t notes = g_ini_notes.size(), warnings = g_ini_warnings.size();
    std::filesystem::path saves;
    try {
        const auto values = ReadIni(dir / "daytona.ini");
        if (const auto it = values.find("storage.user_data_path"); it != values.end()) {
            saves = ResolveIniPath(dir, "user_data_path", it->second);
        }
    } catch (const std::exception&) {   // as a line that is not there
        saves.clear();
    }
    g_ini_notes.resize(std::min(notes, g_ini_notes.size()));
    g_ini_warnings.resize(std::min(warnings, g_ini_warnings.size()));
    return saves;
}

// What DaytonaApp::FinishUpdate had to say before there was a log file.
std::vector<std::string> g_update_notes;

class DaytonaApp : public rex::ReXApp {
public:
    using rex::ReXApp::ReXApp;

    static std::unique_ptr<rex::ui::WindowedApp> Create(rex::ui::WindowedAppContext& ctx) {
        // (Before this, before wWinMain even: dt_exe_path.cpp ends a start from a path that is too long for the
        // graphics driver.)
        // First of all, whatever this start is for: an update that an earlier run did not finish.
        FinishUpdate();
        // --prepare runs here, before any window or runtime exists, and never
        // returns.
        // --import_music=<disc image>: the music of another version of the game into the music
        // folder (dt_music_import.h), then the program ends without starting the game.
        if (!REXCVAR_GET(import_music).empty()) {
            const std::filesystem::path data_root = dt_data_folder::InUse().root;
            const std::filesystem::path base_dir =
                data_root.empty() ? rex::filesystem::GetExecutableFolder() : data_root;
            const int code = dt_music::RunImportCommand(rex::to_path(REXCVAR_GET(import_music)), base_dir);
            rex::FlushLogging();
            std::fflush(stdout);
            std::fflush(stderr);
            std::_Exit(code);
        }
        if (REXCVAR_GET(prepare)) {
            const std::filesystem::path data_root = dt_data_folder::InUse().named;
            const int code = dt_prepare::Run(rex::to_path(REXCVAR_GET(game)), data_root);
            if (code == 0) WriteDefaultIni(data_root / "daytona.ini");
            rex::FlushLogging();  // drain the background log file writer
            std::fflush(stdout);
            std::fflush(stderr);
            std::_Exit(code);
        }
        // (--update is answered later, by the set-up window's Updates page: OnFinalizePaths.)
        return std::unique_ptr<DaytonaApp>(new DaytonaApp(ctx, "daytona", PPCImageConfig));
    }

    // The updater shared with the sibling ports (src/update/self_update.h): the first start after an update checks the
    // files and removes the old ones, and one after an update that was cut off puts the old version back. Before
    // anything reads or writes beside the exe. Does not return when this start must not go on. The log file is not
    // open yet: what there is to say waits in g_update_notes, and goes to stderr when the program ends here.
    static void FinishUpdate() {
#ifdef _WIN32
        namespace update = recomp::update;
        const std::filesystem::path folder = rex::filesystem::GetExecutableFolder();
        const update::Recovery found = update::FinishInterrupted(UpdaterConfig(), folder);
        if (!found.log.empty()) g_update_notes.push_back(found.log);
        if (found.next == update::Recovery::Next::kGoOn) {
            if (std::string left = update::CleanUp(UpdaterConfig(), folder); !left.empty()) {
                g_update_notes.push_back(std::move(left));
            }
            return;
        }
        // A command without a window is waited for by whoever gave it: no message box, and no second program.
        const bool command = REXCVAR_GET(prepare) || !REXCVAR_GET(import_music).empty();
        std::string tell = found.player;
        int code = 1;
        if (found.next == update::Recovery::Next::kRestart) {
            tell = "The game was updated while it started. Start it again.";
            // When that fails, the updater's own words: the old version may be back, or daytona.exe be gone.
            if (!command && update::Relaunch(UpdaterConfig(), folder, {}, &tell)) {
                code = 0;
                tell.clear();
            }
        }
        std::fprintf(stderr, "update: %s\n", found.log.c_str());
        if (!tell.empty()) {
            std::fprintf(stderr, "update: for the player: %s\n", tell.c_str());
            if (!command) daytona::launcher::ShowMessage("Daytona USA - update", tell);
        }
        rex::FlushLogging();
        std::fflush(stdout);
        std::fflush(stderr);
        std::_Exit(code);
#endif
    }

    // --update when the set-up window cannot be shown: the same check, download and install as a
    // few plain message boxes, then the program ends (the new one was started, or nothing was
    // changed). Never returns.
    [[noreturn]] static void UpdateByMessageBoxes() {
        recomp::update::RunPrompt(UpdaterConfig(), rex::filesystem::GetExecutableFolder(),
                                  daytona::launcher::SetupArguments());
        rex::FlushAndEndProcess(0);   // a graphics driver may be in the process (stubs.cpp, LaunchTitle)
    }

    // Which repository and bundle the updater asks about (--update, and the set-up window's
    // Updates page).
    static recomp::update::Config UpdaterConfig() {
        recomp::update::Config updater;
        updater.owner = "springah";
        updater.repo = "daytona_recomp";
        updater.product = "daytona_recomp";
        updater.title = "Daytona USA";
        updater.current_version = DAYTONA_UPDATE_STR(DAYTONA_VERSION);
        updater.asset_prefix = "Daytona-USA-PC-";
        updater.exe_name = "daytona.exe";
        updater.keep = {"daytona.ini"};
        return updater;
    }

    ~DaytonaApp() override {
        // The set-up window's frame ticker posts to the UI thread; it goes first.
        StopSetupFrames();
        // Detach from the renderer BEFORE the overlay members destruct: it
        // holds raw pointers to them (the drawer, and `this` inside the
        // pre-draw hook), and its setters serialize against a present in
        // flight, so after these calls nothing can touch them again.
        dt_plume::SetOverlayPreDraw(nullptr);
        dt_plume::SetOverlayPrepare(nullptr);
        dt_plume::SetImGuiDrawer(nullptr);
        g_pad_claim_drawer.store(nullptr);
        rex::ui::UnregisterBind("bind_settings");
        rex::ui::UnregisterBind("bind_achievements");
        // The game's Achievements entry calls back into `this` (OnPostSetup); a
        // kernel that outlived the app would call a dead object (2026-12-18).
        if (rex::Runtime* rt = runtime()) {
            if (rex::system::KernelState* kernel = rt->kernel_state()) kernel->set_show_achievements_ui({});
        }
        settings_menu_.reset();   // after that callback, before the drawer its dialog is on
        // A list still open owns itself; nothing draws it any more, so it goes
        // here, before the drawer it is registered with (a member).
        delete achievements_list_;
        achievements_list_ = nullptr;
        g_achievements_open.store(false);
    }

protected:
    // The log is open, and nothing has been written to it yet.
    void OnPostInitLogging() override { dt_data_folder::HideProfileInLog(); }

    void OnConfigurePaths(rex::PathConfig& paths) override {
        const std::filesystem::path exe_dir = rex::filesystem::GetExecutableFolder();
        // --data_root moves everything below from beside the executable into
        // that folder: daytona.ini, cache/, logs/, the saves (saves/) and the
        // game (game/). Explicit --game_data_root, --user_data_root and
        // --log_file still win. Without it, nothing here changes.
        const std::filesystem::path data_root = dt_data_folder::InUse().root;
        const std::filesystem::path base_dir = data_root.empty() ? exe_dir : data_root;
        dt_data_folder::EndIfNotWritable(exe_dir);
        if (!data_root.empty()) {
            paths.config_path = data_root / "daytona.ini";
            if (rex::cvar::GetFlagByName("user_data_root").empty()) {
                paths.user_data_root = data_root / "saves";
            }
            if (rex::cvar::GetFlagByName("log_file").empty()) {
                // The SDK opens log_file by its narrow name, as it does the
                // ones it names itself; a folder the code page cannot spell
                // keeps the logs beside the executable instead.
                try {
                    SetCvar("log_file", NextLogPath(data_root / "logs").string());
                    g_log_file_from_data_root = true;
                } catch (const std::exception&) {
                }
            }
        }
        // Leave config_path at the SDK default (<exe_dir>/daytona.ini) so the
        // "Save to config" overlay and any auto-loaded cvars use .ini, matching
        // the sibling recomps -- no .toml.
        // Remembered for the settings dialog, which is app-owned here (see the
        // overlay block): its "Save to config" writes the same file.
        overlay_config_path_ = paths.config_path.empty() ? base_dir / "daytona.ini"
                                                         : paths.config_path;
        paths.cache_root = base_dir / "cache";
        // Before the ini is read: a key saved there has to win over these.
        SetKeyboardDefaults();
        SetNewFileDefaults();
        ini_settings_ = LoadDaytonaIni(base_dir, paths);
        dt_data_folder::LookForOldSaves(paths.user_data_root);
        // Said at every start until the player has seen to it: which of the two files is the better
        // one is his to say.
        if (const std::string saved = SavedBeside(base_dir / "daytona.ini"); !saved.empty()) {
            g_ini_notes.push_back("a save once failed half way: " + saved + " holds all the settings of "
                                  "that moment. Rename it to daytona.ini with the game closed, or delete it");
        }
        // The player's own songs: a music folder beside daytona.ini, converted ones kept in the
        // cache (dt_music.cpp; put in place in OnPostSetup, before the game starts).
        dt_music::SetFolders(base_dir / "music", paths.cache_root / "music");
        // DT_WHEEL_PROBE: the SDK's wheel with no device behind it (dt_wheel_probe.cpp).
        if (dt_wheel_probe::Enabled()) {
            SetCvarBool("wheel_dry_run", true);
        }
        // Default the game data root to an "assets" folder next to the
        // executable when no --game_data_root was provided, so the game runs on
        // a plain double-click (no launcher .bat needed), matching the sibling
        // recomps. An explicit --game_data_root (cvar
        // non-empty) still takes precedence; then the folder daytona.ini
        // remembers ("Play from where it is" in the set-up window), if it is
        // still there.
        if (!paths.game_data_root.empty()) {
            g_root_source = RootSource::kExplicit;
        } else if (!g_ini_game_path.empty()) {
            std::error_code ec;
            if (std::filesystem::exists(g_ini_game_path, ec)) {
                paths.game_data_root = g_ini_game_path;
                g_root_source = RootSource::kIni;
            } else {
                g_missing_game_path = g_ini_game_path;
            }
        }
        if (paths.game_data_root.empty()) paths.game_data_root = OwnGameFolder(exe_dir);
    }

    // UI thread; the window exists, the game has not started. The set-up window (src/launcher, the
    // one the sibling ports have) decides here. It opens when:
    //   a) the game data root holds no default.xex (a fresh copy of the port),
    //   b) --daytona_setup,
    //   c) --daytona_setup_source=<path> (scripted: installs from that path with no clicks, then
    //      plays),
    //   d) the folder daytona.ini's game_path names is gone,
    //   e) --update: it opens on its Updates page and checks for a newer release at once,
    //   f) on Linux, one of the game's own files is missing or damaged: it opens on a page that says
    //      so. (Elsewhere, and with RECOMP_NO_BOXES, that start ends with code 23.)
    // Anything else goes straight into the game. (The siblings also open it for new
    // files in gamedata\ beside an installed game, which is how they take DLC; this game has none.)
    std::optional<rex::PathConfig> OnFinalizePaths(
        const rex::PathConfig& defaults, std::function<void(rex::PathConfig)> resume) override {
        namespace launcher = daytona::launcher;
        for (const std::string& note : g_update_notes) REXLOG_WARN("update: {}", note);
        g_update_notes.clear();
        const std::filesystem::path exe_dir = rex::filesystem::GetExecutableFolder();
        const std::filesystem::path data_root = dt_data_folder::InUse().root;
        const std::filesystem::path base_dir = data_root.empty() ? exe_dir : data_root;
        const std::string auto_source = REXCVAR_GET(daytona_setup_source);
        REXLOG_WARN("{}", dt_data_folder::LogLine(defaults.user_data_root));
        for (const std::string& said :
             {dt_data_folder::OldSaves(), dt_data_folder::KeptInWords(), dt_data_folder::UnreadInWords()}) {
            if (!said.empty()) REXLOG_WARN("data folder: {}", said);
        }
        const bool by_launcher = launcher::UpdatesByLauncher();
        const bool update_asked = REXCVAR_GET(update) && !by_launcher;
        if (by_launcher) REXLOG_WARN("update: off. {}", launcher::kUpdatesByLauncher);
        const bool asked = REXCVAR_GET(daytona_setup) || update_asked;
        const bool game_missing = !g_missing_game_path.empty();
        const bool have_game = !game_missing && launcher::GameInPlace(defaults.game_data_root);
        // Install puts the game in the port's own folder: the game data root, unless that is a
        // folder the player chose to play from (never written to).
        const std::filesystem::path install_dir =
            g_root_source != RootSource::kIni ? defaults.game_data_root : OwnGameFolder(exe_dir);
        // What a set-up that was closed in the middle of opening an archive left beside it.
        // (Not beside a folder named with --game_data_root: that one is the player's.)
        if (const int gone = g_root_source == RootSource::kExplicit
                                 ? 0
                                 : launcher::RemoveInstallLeftovers(install_dir);
            gone > 0) {
            REXLOG_WARN("Launcher: removed {} folder(s) an interrupted set-up left beside {}", gone,
                        rex::path_to_utf8(install_dir));
        }
        // A damaged game: a message box and the end. On Linux the SDK's message box is only a text on the
        // error output, which nobody sees in Gaming Mode, so there the set-up window opens and shows the
        // same, with its own words for what to do (not in a run nobody watches: BoxesOff).
#if defined(__linux__)
        const bool damage_on_page = !recomp::update::BoxesOff();
#else
        const bool damage_on_page = false;
#endif
        std::optional<dt_game_files::Refusal> damaged;
        if (have_game && !asked && auto_source.empty()) {
            damaged = dt_game_files::WhyNot(defaults.game_data_root);
            if (!damaged) return defaults;
            if (!damage_on_page) dt_game_files::EndWith(*damaged);
        }

        // Who draws it. With the emulated renderer the SDK has a drawer and a presenter that
        // repaints by itself. Under the native renderer the app owns the overlay and nothing
        // presents before the game runs, so this app shows the frames itself (SetupTick).
        rex::ui::ImGuiDrawer* drawer = imgui_drawer();
        const bool own_frames = drawer == nullptr && g_native_renderer;
        if (own_frames) {
            AttachRendererToWindow();
            EnsureOverlayStack();
            drawer = overlay_imgui_.get();
        }
        // (DT_UPDATE_BOXES=1: a test of the message-box route, as if there were no set-up window. RECOMP_NO_BOXES with it.)
        if (update_asked && recomp::update::BoxesOff() && std::getenv("DT_UPDATE_BOXES") != nullptr) UpdateByMessageBoxes();
        if (drawer == nullptr) {
            if (damaged) dt_game_files::EndWith(*damaged);
            if (update_asked) UpdateByMessageBoxes();
            REXLOG_WARN("Launcher: no overlay drawer, so no set-up window; the missing game data is "
                        "reported the old way");
            return defaults;
        }

        launcher::LauncherDialog::Env env;
        env.exe_dir = exe_dir;
        env.base_dir = base_dir;
        env.assets_dir = install_dir;
        env.current_root = defaults.game_data_root;
        env.current_is_in_place = g_root_source == RootSource::kIni;
        env.missing_game_path = g_missing_game_path;
        env.version = DAYTONA_UPDATE_STR(DAYTONA_VERSION);
        env.native_window = window() ? window()->GetNativeWindowHandle() : nullptr;
        env.gamedata = launcher::ScanGamedata(base_dir);
        env.images.push_back({"Daytona USA (Xbox Live Arcade)", dt_game_files::kGameSha1});
        env.auto_source = rex::to_path(auto_source);
        env.auto_no_copy = REXCVAR_GET(daytona_setup_no_copy);
        env.update = UpdaterConfig();
        env.open_update = update_asked;
        if (by_launcher) env.no_updates = launcher::kUpdatesByLauncher;
        env.old_saves = dt_data_folder::OldSaves();
        env.pick_font = &PickNoticeFont;
        env.reason = !auto_source.empty() || asked || damaged ? launcher::LauncherDialog::Reason::kAsked
                     : game_missing ? launcher::LauncherDialog::Reason::kGameMissing
                                    : launcher::LauncherDialog::Reason::kNoGame;
        REXLOG_WARN("Launcher: set-up window opens ({}; game data root {}; gamedata has {} file(s); "
                    "drawn by {})",
                    !auto_source.empty() ? "scripted source"
                    : game_missing       ? "the folder in daytona.ini game_path is gone"
                    : update_asked       ? "--update"
                    : asked              ? "asked for"
                    : damaged            ? "the game is damaged"
                                         : "no default.xex",
                    rex::path_to_utf8(defaults.game_data_root), env.gamedata.files.size(),
                    own_frames ? "the native renderer" : "the SDK's presenter");
        env.on_quit = [this] { RequestQuit("set-up window"); };
        if (damaged) {
            rex::ShowOrLogMessageBox(rex::SimpleMessageBoxType::Error, damaged->box);   // (the error output)
            damage_shown_ = true;
            env.damaged = damaged->page;
        }
        if (damage_on_page) {
            env.why_not = [this](const std::filesystem::path& game) {
                auto why = dt_game_files::WhyNot(game);
                damage_shown_ = why.has_value();
                return why ? why->page : std::string();
            };
        }
        // (Called after every set-up that worked.)
        env.on_remember_game = [this, ini = overlay_config_path_, base_dir](const std::filesystem::path& game) {
            damage_shown_ = false;
            std::string text = game.empty() ? std::string() : IniGamePathText(base_dir, game);
            if (text.find_first_of("#;") != std::string::npos) {
                REXLOG_WARN("Launcher: '{}' has a # or ; in it, which daytona.ini cannot hold; it is "
                            "played now but not remembered",
                            text);
                text.clear();
            }
            if (SetIniSectionValue(ini, "Storage", "game_path", text)) {
                REXLOG_WARN("Launcher: daytona.ini game_path = {}",
                            text.empty() ? "(empty: the port's own folder)" : text);
            } else {
                REXLOG_WARN("Launcher: daytona.ini could not be updated");
            }
        };
        // Play hands the paths to the SDK. Deferred, so the runtime is constructed outside the
        // ImGui frame that pressed the button; the game starts in this same process.
        env.on_play = [this, resume = std::move(resume), defaults,
                       own_frames](const std::filesystem::path& game_root) {
            REXLOG_WARN("Launcher: Play; starting the game from {}",
                        rex::path_to_utf8(game_root.empty() ? defaults.game_data_root : game_root));
            rex::PathConfig paths = defaults;
            if (!game_root.empty()) paths.game_data_root = game_root;
            app_context().CallInUIThreadDeferred([this, resume, paths, own_frames] {
                // One more frame, now with no dialog on it: the window is cleared while the
                // game loads, instead of showing the set-up window's last frame.
                if (own_frames) dt_plume::PresentOverlayOnly();
                StopSetupFrames();
                dt_game_files::EndIfDamaged(paths.game_data_root);
                damage_shown_ = false;   // a game that starts is closed like any other
                resume(paths);
            });
        };
        if (rex::ui::Window* w = window()) {
            w->SetTitle("Daytona USA v" DAYTONA_UPDATE_STR(DAYTONA_VERSION) " - set-up");
        }
        ArmQuitAfter();
        if (own_frames) {
            // The dialog is made by the first tick that gets a frame on screen (the font atlas is
            // uploaded by a frame with no dialog in it; see dt_plume::PresentOverlayOnly).
            setup_env_ = std::make_unique<launcher::LauncherDialog::Env>(std::move(env));
            StartSetupFrames();
        } else {
            new launcher::LauncherDialog(drawer, std::move(env));
        }
        return std::nullopt;
    }

    // A file dropped on the window goes into the set-up window's list (one file per event).
    void OnFileDrop(rex::ui::FileDropEvent& e) override {
        if (auto* dialog = daytona::launcher::LauncherDialog::instance()) {
            REXLOG_WARN("Launcher: file dropped: {}", rex::path_to_utf8(e.filename()));
            dialog->AddSource(e.filename());
        }
    }

    void OnPreSetup(rex::RuntimeConfig& config) override {
        daytona_debug::SetStage(daytona_debug::AppStage::kPreSetup);

        // Before the game opens its network: what [Network] lan needs to know (it does nothing when off).
        dt_lan::SetUp(DAYTONA_UPDATE_STR(DAYTONA_VERSION));

        // The stick settings as daytona.ini and the command line left them,
        // under either renderer and before the game's first frame. (With the
        // native renderer the overlay's pre-draw hook takes later changes up;
        // under --gpu_plugin=xenos, the referee, they apply at the next start.)
        dt_stick::RefreshSettings();

        // Keep the newest 20 logs (see PruneOldLogs). Here, because this run's
        // own log is open by now and counts as the newest. Only in the folder
        // the game names its logs in itself: with an explicit --log_file the
        // player chose the place, and nothing there is touched.
        // DT_KEEP_LOGS=<n> keeps another number; 0 keeps them all.
        {
            int keep = 20;
            if (const char* v = std::getenv("DT_KEEP_LOGS"); v && *v) keep = std::atoi(v);
            std::filesystem::path logs_dir;
            if (g_log_file_from_data_root) {
                logs_dir = dt_data_folder::InUse().root / "logs";
            } else if (rex::cvar::GetFlagByName("log_file").empty()) {
                logs_dir = rex::filesystem::GetExecutableFolder() / "logs";
            }
            // For the Debug page: where this run's log is. In the folder the
            // game names its logs in, it is the highest-numbered one, open by
            // now; with an explicit --log_file it is that file.
            if (!logs_dir.empty()) {
                g_shown_logs_dir = logs_dir;
                std::error_code ec;
                int last = 0;
                for (const auto& entry : std::filesystem::directory_iterator(logs_dir, ec)) {
                    const std::string stem = entry.path().stem().string();
                    if (!entry.is_regular_file(ec) || !stem.starts_with("daytona_")) continue;
                    if (auto number = ParseInt(std::string_view(stem).substr(8)); number && *number > last) {
                        last = *number;
                        g_shown_log_name = entry.path().filename().string();
                    }
                }
            } else if (const std::filesystem::path named = rex::to_path(rex::cvar::GetFlagByName("log_file"));
                       !named.empty()) {
                g_shown_logs_dir = named.parent_path();
                g_shown_log_name = rex::path_to_utf8(named.filename());
            }
            if (!logs_dir.empty() && keep > 0) {
                if (const int removed = PruneOldLogs(logs_dir, keep); removed > 0) {
                    REXLOG_WARN("logs: removed {} old log file(s) from {}; the newest {} are kept "
                                "(DT_KEEP_LOGS=0 keeps them all)",
                                removed, rex::path_to_utf8(logs_dir), keep);
                }
            }
        }

        // By-name set: this cvar's storage moved into the rexgpu-xenos plugin
        // DLL with the SDK's v0.9 GPU split, so the link-time REXCVAR_SET
        // macro can no longer reach it. The v0.9 deferred-registration cvar
        // semantics apply the value when the plugin registers the flag.
        rex::cvar::SetFlagByName("gpu_allow_invalid_fetch_constants", "true");

        // Since the SDK's v0.9 GPU-plugin split an empty gpu_plugin means
        // headless. This branch defaults to `plume`, which does NOT draw: it
        // supplies the three things a GPU is besides a renderer (the vblank tick
        // and its interrupt, the register window at 0x7FC80000, and draining the
        // ring) and discards the draws, because dt_plume has already recorded
        // them off the D3D9 hooks. See src/gpu_plume/plugin.cpp.
        //
        // `--gpu_plugin=xenos` is the no-rebuild A/B against Xenos emulation and
        // pairs with DT_PLUME=0. An explicit --gpu_plugin (cvar non-empty by
        // now) still takes precedence over both.
        if (config.gpu_plugin.empty()) {
            // DT_PLUME_NOGPU=1 leaves it empty, i.e. genuinely headless: no GPU
            // plugin of any kind. That is a DIAGNOSTIC, not a shipping mode --
            // it is the experiment that established what the plume plugin has to
            // supply. With nothing supplying the vblank tick, the register
            // window and the ring drain, the guest gets through boot and shader
            // creation and then HANGS before the first draw. Expect that; it is
            // the measurement, not a regression.
            if (std::getenv("DT_PLUME_NOGPU") != nullptr) {
                REXLOG_WARN("DT_PLUME_NOGPU: no GPU plugin at all -- the guest is "
                            "expected to hang before the first draw");
            } else {
                config.gpu_plugin = "plume";
            }
        }

        REXLOG_WARN("{}", DaytonaCommitStamp());
        for (const std::string& note : g_ini_warnings) REXLOG_WARN("daytona.ini: {}", note);
        for (const std::string& note : g_ini_notes) REXLOG_WARN("daytona.ini: {}", note);
        if (!g_ini_retired_reverse.empty()) {
            REXLOG_WARN("daytona.ini: [Wheel] force_feedback_reverse = {} is ignored: it was retired on "
                        "2026-12-14. A collision now pushes the way force_feedback_reverse = true did (the "
                        "first real wheel to report, a Thrustmaster T300RS, needed that); "
                        "force_feedback_flip_push = true turns it around. Save to config renames the line.",
                        g_ini_retired_reverse);
        }

        g_native_renderer = config.gpu_plugin == "plume";
        // The frame-rate mode ([Display] refresh_rate) paces off the native renderer's vblank.
        dt_fps_blend::SetNativeRenderer(g_native_renderer);
        if (!g_native_renderer && dt_fps_blend::Setting() != "60") {
            REXLOG_WARN("daytona.ini: refresh_rate = {} needs the native renderer; with "
                        "--gpu_plugin=xenos the game is drawn 60 times a second.", dt_fps_blend::Setting());
        }
        if (config.gpu_plugin == "plume") {
            for (const GpuPluginIniSetting& setting : g_ini_gpu_plugin_only) {
                // The keys of these the native renderer has its own answer to:
                // the scale (it says what it made of it when it creates its frame
                // target) and vsync ([Display] vsync also goes to dt_plume::SetVsync
                // in LoadDaytonaIni; until 2026-12-18 this said it did nothing).
                if (setting.cvar == "resolution_scale" || setting.cvar == "vsync" ||
                    setting.cvar == "anisotropic_override") {
                    continue;
                }
                REXLOG_WARN("daytona.ini: {} has no effect on the native renderer (it belongs "
                            "to the Xenos GPU plugin, --gpu_plugin=xenos only)", setting.text);
            }
        }

        // An explicit --gpu_plugin=xenos means "render through Xenos emulation".
        // Since the native renderer became the default, that flag ALONE ran both
        // renderers against the same window, and the process died silently ~4s
        // after launch with nothing in the log (measured 2026-08-09; the old
        // "no-rebuild A/B" recipe predates the default flip). The referee
        // configuration is xenos + no dt_plume, so choosing xenos now implies
        // it -- loudly, because silent config states are how this port gets
        // unfixable bug reports.
        if (config.gpu_plugin == "xenos") {
            const char* p = std::getenv("DT_PLUME");
            if (p != nullptr && std::atoi(p) != 0) {
                REXLOG_ERROR("--gpu_plugin=xenos with DT_PLUME=1 forced: BOTH renderers will "
                             "fight over one window. This combination is known to die silently "
                             "seconds after launch. Unset DT_PLUME unless you are debugging "
                             "exactly this conflict.");
            } else {
                dt_plume::ForceDisable();
                REXLOG_WARN("--gpu_plugin=xenos: rendering through Xenos emulation; the native "
                            "renderer is OFF for this run. (This is the referee configuration; "
                            "no DT_PLUME=0 needed.)");
            }
        }

        // Audio backend.
        //
        // The guest treats audio-device init failure as FATAL -- it calls
        // KeBugCheckEx and the process dies at startup, after the window appears
        // but before anything renders, which reads as a graphics crash. The
        // stock SDL backend reports exactly that failure when no default
        // playback device can be opened, and that is not an exotic state: a
        // machine whose display has slept has usually taken its HDMI audio
        // endpoint with it, and a player who unplugged their headphones has no
        // default device either. Either way the game died at the title.
        //
        // So the default is ResilientAudioSystem: SDL when a device opens, the
        // silent driver when it does not, and an ERROR line that says so. The
        // old objection to falling back -- that a silent substitution turns "my
        // sound is broken" into an invisible config state -- is right, and it
        // argues for being loud about it, not for exiting.
        //
        // DT_NOAUDIO=1 still forces silence outright, and remains what unattended
        // runs should use: it never opens a device at all, so it cannot be
        // affected by one disappearing mid-run.
        //
        // ReXApp::SetupPresentation() assigns the SDL backend and THEN calls
        // OnPreSetup(config_), so overriding here wins without touching the SDK
        // that the other six ports share.
        if (std::getenv("DT_NOAUDIO")) {
            config.audio_factory = REX_AUDIO_BACKEND(dt_null_audio::NullAudioSystem);
            REXLOG_WARN("DT_NOAUDIO set -- using the silent null audio backend. "
                        "There will be NO SOUND; this is for unattended runs.");
        } else {
            config.audio_factory = REX_AUDIO_BACKEND(dt_null_audio::ResilientAudioSystem);
        }

        // Non-game runtime settings are baked into the binary (not exposed in
        // the .ini, which carries only user-facing game settings): a full
        // content license, and keyboard/mouse input on with the mouse left
        // uncaptured.
        SetCvarInt("license_mask", 1);
        SetCvarBool("mnk_mode", true);
        SetCvarBool("mnk_mouse_capture", false);

        // Daytona relies on CPU readback of render-to-texture resolves for
        // correct rendering (missing/garbled geometry otherwise). The readback
        // cvars are split per backend, and each backend only defines (links) its
        // own pair, so select by the compile-time BACKEND macro (not the OS):
        // a Windows+Vulkan build still defines _WIN32 but links no d3d12_* cvars.
        // NB: the shared `readback_memexport` already defaults true, so the
        // memexport set is belt-and-suspenders; `readback_resolve` defaults to
        // "none" (disabled), so the resolve set is what actually restores parity
        // and was the regression when the D3D12-only sets were _WIN32-guarded.
        // DIAGNOSTIC escape (Deck perf investigation 2026-06-22): DT_NO_READBACK=1
        // skips forcing the per-frame CPU readback (expensive on the Deck APU) to
        // measure its cost + whether daytona still renders correctly without it
        // (post-SDK-fixes). No env => current behavior.
        if (!std::getenv("DT_NO_READBACK")) {
#if REX_HAS_D3D12
        rex::cvar::SetFlagByName("d3d12_readback_memexport", "true");
        rex::cvar::SetFlagByName("d3d12_readback_resolve", "true");
#elif REX_HAS_VULKAN
        rex::cvar::SetFlagByName("vulkan_readback_memexport", "true");
        rex::cvar::SetFlagByName("vulkan_readback_resolve", "true");
#endif
        }

#if REX_HAS_VULKAN
        // Daytona's 3D scenes z-fight badly on the default Vulkan render-target
        // path: the host depth buffer can't reproduce Xenos float24 depth
        // precision, so coplanar surfaces (road markings, guardrails, billboards)
        // flicker. The pixel-shader-interlock (FSI) path emulates EDRAM (including
        // float24 depth) accurately and largely resolves it, so force it on.
        //
        // ...EXCEPT on macOS/MoltenVK, where the FSI/EDRAM path renders the 3D
        // scene dark/underlit AND adds a doubled "top-band" artifact across the
        // top ~15% of the frame (a MoltenVK SPIRV-Cross->MSL execution bug in the
        // EDRAM path; native Vulkan is unaffected). The default host render-target
        // path is bright and clean there, so leave Mac on it. Set DT_FORCE_FSI=1
        // to override and re-test FSI on Mac once that MoltenVK bug is fixed.
#if REX_PLATFORM_MAC
        if (std::getenv("DT_FORCE_FSI")) {
            rex::cvar::SetFlagByName("render_target_path_vulkan", "fsi");
        }
#else
        // DIAGNOSTIC escape (Deck perf investigation 2026-06-22): DT_RT_HOST=1 skips
        // forcing the FSI/EDRAM path (expensive on the Deck) so it uses the cheaper
        // host render-target path (like Mac) -- to measure perf + whether z-fighting
        // is now tolerable/fixed. No env => current behavior (FSI forced).
        if (!std::getenv("DT_RT_HOST")) {
            rex::cvar::SetFlagByName("render_target_path_vulkan", "fsi");
        }
#endif

        // MoltenVK computes implicit texture LOD/gradients inconsistently across a
        // quad's two triangles, drawing diagonal mip-seam lines along quad diagonals
        // (worst on reflective surfaces like the cars' glass). Forcing pixel-shader
        // texture fetches to explicit (non-gradient) LOD removes the seams. Native
        // Vulkan is unaffected, so this is macOS-only.
#if REX_PLATFORM_MAC
        rex::cvar::SetFlagByName("pixel_shader_explicit_lod", "true");
#endif
#endif
    }

    // The SDK's own ImGui drawer (--gpu_plugin=xenos; under the native renderer
    // the app builds its own drawer and passes AddOverlayFonts to it directly).
    void OnConfigureFonts(ImFontAtlas* atlas) override { AddOverlayFonts(atlas); }

    void OnCreateDialogs(rex::ui::ImGuiDrawer* drawer) override {
        if (ini_settings_.debug_overlay) {
            debug_dialog_ = std::make_unique<DaytonaDebugDialog>(drawer);
        }
    }

    bool OnSaveSettings() override { return SaveDaytonaIni(overlay_config_path_); }

    // Quit the way the title-bar close button does (OnClosing). Callable from
    // any thread: the overlay button runs on the render thread, the pad hold
    // and DT_QUIT_AFTER on SDL's timer thread.
    void RequestQuit(const char* source) {
        REXLOG_WARN("Quit requested ({})", source);
        app_context().CallInUIThread([this] {
            if (settings_menu_) settings_menu_->SaveNow();   // quit from the open menu
            if (!MayEnd()) return;
            EndIfDamageShown();
            dt_menu::StopMusicWork();
            CloseWindow();
        });
    }

    // The window's close button or Alt+F4, with the new settings menu open: its changes are kept, as when it closes.
    // (RequestClose does not come by here. Nor does a Windows shutdown or log-off, which ends the program where it
    // stands: an exchange of the files that this cuts off is put right at the next start.)
    bool OnWindowCloseRequested() override {
        if (settings_menu_) settings_menu_->SaveNow();
        if (!MayEnd()) return false;
        EndIfDamageShown();
        dt_menu::StopMusicWork();
        return true;
    }

    // The set-up window has said that the game is damaged, and no other was set up since: the program ends with the
    // code that a message box would have ended it with.
    void EndIfDamageShown() {
        if (!damage_shown_) return;
        StopSetupFrames();
        rex::FlushAndEndProcess(dt_game_files::kDamaged);
    }

    void CloseWindow() {
        if (rex::ui::Window* w = window()) w->RequestClose();
    }

    // Every way out asks this first (UI thread). False while the set-up window's update is exchanging the program's
    // files: the window then stays and closes by itself as soon as that is over, or after 15 s (an exchange that was
    // cut off is put right at the next start: FinishUpdate). When the install failed it stays, to say so.
    bool MayEnd() {
        using clock = std::chrono::steady_clock;
        if (recomp::update::HoldExit()) {
            using daytona::launcher::LauncherDialog;
            LauncherDialog* const dialog = end_asked_ != clock::time_point{} ? LauncherDialog::instance() : nullptr;
            if (dialog == nullptr) return true;
            const auto ended = dialog->HowTheExchangeEnded();
            if (ended == LauncherDialog::AfterExchange::kDone) {
                REXLOG_WARN("update: the files are in place; closing now");
                return true;
            }
            recomp::update::ReleaseExit();
            if (ended == LauncherDialog::AfterExchange::kFailed) {
                REXLOG_WARN("update: the install failed; the window stays open to say so");
                end_asked_ = {};
                return false;
            }
        }
        if (end_asked_ == clock::time_point{}) {
            end_asked_ = clock::now();
            REXLOG_WARN("update: asked to close while the files are being exchanged; waiting for that");
            if (auto* dialog = daytona::launcher::LauncherDialog::instance()) dialog->WillClose();
        }
        if (clock::now() - end_asked_ >= std::chrono::seconds(15)) {
            REXLOG_WARN("update: the exchange of the files did not end in 15 s; closing now");
            return true;
        }
        if (!end_retry_) {
            end_retry_ = SDL_AddTimer(
                             100,
                             [](void* self, SDL_TimerID, Uint32) -> Uint32 {
                                 auto* app = static_cast<DaytonaApp*>(self);
                                 app->app_context().CallInUIThread([app] {
                                     app->end_retry_ = false;
                                     if (app->MayEnd()) app->CloseWindow();
                                 });
                                 return 0;   // one shot
                             },
                             this) != 0;
        }
        return false;
    }

    // The Start+Select chord: open/close the settings overlay, and quit when
    // it is held for kChordQuitHold. On every system since v1.2.3; before that
    // an SDL event watch in OnPostSetup did it on Linux and macOS, which read
    // pad events only, so the keyboard's Start and Back keys made no chord
    // there while the input system still held them back from the game.
    //
    // On Windows a watch cannot do it: daytona.exe and rexruntime.dll each link their own static
    // copy of SDL3 (the exe imports no SDL_ symbol from the DLL), the window
    // and the pads live in the DLL's copy, and a watch registered from here
    // lands on the exe's copy, which never sees an event. v1.1.8 to v1.1.10
    // shipped that way, so the chord did nothing on Windows (GitHub issue #12).
    //
    // So the chord is read where the game reads its pads: the SDK's input
    // system. Called from the overlay's pre-draw hook (render thread, once a
    // present) and throttled to kChordPoll, which is far below a deliberate
    // two-button press and keeps the cost to a few locked reads a second.
    //
    // Two things follow from reading the MERGED state rather than SDL events:
    //  - the keyboard's Start and Back keys (Return and Tab by default) make
    //    the same chord, because the keyboard driver is merged into user 0;
    //  - the keyboard/mouse driver hands out its mouse movement once per read,
    //    so with mnk_mouse_capture on a read from here would eat movement meant
    //    for the game. The chord is not read then; F4 still works.
    //
    // The RAW state is read (GetRawState): while the overlay is open it has
    // the gamepads and the game reads an untouched pad, but the chord must
    // still close it and the 3 s hold must still quit.
    void PollPadChord() {
        using clock = std::chrono::steady_clock;
        constexpr auto kChordPoll = std::chrono::milliseconds(50);
        constexpr auto kChordQuitHold = std::chrono::milliseconds(3000);
        const auto now = clock::now();
        if (now - chord_last_poll_ < kChordPoll) return;
        chord_last_poll_ = now;
        if (rex::cvar::Query<bool>("mnk_mouse_capture")) return;
        rex::Runtime* rt = runtime();
        auto* input =
            rt ? static_cast<rex::input::InputSystem*>(rt->input_system()) : nullptr;
        if (input == nullptr) return;

        constexpr uint16_t kChord =
            rex::input::X_INPUT_GAMEPAD_START | rex::input::X_INPUT_GAMEPAD_BACK;
        bool down = false;
        for (uint32_t user = 0; user < 4 && !down; ++user) {
            rex::input::X_INPUT_STATE state = {};
            // 0 is X_ERROR_SUCCESS; the macro itself only expands inside rex::.
            if (input->GetRawState(user, &state) != 0) continue;
            const uint16_t buttons = state.gamepad.buttons;
            // Once, for a log that has to say how far a press got (#12).
            if (buttons != 0 && !chord_button_seen_) {
                chord_button_seen_ = true;
                REXLOG_WARN("input: first button press read through the SDK input system "
                            "(user {})", user);
            }
            down = (buttons & kChord) == kChord;
        }

        if (!down) {
            chord_down_ = false;
            return;
        }
        if (!chord_down_) {
            chord_down_ = true;   // edge-trigger: once per chord press
            chord_quit_sent_ = false;
            chord_since_ = now;
            const int pending = overlay_toggle_requests_.fetch_add(1) + 1;
            REXLOG_WARN("input: Start+Back chord -- settings overlay toggle requested ({} "
                        "pending); holding it 3 s quits",
                        pending);
            return;
        }
        if (!chord_quit_sent_ && now - chord_since_ >= kChordQuitHold) {
            chord_quit_sent_ = true;
            RequestQuit("Start+Back held");
        }
    }

    void OnPostSetup() override {
        daytona_debug::SetStage(daytona_debug::AppStage::kPostSetup);
        // The music folder's songs in place of the game's own: the game's files are mounted
        // by now and the game has not started, so nothing has opened them yet.
        if (rex::Runtime* rt = runtime()) dt_music::Apply(rt->file_system());
        // The settings dialog draws with the overlay font (see "The overlay's
        // font"); the fonts themselves are added when a drawer is created.
        rex::ui::SetSettingsOverlayFontPicker(&PickSettingsFont);
        // What the dialog lists, and this port's own Display rows (see "The F4
        // overlay, tidied for a player").
        rex::ui::SetSettingsOverlayHiddenCvars(&OverlayHidesCvar);
        rex::ui::SetSettingsOverlayAdvancedCvars(&OverlayCvarIsAdvanced);
        rex::ui::SetSettingsOverlayCvarLabels(&OverlayCvarLabel);
        rex::ui::SetSettingsOverlayKeybindSharing(&OverlayKeybindsMayShare);
        rex::ui::SetSettingsOverlayDisplayRows(&DrawOverlayDisplayRows);
        // F4 > Input > Steering wheel: the wheel set up by pressing (wheel_ui).
        rex::ui::SetSettingsOverlaySection("Input/Steering wheel",
                                           &DaytonaSettingsDialog::DrawWheelSection);
        // F4 > Debug: the log switches and the log file, for a report.
        rex::ui::SetSettingsOverlaySection("Debug", &DaytonaSettingsDialog::DrawDebugSection);
        // "Reset all to defaults" also resets the rows that are not SDK cvars
        // (settings text size, frame rate, aspect ratio, HUD position, internal
        // resolution), to what a new daytona.ini has.
        rex::ui::SetSettingsOverlayResetHandler([] {
            wheel_ui::StopCapture("");   // the wheel settings it would write were just reset
            const NativeIniSettings fresh = NewFileNativeSettings();
            const bool rate_changed = g_ini_picked.rate != fresh.rate;
            g_ini_picked = fresh;
            dt_aspect::SetHudPosition(g_ini_picked.hud);
            // The shape and the resolution apply at once too (native renderer).
            dt_aspect::SetLive(g_ini_picked.aspect);
            if (dt_plume::Enabled()) dt_plume::SetInternalResolutionScale(uint32_t(g_ini_picked.scale));
            // The frame rate applies at once, as when it is picked in its row.
            if (rate_changed) dt_fps_blend::Set(g_ini_picked.rate);
        });
        // Keyboard input is handled by the SDK's built-in MnK driver, with this
        // port's own default keys (SetKeyboardDefaults; all rebindable via the
        // keybind_* cvars). We intentionally do
        // NOT register a game-specific keyboard driver: the old one (removed:
        // src/keyboard_driver.*) was a stale Crazy-Taxi mapping that put WASD AND
        // arrows on the D-pad, and since the InputSystem MERGES every connected
        // driver it double-drove the stick (MnK) and the D-pad (ours) at once.

        // One window, not two. The native renderer owns its own swapchain and
        // used to create its own window for it, so the port put a second window
        // on screen beside this one -- and this is the one that matters: input
        // is attached to it, F11 belongs to it, and closing it shuts the game
        // down. Hand the renderer this window's native handle and it presents
        // into it instead.
        //
        // Here rather than in OnPreSetup because the window does not exist until
        // SetupPresentation has run, and before the first frame because the
        // swapchain is built from whatever handle the renderer has by then.
        // (Already done when the set-up window was shown first: it draws
        // through the renderer.)
        AttachRendererToWindow();

        // The GPU plugin is loaded by now, so its cvars exist if it has them; where
        // it brought no "vsync", the settings' VSync box gets one of the port's own.
        RegisterNativeVsyncSetting();
        // The GPU plugin is loaded by now, so its cvars exist if it has them.
        // Under plume OnPreSetup has already said these keys do nothing.
        for (const GpuPluginIniSetting& setting : g_ini_gpu_plugin_only) {
            if (rex::cvar::GetFlagInfo(setting.cvar) != nullptr) {
                REXLOG_WARN("daytona.ini: {} applied ({} = {})", setting.text, setting.cvar,
                            rex::cvar::GetFlagByName(setting.cvar));
            }
        }

        // What every setting is as the game starts: "Save to config" keeps only what
        // changes from here on (g_cvar_baseline).
        TakeCvarBaseline();

        // DT_SAVE_INI=1: do what the overlay "Save to config" button does, once,
        // at boot. Lets an unattended run prove the save round trip against the
        // real cvars without a click (see DT_OVERLAY_OPEN below).
        if (const char* save = std::getenv("DT_SAVE_INI"); save && save[0] == '1') {
            // DT_SAVE_PICK=<aspect>,<scale>: as if those were picked in the
            // overlay's Display rows first ("21:9,2").
            if (const char* pick = std::getenv("DT_SAVE_PICK")) {
                const std::string_view text(pick);
                const size_t comma = text.find(',');
                g_ini_picked.aspect = Trim(text.substr(0, comma));
                if (comma != std::string_view::npos) {
                    if (auto n = ParseInt(text.substr(comma + 1))) {
                        g_ini_picked.scale = ClampInt(*n, 0, 8);   // 0 = window
                        if (*n >= 1 && rex::cvar::GetFlagInfo("resolution_scale") != nullptr) {
                            rex::cvar::SetFlagByName("resolution_scale", std::to_string(*n));
                        }
                    }
                }
            }
            SaveDaytonaIni(overlay_config_path_);
        }

        // The overlay. The SDK stands up its ImGui stack in exactly two modes:
        // presenter mode (a graphics provider draws it) and fully-headless
        // detached mode (config.graphics == nullptr). Under plume there is a
        // THIRD state -- a GPU plugin exists for the vblank/ring bookkeeping
        // but declines presentation -- and in that state the SDK creates
        // NEITHER the drawer NOR the F4 bind. That is why F4 "did nothing":
        // there was no bind registered at all. So the app owns the whole
        // stack: its own ImGuiDrawer + the renderer's ImmediateDrawer, its own
        // settings dialog, its own binds; dt_plume composites it every present.
        if (imgui_drawer() == nullptr) {
            // (Already made when the set-up window was shown first.)
            EnsureOverlayStack();
            // The dialog list is mutated on the RENDER thread (pre-draw hook),
            // never in the key callback: AddDialog/RemoveDialog from the UI
            // thread would race the Draw that iterates the list. The bind just
            // counts requests; parity decides open vs close, so a double-press
            // between two presents nets out instead of desyncing.
            fullscreen_saved_ = rex::cvar::GetFlagByName("fullscreen");
            // While the settings dialog is up it is navigated with the gamepad
            // (the drawer feeds the pads to ImGui), so the game must not see
            // them: its gamepad drivers answer "untouched" for as long as the
            // drawer says a dialog has the pads. The keyboard driver is not
            // asked, so the keyboard plays on as before. (The SDK does this
            // itself for a drawer of its own; this one is the app's.)
            if (rex::Runtime* rt = runtime()) {
                if (auto* input = static_cast<rex::input::InputSystem*>(rt->input_system())) {
                    g_pad_claim_drawer.store(overlay_imgui_.get());
                    // With [Display] menu_pauses_game the game is held while a screen
                    // is up, and every device is the screen's: the pads, and the
                    // keyboard and mouse too (dt_freeze.h). A key or button still held
                    // when the game carries on stays hidden from it until let go.
                    input->SetGamepadsClaimedCallback([] {
                        const rex::ui::ImGuiDrawer* drawer = g_pad_claim_drawer.load();
                        return (drawer != nullptr && drawer->HasGamepadNavigation()) ||
                               dt_freeze::InputClaimed() || dt_menu::InputClaimed();
                    });
                    // (The new settings menu has every device for as long as it is open,
                    // held game or not; the old one leaves the keyboard to the game.)
                    input->SetKeyboardClaimedCallback(
                        [] { return dt_freeze::InputClaimed() || dt_menu::InputClaimed(); });
                    // The Achievements list takes every device, keyboard and
                    // wheel included (see g_achievements_open).
                    input->SetActiveCallback([] {
                        if (g_overlay_text_entry.load(std::memory_order_acquire)) return false;
                        return !g_achievements_open.load(std::memory_order_acquire) ||
                               t_achievements_poll;
                    });
                }
                // ── Achievements ─────────────────────────────────────────
                // The SDK keeps the achievements (the list from the player's
                // own game files, the unlocks in <user data>/achievements) and
                // has the list and the "unlocked" toast, but wires them to a
                // drawer of its own, which the native renderer does not have.
                // So the game's Achievements entry (XamShowAchievementsUI) found
                // "no host UI registered", answered success and never sent the
                // "closed" notice: the Main Menu froze, which is why this port
                // had a stand-in for the call from August 2026. Here the same
                // SDK dialogs are put on this port's overlay. The game asks on
                // its own thread; the list is made by the pre-draw hook, like
                // every dialog of this overlay (UpdateAchievementsUi). With the
                // new settings menu the list is a page of that instead.
                if (rex::system::KernelState* kernel = rt->kernel_state()) {
                    kernel->set_show_achievements_ui(
                        [this](uint32_t, std::function<void()> on_closed) {
                            if (settings_menu_) {
                                return settings_menu_->ShowAchievementsForGame(std::move(on_closed));
                            }
                            std::lock_guard<std::mutex> lock(achievements_mutex_);
                            if (achievements_asked_ || g_achievements_open.load()) {
                                return false;   // already up: the SDK reports it closed
                            }
                            achievements_asked_ = true;
                            achievements_on_closed_ = std::move(on_closed);
                            // From this moment, not from the next present: the
                            // press that chose the menu entry is still held.
                            g_achievements_open.store(true, std::memory_order_release);
                            REXLOG_WARN("achievements: the game asked for the list");
                            return true;
                        });
                }
            }
            rex::ui::RegisterBind("bind_achievements", "F7", "Toggle achievements overlay", [this] {
                achievements_key_requests_.fetch_add(1);
            });
            // The chord is read by PollPadChord, from this overlay's pre-draw hook.
            ReserveSettingsChord();
            chord_polled_ = true;
            dt_stick::RefreshSettings();   // what daytona.ini said, before the game's first frame
            if (g_new_settings_menu) MakeSettingsMenu();
            dt_plume::SetOverlayPreDraw([this] {
                dt_stick::RefreshSettings();     // a change on the settings screen, at once
                wheel_ui::AbandonIfLeft();       // an Assign whose page is no longer shown
                ShowStartupHint();
                UpdateAchievementsUi();
                SendOverlayNoticeIfRace();
                SendOverlayGoneIfDue();
                UpdateFreeze();
                RefreshDisplay();
                // F11 is remembered for the next start without a "Save to
                // config": only that one line of daytona.ini is written, when
                // the window really went into or out of fullscreen in this run.
                // (The setting alone changing, as "Reset all to defaults" does,
                // waits for "Save to config" like every other setting.)
                if (std::string now = rex::cvar::GetFlagByName("fullscreen");
                    now != fullscreen_saved_ && window() != nullptr &&
                    ParseBool(now) == std::optional<bool>(window()->IsFullscreen())) {
                    fullscreen_saved_ = std::move(now);
                    // (A change made in the new settings menu is written when that closes.)
                    if (!settings_menu_ || !settings_menu_->ChangedFullscreen(fullscreen_saved_)) {
                        SaveDaytonaIniKey(overlay_config_path_, "display", "fullscreen",
                                          fullscreen_saved_);
                    }
                }
                // The new settings menu reads its own key and pad shortcuts, opens and
                // closes. Nothing below is for it: that is the old dialog's.
                if (settings_menu_) {
                    settings_menu_->Frame();
                    return;
                }
                // Before the toggle count is read below, so a chord press
                // opens the dialog on this same present.
                PollPadChord();
                // (Until 2026-12-07 this hook also stamped overlay_scale onto
                // the settings dialog's child windows, because the SDK set it
                // on the outer window only. The dialog now pushes the overlay
                // font instead, which the child panes inherit.)
                const int toggles = overlay_toggle_requests_.exchange(0);
                if (toggles == 0) return;
                // Logged at warn (the default level), like the lines in the
                // bind and the pad watch below: GitHub issue #12 could not be
                // diagnosed because nothing between a key press and this
                // point wrote to the log. A toggle is a rare, deliberate act.
                if ((toggles & 1) == 0) {
                    REXLOG_WARN("overlay: {} toggle requests since the last present cancel out -- "
                                "settings dialog stays {}",
                                toggles, overlay_settings_ ? "open" : "closed");
                    return;
                }
                REXLOG_WARN("overlay: {} toggle request(s) -- settings dialog {}", toggles,
                            overlay_settings_ ? "closing" : "opening");
                if (overlay_settings_) {
                    overlay_settings_.reset();
                    NoteOverlayScreen(false);
                } else {
                    NoteOverlayScreen(true);
                    overlay_settings_ = std::make_unique<DaytonaSettingsDialog>(
                        overlay_imgui_.get(), overlay_config_path_,
                        [this] { RequestQuit("overlay button"); }, UpdaterConfig(), [this] {
                            // F4 > Check for updates > Quit and update (Windows): the
                            // new start opens the set-up window's Updates page, which
                            // installs with this game gone.
                            if (!daytona::launcher::RestartOnUpdatePage(UpdaterConfig())) return false;
                            RequestQuit("overlay: quit and update");
                            return true;
                        });
                    overlay_settings_->SetSaveHandler([this] {
                        std::string why;
                        if (SaveDaytonaIni(overlay_config_path_, &why)) {
                            overlay_settings_->SetSaveNotice("Saved", false);
                        } else {
                            overlay_settings_->SetSaveNotice("NOT saved: " + why, true);
                        }
                    });
                    // B on a gamepad, with nothing left to back out of: one
                    // more toggle request, taken at the next present like F4's.
                    overlay_settings_->SetCloseHandler([this] {
                        const int pending = overlay_toggle_requests_.fetch_add(1) + 1;
                        REXLOG_WARN("overlay: closed from the gamepad (B) ({} pending for the "
                                    "next present)",
                                    pending);
                    });
                }
                UpdateFreeze();   // on this same present
            });
            // (The new menu's key is F4 in every game that has it, and is not changed.)
            if (!settings_menu_) {
                rex::ui::RegisterBind("bind_settings", "F4", "Toggle settings overlay", [this] {
                    const int pending = overlay_toggle_requests_.fetch_add(1) + 1;
                    REXLOG_WARN("overlay: settings bind fired ({} pending for the next present)",
                                pending);
                });
            }
            // DT_OVERLAY_OPEN=1: open the settings dialog at boot. Unattended
            // drills verify the overlay from a screenshot without injecting a
            // keypress -- focus-stealing is exactly what modern Windows (and
            // this project's own input-injection rules) refuse.
            if (const char* open = std::getenv("DT_OVERLAY_OPEN"); open && open[0] == '1') {
                if (settings_menu_) settings_menu_->RequestOpen();
                else overlay_toggle_requests_.fetch_add(1);
            }
        }

        // One line for the log: the key each window-level bind (settings, fullscreen)
        // answers to in this run, read back from the bind itself. These binds are
        // registered late (the fullscreen one with the window, the settings one just
        // above), after daytona.ini and the command line were read, and take a saved
        // key from the SDK's store of values for settings that did not exist yet; this
        // line is how a log shows that the saved key arrived. A name the key table does
        // not know (they are case-sensitive: "F6", not "f6") leaves the bind dead, and
        // the line says so.
        {
            std::string text;
            for (const std::string& name : rex::cvar::ListFlagsByCategory("Input/Keybinds/System")) {
                const std::string key = rex::cvar::GetFlagByName(name);
                if (!text.empty()) text += ", ";
                text += name + " = " + (key.empty() ? "(unbound)" : key);
                if (!key.empty() && rex::ui::ParseVirtualKey(key) == rex::ui::VirtualKey::kNone) {
                    text += " (not a key name, so this bind does nothing)";
                } else if (rex::cvar::HasNonDefaultValue(name)) {
                    text += " (changed from " + rex::cvar::GetFlagInfo(name)->default_value + ")";
                }
            }
            REXLOG_WARN("keys: {}", text.empty() ? "no window-level binds in this run" : text);
        }

        // DT_KEY_TEST="50:F6 54:F4": that many seconds from here, hand the app's key-down
        // handler (ReXApp::OnKeyDown, where the window delivers a pressed key) an event for
        // the named key, on the UI thread, and log whether a bind took it. An unattended
        // run can then show which key the settings answer to after a rebind. Nothing is
        // sent to any window; what it leaves out is the operating system delivering the
        // key to the window.
        if (const char* script = std::getenv("DT_KEY_TEST"); script && *script) {
            std::vector<std::pair<double, std::string>> keys;
            const std::string_view text(script);
            for (size_t at = 0; at < text.size();) {
                const size_t end = std::min(text.find(' ', at), text.size());
                const std::string_view item = text.substr(at, end - at);
                at = end + 1;
                const size_t colon = item.find(':');
                if (colon == std::string_view::npos) continue;
                if (auto seconds = ParseDouble(item.substr(0, colon))) {
                    keys.emplace_back(*seconds, std::string(item.substr(colon + 1)));
                }
            }
            std::sort(keys.begin(), keys.end());
            std::thread([this, keys] {
                const auto t0 = std::chrono::steady_clock::now();
                for (const auto& [seconds, name] : keys) {
                    std::this_thread::sleep_until(
                        t0 + std::chrono::milliseconds(static_cast<int64_t>(seconds * 1000.0)));
                    // "50:F7:2000" holds it that many milliseconds: the key-down comes
                    // again and again, as the keyboard repeats it.
                    const size_t colon = name.find(':');
                    const std::string key = name.substr(0, colon);
                    const int hold = colon == std::string::npos ? 0 : std::atoi(name.c_str() + colon + 1);
                    for (int ms = 0; ms <= hold; ms += 33) {
                        if (ms > 0) std::this_thread::sleep_for(std::chrono::milliseconds(33));
                        app_context().CallInUIThread([this, name = key, repeat = ms > 0, last = ms + 33 > hold] {
                            rex::ui::KeyEvent e(window(), rex::ui::ParseVirtualKey(name), 1, repeat, false,
                                                false, false, false);
                            // Through the listener interface, as the window calls it: the
                            // new settings menu is in front of the binds and keeps its key.
                            if (settings_menu_) settings_menu_->TapKey(e, last);
                            if (e.is_handled()) {
                                REXLOG_WARN("DT_KEY_TEST: {} was {}; the settings menu took it", name,
                                            repeat ? "repeated" : "tapped");
                                return;
                            }
                            static_cast<rex::ui::WindowInputListener*>(this)->OnKeyDown(e);
                            REXLOG_WARN("DT_KEY_TEST: a key-down for {} was handed to the key binds ({})",
                                        name, e.is_handled() ? "a bind ran" : "no bind took it");
                        });
                    }
                }
            }).detach();
        }

        // Start+Select opens settings on a pad, because a Deck in Game Mode
        // has no F4. Gamepad button events are already in SDL's queue (the
        // SDK's input driver is SDL); the watch synthesizes an F4 key press
        // down the normal event path, so the SDK's own keybind does the rest.
        // An event watch, not a hook: watches see events without eating them,
        // so the guest still gets Start and Select as normal buttons.
        //
        // Holding the chord for kQuitHoldMs quits (GitHub issue #5), from
        // before the overlay could be navigated with a pad and kept as the
        // way out that needs no menu. A one-shot SDL timer measures the hold, because no
        // event arrives while two buttons are simply held; releasing either
        // button (or losing the pad) cancels it.
        //
        // Not on Windows: there this file's SDL is a second copy that never
        // sees an event, so the watch would be dead code and its log lines
        // would never print. PollPadChord() does the job instead.
        //
        // Since v1.2.3 the watch only acts on the chord when the SDK owns the
        // overlay (--gpu_plugin=xenos): with this port's own overlay
        // PollPadChord reads it, as on Windows, and the watch is left with
        // its log lines.
#ifndef _WIN32
        if (!chord_polled_) ReserveSettingsChord();
        SDL_AddEventWatch(
            [](void* userdata, SDL_Event* e) -> bool {
                static constexpr Uint32 kQuitHoldMs = 3000;
                static bool start_down = false;
                static bool back_down = false;
                static bool fired = false;
                static SDL_TimerID quit_timer = 0;
                if (e->type == SDL_EVENT_GAMEPAD_REMOVED) {
                    start_down = back_down = fired = false;
                    if (quit_timer != 0) {
                        SDL_RemoveTimer(quit_timer);
                        quit_timer = 0;
                    }
                    return true;
                }
                // Where a press got to, for the log (GitHub issue #12: F4 and
                // the chord both "did nothing" and the log could not say how
                // far either had come). This watch sees every SDL event, so it
                // can say whether SDL delivered a key or a pad button at all;
                // the bind and the pre-draw hook above say the rest. Which key
                // is never logged except F4 itself, and nothing here repeats
                // per frame: one line for the first key, one per F4 press, one
                // each for the first pad button, the first Start and the first
                // Back, and one per chord.
                if (e->type == SDL_EVENT_KEY_DOWN) {
                    static bool key_seen = false;
                    if (!e->key.repeat) {
                        // Window id 0 means SDL had no window with keyboard
                        // focus; the SDK routes keys by window and drops those.
                        if (!key_seen) {
                            key_seen = true;
                            REXLOG_WARN("input: first key press reached SDL (window id {})",
                                        e->key.windowID);
                        }
                        if (e->key.scancode == SDL_SCANCODE_F4) {
                            REXLOG_WARN("input: F4 key down reached SDL (window id {})",
                                        e->key.windowID);
                        }
                    }
                    return true;
                }
                if (e->type != SDL_EVENT_GAMEPAD_BUTTON_DOWN &&
                    e->type != SDL_EVENT_GAMEPAD_BUTTON_UP) {
                    return true;
                }
                const bool down = (e->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN);
                if (down) {
                    static bool pad_seen = false;
                    static bool start_seen = false;
                    static bool back_seen = false;
                    if (!pad_seen) {
                        pad_seen = true;
                        REXLOG_WARN("input: first gamepad button press reached SDL");
                    }
                    if (e->gbutton.button == SDL_GAMEPAD_BUTTON_START && !start_seen) {
                        start_seen = true;
                        REXLOG_WARN("input: first Start press seen on a pad");
                    }
                    if (e->gbutton.button == SDL_GAMEPAD_BUTTON_BACK && !back_seen) {
                        back_seen = true;
                        REXLOG_WARN("input: first Back (Select) press seen on a pad");
                    }
                }
                if (static_cast<DaytonaApp*>(userdata)->chord_polled_) return true;
                if (e->gbutton.button == SDL_GAMEPAD_BUTTON_START) start_down = down;
                if (e->gbutton.button == SDL_GAMEPAD_BUTTON_BACK) back_down = down;
                if (start_down && back_down) {
                    if (!fired) {
                        fired = true;   // edge-trigger: once per chord press
                        SDL_Event key = {};
                        key.key.scancode = SDL_SCANCODE_F4;
                        key.key.key = SDLK_F4;
                        if (SDL_Window* const* w = SDL_GetWindows(nullptr)) {
                            if (w[0] != nullptr) key.key.windowID = SDL_GetWindowID(w[0]);
                        }
                        REXLOG_WARN("input: Start+Back chord on a pad -- sending F4 to window id "
                                    "{}; holding it 3 s quits",
                                    key.key.windowID);
                        key.type = SDL_EVENT_KEY_DOWN;
                        key.key.down = true;
                        if (!SDL_PushEvent(&key)) {
                            REXLOG_WARN("input: the chord's F4 was not queued: {}", SDL_GetError());
                        }
                        key.type = SDL_EVENT_KEY_UP;
                        key.key.down = false;
                        SDL_PushEvent(&key);
                        quit_timer = SDL_AddTimer(
                            kQuitHoldMs,
                            [](void* app, SDL_TimerID, Uint32) -> Uint32 {
                                static_cast<DaytonaApp*>(app)->RequestQuit("Start+Back held");
                                return 0;   // one shot
                            },
                            userdata);
                    }
                } else {
                    fired = false;
                    if (quit_timer != 0) {
                        SDL_RemoveTimer(quit_timer);
                        quit_timer = 0;
                    }
                }
                return true;
            },
            this);
#endif

        ArmQuitAfter();
    }

    // Start+Back belongs to the settings overlay, so the game must not act on a
    // Start or a Back that turns out to be half of it (seen: Back, a frame or two
    // ahead of Start, took the Main Menu back to the title screen). The SDK's
    // input system holds those two buttons back from the game for 58 ms: when
    // the other one follows within that time the game never hears of the
    // press, and a lone Start (pause) or Back reaches it that much later, which at
    // the game's 60 pad reads a second is four reads (67 ms). Every other button,
    // the sticks and the triggers go through at once. See InputSystem::ReserveChord.
    void ReserveSettingsChord() {
        auto hold_back = std::chrono::milliseconds(58);
        // DT_CHORD_HOLD_BACK=<ms> (test runs): another time; 0 is the game as it was before.
        if (const char* v = std::getenv("DT_CHORD_HOLD_BACK"); v && *v) {
            hold_back = std::chrono::milliseconds(std::clamp(std::atoi(v), 0, 500));
        }
        rex::Runtime* rt = runtime();
        auto* input = rt ? static_cast<rex::input::InputSystem*>(rt->input_system()) : nullptr;
        if (input == nullptr) return;
        if (hold_back.count() == 0) {
            REXLOG_WARN("input: DT_CHORD_HOLD_BACK=0 -- Start and Back reach the game at once, also "
                        "when they are pressed together for the settings overlay");
            return;
        }
        input->ReserveChord(rex::input::X_INPUT_GAMEPAD_START | rex::input::X_INPUT_GAMEPAD_BACK,
                            hold_back);
        REXLOG_WARN("input: Start+Back is kept for the settings overlay; a lone Start or Back reaches "
                    "the game {} ms later", hold_back.count());
    }

    // DT_QUIT_AFTER=<seconds>: quit through RequestQuit after that long, counted
    // from the game's start or from the set-up window opening, whichever comes
    // first. An unattended run ends by the real quit path instead of being
    // killed, which is also how that path is checked without a click or a pad.
    void ArmQuitAfter() {
        if (quit_after_armed_) return;
        quit_after_armed_ = true;
        if (const char* after = std::getenv("DT_QUIT_AFTER")) {
            if (const int seconds = std::atoi(after); seconds > 0) {
                SDL_AddTimer(
                    static_cast<Uint32>(seconds) * 1000u,
                    [](void* app, SDL_TimerID, Uint32) -> Uint32 {
                        static_cast<DaytonaApp*>(app)->RequestQuit("DT_QUIT_AFTER");
                        return 0;
                    },
                    this);
            }
        }
        // DT_FULLSCREEN_SCRIPT="20:1,35:0" (dev): go fullscreen (1) or back to a
        // window (0) at those seconds, as F11 would, with no key press. For
        // checking that the picture follows the window without anyone at the keys.
        if (const char* script = std::getenv("DT_FULLSCREEN_SCRIPT")) {
            for (const char* p = script; p != nullptr && *p != 0;) {
                char* end = nullptr;
                const double at = std::strtod(p, &end);
                if (end == p || *end != ':') break;
                struct Step { DaytonaApp* app; bool full; };
                auto* step = new Step{this, end[1] == '1'};
                SDL_AddTimer(
                    static_cast<Uint32>(at * 1000.0),
                    [](void* arg, SDL_TimerID, Uint32) -> Uint32 {
                        std::unique_ptr<Step> s(static_cast<Step*>(arg));
                        DaytonaApp* app = s->app;
                        const bool full = s->full;
                        REXLOG_WARN("DT_FULLSCREEN_SCRIPT: fullscreen = {}", full);
                        app->app_context().CallInUIThread([app, full] {
                            if (rex::ui::Window* w = app->window()) w->SetFullscreen(full);
                        });
                        return 0;
                    },
                    step);
                p = std::strchr(end, ',');
                if (p != nullptr) ++p;
            }
        }
    }

    // One window, not two: hand the native renderer this window's handle so it
    // presents into it (see the note in OnPostSetup). Safe to call twice.
    void AttachRendererToWindow() {
        if (rex::ui::Window* w = window()) {
            dt_plume::SetHostWindow(w->GetNativeWindowHandle());
            // For `aspect_ratio = auto`: the window as it opened (the monitor's
            // size when the game starts fullscreen). The game has not run yet,
            // so this is in place before it first asks for its display mode.
            dt_aspect::SetWindowSize(w->GetActualPhysicalWidth(), w->GetActualPhysicalHeight());
            // For `refresh_rate = display`: the rate of the display the window opened on.
            dt_fps_blend::ReadDisplayRate(w->GetNativeWindowHandle());
            // For the settings' text size: the size of that display.
            ReadShownDisplay();
            // The screen the first swapchain is made for: a move after this is one, also before the game runs.
            TellRendererTheScreen();
        }
    }

    // The keys worth knowing, shown for ten seconds over the first pictures of a
    // run. The SDK shows such a line under its own presenter only (the sibling
    // ports get it there); under the native renderer this is it. Off with
    // [Display] startup_hint = false. From the pre-draw hook.
    void ShowStartupHint() {
        if (startup_hint_done_ || overlay_imgui_ == nullptr) return;
        startup_hint_done_ = true;
        // A line of daytona.ini that was not understood is said here even with
        // the keys switched off: the log is the only other place that says it.
        std::string trouble;
        if (!g_ini_warnings.empty()) {
            trouble = "daytona.ini: " + std::to_string(g_ini_warnings.size()) +
                      (g_ini_warnings.size() == 1 ? " line was" : " lines were") +
                      " not understood (the log says which)";
        }
        // So are saves this start does not use.
        if (const std::string saves = dt_data_folder::StartHint(); !saves.empty()) {
            trouble += (trouble.empty() ? "" : "\n") + saves +
                       (settings_menu_ ? "\n(what to do: Settings, Debug, at the end)" : "\n(the log says what to do)");
        }
        if (ParseBool(rex::cvar::GetFlagByName("show_startup_hints")) == std::optional<bool>(false)) {
            if (!trouble.empty()) DtStartupHint::Show(overlay_imgui_.get(), std::move(trouble));
            return;
        }
        std::string text;
        const auto add = [&text](const char* bind, const char* also, const char* what, const char* fixed = "") {
            const std::string key = rex::cvar::GetFlagInfo(bind) != nullptr
                                        ? rex::cvar::GetFlagByName(bind)
                                        : std::string(fixed);
            std::string keys = key;
            if (also != nullptr) keys += keys.empty() ? also : std::string(" or ") + also;
            if (keys.empty()) return;
            if (!text.empty()) text += "  |  ";
            text += keys + " - " + what;
        };
        add("bind_settings", "Start+Select", "Settings", settings_menu_ ? "F4" : "");
        add("bind_fullscreen", nullptr, "Fullscreen");
        add("bind_achievements", nullptr, "Achievements");
        if (!trouble.empty()) text += (text.empty() ? "" : "\n") + trouble;
        DtStartupHint::Show(overlay_imgui_.get(), std::move(text));
    }

    // A screen of this port's own is up over the game, or gone again: the F4
    // settings, or the Achievements list opened by its key. During a race the
    // game is sent the console's "a system screen is up" notice (XN_SYS_UI, what
    // the Xbox guide sends), and pauses for it as it does for the guide: its own
    // PAUSE menu is there when the screen goes, and Resume carries on. Until
    // 2026-12-18 the car drove on behind the settings.
    //
    // Only during a race (the race HUD is up, dt_aspect::RaceHudIsUp; the arcade
    // game's frame function also runs at the title, so it is no test):
    // elsewhere the game takes the "gone" notice for
    // the end of a system screen of its own. At the title it is waiting for the
    // sign-in screen it asked for, and opening and closing the settings there
    // moved it on to the "saving content" notice (seen in the first test).
    // Counted, so two screens at once send one "up" and one "gone".
    // DT_NO_OVERLAY_PAUSE=1: as before. Called from the overlay's pre-draw hook
    // and the dialogs' draw (render thread).
    void NoteOverlayScreen(bool open) {
        static const bool off = [] {
            const char* v = std::getenv("DT_NO_OVERLAY_PAUSE");
            return v != nullptr && v[0] == '1';
        }();
        if (off) return;
        // The count moves whether or not there is a game to tell, so that an
        // "up" and its "gone" always meet.
        if (open) {
            ++overlay_screens_open_;
            overlay_gone_pending_ = false;   // the game still has its "up": it stays paused
            SendOverlayNoticeIfRace();
        } else if (overlay_screens_open_ > 0 && --overlay_screens_open_ == 0 && overlay_notice_sent_) {
            if (dt_freeze::Enabled()) {
                // The game was held since the screen opened and has not run a frame
                // to read the "up" yet: "gone" follows once it has (SendOverlayGoneIfDue),
                // so it lands on its own pause screen as it does without the hold.
                overlay_gone_pending_ = true;
                return;
            }
            overlay_notice_sent_ = false;
            PostOverlayNotice(false);
        }
    }

    // The deferred "gone" of NoteOverlayScreen: a few of the game's frames after it
    // carried on. From the pre-draw hook.
    void SendOverlayGoneIfDue() {
        if (!overlay_gone_pending_ || dt_freeze::Holding()) return;
        static constexpr uint32_t kFramesAfterResume = 6;
        if (dt_freeze::FramesSinceResume() < kFramesAfterResume) return;
        overlay_gone_pending_ = false;
        overlay_notice_sent_ = false;
        PostOverlayNotice(false);
        REXLOG_WARN("overlay: the game ran {} frames since it carried on -- it is told the system screen "
                    "is gone",
                    dt_freeze::FramesSinceResume());
    }

    // [Display] menu_pauses_game: the game is held while one of this port's
    // screens is up (dt_freeze.h). From the pre-draw hook, on every present,
    // and right after the settings open or close.
    void UpdateFreeze() {
        const bool up = overlay_settings_ != nullptr || achievements_list_ != nullptr ||
                        g_achievements_open.load(std::memory_order_acquire);
        dt_freeze::SetPaused(up);
    }

    // Sends the "a system screen is up / gone" notice from the UI thread. The
    // callers run in the pre-draw hook, on the render thread with the renderer's
    // mutex held, and BroadcastNotification takes the kernel's global lock: a
    // thread holding that lock and then wanting the renderer would deadlock with
    // the present (2026-12-18; nothing on the present path took a kernel lock
    // before v1.2.13). Deferred even on the UI thread (the set-up window presents
    // there), so it never runs under the renderer's mutex; the UI thread runs
    // what is posted in order, so an "up" is never overtaken by its "gone". The
    // flag and the notice change together under the mutex the blade stand-ins in
    // stubs.cpp take. After a quit nothing more is accepted, and a function
    // still queued then finds no runtime and does nothing.
    void PostOverlayNotice(bool up) {
        app_context().CallInUIThreadDeferred([this, up] {
            rex::Runtime* rt = runtime();
            std::lock_guard<std::mutex> lock(g_dt_overlay_notice_mutex);
            g_dt_overlay_notice_up.store(up, std::memory_order_release);
            if (rex::system::KernelState* kernel = rt != nullptr ? rt->kernel_state() : nullptr) {
                kernel->BroadcastNotification(kSystemUiNotice, up ? 1 : 0);
            }
        });
    }

    // The "up" notice, if a screen is up, a race is running and the game has not
    // been told yet. When a screen opens, and once a present after that: a second
    // screen opened in a race while a first has been up since the menus, or a
    // race that starts under the settings, pauses too.
    void SendOverlayNoticeIfRace() {
        if (overlay_screens_open_ == 0 || overlay_notice_sent_ || !dt_aspect::RaceHudIsUp()) return;
        rex::Runtime* rt = runtime();
        rex::system::KernelState* kernel = rt != nullptr ? rt->kernel_state() : nullptr;
        if (kernel == nullptr) return;
        overlay_notice_sent_ = true;
        PostOverlayNotice(true);
        REXLOG_WARN("overlay: a race is running -- the game is told a system screen is up (it pauses)");
    }

    // [Display] refresh_rate = display: the display's rate was read once, as the
    // window opened. A window moved to another monitor, or a Steam Deck put in
    // its dock, kept the first display's rate until the next start. Asked again
    // every two seconds, on the thread the window belongs to. The renderer hears
    // which display it is, whatever the rate: another one can offer other ways
    // to show a picture (dt_plume::WindowIsOn).
    void RefreshDisplay() {
        const auto now = std::chrono::steady_clock::now();
        if (now - display_asked_ < std::chrono::seconds(2)) return;
        display_asked_ = now;
        app_context().CallInUIThread([this, rate = g_ini_picked.rate == "display"] {
            rex::ui::Window* const w = window();
            if (w == nullptr) return;
            if (rate) dt_fps_blend::ReadDisplayRate(w->GetNativeWindowHandle());
            TellRendererTheScreen();
        });
    }

    // UI thread.
    static void TellRendererTheScreen() {
        int count = 0;
        if (SDL_Window** windows = SDL_GetWindows(&count)) {
            if (count > 0) dt_plume::WindowIsOn(SDL_GetDisplayForWindow(windows[0]));
            SDL_free(windows);
        }
    }


    // Achievements on this port's overlay (see "Achievements" in OnPostSetup):
    // the "unlocked" toast, and the list when the game's menu entry or F7 asked
    // for it. From the pre-draw hook, so the dialog list only changes there.
    void UpdateAchievementsUi() {
        rex::Runtime* rt = runtime();
        rex::system::KernelState* kernel = rt != nullptr ? rt->kernel_state() : nullptr;
        if (kernel == nullptr || overlay_imgui_ == nullptr || overlay_immediate_ == nullptr) return;

        // Unlocks arrive on the game's threads and wait in the inbox. The notice
        // dialog only exists while there is something to show: a dialog that
        // stayed registered would make the overlay build an ImGui frame for
        // every picture and take the window's key and mouse events for the
        // whole session, on another thread than the one that draws.
        if (!achievements_inbox_) {
            achievements_inbox_ = std::make_shared<AchievementInbox>();
            kernel->achievements().RegisterNotificationCallback(
                [inbox = achievements_inbox_](const rex::system::AchievementEvent& event) {
                    std::lock_guard<std::mutex> lock(inbox->mutex);
                    inbox->events.push_back(event);
                });
        }
        std::vector<rex::system::AchievementEvent> unlocked;
        {
            std::lock_guard<std::mutex> lock(achievements_inbox_->mutex);
            unlocked.swap(achievements_inbox_->events);
        }

        // DT_ACH_TOAST_TEST=<seconds>: show the "unlocked" toast for the first
        // achievement of the list that many seconds after the first picture, to look at
        // it. Nothing is unlocked or saved.
        if (!toast_test_done_) {
            static const auto first = std::chrono::steady_clock::now();
            static const double at = [] {
                const char* v = std::getenv("DT_ACH_TOAST_TEST");
                return v != nullptr && *v != 0 ? std::atof(v) : 0.0;
            }();
            if (at <= 0.0) {
                toast_test_done_ = true;
            } else if (std::chrono::duration<double>(std::chrono::steady_clock::now() - first)
                           .count() >= at) {
                toast_test_done_ = true;
                const auto all = kernel->achievements().ListAchievements();
                if (!all.empty()) {
                    rex::system::AchievementEvent event;
                    event.achievement = all.front();
                    unlocked.push_back(event);
                    REXLOG_WARN("achievements: DT_ACH_TOAST_TEST -- showing the toast for one of {} "
                                "achievements (nothing unlocked)", all.size());
                }
            }
        }

        if (settings_menu_) {   // its own notice, in the same place
            if (!unlocked.empty()) settings_menu_->ShowUnlocked(std::move(unlocked));
        } else {
            const auto now = std::chrono::steady_clock::now();
            if (!unlocked.empty()) {
                if (!achievements_toast_) {
                    achievements_toast_ = std::make_unique<DtAchievementToast>(
                        overlay_imgui_.get(), overlay_immediate_.get(), rt);
                }
                for (const auto& event : unlocked) achievements_toast_->Push(event);
                // The SDK shows each for 4.5 s, one after the other.
                achievements_toast_until_ = std::max(achievements_toast_until_, now) +
                                            std::chrono::seconds(5) * int(unlocked.size()) +
                                            std::chrono::seconds(1);
            } else if (achievements_toast_ && now >= achievements_toast_until_) {
                achievements_toast_.reset();
            }
        }

        // DT_ACH_KEY_SCRIPT="60 74": the achievements key (F7) as if pressed that
        // many seconds after the first picture, for runs that may not send keys.
        {
            static const auto first = std::chrono::steady_clock::now();
            static std::vector<double> times = [] {
                std::vector<double> out;
                if (const char* v = std::getenv("DT_ACH_KEY_SCRIPT")) {
                    char* end = nullptr;
                    for (const char* at = v; *at != 0; at = end) {
                        const double t = std::strtod(at, &end);
                        if (end == at) break;
                        out.push_back(t);
                    }
                }
                return out;
            }();
            const double now =
                std::chrono::duration<double>(std::chrono::steady_clock::now() - first).count();
            while (!times.empty() && now >= times.front()) {
                times.erase(times.begin());
                achievements_key_requests_.fetch_add(1);
                REXLOG_WARN("achievements: DT_ACH_KEY_SCRIPT -- the key at {:.1f} s", now);
            }
        }

        const bool key = (achievements_key_requests_.exchange(0) & 1) != 0;
        if (settings_menu_) {   // the list is one of its pages; it runs right after this
            if (key) settings_menu_->ToggleAchievements();
            return;
        }
        if (achievements_list_ != nullptr) {
            // F7 again: the list closes itself after this picture and tells
            // the game, as when B is pressed.
            if (key) achievements_list_->Dismiss();
            return;
        }
        bool asked;
        {
            std::lock_guard<std::mutex> lock(achievements_mutex_);
            asked = achievements_asked_;
        }
        if (!asked && !key) return;

        g_achievements_open.store(true, std::memory_order_release);
        // Opened by the key: the game is told a system screen is up, as the SDK
        // tells it itself when the list was the game's own request.
        achievements_noted_ = !asked;
        if (achievements_noted_) NoteOverlayScreen(true);
        auto* list = new DtAchievementsList(overlay_imgui_.get(), overlay_immediate_.get(), rt,
                                            &kernel->achievements());
        list->EnableSystemUiMode(
            [this](uint16_t* buttons, int16_t* thumb_ly) {
                rex::Runtime* runtime_now = runtime();
                auto* input = runtime_now != nullptr
                                  ? static_cast<rex::input::InputSystem*>(runtime_now->input_system())
                                  : nullptr;
                if (input == nullptr) return false;
                // Any pad may drive the list, as any pad could have opened it.
                bool any = false;
                uint16_t all_buttons = 0;
                int16_t strongest = 0;
                t_achievements_poll = true;
                for (uint32_t user = 0; user < 4; ++user) {
                    rex::input::X_INPUT_STATE state = {};
                    // The raw read: what is held, without the Start+Back
                    // hold-back, which belongs to what the game is told (a
                    // second reader would make it replay Start to the game
                    // after the list closed, and the game opened it again).
                    if (input->GetRawState(user, &state) != 0) continue;
                    any = true;
                    all_buttons |= static_cast<uint16_t>(state.gamepad.buttons);
                    const int16_t ly = static_cast<int16_t>(state.gamepad.thumb_ly);
                    if (std::abs(int(ly)) > std::abs(int(strongest))) strongest = ly;
                }
                t_achievements_poll = false;
                *buttons = all_buttons;
                *thumb_ly = strongest;
                return any;
            },
            [this] {
                std::function<void()> on_closed;
                {
                    std::lock_guard<std::mutex> lock(achievements_mutex_);
                    on_closed = std::move(achievements_on_closed_);
                    achievements_on_closed_ = nullptr;
                    achievements_asked_ = false;
                }
                achievements_list_ = nullptr;
                g_achievements_open.store(false, std::memory_order_release);
                REXLOG_WARN("achievements: the list closed{}",
                            on_closed ? "; the game is told" : "");
                // The SDK's "closed" broadcasts to the game, which takes the
                // kernel's global lock: from the UI thread, not here under the
                // renderer's mutex (see PostOverlayNotice, 2026-12-18).
                if (on_closed) app_context().CallInUIThreadDeferred(std::move(on_closed));
                if (achievements_noted_) {
                    achievements_noted_ = false;
                    NoteOverlayScreen(false);
                }
            });
        achievements_list_ = list;
        REXLOG_WARN("achievements: the list opened ({})", asked ? "the game's menu" : "F7");
    }

    // The app-owned overlay stack of the native renderer (see "The overlay" in
    // OnPostSetup): its own ImGuiDrawer on the renderer's ImmediateDrawer. Made
    // once, by whichever needs it first: the set-up window or the game's start.
    void EnsureOverlayStack() {
        if (overlay_imgui_ != nullptr || imgui_drawer() != nullptr) return;
        overlay_immediate_ = dt_plume::CreateImmediateDrawer();
        overlay_imgui_ = std::make_unique<rex::ui::ImGuiDrawer>(window(), 64, &AddOverlayFonts);
        overlay_imgui_->SetImmediateDrawer(overlay_immediate_.get());
        dt_plume::SetImGuiDrawer(overlay_imgui_.get());
    }

    // The new settings menu (dt_menu.h) on that stack. From OnPostSetup, once every setting has its value.
    void MakeSettingsMenu() {
        dt_menu::Host host;
        host.settings.file.path = overlay_config_path_;
        host.settings.file.name = "daytona.ini";
        host.settings.file.top_note = kFlatMarker;
        host.settings.file.replace = [](const std::filesystem::path& path, const std::string& text,
                                        std::string* why) { return ReplaceTextFile(path, text, why); };
        host.settings.picked = &g_ini_picked;
        host.settings.fresh = NewFileNativeSettings();
        host.settings.steam_deck = OnSteamDeck();
        if (SDL_DisplayID* displays = SDL_GetDisplays(&host.settings.monitors)) SDL_free(displays);
        host.overlay.set_fullscreen = [this](bool on) {
            // Not from inside a present: resizing the surface there crashes the driver.
            app_context().CallInUIThreadDeferred([this, on] {
                if (rex::ui::Window* w = window()) w->SetFullscreen(on);
            });
        };
        host.overlay.window = window();
        host.overlay.drawer = overlay_imgui_.get();
        host.overlay.between_draws = dt_plume::TryBetweenDraws;
        host.overlay.window_pixels = [](uint32_t& w, uint32_t& h) { dt_plume::WindowPixels(&w, &h); };
        host.overlay.input = [this]() -> rex::input::InputSystem* {
            rex::Runtime* rt = runtime();
            return rt != nullptr ? static_cast<rex::input::InputSystem*>(rt->input_system()) : nullptr;
        };
        host.overlay.fonts = MenuFonts();
        host.overlay.quit = [this](const char* source) { RequestQuit(source); };
        host.overlay.screen_up = [this](bool up) { NoteOverlayScreen(up); };
        host.achievements = [this]() -> rex::system::AchievementManager* {
            rex::Runtime* rt = runtime();
            rex::system::KernelState* kernel = rt != nullptr ? rt->kernel_state() : nullptr;
            return kernel != nullptr ? &kernel->achievements() : nullptr;
        };
        achievement_icons_ = std::make_unique<rex::ui::AchievementIconCache>(overlay_immediate_.get(), runtime());
        host.overlay.achievement_icon = [this](const rex::system::AchievementInfo& a) {
            rex::ui::ImmediateTexture* const icon = achievement_icons_->GetIcon(a);
            return icon != nullptr ? reinterpret_cast<ImTextureID>(icon) : ImTextureID_Invalid;
        };
        host.overlay.later = [this](std::function<void()> fn) {
            app_context().CallInUIThreadDeferred(std::move(fn));
        };
        host.updater = UpdaterConfig();
        host.quit_and_update = [this] {
            if (!daytona::launcher::RestartOnUpdatePage(UpdaterConfig())) return false;
            RequestQuit("the menu: quit and update");
            return true;
        };
        host.overlay.version = DAYTONA_UPDATE_STR(DAYTONA_VERSION);
        host.logs_dir = g_shown_logs_dir;
        host.log_name = g_shown_log_name;
        settings_menu_ = dt_menu::MakeGameMenu(std::move(host));
        dt_plume::SetOverlayPrepare([this] { settings_menu_->PrepareOverlay(); });
    }

    // ── The set-up window's frames under the native renderer ───────────────
    // The set-up window is an overlay dialog, and the native renderer only
    // composites the overlay when the guest presents; before the game runs
    // nothing does. So while it is up, a small thread asks the UI thread for a
    // frame about sixty times a second and the UI thread shows one
    // (dt_plume::PresentOverlayOnly). Everything the dialog does therefore
    // happens on the UI thread, as in the sibling ports, where the SDK's
    // presenter does this job. (A function that re-posts itself would not do:
    // the UI loop runs its queue until it is empty and would never get back
    // to the window's own events.)
    void StartSetupFrames() {
        if (setup_frames_thread_.joinable()) return;
        setup_frames_stop_.store(false);
        setup_frames_active_ = true;
        setup_frames_thread_ = std::thread([this] {
            while (!setup_frames_stop_.load()) {
                if (!setup_tick_queued_.exchange(true)) {
                    app_context().CallInUIThreadDeferred([this] {
                        setup_tick_queued_.store(false);
                        SetupTick();
                    });
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(16));
            }
        });
    }

    // UI thread (or the destructor). After this no tick shows a frame, so the
    // renderer is the guest's alone from the game's first frame on.
    void StopSetupFrames() {
        setup_frames_active_ = false;
        setup_frames_stop_.store(true);
        if (setup_frames_thread_.joinable()) setup_frames_thread_.join();
    }

    // UI thread, one per frame while the set-up window is up.
    void SetupTick() {
        if (!setup_frames_active_) return;
        RefreshDisplay();   // the game's own hook for it is not there yet
        const bool shown = dt_plume::PresentOverlayOnly();
        if (setup_env_ == nullptr) return;   // the dialog is up; that was its frame
        if (shown) {
            new daytona::launcher::LauncherDialog(overlay_imgui_.get(), std::move(*setup_env_));
            setup_env_.reset();
            return;
        }
        // No frame yet: a window that has no size so far (X11 maps it late), or no device at
        // all. Give it five seconds, then start the old way, where the SDK says what is missing.
        if (++setup_frames_failed_ < 300) return;
        if (setup_env_->open_update) UpdateByMessageBoxes();
        REXLOG_WARN("Launcher: the native renderer could not show the set-up window; starting "
                    "without it");
        auto resume = std::move(setup_env_->on_play);
        setup_env_.reset();
        if (resume) resume({});
    }

    std::unique_ptr<rex::ui::ImmediateDrawer> OnCreateImmediateDrawer() override {
        // Detached-overlay mode: the plume plugin declines presentation, so the
        // SDK asks the app for a renderer for its own UI. See dt_plume's
        // overlay pass.
        return dt_plume::CreateImmediateDrawer();
    }

    void OnPreLaunchModule() override {
        daytona_debug::SetStage(daytona_debug::AppStage::kPreLaunchModule);
        // Replace the SDK's default window title with the port's own version
        // (runs after the SDK set its default, before guest code starts).
        if (auto* wnd = window()) {
#define DAYTONA_STR2(x) #x
#define DAYTONA_STR(x) DAYTONA_STR2(x)
            wnd->SetTitle("Daytona USA v" DAYTONA_STR(DAYTONA_VERSION));
#undef DAYTONA_STR
#undef DAYTONA_STR2
        }
    }

    void OnPostLaunchModule(rex::system::XThread* thread) override {
        (void)thread;
        daytona_debug::SetStage(daytona_debug::AppStage::kPostLaunchModule);
    }

    void OnGuestThreadExit(rex::system::XThread* thread) override {
        (void)thread;
        daytona_debug::SetStage(daytona_debug::AppStage::kGuestThreadExit);
    }

    void OnShutdown() override {
        // spike/d3d9-hook-trace phase 0: emit the D3D9 call profile. Dumps also
        // fire periodically, so a hard kill still leaves usable data in the log.
        dt_d3d9_trace::Dump("shutdown");
        dt_shader_dump::Dump("shutdown");
        dt_plume::Dump("shutdown");
        dt_plume::Shutdown();
        daytona_debug::LogCensus("shutdown");
        debug_dialog_.reset();
    }

private:
    DaytonaIniSettings ini_settings_;

    // The app-owned overlay stack (see the block in the setup hook). Member
    // order IS teardown order in reverse: the dialog goes before the drawer it
    // registered with, the drawer before the window it listens to (a base
    // member, so destroyed after all of these).
    std::unique_ptr<rex::ui::ImmediateDrawer> overlay_immediate_;
    std::unique_ptr<rex::ui::ImGuiDrawer> overlay_imgui_;
    std::unique_ptr<rex::ui::SettingsDialog> overlay_settings_;   // [Display] settings_menu = old
    std::unique_ptr<rex::ui::AchievementIconCache> achievement_icons_;   // the unlock notice's pictures (new menu)
    std::unique_ptr<dt_menu::GameMenu> settings_menu_;            // ... = new; one of the two at most
    std::atomic<int> overlay_toggle_requests_{0};
    // Achievements (UpdateAchievementsUi). The list owns itself while it is up
    // and is only touched from the pre-draw hook; what the game asked for is
    // handed over under the mutex.
    struct AchievementInbox {
        std::mutex mutex;
        std::vector<rex::system::AchievementEvent> events;
    };
    std::shared_ptr<AchievementInbox> achievements_inbox_;
    std::unique_ptr<rex::ui::AchievementToastDialog> achievements_toast_;
    std::chrono::steady_clock::time_point achievements_toast_until_{};
    DtAchievementsList* achievements_list_ = nullptr;
    std::mutex achievements_mutex_;
    bool achievements_asked_ = false;
    std::function<void()> achievements_on_closed_;
    bool achievements_noted_ = false;   // this list was announced by NoteOverlayScreen
    int overlay_screens_open_ = 0;      // NoteOverlayScreen's count (render thread only)
    bool overlay_notice_sent_ = false;  // the game was told "up" and is owed "gone"
    bool overlay_gone_pending_ = false; // that "gone", waiting for the game to run after a hold
    static constexpr uint32_t kSystemUiNotice = 0x9;   // XN_SYS_UI
    std::chrono::steady_clock::time_point display_asked_{};   // RefreshDisplay
    std::atomic<int> achievements_key_requests_{0};
    bool startup_hint_done_ = false;
    bool toast_test_done_ = false;
    // PollPadChord's state. Only touched from the overlay's pre-draw hook,
    // which more than one thread runs over a session but never two at once
    // (the same assumption the dialog list above rests on).
    std::chrono::steady_clock::time_point chord_last_poll_{};
    std::chrono::steady_clock::time_point chord_since_{};
    bool chord_down_ = false;
    bool chord_quit_sent_ = false;
    bool chord_button_seen_ = false;
    // Set once in OnPostSetup when this port's own overlay (and so
    // PollPadChord) is in use; read by the SDL event watch.
    bool chord_polled_ = false;
    std::filesystem::path overlay_config_path_;
    std::string fullscreen_saved_;   // the fullscreen cvar as daytona.ini last had it from this run
    std::unique_ptr<DaytonaDebugDialog> debug_dialog_;
    bool quit_after_armed_ = false;
    std::chrono::steady_clock::time_point end_asked_{};   // MayEnd: when it first had to say no
    bool end_retry_ = false;                              // MayEnd: it asks again by itself

    // The set-up window's frames (StartSetupFrames). setup_env_ holds the dialog's
    // settings until the first frame is on screen and the dialog is made.
    std::unique_ptr<daytona::launcher::LauncherDialog::Env> setup_env_;
    std::thread setup_frames_thread_;
    std::atomic<bool> setup_frames_stop_{false};
    std::atomic<bool> setup_tick_queued_{false};
    bool damage_shown_ = false;          // EndIfDamageShown; UI thread only
    bool setup_frames_active_ = false;   // UI thread only
    int setup_frames_failed_ = 0;
};

REX_DEFINE_APP(daytona, DaytonaApp::Create)
