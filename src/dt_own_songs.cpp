// Daytona USA -- custom soundtrack, part 4: a song of the player's own put in its place from the settings menu.
//
// What the menu does is what a player can do by hand: a file named after the slot in the music folder. Nothing else is
// kept there but a note of what the songs were called (kNote), for the menu to show; a file that is in it also counts as the
// player's own choice, never as the copy an import made (dt_music_sets.cpp). Which files the menu made is kept in the cache
// folder (kProofs), as only those may be deleted.

#include "dt_own_songs.h"

#include "dt_music_internal.h"

#include <rex/filesystem.h>
#include <rex/logging.h>

#include <fmt/format.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <system_error>
#include <thread>
#include <utility>

#if defined(_WIN32)
#include <windows.h>
#elif defined(__linux__)
#include <sys/resource.h>
#endif

namespace dt_music {

namespace fs = std::filesystem;
using namespace detail;

namespace {

constexpr const char* kNote = "chosen in the menu.txt";
constexpr const char* kProofs = "songs copied by the menu.txt";
constexpr size_t kMaxNoteBytes = 64 * 1024;

std::string OneLine(std::string s) {   // (a file's name can have a line break on Linux)
    for (char& c : s) {
        if (static_cast<unsigned char>(c) < ' ') c = '?';
    }
    return s;
}

void WriteChosen(const fs::path& dir, const std::vector<ChosenSong>& songs) {
    std::error_code ec;
    if (songs.empty()) {
        if (fs::is_regular_file(dir / kNote, ec)) fs::remove(dir / kNote, ec);
        return;
    }
    std::string text =
        "# The songs here that were chosen in the settings menu (Sound, Music), with their size and what they were\n"
        "# called. Only for the names the menu shows: the files themselves are what the game plays.\n";
    for (const ChosenSong& s : songs) text += fmt::format("{} = {} {}\n", s.file, s.size, s.shown);
    WriteFileAtomically(dir / kNote, std::vector<uint8_t>(text.begin(), text.end()));
}

// A name of a file of the folder itself and nothing else: the note is a file that can come from anybody.
bool PlainName(const std::string& s) {
    return !s.empty() && s.size() <= 200 && s != "." && s != ".." && s.find_first_of("/\\:") == std::string::npos;
}

bool Unchanged(const OwnFile& f) {
    std::error_code a, b;
    return fs::file_size(f.path, a) == f.size && fs::last_write_time(f.path, b) == f.time && !a && !b;
}

// The sum (FNV-1a, 64 bits) of a file's content; false when it could not be read to its end.
bool ContentSum(const fs::path& file, uint64_t& sum) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return false;
    sum = 0xcbf29ce484222325ull;
    std::vector<char> part(1 << 20);
    while (in) {
        in.read(part.data(), std::streamsize(part.size()));
        for (std::streamsize i = 0; i < in.gcount(); ++i) sum = (sum ^ uint8_t(part[size_t(i)])) * 0x100000001b3ull;
    }
    return in.eof() && !in.bad();
}

bool SameContent(const fs::path& a, const fs::path& b) {
    std::ifstream x(a, std::ios::binary), y(b, std::ios::binary);
    if (!x || !y) return false;
    std::vector<char> p(1 << 20), q(1 << 20);
    for (;;) {
        x.read(p.data(), std::streamsize(p.size()));
        y.read(q.data(), std::streamsize(q.size()));
        if (x.bad() || y.bad() || x.gcount() != y.gcount() || !std::equal(p.begin(), p.begin() + x.gcount(), q.begin())) return false;
        if (x.eof() && y.eof()) return true;
        if (x.eof() != y.eof()) return false;
    }
}

// May this file go for good? Only when the same song is somewhere else for certain; asked of the file as it is now.
bool ThereIsAnother(const OwnFile& f, const std::vector<MenuCopy>& proofs) {
    if (f.copy) return !f.twin.empty() && SameContent(f.path, f.twin);
    std::error_code ec, et;
    const uint64_t size = fs::file_size(f.path, ec);
    const int64_t time = TimeOf(fs::last_write_time(f.path, et));
    const std::string name = PathText(f.path.filename());
    if (ec || et) return false;
    for (const MenuCopy& c : proofs) {
        uint64_t sum = 0;
        if (c.file == name && c.size == size && c.time == time && ContentSum(f.path, sum) && sum == c.sum) return true;
    }
    return false;
}

void WriteMenuCopies(const fs::path& cache_dir, const std::vector<MenuCopy>& copies) {
    std::string text = "# The songs in the music folder that the settings menu copied there: size, time, sum, name.\n";
    for (const MenuCopy& c : copies) text += fmt::format("{} {} {:016x} {}\n", c.size, c.time, c.sum, c.file);
    WriteFileAtomically(cache_dir / kProofs, std::vector<uint8_t>(text.begin(), text.end()));
}

// A folder, or not there yet; not a file, and not a link to somewhere else.
bool ReplacedIsUsable(const fs::path& dir) {
    std::error_code ec;
    const fs::file_type type = fs::symlink_status(dir / kReplacedFolder, ec).type();
    return type == fs::file_type::not_found || type == fs::file_type::directory;
}

// Out of the way, into music/replaced, under its own name or with a number. Empty when that failed.
fs::path MoveAway(const fs::path& dir, const fs::path& file) {
    std::error_code ec;
    const fs::path folder = dir / kReplacedFolder;
    if (!ReplacedIsUsable(dir)) return {};
    const bool made = fs::create_directory(folder, ec);
    for (int n = 1; n < 1000; ++n) {
        fs::path to = folder / file.stem();
        if (n > 1) to += fmt::format(" ({})", n);
        to += file.extension();
        if (fs::exists(fs::symlink_status(to, ec))) continue;
        ec.clear();
        fs::rename(file, to, ec);
        if (!ec) return to;
        break;
    }
    if (made) fs::remove(folder, ec);   // made for nothing (and empty: with anything in it this does nothing)
    return {};
}

// DT_TEST_SLOW_COPY=<ms>, a test switch: every megabyte takes that much longer.
void TestDelay() {
    static const char* const test = std::getenv("DT_TEST_SLOW_COPY");
    if (test != nullptr) std::this_thread::sleep_for(std::chrono::milliseconds(std::atoll(test)));
}

// `from` into the new file `to`. Empty when all of it is there.
std::string Copy(const fs::path& from, const fs::path& to, const std::atomic<bool>& cancel, std::atomic<double>& fraction) {
    std::error_code ec;
    const uint64_t size = fs::file_size(from, ec);
    std::ifstream in(from, std::ios::binary);
    if (ec || !in) return "it cannot be read any more";
    const fs::space_info room = fs::space(to.parent_path(), ec);
    if (!ec && room.available < size) return "there is not enough room on the drive";
    std::ofstream out(to, std::ios::binary | std::ios::trunc);
    if (!out) return "the music folder cannot be written to";
    std::vector<char> part(1 << 20);
    uint64_t done = 0;
    while (done < size && !cancel.load()) {
        const size_t want = size_t(std::min<uint64_t>(part.size(), size - done));
        if (!in.read(part.data(), std::streamsize(want))) return "it could not be read to its end";
        if (!out.write(part.data(), std::streamsize(want))) return "the music folder could not take all of it";
        done += want;
        fraction.store(double(done) / double(size));
        TestDelay();
    }
    out.close();   // (a full disk may show only here)
    if (out.fail() || (!cancel.load() && (fs::file_size(to, ec) != size || ec))) return "the music folder could not take all of it";
    return {};
}

constexpr const char* kChangedMeanwhile = "another file for it has come into the music folder meanwhile, please look again";

SongResult Do(const fs::path& dir, const fs::path& cache_dir, const SongRequest& r, const std::atomic<bool>& cancel, std::atomic<double>& fraction) {
    SongResult result;
    std::error_code ec;
    std::vector<ChosenSong> note = ReadChosen(dir);
    std::vector<MenuCopy> proofs = ReadMenuCopies(cache_dir);
    // Only ever a plain file of the music folder itself (or a link there: that goes, not what it leads to).
    const auto ours = [&dir](const fs::path& file) {
        std::error_code one;
        const fs::file_type type = fs::symlink_status(file, one).type();
        return file.parent_path() == dir && (type == fs::file_type::regular || type == fs::file_type::symlink);
    };
    const auto there = [](const fs::path& file) {
        std::error_code one;
        return fs::exists(fs::symlink_status(file, one));
    };
    for (const OwnFile& old : r.old) {
        if (there(old.path) && !Unchanged(old)) {
            result.why = kChangedMeanwhile;
            return result;
        }
    }
    const auto goes = [&](const OwnFile& old) {   // with a new song an import's copy stays: it gives way to it anyway
        return r.source.empty() || !old.copy;
    };
    if (!ReplacedIsUsable(dir)) {   // seen before anything is touched
        for (const OwnFile& old : r.old) {
            if (!goes(old) || !there(old.path) || (!r.source.empty() && SameFile(old.path, r.source)) || ThereIsAnother(old, proofs)) continue;
            result.why = fmt::format("{} would be moved to the folder \"{}\" in the music folder, but that is no folder", old.file, kReplacedFolder);
            return result;
        }
    }
    // One old file away: true when it is gone.
    const auto take_away = [&](const OwnFile& old) {
        if (!there(old.path)) return true;
        if (!ours(old.path)) return false;
        if (!ThereIsAnother(old, proofs)) return !MoveAway(dir, old.path).empty();
        std::error_code one;
        return fs::remove(old.path, one) && !one;
    };
    fs::path target;
    bool copied = false;
    MenuCopy proof;
    if (!r.source.empty()) {
        const std::string ext = LowerAscii(PathText(r.source.extension()));
        if (!fs::is_regular_file(r.source, ec)) {
            result.why = "it is not there any more";
            return result;
        }
        if (!CheckSong(r.source, ext, result.cut, result.why)) return result;
        fs::create_directories(dir, ec);
        target = dir / (std::string(kSlots[r.slot].name) + ext);
        if (!SameFile(r.source, target)) {
            fs::path part = target;
            part += ".tmp";
            result.why = Copy(r.source, part, cancel, fraction);
            const bool summed = result.why.empty() && !cancel.load() && ContentSum(part, proof.sum);
            // (Looked at once, here: from the next line on the new song goes in.)
            result.cancelled = result.why.empty() && cancel.load();
            fs::path moved;
            if (result.why.empty() && !result.cancelled && there(target)) {
                const auto old = std::find_if(r.old.begin(), r.old.end(), [&](const OwnFile& f) { return SameFile(f.path, target); });
                if (old == r.old.end() || !Unchanged(*old)) {
                    result.why = kChangedMeanwhile;
                } else if (!ThereIsAnother(*old, proofs)) {   // (else it is simply replaced by the rename)
                    moved = MoveAway(dir, old->path);
                    if (moved.empty()) result.why = fmt::format("{} in the music folder cannot be moved away", old->file);
                }
            }
            if (result.why.empty() && !result.cancelled) {
                fs::rename(part, target, ec);
                if (ec) {
                    result.why = fmt::format("{} in the music folder cannot be replaced", PathText(target.filename()));
                    std::error_code back;
                    if (!moved.empty()) fs::rename(moved, target, back);
                }
            }
            if (!result.why.empty() || result.cancelled) {
                fs::remove(part, ec);
                return result;
            }
            copied = true;
            std::error_code es, et;
            proof.file = PathText(target.filename());
            proof.size = fs::file_size(target, es);
            proof.time = TimeOf(fs::last_write_time(target, et));
            std::erase_if(proofs, [&](const MenuCopy& c) { return c.file == proof.file; });
            if (summed && !es && !et) proofs.push_back(proof);
        }
        result.target = PathText(target.filename());
    }
    for (const OwnFile& old : r.old) {
        if (!goes(old) || (!r.source.empty() && (SameFile(old.path, target) || SameFile(old.path, r.source)))) continue;
        if (!take_away(old)) result.kept.push_back(old.file);
    }
    if (r.source.empty() && !result.kept.empty()) {
        result.why = fmt::format("{} in the music folder cannot be taken away", result.kept.front());
    }
    // What the songs are called.
    std::erase_if(note, [&](const ChosenSong& s) {
        std::error_code one;
        try {
            return (copied && s.file == result.target) || !fs::is_regular_file(dir / rex::to_path(s.file), one);
        } catch (const std::exception&) {
            return true;
        }
    });
    if (copied) note.push_back({result.target, proof.size, OneLine(r.shown)});   // (a file that was there already is simply his)
    WriteChosen(dir, note);
    std::erase_if(proofs, [&](const MenuCopy& c) {
        std::error_code one;
        try {
            return !fs::is_regular_file(dir / rex::to_path(c.file), one);
        } catch (const std::exception&) {
            return true;
        }
    });
    WriteMenuCopies(cache_dir, proofs);
    result.ok = result.why.empty();
    return result;
}

}  // namespace

