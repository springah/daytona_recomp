// The folder everything the game writes goes to. See dt_data_folder.h.

#include "dt_data_folder.h"

#include "dt_music_internal.h"    // PathText
#include <ports_menu_files/self_update.h>   // BoxesOff

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/logging.h>
#include <rex/logging/sink.h>
#include <rex/platform/env.h>

#include <spdlog/pattern_formatter.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <string_view>
#include <system_error>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace dt_data_folder {
namespace {

namespace fs = std::filesystem;

// This port's own.
constexpr const char* kGame = "Daytona USA";
#ifdef _WIN32
constexpr const char* kExe = "daytona.exe";
#else
constexpr const char* kExe = "daytona";
#endif
constexpr const char* kAppName = "daytona";   // the saves' folder in Documents, as the SDK names it
constexpr const char* kIni = "daytona.ini";
constexpr const char* kProbe = "daytona-write-test-";
constexpr const char* kTitleId = "58410B1D";

constexpr const char* kVariableName = "RECOMPLAUNCHER_DATA";

std::string g_old_saves, g_old_saves_place, g_old_saves_lead;

// (PathText never throws, whatever a name holds.)
std::string Shown(fs::path path) { return dt_music::detail::PathText(path.make_preferred()); }

void WaitAMoment() { std::this_thread::sleep_for(std::chrono::milliseconds(250)); }

unsigned long ProcessNumber() {
#ifdef _WIN32
    return GetCurrentProcessId();
#else
    return static_cast<unsigned long>(getpid());
#endif
}

// Writes a byte into a file that was not there, and takes it away again.
bool WriteNew(const fs::path& file) {
#ifdef _WIN32
    std::FILE* const out = _wfopen(file.c_str(), L"wbx");
#else
    std::FILE* const out = std::fopen(file.c_str(), "wbx");
#endif
    if (out == nullptr) return false;
    bool ok = std::fputc('x', out) != EOF;
    ok = std::fclose(out) == 0 && ok;
    std::error_code ec;
    if (!fs::remove(file, ec)) {   // a virus scanner may be looking at it
        WaitAMoment();
        fs::remove(file, ec);
    }
    return ok;
}

// Makes the folder when it is not there, and tries it with a file of this process's own: twice, with
// another name and a moment between, so that something that only got in the way does not count.
bool CanWrite(const fs::path& folder) {
    for (int attempt = 1; attempt <= 2; ++attempt) {
        if (attempt > 1) WaitAMoment();
        std::error_code ec;
        fs::create_directories(folder, ec);
        if (!fs::is_directory(folder, ec)) continue;
        if (WriteNew(folder / (kProbe + std::to_string(ProcessNumber()) + "-" + std::to_string(attempt) + ".tmp"))) {
            return true;
        }
    }
    return false;
}

// The same for the file --log_file names, which is only opened for adding, and taken away when it was not there.
bool CanAddTo(const fs::path& file) {
    std::error_code ec;
    if (file.has_parent_path()) fs::create_directories(file.parent_path(), ec);
    const bool was_there = fs::exists(file, ec) || ec;   // (cannot be told: take it as there)
    for (int attempt = 1; attempt <= 2; ++attempt) {
        if (attempt > 1) WaitAMoment();
        std::ofstream out(file, std::ios::binary | std::ios::app);
        if (!out.is_open()) continue;
        out.close();
        if (!was_there) fs::remove(file, ec);
        return true;
    }
    return false;
}

struct Hidden {
    std::string folder;   // without the last slash
    std::string shown;
};

// The profile folder in the spellings a path may have it in, and last the Documents folder, which then only
// counts where it was moved out of the profile ("D:\OneDrive - Ann Smith\Documents").
std::vector<Hidden> HiddenFolders() {
    std::vector<Hidden> names;
    const auto add = [&names](std::string name, const char* shown) {
        while (!name.empty() && (name.back() == '\\' || name.back() == '/')) name.pop_back();
        if (name.size() > 3) names.push_back({std::move(name), shown});
    };
#ifdef _WIN32
    const std::string home = rex::platform::env::get("USERPROFILE").value_or("");
    add(home, "%USERPROFILE%");
    if (!home.empty()) try {   // and as the short form (C:\Users\ABCDEF~1), which temporary folders are often named by
        std::wstring small(MAX_PATH, L'\0');
        const DWORD n = GetShortPathNameW(rex::to_path(home).c_str(), small.data(), DWORD(small.size()));
        if (n > 0 && n < small.size()) add(rex::path_to_utf8(fs::path(small.substr(0, n))), "%USERPROFILE%");
    } catch (const std::exception&) {   // a name that is no text: without that form
    }
    add(Shown(rex::filesystem::GetUserFolder()), "Documents");
#else
    add(rex::platform::env::get("HOME").value_or(""), "~");
#endif
    return names;
}

bool SameLetter(char a, char b) {
#ifdef _WIN32
    const auto plain = [](char c) { return c == '/' ? '\\' : c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; };
    return plain(a) == plain(b);
#else
    return a == b;
#endif
}

// Could this letter be more of the folder's name ("C:\Users\ann" in "C:\Users\anna")?
bool GoesOn(char c) {
    const auto u = static_cast<unsigned char>(c);
    return u >= 0x80 || std::isalnum(u) != 0 || c == '_' || c == '-';
}

// The log's own form of a line, without the profile folder's name.
class Formatter final : public spdlog::formatter {
public:
    explicit Formatter(std::unique_ptr<spdlog::formatter> inner) : inner_(std::move(inner)) {}

