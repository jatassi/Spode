// Tests for the audio comparison. No captured audio is stored in the
// repository; every recording here is made in code with whole-number math.
#include "audio.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

#include "thresholds.h"

using namespace spode::compare;
using Samples = std::vector<std::int16_t>;

static int failures = 0;

static void check(bool ok, const char* what, int line) {
    if (!ok) std::printf("FAIL line %d: %s\n", line, what), ++failures;
}
#define CHECK(cond) check((cond), #cond, __LINE__)

static const int kCount = 12000;

// The high 16 bits of each step of a fixed random sequence.
static std::vector<int> random_sequence(std::uint32_t seed, int count) {
    std::vector<int> out(count);
    for (int& v : out) seed = seed * 1664525u + 1013904223u, v = static_cast<int>(seed >> 16);
    return out;
}

static int triangle(int n, int period, int amplitude) {
    return 4 * amplitude * std::abs(2 * (n % period) - period) / (2 * period) - amplitude;
}

static std::int16_t clamped(int v) { return static_cast<std::int16_t>(std::clamp(v, -32768, 32767)); }

// Two triangle-wave notes, the second starting at sample 6000, over quiet
// noise. `delay` holds the notes back by that many samples.
static Samples song(int second_period = 73, int second_amplitude = 9000, int delay = 0) {
    const std::vector<int> hiss = random_sequence(777, kCount);
    Samples out(kCount);
    for (int n = 0; n < kCount; ++n) {
        const int m = std::max(n - delay, 0);
        const int note = n < delay ? 0 : m < 6000 ? triangle(m, 109, 12000) : triangle(m, second_period, second_amplitude);
        out[n] = clamped(note + hiss[n] % 601 - 300);
    }
    return out;
}

static Samples with_noise(Samples s) {
    const std::vector<int> r = random_sequence(4242, kCount);
    for (int n = 0; n < kCount; ++n) s[n] = clamped(s[n] + r[n] % 3 - 1);
    return s;
}

static Samples quieter(Samples s) {  // 99%, rounded down
    for (std::int16_t& v : s) v = static_cast<std::int16_t>((v * 99 + 3276800) / 100 - 32768);
    return s;
}

static Samples one_sample_late(const Samples& s) {
    Samples out(s);
    std::copy(s.begin(), s.end() - 1, out.begin() + 1);
    return out;
}

static Samples missing_second_note(Samples s) {
    const std::vector<int> hiss = random_sequence(777, kCount);
    for (int n = 6000; n < kCount; ++n) s[n] = clamped(hiss[n] % 601 - 300);
    return s;
}

static Samples clipped(Samples s) {
    for (std::int16_t& v : s) v = clamped(v * 8);
    return s;
}

static Samples with_click(Samples s) {
    for (int i = 0; i < 40; ++i) s[3000 + i] = i % 2 == 0 ? 20000 : -20000;
    return s;
}

static std::uint64_t fnv1a(const Samples& s) {  // over the little-endian bytes
    std::uint64_t h = 0xcbf29ce484222325u;
    for (std::int16_t v : s) {
        h = (h ^ (static_cast<std::uint16_t>(v) & 0xFF)) * 0x100000001b3u;
        h = (h ^ (static_cast<std::uint16_t>(v) >> 8)) * 0x100000001b3u;
    }
    return h;
}

static bool compare(const Samples& a, const Samples& b, AudioScore& score, std::uint8_t channels = 1,
                    AudioOptions options = {}) {
    std::string error;
    return compare_audio(a, b, channels, options, score, error);
}

static bool near(double got, double want) { return std::fabs(got - want) < 2e-6; }

// What a separate implementation of the header's definition (a script using
// numpy's FFT) gives for each recording against song(). `hash` ties each
// recording here to the one that script was given.
struct Case {
    const char* name;
    Samples samples;
    bool small;  // a change the judge should let through
    std::uint64_t hash;
    double mean, worst_frame;
};

static std::vector<Case> cases() {
    const Samples ref = song();
    return {
        {"noise", with_noise(ref), true, 0x24f41bcc23036301u, 0.001175, 0.001371},
        {"quieter", quieter(ref), true, 0x5ddd31d3d52a9e96u, 0.003603, 0.003883},
        {"one sample late", one_sample_late(ref), true, 0xf5849b71f802583eu, 0.001144, 0.004338},
        {"missing note", missing_second_note(ref), false, 0x82762f1c7a33b5cfu, 0.040649, 0.087524},
        {"other pitch", song(65), false, 0x4c4f1d4ed606bd14u, 0.065378, 0.135105},
        {"late start", song(73, 9000, 2000), false, 0xb5ea8d44536125d9u, 0.103845, 0.336347},
        {"clipped", clipped(ref), false, 0x8162bd9a1ef91383u, 0.368790, 0.402632},
        {"click", with_click(ref), false, 0xe365a718141b0657u, 0.031246, 0.467608},
    };
}