void ClearUnfinishedSongs(const fs::path& music_dir) {
    std::error_code ec;
    const auto clear = [&](const std::string& name) {
        const fs::path file = music_dir / name;
        if (fs::is_regular_file(fs::symlink_status(file, ec))) fs::remove(file, ec);
    };
    for (const Slot& slot : kSlots) {
        for (const char* ext : {".adx", ".wav", ".flac", ".ogg", ".mp3"}) clear(std::string(slot.name) + ext + ".tmp");
    }
    clear(std::string(kNote) + ".tmp");
}

std::vector<ChosenSong> ReadChosen(const fs::path& music_dir) {
    std::vector<ChosenSong> songs;
    std::vector<uint8_t> bytes;
    std::error_code ec;
    if (!fs::is_regular_file(music_dir / kNote, ec) || !ReadFile(music_dir / kNote, bytes, kMaxNoteBytes)) return songs;
    const std::string text(bytes.begin(), bytes.end());
    for (size_t at = 0; at < text.size();) {
        const size_t end = std::min(text.find('\n', at), text.size());
        std::string line = text.substr(at, end - at);
        at = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t eq = line.find(" = ");
        if (line.empty() || line[0] == '#' || eq == std::string::npos) continue;
        const size_t digits = eq + 3, space = line.find(' ', digits);
        if (space == std::string::npos || space == digits || space - digits > 15 ||
            line.find_first_not_of("0123456789", digits) != space || space + 1 >= line.size()) {
            continue;
        }
        if (!PlainName(line.substr(0, eq))) continue;
        songs.push_back({line.substr(0, eq), std::strtoull(line.c_str() + digits, nullptr, 10), line.substr(space + 1)});
        if (songs.size() >= 200) break;
    }
    return songs;
}

