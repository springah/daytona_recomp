// Daytona USA -- custom soundtrack, part 3: the imported sets, and which of them the courses play.
//
// An import (dt_music_import.cpp) puts every song of a disc into music/imported/<set>/. Which songs
// play is decided here and in dt_music.cpp at the start, by [Audio] course_songs, and NOT by moving
// files about: nothing in the music folder is ever replaced or deleted for it.
//
//   auto    the songs in the music folder play, whoever put them there (the default)
//   game    the game's own three course songs
//   <set>   the three course songs of music/imported/<set>/
//
// A player's own file for a course (beginner.wav, d1a_bgm07_beg.adx ...) wins over all three. The
// one kind of file in the music folder that does not is a copy an import made: v1.3.0 and the
// --import_music command put the course songs there as beginner.adx, advanced.adx and expert.adx.
// Such a copy is known by its bytes, which are those of the set's own song for that course. With
// `game` or a set chosen it is passed over, and stays where it is.
//
// Which song is a course's: course_songs.txt in the set's folder, written by the import with what it
// knows of the disc, and the player's to fill in for a disc it does not know. A set imported by
// v1.3.0 has none; for the two discs known then, the table below says it.

#include "dt_music_sets.h"

#include "dt_music_internal.h"

#include <rex/filesystem.h>
#include <rex/logging.h>

#include <fmt/format.h>

#include <algorithm>
#include <tuple>

