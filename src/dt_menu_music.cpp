// Daytona USA -- the settings menu's page "Music" (dt_menu_music.h).
//
// A song of the player's own is copied into the music folder under the name of its place, by dt_own_songs.cpp's thread:
// the folder is what counts, whoever put a file there. Before a file of the player's goes, the page asks.
//
// The import is dt_music_import.cpp's, on its own thread; which songs then play is the setting
// [Audio] course_songs (dt_music_sets.h), so the menu's Undo, its save and its "takes effect at the
// next start" work as for every other row, and no file is touched for it. Whatever reads a
// disk is done on a thread too: this page is drawn with the game's pictures.

#include "dt_menu_music.h"

#include "dt_image_list.h"
#include "dt_music_import.h"
#include "dt_music_internal.h"
#include "dt_music_sets.h"
#include "dt_own_songs.h"

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/logging.h>

#include <fmt/format.h>

#include "imgui.h"
#include "imgui_internal.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace dt_menu {

namespace {

namespace fs = std::filesystem;
using pmenu::Row;
using pmenu::Tone;

constexpr const char* kPageTitle = "Music";
constexpr const char* kMoreTitle = "More songs";
constexpr const char* kSetting = "course_songs";
constexpr const char* kLastFolder = "last_import_folder.txt";   // in the cache folder
constexpr const char* kLastSongFolder = "last_song_folder.txt";
constexpr const char* kNextStart = "* From the next start of the game. ";
const std::string kStar = "*  ";   // before the value: what is too long loses its end

// What the page knows, for as long as the program runs: an import goes on with the menu closed.
struct State {
    dt_music::ImportJob job;
    bool started = false;           // an import whose end the player has not been told
    std::string image;              // its file's name
    bool have_report = false;
    dt_music::ImportReport report;  // the last one's
    uint64_t wait_for = 0;          // the library read that shows what it brought

    dt_music::SongJob song;         // a song on its way into the music folder
    bool song_started = false;      // ... whose end the player has not been told
    uint64_t song_wait_for = 0;
    std::string song_before;        // what played there
    std::array<bool, dt_music::kSlotCount> changed{};   // since the game started: what it plays now is another

