// Daytona USA -- custom soundtrack: the player's own songs in place of the game's music.
//
// The game's music is 67 CRI ADX files in media\rom\sound\adx (4-bit ADPCM, 44,100 Hz, stereo
// but for the one-second SEGA jingle). The Dreamcast soundtrack spike (2026-12-14) proved that
// the game plays any standard ADX file put in a song's place, and that it neither levels it nor
// loops it unless the file's own header says so: a race song without a loop plays once and the
// rest of the race is silent.
//
// So, before the game starts:
//
//   * The `music` folder beside daytona.ini (data_root/music with --data_root, as in the Linux
//     AppImage's daytona-data folder) is listed. A file whose name is one of the game's own
//     (d1_bgm07_beg.adx, d1a_bgm04_int.wav) replaces that one file; a file with a friendly name
//     (beginner, advanced, expert, extra, course_select, ...) replaces that song in the arcade
//     set (d1_) AND the arranged set (d1a_), so it plays whichever music the game is set to.
//     An exact name wins over a friendly one.
//   * Where the player has no song of his own for one of the three courses, [Audio] course_songs may
//     give it one from an imported disc (music/imported/<set>/; dt_music_sets.cpp).
//   * A ready-made .adx is played as it is. If the game's own file loops and it does not, it is
//     given a loop over the whole song (the same audio, a new header; kept in the cache).
//   * A .wav (or .mp3 where the build has FFmpeg's MP3 decoder) is converted to ADX here, by
//     the encoder below: resampled to the game file's rate, made stereo or mono as the game's
//     file is, levelled (below), and looped from its start to its end when the game's own file
//     loops (a loop stored in the WAV's `smpl` chunk is used instead). The result is kept in
//     cache/music under a name made from the song's path, size and time, so a start converts
//     only what is new or changed; files there that no song needs any more are removed.
//   * The game's file entry is pointed at the result (HostPathEntry::RedirectToHostFile in the
//     SDK): the game opens it by its own name and reads the player's song. The game's folder is
//     never written.
//
// Loudness: a converted song is scaled so its RMS is kLevelTargetDb (the game's own race songs
// are -14.3 to -16.6 dB), less if that would take its peak above kPeakCeilingDb, and never by
// more than kMaxGainDb; a near-silent file is left as it is. A ready-made ADX keeps its own
// level, and is used only if it is the plain kind the game's own songs are (PlayableAdx).
//
// Not done yet: the resampler is linear with no low-pass (88.2 kHz and higher sources alias),
// the whole-song loop has no fade (a song that does not end near silence clicks as it loops),
// and the downmix keeps only the first two channels of a file with more.
//
// With no song in the music folder, or custom_music = false, nothing here touches the game.

#include "dt_music.h"
#include "dt_music_internal.h"
#include "dt_music_sets.h"

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/filesystem/devices/host_path_entry.h>
#include <rex/filesystem/entry.h>
#include <rex/filesystem/vfs.h>
#include <rex/logging.h>

#include <fmt/format.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#if DT_MUSIC_MP3
extern "C" {
#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4101 4244 5033)
#endif
#include "libavcodec/avcodec.h"
#if defined(_MSC_VER)
#pragma warning(pop)
#endif
}  // extern "C"
#endif

REXCVAR_DEFINE_BOOL(custom_music, true, "Audio",
                    "Play your own songs from the music folder beside daytona.ini in place of the "
                    "game's (read when the game starts)");
REXCVAR_DEFINE_STRING(course_songs, "auto", "Audio",
                      "Whose songs the three courses play: auto (the songs in the music folder), game (the "
                      "game's own), or an imported set, by its folder's name under music/imported (read when "
                      "the game starts)");

namespace dt_music {
// The converter's parts, shared with the import from a disc (dt_music_internal.h).
namespace detail {

namespace fs = std::filesystem;
using rex::filesystem::HostPathEntry;

fs::path g_music_dir;
fs::path g_cache_dir;

// Song files read, best first when two have the same name.
constexpr std::string_view kReadable[] = {".adx", ".wav"
#if DT_MUSIC_MP3
                                          ,
                                          ".mp3"
#endif
};
// Known as songs but not read (yet): said so in the log instead of "not a song's name".
constexpr std::string_view kNotRead[] = {".ogg", ".flac", ".opus", ".m4a", ".aac", ".wma",
#if !DT_MUSIC_MP3
                                         ".mp3",
#endif
                                         ".aif", ".aiff"};

std::string LowerAscii(std::string_view s) {
    std::string out(s);
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return out;
}

// "Name Entry", "name-entry" and "NAME_ENTRY" are all name_entry.
std::string NameKey(std::string_view stem) {
    std::string key = LowerAscii(stem);
    for (char& c : key) {
        if (c == ' ' || c == '-') c = '_';
    }
    return key;
}

int ReadableRank(std::string_view ext) {
    for (size_t i = 0; i < std::size(kReadable); ++i) {
        if (ext == kReadable[i]) return static_cast<int>(i);
    }
    return -1;
}

uint16_t Be16(const uint8_t* p) { return static_cast<uint16_t>((p[0] << 8) | p[1]); }
uint32_t Be32(const uint8_t* p) {
    return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
}
uint16_t Le16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
uint32_t Le32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
void PutBe16(std::vector<uint8_t>& v, uint32_t x) {
    v.push_back(uint8_t(x >> 8));
    v.push_back(uint8_t(x));
}
void PutBe32(std::vector<uint8_t>& v, uint32_t x) {
    PutBe16(v, x >> 16);
    PutBe16(v, x & 0xFFFF);
}

bool ReadFile(const fs::path& path, std::vector<uint8_t>& out, size_t limit) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    in.seekg(0, std::ios::end);
    const std::streamoff size = in.tellg();
    if (size < 0) return false;
    in.seekg(0, std::ios::beg);
    out.resize(std::min(static_cast<size_t>(size), limit));
    in.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size()));
    return static_cast<size_t>(in.gcount()) == out.size();
}

// Written beside the target and renamed over it, so a start that is cut short never leaves half
// a song for the next one to play.
bool WriteFileAtomically(const fs::path& path, const std::vector<uint8_t>& data) {
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    fs::path tmp = path;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
        // The last of it is written when the file is closed (a full disk shows only there).
        out.close();
        if (out.fail() || fs::file_size(tmp, ec) != data.size() || ec) {
            fs::remove(tmp, ec);
            return false;
        }
    }
    fs::rename(tmp, path, ec);
    if (ec) {
        fs::remove(tmp, ec);
        return false;
    }
    return true;
}

uint64_t Fnv1a(std::string_view text) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (unsigned char c : text) {
        h ^= c;
        h *= 0x100000001b3ull;
    }
    return h;
}

