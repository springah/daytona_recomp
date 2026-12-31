/**
 * @file        game_source.cpp
 * @brief       What the set-up window does behind its screens (see the header). Progress, the gamedata stamp and the
 *              archive step follow the sibling ports' game_source (BSD 3-Clause); the package reader is dt_prepare's.
 */
#include "launcher/game_source.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <exception>
#include <fstream>
#include <map>
#include <set>
#include <system_error>

#include <rex/filesystem.h>
#include <rex/logging.h>

#include "dt_game_files.h"
#include "dt_prepare.h"
#include "launcher/sha1.h"
#include "launcher/tar_extract.h"

namespace fs = std::filesystem;

namespace daytona::launcher {

namespace {

constexpr int kMaxArchiveDepth = 2;
constexpr int kMaxFolderDepth = 6;
constexpr size_t kMaxFolderEntries = 20000;  // a folder scan stops looking past this many entries
constexpr size_t kChunk = 1u << 20;
constexpr size_t kMaxIgnoredShown = 6;

std::string Utf8(const fs::path& p) { return rex::path_to_utf8(p); }

std::string Lower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
  return s;
}

bool IEquals(const std::string& a, const std::string& b) { return Lower(a) == Lower(b); }

std::string Hex(const uint8_t* data, size_t n) {
  static const char kDigits[] = "0123456789abcdef";
  std::string out;
  out.reserve(n * 2);
  for (size_t i = 0; i < n; ++i) {
    out += kDigits[data[i] >> 4];
    out += kDigits[data[i] & 15];
  }
  return out;
}

std::string OneLine(std::string s) {
  for (char& c : s) {
    if (c == '\r' || c == '\n') {
      c = ' ';
    }
  }
  return s;
}

using dt_prepare::FreeBytes;
using dt_prepare::kSpareBytes;

bool SamePlace(const fs::path& a, const fs::path& b) {
  std::error_code ec;
  if (fs::equivalent(a, b, ec) && !ec) {
    return true;
  }
  return fs::absolute(a, ec).lexically_normal() == fs::absolute(b, ec).lexically_normal();
}

struct CancelledError {};

std::string HashFile(const fs::path& path, const std::atomic<bool>* cancel) {
  std::ifstream in(path, std::ios::binary | std::ios::ate);
  const std::streamoff size = in ? std::streamoff(in.tellg()) : -1;
  if (size < 0 || !in.seekg(0)) {
    return {};
  }
  std::streamoff hashed = 0;
  Sha1 sha;
  std::vector<char> buf(kChunk);
  for (;;) {
    if (cancel && cancel->load()) {
      throw CancelledError();
    }
    in.read(buf.data(), std::streamsize(buf.size()));
    const std::streamsize got = in.gcount();
    if (got <= 0) {
      break;
    }
    sha.Update(reinterpret_cast<const uint8_t*>(buf.data()), size_t(got));
    hashed += got;
  }
  // A read that fails looks like the end of the file to the stream; the size tells.
  if (in.bad() || hashed != size) {
    return {};
  }
  const auto digest = sha.Finish();
  return Hex(digest.data(), digest.size());
}

// What the first bytes of a file say it is.
enum class FileKind { kOther, kLivePackage, kOtherPackage, kArchive, kXex };

FileKind Sniff(const fs::path& path) {
  std::array<uint8_t, 8> head{};
  std::ifstream in(path, std::ios::binary);
  in.read(reinterpret_cast<char*>(head.data()), std::streamsize(head.size()));
  const size_t got = size_t(in.gcount());
  const auto starts = [&head, got](std::initializer_list<uint8_t> magic) {
    return got >= magic.size() && std::equal(magic.begin(), magic.end(), head.begin());
  };
  if (starts({'L', 'I', 'V', 'E'})) {
    return FileKind::kLivePackage;
  }
  if (starts({'P', 'I', 'R', 'S'}) || starts({'C', 'O', 'N', ' '})) {
    return FileKind::kOtherPackage;
  }
  if (starts({'P', 'K', 3, 4}) || starts({'7', 'z', 0xBC, 0xAF, 0x27, 0x1C}) ||
      starts({'R', 'a', 'r', '!', 0x1A, 0x07})) {
    return FileKind::kArchive;
  }
  if (starts({'X', 'E', 'X', '2'})) {
    return FileKind::kXex;
  }
  return FileKind::kOther;
}

// A game a scan found.
struct Item {
  bool is_package = false;
  fs::path path;  // the package file, or the folder holding default.xex
  std::string label;
  std::string xex_sha1;           // folders: hashed in the scan
  dt_prepare::Identity identity;  // packages
  bool temporary = false;         // inside a folder an archive was opened into: cannot be played where it is
};

class Runner {
 public:
  Runner(const InstallOptions& options, Progress& progress, bool preview = false)
      : opt_(options), progress_(progress), preview_(preview) {}

