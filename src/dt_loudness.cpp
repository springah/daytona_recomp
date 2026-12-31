// How loud a song sounds, and bringing it to a wanted loudness. See dt_loudness.h.

#include "dt_loudness.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace dt_loudness {
namespace {

// The limiter looks this far ahead and is fully down by the time a peak arrives; it lets go again
// with this time constant, slow enough that neither a bass note's own wave nor a drum beat is
// heard to move the level.
constexpr double kLookAheadSeconds = 0.005;
constexpr double kReleaseSeconds = 0.2;

double FromDb(double db) { return std::pow(10.0, db / 20.0); }
double ToDb(double factor) { return 20.0 * std::log10(factor); }

struct Biquad {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
};

// BS.1770's two filters, given there as numbers for 48 kHz only: the same analogue filters, worked
// out for any rate (at 48 kHz these come out as the standard's numbers).
Biquad HeadShelf(double rate) {
    const double f = std::min(1681.974450955533, 0.45 * rate), q = 0.7071752369554196;
    const double k = std::tan(std::numbers::pi * f / rate), high = FromDb(3.999843853973347);
    const double band = std::pow(high, 0.4996667741545416), a0 = 1 + k / q + k * k;
    return {(high + band * k / q + k * k) / a0, 2 * (k * k - high) / a0, (high - band * k / q + k * k) / a0,
            2 * (k * k - 1) / a0, (1 - k / q + k * k) / a0};
}
Biquad LowCut(double rate) {
    const double q = 0.5003270373238773, k = std::tan(std::numbers::pi * std::min(38.13547087602444, 0.45 * rate) / rate);
    const double a0 = 1 + k / q + k * k;
    return {1, -2, 1, 2 * (k * k - 1) / a0, (1 - k / q + k * k) / a0};
}

double Lufs(double power) { return power > 0 ? -0.691 + 10 * std::log10(power) : kNothing; }

// The loudness of what `at(frame, channel)` gives.
template <typename At>
double MeasureOf(const At& at, size_t frames, uint32_t channels, uint32_t rate) {
    if (frames == 0 || channels == 0 || rate == 0) return kNothing;
    const Biquad one = HeadShelf(rate), two = LowCut(rate);
    // The power of each tenth of a second; the standard's blocks of 400 ms, one every 100 ms, are
    // four of them each. (A song shorter than a block is one block.)
    const size_t step = std::max<size_t>(1, rate / 10);
    std::vector<double> steps(frames < 4 * step ? 1 : frames / step);
    const size_t each = steps.size() == 1 ? frames : step;
    for (uint32_t c = 0; c < channels; ++c) {
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0;   // the first filter's states, then the second's
        for (size_t s = 0; s < steps.size(); ++s) {
            double sum = 0;
            for (size_t f = s * each; f < (s + 1) * each; ++f) {
                const double x = at(f, c);
                const double y = one.b0 * x + x1;
                x1 = one.b1 * x - one.a1 * y + x2;
                x2 = one.b2 * x - one.a2 * y;
                const double z = two.b0 * y + y1;
                y1 = two.b1 * y - two.a1 * z + y2;
                y2 = two.b2 * y - two.a2 * z;
                sum += z * z;
            }
            steps[s] += sum / double(each) * (channels == 1 ? 2 : 1);
        }
    }
    std::vector<double> blocks;
    if (steps.size() < 4) {
        blocks = steps;
    } else {
        for (size_t s = 0; s + 4 <= steps.size(); ++s) blocks.push_back((steps[s] + steps[s + 1] + steps[s + 2] + steps[s + 3]) / 4);
    }
    // Twice gated: what is as good as silent does not count, then what is 10 LU under the rest.
    const auto mean_over = [&blocks](double gate) {
        double sum = 0;
        size_t n = 0;
        for (const double b : blocks) {
            if (Lufs(b) <= gate) continue;
            sum += b;
            ++n;
        }
        return n ? Lufs(sum / double(n)) : kNothing;
    };
    const double rough = mean_over(-70);
    return rough == kNothing ? kNothing : mean_over(std::max(-70.0, rough - 10));
}

// How far each frame is turned down so that the song, times `gain`, stays under `ceiling`: a factor
// of 1 or less for each. Returns the smallest.
float HoldBack(const std::vector<float>& s, size_t frames, uint32_t channels, uint32_t rate, double gain, double ceiling,
               std::vector<float>& hold) {
    hold.resize(frames);
    for (size_t f = 0; f < frames; ++f) {
        double peak = 0;
        for (uint32_t c = 0; c < channels; ++c) peak = std::max(peak, std::fabs(double(s[f * channels + c])));
        peak *= gain;
        hold[f] = peak > ceiling ? float(ceiling / peak) : 1.0f;
    }
    // The smallest of each frame and the ones up to `ahead` after it. (`queue`: the frames that can
    // still be the smallest, from the end of the song backwards; a ring, as no more than `ahead`
    // are in it.)
    const size_t ahead = std::max<size_t>(1, size_t(kLookAheadSeconds * rate));
    struct Entry {
        size_t frame;
        float value;
    };
    std::vector<Entry> queue(ahead + 1);
    size_t first = 0, last = 0;   // [first, last), counted without end
    for (size_t f = frames; f-- > 0;) {
        while (last > first && queue[(last - 1) % queue.size()].value >= hold[f]) --last;
        queue[last++ % queue.size()] = {f, hold[f]};
        while (queue[first % queue.size()].frame >= f + ahead) ++first;
        hold[f] = queue[first % queue.size()].value;
    }
    // Slowly up again, and down in a straight line over the look-ahead: the mean of the last `ahead`
    // values, each of which already knows of the peak, so the mean is down in time.
    const double up = 1 - std::exp(-1 / (kReleaseSeconds * rate));
    std::vector<double> recent(ahead, frames ? hold[0] : 1.0f);
    double now = recent[0], sum = now * double(ahead);
    float least = 1.0f;
    for (size_t f = 0; f < frames; ++f) {
        now = std::min<double>(hold[f], now + (1 - now) * up);
        sum += now - recent[f % ahead];
        recent[f % ahead] = now;
        hold[f] = float(std::min(1.0, sum / double(ahead)));
        least = std::min(least, hold[f]);
    }
    return least;
}

}  // namespace