namespace dt_music {

namespace fs = std::filesystem;

namespace detail {

std::string SlotOf(const std::string& key) {
    for (const Friendly& f : kFriendly) {
        if (key == f.name) return std::string(f.slot);
    }
    for (const std::string_view set : kSets) {
        if (key.size() > set.size() && key.compare(0, set.size(), set) == 0) return key.substr(set.size());
    }
    return {};
}

std::string PathText(const fs::path& path) {
    std::string out;
    const auto put = [&out](uint32_t c) {
        if (c < 0x80) {
            out.push_back(char(c));
        } else if (c < 0x800) {
            out.push_back(char(0xC0 | (c >> 6)));
            out.push_back(char(0x80 | (c & 0x3F)));
        } else if (c < 0x10000) {
            out.push_back(char(0xE0 | (c >> 12)));
            out.push_back(char(0x80 | ((c >> 6) & 0x3F)));
            out.push_back(char(0x80 | (c & 0x3F)));
        } else {
            out.push_back(char(0xF0 | (c >> 18)));
            out.push_back(char(0x80 | ((c >> 12) & 0x3F)));
            out.push_back(char(0x80 | ((c >> 6) & 0x3F)));
            out.push_back(char(0x80 | (c & 0x3F)));
        }
    };
    const auto& s = path.native();
    if constexpr (sizeof(fs::path::value_type) == 2) {
        for (size_t i = 0; i < s.size(); ++i) {
            const uint32_t c = uint16_t(s[i]);
            const uint32_t next = i + 1 < s.size() ? uint16_t(s[i + 1]) : 0;
            if (c >= 0xD800 && c < 0xDC00 && next >= 0xDC00 && next < 0xE000) {
                put(0x10000 + ((c - 0xD800) << 10) + (next - 0xDC00));
                ++i;
            } else {
                put(c >= 0xD800 && c < 0xE000 ? '?' : c);
            }
        }
    } else {
        for (size_t i = 0; i < s.size();) {
            const uint8_t c = uint8_t(s[i]);
            const size_t n = c < 0x80 ? 1 : c >= 0xC2 && c < 0xE0 ? 2 : c >= 0xE0 && c < 0xF0 ? 3 : c >= 0xF0 && c < 0xF5 ? 4 : 0;
            bool good = n != 0 && i + n <= s.size();
            for (size_t k = 1; good && k < n; ++k) good = (uint8_t(s[i + k]) & 0xC0) == 0x80;
            if (good && n == 3) {   // too long a form, or half a pair
                good = !(c == 0xE0 && uint8_t(s[i + 1]) < 0xA0) && !(c == 0xED && uint8_t(s[i + 1]) >= 0xA0);
            } else if (good && n == 4) {
                good = !(c == 0xF0 && uint8_t(s[i + 1]) < 0x90) && !(c == 0xF4 && uint8_t(s[i + 1]) >= 0x90);
            }
            if (!good) {
                out.push_back('?');
                ++i;
                continue;
            }
            for (size_t k = 0; k < n; ++k) out.push_back(char(s[i + k]));
            i += n;
        }
    }
    return out;
}

}  // namespace detail

using namespace detail;

namespace {

constexpr const char* kNote = "course_songs.txt";
constexpr size_t kMaxNoteBytes = 64 * 1024;
constexpr uint64_t kMaxCompared = 256ull << 20;   // no song is longer; nothing bigger is read to compare it

struct KnownSet {
    std::string_view id;
    const char* title;
    std::array<const char*, kCourses> course;
};
constexpr KnownSet kKnownSets[] = {
    {"dreamcast", "Dreamcast, Daytona USA", {"ADXB_000.adx", "ADXB_004.adx", "ADXB_008.adx"}},
    {"saturn-cce", "Saturn, Circuit Edition", {"track02.adx", "track03.adx", "track04.adx"}},
    {"saturn", "Saturn, Daytona USA", {nullptr, nullptr, nullptr}},
};

const KnownSet* FindKnown(std::string_view id) {
    for (const KnownSet& k : kKnownSets) {
        if (k.id == id) return &k;
    }
    return nullptr;
}

// The names the import gives its folders; nothing else under music/imported counts as a set.
bool SetName(std::string_view s) {
    if (s.empty() || s.size() > 80 || s == kAuto || s == kGame) return false;
    return std::all_of(s.begin(), s.end(),
                       [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; });
}

std::string Trimmed(std::string_view s) {
    while (!s.empty() && static_cast<unsigned char>(s.front()) <= ' ') s.remove_prefix(1);
    while (!s.empty() && static_cast<unsigned char>(s.back()) <= ' ') s.remove_suffix(1);
    return std::string(s);
}

std::vector<std::string> SmallTextLines(const fs::path& path) {
    std::error_code ec;
    std::vector<uint8_t> bytes;
    if (!fs::is_regular_file(path, ec) || !ReadFile(path, bytes, kMaxNoteBytes)) return {};
    std::vector<std::string> lines(1);
    for (const uint8_t b : bytes) {
        if (b == '\n') lines.emplace_back();
        else lines.back().push_back(char(b));
    }
    for (std::string& l : lines) l = Trimmed(l);
    return lines;
}

// A file of the set's own folder, by its plain name: no way out of the folder, and a song.
bool SongInFolder(const fs::path& dir, const std::string& name) {
    if (name.empty() || name.size() > 200 || name.front() == '.' ||
        name.find_first_of("/\\:") != std::string::npos) {
        return false;
    }
    try {
        const fs::path file = dir / rex::to_path(name);
        std::error_code ec;
        return fs::is_regular_file(file, ec) && ReadableRank(LowerAscii(PathText(file.extension()))) >= 0;
    } catch (const std::exception&) {   // not valid text: a note somebody saved in another encoding
        return false;
    }
}

ImportedSet ReadSet(const fs::path& dir, const std::string& id) {
    ImportedSet set;
    set.id = id;
    const KnownSet* known = FindKnown(id);
    if (known != nullptr) {
        set.title = known->title;
    } else {
        // The second line of import.txt is what the import took the disc for.
        const std::vector<std::string> about = SmallTextLines(dir / "import.txt");
        const bool fits = about.size() > 1 && !about[1].empty() && about[1].size() <= 80;
        set.title = fits && about[1].starts_with("Dreamcast:") ? about[1] : fits && about[1].starts_with("Saturn:") ? about[1] : id;
    }
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code one;
        if (!it->is_regular_file(one) || LowerAscii(PathText(it->path().extension())) != ".adx") continue;
        ++set.songs;
        if (set.list.size() < 2000) set.list.push_back({PathText(it->path().filename()), {}});
    }
    std::sort(set.list.begin(), set.list.end(),
              [](const ImportedSet::Song& a, const ImportedSet::Song& b) { return a.file < b.file; });
    // "ADXB_012.adx   213.4 s  song of a course the XBLA game does not have [level +2.1 dB]" (dt_music_import.cpp)
    for (const std::string& line : SmallTextLines(dir / "import.txt")) {
        const size_t space = line.find(' '), at = line.find(" s  ");
        if (space == std::string::npos || at == std::string::npos || at < space) continue;
        const std::string file = line.substr(0, space);
        const auto song = std::find_if(set.list.begin(), set.list.end(), [&](const ImportedSet::Song& s) { return s.file == file; });
        if (song == set.list.end()) continue;
        song->about = Trimmed(std::string_view(line).substr(at + 4));
        if (const size_t level = song->about.find(" [level "); level != std::string::npos) song->about.resize(level);
        if (song->about == "(not known)") song->about.clear();
    }
    const std::vector<std::string> note = SmallTextLines(dir / kNote);
    if (!note.empty()) {
        for (const std::string& line : note) {
            const size_t eq = line.find('=');
            if (line.empty() || line[0] == '#' || eq == std::string::npos) continue;
            const std::string place = NameKey(Trimmed(std::string_view(line).substr(0, eq)));
            const std::string file = Trimmed(std::string_view(line).substr(eq + 1));
            for (size_t i = 0; i < kCourses; ++i) {
                if (place == kCourseList[i].place && SongInFolder(dir, file)) set.course[i] = file;
            }
        }
    } else if (known != nullptr) {
        for (size_t i = 0; i < kCourses; ++i) {
            if (known->course[i] != nullptr && SongInFolder(dir, known->course[i])) set.course[i] = known->course[i];
        }
    }
    return set;
}

bool SameBytes(const fs::path& a, const fs::path& b) {
    std::error_code ea, eb;
    const uint64_t na = fs::file_size(a, ea), nb = fs::file_size(b, eb);
    if (ea || eb || na != nb || na == 0 || na > kMaxCompared) return false;
    std::vector<uint8_t> x, y;
    return ReadFile(a, x) && ReadFile(b, y) && x == y;
}

}  // namespace