static void test_identical_recordings_score_zero() {
    const Samples ref = song();
    AudioScore score{1, 1, 0};
    CHECK(compare(ref, ref, score));
    CHECK(score.mean == 0 && score.worst_frame == 0 && score.frames == 44);
    // Silence against silence, with nothing added to the divisor.
    const Samples silence(5000, 0);
    CHECK(compare(silence, silence, score, 1, {.quiet_db = 0}));
    CHECK(score.mean == 0 && score.worst_frame == 0);
    // Nothing against nothing.
    score = {1, 1, 1};
    CHECK(compare({}, {}, score, 2));
    CHECK(score.mean == 0 && score.worst_frame == 0 && score.frames == 0);
}

static void test_matches_the_separate_implementation() {
    const Samples ref = song();
    CHECK(fnv1a(ref) == 0x77cc3a9b3c37c23au);
    for (const Case& c : cases()) {
        AudioScore score, back;
        CHECK(fnv1a(c.samples) == c.hash);
        CHECK(compare(ref, c.samples, score));
        const bool ok = near(score.mean, c.mean) && near(score.worst_frame, c.worst_frame) && score.frames == 44;
        if (!ok) std::printf("%s: mean %.6f worst_frame %.6f\n", c.name, score.mean, score.worst_frame);
        CHECK(ok);
        // The measure does not care which recording is called the reference.
        CHECK(compare(c.samples, ref, back));
        CHECK(back.mean == score.mean && back.worst_frame == score.worst_frame);
    }
}

static void test_small_changes_score_below_large_ones() {
    const Samples ref = song();
    double largest_small = 0, smallest_large = 1;
    for (const Case& c : cases()) {
        AudioScore score;
        CHECK(compare(ref, c.samples, score));
        CHECK(score.worst_frame > 0);
        if (c.small) largest_small = std::max(largest_small, score.worst_frame);
        else smallest_large = std::min(smallest_large, score.worst_frame);
    }
    std::printf("worst frame: small changes up to %.4f, large changes from %.4f\n", largest_small, smallest_large);
    CHECK(largest_small * 10 < smallest_large);
}

static Samples interleaved(const Samples& left, const Samples& right) {
    Samples out;
    for (std::size_t i = 0; i < left.size(); ++i) out.push_back(left[i]), out.push_back(right[i]);
    return out;
}

static void test_channels_and_options() {
    const Samples ref = song(), other = song(65);
    AudioScore score;
    // Only the right channel differs: twice the frames, half of them equal.
    CHECK(compare(interleaved(ref, ref), interleaved(ref, other), score, 2));
    CHECK(near(score.mean, 0.032689) && near(score.worst_frame, 0.135105) && score.frames == 88);
    // The left channel is not read as the right one.
    CHECK(compare(interleaved(ref, ref), interleaved(other, ref), score, 2));
    CHECK(near(score.mean, 0.032689) && near(score.worst_frame, 0.135105));
    // Every option changed; values from the separate implementation.
    CHECK(compare(ref, other, score, 1, {.window = 256, .hop = 100, .floor_db = -60, .quiet_db = 1}));
    CHECK(near(score.mean, 0.189840) && near(score.worst_frame, 0.411247) && score.frames == 119);
}

static void test_the_end_is_padded_with_silence() {
    const Samples ref = song(), loud = clipped(ref);
    AudioScore score;
    // Shorter than one window: one padded frame.
    CHECK(compare(Samples(ref.begin(), ref.begin() + 700), Samples(loud.begin(), loud.begin() + 700), score));
    CHECK(near(score.mean, 0.261033) && score.frames == 1);
    // One sample over a window: a second frame holds it.
    CHECK(compare(Samples(ref.begin(), ref.begin() + 1025), Samples(loud.begin(), loud.begin() + 1025), score));
    CHECK(near(score.mean, 0.326710) && near(score.worst_frame, 0.355868) && score.frames == 2);
    // Exactly one window: one frame.
    CHECK(compare(Samples(ref.begin(), ref.begin() + 1024), Samples(loud.begin(), loud.begin() + 1024), score));
    CHECK(score.frames == 1);
    // A change in the very last sample is seen.
    Samples changed = ref;
    changed.back() = 30000;
    CHECK(compare(ref, changed, score));
    CHECK(score.worst_frame > 0);
    // No extra frame when the last one ends exactly at the end.
    for (auto [count, frames] : {std::pair{1280, 2u}, std::pair{1281, 3u}, std::pair{1536, 3u}}) {
        CHECK(compare(Samples(ref.begin(), ref.begin() + count), Samples(loud.begin(), loud.begin() + count), score));
        CHECK(score.frames == frames && near(score.worst_frame, 0.364648));
    }
    CHECK(near(score.mean, 0.359085));
}

static void test_sound_against_silence_scores_high() {
    AudioScore score;
    CHECK(compare(song(), Samples(kCount, 0), score));
    CHECK(near(score.mean, 0.978966) && near(score.worst_frame, 0.986735));
    // The most negative sample value, which has no positive twin.
    CHECK(compare(Samples(2048, -32768), Samples(2048, 0), score));
    CHECK(near(score.mean, 0.564177) && near(score.worst_frame, 0.564177) && score.frames == 5);
}

