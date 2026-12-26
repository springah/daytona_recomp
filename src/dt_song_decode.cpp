// Daytona USA -- custom soundtrack: .mp3, .ogg (Vorbis) and .flac songs, decoded for the converter
// in dt_music.cpp. The decoders are single files of other projects, unchanged, in
// thirdparty/audio_decoders (dr_mp3, dr_flac, stb_vorbis); this is all that calls them.
//
// A song is a file from anywhere, so nothing in it is taken at its word:
//   * no more than kMaxSeconds are decoded, whatever length the file states (a length is not even
//     asked for);
//   * the memory a decoder may take for itself is capped (Budget; stb_vorbis gets one block and
//     nothing else), so a header that asks for gigabytes ends in "cannot be decoded";
//   * the samples are taken in pieces, and what is kept grows with what was really decoded;
//   * how much of a file is read is bounded too, so that a huge one full of rubbish does not hold up
//     every start of the game;
//   * frames whose rate or channels differ from the first one's are left out (MP3), and a value that
//     is no number becomes silence.

#include "dt_song_decode.h"

#include <fmt/format.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <vector>

#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-variable"
#pragma GCC diagnostic ignored "-Wunused-value"
#pragma GCC diagnostic ignored "-Wsign-compare"
#endif

// Everything of theirs stays inside this file.
#define DRMP3_API static
#define DRMP3_PRIVATE static
#define DR_MP3_IMPLEMENTATION
#define DR_MP3_NO_STDIO
#include "../thirdparty/audio_decoders/dr_mp3.h"

#define DRFLAC_API static
#define DRFLAC_PRIVATE static
#define DR_FLAC_IMPLEMENTATION
#define DR_FLAC_NO_STDIO
#define DR_FLAC_NO_OGG
#include "../thirdparty/audio_decoders/dr_flac.h"

#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#define STB_VORBIS_NO_INTEGER_CONVERSION
#include "../thirdparty/audio_decoders/stb_vorbis.c"
// Short names it leaves behind.
#undef L
#undef C
#undef R

#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace dt_music::detail {

namespace fs = std::filesystem;

