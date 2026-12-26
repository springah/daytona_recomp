// Daytona USA -- custom soundtrack, part 4: a song of the player's own put in its place from the settings menu.
//
// What the menu does is what a player can do by hand: a file named after the slot in the music folder. Nothing else is
// kept but a note of what the songs were called (kNote), for the menu to show; a file that is in it also counts as the
// player's own choice, never as the copy an import made (dt_music_sets.cpp).

#include "dt_own_songs.h"

#include "dt_music_internal.h"

#include <rex/filesystem.h>
#include <rex/logging.h>

#include <fmt/format.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <system_error>
#include <thread>
#include <utility>

namespace dt_music {

namespace fs = std::filesystem;
using namespace detail;

namespace {

constexpr const char* kNote = "chosen in the menu.txt";
constexpr size_t kMaxNoteBytes = 64 * 1024;

std::string OneLine(std::string s) {   // (a file's name can have a line break on Linux)
    for (char& c : s) {
        if (static_cast<unsigned char>(c) < ' ') c = '?';
    }
    return s;
}

bool SameFile(const fs::path& a, const fs::path& b) {
    std::error_code ec;
    return a == b || (fs::equivalent(a, b, ec) && !ec);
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

SongResult Do(const fs::path& dir, const SongRequest& r, const std::atomic<bool>& cancel, std::atomic<double>& fraction) {
    SongResult result;
    std::error_code ec;
    std::vector<ChosenSong> note = ReadChosen(dir);
    fs::path target;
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
            if (result.why.empty() && !cancel.load()) {
                fs::rename(part, target, ec);
                if (ec) result.why = fmt::format("{} in the music folder cannot be replaced", PathText(target.filename()));
            }
            if (!result.why.empty() || cancel.load()) {
                fs::remove(part, ec);
                result.cancelled = result.why.empty();
                return result;
            }
        }
    }
    for (const fs::path& old : r.remove) {
        // Only ever a plain file of the music folder itself, and never the song that was just chosen.
        if (old.parent_path() != dir || (!r.source.empty() && (SameFile(old, target) || SameFile(old, r.source)))) continue;
        std::error_code one;
        const fs::file_status what = fs::symlink_status(old, one);
        if (what.type() == fs::file_type::not_found) continue;
        if ((what.type() != fs::file_type::regular && what.type() != fs::file_type::symlink) || !fs::remove(old, one) || one) {
            result.kept.push_back(PathText(old.filename()));
        }
    }
    if (r.source.empty() && !result.kept.empty()) {
        result.why = fmt::format("{} in the music folder cannot be deleted", result.kept.front());
    }
    // What the songs are called.
    const std::string name = PathText(target.filename());
    std::erase_if(note, [&](const ChosenSong& s) {
        std::error_code one;
        try {
            return (!name.empty() && s.file == name) || !fs::is_regular_file(dir / rex::to_path(s.file), one);
        } catch (const std::exception&) {
            return true;
        }
    });
    if (!target.empty()) {
        const uint64_t size = fs::file_size(target, ec);
        if (!ec) note.push_back({name, size, OneLine(r.shown)});
    }
    WriteChosen(dir, note);
    result.ok = result.why.empty();
    return result;
}

}  // namespace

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
        songs.push_back({line.substr(0, eq), std::strtoull(line.c_str() + digits, nullptr, 10), line.substr(space + 1)});
        if (songs.size() >= 200) break;
    }
    return songs;
}

bool SongJob::Start(const fs::path& music_dir, SongRequest request) {
    if (Running()) return false;
    request_ = std::move(request);
    state_ = std::make_shared<State>();
    const auto work = [state = state_, dir = music_dir, request = request_] {
        SongResult result;
        try {
            result = Do(dir, request, state->cancel, state->fraction);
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
