// Input tape format v0: reader and writer. The format is specified in
// docs/tape-format-v0.md; this file follows its names.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <variant>
#include <vector>

namespace spode::tape {

inline constexpr std::uint32_t kVersion = 0;

using Sha256 = std::array<std::uint8_t, 32>;

struct InitialConditions {
    Sha256 install_sha256{};
    Sha256 userdata_sha256{};
    std::uint64_t rng_seed = 0;
    std::uint64_t start_unix_ms = 0;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::string locale;
    // std::map orders std::string keys as unsigned bytes, which is the order
    // the format requires.
    std::map<std::string, std::string> config;

    friend bool operator==(const InitialConditions& a, const InitialConditions& b) {
        return a.install_sha256 == b.install_sha256 && a.userdata_sha256 == b.userdata_sha256 &&
               a.rng_seed == b.rng_seed && a.start_unix_ms == b.start_unix_ms && a.width == b.width &&
               a.height == b.height && a.locale == b.locale && a.config == b.config;
    }
};

enum class KeyAction : std::uint8_t { Up = 0, Down = 1, Repeat = 2 };
enum class MouseButton : std::uint8_t { Left = 0, Right = 1, Middle = 2, X1 = 3, X2 = 4 };

struct Key {
    KeyAction action = KeyAction::Up;
    std::uint16_t vk = 0;
    std::uint16_t scancode = 0;
    friend bool operator==(const Key& a, const Key& b) {
        return a.action == b.action && a.vk == b.vk && a.scancode == b.scancode;
    }
};
struct Char {
    std::uint32_t codepoint = 0;
    friend bool operator==(const Char& a, const Char& b) { return a.codepoint == b.codepoint; }
};
struct MouseMove {
    std::int32_t x = 0, y = 0;
    friend bool operator==(const MouseMove& a, const MouseMove& b) { return a.x == b.x && a.y == b.y; }
};
struct MouseButtonEvent {
    MouseButton button = MouseButton::Left;
    bool down = false;
    std::int32_t x = 0, y = 0;
    friend bool operator==(const MouseButtonEvent& a, const MouseButtonEvent& b) {
        return a.button == b.button && a.down == b.down && a.x == b.x && a.y == b.y;
    }
};
struct MouseWheel {
    std::int32_t delta = 0;
    std::int32_t x = 0, y = 0;
    friend bool operator==(const MouseWheel& a, const MouseWheel& b) {
        return a.delta == b.delta && a.x == b.x && a.y == b.y;
    }
};
struct Focus {
    bool gained = false;
    friend bool operator==(const Focus& a, const Focus& b) { return a.gained == b.gained; }
};
struct Resize {
    std::uint32_t width = 0, height = 0;
    friend bool operator==(const Resize& a, const Resize& b) { return a.width == b.width && a.height == b.height; }
};
struct Close {
    friend bool operator==(const Close&, const Close&) { return true; }
};

using Event = std::variant<Key, Char, MouseMove, MouseButtonEvent, MouseWheel, Focus, Resize, Close>;

struct Tick {
    std::uint64_t dt_ns = 0;
    std::vector<Event> events;  // delivered in order before the tick's update
    friend bool operator==(const Tick& a, const Tick& b) { return a.dt_ns == b.dt_ns && a.events == b.events; }
};

struct Tape {
    InitialConditions initial;
    std::vector<Tick> ticks;
    friend bool operator==(const Tape& a, const Tape& b) { return a.initial == b.initial && a.ticks == b.ticks; }
};

// Writes the one valid encoding of `tape` to `out`. Returns false and sets
// `error` if the tape cannot be represented (a string over 65535 bytes, an
// enum or code point outside the ranges the format allows, or a dt_ns sum
// that overflows a u64). `out` is unspecified on failure.
bool encode(const Tape& tape, std::vector<std::uint8_t>& out, std::string& error);

// Reads a tape. Returns false and sets `error` on anything that is not the
// one valid encoding of some tape, including truncation, trailing bytes and a
// wrong checksum. `out` is unspecified on failure.
bool decode(const std::uint8_t* data, std::size_t size, Tape& out, std::string& error);

// CRC-32 as used by zlib and PNG.
std::uint32_t crc32(const std::uint8_t* data, std::size_t size);

}  // namespace spode::tape