// ---------------------------------------------------------------------------------------------
// ADX: CRI's 4-bit ADPCM, "encoding 3", 18-byte blocks of 32 samples per channel, the channels'
// blocks interleaved. The header forms are the ones the game's own files have (version 4; with
// a loop, the data padded so the loop's first block starts on a 2048-byte boundary), the same
// as out/wip-1210/dreamcast-tools/dcsnd/adx.py writes and the spike played in the game.

AdxInfo ParseAdx(const std::vector<uint8_t>& d) {
    AdxInfo a;
    if (d.size() < 0x14 || d[0] != 0x80 || d[1] != 0x00) return a;
    const uint8_t* h = d.data();
    a.data_offset = Be16(h + 2) + 4u;
    a.encoding = h[4];
    a.block = h[5];
    a.bits = h[6];
    a.channels = h[7];
    a.rate = Be32(h + 8);
    a.samples = Be32(h + 12);
    a.cutoff = Be16(h + 16);
    a.version = h[18];
    a.flags = h[19];
    const int room = int(a.data_offset) - 6;
    size_t base = 0;
    if (a.version == 3 && room >= 0x2c) {
        base = 0x14;
    } else if (a.version == 4) {
        const size_t hist = 4 * std::max<uint32_t>(a.channels, 2);
        if (room >= int(0x18 + hist + 0x18)) base = 0x18 + hist;
    }
    if (base != 0 && d.size() >= base + 0x18) {
        const uint16_t count = Be16(h + base + 2);
        const uint32_t type = Be32(h + base + 4);
        if (type != 0 || count != 0) {
            a.loop = true;
            a.loop_start = Be32(h + base + 8);
            a.loop_end = Be32(h + base + 16);
        }
    }
    a.ok = a.channels > 0 && a.channels <= 8 && a.rate > 0 && a.data_offset >= 0x14 &&
           a.data_offset <= d.size();
    return a;
}

// The bytes of audio a file of this shape holds (its blocks, without the end marker).
uint64_t AdxBlockBytes(const AdxInfo& a) {
    return (uint64_t(a.samples) + kBlockSamples - 1) / kBlockSamples * kBlockBytes * a.channels;
}

// Where the first block of a looping version 4 file goes: the smallest offset after the loop
// record that puts the loop's first block on a 2048-byte boundary, as the game's files have it.
// The game's own files all start their audio below 2048; PrepareSamples moves a loop's start
// (silence in front) until this stays at or under kMaxDataOffset.
uint32_t LoopDataOffset(uint32_t ch, uint32_t loop_start) {
    const uint32_t hist = 4 * std::max<uint32_t>(ch, 2);
    const uint32_t minimum = 0x14 + 4 + hist + 0x18 + 6;
    const uint32_t before = (loop_start / kBlockSamples) * kBlockBytes * ch;
    uint32_t data_offset = minimum;
    while ((data_offset + before) % 2048 != 0) ++data_offset;
    return data_offset;
}

// A file the game can be given in a slot whose own file has `slot_channels` channels: plain
// CRI ADX as the game's own are (encoding 3, 18-byte blocks, 4 bits, not encrypted), the slot's
// channel count (the game opens a stereo voice for a stereo song; a mono file there is not
// tried, so it is refused: a mono WAV is converted to stereo instead), a usual rate, and every
// block present. `why` says what is wrong.
bool PlayableAdx(const AdxInfo& a, uint64_t file_size, uint32_t slot_channels, std::string& why) {
    if (!a.ok) {
        why = "not an ADX file";
    } else if (a.encoding != 3 || a.block != kBlockBytes || a.bits != 4) {
        why = fmt::format("a kind of ADX the game's own songs are not (encoding {}, block {}, {} bits)",
                          a.encoding, a.block, a.bits);
    } else if (a.flags != 0) {
        why = "an encrypted ADX file";
    } else if (a.version != 3 && a.version != 4) {
        why = fmt::format("ADX header version {} (3 and 4 are read)", a.version);
    } else if (a.channels != slot_channels) {
        why = fmt::format("{} channel(s) where the game's song has {} (a WAV is converted to fit)", a.channels,
                          slot_channels);
    } else if (a.rate < 8000 || a.rate > 96000) {
        why = fmt::format("a rate of {} Hz", a.rate);
    } else if (a.samples == 0) {
        why = "no audio in it";
    } else if (a.data_offset + AdxBlockBytes(a) > file_size) {
        why = "cut short (fewer blocks than its header says)";
    } else {
        return true;
    }
    return false;
}

// A version 4 header with "(c)CRI" at its end; `data_offset` is where the first block goes.
std::vector<uint8_t> AdxHeader(uint32_t ch, uint32_t rate, uint32_t samples, uint32_t cutoff, bool loop,
                               uint32_t loop_start, uint32_t loop_end) {
    const uint32_t hist = 4 * std::max<uint32_t>(ch, 2);
    std::vector<uint8_t> body(4 + hist, 0);   // from 0x14: four zero bytes, then the history words
    uint32_t data_offset;
    if (!loop) {
        body.insert(body.end(), 2, 0);
        data_offset = 0x14 + uint32_t(body.size()) + 6;
    } else {
        const uint32_t before = (loop_start / kBlockSamples) * kBlockBytes * ch;
        data_offset = LoopDataOffset(ch, loop_start);
        const uint32_t start_byte = data_offset + before;
        const uint32_t end_byte =
            data_offset + ((loop_end + kBlockSamples - 1) / kBlockSamples) * kBlockBytes * ch;
        PutBe16(body, 0);   // alignment samples
        PutBe16(body, 1);   // loop count
        PutBe32(body, 1);   // loop type
        PutBe32(body, loop_start);
        PutBe32(body, start_byte);
        PutBe32(body, loop_end);
        PutBe32(body, end_byte);
        body.resize(data_offset - 6 - 0x14, 0);
    }
    std::vector<uint8_t> out;
    out.reserve(data_offset);
    PutBe16(out, 0x8000);
    PutBe16(out, data_offset - 4);
    out.push_back(3);                       // encoding: standard ADX
    out.push_back(uint8_t(kBlockBytes));
    out.push_back(4);                       // bits per sample
    out.push_back(uint8_t(ch));
    PutBe32(out, rate);
    PutBe32(out, samples);
    PutBe16(out, cutoff);
    out.push_back(4);                       // version
    out.push_back(0);                       // flags: not encrypted
    out.insert(out.end(), body.begin(), body.end());
    for (char c : std::string_view("(c)CRI")) out.push_back(uint8_t(c));
    return out;
}

