// How loud a song sounds, and bringing it to a wanted loudness (dt_loudness.cpp): the custom
// soundtrack's levelling (dt_music.cpp). Knows nothing of the game or of files, so it is tested by
// itself (tests/loudness_test.cpp).
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace dt_loudness {

// What Measure says of a song with nothing in it to hear.
constexpr double kNothing = -200.0;

// The integrated loudness (ITU-R BS.1770-4: K-weighted, gated) in LUFS of interleaved samples. One
// channel counts as two that are the same, as it is heard from two speakers.
double Measure(const float* samples, size_t frames, uint32_t channels, uint32_t rate);

struct Limits {
    double target_lufs;    // as loud as this ...
    double max_gain_db;    // ... never raised by more than this ...
    double max_held_db;    // ... nor so far that the limiter has to hold a peak back by more than this
    double ceiling_db;     // no sample above this, in dB of full scale
    double silence_lufs;   // a song under this is left as it is
};

struct Result {
    double before = kNothing;   // LUFS
    double after = kNothing;
    double gain_db = 0.0;       // what the whole song was raised (or lowered) by
    double held_db = 0.0;       // the most a peak was held back by; 0 when the limiter had nothing to do
};

// Brings the song (`frames` frames of `samples`, interleaved) to the target, in place.
Result Level(std::vector<float>& samples, size_t frames, uint32_t channels, uint32_t rate, const Limits& limits);

}  // namespace dt_loudness
