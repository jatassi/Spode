// Tests for the tape reader and writer. No tape files are stored in the
// repository; every tape here is built in code.
#include "tape.h"

#include <cstdio>
#include <string>
#include <utility>
#include <vector>

using namespace spode::tape;
using Bytes = std::vector<std::uint8_t>;

static int failures = 0;

static void check(bool ok, const char* what, int line) {
    if (!ok) std::printf("FAIL line %d: %s\n", line, what), ++failures;
}
#define CHECK(cond) check((cond), #cond, __LINE__)

// The golden tape, laid out from docs/tape-format-v0.md (bytes produced by
// an independent script, not by this library). Offsets used by
// the tests below are noted on the right.
static const Bytes kGoldenBytes = {
    0x53, 0x50, 0x4F, 0x44, 0x54, 0x41, 0x50, 0x45,  // 0: magic
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,  // 8: version, 12: flags
    0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F,
    0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E, 0x1F,
    0xA0, 0xA0, 0xA0, 0xA0, 0xA0, 0xA0, 0xA0, 0xA0, 0xA0, 0xA0, 0xA0, 0xA0, 0xA0, 0xA0, 0xA0, 0xA0,
    0xA0, 0xA0, 0xA0, 0xA0, 0xA0, 0xA0, 0xA0, 0xA0, 0xA0, 0xA0, 0xA0, 0xA0, 0xA0, 0xA0, 0xA0, 0xA0,
    0xEF, 0xCD, 0xAB, 0x89, 0x67, 0x45, 0x23, 0x01,  // 80: rng_seed
    0x00, 0xC0, 0x57, 0x23, 0x1E, 0x01, 0x00, 0x00,  // 88: start_unix_ms
    0x20, 0x03, 0x00, 0x00, 0x58, 0x02, 0x00, 0x00,  // 96: width, height
    0x05, 0x00, 0x65, 0x6E, 0x2D, 0x75, 0x73,        // 104: locale "en-us"
    0x02, 0x00, 0x00, 0x00,                          // 111: config_count
    0x01, 0x00, 0x61, 0x01, 0x00, 0x31,              // 115: "a" = "1"
    0x01, 0x00, 0x62, 0x00, 0x00,                    // 121: "b" = ""
    0x01, 0x2B, 0x50, 0xFE, 0x00, 0x00, 0x00, 0x00, 0x00,  // 126: TICK dt 16666667
    0x10, 0x01, 0x41, 0x00, 0x1E, 0x00,                    // 135: KEY down
    0x10, 0x02, 0x27, 0x00, 0x4D, 0xE0,                    // 141: KEY repeat, extended
    0x11, 0x00, 0xF6, 0x01, 0x00,                          // 147: CHAR U+1F600
    0x12, 0xFB, 0xFF, 0xFF, 0xFF, 0x2C, 0x01, 0x00, 0x00,  // 152: MOUSE_MOVE -5, 300
    0x13, 0x01, 0x01, 0x0A, 0x00, 0x00, 0x00, 0x14, 0x00, 0x00, 0x00,  // 161: MOUSE_BUTTON
    0x14, 0x88, 0xFF, 0xFF, 0xFF, 0x0A, 0x00, 0x00, 0x00, 0x14, 0x00, 0x00, 0x00,  // 172: MOUSE_WHEEL
    0x20, 0x00,                                            // 185: FOCUS lost
    0x21, 0x00, 0x04, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00,  // 187: RESIZE 1024 x 768
    0x22,                                                  // 196: CLOSE
    0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,  // 197: TICK dt 0
    0xFF, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,  // 206: END tick_count 2
    0x2E, 0x4D, 0x2A, 0x55,                                // 215: crc32
};

static Tape golden_tape() {
    Tape t;
    for (int i = 0; i < 32; ++i) t.initial.install_sha256[i] = static_cast<std::uint8_t>(i);
    t.initial.userdata_sha256.fill(0xA0);
    t.initial.rng_seed = 0x0123456789ABCDEFull;
    t.initial.start_unix_ms = 1228953600000ull;
    t.initial.width = 800;
    t.initial.height = 600;
    t.initial.locale = "en-us";
    t.initial.config = {{"b", ""}, {"a", "1"}};
    Tick first;
    first.dt_ns = 16666667;
    first.events = {
        Key{KeyAction::Down, 0x41, 0x1E},
        Key{KeyAction::Repeat, 0x27, 0xE04D},
        Char{0x1F600},
        MouseMove{-5, 300},
        MouseButtonEvent{MouseButton::Right, true, 10, 20},
        MouseWheel{-120, 10, 20},
        Focus{false},
        Resize{1024, 768},
        Close{},
    };
    t.ticks = {first, Tick{}};
    return t;
}