  InstallResult Run() {
    result_.play_root = !opt_.current_root.empty() ? opt_.current_root : opt_.assets_dir;
    partial_ = opt_.assets_dir.parent_path() / (Utf8(opt_.assets_dir.filename()) + ".partial");
    try {
      // What a run that was cut short left behind.
      RemoveInstallLeftovers(opt_.assets_dir);
      Scan();
      Decide();
    } catch (const CancelledError&) {
      Cancelled();
    } catch (const dt_prepare::Cancelled&) {
      Cancelled();
    } catch (const std::exception& e) {
      // dt_prepare::Failure (words for the player) and filesystem errors (a full disk, a folder that cannot be
      // written).
      result_.status = InstallResult::Status::kFailed;
      result_.headline = std::string("The install stopped: ") + OneLine(e.what());
      progress_.Say(result_.headline);
    }
    CleanUp();
    for (auto& note : notes_) {
      result_.lines.push_back(std::move(note));
    }
    if (!ignored_.empty()) {
      std::string text = std::to_string(ignored_.size()) + " other file(s) are not game files and were left alone: ";
      for (size_t i = 0; i < ignored_.size() && i < kMaxIgnoredShown; ++i) {
        text += (i ? ", " : "") + ignored_[i];
      }
      if (ignored_.size() > kMaxIgnoredShown) {
        text += ", ...";
      }
      result_.lines.emplace_back(Level::kInfo, std::move(text));
    }
    return result_;
  }

  InPlaceGame Preview() {
    InPlaceGame found;
    try {
      Scan();
    } catch (...) {
      return found;
    }
    for (const Item& item : items_) {
      if (!item.is_package && !item.temporary && Known(item.xex_sha1)) {
        found.available = true;
        found.path = item.path;
        found.label = item.label;
        break;
      }
    }
    return found;
  }

 private:
  void CheckCancel() const {
    if (progress_.cancel.load()) {
      throw CancelledError();
    }
  }

  void Note(Level level, std::string text) {
    progress_.Say(text);
    notes_.emplace_back(level, std::move(text));
  }

  bool Known(const std::string& sha) const {
    if (opt_.images.empty()) {
      return !sha.empty();
    }
    return std::any_of(opt_.images.begin(), opt_.images.end(),
                       [&sha](const KnownImage& image) { return image.xex_sha1 == sha; });
  }

  // --- the scan -------------------------------------------------------------------------------------------------------

  void Scan() {
    for (const fs::path& source : opt_.sources) {
      CheckCancel();
      std::error_code ec;
      const std::string label = Utf8(source.filename().empty() ? source : source.filename());
      if (fs::is_directory(source, ec)) {
        ScanDir(source, label, 0, 0, false);
      } else if (fs::is_regular_file(source, ec)) {
        ScanFile(source, label, 0, false);
      } else {
        Note(Level::kWarn, Utf8(source) + " was not found.");
      }
    }
  }

  void ScanDir(const fs::path& dir, const std::string& label, int archive_depth, int depth, bool temporary) {
    CheckCancel();
    std::error_code ec;
    if (fs::is_regular_file(dir / "default.xex", ec)) {
      AddFolder(dir, label, temporary);
      return;  // a game folder is one item, whatever else it holds
    }
    if (depth >= kMaxFolderDepth) {
      return;
    }
    std::vector<fs::path> entries;
    for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end;
         it.increment(ec)) {
      entries.push_back(it->path());
      if (++entries_seen_ > kMaxFolderEntries) {
        if (!entries_warned_) {
          entries_warned_ = true;
          Note(Level::kWarn, label + " holds a great many files; not all of them were looked at. Add the game "
                                     "package or the game folder itself.");
        }
        break;
      }
    }
    std::sort(entries.begin(), entries.end());
    for (const fs::path& entry : entries) {
      const std::string name = Utf8(entry.filename());
      const std::string entry_label = label + "/" + name;
      if (fs::is_directory(entry, ec)) {
        ScanDir(entry, entry_label, archive_depth, depth + 1, temporary);
      } else if (fs::is_regular_file(entry, ec)) {
        if (depth == 0 && IEquals(name, "README.txt")) {
          continue;
        }
        ScanFile(entry, entry_label, archive_depth, temporary);
      }
    }
  }

