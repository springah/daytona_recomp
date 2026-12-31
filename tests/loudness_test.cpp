// The loudness of a song and its levelling (src/dt_loudness.h), by themselves, with no game:
//   clang++ -std=c++20 -O2 -I src tests/loudness_test.cpp src/dt_loudness.cpp -o t && ./t
// The tones and what they must read are the first five signals of EBU Tech 3341.

#include "dt_loudness.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace dt_loudness;
using Song = std::vector<float>;   // two channels

static int g_failed = 0;
static void Near(double is, double wanted, double by, const char* what) {
    if (!(std::fabs(is - wanted) <= by)) {
        ++g_failed;
        std::printf("WRONG: %s: %.3f, wanted %.3f\n", what, is, wanted);
    }
}
static void Is(bool right, const char* what) {
    if (!right) {
        ++g_failed;
        std::printf("WRONG: %s\n", what);
    }
}
static void Tone(Song& s, uint32_t rate, double seconds, double db, double hz = 1000) {
    const size_t from = s.size() / 2, n = size_t(seconds * rate);
    for (size_t i = 0; i < n; ++i) {
        const float v = float(std::pow(10, db / 20) * std::sin(2 * 3.14159265358979 * hz * double(from + i) / rate));
        s.push_back(v);
        s.push_back(v);
    }
}
static double Loudness(const Song& s, uint32_t rate) { return Measure(s.data(), s.size() / 2, 2, rate); }
static double Peak(const Song& s) {
    double p = 0;
    for (const float v : s) p = std::max(p, std::fabs(double(v)));
    return 20 * std::log10(p);
}

int main() {
    constexpr Limits kLimits = {.target_lufs = -12, .max_gain_db = 12, .max_held_db = 6, .ceiling_db = -1, .silence_lufs = -60};
    for (const uint32_t rate : {22050u, 44100u, 48000u}) {
        struct Part {
            double seconds, db;
        };
        const std::vector<std::vector<Part>> signals = {{{20, -23}},
                                                        {{10, -36}, {60, -23}, {10, -36}},
                                                        {{10, -72}, {10, -36}, {60, -23}, {10, -36}, {10, -72}},
                                                        {{20, -26}, {20.1, -20}, {20, -26}}};
        for (const auto& parts : signals) {
            Song s;
            for (const Part& p : parts) Tone(s, rate, p.seconds, p.db);
            Near(Loudness(s, rate), -23, 0.1, "a signal of -23 LUFS");
        }
        Song s;
        Tone(s, rate, 20, -33);
        Near(Loudness(s, rate), -33, 0.1, "a signal of -33 LUFS");
        Song left;
        for (size_t i = 0; i < s.size(); i += 2) left.push_back(s[i]);
        Near(Measure(left.data(), left.size(), 1, rate), Loudness(s, rate), 0.001, "one channel, as two that are the same");

        // Louder and quieter than the target, with room for the peaks: only the gain.
        for (const double db : {-20.0, -13.0, -4.0}) {
            Song t;
            Tone(t, rate, 5, db);
            const Result r = Level(t, t.size() / 2, 2, rate, kLimits);
            Near(Loudness(t, rate), -12, 0.05, "levelled");
            Near(r.gain_db, -12 - db, 0.1, "the gain");
            Is(r.held_db == 0, "no limiter where there is room");
        }
        // Never up by more than the most.
        Song quiet;
        Tone(quiet, rate, 5, -40);
        Near(Level(quiet, quiet.size() / 2, 2, rate, kLimits).gain_db, 12, 0.001, "a quiet song's gain");
        Near(Loudness(quiet, rate), -28, 0.1, "a quiet song");
        // A quiet tone with short loud beats: up to the target, no sample over the ceiling, the tone
        // between two beats as loud as the gain says.
        Song beats;
        Tone(beats, rate, 10, -18);
        for (size_t f = 0; f < beats.size() / 2; ++f) {
            if (f % rate < rate / 100) beats[2 * f] = beats[2 * f + 1] *= 7;   // 17 dB
        }
        const Song before = beats;
        const Result r = Level(beats, beats.size() / 2, 2, rate, kLimits);
        Near(Loudness(beats, rate), -12, 0.2, "a song with beats");
        Near(r.after, Loudness(beats, rate), 0.01, "what Level says of its result");
        Is(r.held_db > 1 && r.held_db <= 6.01, "the beats are held back, within bounds");
        Is(Peak(beats) <= -1 + 1e-4, "no sample over the ceiling");
        double most = 0;
        for (size_t f = rate * 9 / 10; f < rate * 99 / 100; ++f) most = std::max(most, std::fabs(double(beats[2 * f]) / before[2 * f]));
        Near(20 * std::log10(most), r.gain_db, 0.2, "the level between two beats");
        // Peaks that would need more than that: the song stays under the target.
        Song sharp(size_t(rate) * 10, 0.0f);
        for (size_t f = 0; f < sharp.size() / 2; f += rate / 2) sharp[2 * f] = sharp[2 * f + 1] = 0.9f;
        Near(Level(sharp, sharp.size() / 2, 2, rate, kLimits).held_db, 6, 0.01, "sharp peaks are held back by the most");
        Is(Peak(sharp) <= -1 + 1e-4, "no sharp peak over the ceiling");
        // Nothing, next to nothing, and a very short one.
        Song none(size_t(rate) * 4, 0.0f);
        Is(Level(none, none.size() / 2, 2, rate, kLimits).gain_db == 0, "silence stays");
        Song hiss;
        Tone(hiss, rate, 2, -65);
        Is(Level(hiss, hiss.size() / 2, 2, rate, kLimits).gain_db == 0, "near silence stays");
        Song empty;
        Is(Level(empty, 0, 2, rate, kLimits).gain_db == 0, "no song at all");
        Song brief;
        Tone(brief, rate, 0.1, -20);
        Level(brief, brief.size() / 2, 2, rate, kLimits);
        Near(Loudness(brief, rate), -12, 0.1, "a tenth of a second");
    }
    std::printf(g_failed ? "%d WRONG\n" : "all right\n", g_failed);
    return g_failed != 0;
}
