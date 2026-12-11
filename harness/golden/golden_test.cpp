// Tests for the golden reader and writer. No golden files are stored in the
// repository; every golden here is built in code from made-up data.
#include "golden.h"

#include <cstdio>
#include <string>
#include <vector>

#include "tape.h"

using namespace spode::golden;

static int failures = 0;

static void check(bool ok, const char* what, int line) {
    if (!ok) std::printf("FAIL line %d: %s\n", line, what), ++failures;
}
#define CHECK(cond) check((cond), #cond, __LINE__)

// The reference golden, laid out from docs/golden-format-v0.md (bytes
// produced by an independent script, not by this library). Offsets used by
// the tests below are noted on the right.
static const Bytes kReferenceBytes = {
    0x53, 0x50, 0x4F, 0x44, 0x47, 0x4F, 0x4C, 0x44,  // 0: magic
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,  // 8: version, flags
    0x05, 0x00, 0x72, 0x65, 0x63, 0x20, 0x31,  // 16: recorder "rec 1"
    0x8D, 0x00, 0x00, 0x00,  // 23: tape length
    0x53, 0x50, 0x4F, 0x44, 0x54, 0x41, 0x50, 0x45, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,  // 27: tape
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x07, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x80, 0x02, 0x00, 0x00, 0xE0, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0xE8,
    0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0xD0, 0x07, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0xFF, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xEB, 0x27, 0x59, 0x7D,
    0x02, 0x00, 0x00, 0x00,  // 168: state_count
    0x03, 0x00, 0x72, 0x6E, 0x67, 0x05, 0x00, 0x63, 0x6C, 0x6F, 0x63, 0x6B,  // 172: "rng", "clock"
    0x02, 0x00, 0x00, 0x00,  // 184: function_count
    0x02, 0x00, 0x66, 0x30, 0x02, 0x00, 0x66, 0x31,  // 188: "f0", "f1"
    0x80, 0xBB, 0x00, 0x00, 0x02,  // 196: sample_rate, channels
    0x01, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22,  // 201: TICK
    0x10, 0x01, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x01, 0x02, 0x03, 0x00, 0x00, 0x00, 0x00,  // 218: CALL f1
    0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x09,  // 234: CALL f0
    0x20, 0xBA, 0x02, 0x00, 0x00, 0x66, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,  // 248: FRAME counts
    0xA8, 0xA7, 0xA6, 0xA5, 0xA4, 0xA3, 0xA2, 0xA1, 0xB8, 0xB7, 0xB6, 0xB5, 0xB4, 0xB3, 0xB2, 0xB1, 0xC8, 0xC7, 0xC6, 0xC5, 0xC4, 0xC3, 0xC2, 0xC1,  // 269: FRAME hashes
    0x21, 0x02, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0xFF, 0x00, 0x00, 0x00, 0x80, 0xFF,  // 293: IMAGE 2 x 1
    0x30, 0x02, 0x00, 0x00, 0x00, 0x01, 0x00, 0xFF, 0xFF, 0xFF, 0x7F, 0x00, 0x80,  // 308: AUDIO 2 frames
    0x01, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,  // 321: TICK
    0xFF, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,  // 338: END tick_count 2
    0xDF, 0xA4, 0x99, 0xBB,  // 347: crc32
};

static Bytes tape_with_ticks(std::vector<std::uint64_t> dts) {
    spode::tape::Tape t;
    t.initial.rng_seed = 7;
    t.initial.width = 640;
    t.initial.height = 480;
    for (std::uint64_t dt : dts) t.ticks.push_back({dt, {}});
    Bytes bytes;
    std::string error;
    CHECK(spode::tape::encode(t, bytes, error));
    return bytes;
}

static Golden reference_golden() {
    Golden g;
    g.recorder = "rec 1";
    g.tape = tape_with_ticks({1000, 2000});
    g.state_names = {"rng", "clock"};
    g.functions = {"f0", "f1"};
    g.sample_rate = 48000;
    g.channels = 2;
    Tick first;
    first.state = {0x1111111111111111ull, 0x2222222222222222ull};
    first.calls = {Call{1, {1, 2, 3}, {}}, Call{0, {}, {9}}};
    first.frame = Frame{698, 102, 5, 4096, 0xA1A2A3A4A5A6A7A8ull, 0xB1B2B3B4B5B6B7B8ull, 0xC1C2C3C4C5C6C7C8ull};
    first.image = Image{2, 1, {255, 0, 0, 0, 128, 255}};
    first.audio = {1, -1, 32767, -32768};
    Tick second;
    second.state = {3, 4};
    g.ticks = {first, second};
    return g;
}

