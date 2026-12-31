// Daytona USA -- custom soundtrack, part 2: the music of another version of the game, imported
// from a disc image the player provides.
//
// What is read (dt_disc.h does the reading):
//
//   * Dreamcast, Daytona USA (MK-51037, GD-ROM, as .gdi, .cue or .chd): the game's music is 65
//     CRI ADX files, ADXB_000.ADX to ADXB_064.ADX, in the ISO 9660 file system of the
//     high-density area (sector 45000 on). Each is decoded, levelled like any other song (the
//     owner's ruling of 2026-12-22: the Dreamcast songs are 1 to 4 dB quieter than the XBLA
//     game's) and encoded again in the XBLA game's own form; a song that loops keeps its loop at
//     the same samples. Only the exact names ADXB_000 to ADXB_064 are taken, and the file names
//     written are made from the number, never from the disc's bytes.
//   * A disc whose music is CD audio tracks (Saturn Daytona USA and Championship Circuit
//     Edition, and any other): every audio track, its silence at the start and the end cut off,
//     levelled and converted to ADX by the stage 1 converter, without a loop (the game loops a
//     song it puts in a race slot over the whole song, as for any ADX without a loop).
//
// Where it goes: music/imported/<source>/ gets every song (the original file names, or
// trackNN.adx), plus import.txt saying what each is as far as known. Stage 1 does not look in
// sub-folders, so that is a library: a player copies a song from it into music/ under the name
// of the slot. The songs whose place is known with confidence (the tables below) are ALSO put
// in music/ under that place's friendly name, but only where music/ has no file for that place
// yet: a player's own song is never replaced or shadowed. Importing again finds the same files
// and changes nothing.
//
// The tables, and how sure they are:
//   Dreamcast: ADXB_000, 004 and 008 are the beginner, advanced and expert songs in the
//   Dreamcast arrangement (the 2026-12-14 spike found each shares its recording with the XBLA
//   game's arranged song for that course: z 45, 15 and 32 to 39). Placed. The rest are listed
//   with what the spike measured (the other mix of each, the courses the XBLA game lacks) and,
//   marked as a guess, what the short files probably are.
//   Saturn, Championship Circuit Edition (MK-81213): see kCceTracks; from the owner's disc,
//   matched against the XBLA and Dreamcast songs the same way.
//   Saturn, Daytona USA (MK-81200): no image with its audio tracks was at hand, so its tracks are
//   imported by number only, with no places.

#include "dt_music_import.h"

#include "dt_disc.h"
#include "dt_music_internal.h"
#include "dt_music_sets.h"

#include <rex/filesystem.h>
#include <rex/logging.h>

#include <fmt/format.h>

#include <ports_menu/ports_menu.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <system_error>

#if defined(_WIN32)
#include <windows.h>
#elif defined(__linux__)
#include <sys/resource.h>
#endif