const ImportedSet* Library::Find(std::string_view id) const {
    for (const ImportedSet& s : sets) {
        if (s.id == id) return &s;
    }
    return nullptr;
}

Library ReadLibrary(const fs::path& music_dir) {
    Library library;
    if (music_dir.empty()) return library;
    const fs::path imported = music_dir / "imported";
    std::error_code ec;
    for (fs::directory_iterator it(imported, ec), end; !ec && it != end && library.sets.size() < 100; it.increment(ec)) {
        std::error_code one;
        const std::string id = PathText(it->path().filename());
        if (!it->is_directory(one) || !SetName(id)) continue;
        ImportedSet set = ReadSet(it->path(), id);
        if (set.songs > 0 || set.playable()) library.sets.push_back(std::move(set));
    }
    std::sort(library.sets.begin(), library.sets.end(),
              [](const ImportedSet& a, const ImportedSet& b) { return a.title != b.title ? a.title < b.title : a.id < b.id; });

    ec.clear();
    const std::vector<ChosenSong> chosen = ReadChosen(music_dir);
    const std::vector<MenuCopy> made = ReadMenuCopies(CacheFolder());
    std::array<std::string, kSlotCount> slot;
    for (size_t i = 0; i < kSlotCount; ++i) slot[i] = SlotOf(kSlots[i].name);
    for (fs::directory_iterator it(music_dir, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code one;
        if (!it->is_regular_file(one)) continue;
        const fs::path& path = it->path();
        const std::string ext = LowerAscii(PathText(path.extension()));
        if (ReadableRank(ext) < 0) continue;
        const std::string key = NameKey(PathText(path.stem()));
        const std::string its_slot = SlotOf(key);
        for (size_t i = 0; i < kSlotCount; ++i) {
            if (its_slot != slot[i]) continue;
            OwnFile file;
            file.path = path;
            file.file = file.shown = PathText(path.filename());
            file.size = it->file_size(one);
            file.time = it->last_write_time(one);
            for (const ChosenSong& c : chosen) {
                if (LowerAscii(c.file) == LowerAscii(file.file) && c.size == file.size) {
                    file.shown = c.shown;
                    file.chosen = true;
                }
            }
            for (const MenuCopy& c : made) {   // (its content is only looked at when the file is to go)
                file.made = file.made || (c.file == file.file && c.size == file.size && c.time == TimeOf(file.time));
            }
            if (i < kCourses && key == kCourseList[i].place && ext == ".adx" && !file.chosen) {
                Library::InFolder& there = library.folder[i];
                const auto set = std::find_if(library.sets.begin(), library.sets.end(), [&](const ImportedSet& s) {
                    return !s.course[i].empty() && SameBytes(path, imported / s.id / rex::to_path(s.course[i]));
                });
                if (set != library.sets.end()) {
                    there.copy_of = set->id;
                    there.copies.push_back(path);
                    file.copy = true;
                    file.twin = imported / set->id / rex::to_path(set->course[i]);
                }
            }
            library.slot[i].push_back(std::move(file));
        }
    }
    // As the start goes about it (dt_music.cpp): a game file's own name first, then by kind; the copies last.
    for (size_t i = 0; i < kSlotCount; ++i) {
        const auto order = [&](const OwnFile& f) {
            const bool friendly = NameKey(PathText(f.path.stem())).find(slot[i]) == std::string::npos;
            return std::make_tuple(f.copy, friendly, ReadableRank(LowerAscii(PathText(f.path.extension()))), std::string_view(f.file));
        };
        std::vector<OwnFile>& files = library.slot[i];
        std::sort(files.begin(), files.end(), [&](const OwnFile& a, const OwnFile& b) { return order(a) < order(b); });
        if (i < kCourses && !files.empty() && !files.front().copy) {
            library.folder[i].own = files.front().file;
            library.folder[i].own_shown = files.front().shown;
        }
    }
    return library;
}

std::string UsableChoice(const Library& library, const std::string& choice, std::string* why) {
    const std::string c = LowerAscii(Trimmed(choice));
    if (c.empty() || c == kAuto) return std::string(kAuto);
    if (c == kGame) return c;
    const ImportedSet* set = library.Find(c);
    if (set != nullptr && set->playable()) return c;
    if (why != nullptr) {
        *why = set == nullptr ? fmt::format("there is no imported set of that name (music/imported/{})", SetName(c) ? c : "...")
                              : std::string("that set has no song for any of the three courses");
    }
    return std::string(kAuto);
}

CourseSong SongOfCourse(const Library& library, const std::string& choice, size_t i, bool without_own) {
    CourseSong song;
    const Library::InFolder& there = library.folder[i];
    if (!there.own.empty() && !without_own) {
        song.from = CourseSong::From::kOwn;
        song.text = there.own_shown;
        return song;
    }
    const std::string id = choice == kAuto ? there.copy_of : choice == kGame ? std::string() : choice;
    if (const ImportedSet* set = id.empty() ? nullptr : library.Find(id); set != nullptr && !set->course[i].empty()) {
        song.from = CourseSong::From::kSet;
        song.text = set->title;
        song.set = set->id;
        return song;
    }
    song.text = "The game's own";
    return song;
}

std::string ShownChoice(const Library& library, const std::string& choice) {
    if (choice != kAuto) return choice;
    std::string one;
    bool none = true;
    for (const Library::InFolder& there : library.folder) {
        if (there.copy_of.empty()) continue;
        if (!none && there.copy_of != one) return {};
        one = there.copy_of;
        none = false;
    }
    return none ? std::string(kGame) : one;
}

void WriteCourseNote(const fs::path& set_dir, const std::array<std::string, kCourses>& course) {
    std::error_code ec;
    if (fs::exists(set_dir / kNote, ec) || ec) return;
    std::string text =
        "# The songs of this set that the three courses play when it is chosen in the settings menu\n"
        "# (Sound, Music). Each is a file in this folder. Take the # away and\n"
        "# put a name in to choose one yourself; importing the disc again leaves this file as it is.\n";
    for (size_t i = 0; i < kCourses; ++i) {
        text += course[i].empty() ? fmt::format("# {} = \n", kCourseList[i].place)
                                  : fmt::format("{} = {}\n", kCourseList[i].place, course[i]);
    }
    WriteFileAtomically(set_dir / kNote, std::vector<uint8_t>(text.begin(), text.end()));
}

}  // namespace dt_music