    // The library, read on a thread.
    std::mutex mutex;
    std::shared_ptr<const dt_music::Library> library;
    uint64_t have = 0;
    std::atomic<uint64_t> asked{0};
};
// Never destroyed: its threads may outlive main().
State& TheState() {
    static State* const state = new State;
    return *state;
}

uint64_t ReadLibraryAgain() {
    State& s = TheState();
    const uint64_t serial = s.asked.fetch_add(1) + 1;
    const auto work = [&s, serial, dir = dt_music::MusicFolder()] {
        auto library = std::make_shared<dt_music::Library>();
        try {
            *library = dt_music::ReadLibrary(dir);
        } catch (const std::exception& e) {
            REXLOG_WARN("music: the music folder could not be looked through: {}", e.what());
        }
        std::lock_guard<std::mutex> lock(s.mutex);
        if (serial > s.have) {
            s.library = std::move(library);
            s.have = serial;
        }
    };
    try {
        std::thread(work).detach();
    } catch (const std::system_error&) {
        work();
    }
    return serial;
}

std::shared_ptr<const dt_music::Library> TheLibrary(uint64_t* serial = nullptr) {
    State& s = TheState();
    std::lock_guard<std::mutex> lock(s.mutex);
    if (serial != nullptr) *serial = s.have;
    return s.library;
}

void RememberFolder(const char* name, const fs::path& folder) {
    const auto work = [file = dt_music::CacheFolder() / name, folder] {
        try {
            const std::string text = rex::path_to_utf8(folder);
            dt_music::detail::WriteFileAtomically(file, std::vector<uint8_t>(text.begin(), text.end()));
        } catch (const std::exception&) {   // a name that is no text: not remembered
        }
    };
    try {
        std::thread(work).detach();
    } catch (const std::system_error&) {
    }
}

fs::path RememberedFolder(const char* name) {
    std::vector<uint8_t> text;
    std::error_code ec;
    const fs::path file = dt_music::CacheFolder() / name;
    if (!fs::is_regular_file(file, ec) || !dt_music::detail::ReadFile(file, text, 64 * 1024)) return {};
    try {
        return rex::to_path(std::string(text.begin(), text.end()));
    } catch (const std::exception&) {
        return {};
    }
}

// False: it could not be started, and the report says why.
bool StartImport(const fs::path& image) {
    State& s = TheState();
    if (s.started || s.job.Running()) return true;
    s.image = dt_music::detail::PathText(image.filename());
    s.have_report = false;
    if (!s.job.Start(image, dt_music::MusicFolder(), false)) {
        s.report = s.job.Report();
        s.have_report = true;
        REXLOG_WARN("music: import from {}: {}", s.image, s.report.refusal);
        return false;
    }
    s.started = true;
    s.wait_for = 0;
    REXLOG_WARN("music: importing from {}", s.image);
    RememberFolder(kLastFolder, image.parent_path());
    return true;
}

// What the last import came to: the page a player gets when it ends, and the row that opens it again.
struct Result {
    std::string title, text;
};
Result ResultOf(pmenu::Model& model, const dt_music::Library& library);
std::unique_ptr<pmenu::Page> ResultPage(const Result& result);

// ---------------------------------------------------------------------------------------------
// The file list.

ImU32 Colour(const ImVec4& c) { return ImGui::GetColorU32(c); }

void TextIn(ImDrawList* dl, ImVec2 a, ImVec2 b, ImU32 colour, const std::string& s) {
    const float fs = ImGui::GetFontSize();
    const float y = a.y + ((b.y - a.y) - fs) * 0.5f;
    const ImVec2 size = ImGui::CalcTextSize(s.c_str());
    if (size.x <= b.x - a.x) {
        dl->AddText(ImVec2(a.x, y), colour, s.c_str());
        return;
    }
    ImGui::PushStyleColor(ImGuiCol_Text, colour);
    ImGui::RenderTextEllipsis(dl, ImVec2(a.x, y), ImVec2(b.x, y + fs), b.x, s.c_str(), nullptr, &size);
    ImGui::PopStyleColor();
}

// A letter the font does not have shows as "?". A name of nothing else would tell the player only that,
// so it says how many letters it has: "???? (4 letters this font does not have)".
std::string Shown(const dt_music::FolderEntry& e) {
    const std::string& name = e.name;
    size_t end = name.size();
    if (e.kind == dt_music::FolderEntry::Kind::kFile) end = std::min(end, name.rfind('.'));
    ImFont* const font = ImGui::GetFont();
    int missing = 0;
    for (size_t at = 0; at < end;) {
        const unsigned char first = static_cast<unsigned char>(name[at]);
        if (first < 0x80) {
            ++at;
            if (first == '?') ++missing;   // no valid text (dt_image_list.h)
            else if ((first >= '0' && first <= '9') || ((first | 0x20) >= 'a' && (first | 0x20) <= 'z')) return name;
            continue;
        }
        unsigned int letter = 0;
        at += size_t(std::max(1, ImTextCharFromUtf8(&letter, name.data() + at, name.data() + end)));
        if (letter <= IM_UNICODE_CODEPOINT_MAX && letter != IM_UNICODE_CODEPOINT_INVALID && font->IsGlyphInFont(ImWchar(letter))) return name;
        ++missing;
    }
    if (missing == 0) return name;
    return fmt::format("{} ({} letter{} this font does not have)", name, missing, missing == 1 ? "" : "s");
}

// A path that is too long keeps its end: "...\Games\Saturn".
std::string EndOfPath(const std::string& s, float width) {
    if (ImGui::CalcTextSize(s.c_str()).x <= width) return s;
    size_t low = 0, high = s.size();
    const auto cut = [&s](size_t at) {
        while (at < s.size() && (static_cast<unsigned char>(s[at]) & 0xC0) == 0x80) ++at;   // whole letters
        return "..." + s.substr(at);
    };
    while (low < high) {
        const size_t mid = (low + high) / 2;
        if (ImGui::CalcTextSize(cut(mid).c_str()).x <= width) high = mid;
        else low = mid + 1;
    }
    return cut(low);
}

struct FilesFor {
    std::string title;
    std::vector<std::string> kinds;
    const char* none;        // the line for a folder that has no such file
    const char* what;        // before the name of the file that has the cursor
    const char* last;        // the note of the folder used last
    std::function<void(pmenu::Menu&, const fs::path&)> choose;   // after the list has closed
};

class FilesPage final : public pmenu::Page {
public:
    explicit FilesPage(FilesFor list) : for_(std::move(list)), reader_(for_.kinds) { reader_.OpenFirst({RememberedFolder(for_.last)}); }

    std::string title() const override { return for_.title; }

    bool nav(pmenu::Menu& menu, pmenu::Nav n) override {
        const size_t count = listing_ ? listing_->entries.size() : 0;   // the list as it was last drawn
        switch (n) {
            case pmenu::Nav::Up:
                if (selected_ > 0) Select(selected_ - 1);
                return true;
            case pmenu::Nav::Down:
                if (selected_ + 1 >= count) return false;   // on to the buttons
                Select(selected_ + 1);
                return true;
            case pmenu::Nav::Accept:
                Choose(menu);
                return true;
            case pmenu::Nav::Right:
                return true;
            default:
                return false;
        }
    }