static bool decodes(const Bytes& b, Golden& out, std::string& error) {
    return decode(b.data(), b.size(), out, error);
}

// Recomputes the trailing checksum so a test can reach the check it targets.
static void fix_crc(Bytes& b) {
    std::uint32_t crc = spode::tape::crc32(b.data(), b.size() - 4);
    for (int i = 0; i < 4; ++i) b[b.size() - 4 + i] = static_cast<std::uint8_t>(crc >> (8 * i));
}

// Decoding `b` (checksum fixed up) must fail with `want`.
static void expect_rejects(Bytes b, const std::string& want, int line) {
    fix_crc(b);
    Golden out;
    std::string error;
    if (decodes(b, out, error) || error != want) {
        std::printf("FAIL line %d: want \"%s\", got \"%s\"\n", line, want.c_str(), error.c_str());
        ++failures;
    }
}

// The reference bytes with [from, to) replaced by `with`.
static Bytes spliced(std::size_t from, std::size_t to, const Bytes& with) {
    Bytes b(kReferenceBytes.begin(), kReferenceBytes.begin() + static_cast<std::ptrdiff_t>(from));
    b.insert(b.end(), with.begin(), with.end());
    b.insert(b.end(), kReferenceBytes.begin() + static_cast<std::ptrdiff_t>(to), kReferenceBytes.end());
    return b;
}
static Bytes slice(std::size_t from, std::size_t to) {
    return Bytes(kReferenceBytes.begin() + static_cast<std::ptrdiff_t>(from),
                 kReferenceBytes.begin() + static_cast<std::ptrdiff_t>(to));
}

static void test_reference() {
    Bytes encoded = {1, 2, 3};  // encode must replace what the buffer held
    std::string error;
    CHECK(encode(reference_golden(), encoded, error));
    CHECK(encoded == kReferenceBytes);

    Golden decoded;
    CHECK(decodes(kReferenceBytes, decoded, error));
    CHECK(decoded == reference_golden());
}

static void test_empty_golden() {
    Golden empty;
    empty.tape = tape_with_ticks({});
    Bytes encoded;
    std::string error;
    CHECK(encode(empty, encoded, error));
    CHECK(encoded.size() == 16 + 2 + 4 + empty.tape.size() + 4 + 4 + 5 + 1 + 8 + 4);
    Golden decoded;
    decoded.ticks.resize(3);  // decode must overwrite, not append
    CHECK(decodes(encoded, decoded, error));
    CHECK(decoded == empty);
}

