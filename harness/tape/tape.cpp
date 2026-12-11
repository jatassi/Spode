#include "tape.h"

#include <cstring>

namespace spode::tape {
namespace {

constexpr char kMagic[8] = {'S', 'P', 'O', 'D', 'T', 'A', 'P', 'E'};

enum Record : std::uint8_t {
    kTick = 0x01,
    kKey = 0x10,
    kChar = 0x11,
    kMouseMove = 0x12,
    kMouseButton = 0x13,
    kMouseWheel = 0x14,
    kFocus = 0x20,
    kResize = 0x21,
    kClose = 0x22,
    kEnd = 0xFF,
};

constexpr std::size_t kMaxString = 0xFFFF;

bool valid_codepoint(std::uint32_t c) { return c <= 0x10FFFF && !(c >= 0xD800 && c <= 0xDFFF); }

struct Writer {
    std::vector<std::uint8_t>& out;

    void u8(std::uint8_t v) { out.push_back(v); }
    void u16(std::uint16_t v) { le(v, 2); }
    void u32(std::uint32_t v) { le(v, 4); }
    void u64(std::uint64_t v) { le(v, 8); }
    void i32(std::int32_t v) { u32(static_cast<std::uint32_t>(v)); }
    void bytes(const void* p, std::size_t n) {
        const auto* b = static_cast<const std::uint8_t*>(p);
        out.insert(out.end(), b, b + n);
    }
    void str(const std::string& s) {
        u16(static_cast<std::uint16_t>(s.size()));
        bytes(s.data(), s.size());
    }

    bool event(const Key& e) {
        if (static_cast<std::uint8_t>(e.action) > 2) return false;
        return u8(kKey), u8(static_cast<std::uint8_t>(e.action)), u16(e.vk), u16(e.scancode), true;
    }
    bool event(const Char& e) {
        if (!valid_codepoint(e.codepoint)) return false;
        return u8(kChar), u32(e.codepoint), true;
    }
    bool event(const MouseMove& e) { return u8(kMouseMove), i32(e.x), i32(e.y), true; }
    bool event(const MouseButtonEvent& e) {
        if (static_cast<std::uint8_t>(e.button) > 4) return false;
        return u8(kMouseButton), u8(static_cast<std::uint8_t>(e.button)), u8(e.down ? 1 : 0), i32(e.x), i32(e.y), true;
    }
    bool event(const MouseWheel& e) { return u8(kMouseWheel), i32(e.delta), i32(e.x), i32(e.y), true; }
    bool event(const Focus& e) { return u8(kFocus), u8(e.gained ? 1 : 0), true; }
    bool event(const Resize& e) { return u8(kResize), u32(e.width), u32(e.height), true; }
    bool event(const Close&) { return u8(kClose), true; }

private:
    void le(std::uint64_t v, int n) {
        for (int i = 0; i < n; ++i) out.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
    }
};

// Every read checks the remaining length. After a failed read `ok` is false,
// values are zero and later reads keep failing, so callers check once.
struct Reader {
    const std::uint8_t* p;
    std::size_t left;
    bool ok = true;

