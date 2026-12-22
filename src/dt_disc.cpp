// Daytona USA -- reading a disc image the player provides (see dt_disc.h).
//
// The formats, as far as this reader goes:
//
//   .cue  text: FILE "<name>" BINARY|MOTOROLA, TRACK <nn> AUDIO|MODE1/2048|MODE1/2352|MODE2/2352|
//         MODE2/2336, INDEX <nn> mm:ss:ff, PREGAP mm:ss:ff, and "REM HIGH-DENSITY AREA" (a
//         Dreamcast cue: the tracks after it start at sector 45000). Other lines are skipped.
//   .gdi  text: the track count, then "<n> <lba> <0 audio|4 data> <2352|2048> <file> <offset>".
//   .chd  version 5. A header, a Huffman-coded map of "hunks" (here 8 frames of 2448 bytes: a
//         2352-byte sector and 96 bytes of subcode), and metadata naming the tracks (CHT2 / CHTR
//         for a CD, CHGD for a GD-ROM). Hunks are stored as they are, as a copy of another hunk,
//         or compressed by one of the four codecs the header names; the CD ones are cdlz (LZMA
//         for the sectors, deflate for the subcode), cdzl (deflate for both) and cdfl (FLAC for
//         audio sectors, deflate for the subcode). Tracks start on a multiple of 4 frames. A CD
//         CHD keeps audio samples big-endian. Not read: a CHD that needs a parent CHD, and the
//         codecs newer chdman can choose instead (cdzs and the like): the reason says which.
//
// Only what the import needs is decoded: the 2048 user bytes of data sectors and the samples of
// audio sectors; the subcode and the error-correction bytes are never needed and never decoded.

#include "dt_disc.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <fstream>
#include <map>
#include <optional>
#include <string_view>

#include <fmt/format.h>
#include <rex/filesystem.h>

namespace dt_disc {
namespace {

namespace fs = std::filesystem;

constexpr uint32_t kSector = 2352;
constexpr uint32_t kChdFrame = 2448;
constexpr uint32_t kSamplesPerFrame = 588;
constexpr size_t kMaxTextFile = 64 * 1024;   // a cue or gdi is a few lines

uint16_t Be16(const uint8_t* p) { return uint16_t((p[0] << 8) | p[1]); }
uint32_t Be24(const uint8_t* p) { return (uint32_t(p[0]) << 16) | (uint32_t(p[1]) << 8) | p[2]; }
uint32_t Be32(const uint8_t* p) {
    return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
}
uint64_t Be48(const uint8_t* p) { return (uint64_t(Be16(p)) << 32) | Be32(p + 2); }
uint64_t Be64(const uint8_t* p) { return (uint64_t(Be32(p)) << 32) | Be32(p + 4); }
uint32_t Le32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

std::string Lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// Text from an image, for a message: printable ASCII only, at most 60 characters.
std::string Shown(std::string_view s) {
    std::string out;
    for (char c : s) {
        if (out.size() >= 60) {
            out += "...";
            break;
        }
        out.push_back(c >= 32 && c < 127 ? c : '?');
    }
    return out;
}

// A file opened for reading at given offsets, with the size checked first. A long read goes in
// pieces of 1 MB with the stop flag looked at between them (an image on a slow network share).
class InFile {
public:
    bool Open(const fs::path& path, const std::atomic<bool>* cancel) {
        cancel_ = cancel;
        std::error_code ec;
        size_ = fs::file_size(path, ec);
        if (ec) return false;
        in_.open(path, std::ios::binary);
        return bool(in_);
    }
    uint64_t size() const { return size_; }
    bool Read(uint64_t offset, void* out, size_t bytes) {
        if (offset > size_ || bytes > size_ - offset) return false;
        in_.clear();
        in_.seekg(static_cast<std::streamoff>(offset));
        char* p = static_cast<char*>(out);
        while (bytes > 0) {
            if (cancel_ && cancel_->load()) return false;
            const size_t piece = std::min<size_t>(bytes, size_t(1) << 20);
            in_.read(p, static_cast<std::streamsize>(piece));
            if (static_cast<size_t>(in_.gcount()) != piece) return false;
            p += piece;
            bytes -= piece;
        }
        return true;
    }

private:
    std::ifstream in_;
    uint64_t size_ = 0;
    const std::atomic<bool>* cancel_ = nullptr;
};

// CRC-16/CCITT (polynomial 0x1021, starting at 0xFFFF): the check CHD keeps for each hunk.
uint16_t Crc16(const uint8_t* p, size_t n, uint16_t crc = 0xFFFF) {
    for (size_t i = 0; i < n; ++i) {
        crc ^= uint16_t(p[i] << 8);
        for (int b = 0; b < 8; ++b) crc = uint16_t((crc & 0x8000) ? (crc << 1) ^ 0x1021 : crc << 1);
    }
    return crc;
}

// =============================================================================================
// CD-ROM mode 1 error correction (ECMA-130, annex A): the P and Q parity bytes, which a CHD may
// leave out of a data sector and which have to be put back before the hunk's CRC can be checked.
// Written from the standard: the 2064 bytes from the header on are 1032 two-byte words, each
// byte plane on its own; P is a (26,24) Reed-Solomon code over 43 columns of 24 words, Q a (45,43)
// code over 26 diagonals of 43 words (P included), both over GF(2^8) with x^8+x^4+x^3+x^2+1. For
// a codeword d_0..d_{n-3} with parity p0, p1 last, sum(d) + p0 + p1 = 0 and
// sum(a^(n-1-i) d_i) + a p0 + p1 = 0, so p0 = (A + B) / (a + 1) and p1 = A + p0.
class Ecc {
public:
    Ecc() {
        int v = 1;
        for (int i = 0; i < 255; ++i) {
            exp_[i] = exp_[i + 255] = uint8_t(v);
            log_[v] = uint8_t(i);
            v <<= 1;
            if (v & 0x100) v ^= 0x11D;
        }
    }
    uint8_t Mul(uint8_t a, uint8_t b) const { return (a && b) ? exp_[log_[a] + log_[b]] : 0; }
    uint8_t Pow(int n) const { return exp_[n % 255]; }
    uint8_t Div(uint8_t a, uint8_t b) const { return a ? exp_[(log_[a] + 255 - log_[b]) % 255] : 0; }

    // Fills bytes 0x81C..0x92F of a mode 1 sector from bytes 0x0C..0x81B.
    void Generate(uint8_t* sector) const {
        uint8_t* w = sector + 12;   // word k is bytes w[2k] (plane 0) and w[2k+1] (plane 1)
        const uint8_t inv = Div(1, uint8_t(0x02 ^ 0x01));
        for (int plane = 0; plane < 2; ++plane) {
            for (int col = 0; col < 43; ++col) {   // P: column col, rows 0..23
                uint8_t a = 0, b = 0;
                for (int row = 0; row < 24; ++row) {
                    const uint8_t d = w[2 * (43 * row + col) + plane];
                    a ^= d;
                    b ^= Mul(Pow(25 - row), d);
                }
                const uint8_t p0 = Mul(uint8_t(a ^ b), inv);
                w[2 * (1032 + col) + plane] = p0;
                w[2 * (1075 + col) + plane] = uint8_t(a ^ p0);
            }
            for (int diag = 0; diag < 26; ++diag) {   // Q: diagonal diag, 43 words
                uint8_t a = 0, b = 0;
                for (int j = 0; j < 43; ++j) {
                    const uint8_t d = w[2 * ((44 * j + 43 * diag) % 1118) + plane];
                    a ^= d;
                    b ^= Mul(Pow(44 - j), d);
                }
                const uint8_t q0 = Mul(uint8_t(a ^ b), inv);
                w[2 * (1118 + diag) + plane] = q0;
                w[2 * (1144 + diag) + plane] = uint8_t(a ^ q0);
            }
        }
    }

private:
    uint8_t exp_[512] = {};
    uint8_t log_[256] = {};
};

const Ecc& TheEcc() {
    static const Ecc ecc;   // built once, on first use (thread-safe)
    return ecc;
}

// =============================================================================================
// Deflate (RFC 1951), raw. Decodes into a buffer of known size and fails on anything malformed
// or anything that would not fit.
//
// ADAPTED from zlib's contrib/puff/puff.c (reproduced from memory, so its structure and names --
// the slow canonical decode, construct(), codes(), the stored / fixed / dynamic blocks and their
// tables -- follow puff closely; changed: a C++ class, decoding into a fixed buffer, an error flag
// instead of longjmp, the fixed tables built once). puff's notice, which its licence requires:
//
//   Copyright (C) 2002-2013 Mark Adler, all rights reserved
//   version 2.3, 21 Jan 2013
//
//   This software is provided 'as-is', without any express or implied warranty. In no event will
//   the author be held liable for any damages arising from the use of this software.
//
//   Permission is granted to anyone to use this software for any purpose, including commercial
//   applications, and to alter it and redistribute it freely, subject to the following
//   restrictions:
//
//   1. The origin of this software must not be misrepresented; you must not claim that you wrote
//      the original software. If you use this software in a product, an acknowledgment in the
//      product documentation would be appreciated but is not required.
//   2. Altered source versions must be plainly marked as such, and must not be misrepresented as
//      being the original software.
//   3. This notice may not be removed or altered from any source distribution.
//
//   Mark Adler    madler@alumni.caltech.edu
//
// This is an altered version. (Also in THIRD-PARTY-NOTICES.txt.)

class Inflate {
public:
    Inflate(const uint8_t* in, size_t in_size, uint8_t* out, size_t out_size)
        : in_(in), in_size_(in_size), out_(out), out_size_(out_size) {}

