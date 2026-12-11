// Tests for the image comparison. No captured frames are stored in the
// repository; every image here is drawn in code.
#include "image.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "thresholds.h"

using namespace spode::compare;
using Pixels = std::vector<std::uint8_t>;

static int failures = 0;

static void check(bool ok, const char* what, int line) {
    if (!ok) std::printf("FAIL line %d: %s\n", line, what), ++failures;
}
#define CHECK(cond) check((cond), #cond, __LINE__)

static const std::uint32_t kW = 96, kH = 64;

// A color ramp with a fine texture in blue and, if wanted, a filled disk.
static Pixels scene(bool with_disk = true, std::uint8_t r = 220, std::uint8_t g = 40, std::uint8_t b = 40) {
    Pixels p(kW * kH * 3);
    for (std::uint32_t y = 0; y < kH; ++y)
        for (std::uint32_t x = 0; x < kW; ++x) {
            std::uint8_t* q = &p[(y * kW + x) * 3];
            q[0] = static_cast<std::uint8_t>(x * 255 / (kW - 1));
            q[1] = static_cast<std::uint8_t>(y * 255 / (kH - 1));
            q[2] = static_cast<std::uint8_t>(((x ^ y) & 15) * 17);
            const int dx = static_cast<int>(x) - 30, dy = static_cast<int>(y) - 30;
            if (with_disk && dx * dx + dy * dy <= 100) q[0] = r, q[1] = g, q[2] = b;
        }
    return p;
}

// Every byte moved by -1, 0 or +1, chosen by a fixed random sequence.
static Pixels with_noise(Pixels p) {
    std::uint32_t s = 12345;
    for (std::uint8_t& v : p) {
        s = s * 1664525u + 1013904223u;
        v = static_cast<std::uint8_t>(std::clamp(static_cast<int>(v) + static_cast<int>((s >> 16) % 3) - 1, 0, 255));
    }
    return p;
}

static Pixels brighter(Pixels p) {
    for (std::uint8_t& v : p) v = static_cast<std::uint8_t>(std::min(v + 1, 255));
    return p;
}

static Pixels shifted_right(const Pixels& p, std::uint32_t n) {
    Pixels out(p.size());
    for (std::uint32_t y = 0; y < kH; ++y)
        for (std::uint32_t x = 0; x < kW; ++x)
            std::copy_n(&p[(y * kW + (x < n ? 0 : x - n)) * 3], 3, &out[(y * kW + x) * 3]);
    return out;
}

static Pixels red_blue_swapped(Pixels p) {
    for (std::size_t i = 0; i < p.size(); i += 3) std::swap(p[i], p[i + 2]);
    return p;
}

static std::uint64_t fnv1a(const Pixels& p) {
    std::uint64_t h = 0xcbf29ce484222325u;
    for (std::uint8_t v : p) h = (h ^ v) * 0x100000001b3u;
    return h;
}

static bool compare(const Pixels& a, const Pixels& b, ImageScore& score, std::vector<float>* map = nullptr,
                    ImageOptions options = {}) {
    std::string error;
    return compare_images(a, b, kW, kH, options, score, error, map);
}

static bool near(double got, double want) { return std::fabs(got - want) < 2e-4; }

// What NVIDIA's reference implementation (the flip-evaluator package, 1.7)
// gives for each test image against scene(). `hash` ties each image here to
// the one the reference was given; the tile scores were taken from the
// reference's error map with a separate script.
struct Case {
    const char* name;
    Pixels image;
    bool small;  // a change the judge should let through
    std::uint64_t hash;
    double mean, worst_tile, max, at_disk, at_origin;
};

static std::vector<Case> cases() {
    const Pixels ref = scene();
    return {
        {"noise", with_noise(ref), true, 0x0a11a32cd97cc1f4u, 0.014009, 0.020983, 0.048251, 0.010558, 0.012694},
        {"brighter", brighter(ref), true, 0x10e239bbce0dd2eeu, 0.039149, 0.045549, 0.051828, 0.036701, 0.028055},
        {"recolored disk", scene(true, 200, 60, 40), false, 0x9d087c5d9a6b53c0u, 0.017029, 0.136462, 0.284264, 0.263162, 0.0},
        {"missing disk", scene(false), false, 0xcae58acfd64347bdu, 0.057967, 0.449945, 0.962479, 0.944006, 0.0},
        {"shifted", shifted_right(ref, 6), false, 0xfce8091fc19e558cu, 0.422172, 0.517930, 0.958726, 0.292125, 0.082131},
        {"red and blue swapped", red_blue_swapped(ref), false, 0xf366ff62519f6f80u, 0.616013, 0.846044, 0.970590, 0.956429, 0.103498},
    };
}

static void test_identical_images_score_zero() {
    const Pixels ref = scene();
    ImageScore score{1, 1, 1};
    std::vector<float> map;
    CHECK(compare(ref, ref, score, &map));
    CHECK(score.mean == 0 && score.worst_tile == 0 && score.max == 0);
    CHECK(map.size() == kW * kH);
    CHECK(std::all_of(map.begin(), map.end(), [](float e) { return e == 0; }));
}

static void test_matches_the_reference_implementation() {
    const Pixels ref = scene();
    CHECK(fnv1a(ref) == 0xdadb37bebf037f68u);
    for (const Case& c : cases()) {
        ImageScore score;
        std::vector<float> map;
        CHECK(fnv1a(c.image) == c.hash);
        CHECK(compare(ref, c.image, score, &map));
        const bool ok = near(score.mean, c.mean) && near(score.worst_tile, c.worst_tile) && near(score.max, c.max) &&
                        near(map[30 * kW + 30], c.at_disk) && near(map[0], c.at_origin);
        if (!ok)
            std::printf("%s: mean %.6f worst_tile %.6f max %.6f at_disk %.6f at_origin %.6f\n", c.name, score.mean,
                        score.worst_tile, score.max, map[30 * kW + 30], map[0]);
        CHECK(ok);
        // The measure does not care which image is called the reference.
        ImageScore back;
        CHECK(compare(c.image, ref, back));
        CHECK(near(back.mean, score.mean) && near(back.worst_tile, score.worst_tile) && near(back.max, score.max));
    }
}