  void ScanFile(const fs::path& path, const std::string& label, int archive_depth, bool temporary) {
    CheckCancel();
    switch (Sniff(path)) {
      case FileKind::kLivePackage: {
        try {
          Item item;
          item.is_package = true;
          item.path = path;
          item.label = label;
          item.identity = dt_prepare::ReadIdentity(path);
          item.temporary = temporary;
          progress_.Say("found the Daytona USA package: " + label + " (" + FormatBytes(item.identity.size) + ")");
          items_.push_back(std::move(item));
        } catch (const dt_prepare::Failure& why) {
          Note(Level::kWarn, label + ": " + why.what());
        }
        break;
      }
      case FileKind::kOtherPackage:
        Note(Level::kWarn, label + " is a console package, but not an Arcade game (a saved game, an add-on or a "
                                   "disc install).");
        break;
      case FileKind::kArchive:
        HandleArchive(path, label, archive_depth);
        break;
      case FileKind::kXex:
        // The game's executable itself was added: the game is the folder it is in.
        if (IEquals(Utf8(path.filename()), "default.xex")) {
          AddFolder(path.parent_path(), label, temporary);
          break;
        }
        [[fallthrough]];
      case FileKind::kOther:
        ignored_.push_back(label);
        break;
    }
  }

  void AddFolder(const fs::path& dir, const std::string& label, bool temporary) {
    for (const Item& item : items_) {
      if (!item.is_package && SamePlace(item.path, dir)) {
        return;
      }
    }
    Item item;
    item.path = dir;
    item.label = label;
    item.xex_sha1 = HashFile(dir / "default.xex", &progress_.cancel);
    item.temporary = temporary;
    progress_.Say("found a game folder: " + label + (Known(item.xex_sha1)     ? ""
                                                     : item.xex_sha1.empty() ? " (its default.xex cannot be read)"
                                                                             : " (another version)"));
    items_.push_back(std::move(item));
  }

  void HandleArchive(const fs::path& path, const std::string& label, int archive_depth) {
    if (preview_) {
      return;  // the quick look does not open archives
    }
    if (archive_depth >= kMaxArchiveDepth) {
      ignored_.push_back(label);
      return;
    }
    const std::string by_hand = ": unzip it by hand and add what is inside";
    if (!TarAvailable()) {
      Note(Level::kWarn, label + " could not be opened (Windows' tar.exe was not found)" + by_hand + ".");
      return;
    }
    progress_.SetCurrent("Opening " + label);
    progress_.SetFraction(-1.0f);
    uint64_t unpacked = 0;
    std::string error;
    if (!TarListBytes(path, unpacked, error, progress_.cancel)) {
      CheckCancel();
      Note(Level::kWarn, label + " could not be opened (" + OneLine(error) + ")" + by_hand + ".");
      return;
    }
    std::error_code ec;
    unpacked = std::max<uint64_t>(unpacked, uint64_t(fs::file_size(path, ec)));
    const fs::path work = opt_.assets_dir.parent_path();
    const uint64_t free_bytes = FreeBytes(work);
    if (free_bytes < unpacked + kSpareBytes) {
      Note(Level::kWarn, label + " could not be opened: not enough free disk space (" + FormatBytes(unpacked) +
                             " needed in " + Utf8(work) + ", " + FormatBytes(free_bytes) + " free)" + by_hand + ".");
      return;
    }
    if (!dt_prepare::CanWriteIn(partial_)) {  // (a game folder on the list can still be played where it is)
      Note(Level::kWarn, label + " could not be opened: could not write to " + Utf8(work) +
                             ". Put this program in a folder you can write to, or unzip the file by hand somewhere else, add "
                             "that folder and play from where it is.");
      return;
    }
    const fs::path dest = work / ("daytona_unpack_" + std::to_string(++unpack_counter_));
    fs::remove_all(dest, ec);
    fs::create_directories(dest, ec);
    temp_dirs_.push_back(dest);
    progress_.Say("opening archive " + label + " (" + FormatBytes(unpacked) + " unpacked) with tar.exe");
    if (!TarExtract(path, dest, error, progress_.cancel)) {
      CheckCancel();
      Note(Level::kWarn, label + " could not be opened (" + OneLine(error) + ")" + by_hand + ".");
      return;
    }
    ScanDir(dest, label + " >", archive_depth + 1, 0, true);
  }