    void draw(pmenu::Menu& menu, const pmenu::PaneContext& ctx) override {
        Look();
        const pmenu::Theme& t = menu.theme();
        const float s = ctx.scale;
        const float width = ImGui::GetContentRegionAvail().x;
        const std::string where = listing_ ? listing_->title : std::string();
        ImGui::TextUnformatted(EndOfPath(where, width).c_str());

        const float row_h = t.row_height * s;
        const float below = ImGui::GetFontSize() * 3.0f + t.item_spacing.y * s * 2.0f;
        ImGui::BeginChild("##files", ImVec2(0.0f, -below), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoNav);
        const size_t count = listing_ ? listing_->entries.size() : 0;
        bool chosen = false;
        const float step = row_h + ImGui::GetStyle().ItemSpacing.y;
        if (scroll_ && count > 0) {
            // By hand: a row out of sight is not drawn, so it could not ask for it itself.
            const float top = float(selected_) * step, seen = ImGui::GetWindowHeight() - 2.0f * ImGui::GetStyle().WindowPadding.y;
            if (top < ImGui::GetScrollY()) ImGui::SetScrollY(top);
            else if (top + row_h > ImGui::GetScrollY() + seen) ImGui::SetScrollY(top + row_h - seen);
            scroll_ = false;
        }
        ImDrawList* const dl = ImGui::GetWindowDrawList();
        ImGuiListClipper clipper;
        clipper.Begin(int(count), step);
        while (clipper.Step()) {
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
                const dt_music::FolderEntry& e = listing_->entries[size_t(i)];
                ImGui::PushID(i);
                const ImVec2 a = ImGui::GetCursorScreenPos();
                const float w = ImGui::GetContentRegionAvail().x;
                const ImVec2 b(a.x + w, a.y + row_h);
                ImGui::InvisibleButton("##file", ImVec2(w, row_h));
                if (ImGui::IsItemClicked()) {   // the first click selects, the next one on the same row chooses
                    if (selected_ == size_t(i)) chosen = true;
                    else Select(size_t(i));
                    scroll_ = false;
                }
                if (selected_ == size_t(i)) {
                    dl->AddRectFilled(a, b, Colour(t.selected_bg), t.frame_rounding * s);
                    if (ctx.focused) {
                        dl->AddRect(ImVec2(a.x - 1, a.y - 1), ImVec2(b.x + 1, b.y + 1), Colour(t.accent), t.frame_rounding * s, 0,
                                    2.0f * s);
                    }
                }
                const bool file = e.kind == dt_music::FolderEntry::Kind::kFile;
                const ImU32 soft = Colour(ImVec4(0.72f, 0.72f, 0.72f, 1.0f));
                const float about = e.about.empty() ? 0.0f : ImGui::CalcTextSize(e.about.c_str()).x + 12.0f * s;
                TextIn(dl, ImVec2(a.x + 8.0f * s, a.y), ImVec2(b.x - about - 8.0f * s, b.y), Colour(file ? t.marker : t.text),
                       file ? Shown(e) : e.kind == dt_music::FolderEntry::Kind::kUp ? "..  (one up)" : Shown(e) + "  >");
                if (about > 0.0f) TextIn(dl, ImVec2(b.x - about + 4.0f * s, a.y), b, soft, e.about);
                ImGui::PopID();
            }
        }
        ImGui::EndChild();

        std::string line;
        if (listing_ && !listing_->problem.empty()) line = listing_->problem;
        else if (listing_ && listing_->left_out > 0) line = fmt::format("{} more entries are not shown.", listing_->left_out);
        else if (listing_ && !listing_->folder.empty() && !HasFile()) line = for_.none;
        const bool reading = reader_.Reading() && !(reader_.Offered() && listing_ && !listing_->problem.empty());
        if (reading) line = "Reading...";
        ImGui::PushStyleColor(ImGuiCol_Text, listing_ && !listing_->problem.empty() && !reading ? t.bad : t.dim);
        ImGui::TextUnformatted(line.c_str());
        ImGui::PopStyleColor();
        if (const dt_music::FolderEntry* e = Current(); e != nullptr && e->kind == dt_music::FolderEntry::Kind::kFile) {
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextUnformatted((for_.what + e->name).c_str());
            ImGui::PopTextWrapPos();
        }
        if (chosen) Choose(menu);   // last: it may close this page
    }

    std::string describe() const override {
        const dt_music::FolderEntry* e = Current();
        return for_.title + "/" + (e != nullptr ? e->name : reader_.Reading() ? "(reading)" : "");
    }

private:
    const dt_music::FolderEntry* Current() const {
        return listing_ && selected_ < listing_->entries.size() ? &listing_->entries[selected_] : nullptr;
    }
    bool HasFile() const {
        return !listing_->entries.empty() && listing_->entries.back().kind == dt_music::FolderEntry::Kind::kFile;   // they are last
    }
    void Look() {
        reader_.OfferWayOut();
        std::shared_ptr<const dt_music::FolderListing> now = reader_.Listing();
        if (now == listing_) return;
        listing_ = std::move(now);
        selected_ = listing_ ? listing_->selected : 0;
        scroll_ = true;
    }
    void Select(size_t i) {
        reader_.StopWaiting();   // no other list under the player's hands
        selected_ = i;
        scroll_ = true;
    }
    void Choose(pmenu::Menu& menu) {
        const dt_music::FolderEntry* e = Current();
        if (e == nullptr) return;
        if (e->kind != dt_music::FolderEntry::Kind::kFile) {
            reader_.Open(e->path, e->kind == dt_music::FolderEntry::Kind::kUp ? listing_->folder : fs::path());
            return;
        }
        const auto choose = for_.choose;
        const fs::path path = e->path;
        menu.pop();   // (this page is gone)
        choose(menu, path);
    }

    const FilesFor for_;
    dt_music::FolderReader reader_;
    std::shared_ptr<const dt_music::FolderListing> listing_;
    size_t selected_ = 0;
    bool scroll_ = true;
};