static void test_options_change_the_score() {
    const Pixels ref = scene(), missing = scene(false);
    ImageScore score;
    // A viewer at 30 pixels per degree; values from the reference again.
    CHECK(compare(ref, missing, score, nullptr, {.pixels_per_degree = 30}));
    CHECK(near(score.mean, 0.052667) && near(score.worst_tile, 0.421017) && near(score.max, 0.964546));
    // One 20-pixel tile holds all of the disk but its last row and column.
    CHECK(compare(ref, missing, score, nullptr, {.tile = 20}));
    CHECK(near(score.worst_tile, 0.741369));
    // One tile over everything is the mean.
    CHECK(compare(ref, missing, score, nullptr, {.tile = 1000}));
    CHECK(score.worst_tile == score.mean);
}

// The point of the tile score: every small change scores below every large
// one, with room for a threshold between them. The mean cannot do this (the
// brighter image has a higher mean than the recolored disk).
static void test_small_changes_score_below_large_ones() {
    const Pixels ref = scene();
    double largest_small = 0, smallest_large = 1;
    for (const Case& c : cases()) {
        ImageScore score;
        CHECK(compare(ref, c.image, score));
        CHECK(score.worst_tile > 0);
        if (c.small) largest_small = std::max(largest_small, score.worst_tile);
        else smallest_large = std::min(smallest_large, score.worst_tile);
    }
    std::printf("worst tile: small changes up to %.4f, large changes from %.4f\n", largest_small, smallest_large);
    CHECK(largest_small * 2 < smallest_large);
}

static void test_a_local_change_stays_local() {
    const Pixels ref = scene();
    ImageScore score;
    std::vector<float> map;
    CHECK(compare(ref, scene(false), score, &map));
    // Nothing differs far from the disk, and the worst pixel is on it.
    CHECK(map[0] == 0 && map[kW * kH - 1] == 0 && map[30 * kW + 80] == 0);
    const std::size_t worst = static_cast<std::size_t>(std::max_element(map.begin(), map.end()) - map.begin());
    const int dx = static_cast<int>(worst % kW) - 30, dy = static_cast<int>(worst / kW) - 30;
    CHECK(dx * dx + dy * dy <= 100);
    CHECK(map[worst] == static_cast<float>(score.max));
}

static void test_bad_input_is_rejected() {
    const Pixels ref = scene();
    ImageScore score;
    std::string error;
    Pixels shorter(ref.begin(), ref.end() - 1);
    CHECK(!compare_images(ref, shorter, kW, kH, {}, score, error) && !error.empty());
    CHECK(!compare_images(shorter, ref, kW, kH, {}, score, error));
    CHECK(!compare_images(ref, ref, kW + 1, kH, {}, score, error));
    CHECK(!compare_images({}, {}, 0, 0, {}, score, error));
    CHECK(!compare_images(ref, ref, kW, kH, {.tile = 0}, score, error));
    for (double ppd : {0.0, -1.0, 3.9, 1000.1, std::nan(""), HUGE_VAL})
        CHECK(!compare_images(ref, ref, kW, kH, {.pixels_per_degree = ppd}, score, error));
}

static void test_the_whole_viewing_range_gives_a_score() {
    const Pixels ref = scene(), missing = scene(false);
    for (double ppd : {4.0, 1000.0}) {
        ImageScore score;
        CHECK(compare(ref, missing, score, nullptr, {.pixels_per_degree = ppd}));
        CHECK(score.mean > 0.01 && score.mean <= score.worst_tile && score.worst_tile <= score.max && score.max <= 1);
    }
}

static void test_tiny_images_work() {
    // Smaller than the filters in both directions.
    const Pixels a = {0, 0, 0, 255, 255, 255}, b = {0, 0, 0, 0, 0, 0};
    ImageScore score;
    std::string error;
    CHECK(compare_images(a, b, 2, 1, {}, score, error));
    CHECK(score.mean > 0.1 && score.max <= 1.0 && score.max >= score.worst_tile && score.worst_tile >= score.mean);
    CHECK(compare_images(a, b, 1, 2, {}, score, error));
    CHECK(score.mean > 0.1 && score.max <= 1.0);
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
    const Pixels ref = scene();
    ImageScore same;
    CHECK(compare(ref, ref, same, nullptr, t.image) && passes(same, t));
    for (const Case& c : cases()) {
        ImageScore score;
        CHECK(compare(ref, c.image, score, nullptr, t.image));
        const bool right = passes(score, t) == c.small;
        std::printf("%-22s %s change, %s%s\n", c.name, c.small ? "small" : "large", passes(score, t) ? "passes" : "fails",
                    right ? "" : "  <-- WRONG SIDE");
        CHECK(right);
    }
}

int main(int argc, char** argv) {
    test_identical_images_score_zero();
    test_matches_the_reference_implementation();
    test_options_change_the_score();
    test_small_changes_score_below_large_ones();
    test_a_local_change_stays_local();
    test_bad_input_is_rejected();
    test_the_whole_viewing_range_gives_a_score();
    test_tiny_images_work();
    if (argc > 1) test_known_changes_fall_on_the_right_side(argv[1]);
    if (failures == 0) std::printf("compare image: all tests passed\n");
    return failures == 0 ? 0 : 1;
}