  // --- decisions ------------------------------------------------------------------------------------------------------

  void Decide() {
    CheckCancel();
    using Status = InstallResult::Status;
    if (items_.empty()) {
      const bool recognised = !notes_.empty();
      result_.status = recognised ? Status::kNoGame : Status::kNothing;
      result_.headline = GameInPlace(result_.play_root)
                             ? "No game files were found in what you added. The game that is already set up is "
                               "unchanged."
                             : "No Daytona USA game files were found in what you added. Add the game package (the "
                               "file with a long hexadecimal name, copied off your console) or a folder that holds "
                               "default.xex.";
      progress_.Say(result_.headline);
      return;
    }

    // "Play from where it is" needs a folder of the player's with the right executable.
    if (opt_.no_copy) {
      for (const Item& item : items_) {
        if (!item.is_package && !item.temporary && Known(item.xex_sha1)) {
          PlayInPlace(item);
          return;
        }
      }
      progress_.Say("nothing here can be played from where it is; installing instead");
    }

    // Install: the first thing found that this build has code for. A package is only known once it is unpacked.
    const Item* chosen = nullptr;
    for (const Item& item : items_) {
      if (item.is_package || Known(item.xex_sha1)) {
        chosen = &item;
        break;
      }
    }
    if (chosen == nullptr) {
      if (items_.front().xex_sha1.empty()) {
        throw Unreadable("default.xex");  // which version it is cannot be told
      }
      Refuse(items_.front().xex_sha1, items_.front().label);
      return;
    }
    if (items_.size() > 1) {
      Note(Level::kInfo, "More than one copy of the game was found; " + chosen->label + " is the one used.");
    }
    if (chosen->is_package) {
      InstallPackage(*chosen);
    } else {
      InstallFolder(*chosen);
    }
  }

  void Refuse(const std::string& sha, const std::string& label) {
    result_.status = InstallResult::Status::kRefused;
    result_.headline = "These game files are another version than the one this program was made for. Nothing was "
                       "installed.";
    progress_.Say(result_.headline);
    Note(Level::kError, label + ": default.xex has SHA-1 " + (sha.empty() ? std::string("(unreadable)") : sha) + ".");
    for (const KnownImage& image : opt_.images) {
      Note(Level::kInfo, "This program runs: " + image.label + " (default.xex SHA-1 " + image.xex_sha1 + ").");
    }
  }

  // The same look the game takes at every start, so that no folder is taken here that it will not start from. In a
  // folder the player may have changed a file himself, so he is told the way through too. A start goes on when it cannot
  // look; here such a folder is refused, as it is when it is copied. (Not our own copy in `partial_`: the player's folder
  // was read whole for it, and a new file may be held for a moment by a program that looks at every one.)
  void RefuseIfDamaged(const fs::path& folder) {
    progress_.SetCurrent("Checking the game's files");
    fs::path unread;
    const auto broken = dt_game_files::Look(folder, &unread);
    if (!unread.empty() && folder != partial_) {
      throw Unreadable(unread);
    }
    if (broken) {
      Note(Level::kInfo, "If you changed this file yourself: the program takes it only when it is started with "
                         "DT_ANY_GAME_FILES=1 in the environment. That goes for every start of the game, not only for "
                         "adding the folder.");
      throw dt_prepare::Failure("This game folder is damaged: " + broken->file + " in it " + broken->wrong +
                                ". Unpack your game package again, or add the package itself. Nothing was changed.");
    }
    if (folder == partial_) {
      return;
    }
    // The look goes to the data files only. A closed folder elsewhere in the game (the songs) is found here.
    std::error_code ec;
    fs::path at = folder / "media";  // the entry looked at last, as in InstallFolder
    for (fs::recursive_directory_iterator it(at, fs::directory_options::follow_directory_symlink, ec), end;
         !ec && it != end; it.increment(ec)) {
      CheckCancel();
      at = it->path();
    }
    if (ec && ec != std::errc::no_such_file_or_directory) {
      std::error_code e2;
      throw Unreadable((fs::is_directory(at, e2) ? at : at.parent_path()).lexically_relative(folder));
    }
  }