// ---------------------------------------------------------------------------------------------
// The words.

std::string TitleOf(const dt_music::Library& library, const std::string& id) {
    if (const dt_music::ImportedSet* set = library.Find(id)) return set->title;
    return id;
}

bool MusicIsOff(pmenu::Model& model) { return !model.get_bool("custom_music"); }

Result ResultOf(pmenu::Model& model, const dt_music::Library& library) {
    const State& s = TheState();
    const dt_music::ImportReport& r = s.report;
    const int songs = r.imported + r.unchanged;
    Result out;
    if (!r.ok) {
        out.title = r.cancelled ? "Import stopped" : songs > 0 ? "Import stopped part way" : "Not imported";
        out.text = s.image;
        if (!r.cancelled) {
            std::string why = r.refusal;   // some of them start with the file's name
            if (why.starts_with(s.image + " ")) out.text = why;
            else {
                if (!why.empty() && why[0] >= 'a' && why[0] <= 'z') why[0] = char(why[0] - 'a' + 'A');
                out.text += "\n\n" + why;
            }
            out.text += ".";
        }
        if (songs > 0) {
            out.text += fmt::format("\n\n{} songs were imported before that and are whole. Import it again for the rest.", songs);
        }
        return out;
    }
    out.title = "Imported";
    out.text = r.disc + "\n";
    if (r.imported > 0) out.text += fmt::format("{} songs imported", r.imported);
    if (r.unchanged > 0) out.text += fmt::format("{}{} songs were there already", r.imported > 0 ? ", " : "", r.unchanged);
    if (r.failed > 0) out.text += fmt::format(", {} could not be read (import.txt beside the songs says why)", r.failed);
    out.text += ".\n\n";
    const dt_music::ImportedSet* const set = library.Find(r.source);
    if (set == nullptr || !set->playable()) {
        out.text += fmt::format("Which of them belong to the three courses is not known for this disc, so none plays by itself. "
                                "The songs are in music/imported/{}; course_songs.txt there says how to pick them.",
                                r.source);
        return out;
    }
    const std::string choice = dt_music::UsableChoice(library, model.get(kSetting));
    if (dt_music::ShownChoice(library, choice) != set->id) {
        out.text += "The courses go on playing what was chosen before. Choose this set under \"Play the songs of\" to hear it there.";
        return out;
    }
    out.text += "From the next start of the game:\n";
    for (size_t i = 0; i < dt_music::kCourses; ++i) {
        out.text += fmt::format("{}: {}\n", dt_music::kCourseList[i].label, dt_music::SongOfCourse(library, choice, i).text);
    }
    if (MusicIsOff(model)) out.text += "\n\"Your own music\" on the Sound page is off: turn it on to hear them.";
    return out;
}

std::unique_ptr<pmenu::Page> ResultPage(const Result& result) {
    return std::make_unique<pmenu::AskPage>(result.title, result.text, std::vector<pmenu::AskButton>{{"OK", nullptr, false}});
}

std::unique_ptr<pmenu::Page> ImagesPage() {
    return std::make_unique<FilesPage>(FilesFor{
        "Choose a disc image", {".chd", ".cue", ".gdi"}, "No .chd, .cue or .gdi file in this folder.", "Import the music from ",
        kLastFolder, [](pmenu::Menu& menu, const fs::path& image) {
            if (!StartImport(image)) menu.push(ResultPage(ResultOf(menu.model(), {})));
        }});
}

// ---------------------------------------------------------------------------------------------
// The player's own songs.

struct SlotState {
    std::string text;                          // the song that plays there
    std::vector<dt_music::OwnFile> own;        // the player's files for it, the one that plays first
    std::vector<dt_music::OwnFile> copies;     // ... an import's, where they count
    std::vector<dt_music::OwnFile> all;        // both, whether they count or not
    std::string without;                       // what plays when `own` (or without any, the copies) is gone
};
SlotState StateOf(const dt_music::Library& library, const std::string& choice, size_t slot) {
    SlotState out;
    out.all = library.slot[slot];
    for (const dt_music::OwnFile& f : out.all) {
        if (!f.copy) out.own.push_back(f);
        else if (choice == dt_music::kAuto) out.copies.push_back(f);
    }
    out.text = out.own.empty() ? "The game's own" : out.own.front().shown;
    out.without = "The game's own";
    if (slot < dt_music::kCourses) {
        const std::string next = dt_music::SongOfCourse(library, choice, slot, true).text;
        if (out.own.empty()) out.text = next;
        if (!out.own.empty() || choice != dt_music::kAuto) out.without = next;
    }
    return out;
}

// The player's other files for the slot, in a sentence; empty with one or none. (Under a game file's own name, d1a_...,
// the first is for one of the two sets of songs, arcade or arranged, and the next may play in the other.)
std::string OtherFiles(const SlotState& now) {
    if (now.own.size() < 2) return {};
    const std::string who = now.own.size() == 2 ? now.own[1].file + " is" : fmt::format("{} more files are", now.own.size() - 1);
    const bool one_set = dt_music::detail::LowerAscii(now.own.front().file).starts_with("d1");
    return who + (one_set ? " there for it as well." : now.own.size() == 2 ? " there for it as well and is not played." : " there for it and are not played.");
}