// What CRI's encoder puts after the last block: a block with scale 0x8001 whose second word is
// the number of bytes after it; a looping file is padded to a whole 2048 bytes as the game's are.
void AppendAdxEnd(std::vector<uint8_t>& f, bool pad_to_sector) {
    size_t tail = kBlockBytes;
    if (pad_to_sector) {
        const size_t pad = (2048 - f.size() % 2048) % 2048;
        tail = pad >= kBlockBytes ? pad : pad + 2048;
    }
    PutBe16(f, 0x8001);
    PutBe16(f, uint32_t(tail - 4));
    f.insert(f.end(), tail - 4, 0);
}

void Coefficients(uint32_t cutoff, uint32_t rate, int& c1, int& c2) {
    const double a = std::sqrt(2.0) - std::cos(2.0 * 3.14159265358979323846 * cutoff / rate);
    const double b = std::sqrt(2.0) - 1.0;
    const double c = (a - std::sqrt((a + b) * (a - b))) / b;
    c1 = static_cast<int>(std::floor(c * 2.0 * 4096.0));
    c2 = static_cast<int>(std::floor(-(c * c) * 4096.0));
}

// The encoder: per block, the scale is estimated from the prediction error, then a few scales
// around it are tried with the decoder's own arithmetic (it predicts from what it decoded, not
// from the source) and the one with the smallest error is kept. Decoding is
//   sample = nibble * (stored_scale + 1) + ((c1 * prev1 + c2 * prev2) >> 12), clamped to 16 bits.
std::vector<uint8_t> EncodeAdx(const std::vector<int16_t>& pcm, uint32_t ch, uint32_t rate, bool loop,
                               uint32_t loop_start, uint32_t loop_end) {
    const uint32_t frames = uint32_t(pcm.size() / ch);
    std::vector<uint8_t> out = AdxHeader(ch, rate, frames, kCutoff, loop, loop_start, loop_end);
    int c1 = 0, c2 = 0;
    Coefficients(kCutoff, rate, c1, c2);
    const uint32_t blocks = (frames + kBlockSamples - 1) / kBlockSamples;
    out.reserve(out.size() + size_t(blocks) * kBlockBytes * ch + 4096);
    std::vector<int> h1(ch, 0), h2(ch, 0);
    int x[kBlockSamples];
    int nib[kBlockSamples], best_nib[kBlockSamples];
    for (uint32_t b = 0; b < blocks; ++b) {
        for (uint32_t c = 0; c < ch; ++c) {
            for (uint32_t i = 0; i < kBlockSamples; ++i) {
                const size_t f = size_t(b) * kBlockSamples + i;
                x[i] = f < frames ? pcm[f * ch + c] : 0;
            }
            // The estimate: the error of the prediction made from the source itself.
            int64_t p1 = h1[c], p2 = h2[c];
            int64_t max_d = 0, min_d = 0;
            for (uint32_t i = 0; i < kBlockSamples; ++i) {
                const int64_t pred = (c1 * p1 + c2 * p2) >> 12;
                const int64_t d = x[i] - pred;
                max_d = std::max(max_d, d);
                min_d = std::min(min_d, d);
                p2 = p1;
                p1 = x[i];
            }
            const int64_t estimate = std::max<int64_t>({(max_d + 6) / 7, (-min_d + 7) / 8, 1});
            int best_scale = 1, best_h1 = h1[c], best_h2 = h2[c];
            int64_t best_err = INT64_MAX;
            int last_tried = -1;
            for (int num : {6, 7, 8, 9, 10, 12, 14}) {
                const int scale = int(std::clamp<int64_t>(estimate * num / 8, 1, 0x8000));
                if (scale == last_tried) continue;
                last_tried = scale;
                int64_t s1 = h1[c], s2 = h2[c], err = 0;
                for (uint32_t i = 0; i < kBlockSamples && err < best_err; ++i) {
                    const int64_t pred = (c1 * s1 + c2 * s2) >> 12;
                    const int64_t r = x[i] - pred;
                    int64_t n = r >= 0 ? (r + scale / 2) / scale : -((-r + scale / 2) / scale);
                    n = std::clamp<int64_t>(n, -8, 7);
                    const int64_t s = std::clamp<int64_t>(n * scale + pred, -32768, 32767);
                    err += (x[i] - s) * (x[i] - s);
                    nib[i] = int(n);
                    s2 = s1;
                    s1 = s;
                }
                if (err < best_err) {
                    best_err = err;
                    best_scale = scale;
                    best_h1 = int(s1);
                    best_h2 = int(s2);
                    std::memcpy(best_nib, nib, sizeof(nib));
                }
            }
            h1[c] = best_h1;
            h2[c] = best_h2;
            PutBe16(out, uint32_t(best_scale - 1));
            for (uint32_t i = 0; i < kBlockSamples; i += 2) {
                out.push_back(uint8_t(((best_nib[i] & 15) << 4) | (best_nib[i + 1] & 15)));
            }
        }
    }
    AppendAdxEnd(out, loop);
    return out;
}

// The same blocks under a version 4 header that loops over the whole song.
bool LoopWholeAdx(const std::vector<uint8_t>& src, const AdxInfo& a, std::vector<uint8_t>& out) {
    AdxInfo whole = a;
    whole.loop = true;
    whole.loop_start = 0;
    whole.loop_end = a.samples;
    return RewrapAdxV4(src, whole, out);
}

// The same blocks under a version 4 header, the form of the game's own files: with the loop
// `a` describes (its start on a whole block, its header room at most kMaxDataOffset), or none.
bool RewrapAdxV4(const std::vector<uint8_t>& src, const AdxInfo& a, std::vector<uint8_t>& out) {
    const uint64_t bytes = AdxBlockBytes(a);
    if (a.samples == 0 || a.channels == 0 || a.data_offset + bytes > src.size()) return false;
    bool loop = a.loop;
    if (loop && (a.loop_start % kBlockSamples != 0 || a.loop_start >= a.loop_end || a.loop_end > a.samples ||
                 LoopDataOffset(a.channels, a.loop_start) > kMaxDataOffset)) {
        return false;
    }
    out = AdxHeader(a.channels, a.rate, a.samples, a.cutoff, loop, loop ? a.loop_start : 0, loop ? a.loop_end : 0);
    out.insert(out.end(), src.begin() + a.data_offset, src.begin() + a.data_offset + bytes);
    AppendAdxEnd(out, loop);
    return true;
}

// ---------------------------------------------------------------------------------------------
// Decoded songs: interleaved float samples, -1..1.