    void format(const spdlog::details::log_msg& msg, spdlog::memory_buf_t& dest) override {
        spdlog::memory_buf_t line;
        inner_->format(msg, line);
        const std::string shown = WithoutProfile(std::string(line.data(), line.size()));
        dest.append(shown.data(), shown.data() + shown.size());
    }
    std::unique_ptr<spdlog::formatter> clone() const override { return std::make_unique<Formatter>(inner_->clone()); }

private:
    std::unique_ptr<spdlog::formatter> inner_;
};

#ifndef _WIN32
// Where the AppImage's start script leaves its notes (RUN.txt asks for that file when the game does not start): in the
// data folder, or where the script goes when that cannot be written to. The file it was put in; empty: neither.
fs::path LeaveNote(const std::string& text) {
    for (const fs::path& folder : {InUse().root, rex::filesystem::GetUserFolder() / "daytona_recomp"}) {
        if (folder.empty()) continue;
        std::error_code ec;
        fs::create_directories(folder, ec);
        std::ofstream out(folder / "deck-report.txt", std::ios::binary | std::ios::app);
        out << "\n" << WithoutProfile(text) << "\n";   // players send that file
        out.close();
        if (!out.fail()) return folder / "deck-report.txt";
    }
    return {};
}
#endif

[[noreturn]] void End(const std::string& text) {
    std::string flat = text;
    std::replace(flat.begin(), flat.end(), '\n', ' ');
    std::fprintf(stderr, "error: %s\n", flat.c_str());
    std::fflush(stderr);
#ifdef _WIN32
    if (!pmenu::update::BoxesOff()) {
        MessageBoxW(nullptr, rex::to_path(text).wstring().c_str(), rex::to_path(kGame).wstring().c_str(),
                    MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
    }
#else
    if (const fs::path note = LeaveNote(text); !note.empty()) {
        std::fprintf(stderr, "error: (this is in %s too)\n", rex::path_to_utf8(note).c_str());
    }
#endif
    rex::FlushLogging();
    std::fflush(stdout);
    std::fflush(stderr);
    std::_Exit(kCannotWrite);
}

#ifdef _WIN32
// The saved games in a folder, laid out as the console does: <player>/<title>/00000001/<files>.
struct Saves {
    // kUnknown: it cannot be told, which is not "none": a drive or a share that is away, a folder that may not be read.
    enum class State { kNone, kSome, kUnknown } state = State::kNone;
    fs::file_time_type newest{};
};

// `standing`: a folder above it that is always there, so that without it nothing can be told.
Saves Look(const fs::path& folder, const fs::path& standing) {
    using Type = fs::file_type;
    using State = Saves::State;
    std::error_code ec;
    Saves saves;
    if (const Type type = fs::status(folder, ec).type(); type != Type::directory) {
        const bool gone = type != Type::not_found || fs::status(standing, ec).type() != Type::directory ||
                          fs::symlink_status(folder, ec).type() != Type::not_found;   // (a link that leads nowhere now)
        saves.state = gone ? State::kUnknown : State::kNone;
        return saves;
    }
    bool doubt = false;
    fs::directory_iterator player(folder, ec), end;
    for (; !ec && player != end; player.increment(ec)) {
        std::error_code inner;
        const fs::path games = player->path() / kTitleId / "00000001";
        if (const Type type = fs::status(games, inner).type(); type != Type::directory) {
            doubt = doubt || type != Type::not_found;
            continue;
        }
        fs::recursive_directory_iterator file(games, inner), last;
        for (; !inner && file != last; file.increment(inner)) {
            std::error_code one;
            if (!file->is_regular_file(one)) continue;
            const fs::file_time_type when = file->last_write_time(one);
            if (one) {
                doubt = true;
                continue;
            }
            saves.newest = saves.state == State::kSome ? std::max(saves.newest, when) : when;
            saves.state = State::kSome;
        }
        doubt = doubt || inner;
    }
    if (saves.state == State::kNone && (doubt || ec)) saves.state = State::kUnknown;
    return saves;
}

// Is the first one's newest save the newer? Not by the seconds that a copy to another kind of disk may round off.
bool Newer(const Saves& a, const Saves& b) { return a.newest > b.newest + std::chrono::seconds(3); }

// Where the saves are without a data folder: Documents\daytona, or what the daytona.ini beside the executable says.
Saves LookAtUsual(fs::path& place) {
    place = SavesFromIni(rex::filesystem::GetExecutableFolder());
    if (!place.empty()) return Look(place, place.root_path());
    const fs::path documents = rex::filesystem::GetUserFolder();
    place = documents / kAppName;
    return Look(place, documents);
}

// Every start writes a log, so the newest one tells which of two folders was used last.
bool UsedLast(const fs::path& folder, const fs::path& other) {
    const auto newest = [](const fs::path& where) {
        fs::file_time_type found = fs::file_time_type::min();
        std::error_code ec;
        for (fs::directory_iterator it(where / "logs", ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code one;
            const fs::file_time_type when = it->last_write_time(one);
            if (!one && it->path().extension() == ".log") found = std::max(found, when);
        }
        return found;
    };
    return newest(folder) > newest(other);
}

// Only the launcher's variable names a folder. Until that counted, the game started so kept everything beside itself and
// the saves in Documents. It goes on like that for who has saves there and none in the launcher's folder, or older ones.
Folder ByVariable(const fs::path& named) {
    using State = Saves::State;
    const fs::path exe_dir = rex::filesystem::GetExecutableFolder();
    Folder kept{{}, From::kKept, named};
    Folder taken{named, From::kVariable, named};
    std::error_code ec;
    taken.other_ini = fs::exists(exe_dir / kIni, ec) && !fs::exists(named / kIni, ec);
    if (!rex::cvar::GetFlagByName("user_data_root").empty()) return taken;

    fs::path usual, theirs = SavesFromIni(named);
    if (theirs.empty()) theirs = named / "saves";
    const Saves here = LookAtUsual(usual), there = Look(theirs, theirs.root_path());
    kept.usual = usual;
    if (usual == theirs) return taken;
    if (here.state == State::kNone) return taken;
    if (here.state == State::kUnknown || there.state == State::kUnknown) {
        Folder last = UsedLast(named, exe_dir) ? taken : kept;
        last.unread = here.state == State::kUnknown ? usual : theirs;
        return last;
    }
    if (there.state == State::kNone) return kept;
    if (!Newer(here, there)) return taken;
    Folder newer = kept;
    newer.newer_kept = true;
    newer.went_back = UsedLast(named, exe_dir);
    return newer;
}
#endif

// kHome: whose word the folder was that dist/AppRun could not write to (variable, launcher, beside), and that folder
// with it. The words are the script's own, which leaves them in deck-report.txt.
std::string RefusedFrom() { return rex::platform::env::get("DAYTONA_DATA_REFUSED_FROM").value_or(""); }
std::string RefusedInWords() {
    const std::string folder = rex::platform::env::get("DAYTONA_DATA_REFUSED").value_or("the other one");
    const std::string from = RefusedFrom();
    if (from == "variable") return folder + ", which the variable DAYTONA_DATA names,";
    if (from == "launcher") return folder + ", which RecompLauncher names (the variable " + kVariableName + "),";
    return folder + ", beside the AppImage,";
}

Folder Decide() {
    if (const fs::path given = rex::to_path(rex::cvar::GetFlagByName("data_root")); !given.empty()) {
        From from = From::kArgument;
#ifndef _WIN32
        // dist/AppRun passes --data_root at every start, and says here whose word the folder was.
        const std::string said = rex::platform::env::get("DAYTONA_DATA_FROM").value_or("");
        if (said == "launcher") from = From::kVariable;
        if (said == "variable") from = From::kOwnWord;
        if (said == "beside") from = From::kBeside;
        if (said == "home") from = From::kHome;
#endif
        return Folder{given, from, given};
    }
    const fs::path variable = rex::to_path(rex::platform::env::get(kVariableName).value_or(""));
    if (variable.empty()) return Folder{};
#ifdef _WIN32
    return ByVariable(variable);
#else
    return Folder{variable, From::kVariable, variable};
#endif
}

void LookForOldSavesNow(const fs::path& saves) {
#ifdef _WIN32
    if (InUse().root.empty() || !rex::cvar::GetFlagByName("user_data_root").empty()) return;
    fs::path usual;
    const Saves old = LookAtUsual(usual);
    if (old.state != Saves::State::kSome || usual == saves) return;
    const Saves used = Look(saves, saves.root_path());
    if (used.state == Saves::State::kUnknown || (used.state == Saves::State::kSome && !Newer(old, used))) return;
    g_old_saves_place = Shown(usual);
    g_old_saves_lead = used.state == Saves::State::kSome ? "There are newer saves in " : "Your earlier saves are still in ";
    g_old_saves = g_old_saves_lead + g_old_saves_place + ", and this start uses " + Shown(saves) +
                  ": to go on with them, quit, copy what is in the first folder into the second" +
                  (used.state == Saves::State::kSome ? " (that replaces the older ones there)" : "") + ", and start again.";
#else
    (void)saves;   // the AppImage has always kept them in its own folder: there is no earlier place
#endif
}

}  // namespace

const Folder& InUse() {
    static const Folder folder = [] {
        try {
            return Decide();
        } catch (const std::exception&) {   // a name that is no text, no memory: as if no folder had been named
            return Folder{};
        }
    }();
    return folder;
}

void EndIfNotWritable(const fs::path& exe_dir) {
    const Folder& folder = InUse();
    const std::string log_file = rex::cvar::GetFlagByName("log_file");
    const auto can_add = [&log_file] {
        try {
            return CanAddTo(rex::to_path(log_file));
        } catch (const std::exception&) {   // a name that is no text
            return false;
        }
    };
    if (!log_file.empty() && !can_add()) {
        End(std::string(kGame) + " cannot write its log:\n" + log_file +
            "\n\nThe game did not start.\n\nThat file was named with --log_file: name another "
            "one, or leave it out.");
    }
    // (Without a folder only the logs are asked for: the rest beside the executable may be read-only, as before.)
    fs::path refused;
    if (!folder.root.empty() && !CanWrite(folder.root)) refused = folder.root;
    else if (log_file.empty() && !CanWrite((folder.root.empty() ? exe_dir : folder.root) / "logs")) {
        refused = (folder.root.empty() ? exe_dir : folder.root) / "logs";
    }
    if (refused.empty()) return;
    std::string text = std::string(kGame) + " cannot write to this folder:\n" + Shown(refused) +
                       "\n\nThe game keeps its " + (folder.root.empty() ? "logs" : "settings, saves and logs") +
                       " there, so it did not start.\n\n";
    switch (folder.from) {
        case From::kDefault:
        case From::kKept:
#ifdef _WIN32
            text += std::string("Move the folder ") + kExe +
                    " is in to a place you can write to, such as your Documents or a games folder, not Program Files. "
                    "Then start the game again.";
#else
            text += std::string("Move the folder ") + kExe +
                    " is in to a place you can write to, such as your home folder. Then start the game again.";
#endif
            break;
        case From::kArgument:
            text += "The folder was named with --data_root. Is it read-only, full, or on a drive that is not "
                    "connected? Put that right, or name another folder.";
            break;
        case From::kVariable:
            text += std::string("The folder was named by RecompLauncher (the variable ") + kVariableName +
                    "). Is it read-only, full, or on a drive that is not connected? Put that right, or move the game "
                    "in the launcher. If you do not use the launcher, remove that variable.";
            break;
        case From::kOwnWord:
            text += "The folder was named with the variable DAYTONA_DATA. Is it read-only, full, or on a drive that is "
                    "not connected? Put that right, or name another folder.";
            break;
        case From::kBeside:
            text += "That is the folder beside the AppImage. Is it read-only, or on a full drive or card? Put that "
                    "right, or move the AppImage and the folder together to another place.";
            break;
        case From::kHome:
            text += "The game uses that folder because " + RefusedInWords() + " cannot be written to either. " +
                    (RefusedFrom() == "variable"
                         ? "Is it read-only, full, or on a drive that is not connected? Put that right, or name another folder."
                     : RefusedFrom() == "launcher"
                         ? "Is it read-only, full, or on a drive that is not connected? Put that right, or move the game "
                           "in the launcher."
                         : "Move the AppImage to a place you can write to, such as your home folder.");
            break;
    }
    End(text);
}

std::string WithoutProfile(std::string text) {
    static const std::vector<Hidden> hidden = HiddenFolders();
    for (const auto& [folder, shown] : hidden) {
        for (auto at = text.begin();;) {
            at = std::search(at, text.end(), folder.begin(), folder.end(), SameLetter);
            if (at == text.end()) break;
            const auto start = at - text.begin();
            const size_t after = size_t(start) + folder.size();
            if (after < text.size() && GoesOn(text[after])) {
                ++at;
                continue;
            }
            text.replace(size_t(start), folder.size(), shown);
            at = text.begin() + start + std::ptrdiff_t(shown.size());
        }
    }
    return text;
}

void HideProfileInLog() {
    const std::shared_ptr<spdlog::logger> logger = rex::GetLogger();
    if (logger == nullptr) return;
    // The sinks are the same for every category of the log.
    for (const spdlog::sink_ptr& sink : logger->sinks()) {
        // (That one is the SDK's console on the screen, with a form of its own.)
        if (dynamic_cast<rex::LogCaptureSink*>(sink.get()) != nullptr) continue;
        sink->set_formatter(
            std::make_unique<Formatter>(std::make_unique<spdlog::pattern_formatter>(rex::LogConfig{}.file_pattern)));
    }
}

std::string LogLine(const fs::path& saves) {
    const Folder& folder = InUse();
    std::string line = "data folder: ";
    switch (folder.from) {
        case From::kDefault: line += std::string("beside ") + kExe + " (the default: none was named)"; break;
        case From::kArgument: line += Shown(folder.root) + " (from --data_root)"; break;
        case From::kVariable:
            line += Shown(folder.root) + " (from the variable " + kVariableName + ", which RecompLauncher sets" +
                    (folder.other_ini ? std::string("; new, so the daytona.ini beside ") + kExe + " is not used" : "") + ")";
            break;
        case From::kKept:
            line += std::string("beside ") + kExe + ", as before (the variable " + kVariableName + " names " +
                    Shown(folder.named) +
                    (!folder.unread.empty() ? ", but not all saves can be read and this one was used last)"
                     : folder.newer_kept    ? ", but the newest saves are in the usual place)"
                                            : ", but the saves are in the usual place and none are there)");
            break;
        case From::kOwnWord: line += Shown(folder.root) + " (from the variable DAYTONA_DATA)"; break;
        case From::kBeside: line += Shown(folder.root) + " (beside the AppImage, the default)"; break;
        case From::kHome:
            line += Shown(folder.root) + " (in the home folder, because " + RefusedInWords() + " cannot be written to)";
            break;
    }
    return line + "; saves in " + Shown(saves);
}

void LookForOldSaves(const fs::path& saves) {
    g_old_saves.clear();
    g_old_saves_place.clear();
    try {
        LookForOldSavesNow(saves);
    } catch (const std::exception&) {   // nothing to say then
        g_old_saves.clear();
    }
}

const std::string& OldSaves() { return g_old_saves; }
const std::string& OldSavesPlace() { return g_old_saves_place; }

std::string KeptInWords() {
#ifdef _WIN32
    const Folder& folder = InUse();
    if (folder.from != From::kKept || !folder.unread.empty()) return {};
    return (folder.newer_kept ? "Your newest saves are in " : "Your saves are in ") + Shown(folder.usual) +
           ", so everything stays where it was. The launcher's folder is " + Shown(folder.named) +
           (folder.newer_kept ? ", with older ones" : "") +
           ": to use that, quit, copy the saves into saves there" +
           (folder.newer_kept ? " (that replaces the older ones)" : "") + " and daytona.ini beside it.";
#else
    return {};
#endif
}

std::string UnreadInWords() {
    const Folder& folder = InUse();
    if (folder.unread.empty()) return {};
    return "The saves in " + Shown(folder.unread) + " cannot be read right now. Is its drive or share there? Until they "
           "can, the game uses what it used last: " +
           (folder.root.empty() ? std::string("the folder ") + kExe + " is in." : Shown(folder.root) + ".");
}

std::string StartHint() {
    if (!g_old_saves.empty()) return g_old_saves_lead + WithoutProfile(g_old_saves_place);
    if (const fs::path& unread = InUse().unread; !unread.empty()) {
        return "The saves in " + WithoutProfile(Shown(unread)) + " cannot be read right now";
    }
#ifdef _WIN32
    if (InUse().went_back) {   // the start before showed the player other saves
        return "The newest saves are in " + WithoutProfile(Shown(InUse().usual)) + ", so the game uses those again";
    }
#endif
    return {};
}

}  // namespace dt_data_folder