// "My Song.mp3 (beginner.mp3)" where the menu gave the file its name.
std::string WithFile(const dt_music::OwnFile& f) { return f.shown == f.file ? f.file : f.shown + " (" + f.file + ")"; }

constexpr const char* kReplaced =
#if defined(_WIN32)
    "music\\replaced";
#else
    "music/replaced";
#endif

// "a", "a and b", "a, b and c"
std::string Listed(const std::vector<std::string>& names) {
    std::string text;
    for (size_t i = 0; i < names.size(); ++i) text += (i == 0 ? "" : i + 1 == names.size() ? " and " : ", ") + names[i];
    return text;
}

// The first words of a text for a box of a row: at most `most` bytes and whole letters, whatever the text is.
std::string FirstWords(std::string text, size_t most) {
    if (text.size() <= most) return text;
    size_t end = text.rfind(' ', most - 2);
    if (end == std::string::npos || end == 0) end = most - 2;
    while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) --end;
    text.resize(end);
    while (!text.empty() && (text.back() == ',' || text.back() == ' ')) text.pop_back();
    return text + " ...";
}

void StartSong(pmenu::Menu& menu, dt_music::SongRequest request, const std::string& before) {
    State& s = TheState();
    if (s.song_started) {
        menu.status("One song at a time: " + s.song.Request().shown + " is still being copied.", true);
        return;
    }
    s.song_started = true;   // (also when it could not be started: FollowSong says why)
    s.song_wait_for = 0;
    s.song_before = before;
    s.song.Start(dt_music::MusicFolder(), dt_music::CacheFolder(), std::move(request));
}

// Puts a song in a slot, or takes the slot's own away (no `source`): at once, or once the player has said that the
// files of his that are there for it may go. (What the menu once copied there is deleted, what he put there himself is
// moved into a folder beside it: dt_own_songs.cpp.)
void ChangeSong(pmenu::Menu& menu, size_t slot, const SlotState& now, const fs::path& source, const std::string& shown) {
    dt_music::SongRequest request;
    request.slot = slot;
    request.source = source;
    request.shown = shown;
    std::vector<dt_music::OwnFile> going = source.empty() && now.own.empty() ? now.copies : now.own;
    if (!source.empty()) {   // one of these files itself, picked in the music folder: it stays, whatever goes
        const bool plays = !going.empty() && dt_music::SameFile(going.front().path, source);
        std::erase_if(going, [&](const dt_music::OwnFile& f) { return dt_music::SameFile(f.path, source); });
        if (plays && going.empty()) {
            menu.status(std::string(dt_music::kSlots[slot].label) + ": " + shown + " is there already.", false);
            return;
        }
    }
    request.old = source.empty() ? going : now.all;
    if (going.empty()) {
        if (!source.empty()) StartSong(menu, std::move(request), now.text);
        return;
    }
    std::vector<std::string> deleted, moved;
    for (const dt_music::OwnFile& f : going) (f.made || f.copy ? deleted : moved).push_back(WithFile(f));
    std::string text = (source.empty() ? now.without : shown) + " for " + dt_music::kSlots[slot].label + ".";
    if (!moved.empty()) text += "\n\n" + Listed(moved) + (moved.size() > 1 ? " are" : " is") + " moved to " + kReplaced + ".";
    if (!deleted.empty()) {
        text += "\n\n" + Listed(deleted) + (deleted.size() > 1 ? " are" : " is") + " deleted from the music folder. ";
        text += deleted.size() > 1 ? "The songs they were copied from are not touched." : "The song it was copied from is not touched.";
    }
    menu.push(std::make_unique<pmenu::AskPage>(
        dt_music::kSlots[slot].label, std::move(text),
        std::vector<pmenu::AskButton>{
            {"Leave it as it is"},
            {source.empty() ? "Take it away" : "Replace", [&menu, request, before = now.text] { StartSong(menu, request, before); }}}));
}

// The songs of an imported set, to put one of them in a slot.
std::unique_ptr<pmenu::Page> SetSongsPage(pmenu::Menu& menu, size_t slot, const SlotState& now, const dt_music::ImportedSet& set) {
    std::vector<Row> rows;
    for (const dt_music::ImportedSet::Song& song : set.list) {
        std::string about = song.about.empty() ? "What it is, is not known." : song.about;
        if (about[0] >= 'a' && about[0] <= 'z') about[0] = char(about[0] - 'a' + 'A');
        const std::string start = song.about.empty() ? "Choose" : FirstWords(about.substr(0, about.find(" (")), 30);   // the help has all of it
        Row row = Row::action(song.file, start, [&menu, slot, now, id = set.id, title = set.title, song] {
            menu.pop();
            fs::path source = dt_music::MusicFolder() / "imported" / id;
            try {
                source /= rex::to_path(song.file);
            } catch (const std::exception&) {
                return;
            }
            ChangeSong(menu, slot, now, source, song.file + ", " + title);
        });
        row.help = std::move(about);
        rows.push_back(std::move(row));
    }
    return std::make_unique<pmenu::RowsPage>(set.title, [rows] { return rows; });
}