namespace dt_music {
namespace {

namespace fs = std::filesystem;
using namespace detail;

constexpr uint32_t kFramesPerSecond = 75;
constexpr uint32_t kSamplesPerFrame = 588;
constexpr uint64_t kMaxAdxBytes = 64ull << 20;   // the longest Dreamcast song is 15 MB
// Below this a CD sample counts as silence when the start and end are cut (-60 dB).
constexpr int kQuiet = 33;
// Limits on what one image can make the import write, whatever the image says.
constexpr int kMaxAdxbNumber = 64;              // ADXB_000 to ADXB_064: the Dreamcast disc's songs
constexpr size_t kMaxAudioTracks = 99;          // a CD has at most 99 tracks
constexpr uint64_t kMaxImportBytes = 2ull << 30;   // written per import (DT_IMPORT_MAX_MB: a test switch)
constexpr uint64_t kSpareBytes = 256ull << 20;  // left free on the disk at the least

// ADXB_ddd.ADX exactly (as ListIso gives names: upper case, version suffix gone): its number.
std::optional<int> AdxbNumber(const std::string& name) {
    if (name.size() != 12 || name.compare(0, 5, "ADXB_") != 0 || name.compare(8, 4, ".ADX") != 0) return std::nullopt;
    int n = 0;
    for (int i = 5; i < 8; ++i) {
        if (name[size_t(i)] < '0' || name[size_t(i)] > '9') return std::nullopt;
        n = n * 10 + (name[size_t(i)] - '0');
    }
    if (n > kMaxAdxbNumber) return std::nullopt;
    return n;
}

// An ADX file's audio (encoding 3, as PlayableAdx accepts), at most kMaxSeconds, into `out`; the
// file's loop with it. The decoder's arithmetic is EncodeAdx's (dt_music.cpp).
void DecodeAdx(const std::vector<uint8_t>& d, const AdxInfo& a, Pcm& out) {
    int c1 = 0, c2 = 0;
    Coefficients(a.cutoff, a.rate, c1, c2);
    const uint32_t ch = a.channels;
    const uint64_t frames = std::min<uint64_t>(a.samples, uint64_t(kMaxSeconds * a.rate));
    out.rate = a.rate;
    out.channels = ch;
    out.cut = frames < a.samples;
    out.samples.assign(size_t(frames) * ch, 0.0f);
    std::vector<int> h1(ch, 0), h2(ch, 0);
    const uint64_t blocks = (frames + kBlockSamples - 1) / kBlockSamples;
    for (uint64_t b = 0; b < blocks; ++b) {
        for (uint32_t c = 0; c < ch; ++c) {
            const size_t at = a.data_offset + size_t((b * ch + c) * kBlockBytes);
            if (at + kBlockBytes > d.size()) return;
            const uint16_t stored = uint16_t((d[at] << 8) | d[at + 1]);
            if (stored & 0x8000) return;   // the end marker
            const int scale = int(stored) + 1;
            for (uint32_t i = 0; i < kBlockSamples; ++i) {
                const uint8_t byte = d[at + 2 + i / 2];
                int nib = (i & 1) ? (byte & 15) : (byte >> 4);
                if (nib >= 8) nib -= 16;
                const int64_t pred = (int64_t(c1) * h1[c] + int64_t(c2) * h2[c]) >> 12;
                const int s = int(std::clamp<int64_t>(int64_t(nib) * scale + pred, -32768, 32767));
                h2[c] = h1[c];
                h1[c] = s;
                const uint64_t f = b * kBlockSamples + i;
                if (f < frames) out.samples[size_t(f) * ch + c] = s / 32768.0f;
            }
        }
    }
    out.has_loop = a.loop && a.loop_start < a.loop_end && a.loop_end <= frames;
    out.loop_start = a.loop_start;
    out.loop_end = a.loop_end;
}

// What the import knows about a song of a known disc.
struct Known {
    const char* file;       // ADXB_000.ADX, or "track02"
    const char* label;      // for import.txt
    const char* place;      // a friendly name (kFriendly) to put it in music/ under, or nullptr
};

// Dreamcast Daytona USA (MK-51037). Lengths and "shares a recording" from the 2026-12-14 spike
// (out/wip-1210/dreamcast soundtrack spike.md); "guess" where only the length and the order of
// the files say it.
constexpr Known kDreamcast[] = {
    {"ADXB_000.ADX", "beginner course song, Dreamcast arrangement (shares its recording with the XBLA arranged beginner song)", "beginner"},
    {"ADXB_001.ADX", "short piece after ADXB_000, probably its finish jingle (guess)", nullptr},
    {"ADXB_002.ADX", "47 s piece after ADXB_000, probably its replay music (guess)", nullptr},
    {"ADXB_003.ADX", "beginner course song, the other mix of ADXB_000", nullptr},
    {"ADXB_004.ADX", "advanced course song, Dreamcast arrangement (shares its recording with the XBLA arranged advanced song)", "advanced"},
    {"ADXB_005.ADX", "short piece after ADXB_004, probably its finish jingle (guess)", nullptr},
    {"ADXB_006.ADX", "44 s piece after ADXB_004, probably its replay music (guess)", nullptr},
    {"ADXB_007.ADX", "advanced course song, the same recording as ADXB_004", nullptr},
    {"ADXB_008.ADX", "expert course song, Dreamcast arrangement (shares its recording with the XBLA arranged expert song)", "expert"},
    {"ADXB_009.ADX", "short piece after ADXB_008, probably its finish jingle (guess)", nullptr},
    {"ADXB_010.ADX", "51 s piece after ADXB_008, probably its replay music (guess)", nullptr},
    {"ADXB_011.ADX", "expert course song, the other mix of ADXB_008", nullptr},
    {"ADXB_012.ADX", "song of a course the XBLA game does not have", nullptr},
    {"ADXB_015.ADX", "the other mix of ADXB_012", nullptr},
    {"ADXB_016.ADX", "song of a course the XBLA game does not have", nullptr},
    {"ADXB_019.ADX", "the other mix of ADXB_016", nullptr},
    {"ADXB_020.ADX", "song of a course the XBLA game does not have", nullptr},
    {"ADXB_023.ADX", "the other mix of ADXB_020", nullptr},
    {"ADXB_024.ADX", "song of a course the XBLA game does not have", nullptr},
    {"ADXB_027.ADX", "the other mix of ADXB_024", nullptr},
    {"ADXB_028.ADX", "song of a course the XBLA game does not have", nullptr},
    {"ADXB_031.ADX", "the other mix of ADXB_028", nullptr},
    {"ADXB_046.ADX", "advanced course song, the same recording as ADXB_004", nullptr},
    {"ADXB_055.ADX", "advanced course song, an older arrangement (related to the XBLA arcade advanced song)", nullptr},
    {"ADXB_057.ADX", "probably the fourth race song in an older arrangement (weak match with the XBLA one)", nullptr},
    {"ADXB_060.ADX", "expert course song, an older arrangement (related to the XBLA arcade expert song)", nullptr},
    {"ADXB_063.ADX", "beginner course song, an older arrangement (guess, from its tempo)", nullptr},
};

// Saturn Daytona USA Championship Circuit Edition (MK-81213, USA): 27 tracks, track 1 data, 2 to
// 27 CD audio. Worked out on 2026-12-22 from the owner's disc: the track lengths against the
// published Circuit Edition soundtrack album (East West Japan AMCY-2138, Part 1 of each song),
// and each long track's key profile and tempo against the XBLA game's race songs (the remixes
// share no recording with them, so the spike's waveform match cannot be used). The courses'
// songs are the arcade ones: Three-Seven Speedway (beginner) The King of Speed, Dinosaur Canyon
// (advanced) Let's Go Away, Seaside Street Galaxy (expert) Sky High.
//   track 02: 286 s, album "The King of Speed" 4:44; key profile 0.80 to 0.86 against the XBLA
//             beginner songs (the others 0.29 or less); 143 against 140 beats a minute. Placed.
//   track 03: 251 s, album "Let's Go Away" 4:10; 124 against 121 beats a minute for the XBLA
//             advanced song; its key profile does not single that song out. Placed (the least
//             sure of the three).
//   track 04: 317 s, album "Sky High" 5:00 (the longest difference); key profile 0.64 against the
//             XBLA expert songs (the others 0.42 or less); 140 against 135. Placed.
// The rest are named by their length only: not checked by ear or by any match.
constexpr Known kCceTracks[] = {
    {"track02", "The King of Speed, Circuit Edition remix: beginner course (Three-Seven Speedway)", "beginner"},
    {"track03", "Let's Go Away, Circuit Edition remix: advanced course (Dinosaur Canyon)", "advanced"},
    {"track04", "Sky High, Circuit Edition remix: expert course (Seaside Street Galaxy)", "expert"},
    {"track05", "probably Funk Fair, a new course's song (by length, not checked)", nullptr},
    {"track06", "probably The Noisy Roars of Wilderness, a new course's song (by length, not checked)", nullptr},
    {"track07", "probably Race to the Bass, a new course's song (by length, not checked)", nullptr},
    {"track08", "probably Pounding Pavement, a new course's song (by length, not checked)", nullptr},
    {"track09", "a short piece, probably a finish jingle (guess)", nullptr},
    {"track10", "a short piece, probably a finish jingle (guess)", nullptr},
    {"track11", "a short piece, probably a finish jingle (guess)", nullptr},
    {"track12", "a short piece, probably a finish jingle (guess)", nullptr},
    {"track13", "a short piece, probably a finish jingle (guess)", nullptr},
    {"track14", "a short piece, probably a finish jingle (guess)", nullptr},
    {"track15", "a short piece, probably a finish jingle (guess)", nullptr},
    {"track16", "a 35 to 45 s piece, probably a song's second part (guess)", nullptr},
    {"track17", "a 35 to 45 s piece, probably a song's second part (guess)", nullptr},
    {"track18", "a 35 to 45 s piece, probably a song's second part (guess)", nullptr},
    {"track19", "a 35 to 45 s piece, probably a song's second part (guess)", nullptr},
    {"track20", "a 35 to 45 s piece, probably a song's second part (guess)", nullptr},
    {"track21", "a 35 to 45 s piece, probably a song's second part (guess)", nullptr},
    {"track22", "a 35 to 45 s piece, probably a song's second part (guess)", nullptr},
    {"track23", "about 1:34, probably the menu / course select music (guess)", nullptr},
    {"track24", "a long song, probably the opening theme (guess)", nullptr},
    {"track25", "a short piece (guess: a jingle)", nullptr},
    {"track26", "about 1:06, probably Sunset on Daytona Beach (by length, not checked)", nullptr},
    {"track27", "about 1:48 (not known)", nullptr},
};

struct Identity {
    enum class Kind { kDreamcast, kSaturn, kAudioCd } kind = Kind::kAudioCd;
    std::string product, title, source, what;
    const Known* table = nullptr;
    size_t table_size = 0;
    bool place = true;   // the table's places were checked on this very disc
};

std::string Trim(std::string s) {
    while (!s.empty() && (s.back() == ' ' || s.back() == '\0')) s.pop_back();
    size_t a = 0;
    while (a < s.size() && s[a] == ' ') ++a;
    return s.substr(a);
}

std::string Printable(const uint8_t* p, size_t n) {
    std::string s;
    for (size_t i = 0; i < n; ++i) s.push_back(p[i] >= 32 && p[i] < 127 ? char(p[i]) : ' ');
    return Trim(s);
}

// A folder name from text: lower case letters, digits and '-'.
std::string Slug(const std::string& text) {
    std::string out;
    for (char c : text) {
        const char l = char(std::tolower(static_cast<unsigned char>(c)));
        if ((l >= 'a' && l <= 'z') || (l >= '0' && l <= '9')) out.push_back(l);
        else if (!out.empty() && out.back() != '-') out.push_back('-');
        if (out.size() >= 40) break;
    }
    while (!out.empty() && out.back() == '-') out.pop_back();
    return out.empty() ? "disc" : out;
}

bool Identify(dt_disc::Disc& disc, const fs::path& image, Identity& id, std::string& why) {
    bool has_audio = false;
    for (const dt_disc::Track& t : disc.tracks()) has_audio |= t.audio;
    uint8_t ip[2048];
    std::string ignored;
    // A Dreamcast disc: its IP.BIN at the start of the high-density area.
    if (disc.ReadData(45000, ip, ignored) && std::memcmp(ip, "SEGA SEGAKATANA ", 16) == 0) {
        id.product = Printable(ip + 0x40, 10);
        id.title = Printable(ip + 0x80, 128);
        id.kind = Identity::Kind::kDreamcast;
        id.what = fmt::format("Dreamcast: {} ({})", id.title, id.product);
        if (id.product != "MK-51037" && id.title.find("DAYTONA") == std::string::npos) {
            why = fmt::format("this is a Dreamcast disc, but not Daytona USA: {} ({})", id.title, id.product);
            return false;
        }
        id.table = kDreamcast;
        id.table_size = std::size(kDreamcast);
        if (id.product == "MK-51037") {
            id.source = "dreamcast";
        } else {
            // Another region's disc: its songs may be laid out differently, so none is placed.
            id.source = "dreamcast-" + Slug(id.product);
            id.place = false;
        }
        return true;
    }
    if (disc.gd_rom()) {
        why = "the image is laid out like a Dreamcast GD-ROM, but its high-density area holds no Dreamcast "
              "data (a damaged or incomplete image?)";
        return false;
    }
    // A Saturn disc: its IP.BIN in sector 0 of the first track.
    const dt_disc::Track* first_data = nullptr;
    for (const dt_disc::Track& t : disc.tracks()) {
        if (!t.audio) {
            first_data = &t;
            break;
        }
    }
    if (first_data && disc.ReadData(first_data->lba, ip, ignored) && std::memcmp(ip, "SEGA SEGASATURN ", 16) == 0) {
        id.kind = Identity::Kind::kSaturn;
        id.product = Printable(ip + 0x20, 10);
        id.title = Printable(ip + 0x60, 112);
        id.what = fmt::format("Saturn: {} ({})", id.title, id.product);
        if (id.product == "MK-81213") {
            id.source = "saturn-cce";
            id.table = kCceTracks;
            id.table_size = std::size(kCceTracks);
        } else if (id.product == "MK-81200") {
            id.source = "saturn";
        } else {
            id.source = "saturn-" + Slug(id.product);
        }
        if (!has_audio) {
            why = fmt::format("{}: this image has no audio tracks, so none of the game's music is in it (on the "
                              "real disc the music is CD audio; this copy keeps only the data track)",
                              id.what);
            return false;
        }
        return true;
    }
    if (!has_audio) {
        why = "the image has no audio tracks and is not a Dreamcast Daytona USA disc, so there is no music in it "
              "this import can read";
        return false;
    }
    id.kind = Identity::Kind::kAudioCd;
    id.source = "cd-" + Slug(PathText(image.stem()));
    id.what = "a disc with CD audio tracks (not one this import knows: the tracks are imported by number)";
    return true;
}

const Known* Lookup(const Identity& id, const std::string& file) {
    for (size_t i = 0; i < id.table_size; ++i) {
        if (file == id.table[i].file) return &id.table[i];
    }
    return nullptr;
}

// Writes `data` to `path` unless the same bytes are there already. 1 written, 0 unchanged,
// -1 failed.
int WriteSong(const fs::path& path, const std::vector<uint8_t>& data) {
    std::error_code ec;
    if (fs::is_regular_file(path, ec) && fs::file_size(path, ec) == data.size()) {
        std::vector<uint8_t> old;
        if (ReadFile(path, old) && old == data) return 0;
    }
    return WriteFileAtomically(path, data) ? 1 : -1;
}

// A Dreamcast ADX file: read, checked, decoded, levelled like any other song and encoded again in
// the XBLA game's form, its loop (if any) at the same samples. `gain_db` says what the level did.
bool DreamcastSong(dt_disc::Disc& disc, const dt_disc::IsoFile& f, std::vector<uint8_t>& out, double& seconds,
                   double& gain_db, std::string& why, const std::atomic<bool>* cancel) {
    if (f.size < 64 || f.size > kMaxAdxBytes) {
        why = "its size is not a song's";
        return false;
    }
    std::vector<uint8_t> data(size_t(f.size));
    uint8_t sector[2048];
    for (uint32_t s = 0; s < (f.size + 2047) / 2048; ++s) {
        if ((s & 255) == 0 && cancel && cancel->load()) {
            why = "stopped";
            return false;
        }
        if (!disc.ReadData(f.lba + s, sector, why)) return false;
        const size_t at = size_t(s) * 2048;
        std::memcpy(data.data() + at, sector, std::min<size_t>(2048, data.size() - at));
    }
    const AdxInfo a = ParseAdx(data);
    if (!PlayableAdx(a, data.size(), a.channels, why)) return false;
    if (a.channels > 2) {
        why = "more than two channels";
        return false;
    }
    Pcm pcm;
    DecodeAdx(data, a, pcm);
    data.clear();
    data.shrink_to_fit();
    if (pcm.frames() < size_t(kMinSeconds * pcm.rate)) {
        why = "shorter than a second";
        return false;
    }
    seconds = double(pcm.frames()) / pcm.rate;
    // A loop the file has is kept (PrepareSamples moves its start onto a block, which a Dreamcast
    // song's loop at sample 0 already is); without one, none (the game adds one where it needs it).
    const bool loop = pcm.has_loop;
    uint32_t ls = 0, le = 0;
    bool own = false;
    const uint32_t rate = pcm.rate, channels = pcm.channels;
    dt_loudness::Result level;
    const std::vector<int16_t> samples = PrepareSamples(pcm, rate, channels, loop, ls, le, own, level);
    gain_db = level.gain_db;
    out = EncodeAdx(samples, channels, rate, loop && own, ls, le);
    return true;
}

// An audio track: its samples (at most kMaxSeconds), the silence at both ends cut off, levelled
// and encoded. False with `why` for a silent or too short track.
bool TrackSong(dt_disc::Disc& disc, size_t index, std::vector<uint8_t>& out, double& seconds, std::string& why,
               const std::atomic<bool>* cancel) {
    const dt_disc::Track& t = disc.tracks()[index];
    const uint32_t frames = std::min<uint32_t>(t.frames, uint32_t(kMaxSeconds * kFramesPerSecond));
    std::vector<int16_t> pcm(size_t(frames) * kSamplesPerFrame * 2);
    for (uint32_t f = 0; f < frames; f += kFramesPerSecond) {
        if (cancel && cancel->load()) {
            why = "stopped";
            return false;
        }
        const uint32_t n = std::min(kFramesPerSecond, frames - f);
        if (!disc.ReadAudio(index, f, n, pcm.data() + size_t(f) * kSamplesPerFrame * 2, why)) return false;
    }
    const size_t total = pcm.size() / 2;
    size_t first = 0, last = total;
    while (first < total && std::abs(pcm[first * 2]) < kQuiet && std::abs(pcm[first * 2 + 1]) < kQuiet) ++first;
    while (last > first && std::abs(pcm[(last - 1) * 2]) < kQuiet && std::abs(pcm[(last - 1) * 2 + 1]) < kQuiet) --last;
    seconds = double(last - first) / 44100.0;
    if (last - first < size_t(kMinSeconds * 44100)) {
        why = last == first ? "the track is silent" : "shorter than a second once its silence is cut off";
        return false;
    }
    Pcm song;
    song.rate = 44100;
    song.channels = 2;
    song.samples.resize((last - first) * 2);
    for (size_t i = 0; i < song.samples.size(); ++i) song.samples[i] = pcm[first * 2 + i] / 32768.0f;
    pcm.clear();
    pcm.shrink_to_fit();
    uint32_t ls = 0, le = 0;
    bool own = false;
    dt_loudness::Result level;
    const std::vector<int16_t> samples = PrepareSamples(song, 44100, 2, false, ls, le, own, level);
    out = EncodeAdx(samples, 2, 44100, false, 0, 0);
    return true;
}

}  // namespace

std::vector<fs::path> FindDiscImages(const fs::path& music_dir) {
    std::vector<fs::path> found;
    for (const fs::path& dir : {music_dir, music_dir / "import"}) {
        std::error_code ec;
        for (const auto& item : fs::directory_iterator(dir, ec)) {
            if (!item.is_regular_file(ec)) continue;
            const std::string ext = LowerAscii(PathText(item.path().extension()));
            if (ext == ".chd" || ext == ".cue" || ext == ".gdi") found.push_back(item.path());
        }
    }
    std::sort(found.begin(), found.end());
    return found;
}

namespace {

ImportReport ImportNow(const fs::path& image, const fs::path& music_dir, bool copies, const std::atomic<bool>* cancel,
                       const std::function<void(double, const std::string&)>& progress) {
    ImportReport r;
    const auto say = [&r](std::string line) { r.lines.push_back(std::move(line)); };
    const auto tell = [&progress](double f, const std::string& text) {
        if (progress) progress(f, text);
    };
    tell(0.0, "reading the image");
    std::string why;
    std::unique_ptr<dt_disc::Disc> disc = dt_disc::Disc::Open(image, why, cancel);
    if (!disc) {
        if (cancel && cancel->load()) {
            r.cancelled = true;
            r.refusal = "stopped";
            return r;
        }
        r.refusal = fmt::format("{} cannot be read: {}", PathText(image.filename()), why);
        return r;
    }
    Identity id;
    if (!Identify(*disc, image, id, why)) {
        r.refusal = why;
        return r;
    }
    r.source = id.source;
    r.disc = id.what;
    say(fmt::format("Disc: {} ({}, {} tracks)", id.what, disc->format(), disc->tracks().size()));
    if (!id.place) {
        say("  This is not the disc the song places were worked out on (the US disc, MK-51037): its songs go to "
            "the library only.");
    }
    const fs::path out_dir = music_dir / "imported" / id.source;   // id.source: letters, digits, '-' only
    // What an import that was cut off (the program ended) left half written. Not what is new: that
    // may be the work of another import of this disc, in another program, at this moment. (A song
    // left half written a minute ago is written over by its own name.)
    {
        const auto old = fs::file_time_type::clock::now() - std::chrono::minutes(10);
        std::error_code ec;
        std::vector<fs::path> left;
        for (fs::directory_iterator it(out_dir, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code one;
            if (PathText(it->path().filename()).ends_with(".adx.tmp") && it->last_write_time(one) < old && !one) left.push_back(it->path());
        }
        for (const fs::path& p : left) fs::remove(p, ec);
    }
    // The copies in music/ of this set's songs, known by being the same bytes: looked up now, before
    // a song of the set can come out differently than it once did (a new way of levelling).
    std::vector<OwnFile> copies_there;
    for (const std::vector<OwnFile>& files : ReadLibrary(music_dir).slot) {
        for (const OwnFile& f : files) {
            if (f.copy && f.twin.parent_path() == out_dir) copies_there.push_back(f);
        }
    }
    // What this import may write in all (DT_IMPORT_MAX_MB, a test switch, makes it smaller).
    uint64_t budget = kMaxImportBytes;
    if (const char* v = std::getenv("DT_IMPORT_MAX_MB"); v && std::atoi(v) > 0) budget = uint64_t(std::atoi(v)) << 20;
    uint64_t written = 0;
    // Before every write: within the budget, and the disk keeps kSpareBytes free.
    const auto room_for = [&](uint64_t bytes, std::string& reason) {
        if (written + bytes > budget) {
            reason = fmt::format("the import would write more than {} MB, far more than any game disc's music "
                                 "(a damaged or forged image?)",
                                 budget >> 20);
            return false;
        }
        std::error_code ec;
        fs::create_directories(out_dir, ec);
        const fs::space_info space = fs::space(out_dir, ec);
        if (!ec && space.available < bytes + kSpareBytes) {
            reason = "not enough free space on the disk";
            return false;
        }
        return true;
    };

    // The songs: (name in the library, label, place, bytes).
    struct Song {
        std::string file;   // ADXB_000.ADX / track02 (made by this code, never the disc's bytes)
        std::string out_name;
        std::string note;
        const Known* known = nullptr;
        size_t index = 0;   // into iso (Dreamcast) or disc->tracks() (CD)
    };
    std::vector<Song> songs;
    std::vector<dt_disc::IsoFile> iso;
    if (id.kind == Identity::Kind::kDreamcast) {
        if (!disc->ListIso(45016, iso, why)) {
            r.refusal = fmt::format("the Dreamcast disc's file system cannot be read: {}", why);
            return r;
        }
        // ADXB_000.ADX to ADXB_064.ADX in the root folder are the music (the ADXV_ files beside
        // them are the announcer's voice). Only those exact names, each once; the name written
        // is made from the number, never from the disc's bytes.
        std::set<int> seen;
        size_t ignored = 0;
        for (size_t k = 0; k < iso.size(); ++k) {
            const std::optional<int> n = AdxbNumber(iso[k].path);
            if (!n) {
                ignored += iso[k].path.starts_with("ADXB") ? 1 : 0;
                continue;
            }
            if (!seen.insert(*n).second) {
                ++ignored;
                continue;
            }
            const std::string disc_name = fmt::format("ADXB_{:03d}.ADX", *n);
            songs.push_back({disc_name, fmt::format("ADXB_{:03d}.adx", *n), {}, Lookup(id, disc_name), k});
        }
        if (ignored > 0) say(fmt::format("  {} other ADXB entries on the disc were not taken (not a song's name, or twice)", ignored));
        if (songs.empty()) {
            r.refusal = "the Dreamcast disc has no ADX music files (not Daytona USA?)";
            return r;
        }
    } else {
        for (size_t k = 0; k < disc->tracks().size(); ++k) {
            const dt_disc::Track& t = disc->tracks()[k];
            if (!t.audio) continue;
            if (songs.size() >= kMaxAudioTracks) {
                r.refusal = "the image has more audio tracks than a CD can hold (damaged or forged?)";
                return r;
            }
            const std::string name = fmt::format("track{:02d}", t.number);   // t.number: 1 to 99
            songs.push_back({name, name + ".adx", {}, Lookup(id, name), k});
        }
    }

    // Each song into the library; one that fails costs only itself.
    std::map<std::string, std::vector<uint8_t>> placed_bytes;   // place -> bytes, for music/
    std::vector<std::string> index_lines;
    for (size_t i = 0; i < songs.size(); ++i) {
        Song& s = songs[i];
        if (cancel && cancel->load()) {
            r.cancelled = true;
            say("Stopped before the end: the songs imported so far are whole; the rest were not imported (import again to finish).");
            break;
        }
        tell(double(i) / double(songs.size()), fmt::format("{} ({} of {})", s.file, i + 1, songs.size()));
        std::vector<uint8_t> bytes;
        double seconds = 0.0, gain_db = 0.0;
        bool ok = false;
        try {
            if (id.kind == Identity::Kind::kDreamcast) {
                ok = DreamcastSong(*disc, iso[s.index], bytes, seconds, gain_db, why, cancel);
            } else {
                ok = TrackSong(*disc, s.index, bytes, seconds, why, cancel);
            }
        } catch (const std::exception& e) {
            why = e.what();
            ok = false;
        }
        if (!ok) {
            if (cancel && cancel->load()) {
                r.cancelled = true;
                say("Stopped before the end: the songs imported so far are whole; the rest were not imported (import again to finish).");
                break;
            }
            ++r.failed;
            say(fmt::format("  {}: not imported ({})", s.file, why));
            continue;
        }
        std::string reason;
        if (!room_for(bytes.size(), reason)) {
            r.refusal = reason;
            say(fmt::format("Stopped: {}. The songs imported so far are whole.", reason));
            break;
        }
        const int w = WriteSong(out_dir / s.out_name, bytes);
        if (w < 0) {
            ++r.failed;
            say(fmt::format("  {}: could not be written to {}", s.file, rex::path_to_utf8(out_dir)));
            continue;
        }
        if (w == 1) written += bytes.size();
        (w == 1 ? r.imported : r.unchanged)++;
        index_lines.push_back(fmt::format("{:<14} {:6.1f} s  {}{}", s.out_name, seconds,
                                          s.known ? s.known->label : "(not known)",
                                          id.kind == Identity::Kind::kDreamcast ? fmt::format(" [level {:+.1f} dB]", gain_db)
                                                                                : std::string()));
        if (s.known && s.known->place && id.place) placed_bytes[s.known->place] = std::move(bytes);
    }
    // A copy goes with its song: left as it was it would count as the player's own from now on, and
    // go before the set.
    for (const OwnFile& copy : copies_there) {
        std::vector<uint8_t> bytes;
        const int w = ReadFile(copy.twin, bytes) ? WriteSong(copy.path, bytes) : -1;
        if (w == 1) say(fmt::format("  {}: the copy in music/ is brought up to date too", copy.file));
        if (w < 0) say(fmt::format("  {}: the copy in music/ could not be brought up to date", copy.file));
    }
    // (Not the full path: this goes into import.txt, and that may be the player's account name.)
    say(fmt::format("Library: {} new, {} already there, {} not imported -> music/imported/{}", r.imported, r.unchanged,
                    r.failed, id.source));

    // Which of them are the courses' songs, for the settings menu (dt_music_sets.h); also for a disc
    // that is not known, where the player can fill it in. Not after an import with gaps.
    if (r.refusal.empty() && !r.cancelled && r.failed == 0 && r.imported + r.unchanged > 0) {
        std::array<std::string, kCourses> course;
        for (const Song& s : songs) {
            for (size_t c = 0; c < kCourses; ++c) {
                if (id.place && s.known && s.known->place && std::string_view(s.known->place) == kCourseList[c].place) {
                    course[c] = s.out_name;
                }
            }
        }
        WriteCourseNote(out_dir, course);
    }

    // The known places in music/: only where nothing is there for that place yet.
    if (copies && !placed_bytes.empty() && r.refusal.empty() && !r.cancelled) {
        std::map<std::string, std::string> taken;   // slot suffix -> the player's file there
        std::error_code ec;
        for (const auto& item : fs::directory_iterator(music_dir, ec)) {
            if (!item.is_regular_file(ec)) continue;
            const std::string slot = SlotOf(NameKey(PathText(item.path().stem())));
            if (!slot.empty() && taken.count(slot) == 0) taken[slot] = PathText(item.path().filename());
        }
        for (const auto& [place, bytes] : placed_bytes) {
            const std::string slot = SlotOf(place);
            const fs::path target = music_dir / (place + ".adx");
            if (auto it = taken.find(slot); it != taken.end()) {
                std::vector<uint8_t> old;
                if (it->second == place + ".adx" && ReadFile(target, old) && old == bytes) {
                    ++r.unchanged;
                    say(fmt::format("  {}: already in music/ from this disc", place));
                } else {
                    say(fmt::format("  {}: NOT put in music/: you already have {} for it (the imported song is in the "
                                    "library)",
                                    place, it->second));
                }
                continue;
            }
            std::string reason;
            if (!room_for(bytes.size(), reason) || WriteSong(target, bytes) < 0) {
                say(fmt::format("  {}: could not be written to music/{}", place, reason.empty() ? "" : " (" + reason + ")"));
                continue;
            }
            written += bytes.size();
            ++r.placed;
            say(fmt::format("  {}: put in music/ as {}.adx", place, place));
        }
    }
    if (r.placed > 0) say("The songs put in music/ play from the next start of the game.");

    // import.txt in the library: what each song is.
    std::string text = fmt::format("Imported from {}\n{}\n\n", PathText(image.filename()), id.what);
    for (const std::string& l : r.lines) text += l + "\n";
    text += "\nSongs (copy one into the music folder under a slot's name to use it):\n";
    for (const std::string& l : index_lines) text += l + "\n";
    if (r.imported + r.unchanged > 0) {
        WriteFileAtomically(out_dir / "import.txt", std::vector<uint8_t>(text.begin(), text.end()));
    }
    tell(1.0, "done");
    r.ok = !r.cancelled && r.refusal.empty() && r.imported + r.unchanged > 0;
    if (!r.ok && !r.cancelled && r.refusal.empty()) r.refusal = "no song on the disc could be read";
    return r;
}

}  // namespace

ImportReport ImportFromDisc(const fs::path& image, const fs::path& music_dir, bool copies,
                            const std::atomic<bool>* cancel,
                            const std::function<void(double, const std::string&)>& progress) {
    // Nothing the image does may end the program: whatever goes wrong becomes a refusal.
    try {
        return ImportNow(image, music_dir, copies, cancel, progress);
    } catch (const std::exception& e) {
        ImportReport r;
        r.refusal = fmt::format("the import stopped: {}", e.what());
        return r;
    } catch (...) {
        ImportReport r;
        r.refusal = "the import stopped on an unexpected error";
        return r;
    }
}

ImportJob::~ImportJob() {
    Cancel();
    if (thread_.joinable()) thread_.join();
}

bool ImportJob::Start(const fs::path& image, const fs::path& music_dir, bool copies) {
    if (running_.load()) return false;
    if (thread_.joinable()) thread_.join();
    cancel_.store(false);
    fraction_.store(0.0);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        status_.clear();
        report_ = ImportReport{};
    }
    running_.store(true);
    const auto work = [this, image, music_dir, copies] {
        // Behind everything the game does: it may be running a race meanwhile.
#if defined(_WIN32)
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
#elif defined(__linux__)
        setpriority(PRIO_PROCESS, 0, 10);   // 0 is this thread alone on Linux
#endif
        ImportReport r;
        try {
            r = ImportFromDisc(image, music_dir, copies, &cancel_, [this](double f, const std::string& text) {
                fraction_.store(f);
                std::lock_guard<std::mutex> lock(mutex_);
                status_ = text;
            });
        } catch (...) {
            r.refusal = "the import stopped on an unexpected error";
        }
        {
            std::lock_guard<std::mutex> lock(mutex_);
            report_ = std::move(r);
        }
        running_.store(false);
    };
    try {
        // DT_TEST_NO_IMPORT_THREAD=1, a test switch: as if the system had none left.
        if (std::getenv("DT_TEST_NO_IMPORT_THREAD") != nullptr) {
            throw std::system_error(std::make_error_code(std::errc::resource_unavailable_try_again));
        }
        thread_ = std::thread(work);
    } catch (const std::system_error&) {
        std::lock_guard<std::mutex> lock(mutex_);
        report_.refusal = "the system has no thread free for the import, so try again in a while";
        running_.store(false);
        return false;
    }
    return true;
}

std::string ImportJob::Status() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return status_;
}

