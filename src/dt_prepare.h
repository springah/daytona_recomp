// dt_prepare -- the player's Daytona USA XBLA package (the LIVE/STFS file
// copied off their console), unpacked.
//
// Two callers:
//   - `daytona --prepare` (Run): the windowless setup step a launcher runs.
//     Unpacks into <data_root>/game, the folder `--data_root` plays from, so a
//     launcher needs no Python and no extract_game.py.
//   - the set-up window (src/launcher): Inspect + UnpackPackage, with the
//     progress going to its screen instead of stdout.
// The package is read exactly as scripts/extract_game.py reads it, and the
// folder ends up with the same files the script puts in assets/.
#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <stdexcept>
#include <string>

namespace dt_prepare {

// Why a step stopped, in words for the player.
struct Failure : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// Thrown by UnpackPackage when `cancel` went true.
struct Cancelled {};

// Which copy a folder was unpacked from: the package's size and the id in its
// header.
struct Identity {
    uint64_t size = 0;
    std::string content_id;   // hex

    bool operator==(const Identity&) const = default;
};

// Does the file start like an Xbox 360 content package (LIVE / PIRS / CON)?
// Read errors answer false.
bool LooksLikePackage(const std::filesystem::path& file);

// The identity of `package` when it is the Daytona USA Arcade title package.
// Throws Failure, with the reason, for anything else: a folder, a missing
// file, not a LIVE/STFS package, another game's, an update or add-on.
Identity ReadIdentity(const std::filesystem::path& package);

// Told as the unpack goes: 0..1 and what is being written.
using ProgressFn = std::function<void(double fraction, const std::string& text)>;

// Every file and folder of the package into `out`, in file table order, as
// extract_game.py writes them. Returns how many files it wrote. Throws Failure
// (or a filesystem error) when it cannot, Cancelled when `cancel` (may be
// null) went true; what was written so far is left for the caller to remove.
size_t UnpackPackage(const std::filesystem::path& package, const std::filesystem::path& out,
                     const ProgressFn& progress, const std::atomic<bool>* cancel = nullptr);

// Asked before anything is unpacked or copied. Free bytes on the volume that holds `path` (or the nearest
// folder above it that exists); 0 when that cannot be told. kSpareBytes: kept free beyond what is written.
uint64_t FreeBytes(std::filesystem::path path);
inline constexpr uint64_t kSpareBytes = 64u << 20;

// Can files be made in `partial`, the folder the game is put together in? Makes the folder and tries it with
// one small file. The folder is left for the caller to remove, as with UnpackPackage.
bool CanWriteIn(const std::filesystem::path& partial);

// Records in `game` which package it was unpacked from, so a later
// `--prepare` with the same package finds it done.
void WriteMarker(const std::filesystem::path& game, const Identity& identity);

// Where game files that are replaced are kept, by --prepare and the set-up window: a name in `folder` that
// nothing has yet (game.before, game.before.2, ...), and the words that tell the player.
std::filesystem::path FreeName(const std::filesystem::path& folder);
std::string KeptText(const std::filesystem::path& before);

// Moves a file or folder on its own drive. Throws Failure when it cannot: the system's reason,
// and what to do when an open file can be the cause.
void Rename(const std::filesystem::path& from, const std::filesystem::path& to);

// daytona --prepare. Prints `progress <0-1> <text>` lines on stdout as it goes
// and the reason on stderr when it fails. `package` may be empty when the game
// is already unpacked: a rerun after an update finds it and exits at once,
// unless one of its data files is damaged (dt_game_files.h) or its default.xex is
// not the game's. Then it is unpacked again. A folder that is replaced is always kept, as <data_root>/game.before.
// Returns the process exit code (0 when game/ is ready to play).
int Run(const std::filesystem::path& package, const std::filesystem::path& data_root);

}  // namespace dt_prepare