    // True when the whole stream decoded and filled `out` exactly.
    bool Run() {
        int last;
        do {
            last = Bits(1);
            const int type = Bits(2);
            bool ok = false;
            if (type == 0) ok = Stored();
            else if (type == 1) ok = Fixed();
            else if (type == 2) ok = Dynamic();
            if (!ok || error_) return false;
        } while (!last);
        return out_pos_ == out_size_;
    }

private:
    struct Huffman {
        uint16_t count[16];
        uint16_t symbol[288];
    };

    int Bits(int need) {
        uint32_t val = bit_buf_;
        while (bit_cnt_ < need) {
            if (in_pos_ >= in_size_) {
                error_ = true;
                return 0;
            }
            val |= uint32_t(in_[in_pos_++]) << bit_cnt_;
            bit_cnt_ += 8;
        }
        bit_buf_ = val >> need;
        bit_cnt_ -= need;
        return int(val & ((1u << need) - 1));
    }

    bool Stored() {
        bit_buf_ = 0;
        bit_cnt_ = 0;
        if (in_pos_ + 4 > in_size_) return false;
        const unsigned len = in_[in_pos_] | (in_[in_pos_ + 1] << 8);
        const unsigned nlen = in_[in_pos_ + 2] | (in_[in_pos_ + 3] << 8);
        in_pos_ += 4;
        if (len != (~nlen & 0xffff) || in_pos_ + len > in_size_ || out_pos_ + len > out_size_) return false;
        std::memcpy(out_ + out_pos_, in_ + in_pos_, len);
        in_pos_ += len;
        out_pos_ += len;
        return true;
    }

    int Decode(const Huffman& h) {
        int code = 0, first = 0, index = 0;
        for (int len = 1; len < 16; ++len) {
            code |= Bits(1);
            if (error_) return -1;
            const int count = h.count[len];
            if (code - count < first) return h.symbol[index + (code - first)];
            index += count;
            first += count;
            first <<= 1;
            code <<= 1;
        }
        return -1;
    }

    static int Construct(Huffman& h, const uint16_t* length, int n) {
        std::memset(h.count, 0, sizeof(h.count));
        for (int s = 0; s < n; ++s) h.count[length[s]]++;
        if (h.count[0] == n) return 0;
        int left = 1;
        for (int len = 1; len < 16; ++len) {
            left <<= 1;
            left -= h.count[len];
            if (left < 0) return left;
        }
        uint16_t offs[16];
        offs[1] = 0;
        for (int len = 1; len < 15; ++len) offs[len + 1] = uint16_t(offs[len] + h.count[len]);
        for (int s = 0; s < n; ++s) {
            if (length[s] != 0) h.symbol[offs[length[s]]++] = uint16_t(s);
        }
        return left;
    }

