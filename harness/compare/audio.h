// Judge layer 3, audio: how different two recordings sound, scored as a
// distance between their short-time Fourier transforms (STFT).
//
// Each channel is cut into overlapping frames; each frame is weighted with a
// periodic Hann window (0.5 - 0.5 cos(2 pi i / window)) and transformed.
// Frame k starts at sample k * hop. There is one frame if the recording fits
// in a window, and otherwise as many as it takes to reach the last sample;
// the last frame is padded with silence.
//
// A frame is then described by the level of each frequency bin in decibels
// above a floor, where a full-scale sine is 0 dB and anything under the
// floor counts as silence. The distance between two frames is
//
//     sum over bins |a - b|  /  (sum over bins (a + b)  +  bins * quiet_db)
//
// which is 0 for equal frames and nears 1 when a sound is in one frame and
// not in the other. The quiet_db term keeps two almost silent frames from
// scoring high over a trace of noise. Levels ignore phase, so a shift of a
// few samples scores low and a shift of many frames scores high.
//
// Known limit: the window gives the first few and the last few samples of a
// recording almost no weight, so a difference only there scores near zero.
// Padding the ends was tried and rejected: it makes a recording that starts
// or ends mid-sound score high for a shift of one sample. Compare whole
// runs, not short pieces.
#pragma once

#include <cstdint>
#include <span>
#include <string>

namespace spode::compare {

struct AudioOptions {
    std::uint32_t window = 1024;  // samples per frame; a power of two, at least 4
    std::uint32_t hop = 256;      // samples from one frame to the next; 1 to `window`
    double floor_db = -80;        // from -200 to -1
    double quiet_db = 0.25;       // from 0 to 100
};

struct AudioScore {
    // Frame distances are between 0 (same) and 1. Every channel's frames count.
    double mean = 0;         // over all frames
    double worst_frame = 0;  // the highest; finds a click that `mean` averages away
    std::uint64_t frames = 0;
};

// Compares two recordings of 16-bit samples with `channels` interleaved
// channels (the layout of a golden's AUDIO records, joined over ticks).
// Returns false and sets `error` if an option is out of range, channels is
// zero, the recordings differ in length or the length is not a whole number
// of sample frames. Identical recordings score exactly zero; so do two empty
// ones, with `frames` zero.
bool compare_audio(std::span<const std::int16_t> reference, std::span<const std::int16_t> test, std::uint8_t channels,
                   const AudioOptions& options, AudioScore& score, std::string& error);

}  // namespace spode::compare
