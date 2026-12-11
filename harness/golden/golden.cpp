#include "golden.h"

#include <cstring>

#include "tape.h"

namespace spode::golden {
namespace {

constexpr char kMagic[8] = {'S', 'P', 'O', 'D', 'G', 'O', 'L', 'D'};

// Within a tick, record types never decrease and only kCall repeats.
enum Record : std::uint8_t {
    kTick = 0x01,
    kCall = 0x10,
    kFrame = 0x20,
    kImage = 0x21,
    kAudio = 0x30,
    kEnd = 0xFF,
};

constexpr std::size_t kMaxString = 0xFFFF;

struct Writer {
    Bytes& out;

    void u8(std::uint8_t v) { out.push_back(v); }
    void u16(std::uint16_t v) { le(v, 2); }
    void u32(std::uint32_t v) { le(v, 4); }
    void u64(std::uint64_t v) { le(v, 8); }
    void bytes(const void* p, std::size_t n) {
        const auto* b = static_cast<const std::uint8_t*>(p);
        out.insert(out.end(), b, b + n);
    }
    void str(const std::string& s) {
        u16(static_cast<std::uint16_t>(s.size()));
        bytes(s.data(), s.size());
    }
    void blob(const Bytes& b) {
        u32(static_cast<std::uint32_t>(b.size()));
        bytes(b.data(), b.size());
    }

private:
    void le(std::uint64_t v, int n) {
        for (int i = 0; i < n; ++i) out.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
    }
};

// Every read checks the remaining length. After a failed read `ok` is false,
// values are zero or empty and later reads keep failing, so callers check once.
struct Reader {
    const std::uint8_t* p;
    std::size_t left;
    bool ok = true;