double Measure(const float* samples, size_t frames, uint32_t channels, uint32_t rate) {
    return MeasureOf([&](size_t f, uint32_t c) { return double(samples[f * channels + c]); }, frames, channels, rate);
}

Result Level(std::vector<float>& s, size_t frames, uint32_t channels, uint32_t rate, const Limits& limits) {
    Result r;
    r.before = r.after = Measure(s.data(), frames, channels, rate);
    double peak = 0;
    for (size_t i = 0; i < frames * channels; ++i) peak = std::max(peak, std::fabs(double(s[i])));
    if (!std::isfinite(r.before) || !std::isfinite(peak) || peak <= 0 || r.before < limits.silence_lufs) return r;

    const double ceiling = FromDb(limits.ceiling_db);
    const double most = std::min(FromDb(limits.max_gain_db), ceiling / peak * FromDb(limits.max_held_db));
    double gain = std::min(FromDb(limits.target_lufs - r.before), most);
    std::vector<float> hold;
    if (gain * peak > ceiling) {
        // Holding peaks back takes a little of the loudness with it: made up for, in a few rounds.
        for (int round = 0;; ++round) {
            r.held_db = -ToDb(HoldBack(s, frames, channels, rate, gain, ceiling, hold));
            r.after = MeasureOf([&](size_t f, uint32_t c) { return s[f * channels + c] * gain * hold[f]; }, frames, channels, rate);
            const double missing = limits.target_lufs - r.after;
            if (missing < 0.1 || gain >= most || round == 3) break;
            gain = std::min(gain * FromDb(missing), most);
        }
    } else {
        r.after = r.before + ToDb(gain);
    }
    for (size_t f = 0; f < frames; ++f) {
        const double g = hold.empty() ? gain : gain * hold[f];
        for (uint32_t c = 0; c < channels; ++c) {
            float& v = s[f * channels + c];
            v = float(std::clamp(v * g, -ceiling, ceiling));   // (the limiter keeps under it but for rounding)
        }
    }
    r.gain_db = ToDb(gain);
    return r;
}

}  // namespace dt_loudness