// What to do with one slot.
void OpenSlot(pmenu::Menu& menu, size_t slot) {
    State& s = TheState();
    const dt_music::Slot& what = dt_music::kSlots[slot];
    if (s.song_started && s.song.Request().slot == slot) {
        menu.push(std::make_unique<pmenu::AskPage>(what.label, s.song.Request().shown + " is being copied into the music folder.",
                                                   std::vector<pmenu::AskButton>{{"Go on"}, {"Stop", [&s] { s.song.Cancel(); }}}));
        return;
    }
    const std::shared_ptr<const dt_music::Library> library = TheLibrary();
    if (!library) return;
    const SlotState now = StateOf(*library, dt_music::UsableChoice(*library, menu.model().get(kSetting)), slot);

    std::string text = now.own.empty() ? now.text : WithFile(now.own.front());
    text += ".";
    if (const std::string others = OtherFiles(now); !others.empty()) text += "\n\n" + others;
    if (*what.when != '\0') text += std::string("\n\n") + what.when;

    std::vector<pmenu::AskButton> answers;
    answers.push_back({"Choose a song", [&menu, slot, now, title = std::string("Song for ") + what.label] {
        menu.push(std::make_unique<FilesPage>(FilesFor{
            title, {".mp3", ".ogg", ".flac", ".wav", ".adx"}, "No .mp3, .ogg, .flac, .wav or .adx file in this folder.", "Play ",
            kLastSongFolder, [slot, now](pmenu::Menu& m, const fs::path& song) {
                RememberFolder(kLastSongFolder, song.parent_path());
                ChangeSong(m, slot, now, song, dt_music::detail::PathText(song.filename()));
            }}));
    }});
    for (const dt_music::ImportedSet& set : library->sets) {
        if (set.list.empty()) continue;
        answers.push_back({"A song from " + set.title, [&menu, slot, now, set] { menu.push(SetSongsPage(menu, slot, now, set)); }});
    }
    if (now.own.size() > 1) {
        answers.push_back({"Keep only " + now.own.front().file, [&menu, slot, now] {
            SlotState rest = now;
            rest.without = WithFile(rest.own.front());
            rest.own.erase(rest.own.begin());
            rest.all.clear();
            ChangeSong(menu, slot, rest, {}, {});
        }});
    }
    if (!now.own.empty() || !now.copies.empty()) {
        answers.push_back({now.without, [&menu, slot, now] { ChangeSong(menu, slot, now, {}, {}); }});
    }
    answers.push_back({"Leave it as it is"});
    menu.push(std::make_unique<pmenu::AskPage>(what.label, std::move(text), std::move(answers)));
}

Row SlotRow(pmenu::Menu& menu, const dt_music::Library& library, const std::string& choice, size_t slot) {
    State& s = TheState();
    pmenu::Model& model = menu.model();
    const dt_music::Slot& what = dt_music::kSlots[slot];
    Row row = Row::action(what.label, "", [&menu, slot] { OpenSlot(menu, slot); });
    if (s.song_started && s.song.Request().slot == slot && !s.song.Request().source.empty()) {
        const int percent = int(s.song.Fraction() * 100.0);
        row.value = [percent] { return percent == 0 ? std::string("Looking at the song...") : fmt::format("Copying, {} %", percent); };
        row.help = s.song.Request().shown + ". The game goes on meanwhile, and so does this with the menu closed.";
        return row;
    }
    const SlotState now = StateOf(library, choice, slot);
    const bool later = s.changed[slot] || (slot < dt_music::kCourses && now.own.empty() && model.waits_for_restart(kSetting));
    row.value = [text = (later ? kStar : "") + now.text] { return text; };
    if (later) row.help = kNextStart;
    if (!now.own.empty() && MusicIsOff(model)) row.help += "\"Your own music\" on the Sound page is off, so the game's own song plays.";
    else if (now.own.size() > 1) row.help += OtherFiles(now);
    else row.help += *what.when != '\0' ? what.when : slot < dt_music::kCourses ? "The song of this course's races." : "";
    return row;
}

