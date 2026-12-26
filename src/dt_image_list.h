// Daytona USA -- the folders and files (disc images, songs) the settings menu's file list shows (dt_menu_music.cpp).
//
// The menu cannot use the system's own file window: it does not show in a Steam Deck's Gaming Mode,
// and a pad cannot work it. So the menu has a list of its own, and this is what fills it. It only
// ever looks: nothing here writes, renames or deletes.
//
// Every folder is read on a thread of its own, since a slow or sleeping drive or a network share can
// take seconds to answer (or never does), and the caller draws the game's pictures.
#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace dt_music {

struct FolderEntry {
    enum class Kind { kUp, kPlace, kFolder, kFile } kind = Kind::kFolder;
    std::filesystem::path path;   // to open; for kUp from the top of a drive empty: the places
    std::string name;             // to show (may hold '?' where the name is not valid text)
    std::string about;            // "438 MB, 2025-11-02", a drive's kind; may be empty
};

struct FolderListing {
    std::filesystem::path folder;   // empty: the places (Downloads, home, the drives)
    std::string title;              // the folder as text
    std::string problem;            // not empty: it could not be read, in plain words
    std::vector<FolderEntry> entries;
    size_t left_out = 0;            // more than the list takes
    size_t selected = 0;            // where the cursor starts: the folder the player came from
};

class FolderReader {
public:
    // `kinds`: the files it lists, by their endings (".chd"), in small letters.
    explicit FolderReader(std::vector<std::string> kinds);
    ~FolderReader();   // leaves a read that does not come back to itself

    // Reads `folder` (empty = the places); the entry `came_from` gets the cursor. At any time: a read
    // that still runs is given up, and what it brings is thrown away. Where the folder has a read
    // of before still waiting for it, or too many wait in the whole program, no other is started:
    // the list says so and has the places.
    void Open(const std::filesystem::path& folder, const std::filesystem::path& came_from = {});
    // The first of these that is there and can be read, else the usual folders, else the places. One
    // that an earlier read still waits for is passed over. The list starts so.
    void OpenFirst(std::vector<std::filesystem::path> folders);
    bool Reading() const;
    // While a read runs, now and then: has it taken a second, the list becomes a way out (one up,
    // and the places). The folder still comes when it answers, unless StopWaiting.
    void OfferWayOut();
    // The player has begun to use that way out: the list stays. Nothing if none was offered.
    void StopWaiting();
    bool Offered() const { return offered_; }
    // The list to show; null before the first.
    std::shared_ptr<const FolderListing> Listing() const;

private:
    struct Shared;
    void Run(std::vector<std::filesystem::path> folders, std::filesystem::path came_from, bool first_of_many);
    void Show(FolderListing list);   // at once, in place of a read
    std::shared_ptr<Shared> shared_;
    std::shared_ptr<const std::vector<std::string>> kinds_;
    std::chrono::steady_clock::time_point started_{};
    bool offered_ = false;
};

// Where the list starts without a remembered folder: the player's Downloads folder, then home. May
// ask the system: for the reader's thread, or a start.
std::vector<std::filesystem::path> UsualFolders();

}  // namespace dt_music