  void PlayInPlace(const Item& item) {
    RefuseIfDamaged(item.path);
    result_.status = InstallResult::Status::kOk;
    result_.play_root = item.path;
    result_.remember = SamePlace(item.path, opt_.assets_dir) ? InstallResult::Remember::kClear
                                                             : InstallResult::Remember::kSet;
    result_.headline = "Ready to play from " + Utf8(item.path) + ". Nothing was copied; that folder must stay where "
                       "it is.";
    progress_.Say(result_.headline);
  }

  void NeedSpace(uint64_t bytes) {
    const uint64_t free_bytes = FreeBytes(opt_.assets_dir.parent_path());
    if (free_bytes < bytes + kSpareBytes) {
      throw dt_prepare::Failure("not enough free disk space in " + Utf8(opt_.assets_dir.parent_path()) + " (" +
                                FormatBytes(bytes + kSpareBytes) + " needed, " + FormatBytes(free_bytes) + " free)");
    }
  }

  // Said before anything is unpacked or copied, in plain words: a program kept in a folder it may not write to (Program
  // Files, a read-only drive) would otherwise stop at its first file with the system's own error text.
  void NeedWritable() {
    if (!dt_prepare::CanWriteIn(partial_)) {
      throw dt_prepare::Failure("could not write to " + Utf8(opt_.assets_dir.parent_path()) +
                                ". Put this program in a folder you can write to (one in your Documents, for "
                                "example), not in Program Files or on a read-only drive, and start it again. Nothing "
                                "was changed.");
    }
  }

  void InstallPackage(const Item& item) {
    NeedSpace(item.identity.size);
    NeedWritable();
    progress_.Say("unpacking " + item.label + " into " + Utf8(opt_.assets_dir));
    const size_t files = dt_prepare::UnpackPackage(
        item.path, partial_,
        [this](double fraction, const std::string& text) {
          progress_.SetFraction(float(fraction));
          progress_.SetCurrent(text);
        },
        &progress_.cancel);
    progress_.SetCurrent("Checking the game's executable");
    const std::string sha = HashFile(partial_ / "default.xex", &progress_.cancel);
    if (!Known(sha)) {
      Refuse(sha, item.label);
      return;
    }
    // The unpacking does not notice a package that is damaged inside. (--prepare has the same check and words.)
    progress_.SetCurrent("Checking the game's files");
    if (const auto broken = dt_game_files::Look(partial_)) {
      throw dt_prepare::Failure("Your package is damaged: " + broken->file + " in it " + broken->wrong +
                                ". Copy it off your console again. Nothing was changed.");
    }
    dt_prepare::WriteMarker(partial_, item.identity);
    Finish(files, item.identity.size);
  }

  // The copy or the look came to a file or a subfolder of the player's folder that the system does not give out whole.
  // That says nothing about the game in it. `what` is empty for the folder itself.
  static dt_prepare::Failure Unreadable(const fs::path& what) {
    return dt_prepare::Failure((what.empty() ? std::string("The folder you added")
                                             : what.generic_string() + " in the folder you added") +
                               " could not be read. You may not have permission to read it, another program may have it "
                               "open, or the drive may be failing. Nothing was changed.");
  }

  // Folders the system itself keeps, closed, at the top of a drive: no part of a game that was unpacked there. In any
  // case of letters: Windows itself writes one of them "$RECYCLE.BIN" on one drive and "$Recycle.Bin" on another.
  static bool IsSystemFolder(const fs::path& name) {
    const std::string text = Utf8(name);
    return IEquals(text, "System Volume Information") || IEquals(text, "$RECYCLE.BIN") || IEquals(text, "lost+found");
  }