bool SameFile(const fs::path& a, const fs::path& b) {
    std::error_code ec;
    return a == b || (fs::equivalent(a, b, ec) && !ec);
}

int64_t TimeOf(fs::file_time_type time) { return int64_t(time.time_since_epoch().count()); }

std::vector<MenuCopy> ReadMenuCopies(const fs::path& cache_dir) {
    std::vector<MenuCopy> copies;
    std::vector<uint8_t> bytes;
    std::error_code ec;
    if (cache_dir.empty() || !fs::is_regular_file(cache_dir / kProofs, ec) || !ReadFile(cache_dir / kProofs, bytes, kMaxNoteBytes)) return copies;
    std::istringstream in(std::string(bytes.begin(), bytes.end()));
    for (std::string line; std::getline(in, line) && copies.size() < 200;) {
        std::istringstream words(line);
        MenuCopy c;
        if (!(words >> c.size >> c.time >> std::hex >> c.sum) || words.get() != ' ' || !std::getline(words, c.file) || !PlainName(c.file)) continue;
        copies.push_back(std::move(c));
    }
    return copies;
}

bool SongJob::Start(const fs::path& music_dir, const fs::path& cache_dir, SongRequest request) {
    if (Running()) return false;
    request_ = std::move(request);
    state_ = std::make_shared<State>();
    const auto work = [state = state_, dir = music_dir, cache = cache_dir, request = request_] {
        // Behind everything the game does: it may be running a race meanwhile.
#if defined(_WIN32)
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
#elif defined(__linux__)
        setpriority(PRIO_PROCESS, 0, 10);   // 0 is this thread alone on Linux
#endif
        SongResult result;
        try {
            result = Do(dir, cache, request, state->cancel, state->fraction);
        } catch (const std::exception&) {   // out of memory, a name the system cannot take
            result = SongResult{};
            result.why = "it could not be read";
        }
        std::lock_guard<std::mutex> lock(state->mutex);
        state->result = std::move(result);
        state->running.store(false);
    };
    try {
        std::thread(work).detach();
    } catch (const std::system_error&) {
        state_->result.why = "the system has no thread free for it";
        state_->running.store(false);
        return false;
    }
    return true;
}

bool SongJob::Running() const { return state_ && state_->running.load(); }
double SongJob::Fraction() const { return state_ ? state_->fraction.load() : 0.0; }
void SongJob::Cancel() {
    if (state_) state_->cancel.store(true);
}
SongResult SongJob::Result() const {
    if (!state_) return {};
    std::lock_guard<std::mutex> lock(state_->mutex);
    return state_->result;
}

}  // namespace dt_music
