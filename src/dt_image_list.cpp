// Daytona USA -- the folders and files the settings menu's file list shows (dt_image_list.h).

#include "dt_image_list.h"

#include "dt_music_internal.h"

#include <fmt/format.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <mutex>
#include <system_error>
#include <thread>
#include <utility>

#if defined(_WIN32)
#include <windows.h>
#include <knownfolders.h>
#include <shlobj.h>
#endif

namespace dt_music {

namespace fs = std::filesystem;
using namespace detail;

namespace {

constexpr size_t kMaxEntries = 20000;      // kept in the list
constexpr size_t kMaxLookedAt = 500000;    // looked at in one folder
constexpr size_t kMaxReads = 6;            // that have not come back, in the whole program
constexpr auto kPatience = std::chrono::seconds(1);   // then the player gets a way out

// The folders that a thread is asking for at this moment, whichever page started it: each read has
// one entry, so this is their number too. Never destroyed: a thread may outlive main().
struct Reads {
    std::mutex mutex;
    std::vector<std::pair<uint64_t, fs::path>> now;
    uint64_t last_id = 0;
};
Reads& AllReads() {
    static Reads* const reads = new Reads;
    return *reads;
}
bool Waiting(const fs::path& folder) {
    Reads& r = AllReads();
    std::lock_guard<std::mutex> lock(r.mutex);
    return std::any_of(r.now.begin(), r.now.end(), [&](const auto& one) { return one.second == folder; });
}
// The thread's entry goes with it.
struct ReadEntry {
    uint64_t id = 0;   // 0: too many already
    ReadEntry() {
        Reads& r = AllReads();
        std::lock_guard<std::mutex> lock(r.mutex);
        if (r.now.size() >= kMaxReads) return;
        r.now.emplace_back(r.last_id + 1, fs::path());
        id = ++r.last_id;
    }
    ReadEntry(const ReadEntry&) = delete;
    ReadEntry& operator=(const ReadEntry&) = delete;
    ~ReadEntry() {
        Reads& r = AllReads();
        std::lock_guard<std::mutex> lock(r.mutex);
        std::erase_if(r.now, [this](const auto& one) { return one.first == id; });
    }
    // False: another thread waits for that folder already.
    bool Take(const fs::path& folder) const {
        Reads& r = AllReads();
        std::lock_guard<std::mutex> lock(r.mutex);
        for (const auto& one : r.now) {
            if (one.first != id && !folder.empty() && one.second == folder) return false;
        }
        for (auto& one : r.now) {
            if (one.first == id) one.second = folder;
        }
        return true;
    }
};

// DT_TEST_SLOW_FOLDER=<ms>:<folder>, a test switch: that folder, and what is in it, answers so much
// later, as a drive that sleeps or a share that is gone does.
void TestDelay(const fs::path& folder) {
    static const char* const test = std::getenv("DT_TEST_SLOW_FOLDER");
    if (test == nullptr) return;
    const std::string text = test, slow = text.substr(text.find(':') + 1);
    if (PathText(fs::path(folder).make_preferred()).starts_with(slow)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(std::atoll(test)));
    }
}

std::string DateOf(const fs::directory_entry& item) {
    std::error_code ec;
    const fs::file_time_type when = item.last_write_time(ec);
    if (ec) return {};
    const auto system = std::chrono::system_clock::now() +
                        std::chrono::duration_cast<std::chrono::system_clock::duration>(when - fs::file_time_type::clock::now());
    const std::time_t t = std::chrono::system_clock::to_time_t(system);
    std::tm tm{};
#if defined(_WIN32)
    if (localtime_s(&tm, &t) != 0) return {};
#else
    if (localtime_r(&t, &tm) == nullptr) return {};
#endif
    return fmt::format("{:04d}-{:02d}-{:02d}", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
}

std::string SizeOf(uint64_t bytes) {
    if (bytes >= 1000000000ull) return fmt::format("{:.1f} GB", double(bytes) / 1e9);
    if (bytes >= 1000000ull) return fmt::format("{} MB", bytes / 1000000);
    return fmt::format("{} KB", (bytes + 999) / 1000);
}

std::string InWords(const std::error_code& ec) {
    if (ec == std::errc::no_such_file_or_directory || ec == std::errc::not_a_directory) return "This folder is not there.";
    if (ec == std::errc::permission_denied) return "This folder may not be read.";
    return "This folder cannot be read.";
}

fs::path HomeFolder() {
#if defined(_WIN32)
    wchar_t* text = nullptr;
    fs::path home;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Profile, KF_FLAG_DONT_VERIFY, nullptr, &text)) && text) home = text;
    CoTaskMemFree(text);
    return home;
#else
    const char* home = std::getenv("HOME");
    return home != nullptr && *home == '/' ? fs::path(home) : fs::path();
#endif
}

fs::path DownloadsFolder() {
#if defined(_WIN32)
    wchar_t* text = nullptr;
    fs::path folder;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Downloads, KF_FLAG_DONT_VERIFY, nullptr, &text)) && text) folder = text;
    CoTaskMemFree(text);
    return folder;
