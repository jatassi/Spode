#include "thresholds.h"

#include <charconv>
#include <cstdint>

namespace spode::compare {
namespace {

template <typename T>
bool parse_number(std::string_view text, T& out) {
    const auto [end, code] = std::from_chars(text.data(), text.data() + text.size(), out);
    return code == std::errc() && end == text.data() + text.size();
}

std::string_view trimmed(std::string_view s) {
    const char* const blank = " \t\r";
    const auto first = s.find_first_not_of(blank);
    if (first == std::string_view::npos) return {};
    return s.substr(first, s.find_last_not_of(blank) - first + 1);
}

}  // namespace

bool parse_thresholds(std::string_view text, Thresholds& out, std::string& error) {
    out = {};
    struct Field {
        std::string_view key;
        double* real;
        std::uint32_t* whole;
        bool is_max;
        bool seen = false;
    };
    Field fields[] = {
        {"image.pixels_per_degree", &out.image.pixels_per_degree, nullptr, false},
        {"image.tile", nullptr, &out.image.tile, false},
        {"image.mean_max", &out.image_mean_max, nullptr, true},
        {"image.worst_tile_max", &out.image_worst_tile_max, nullptr, true},
        {"audio.window", nullptr, &out.audio.window, false},
        {"audio.hop", nullptr, &out.audio.hop, false},
        {"audio.floor_db", &out.audio.floor_db, nullptr, false},
        {"audio.quiet_db", &out.audio.quiet_db, nullptr, false},
        {"audio.mean_max", &out.audio_mean_max, nullptr, true},
        {"audio.worst_frame_max", &out.audio_worst_frame_max, nullptr, true},
    };
    int line_number = 0;
    while (!text.empty()) {
        const auto newline = text.find('\n');
        const std::string_view line = trimmed(text.substr(0, newline));
        text.remove_prefix(newline == std::string_view::npos ? text.size() : newline + 1);
        ++line_number;
        if (line.empty() || line.front() == '#') continue;
        const std::string where = "line " + std::to_string(line_number) + ": ";
        const auto gap = line.find_first_of(" \t");
        const std::string_view key = line.substr(0, gap);
        const std::string_view value = gap == std::string_view::npos ? std::string_view{} : trimmed(line.substr(gap));
        Field* field = nullptr;
        for (Field& f : fields)
            if (f.key == key) field = &f;
        if (!field) {
            error = where + "unknown key " + std::string(key);
            return false;
        }
        if (field->seen) {
            error = where + "repeated key " + std::string(key);
            return false;
        }
        field->seen = true;
        const bool ok = field->real ? parse_number(value, *field->real) : parse_number(value, *field->whole);
        if (!ok || (field->is_max && !(*field->real >= 0 && *field->real <= 1))) {
            error = where + "bad value for " + std::string(key);
            return false;
        }
    }
    for (const Field& f : fields)
        if (!f.seen) {
            error = "missing key " + std::string(f.key);
            return false;
        }
    // Let each comparison judge its own options, on the smallest input.
    const std::uint8_t pixel[3] = {};
    ImageScore image_score;
    AudioScore audio_score;
    std::string why;
    if (!compare_images(pixel, pixel, 1, 1, out.image, image_score, why) ||
        !compare_audio({}, {}, 1, out.audio, audio_score, why)) {
        error = why;
        return false;
    }
    return true;
}

bool passes(const ImageScore& score, const Thresholds& t) {
    return score.mean <= t.image_mean_max && score.worst_tile <= t.image_worst_tile_max;
}

bool passes(const AudioScore& score, const Thresholds& t) {
    return score.mean <= t.audio_mean_max && score.worst_frame <= t.audio_worst_frame_max;
}

}  // namespace spode::compare
