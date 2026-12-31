// Daytona USA -- custom soundtrack: the converter's parts (dt_music.cpp), shared with the import
// from a disc the player provides (dt_music_import.cpp). Not for anything else.
#pragma once

#include "dt_loudness.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace dt_music::detail {

// Bumped when the converter's output changes, so songs converted by an older build are made again.
constexpr int kConverterVersion = 3;
// How loud a converted song is made (LUFS, dt_loudness.h): the mean of the game's own eight race
// songs, which are at -10.7 to -13.0. The ceiling is for the samples as they are encoded: ADX puts
// about half a dB on a sharp peak, so what the game plays stays under -1 dB.
constexpr dt_loudness::Limits kLevel = {
    .target_lufs = -11.7, .max_gain_db = 12.0, .max_held_db = 6.0, .ceiling_db = -1.6, .silence_lufs = -60.0};
// A longer song is cut here, of whatever kind (memory: a song is held decoded while it is
// converted; ten minutes of 48 kHz stereo holds about 0.5 GB at the peak).
constexpr double kMaxSeconds = 10.0 * 60.0;
// A song at 88.2 kHz or more is brought down by a whole number as it is read, each new sample the
// mean of the old ones it stands for (192 kHz -> 48 kHz): held as it is it would take four times
// the memory above, and the game's songs are at 44.1 kHz anyway.
constexpr uint32_t ThinBy(uint32_t rate) { return rate >= 88200 ? rate / 44100 : 1; }
// A song is at least this long once converted.
constexpr double kMinSeconds = 1.0;

// The game's songs under names a player can guess. Each stands for the file of that name in the
// arcade set (d1_) and in the arranged set (d1a_). Which is which comes from the file names and
// the 2026-12-14 spike (beginner race and course select confirmed by recording; the rest read
// from the names). The karaoke set (d1cs_) and the name-entry tunes (d1a_bgm18 to 45) are
// reachable by their own file names only.
struct Friendly {
    std::string_view name;
    std::string_view slot;   // without the d1_ / d1a_ prefix
};
constexpr Friendly kFriendly[] = {
    {"beginner", "bgm07_beg"},          {"advanced", "bgm04_int"},
    {"expert", "bgm09_exp"},            {"extra", "bgm14_ext"},
    {"course_select", "bgm01_sel"},     {"select", "bgm01_sel"},
    {"name_entry", "bgm05_nam"},        {"game_over", "bgm02_ovr"},
    {"attract", "bgm08_adv"},           {"demo", "bgm08_adv"},
    {"online_lobby", "bgm17_mat_lp"},   {"lobby", "bgm17_mat_lp"},
    {"beginner_goal", "bgm06_beg_goal"}, {"advanced_goal", "bgm03_int_goal"},
    {"expert_goal", "bgm10_exp_goal"},   {"extra_goal", "bgm15_ext_goal"},
    {"beginner_replay", "bgm12_beg_rep"}, {"advanced_replay", "bgm11_int_rep"},
    {"expert_replay", "bgm13_exp_rep"},   {"extra_replay", "bgm16_ext_rep"},
};
constexpr std::string_view kSets[] = {"d1_", "d1a_"};

// ADX: CRI's 4-bit ADPCM, "encoding 3", 18-byte blocks of 32 samples per channel.
constexpr uint32_t kBlockBytes = 18;
constexpr uint32_t kBlockSamples = 32;
constexpr uint16_t kCutoff = 500;
// The game's own files all start their audio below this.
constexpr uint32_t kMaxDataOffset = 2048;

struct AdxInfo {
    bool ok = false;
    uint32_t data_offset = 0;
    uint32_t encoding = 0, block = 0, bits = 0, channels = 0;
    uint32_t rate = 0, samples = 0, cutoff = 0, version = 0, flags = 0;
    bool loop = false;
    uint32_t loop_start = 0, loop_end = 0;
};

// Decoded songs: interleaved float samples, -1..1.
struct Pcm {
    uint32_t rate = 0;
    uint32_t channels = 0;
    std::vector<float> samples;
    // A loop the file itself carries (WAV `smpl` chunk), in frames; end is exclusive.
    bool has_loop = false;
    uint64_t loop_start = 0, loop_end = 0;
    bool cut = false;   // longer than kMaxSeconds
    size_t frames() const { return channels ? samples.size() / channels : 0; }
};

std::string LowerAscii(std::string_view s);
// "Name Entry", "name-entry" and "NAME_ENTRY" are all name_entry.
std::string NameKey(std::string_view stem);
// The slot suffix (bgm07_beg ...) a file name in music/ stands for, or "" (dt_music_sets.cpp).
std::string SlotOf(const std::string& key);
// How good a song's kind of file is (".adx" first), or -1 for one that is not read.
int ReadableRank(std::string_view ext);
// Whether the game could play this song (`ext` as ReadableRank takes it), by reading it as the start does (dt_music.cpp):
// false with the reason in `why`. `cut`: it is longer than kMaxSeconds. Takes a second or two and much memory; may throw.
bool CheckSong(const std::filesystem::path& path, std::string_view ext, bool& cut, std::string& why);
// A path as text for a line or a comparison. Never throws: what is not valid text in it, which a
// file name can hold on every system, comes out as '?'. Not for opening the file again.
std::string PathText(const std::filesystem::path& path);
bool ReadFile(const std::filesystem::path& path, std::vector<uint8_t>& out, size_t limit = SIZE_MAX);
// Written beside the target and renamed over it: never half a file.
bool WriteFileAtomically(const std::filesystem::path& path, const std::vector<uint8_t>& data);

AdxInfo ParseAdx(const std::vector<uint8_t>& header);
uint64_t AdxBlockBytes(const AdxInfo& a);
uint32_t LoopDataOffset(uint32_t ch, uint32_t loop_start);
bool PlayableAdx(const AdxInfo& a, uint64_t file_size, uint32_t slot_channels, std::string& why);
// The prediction coefficients of an ADX file with this high-pass cutoff and rate.
void Coefficients(uint32_t cutoff, uint32_t rate, int& c1, int& c2);
std::vector<uint8_t> EncodeAdx(const std::vector<int16_t>& pcm, uint32_t ch, uint32_t rate, bool loop,
                               uint32_t loop_start, uint32_t loop_end);
// The same blocks under a version 4 header, with `a`'s loop (or none); false when it cannot.
bool RewrapAdxV4(const std::vector<uint8_t>& src, const AdxInfo& a, std::vector<uint8_t>& out);
bool LoopWholeAdx(const std::vector<uint8_t>& src, const AdxInfo& a, std::vector<uint8_t>& out);
// To `rate` / `channels`, levelled, as 16-bit samples (see dt_music.cpp); `in` is emptied.
std::vector<int16_t> PrepareSamples(Pcm& in, uint32_t rate, uint32_t channels, bool loop, uint32_t& loop_start,
                                    uint32_t& loop_end, bool& own_loop, dt_loudness::Result& level);

}  // namespace dt_music::detail
