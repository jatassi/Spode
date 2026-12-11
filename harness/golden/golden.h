// Golden format v0: reader and writer. The format is specified in
// docs/golden-format-v0.md; this file follows its names.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace spode::golden {

inline constexpr std::uint32_t kVersion = 0;

using Bytes = std::vector<std::uint8_t>;

struct Call {
    std::uint32_t function = 0;  // index into Golden::functions
    Bytes input;
    Bytes output;
    friend bool operator==(const Call&, const Call&) = default;
};

struct Frame {
    std::uint32_t calls = 0, draws = 0, writes = 0;
    std::uint64_t bytes = 0;
    std::uint64_t shape_hash = 0, call_hash = 0, data_hash = 0;
    friend bool operator==(const Frame&, const Frame&) = default;
};

struct Image {
    std::uint32_t width = 0, height = 0;
    Bytes rgb;  // width * height * 3 bytes, rows from the top
    friend bool operator==(const Image&, const Image&) = default;
};

struct Tick {
    std::vector<std::uint64_t> state;  // one hash per Golden::state_names entry
    std::vector<Call> calls;           // in the order the calls returned
    std::optional<Frame> frame;
    std::optional<Image> image;
    std::vector<std::int16_t> audio;  // interleaved; empty means no AUDIO record
    friend bool operator==(const Tick&, const Tick&) = default;
};

struct Golden {
    std::string recorder;
    Bytes tape;  // a complete tape file (docs/tape-format-v0.md)
    std::vector<std::string> state_names;
    std::vector<std::string> functions;
    std::uint32_t sample_rate = 0;
    std::uint8_t channels = 0;
    std::vector<Tick> ticks;
    friend bool operator==(const Golden&, const Golden&) = default;
};

// Writes the one valid encoding of `golden` to `out`. Returns false and sets
// `error` if the golden cannot be represented: a string over 65535 bytes, a
// count or size over what its field holds, a tape that does not decode or has
// another number of ticks, only one of sample_rate and channels being zero,
// or a tick whose state, call numbers, image size or audio break the format's
// rules (audio needs channels). `out` is unspecified on failure.
bool encode(const Golden& golden, Bytes& out, std::string& error);

// Reads a golden. Returns false and sets `error` on anything that is not the
// one valid encoding of some golden, including truncation, trailing bytes and
// a wrong checksum. `out` is unspecified on failure.
bool decode(const std::uint8_t* data, std::size_t size, Golden& out, std::string& error);

}  // namespace spode::golden