// The end of a song's copying.
void FollowSong(pmenu::rexglue::OverlayMenu& overlay) {
    State& s = TheState();
    if (!s.song_started || s.song.Running()) return;
    if (s.song_wait_for == 0) {   // what is in the folder now?
        s.song_wait_for = ReadLibraryAgain();
        return;
    }
    uint64_t have = 0;
    const std::shared_ptr<const dt_music::Library> library = TheLibrary(&have);
    if (have < s.song_wait_for || !library) return;
    s.song_started = false;
    pmenu::Model& model = overlay.model();
    pmenu::Menu& menu = overlay.menu();
    const dt_music::SongRequest& request = s.song.Request();
    const dt_music::SongResult result = s.song.Result();
    const dt_music::Slot& what = dt_music::kSlots[request.slot];
    const SlotState now = StateOf(*library, dt_music::UsableChoice(*library, model.get(kSetting)), request.slot);
    const std::string song = request.source.empty() ? now.text : request.shown;
    // Another file goes before it: one that could not be taken away, or that came into the folder just now.
    const std::string first = result.ok && !request.source.empty() && !now.own.empty() &&
                                      dt_music::detail::LowerAscii(now.own.front().file) != dt_music::detail::LowerAscii(result.target)
                                  ? now.own.front().file : std::string();
    const bool other = !request.source.empty() || song != s.song_before;   // (not when only a file that did not play went)
    if (result.ok) {
        s.changed[request.slot] = s.changed[request.slot] || other;
        REXLOG_WARN("music: {}: {} was chosen in the menu{}", what.name, song,
                    !first.empty() ? ", but " + first + " goes before it" : other ? std::string(", from the next start") : std::string());
    } else {
        REXLOG_WARN("music: {}: {} was not put there: {}", what.name, song, result.cancelled ? "stopped" : result.why);
    }
    Result page;
    if (result.cancelled) {
        // (nothing to explain)
    } else if (!result.ok) {
        page.title = request.source.empty() ? "Not changed" : "Not used";
        page.text = request.source.empty() ? "" : request.shown + "\n\n";
        std::string why = result.why;
        if (!why.empty() && why[0] >= 'a' && why[0] <= 'z' && why.rfind(".") == std::string::npos) why[0] = char(why[0] - 'a' + 'A');
        page.text += why + ". Nothing was changed.";
    } else if (result.cut || !result.kept.empty() || !first.empty()) {
        page.title = what.label;
        page.text = first.empty() ? song + ", from the next start of the game."
                                  : first + " still plays. It is in the music folder for it too, and goes before " + result.target + ".";
        if (result.cut) page.text += "\n\n" + song + " is longer than ten minutes: only the first ten are played.";
        for (const std::string& file : result.kept) page.text += "\n\n" + file + " could not be taken away.";
    }
    std::string line = result.cancelled ? "Stopped. Nothing was changed." : std::string(what.label) + ": " + song + (other ? ", from the next start." : ".");
    if (result.ok && MusicIsOff(model)) line = std::string(what.label) + ": " + song + ". \"Your own music\" is off (Sound page).";
    const pmenu::Page* const on = menu.is_open() ? menu.current_page() : nullptr;
    if (on != nullptr && (on->title() == kPageTitle || on->title() == kMoreTitle)) {
        if (!page.text.empty()) menu.push(ResultPage(page));
        else menu.status(line, false);
    } else if (!result.cancelled) {
        menu.notice(result.ok ? "Song chosen" : "Song not used", result.ok ? line : request.shown + ": " + result.why + ".");
    }
}

// ---------------------------------------------------------------------------------------------
// The pages.

// Whose songs the courses play that have none of the player's. Exactly one of these is chosen: under "auto" that is the
// first, whoever's songs it comes to.
std::vector<Row> SetRows(pmenu::Menu& menu) {
    pmenu::Model& model = menu.model();
    std::vector<Row> rows;
    const std::shared_ptr<const dt_music::Library> library = TheLibrary();
    if (!library) return rows;
    const std::string choice = dt_music::UsableChoice(*library, model.get(kSetting));
    const auto choose = [&menu, &model](const std::string& id) {
        return [&menu, &model, id] {
            if (model.set(kSetting, id)) menu.log("course songs: " + id);
        };
    };
    Row folder = Row::action("The music folder", choice == dt_music::kAuto ? "Chosen" : "Choose",
                             choose(std::string(dt_music::kAuto)));
    folder.help = "The course songs in the music folder, whoever put them there. This is the default.";
    rows.push_back(std::move(folder));
    Row game = Row::action("The game's own", choice == dt_music::kGame ? "Chosen" : "Choose",
                           choose(std::string(dt_music::kGame)));
    game.help = "The game's own three songs. A song of your own still plays in its place.";
    rows.push_back(std::move(game));
    for (const dt_music::ImportedSet& set : library->sets) {
        if (!set.playable()) continue;   // (its songs can be chosen one by one)
        Row row = Row::action(set.title, choice == set.id ? "Chosen" : "Choose", choose(set.id));
        row.help = "Its three course songs. A song of your own still plays in its place.";
        rows.push_back(std::move(row));
    }
    return rows;
}

std::vector<Row> MoreRows(pmenu::Menu& menu) {
    std::vector<Row> rows;
    const std::shared_ptr<const dt_music::Library> library = TheLibrary();
    if (!library) return rows;
    for (size_t i = dt_music::kCourses; i < dt_music::kSlotCount; ++i) rows.push_back(SlotRow(menu, *library, std::string(dt_music::kAuto), i));
    return rows;
}