namespace {

constexpr size_t kPiece = 4096;                      // frames decoded at a time
constexpr size_t kMostForADecoder = 32u << 20;       // memory of its own; a real song needs under 1 MB
// The most that is read of a file; what lies beyond is not looked at.
constexpr size_t kLargestMp3 = 64u << 20;            // ten minutes at MP3's highest rate is under 25 MB
constexpr size_t kLargestOgg = 128u << 20;           // ten minutes of Vorbis at its highest is under 40 MB
constexpr uint64_t kMostOfAFlac = 1536ull << 20;     // ten minutes in stereo at 192 kHz, 24 bits, are under 700 MB
constexpr uint64_t kLongestRubbish = 24ull << 20;    // a picture in the file is stepped over; a frame is under 2.1 MB

// The dr_ libraries' own memory, counted.
struct Budget {
    size_t used = 0;
    struct Head {
        size_t size;
        size_t pad;
    };
    static void* Take(size_t size, void* self) {
        Budget* const b = static_cast<Budget*>(self);
        if (size > kMostForADecoder || b->used + size > kMostForADecoder) return nullptr;
        Head* const h = static_cast<Head*>(std::malloc(size + sizeof(Head)));
        if (h == nullptr) return nullptr;
        h->size = size;
        b->used += size;
        return h + 1;
    }
    static void Give(void* p, void* self) {
        if (p == nullptr) return;
        Head* const h = static_cast<Head*>(p) - 1;
        static_cast<Budget*>(self)->used -= h->size;
        std::free(h);
    }
    static void* Again(void* p, size_t size, void* self) {
        void* const n = Take(size, self);
        if (n != nullptr && p != nullptr) {
            std::memcpy(n, p, std::min(size, (static_cast<Head*>(p) - 1)->size));
            Give(p, self);
        }
        return n;
    }
};

bool UsualShape(uint32_t channels, uint32_t rate, std::string& why) {
    if (channels >= 1 && channels <= 8 && rate >= 8000 && rate <= 192000) return true;
    why = fmt::format("{} channel(s) at {} Hz is not read", channels, rate);
    return false;
}

// What is kept of a song: its first two channels, which is all the mix uses, its first kMaxSeconds,
// and a high rate brought down (ThinBy), all three as for a WAV.
class Kept {
public:
    Kept(Pcm& out, uint32_t channels, uint32_t rate)
        : out_(out), channels_(channels), by_(ThinBy(rate)), most_(uint64_t(kMaxSeconds * rate)) {
        out.rate = rate / by_;
        out.channels = std::min<uint32_t>(channels, 2);
    }
    void Take(const float* in, size_t frames) {
        if (seen_ + frames > most_) {
            frames = size_t(most_ - seen_);
            out_.cut = true;
        }
        seen_ += frames;
        for (size_t f = 0; f < frames; ++f) {
            for (uint32_t c = 0; c < out_.channels; ++c) {
                const float v = in[f * channels_ + c];
                sum_[c] += std::isfinite(v) ? std::clamp(v, -4.0f, 4.0f) : 0.0f;
            }
            if (++summed_ < by_) continue;
            for (uint32_t c = 0; c < out_.channels; ++c) out_.samples.push_back(by_ == 1 ? sum_[c] : sum_[c] / float(by_));
            sum_[0] = sum_[1] = 0.0f;
            summed_ = 0;
        }
    }
    // Decoded, but of no use: it counts towards the longest song all the same.
    void Pass(size_t frames) {
        seen_ += std::min<uint64_t>(frames, most_ - seen_);
        if (seen_ >= most_) out_.cut = true;
    }

private:
    Pcm& out_;
    uint32_t channels_, by_, summed_ = 0;
    uint64_t most_, seen_ = 0;
    float sum_[2] = {0.0f, 0.0f};
};

bool Decoded(const Pcm& out, const char* kind, std::string& why) {
    if (!out.samples.empty()) return true;
    why = fmt::format("no {} audio could be decoded from it", kind);
    return false;
}

}  // namespace

bool DecodeMp3(const fs::path& path, Pcm& out, std::string& why) {
    std::vector<uint8_t> file;
    if (!ReadFile(path, file, kLargestMp3)) {
        why = "it could not be read";
        return false;
    }
    Budget budget;
    const drmp3_allocation_callbacks memory{&budget, &Budget::Take, &Budget::Again, &Budget::Give};
    const auto mp3 = std::make_unique<drmp3>();   // holds a frame of samples: too much for a stack
    if (file.empty() || !drmp3_init_memory(mp3.get(), file.data(), file.size(), &memory)) {
        why = "not an MP3 file, or a damaged one";
        return false;
    }
    if (UsualShape(mp3->channels, mp3->sampleRate, why)) {
        const uint32_t channels = mp3->channels, rate = mp3->sampleRate;
        Kept kept(out, channels, rate);
        // One MP3 frame at a time, since each may have a shape of its own.
        std::vector<float> piece(size_t(DRMP3_MAX_PCM_FRAMES_PER_MP3_FRAME) * 2);
        while (!out.cut) {
            const drmp3_uint64 want = std::clamp<drmp3_uint64>(mp3->pcmFramesRemainingInMP3Frame, 1,
                                                               DRMP3_MAX_PCM_FRAMES_PER_MP3_FRAME);
            const drmp3_uint64 got = drmp3_read_pcm_frames_f32(mp3.get(), want, piece.data());
            if (got == 0) break;
            if (mp3->mp3FrameChannels == channels && mp3->mp3FrameSampleRate == rate) kept.Take(piece.data(), size_t(got));
            else kept.Pass(size_t(got));
        }
    }
    drmp3_uninit(mp3.get());
    if (out.rate == 0) return false;
    return Decoded(out, "MP3", why);
}