  void InstallFolder(const Item& item) {
    if (SamePlace(item.path, opt_.assets_dir)) {
      RefuseIfDamaged(item.path);
      result_.status = InstallResult::Status::kOk;
      result_.play_root = opt_.assets_dir;
      result_.remember = InstallResult::Remember::kClear;
      result_.headline = "The game is already in " + Utf8(opt_.assets_dir) + ".";
      progress_.Say(result_.headline);
      return;
    }
    // What there is to copy.
    struct Entry {
      fs::path rel;
      uint64_t size = 0;
    };
    std::vector<Entry> files;
    uint64_t total = 0;
    std::error_code ec;
    fs::path at = item.path;  // the entry looked at last: a folder that cannot be opened is found out behind it
    for (fs::recursive_directory_iterator it(item.path, ec), end; !ec && it != end; it.increment(ec)) {
      CheckCancel();
      at = it->path();
      if (it.depth() == 0 && IsSystemFolder(at.filename())) {
        it.disable_recursion_pending();
        continue;
      }
      std::error_code e2;
      if (!it->is_regular_file(e2)) {
        if (e2 == std::errc::permission_denied) {
          throw Unreadable(at.lexically_relative(item.path));
        }
        continue;
      }
      Entry entry;
      entry.rel = it->path().lexically_relative(item.path);
      entry.size = uint64_t(it->file_size(e2));
      if (e2) {
        throw Unreadable(entry.rel);
      }
      total += entry.size;
      files.push_back(std::move(entry));
    }
    if (ec) {
      std::error_code e2;
      if (at != item.path && !fs::is_directory(at, e2)) {
        at = at.parent_path();
      }
      throw Unreadable(at == item.path ? fs::path() : at.lexically_relative(item.path));
    }
    NeedSpace(total);
    NeedWritable();
    progress_.Say("copying " + item.label + " (" + std::to_string(files.size()) + " files, " + FormatBytes(total) +
                  ") into " + Utf8(opt_.assets_dir));
    uint64_t done = 0;
    std::vector<char> buf(kChunk);
    for (const Entry& entry : files) {
      CheckCancel();
      progress_.SetCurrent("Copying " + entry.rel.generic_string());
      progress_.SetFraction(total ? float(0.97 * double(done) / double(total)) : -1.0f);
      const fs::path to = partial_ / entry.rel;
      fs::create_directories(to.parent_path());
      std::ifstream in(item.path / entry.rel, std::ios::binary);
      std::ofstream out(to, std::ios::binary | std::ios::trunc);
      if (!in) {
        throw Unreadable(entry.rel);
      }
      if (!out) {
        throw dt_prepare::Failure("could not copy " + entry.rel.generic_string());
      }
      uint64_t copied = 0;
      for (;;) {
        CheckCancel();
        in.read(buf.data(), std::streamsize(buf.size()));
        const std::streamsize got = in.gcount();
        if (got <= 0) {
          break;
        }
        out.write(buf.data(), got);
        copied += uint64_t(got);
        done += uint64_t(got);
        progress_.SetFraction(total ? float(0.97 * double(done) / double(total)) : -1.0f);
      }
      // A read that fails looks like the end of the file to the stream; the size tells.
      if (out && (in.bad() || copied < entry.size)) {
        throw Unreadable(entry.rel);
      }
      if (!out.flush()) {
        throw dt_prepare::Failure("could not write " + Utf8(to) + " (is the disk full?)");
      }
    }
    RefuseIfDamaged(partial_);
    Finish(files.size(), total);
  }

  // The finished .partial folder becomes the game folder. One that is already there keeps what is not ours. What is
  // replaced may hold files the player changed: it goes into a folder game.before beside it, never deleted.
  void Finish(size_t files, uint64_t bytes) {
    CheckCancel();
    progress_.SetCurrent("Finishing");
    progress_.SetFraction(0.98f);
    std::error_code ec;
    if (!fs::exists(opt_.assets_dir, ec)) {
      dt_prepare::Rename(partial_, opt_.assets_dir);
    } else {
      Exchange();
    }
    progress_.SetFraction(1.0f);
    result_.status = InstallResult::Status::kOk;
    result_.game_files = files;
    result_.play_root = opt_.assets_dir;
    result_.remember = InstallResult::Remember::kClear;
    result_.headline = "Daytona USA is installed in " + Utf8(opt_.assets_dir) + " (" + std::to_string(files) +
                       " files, " + FormatBytes(bytes) + ").";
    progress_.Say(result_.headline);
  }

  void Exchange() {
    // default.xex is the first to go and the last to come: cut off in between, the next start finds no game and opens
    // the set-up window again.
    std::vector<fs::path> names;
    for (const auto& entry : fs::directory_iterator(partial_)) {
      names.push_back(entry.path().filename());
    }
    std::stable_partition(names.begin(), names.end(), [](const fs::path& name) { return name == "default.xex"; });
    const fs::path before = dt_prepare::FreeName(opt_.assets_dir.parent_path());
    std::vector<std::pair<fs::path, fs::path>> moved;  // from, to
    const auto move = [&moved](const fs::path& from, const fs::path& to) {
      dt_prepare::Rename(from, to);
      moved.emplace_back(from, to);
    };
    try {
      for (const fs::path& name : names) {
        if (fs::exists(fs::symlink_status(opt_.assets_dir / name))) {
          fs::create_directory(before);
          move(opt_.assets_dir / name, before / name);
        }
      }
      const bool kept = !moved.empty();
      for (auto name = names.rbegin(); name != names.rend(); ++name) {
        move(partial_ / *name, opt_.assets_dir / *name);
      }
      if (kept) {
        Note(Level::kInfo, dt_prepare::KeptText(before));
      }
    } catch (const std::exception& why) {
      // All back as it was.
      std::error_code ec;
      for (auto it = moved.rbegin(); it != moved.rend(); ++it) {
        fs::rename(it->second, it->first, ec);
      }
      fs::remove(before, ec);  // (only when it is empty)
      if (fs::exists(before, ec)) {
        throw dt_prepare::Failure(std::string(why.what()) + " Part of the old game could not be moved back either: it "
                                  "is in " + Utf8(before) + ". Nothing of it was deleted.");
      }
      throw;
    }
  }