ImportReport ImportJob::Report() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return report_;
}

int RunImportCommand(const fs::path& image, const fs::path& base_dir) {
#if defined(_WIN32)
    // daytona.exe is a windowed program: use the terminal it was started from, if any.
    const HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    if ((out == nullptr || out == INVALID_HANDLE_VALUE) && AttachConsole(ATTACH_PARENT_PROCESS)) {
        std::freopen("CONOUT$", "w", stdout);
        std::freopen("CONOUT$", "w", stderr);
    }
#endif
    const fs::path music_dir = base_dir / "music";
    std::printf("Importing music from %s into %s\n", rex::path_to_utf8(image).c_str(), rex::path_to_utf8(music_dir).c_str());
    std::fflush(stdout);
    // On a thread of its own, as the settings screen will run it, with the progress printed.
    ImportJob job;
    job.Start(image, music_dir, true);
    // DT_IMPORT_CANCEL_MS=<n> (a test switch): stop the import after n milliseconds, as closing the
    // settings screen will, to check that a stop leaves only whole files.
    const char* cancel_env = std::getenv("DT_IMPORT_CANCEL_MS");
    const auto t0 = std::chrono::steady_clock::now();
    std::string last;
    while (job.Running()) {
        if (cancel_env && std::chrono::steady_clock::now() - t0 > std::chrono::milliseconds(std::atoi(cancel_env))) {
            job.Cancel();
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        const std::string s = job.Status();
        if (s != last) {
            std::printf("progress %.3f %s\n", job.Fraction(), s.c_str());
            std::fflush(stdout);
            last = s;
        }
    }
    const ImportReport r = job.Report();
    for (const std::string& l : r.lines) std::printf("%s\n", l.c_str());
    std::fflush(stdout);
    if (r.cancelled) std::printf("Stopped: %d songs new in the library, %d put in music/.\n", r.imported, r.placed);
    else if (!r.ok && r.imported + r.unchanged > 0) std::fprintf(stderr, "Stopped part way: %s\n", r.refusal.c_str());
    else if (!r.ok) std::fprintf(stderr, "Not imported: %s\n", r.refusal.c_str());
    else std::printf("Done: %d songs new in the library, %d unchanged, %d put in music/.\n", r.imported, r.unchanged, r.placed);
    // The settings menu may have chosen whose songs the courses play; that goes before the copies.
    std::string choice;
    if (r.ok && pmenu::IniFile(PathText(base_dir / "daytona.ini")).read("Audio", "course_songs", choice)) {
        choice = LowerAscii(choice);
        if (!choice.empty() && choice != kAuto && choice != r.source) {
            std::printf("Note: daytona.ini has course_songs = %s, so the three courses do not play these songs yet. Choose "
                        "them in the game: F4, Sound, Music.\n",
                        choice.c_str());
        }
    }
    std::fflush(stdout);
    std::fflush(stderr);
    return r.ok ? 0 : 1;
}

}  // namespace dt_music