// Reads the chunks it needs from the file, and of the samples only the first kMaxSeconds.
bool DecodeWav(const fs::path& path, Pcm& out, std::string& why) {
    std::ifstream in(path, std::ios::binary);
    std::error_code ec;
    const uint64_t file_size = fs::file_size(path, ec);
    uint8_t riff[12] = {};
    if (!in || ec || !in.read(reinterpret_cast<char*>(riff), 12) || std::memcmp(riff, "RIFF", 4) != 0 ||
        std::memcmp(riff + 8, "WAVE", 4) != 0) {
        why = "not a RIFF WAVE file";
        return false;
    }
    uint32_t format = 0, channels = 0, rate = 0, bits = 0, align = 0;
    uint64_t data_at = 0, data_size = 0;
    bool have_data = false;
    uint64_t p = 12;
    while (p + 8 <= file_size) {
        uint8_t head[8];
        in.clear();
        in.seekg(static_cast<std::streamoff>(p));
        if (!in.read(reinterpret_cast<char*>(head), 8)) break;
        const uint32_t size = Le32(head + 4);
        const uint64_t body = p + 8;
        const uint64_t avail = std::min<uint64_t>(size, file_size - body);
        std::vector<uint8_t> small;
        const bool is_fmt = std::memcmp(head, "fmt ", 4) == 0;
        const bool is_smpl = std::memcmp(head, "smpl", 4) == 0;
        if ((is_fmt || is_smpl) && avail <= 4096) {
            small.resize(size_t(avail));
            in.read(reinterpret_cast<char*>(small.data()), static_cast<std::streamsize>(small.size()));
        }
        if (is_fmt && small.size() >= 16) {
            format = Le16(small.data());
            channels = Le16(small.data() + 2);
            rate = Le32(small.data() + 4);
            align = Le16(small.data() + 12);
            bits = Le16(small.data() + 14);
            if (format == 0xFFFE && small.size() >= 26) format = Le16(small.data() + 24);   // the sub-format
        } else if (std::memcmp(head, "data", 4) == 0) {
            have_data = true;
            data_at = body;
            data_size = avail;   // a writer that left the size open still gives the rest of the file
        } else if (is_smpl && small.size() >= 36 + 24) {
            if (Le32(small.data() + 28) > 0) {
                out.has_loop = true;
                out.loop_start = Le32(small.data() + 36 + 8);
                out.loop_end = uint64_t(Le32(small.data() + 36 + 12)) + 1;   // stored inclusive
            }
        }
        if (size > file_size) break;
        p = body + size + (size & 1);
    }
    if (!have_data || channels == 0 || channels > 32 || rate == 0) {
        why = "no fmt or data chunk";
        return false;
    }
    const bool is_float = format == 3 && (bits == 32 || bits == 64);
    const bool is_int = format == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32);
    if (!is_float && !is_int) {
        why = fmt::format("sample format {} with {} bits is not read (PCM 8/16/24/32 bit or float are)", format, bits);
        return false;
    }
    const uint32_t bytes = bits / 8;
    if (align < bytes * channels) align = bytes * channels;
    size_t frames = size_t(data_size / align);
    const size_t max_frames = size_t(kMaxSeconds * rate);
    if (frames > max_frames) {
        frames = max_frames;
        out.cut = true;
    }
    out.rate = rate;
    out.channels = std::min<uint32_t>(channels, 2);   // the first two are all the mix uses
    out.samples.resize(frames * out.channels);
    in.clear();
    in.seekg(static_cast<std::streamoff>(data_at));
    // Read a piece at a time, so a file with many channels is never held whole.
    constexpr size_t kPieceFrames = 65536;
    std::vector<uint8_t> raw;
    size_t piece_at = 0;
    for (size_t f = 0; f < frames; ++f) {
        if (f == 0 || f == piece_at + kPieceFrames) {
            piece_at = f;
            raw.resize(std::min(kPieceFrames, frames - f) * align);
            in.read(reinterpret_cast<char*>(raw.data()), static_cast<std::streamsize>(raw.size()));
            if (static_cast<size_t>(in.gcount()) != raw.size()) {
                why = "the file could not be read to its end";
                return false;
            }
        }
        const uint8_t* data = raw.data() + (f - piece_at) * align;
        for (uint32_t c = 0; c < out.channels; ++c) {
            const uint8_t* s = data + c * bytes;
            float v = 0.0f;
            if (is_float) {
                if (bits == 32) {
                    std::memcpy(&v, s, 4);
                } else {
                    double dv;
                    std::memcpy(&dv, s, 8);
                    v = float(dv);
                }
                if (!std::isfinite(v)) v = 0.0f;
            } else if (bits == 8) {
                v = (int(s[0]) - 128) / 128.0f;
            } else if (bits == 16) {
                v = int16_t(Le16(s)) / 32768.0f;
            } else if (bits == 24) {
                const int32_t i = int32_t((uint32_t(s[0]) << 8) | (uint32_t(s[1]) << 16) | (uint32_t(s[2]) << 24));
                v = float(i / 2147483648.0);
            } else {
                v = float(int32_t(Le32(s)) / 2147483648.0);
            }
            out.samples[f * out.channels + c] = v;
        }
    }
    return true;
}