std::vector<Row> Rows(pmenu::Menu& menu) {
    State& s = TheState();
    pmenu::Model& model = menu.model();
    std::vector<Row> rows;
    const std::shared_ptr<const dt_music::Library> library = TheLibrary();
    if (!library) {
        rows.push_back(Row::text("", [] { return std::string("Looking through the music folder..."); }, Tone::Dim));
        return rows;
    }
    const std::string choice = dt_music::UsableChoice(*library, model.get(kSetting));
    for (size_t i = 0; i < dt_music::kCourses; ++i) rows.push_back(SlotRow(menu, *library, choice, i));
    const bool playable = std::any_of(library->sets.begin(), library->sets.end(), [](const auto& set) { return set.playable(); });
    if (playable || choice != dt_music::kAuto) {
        Row row = Row::open_page("Play the songs of", [&menu] {
            return std::make_unique<pmenu::RowsPage>("Play the songs of", [&menu] { return SetRows(menu); });
        });
        const bool later = model.waits_for_restart(kSetting);
        const std::string text = choice == dt_music::kAuto ? "The music folder" : choice == dt_music::kGame ? "The game's own" : TitleOf(*library, choice);
        row.value = [text = (later ? kStar : "") + text] { return text; };
        row.help = std::string(later ? kNextStart : "") + "For the courses that have no song of your own.";
        rows.push_back(std::move(row));
    }
    if (s.started) {
        rows.push_back(Row::progress("Importing", [&s] { return float(s.job.Fraction()); }, [&s] { return s.job.Status(); }));
        Row stop = Row::action("Stop the import", "Stop", [&s] { s.job.Cancel(); });
        stop.help = "The game goes on meanwhile, and so does the import with this menu closed.";
        rows.push_back(std::move(stop));
    } else {
        Row open = Row::open_page("Import from a disc image", [] { return ImagesPage(); });
        open.help = "Your own Dreamcast or Saturn disc of Daytona USA, as a .chd, .cue or .gdi file. The image is only read.";
        rows.push_back(std::move(open));
        if (s.have_report) {
            Row last = Row::open_page("The last import", [&model, library] { return ResultPage(ResultOf(model, *library)); });
            last.help = s.image;
            rows.push_back(std::move(last));
        }
    }
    Row more = Row::open_page(kMoreTitle, [&menu] {
        return std::make_unique<pmenu::RowsPage>(kMoreTitle, [&menu] { return MoreRows(menu); });
    });
    more.help = "For the goals, the replays, the menus and the rest.";
    rows.push_back(std::move(more));
    return rows;
}

}  // namespace

pmenu::Row MusicRow(pmenu::Menu& menu) {
    Row row = Row::open_page(kPageTitle, [&menu] {
        ReadLibraryAgain();
        return std::make_unique<pmenu::RowsPage>(kPageTitle, [&menu] { return Rows(menu); });
    });
    row.help = "Songs of your own in place of the game's, and the music of your own Dreamcast or Saturn disc of the game.";
    return row;
}

void FollowMusic(pmenu::rexglue::OverlayMenu& overlay) {   // holds the menu's lock (dt_menu_music.h)
    FollowSong(overlay);
    State& s = TheState();
    if (!s.started || s.job.Running()) return;
    if (s.wait_for == 0) {   // it has ended: what is in the folder now?
        s.report = s.job.Report();
        s.wait_for = ReadLibraryAgain();
        return;
    }
    uint64_t have = 0;
    const std::shared_ptr<const dt_music::Library> library = TheLibrary(&have);
    if (have < s.wait_for || !library) return;
    s.started = false;
    s.have_report = true;
    pmenu::Model& model = overlay.model();
    pmenu::Menu& menu = overlay.menu();
    // The first set to come in is what the player wants to hear. Once anything was chosen, or put in the music folder by the
    // command, that stays.
    const dt_music::ImportedSet* const set = s.report.ok ? library->Find(s.report.source) : nullptr;
    if (set != nullptr && set->playable() && model.get(kSetting) == dt_music::kAuto &&
        dt_music::ShownChoice(*library, std::string(dt_music::kAuto)) == dt_music::kGame) {
        model.set(kSetting, set->id);
        std::string why;
        if (!menu.is_open() && !overlay.SaveNow(&why)) REXLOG_WARN("music: the choice could not be saved: {}", why);
    }
    const Result result = ResultOf(model, *library);
    REXLOG_WARN("music: import from {}: {}; {} new, {} there already, {} not read{}{}", s.image, result.title,
                s.report.imported, s.report.unchanged, s.report.failed, s.report.refusal.empty() ? "" : "; ", s.report.refusal);
    const pmenu::Page* const page = menu.is_open() ? menu.current_page() : nullptr;
    if (page != nullptr && page->title() == kPageTitle) {
        menu.push(ResultPage(result));
    } else {
        menu.notice(result.title == "Imported" ? "Music imported" : "Music: " + result.title,
                    s.report.ok ? TitleOf(*library, s.report.source) + ". More on the Music page (Sound)." : "The Music page (Sound) says why.");
    }
}

void StopMusicWork() {
    State& s = TheState();
    const bool song = s.song.Running();
    if (!s.job.Running() && !song) return;
    s.job.Cancel();
    s.song.Cancel();
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while ((s.job.Running() || s.song.Running()) && std::chrono::steady_clock::now() < until) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    REXLOG_WARN("music: {} was stopped, the game ends{}",
                song ? "the copying of " + s.song.Request().shown : "the import from " + s.image, s.job.Running() || s.song.Running() ? " (it had not answered after two seconds)" : "");
}

}  // namespace dt_menu
