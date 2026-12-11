// Tests for the thresholds reader. The values here are made up for the
// tests; the real ones are in gates/.
#include "thresholds.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <utility>

using namespace spode::compare;

static int failures = 0;

static void check(bool ok, const char* what, int line) {
    if (!ok) std::printf("FAIL line %d: %s\n", line, what), ++failures;
}
#define CHECK(cond) check((cond), #cond, __LINE__)

static const std::string kGood =
    "# a comment\n"
    "image.pixels_per_degree 30.5\n"
    "image.tile 8\n"
    "\n"
    "image.mean_max 0.25\n"
    "image.worst_tile_max\t0.5  \r\n"
    "  audio.window 512\n"
    "audio.hop 128\n"
    "audio.floor_db -70\n"
    "audio.quiet_db 0.5\n"
    "audio.mean_max 0.125\n"
    "audio.worst_frame_max 1";  // no newline at the end

static std::string replaced(std::string text, const std::string& from, const std::string& to) {
    const auto at = text.find(from);
    if (at == std::string::npos) std::printf("FAIL: test text lacks '%s'\n", from.c_str()), ++failures;
    else text.replace(at, from.size(), to);
    return text;
}

static bool fails_with(const std::string& text, const std::string& message) {
    Thresholds t;
    std::string error;
    if (parse_thresholds(text, t, error)) return false;
    if (error.find(message) == std::string::npos) std::printf("got error: %s\n", error.c_str());
    return error.find(message) != std::string::npos;
}

static void test_reads_every_key() {
    Thresholds t;
    std::string error;
    CHECK(parse_thresholds(kGood, t, error));
    CHECK(t.image.pixels_per_degree == 30.5 && t.image.tile == 8);
    CHECK(t.image_mean_max == 0.25 && t.image_worst_tile_max == 0.5);
    CHECK(t.audio.window == 512 && t.audio.hop == 128 && t.audio.floor_db == -70 && t.audio.quiet_db == 0.5);
    CHECK(t.audio_mean_max == 0.125 && t.audio_worst_frame_max == 1);
    // Real values may be written as a decimal or with an exponent.
    CHECK(parse_thresholds(replaced(kGood, "image.mean_max 0.25", "image.mean_max 2.5e-1"), t, error));
    CHECK(t.image_mean_max == 0.25);
    // A failed read of other text does not leave old values behind.
    CHECK(!parse_thresholds("image.tile 9", t, error));
    CHECK(t.image.tile == 9 && t.image_mean_max == 0 && t.audio.window == AudioOptions{}.window);
}

static void test_rejects_bad_files() {
    CHECK(fails_with("", "missing key image.pixels_per_degree"));
    CHECK(fails_with(replaced(kGood, "audio.hop 128\n", ""), "missing key audio.hop"));
    CHECK(fails_with(replaced(kGood, "audio.worst_frame_max 1", ""), "missing key audio.worst_frame_max"));
    CHECK(fails_with(kGood + "\nimage.tile 8", "line 13: repeated key image.tile"));
    CHECK(fails_with(replaced(kGood, "image.tile", "image.tiles"), "line 3: unknown key image.tiles"));
    CHECK(fails_with(replaced(kGood, "audio.hop 128", "audio.hop"), "line 8: bad value for audio.hop"));
    for (const char* bad : {"128.5", "-1", "0x80", "128 samples", "1e2", "99999999999"})
        CHECK(fails_with(replaced(kGood, "audio.hop 128", std::string("audio.hop ") + bad), "bad value for audio.hop"));
    for (const char* bad : {"abc", "0.25x", "0.25 0.5", "nan", "-0.01", "1.01", "inf"})
        CHECK(fails_with(replaced(kGood, "image.mean_max 0.25", std::string("image.mean_max ") + bad),
                         "line 5: bad value for image.mean_max"));
    // Every mark must be from 0 to 1, and both ends are allowed.
    const std::pair<const char*, const char*> marks[] = {{"image.mean_max 0.25", "image.mean_max"},
                                                         {"image.worst_tile_max\t0.5", "image.worst_tile_max"},
                                                         {"audio.mean_max 0.125", "audio.mean_max"},
                                                         {"audio.worst_frame_max 1", "audio.worst_frame_max"}};
    for (const auto& [line, key] : marks) {
        for (const char* bad : {"-0.001", "1.001", "nan", "inf"})
            CHECK(fails_with(replaced(kGood, line, std::string(key) + " " + bad), std::string("bad value for ") + key));
        for (const char* good : {"0", "1"}) {
            Thresholds t;
            std::string error;
            CHECK(parse_thresholds(replaced(kGood, line, std::string(key) + " " + good), t, error));
        }
    }
    // Options the comparisons refuse.
    CHECK(fails_with(replaced(kGood, "30.5", "3"), "pixels per degree"));
    CHECK(fails_with(replaced(kGood, "image.tile 8", "image.tile 0"), "tile size"));
    CHECK(fails_with(replaced(kGood, "audio.window 512", "audio.window 500"), "window"));
    CHECK(fails_with(replaced(kGood, "audio.hop 128", "audio.hop 513"), "hop"));
    CHECK(fails_with(replaced(kGood, "-70", "0"), "floor_db"));
    CHECK(fails_with(replaced(kGood, "audio.quiet_db 0.5", "audio.quiet_db 101"), "quiet_db"));
}

static void test_passes_needs_every_score_within() {
    Thresholds t;
    std::string error;
    CHECK(parse_thresholds(kGood, t, error));
    CHECK(passes(ImageScore{0, 0, 0}, t));
    CHECK(passes(ImageScore{0.25, 0.5, 1}, t));  // at the marks; the worst pixel has none
    CHECK(!passes(ImageScore{0.26, 0.5, 1}, t));
    CHECK(!passes(ImageScore{0.25, 0.51, 1}, t));
    CHECK(!passes(ImageScore{std::nan(""), 0, 0}, t));
    CHECK(!passes(ImageScore{0, std::nan(""), 0}, t));

    t.audio_worst_frame_max = 0.5;
    CHECK(passes(AudioScore{0, 0, 0}, t));
    CHECK(passes(AudioScore{0.125, 0.5, 9}, t));
    CHECK(!passes(AudioScore{0.126, 0.5, 9}, t));
    CHECK(!passes(AudioScore{0.125, 0.51, 9}, t));
    CHECK(!passes(AudioScore{std::nan(""), 0, 9}, t));
    CHECK(!passes(AudioScore{0, std::nan(""), 9}, t));
}

int main() {
    test_reads_every_key();
    test_rejects_bad_files();
    test_passes_needs_every_score_within();
    if (failures == 0) std::printf("compare thresholds: all tests passed\n");
    return failures == 0 ? 0 : 1;
}