#if DT_MUSIC_MP3
// MP3 through the FFmpeg the SDK already builds for the game's own sound (libavcodec with the
// MP3 decoder and the MPEG audio parser; no libavformat, so the ID3 tags are stepped over here).
bool DecodeMp3(const std::vector<uint8_t>& file, Pcm& out, std::string& why) {
    size_t pos = 0, end = file.size();
    if (end >= 10 && std::memcmp(file.data(), "ID3", 3) == 0) {
        const size_t size = (size_t(file[6] & 0x7f) << 21) | (size_t(file[7] & 0x7f) << 14) |
                            (size_t(file[8] & 0x7f) << 7) | size_t(file[9] & 0x7f);
        pos = 10 + size + ((file[5] & 0x10) ? 10 : 0);
    }
    if (end >= pos + 128 && std::memcmp(file.data() + end - 128, "TAG", 3) == 0) end -= 128;
    if (pos >= end) {
        why = "no audio in it";
        return false;
    }
    const AVCodec* codec = avcodec_find_decoder(AV_CODEC_ID_MP3);
    if (codec == nullptr) {
        why = "this build has no MP3 decoder";
        return false;
    }
    AVCodecParserContext* parser = av_parser_init(AV_CODEC_ID_MP3);
    AVCodecContext* ctx = avcodec_alloc_context3(codec);
    AVPacket* pkt = av_packet_alloc();
    AVFrame* frame = av_frame_alloc();
    bool ok = parser && ctx && pkt && frame && avcodec_open2(ctx, codec, nullptr) >= 0;
    std::vector<uint8_t> buf(end - pos + AV_INPUT_BUFFER_PADDING_SIZE, 0);
    std::memcpy(buf.data(), file.data() + pos, end - pos);
    auto drain = [&]() {
        while (true) {
            const int r = avcodec_receive_frame(ctx, frame);
            if (r < 0) return;   // EAGAIN, EOF or a bad frame: carry on with the next packet
            const int ch = frame->channels;
            int n = frame->nb_samples;
            if (ch <= 0 || ch > 8 || frame->sample_rate <= 0 || n <= 0) {   // nothing usable in it
                av_frame_unref(frame);
                continue;
            }
            if (out.channels == 0) {
                out.channels = uint32_t(ch);
                out.rate = uint32_t(frame->sample_rate);
            }
            const size_t max_frames = size_t(kMaxSeconds * out.rate);   // the same cut as a WAV's
            if (uint32_t(ch) == out.channels && uint32_t(frame->sample_rate) == out.rate &&
                out.frames() < max_frames) {
                if (out.frames() + size_t(n) > max_frames) {
                    n = int(max_frames - out.frames());
                    out.cut = true;
                }
                const size_t at = out.samples.size();
                out.samples.resize(at + size_t(n) * ch);
                float* dst = out.samples.data() + at;
                for (int i = 0; i < n; ++i) {
                    for (int c = 0; c < ch; ++c) {
                        float v = 0.0f;
                        switch (frame->format) {
                            case AV_SAMPLE_FMT_FLTP: v = reinterpret_cast<float*>(frame->extended_data[c])[i]; break;
                            case AV_SAMPLE_FMT_FLT: v = reinterpret_cast<float*>(frame->data[0])[i * ch + c]; break;
                            case AV_SAMPLE_FMT_S16P: v = reinterpret_cast<int16_t*>(frame->extended_data[c])[i] / 32768.0f; break;
                            case AV_SAMPLE_FMT_S16: v = reinterpret_cast<int16_t*>(frame->data[0])[i * ch + c] / 32768.0f; break;
                            case AV_SAMPLE_FMT_S32P: v = float(reinterpret_cast<int32_t*>(frame->extended_data[c])[i] / 2147483648.0); break;
                            default: break;
                        }
                        dst[size_t(i) * ch + c] = std::isfinite(v) ? v : 0.0f;
                    }
                }
            } else if (out.frames() >= max_frames) {
                out.cut = true;
            }
            av_frame_unref(frame);
        }
    };
    const size_t total = end - pos;
    size_t at = 0;
    while (ok && at < total && !out.cut) {
        uint8_t* data = nullptr;
        int size = 0;
        const int chunk = int(std::min<size_t>(total - at, 1 << 20));
        const int used = av_parser_parse2(parser, ctx, &data, &size, buf.data() + at, chunk, AV_NOPTS_VALUE,
                                          AV_NOPTS_VALUE, 0);
        if (used < 0) break;
        at += size_t(used);
        if (size > 0) {
            pkt->data = data;
            pkt->size = size;
            if (avcodec_send_packet(ctx, pkt) >= 0) drain();
        } else if (used == 0) {
            break;
        }
    }
    if (ok) {
        uint8_t* data = nullptr;
        int size = 0;
        av_parser_parse2(parser, ctx, &data, &size, nullptr, 0, AV_NOPTS_VALUE, AV_NOPTS_VALUE, 0);
        if (size > 0) {
            pkt->data = data;
            pkt->size = size;
            if (avcodec_send_packet(ctx, pkt) >= 0) drain();
        }
        if (avcodec_send_packet(ctx, nullptr) >= 0) drain();
    }
    av_frame_free(&frame);
    av_packet_free(&pkt);
    avcodec_free_context(&ctx);
    if (parser) av_parser_close(parser);
    if (out.channels == 0 || out.samples.empty()) {
        why = "no MP3 audio could be decoded from it";
        return false;
    }
    return true;
}
#endif

// To the game file's rate and channel count, levelled, as 16-bit samples. The loop (frames, end
// exclusive) comes back in the new rate, its start moved onto a 32-sample block as ADX needs (a
// few samples of silence are put in front for that), and the song is cut at its end. The
// source's samples are released as soon as they have been used (`in` is left empty).
std::vector<int16_t> PrepareSamples(Pcm& in, uint32_t rate, uint32_t channels, bool loop, uint32_t& loop_start,
                                    uint32_t& loop_end, bool& own_loop, double& gain_db) {
    own_loop = false;
    // Channels first, at the source rate.
    const size_t frames_in = in.frames();
    std::vector<float> mixed(frames_in * channels);
    for (size_t f = 0; f < frames_in; ++f) {
        const float* s = in.samples.data() + f * in.channels;
        const float l = s[0];
        const float r = in.channels > 1 ? s[1] : s[0];
        if (channels == 1) {
            mixed[f] = 0.5f * (l + r);
        } else {
            mixed[f * channels] = l;
            mixed[f * channels + 1] = r;
            for (uint32_t c = 2; c < channels; ++c) mixed[f * channels + c] = 0.5f * (l + r);
        }
    }
    const uint32_t in_rate = in.rate;
    in.samples.clear();
    in.samples.shrink_to_fit();
    // Resampled (linear; enough for 48,000 -> 44,100).
    std::vector<float> res;
    size_t frames = frames_in;
    double ratio = 1.0;
    if (in_rate != rate && frames_in > 1) {
        ratio = double(rate) / in_rate;
        frames = size_t(std::floor((frames_in - 1) * ratio)) + 1;
        res.resize(frames * channels);
        for (size_t t = 0; t < frames; ++t) {
            const double pos = t / ratio;
            const size_t i = std::min(size_t(pos), frames_in - 2);
            const float frac = float(pos - double(i));
            for (uint32_t c = 0; c < channels; ++c) {
                const float a = mixed[i * channels + c];
                const float b = mixed[(i + 1) * channels + c];
                res[t * channels + c] = a + (b - a) * frac;
            }
        }
        mixed.clear();
        mixed.shrink_to_fit();
    } else {
        res = std::move(mixed);
    }
    // The loop: the file's own if it has a usable one, else the whole song.
    uint64_t ls = 0, le = frames;
    if (loop && in.has_loop) {
        const uint64_t s = uint64_t(std::llround(double(in.loop_start) * ratio));
        const uint64_t e = uint64_t(std::llround(double(in.loop_end) * ratio));
        if (s < e && e <= frames && e - s >= kBlockSamples) {
            ls = s;
            le = e;
            own_loop = true;
        }
    }
    // Silence in front: the loop's start onto a whole block, then whole blocks more until the
    // audio starts at or before kMaxDataOffset (LoopDataOffset), as in all of the game's files.
    size_t pad = 0;
    if (loop) {
        pad = size_t((kBlockSamples - ls % kBlockSamples) % kBlockSamples);
        while (LoopDataOffset(channels, uint32_t(ls + pad)) > kMaxDataOffset) pad += kBlockSamples;
    }
    const size_t used = loop ? size_t(le) : frames;
    // Levelled over what is played: to kLevelTargetDb, never more than kMaxGainDb up, the peak
    // under kPeakCeilingDb. Near silence (kSilenceDb) is left as it is, so a quiet file used
    // to mute a song does not become loud hiss.
    double sum = 0.0, peak = 0.0;
    for (size_t i = 0; i < used * channels; ++i) {
        sum += double(res[i]) * res[i];
        peak = std::max(peak, double(std::fabs(res[i])));
    }
    double gain = 1.0;
    const double rms = used ? std::sqrt(sum / double(used * channels)) : 0.0;
    if (rms > std::pow(10.0, kSilenceDb / 20.0) && peak > 0.0) {
        gain = std::pow(10.0, kLevelTargetDb / 20.0) / rms;
        gain = std::min(gain, std::pow(10.0, kMaxGainDb / 20.0));
        gain = std::min(gain, std::pow(10.0, kPeakCeilingDb / 20.0) / peak);
    }
    gain_db = 20.0 * std::log10(gain);
    std::vector<int16_t> out((pad + used) * channels, 0);
    for (size_t i = 0; i < used * channels; ++i) {
        const double v = std::clamp(double(res[i]) * gain * 32768.0, -32768.0, 32767.0);
        out[pad * channels + i] = int16_t(std::lround(v));
    }
    loop_start = uint32_t(ls + pad);
    loop_end = uint32_t(le + pad);
    return out;
}