  void Cancelled() {
    result_.status = InstallResult::Status::kCancelled;
    result_.headline = "Cancelled. Nothing was changed.";
    progress_.Say(result_.headline);
  }

  void CleanUp() {
    std::error_code ec;
    for (const fs::path& dir : temp_dirs_) {
      fs::remove_all(dir, ec);
    }
    fs::remove_all(partial_, ec);
  }

  const InstallOptions& opt_;
  Progress& progress_;
  const bool preview_;
  InstallResult result_;
  fs::path partial_;
  std::vector<Item> items_;
  std::vector<std::pair<Level, std::string>> notes_;
  std::vector<std::string> ignored_;
  std::vector<fs::path> temp_dirs_;
  int unpack_counter_ = 0;
  size_t entries_seen_ = 0;
  bool entries_warned_ = false;
};

}  // namespace

// --- public ---------------------------------------------------------------------------------------------------------

void Progress::Log(std::string line) {
  std::lock_guard<std::mutex> lock(mutex);
  lines.push_back(std::move(line));
}

void Progress::Say(std::string line) {
  if (!quiet) {
    // At warn, the level a shipped daytona.ini logs at: a set-up that went wrong is read from the log.
    REXLOG_WARN("Launcher: {}", line);
  }
  Log(std::move(line));
}

void Progress::SetFraction(float f) {
  std::lock_guard<std::mutex> lock(mutex);
  fraction = f;
}

void Progress::SetCurrent(std::string text) {
  std::lock_guard<std::mutex> lock(mutex);
  current = std::move(text);
}

std::vector<std::string> Progress::Snapshot(float& fraction_out, std::string& current_out) {
  std::lock_guard<std::mutex> lock(mutex);
  fraction_out = fraction;
  current_out = current;
  return lines;
}

int RemoveInstallLeftovers(const fs::path& given) {
  int removed = 0;
  // Nothing here may end the program: it runs at every start. (A name that is not valid UTF-16, which
  // Windows allows, makes Utf8 throw.)
  try {
  std::error_code ec;
  // "D:/g/" names the same folder as "D:/g": without this its file name is empty and the folder
  // looked through would be the game's own.
  fs::path assets_dir = given.lexically_normal();
  if (!assets_dir.has_filename() && assets_dir.has_parent_path()) {
    assets_dir = assets_dir.parent_path();
  }
  const fs::path work = assets_dir.parent_path();
  if (assets_dir.empty() || !assets_dir.has_filename() || work.empty()) {
    return 0;
  }
  const fs::path partial = work / (Utf8(assets_dir.filename()) + ".partial");
  if (fs::is_directory(partial, ec) && fs::remove_all(partial, ec) > 0 && !ec) {
    ++removed;
  }
  std::vector<fs::path> stale;
  for (fs::directory_iterator it(work, ec), end; !ec && it != end; it.increment(ec)) {
    // Exactly the name OpenArchive gives its folders, and a folder: nothing else of the player's is touched.
    const std::string name = Utf8(it->path().filename());
    const std::string prefix = "daytona_unpack_";
    if (name.size() > prefix.size() && name.compare(0, prefix.size(), prefix) == 0 &&
        name.find_first_not_of("0123456789", prefix.size()) == std::string::npos && it->is_directory(ec)) {
      stale.push_back(it->path());
    }
  }
  for (const fs::path& dir : stale) {
    if (fs::remove_all(dir, ec) > 0 && !ec) {
      ++removed;
    }
  }
  } catch (...) {
  }
  return removed;
}