#else
    const fs::path home = HomeFolder();
    return home.empty() ? fs::path() : home / "Downloads";
#endif
}

// `ask`: only the places that are there, which may take its time. Without it no disk is asked.
FolderListing Places(bool ask) {
    FolderListing list;
    list.title = "Places";
    const auto add = [&list, ask](const fs::path& path, const char* name, const char* about = "") {
        std::error_code ec;
        if (path.empty() || (ask && !fs::is_directory(path, ec))) return;
        list.entries.push_back({FolderEntry::Kind::kPlace, path, name, about});
    };
    add(DownloadsFolder(), "Downloads");
    add(HomeFolder(), "Home folder");
#if defined(_WIN32)
    // (The letters alone: asking an empty reader or a sleeping share for more takes its time.)
    const DWORD drives = GetLogicalDrives();
    for (int i = 0; i < 26; ++i) {
        if ((drives & (1u << i)) == 0) continue;
        const wchar_t root[] = {wchar_t(L'A' + i), L':', L'\\', 0};
        const char* kind = "";
        switch (GetDriveTypeW(root)) {
            case DRIVE_NO_ROOT_DIR: continue;
            case DRIVE_REMOVABLE: kind = "removable"; break;
            case DRIVE_REMOTE: kind = "network"; break;
            case DRIVE_CDROM: kind = "disc drive"; break;
            default: break;
        }
        list.entries.push_back({FolderEntry::Kind::kPlace, fs::path(root), std::string(1, char('A' + i)) + ":\\", kind});
    }
#elif defined(__APPLE__)
    add("/Volumes", "Drives", "/Volumes");
    add("/", "Everything", "/");
#else
    add("/run/media", "SD card and other drives", "/run/media");
    add("/", "Everything", "/");
#endif
    return list;
}

// Out of `folder`; empty (the places) from the top of a drive.
fs::path OneUp(const fs::path& folder) {
    fs::path up = folder.parent_path();
    return up == folder || !folder.has_relative_path() ? fs::path() : up;
}

// In place of a folder that has not answered: the ways out of it.
FolderListing WayOut(const fs::path& folder) {
    FolderListing list = Places(false);
    if (folder.empty()) return list;
    list.folder = folder;
    list.title = PathText(fs::path(folder).make_preferred());
    list.problem = "This folder has not answered yet.";
    if (fs::path up = OneUp(folder); !up.empty()) {
        list.entries.insert(list.entries.begin(), {FolderEntry::Kind::kUp, std::move(up), "..", {}});
    }
    return list;
}

FolderListing NoMoreReads(const char* why) {
    FolderListing list = Places(false);
    list.problem = why;
    return list;
}

FolderListing ReadFolder(const fs::path& folder, const std::vector<std::string>& kinds, const std::atomic<uint64_t>& wanted, uint64_t serial) {
    FolderListing list;
    list.folder = folder;
    list.title = PathText(fs::path(folder).make_preferred());
    list.entries.push_back({FolderEntry::Kind::kUp, OneUp(folder), "..", {}});
    TestDelay(folder);

    struct Found {
        FolderEntry entry;
        std::string key;
    };
    std::vector<Found> folders, files;
    std::error_code ec;
    fs::directory_iterator it(folder, ec), end;
    size_t looked = 0;
    for (; !ec && it != end && looked < kMaxLookedAt; it.increment(ec), ++looked) {
        if ((looked & 63) == 0 && wanted.load() != serial) return list;   // nobody waits for it any more
        const fs::path file = it->path().filename();
        std::string name = PathText(file);
        // What a system keeps for itself, by its name.
        if (name.empty() || name[0] == '.' || name[0] == '$' || name == "System Volume Information") continue;
        std::error_code one;
        const bool is_folder = it->is_directory(one);   // a link counts as what it leads to
        if (one) continue;
        if (!is_folder) {
            const std::string ext = LowerAscii(PathText(file.extension()));
            if (std::find(kinds.begin(), kinds.end(), ext) == kinds.end() || !it->is_regular_file(one) || one) continue;
        }
        if (folders.size() + files.size() >= kMaxEntries) {
            ++list.left_out;
            continue;
        }
        Found f;
        f.key = LowerAscii(name);
        f.entry.path = it->path();
        f.entry.about = DateOf(*it);
        if (!is_folder) {
            const uint64_t bytes = it->file_size(one);
            if (!one) f.entry.about = SizeOf(bytes) + (f.entry.about.empty() ? "" : ", ") + f.entry.about;
        }
        f.entry.kind = is_folder ? FolderEntry::Kind::kFolder : FolderEntry::Kind::kFile;
        f.entry.name = std::move(name);
        (is_folder ? folders : files).push_back(std::move(f));
    }
    if (ec) list.problem = InWords(ec);
    for (std::vector<Found>* group : {&folders, &files}) {
        std::sort(group->begin(), group->end(), [](const Found& a, const Found& b) {
            return a.key != b.key ? a.key < b.key : a.entry.path.native() < b.entry.path.native();
        });
        for (Found& f : *group) list.entries.push_back(std::move(f.entry));
    }
    return list;
}

}  // namespace

