#include "audio.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <complex>
#include <numbers>
#include <vector>

namespace spode::compare {
namespace {

using Complex = std::complex<double>;

// In-place radix-2 fast Fourier transform; the size is a power of two.
void fft(std::vector<Complex>& a) {
    const std::size_t n = a.size();
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (std::size_t len = 2; len <= n; len <<= 1) {
        const double angle = -2.0 * std::numbers::pi / static_cast<double>(len);
        for (std::size_t start = 0; start < n; start += len)
            for (std::size_t k = 0; k < len / 2; ++k) {
                const Complex w = std::polar(1.0, angle * static_cast<double>(k));
                const Complex u = a[start + k], v = a[start + k + len / 2] * w;
                a[start + k] = u + v;
                a[start + k + len / 2] = u - v;
            }
    }
}

struct Framer {
    const AudioOptions& options;
    std::vector<double> hann;
    std::vector<Complex> work;

    explicit Framer(const AudioOptions& o) : options(o), hann(o.window), work(o.window) {
        for (std::uint32_t i = 0; i < o.window; ++i)
            hann[i] = 0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * i / o.window);
    }

    // Levels, in decibels above the floor, of the frame of one channel that
    // starts at sample frame `start`. `levels` gets window / 2 + 1 bins.
    void levels_of(std::span<const std::int16_t> samples, std::uint8_t channels, std::uint8_t channel,
                   std::uint64_t start, std::vector<double>& levels) {
        const std::uint64_t count = samples.size() / channels;
        for (std::uint32_t i = 0; i < options.window; ++i) {
            const std::uint64_t at = start + i;
            work[i] = at < count ? hann[i] * samples[at * channels + channel] / 32768.0 : 0.0;
        }
        fft(work);
        // The window's weights sum to window / 2, so a full-scale sine peaks at 1.
        const double scale = 4.0 / options.window;
        levels.resize(options.window / 2 + 1);
        for (std::size_t bin = 0; bin < levels.size(); ++bin) {
            const double magnitude = std::abs(work[bin]) * scale;
            const double db = magnitude > 0 ? 20.0 * std::log10(magnitude) : options.floor_db;
            levels[bin] = std::max(db, options.floor_db) - options.floor_db;
        }
    }
};

}  // namespace

bool compare_audio(std::span<const std::int16_t> reference, std::span<const std::int16_t> test, std::uint8_t channels,
                   const AudioOptions& options, AudioScore& score, std::string& error) {
    if (options.window < 4 || options.window > (1u << 20) || !std::has_single_bit(options.window)) {
        error = "window must be a power of two from 4 to 1048576";
        return false;
    }
    if (options.hop == 0 || options.hop > options.window) {
        error = "hop must be from 1 to the window size";
        return false;
    }
    if (!(options.floor_db < 0) || !std::isfinite(options.floor_db) || !(options.quiet_db >= 0) ||
        !std::isfinite(options.quiet_db)) {
        error = "floor_db must be below zero and quiet_db at least zero";
        return false;
    }
    if (channels == 0) {
        error = "channels must be above zero";
        return false;
    }
    if (reference.size() != test.size()) {
        error = "the recordings differ in length";
        return false;
    }
    if (reference.size() % channels != 0) {
        error = "the length is not a whole number of sample frames";
        return false;
    }
    score = {};
    const std::uint64_t count = reference.size() / channels;
    if (count == 0) return true;
    const std::uint64_t frames =
        count <= options.window ? 1 : (count - options.window + options.hop - 1) / options.hop + 1;
    Framer framer(options);
    std::vector<double> a, b;
    double total = 0;
    for (std::uint8_t channel = 0; channel < channels; ++channel)
        for (std::uint64_t frame = 0; frame < frames; ++frame) {
            const std::uint64_t start = frame * options.hop;
            framer.levels_of(reference, channels, channel, start, a);
            framer.levels_of(test, channels, channel, start, b);
            double difference = 0, level = 0;
            for (std::size_t bin = 0; bin < a.size(); ++bin) {
                difference += std::fabs(a[bin] - b[bin]);
                level += a[bin] + b[bin];
            }
            // Equal frames are zero even when both are silent and quiet_db is zero.
            const double distance =
                difference == 0 ? 0 : difference / (level + static_cast<double>(a.size()) * options.quiet_db);
            total += distance;
            score.worst_frame = std::max(score.worst_frame, distance);
        }
    score.frames = frames * channels;
    score.mean = total / static_cast<double>(score.frames);
    return true;
}

}  // namespace spode::compare