// The limit written in audio.h: ten full-scale samples are plain in the
// middle of a recording and all but unseen at its very start.
static void test_a_click_at_the_edge_is_underweighted() {
    const Samples ref = song();
    auto with_click_at = [&](int at) {
        Samples s = ref;
        std::fill_n(s.begin() + at, 10, std::int16_t{32767});
        return s;
    };
    AudioScore score;
    CHECK(compare(ref, with_click_at(5000), score));
    CHECK(near(score.worst_frame, 0.431571));
    CHECK(compare(ref, with_click_at(0), score));
    CHECK(near(score.worst_frame, 0.001726));
    CHECK(compare(ref, with_click_at(kCount - 10), score));
    CHECK(near(score.worst_frame, 0.071757));
}

static void test_bad_input_is_rejected() {
    const Samples ref = song();
    AudioScore score;
    std::string error;
    CHECK(!compare_audio(ref, Samples(ref.begin(), ref.end() - 1), 1, {}, score, error) && !error.empty());
    CHECK(!compare_audio(ref, ref, 0, {}, score, error));
    CHECK(!compare_audio(ref, ref, 7, {}, score, error));  // 12000 is not a multiple of 7
    for (std::uint32_t window : {0u, 2u, 1000u, 1u << 21})
        CHECK(!compare_audio(ref, ref, 1, {.window = window, .hop = 1}, score, error));
    for (std::uint32_t hop : {0u, 1025u}) CHECK(!compare_audio(ref, ref, 1, {.hop = hop}, score, error));
    for (double floor : {-0.9, 0.0, -200.1, std::nan(""), -HUGE_VAL})
        CHECK(!compare_audio(ref, ref, 1, {.floor_db = floor}, score, error));
    for (double quiet : {-0.1, 100.1, std::nan(""), HUGE_VAL})
        CHECK(!compare_audio(ref, ref, 1, {.quiet_db = quiet}, score, error));
}

// Values from the separate implementation at both ends of each option.
static void test_the_ends_of_the_option_ranges_work() {
    const Samples ref = song(), loud = clipped(ref);
    const Samples a(ref.begin(), ref.begin() + 10), b(loud.begin(), loud.begin() + 10);
    AudioScore score;
    CHECK(compare(a, b, score, 1, {.window = 4, .hop = 1, .floor_db = -200, .quiet_db = 0}));
    CHECK(near(score.mean, 0.181788) && near(score.worst_frame, 0.187706) && score.frames == 7);
    CHECK(compare(a, b, score, 1, {.window = 4, .hop = 1, .floor_db = -1, .quiet_db = 100}));
    CHECK(near(score.mean, 0.026037) && near(score.worst_frame, 0.026037));
    CHECK(compare(a, b, score, 1, {.window = 4, .hop = 4}));
    CHECK(score.frames == 3 && score.mean > 0);
    // The largest window: the recording is a sliver at its faint edge.
    CHECK(compare(ref, loud, score, 1, {.window = 1u << 20, .hop = 1u << 20}));
    CHECK(score.frames == 1 && score.mean == 0);
}

// Run with the path of the thresholds file (gates/perceptual-thresholds.txt):
// every small change must pass its thresholds and every large one must not.
static void test_known_changes_fall_on_the_right_side(const char* path) {
    std::ifstream file(path, std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    Thresholds t;
    std::string error = "the file cannot be read";
    const bool read = file.good() && parse_thresholds(text, t, error);
    if (!read) std::printf("cannot use %s: %s\n", path, error.c_str());
    CHECK(read);
    if (!read) return;
    const Samples ref = song();
    AudioScore same;
    CHECK(compare(ref, ref, same, 1, t.audio) && passes(same, t));
    for (const Case& c : cases()) {
        AudioScore score;
        CHECK(compare(ref, c.samples, score, 1, t.audio));
        const bool right = passes(score, t) == c.small;
        std::printf("%-22s %s change, %s%s\n", c.name, c.small ? "small" : "large", passes(score, t) ? "passes" : "fails",
                    right ? "" : "  <-- WRONG SIDE");
        CHECK(right);
    }
}

int main(int argc, char** argv) {
    test_identical_recordings_score_zero();
    test_matches_the_separate_implementation();
    test_small_changes_score_below_large_ones();
    test_channels_and_options();
    test_the_end_is_padded_with_silence();
    test_sound_against_silence_scores_high();
    test_a_click_at_the_edge_is_underweighted();
    test_bad_input_is_rejected();
    test_the_ends_of_the_option_ranges_work();
    if (argc > 1) test_known_changes_fall_on_the_right_side(argv[1]);
    if (failures == 0) std::printf("compare audio: all tests passed\n");
    return failures == 0 ? 0 : 1;
}