// Every field takes part in equality and survives a round trip.
static void test_round_trip_sees_every_field() {
    const Golden base = reference_golden();
    std::vector<Golden> variants(22, base);
    variants[0].recorder = "rec 2";
    variants[1].tape = tape_with_ticks({1000, 2001});
    variants[2].state_names[1] = "time";
    variants[3].functions[0] = "g0";
    variants[4].functions.push_back("f2");
    variants[5].sample_rate = 44100;
    variants[6].channels = 1;
    variants[7].ticks[0].state[1] ^= 1;
    variants[8].ticks[1].state[0] ^= 1;
    variants[9].ticks[0].calls[0].function = 0;
    variants[10].ticks[0].calls[0].input[2] = 4;
    variants[11].ticks[0].calls[1].output.push_back(0);
    variants[12].ticks[0].calls.pop_back();
    variants[13].ticks[1].calls.push_back(Call{1, {}, {}});
    variants[14].ticks[0].frame->calls ^= 1;
    variants[15].ticks[0].frame->bytes ^= 1ull << 40;
    variants[16].ticks[0].frame->data_hash ^= 1;
    variants[17].ticks[0].frame.reset();
    variants[18].ticks[0].image = Image{1, 2, {255, 0, 0, 0, 128, 255}};
    variants[19].ticks[0].image->rgb[5] = 254;
    variants[20].ticks[0].image.reset();
    variants[21].ticks[0].audio = {1, -1};
    for (std::uint32_t Frame::*field : {&Frame::draws, &Frame::writes}) {
        Golden v = base;
        (*v.ticks[0].frame).*field ^= 1;
        variants.push_back(v);
    }
    for (std::uint64_t Frame::*field : {&Frame::shape_hash, &Frame::call_hash}) {
        Golden v = base;
        (*v.ticks[0].frame).*field ^= 1;
        variants.push_back(v);
    }
    // Records that only a later tick has, and no state hashes at all.
    Golden sparse = base;
    sparse.ticks = {base.ticks[1], base.ticks[0]};
    sparse.state_names.clear();
    for (Tick& tick : sparse.ticks) tick.state.clear();
    variants.push_back(sparse);
    Golden silent = base;  // an image of no pixels, and no audio
    silent.sample_rate = 0;
    silent.channels = 0;
    silent.ticks[0].audio.clear();
    silent.ticks[0].image = Image{0, 7, {}};
    variants.push_back(silent);

    for (std::size_t i = 0; i < variants.size(); ++i) {
        const Golden& v = variants[i];
        Bytes encoded;
        std::string error;
        Golden decoded;
        bool ok = !(v == base) && encode(v, encoded, error) && encoded != kReferenceBytes &&
                  decodes(encoded, decoded, error) && decoded == v;
        if (!ok) std::printf("FAIL variant %zu: %s\n", i, error.c_str()), ++failures;
    }
}

static void test_rejects_damage() {
    Golden out;
    std::string error;
    // Every strict prefix is a truncated golden.
    for (std::size_t n = 0; n < kReferenceBytes.size(); ++n) CHECK(!decode(kReferenceBytes.data(), n, out, error));
    // Every single-bit flip is caught, by a field check or by the checksum.
    for (std::size_t i = 0; i < kReferenceBytes.size() * 8; ++i) {
        Bytes b = kReferenceBytes;
        b[i / 8] ^= static_cast<std::uint8_t>(1u << (i % 8));
        CHECK(!decodes(b, out, error));
    }
    // With the checksum repaired, a flip either breaks a rule or gives another
    // golden, whose one encoding is the flipped bytes.
    for (std::size_t i = 0; i < (kReferenceBytes.size() - 4) * 8; ++i) {
        Bytes b = kReferenceBytes;
        b[i / 8] ^= static_cast<std::uint8_t>(1u << (i % 8));
        fix_crc(b);
        Bytes again;
        if (decodes(b, out, error)) CHECK(!(out == reference_golden()) && encode(out, again, error) && again == b);
    }
    Bytes flipped = kReferenceBytes;
    flipped[205] ^= 0x10;  // inside a state hash, which no field check constrains
    CHECK(!decodes(flipped, out, error) && error == "checksum mismatch");

    Bytes trailing = kReferenceBytes;
    trailing.push_back(0);
    CHECK(!decodes(trailing, out, error) && error == "bytes after END");
}