struct FolderReader::Shared {
    std::atomic<uint64_t> wanted{0};    // the read that is waited for
    std::atomic<uint64_t> done{0};      // ... and the last one that came back
    std::mutex mutex;
    std::shared_ptr<const FolderListing> listing;
    fs::path at;                        // the folder the wanted read is asking for
};

FolderReader::FolderReader(std::vector<std::string> kinds)
    : shared_(std::make_shared<Shared>()), kinds_(std::make_shared<const std::vector<std::string>>(std::move(kinds))) {}
FolderReader::~FolderReader() { shared_->wanted.fetch_add(1); }

bool FolderReader::Reading() const { return shared_->done.load() != shared_->wanted.load(); }

std::shared_ptr<const FolderListing> FolderReader::Listing() const {
    std::lock_guard<std::mutex> lock(shared_->mutex);
    return shared_->listing;
}

void FolderReader::Show(FolderListing list) {
    std::lock_guard<std::mutex> lock(shared_->mutex);
    shared_->listing = std::make_shared<const FolderListing>(std::move(list));
    shared_->done.store(shared_->wanted.fetch_add(1) + 1);
}

void FolderReader::Open(const fs::path& folder, const fs::path& came_from) {
    {
        std::lock_guard<std::mutex> lock(shared_->mutex);
        if (Reading() && shared_->at == folder) return;   // chosen twice: it is on its way
    }
    if (!folder.empty() && Waiting(folder)) {
        Show(WayOut(folder));
        return;
    }
    Run({folder}, came_from, false);
}
void FolderReader::OpenFirst(std::vector<fs::path> folders) { Run(std::move(folders), {}, true); }

void FolderReader::OfferWayOut() {
    if (offered_ || !Reading() || std::chrono::steady_clock::now() - started_ < kPatience) return;
    std::lock_guard<std::mutex> lock(shared_->mutex);
    if (!Reading()) return;   // just now
    shared_->listing = std::make_shared<const FolderListing>(WayOut(shared_->at));
    offered_ = true;
}

void FolderReader::StopWaiting() {
    if (!offered_) return;
    std::lock_guard<std::mutex> lock(shared_->mutex);
    if (Reading()) shared_->done.store(shared_->wanted.fetch_add(1) + 1);
}

void FolderReader::Run(std::vector<fs::path> folders, fs::path came_from, bool first_of_many) {
    const std::shared_ptr<Shared> shared = shared_;
    offered_ = false;
    started_ = std::chrono::steady_clock::now();
    const std::shared_ptr<const ReadEntry> entry = std::make_shared<const ReadEntry>();
    if (entry->id == 0) {
        Show(NoMoreReads("Too many folders have not answered yet. Try again in a while."));
        return;
    }
    uint64_t serial = 0;
    {
        std::lock_guard<std::mutex> lock(shared->mutex);
        serial = shared->wanted.fetch_add(1) + 1;
        shared->at = folders.empty() ? fs::path() : folders.front();
    }
    const auto work = [shared, kinds = kinds_, entry, serial, folders = std::move(folders), came_from = std::move(came_from), first_of_many] {
#if defined(_WIN32)
        // No box about an empty card reader.
        SetThreadErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX, nullptr);
#endif
        FolderListing list;
        try {
            bool have = false;
            std::vector<fs::path> todo = folders;
            if (first_of_many) {
                for (fs::path& p : UsualFolders()) todo.push_back(std::move(p));
            }
            for (const fs::path& f : todo) {
                if (first_of_many && f.empty()) continue;
                if (!entry->Take(f)) {   // another thread waits for it already
                    if (first_of_many) continue;
                    list = WayOut(f);
                    have = true;
                    break;
                }
                {
                    std::lock_guard<std::mutex> lock(shared->mutex);
                    if (shared->wanted.load() != serial) return;
                    shared->at = f;
                }
                list = f.empty() ? Places(true) : ReadFolder(f, *kinds, shared->wanted, serial);
                have = true;
                if (!first_of_many || list.problem.empty()) break;
                have = false;
            }
            if (!have) list = Places(true);
            if (!came_from.empty()) {
                for (size_t i = 0; i < list.entries.size(); ++i) {
                    if (list.entries[i].path == came_from && list.entries[i].kind != FolderEntry::Kind::kUp) {
                        list.selected = i;
                        break;
                    }
                }
            }
        } catch (const std::exception&) {   // out of memory, a name the library cannot take
            list = FolderListing{};
            list.folder = folders.empty() ? fs::path() : folders.front();
            list.problem = "This folder cannot be read.";
            list.entries.push_back({FolderEntry::Kind::kUp, {}, "..", {}});
        }
        std::lock_guard<std::mutex> lock(shared->mutex);
        if (shared->wanted.load() == serial) {
            shared->listing = std::make_shared<const FolderListing>(std::move(list));
            shared->done.store(serial);
        }
    };
    try {
        std::thread(work).detach();
    } catch (const std::system_error&) {
        Show(NoMoreReads("The system has no thread free to read a folder. Try again in a while."));
    }
}

std::vector<fs::path> UsualFolders() { return {DownloadsFolder(), HomeFolder()}; }

}  // namespace dt_music