static bool decodes(const Bytes& b, Tape& out, std::string& error) {
    return decode(b.data(), b.size(), out, error);
}

// Recomputes the trailing checksum so a test can reach the check it targets.
static void fix_crc(Bytes& b) {
    std::uint32_t crc = crc32(b.data(), b.size() - 4);
    for (int i = 0; i < 4; ++i) b[b.size() - 4 + i] = static_cast<std::uint8_t>(crc >> (8 * i));
}

// Decoding golden bytes patched at `offset` (checksum fixed up) must fail with `want`.
static void expect_rejects(std::size_t offset, Bytes patch, const std::string& want) {
    Bytes b = kGoldenBytes;
    for (std::size_t i = 0; i < patch.size(); ++i) b[offset + i] = patch[i];
    fix_crc(b);
    Tape out;
    std::string error;
    if (decodes(b, out, error) || error != want) {
        std::printf("FAIL patch at %zu: want \"%s\", got \"%s\"\n", offset, want.c_str(), error.c_str());
        ++failures;
    }
}

static void test_crc32() {
    const char* s = "123456789";
    CHECK(crc32(reinterpret_cast<const std::uint8_t*>(s), 9) == 0xCBF43926u);
    CHECK(crc32(nullptr, 0) == 0);
}

static void test_golden() {
    Bytes encoded = {1, 2, 3};  // encode must replace what the buffer held
    std::string error;
    CHECK(encode(golden_tape(), encoded, error));
    CHECK(encoded == kGoldenBytes);

    Tape decoded;
    CHECK(decodes(kGoldenBytes, decoded, error));
    CHECK(decoded == golden_tape());
}

static void test_empty_tape() {
    Bytes encoded;
    std::string error;
    CHECK(encode(Tape{}, encoded, error));
    CHECK(encoded.size() == 16 + 64 + 24 + 2 + 4 + 1 + 8 + 4);
    Tape decoded;
    decoded.ticks.resize(3);  // decode must overwrite, not append
    CHECK(decodes(encoded, decoded, error));
    CHECK(decoded == Tape{});
}

static void test_equality_sees_every_field() {
    const Tape base = golden_tape();
    std::vector<Tape> variants(12, base);
    variants[0].initial.install_sha256[31] ^= 1;
    variants[1].initial.userdata_sha256[0] ^= 1;
    variants[2].initial.rng_seed ^= 1;
    variants[3].initial.start_unix_ms ^= 1;
    variants[4].initial.width ^= 1;
    variants[5].initial.height ^= 1;
    variants[6].initial.locale = "fr-fr";
    variants[7].initial.config["a"] = "2";
    variants[8].ticks[1].dt_ns = 1;
    variants[9].ticks[0].events[3] = MouseMove{-5, 301};
    variants[10].ticks[0].events.pop_back();
    variants[11].ticks.pop_back();
    for (const Tape& v : variants) {
        CHECK(!(v == base));
        Bytes encoded;
        std::string error;
        Tape decoded;
        CHECK(encode(v, encoded, error));
        CHECK(encoded != kGoldenBytes);
        CHECK(decodes(encoded, decoded, error));
        CHECK(decoded == v);
    }
}

static void test_event_equality_sees_every_field() {
    const std::vector<std::pair<Event, Event>> different = {
        {Key{KeyAction::Up, 1, 2}, Key{KeyAction::Down, 1, 2}},
        {Key{KeyAction::Up, 1, 2}, Key{KeyAction::Up, 3, 2}},
        {Key{KeyAction::Up, 1, 2}, Key{KeyAction::Up, 1, 3}},
        {Char{1}, Char{2}},
        {MouseMove{1, 2}, MouseMove{3, 2}},
        {MouseMove{1, 2}, MouseMove{1, 3}},
        {MouseButtonEvent{MouseButton::Left, false, 1, 2}, MouseButtonEvent{MouseButton::X2, false, 1, 2}},
        {MouseButtonEvent{MouseButton::Left, false, 1, 2}, MouseButtonEvent{MouseButton::Left, true, 1, 2}},
        {MouseButtonEvent{MouseButton::Left, false, 1, 2}, MouseButtonEvent{MouseButton::Left, false, 3, 2}},
        {MouseButtonEvent{MouseButton::Left, false, 1, 2}, MouseButtonEvent{MouseButton::Left, false, 1, 3}},
        {MouseWheel{1, 2, 3}, MouseWheel{4, 2, 3}},
        {MouseWheel{1, 2, 3}, MouseWheel{1, 4, 3}},
        {MouseWheel{1, 2, 3}, MouseWheel{1, 2, 4}},
        {Focus{false}, Focus{true}},
        {Resize{1, 2}, Resize{3, 2}},
        {Resize{1, 2}, Resize{1, 3}},
        {MouseMove{0, 0}, Close{}},
    };
    for (const auto& [a, b] : different) {
        CHECK(a == a);
        CHECK(!(a == b));
    }
}

