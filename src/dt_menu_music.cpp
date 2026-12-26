// Daytona USA -- the settings menu's page "Music from another version" (dt_menu_music.h).
//
// The import is dt_music_import.cpp's, on its own thread; which songs then play is the setting
// [Audio] course_songs (dt_music_sets.h), so the menu's Undo, its save and its "takes effect at the
// next start" work as for every other row, and no file of the player's is touched. Whatever reads a
// disk is done on a thread too: this page is drawn with the game's pictures.

#include "dt_menu_music.h"

#include "dt_image_list.h"
#include "dt_music_import.h"
#include "dt_music_internal.h"
#include "dt_music_sets.h"

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/logging.h>

#include <fmt/format.h>

#include "imgui.h"
#include "imgui_internal.h"

#include <algorithm>
#include <atomic>
#include <chrono>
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

constexpr const char* kPageTitle = "Music from another version";
constexpr const char* kFilesTitle = "Choose a disc image";
constexpr const char* kSetting = "course_songs";
constexpr const char* kLastFolder = "last_import_folder.txt";   // in the cache folder

// What the page knows, for as long as the program runs: an import goes on with the menu closed.
struct State {
    dt_music::ImportJob job;
    bool started = false;           // an import whose end the player has not been told
    std::string image;              // its file's name
    bool have_report = false;
    dt_music::ImportReport report;  // the last one's
    uint64_t wait_for = 0;          // the library read that shows what it brought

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

void RememberFolder(const fs::path& folder) {
    const auto work = [file = dt_music::CacheFolder() / kLastFolder, folder] {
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

fs::path RememberedFolder() {
    std::vector<uint8_t> text;
    std::error_code ec;
    const fs::path file = dt_music::CacheFolder() / kLastFolder;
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
    RememberFolder(image.parent_path());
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
    if (e.kind == dt_music::FolderEntry::Kind::kImage) end = std::min(end, name.rfind('.'));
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

class FilesPage final : public pmenu::Page {
public:
    FilesPage() { reader_.OpenFirst({RememberedFolder()}); }

    std::string title() const override { return kFilesTitle; }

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
                const bool image = e.kind == dt_music::FolderEntry::Kind::kImage;
                const ImU32 soft = Colour(ImVec4(0.72f, 0.72f, 0.72f, 1.0f));
                const float about = e.about.empty() ? 0.0f : ImGui::CalcTextSize(e.about.c_str()).x + 12.0f * s;
                TextIn(dl, ImVec2(a.x + 8.0f * s, a.y), ImVec2(b.x - about - 8.0f * s, b.y), Colour(image ? t.marker : t.text),
                       image ? Shown(e) : e.kind == dt_music::FolderEntry::Kind::kUp ? "..  (one up)" : Shown(e) + "  >");
                if (about > 0.0f) TextIn(dl, ImVec2(b.x - about + 4.0f * s, a.y), b, soft, e.about);
                ImGui::PopID();
            }
        }
        ImGui::EndChild();

        std::string line;
        if (listing_ && !listing_->problem.empty()) line = listing_->problem;
        else if (listing_ && listing_->left_out > 0) line = fmt::format("{} more entries are not shown.", listing_->left_out);
        else if (listing_ && !listing_->folder.empty() && !HasImage()) line = "No .chd, .cue or .gdi file in this folder.";
        const bool reading = reader_.Reading() && !(reader_.Offered() && listing_ && !listing_->problem.empty());
        if (reading) line = "Reading...";
        ImGui::PushStyleColor(ImGuiCol_Text, listing_ && !listing_->problem.empty() && !reading ? t.bad : t.dim);
        ImGui::TextUnformatted(line.c_str());
        ImGui::PopStyleColor();
        if (const dt_music::FolderEntry* e = Current(); e != nullptr && e->kind == dt_music::FolderEntry::Kind::kImage) {
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextUnformatted(("Import the music from " + e->name).c_str());
            ImGui::PopTextWrapPos();
        }
        if (chosen) Choose(menu);   // last: it may close this page
    }

    std::string describe() const override {
        const dt_music::FolderEntry* e = Current();
        return std::string(kFilesTitle) + "/" + (e != nullptr ? e->name : reader_.Reading() ? "(reading)" : "");
    }

private:
    const dt_music::FolderEntry* Current() const {
        return listing_ && selected_ < listing_->entries.size() ? &listing_->entries[selected_] : nullptr;
    }
    bool HasImage() const {
        return !listing_->entries.empty() && listing_->entries.back().kind == dt_music::FolderEntry::Kind::kImage;   // they are last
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
        if (e->kind != dt_music::FolderEntry::Kind::kImage) {
            reader_.Open(e->path, e->kind == dt_music::FolderEntry::Kind::kUp ? listing_->folder : fs::path());
            return;
        }
        const bool failed = !StartImport(e->path);
        menu.pop();   // (this page is gone)
        if (failed) menu.push(ResultPage(ResultOf(menu.model(), {})));
    }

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
        out.text += "The courses go on playing what was chosen before. Choose this set on the page to hear it there.";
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

std::vector<Row> Rows(pmenu::Menu& menu) {
    State& s = TheState();
    pmenu::Model& model = menu.model();
    std::vector<Row> rows;

    // The import.
    if (s.started) {
        rows.push_back(Row::progress("Importing", [&s] { return float(s.job.Fraction()); }, [&s] { return s.job.Status(); }));
        Row stop = Row::action("Stop the import", "Stop", [&s] { s.job.Cancel(); });
        stop.help = "The game goes on meanwhile, and so does the import with this menu closed.";
        rows.push_back(std::move(stop));
    } else {
        Row open = Row::open_page("Import from a disc image", [] { return std::make_unique<FilesPage>(); });
        open.help = "Your own Dreamcast or Saturn disc of Daytona USA, as a .chd, .cue or .gdi file. Every song on it is "
                    "copied into the music folder; the image is only read.";
        rows.push_back(std::move(open));
        const std::shared_ptr<const dt_music::Library> library = TheLibrary();
        if (s.have_report && library) {
            Row last = Row::open_page("The last import", [&model, library] { return ResultPage(ResultOf(model, *library)); });
            last.help = s.image;
            rows.push_back(std::move(last));
        }
    }

    const std::shared_ptr<const dt_music::Library> library = TheLibrary();
    if (!library) {
        rows.push_back(Row::text("", [] { return std::string("Looking through the music folder..."); }, Tone::Dim));
        return rows;
    }
    std::string gone;
    const std::string choice = dt_music::UsableChoice(*library, model.get(kSetting), &gone);

    rows.push_back(Row::heading("Songs of the three courses"));
    for (size_t i = 0; i < dt_music::kCourses; ++i) {
        Row row = Row::text(dt_music::kCourseList[i].label,
                            [text = dt_music::SongOfCourse(*library, choice, i).text] { return text; });
        rows.push_back(std::move(row));
    }
    if (model.waits_for_restart(kSetting)) {
        rows.push_back(Row::text("", [] { return std::string("From the next start of the game"); }, Tone::Marker));
    }
    if (MusicIsOff(model)) {
        rows.push_back(Row::text("", [] { return std::string("\"Your own music\" is off (Sound page)"); }, Tone::Bad));
    }
    if (!gone.empty()) {
        rows.push_back(Row::text("", [id = model.get(kSetting)] { return "The chosen set is gone: " + id; }, Tone::Bad));
    }

    // Exactly one of these is chosen: under "auto" that is the first, whoever's songs it comes to.
    rows.push_back(Row::heading("Play the songs of"));
    const auto choose = [&menu, &model](const std::string& id) {
        return [&menu, &model, id] {
            if (model.set(kSetting, id)) menu.log("course songs: " + id);
        };
    };
    Row folder = Row::action("The music folder", choice == dt_music::kAuto ? "Chosen" : "Choose",
                             choose(std::string(dt_music::kAuto)));
    folder.help = "The beginner, advanced and expert songs in the music folder, whoever put them there, and the game's own "
                  "for a course that has none there. This is the default.";
    rows.push_back(std::move(folder));
    Row game = Row::action("The game's own", choice == dt_music::kGame ? "Chosen" : "Choose",
                           choose(std::string(dt_music::kGame)));
    game.help = "The game's own three songs. A song of your own in the music folder still plays in its place.";
    rows.push_back(std::move(game));
    for (const dt_music::ImportedSet& set : library->sets) {
        Row row = Row::action(set.title, !set.playable() ? "Not known" : choice == set.id ? "Chosen" : "Choose", choose(set.id));
        row.help = set.playable()
                       ? fmt::format("{} songs, in music/imported/{}. Its three course songs play in place of the game's.",
                                     set.songs, set.id)
                       : fmt::format("{} songs, in music/imported/{}. Which belong to the courses is not known: course_songs.txt "
                                     "there says how to pick them.",
                                     set.songs, set.id);
        if (!set.playable()) row.run = nullptr;
        rows.push_back(std::move(row));
    }
    return rows;
}

}  // namespace

pmenu::Row MusicImportRow(pmenu::Menu& menu) {
    Row row = Row::open_page(kPageTitle, [&menu] {
        ReadLibraryAgain();
        return std::make_unique<pmenu::RowsPage>(kPageTitle, [&menu] { return Rows(menu); });
    });
    row.help = "The songs of your own Dreamcast or Saturn disc of Daytona USA, and whose songs the three courses play.";
    return row;
}

void FollowMusicImport(pmenu::rexglue::OverlayMenu& overlay) {   // holds the menu's lock (dt_menu_music.h)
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
                    s.report.ok ? TitleOf(*library, s.report.source) + ". More on the Sound page." : "The Sound page says why.");
    }
}

void StopMusicImport() {
    State& s = TheState();
    if (!s.job.Running()) return;
    s.job.Cancel();
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (s.job.Running() && std::chrono::steady_clock::now() < until) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    REXLOG_WARN("music: the import from {} was stopped, the game ends{}", s.image,
                s.job.Running() ? " (it had not answered after two seconds)" : "");
}

}  // namespace dt_menu