    // The next `n` bytes, or null if fewer are left.
    const std::uint8_t* take(std::uint64_t n) {
        if (!ok || left < n) {
            ok = false;
            return nullptr;
        }
        const std::uint8_t* at = p;
        p += n;
        left -= static_cast<std::size_t>(n);
        return at;
    }
    std::uint64_t le(int n) {
        const std::uint8_t* b = take(static_cast<std::uint64_t>(n));
        std::uint64_t v = 0;
        for (int i = 0; b && i < n; ++i) v |= static_cast<std::uint64_t>(b[i]) << (8 * i);
        return v;
    }
    std::uint8_t u8() { return static_cast<std::uint8_t>(le(1)); }
    std::uint16_t u16() { return static_cast<std::uint16_t>(le(2)); }
    std::uint32_t u32() { return static_cast<std::uint32_t>(le(4)); }
    std::uint64_t u64() { return le(8); }
    std::string str() {
        std::size_t n = u16();
        const std::uint8_t* b = take(n);
        return b ? std::string(reinterpret_cast<const char*>(b), n) : std::string();
    }
    Bytes raw(std::uint64_t n) {
        const std::uint8_t* b = take(n);
        return b ? Bytes(b, b + n) : Bytes();
    }
    Bytes blob() { return raw(u32()); }
    std::vector<std::string> strs() {
        std::vector<std::string> v;
        for (std::uint32_t n = u32(); n > 0 && ok; --n) v.push_back(str());
        return v;
    }
};

bool fail(std::string& error, const char* message) {
    error = message;
    return false;
}

// Sets `ticks` to the number of ticks of a tape file, or returns false if
// the bytes are not a valid tape.
bool tape_ticks(const Bytes& bytes, std::size_t& ticks) {
    tape::Tape tape;
    std::string ignored;
    if (!tape::decode(bytes.data(), bytes.size(), tape, ignored)) return false;
    ticks = tape.ticks.size();
    return true;
}

bool image_size_ok(const Image& image) {
    return image.rgb.size() % 3 == 0 && image.rgb.size() / 3 == std::uint64_t{image.width} * image.height;
}

}  // namespace

bool encode(const Golden& golden, Bytes& out, std::string& error) {
    out.clear();
    const std::size_t channels = golden.channels;
    if (golden.recorder.size() > kMaxString) return fail(error, "recorder is longer than 65535 bytes");
    if (golden.state_names.size() > UINT32_MAX || golden.functions.size() > UINT32_MAX)
        return fail(error, "more than 4294967295 names");
    for (const auto* names : {&golden.state_names, &golden.functions})
        for (const std::string& name : *names)
            if (name.size() > kMaxString) return fail(error, "name is longer than 65535 bytes");
    if (golden.tape.size() > UINT32_MAX) return fail(error, "tape is larger than its length field holds");
    std::size_t ticks = 0;
    if (!tape_ticks(golden.tape, ticks)) return fail(error, "tape is not a valid tape");
    if (ticks != golden.ticks.size()) return fail(error, "tick count differs from the tape's");
    if ((golden.sample_rate == 0) != (channels == 0))
        return fail(error, "sample_rate and channels must both be zero or both nonzero");

    Writer w{out};
    w.bytes(kMagic, sizeof kMagic);
    w.u32(kVersion);
    w.u32(0);  // flags
    w.str(golden.recorder);
    w.blob(golden.tape);
    for (const auto* names : {&golden.state_names, &golden.functions}) {
        w.u32(static_cast<std::uint32_t>(names->size()));
        for (const std::string& name : *names) w.str(name);
    }
    w.u32(golden.sample_rate);
    w.u8(golden.channels);

    for (const Tick& tick : golden.ticks) {
        if (tick.state.size() != golden.state_names.size())
            return fail(error, "tick does not have one state hash per state name");
        w.u8(kTick);
        for (std::uint64_t hash : tick.state) w.u64(hash);
        for (const Call& call : tick.calls) {
            if (call.function >= golden.functions.size()) return fail(error, "call names a function outside the table");
            if (call.input.size() > UINT32_MAX || call.output.size() > UINT32_MAX)
                return fail(error, "call data is larger than its length field holds");
            w.u8(kCall);
            w.u32(call.function);
            w.blob(call.input);
            w.blob(call.output);
        }
        if (tick.frame) {
            const Frame& f = *tick.frame;
            w.u8(kFrame);
            w.u32(f.calls), w.u32(f.draws), w.u32(f.writes);
            w.u64(f.bytes), w.u64(f.shape_hash), w.u64(f.call_hash), w.u64(f.data_hash);
        }
        if (tick.image) {
            if (!image_size_ok(*tick.image)) return fail(error, "image data is not width x height x 3 bytes");
            w.u8(kImage);
            w.u32(tick.image->width);
            w.u32(tick.image->height);
            w.bytes(tick.image->rgb.data(), tick.image->rgb.size());
        }
        if (!tick.audio.empty()) {
            if (channels == 0) return fail(error, "audio in a golden without channels");
            if (tick.audio.size() % channels != 0) return fail(error, "audio is not a whole number of sample frames");
            if (tick.audio.size() / channels > UINT32_MAX)
                return fail(error, "audio is longer than its count field holds");
            w.u8(kAudio);
            w.u32(static_cast<std::uint32_t>(tick.audio.size() / channels));
            for (std::int16_t sample : tick.audio) w.u16(static_cast<std::uint16_t>(sample));
        }
    }
    w.u8(kEnd);
    w.u64(golden.ticks.size());
    w.u32(tape::crc32(out.data(), out.size()));
    return true;
}

bool decode(const std::uint8_t* data, std::size_t size, Golden& out, std::string& error) {
    out = Golden{};
    Reader r{data, size};

    const std::uint8_t* magic = r.take(sizeof kMagic);
    std::uint32_t version = r.u32();
    std::uint32_t flags = r.u32();
    if (!r.ok) return fail(error, "truncated header");
    if (std::memcmp(magic, kMagic, sizeof kMagic) != 0) return fail(error, "bad magic");
    if (version != kVersion) return fail(error, "unsupported version");
    if (flags != 0) return fail(error, "reserved flags are set");

    out.recorder = r.str();
    out.tape = r.blob();
    out.state_names = r.strs();
    out.functions = r.strs();
    out.sample_rate = r.u32();
    out.channels = r.u8();
    if (!r.ok) return fail(error, "truncated run description");
    std::size_t tape_tick_count = 0;
    if (!tape_ticks(out.tape, tape_tick_count)) return fail(error, "tape is not a valid tape");
    if ((out.sample_rate == 0) != (out.channels == 0))
        return fail(error, "sample_rate and channels must both be zero or both nonzero");

    std::uint8_t last = 0;  // type of the previous record of the current tick
    for (;;) {
        std::uint8_t type = r.u8();
        if (!r.ok) return fail(error, "truncated: no END record");
        if (type == kEnd) break;
        if (type == kTick) {
            Tick tick;
            for (std::size_t i = 0; i < out.state_names.size() && r.ok; ++i) tick.state.push_back(r.u64());
            if (!r.ok) return fail(error, "truncated record");
            out.ticks.push_back(std::move(tick));
            last = kTick;
            continue;
        }
        if (type != kCall && type != kFrame && type != kImage && type != kAudio)
            return fail(error, "unknown record type");
        if (out.ticks.empty()) return fail(error, "record before the first TICK");
        if (type < last || (type == last && type != kCall)) return fail(error, "records of a tick are out of order");
        last = type;
        Tick& tick = out.ticks.back();
        switch (type) {
            case kCall: {
                Call call;
                call.function = r.u32();
                call.input = r.blob();
                call.output = r.blob();
                if (r.ok && call.function >= out.functions.size())
                    return fail(error, "call names a function outside the table");
                tick.calls.push_back(std::move(call));
                break;
            }
            case kFrame: {
                Frame f;
                f.calls = r.u32(), f.draws = r.u32(), f.writes = r.u32();
                f.bytes = r.u64(), f.shape_hash = r.u64(), f.call_hash = r.u64(), f.data_hash = r.u64();
                tick.frame = f;
                break;
            }
            case kImage: {
                Image image;
                image.width = r.u32();
                image.height = r.u32();
                // The byte count can pass a u64, so compare pixels instead.
                std::uint64_t pixels = std::uint64_t{image.width} * image.height;
                if (pixels > r.left / 3) r.ok = false;
                image.rgb = r.raw(pixels * 3);
                tick.image = std::move(image);
                break;
            }
            case kAudio: {
                std::uint64_t samples = std::uint64_t{r.u32()} * out.channels;
                if (r.ok && out.channels == 0) return fail(error, "audio in a golden without channels");
                if (r.ok && samples == 0) return fail(error, "empty AUDIO record");
                if (samples > r.left / 2) r.ok = false;
                for (std::uint64_t i = 0; i < samples && r.ok; ++i)
                    tick.audio.push_back(static_cast<std::int16_t>(r.u16()));
                break;
            }
        }
        if (!r.ok) return fail(error, "truncated record");
    }

    std::uint64_t tick_count = r.u64();
    std::size_t crc_offset = size - r.left;
    std::uint32_t stored_crc = r.u32();
    if (!r.ok) return fail(error, "truncated END record");
    if (r.left != 0) return fail(error, "bytes after END");
    if (tick_count != out.ticks.size()) return fail(error, "END tick_count does not match");
    if (out.ticks.size() != tape_tick_count) return fail(error, "tick count differs from the tape's");
    if (stored_crc != tape::crc32(data, crc_offset)) return fail(error, "checksum mismatch");
    return true;
}

}  // namespace spode::golden