    bool take(void* dst, std::size_t n) {
        if (!ok || left < n) {
            ok = false;
            return false;
        }
        if (n) std::memcpy(dst, p, n);
        p += n;
        left -= n;
        return true;
    }
    std::uint64_t le(int n) {
        std::uint8_t b[8] = {};
        take(b, static_cast<std::size_t>(n));
        std::uint64_t v = 0;
        for (int i = 0; i < n; ++i) v |= static_cast<std::uint64_t>(b[i]) << (8 * i);
        return v;
    }
    std::uint8_t u8() { return static_cast<std::uint8_t>(le(1)); }
    std::uint16_t u16() { return static_cast<std::uint16_t>(le(2)); }
    std::uint32_t u32() { return static_cast<std::uint32_t>(le(4)); }
    std::uint64_t u64() { return le(8); }
    std::int32_t i32() { return static_cast<std::int32_t>(u32()); }
    std::string str() {
        std::size_t n = u16();
        if (!ok || left < n) {
            ok = false;
            return {};
        }
        std::string s(reinterpret_cast<const char*>(p), n);
        p += n;
        left -= n;
        return s;
    }
    // A one-byte boolean must be exactly 0 or 1.
    bool flag(bool& bad) {
        std::uint8_t v = u8();
        if (v > 1) bad = true;
        return v == 1;
    }
};

bool fail(std::string& error, const char* message) {
    error = message;
    return false;
}

}  // namespace

std::uint32_t crc32(const std::uint8_t* data, std::size_t size) {
    std::uint32_t crc = 0xFFFFFFFFu;
    for (std::size_t i = 0; i < size; ++i) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return crc ^ 0xFFFFFFFFu;
}

bool encode(const Tape& tape, std::vector<std::uint8_t>& out, std::string& error) {
    out.clear();
    const InitialConditions& ic = tape.initial;
    if (ic.locale.size() > kMaxString) return fail(error, "locale is longer than 65535 bytes");
    for (const auto& [key, value] : ic.config)
        if (key.size() > kMaxString || value.size() > kMaxString)
            return fail(error, "config string is longer than 65535 bytes");

    Writer w{out};
    w.bytes(kMagic, sizeof kMagic);
    w.u32(kVersion);
    w.u32(0);  // flags
    w.bytes(ic.install_sha256.data(), ic.install_sha256.size());
    w.bytes(ic.userdata_sha256.data(), ic.userdata_sha256.size());
    w.u64(ic.rng_seed);
    w.u64(ic.start_unix_ms);
    w.u32(ic.width);
    w.u32(ic.height);
    w.str(ic.locale);
    w.u32(static_cast<std::uint32_t>(ic.config.size()));
    for (const auto& [key, value] : ic.config) {
        w.str(key);
        w.str(value);
    }
    std::uint64_t clock = 0;
    for (const Tick& tick : tape.ticks) {
        if (tick.dt_ns > UINT64_MAX - clock) return fail(error, "dt_ns sum overflows the virtual clock");
        clock += tick.dt_ns;
        w.u8(kTick);
        w.u64(tick.dt_ns);
        for (const Event& event : tick.events)
            if (!std::visit([&w](const auto& e) { return w.event(e); }, event))
                return fail(error, "event field is outside the range the format allows");
    }
    w.u8(kEnd);
    w.u64(tape.ticks.size());
    w.u32(crc32(out.data(), out.size()));
    return true;
}

bool decode(const std::uint8_t* data, std::size_t size, Tape& out, std::string& error) {
    out = Tape{};
    Reader r{data, size};

    char magic[sizeof kMagic] = {};
    r.take(magic, sizeof magic);
    std::uint32_t version = r.u32();
    std::uint32_t flags = r.u32();
    if (!r.ok) return fail(error, "truncated header");
    if (std::memcmp(magic, kMagic, sizeof kMagic) != 0) return fail(error, "bad magic");
    if (version != kVersion) return fail(error, "unsupported version");
    if (flags != 0) return fail(error, "reserved flags are set");

    InitialConditions& ic = out.initial;
    r.take(ic.install_sha256.data(), ic.install_sha256.size());
    r.take(ic.userdata_sha256.data(), ic.userdata_sha256.size());
    ic.rng_seed = r.u64();
    ic.start_unix_ms = r.u64();
    ic.width = r.u32();
    ic.height = r.u32();
    ic.locale = r.str();
    std::uint32_t config_count = r.u32();
    for (std::uint32_t i = 0; i < config_count && r.ok; ++i) {
        std::string key = r.str();
        std::string value = r.str();
        if (!r.ok) break;
        if (!ic.config.empty() && !(ic.config.rbegin()->first < key))
            return fail(error, "config keys are not sorted and unique");
        ic.config.emplace_hint(ic.config.end(), std::move(key), std::move(value));
    }
    if (!r.ok) return fail(error, "truncated initial conditions");

    std::uint64_t clock = 0;
    for (;;) {
        std::uint8_t type = r.u8();
        if (!r.ok) return fail(error, "truncated: no END record");
        if (type == kEnd) break;
        if (type == kTick) {
            std::uint64_t dt_ns = r.u64();
            if (!r.ok) return fail(error, "truncated record");
            if (dt_ns > UINT64_MAX - clock) return fail(error, "dt_ns sum overflows the virtual clock");
            clock += dt_ns;
            out.ticks.push_back(Tick{dt_ns, {}});
            continue;
        }
        bool bad = false;
        Event event;
        switch (type) {
            case kKey: {
                std::uint8_t action = r.u8();
                bad = action > 2;
                std::uint16_t vk = r.u16();
                event = Key{static_cast<KeyAction>(action), vk, r.u16()};
                break;
            }
            case kChar: {
                std::uint32_t codepoint = r.u32();
                bad = !valid_codepoint(codepoint);
                event = Char{codepoint};
                break;
            }
            case kMouseMove: {
                std::int32_t x = r.i32();
                event = MouseMove{x, r.i32()};
                break;
            }
            case kMouseButton: {
                std::uint8_t button = r.u8();
                bad = button > 4;
                bool down = r.flag(bad);
                std::int32_t x = r.i32();
                event = MouseButtonEvent{static_cast<MouseButton>(button), down, x, r.i32()};
                break;
            }
            case kMouseWheel: {
                std::int32_t delta = r.i32();
                std::int32_t x = r.i32();
                event = MouseWheel{delta, x, r.i32()};
                break;
            }
            case kFocus:
                event = Focus{r.flag(bad)};
                break;
            case kResize: {
                std::uint32_t width = r.u32();
                event = Resize{width, r.u32()};
                break;
            }
            case kClose:
                event = Close{};
                break;
            default:
                return fail(error, "unknown record type");
        }
        if (!r.ok) return fail(error, "truncated record");
        if (bad) return fail(error, "event field is outside the range the format allows");
        if (out.ticks.empty()) return fail(error, "event before the first TICK");
        out.ticks.back().events.push_back(event);
    }

    std::uint64_t tick_count = r.u64();
    std::size_t crc_offset = size - r.left;
    std::uint32_t stored_crc = r.u32();
    if (!r.ok) return fail(error, "truncated END record");
    if (r.left != 0) return fail(error, "bytes after END");
    if (tick_count != out.ticks.size()) return fail(error, "END tick_count does not match");
    if (stored_crc != crc32(data, crc_offset)) return fail(error, "checksum mismatch");
    return true;
}

}  // namespace spode::tape