bool DecodeFlac(const fs::path& path, Pcm& out, std::string& why) {
    // From the file as it goes: ten minutes of FLAC can be a few hundred megabytes. A stretch of
    // kLongestRubbish without a frame in it is taken for the end: the decoder would look through
    // the rest of the file, however long, at every start of the game.
    struct Source {
        std::ifstream file;
        uint64_t since_frame = 0, all = 0;   // read
    } in;
    in.file.open(path, std::ios::binary);
    if (!in.file) {
        why = "it could not be read";
        return false;
    }
    const auto read = [](void* self, void* to, size_t bytes) -> size_t {
        Source& s = *static_cast<Source*>(self);
        if (s.since_frame > kLongestRubbish || s.all > kMostOfAFlac) return 0;
        s.file.read(static_cast<char*>(to), static_cast<std::streamsize>(bytes));
        s.since_frame += uint64_t(s.file.gcount());
        s.all += uint64_t(s.file.gcount());
        return size_t(s.file.gcount());
    };
    const auto seek = [](void* self, int offset, drflac_seek_origin origin) -> drflac_bool32 {
        std::ifstream& f = static_cast<Source*>(self)->file;
        f.clear();
        f.seekg(offset, origin == DRFLAC_SEEK_SET ? std::ios::beg : origin == DRFLAC_SEEK_CUR ? std::ios::cur : std::ios::end);
        return f.good() ? DRFLAC_TRUE : DRFLAC_FALSE;
    };
    const auto tell = [](void* self, drflac_int64* at) -> drflac_bool32 {
        const std::streamoff p = static_cast<Source*>(self)->file.tellg();
        *at = p;
        return p >= 0 ? DRFLAC_TRUE : DRFLAC_FALSE;
    };
    Budget budget;
    const drflac_allocation_callbacks memory{&budget, &Budget::Take, &Budget::Again, &Budget::Give};
    drflac* const flac = drflac_open(read, seek, tell, &in, &memory);
    if (flac == nullptr) {
        why = "not a FLAC file, or a damaged one";
        return false;
    }
    if (UsualShape(flac->channels, flac->sampleRate, why)) {
        const uint32_t channels = flac->channels;
        Kept kept(out, channels, flac->sampleRate);
        std::vector<float> piece(kPiece * channels);
        while (!out.cut) {
            const drflac_uint64 got = drflac_read_pcm_frames_f32(flac, kPiece, piece.data());
            if (got == 0) break;
            in.since_frame = 0;
            kept.Take(piece.data(), size_t(got));
        }
    }
    drflac_close(flac);
    if (out.rate == 0) return false;
    return Decoded(out, "FLAC", why);
}

bool DecodeOgg(const fs::path& path, Pcm& out, std::string& why) {
    std::vector<uint8_t> file;
    if (!ReadFile(path, file, kLargestOgg)) {
        why = "it could not be read";
        return false;
    }
    std::vector<char> own(kMostForADecoder);   // all the memory it gets
    const stb_vorbis_alloc memory{own.data(), int(own.size())};
    int error = 0;
    stb_vorbis* const ogg = file.empty() ? nullptr : stb_vorbis_open_memory(file.data(), int(file.size()), &error, &memory);
    if (ogg == nullptr) {
        why = fmt::format("not an Ogg Vorbis file, or a damaged one (reason {}; Opus in .ogg is not read)", error);
        return false;
    }
    const stb_vorbis_info info = stb_vorbis_get_info(ogg);
    if (UsualShape(uint32_t(std::max(info.channels, 0)), info.sample_rate, why)) {
        const uint32_t channels = uint32_t(info.channels);
        Kept kept(out, channels, info.sample_rate);
        std::vector<float> piece(kPiece * channels);
        while (!out.cut) {
            const int got = stb_vorbis_get_samples_float_interleaved(ogg, int(channels), piece.data(), int(piece.size()));
            if (got <= 0) break;
            kept.Take(piece.data(), size_t(got));
        }
    }
    stb_vorbis_close(ogg);
    if (out.rate == 0) return false;
    return Decoded(out, "Vorbis", why);
}

}  // namespace dt_music::detail