// ---------------------------------------------------------------------------------------------

struct Song {
    fs::path path;
    std::string name;   // as the player wrote it, for the log
    std::string key;    // NameKey of the stem
    std::string ext;    // lower case, with the dot
};

fs::path CachePath(const Song& song, std::string_view what) {
    std::error_code ec;
    const auto size = fs::file_size(song.path, ec);
    const auto time = fs::last_write_time(song.path, ec).time_since_epoch().count();
    const std::string key = fmt::format("v{}|{}|{}|{}|{}", kConverterVersion, rex::path_to_utf8(song.path), size,
                                        static_cast<long long>(time), what);
    std::string stem;
    for (char c : song.key) stem.push_back((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' ? c : '_');
    if (stem.size() > 40) stem.resize(40);
    return g_cache_dir / fmt::format("{}-{:016x}.adx", stem, Fnv1a(key));
}

// The cache may be written to (false when it is the music folder itself; ApplyNow decides).
bool g_cache_usable = true;

// A cached file is used only if it is whole and of the kind this code writes; anything else
// (a write cut short, a file put there by hand) is removed and made again.
bool CacheFileGood(const fs::path& path, uint32_t channels) {
    std::error_code ec;
    if (!fs::is_regular_file(path, ec)) return false;
    std::vector<uint8_t> head;
    const uint64_t size = fs::file_size(path, ec);
    std::string why;
    if (!ec && ReadFile(path, head, 0x1000) && PlayableAdx(ParseAdx(head), size, channels, why)) return true;
    REXLOG_WARN("music: {} in the cache is damaged ({}); it is made again", rex::path_to_utf8(path.filename()),
                why.empty() ? "unreadable" : why);
    fs::remove(path, ec);
    return false;
}

// The file the game is to read for `song` in a slot shaped like `orig`, made if need be. False,
// with the reason in `why`, when this song cannot be used.
bool Prepare(const Song& song, const AdxInfo& orig, fs::path& out, std::string& how, std::string& why) {
    const auto t0 = std::chrono::steady_clock::now();
    const auto ms = [&t0] {
        return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    };
    const uint32_t channels = orig.channels ? orig.channels : 2;
    const uint32_t rate = orig.rate ? orig.rate : 44100;
    std::error_code ec;
    if (song.ext == ".adx") {
        std::vector<uint8_t> head;
        const uint64_t size = fs::file_size(song.path, ec);
        if (ec || !ReadFile(song.path, head, 0x1000)) {
            why = "it could not be read";
            return false;
        }
        const AdxInfo a = ParseAdx(head);
        if (!PlayableAdx(a, size, channels, why)) return false;
        if (a.rate != rate) {
            REXLOG_WARN("music: {} is at {} Hz where the game's file is at {} Hz; used as it is", song.name, a.rate,
                        rate);
        }
        if (!orig.loop || a.loop) {
            out = song.path;
            how = a.loop ? "ADX, as it is, with its own loop" : "ADX, as it is";
            return true;
        }
        if (!g_cache_usable) {
            out = song.path;
            how = "ADX, as it is; it has NO LOOP and cannot be given one while the cache is the music folder, so "
                  "it plays once";
            return true;
        }
        out = CachePath(song, "loop-whole");
        if (CacheFileGood(out, channels)) {
            how = "ADX given a loop over the whole song (from the cache)";
            return true;
        }
        std::vector<uint8_t> whole, looped;
        if (!ReadFile(song.path, whole) || !LoopWholeAdx(whole, a, looped) || !WriteFileAtomically(out, looped)) {
            REXLOG_WARN("music: {} could not be given a loop; it is used as it is and plays once", song.name);
            out = song.path;
            how = "ADX, as it is, no loop";
            return true;
        }
        how = fmt::format("ADX given a loop over the whole song ({} ms)", ms());
        return true;
    }

    if (!g_cache_usable) {
        why = "songs are converted into the cache, and cache_path in daytona.ini makes the cache the music folder";
        return false;
    }
    out = CachePath(song, fmt::format("ch{}|rate{}|loop{}|level{}", channels, rate, orig.loop ? 1 : 0, kLevelTargetDb));
    if (CacheFileGood(out, channels)) {
        how = "already converted, from the cache";
        return true;
    }
    Pcm pcm;
    bool decoded = false;
    if (song.ext == ".wav") decoded = DecodeWav(song.path, pcm, why);
#if DT_MUSIC_MP3
    if (song.ext == ".mp3") {
        // Ten minutes of MP3 at its highest rate is under 25 MB; the rest is not decoded anyway.
        std::vector<uint8_t> file;
        if (!ReadFile(song.path, file, size_t(64) << 20)) {
            why = "it could not be read";
            return false;
        }
        decoded = DecodeMp3(file, pcm, why);
    }
#endif
    if (!decoded) return false;
    if (pcm.rate == 0 || pcm.frames() < size_t(kMinSeconds * pcm.rate)) {
        why = fmt::format("shorter than {:.0f} second", kMinSeconds);
        return false;
    }
    uint32_t loop_start = 0, loop_end = 0;
    double gain_db = 0.0;
    bool own_loop = false;
    const double seconds = double(pcm.frames()) / pcm.rate;
    const bool cut = pcm.cut;
    std::vector<int16_t> samples =
        PrepareSamples(pcm, rate, channels, orig.loop, loop_start, loop_end, own_loop, gain_db);
    const std::vector<uint8_t> adx = EncodeAdx(samples, channels, rate, orig.loop, loop_start, loop_end);
    if (!WriteFileAtomically(out, adx)) {
        why = fmt::format("it was converted but could not be written to {}", rex::path_to_utf8(out.parent_path()));
        return false;
    }
    std::string loop_text = "plays once, as the game's own does";
    if (orig.loop) {
        loop_text = own_loop ? fmt::format("loops {:.2f} s to {:.2f} s (the file's own loop)",
                                           double(loop_start) / rate, double(loop_end) / rate)
                             : std::string("loops over the whole song");
    }
    how = fmt::format("converted in {} ms: {:.1f} s{}, level {:+.1f} dB, {}", ms(), seconds,
                      cut ? fmt::format(" (cut to the first {:.0f} minutes)", kMaxSeconds / 60) : std::string(),
                      gain_db, loop_text);
    return true;
}

}  // namespace detail

using namespace detail;

void SetFolders(const std::filesystem::path& music_dir, const std::filesystem::path& cache_dir) {
    g_music_dir = music_dir;
    g_cache_dir = cache_dir;
}
std::filesystem::path MusicFolder() { return g_music_dir; }
std::filesystem::path CacheFolder() { return g_cache_dir; }

namespace {

void ApplyNow(rex::filesystem::VirtualFileSystem* vfs) {
    std::error_code ec;
    if (vfs == nullptr || g_music_dir.empty() || !fs::is_directory(g_music_dir, ec)) return;
    const auto t0 = std::chrono::steady_clock::now();
    const std::string folder = rex::path_to_utf8(g_music_dir);

    // The songs in the folder (not its sub-folders).
    std::vector<Song> songs;
    std::vector<std::string> not_read;
    for (const auto& item : fs::directory_iterator(g_music_dir, ec)) {
        if (!item.is_regular_file(ec)) continue;
        const std::string ext = LowerAscii(PathText(item.path().extension()));
        Song song{item.path(), PathText(item.path().filename()), NameKey(PathText(item.path().stem())), ext};
        if (ReadableRank(ext) >= 0) {
            songs.push_back(std::move(song));
        } else if (std::find(std::begin(kNotRead), std::end(kNotRead), ext) != std::end(kNotRead)) {
            not_read.push_back(song.name);
        }
    }
    // Whose songs the three courses play ([Audio] course_songs, dt_music_sets.cpp).
    const Library library = ReadLibrary(g_music_dir);
    std::string why_auto;
    const std::string choice = UsableChoice(library, REXCVAR_GET(course_songs), &why_auto);
    if (!why_auto.empty()) {
        REXLOG_WARN("music: course_songs = {} is taken as auto, the songs in the music folder: {}",
                    REXCVAR_GET(course_songs), why_auto);
    }
    std::vector<Song> from_set;
    if (choice != kAuto) {
        // A copy an import once put in the music folder gives way (and stays where it is).
        for (size_t i = 0; i < kCourses; ++i) {
            if (library.folder[i].copy_of.empty()) continue;
            std::erase_if(songs, [&](const Song& s) { return s.key == kCourseList[i].place && s.ext == ".adx"; });
            REXLOG_WARN("music: {}.adx in the music folder is a copy of the imported song (from {}); course_songs = {} "
                        "goes before it",
                        kCourseList[i].place, library.folder[i].copy_of, choice);
        }
        if (const ImportedSet* set = library.Find(choice); set != nullptr) {
            for (size_t i = 0; i < kCourses; ++i) {
                if (set->course[i].empty()) continue;
                const fs::path file = g_music_dir / "imported" / set->id / rex::to_path(set->course[i]);
                from_set.push_back(Song{file, set->id + "/" + set->course[i], kCourseList[i].place,
                                        LowerAscii(PathText(file.extension()))});
            }
        }
    }
    if (songs.empty() && not_read.empty() && from_set.empty()) return;   // nothing: the game as it is
    if (!REXCVAR_GET(custom_music)) {
        REXLOG_WARN("music: custom_music = false, so the songs in {} are not played", folder);
        return;
    }
#if DT_MUSIC_MP3
    constexpr std::string_view kReadableText = ".adx, .wav or .mp3";
#else
    constexpr std::string_view kReadableText = ".adx or .wav";
#endif
    for (const std::string& name : not_read) {
        REXLOG_WARN("music: {} is not used: this kind of file is not read yet (use {})", name, kReadableText);
    }
    if (songs.empty() && from_set.empty()) return;

    // The game's songs: every .adx in its sound folder, by name.
    rex::filesystem::Entry* dir = vfs->ResolvePath("game:\\media\\rom\\sound\\adx");
    if (dir == nullptr) {
        REXLOG_WARN("music: the game's music folder (media\\rom\\sound\\adx) was not found; the songs in {} are not played",
                    folder);
        return;
    }
    std::map<std::string, rex::filesystem::Entry*> slots;   // lower-case name without .adx
    for (const auto& child : dir->children()) {
        const std::string name = LowerAscii(child->name());
        if (name.size() > 4 && name.ends_with(".adx")) slots[name.substr(0, name.size() - 4)] = child.get();
    }

    // The cache must not be the music folder ([Storage] cache_path = . makes cache/music the
    // music folder): then nothing is converted or cleaned up, and ready-made ADX files still play.
    g_cache_usable = true;
    {
        std::error_code same_ec;
        if (fs::exists(g_cache_dir, same_ec) && fs::equivalent(g_music_dir, g_cache_dir, same_ec) && !same_ec) {
            g_cache_usable = false;
            REXLOG_WARN("music: the cache folder is the music folder itself (cache_path in daytona.ini), so only "
                        "ready-made .adx files are used; give cache_path another folder to have songs converted");
        }
    }

    // Which song goes where: an exact name (rank 0) before a friendly one (rank 1), and both, which
    // are the player's own, before the chosen imported set's (rank 2); with two files
    // of one name, the readable kind listed first in kReadable. Each slot keeps its candidates in
    // that order, and the next is tried when one cannot be used.
    struct Pick {
        const Song* song = nullptr;
        int rank = 0;
    };
    std::map<std::string, std::vector<Pick>> picks;
    const auto offer = [&picks](const std::string& slot, const Song& song, int rank) {
        picks[slot].push_back(Pick{&song, rank});
    };
    std::vector<std::string> unknown;
    for (const Song& song : songs) {
        if (slots.count(song.key) != 0) {
            offer(song.key, song, 0);
            continue;
        }
        bool known = false;
        for (const Friendly& f : kFriendly) {
            if (song.key != f.name) continue;
            for (std::string_view set : kSets) {
                const std::string slot = std::string(set) + std::string(f.slot);
                if (slots.count(slot) != 0) {
                    offer(slot, song, 1);
                    known = true;
                }
            }
        }
        if (!known) unknown.push_back(song.name);
    }
    for (const Song& song : from_set) {
        for (std::string_view set : kSets) {
            const std::string slot = std::string(set) + SlotOf(song.key);
            if (slots.count(slot) != 0) offer(slot, song, 2);
        }
    }
    for (const std::string& name : unknown) {
        REXLOG_WARN("music: {} is not used: its name is not one of the game's songs (beginner, advanced, expert, "
                    "extra, course_select, name_entry, ... or a file name from the game's media\\rom\\sound\\adx)",
                    name);
    }

    int replaced = 0;
    std::set<std::string> kept;   // cache file names in use
    for (auto& [slot, candidates] : picks) {
        std::stable_sort(candidates.begin(), candidates.end(), [](const Pick& a, const Pick& b) {
            if (a.rank != b.rank) return a.rank < b.rank;
            return ReadableRank(a.song->ext) < ReadableRank(b.song->ext);
        });
        for (size_t i = 1; i < candidates.size(); ++i) {
            if (candidates[i].rank == candidates[0].rank) {
                REXLOG_WARN("music: {} and {} are both for {}.adx; {} is tried first", candidates[0].song->name,
                            candidates[i].song->name, slot, candidates[0].song->name);
            }
        }
        auto* entry = dynamic_cast<HostPathEntry*>(slots[slot]);
        if (entry == nullptr) {
            REXLOG_WARN("music: {} is not used: custom music needs the game unpacked in a folder",
                        candidates[0].song->name);
            continue;
        }
        std::vector<uint8_t> head;
        const fs::path own =
            entry->original_host_path().empty() ? entry->host_path() : entry->original_host_path();
        AdxInfo orig;
        if (ReadFile(own, head, 0x1000)) orig = ParseAdx(head);
        if (!orig.ok) {
            orig = AdxInfo{};
            orig.channels = 2;
            orig.rate = 44100;
        }
        // One song at a time: whatever goes wrong with one (even running out of memory) costs that
        // song only, and the next candidate for the slot is tried.
        bool done = false;
        for (size_t i = 0; i < candidates.size() && !done; ++i) {
            const Song& song = *candidates[i].song;
            const char* next = i + 1 < candidates.size() ? "the next file for it is tried" : "the game's own song plays";
            fs::path file;
            std::string how, why;
            bool ok = false;
            try {
                ok = Prepare(song, orig, file, how, why);
            } catch (const std::exception& e) {
                why = fmt::format("stopped: {}", e.what());
            }
            if (!ok) {
                REXLOG_WARN("music: {} is not used for {}.adx ({}); {}", song.name, slot, why, next);
                continue;
            }
            if (!entry->RedirectToHostFile(file)) {
                REXLOG_WARN("music: {} could not be put in place of {}.adx; {}", song.name, slot, next);
                continue;
            }
            if (g_cache_usable && file.parent_path() == g_cache_dir) kept.insert(rex::path_to_utf8(file.filename()));
            ++replaced;
            done = true;
            REXLOG_WARN("music: {}.adx <- {} ({})", slot, song.name, how);
        }
    }

    // Converted songs that no song in the folder needs any more: only files with the names this
    // code gives them (<name>-<16 hex digits>.adx, and .adx.tmp left by a start cut short), never
    // anything else, and never when the cache is the music folder.
    if (g_cache_usable && fs::is_directory(g_cache_dir, ec)) {
        const auto ours = [](const std::string& name) {
            std::string_view n(name);
            if (n.ends_with(".tmp")) n.remove_suffix(4);
            if (!n.ends_with(".adx")) return false;
            n.remove_suffix(4);
            const size_t dash = n.rfind('-');
            if (dash == std::string_view::npos || n.size() - dash - 1 != 16 || dash > 40) return false;
            for (size_t i = 0; i < dash; ++i) {
                const char c = n[i];
                if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false;
            }
            for (size_t i = dash + 1; i < n.size(); ++i) {
                const char c = n[i];
                if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
            }
            return true;
        };
        for (const auto& item : fs::directory_iterator(g_cache_dir, ec)) {
            const std::string name = rex::path_to_utf8(item.path().filename());
            if (!item.is_regular_file(ec) || !ours(name) || kept.count(name) != 0) continue;
            fs::remove(item.path(), ec);
        }
    }

    const auto ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    REXLOG_WARN("music: {} of the game's music files play your songs from {} ({} ms)", replaced, folder, ms);
}

// The folder for the player's songs, with a note in it on how to use it, so that nobody has to read
// up on where it goes. Only when there is none: one that is there is the player's, whatever is or
// is not in it. (A .txt is no song, and is not looked at.)
void MakeFolder() {
    std::error_code ec;
    if (g_music_dir.empty() || fs::exists(g_music_dir, ec) || ec) return;
#if DT_MUSIC_MP3
    constexpr std::string_view kKinds = ".wav, .mp3 or .adx";
#else
    constexpr std::string_view kKinds = ".wav or .adx";
#endif
    std::string text = fmt::format(
        "YOUR OWN MUSIC\n"
        "\n"
        "Put songs in this folder ({}), named after what they replace:\n"
        "\n"
        "  beginner, advanced, expert              the three courses\n"
        "  course_select, name_entry, game_over    those screens\n"
        "  attract                                 the title's demo\n"
        "  beginner_goal, beginner_replay          and the same for the other courses\n"
        "\n"
        "For example: beginner{}. They play from the next start of the game, which\n"
        "converts each one once. The game's own files are never changed.\n"
        "\n"
        "You own Daytona USA on the Dreamcast or the Saturn? The game can take the music\n"
        "from an image of your disc: F4 (Start+Back on a pad), Sound, \"Music from another\n"
        "version\".\n"
        "\n"
        "More: https://github.com/springah/daytona_recomp/blob/main/docs/MUSIC.md\n"
        "\n"
        "You can delete this file. The folder is made again only when it is gone.\n",
        kKinds, ".wav");
#if defined(_WIN32)
    for (size_t at = 0; (at = text.find('\n', at)) != std::string::npos; at += 2) text.insert(at, 1, '\r');
#endif
    // (Nothing to say when it fails: a place that cannot be written to has no songs either.)
    WriteFileAtomically(g_music_dir / "HOW TO USE THIS FOLDER.txt", std::vector<uint8_t>(text.begin(), text.end()));
}

}  // namespace

void Apply(rex::filesystem::VirtualFileSystem* vfs) {
    // A song that cannot be read must never stop the game: whatever was put in place before the
    // failure stays (each is a whole, finished file), the rest is the game's own.
    try {
        MakeFolder();
        ApplyNow(vfs);
    } catch (const std::exception& e) {
        REXLOG_ERROR("music: stopped early ({}); the songs not put in place by then are the game's own", e.what());
    }
}

}  // namespace dt_music
