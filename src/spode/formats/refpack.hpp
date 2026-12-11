#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace spode::formats {

// RefPack is the LZ77-style compression used for resources inside Spore's
// DBPF packages. A stream is a header (a flags byte, the byte 0xFB and the
// big-endian size of the data), then commands that mix literal bytes with
// copies from data already produced.

// The largest input refpack_compress() accepts: the size field it writes is
// three bytes wide.
inline constexpr std::size_t kRefPackMaxInput = 0xFFFFFF;

// Returns the data a RefPack stream holds. Decoding ends once the size the
// header declares is reached, and bytes after that are ignored. Throws
// FormatError if the stream is malformed.
std::vector<std::uint8_t> refpack_decompress(std::span<const std::uint8_t> stream);

// Returns a RefPack stream that decompresses to `data`. The output is valid
// but is not the byte sequence the original game's tools would produce.
// Throws std::length_error if `data` is larger than kRefPackMaxInput.
std::vector<std::uint8_t> refpack_compress(std::span<const std::uint8_t> data);

}  // namespace spode::formats