static void test_rejects_damage() {
    Tape out;
    std::string error;
    // Every strict prefix is a truncated tape.
    for (std::size_t n = 0; n < kGoldenBytes.size(); ++n)
        CHECK(!decode(kGoldenBytes.data(), n, out, error));
    // Every single-bit flip is caught, by a field check or by the checksum.
    for (std::size_t i = 0; i < kGoldenBytes.size() * 8; ++i) {
        Bytes b = kGoldenBytes;
        b[i / 8] ^= static_cast<std::uint8_t>(1u << (i % 8));
        CHECK(!decodes(b, out, error));
    }
    Bytes flipped = kGoldenBytes;
    flipped[130] ^= 0x10;  // inside a dt, which no field check constrains
    CHECK(!decodes(flipped, out, error) && error == "checksum mismatch");

    Bytes trailing = kGoldenBytes;
    trailing.push_back(0);
    CHECK(!decodes(trailing, out, error) && error == "bytes after END");

    Bytes no_end(kGoldenBytes.begin(), kGoldenBytes.begin() + 206);
    CHECK(!decodes(no_end, out, error) && error == "truncated: no END record");
}

static void test_rejects_noncanonical() {
    expect_rejects(0, {0x73}, "bad magic");
    expect_rejects(7, {0x65}, "bad magic");
    expect_rejects(8, {0x01}, "unsupported version");
    expect_rejects(11, {0x01}, "unsupported version");
    expect_rejects(12, {0x01}, "reserved flags are set");
    expect_rejects(15, {0x80}, "reserved flags are set");
    expect_rejects(123, {0x61}, "config keys are not sorted and unique");  // "a", "a"
    expect_rejects(117, {0x63}, "config keys are not sorted and unique");  // "c", "b"
    const std::string range = "event field is outside the range the format allows";
    expect_rejects(136, {0x03}, range);                    // KEY action
    expect_rejects(148, {0x00, 0xD8, 0x00, 0x00}, range);  // CHAR first surrogate
    expect_rejects(148, {0xFF, 0xDF, 0x00, 0x00}, range);  // CHAR last surrogate
    expect_rejects(148, {0x00, 0x00, 0x11, 0x00}, range);  // CHAR past U+10FFFF
    expect_rejects(162, {0x05}, range);                    // MOUSE_BUTTON button
    expect_rejects(163, {0x02}, range);                    // MOUSE_BUTTON down
    expect_rejects(186, {0x02}, range);                    // FOCUS gained
    expect_rejects(196, {0x30}, "unknown record type");
    expect_rejects(196, {0xFE}, "unknown record type");
    expect_rejects(207, {0x03}, "END tick_count does not match");
    expect_rejects(211, {0x01}, "END tick_count does not match");
    // The second tick's dt takes the virtual clock past the largest u64, then exactly to it.
    expect_rejects(198, Bytes(8, 0xFF), "dt_ns sum overflows the virtual clock");
    Bytes at_limit = kGoldenBytes;
    for (int i = 0; i < 8; ++i) at_limit[198 + i] = static_cast<std::uint8_t>((UINT64_MAX - 16666667) >> (8 * i));
    fix_crc(at_limit);
    Tape limit;
    std::string limit_error;
    CHECK(decodes(at_limit, limit, limit_error) && limit.ticks[1].dt_ns == UINT64_MAX - 16666667);

    // An event record with no TICK before it.
    Bytes b(kGoldenBytes.begin(), kGoldenBytes.begin() + 126);
    b.insert(b.end(), {0x22, 0xFF, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0});
    fix_crc(b);
    Tape out;
    std::string error;
    CHECK(!decodes(b, out, error) && error == "event before the first TICK");

    // Config keys order as unsigned bytes: 0x7F sorts before 0x80.
    Tape t;
    t.initial.config = {{"\x80", "hi"}, {"\x7F", "lo"}};
    Bytes encoded;
    CHECK(encode(t, encoded, error));
    CHECK(encoded[16 + 64 + 24 + 2 + 4 + 2] == 0x7F);
    CHECK(decodes(encoded, out, error) && out == t);
}

