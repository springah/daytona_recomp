// Daytona USA -- reading a disc image the player provides, for the music import
// (dt_music_import.cpp): .cue + .bin, .gdi + its track files, and CHD (version 5, the CD and
// GD-ROM kinds chdman makes, with the cdlz, cdzl and cdfl codecs). The LZMA, deflate and FLAC
// decoders it needs are in dt_disc.cpp, each with a note on where it comes from (two are adapted
// from zlib's puff and MAME, with their notices); no library is linked for them. Read only:
// nothing is ever written to an image.
//
// Everything read from an image is treated as untrusted: every size, offset and count is
// checked before it is used, and a reader that finds something it does not expect stops with a
// plain reason instead of guessing.
#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace dt_disc {

struct Track {
    int number = 0;
    bool audio = false;
    uint32_t lba = 0;      // where its INDEX 01 is on the disc (data tracks: the sector numbers the
                           // disc's own file system uses)
    uint32_t frames = 0;   // from INDEX 01 to the end of the track (one frame = one 2352-byte sector,
                           // 588 stereo samples for audio)
};

struct IsoFile {
    std::string path;      // upper case, '/' between folders, without ";1"
    uint32_t lba = 0;
    uint32_t size = 0;
};

class Disc {
public:
    virtual ~Disc() = default;

    // The image at `path` (.cue, .gdi or .chd); nullptr with the reason in `why`. While `cancel`
    // (may be null) is true, every read and every long loop stops at once and fails.
    static std::unique_ptr<Disc> Open(const std::filesystem::path& path, std::string& why,
                                      const std::atomic<bool>* cancel = nullptr);

    const std::vector<Track>& tracks() const { return tracks_; }
    const std::string& format() const { return format_; }   // "cue", "gdi" or "CHD"
    bool gd_rom() const { return gd_rom_; }                  // a Dreamcast GD-ROM layout

    // The 2048 bytes of user data of data sector `lba`. False, with the reason, for a sector no
    // data track holds or one that cannot be read.
    bool ReadData(uint32_t lba, uint8_t* out, std::string& why);
    // `count` frames of audio track `track` (an index into tracks()) from `first` (counted from
    // INDEX 01) as interleaved stereo 16-bit samples, 588 per channel per frame.
    bool ReadAudio(size_t track, uint32_t first, uint32_t count, int16_t* out, std::string& why);

    // The files of the ISO 9660 file system whose volume descriptors start at `pvd_lba - 16`
    // (a CD: 16; a GD-ROM's high-density area: 45016). Bounded: at most 8 folders deep and
    // 20,000 entries. False, with the reason, when there is none or it is damaged.
    bool ListIso(uint32_t pvd_lba, std::vector<IsoFile>& files, std::string& why);

protected:
    // One frame of a track as stored: `frame` is counted from the track's INDEX 01. `out` gets
    // 2352 bytes (a 2048-byte sector image gets its 2048 at the start).
    virtual bool ReadRaw(size_t track, uint64_t frame, uint8_t* out, std::string& why) = 0;
    // Where a data track's user data starts in the bytes ReadRaw gives (16 for MODE1/2352, 24 for
    // MODE2/2352 form 1, 0 for a 2048-byte image), and whether its audio is stored big-endian (a
    // CHD's, or a cue's MOTOROLA file). One of each per track.
    std::vector<uint32_t> user_offset_;
    std::vector<uint8_t> audio_big_endian_;

    std::vector<Track> tracks_;
    std::string format_;
    bool gd_rom_ = false;
    const std::atomic<bool>* cancel_ = nullptr;
};

}  // namespace dt_disc
