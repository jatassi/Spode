#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace spode::formats {

// Thin wrappers over zlib, with the settings the original game's files show.

// Returns `data` as a zlib stream made at level 6 with the Z_FILTERED
// strategy, a 32 KiB window and memory level 8. Those are libpng's defaults,
// and zlib 1.3 with them reproduces both the image data of the PNGs the game
// writes and the creation data it hides in them.
std::vector<std::uint8_t> zlib_deflate(std::span<const std::uint8_t> data);

// Returns the data of the zlib stream that starts `stream`, and sets
// `*consumed` to the stream's length when `consumed` is given. Throws
// FormatError if the stream is malformed, ends early, or holds more than
// `max_size` bytes of data.
std::vector<std::uint8_t> zlib_inflate(std::span<const std::uint8_t> stream, std::size_t max_size,
                                       std::size_t* consumed = nullptr);

// The CRC-32 that PNG chunks carry, continued from `crc` (0 to start).
std::uint32_t crc32(std::uint32_t crc, std::span<const std::uint8_t> data);

}  // namespace spode::formats