// Each rule of the spec that a reader checks, broken one at a time.
static void test_rejects_rule_breaks() {
#define REJECTS(bytes, want) expect_rejects((bytes), (want), __LINE__)
    REJECTS(spliced(0, 1, {'X'}), "bad magic");
    REJECTS(spliced(8, 9, {1}), "unsupported version");
    REJECTS(spliced(12, 13, {1}), "reserved flags are set");
    REJECTS(spliced(27 + 94, 27 + 95, {0x02}), "tape is not a valid tape");  // so the tape's checksum fails
    REJECTS(spliced(168, 172, {0xFF, 0xFF, 0xFF, 0xFF}), "truncated run description");
    REJECTS(spliced(196, 200, {0, 0, 0, 0}), "sample_rate and channels must both be zero or both nonzero");
    REJECTS(spliced(200, 201, {0}), "sample_rate and channels must both be zero or both nonzero");
    REJECTS(spliced(196, 201, {0, 0, 0, 0, 0}), "audio in a golden without channels");
    REJECTS(spliced(218, 219, {0x11}), "unknown record type");
    REJECTS(spliced(201, 218, {}), "record before the first TICK");
    REJECTS(spliced(219, 220, {2}), "call names a function outside the table");
    REJECTS(spliced(293, 293, slice(234, 248)), "records of a tick are out of order");  // CALL after FRAME
    REJECTS(spliced(293, 293, slice(248, 293)), "records of a tick are out of order");  // FRAME twice
    REJECTS(spliced(308, 308, slice(293, 308)), "records of a tick are out of order");  // IMAGE twice
    REJECTS(spliced(321, 321, slice(308, 321)), "records of a tick are out of order");  // AUDIO twice
    REJECTS(spliced(248, 248, slice(293, 308)), "records of a tick are out of order");  // IMAGE before FRAME
    REJECTS(spliced(294, 302, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}), "truncated record");
    // 2007567422 x 3062868337 pixels is 2^64 + 26 bytes, which wraps to 26.
    REJECTS(spliced(294, 302, {0x3E, 0x0C, 0xA9, 0x77, 0x71, 0xA9, 0x8F, 0xB6}), "truncated record");
    REJECTS(spliced(309, 313, {0xFF, 0xFF, 0xFF, 0xFF}), "truncated record");
    REJECTS(spliced(309, 313, {0, 0, 0, 0}), "empty AUDIO record");
    REJECTS(spliced(339, 340, {3}), "END tick_count does not match");
    Bytes one_tick = spliced(321, 338, {});
    one_tick[one_tick.size() - 12] = 1;  // END tick_count
    REJECTS(one_tick, "tick count differs from the tape's");
#undef REJECTS
}

static void test_encode_rejects() {
    const Golden base = reference_golden();
    auto rejects = [&](void (*damage)(Golden&), const std::string& want, int line) {
        Golden g = base;
        damage(g);
        Bytes out;
        std::string error;
        if (encode(g, out, error) || error != want) {
            std::printf("FAIL line %d: want \"%s\", got \"%s\"\n", line, want.c_str(), error.c_str());
            ++failures;
        }
    };
#define REJECTS(damage, want) rejects([](Golden& g) { damage; }, (want), __LINE__)
    REJECTS(g.recorder.assign(65536, 'x'), "recorder is longer than 65535 bytes");
    REJECTS(g.state_names[0].assign(65536, 'x'), "name is longer than 65535 bytes");
    REJECTS(g.functions[1].assign(65536, 'x'), "name is longer than 65535 bytes");
    REJECTS(g.tape.pop_back(), "tape is not a valid tape");
    REJECTS(g.ticks.pop_back(), "tick count differs from the tape's");
    REJECTS(g.channels = 0, "sample_rate and channels must both be zero or both nonzero");
    REJECTS(g.sample_rate = 0, "sample_rate and channels must both be zero or both nonzero");
    REJECTS(g.ticks[1].state.pop_back(), "tick does not have one state hash per state name");
    REJECTS(g.ticks[0].calls[0].function = 2, "call names a function outside the table");
    REJECTS(g.ticks[0].image->rgb.pop_back(), "image data is not width x height x 3 bytes");
    REJECTS(g.ticks[0].image->rgb.push_back(0), "image data is not width x height x 3 bytes");
    REJECTS(g.ticks[0].image->width = 3, "image data is not width x height x 3 bytes");
    REJECTS(g.ticks[0].image = (Image{65536, 65536, {}}), "image data is not width x height x 3 bytes");
    REJECTS(g.ticks[0].audio.pop_back(), "audio is not a whole number of sample frames");
    REJECTS((g.sample_rate = 0, g.channels = 0), "audio in a golden without channels");
#undef REJECTS
    Golden long_names = base;  // strings of exactly the longest length are fine
    long_names.recorder.assign(65535, 'x');
    long_names.functions[0].assign(65535, 'y');
    long_names.state_names[1].assign(65535, 'z');
    Bytes encoded;
    std::string error;
    Golden decoded;
    CHECK(encode(long_names, encoded, error) && decodes(encoded, decoded, error) && decoded == long_names);
}

int main() {
    test_reference();
    test_empty_golden();
    test_round_trip_sees_every_field();
    test_rejects_damage();
    test_rejects_rule_breaks();
    test_encode_rejects();
    if (failures) return std::printf("%d check(s) failed\n", failures), 1;
    std::printf("golden: all checks passed\n");
    return 0;
}
