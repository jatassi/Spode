// The pass marks for judge layer 3: the options the two comparisons run with
// and the highest scores that still pass. The values live in a text file
// under gates/, which only the operator approves; nothing here supplies a
// default.
//
// The file has one "key value" pair per line. Blank lines and lines starting
// with '#' are skipped. Every key below must appear exactly once:
//
//     image.pixels_per_degree  image.tile   image.mean_max  image.worst_tile_max
//     audio.window  audio.hop  audio.floor_db  audio.quiet_db
//     audio.mean_max  audio.worst_frame_max
#pragma once

#include <string>
#include <string_view>

#include "audio.h"
#include "image.h"

namespace spode::compare {

struct Thresholds {
    ImageOptions image;
    double image_mean_max = 0, image_worst_tile_max = 0;
    AudioOptions audio;
    double audio_mean_max = 0, audio_worst_frame_max = 0;
};

// Reads the text of a thresholds file. Returns false and sets `error` (with
// the line number where there is one) on an unknown, repeated or missing
// key, a value that is not a number (a decimal or exponent form for real
// values, digits only for tile, window and hop), an option the comparisons
// would refuse, or a `_max` outside 0 to 1. `out` starts from the defaults
// on every call, so nothing is left over from an earlier read.
bool parse_thresholds(std::string_view text, Thresholds& out, std::string& error);

// Whether a score is within the thresholds. A score that is not a number
// does not pass.
bool passes(const ImageScore& score, const Thresholds& thresholds);
bool passes(const AudioScore& score, const Thresholds& thresholds);

}  // namespace spode::compare