    bool Codes(const Huffman& lencode, const Huffman& distcode) {
        static const uint16_t kLBase[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                            31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
        static const uint16_t kLExt[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                           2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
        static const uint16_t kDBase[30] = {1,   2,   3,   4,   5,   7,    9,    13,   17,   25,
                                            33,  49,  65,  97,  129, 193,  257,  385,  513,  769,
                                            1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
        static const uint16_t kDExt[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6,
                                           6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
        while (true) {
            int symbol = Decode(lencode);
            if (symbol < 0) return false;
            if (symbol < 256) {
                if (out_pos_ >= out_size_) return false;
                out_[out_pos_++] = uint8_t(symbol);
            } else if (symbol == 256) {
                return true;
            } else {
                symbol -= 257;
                if (symbol >= 29) return false;
                const size_t len = kLBase[symbol] + size_t(Bits(kLExt[symbol]));
                const int ds = Decode(distcode);
                if (ds < 0 || ds >= 30) return false;
                const size_t dist = kDBase[ds] + size_t(Bits(kDExt[ds]));
                if (error_ || dist > out_pos_ || out_pos_ + len > out_size_) return false;
                for (size_t i = 0; i < len; ++i, ++out_pos_) out_[out_pos_] = out_[out_pos_ - dist];
            }
        }
    }

    bool Fixed() {
        struct Tables {
            Huffman lencode, distcode;
            Tables() {
                uint16_t lengths[288];
                int s = 0;
                for (; s < 144; ++s) lengths[s] = 8;
                for (; s < 256; ++s) lengths[s] = 9;
                for (; s < 280; ++s) lengths[s] = 7;
                for (; s < 288; ++s) lengths[s] = 8;
                Construct(lencode, lengths, 288);
                for (s = 0; s < 30; ++s) lengths[s] = 5;
                Construct(distcode, lengths, 30);
            }
        };
        static const Tables tables;   // built once, on first use (thread-safe)
        return Codes(tables.lencode, tables.distcode);
    }

    bool Dynamic() {
        static const uint8_t kOrder[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
        const int nlen = Bits(5) + 257;
        const int ndist = Bits(5) + 1;
        const int ncode = Bits(4) + 4;
        if (error_ || nlen > 286 || ndist > 30) return false;
        uint16_t lengths[320] = {};
        for (int i = 0; i < ncode; ++i) lengths[kOrder[i]] = uint16_t(Bits(3));
        Huffman lencode, distcode;
        if (Construct(lencode, lengths, 19) != 0) return false;
        int index = 0;
        while (index < nlen + ndist) {
            int symbol = Decode(lencode);
            if (symbol < 0) return false;
            if (symbol < 16) {
                lengths[index++] = uint16_t(symbol);
                continue;
            }
            int len = 0;
            int repeat;
            if (symbol == 16) {
                if (index == 0) return false;
                len = lengths[index - 1];
                repeat = 3 + Bits(2);
            } else if (symbol == 17) {
                repeat = 3 + Bits(3);
            } else {
                repeat = 11 + Bits(7);
            }
            if (error_ || index + repeat > nlen + ndist) return false;
            while (repeat--) lengths[index++] = uint16_t(len);
        }
        if (lengths[256] == 0) return false;
        const int err_len = Construct(lencode, lengths, nlen);
        if (err_len < 0 || (err_len > 0 && nlen - lencode.count[0] != 1)) return false;
        const int err_dist = Construct(distcode, lengths + nlen, ndist);
        if (err_dist < 0 || (err_dist > 0 && ndist - distcode.count[0] != 1)) return false;
        return Codes(lencode, distcode);
    }

    const uint8_t* in_;
    size_t in_size_, in_pos_ = 0;
    uint8_t* out_;
    size_t out_size_, out_pos_ = 0;
    uint32_t bit_buf_ = 0;
    int bit_cnt_ = 0;
    bool error_ = false;
};

// =============================================================================================
// LZMA, raw (no header: the properties are CHD's, lc 3 / lp 0 / pb 2), decoded straight into a
// buffer of known size that is also the dictionary. ADAPTED from LzmaSpec.cpp, the reference
// decoder in the LZMA SDK's specification (Igor Pavlov, placed in the public domain), reproduced
// from memory: the range decoder, the probability model and the main loop follow it closely;
// changed: the output buffer is the dictionary, every read and copy is bounds-checked.

class Lzma {
public:
    Lzma(const uint8_t* in, size_t in_size, uint8_t* out, size_t out_size)
        : in_(in), in_size_(in_size), out_(out), out_size_(out_size) {}

    bool Run() {
        constexpr int lc = 3, lp = 0, pb = 2;
        std::vector<uint16_t> literal(size_t(0x300) << (lc + lp), kProbInit);
        Init();
        if (bad_) return false;
        uint32_t rep0 = 0, rep1 = 0, rep2 = 0, rep3 = 0;
        unsigned state = 0;
        while (out_pos_ < out_size_) {
            const unsigned pos_state = unsigned(out_pos_) & ((1u << pb) - 1);
            if (Bit(&is_match_[(state << 4) + pos_state]) == 0) {
                // A literal.
                const unsigned prev = out_pos_ > 0 ? out_[out_pos_ - 1] : 0;
                const unsigned lit_state = ((unsigned(out_pos_) & ((1u << lp) - 1)) << lc) + (prev >> (8 - lc));
                uint16_t* probs = &literal[size_t(0x300) * lit_state];
                unsigned symbol = 1;
                if (state >= 7) {
                    if (rep0 >= out_pos_) return false;
                    unsigned match_byte = out_[out_pos_ - rep0 - 1];
                    do {
                        const unsigned match_bit = (match_byte >> 7) & 1;
                        match_byte <<= 1;
                        const unsigned bit = Bit(&probs[((1 + match_bit) << 8) + symbol]);
                        symbol = (symbol << 1) | bit;
                        if (match_bit != bit) break;
                    } while (symbol < 0x100);
                }
                while (symbol < 0x100) symbol = (symbol << 1) | Bit(&probs[symbol]);
                out_[out_pos_++] = uint8_t(symbol - 0x100);
                state = state < 4 ? 0 : (state < 10 ? state - 3 : state - 6);
                if (bad_) return false;
                continue;
            }
            unsigned len;
            if (Bit(&is_rep_[state]) != 0) {
                if (out_pos_ == 0) return false;
                if (Bit(&is_rep_g0_[state]) == 0) {
                    if (Bit(&is_rep0_long_[(state << 4) + pos_state]) == 0) {
                        state = state < 7 ? 9 : 11;
                        if (rep0 >= out_pos_) return false;
                        out_[out_pos_] = out_[out_pos_ - rep0 - 1];
                        ++out_pos_;
                        continue;
                    }
                } else {
                    uint32_t dist;
                    if (Bit(&is_rep_g1_[state]) == 0) {
                        dist = rep1;
                    } else {
                        if (Bit(&is_rep_g2_[state]) == 0) {
                            dist = rep2;
                        } else {
                            dist = rep3;
                            rep3 = rep2;
                        }
                        rep2 = rep1;
                    }
                    rep1 = rep0;
                    rep0 = dist;
                }
                len = rep_len_.Decode(*this, pos_state);
                state = state < 7 ? 8 : 11;
            } else {
                rep3 = rep2;
                rep2 = rep1;
                rep1 = rep0;
                len = len_.Decode(*this, pos_state);
                state = state < 7 ? 7 : 10;
                rep0 = Distance(len);
                if (rep0 == 0xFFFFFFFF) break;   // an end marker
                if (rep0 >= out_pos_) return false;
            }
            len += 2;
            if (bad_) return false;
            for (unsigned i = 0; i < len && out_pos_ < out_size_; ++i, ++out_pos_) {
                out_[out_pos_] = out_[out_pos_ - rep0 - 1];
            }
        }
        return !bad_ && out_pos_ == out_size_;
    }

private:
    static constexpr uint16_t kProbInit = 1024;

    struct LenDecoder {
        uint16_t choice = kProbInit, choice2 = kProbInit;
        uint16_t low[16][8], mid[16][8], high[256];
        LenDecoder() {
            std::fill(&low[0][0], &low[0][0] + 16 * 8, kProbInit);
            std::fill(&mid[0][0], &mid[0][0] + 16 * 8, kProbInit);
            std::fill(high, high + 256, kProbInit);
        }
        unsigned Decode(Lzma& d, unsigned pos_state) {
            if (d.Bit(&choice) == 0) return d.Tree(low[pos_state], 3);
            if (d.Bit(&choice2) == 0) return 8 + d.Tree(mid[pos_state], 3);
            return 16 + d.Tree(high, 8);
        }
    };

    uint8_t Byte() {
        if (in_pos_ < in_size_) return in_[in_pos_++];
        bad_ = true;
        return 0;
    }
    void Init() {
        range_ = 0xFFFFFFFF;
        code_ = 0;
        const uint8_t b = Byte();
        for (int i = 0; i < 4; ++i) code_ = (code_ << 8) | Byte();
        if (b != 0 || code_ == range_) bad_ = true;
        std::fill(std::begin(is_match_), std::end(is_match_), kProbInit);
        std::fill(std::begin(is_rep_), std::end(is_rep_), kProbInit);
        std::fill(std::begin(is_rep_g0_), std::end(is_rep_g0_), kProbInit);
        std::fill(std::begin(is_rep_g1_), std::end(is_rep_g1_), kProbInit);
        std::fill(std::begin(is_rep_g2_), std::end(is_rep_g2_), kProbInit);
        std::fill(std::begin(is_rep0_long_), std::end(is_rep0_long_), kProbInit);
        std::fill(&pos_slot_[0][0], &pos_slot_[0][0] + 4 * 64, kProbInit);
        std::fill(std::begin(pos_), std::end(pos_), kProbInit);
        std::fill(std::begin(align_), std::end(align_), kProbInit);
    }
    void Normalize() {
        if (range_ < (1u << 24)) {
            range_ <<= 8;
            code_ = (code_ << 8) | Byte();
        }
    }
    unsigned Bit(uint16_t* prob) {
        unsigned v = *prob;
        const uint32_t bound = (range_ >> 11) * v;
        unsigned symbol;
        if (code_ < bound) {
            v += ((1u << 11) - v) >> 5;
            range_ = bound;
            symbol = 0;
        } else {
            v -= v >> 5;
            code_ -= bound;
            range_ -= bound;
            symbol = 1;
        }
        *prob = uint16_t(v);
        Normalize();
        return symbol;
    }
    uint32_t Direct(unsigned bits) {
        uint32_t res = 0;
        do {
            range_ >>= 1;
            code_ -= range_;
            const uint32_t t = 0 - (code_ >> 31);
            code_ += range_ & t;
            if (code_ == range_) bad_ = true;
            Normalize();
            res <<= 1;
            res += t + 1;
        } while (--bits);
        return res;
    }
    unsigned Tree(uint16_t* probs, unsigned bits) {
        unsigned m = 1;
        for (unsigned i = 0; i < bits; ++i) m = (m << 1) + Bit(&probs[m]);
        return m - (1u << bits);
    }
    unsigned ReverseTree(uint16_t* probs, unsigned bits) {
        unsigned m = 1, symbol = 0;
        for (unsigned i = 0; i < bits; ++i) {
            const unsigned bit = Bit(&probs[m]);
            m = (m << 1) + bit;
            symbol |= bit << i;
        }
        return symbol;
    }
    uint32_t Distance(unsigned len) {
        const unsigned len_state = std::min(len, 3u);
        const unsigned slot = Tree(pos_slot_[len_state], 6);
        if (slot < 4) return slot;
        const unsigned direct = (slot >> 1) - 1;
        uint32_t dist = (2 | (slot & 1)) << direct;
        if (slot < 14) {
            dist += ReverseTree(pos_ + dist - slot, direct);
        } else {
            dist += Direct(direct - 4) << 4;
            dist += ReverseTree(align_, 4);
        }
        return dist;
    }

    const uint8_t* in_;
    size_t in_size_, in_pos_ = 0;
    uint8_t* out_;
    size_t out_size_, out_pos_ = 0;
    uint32_t range_ = 0, code_ = 0;
    bool bad_ = false;
    uint16_t is_match_[12 << 4], is_rep_[12], is_rep_g0_[12], is_rep_g1_[12], is_rep_g2_[12],
        is_rep0_long_[12 << 4];
    uint16_t pos_slot_[4][64], pos_[1 + 128 - 14], align_[16];
    LenDecoder len_, rep_len_;
};

// =============================================================================================
// FLAC frames, for CHD's cdfl codec: the frames of one hunk, no stream header, 44,100 Hz, 2
// channels, 16 bits unless a frame says otherwise. Written for this port from the FLAC format
// specification (xiph.org), not from another decoder's source. Every sample is kept within
// kLimit, so no step of the reconstruction can overflow (a damaged or forged frame is refused).

class FlacFrames {
public:
    FlacFrames(const uint8_t* in, size_t size) : in_(in), size_(size) {}

    // How many bytes the decoded frames took (where a hunk's subcode starts).
    size_t consumed() const { return (bit_ + 7) >> 3; }

    // `samples` stereo samples into `out` (interleaved). False on anything malformed.
    bool Decode(int16_t* out, size_t samples) {
        size_t done = 0;
        std::vector<int64_t> ch[2];
        while (done < samples) {
            size_t block = 0;
            if (!Frame(ch, block) || block == 0) return false;
            const size_t take = std::min(block, samples - done);
            for (size_t i = 0; i < take; ++i) {
                out[(done + i) * 2] = Clamp16(ch[0][i]);
                out[(done + i) * 2 + 1] = Clamp16(ch[1][i]);
            }
            done += take;
        }
        return true;
    }

private:
    // No sample or residual of a real frame (at most 33 bits wide) comes near this.
    static constexpr int64_t kLimit = int64_t(1) << 40;

    static int16_t Clamp16(int64_t v) { return int16_t(std::clamp<int64_t>(v, -32768, 32767)); }

    uint32_t Bits(int n) {   // n <= 32, most significant bit first
        uint64_t v = 0;
        for (int i = 0; i < n; ++i) {
            const size_t byte = bit_ >> 3;
            if (byte >= size_) {
                bad_ = true;
                return 0;
            }
            v = (v << 1) | ((in_[byte] >> (7 - (bit_ & 7))) & 1);
            ++bit_;
        }
        return uint32_t(v);
    }
    int64_t SignedBits(int n) {
        if (n == 0) return 0;
        const uint64_t v = n == 64 ? 0 : Bits(std::min(n, 32));
        if (n > 32) return 0;   // (never: samples here are at most 33 bits wide)
        const uint64_t sign = uint64_t(1) << (n - 1);
        return int64_t((v ^ sign)) - int64_t(sign);
    }
    uint32_t Unary() {   // zeros up to the next one
        uint32_t n = 0;
        while (!bad_ && Bits(1) == 0) {
            if (++n > (1u << 20)) {
                bad_ = true;
                break;
            }
        }
        return n;
    }

    bool Frame(std::vector<int64_t> (&ch)[2], size_t& block) {
        // Frame header. A frame starts on a byte.
        bit_ = (bit_ + 7) & ~size_t(7);
        const size_t frame_start = bit_ >> 3;
        if (Bits(14) != 0x3FFE) return false;
        Bits(2);   // reserved, blocking strategy
        const uint32_t bs_code = Bits(4);
        const uint32_t sr_code = Bits(4);
        const uint32_t assignment = Bits(4);
        const uint32_t size_code = Bits(3);
        Bits(1);
        // The frame or sample number, UTF-8 style: 1 to 7 bytes.
        uint32_t first = Bits(8);
        int extra = 0;
        while (first & 0x80) {
            first <<= 1;
            ++extra;
        }
        if (extra == 1 || extra > 7) return false;
        for (int i = 1; i < extra; ++i) Bits(8);
        if (bs_code == 0) return false;
        if (bs_code == 1) block = 192;
        else if (bs_code <= 5) block = size_t(576) << (bs_code - 2);
        else if (bs_code == 6) block = Bits(8) + 1;
        else if (bs_code == 7) block = Bits(16) + 1;
        else block = size_t(256) << (bs_code - 8);
        if (sr_code == 12) Bits(8);
        else if (sr_code == 13 || sr_code == 14) Bits(16);
        else if (sr_code == 15) return false;
        Bits(8);   // header CRC-8
        int bps = 16;
        switch (size_code) {
            case 0: bps = 16; break;   // from the stream header, which is CHD's: 16
            case 1: bps = 8; break;
            case 2: bps = 12; break;
            case 4: bps = 16; break;
            case 5: bps = 20; break;
            case 6: bps = 24; break;
            default: return false;
        }
        int channels;
        if (assignment <= 7) channels = int(assignment) + 1;
        else if (assignment <= 10) channels = 2;
        else return false;
        if (channels != 2 || bad_ || block > 65536) return false;
        for (int c = 0; c < 2; ++c) {
            int width = bps;
            if ((assignment == 8 && c == 1) || (assignment == 9 && c == 0) || (assignment == 10 && c == 1)) ++width;
            ch[c].assign(block, 0);
            if (!Subframe(ch[c], width)) return false;
        }
        // Stereo decorrelation.
        for (size_t i = 0; i < block; ++i) {
            int64_t& a = ch[0][i];
            int64_t& b = ch[1][i];
            if (assignment == 8) {          // left, side
                b = a - b;
            } else if (assignment == 9) {   // side, right
                a = a + b;
            } else if (assignment == 10) {  // mid, side
                const int64_t mid = (a * 2) | (b & 1);
                const int64_t side = b;
                a = (mid + side) >> 1;
                b = (mid - side) >> 1;
            }
        }
        bit_ = (bit_ + 7) & ~size_t(7);
        // The frame's CRC-16 (polynomial 0x8005) over everything before it: a damaged image gives
        // a refusal, not noise.
        const size_t frame_end = bit_ >> 3;
        uint16_t crc = 0;
        for (size_t i = frame_start; i < frame_end && i < size_; ++i) {
            crc ^= uint16_t(in_[i] << 8);
            for (int b = 0; b < 8; ++b) crc = uint16_t((crc & 0x8000) ? (crc << 1) ^ 0x8005 : crc << 1);
        }
        if (Bits(16) != crc) return false;
        if (bps != 16) {
            for (auto& c : ch) {
                for (int64_t& v : c) v = bps > 16 ? v >> (bps - 16) : v << (16 - bps);
            }
        }
        return !bad_;
    }

    bool Subframe(std::vector<int64_t>& s, int width) {
        if (Bits(1) != 0) return false;
        const uint32_t type = Bits(6);
        int wasted = 0;
        if (Bits(1)) wasted = int(Unary()) + 1;
        if (wasted >= width) return false;
        width -= wasted;
        const size_t n = s.size();
        if (type == 0) {
            const int64_t v = SignedBits(width);
            std::fill(s.begin(), s.end(), v);
        } else if (type == 1) {
            for (size_t i = 0; i < n; ++i) s[i] = SignedBits(width);
        } else if (type >= 8 && type <= 12) {
            const unsigned order = type - 8;
            if (order > n) return false;
            for (unsigned i = 0; i < order; ++i) s[i] = SignedBits(width);
            if (!Residual(s, order)) return false;
            for (size_t i = order; i < n; ++i) {
                switch (order) {
                    case 1: s[i] += s[i - 1]; break;
                    case 2: s[i] += 2 * s[i - 1] - s[i - 2]; break;
                    case 3: s[i] += 3 * s[i - 1] - 3 * s[i - 2] + s[i - 3]; break;
                    case 4: s[i] += 4 * s[i - 1] - 6 * s[i - 2] + 4 * s[i - 3] - s[i - 4]; break;
                    default: break;
                }
                if (s[i] > kLimit || s[i] < -kLimit) return false;
            }
        } else if (type >= 32) {
            const unsigned order = (type & 31) + 1;
            if (order > n) return false;
            for (unsigned i = 0; i < order; ++i) s[i] = SignedBits(width);
            const int precision = int(Bits(4)) + 1;
            if (precision == 16) return false;
            const int shift = int(SignedBits(5));
            if (shift < 0) return false;
            int64_t coef[32];
            for (unsigned i = 0; i < order; ++i) coef[i] = SignedBits(precision);
            if (!Residual(s, order)) return false;
            for (size_t i = order; i < n; ++i) {
                int64_t sum = 0;   // at most 32 * 2^15 * 2^40: no overflow
                for (unsigned j = 0; j < order; ++j) sum += coef[j] * s[i - 1 - j];
                s[i] += sum >> shift;
                if (s[i] > kLimit || s[i] < -kLimit) return false;
            }
        } else {
            return false;
        }
        if (wasted) {
            const int64_t bound = kLimit >> std::min(wasted, 40);
            for (int64_t& v : s) {
                if (v > bound || v < -bound) return false;
                v *= int64_t(1) << wasted;
            }
        }
        return !bad_;
    }

    // The residual: partitions of Rice-coded values added to s[order..].
    bool Residual(std::vector<int64_t>& s, unsigned order) {
        const uint32_t method = Bits(2);
        if (method > 1) return false;
        const int param_bits = method == 0 ? 4 : 5;
        const uint32_t escape = method == 0 ? 15 : 31;
        const uint32_t porder = Bits(4);
        const size_t n = s.size();
        const size_t parts = size_t(1) << porder;
        if ((n % parts) != 0) return false;
        const size_t per = n / parts;
        if (per < order) return false;
        size_t i = order;
        for (size_t p = 0; p < parts; ++p) {
            const size_t count = p == 0 ? per - order : per;
            const uint32_t param = Bits(param_bits);
            if (param == escape) {
                const int raw = int(Bits(5));
                for (size_t k = 0; k < count; ++k) s[i++] = SignedBits(raw);
            } else {
                for (size_t k = 0; k < count; ++k) {
                    const uint64_t q = Unary();
                    if (q > (uint64_t(kLimit) >> param)) return false;   // a residual no real frame has
                    const uint64_t u = (q << param) | (param ? Bits(int(param)) : 0);
                    s[i++] = (u & 1) ? -int64_t(u >> 1) - 1 : int64_t(u >> 1);
                }
            }
            if (bad_) return false;
        }
        return true;
    }

    const uint8_t* in_;
    size_t size_;
    size_t bit_ = 0;
    bool bad_ = false;
};

// =============================================================================================
// CHD version 5.
//
// ADAPTED from MAME (src/lib/util/chd.cpp: decompress_v5_map; huffman.cpp: import_tree_rle and
// assign_canonical_codes; chdcodec.cpp: the CD codecs' hunk layout), reproduced from memory, so
// the map decoding -- the RLE-coded Huffman lengths, the canonical code assignment, the run
// codes 7 and 8, the self / parent kinds and their bit widths -- and the cdlz / cdzl / cdfl hunk
// layouts follow MAME's closely. Those files are under the BSD 3-Clause licence:
//
//   Copyright (c) Aaron Giles. All rights reserved.
//
//   Redistribution and use in source and binary forms, with or without modification, are
//   permitted provided that the following conditions are met:
//   1. Redistributions of source code must retain the above copyright notice, this list of
//      conditions and the following disclaimer.
//   2. Redistributions in binary form must reproduce the above copyright notice, this list of
//      conditions and the following disclaimer in the documentation and/or other materials
//      provided with the distribution.
//   3. Neither the name of the copyright holder nor the names of its contributors may be used to
//      endorse or promote products derived from this software without specific prior written
//      permission.
//
//   THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS
//   OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF
//   MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE
//   COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
//   EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE
//   GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
//   ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
//   NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED
//   OF THE POSSIBILITY OF SUCH DAMAGE.
//
// (Also in THIRD-PARTY-NOTICES.txt.) Each hunk is checked against the CRC-16 the map keeps for
// it, over the whole hunk as the format defines it: the sectors, the subcode, and the sync and
// error-correction bytes a cdlz / cdzl hunk may leave out (put back by Ecc above).

class Chd {
public:
    struct ChdTrack {
        int number = 0;
        std::string type;          // AUDIO, MODE1, MODE1_RAW, MODE2_RAW, ...
        uint32_t frames = 0;       // as stored (with a stored pregap)
        uint32_t pregap = 0;
        bool pregap_stored = false;
        uint64_t first_frame = 0;  // of INDEX 01, counted in the CHD's frames
    };

    bool Open(const fs::path& path, std::string& why, const std::atomic<bool>* cancel) {
        if (!file_.Open(path, cancel)) {
            why = "the file could not be opened";
            return false;
        }
        uint8_t h[124];
        if (!file_.Read(0, h, sizeof(h)) || std::memcmp(h, "MComprHD", 8) != 0) {
            why = "not a CHD file";
            return false;
        }
        const uint32_t version = Be32(h + 12);
        if (version != 5) {
            why = fmt::format("a CHD of version {}; only version 5 (what chdman makes since 2012) is read", version);
            return false;
        }
        for (int i = 0; i < 4; ++i) std::memcpy(codecs_[i], h + 16 + i * 4, 4);
        const uint64_t logical = Be64(h + 32);
        const uint64_t map_offset = Be64(h + 40);
        const uint64_t meta_offset = Be64(h + 48);
        hunk_bytes_ = Be32(h + 56);
        unit_bytes_ = Be32(h + 60);
        bool has_parent = false;
        for (int i = 104; i < 124; ++i) has_parent |= h[i] != 0;
        if (has_parent) {
            why = "a CHD that needs its parent CHD (a difference file); make a whole one with chdman";
            return false;
        }
        if (unit_bytes_ != kChdFrame || hunk_bytes_ == 0 || hunk_bytes_ % kChdFrame != 0 ||
            hunk_bytes_ > 1024 * kChdFrame) {
            why = "not a CD or GD-ROM CHD (its sizes are not a CD's)";
            return false;
        }
        const uint64_t hunks = (logical + hunk_bytes_ - 1) / hunk_bytes_;
        if (hunks == 0 || hunks > 4000000) {
            why = "a CHD with an impossible size";
            return false;
        }
        if (!ReadMap(map_offset, uint32_t(hunks), why)) return false;
        if (!ReadTracks(meta_offset, why)) return false;
        return true;
    }

    const std::vector<ChdTrack>& tracks() const { return tracks_; }
    bool gd() const { return gd_; }

    // 2352 bytes of frame `frame` (counted in the CHD's frames).
    bool ReadFrame(uint64_t frame, uint8_t* out, std::string& why) {
        const uint32_t per_hunk = hunk_bytes_ / kChdFrame;
        const uint64_t hunk = frame / per_hunk;
        if (hunk >= map_.size()) {
            why = "a sector beyond the end of the CHD";
            return false;
        }
        if (hunk != cached_ || cache_.empty()) {
            cache_.assign(size_t(per_hunk) * kSector, 0);
            if (!DecodeHunk(uint32_t(hunk), cache_.data(), why, 0)) {
                cached_ = UINT64_MAX;
                return false;
            }
            cached_ = hunk;
        }
        std::memcpy(out, cache_.data() + size_t(frame % per_hunk) * kSector, kSector);
        return true;
    }

private:
    struct MapEntry {
        uint8_t type = 0;
        uint32_t length = 0;
        uint64_t offset = 0;
        uint16_t crc = 0;
    };

    // Most significant bit first, zeros past the end (as MAME's bitstream_in), with a flag.
    class BitIn {
    public:
        BitIn(const uint8_t* d, size_t n) : d_(d), n_(n) {}
        uint32_t Peek(int bits) const {
            uint64_t v = 0;
            for (int i = 0; i < bits; ++i) {
                const size_t p = pos_ + size_t(i);
                const uint32_t bit = (p >> 3) < n_ ? (d_[p >> 3] >> (7 - (p & 7))) & 1 : 0;
                v = (v << 1) | bit;
            }
            return uint32_t(v);
        }
        void Skip(int bits) { pos_ += size_t(bits); }
        uint64_t Read(int bits) {
            uint64_t v = 0;
            while (bits > 0) {
                const int take = std::min(bits, 32);
                v = (v << take) | Peek(take);
                Skip(take);
                bits -= take;
            }
            return v;
        }
        bool overrun() const { return (pos_ + 7) / 8 > n_; }

    private:
        const uint8_t* d_;
        size_t n_;
        size_t pos_ = 0;
    };

    bool ReadMap(uint64_t map_offset, uint32_t hunks, std::string& why) {
        uint8_t mh[16];
        if (!file_.Read(map_offset, mh, sizeof(mh))) {
            why = "its map of hunks is missing (the file is cut short)";
            return false;
        }
        const uint32_t map_bytes = Be32(mh);
        const uint64_t first = Be48(mh + 4);
        const int length_bits = mh[12], self_bits = mh[13], parent_bits = mh[14];
        // A hunk's entry is at most a few dozen bits, so the map is never larger than this.
        const uint64_t map_limit = uint64_t(hunks) * 16 + 65536;
        if (map_bytes > file_.size() || map_bytes > map_limit || length_bits > 32 || self_bits > 32 || parent_bits > 48) {
            why = "its map of hunks is damaged";
            return false;
        }
        std::vector<uint8_t> raw(map_bytes);
        if (!file_.Read(map_offset + 16, raw.data(), raw.size())) {
            why = "its map of hunks is cut short";
            return false;
        }
        BitIn bits(raw.data(), raw.size());
        // The hunk kinds, Huffman-coded (16 symbols, codes up to 8 bits), lengths sent as RLE.
        constexpr int kCodes = 16, kMaxBits = 8;
        uint8_t lengths[kCodes] = {};
        for (int cur = 0; cur < kCodes;) {
            int v = int(bits.Read(4));
            if (v != 1) {
                lengths[cur++] = uint8_t(v);
                continue;
            }
            v = int(bits.Read(4));
            if (v == 1) {
                lengths[cur++] = 1;
                continue;
            }
            int repeat = int(bits.Read(4)) + 3;
            while (repeat-- > 0) {
                if (cur >= kCodes) {
                    why = "its map of hunks is damaged";
                    return false;
                }
                lengths[cur++] = uint8_t(v);
            }
        }
        uint32_t histo[33] = {};
        for (uint8_t l : lengths) {
            if (l > kMaxBits) {
                why = "its map of hunks is damaged";
                return false;
            }
            histo[l]++;
        }
        uint32_t start = 0;
        for (int len = 32; len > 0; --len) {
            const uint32_t next = (start + histo[len]) >> 1;
            histo[len] = start;
            start = next;
        }
        std::array<uint16_t, 1 << kMaxBits> lookup{};   // symbol << 4 | length
        for (int s = 0; s < kCodes; ++s) {
            if (lengths[s] == 0) continue;
            const uint32_t code = histo[lengths[s]]++;
            const int shift = kMaxBits - lengths[s];
            const uint32_t lo = code << shift, hi = ((code + 1) << shift) - 1;
            if (hi >= lookup.size()) {
                why = "its map of hunks is damaged";
                return false;
            }
            for (uint32_t i = lo; i <= hi; ++i) lookup[i] = uint16_t((s << 4) | lengths[s]);
        }
        const auto symbol = [&]() -> int {
            const uint16_t e = lookup[bits.Peek(kMaxBits)];
            if ((e & 15) == 0) return -1;
            bits.Skip(e & 15);
            return e >> 4;
        };
        std::vector<uint8_t> kinds(hunks);
        uint8_t last = 0;
        int repeat = 0;
        for (uint32_t i = 0; i < hunks; ++i) {
            if (repeat > 0) {
                kinds[i] = last;
                --repeat;
                continue;
            }
            const int v = symbol();
            if (v < 0) {
                why = "its map of hunks is damaged";
                return false;
            }
            if (v == 7) {   // a short run of the last kind
                const int r = symbol();
                if (r < 0) break;
                kinds[i] = last;
                repeat = 2 + r;
            } else if (v == 8) {   // a long run
                const int hi = symbol(), lo = symbol();
                if (hi < 0 || lo < 0) break;
                kinds[i] = last;
                repeat = 2 + 16 + (hi << 4) + lo;
            } else {
                kinds[i] = last = uint8_t(v);
            }
        }
        map_.assign(hunks, {});
        uint64_t cur = first;
        uint64_t last_self = 0, last_parent = 0;
        for (uint32_t i = 0; i < hunks; ++i) {
            MapEntry& m = map_[i];
            m.type = kinds[i];
            switch (kinds[i]) {
                case 0: case 1: case 2: case 3:
                    m.length = uint32_t(bits.Read(length_bits));
                    m.offset = cur;
                    cur += m.length;
                    m.crc = uint16_t(bits.Read(16));
                    break;
                case 4:   // stored as it is
                    m.length = hunk_bytes_;
                    m.offset = cur;
                    cur += m.length;
                    m.crc = uint16_t(bits.Read(16));
                    break;
                case 5:   // a copy of an earlier hunk
                    last_self = m.offset = bits.Read(self_bits);
                    break;
                case 6:
                    m.offset = last_parent = bits.Read(parent_bits);
                    break;
                case 10:   // SELF_1
                    ++last_self;
                    [[fallthrough]];
                case 9:    // SELF_0
                    m.type = 5;
                    m.offset = last_self;
                    break;
                case 11: case 12: case 13:
                    m.type = 6;   // parent hunks: refused when read
                    break;
                default:
                    why = "its map of hunks is damaged";
                    return false;
            }
        }
        (void)last_parent;
        if (bits.overrun()) {
            why = "its map of hunks is cut short";
            return false;
        }
        return true;
    }

    bool ReadTracks(uint64_t offset, std::string& why) {
        uint64_t chd_frame = 0;
        for (int guard = 0; offset != 0 && guard < 1000; ++guard) {
            uint8_t mh[16];
            if (!file_.Read(offset, mh, sizeof(mh))) {
                why = "its track list is cut short";
                return false;
            }
            const std::string tag(reinterpret_cast<const char*>(mh), 4);
            const uint32_t length = Be24(mh + 5);
            const uint64_t next = Be64(mh + 8);
            if (tag == "CHT2" || tag == "CHTR" || tag == "CHGD") {
                if (length > 1024) {
                    why = "its track list is damaged";
                    return false;
                }
                std::string text(length, '\0');
                if (!file_.Read(offset + 16, text.data(), length)) {
                    why = "its track list is cut short";
                    return false;
                }
                text.resize(std::strlen(text.c_str()));
                std::map<std::string, std::string> kv;
                size_t p = 0;
                while (p < text.size()) {
                    while (p < text.size() && text[p] == ' ') ++p;
                    const size_t e = text.find(' ', p);
                    const std::string item = text.substr(p, e == std::string::npos ? std::string::npos : e - p);
                    if (const size_t c = item.find(':'); c != std::string::npos) kv[item.substr(0, c)] = item.substr(c + 1);
                    if (e == std::string::npos) break;
                    p = e + 1;
                }
                ChdTrack t;
                const auto num = [&](const char* k) -> std::optional<uint32_t> {
                    auto it = kv.find(k);
                    if (it == kv.end() || it->second.empty() || it->second.size() > 9) return std::nullopt;
                    for (char c : it->second) {
                        if (c < '0' || c > '9') return std::nullopt;
                    }
                    return uint32_t(std::stoul(it->second));
                };
                const auto n = num("TRACK"), f = num("FRAMES");
                if (!n || !f || kv.count("TYPE") == 0 || *f > 10000000) {
                    why = "its track list is damaged";
                    return false;
                }
                if (*n < 1 || *n > 99 || tracks_.size() >= 99 ||
                    std::any_of(tracks_.begin(), tracks_.end(), [&](const ChdTrack& o) { return o.number == int(*n); })) {
                    why = "its track list is damaged (a CD has at most 99 tracks, each once)";
                    return false;
                }
                t.number = int(*n);
                t.type = kv["TYPE"];
                t.frames = *f;
                t.pregap = num("PREGAP").value_or(0);
                t.pregap_stored = kv.count("PGTYPE") != 0 && !kv["PGTYPE"].empty() && kv["PGTYPE"][0] == 'V';
                if (t.pregap_stored && t.pregap > t.frames) {
                    why = "its track list is damaged";
                    return false;
                }
                t.first_frame = chd_frame + (t.pregap_stored ? t.pregap : 0);
                chd_frame += t.frames + (4 - t.frames % 4) % 4;   // each track starts on 4 frames
                if (tag == "CHGD") gd_ = true;
                tracks_.push_back(t);
            } else if (tag == "CHCD") {
                why = "a CHD with the old binary track list; convert it again with a current chdman";
                return false;
            }
            offset = next;
        }
        if (tracks_.empty()) {
            why = "a CHD with no CD tracks (a hard disk or LaserDisc image?)";
            return false;
        }
        std::sort(tracks_.begin(), tracks_.end(), [](const ChdTrack& a, const ChdTrack& b) { return a.number < b.number; });
        if (uint64_t(map_.size()) * (hunk_bytes_ / kChdFrame) < chd_frame - 3) {
            why = "the CHD is shorter than its track list says";
            return false;
        }
        return true;
    }

    bool DecodeHunk(uint32_t hunk, uint8_t* sectors, std::string& why, int depth) {
        const MapEntry& m = map_[hunk];
        const uint32_t frames = hunk_bytes_ / kChdFrame;
        if (m.type == 5) {
            if (m.offset >= map_.size() || depth > 4 || m.offset == hunk) {
                why = "a damaged hunk copy";
                return false;
            }
            return DecodeHunk(uint32_t(m.offset), sectors, why, depth + 1);
        }
        if (m.type == 6) {
            why = "a CHD that needs its parent CHD";
            return false;
        }
        if (m.length == 0 || m.length > hunk_bytes_ + 4096) {   // a compressed hunk is never much bigger
            why = "a hunk is damaged";
            return false;
        }
        std::vector<uint8_t> src(m.length);
        if (!file_.Read(m.offset, src.data(), src.size())) {
            why = "a hunk is cut short or missing (the file is damaged or incomplete)";
            return false;
        }
        if (m.type == 4) {
            if (Crc16(src.data(), src.size()) != m.crc) {
                why = "a hunk is damaged (its check does not match)";
                return false;
            }
            for (uint32_t f = 0; f < frames; ++f) std::memcpy(sectors + size_t(f) * kSector, src.data() + size_t(f) * kChdFrame, kSector);
            return true;
        }
        const std::string codec(codecs_[m.type], 4);
        const size_t sector_bytes = size_t(frames) * kSector;
        const size_t sub_bytes = size_t(frames) * (kChdFrame - kSector);
        std::vector<uint8_t> subcode(sub_bytes);
        if (codec == "cdfl") {
            // FLAC from the first byte, the subcode (deflate) straight after it; samples
            // big-endian, as CHD keeps them.
            std::vector<int16_t> pcm(size_t(frames) * kSamplesPerFrame * 2);
            FlacFrames flac(src.data(), src.size());
            if (!flac.Decode(pcm.data(), pcm.size() / 2)) {
                why = "a hunk is damaged (its FLAC audio does not decode)";
                return false;
            }
            for (size_t i = 0; i < pcm.size(); ++i) {
                sectors[i * 2] = uint8_t(uint16_t(pcm[i]) >> 8);
                sectors[i * 2 + 1] = uint8_t(pcm[i]);
            }
            const size_t at = flac.consumed();
            if (at > src.size() || !Inflate(src.data() + at, src.size() - at, subcode.data(), sub_bytes).Run()) {
                why = "a hunk is damaged (its subcode does not decode)";
                return false;
            }
            return CheckHunk(m, sectors, subcode.data(), nullptr, why);
        }
        if (codec == "cdlz" || codec == "cdzl") {
            const size_t ecc_bytes = (frames + 7) / 8;
            const size_t len_bytes = hunk_bytes_ < 65536 ? 2 : 3;
            if (src.size() < ecc_bytes + len_bytes) {
                why = "a hunk is damaged";
                return false;
            }
            size_t base = Be16(src.data() + ecc_bytes);
            if (len_bytes == 3) base = (base << 8) | src[ecc_bytes + 2];
            const size_t head = ecc_bytes + len_bytes;
            if (base > src.size() - head) {
                why = "a hunk is damaged";
                return false;
            }
            const bool ok = codec == "cdlz" ? Lzma(src.data() + head, base, sectors, sector_bytes).Run()
                                            : Inflate(src.data() + head, base, sectors, sector_bytes).Run();
            if (!ok || !Inflate(src.data() + head + base, src.size() - head - base, subcode.data(), sub_bytes).Run()) {
                why = "a hunk is damaged (it does not decode)";
                return false;
            }
            return CheckHunk(m, sectors, subcode.data(), src.data(), why);
        }
        why = fmt::format("a CHD that uses the codec \"{}\", which this import does not read (cdlz, cdzl and "
                          "cdfl are read); chdman can make one without it",
                          Shown(std::string_view(codec.c_str(), std::strlen(codec.c_str()))));
        return false;
    }

    // The hunk as the format defines it (2448-byte frames: the sector, then the subcode; a frame
    // flagged in `ecc_flags` gets its sync bytes and error correction back) against the map's CRC.
    bool CheckHunk(const MapEntry& m, uint8_t* sectors, const uint8_t* subcode, const uint8_t* ecc_flags,
                   std::string& why) {
        static constexpr uint8_t kSync[12] = {0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00};
        const uint32_t frames = hunk_bytes_ / kChdFrame;
        uint16_t crc = 0xFFFF;
        uint8_t frame[kChdFrame];
        for (uint32_t f = 0; f < frames; ++f) {
            std::memcpy(frame, sectors + size_t(f) * kSector, kSector);
            std::memcpy(frame + kSector, subcode + size_t(f) * (kChdFrame - kSector), kChdFrame - kSector);
            if (ecc_flags && (ecc_flags[f / 8] & (1u << (f % 8)))) {
                std::memcpy(frame, kSync, sizeof(kSync));
                TheEcc().Generate(frame);
                std::memcpy(sectors + size_t(f) * kSector, frame, kSector);
            }
            crc = Crc16(frame, kChdFrame, crc);
        }
        if (crc != m.crc) {
            why = "a hunk is damaged (its check does not match)";
            return false;
        }
        return true;
    }

    InFile file_;
    char codecs_[4][4] = {};
    uint32_t hunk_bytes_ = 0, unit_bytes_ = 0;
    std::vector<MapEntry> map_;
    std::vector<ChdTrack> tracks_;
    bool gd_ = false;
    std::vector<uint8_t> cache_;
    uint64_t cached_ = UINT64_MAX;
};

class ChdDisc final : public Disc {
public:
    bool Load(const fs::path& path, std::string& why, const std::atomic<bool>* cancel) {
        if (!chd_.Open(path, why, cancel)) return false;
        format_ = "CHD";
        gd_rom_ = chd_.gd();
        uint32_t lba = 0;
        for (size_t i = 0; i < chd_.tracks().size(); ++i) {
            const Chd::ChdTrack& c = chd_.tracks()[i];
            Track t;
            t.number = c.number;
            t.audio = c.type == "AUDIO";
            t.frames = c.frames - (c.pregap_stored ? c.pregap : 0);
            if (gd_rom_) {
                // A GD-ROM. The GD-ROM format fixes where its first three tracks are: track 1 at 0
                // and track 2 at 600 (the low-density area), track 3 at 45000 (the start of the
                // high-density area, where the game's file system is). The import reads only
                // track 3's data, which matches the .gdi made from the same disc byte for byte.
                // A later track (games with more than three) is placed straight after the one
                // before it, as chdman stores them; not tried on such a disc.
                if (c.number == 1) lba = 0;
                else if (c.number == 2) lba = 600;
                else if (c.number == 3) lba = 45000;
                t.lba = lba;
                lba += t.frames;
            } else {
                lba += c.pregap;   // the pregap is on the disc whether or not the CHD keeps it
                t.lba = lba;
                lba += t.frames;
            }
            uint32_t user = 0;
            if (c.type == "MODE1_RAW" || c.type == "MODE1/2352") user = 16;
            else if (c.type == "MODE2_RAW" || c.type == "MODE2_FORM_MIX" || c.type == "MODE2/2352") user = 24;
            else if (c.type == "MODE2") user = 8;   // 2336 bytes: the subheader, then the data
            // (MODE1 and MODE2_FORM1 keep the 2048 data bytes alone, from 0)
            tracks_.push_back(t);
            user_offset_.push_back(user);
            audio_big_endian_.push_back(1);
        }
        return true;
    }

protected:
    bool ReadRaw(size_t track, uint64_t frame, uint8_t* out, std::string& why) override {
        return chd_.ReadFrame(chd_.tracks()[track].first_frame + frame, out, why);
    }

private:
    Chd chd_;
};

// =============================================================================================
// .cue and .gdi: tracks in files of raw sectors.

struct FileTrack {
    size_t file = 0;            // index into the disc's files
    uint64_t byte_offset = 0;   // of INDEX 01 in that file
    uint32_t sector_size = 0;
};

class FileDisc final : public Disc {
public:
    bool LoadCue(const fs::path& cue, std::string& why) {
        format_ = "cue";
        std::string text;
        if (!ReadText(cue, text, why)) return false;
        struct CueTrack {
            int number;
            std::string mode;
            size_t file;
            std::optional<uint32_t> index0, index1;   // frames into the file
            uint32_t pregap = 0;
            bool high_density;
        };
        std::vector<CueTrack> cts;
        std::vector<fs::path> paths;
        std::vector<bool> motorola;
        bool high_density = false;
        size_t line_no = 0;
        size_t pos = 0;
        while (pos <= text.size()) {
            size_t end = text.find('\n', pos);
            if (end == std::string::npos) end = text.size();
            std::string line = text.substr(pos, end - pos);
            pos = end + 1;
            ++line_no;
            if (!line.empty() && line.back() == '\r') line.pop_back();
            std::vector<std::string> tok = Tokens(line);
            if (tok.empty()) continue;
            const std::string cmd = Lower(tok[0]);
            if (cmd == "rem") {
                if (Lower(line).find("high-density area") != std::string::npos) high_density = true;
            } else if (cmd == "file") {
                if (tok.size() < 3) return Bad(why, line_no);
                const std::string kind = Lower(tok.back());
                if (kind != "binary" && kind != "motorola") {
                    why = fmt::format("the cue names a {} file (\"{}\"); only BINARY files (.bin) are read",
                                      Shown(tok.back()), Shown(tok[1]));
                    return false;
                }
                fs::path p;
                if (!PlainFile(cue, tok[1], p, why)) return false;
                paths.push_back(p);
                motorola.push_back(kind == "motorola");
            } else if (cmd == "track") {
                if (tok.size() < 3 || paths.empty() || cts.size() >= 99) return Bad(why, line_no);
                if (const int n = std::atoi(tok[1].c_str()); n < 1 || n > 99) return Bad(why, line_no);
                cts.push_back({std::atoi(tok[1].c_str()), Lower(tok[2]), paths.size() - 1, {}, {}, 0, high_density});
            } else if (cmd == "index") {
                if (tok.size() < 3 || cts.empty()) return Bad(why, line_no);
                const auto t = Msf(tok[2]);
                if (!t) return Bad(why, line_no);
                const int which = std::atoi(tok[1].c_str());
                if (which == 0) cts.back().index0 = *t;
                else if (which == 1) cts.back().index1 = *t;
            } else if (cmd == "pregap") {
                if (tok.size() < 2 || cts.empty()) return Bad(why, line_no);
                const auto t = Msf(tok[1]);
                if (!t) return Bad(why, line_no);
                cts.back().pregap = *t;
            }
        }
        if (cts.empty()) {
            why = "the cue lists no tracks";
            return false;
        }
        if (!OpenFiles(paths, why)) return false;
        // Byte positions: within a file, walk the tracks in order (each one's sectors are its own size).
        for (size_t i = 0; i < cts.size(); ++i) {
            const CueTrack& c = cts[i];
            const uint32_t size = SectorSize(c.mode);
            if (size == 0) {
                why = fmt::format("the cue's track {} is of a kind not read ({})", c.number, Shown(c.mode));
                return false;
            }
            if (!c.index1) {
                why = fmt::format("the cue's track {} has no INDEX 01", c.number);
                return false;
            }
            if (c.index0 && *c.index0 > *c.index1) {
                why = fmt::format("the cue's track {} has its INDEX 00 after its INDEX 01", c.number);
                return false;
            }
            // The byte where this track's INDEX 01 is: the previous track of the same file ends at
            // this one's INDEX 00 (or 01), in the previous track's sector size.
            uint64_t at = 0;
            if (i > 0 && cts[i - 1].file == c.file) {
                const FileTrack& prev = ft_[i - 1];
                const uint32_t prev_start = *cts[i - 1].index1;
                const uint32_t this_start = c.index0.value_or(*c.index1);
                if (this_start < prev_start) {
                    why = fmt::format("the cue's track {} starts before the one before it", c.number);
                    return false;
                }
                const uint64_t prev_end = prev.byte_offset + uint64_t(this_start - prev_start) * prev.sector_size;
                at = prev_end + uint64_t(*c.index1 - this_start) * size;
                tracks_[i - 1].frames = this_start - prev_start;
            } else {
                at = uint64_t(*c.index1) * size;
            }
            if (i > 0 && cts[i - 1].file != c.file) {
                // The previous file's last track runs to the end of its file.
                if (!CloseLast(i - 1, why)) return false;
            }
            if (c.high_density) gd_rom_ = true;
            Track t;
            t.number = c.number;
            t.audio = c.mode == "audio";
            tracks_.push_back(t);
            ft_.push_back({c.file, at, size});
            user_offset_.push_back(UserOffset(c.mode));
            audio_big_endian_.push_back(motorola[c.file] ? 1 : 0);
            if (at > files_[c.file]->size()) {
                why = fmt::format("the cue's track {} starts past the end of its file (the .bin is cut short)", c.number);
                return false;
            }
            // (the frames of this track are known once the next one is read)
            if (i + 1 < cts.size() && cts[i + 1].file == c.file) continue;
            if (!CloseLast(i, why)) return false;
        }
        // Where each track is on the disc: on from the one before, after its pregap (a PREGAP
        // line, or the sectors between its INDEX 00 and 01); the first track of a Dreamcast
        // cue's high-density area at 45000.
        for (size_t i = 0; i < tracks_.size(); ++i) {
            const uint32_t gap = cts[i].pregap + (*cts[i].index1 - cts[i].index0.value_or(*cts[i].index1));
            if (i == 0) tracks_[i].lba = gap;
            else if (cts[i].high_density && !cts[i - 1].high_density) tracks_[i].lba = 45000 + gap;
            else tracks_[i].lba = tracks_[i - 1].lba + tracks_[i - 1].frames + gap;
        }
        return true;
    }

    bool LoadGdi(const fs::path& gdi, std::string& why) {
        format_ = "gdi";
        gd_rom_ = true;
        std::string text;
        if (!ReadText(gdi, text, why)) return false;
        std::vector<std::string> lines;
        size_t pos = 0;
        while (pos < text.size()) {
            size_t end = text.find('\n', pos);
            if (end == std::string::npos) end = text.size();
            std::string line = text.substr(pos, end - pos);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (!Tokens(line).empty()) lines.push_back(line);
            pos = end + 1;
        }
        if (lines.empty()) {
            why = "the .gdi is empty";
            return false;
        }
        const int count = std::atoi(lines[0].c_str());
        if (count <= 0 || count > 99 || size_t(count) + 1 != lines.size()) {
            why = "the .gdi's track count does not match its lines";
            return false;
        }
        std::vector<fs::path> paths;
        struct G {
            int number;
            uint32_t lba;
            int type;
            uint32_t size;
        };
        std::vector<G> gs;
        for (int i = 1; i <= count; ++i) {
            const std::vector<std::string> tok = Tokens(lines[size_t(i)]);
            if (tok.size() < 6) return Bad(why, size_t(i) + 1);
            const G g{std::atoi(tok[0].c_str()), uint32_t(std::strtoul(tok[1].c_str(), nullptr, 10)), std::atoi(tok[2].c_str()),
                      uint32_t(std::strtoul(tok[3].c_str(), nullptr, 10))};
            if ((g.type != 0 && g.type != 4) || (g.size != 2352 && g.size != 2048) || (g.type == 0 && g.size != 2352) ||
                g.number < 1 || g.number > 99) {
                return Bad(why, size_t(i) + 1);
            }
            gs.push_back(g);
            fs::path p;
            if (!PlainFile(gdi, tok[4], p, why)) return false;
            paths.push_back(p);
        }
        if (!OpenFiles(paths, why)) return false;
        for (size_t i = 0; i < gs.size(); ++i) {
            const uint64_t bytes = files_[i]->size();
            if (bytes == 0 || bytes % gs[i].size != 0) {
                why = fmt::format("the .gdi's track {} file is not a whole number of sectors (cut short?)", gs[i].number);
                return false;
            }
            Track t;
            t.number = gs[i].number;
            t.audio = gs[i].type == 0;
            t.lba = gs[i].lba;
            t.frames = uint32_t(bytes / gs[i].size);
            tracks_.push_back(t);
            ft_.push_back({i, 0, gs[i].size});
            user_offset_.push_back(gs[i].size == 2048 ? 0 : 16);
            audio_big_endian_.push_back(0);
        }
        return true;
    }

protected:
    bool ReadRaw(size_t track, uint64_t frame, uint8_t* out, std::string& why) override {
        const FileTrack& f = ft_[track];
        if (!files_[f.file]->Read(f.byte_offset + frame * f.sector_size, out, f.sector_size)) {
            why = "a sector could not be read (the file is cut short?)";
            return false;
        }
        return true;
    }

private:
    static bool Bad(std::string& why, size_t line) {
        why = fmt::format("line {} of it is not understood", line);
        return false;
    }
    static bool ReadText(const fs::path& p, std::string& text, std::string& why) {
        std::error_code ec;
        const uint64_t size = fs::file_size(p, ec);
        if (ec || size > kMaxTextFile) {
            why = ec ? "it could not be read" : "it is far too long for a cue or gdi file";
            return false;
        }
        std::ifstream in(p, std::ios::binary);
        text.assign(size_t(size), '\0');
        if (!in.read(text.data(), std::streamsize(size))) {
            why = "it could not be read";
            return false;
        }
        if (text.find('\0') != std::string::npos) {
            why = "it is not a text file";
            return false;
        }
        return true;
    }
    static std::vector<std::string> Tokens(const std::string& line) {
        std::vector<std::string> out;
        size_t i = 0;
        while (i < line.size()) {
            while (i < line.size() && std::isspace(static_cast<unsigned char>(line[i]))) ++i;
            if (i >= line.size()) break;
            if (line[i] == '"') {
                const size_t e = line.find('"', i + 1);
                out.push_back(line.substr(i + 1, e == std::string::npos ? std::string::npos : e - i - 1));
                i = e == std::string::npos ? line.size() : e + 1;
            } else {
                size_t e = i;
                while (e < line.size() && !std::isspace(static_cast<unsigned char>(line[e]))) ++e;
                out.push_back(line.substr(i, e - i));
                i = e;
            }
        }
        return out;
    }
    static std::optional<uint32_t> Msf(const std::string& s) {
        unsigned m = 0, sec = 0, f = 0;
        char tail = 0;
        if (std::sscanf(s.c_str(), "%u:%u:%u%c", &m, &sec, &f, &tail) != 3 || sec >= 60 || f >= 75 || m > 99) return std::nullopt;
        return uint32_t((m * 60 + sec) * 75 + f);
    }
    static uint32_t SectorSize(const std::string& mode) {
        if (mode == "audio" || mode == "mode1/2352" || mode == "mode2/2352") return 2352;
        if (mode == "mode1/2048") return 2048;
        if (mode == "mode2/2336") return 2336;
        return 0;
    }
    static uint32_t UserOffset(const std::string& mode) {
        if (mode == "mode1/2352") return 16;
        if (mode == "mode2/2352") return 24;
        if (mode == "mode2/2336") return 8;
        return 0;
    }
    // A file a cue or gdi names must be a plain file name in that file's own folder: no folder
    // separator, no drive or share, no "." or "..", no control characters, well-formed UTF-8.
    // Checked on the text, before anything touches the file system with it (a name such as
    // \\host\share\x.bin would otherwise make Windows connect to that host).
    static bool PlainFile(const fs::path& list, const std::string& name, fs::path& out, std::string& why) {
        bool ok = !name.empty() && name.size() <= 255 && name != "." && name != ".." && name.back() != '.' &&
                  name.back() != ' ';
        for (size_t i = 0; ok && i < name.size(); ++i) {
            const unsigned char c = static_cast<unsigned char>(name[i]);
            if (c < 32 || c == 127 || c == '/' || c == '\\' || c == ':') ok = false;
            if (c >= 0x80) {   // a UTF-8 sequence: its length from the lead byte, then continuation bytes
                const int extra = (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : -1;
                if (extra < 0 || i + size_t(extra) >= name.size()) {
                    ok = false;
                    break;
                }
                for (int k = 1; ok && k <= extra; ++k) ok = (static_cast<unsigned char>(name[i + size_t(k)]) & 0xC0) == 0x80;
                i += size_t(extra);
            }
        }
        if (!ok) {
            why = fmt::format("it names a file that is not a plain file name beside it (\"{}\"); the track files must "
                              "be in the same folder",
                              Shown(name));
            return false;
        }
        try {
            out = list.parent_path() / rex::to_path(name);
        } catch (const std::exception&) {
            why = fmt::format("it names a file this system cannot open (\"{}\")", Shown(name));
            return false;
        }
        return true;
    }
    bool OpenFiles(const std::vector<fs::path>& paths, std::string& why) {
        if (paths.size() > 99) {
            why = "it names more files than a disc has tracks";
            return false;
        }
        for (const fs::path& p : paths) {
            auto f = std::make_unique<InFile>();
            std::error_code ec;
            if (!fs::is_regular_file(p, ec) || !f->Open(p, cancel_)) {
                why = fmt::format("a file it names is not there: {}", Shown(rex::path_to_utf8(p.filename())));
                return false;
            }
            files_.push_back(std::move(f));
        }
        return true;
    }
    // The track `i` runs to the end of its file.
    bool CloseLast(size_t i, std::string& why) {
        const FileTrack& f = ft_[i];
        const uint64_t bytes = files_[f.file]->size();
        if (bytes < f.byte_offset || (bytes - f.byte_offset) % f.sector_size != 0) {
            why = fmt::format("track {}'s file is not a whole number of sectors (the .bin is cut short?)", tracks_[i].number);
            return false;
        }
        tracks_[i].frames = uint32_t((bytes - f.byte_offset) / f.sector_size);
        return true;
    }

    std::vector<std::unique_ptr<InFile>> files_;
    std::vector<FileTrack> ft_;
};

}  // namespace

// =============================================================================================

std::unique_ptr<Disc> Disc::Open(const fs::path& path, std::string& why, const std::atomic<bool>* cancel) {
    std::error_code ec;
    if (!fs::is_regular_file(path, ec)) {
        why = "the file is not there";
        return nullptr;
    }
    std::string ext;
    for (char c : rex::path_to_utf8(path.extension())) ext.push_back(char(std::tolower(static_cast<unsigned char>(c))));
    if (ext == ".chd") {
        auto d = std::make_unique<ChdDisc>();
        d->cancel_ = cancel;
        if (!d->Load(path, why, cancel)) return nullptr;
        return d;
    }
    if (ext == ".cue") {
        auto d = std::make_unique<FileDisc>();
        d->cancel_ = cancel;
        if (!d->LoadCue(path, why)) return nullptr;
        return d;
    }
    if (ext == ".gdi") {
        auto d = std::make_unique<FileDisc>();
        d->cancel_ = cancel;
        if (!d->LoadGdi(path, why)) return nullptr;
        return d;
    }
    why = "not a disc image this import reads (.chd, .cue or .gdi)";
    return nullptr;
}

bool Disc::ReadData(uint32_t lba, uint8_t* out, std::string& why) {
    for (size_t i = 0; i < tracks_.size(); ++i) {
        const Track& t = tracks_[i];
        if (t.audio || lba < t.lba || lba - t.lba >= t.frames) continue;
        uint8_t raw[kSector];
        if (!ReadRaw(i, lba - t.lba, raw, why)) return false;
        std::memcpy(out, raw + user_offset_[i], 2048);
        return true;
    }
    why = fmt::format("sector {} is in no data track", lba);
    return false;
}

bool Disc::ReadAudio(size_t track, uint32_t first, uint32_t count, int16_t* out, std::string& why) {
    if (track >= tracks_.size() || !tracks_[track].audio || first > tracks_[track].frames ||
        count > tracks_[track].frames - first) {
        why = "not an audio track, or past its end";
        return false;
    }
    uint8_t raw[kSector];
    for (uint32_t f = 0; f < count; ++f) {
        if (!ReadRaw(track, uint64_t(first) + f, raw, why)) return false;
        int16_t* o = out + size_t(f) * kSamplesPerFrame * 2;
        for (uint32_t i = 0; i < kSamplesPerFrame * 2; ++i) {
            const uint8_t* b = raw + i * 2;
            o[i] = int16_t(audio_big_endian_[track] ? (b[0] << 8) | b[1] : b[0] | (b[1] << 8));
        }
    }
    return true;
}

bool Disc::ListIso(uint32_t pvd_lba, std::vector<IsoFile>& files, std::string& why) {
    uint8_t pvd[2048];
    if (!ReadData(pvd_lba, pvd, why)) return false;
    if (pvd[0] != 1 || std::memcmp(pvd + 1, "CD001", 5) != 0) {
        why = "no ISO 9660 file system where one should be";
        return false;
    }
    struct Dir {
        uint32_t lba, size;
        std::string prefix;
        int depth;
    };
    std::vector<Dir> todo{{Le32(pvd + 156 + 2), Le32(pvd + 156 + 10), "", 0}};
    // Bounded however the folders point at each other: every record counts (".." too), no
    // folder is read twice, at most kMaxSectors sectors in all, and a stop is looked at often.
    constexpr size_t kMaxEntries = 20000;
    constexpr size_t kMaxSectors = 65536;
    size_t entries = 0, sectors_read = 0;
    std::set<uint32_t> visited;
    std::vector<uint8_t> sector(2048);
    while (!todo.empty()) {
        const Dir d = todo.back();
        todo.pop_back();
        if (d.size > 4 * 1024 * 1024) {
            why = "a folder of the disc's file system is damaged";
            return false;
        }
        if (!visited.insert(d.lba).second) continue;
        for (uint32_t s = 0; s < (d.size + 2047) / 2048; ++s) {
            if (cancel_ && cancel_->load()) {
                why = "stopped";
                return false;
            }
            if (++sectors_read > kMaxSectors) {
                why = "the disc's file system is far too large (damaged or not a game disc)";
                return false;
            }
            if (!ReadData(d.lba + s, sector.data(), why)) return false;
            size_t p = 0;
            while (p < 2048) {
                const uint8_t len = sector[p];
                if (len == 0) break;   // the rest of this sector is padding
                if (len < 34 || p + len > 2048 || 33 + sector[p + 32] > len) {
                    why = "a folder of the disc's file system is damaged";
                    return false;
                }
                const uint8_t* r = sector.data() + p;
                p += len;
                if (++entries > kMaxEntries) {
                    why = "the disc's file system has far too many files";
                    return false;
                }
                const uint8_t name_len = r[32];
                if (name_len == 1 && (r[33] == 0 || r[33] == 1)) continue;   // "." and ".."
                std::string name(reinterpret_cast<const char*>(r + 33), name_len);
                if (const size_t semi = name.find(';'); semi != std::string::npos) name.resize(semi);
                for (char& c : name) c = char(std::toupper(static_cast<unsigned char>(c)));
                const uint32_t lba = Le32(r + 2), size = Le32(r + 10);
                if (r[25] & 2) {
                    if (d.depth < 8) todo.push_back({lba, size, d.prefix + name + "/", d.depth + 1});
                } else {
                    files.push_back({d.prefix + name, lba, size});
                }
            }
        }
    }
    return true;
}

}  // namespace dt_disc