InstallResult RunInstall(const InstallOptions& options, Progress& progress) {
  Runner runner(options, progress);
  return runner.Run();
}

bool GameInPlace(const fs::path& root) {
  std::error_code ec;
  return !root.empty() && fs::is_regular_file(root / "default.xex", ec);
}

InPlaceGame FindInPlaceGame(const std::vector<fs::path>& sources, const std::vector<KnownImage>& images) {
  InstallOptions options;
  options.sources = sources;
  options.images = images;
  Progress progress;
  progress.quiet = true;
  Runner runner(options, progress, true);
  return runner.Preview();
}

std::string Sha1OfFile(const fs::path& path, const std::atomic<bool>* cancel) {
  try {
    return HashFile(path, cancel);
  } catch (const CancelledError&) {
    return {};
  }
}

std::string FormatBytes(uint64_t bytes) {
  char buf[48];
  if (bytes >= (1ull << 30)) {
    std::snprintf(buf, sizeof(buf), "%.1f GB", double(bytes) / double(1ull << 30));
  } else if (bytes >= (1ull << 20)) {
    std::snprintf(buf, sizeof(buf), "%.1f MB", double(bytes) / double(1ull << 20));
  } else {
    std::snprintf(buf, sizeof(buf), "%.0f KB", double(bytes) / 1024.0);
  }
  return buf;
}

// --- gamedata\ ------------------------------------------------------------------------------------------------------

namespace {

constexpr char kStampHeader[] = "daytona gamedata stamp 1";

std::map<std::string, std::pair<uint64_t, int64_t>> ReadStamp(const fs::path& path) {
  std::map<std::string, std::pair<uint64_t, int64_t>> out;
  std::ifstream in(path, std::ios::binary);
  std::string line;
  if (!in || !std::getline(in, line) || line.rfind(kStampHeader, 0) != 0) {
    return out;
  }
  while (std::getline(in, line)) {
    if (!line.empty() && line.back() == '\r') {
      line.pop_back();
    }
    const size_t a = line.find('|'), b = a == std::string::npos ? a : line.find('|', a + 1);
    if (b == std::string::npos) {
      continue;
    }
    try {
      out[line.substr(b + 1)] = {std::stoull(line.substr(0, a)), std::stoll(line.substr(a + 1, b - a - 1))};
    } catch (...) {
    }
  }
  return out;
}

}  // namespace

GamedataScan ScanGamedata(const fs::path& base_dir) {
  GamedataScan scan;
  scan.dir = base_dir / "gamedata";
  std::error_code ec;
  if (!fs::is_directory(scan.dir, ec)) {
    return scan;
  }
  fs::recursive_directory_iterator it(scan.dir, fs::directory_options::skip_permission_denied, ec);
  const fs::recursive_directory_iterator end;
  for (; !ec && it != end && scan.files.size() < kMaxFolderEntries; it.increment(ec)) {
    std::error_code e2;
    if (!it->is_regular_file(e2)) {
      continue;
    }
    GamedataFile f;
    f.rel = it->path().lexically_relative(scan.dir).generic_string();
    if (IEquals(f.rel, "README.txt")) {
      continue;
    }
    f.size = uint64_t(it->file_size(e2));
    f.mtime = int64_t(it->last_write_time(e2).time_since_epoch().count());
    scan.bytes += f.size;
    scan.files.push_back(std::move(f));
  }
  std::sort(scan.files.begin(), scan.files.end(),
            [](const GamedataFile& a, const GamedataFile& b) { return a.rel < b.rel; });
  const auto stamp = ReadStamp(base_dir / "gamedata.stamp");
  for (const auto& f : scan.files) {
    const auto found = stamp.find(f.rel);
    if (found == stamp.end() || found->second.first != f.size || found->second.second != f.mtime) {
      scan.fresh.push_back(f.rel);
    }
  }
  return scan;
}

bool WriteGamedataStamp(const fs::path& base_dir, const GamedataScan& scan) {
  const fs::path path = base_dir / "gamedata.stamp";
  const fs::path tmp = base_dir / "gamedata.stamp.tmp";
  {
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    if (!out) {
      return false;
    }
    out << kStampHeader << "\n";
    for (const auto& f : scan.files) {
      out << f.size << "|" << f.mtime << "|" << f.rel << "\n";
    }
    if (!out) {
      return false;
    }
  }
  std::error_code ec;
  fs::remove(path, ec);
  fs::rename(tmp, path, ec);
  return !ec;
}

}  // namespace daytona::launcher