static void test_encode_rejects_unrepresentable() {
    Bytes out;
    std::string error;
    Tape t;
    t.initial.locale.assign(65536, 'x');
    CHECK(!encode(t, out, error));
    t.initial.locale.assign(65535, 'x');
    CHECK(encode(t, out, error));
    Tape decoded;
    CHECK(decodes(out, decoded, error) && decoded == t);

    t = Tape{};
    t.initial.config["k"].assign(65536, 'x');
    CHECK(!encode(t, out, error));
    t.initial.config = {{std::string(65536, 'k'), ""}};
    CHECK(!encode(t, out, error));
    // The code points on each side of the surrogate gap, and the largest one, are valid.
    t = Tape{};
    t.ticks = {Tick{0, {Char{0xD7FF}, Char{0xE000}, Char{0x10FFFF}}}};
    CHECK(encode(t, out, error) && decodes(out, decoded, error) && decoded == t);

    const std::vector<Event> bad = {
        Char{0xD800},
        Char{0xDFFF},
        Char{0x110000},
        Key{static_cast<KeyAction>(3), 0, 0},
        MouseButtonEvent{static_cast<MouseButton>(5), false, 0, 0},
    };
    t = Tape{};
    t.ticks = {Tick{UINT64_MAX, {}}, Tick{1, {}}};
    CHECK(!encode(t, out, error));
    t.ticks[1].dt_ns = 0;
    CHECK(encode(t, out, error));
    for (const Event& e : bad) {
        t = Tape{};
        t.ticks.push_back(Tick{0, {e}});
        CHECK(!encode(t, out, error));
    }
}

// xorshift64*, so the random tapes are the same on every platform.
struct Rng {
    std::uint64_t s;
    std::uint64_t next() {
        s ^= s >> 12, s ^= s << 25, s ^= s >> 27;
        return s * 0x2545F4914F6CDD1Dull;
    }
    std::uint32_t below(std::uint32_t n) { return static_cast<std::uint32_t>(next() >> 33) % n; }
    std::string bytes(std::uint32_t max_len) {
        std::string out(below(max_len + 1), '\0');
        for (char& c : out) c = static_cast<char>(next() >> 56);
        return out;
    }
};

static Event random_event(Rng& r) {
    auto i32 = [&r] { return static_cast<std::int32_t>(r.next() >> 32); };
    auto u32 = [&r] { return static_cast<std::uint32_t>(r.next() >> 32); };
    auto u16 = [&r] { return static_cast<std::uint16_t>(r.next() >> 48); };
    switch (r.below(8)) {
        case 0: return Key{static_cast<KeyAction>(r.below(3)), u16(), u16()};
        case 1: {
            std::uint32_t c = r.below(0x110000 - 0x800);
            return Char{c >= 0xD800 ? c + 0x800 : c};  // skip the surrogates
        }
        case 2: return MouseMove{i32(), i32()};
        case 3: return MouseButtonEvent{static_cast<MouseButton>(r.below(5)), r.below(2) == 1, i32(), i32()};
        case 4: return MouseWheel{i32(), i32(), i32()};
        case 5: return Focus{r.below(2) == 1};
        case 6: return Resize{u32(), u32()};
        default: return Close{};
    }
}

static void test_random_round_trip() {
    Rng r{0x5EEDull};
    std::size_t total_events = 0;
    for (int n = 0; n < 300; ++n) {
        Tape t;
        for (auto& b : t.initial.install_sha256) b = static_cast<std::uint8_t>(r.next() >> 56);
        for (auto& b : t.initial.userdata_sha256) b = static_cast<std::uint8_t>(r.next() >> 56);
        t.initial.rng_seed = r.next();
        t.initial.start_unix_ms = r.next();
        t.initial.width = static_cast<std::uint32_t>(r.next() >> 32);
        t.initial.height = static_cast<std::uint32_t>(r.next() >> 32);
        t.initial.locale = r.bytes(12);
        for (std::uint32_t i = r.below(6); i > 0; --i) t.initial.config[r.bytes(3)] = r.bytes(40);
        t.ticks.resize(r.below(40));
        for (Tick& tick : t.ticks) {
            tick.dt_ns = r.next() >> (6 + r.below(58));  // at most 40 ticks, so the sum fits
            for (std::uint32_t i = r.below(5); i > 0; --i) tick.events.push_back(random_event(r));
            total_events += tick.events.size();
        }

        Bytes encoded, again;
        std::string error;
        Tape decoded;
        CHECK(encode(t, encoded, error));
        CHECK(decodes(encoded, decoded, error));
        CHECK(decoded == t);
        CHECK(encode(decoded, again, error));
        CHECK(again == encoded);
    }
    CHECK(total_events > 5000);  // the loop really did exercise events
}

int main() {
    test_crc32();
    test_golden();
    test_empty_tape();
    test_equality_sees_every_field();
    test_event_equality_sees_every_field();
    test_rejects_damage();
    test_rejects_noncanonical();
    test_encode_rejects_unrepresentable();
    test_random_round_trip();
    if (failures) {
        std::printf("%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("all tape tests passed\n");
    return 0;
}
